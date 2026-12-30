#include "packs.h"
#include "filepicker.h"
#include "loaders.h"
#include "modrinth.h"
#include "versions.h"

#include <QCoreApplication>
#include <QDir>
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

Packs::Packs(QNetworkAccessManager *net, InstanceStore *store, LoaderList *loaders, VersionList *versions, QObject *parent)
    : QObject(parent), m_net(net), m_store(store), m_loaders(loaders), m_list(versions) {}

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

void Packs::install(const QString &project, const QString &title, const QString &version)
{
    Instance i = fresh(title);
    i.pack = project;
    i.packVersion = version;
    const JobPtr j = begin(i);
    if (!j) return;
    m_store->setState(j->id, QStringLiteral("preparing"), -1, tr("Getting the modpack"));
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
            m_store->setState(j->id, QStringLiteral("preparing"), n > 0 ? double(d) / double(n) : -1, tr("Getting the modpack"));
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
    m_store->setState(j->id, QStringLiteral("preparing"), -1, tr("Reading the modpack"));
    QPointer<Packs> self(this);
    QThreadPool::globalInstance()->start([self, j] {
        const QString name = QStringLiteral("modrinth.index.json");
        const QJsonObject index = QJsonDocument::fromJson(Util::readZip(j->archive, { name }).value(name)).object();
        QMetaObject::invokeMethod(qApp, [self, j, index] { if (self && !*j->stop) self->gotIndex(j, index); }, Qt::QueuedConnection);
    });
}

void Packs::gotIndex(const JobPtr &j, const QJsonObject &index)
{
    const QJsonObject needs = index.value(QLatin1String("dependencies")).toObject();
    const QString game = needs.value(QLatin1String("minecraft")).toString();
    if (index.value(QLatin1String("formatVersion")).toInt() != 1 || game.isEmpty()) { fail(j, tr("This isn't a modpack Louhos can read.")); return; }
    QString loader, loaderVersion;
    for (const auto &[key, kind] : { std::pair{ "fabric-loader", "fabric" }, { "quilt-loader", "quilt" }, { "neoforge", "neoforge" }, { "forge", "forge" } })
        if (needs.contains(QLatin1String(key))) { loader = QLatin1String(kind); loaderVersion = needs.value(QLatin1String(key)).toString(); }

    const Instance *have = m_store->find(j->id);
    if (!have) return;
    const QString root = have->gameDir();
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
        if (t.path.isEmpty() || t.url.isEmpty() || !Util::isSha1(t.sha1)) { fail(j, tr("The modpack lists a file that can't be used: %1").arg(f.value(QLatin1String("path")).toString())); return; }
        tasks << t;
    }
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
            m_store->setState(j->id, QStringLiteral("preparing"), n > 0 ? double(d) / double(n) : -1, tr("Downloading %1 of %2").arg(Util::bytes(d), Util::bytes(n)));
        });
        j->dl->start(tasks);
    });
}

void Packs::unpack(const JobPtr &j)
{
    const Instance *i = m_store->find(j->id);
    if (!i) return;
    m_store->setState(j->id, QStringLiteral("preparing"), -1, tr("Unpacking"));
    QPointer<Packs> self(this);
    QThreadPool::globalInstance()->start([self, j, root = i->gameDir()] {
        QString error;
        for (const QString &part : { QStringLiteral("overrides/"), QStringLiteral("client-overrides/") }) // the second goes on top
            if (error.isEmpty())
                error = Util::extractZip(j->archive, [&](const QString &name) { return name.startsWith(part) ? Util::safeJoin(root, name.mid(part.size())) : QString(); });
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
    m_jobs.remove(j->id);
}

void Packs::fail(const JobPtr &j, const QString &why)
{
    const Instance *i = m_store->find(j->id);
    const QString name = i ? i->name : QString();
    clean(j);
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
    if (j->dl) j->dl->cancel();
    clean(j);
    m_store->discard(id); // a copy still running notices stop, and cleans up after itself
    return true;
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
    if (on("OverrideWindow")) { i.width = cfg.value(QStringLiteral("MinecraftWinWidth")).toInt(); i.height = cfg.value(QStringLiteral("MinecraftWinHeight")).toInt(); }
    i.playSeconds = cfg.value(QStringLiteral("totalTimePlayed")).toLongLong();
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

QVector<Packs::Found> Packs::readFolder(const QString &folder, const VersionList *versions)
{
    QVector<Found> out;
    if (QFileInfo::exists(folder + QStringLiteral("/launcher_profiles.json"))) { official(folder, versions, out); return out; }
    Found one;
    one.launcher = QStringLiteral("Prism Launcher");
    if (prism(folder, one)) return { one };
    // The launcher's own folder, or the one its instances are in (which can be moved).
    QString inst = folder;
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
        if (prism(inst + u'/' + n, f)) out << f;
    }
    return out;
}

void Packs::scan()
{
    if (m_scanning) return;
    m_scanning = true;
    emit foundChanged();
    const QString home = QDir::homePath(), data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QStringList places = QStringList{
        data + QStringLiteral("/PrismLauncher"), home + QStringLiteral("/.var/app/org.prismlauncher.PrismLauncher/data/PrismLauncher"),
        data + QStringLiteral("/multimc"), data + QStringLiteral("/PolyMC"), home + QStringLiteral("/.minecraft"),
        home + QStringLiteral("/.var/app/com.mojang.Minecraft/.minecraft"), home + QStringLiteral("/.var/app/com.mojang.Minecraft/data/minecraft") } + m_extra;
    // Small files only, but on this thread's version list, so it's done here.
    m_found.clear();
    QSet<QString> seen;
    for (const QString &p : places) {
        const QString real = QFileInfo(p).canonicalFilePath();
        if (real.isEmpty() || seen.contains(real)) continue;
        seen.insert(real);
        m_found += readFolder(real, m_list);
    }
    m_scanning = false;
    emit foundChanged();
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
                            { "icon", f.instance.icon }, { "colour", f.instance.colour }, { "imported", m_imported.contains(foundKey(f)) } };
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
                        const std::function<void(double)> &progress)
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
            if (top && (n == QLatin1String("logs") || (official && (theirs.contains(n) || n.startsWith(QLatin1String("launcher")))))) continue;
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
    m_imported.insert(foundKey(f));
    emit foundChanged();
    m_store->setState(j->id, QStringLiteral("preparing"), -1, tr("Copying"));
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
