#include "installer.h"
#include "java.h"
#include "loaders.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QThreadPool>
#include <archive.h>
#include <archive_entry.h>

static const char JavaIndex[] = "https://launchermeta.mojang.com/v1/products/java-runtime/"
                                "2ec0cc96c44e5a76b9c8b7c39df7210883d12871/all.json";

Installer::Installer(QNetworkAccessManager *net, QObject *parent) : QObject(parent), m_dl(net), m_net(net) {}

void Installer::cancel()
{
    ++m_gen;
    m_dl.cancel();
    m_dl.disconnect(this);
    if (m_proc) {
        m_proc->disconnect(this);
        m_proc->kill();
        m_proc->waitForFinished(500);
        m_proc->deleteLater();
        m_proc = nullptr;
    }
}

void Installer::fail(const QString &m) { cancel(); emit failed(m); }

void Installer::start(const Request &r)
{
    cancel();
    m_req = r;
    m_out = {};
    m_tasks.clear();
    m_natives.clear();
    m_copies.clear();
    m_links.clear();
    m_javaMarker.clear();
    m_loaderDir.clear();
    m_forge = {};
    m_made.clear();
    m_tools.clear();
    m_steps.clear();
    emit progress(-1, tr("Getting ready"));

    FileTask t;
    t.path = Util::safeJoin(Util::path(QStringLiteral("versions")), r.id + QLatin1Char('/') + r.id + QStringLiteral(".json"));
    t.url = r.url;
    t.sha1 = r.sha1;
    if (t.path.isEmpty()) { fail(tr("That isn't a usable version name.")); return; }
    fetchJson(t, true, [this](const QJsonObject &v) {
        if (m_req.loader.isEmpty()) gotVersion(v);
        else addLoader(v);
    });
}

// The copy on disk if it's the right one, otherwise a fresh one. useOldCopy: when that can't be
// fetched, an outdated copy will do (Mojang reissues version files now and then).
void Installer::fetchJson(const FileTask &t, bool useOldCopy, const Json &then)
{
    bool have = false;
    const QJsonObject old = Util::readJson(t.path, &have);
    if (have && (t.url.isEmpty() || (!t.sha1.isEmpty() && Util::sha1OfFile(t.path) == t.sha1))) { then(old); return; }
    if (t.url.isEmpty()) { fail(tr("%1 isn't installed yet, and the version list couldn't be loaded.").arg(m_req.id)); return; }
    m_dl.disconnect(this);
    connect(&m_dl, &Downloader::finished, this, [this, t, then] {
        m_dl.disconnect(this);
        bool ok = false;
        const QJsonObject o = Util::readJson(t.path, &ok);
        if (ok) then(o);
        else fail(tr("%1 couldn't be read.").arg(QFileInfo(t.path).fileName()));
    });
    connect(&m_dl, &Downloader::failed, this, [this, have, useOldCopy, old, then](const QString &m) {
        m_dl.disconnect(this);
        if (have && useOldCopy) then(old);
        else fail(m);
    });
    m_dl.start({ t });
}

// ---- Mod loaders. Each ends up as one version file on top of Minecraft's own.

void Installer::addLoader(const QJsonObject &game)
{
    m_loaderDir = Util::safeJoin(Util::path(QStringLiteral("loaders")), m_req.loader + u'/' + m_req.id + u'-' + m_req.loaderVersion);
    if (m_loaderDir.isEmpty() || m_req.loaderVersion.isEmpty()) { fail(tr("Pick a version of the mod loader first.")); return; }
    emit progress(-1, tr("Getting %1").arg(LoaderList::title(m_req.loader)));
    const QString file = m_loaderDir + QStringLiteral("/version.json");
    bool have = false;
    const QJsonObject old = Util::readJson(file, &have);
    if (m_req.loader == QLatin1String("forge") || m_req.loader == QLatin1String("neoforge")) {
        if (have && !m_req.verify && QFileInfo::exists(m_loaderDir + QStringLiteral("/install_profile.json"))) gotForge(game);
        else openForgeInstaller(game);
        return;
    }
    if (have && !m_req.verify) { gotVersion(McVersion::merged(game, old)); return; }
    FileTask t;
    t.url = LoaderList::profileUrl(m_req.loader, m_req.id, m_req.loaderVersion);
    t.path = file;
    fetchJson(t, true, [this, game](const QJsonObject &o) { gotVersion(McVersion::merged(game, o)); });
}

