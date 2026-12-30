#include "content.h"
#include "instances.h"
#include "util.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QNetworkReply>
#include <QPointer>
#include <QRegularExpression>
#include <QThreadPool>
#include <QUrlQuery>

static const QString Off = QStringLiteral(".disabled");
static QString plain(const QString &file) { return file.endsWith(Off) ? file.chopped(Off.size()) : file; }

QString Content::folder(const QString &kind)
{
    return kind == QLatin1String("resourcepack") ? QStringLiteral("resourcepacks")
         : kind == QLatin1String("shader") ? QStringLiteral("shaderpacks") : QStringLiteral("mods");
}
QString Content::indexFile(const QString &id) { return Util::path(QStringLiteral("instances/%1/content.json").arg(id)); }
QJsonObject Content::readIndex(const QString &id) { return Util::readJson(indexFile(id)); }

bool Content::addToIndex(const QString &id, const QJsonObject &entries)
{
    QJsonObject o = readIndex(id);
    for (auto it = entries.begin(); it != entries.end(); ++it) o.insert(it.key(), it.value());
    return Util::writeJson(indexFile(id), o);
}

QSet<QString> Content::installedProjects(const QString &id)
{
    QSet<QString> out;
    const QJsonObject o = readIndex(id);
    const QString game = Util::path(QStringLiteral("instances/%1/minecraft/").arg(id));
    for (auto it = o.begin(); it != o.end(); ++it)
        if (QFileInfo::exists(game + it.key()) || QFileInfo::exists(game + it.key() + Off))
            out.insert(it.value().toObject().value(QLatin1String("project")).toString());
    out.remove(QString());
    return out;
}

Content::Content(QNetworkAccessManager *net, InstanceStore *store, QObject *parent)
    : QAbstractListModel(parent), m_net(net), m_store(store)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(300);
    connect(&m_debounce, &QTimer::timeout, this, &Content::scan);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, &m_debounce, qOverload<>(&QTimer::start));
}

QHash<int, QByteArray> Content::roleNames() const
{
    return { { Qt::UserRole, "file" }, { Qt::UserRole + 1, "on" }, { Qt::UserRole + 2, "name" }, { Qt::UserRole + 3, "version" },
             { Qt::UserRole + 4, "icon" }, { Qt::UserRole + 5, "project" } };
}

QVariant Content::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= m_items.size()) return {};
    const Item &x = m_items.at(i.row());
    switch (role - Qt::UserRole) {
    case 0: return x.file;
    case 1: return x.enabled;
    case 2: return x.name;
    case 3: return x.version;
    case 4: return x.icon;
    case 5: return x.project;
    }
    return {};
}

QString Content::dir(const QString &kind) const
{
    return Util::path(QStringLiteral("instances/%1/minecraft/").arg(m_instance)) + folder(kind);
}

void Content::setInstance(const QString &id)
{
    if (id == m_instance) return;
    m_instance = id;
    m_modIds.clear();
    beginResetModel();
    m_items.clear();
    endResetModel();
    emit placeChanged();
    refresh();
}

void Content::setKind(const QString &k)
{
    if (k == m_kind) return;
    m_kind = k;
    beginResetModel();
    m_items.clear();
    endResetModel();
    emit placeChanged();
    refresh();
}

void Content::refresh()
{
    if (!m_watch.directories().isEmpty()) m_watch.removePaths(m_watch.directories());
    if (!m_instance.isEmpty()) {
        QDir().mkpath(dir(m_kind));
        m_watch.addPath(dir(m_kind));
    }
    scan();
}

// A value from the first [[mods]] table of a mods.toml.
static QString toml(const QString &text, const char *key)
{
    const qsizetype at = text.indexOf(QLatin1String("[[mods]]"));
    if (at < 0) return {};
    const qsizetype end = text.indexOf(QRegularExpression(QStringLiteral("^\\s*\\["), QRegularExpression::MultilineOption), at + 8);
    const QRegularExpression re(QStringLiteral("^\\s*%1\\s*=\\s*([\"'])(.*?)\\1").arg(QLatin1String(key)), QRegularExpression::MultilineOption);
    return re.match(text.mid(at, end < 0 ? -1 : end - at)).captured(2);
}

