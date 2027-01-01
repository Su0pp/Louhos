#include "packs.h"
#include "content.h"
#include "history.h"
#include "filepicker.h"
#include "loaders.h"
#include "modrinth.h"
#include "versions.h"
#include "worlds.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QNetworkReply>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QThreadPool>
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <unistd.h>

Packs::Packs(QNetworkAccessManager *net, InstanceStore *store, LoaderList *loaders, VersionList *versions, Worlds *worlds, QObject *parent)
    : QObject(parent), m_net(net), m_store(store), m_loaders(loaders), m_list(versions), m_worlds(worlds) {}

Packs::~Packs()
{
    for (const JobPtr &j : std::as_const(m_jobs)) *j->stop = true;
}

// ---- Modpacks

void Packs::look(const QString &project)
{
    m_project = project;
    m_versions.clear();
    m_error.clear();
    m_busy = true;
    emit versionsChanged();
    QNetworkReply *r = m_net->get(Util::request(QUrl(QStringLiteral("https://api.modrinth.com/v2/project/%1/version?include_changelog=false").arg(project))));
    connect(r, &QNetworkReply::finished, this, [this, r, project] {
        r->deleteLater();
        if (project != m_project) return;
        m_busy = false;
        const QJsonArray list = QJsonDocument::fromJson(r->readAll()).array();
        if (r->error() != QNetworkReply::NoError) m_error = tr("Couldn't reach Modrinth: %1").arg(r->errorString());
        else if (list.isEmpty()) m_error = tr("This modpack has no versions.");
        for (const QJsonValue &v : list) {
            const QJsonObject o = v.toObject();
            QStringList games, loaders;
            for (const QJsonValue &g : o.value(QLatin1String("game_versions")).toArray()) games << g.toString();
            for (const QJsonValue &l : o.value(QLatin1String("loaders")).toArray())
                if (const QString t = LoaderList::title(l.toString()); !t.isEmpty()) loaders << t;
            const QDateTime date = QDateTime::fromString(o.value(QLatin1String("date_published")).toString(), Qt::ISODate);
            m_versions << QVariantMap{ { "id", o.value(QLatin1String("id")).toString() }, { "name", o.value(QLatin1String("version_number")).toString() },
                                       { "games", games.join(QStringLiteral(", ")) }, { "loaders", loaders.join(QStringLiteral(", ")) },
                                       { "date", QLocale(QLocale::English).toString(date.date(), QStringLiteral("d MMM yyyy")) }, { "time", date },
                                       { "stable", o.value(QLatin1String("version_type")).toString() == QLatin1String("release") } };
        }
        std::stable_sort(m_versions.begin(), m_versions.end(), [](const QVariant &a, const QVariant &b) {
            return a.toMap().value(QStringLiteral("time")).toDateTime() > b.toMap().value(QStringLiteral("time")).toDateTime();
        });
        emit versionsChanged();
    });
}

Packs::JobPtr Packs::begin(const Instance &i)
{
    auto j = std::make_shared<Job>();
    j->id = m_store->begin(i);
    if (j->id.isEmpty()) return {};
    m_jobs.insert(j->id, j);
    emit created(j->id);
    return j;
}

static constexpr double Got = 0.08, Downloaded = 0.9; // the parts of installing a modpack

void Packs::step(const JobPtr &j, double from, double to, double p, const QString &text)
{
    j->at = qMax(j->at, from + (to - from) * qBound(0.0, p, 1.0)); // a file tried again doesn't take it back
    m_store->setState(j->id, QStringLiteral("preparing"), j->at, text);
}

static Instance fresh(const QString &name)
{
    static const char *const colours[] = { "blue", "magenta", "cyan", "green", "orange", "yellow", "red", "teal" };
    Instance i;
    i.name = name;
    size_t h = 5381; // the same every time, unlike qHash
    for (QChar c : name) h = h * 33 + c.unicode();
    i.icon = int(h % 16);
    i.colour = QLatin1String(colours[(h / 16) % 8]);
    i.type = QStringLiteral("release");
    return i;
}

void Packs::install(const QString &project, const QString &title, const QString &version, const QString &icon)
{
    Instance i = fresh(title);
    i.pack = project;
    i.packVersion = version;
    const JobPtr j = begin(i);
    if (!j) return;
    step(j, 0, Got, 0, tr("Getting the modpack"));
    getPicture(j->id, icon);
    QNetworkReply *r = m_net->get(Util::request(QUrl(QStringLiteral("https://api.modrinth.com/v2/version/") + version)));
    connect(r, &QNetworkReply::finished, this, [this, r, j] {
        r->deleteLater();
        if (*j->stop) return;
        if (r->error() != QNetworkReply::NoError) { fail(j, tr("Couldn't reach Modrinth: %1").arg(r->errorString())); return; }
        const QJsonObject f = Modrinth::mainFile(QJsonDocument::fromJson(r->readAll()).object());
        FileTask t;
        t.url = QUrl(f.value(QLatin1String("url")).toString());
        t.sha1 = f.value(QLatin1String("hashes")).toObject().value(QLatin1String("sha1")).toString().toLower();
        t.size = f.value(QLatin1String("size")).toInteger(-1);
        t.path = j->archive = Util::path(QStringLiteral("instances/%1/.pack.mrpack").arg(j->id));
        j->temporary = true;
        if (t.url.scheme() != QLatin1String("https") || !Util::isSha1(t.sha1)) { fail(j, tr("Modrinth sent something unreadable.")); return; }
        j->dl = std::make_unique<Downloader>(m_net);
        connect(j->dl.get(), &Downloader::failed, this, [this, j](const QString &m) { fail(j, m); });
        connect(j->dl.get(), &Downloader::finished, this, [this, j] { openArchive(j); });
        connect(j->dl.get(), &Downloader::progress, this, [this, j](qint64 d, qint64 n) {
            step(j, 0, Got, n > 0 ? double(d) / double(n) : 0, tr("Getting the modpack"));
        });
        j->dl->start({ t });
    });
}

void Packs::installFile(const QString &path)
{
    const QFileInfo f(path);
    if (!f.isFile() || f.suffix().compare(QLatin1String("mrpack"), Qt::CaseInsensitive) != 0) {
        emit message(tr("%1 isn't a Modrinth modpack (.mrpack).").arg(f.fileName()), true);
        return;
    }
    const JobPtr j = begin(fresh(f.completeBaseName()));
    if (!j) return;
    j->archive = path;
    openArchive(j);
}