// Forge and NeoForge ship an installer: a jar with the version file, some libraries, and a list of
// programs that patch Minecraft on this computer. This does what its "Install client" button does.
static QString unpackForge(const QString &jar, const QString &dir)
{
    const QString lib = Util::path(QStringLiteral("libraries"));
    const auto meta = Util::readZip(jar, { QStringLiteral("install_profile.json"), QStringLiteral("version.json") });
    QJsonObject profile = QJsonDocument::fromJson(meta.value(QStringLiteral("install_profile.json"))).object();
    if (profile.isEmpty()) return QStringLiteral("the installer has no profile");
    const bool old = profile.contains(QLatin1String("versionInfo")); // up to 1.12.2
    const QJsonObject install = profile.value(QLatin1String("install")).toObject();
    const QJsonObject version = old ? profile.value(QLatin1String("versionInfo")).toObject()
                                    : QJsonDocument::fromJson(meta.value(QStringLiteral("version.json"))).object();
    if (version.isEmpty()) return QStringLiteral("the installer has no version file");
    const QString universal = install.value(QLatin1String("filePath")).toString();

    QString error;
    archive *a = archive_read_new();
    archive_read_support_format_zip(a);
    if (archive_read_open_filename(a, QFile::encodeName(jar).constData(), 65536) != ARCHIVE_OK) error = QStringLiteral("it couldn't be opened");
    archive_entry *e = nullptr;
    while (error.isEmpty()) {
        const int r = archive_read_next_header(a, &e);
        if (r == ARCHIVE_EOF) break;
        if (r != ARCHIVE_OK && r != ARCHIVE_WARN) { error = QString::fromUtf8(archive_error_string(a)); break; }
        const QString name = QFile::decodeName(archive_entry_pathname(e));
        if (archive_entry_filetype(e) != AE_IFREG) continue;
        QString to;
        if (name.startsWith(QLatin1String("maven/"))) to = Util::safeJoin(lib, name.mid(6));
        else if (name.startsWith(QLatin1String("data/"))) to = Util::safeJoin(dir, name);
        else if (old && name == universal) to = Util::safeJoin(lib, McVersion::mavenPath(install.value(QLatin1String("path")).toString()));
        if (to.isEmpty()) continue;
        QByteArray data;
        char buf[65536];
        la_ssize_t n;
        while ((n = archive_read_data(a, buf, sizeof buf)) > 0 && data.size() < 512 * 1024 * 1024) data.append(buf, n);
        if (n != 0) error = QStringLiteral("it's damaged");
        else Util::writeFile(to, data, &error);
    }
    archive_read_free(a);
    if (old) profile.insert(QLatin1String("made"), install.value(QLatin1String("path")).toString());
    if (error.isEmpty()) Util::writeJson(dir + QStringLiteral("/install_profile.json"), profile, &error);
    if (error.isEmpty()) Util::writeJson(dir + QStringLiteral("/version.json"), version, &error);
    return error;
}

void Installer::openForgeInstaller(const QJsonObject &game)
{
    FileTask t;
    t.url = LoaderList::installerUrl(m_req.loader, m_req.id, m_req.loaderVersion);
    t.path = m_loaderDir + QStringLiteral("/installer.jar");
    t.sidecar = true;
    m_dl.disconnect(this);
    connect(&m_dl, &Downloader::failed, this, [this](const QString &m) { fail(m); });
    connect(&m_dl, &Downloader::finished, this, [this, game, jar = t.path] {
        m_dl.disconnect(this);
        QFile::remove(m_loaderDir + QStringLiteral("/.complete"));
        QPointer<Installer> self(this);
        QThreadPool::globalInstance()->start([self, game, jar, dir = m_loaderDir, gen = m_gen] {
            const QString error = unpackForge(jar, dir);
            QMetaObject::invokeMethod(qApp, [self, game, error, gen] {
                if (!self || self->m_gen != gen) return;
                if (error.isEmpty()) self->gotForge(game);
                else self->fail(tr("%1's installer couldn't be used: %2").arg(LoaderList::title(self->m_req.loader), error));
            }, Qt::QueuedConnection);
        });
    });
    m_dl.start({ t });
}

