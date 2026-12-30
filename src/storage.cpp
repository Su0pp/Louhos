#include "storage.h"
#include "instances.h"
#include "mcversion.h"
#include "util.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QPointer>
#include <QSet>
#include <QStorageInfo>
#include <QThreadPool>
#include <sys/stat.h>

namespace {
// Room on the disk. A file with several names counts once.
struct Sizer {
    QSet<std::pair<quint64, quint64>> seen;
    qint64 file(const QString &path)
    {
        struct stat s{};
        if (::lstat(QFile::encodeName(path).constData(), &s) || !S_ISREG(s.st_mode)) return 0;
        if (s.st_nlink > 1) {
            const std::pair<quint64, quint64> key(s.st_dev, s.st_ino);
            if (seen.contains(key)) return 0;
            seen.insert(key);
        }
        return qint64(s.st_blocks) * 512;
    }
    qint64 tree(const QString &path)
    {
        if (!QFileInfo(path).isDir() || QFileInfo(path).isSymLink()) return file(path);
        qint64 n = 0;
        QDirIterator it(path, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) n += file(it.next());
        return n;
    }
};

QStringList folders(const QString &path) { return QDir(path).entryList(QDir::Dirs | QDir::NoDotAndDotDot); }

void emptyFolders(const QString &root)
{
    for (const QString &d : folders(root)) {
        if (QFileInfo(root + u'/' + d).isSymLink()) continue;
        emptyFolders(root + u'/' + d);
        QDir().rmdir(root + u'/' + d); // only works when it's empty
    }
}
}