void Packs::installUrls(const QList<QUrl> &urls)
{
    for (const QUrl &u : urls) installFile(u.toLocalFile());
}

void Packs::pickFile()
{
    FilePicker::open(tr("Open a modpack"), false, tr("Modrinth modpacks"), { QStringLiteral("*.mrpack") },
                     [this](const QString &p) { installFile(p); },
                     [this] { emit message(tr("The system file picker isn't available (it needs xdg-desktop-portal). You can drop the file on this window instead."), true); });
}

void Packs::openArchive(const JobPtr &j)
{
    step(j, Got, Downloaded, 0, tr("Reading the modpack"));
    QPointer<Packs> self(this);
    QThreadPool::globalInstance()->start([self, j] {
        const QString name = QStringLiteral("modrinth.index.json");
        const QJsonObject index = QJsonDocument::fromJson(Util::readZip(j->archive, { name }).value(name)).object();
        QMetaObject::invokeMethod(qApp, [self, j, index] { if (self && !*j->stop) self->gotIndex(j, index); }, Qt::QueuedConnection);
    });
}

static std::pair<QString, QString> packLoader(const QJsonObject &needs)
{
    for (const auto &[key, kind] : { std::pair{ "fabric-loader", "fabric" }, { "quilt-loader", "quilt" }, { "neoforge", "neoforge" }, { "forge", "forge" } })
        if (needs.contains(QLatin1String(key))) return { QLatin1String(kind), needs.value(QLatin1String(key)).toString() };
    return {};
}

QVector<FileTask> Packs::packFiles(const QJsonObject &index, const QString &root, QString *error)
{
    static const QSet<QString> hosts{ "cdn.modrinth.com", "github.com", "raw.githubusercontent.com", "gitlab.com" }; // the format's own list
    QVector<FileTask> tasks;
    for (const QJsonValue &v : index.value(QLatin1String("files")).toArray()) {
        const QJsonObject f = v.toObject();
        if (f.value(QLatin1String("env")).toObject().value(QLatin1String("client")).toString() == QLatin1String("unsupported")) continue; // for servers
        FileTask t;
        t.path = Util::safeJoin(root, f.value(QLatin1String("path")).toString());
        t.sha1 = f.value(QLatin1String("hashes")).toObject().value(QLatin1String("sha1")).toString().toLower();
        t.size = f.value(QLatin1String("fileSize")).toInteger(-1);
        for (const QJsonValue &u : f.value(QLatin1String("downloads")).toArray()) {
            const QUrl url(u.toString());
            if (url.scheme() != QLatin1String("https") || !hosts.contains(url.host())) continue;
            if (t.url.isEmpty()) t.url = url;
            else if (t.fallback.isEmpty()) t.fallback = url;
        }
        if (t.path.isEmpty() || t.url.isEmpty() || !Util::isSha1(t.sha1)) {
            *error = tr("The modpack lists a file that can't be used: %1").arg(f.value(QLatin1String("path")).toString());
            return {};
        }
        tasks << t;
    }
    return tasks;
}

void Packs::gotIndex(const JobPtr &j, const QJsonObject &index)
{
    const QJsonObject needs = index.value(QLatin1String("dependencies")).toObject();
    const QString game = needs.value(QLatin1String("minecraft")).toString();
    if (index.value(QLatin1String("formatVersion")).toInt() != 1 || game.isEmpty()) { fail(j, tr("This isn't a modpack Louhos can read.")); return; }
    const auto [loader, loaderVersion] = packLoader(needs);
    const Instance *have = m_store->find(j->id);
    if (!have) return;
    QString error;
    const QVector<FileTask> tasks = packFiles(index, have->gameDir(), &error);
    if (!error.isEmpty()) { fail(j, error); return; }
    m_loaders->resolve(loader, game, loaderVersion, this, [=, this](const QString &full) {
        if (*j->stop) return;
        const Instance *p = m_store->find(j->id);
        if (!p) return;
        Instance i = *p;
        i.version = game;
        i.loader = loader;
        i.loaderVersion = full;
        if (i.pack.isEmpty() && !index.value(QLatin1String("name")).toString().isEmpty()) i.name = index.value(QLatin1String("name")).toString().left(80);
        m_store->set(i);
        if (tasks.isEmpty()) { unpack(j); return; }
        // Not deleted here: this can still be inside the first downloader's own signal.
        if (j->dl) j->dl.release()->deleteLater();
        j->dl = std::make_unique<Downloader>(m_net);
        connect(j->dl.get(), &Downloader::failed, this, [this, j](const QString &m) { fail(j, m); });
        connect(j->dl.get(), &Downloader::finished, this, [this, j] { unpack(j); });
        connect(j->dl.get(), &Downloader::progress, this, [this, j](qint64 d, qint64 n) {
            step(j, Got, Downloaded, n > 0 ? double(d) / double(n) : 0, tr("Downloading %1 of %2").arg(Util::bytes(d), Util::bytes(n)));
        });
        j->dl->start(tasks);
    });
}

void Packs::unpack(const JobPtr &j)
{
    const Instance *i = m_store->find(j->id);
    if (!i) return;
    step(j, Downloaded, 1, 0, tr("Unpacking"));
    QPointer<Packs> self(this);
    QThreadPool::globalInstance()->start([self, j, root = i->gameDir()] {
        QString error;
        double shown = 0;
        for (const QString &part : { QStringLiteral("overrides/"), QStringLiteral("client-overrides/") }) // the second goes on top
            if (error.isEmpty())
                error = Util::extractZip(j->archive, [&](const QString &name) { return name.startsWith(part) ? Util::safeJoin(root, name.mid(part.size())) : QString(); }, [&](double p) {
                    if (p - shown < 0.02) return;
                    shown = p;
                    QMetaObject::invokeMethod(qApp, [self, j, p] { if (self && !*j->stop) self->step(j, Downloaded, 1, p, tr("Unpacking")); }, Qt::QueuedConnection);
                });
        QMetaObject::invokeMethod(qApp, [self, j, error] {
            if (!self || *j->stop) return;
            if (error.isEmpty()) self->done(j);
            else self->fail(j, tr("The modpack couldn't be unpacked: %1").arg(error));
        }, Qt::QueuedConnection);
    });
}