void Installer::gotForge(const QJsonObject &game)
{
    m_forge = Util::readJson(m_loaderDir + QStringLiteral("/install_profile.json"));
    const QString lib = Util::path(QStringLiteral("libraries"));
    // What the patching programs need. Not part of the game itself.
    const McVersion::Libraries tools = McVersion::libraries({ { "libraries", m_forge.value(QLatin1String("versionInfo")).isObject()
                                                                                 ? QJsonArray() : m_forge.value(QLatin1String("libraries")) } }, lib);
    if (!tools.error.isEmpty()) { fail(tools.error); return; }
    m_tools = tools.files;
    gotVersion(McVersion::merged(game, Util::readJson(m_loaderDir + QStringLiteral("/version.json"))));
}

// {KEY} from the installer's data, [maven:name:1] a library, 'text' as it is.
void Installer::runProcessors()
{
    const QString marker = m_loaderDir + QStringLiteral("/.complete"), lib = Util::path(QStringLiteral("libraries"));
    const bool missing = std::any_of(m_made.cbegin(), m_made.cend(), [](const QString &f) { return !QFileInfo::exists(f); });
    if (m_forge.isEmpty() || (QFileInfo::exists(marker) && !missing)) { emit finished(Installed(m_out)); return; }

    auto library = [&lib](const QString &bracketed) { return Util::safeJoin(lib, McVersion::mavenPath(bracketed.mid(1, bracketed.size() - 2))); };
    QHash<QString, QString> vars{
        { "SIDE", "client" }, { "MINECRAFT_VERSION", m_req.id }, { "ROOT", Util::dataDir() }, { "LIBRARY_DIR", lib },
        { "INSTALLER", m_loaderDir + QStringLiteral("/installer.jar") },
        { "MINECRAFT_JAR", Util::path(QStringLiteral("versions/%1/%1.jar").arg(m_req.id)) } };
    const QJsonObject data = m_forge.value(QLatin1String("data")).toObject();
    for (auto it = data.begin(); it != data.end(); ++it) {
        const QString v = it.value().toObject().value(QLatin1String("client")).toString();
        QString to;
        if (v.startsWith(u'[')) to = library(v);
        else if (v.startsWith(u'\'')) { vars.insert(it.key(), v.mid(1, v.size() - 2)); continue; }
        else to = Util::safeJoin(m_loaderDir, v.startsWith(u'/') ? v.mid(1) : v);
        if (to.isEmpty()) { fail(tr("%1's installer has an unusable path in it.").arg(LoaderList::title(m_req.loader))); return; }
        vars.insert(it.key(), to);
    }
    auto fill = [&](const QString &in) {
        if (in.startsWith(u'[')) return library(in);
        if (in.startsWith(u'\'')) return in.mid(1, in.size() - 2);
        static const QRegularExpression re(QStringLiteral("\\{([A-Z0-9_]+)\\}"));
        QString out;
        qsizetype at = 0;
        for (auto i = re.globalMatch(in); i.hasNext();) {
            const auto m = i.next();
            out += QStringView(in).mid(at, m.capturedStart() - at);
            out += vars.value(m.captured(1), m.captured(0));
            at = m.capturedEnd();
        }
        out += QStringView(in).mid(at);
        return out;
    };

    m_steps.clear();
    for (const QJsonValue &v : m_forge.value(QLatin1String("processors")).toArray()) {
        const QJsonObject p = v.toObject();
        const QJsonArray sides = p.value(QLatin1String("sides")).toArray();
        if (!sides.isEmpty() && !sides.contains(QLatin1String("client"))) continue;
        Step s;
        const QString jar = Util::safeJoin(lib, McVersion::mavenPath(p.value(QLatin1String("jar")).toString()));
        QStringList cp{ jar };
        for (const QJsonValue &c : p.value(QLatin1String("classpath")).toArray()) cp << Util::safeJoin(lib, McVersion::mavenPath(c.toString()));
        // The program's name is in its manifest, where long lines go on after a line break and a space.
        QString manifest = QString::fromUtf8(Util::readZip(jar, { QStringLiteral("META-INF/MANIFEST.MF") }).value(QStringLiteral("META-INF/MANIFEST.MF")));
        manifest.remove(u'\r').remove(QStringLiteral("\n "));
        static const QRegularExpression mainRe(QStringLiteral("^Main-Class: *(\\S+)"), QRegularExpression::MultilineOption);
        const QString main = mainRe.match(manifest).captured(1);
        if (cp.contains(QString()) || main.isEmpty()) { fail(tr("%1's installer couldn't be used: %2").arg(LoaderList::title(m_req.loader), p.value(QLatin1String("jar")).toString())); return; }
        s.args << QStringLiteral("-cp") << cp.join(u':') << main;
        for (const QJsonValue &a : p.value(QLatin1String("args")).toArray()) s.args << fill(a.toString());
        const QJsonObject outs = p.value(QLatin1String("outputs")).toObject();
        for (auto o = outs.begin(); o != outs.end(); ++o) s.outputs.insert(fill(o.key()), fill(o.value().toString()).toLower());
        m_steps << s;
    }
    QFile::remove(m_loaderDir + QStringLiteral("/install.log"));
    m_step = 0;
    nextProcessor();
}

