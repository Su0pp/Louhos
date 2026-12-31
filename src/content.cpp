#include "content.h"
#include "history.h"
#include "instances.h"
#include "modclash.h"
#include "modrinth.h"
#include "packorder.h"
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
#include <memory>

static const QString Off = QStringLiteral(".disabled");
static QString plain(const QString &file) { return file.endsWith(Off) ? file.chopped(Off.size()) : file; }

QString Content::folder(const QString &kind, const QString &world)
{
    if (kind == QLatin1String("datapack")) return QStringLiteral("saves/%1/datapacks").arg(world);
    return kind == QLatin1String("resourcepack") ? QStringLiteral("resourcepacks")
         : kind == QLatin1String("shader") ? QStringLiteral("shaderpacks") : QStringLiteral("mods");
}
QString Content::indexFile(const QString &id) { return Util::path(QStringLiteral("instances/%1/content.json").arg(id)); }
QJsonObject Content::readIndex(const QString &id) { return Util::readJson(indexFile(id)); }

static QString askedFile(const QString &id) { return Util::path(QStringLiteral("instances/%1/asked.json").arg(id)); }

bool Content::addToIndex(const QString &id, const QJsonObject &entries)
{
    QJsonObject o = readIndex(id);
    for (auto it = entries.begin(); it != entries.end(); ++it) o.insert(it.key(), it.value());
    return Util::writeJson(indexFile(id), o);
}

// What's remembered about a file: v and p as Modrinth describes the version and its project.
QJsonObject Content::indexEntry(const QJsonObject &v, const QJsonObject &p, const QString &sha1)
{
    QJsonArray needs;
    for (const QJsonValue &d : v.value(QLatin1String("dependencies")).toArray())
        if (d.toObject().value(QLatin1String("dependency_type")).toString() == QLatin1String("required"))
            needs << d.toObject().value(QLatin1String("project_id")).toString();
    return { { "project", v.value(QLatin1String("project_id")) }, { "version", v.value(QLatin1String("id")) }, { "number", v.value(QLatin1String("version_number")) },
             { "channel", v.value(QLatin1String("version_type")) }, { "games", v.value(QLatin1String("game_versions")).toArray() },
             { "loaders", v.value(QLatin1String("loaders")).toArray() }, { "title", p.value(QLatin1String("title")) }, { "icon", p.value(QLatin1String("icon_url")) },
             { "sha1", sha1 }, { "requires", needs }, { "library", p.value(QLatin1String("categories")).toArray().contains(QLatin1String("library")) } };
}

QSet<QString> Content::installedProjects(const QString &id, const QString &world)
{
    const QString saves = QStringLiteral("saves/"), from = world.isEmpty() ? QString() : folder(QStringLiteral("datapack"), world) + u'/';
    QSet<QString> out;
    const QJsonObject o = readIndex(id);
    const QString game = Util::path(QStringLiteral("instances/%1/minecraft/").arg(id));
    for (auto it = o.begin(); it != o.end(); ++it)
        if ((from.isEmpty() ? !it.key().startsWith(saves) : it.key().startsWith(from)) && (QFileInfo::exists(game + it.key()) || QFileInfo::exists(game + it.key() + Off)))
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
    connect(store, &InstanceStore::instanceChanged, this, [this](const QString &id) {
        if (id == m_instance) checkUpdates(); // another Minecraft version or loader
    });
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, &m_debounce, qOverload<>(&QTimer::start));
}