void Packs::clean(const JobPtr &j)
{
    *j->stop = true;
    if (j->dl) j->dl.release()->deleteLater();
    if (j->temporary) QFile::remove(j->archive);
    if (!j->staging.isEmpty()) QDir(j->staging).removeRecursively();
    m_jobs.remove(j->id);
}

void Packs::fail(const JobPtr &j, const QString &why)
{
    const Instance *i = m_store->find(j->id);
    const QString name = i ? i->name : QString();
    const bool updating = !j->staging.isEmpty();
    clean(j);
    if (updating) {
        m_store->setState(j->id, QStringLiteral("idle"));
        emit message(tr("%1 wasn't updated. %2").arg(name, why), true);
        return;
    }
    m_store->discard(j->id);
    emit message(tr("%1 wasn't added. %2").arg(name, why), true);
}

void Packs::done(const JobPtr &j)
{
    clean(j);
    m_store->finish(j->id);
    if (const Instance *i = m_store->find(j->id)) emit message(tr("%1 is ready to play.").arg(i->name), false);
}

bool Packs::cancel(const QString &id)
{
    const JobPtr j = m_jobs.value(id);
    if (!j) return false;
    if (!j->staging.isEmpty()) { // an update: the instance stays as it was
        if (j->dl) j->dl->cancel();
        clean(j);
        m_store->setState(id, QStringLiteral("idle"));
        return true;
    }
    if (j->dl) j->dl->cancel();
    clean(j);
    m_store->discard(id); // a copy still running notices stop, and cleans up after itself
    return true;
}

// ---- Pictures

void Packs::getPicture(const QString &instance, const QString &url)
{
    if (QUrl(url).scheme() != QLatin1String("https")) return;
    QNetworkReply *r = m_net->get(Util::request(QUrl(url)));
    connect(r, &QNetworkReply::finished, this, [this, r, instance] {
        r->deleteLater();
        const Instance *i = m_store->find(instance);
        if (i && !i->pictureSet && r->error() == QNetworkReply::NoError) m_store->setPicture(instance, r->readAll());
    });
}

void Packs::fetchPictures()
{
    QHash<QString, QStringList> want; // project -> instances
    for (const QString &id : m_store->ids())
        if (const Instance *i = m_store->find(id); i && !i->pack.isEmpty() && !i->pictureSet) want[i->pack] << id;
    if (want.isEmpty()) return;
    const QByteArray ids = QJsonDocument(QJsonArray::fromStringList(want.keys())).toJson(QJsonDocument::Compact).toPercentEncoding();
    QNetworkReply *r = m_net->get(Util::request(QUrl(QStringLiteral("https://api.modrinth.com/v2/projects?ids=") + QString::fromLatin1(ids))));
    connect(r, &QNetworkReply::finished, this, [this, r, want] {
        r->deleteLater();
        for (const QJsonValue &v : QJsonDocument::fromJson(r->readAll()).array())
            for (const QString &i : want.value(v.toObject().value(QLatin1String("id")).toString()))
                getPicture(i, v.toObject().value(QLatin1String("icon_url")).toString());
    });
}

// ---- Updating a modpack

void Packs::check(const QString &id)
{
    const Instance *i = m_store->find(id);
    if (!i || i->pack.isEmpty() || m_checked.contains(id)) return;
    m_checked.insert(id);
    QNetworkReply *r = m_net->get(Util::request(QUrl(QStringLiteral("https://api.modrinth.com/v2/project/%1/version?include_changelog=false").arg(i->pack))));
    connect(r, &QNetworkReply::finished, this, [this, r, id] {
        r->deleteLater();
        const Instance *i = m_store->find(id);
        if (r->error() != QNetworkReply::NoError) m_checked.remove(id); // another time
        if (!i || r->error() != QNetworkReply::NoError) return;
        const QJsonArray all = QJsonDocument::fromJson(r->readAll()).array();
        QString have;
        QJsonArray stable;
        for (const QJsonValue &v : all) {
            if (v.toObject().value(QLatin1String("id")).toString() == i->packVersion) have = v.toObject().value(QLatin1String("date_published")).toString();
            if (v.toObject().value(QLatin1String("version_type")).toString() == QLatin1String("release")) stable << v;
        }
        const QJsonObject best = Modrinth::newest(stable);
        m_newer.remove(id);
        if (!best.isEmpty() && best.value(QLatin1String("id")).toString() != i->packVersion && best.value(QLatin1String("date_published")).toString() > have)
            m_newer.insert(id, { { "id", best.value(QLatin1String("id")).toString() }, { "name", best.value(QLatin1String("version_number")).toString() } });
        emit newerChanged(id);
    });
}

void Packs::update(const QString &id, const QString &version)
{
    const Instance *i = m_store->find(id);
    if (!i || i->pack.isEmpty() || version == i->packVersion) return;
    if (i->state != QLatin1String("idle")) { emit message(tr("Close %1 first.").arg(i->name), true); return; }
    m_worlds->backupAll(id, tr("modpack update"), [this, id, version](bool ok) {
        const Instance *i = m_store->find(id);
        if (!ok || !i || i->state != QLatin1String("idle")) return;
        auto j = std::make_shared<Job>();
        j->id = id;
        j->version = version;
        j->staging = Util::path(QStringLiteral("instances/%1/.staging-pack").arg(id));
        QDir(j->staging).removeRecursively();
        m_jobs.insert(id, j);
        startUpdate(j);
    });
}