static QString wrongOutput(const QHash<QString, QString> &outputs)
{
    for (auto it = outputs.begin(); it != outputs.end(); ++it)
        if (Util::sha1OfFile(it.key()) != it.value()) return QFileInfo(it.key()).fileName();
    return {};
}

void Installer::nextProcessor()
{
    const QString name = LoaderList::title(m_req.loader);
    if (m_step >= m_steps.size()) {
        for (const QString &f : std::as_const(m_made))
            if (!QFileInfo::exists(f)) { fail(tr("%1's installer finished, but %2 is missing.").arg(name, QFileInfo(f).fileName())); return; }
        Util::writeFile(m_loaderDir + QStringLiteral("/.complete"), "ok\n");
        emit finished(Installed(m_out));
        return;
    }
    emit progress(double(m_step) / double(m_steps.size()), tr("Setting up %1, step %2 of %3").arg(name).arg(m_step + 1).arg(m_steps.size()));
    const Step s = m_steps.at(m_step);
    if (!s.outputs.isEmpty() && wrongOutput(s.outputs).isEmpty()) { ++m_step; nextProcessor(); return; }
    for (auto it = s.outputs.begin(); it != s.outputs.end(); ++it) QFile::remove(it.key());

    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);
    m_proc->setProcessEnvironment(Java::environment());
    m_proc->setWorkingDirectory(m_loaderDir);
    m_proc->setStandardOutputFile(m_loaderDir + QStringLiteral("/install.log"), QIODevice::Append);
    auto done = [this, s, name](bool ok) {
        m_proc->deleteLater();
        m_proc = nullptr;
        const QString bad = ok ? wrongOutput(s.outputs) : QString();
        if (!ok || !bad.isEmpty()) {
            fail(tr("Setting up %1 failed at step %2. What it printed is in %3").arg(name).arg(m_step + 1).arg(m_loaderDir + QStringLiteral("/install.log")));
            return;
        }
        ++m_step;
        nextProcessor();
    };
    connect(m_proc, &QProcess::finished, this, [done](int code, QProcess::ExitStatus st) { done(code == 0 && st == QProcess::NormalExit); });
    connect(m_proc, &QProcess::errorOccurred, this, [done](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) done(false); });
    m_proc->start(m_out.java, s.args);
}