QHash<int, QByteArray> Content::roleNames() const
{
    return { { Qt::UserRole, "file" }, { Qt::UserRole + 1, "on" }, { Qt::UserRole + 2, "name" }, { Qt::UserRole + 3, "version" },
             { Qt::UserRole + 4, "icon" }, { Qt::UserRole + 5, "project" }, { Qt::UserRole + 6, "newer" }, { Qt::UserRole + 7, "fits" },
             { Qt::UserRole + 8, "locked" }, { Qt::UserRole + 9, "spare" }, { Qt::UserRole + 10, "versionId" }, { Qt::UserRole + 11, "newerId" },
             { Qt::UserRole + 12, "place" }, { Qt::UserRole + 13, "clash" }, { Qt::UserRole + 14, "lowest" } };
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
    case 6: return m_updates.value(x.project).number;
    case 8: return x.locked;
    case 9: return m_spare.contains(x.file);
    case 10: return x.versionId;
    case 11: return m_updates.value(x.project).version;
    case 12: return x.place;
    case 13: return m_clash.value(x.file).join(QStringLiteral(", "));
    case 14: return std::none_of(m_items.cbegin(), m_items.cend(), [&x](const Item &o) { return o.place > x.place; });
    case 7: {
        const Instance *in = m_store->find(m_instance);
        if (in && m_kind == QLatin1String("resourcepack") && x.oldest > 0)
            if (const int now = PackOrder::format(in->version); now > 0) return now >= x.oldest && now <= x.newest;
        if (!in || m_kind != QLatin1String("mod") || x.games.isEmpty()) return true;
        const QStringList mine = Modrinth::loadersFor(m_kind, in->loader);
        return x.games.contains(in->version)
            && std::any_of(mine.cbegin(), mine.cend(), [&x](const QString &l) { return x.loaders.isEmpty() || x.loaders.contains(l); });
    }
    }
    return {};
}

QString Content::dir() const
{
    return Util::path(QStringLiteral("instances/%1/minecraft/").arg(m_instance)) + place();
}

QHash<QString, Content::Update> Content::updateList() const
{
    QHash<QString, Update> out = m_updates;
    for (const Item &i : m_items) if (i.locked) out.remove(i.project);
    return out;
}

bool Content::is(int row, const QString &what) const
{
    if (row < 0 || row >= m_items.size()) return false;
    const Item &i = m_items.at(row);
    if (what == QLatin1String("on")) return i.enabled;
    if (what == QLatin1String("off")) return !i.enabled;
    if (what == QLatin1String("newer")) return m_updates.contains(i.project);
    if (what == QLatin1String("locked")) return i.locked;
    if (what == QLatin1String("unknown")) return i.project.isEmpty();
    if (what == QLatin1String("spare")) return m_spare.contains(i.file);
    if (what == QLatin1String("clash")) return m_clash.contains(i.file);
    return true;
}

QVariantMap Content::sorts() const
{
    QVariantMap out;
    for (const char *s : { "all", "on", "off", "newer", "locked", "unknown", "spare", "clash" }) {
        int n = 0;
        for (int r = 0; r < m_items.size(); ++r) n += is(r, QLatin1String(s));
        out.insert(QLatin1String(s), n);
    }
    return out;
}

void Content::setLocked(const QString &project, bool on)
{
    QJsonObject idx = readIndex(m_instance);
    for (Item &i : m_items) {
        if (project.isEmpty() || i.project != project) continue;
        const QString key = place() + u'/' + plain(i.file);
        QJsonObject o = idx.value(key).toObject();
        if (on) o.insert(QLatin1String("locked"), true);
        else o.remove(QLatin1String("locked"));
        idx.insert(key, o);
        i.locked = on;
    }
    Util::writeJson(indexFile(m_instance), idx);
    if (!m_items.isEmpty()) emit dataChanged(QAbstractListModel::index(0), QAbstractListModel::index(int(m_items.size()) - 1));
    emit updatesChanged();
}

// Libraries that none of the others names. Going by what Modrinth says and by what the files themselves say,
// so when in doubt it isn't called spare.
void Content::findSpare()
{
    QSet<QString> projects, ids;
    for (const Item &i : std::as_const(m_items)) {
        for (const QString &p : i.requires_) projects.insert(p);
        for (const QString &n : i.needs) if (!i.gives.contains(n)) ids.insert(n);
    }
    const bool fabricParts = std::any_of(ids.cbegin(), ids.cend(), [](const QString &n) { return n.startsWith(QLatin1String("fabric-")) || n == QLatin1String("fabric"); });
    m_spare.clear();
    for (const Item &i : std::as_const(m_items)) {
        if (m_kind != QLatin1String("mod") || !i.library || projects.contains(i.project)) continue;
        if (std::any_of(i.gives.cbegin(), i.gives.cend(), [&ids](const QString &g) { return ids.contains(g); })) continue;
        if (fabricParts && (i.modId.startsWith(QLatin1String("fabric-api")) || i.modId == QLatin1String("quilted_fabric_api") || i.modId == QLatin1String("fabric"))) continue; // its parts go by their own names
        m_spare.insert(i.file);
    }
}