Content::Item Content::read(const QString &path, const QString &kind)
{
    Item i;
    const QFileInfo fi(path);
    i.file = fi.fileName();
    i.enabled = !i.file.endsWith(Off);
    i.size = fi.size();
    const QString base = QFileInfo(plain(i.file)).completeBaseName();
    i.name = base;
    if (kind != QLatin1String("mod") || !fi.isFile()) return i;

    const QString fabric = QStringLiteral("fabric.mod.json"), quilt = QStringLiteral("quilt.mod.json"),
                  neo = QStringLiteral("META-INF/neoforge.mods.toml"), forge = QStringLiteral("META-INF/mods.toml"),
                  old = QStringLiteral("mcmod.info"), manifest = QStringLiteral("META-INF/MANIFEST.MF");
    const auto z = Util::readZip(path, { fabric, quilt, neo, forge, old, manifest });
    if (z.contains(fabric)) {
        // Some mods have raw line breaks in their texts, which isn't valid JSON.
        QByteArray d = z.value(fabric);
        QJsonObject o = QJsonDocument::fromJson(d).object();
        if (o.isEmpty()) o = QJsonDocument::fromJson(d.replace('\n', ' ').replace('\r', ' ').replace('\t', ' ')).object();
        i.modId = o.value(QLatin1String("id")).toString();
        i.name = o.value(QLatin1String("name")).toString();
        i.version = o.value(QLatin1String("version")).toString();
    } else if (z.contains(quilt)) {
        const QJsonObject o = QJsonDocument::fromJson(z.value(quilt)).object().value(QLatin1String("quilt_loader")).toObject();
        i.modId = o.value(QLatin1String("id")).toString();
        i.name = o.value(QLatin1String("metadata")).toObject().value(QLatin1String("name")).toString();
        i.version = o.value(QLatin1String("version")).toString();
    } else if (z.contains(neo) || z.contains(forge)) {
        const QString t = QString::fromUtf8(z.value(z.contains(neo) ? neo : forge));
        i.modId = toml(t, "modId");
        i.name = toml(t, "displayName");
        i.version = toml(t, "version");
    } else if (z.contains(old)) {
        const QJsonDocument d = QJsonDocument::fromJson(z.value(old));
        const QJsonObject o = (d.isArray() ? d.array() : d.object().value(QLatin1String("modList")).toArray()).first().toObject();
        i.modId = o.value(QLatin1String("modid")).toString();
        i.name = o.value(QLatin1String("name")).toString();
        i.version = o.value(QLatin1String("version")).toString();
    }
    if (i.version.contains(u'$')) {
        static const QRegularExpression re(QStringLiteral("^Implementation-Version: *(\\S+)"), QRegularExpression::MultilineOption);
        i.version = re.match(QString::fromUtf8(z.value(manifest))).captured(1);
    }
    if (i.name.isEmpty()) i.name = i.modId.isEmpty() ? base : i.modId;
    return i;
}