void Installer::gotVersion(const QJsonObject &v)
{
    m_out.version = v;
    const QString lib = Util::path(QStringLiteral("libraries"));
    const McVersion::Libraries libs = McVersion::libraries(v, lib);
    if (!libs.error.isEmpty()) { fail(libs.error); return; }
    m_tasks.clear();
    // Forge's own libraries come out of its installer.
    const QString own = Util::safeJoin(lib, McVersion::mavenPath(m_forge.value(QLatin1String("made")).toString()));
    QSet<QString> known;
    for (const FileTask &f : libs.files + m_tools) {
        if (known.contains(f.path)) continue;
        known.insert(f.path);
        if (f.url.isEmpty() || f.path == own) { if (m_out.classpath.contains(f.path) || libs.classpath.contains(f.path)) m_made << f.path; }
        else m_tasks << f;
    }
    m_natives = libs.natives;
    m_out.classpath = libs.classpath;

    const QJsonObject client = v.value(QLatin1String("downloads")).toObject().value(QLatin1String("client")).toObject();
    if (client.isEmpty() || v.value(QLatin1String("mainClass")).toString().isEmpty()) {
        fail(tr("The version file for %1 is incomplete.").arg(m_req.id));
        return;
    }
    const QString dir = Util::path(QStringLiteral("versions/")) + m_req.id;
    const QString jar = dir + QLatin1Char('/') + m_req.id + QStringLiteral(".jar");
    m_tasks << FileTask{ QUrl(client.value(QLatin1String("url")).toString()), jar,
                         client.value(QLatin1String("sha1")).toString().toLower(), client.value(QLatin1String("size")).toInteger(-1) };
    if (m_loaderDir.isEmpty()) {
        m_out.classpath << jar;
    } else {
        // Forge tells the game apart from libraries by this name, as the official launcher sets it.
        const QString own = Util::safeJoin(m_loaderDir, v.value(QLatin1String("id")).toString() + QStringLiteral(".jar"));
        if (own.isEmpty()) { fail(tr("The version file for %1 is incomplete.").arg(m_req.id)); return; }
        m_copies << qMakePair(jar, own);
        m_out.classpath << own;
    }
    m_out.nativesDir = dir + QStringLiteral("/natives");

    // Mojang's logging setup. On 1.7 to 1.18 it also closes the Log4Shell hole.
    const QJsonObject log = v.value(QLatin1String("logging")).toObject().value(QLatin1String("client")).toObject();
    const QJsonObject lf = log.value(QLatin1String("file")).toObject();
    if (!lf.isEmpty()) {
        const QString path = Util::safeJoin(Util::path(QStringLiteral("assets/log_configs")), lf.value(QLatin1String("id")).toString());
        if (path.isEmpty()) { fail(tr("The version file has an unusable log setup.")); return; }
        m_tasks << FileTask{ QUrl(lf.value(QLatin1String("url")).toString()), path,
                             lf.value(QLatin1String("sha1")).toString().toLower(), lf.value(QLatin1String("size")).toInteger(-1) };
        m_out.logArg = log.value(QLatin1String("argument")).toString().replace(QLatin1String("${path}"), path);
    }

    const QJsonObject ai = v.value(QLatin1String("assetIndex")).toObject();
    FileTask t;
    t.path = Util::safeJoin(Util::path(QStringLiteral("assets/indexes")), ai.value(QLatin1String("id")).toString() + QStringLiteral(".json"));
    t.url = QUrl(ai.value(QLatin1String("url")).toString());
    t.sha1 = ai.value(QLatin1String("sha1")).toString().toLower();
    if (t.path.isEmpty() || t.url.isEmpty()) { fail(tr("The version file for %1 is incomplete.").arg(m_req.id)); return; }
    fetchJson(t, true, [this](const QJsonObject &o) { gotAssets(o); });
}

void Installer::gotAssets(const QJsonObject &index)
{
    const QString objects = Util::path(QStringLiteral("assets/objects/"));
    const bool toGame = index.value(QLatin1String("map_to_resources")).toBool();
    const bool legacy = toGame || index.value(QLatin1String("virtual")).toBool();
    if (legacy) {
        m_out.legacyAssets = toGame ? m_req.gameDir + QStringLiteral("/resources")
                                    : Util::path(QStringLiteral("assets/virtual/"))
                + m_out.version.value(QLatin1String("assetIndex")).toObject().value(QLatin1String("id")).toString();
        m_out.legacyResources = toGame;
    }
    const QJsonObject list = index.value(QLatin1String("objects")).toObject();
    QSet<QString> seen;
    for (auto it = list.begin(); it != list.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        const QString hash = o.value(QLatin1String("hash")).toString().toLower();
        if (!Util::isSha1(hash)) { fail(tr("The list of sounds and languages is damaged.")); return; }
        const QString rel = hash.left(2) + QLatin1Char('/') + hash;
        if (!seen.contains(hash)) {
            seen.insert(hash);
            m_tasks << FileTask{ QUrl(QStringLiteral("https://resources.download.minecraft.net/") + rel), objects + rel, hash,
                                 o.value(QLatin1String("size")).toInteger(-1) };
        }
        if (legacy) {
            const QString to = Util::safeJoin(m_out.legacyAssets, it.key());
            if (to.isEmpty()) { fail(tr("The list of sounds and languages is damaged.")); return; }
            m_copies << qMakePair(objects + rel, to);
        }
    }
    java();
}