// Which ones are libraries wasn't noted by an older Louhos.
void Content::learnLibraries()
{
    if (m_kind != QLatin1String("mod") || m_learned.contains(m_instance)) return;
    QStringList ask;
    const QJsonObject idx = readIndex(m_instance);
    for (auto it = idx.begin(); it != idx.end(); ++it)
        if (const QJsonObject o = it.value().toObject(); it.key().startsWith(QLatin1String("mods/")) && !o.contains(QLatin1String("library"))) ask << o.value(QLatin1String("project")).toString();
    ask.removeAll(QString());
    if (ask.isEmpty()) return;
    m_learned.insert(m_instance);
    QUrl u(QStringLiteral("https://api.modrinth.com/v2/projects"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("ids"), QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(ask.mid(0, 800))).toJson(QJsonDocument::Compact)));
    u.setQuery(q);
    QNetworkReply *r = m_net->get(Util::request(u));
    connect(r, &QNetworkReply::finished, this, [this, r, id = m_instance] {
        r->deleteLater();
        QHash<QString, bool> library;
        for (const QJsonValue &v : QJsonDocument::fromJson(r->readAll()).array())
            library.insert(v.toObject().value(QLatin1String("id")).toString(), v.toObject().value(QLatin1String("categories")).toArray().contains(QLatin1String("library")));
        if (library.isEmpty() || !m_store->find(id)) return;
        QJsonObject now = readIndex(id);
        for (const QString &key : now.keys()) {
            QJsonObject o = now.value(key).toObject();
            const auto l = library.constFind(o.value(QLatin1String("project")).toString());
            if (l == library.cend() || o.contains(QLatin1String("library"))) continue;
            o.insert(QLatin1String("library"), *l);
            now.insert(key, o);
        }
        Util::writeJson(indexFile(id), now);
        if (id == m_instance) scan();
    });
}

void Content::setInstance(const QString &id)
{
    if (id == m_instance) return;
    m_instance = id;
    m_updates.clear();
    m_checked.clear();
    emit updatesChanged();
    m_modIds.clear();
    beginResetModel();
    m_items.clear();
    endResetModel();
    emit placeChanged();
    refresh();
}

