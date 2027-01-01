#include "core.h"
#include "java.h"
#include "modclash.h"
#include "options.h"
#include "packorder.h"
#include "speed.h"
#include "crash.h"
#include "shared.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QPointer>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QThreadPool>
#include <QTimer>
#include <algorithm>
#include <csignal>
#include <tuple>
#include <unistd.h>

// Louhos' own app registration with Microsoft. Not a secret: desktop apps don't have one.
static const char ClientId[] = "70fbfa01-6e08-4e09-bda1-87feab3d8a0e";

Core *Core::self = nullptr;

Core::Core(QObject *parent)
    : QObject(parent), m_versions(&m_net), m_loaders(&m_net), m_history(&m_instances), m_modCheck(&m_net, &m_instances), m_modVersions(&m_net, &m_instances), m_packExport(&m_net, &m_instances), m_modSets(&m_instances), m_hunt(&m_instances), m_storage(&m_instances),
      m_content(&m_net, &m_instances), m_modrinth(&m_net, &m_instances, &m_content), m_worlds(&m_instances), m_packs(&m_net, &m_instances, &m_loaders, &m_versions, &m_worlds),
      m_accounts(&m_net, qEnvironmentVariable("LOUHOS_CLIENT_ID", QString::fromLatin1(ClientId))),
      m_servers(&m_instances), m_skins(&m_net, &m_accounts), m_materials(&m_instances), m_schematics(&m_instances), m_stats(&m_instances, &m_accounts)
{
    self = this;
    connect(&m_instances, &InstanceStore::failed, this, [this](const QString &m) { emit message(m, true, {}); });
    connect(&m_content, &Content::message, this, [this](const QString &t, bool e) { emit message(t, e, {}); });
    connect(&m_modrinth, &Modrinth::message, this, [this](const QString &t, bool e) { emit message(t, e, {}); });
    connect(&m_packs, &Packs::message, this, [this](const QString &t, bool e) { emit message(t, e, {}); });
    connect(&m_worlds, &Worlds::message, this, [this](const QString &t, bool e) { emit message(t, e, {}); });
    connect(&m_servers, &Servers::message, this, [this](const QString &t, bool e) { emit message(t, e, {}); });
    connect(&m_skins, &Skins::message, this, [this](const QString &t, bool e) { emit message(t, e, {}); });
    connect(&m_schematics, &Schematics::message, this, [this](const QString &t, bool e) { emit message(t, e, {}); });
    m_stats.elsewhere = [this](const QStringList &ids) { return m_packs.logsOf(ids); };
    connect(&m_shots, &Shots::message, this, [this](const QString &t, bool e) { emit message(t, e, {}); });
    connect(&m_history, &History::message, this, [this](const QString &t, bool e) { emit message(t, e, {}); });
    connect(&m_history, &History::restored, this, [this](const QString &id) { if (id == m_content.instance()) m_content.refresh(); });
    connect(&m_packExport, &PackExport::message, this, [this](const QString &t, bool e) { emit message(t, e, {}); });
    connect(&m_modSets, &ModSets::message, this, [this](const QString &t, bool e) { emit message(t, e, {}); });
    connect(&m_modSets, &ModSets::switched, this, [this](const QString &id) { if (id == m_content.instance()) m_content.refresh(); });
    connect(&m_hunt, &ModHunt::message, this, [this](const QString &t, bool e) { emit message(t, e, {}); });
    connect(&m_hunt, &ModHunt::switched, this, [this](const QString &id) { if (id == m_content.instance()) m_content.refresh(); });
    connect(&m_storage, &Storage::message, this, [this](const QString &t, bool e) { emit message(t, e, {}); });
    connect(&m_worlds, &Worlds::jobsChanged, this, &Core::runningChanged);
    m_packs.fetchPictures();
    m_accounts.fetchHeads();
    // An error is worth coming forward for, also when only another program asked to play.
    connect(this, &Core::message, this, [this](const QString &, bool error, const QString &) { if (error) emit needWindow(); });
    m_versions.refresh();
}

Core::~Core()
{
    for (const Run &r : std::as_const(m_runs))
        if (r.process) r.process->disconnect(this);
}

Core *Core::create(QQmlEngine *, QJSEngine *)
{
    QQmlEngine::setObjectOwnership(self, QQmlEngine::CppOwnership);
    return self;
}