// Both the version it has and the new one are fetched: the difference between them is what the
// modpack changed, and everything else in the folder is the player's.
void Packs::startUpdate(const JobPtr &j)
{
    step(j, 0, Got, 0, tr("Getting the modpack"));
    const QString old = m_store->find(j->id)->packVersion;
    const QByteArray ids = QJsonDocument(QJsonArray{ old, j->version }).toJson(QJsonDocument::Compact).toPercentEncoding();
    QNetworkReply *r = m_net->get(Util::request(QUrl(QStringLiteral("https://api.modrinth.com/v2/versions?ids=") + QString::fromLatin1(ids))));
    connect(r, &QNetworkReply::finished, this, [this, r, j, old] {
        r->deleteLater();
        if (*j->stop) return;
        if (r->error() != QNetworkReply::NoError) { fail(j, tr("Couldn't reach Modrinth: %1").arg(r->errorString())); return; }
        QVector<FileTask> tasks;
        for (const QJsonValue &v : QJsonDocument::fromJson(r->readAll()).array()) {
            const QJsonObject f = Modrinth::mainFile(v.toObject());
            const bool isOld = v.toObject().value(QLatin1String("id")).toString() == old;
            FileTask t;
            t.url = QUrl(f.value(QLatin1String("url")).toString());
            t.sha1 = f.value(QLatin1String("hashes")).toObject().value(QLatin1String("sha1")).toString().toLower();
            t.size = f.value(QLatin1String("size")).toInteger(-1);
            t.path = j->staging + (isOld ? QStringLiteral("/old.mrpack") : QStringLiteral("/new.mrpack"));
            if (t.url.scheme() == QLatin1String("https") && Util::isSha1(t.sha1)) tasks << t;
        }
        if (tasks.size() != 2) { fail(j, tr("Modrinth doesn't have the version it's on any more, so it can't tell what changed. Install the new one as another instance.")); return; }
        j->dl = std::make_unique<Downloader>(m_net);
        connect(j->dl.get(), &Downloader::failed, this, [this, j](const QString &m) { fail(j, m); });
        connect(j->dl.get(), &Downloader::finished, this, [this, j] { planUpdate(j); });
        j->dl->start(tasks);
    });
}

void Packs::planUpdate(const JobPtr &j)
{
    step(j, Got, Downloaded, 0, tr("Comparing the versions"));
    QPointer<Packs> self(this);
    const QString game = m_store->find(j->id)->gameDir();
    QThreadPool::globalInstance()->start([self, j, game] {
        const QString name = QStringLiteral("modrinth.index.json");
        auto read = [&](const char *f) { return QJsonDocument::fromJson(Util::readZip(j->staging + QLatin1String(f), { name }).value(name)).object(); };
        const QJsonObject before = read("/old.mrpack"), after = read("/new.mrpack");
        QString error;
        // Unpacked side by side, to compare with what's in the instance.
        for (const char *which : { "old", "new" })
            for (const QString &part : { QStringLiteral("overrides/"), QStringLiteral("client-overrides/") })
                if (error.isEmpty())
                    error = Util::extractZip(j->staging + u'/' + QLatin1String(which) + QStringLiteral(".mrpack"), [&](const QString &n) {
                        return n.startsWith(part) ? Util::safeJoin(j->staging + u'/' + QLatin1String(which), n.mid(part.size())) : QString();
                    });
        QVector<FileTask> tasks;
        if (error.isEmpty()) tasks = packFiles(after, j->staging + QStringLiteral("/files"), &error);
        // Already there, as it is or switched off: nothing to fetch.
        QVector<FileTask> need;
        for (const FileTask &t : std::as_const(tasks)) {
            const QString at = game + u'/' + QDir(j->staging + QStringLiteral("/files")).relativeFilePath(t.path);
            if (Util::sha1OfFile(at) != t.sha1 && Util::sha1OfFile(at + QStringLiteral(".disabled")) != t.sha1) need << t;
        }
        QMetaObject::invokeMethod(qApp, [self, j, before, after, need, error] {
            if (!self || *j->stop) return;
            const QJsonObject deps = after.value(QLatin1String("dependencies")).toObject();
            const QString version = deps.value(QLatin1String("minecraft")).toString();
            if (!error.isEmpty() || version.isEmpty() || after.value(QLatin1String("formatVersion")).toInt() != 1) {
                self->fail(j, error.isEmpty() ? tr("This isn't a modpack Louhos can read.") : error);
                return;
            }
            const auto [loader, loaderVersion] = packLoader(deps);
            self->m_loaders->resolve(loader, version, loaderVersion, self, [self, j, before, after, need, version, loader = loader](const QString &full) {
                const Instance *i = self->m_store->find(j->id);
                if (*j->stop || !i) return;
                Instance to = *i;
                to.version = version;
                to.loader = loader;
                to.loaderVersion = full;
                if (need.isEmpty()) { self->applyUpdate(j, to, before, after); return; }
                j->dl.release()->deleteLater(); // may be inside its own signal
                j->dl = std::make_unique<Downloader>(self->m_net);
                connect(j->dl.get(), &Downloader::failed, self, [self, j](const QString &m) { self->fail(j, m); });
                connect(j->dl.get(), &Downloader::finished, self, [self, j, to, before, after] { self->applyUpdate(j, to, before, after); });
                connect(j->dl.get(), &Downloader::progress, self, [self, j](qint64 d, qint64 n) {
                    self->step(j, Got, Downloaded, n > 0 ? double(d) / double(n) : 0, tr("Downloading %1 of %2").arg(Util::bytes(d), Util::bytes(n)));
                });
                j->dl->start(need);
            });
        }, Qt::QueuedConnection);
    });
}

static QHash<QString, QString> hashes(const QString &root)
{
    QHash<QString, QString> out;
    QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) { const QString f = it.next(); out.insert(QDir(root).relativeFilePath(f), Util::sha1OfFile(f)); }
    return out;
}

static QString projectOf(const QUrl &u) // https://cdn.modrinth.com/data/<project>/versions/...
{
    return u.host() == QLatin1String("cdn.modrinth.com") && u.path().startsWith(QLatin1String("/data/")) ? u.path().section(u'/', 2, 2) : QString();
}