void Content::scan()
{
    const int gen = ++m_gen;
    if (m_instance.isEmpty()) return;
    m_busy = m_items.isEmpty();
    emit loaded();
    QPointer<Content> self(this);
    QThreadPool::globalInstance()->start([self, gen, kind = m_kind, dir = dir(m_kind), id = m_instance] {
        // Opening every jar takes a moment, so what they say is remembered until they change.
        static QMutex lock;
        static QHash<QString, Item> cache;
        const QJsonObject idx = readIndex(id);
        QVector<Item> items;
        QStringList ids;
        for (const QFileInfo &f : QDir(dir).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString name = plain(f.fileName());
            const bool pack = f.isDir() || name.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive);
            if (kind == QLatin1String("mod") ? f.isDir() || !name.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive) : !pack) continue;
            const QString key = f.absoluteFilePath() + u'|' + QString::number(f.size()) + u'|' + QString::number(f.lastModified().toMSecsSinceEpoch());
            Item i;
            { QMutexLocker l(&lock); i = cache.value(key); }
            if (i.file.isEmpty()) {
                i = read(f.absoluteFilePath(), kind);
                QMutexLocker l(&lock);
                cache.insert(key, i);
            }
            const QJsonObject o = idx.value(folder(kind) + u'/' + name).toObject();
            if (!o.isEmpty()) {
                i.project = o.value(QLatin1String("project")).toString();
                i.icon = o.value(QLatin1String("icon")).toString();
                const QString title = o.value(QLatin1String("title")).toString(), number = o.value(QLatin1String("number")).toString();
                if (!title.isEmpty()) i.name = title;
                if (!number.isEmpty()) i.version = number;
                for (const QJsonValue &r : o.value(QLatin1String("requires")).toArray()) i.requires_ << r.toString();
            }
            if (i.enabled && !i.modId.isEmpty()) ids << i.modId;
            items << i;
        }
        std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
        QMetaObject::invokeMethod(qApp, [self, items, ids, gen, kind] {
            if (!self || self->m_gen != gen) return;
            if (kind == QLatin1String("mod")) self->m_modIds = ids;
            // Same files in the same order (one was switched on or off): keep the view where it is.
            bool same = items.size() == self->m_items.size();
            for (int i = 0; same && i < items.size(); ++i) same = plain(items.at(i).file) == plain(self->m_items.at(i).file);
            if (same) {
                self->m_items = items;
                if (!items.isEmpty()) emit self->dataChanged(self->QAbstractListModel::index(0), self->QAbstractListModel::index(int(items.size()) - 1));
            } else {
                self->beginResetModel();
                self->m_items = items;
                self->endResetModel();
            }
            self->m_busy = false;
            emit self->loaded();
            self->identify();
        }, Qt::QueuedConnection);
    });
}

// Files that were put there by hand: ask Modrinth whether it knows them, by checksum.
void Content::identify()
{
    QStringList paths;
    for (const Item &i : std::as_const(m_items)) {
        const QString path = dir(m_kind) + u'/' + i.file;
        if (!i.project.isEmpty() || QFileInfo(path).isDir() || m_asked.contains(plain(path))) continue;
        m_asked.insert(plain(path));
        paths << path;
    }
    if (paths.isEmpty()) return;
    QPointer<Content> self(this);
    QThreadPool::globalInstance()->start([self, paths, id = m_instance, kind = m_kind] {
        QHash<QString, QString> byHash; // checksum -> name in the index
        for (const QString &p : paths) byHash.insert(Util::sha1OfFile(p), folder(kind) + u'/' + plain(QFileInfo(p).fileName()));
        byHash.remove(QString());
        QMetaObject::invokeMethod(qApp, [self, byHash, id] {
            if (!self || byHash.isEmpty()) return;
            QNetworkRequest q = Util::request(QUrl(QStringLiteral("https://api.modrinth.com/v2/version_files")));
            q.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            const QJsonObject body{ { "algorithm", "sha1" }, { "hashes", QJsonArray::fromStringList(byHash.keys()) } };
            QNetworkReply *r = self->m_net->post(q, QJsonDocument(body).toJson(QJsonDocument::Compact));
            connect(r, &QNetworkReply::finished, self, [self, r, byHash, id] {
                r->deleteLater();
                const QJsonObject found = QJsonDocument::fromJson(r->readAll()).object();
                if (r->error() != QNetworkReply::NoError || found.isEmpty()) return;
                QSet<QString> ids;
                for (const QJsonValue &v : found) ids.insert(v.toObject().value(QLatin1String("project_id")).toString());
                QUrl u(QStringLiteral("https://api.modrinth.com/v2/projects"));
                QUrlQuery uq;
                uq.addQueryItem(QStringLiteral("ids"), QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(ids.values())).toJson(QJsonDocument::Compact)));
                u.setQuery(uq);
                QNetworkReply *p = self->m_net->get(Util::request(u));
                connect(p, &QNetworkReply::finished, self, [self, p, found, byHash, id] {
                    p->deleteLater();
                    QHash<QString, QJsonObject> projects;
                    for (const QJsonValue &v : QJsonDocument::fromJson(p->readAll()).array())
                        projects.insert(v.toObject().value(QLatin1String("id")).toString(), v.toObject());
                    QJsonObject entries;
                    for (auto it = found.begin(); it != found.end(); ++it) {
                        const QJsonObject v = it.value().toObject();
                        const QString pid = v.value(QLatin1String("project_id")).toString(), file = byHash.value(it.key());
                        if (file.isEmpty()) continue;
                        QJsonArray needs;
                        for (const QJsonValue &d : v.value(QLatin1String("dependencies")).toArray())
                            if (d.toObject().value(QLatin1String("dependency_type")).toString() == QLatin1String("required"))
                                needs << d.toObject().value(QLatin1String("project_id")).toString();
                        entries.insert(file, QJsonObject{ { "project", pid }, { "version", v.value(QLatin1String("id")) },
                                                          { "number", v.value(QLatin1String("version_number")) }, { "sha1", it.key() },
                                                          { "title", projects.value(pid).value(QLatin1String("title")) },
                                                          { "icon", projects.value(pid).value(QLatin1String("icon_url")) }, { "requires", needs } });
                    }
                    if (!entries.isEmpty() && QFileInfo::exists(Util::path(QStringLiteral("instances/%1/instance.json").arg(id)))) {
                        addToIndex(id, entries);
                        if (id == self->m_instance) self->scan();
                    }
                });
            });
        }, Qt::QueuedConnection);
    });
}