int Core::running() const
{
    int n = m_worlds.jobs();
    for (const Run &r : m_runs) n += r.process ? 1 : 0;
    return n;
}

int Core::systemMemoryMb() const { return int(qint64(sysconf(_SC_PHYS_PAGES)) * sysconf(_SC_PAGE_SIZE) / (1024 * 1024)); }

int Core::defaultMemoryMb() const
{
    const int fallback = systemMemoryMb() >= 15000 ? 4096 : 2048;
    return qMax(512, m_settings.value(QStringLiteral("java/memoryMb"), fallback).toInt());
}

void Core::setDefaultMemoryMb(int mb)
{
    if (mb == defaultMemoryMb()) return;
    m_settings.setValue(QStringLiteral("java/memoryMb"), mb);
    emit settingsChanged();
}

void Core::setColourMode(const QString &m)
{
    if (m == colourMode()) return;
    m_settings.setValue(QStringLiteral("look/colours"), m);
    emit settingsChanged();
}

void Core::command(const QStringList &args, bool first)
{
    const QString what = args.value(0), id = args.value(1);
    const Instance *i = m_instances.find(id);
    if (what == QLatin1String("--launch") && i) {
        if (i->state == QLatin1String("idle")) {
            play(id);
            // Something to download, or a slow answer: show what it's waiting for.
            QTimer::singleShot(4000, this, [this, id] {
                const Instance *i = m_instances.find(id);
                if (i && i->state == QLatin1String("preparing")) { emit openInstance(id); emit needWindow(); }
            });
        } else if (!first) { emit openInstance(id); emit showWindow(); }
        return;
    }
    if (what == QLatin1String("--show") && i) emit openInstance(id);
    else if (!what.isEmpty() && !i) emit message(tr("There's no instance called %1.").arg(id), true, {});
    if (!first) emit showWindow();
}

GameLog *Core::log(const QString &id)
{
    GameLog *&l = m_logs[id];
    if (!l) {
        l = new GameLog(this);
        QQmlEngine::setObjectOwnership(l, QQmlEngine::CppOwnership);
        connect(l, &GameLog::printed, this, [this, id](const QStringList &lines) {
            const auto r = m_runs.find(id);
            if (r == m_runs.end() || !r->process) return;
            const QString before = r->place;
            for (const QString &s : lines)
                if (const QString p = Discord::place(s); !p.isEmpty()) r->place = p;
            if (r->place != before) tellDiscord();
        });
    }
    return l;
}

QVariantList Core::logFiles(const QString &id) const
{
    QVariantList out;
    const Instance *i = m_instances.find(id);
    if (!i) return out;
    QFileInfoList all = QDir(i->gameDir() + QStringLiteral("/logs")).entryInfoList({ QStringLiteral("latest.log"), QStringLiteral("*.log.gz") }, QDir::Files);
    all += QDir(i->gameDir() + QStringLiteral("/crash-reports")).entryInfoList({ QStringLiteral("*.txt") }, QDir::Files);
    std::sort(all.begin(), all.end(), [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() > b.lastModified(); });
    for (const QFileInfo &f : all.mid(0, 10))
        out << QVariantMap{ { "name", f.path().endsWith(QLatin1String("crash-reports")) ? tr("Crash report") : f.fileName() == QLatin1String("latest.log") ? tr("Last log file") : tr("Log") },
                            { "file", QDir(i->gameDir()).relativeFilePath(f.absoluteFilePath()) }, { "date", f.lastModified() } };
    return out;
}

GameLog *Core::openLog(const QString &id, const QString &file)
{
    const Instance *i = m_instances.find(id);
    const QString path = i ? Util::safeJoin(i->gameDir(), file) : QString();
    if (path.isEmpty()) return log(id);
    GameLog *&l = m_oldLogs[id]; // one at a time is enough
    if (!l) {
        l = new GameLog(this);
        QQmlEngine::setObjectOwnership(l, QQmlEngine::CppOwnership);
    }
    l->clear();
    QByteArray d;
    if (path.endsWith(QLatin1String(".gz"))) d = Worlds::gunzip(path);
    else if (QFile f(path); f.open(QIODevice::ReadOnly)) d = f.read(16 * 1024 * 1024);
    if (d.isEmpty()) l->note(tr("%1 couldn't be read, or is empty.").arg(file), QStringLiteral("warn"));
    l->feed(d);
    l->finish();
    return l;
}