void Installer::java()
{
    if (!m_req.customJava.isEmpty()) {
        if (!QFileInfo(m_req.customJava).isExecutable()) { fail(tr("There's no Java at %1.").arg(m_req.customJava)); return; }
        m_out.java = m_req.customJava;
        check();
        return;
    }
    const int wanted = m_out.version.value(QLatin1String("javaVersion")).toObject().value(QLatin1String("majorVersion")).toInt(8);
    if (const QString ours = Java::pick(wanted); !ours.isEmpty()) {
        m_out.java = ours;
        check();
        return;
    }
    if (!Java::othersStart()) {
        fail(Java::given().isEmpty()
                 ? tr("Mojang's Java doesn't start on NixOS by itself. Start Louhos from its Nix package, or pick a Java in the instance's settings.")
                 : tr("This version needs Java %1, and Louhos' Nix package has none. Pick one in the instance's settings, or add it to the package's jdks.").arg(wanted));
        return;
    }
    const QString component = m_out.version.value(QLatin1String("javaVersion")).toObject()
                                  .value(QLatin1String("component")).toString(QStringLiteral("jre-legacy"));
    const QString dir = Util::safeJoin(Util::path(QStringLiteral("java")), component);
    if (dir.isEmpty()) { fail(tr("The version file asks for an unusable Java.")); return; }
    m_out.java = dir + QStringLiteral("/bin/java");
    m_javaMarker = dir + QStringLiteral("/.complete");
    if (!m_req.verify && QFileInfo::exists(m_javaMarker) && QFileInfo(m_out.java).isExecutable()) {
        m_javaMarker.clear();
        check();
        return;
    }
    // The index has no published hash, so it's always fetched again.
    FileTask t;
    t.url = QUrl(QLatin1String(JavaIndex));
    t.path = Util::path(QStringLiteral("java/all.json"));
    fetchJson(t, true, [this, component](const QJsonObject &all) {
        const QJsonArray builds = all.value(QLatin1String("linux")).toObject().value(component).toArray();
        const QJsonObject m = builds.isEmpty() ? QJsonObject() : builds.first().toObject().value(QLatin1String("manifest")).toObject();
        if (m.isEmpty()) {
            fail(tr("Mojang has no Java for Linux that fits this version (%1). Pick your own in the instance's settings.").arg(component));
            return;
        }
        FileTask f;
        f.url = QUrl(m.value(QLatin1String("url")).toString());
        f.sha1 = m.value(QLatin1String("sha1")).toString().toLower();
        f.path = Util::path(QStringLiteral("java/")) + component + QStringLiteral(".json");
        fetchJson(f, true, [this](const QJsonObject &o) { gotJavaManifest(o); });
    });
}

void Installer::gotJavaManifest(const QJsonObject &m)
{
    const QString root = QFileInfo(m_javaMarker).path();
    const QJsonObject files = m.value(QLatin1String("files")).toObject();
    for (auto it = files.begin(); it != files.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        const QString type = o.value(QLatin1String("type")).toString(), path = Util::safeJoin(root, it.key());
        if (path.isEmpty()) { fail(tr("The list of Java files is damaged.")); return; }
        if (type == QLatin1String("file")) {
            const QJsonObject raw = o.value(QLatin1String("downloads")).toObject().value(QLatin1String("raw")).toObject();
            m_tasks << FileTask{ QUrl(raw.value(QLatin1String("url")).toString()), path, raw.value(QLatin1String("sha1")).toString().toLower(),
                                 raw.value(QLatin1String("size")).toInteger(-1), o.value(QLatin1String("executable")).toBool() };
        } else if (type == QLatin1String("link")) {
            const QString target = o.value(QLatin1String("target")).toString();
            const QString from = QFileInfo(path).path();
            const QString full = QDir::cleanPath(from + QLatin1Char('/') + target);
            if (target.startsWith(QLatin1Char('/')) || !full.startsWith(root + QLatin1Char('/'))) {
                fail(tr("The list of Java files is damaged."));
                return;
            }
            m_links << qMakePair(path, target);
        }
    }
    check();
}