QStringList Storage::unusedDownloads(const QList<Use> &uses)
{
    QStringList out;
    const QString versions = Util::path(QStringLiteral("versions")), loaders = Util::path(QStringLiteral("loaders")), libraries = Util::path(QStringLiteral("libraries")),
                  java = Util::path(QStringLiteral("java")), assets = Util::path(QStringLiteral("assets"));
    QSet<QString> usedVersions, usedLoaders, usedJava, usedLibraries, usedIndexes, usedObjects;
    bool sure = true, forge = false; // sure: every version in use could be read
    auto library = [&](const QString &maven) { if (const QString p = McVersion::mavenPath(maven); !p.isEmpty()) usedLibraries.insert(QDir::cleanPath(libraries + u'/' + p)); };
    for (const Use &u : uses) {
        usedVersions.insert(u.version);
        const QString file = versions + u'/' + u.version + u'/' + u.version + QStringLiteral(".json");
        QJsonObject v = Util::readJson(file);
        if (v.isEmpty()) { sure = sure && !QFileInfo::exists(file); continue; } // not started yet, so nothing is there for it
        usedJava.insert(v.value(QLatin1String("javaVersion")).toObject().value(QLatin1String("component")).toString(QStringLiteral("jre-legacy")));
        QList<QJsonObject> all{ v };
        if (!u.loader.isEmpty()) {
            const QString dir = u.loader + u'/' + u.version + u'-' + u.loaderVersion;
            usedLoaders.insert(dir);
            forge = forge || u.loader == QLatin1String("forge") || u.loader == QLatin1String("neoforge");
            const QString own = loaders + u'/' + dir + QStringLiteral("/version.json");
            const QJsonObject l = Util::readJson(own);
            if (l.isEmpty()) sure = sure && !QFileInfo::exists(own);
            else all << McVersion::merged(v, l);
            // What Forge's installer works with and makes
            const QJsonObject profile = Util::readJson(loaders + u'/' + dir + QStringLiteral("/install_profile.json"));
            library(profile.value(QLatin1String("made")).toString());
            if (!profile.value(QLatin1String("versionInfo")).isObject()) all << QJsonObject{ { "libraries", profile.value(QLatin1String("libraries")) } };
            for (const QJsonValue &d : profile.value(QLatin1String("data")).toObject())
                if (const QString c = d.toObject().value(QLatin1String("client")).toString(); c.startsWith(u'[')) library(c.mid(1, c.size() - 2));
        }
        for (const QJsonObject &o : std::as_const(all)) {
            if (const QString j = o.value(QLatin1String("javaVersion")).toObject().value(QLatin1String("component")).toString(); !j.isEmpty()) usedJava.insert(j);
            const McVersion::Libraries l = McVersion::libraries(o, libraries);
            sure = sure && l.error.isEmpty();
            for (const FileTask &t : l.files) usedLibraries.insert(QDir::cleanPath(t.path));
            for (const QString &p : l.classpath) usedLibraries.insert(QDir::cleanPath(p));
            for (const McVersion::Native &n : l.natives) usedLibraries.insert(QDir::cleanPath(n.jar));
        }
        const QString index = v.value(QLatin1String("assetIndex")).toObject().value(QLatin1String("id")).toString();
        if (index.isEmpty()) continue;
        usedIndexes.insert(index);
        const QString list = assets + QStringLiteral("/indexes/") + index + QStringLiteral(".json");
        const QJsonObject o = Util::readJson(list);
        if (o.isEmpty()) sure = sure && !QFileInfo::exists(list);
        for (const QJsonValue &x : o.value(QLatin1String("objects")).toObject()) usedObjects.insert(x.toObject().value(QLatin1String("hash")).toString().toLower());
    }
    for (const QString &d : folders(versions)) if (!usedVersions.contains(d)) out << versions + u'/' + d;
    for (const QString &k : { QStringLiteral("fabric"), QStringLiteral("quilt"), QStringLiteral("forge"), QStringLiteral("neoforge") })
        for (const QString &d : folders(loaders + u'/' + k)) if (!usedLoaders.contains(k + u'/' + d)) out << loaders + u'/' + k + u'/' + d;
    if (!sure) return out; // a file that can't be read may need any of the rest
    for (const QString &d : folders(java)) if (!usedJava.contains(d)) out << java + u'/' + d << java + u'/' + d + QStringLiteral(".json");
    // Forge's installer makes more than it lists, so while there's a Forge the families it works in stay.
    static const QStringList forges{ "net/minecraftforge/", "net/neoforged/", "net/minecraft/", "de/oceanlabs/", "cpw/mods/" };
    QDirIterator lib(libraries, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (lib.hasNext()) {
        const QString f = QDir::cleanPath(lib.next()), rel = f.mid(libraries.size() + 1);
        if (usedLibraries.contains(f) || (forge && std::any_of(forges.cbegin(), forges.cend(), [&](const QString &p) { return rel.startsWith(p); }))) continue;
        out << f;
    }
    QDirIterator obj(assets + QStringLiteral("/objects"), QDir::Files, QDirIterator::Subdirectories);
    while (obj.hasNext()) { const QString f = obj.next(); if (!usedObjects.contains(obj.fileName().toLower())) out << f; }
    for (const QString &f : QDir(assets + QStringLiteral("/indexes")).entryList({ QStringLiteral("*.json") }, QDir::Files))
        if (!usedIndexes.contains(f.chopped(5))) out << assets + QStringLiteral("/indexes/") + f;
    for (const QString &d : folders(assets + QStringLiteral("/virtual"))) if (!usedIndexes.contains(d)) out << assets + QStringLiteral("/virtual/") + d;
    return out;
}

QStringList Storage::oldLogs(const QString &id)
{
    QStringList out;
    const QString game = Util::path(QStringLiteral("instances/%1/minecraft").arg(id));
    for (const auto &[dir, name] : { std::pair{ QStringLiteral("/logs/"), QStringLiteral("*.gz") }, { QStringLiteral("/crash-reports/"), QStringLiteral("*.txt") }, { QStringLiteral("/"), QStringLiteral("hs_err_pid*.log") } })
        for (const QString &f : QDir(game + dir).entryList({ name }, QDir::Files)) out << game + dir + f;
    return out;
}

QList<Storage::Use> Storage::uses() const
{
    QList<Use> out;
    for (const QString &id : m_store->ids()) { const Instance *i = m_store->find(id); out << Use{ i->version, i->loader, i->loaderVersion }; }
    return out;
}

void Storage::scan()
{
    if (m_cleaning) return;
    m_busy = true;
    emit changed();
    QList<std::pair<QString, QString>> list;
    for (const QString &id : m_store->ids()) list << std::pair(id, m_store->find(id)->name);
    QPointer<Storage> self(this);
    QThreadPool::globalInstance()->start([self, list, uses = uses(), gen = ++m_gen] {
        Sizer size;
        QVariantMap common, spare;
        qint64 total = 0, logs = 0, undo = 0, downloads = 0;
        for (const char *d : { "versions", "libraries", "assets", "java", "loaders" }) {
            const qint64 n = size.tree(Util::path(QLatin1String(d)));
            total += n;
            const QString key = QLatin1String(d) == QLatin1String("loaders") ? QStringLiteral("libraries") : QString(QLatin1String(d)); // few and small
            common.insert(key, common.value(key).toDouble() + double(n));
        }
        QVariantList rows;
        for (const auto &[id, name] : list) {
            const QString root = Util::path(QStringLiteral("instances/")) + id, game = root + QStringLiteral("/minecraft/");
            const qint64 mods = size.tree(game + QStringLiteral("mods")), worlds = size.tree(game + QStringLiteral("saves")), shots = size.tree(game + QStringLiteral("screenshots")),
                         backups = size.tree(root + QStringLiteral("/backups"));
            // Everything there is, less what's counted: a second walk with its own memory of files.
            Sizer again;
            const qint64 all = again.tree(root), kept = size.tree(root + QStringLiteral("/.history"));
            for (const QString &f : oldLogs(id)) logs += Sizer().file(f);
            undo += kept;
            total += all;
            rows << QVariantMap{ { "id", id }, { "name", name }, { "size", double(all) }, { "mods", double(mods) }, { "worlds", double(worlds) }, { "backups", double(backups) }, { "shots", double(shots) },
                                 { "other", double(qMax<qint64>(0, all - mods - worlds - shots - backups)) } };
        }
        Sizer fresh;
        for (const QString &p : unusedDownloads(uses)) downloads += fresh.tree(p);
        std::sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) { return a.toMap().value(QStringLiteral("size")).toDouble() > b.toMap().value(QStringLiteral("size")).toDouble(); });
        spare = { { "downloads", double(downloads) }, { "logs", double(logs) }, { "undo", double(undo) } };
        const double free = double(QStorageInfo(Util::dataDir()).bytesAvailable());
        QMetaObject::invokeMethod(qApp, [=] {
            if (!self || self->m_gen != gen) return;
            self->m_busy = false;
            self->m_total = double(total);
            self->m_free = free;
            self->m_instances = rows;
            self->m_common = common;
            self->m_spare = spare;
            emit self->changed();
        }, Qt::QueuedConnection);
    });
}