void Core::openUrl(const QString &url) const { if (QUrl u(url); u.scheme() == QLatin1String("https")) QDesktopServices::openUrl(u); }

// mclo.gs is where people helping with Minecraft expect a log. It hides addresses itself; the name in the
// home folder's path is hidden here already.
void Core::shareLog(GameLog *log)
{
    if (!log || m_sharedLog.value(QStringLiteral("busy")).toBool()) return;
    QString text = log->text();
    if (const QString home = QDir::homePath(); home.size() > 2) text.replace(home, QStringLiteral("/home/user"));
    m_sharedLog = { { "busy", true } };
    emit sharedLogChanged();
    QNetworkRequest q = Util::request(QUrl(QStringLiteral("https://api.mclo.gs/1/log")));
    q.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    QNetworkReply *r = m_net.post(q, QJsonDocument(QJsonObject{ { "content", text }, { "source", "Louhos" } }).toJson(QJsonDocument::Compact));
    connect(r, &QNetworkReply::finished, this, [this, r] {
        r->deleteLater();
        const QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
        const QUrl url(o.value(QLatin1String("url")).toString());
        if (o.value(QLatin1String("success")).toBool() && url.scheme() == QLatin1String("https")) m_sharedLog = { { "url", url.toString() } };
        else m_sharedLog = { { "error", o.value(QLatin1String("error")).toString(r->error() == QNetworkReply::NoError ? tr("mclo.gs sent something unreadable.") : tr("Couldn't reach mclo.gs: %1").arg(r->errorString())) } };
        emit sharedLogChanged();
    });
}

void Core::setDiscordOn(bool on) { m_settings.setValue(QStringLiteral("discord/on"), on); emit settingsChanged(); tellDiscord(); }
void Core::setDiscordServer(bool on) { m_settings.setValue(QStringLiteral("discord/server"), on); emit settingsChanged(); tellDiscord(); }

void Core::tellDiscord()
{
    // The one started last
    QString id;
    for (auto r = m_runs.cbegin(); r != m_runs.cend(); ++r)
        if (r->process && (id.isEmpty() || r->started > m_runs.value(id).started)) id = r.key();
    const Instance *i = m_instances.find(id);
    if (!i || !discordOn()) { m_discord.clear(); return; }
    const Run &run = m_runs[id];
    Discord::Activity a;
    const QString version = QStringLiteral("Minecraft ") + i->version + (i->loader.isEmpty() ? QString() : QStringLiteral(", ") + LoaderList::title(i->loader));
    a.details = version;
    a.imageText = version;
    a.since = run.started;
    a.pid = run.process->processId();
    const QString host = run.place.section(u':', 1);
    a.state = run.place == QLatin1String("single") ? tr("Playing alone") : run.place == QLatin1String("menu") ? tr("In the menus")
            : discordServer() && !Discord::isAddress(host) ? tr("On %1").arg(host) : tr("On a server");
    // A modpack goes by its public name and picture. What the player calls an instance stays here.
    if (!i->pack.isEmpty()) {
        if (m_packLooks.contains(i->pack)) {
            if (const auto look = m_packLooks.value(i->pack); !look.first.isEmpty()) { a.details = look.first; a.image = look.second; }
        } else {
            const QString pack = i->pack;
            m_packLooks.insert(pack, {});
            QNetworkReply *r = m_net.get(Util::request(QUrl(QStringLiteral("https://api.modrinth.com/v2/project/") + pack)));
            connect(r, &QNetworkReply::finished, this, [this, r, pack] {
                r->deleteLater();
                if (r->error() != QNetworkReply::NoError) { m_packLooks.remove(pack); return; } // another time
                const QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
                const QString icon = o.value(QLatin1String("icon_url")).toString();
                m_packLooks.insert(pack, { o.value(QLatin1String("title")).toString(), icon.startsWith(QLatin1String("https://")) && icon.size() <= 256 ? icon : QString() });
                tellDiscord();
            });
        }
    }
    m_discord.show(a);
}

void Core::copyText(const QString &t) const { QGuiApplication::clipboard()->setText(t); }
void Core::openDataFolder() const { QDir().mkpath(dataDir()); QDesktopServices::openUrl(QUrl::fromLocalFile(dataDir())); }