void Content::setWorld(const QString &w)
{
    if (w == m_world || w.contains(u'/') || w == QLatin1String("..")) return;
    m_world = w;
    if (m_kind != QLatin1String("datapack")) return;
    m_updates.clear();
    m_checked.clear();
    emit updatesChanged();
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
    m_updates.clear();
    m_checked.clear();
    emit updatesChanged();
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
        QDir().mkpath(dir());
        m_watch.addPath(dir());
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
    if (kind == QLatin1String("resourcepack")) {
        const QString about = QStringLiteral("pack.mcmeta");
        QByteArray d;
        if (!fi.isDir()) d = Util::readZip(path, { about }).value(about);
        else if (QFile f(path + u'/' + about); f.open(QIODevice::ReadOnly)) d = f.read(1024 * 1024);
        const QJsonObject p = QJsonDocument::fromJson(d).object().value(QLatin1String("pack")).toObject();
        // One format, a few, or from one to another; since 1.21.9 each can also have a part after the comma.
        const auto whole = [](const QJsonValue &v) { return v.isArray() ? v.toArray().at(0).toInt() : v.toInt(); };
        const QJsonValue s = p.value(QLatin1String("supported_formats"));
        i.oldest = i.newest = p.value(QLatin1String("pack_format")).toInt();
        if (s.isArray()) { i.oldest = s.toArray().at(0).toInt(); i.newest = s.toArray().last().toInt(); }
        else if (s.isObject()) { i.oldest = s.toObject().value(QLatin1String("min_inclusive")).toInt(); i.newest = s.toObject().value(QLatin1String("max_inclusive")).toInt(); }
        if (p.contains(QLatin1String("min_format"))) { i.oldest = whole(p.value(QLatin1String("min_format"))); i.newest = whole(p.value(QLatin1String("max_format"))); }
        return i;
    }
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
        i.needs = o.value(QLatin1String("depends")).toObject().keys();
        for (const QJsonValue &p : o.value(QLatin1String("provides")).toArray()) i.gives << p.toString();
        for (const char *how : { "breaks", "conflicts" }) {
            const QJsonObject b = o.value(QLatin1String(how)).toObject();
            for (auto it = b.begin(); it != b.end(); ++it) {
                Item::Break x{ it.key(), {}, how[0] == 'b', false };
                if (it.value().isArray()) for (const QJsonValue &r : it.value().toArray()) x.ranges << r.toString();
                else x.ranges << it.value().toString();
                i.breaks << x;
            }
        }
    } else if (z.contains(quilt)) {
        const QJsonObject o = QJsonDocument::fromJson(z.value(quilt)).object().value(QLatin1String("quilt_loader")).toObject();
        i.modId = o.value(QLatin1String("id")).toString();
        i.name = o.value(QLatin1String("metadata")).toObject().value(QLatin1String("name")).toString();
        for (const QJsonValue &d : o.value(QLatin1String("depends")).toArray()) i.needs << (d.isString() ? d.toString() : d.toObject().value(QLatin1String("id")).toString()).section(u':', -1);
        for (const QJsonValue &p : o.value(QLatin1String("provides")).toArray()) i.gives << (p.isString() ? p.toString() : p.toObject().value(QLatin1String("id")).toString()).section(u':', -1);
        i.version = o.value(QLatin1String("version")).toString();
        for (const QJsonValue &b : o.value(QLatin1String("breaks")).toArray()) {
            const QJsonObject x = b.toObject();
            const QJsonValue v = x.value(QLatin1String("versions"));
            if (v.isObject()) continue; // rare, and too involved to be sure about
            Item::Break y{ (b.isString() ? b.toString() : x.value(QLatin1String("id")).toString()).section(u':', -1), {}, true, false };
            if (v.isArray()) for (const QJsonValue &r : v.toArray()) y.ranges << r.toString();
            else y.ranges << v.toString(QStringLiteral("*"));
            i.breaks << y;
        }
    } else if (z.contains(neo) || z.contains(forge)) {
        const QString t = QString::fromUtf8(z.value(z.contains(neo) ? neo : forge));
        i.modId = toml(t, "modId");
        i.name = toml(t, "displayName");
        i.version = toml(t, "version");
        // [[dependencies.thismod]] followed by modId = "that". Also those it can do without: better one too many.
        // Except the ones it says it doesn't work with, in the same place.
        static const QRegularExpression dep(QStringLiteral("^\\s*\\[\\[\\s*dependencies[^\\]]*\\]\\]"), QRegularExpression::MultilineOption), after(QStringLiteral("^\\s*\\["), QRegularExpression::MultilineOption);
        const auto word = [](const QString &in, const char *k) { return QRegularExpression(QStringLiteral("(?:^|[\\s{,])%1\\s*=\\s*[\"']([^\"']*)[\"']").arg(QLatin1String(k)), QRegularExpression::MultilineOption).match(in).captured(1); };
        for (auto it = dep.globalMatch(t); it.hasNext();) {
            const auto m = it.next();
            const qsizetype end = t.indexOf(after, m.capturedEnd());
            const QString part = t.mid(m.capturedEnd(), end < 0 ? -1 : end - m.capturedEnd()), id = word(part, "modId"), type = word(part, "type").toLower();
            if (id.isEmpty()) continue;
            if (type == QLatin1String("incompatible") || type == QLatin1String("discouraged")) i.breaks << Item::Break{ id, { word(part, "versionRange") }, type == QLatin1String("incompatible"), true };
            else i.needs << id;
        }
        static const QRegularExpression own(QStringLiteral("\\[\\[\\s*mods\\s*\\]\\][^\\[]*?modId\\s*=\\s*[\"']([^\"']+)"));
        for (auto it = own.globalMatch(t); it.hasNext();) i.gives << it.next().captured(1);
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
    if (!i.modId.isEmpty()) i.gives << i.modId;
    i.own = i.version;
    if (i.name.isEmpty()) i.name = i.modId.isEmpty() ? base : i.modId;
    return i;
}

// Opening every jar takes a moment, so what they say is remembered until they change.
Content::Item Content::known(const QString &path, const QString &kind)
{
    static QMutex lock;
    static QHash<QString, Item> cache;
    const QFileInfo f(path);
    const QString key = f.absoluteFilePath() + u'|' + QString::number(f.size()) + u'|' + QString::number(f.lastModified().toMSecsSinceEpoch());
    { QMutexLocker l(&lock); if (cache.contains(key)) return cache.value(key); }
    const Item i = read(f.absoluteFilePath(), kind);
    QMutexLocker l(&lock);
    cache.insert(key, i);
    return i;
}