void Packs::applyUpdate(const JobPtr &j, const Instance &to, const QJsonObject &oldIndex, const QJsonObject &newIndex)
{
    step(j, Downloaded, 1, 0, tr("Putting it in place"));
    // From here on it's quick, and stopping halfway would leave a mix. So it can't be cancelled.
    m_jobs.remove(j->id);
    QPointer<Packs> self(this);
    QThreadPool::globalInstance()->start([self, j, to, oldIndex, newIndex, game = to.gameDir(), id = to.id] {
        const QString off = QStringLiteral(".disabled"), files = j->staging + QStringLiteral("/files");
        QString ignored, wrong;
        QHash<QString, QString> before, after;
        QHash<QString, QString> project;
        for (const FileTask &t : packFiles(oldIndex, files, &ignored)) before.insert(QDir(files).relativeFilePath(t.path), t.sha1);
        for (const FileTask &t : packFiles(newIndex, files, &ignored)) {
            const QString rel = QDir(files).relativeFilePath(t.path);
            after.insert(rel, t.sha1);
            project.insert(rel, projectOf(t.url));
        }
        History::take(id, tr("Before updating the modpack"));
        QJsonObject idx = Content::readIndex(id);
        QSet<QString> switchedOff; // projects
        auto drop = [&](const QString &rel) {
            for (const QString &p : { game + u'/' + rel, game + u'/' + rel + off }) {
                if (!QFileInfo::exists(p)) continue;
                const QString pid = idx.value(rel).toObject().value(QLatin1String("project")).toString();
                if (p.endsWith(off) && !pid.isEmpty()) switchedOff.insert(pid);
                Util::trash(p);
            }
            idx.remove(rel);
        };
        // Gone from the pack, or replaced: only if it's still the pack's own file.
        for (auto it = before.begin(); it != before.end(); ++it) {
            if (after.value(it.key()) == it.value()) continue;
            const QString p = game + u'/' + it.key();
            if (Util::sha1OfFile(p) == it.value() || Util::sha1OfFile(p + off) == it.value()) drop(it.key());
        }
        for (auto it = after.begin(); it != after.end(); ++it) {
            const QString staged = files + u'/' + it.key(), p = game + u'/' + it.key(), pid = project.value(it.key());
            // Another version of the same mod, updated by hand meanwhile: there can be only one.
            if (!pid.isEmpty())
                for (const QString &k : idx.keys())
                    if (k != it.key() && idx.value(k).toObject().value(QLatin1String("project")).toString() == pid) drop(k);
            if (!QFileInfo::exists(staged)) continue; // it was there already
            if (QFileInfo::exists(p) || QFileInfo::exists(p + off)) drop(it.key());
            QDir().mkpath(QFileInfo(p).path());
            if (!QFile::rename(staged, switchedOff.contains(pid) ? p + off : p) && wrong.isEmpty()) wrong = it.key();
        }
        // Settings and the like. What the player changed or deleted stays that way.
        int kept = 0;
        const QHash<QString, QString> oldOver = hashes(j->staging + QStringLiteral("/old")), newOver = hashes(j->staging + QStringLiteral("/new"));
        for (auto it = newOver.begin(); it != newOver.end(); ++it) {
            if (oldOver.value(it.key()) == it.value()) continue; // the pack didn't change it
            const QString p = game + u'/' + it.key();
            const bool exists = QFileInfo::exists(p);
            if (exists ? Util::sha1OfFile(p) != oldOver.value(it.key()) : oldOver.contains(it.key())) { kept += exists && Util::sha1OfFile(p) != it.value(); continue; }
            QDir().mkpath(QFileInfo(p).path());
            if (exists) QFile::remove(p);
            if (!QFile::rename(j->staging + QStringLiteral("/new/") + it.key(), p) && wrong.isEmpty()) wrong = it.key();
        }
        for (auto it = oldOver.begin(); it != oldOver.end(); ++it)
            if (!newOver.contains(it.key()) && Util::sha1OfFile(game + u'/' + it.key()) == it.value()) Util::trash(game + u'/' + it.key());
        Util::writeJson(Content::indexFile(id), idx);
        QMetaObject::invokeMethod(qApp, [self, j, to, kept, wrong] {
            if (!self) return;
            self->clean(j);
            self->m_store->update(j->id, { { "version", to.version }, { "type", QStringLiteral("release") }, { "loader", to.loader },
                                           { "loaderVersion", to.loaderVersion }, { "packVersion", j->version } });
            self->m_store->setState(j->id, QStringLiteral("idle"));
            self->m_newer.remove(j->id);
            self->m_checked.remove(j->id);
            emit self->newerChanged(j->id);
            if (!wrong.isEmpty()) emit self->message(tr("%1 is updated, but %2 couldn't be written.").arg(to.name, wrong), true);
            else emit self->message(kept == 0 ? tr("%1 is updated.").arg(to.name) : kept == 1 ? tr("%1 is updated. A settings file you had changed was kept.").arg(to.name)
                                                                             : tr("%1 is updated. %2 settings files you had changed were kept.").arg(to.name).arg(kept), false);
        }, Qt::QueuedConnection);
    });
}

// ---- Other launchers

void Packs::readVersionId(const QString &id, Instance &i)
{
    static const QRegularExpression fabric(QStringLiteral("^(fabric|quilt)-loader-([^-]+(?:-beta[^-]*)?)-(.+)$")),
        neo(QStringLiteral("^neoforge-(.+)$")), forge(QStringLiteral("^(.+?)-[Ff]orge-?(.+)$"));
    if (const auto m = fabric.match(id); m.hasMatch()) {
        i.loader = m.captured(1);
        i.loaderVersion = m.captured(2);
        i.version = m.captured(3);
    } else if (const auto n = neo.match(id); n.hasMatch() && !LoaderList::neoForgeGame(n.captured(1)).isEmpty()) {
        i.loader = QStringLiteral("neoforge");
        i.loaderVersion = n.captured(1);
        i.version = LoaderList::neoForgeGame(i.loaderVersion);
    } else if (const auto f = forge.match(id); f.hasMatch()) {
        i.loader = QStringLiteral("forge");
        i.version = f.captured(1);
        i.loaderVersion = f.captured(2);
        if (i.loaderVersion.startsWith(i.version + u'-')) i.loaderVersion.remove(0, i.version.size() + 1);
    } else {
        i.version = id;
    }
}

// key=value lines, the way Prism and MultiMC write them. QSettings would trip over their quoting.
static QHash<QString, QString> readCfg(const QString &path)
{
    QHash<QString, QString> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    for (const QString &line : QString::fromUtf8(f.readAll()).split(u'\n')) {
        const qsizetype eq = line.indexOf(u'=');
        if (eq < 1) continue;
        QString v = line.mid(eq + 1).trimmed();
        if (v.size() > 1 && v.startsWith(u'"') && v.endsWith(u'"')) v = v.mid(1, v.size() - 2);
        for (qsizetype i = 0; (i = v.indexOf(u'\\', i)) >= 0; ++i) v.remove(i, 1); // \\ and \"
        out.insert(line.left(eq).trimmed(), v);
    }
    return out;
}