void Core::play(const QString &id, const QString &world) { prepare(id, false, world); }
void Core::join(const QString &id, const QString &server) { if (m_servers.usable(server)) prepare(id, false, {}, server.trimmed()); }
void Core::repair(const QString &id) { prepare(id, true); }
void Core::playAnyway(const QString &id, const QString &world, const QString &server) { prepare(id, false, world, server, true); }

void Core::switchOff(const QString &id, const QString &file)
{
    const Instance *i = m_instances.find(id);
    if (!i || i->hunting || i->state != QLatin1String("idle")) return;
    const QString path = Util::safeJoin(i->gameDir() + QStringLiteral("/mods"), file);
    if (!path.isEmpty() && !QFile::rename(path, path + QStringLiteral(".disabled"))) emit message(tr("Couldn't rename %1.").arg(file), true, {});
    if (id == m_content.instance()) m_content.refresh();
}

bool Core::hasVulkan(const QString &version)
{
    static const QRegularExpression re(QStringLiteral("^(\\d+)\\.(\\d+)"));
    const auto m = re.match(version);
    return m.captured(1).toInt() > 26 || (m.captured(1).toInt() == 26 && m.captured(2).toInt() >= 2);
}

void Core::writeGraphics(const QString &gameDir, const QString &to)
{
    const QString file = gameDir + QStringLiteral("/options.txt"), usual = QStringLiteral("preferredGraphicsBackend"), other = QStringLiteral("graphicsApiPreference");
    Options o;
    o.read(file);
    bool changed = false;
    // Its name isn't the same everywhere, so what the game wrote itself decides.
    if (o.has(other)) changed |= o.set(other, QStringLiteral("\"prefer_%1\"").arg(to), false);
    if (o.has(usual) || !o.has(other)) changed |= o.set(usual, QStringLiteral("\"%1\"").arg(to), true);
    if (changed) o.write(file);
}

void Core::change(const QString &id, const QVariantMap &values, bool backup, bool bring)
{
    const QString version = values.value(QStringLiteral("version")).toString(), loader = values.value(QStringLiteral("loader")).toString();
    if (ModHunt::running(id)) return;
    bring = bring && m_modCheck.about(id, version, loader);
    auto go = [this, id, values, version, targets = bring ? m_modCheck.targets() : QHash<QString, QString>(), off = bring ? m_modCheck.missingFiles() : QStringList()] {
        const Instance *i = m_instances.find(id);
        if (!i) return;
        History::take(id, i->version == version ? tr("Before changing the mod loader") : tr("Before changing to Minecraft %1").arg(version));
        m_instances.update(id, values);
        if (!targets.isEmpty() || !off.isEmpty()) m_modrinth.follow(id, targets, off);
    };
    if (!backup) { go(); return; }
    m_worlds.backupAll(id, QString(version).replace(u'/', u'-'), [go](bool ok) { if (ok) go(); });
}

void Core::startHunt(const QString &id, bool backup)
{
    if (!backup) { m_hunt.start(id); return; }
    m_worlds.backupAll(id, tr("before looking for a mod"), [this, id](bool ok) { if (ok) m_hunt.start(id); });
}

QVariantList Core::cards() const
{
    static const QVector<Speed::Card> all = Speed::cards();
    QVariantList out;
    for (const Speed::Card &c : all) out << QVariantMap{ { "slot", c.slot }, { "name", c.name } };
    return out;
}
bool Core::installed(const QString &program) const { return Speed::installed(program); }

QVariantMap Core::defaultWindow() const
{
    return { { "mode", m_settings.value(QStringLiteral("window/mode"), QStringLiteral("auto")).toString() },
             { "width", m_settings.value(QStringLiteral("window/width")).toInt() }, { "height", m_settings.value(QStringLiteral("window/height")).toInt() } };
}

void Core::setDefaultWindow(const QVariantMap &w)
{
    for (const char *k : { "mode", "width", "height" })
        if (w.contains(QLatin1String(k))) m_settings.setValue(QStringLiteral("window/") + QLatin1String(k), w.value(QLatin1String(k)));
    emit settingsChanged();
}

void Core::setWhilePlaying(const QString &w)
{
    if (w == whilePlaying()) return;
    m_settings.setValue(QStringLiteral("look/whilePlaying"), w);
    emit settingsChanged();
}