void Content::scan()
{
    const int gen = ++m_gen;
    if (m_instance.isEmpty()) return;
    m_busy = m_items.isEmpty();
    emit loaded();
    QPointer<Content> self(this);
    QThreadPool::globalInstance()->start([self, gen, kind = m_kind, dir = dir(), place = place(), id = m_instance, can = switches()] {
        const QJsonObject idx = readIndex(id);
        QVector<Item> items;
        QStringList ids;
        for (const QFileInfo &f : QDir(dir).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString name = plain(f.fileName());
            const bool pack = f.isDir() || name.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive);
            if (kind == QLatin1String("mod") ? f.isDir() || !name.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive) : !pack) continue;
            Item i = known(f.absoluteFilePath(), kind);
            const QJsonObject o = idx.value(place + u'/' + name).toObject();
            if (!o.isEmpty()) {
                i.project = o.value(QLatin1String("project")).toString();
                i.icon = o.value(QLatin1String("icon")).toString();
                i.versionId = o.value(QLatin1String("version")).toString();
                i.sha1 = o.value(QLatin1String("sha1")).toString();
                i.locked = o.value(QLatin1String("locked")).toBool();
                i.library = o.value(QLatin1String("library")).toBool();
                i.channel = o.value(QLatin1String("channel")).toString();
                i.details = o.contains(QLatin1String("games"));
                for (const QJsonValue &g : o.value(QLatin1String("games")).toArray()) i.games << g.toString();
                for (const QJsonValue &l : o.value(QLatin1String("loaders")).toArray()) i.loaders << l.toString();
                const QString title = o.value(QLatin1String("title")).toString(), number = o.value(QLatin1String("number")).toString();
                if (!title.isEmpty()) i.name = title;
                if (!number.isEmpty()) i.version = number;
                for (const QJsonValue &r : o.value(QLatin1String("requires")).toArray()) i.requires_ << r.toString();
            }
            if (i.enabled && !i.modId.isEmpty()) ids << i.modId;
            items << i;
        }
        if (kind == QLatin1String("resourcepack") && can) {
            const QStringList on = PackOrder::on(Util::path(QStringLiteral("instances/%1/minecraft").arg(id)));
            QStringList there;
            for (const QString &n : on) if (std::any_of(items.cbegin(), items.cend(), [&n](const Item &i) { return i.file == n; })) there << n;
            for (Item &i : items) { i.place = int(there.indexOf(i.file)); i.enabled = i.place >= 0; }
        }
        std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) { if (a.place != b.place) return a.place >= 0 && (b.place < 0 || a.place < b.place); return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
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
            self->findSpare();
            self->findClashes();
            if (!items.isEmpty()) emit self->dataChanged(self->QAbstractListModel::index(0), self->QAbstractListModel::index(int(items.size()) - 1));
            emit self->loaded();
            emit self->updatesChanged();
            self->learnLibraries();
            self->identify();
            self->checkUpdates();
        }, Qt::QueuedConnection);
    });
}