// Which files are missing. Thousands of them, so not on the interface's thread.
void Installer::check()
{
    emit progress(-1, m_req.verify ? tr("Checking files") : tr("Looking for missing files"));
    QPointer<Installer> self(this);
    QThreadPool::globalInstance()->start([self, tasks = m_tasks, verify = m_req.verify, gen = m_gen] {
        QVector<FileTask> missing;
        for (const FileTask &t : tasks) {
            const QFileInfo fi(t.path);
            if (fi.isFile() && (t.size < 0 || fi.size() == t.size)
                && (!verify || (!t.sha1.isEmpty() && Util::sha1OfFile(t.path) == t.sha1)))
                continue;
            missing << t;
        }
        QMetaObject::invokeMethod(qApp, [self, missing, gen] {
            if (!self || self->m_gen != gen) return;
            if (missing.isEmpty()) { self->unpack(); return; }
            Downloader &dl = self->m_dl;
            dl.disconnect(self);
            connect(&dl, &Downloader::progress, self, [self](qint64 done, qint64 total) {
                emit self->progress(total > 0 ? double(done) / double(total) : -1,
                                    tr("Downloading %1 of %2").arg(Util::bytes(done), Util::bytes(total)));
            });
            connect(&dl, &Downloader::finished, self, [self] { self->m_dl.disconnect(self); self->unpack(); });
            connect(&dl, &Downloader::failed, self, [self](const QString &m) { self->fail(m); });
            dl.start(missing);
        }, Qt::QueuedConnection);
    });
}

static QString extractNative(const McVersion::Native &n, const QString &dir)
{
    archive *a = archive_read_new();
    archive_read_support_format_zip(a);
    QString error;
    if (archive_read_open_filename(a, QFile::encodeName(n.jar).constData(), 65536) != ARCHIVE_OK)
        error = QString::fromUtf8(archive_error_string(a));
    archive_entry *e = nullptr;
    int r = ARCHIVE_OK;
    while (error.isEmpty() && (r = archive_read_next_header(a, &e)) == ARCHIVE_OK) {
        const char *raw = archive_entry_pathname(e);
        const QString name = raw ? QFile::decodeName(raw) : QString();
        if (archive_entry_filetype(e) != AE_IFREG || !name.endsWith(QLatin1String(".so"))) continue;
        bool skip = false;
        for (const QString &x : n.exclude) skip = skip || name.startsWith(x);
        const QString to = Util::safeJoin(dir, name);
        if (skip || to.isEmpty()) continue;
        QByteArray data;
        char buf[65536];
        la_ssize_t got;
        while ((got = archive_read_data(a, buf, sizeof buf)) > 0) {
            data.append(buf, got);
            if (data.size() > 256 * 1024 * 1024) { got = -1; break; }
        }
        if (got < 0) error = QStringLiteral("damaged archive");
        else Util::writeFile(to, data, &error);
    }
    if (error.isEmpty() && r != ARCHIVE_EOF && r != ARCHIVE_OK) error = QString::fromUtf8(archive_error_string(a));
    archive_read_free(a);
    return error;
}

void Installer::unpack()
{
    emit progress(-1, tr("Finishing up"));
    QPointer<Installer> self(this);
    QThreadPool::globalInstance()->start([self, natives = m_natives, copies = m_copies, links = m_links, marker = m_javaMarker,
                                          dir = m_out.nativesDir, verify = m_req.verify, gen = m_gen] {
        QString error;
        QDir().mkpath(dir);
        for (const auto &n : natives)
            if (error.isEmpty()) error = extractNative(n, dir);
        for (const auto &c : copies) {
            if (!error.isEmpty() || (!verify && QFileInfo::exists(c.second) && QFileInfo(c.second).size() == QFileInfo(c.first).size())) continue;
            QDir().mkpath(QFileInfo(c.second).path());
            QFile::remove(c.second);
            if (!QFile::copy(c.first, c.second)) error = QStringLiteral("couldn't write %1").arg(c.second);
        }
        for (const auto &l : links) {
            QDir().mkpath(QFileInfo(l.first).path());
            QFile::remove(l.first);
            if (error.isEmpty() && !QFile::link(l.second, l.first)) error = QStringLiteral("couldn't write %1").arg(l.first);
        }
        if (error.isEmpty() && !marker.isEmpty()) Util::writeFile(marker, "ok\n", &error);
        QMetaObject::invokeMethod(qApp, [self, error, gen] {
            if (!self || self->m_gen != gen) return;
            if (!error.isEmpty()) { self->fail(tr("Setting up the files failed: %1").arg(error)); return; }
            self->runProcessors();
        }, Qt::QueuedConnection);
    });
}