void Core::setShareNew(const QString &parts)
{
    m_settings.setValue(QStringLiteral("instances/share"), Shared::parts(parts).join(u','));
    emit settingsChanged();
}

void Core::share(const QString &id, const QString &list)
{
    const Instance *i = m_instances.find(id);
    if (!i) return;
    const QStringList now = Shared::parts(list), before = Shared::parts(i->share);
    for (const QString &p : now)
        if (!before.contains(p)) Shared::seed(id, i->version, p);
    m_instances.update(id, { { "share", now.join(u',') } });
}

// Every version reads this one, and it's also what F11 changes. The rest of the file stays as it is.
void Core::writeFullscreen(const QString &gameDir, bool on)
{
    const QString file = gameDir + QStringLiteral("/options.txt");
    QByteArray all;
    if (QFile f(file); f.open(QIODevice::ReadOnly)) all = f.readAll();
    const QByteArray line = on ? "fullscreen:true" : "fullscreen:false";
    QList<QByteArray> lines = all.split('\n');
    bool there = false;
    for (QByteArray &l : lines)
        if (l.startsWith("fullscreen:")) { there = true; l = line + (l.endsWith('\r') ? "\r" : ""); }
    if (!there) {
        if (!on) return; // that's how it starts anyway
        if (lines.last().isEmpty()) lines.removeLast();
        lines << line << QByteArray();
    }
    const QByteArray now = lines.join('\n');
    if (now != all) Util::writeFile(file, now);
}

void Core::shown(const QString &id)
{
    const auto r = m_runs.find(id);
    if (r == m_runs.end() || r->shown || !r->process) return;
    r->shown = true;
    emit gameShown();
}

void Core::prepare(const QString &id, bool verify, const QString &world, const QString &server, bool sure)
{
    const Instance *i = m_instances.find(id);
    if (!i || m_runs.contains(id) || i->state != QLatin1String("idle")) return;
    if (m_storage.cleaning()) { emit message(tr("Louhos is cleaning up. Try again in a moment."), true, {}); return; }
    Run run;
    run.world = world;
    run.server = server;
    run.sure = sure;
    run.installer = new Installer(&m_net, this);
    m_runs.insert(id, run);
    m_instances.setState(id, QStringLiteral("preparing"), -1, tr("Getting ready"));
    connect(run.installer, &Installer::progress, this, [this, id](double f, const QString &t) {
        m_instances.setState(id, QStringLiteral("preparing"), f, t);
    });
    connect(run.installer, &Installer::failed, this, [this, id](const QString &m) { drop(id, m); });
    connect(run.installer, &Installer::finished, this, [this, id, verify](const Installed &in) {
        if (!verify) { launch(id, in); return; }
        drop(id);
        if (const Instance *i = m_instances.find(id)) emit message(tr("Every file of %1 is in order.").arg(i->version), false, {});
    });
    auto start = [this, id, verify, installer = run.installer] {
        const Instance *i = m_instances.find(id);
        if (!i) return;
        const VersionList::Entry e = m_versions.find(i->version);
        installer->start({ i->version, e.url, e.sha1, i->loader, i->loaderVersion, i->javaPath, i->gameDir(), verify });
    };
    // Started by another program for the very first time: the list of versions is still on its way.
    if (m_versions.find(i->version).url.isEmpty() && m_versions.busy())
        connect(&m_versions, &VersionList::loaded, run.installer, start, Qt::SingleShotConnection);
    else start();
}

void Core::drop(const QString &id, const QString &error)
{
    const Run r = m_runs.take(id);
    if (r.installer) { r.installer->cancel(); r.installer->disconnect(this); r.installer->deleteLater(); }
    m_instances.setState(id, QStringLiteral("idle"));
    if (!error.isEmpty()) emit message(error, true, {});
}