static bool prism(const QString &dir, Packs::Found &out)
{
    const QJsonArray parts = Util::readJson(dir + QStringLiteral("/mmc-pack.json")).value(QLatin1String("components")).toArray();
    if (parts.isEmpty()) return false;
    const auto cfg = readCfg(dir + QStringLiteral("/instance.cfg"));
    out.instance = fresh(cfg.value(QStringLiteral("name"), QFileInfo(dir).fileName()));
    Instance &i = out.instance;
    static const QHash<QString, QString> loaders{ { "net.fabricmc.fabric-loader", "fabric" }, { "org.quiltmc.quilt-loader", "quilt" },
                                                  { "net.neoforged", "neoforge" }, { "net.minecraftforge", "forge" } };
    for (const QJsonValue &v : parts) {
        const QJsonObject c = v.toObject();
        const QString uid = c.value(QLatin1String("uid")).toString(), version = c.value(QLatin1String("version")).toString(c.value(QLatin1String("cachedVersion")).toString());
        if (c.value(QLatin1String("disabled")).toBool()) continue;
        if (uid == QLatin1String("net.minecraft")) i.version = version;
        else if (loaders.contains(uid)) { i.loader = loaders.value(uid); i.loaderVersion = version; }
        else if (uid == QLatin1String("com.mumfrey.liteloader")) out.note = Packs::tr("LiteLoader isn't supported and is left out.");
    }
    // The same rule as theirs.
    const bool dotted = QFileInfo(dir + QStringLiteral("/.minecraft")).isDir() && !QFileInfo::exists(dir + QStringLiteral("/minecraft"));
    out.folder = dir + (dotted ? QStringLiteral("/.minecraft") : QStringLiteral("/minecraft"));
    auto on = [&cfg](const char *k) { return cfg.value(QLatin1String(k)) == QLatin1String("true"); };
    if (on("OverrideMemory")) i.memoryMb = cfg.value(QStringLiteral("MaxMemAlloc")).toInt();
    if (on("OverrideJavaArgs")) i.javaArgs = cfg.value(QStringLiteral("JvmArgs"));
    if (on("OverrideCommands")) i.wrapper = cfg.value(QStringLiteral("WrapperCommand"));
    if (on("OverridePerformance")) {
        i.gameMode = on("EnableFeralGamemode") ? QStringLiteral("on") : QStringLiteral("off");
        i.mangoHud = on("EnableMangoHud") ? QStringLiteral("on") : QStringLiteral("off");
    }
    if (on("OverrideWindow")) { i.width = cfg.value(QStringLiteral("MinecraftWinWidth")).toInt(); i.height = cfg.value(QStringLiteral("MinecraftWinHeight")).toInt(); }
    i.playSeconds = cfg.value(QStringLiteral("totalTimePlayed")).toLongLong();
    if (on("ManagedPack") && cfg.value(QStringLiteral("ManagedPackType")) == QLatin1String("modrinth")) {
        i.pack = cfg.value(QStringLiteral("ManagedPackID"));
        i.packVersion = cfg.value(QStringLiteral("ManagedPackVersionID"));
    }
    out.picture = cfg.value(QStringLiteral("iconKey")); // turned into a file by whoever knows the launcher's folder
    if (const qint64 t = cfg.value(QStringLiteral("lastLaunchTime")).toLongLong()) i.lastPlayed = QDateTime::fromMSecsSinceEpoch(t).toUTC();
    return !i.version.isEmpty() && QFileInfo(out.folder).isDir();
}

static void official(const QString &dir, const VersionList *versions, QVector<Packs::Found> &out)
{
    const QJsonObject profiles = Util::readJson(dir + QStringLiteral("/launcher_profiles.json")).value(QLatin1String("profiles")).toObject();
    for (const QJsonValue &v : profiles) {
        const QJsonObject p = v.toObject();
        const QString type = p.value(QLatin1String("type")).toString(), last = p.value(QLatin1String("lastVersionId")).toString();
        const bool snapshot = last == QLatin1String("latest-snapshot");
        const QDateTime used = QDateTime::fromString(p.value(QLatin1String("lastUsed")).toString(), Qt::ISODate);
        if (snapshot && (!used.isValid() || used.date().year() < 2000)) continue; // there by default, never played
        Packs::Found f;
        f.launcher = QStringLiteral("Minecraft Launcher");
        f.official = true;
        QString name = p.value(QLatin1String("name")).toString();
        if (name.isEmpty()) name = snapshot ? Packs::tr("Latest snapshot") : last == QLatin1String("latest-release") ? Packs::tr("Latest release") : last;
        f.instance = fresh(name.left(80));
        QString id = last;
        if (snapshot || last == QLatin1String("latest-release")) id = versions ? versions->latest(snapshot) : QString();
        Packs::readVersionId(id, f.instance);
        if (f.instance.loader.isEmpty()) {
            // Something else on top of Minecraft (OptiFine and the like): its file says of which version.
            const QString base = Util::readJson(dir + QStringLiteral("/versions/%1/%1.json").arg(id)).value(QLatin1String("inheritsFrom")).toString();
            if (!base.isEmpty()) { f.instance.version = base; f.note = Packs::tr("%1 isn't supported, so this becomes plain Minecraft.").arg(id); }
        }
        f.folder = p.value(QLatin1String("gameDir")).toString(dir);
        f.instance.javaArgs = p.value(QLatin1String("javaArgs")).toString();
        // Louhos sets this itself; two of them would be confusing.
        static const QRegularExpression xmx(QStringLiteral("-Xmx(\\d+)([GgMm])\\s*"));
        if (const auto m = xmx.match(f.instance.javaArgs); m.hasMatch()) {
            f.instance.memoryMb = m.captured(1).toInt() * (m.captured(2).toLower() == QLatin1String("g") ? 1024 : 1);
            f.instance.javaArgs.remove(m.capturedStart(), m.capturedLength());
        }
        const QJsonObject size = p.value(QLatin1String("resolution")).toObject();
        f.instance.width = size.value(QLatin1String("width")).toInt();
        f.instance.height = size.value(QLatin1String("height")).toInt();
        if (used.isValid() && used.date().year() >= 2000) f.instance.lastPlayed = used;
        if (!f.instance.version.isEmpty() && QFileInfo(f.folder).isDir()) out << f;
    }
}

// Prism keeps pictures by name in one folder. Its built-in ones aren't files, and stay behind.
static void findPicture(Packs::Found &f, const QString &launcher)
{
    const QString key = f.picture;
    f.picture.clear();
    if (key.isEmpty() || key == QLatin1String("default") || key.contains(u'/')) return;
    for (const char *ext : { "", ".png", ".webp", ".svg", ".jpg", ".jpeg", ".gif", ".ico" }) {
        const QString p = launcher + QStringLiteral("/icons/") + key + QLatin1String(ext);
        if (QFileInfo(p).isFile()) { f.picture = p; return; }
    }
}

