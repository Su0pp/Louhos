#include "installer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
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
    emit progress(-1, tr("Getting ready"));

    FileTask t;
    t.path = Util::safeJoin(Util::path(QStringLiteral("versions")), r.id + QLatin1Char('/') + r.id + QStringLiteral(".json"));
    t.url = r.url;
    t.sha1 = r.sha1;
    if (t.path.isEmpty()) { fail(tr("That isn't a usable version name.")); return; }
    fetchJson(t, true, [this](const QJsonObject &v) { gotVersion(v); });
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

void Installer::gotVersion(const QJsonObject &v)
{
    m_out.version = v;
    const QString lib = Util::path(QStringLiteral("libraries"));
    const McVersion::Libraries libs = McVersion::libraries(v, lib);
    if (!libs.error.isEmpty()) { fail(libs.error); return; }
    m_tasks = libs.files;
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
    m_out.classpath << jar;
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
                && (!verify || t.sha1.isEmpty() || Util::sha1OfFile(t.path) == t.sha1))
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
                                          dir = m_out.nativesDir, gen = m_gen] {
        QString error;
        QDir().mkpath(dir);
        for (const auto &n : natives)
            if (error.isEmpty()) error = extractNative(n, dir);
        for (const auto &c : copies) {
            if (!error.isEmpty() || (QFileInfo::exists(c.second) && QFileInfo(c.second).size() == QFileInfo(c.first).size())) continue;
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
            const Installed out = self->m_out;
            emit self->finished(out);
        }, Qt::QueuedConnection);
    });
}