void Core::launch(const QString &id, const Installed &in)
{
    const Instance *i = m_instances.find(id);
    if (!i || i->loader.isEmpty() || i->hunting || m_runs.value(id).sure) { signIn(id, in); return; }
    m_instances.setState(id, QStringLiteral("preparing"), -1, tr("Checking your mods"));
    QPointer<Installer> wanted(m_runs.value(id).installer); // gone if it's cancelled meanwhile
    QPointer<Core> self(this);
    QThreadPool::globalInstance()->start([self, wanted, id, in, dir = i->gameDir() + QStringLiteral("/mods")] {
        const QVector<Content::Item> mods = ModClash::read(dir);
        QVariantList pairs;
        for (const ModClash::Clash &c : ModClash::find(mods))
            if (c.hard) pairs << QVariantMap{ { "one", mods.at(c.one).name }, { "oneFile", mods.at(c.one).file }, { "other", mods.at(c.other).name }, { "otherFile", mods.at(c.other).file } };
        QMetaObject::invokeMethod(qApp, [self, wanted, id, in, pairs] {
            if (!self || !wanted || self->m_runs.value(id).installer != wanted) return;
            if (pairs.isEmpty()) { self->signIn(id, in); return; }
            const Run r = self->m_runs.value(id);
            self->drop(id);
            emit self->needWindow();
            emit self->clashFound(id, pairs, r.world, r.server);
        }, Qt::QueuedConnection);
    });
}

void Core::signIn(const QString &id, const Installed &in)
{
    m_instances.setState(id, QStringLiteral("preparing"), -1, tr("Checking your sign-in"));
    QObject *stillWanted = m_runs.value(id).installer; // gone if it's cancelled meanwhile
    m_accounts.session(stillWanted, [this, id, in](const Accounts::Session &s, const QString &error) {
        if (!m_runs.contains(id)) return;
        if (!error.isEmpty()) drop(id, error);
        else spawn(id, in, s);
    });
}