QVector<Packs::Found> Packs::readFolder(const QString &folder, const VersionList *versions)
{
    QVector<Found> out;
    if (QFileInfo::exists(folder + QStringLiteral("/launcher_profiles.json"))) { official(folder, versions, out); return out; }
    Found one;
    one.launcher = QStringLiteral("Prism Launcher");
    if (prism(folder, one)) { findPicture(one, QDir::cleanPath(folder + QStringLiteral("/../.."))); return { one }; }
    // The launcher's own folder, or the one its instances are in (which can be moved).
    QString inst = folder;
    const QString launcher = QFileInfo(folder + QStringLiteral("/icons")).isDir() ? folder : QDir::cleanPath(folder + QStringLiteral("/.."));
    for (const char *cfg : { "prismlauncher.cfg", "multimc.cfg", "polymc.cfg" }) {
        if (!QFileInfo::exists(folder + u'/' + QLatin1String(cfg))) continue;
        const QString d = readCfg(folder + u'/' + QLatin1String(cfg)).value(QStringLiteral("InstanceDir"), QStringLiteral("instances"));
        inst = QDir(folder).absoluteFilePath(d);
        if (qstrcmp(cfg, "multimc.cfg") == 0) one.launcher = QStringLiteral("MultiMC");
        break;
    }
    if (inst == folder && QFileInfo(folder + QStringLiteral("/instances")).isDir()) inst += QStringLiteral("/instances");
    for (const QString &n : QDir(inst).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
        Found f;
        f.launcher = one.launcher;
        if (prism(inst + u'/' + n, f)) { findPicture(f, launcher); out << f; }
    }
    return out;
}

void Packs::scan()
{
    if (m_scanning) return;
    m_scanning = true;
    emit foundChanged();
    m_found = look();
    m_scanning = false;
    emit foundChanged();
}

QVector<Packs::Found> Packs::look() const
{
    const QString home = QDir::homePath(), data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QStringList places = QStringList{
        data + QStringLiteral("/PrismLauncher"), home + QStringLiteral("/.var/app/org.prismlauncher.PrismLauncher/data/PrismLauncher"),
        data + QStringLiteral("/multimc"), data + QStringLiteral("/PolyMC"), home + QStringLiteral("/.minecraft"),
        home + QStringLiteral("/.var/app/com.mojang.Minecraft/.minecraft"), home + QStringLiteral("/.var/app/com.mojang.Minecraft/data/minecraft") } + m_extra;
    // Small files only, but on this thread's version list, so it's done here.
    QVector<Found> out;
    QSet<QString> seen;
    for (const QString &p : places) {
        const QString real = QFileInfo(p).canonicalFilePath();
        if (real.isEmpty() || seen.contains(real)) continue;
        seen.insert(real);
        out += readFolder(real, m_list);
    }
    return out;
}

QHash<QString, QString> Packs::logsOf(const QStringList &instances) const
{
    QHash<QString, QString> out;
    const QVector<Found> all = look();
    for (const QString &id : instances) {
        const Instance *i = m_store->find(id);
        QStringList dirs;
        // The official launcher has one folder for everything, so its logs could be of any instance.
        for (const Found &f : all) if (i && !f.official && f.instance.name == i->name && QFileInfo(f.folder + QStringLiteral("/logs")).isDir()) dirs << f.folder + QStringLiteral("/logs");
        if (dirs.size() == 1) out.insert(id, dirs.first());
    }
    return out;
}

void Packs::pickFolder()
{
    FilePicker::open(tr("Another launcher's folder"), true, {}, {}, [this](const QString &p) {
        const int before = int(m_found.size());
        m_extra << p;
        scan();
        if (m_found.size() == before) {
            m_extra.removeLast();
            emit message(tr("No new instances in %1. Pick Prism's or MultiMC's folder, one of its instances, or a .minecraft folder.").arg(p), true);
        }
    }, [this] { emit message(tr("The system file picker isn't available (it needs xdg-desktop-portal)."), true); });
}

static QString foundKey(const Packs::Found &f) { return f.folder + u'|' + f.instance.name + u'|' + f.instance.version; }

QVariantList Packs::found() const
{
    QVariantList out;
    for (const Found &f : m_found) {
        QString line = QStringLiteral("Minecraft ") + f.instance.version;
        if (!f.instance.loader.isEmpty()) line += QStringLiteral(", %1 %2").arg(LoaderList::title(f.instance.loader), f.instance.loaderVersion);
        out << QVariantMap{ { "launcher", f.launcher }, { "name", f.instance.name }, { "line", line }, { "note", f.note }, { "folder", f.folder },
                            { "icon", f.instance.icon }, { "colour", f.instance.colour }, { "picture", f.picture }, { "imported", m_imported.contains(foundKey(f)) }, { "instance", m_imported.value(foundKey(f)) } };
    }
    return out;
}

// On btrfs and XFS a copy shares its data with the original until one of them changes.
static bool copyFile(const QString &from, const QString &to)
{
    const int in = ::open(QFile::encodeName(from).constData(), O_RDONLY | O_CLOEXEC);
    const int out = in < 0 ? -1 : ::open(QFile::encodeName(to).constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    const bool cloned = out >= 0 && ::ioctl(out, FICLONE, in) == 0;
    if (out >= 0) ::close(out);
    if (in >= 0) ::close(in);
    if (cloned) {
        QFile f(to);
        f.setPermissions(QFile::permissions(from) | QFile::WriteOwner);
    } else {
        if (out >= 0) QFile::remove(to);
        if (!QFile::copy(from, to)) return false;
        QFile::setPermissions(to, QFile::permissions(from) | QFile::WriteOwner);
    }
    // Worlds and screenshots are sorted by date.
    QFile f(to);
    if (f.open(QIODevice::ReadWrite)) f.setFileTime(QFileInfo(from).lastModified(), QFileDevice::FileModificationTime);
    return true;
}

QString Packs::copyTree(const QString &from, const QString &to, bool official, const std::shared_ptr<std::atomic<bool>> &stop,
                        const std::function<void(double)> &progress, const QStringList &without)
{
    // What belongs to the launcher itself, not to the game's folder.
    static const QSet<QString> theirs{ "assets", "libraries", "versions", "bin", "runtime", "natives", "webcache", "webcache2", "logs", "crash-reports",
                                       "treatment_tags.json", "clientId.txt", "updateLog.txt" };
    struct Entry { QString from, to; qint64 size; };
    QVector<Entry> files;
    QStringList dirs;
    qint64 total = 0;
    QSet<QString> open; // folders on the way down, so a link that leads back up doesn't go on for ever
    std::function<void(const QString &, const QString &, bool)> walk = [&](const QString &f, const QString &t, bool top) {
        const QString real = QFileInfo(f).canonicalFilePath();
        if (real.isEmpty() || open.contains(real) || *stop) return;
        open.insert(real);
        dirs << t;
        for (const QFileInfo &e : QDir(f).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot)) {
            const QString n = e.fileName();
            if (top && (without.contains(n) || n == QLatin1String("logs") || (official && (theirs.contains(n) || n.startsWith(QLatin1String("launcher")))))) continue;
            // Links are followed: the copy shouldn't share a world with the original.
            if (e.isDir()) walk(e.filePath(), t + u'/' + n, false);
            else if (e.isFile()) { files << Entry{ e.filePath(), t + u'/' + n, e.size() }; total += e.size(); }
        }
        open.remove(real);
    };
    walk(from, to, true);
    for (const QString &d : std::as_const(dirs))
        if (!*stop) QDir().mkpath(d);
    qint64 done = 0;
    for (const Entry &e : std::as_const(files)) {
        if (*stop) return QStringLiteral("stopped");
        if (!copyFile(e.from, e.to)) return Packs::tr("couldn't copy %1").arg(e.from);
        done += e.size;
        progress(total > 0 ? double(done) / double(total) : 1);
    }
    return *stop ? QStringLiteral("stopped") : QString();
}