void Content::setEnabled(const QString &file, bool on)
{
    const QString d = dir(m_kind) + u'/', from = Util::safeJoin(dir(m_kind), file), to = d + plain(file) + (on ? QString() : Off);
    if (from.isEmpty() || from == to) return;
    if (QFileInfo::exists(to)) emit message(tr("There's already a file called %1.").arg(QFileInfo(to).fileName()), true);
    else if (!QFile::rename(from, to)) emit message(tr("Couldn't rename %1.").arg(file), true);
    scan();
}

void Content::remove(const QString &file)
{
    Item gone;
    for (const Item &i : std::as_const(m_items))
        if (i.file == file) gone = i;
    const QString path = Util::safeJoin(dir(m_kind), file);
    if (gone.file.isEmpty() || path.isEmpty()) return;
    if (!Util::trash(path)) { emit message(tr("Couldn't move %1 to the Trash.").arg(gone.name), true); return; }
    QStringList need;
    if (!gone.project.isEmpty())
        for (const Item &i : std::as_const(m_items))
            if (i.file != file && i.enabled && i.requires_.contains(gone.project)) need << i.name;
    QJsonObject idx = readIndex(m_instance);
    idx.remove(folder(m_kind) + u'/' + plain(file));
    Util::writeJson(indexFile(m_instance), idx);
    m_asked.remove(plain(path));
    if (need.isEmpty()) emit message(tr("%1 is in the Trash.").arg(gone.name), false);
    else emit message(tr("%1 is in the Trash, but still needed by %2.").arg(gone.name, need.join(QStringLiteral(", "))), true);
    scan();
}

void Content::addFiles(const QList<QUrl> &files)
{
    int added = 0;
    for (const QUrl &u : files) {
        const QFileInfo f(u.toLocalFile());
        const QString want = m_kind == QLatin1String("mod") ? QStringLiteral("jar") : QStringLiteral("zip");
        if (!f.isFile() || f.suffix().compare(want, Qt::CaseInsensitive) != 0) { emit message(tr("%1 isn't a .%2 file.").arg(f.fileName(), want), true); continue; }
        const QString to = dir(m_kind) + u'/' + f.fileName();
        if (QFileInfo::exists(to)) { emit message(tr("%1 is already there.").arg(f.fileName()), true); continue; }
        if (QFile::copy(f.absoluteFilePath(), to)) ++added;
        else emit message(tr("Couldn't copy %1.").arg(f.fileName()), true);
    }
    if (added) scan();
}

void Content::openFolder() { if (!m_instance.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(dir(m_kind))); }