// Files that were put there by hand: ask Modrinth whether it knows them, by checksum.
void Content::identify()
{
    QStringList paths;
    for (const Item &i : std::as_const(m_items)) {
        const QString path = dir() + u'/' + i.file;
        if (!i.project.isEmpty() || QFileInfo(path).isDir() || m_asked.contains(plain(path))) continue;
        m_asked.insert(plain(path));
        paths << path;
    }
    if (paths.isEmpty()) return;
    QPointer<Content> self(this);
    QThreadPool::globalInstance()->start([self, paths, id = m_instance, place = place()] {
        // The ones it didn't know aren't read through again at every start; it's asked again after a week.
        const QJsonObject before = Util::readJson(askedFile(id));
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        QHash<QString, QString> byHash; // checksum -> name in the index
        QJsonObject asked;
        for (const QString &p : paths) {
            const QFileInfo f(p);
            const QString name = place + u'/' + plain(f.fileName()), stamp = QStringLiteral("%1 %2").arg(f.size()).arg(f.lastModified().toMSecsSinceEpoch());
            const QJsonObject o = before.value(name).toObject();
            if (o.value(QLatin1String("file")).toString() == stamp && qAbs(now - o.value(QLatin1String("when")).toInteger()) < 7 * 86400) continue;
            byHash.insert(Util::sha1OfFile(p), name);
            asked.insert(name, QJsonObject{ { "file", stamp }, { "when", now } });
        }
        byHash.remove(QString());
        QMetaObject::invokeMethod(qApp, [self, byHash, asked, id] {
            if (!self || byHash.isEmpty()) return;
            QNetworkRequest q = Util::request(QUrl(QStringLiteral("https://api.modrinth.com/v2/version_files")));
            q.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            const QJsonObject body{ { "algorithm", "sha1" }, { "hashes", QJsonArray::fromStringList(byHash.keys()) } };
            QNetworkReply *r = self->m_net->post(q, QJsonDocument(body).toJson(QJsonDocument::Compact));
            connect(r, &QNetworkReply::finished, self, [self, r, byHash, asked, id] {
                r->deleteLater();
                const QJsonObject found = QJsonDocument::fromJson(r->readAll()).object();
                if (r->error() != QNetworkReply::NoError) return;
                if (self->m_store->find(id)) {
                    QJsonObject o = Util::readJson(askedFile(id));
                    for (auto it = byHash.begin(); it != byHash.end(); ++it) {
                        if (found.contains(it.key())) o.remove(it.value());
                        else o.insert(it.value(), asked.value(it.value()));
                    }
                    Util::writeJson(askedFile(id), o);
                }
                if (found.isEmpty()) return;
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
                        entries.insert(file, indexEntry(v, projects.value(pid), it.key()));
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

bool Content::switches() const
{
    if (m_kind == QLatin1String("mod")) return true;
    const Instance *i = m_store->find(m_instance);
    return i && m_kind == QLatin1String("resourcepack") && PackOrder::can(i->version);
}

void Content::findClashes()
{
    m_clash.clear();
    if (m_kind != QLatin1String("mod")) return;
    for (const ModClash::Clash &c : ModClash::find(m_items)) {
        m_clash[m_items.at(c.one).file] << m_items.at(c.other).name;
        m_clash[m_items.at(c.other).file] << m_items.at(c.one).name;
    }
}

void Content::move(const QString &file, bool up)
{
    const Instance *i = m_store->find(m_instance);
    if (!i || m_kind != QLatin1String("resourcepack")) return;
    if (i->state != QLatin1String("idle")) { emit message(tr("Close %1 first.").arg(i->name), true); return; } // Minecraft writes the same file when it closes
    PackOrder::move(i->gameDir(), file, up);
    scan();
}

void Content::setEnabled(const QString &file, bool on)
{
    if (m_kind == QLatin1String("resourcepack")) {
        const Instance *i = m_store->find(m_instance);
        if (!i) return;
        if (i->state != QLatin1String("idle")) { emit message(tr("Close %1 first.").arg(i->name), true); return; }
        if (!PackOrder::set(i->gameDir(), i->version, file, on)) emit message(tr("Minecraft's settings couldn't be written."), true);
        scan();
        return;
    }
    const QString d = dir() + u'/', from = Util::safeJoin(dir(), file), to = d + plain(file) + (on ? QString() : Off);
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
    const QString path = Util::safeJoin(dir(), file);
    if (gone.file.isEmpty() || path.isEmpty()) return;
    if (m_kind != QLatin1String("datapack")) History::take(m_instance, tr("Before removing %1").arg(gone.name));
    if (!Util::trash(path)) { emit message(tr("Couldn't move %1 to the Trash.").arg(gone.name), true); return; }
    QStringList need;
    if (!gone.project.isEmpty())
        for (const Item &i : std::as_const(m_items))
            if (i.file != file && i.enabled && i.requires_.contains(gone.project)) need << i.name;
    QJsonObject idx = readIndex(m_instance);
    idx.remove(place() + u'/' + plain(file));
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
        const QString to = dir() + u'/' + f.fileName();
        if (QFileInfo::exists(to)) { emit message(tr("%1 is already there.").arg(f.fileName()), true); continue; }
        if (QFile::copy(f.absoluteFilePath(), to)) ++added;
        else emit message(tr("Couldn't copy %1.").arg(f.fileName()), true);
    }
    if (added) scan();
}

void Content::openFolder() { if (!m_instance.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(dir())); }

// ---- Newer versions

QString Content::fileOf(const QString &project) const
{
    for (const Item &i : m_items)
        if (i.project == project) return i.file;
    return {};
}

void Content::post(const QString &path, const QJsonObject &body, const std::function<void(const QJsonObject &)> &then)
{
    QNetworkRequest q = Util::request(QUrl(QStringLiteral("https://api.modrinth.com/v2/") + path));
    q.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    QNetworkReply *r = m_net->post(q, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(r, &QNetworkReply::finished, this, [r, then] {
        r->deleteLater();
        then(r->error() == QNetworkReply::NoError ? QJsonDocument::fromJson(r->readAll()).object() : QJsonObject());
    });
}

void Content::checkUpdates()
{
    const Instance *in = m_store->find(m_instance);
    if (!in || (m_kind == QLatin1String("mod") && in->loader.isEmpty())) return;
    // Once for the same files on the same Minecraft version.
    QStringList stable, any, bare;
    QHash<QString, Item> byHash;
    for (const Item &i : std::as_const(m_items)) {
        if (i.project.isEmpty() || !Util::isSha1(i.sha1)) continue;
        byHash.insert(i.sha1, i);
        if (!i.details) bare << i.sha1;
        (i.channel == QLatin1String("beta") || i.channel == QLatin1String("alpha") ? any : stable) << i.sha1;
    }
    QStringList all = stable + any;
    all.sort();
    const QString key = m_world + u'|' + in->version + u'|' + in->loader + u'|' + QString::number(bare.size()) + u'|' + all.join(u',');
    if (all.isEmpty() || key == m_checked) return;
    m_checked = key;
    const QString instance = m_instance, kind = m_kind;
    auto current = [this, key, instance, kind] { return m_checked == key && m_instance == instance && m_kind == kind; };

    if (!bare.isEmpty()) {
        // Installed by an older Louhos, which didn't note what the file is made for.
        post(QStringLiteral("version_files"), { { "algorithm", "sha1" }, { "hashes", QJsonArray::fromStringList(bare) } }, [=, this](const QJsonObject &found) {
            QJsonObject idx = readIndex(instance), add;
            for (auto it = idx.begin(); it != idx.end(); ++it) {
                QJsonObject o = it.value().toObject();
                const QString sha = o.value(QLatin1String("sha1")).toString();
                if (o.contains(QLatin1String("games")) || !found.contains(sha)) continue;
                const QJsonObject v = found.value(sha).toObject();
                o.insert(QLatin1String("games"), v.value(QLatin1String("game_versions")).toArray());
                o.insert(QLatin1String("loaders"), v.value(QLatin1String("loaders")).toArray());
                o.insert(QLatin1String("channel"), v.value(QLatin1String("version_type")));
                add.insert(it.key(), o);
            }
            if (!add.isEmpty() && m_store->find(instance)) addToIndex(instance, add);
            if (!add.isEmpty() && current()) scan(); // and looks again with that known
        });
    }
    auto found = std::make_shared<QHash<QString, Update>>();
    auto waiting = std::make_shared<int>(0);
    auto ask = [&](const QStringList &hashes, const QJsonArray &types) {
        if (hashes.isEmpty()) return;
        ++*waiting;
        QJsonObject body{ { "algorithm", "sha1" }, { "hashes", QJsonArray::fromStringList(hashes) },
                          { "loaders", QJsonArray::fromStringList(Modrinth::loadersFor(m_kind, in->loader)) }, { "game_versions", QJsonArray{ in->version } } };
        if (!types.isEmpty()) body.insert(QLatin1String("version_types"), types);
        post(QStringLiteral("version_files/update"), body, [=, this](const QJsonObject &o) {
            for (auto it = o.begin(); it != o.end(); ++it) {
                const QJsonObject v = it.value().toObject();
                const Item have = byHash.value(it.key());
                const QString id = v.value(QLatin1String("id")).toString();
                if (!have.project.isEmpty() && !id.isEmpty() && id != have.versionId && Modrinth::mainFile(v).value(QLatin1String("hashes")).toObject()
                                                                                             .value(QLatin1String("sha1")).toString() != have.sha1)
                    found->insert(have.project, { id, v.value(QLatin1String("version_number")).toString() });
            }
            if (--*waiting > 0 || !current()) return;
            m_updates = *found;
            if (!m_items.isEmpty()) emit dataChanged(QAbstractListModel::index(0), QAbstractListModel::index(int(m_items.size()) - 1));
            emit updatesChanged();
        });
    };
    ask(stable, { "release" });
    ask(any, {});
}