void Packs::import(int row)
{
    if (row < 0 || row >= m_found.size()) return;
    const Found f = m_found.at(row);
    const JobPtr j = begin(f.instance);
    if (!j) return;
    m_imported.insert(foundKey(f), j->id);
    emit foundChanged();
    m_store->setState(j->id, QStringLiteral("preparing"), 0, tr("Copying"));
    if (QFile pic(f.picture); !f.picture.isEmpty() && pic.open(QIODevice::ReadOnly)) m_store->setPicture(j->id, pic.read(32 * 1024 * 1024));
    const Instance *made = m_store->find(j->id);
    QPointer<Packs> self(this);
    auto back = [this, key = foundKey(f)] { m_imported.remove(key); emit foundChanged(); };
    m_loaders->resolve(f.instance.loader, f.instance.version, f.instance.loaderVersion, this, [this, self, j, f, back, to = made->gameDir()](const QString &full) {
        if (*j->stop) { back(); return; }
        if (const Instance *p = m_store->find(j->id); p && !full.isEmpty()) {
            Instance i = *p;
            i.loaderVersion = full;
            m_store->set(i);
        }
    QThreadPool::globalInstance()->start([self, j, f, back, to] {
        double shown = -1;
        const QString error = copyTree(f.folder, to, f.official, j->stop, [&](double p) {
            if (p - shown < 0.01 && p < 1) return;
            shown = p;
            QMetaObject::invokeMethod(qApp, [self, j, p] {
                if (self && !*j->stop) self->m_store->setState(j->id, QStringLiteral("preparing"), p, tr("Copying, %1%").arg(int(p * 100)));
            }, Qt::QueuedConnection);
        });
        if (*j->stop) QDir(QFileInfo(to).path()).removeRecursively(); // cancelled while a file was on its way
        QMetaObject::invokeMethod(qApp, [self, j, error, back] {
            if (!self) return;
            if (*j->stop) { back(); return; }
            if (error.isEmpty()) self->done(j);
            else { back(); self->fail(j, error); }
        }, Qt::QueuedConnection);
    });
    });
}

void Packs::copy(const QString &id, const QString &name, bool worlds, bool shots)
{
    const Instance *from = m_store->find(id);
    if (!from) return;
    if (from->state != QLatin1String("idle")) { emit message(tr("Close %1 first.").arg(from->name), true); return; }
    Instance i = *from;
    const QString game = from->gameDir(), picture = from->picturePath();
    i.id.clear();
    i.name = name.trimmed().isEmpty() ? tr("%1 (copy)").arg(from->name) : name.trimmed();
    i.created = {};
    i.lastPlayed = {};
    i.playSeconds = 0;
    i.picture.clear(); // once it's there
    const JobPtr j = begin(i);
    if (!j) return;
    // So it isn't started, and its worlds written to, in the meantime.
    m_store->setState(id, QStringLiteral("preparing"), -1, tr("Being copied"));
    QStringList without{ QStringLiteral("crash-reports") };
    if (!worlds) without << QStringLiteral("saves");
    if (!shots) without << QStringLiteral("screenshots");
    QPointer<Packs> self(this);
    QThreadPool::globalInstance()->start([self, j, id, game, picture, without] {
        const QString to = Util::path(QStringLiteral("instances/%1").arg(j->id)), root = Util::path(QStringLiteral("instances/%1").arg(id));
        double shown = -1;
        const QString error = copyTree(game, to + QStringLiteral("/minecraft"), false, j->stop, [&](double p) {
            if (p - shown < 0.01 && p < 1) return;
            shown = p;
            QMetaObject::invokeMethod(qApp, [self, j, p] {
                if (self && !*j->stop) self->m_store->setState(j->id, QStringLiteral("preparing"), p, tr("Copying, %1%").arg(int(p * 100)));
            }, Qt::QueuedConnection);
        }, without);
        if (*j->stop) QDir(to).removeRecursively(); // cancelled while a file was on its way
        else for (const QString &f : { root + QStringLiteral("/content.json"), root + QStringLiteral("/sets.json") })
            if (QFileInfo::exists(f)) QFile::copy(f, to + u'/' + QFileInfo(f).fileName());
        QMetaObject::invokeMethod(qApp, [self, j, id, error, picture] {
            if (!self) return;
            self->m_store->setState(id, QStringLiteral("idle"));
            if (*j->stop) return;
            if (!error.isEmpty()) { self->fail(j, error); return; }
            if (QFile f(picture); !picture.isEmpty() && f.open(QIODevice::ReadOnly)) self->m_store->setPicture(j->id, f.readAll());
            const Instance *i = self->m_store->find(j->id);
            const QString name = i ? i->name : QString();
            self->clean(j);
            self->m_store->finish(j->id);
            emit self->message(tr("%1 is ready.").arg(name), false);
        }, Qt::QueuedConnection);
    });
}