void Core::spawn(const QString &id, const Installed &in, const Accounts::Session &s)
{
    const Instance *i = m_instances.find(id);
    if (!i) { drop(id); return; }
    bool argsOk = true, wrapOk = true;
    McVersion::Launch l;
    l.javaArgs = McVersion::splitCommand(i->javaArgs, &argsOk);
    QStringList cmd = McVersion::splitCommand(i->wrapper, &wrapOk);
    if (!argsOk || !wrapOk) { drop(id, tr("A quote is missing its other half in this instance's Java arguments or wrapper command.")); return; }

    l.gameDir = i->gameDir();
    l.assetsRoot = Util::path(QStringLiteral("assets"));
    l.legacyAssets = in.legacyAssets;
    l.nativesDir = in.nativesDir;
    l.librariesDir = Util::path(QStringLiteral("libraries"));
    l.classpath = in.classpath;
    l.logArg = in.logArg;
    l.memoryMb = i->memoryMb > 0 ? i->memoryMb : defaultMemoryMb();
    if (!i->share.isEmpty()) Shared::bring(id, i->version, Shared::parts(i->share));
    const QVariantMap usual = defaultWindow();
    const QString mode = i->window.isEmpty() ? usual.value(QStringLiteral("mode")).toString() : i->window;
    if (mode == QLatin1String("windowed")) {
        l.width = i->window.isEmpty() ? usual.value(QStringLiteral("width")).toInt() : i->width;
        l.height = i->window.isEmpty() ? usual.value(QStringLiteral("height")).toInt() : i->height;
    }
    if (mode != QLatin1String("auto")) writeFullscreen(l.gameDir, mode == QLatin1String("fullscreen"));
    if (const QString g = i->graphics.isEmpty() ? graphics() : i->graphics; hasVulkan(i->version) && (g == QLatin1String("opengl") || g == QLatin1String("vulkan"))) writeGraphics(l.gameDir, g);
    PackOrder::settle(l.gameDir, i->version);
    l.demo = s.uuid.isEmpty(); // nobody signed in: Minecraft's own demo mode
    l.playerName = l.demo ? QStringLiteral("Player") : s.name;
    l.uuid = l.demo ? QStringLiteral("00000000000000000000000000000000") : s.uuid;
    l.accessToken = l.demo ? QStringLiteral("0") : s.token;
    l.clientId = s.clientId;
    l.xuid = s.xuid;
    l.world = m_runs.value(id).world;
    l.server = m_runs.value(id).server;
    l.quickPlayLog = QStringLiteral("quickPlay/log.json"); // in the game's folder
    const auto wanted = [](const QString &own, bool usual) { return own.isEmpty() ? usual : own == QLatin1String("on"); };
    const bool fast = wanted(i->gameMode, gameMode()), hud = wanted(i->mangoHud, mangoHud());
    cmd += Speed::wrap(cmd, fast, hud);
    cmd << in.java;
    cmd += McVersion::arguments(in.version, l);

    GameLog *log = this->log(id);
    log->clear();
    log->setSecret(s.token);
    log->note(tr("Louhos %1, Minecraft %2%3, %4 MB of memory").arg(QStringLiteral(LOUHOS_VERSION), i->version,
              i->loader.isEmpty() ? QString() : QStringLiteral(", %1 %2").arg(LoaderList::title(i->loader), i->loaderVersion)).arg(l.memoryMb));
    if (l.demo) log->note(tr("Not signed in, so this is Minecraft's demo."), QStringLiteral("warn"));
    if (s.offline) log->note(tr("Couldn't reach the sign-in servers, so this is single player only."), QStringLiteral("warn"));

    for (const auto &[on, program, title] : { std::tuple{ fast, "gamemoderun", "GameMode" }, std::tuple{ hud, "mangohud", "MangoHud" } })
        if (on && !Speed::installed(QLatin1String(program))) log->note(tr("%1 is switched on, but isn't installed.").arg(QLatin1String(title)), QStringLiteral("warn"));
    QProcessEnvironment around = Java::environment();
    if (const QString slot = i->gpu.isEmpty() ? gpu() : i->gpu; slot != QLatin1String("auto")) {
        const QVector<Speed::Card> all = Speed::cards();
        const auto c = std::find_if(all.cbegin(), all.cend(), [&slot](const Speed::Card &x) { return x.slot == slot; });
        if (c == all.cend()) log->note(tr("The graphics card picked for this isn't there any more."), QStringLiteral("warn"));
        else { Speed::use(*c, all, around); log->note(tr("Graphics card: %1").arg(c->name)); }
    }

    QDir().mkpath(l.gameDir);
    auto *p = new QProcess(this);
    p->setProcessEnvironment(around);
    p->setWorkingDirectory(l.gameDir);
    p->setProcessChannelMode(QProcess::MergedChannels);
    p->setProgram(cmd.takeFirst());
    p->setArguments(cmd);
    // Its own group, so Stop also reaches a game started through a wrapper.
    p->setChildProcessModifier([] { ::setpgid(0, 0); });
    // A few times a second is enough. Modpacks print thousands of lines while they load, and every
    // change would have the window drawn again.
    auto *soon = new QTimer(p);
    soon->setSingleShot(true);
    soon->setInterval(120);
    connect(p, &QProcess::readyRead, soon, [soon] { if (!soon->isActive()) soon->start(); });
    connect(soon, &QTimer::timeout, this, [this, id, p, log] {
        const QByteArray d = p->readAll();
        log->feed(d);
        // Said right before the window opens, by every version. With many mods that can take a minute.
        if (d.contains("LWJGL")) QTimer::singleShot(2000, this, [this, id] { shown(id); });
    });
    connect(p, &QProcess::errorOccurred, this, [this, id, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        const QString why = p->errorString();
        p->deleteLater();
        m_runs[id].process = nullptr;
        drop(id, tr("Minecraft couldn't be started: %1").arg(why));
        emit runningChanged();
    });
    connect(p, &QProcess::finished, this, [this, id](int code, QProcess::ExitStatus st) { ended(id, code, st == QProcess::CrashExit); });

    Run &run = m_runs[id];
    run.installer->deleteLater();
    run.installer = nullptr;
    run.process = p;
    run.clock.start();
    run.started = QDateTime::currentDateTime();
    if (m_crashes.remove(id)) emit crashChanged(id);
    m_instances.setState(id, QStringLiteral("running"));
    m_instances.started(id);
    p->start(QIODevice::ReadOnly);
    QTimer::singleShot(60000, p, [this, id] { shown(id); }); // if it never says
    tellDiscord();
    emit runningChanged();
}