void Storage::clean(const QStringList &what)
{
    if (m_cleaning || what.isEmpty()) return;
    for (const QString &id : m_store->ids())
        if (const Instance *i = m_store->find(id); i->state != QLatin1String("idle")) { emit message(tr("%1 is in use. Try again when it's done.").arg(i->name), true); return; }
    m_cleaning = m_busy = true;
    ++m_gen;
    emit changed();
    QPointer<Storage> self(this);
    QThreadPool::globalInstance()->start([self, what, ids = m_store->ids(), uses = uses()] {
        QStringList gone;
        if (what.contains(QLatin1String("downloads"))) gone << unusedDownloads(uses);
        for (const QString &id : ids) {
            if (what.contains(QLatin1String("logs"))) gone << oldLogs(id);
            if (what.contains(QLatin1String("undo"))) gone << Util::path(QStringLiteral("instances/%1/.history").arg(id));
        }
        const double before = double(QStorageInfo(Util::dataDir()).bytesAvailable());
        int wrong = 0;
        for (const QString &p : std::as_const(gone)) {
            const QFileInfo f(p);
            if (!f.exists() && !f.isSymLink()) continue;
            wrong += f.isDir() && !f.isSymLink() ? !QDir(p).removeRecursively() : !QFile::remove(p);
        }
        for (const char *d : { "libraries", "assets/objects" }) emptyFolders(Util::path(QLatin1String(d)));
        const double after = double(QStorageInfo(Util::dataDir()).bytesAvailable());
        QMetaObject::invokeMethod(qApp, [self, wrong, freed = after - before] {
            if (!self) return;
            self->m_cleaning = false;
            if (wrong) emit self->message(tr("%1 files couldn't be removed.").arg(wrong), true);
            else emit self->message(freed > 1024 * 1024 ? tr("%1 is free again.").arg(Util::bytes(qint64(freed))) : tr("Cleaned up."), false);
            self->scan();
        }, Qt::QueuedConnection);
    });
}