void Core::ended(const QString &id, int code, bool crashed)
{
    const Run r = m_runs.take(id);
    if (!r.process) return;
    GameLog *l = log(id);
    l->feed(r.process->readAll());
    l->finish();
    r.process->deleteLater();
    tellDiscord();
    m_instances.addPlaytime(id, r.clock.elapsed() / 1000);
    if (const Instance *i = m_instances.find(id)) m_stats.record(*i, r.started, r.clock.elapsed() / 1000);
    m_instances.setState(id, QStringLiteral("idle"));
    const Instance *i = m_instances.find(id);
    if (i && !i->share.isEmpty()) Shared::keep(id, i->version, Shared::parts(i->share), r.started);
    const bool broke = (code != 0 || crashed) && !r.stopping;
    if (broke && i) {
        l->note(crashed ? tr("Minecraft was cut off (signal %1).").arg(code) : tr("Minecraft stopped with code %1.").arg(code), QStringLiteral("error"));
        explain(id, r.started);
        if (!i->hunting) emit message(tr("%1 stopped with an error.").arg(i->name), true, id); // else the page asks
    } else {
        l->note(tr("Minecraft closed."));
    }
    if (i && i->hunting) { emit openInstance(id); m_hunt.ended(id, broke); }
    else m_worlds.backupPlayed(id, r.started); // good backups shouldn't make room for worlds with half their mods
    emit runningChanged();
}

void Core::explain(const QString &id, const QDateTime &since)
{
    const Instance *i = m_instances.find(id);
    if (!i) return;
    QString text;
    GameLog *l = log(id);
    for (int n = 0; n < l->rowCount(); ++n) text += l->data(l->index(n), Qt::UserRole).toString() + u'\n';
    // The crash report says more than the log, when there is one.
    for (const auto &[dir, name] : { std::pair{ QStringLiteral("/crash-reports"), QStringLiteral("*.txt") }, { QString(), QStringLiteral("hs_err_pid*.log") } }) {
        const QFileInfoList files = QDir(i->gameDir() + dir).entryInfoList({ name }, QDir::Files, QDir::Time);
        if (files.isEmpty() || files.first().lastModified() < since) continue;
        QFile f(files.first().absoluteFilePath());
        if (f.open(QIODevice::ReadOnly)) text += QString::fromUtf8(f.read(2 * 1024 * 1024));
    }
    QVariantList out;
    for (const Crash::Finding &f : Crash::explain(text))
        out << QVariantMap{ { "title", f.title }, { "text", f.text }, { "action", f.action.section(u':', 0, 0) }, { "value", f.action.section(u':', 1) } };
    // Nothing that says for sure what to do
    const bool sure = std::any_of(out.cbegin(), out.cend(), [](const QVariant &f) { return QStringList({ QStringLiteral("search"), QStringLiteral("memory"), QStringLiteral("java"), QStringLiteral("repair") }).contains(f.toMap().value(QStringLiteral("action")).toString()); });
    if (!sure && !i->loader.isEmpty() && !i->hunting)
        out << QVariantMap{ { "title", tr("Find out which mod it is") }, { "text", tr("Louhos can switch off half of the mods at a time until the one behind it is left.") }, { "action", "hunt" }, { "value", QString() } };
    m_crashes.insert(id, out);
    emit crashChanged(id);
}

// Switches off every file of a mod. Works by the id mods use among themselves, as logs do.
void Core::disableMod(const QString &id, const QString &modId)
{
    const Instance *i = m_instances.find(id);
    if (!i || i->hunting) return;
    const QString dir = i->gameDir() + QStringLiteral("/mods/");
    QStringList names;
    for (const QString &f : QDir(dir).entryList({ QStringLiteral("*.jar") }, QDir::Files)) {
        const Content::Item m = Content::read(dir + f, QStringLiteral("mod"));
        if (m.modId.compare(modId, Qt::CaseInsensitive) == 0 && QFile::rename(dir + f, dir + f + QStringLiteral(".disabled"))) names << m.name;
    }
    if (names.isEmpty()) emit message(tr("No file of %1 was found in the mods folder. It may be inside another mod.").arg(modId), true, {});
    else emit message(tr("%1 is switched off.").arg(names.join(QStringLiteral(", "))), false, {});
    m_content.refresh();
}

void Core::stop(const QString &id)
{
    if (m_packs.cancel(id) || m_worlds.cancel(id) || !m_runs.contains(id)) return;
    Run &r = m_runs[id];
    if (!r.process) { drop(id); return; }
    const qint64 pid = r.process->processId();
    if (pid > 0) ::kill(pid_t(-pid), r.stopping ? SIGKILL : SIGTERM);
    r.stopping = true;
    m_instances.setState(id, QStringLiteral("running"), -1, tr("Closing"));
}
