#include "worlds.h"
#include "filepicker.h"
#include "instances.h"
#include "packs.h"
#include "util.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <QRegularExpression>
#include <QThreadPool>
#include <QtEndian>
#include <archive.h>
#include <archive_entry.h>

// ---- level.dat

QByteArray Worlds::gunzip(const QString &file, qsizetype most)
{
    QByteArray out;
    archive *a = archive_read_new();
    archive_read_support_filter_gzip(a);
    archive_read_support_format_raw(a);
    archive_entry *e = nullptr;
    if (archive_read_open_filename(a, QFile::encodeName(file).constData(), 16384) == ARCHIVE_OK && archive_read_next_header(a, &e) == ARCHIVE_OK) {
        char buf[16384];
        la_ssize_t n;
        while ((n = archive_read_data(a, buf, sizeof buf)) > 0 && out.size() < most) out.append(buf, n);
    }
    archive_read_free(a);
    return out;
}

namespace {
struct Nbt {
    const QByteArray &d;
    qsizetype at = 0;
    bool bad = false;
    QStringList without{};
    bool raw = false;
    QVariant list(qint64 bytes)
    {
        const qsizetype from = at;
        skip(bytes);
        return bad ? QVariant() : QVariant(QByteArray::fromRawData(d.constData() + from, qsizetype(bytes)));
    }
    template<typename T> T num()
    {
        if (at + qsizetype(sizeof(T)) > d.size()) { bad = true; return {}; }
        const T v = qFromBigEndian<T>(d.constData() + at);
        at += sizeof(T);
        return v;
    }
    QString text()
    {
        const quint16 n = num<quint16>();
        if (bad || at + n > d.size()) { bad = true; return {}; }
        const QString s = QString::fromUtf8(d.constData() + at, n);
        at += n;
        return s;
    }
    void skip(qint64 n) { if (n < 0 || at + n > d.size()) bad = true; else at += n; }
    void pass(int type, int depth)
    {
        if (depth > 64) bad = true;
        if (bad) return;
        static constexpr int plain[] = { 0, 1, 2, 4, 8, 4, 8 };
        if (type >= 1 && type <= 6) skip(plain[type]);
        else if (type == 8) skip(num<quint16>());
        else if (type == 9) {
            const int t = num<qint8>();
            const qint32 n = num<qint32>();
            if (t >= 1 && t <= 6) skip(qint64(n) * plain[t]);
            else for (qint32 i = 0; i < n && !bad; ++i) { if (t == 0) bad = true; pass(t, depth + 1); }
        } else if (type == 10) {
            while (!bad) {
                const int t = num<qint8>();
                if (t == 0 || bad) break;
                skip(num<quint16>());
                pass(t, depth + 1);
            }
        } else if (type == 7 || type == 11 || type == 12) skip(qint64(num<qint32>()) * (type == 7 ? 1 : type == 11 ? 4 : 8));
        else bad = true;
    }
    QVariant value(int type, int depth)
    {
        if (depth > 64) bad = true;
        if (bad) return {};
        switch (type) {
        case 1: return int(num<qint8>());
        case 2: return int(num<qint16>());
        case 3: return num<qint32>();
        case 4: return qlonglong(num<qint64>());
        case 5: skip(4); return {};
        case 6: skip(8); return {};
        case 7: if (raw) return list(num<qint32>()); skip(num<qint32>()); return {};
        case 8: return text();
        case 9: {
            const int t = num<qint8>();
            const qint32 n = num<qint32>();
            QVariantList l;
            for (qint32 i = 0; i < n && !bad; ++i) {
                if (t == 0) { bad = true; break; }
                l << value(t, depth + 1);
            }
            return l;
        }
        case 10: {
            QVariantMap m;
            while (!bad) {
                const int t = num<qint8>();
                if (t == 0 || bad) break;
                const QString k = text();
                if (without.contains(k)) { pass(t, depth + 1); continue; }
                m.insert(k, value(t, depth + 1));
            }
            return m;
        }
        case 11: if (raw) return list(qint64(num<qint32>()) * 4); { // small ones can be a picture
            const qint64 n = num<qint32>();
            const qsizetype from = at;
            skip(n * 4);
            return bad || n > 512 * 512 || without.isEmpty() ? QVariant() : QVariant(QByteArray(d.constData() + from, qsizetype(n * 4)));
        }
        case 12: if (raw) return list(qint64(num<qint32>()) * 8); skip(qint64(num<qint32>()) * 8); return {};
        }
        bad = true;
        return {};
    }
};
}

QVariantMap Worlds::readNbt(const QByteArray &data, bool *ok, const QStringList &without)
{
    Nbt n{ data };
    n.without = without;
    QVariantMap m;
    if (n.num<qint8>() == 10) { n.text(); m = n.value(10, 0).toMap(); }
    else n.bad = true;
    if (ok) *ok = !n.bad;
    return n.bad && without.isEmpty() ? QVariantMap() : m;
}

QVariantMap Worlds::readNbtRaw(const QByteArray &data, bool *ok, const QStringList &without)
{
    Nbt n{ data };
    n.without = without;
    n.raw = true;
    QVariantMap m;
    if (n.num<qint8>() == 10) { n.text(); m = n.value(10, 0).toMap(); }
    else n.bad = true;
    *ok = !n.bad;
    return m;
}

Worlds::World Worlds::read(const QString &dir)
{
    World w;
    w.folder = QFileInfo(dir).fileName();
    const QString file = dir + QStringLiteral("/level.dat");
    if (!QFileInfo::exists(file)) return w;
    const QVariantMap d = readNbt(gunzip(file)).value(QStringLiteral("Data")).toMap();
    w.name = d.value(QStringLiteral("LevelName")).toString();
    if (w.name.isEmpty()) w.name = w.folder; // damaged, but still theirs to keep
    if (d.isEmpty()) return w;
    if (const qint64 t = d.value(QStringLiteral("LastPlayed")).toLongLong()) w.played = QDateTime::fromMSecsSinceEpoch(t);
    w.version = d.value(QStringLiteral("Version")).toMap().value(QStringLiteral("Name")).toString();
    // Since 26.1 difficulty is a word in a group of its own.
    const QVariantMap set = d.value(QStringLiteral("difficulty_settings")).toMap();
    const bool hard = set.isEmpty() ? d.value(QStringLiteral("hardcore")).toInt() : set.value(QStringLiteral("hardcore")).toInt();
    static const QStringList levels{ QStringLiteral("peaceful"), QStringLiteral("easy"), QStringLiteral("normal"), QStringLiteral("hard") };
    int level = set.isEmpty() ? d.value(QStringLiteral("Difficulty"), -1).toInt() : int(levels.indexOf(set.value(QStringLiteral("difficulty")).toString()));
    const QStringList modes{ tr("Survival"), tr("Creative"), tr("Adventure"), tr("Spectator") }, names{ tr("Peaceful"), tr("Easy"), tr("Normal"), tr("Hard") };
    w.mode = hard ? tr("Hardcore") : modes.value(d.value(QStringLiteral("GameType")).toInt());
    if (!hard && level >= 0 && d.value(QStringLiteral("GameType")).toInt() != 1) w.mode += QStringLiteral(", ") + names.value(level).toLower();
    if (QFileInfo::exists(dir + QStringLiteral("/icon.png"))) w.icon = dir + QStringLiteral("/icon.png");
    return w;
}

// ---- The list

Worlds::Worlds(InstanceStore *store, QObject *parent) : QAbstractListModel(parent), m_store(store)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(500);
    connect(&m_debounce, &QTimer::timeout, this, &Worlds::refresh);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, &m_debounce, qOverload<>(&QTimer::start));
    connect(store, &InstanceStore::instanceChanged, this, [this](const QString &id) { if (id == m_instance) emit placeChanged(); });
}

Worlds::~Worlds() { if (m_measuring) *m_measuring = true; for (const Stop &s : std::as_const(m_jobs)) *s = true; }

QString Worlds::saves(const QString &id) const { return Util::path(QStringLiteral("instances/%1/minecraft/saves").arg(id)); }
QString Worlds::store(const QString &id) const { return Util::path(QStringLiteral("instances/%1/backups").arg(id)); }

QHash<int, QByteArray> Worlds::roleNames() const
{
    return { { Qt::UserRole, "folder" }, { Qt::UserRole + 1, "name" }, { Qt::UserRole + 2, "mode" }, { Qt::UserRole + 3, "version" }, { Qt::UserRole + 4, "icon" },
             { Qt::UserRole + 5, "played" }, { Qt::UserRole + 6, "size" }, { Qt::UserRole + 7, "backupCount" }, { Qt::UserRole + 8, "gone" } };
}

QVariant Worlds::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= m_list.size()) return {};
    const World &w = m_list.at(i.row());
    switch (role - Qt::UserRole) {
    case 0: return w.folder;
    case 1: return w.name;
    case 2: return w.mode;
    case 3: return w.version;
    case 4: return w.icon;
    case 5: return w.played;
    case 6: return w.size > 0 ? Util::bytes(w.size) : QString();
    case 7: return w.backups;
    case 8: return w.gone;
    }
    return {};
}

void Worlds::setInstance(const QString &id)
{
    if (id == m_instance) return;
    m_instance = id;
    beginResetModel();
    m_list.clear();
    endResetModel();
    emit placeChanged();
    refresh();
}

bool Worlds::canOpen() const
{
    const Instance *i = m_store->find(m_instance);
    if (!i || i->type.startsWith(QLatin1String("old_"))) return false;
    static const QRegularExpression week(QStringLiteral("^(\\d\\d)w(\\d\\d)"));
    if (const auto m = week.match(i->version); m.hasMatch()) return m.captured(1).toInt() * 100 + m.captured(2).toInt() >= 2314;
    return Util::compareVersions(i->version, QStringLiteral("1.20")) >= 0;
}

void Worlds::refresh()
{
    if (!m_watch.directories().isEmpty()) m_watch.removePaths(m_watch.directories());
    const int gen = ++m_gen;
    if (m_instance.isEmpty()) return;
    const QString dir = saves(m_instance), backups = store(m_instance);
    if (QFileInfo(dir).isDir()) m_watch.addPath(dir);
    m_busy = m_list.isEmpty();
    emit loaded();
    QPointer<Worlds> self(this);
    QThreadPool::globalInstance()->start([self, gen, dir, backups] {
        QVector<World> list;
        QSet<QString> seen;
        for (const QFileInfo &f : QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            World w = read(f.absoluteFilePath());
            if (w.name.isEmpty()) continue;
            seen.insert(w.folder);
            list << w;
        }
        for (const QString &n : QDir(backups).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const int count = int(QDir(backups + u'/' + n).entryList({ QStringLiteral("*.zip") }, QDir::Files).size());
            if (!count) continue;
            if (!seen.contains(n)) {
                World w;
                w.folder = w.name = n;
                w.gone = true;
                list << w;
            }
            for (World &w : list)
                if (w.folder == n) w.backups = count;
        }
        std::stable_sort(list.begin(), list.end(), [](const World &a, const World &b) { return a.gone != b.gone ? b.gone : a.played > b.played; });
        QMetaObject::invokeMethod(qApp, [self, gen, list] {
            if (!self || self->m_gen != gen) return;
            QHash<QString, qint64> before;
            for (const World &w : std::as_const(self->m_list)) before.insert(w.folder, w.size);
            self->beginResetModel();
            self->m_list = list;
            for (World &w : self->m_list) w.size = before.value(w.folder);
            self->endResetModel();
            self->m_busy = false;
            emit self->loaded();
            self->measure();
        }, Qt::QueuedConnection);
    });
}

void Worlds::setSizes(bool on)
{
    if (on == m_sizes) return;
    m_sizes = on;
    if (on && !m_busy) measure();
}

void Worlds::measure()
{
    if (m_measuring) *m_measuring = true;
    if (!m_sizes || m_list.isEmpty()) return;
    m_measuring = std::make_shared<std::atomic<bool>>(false);
    QStringList folders;
    for (const World &w : std::as_const(m_list)) if (!w.gone) folders << w.folder;
    QPointer<Worlds> self(this);
    QThreadPool::globalInstance()->start([self, stop = m_measuring, folders, dir = saves(m_instance)] {
        for (const QString &n : folders) {
            qint64 size = 0;
            QDirIterator it(dir + u'/' + n, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
            while (it.hasNext() && !*stop) { it.next(); size += it.fileInfo().size(); }
            if (*stop) return;
            QMetaObject::invokeMethod(qApp, [self, stop, n, size] {
                if (!self || *stop) return;
                for (int i = 0; i < self->m_list.size(); ++i)
                    if (World &w = self->m_list[i]; w.folder == n && w.size != size) { w.size = size; emit self->dataChanged(self->index(i), self->index(i)); }
            }, Qt::QueuedConnection);
        }
    });
}

// ---- Backups

QString Worlds::writeZip(const QString &dir, const QString &zip, const Stop &stop, const std::function<void(double)> &progress)
{
    const QString base = QFileInfo(dir).fileName(), part = zip + QStringLiteral(".part");
    QVector<QPair<QString, qint64>> files;
    qint64 total = 0, done = 0;
    QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        if (it.fileName() == QLatin1String("session.lock")) continue;
        files << qMakePair(it.filePath(), it.fileInfo().size());
        total += it.fileInfo().size();
    }
    if (files.isEmpty()) return tr("there's nothing in it");
    QDir().mkpath(QFileInfo(zip).path());
    archive *a = archive_write_new();
    archive_write_set_format_zip(a);
    archive_write_set_options(a, "zip:compression-level=1"); // most of a world is compressed already
    QString error;
    if (archive_write_open_filename(a, QFile::encodeName(part).constData()) != ARCHIVE_OK) error = QString::fromUtf8(archive_error_string(a));
    for (const auto &f : std::as_const(files)) {
        if (!error.isEmpty() || *stop) break;
        QFile in(f.first);
        if (!in.open(QIODevice::ReadOnly)) { error = tr("couldn't read %1").arg(f.first); break; }
        archive_entry *e = archive_entry_new();
        archive_entry_set_pathname(e, QFile::encodeName(base + u'/' + QDir(dir).relativeFilePath(f.first)).constData());
        archive_entry_set_size(e, in.size());
        archive_entry_set_filetype(e, AE_IFREG);
        archive_entry_set_perm(e, 0644);
        archive_entry_set_mtime(e, QFileInfo(in).lastModified().toSecsSinceEpoch(), 0);
        if (archive_write_header(a, e) != ARCHIVE_OK) error = QString::fromUtf8(archive_error_string(a));
        archive_entry_free(e);
        while (error.isEmpty() && !in.atEnd() && !*stop) {
            const QByteArray d = in.read(1 << 20);
            if (d.isEmpty() || archive_write_data(a, d.constData(), size_t(d.size())) < 0) error = d.isEmpty() ? tr("couldn't read %1").arg(f.first) : QString::fromUtf8(archive_error_string(a));
            done += d.size();
            progress(total > 0 ? double(done) / double(total) : 1);
        }
    }
    if (archive_write_close(a) != ARCHIVE_OK && error.isEmpty()) error = QString::fromUtf8(archive_error_string(a));
    archive_write_free(a);
    if (*stop && error.isEmpty()) error = QStringLiteral("stopped");
    if (error.isEmpty() && !QFile::rename(part, zip)) error = tr("couldn't write %1").arg(zip);
    if (!error.isEmpty()) QFile::remove(part);
    return error;
}

void Worlds::run(const QString &id, const QString &text, const std::function<QString(const Stop &, const std::function<void(double, QString)> &)> &work,
                 const std::function<void(const QString &)> &then)
{
    const Instance *i = m_store->find(id);
    if (!i || i->state != QLatin1String("idle")) {
        if (i) emit message(tr("Close %1 first.").arg(i->name), true);
        then(QStringLiteral("stopped"));
        return;
    }
    const Stop stop = std::make_shared<std::atomic<bool>>(false);
    m_jobs.insert(id, stop);
    m_store->setState(id, QStringLiteral("preparing"), -1, text);
    emit jobsChanged();
    QPointer<Worlds> self(this);
    QThreadPool::globalInstance()->start([self, id, stop, work, then, text] {
        double shown = -1;
        const QString error = work(stop, [&](double p, const QString &t) {
            if (p >= shown && p - shown < 0.01 && p < 1) return;
            shown = p;
            QMetaObject::invokeMethod(qApp, [self, id, stop, p, t, text] {
                if (self && !*stop && self->m_jobs.value(id) == stop) self->m_store->setState(id, QStringLiteral("preparing"), p, t.isEmpty() ? text : t);
            }, Qt::QueuedConnection);
        });
        QMetaObject::invokeMethod(qApp, [self, id, stop, error, then] {
            if (!self) return;
            if (self->m_jobs.value(id) == stop) {
                self->m_jobs.remove(id);
                self->m_store->setState(id, QStringLiteral("idle"));
            }
            if (id == self->m_instance) self->refresh();
            then(*stop ? QStringLiteral("stopped") : error);
            emit self->jobsChanged();
        }, Qt::QueuedConnection);
    });
}

bool Worlds::cancel(const QString &id)
{
    const Stop s = m_jobs.value(id);
    if (!s) return false;
    *s = true;
    m_store->setState(id, QStringLiteral("preparing"), -1, tr("Stopping"));
    return true;
}

// A name that isn't taken, even for two in the same second.
static QString stamp(const QString &dir, const QString &note = {})
{
    QDateTime t = QDateTime::currentDateTime();
    const QString form = QStringLiteral("yyyy-MM-dd_HH-mm-ss");
    while (!QDir(dir).entryList({ t.toString(form) + u'*' }).isEmpty()) t = t.addSecs(1);
    return dir + u'/' + t.toString(form) + (note.isEmpty() ? QString() : u'_' + note) + QStringLiteral(".zip");
}

void Worlds::backup(const QString &folder)
{
    const QString dir = Util::safeJoin(saves(m_instance), folder), to = Util::safeJoin(store(m_instance), folder);
    if (dir.isEmpty() || to.isEmpty()) return;
    run(m_instance, tr("Backing up"), [dir, zip = stamp(to)](const Stop &s, const auto &p) { return writeZip(dir, zip, s, [&](double d) { p(d, {}); }); },
        [this, name = read(dir).name](const QString &e) {
        if (e.isEmpty()) emit message(tr("%1 is backed up.").arg(name), false);
        else if (e != QLatin1String("stopped")) emit message(tr("%1 couldn't be backed up: %2").arg(name, e), true);
    });
}

void Worlds::backupAll(const QString &id, const QString &note, const std::function<void(bool)> &then)
{
    const QString from = saves(id), to = store(id);
    QStringList worlds;
    for (const QString &n : QDir(from).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (QFileInfo::exists(from + u'/' + n + QStringLiteral("/level.dat"))) worlds << n;
    if (worlds.isEmpty()) { then(true); return; }
    run(id, tr("Backing up worlds"), [=](const Stop &s, const auto &p) {
        QString error;
        for (int i = 0; i < worlds.size() && error.isEmpty(); ++i)
            error = writeZip(from + u'/' + worlds.at(i), stamp(to + u'/' + worlds.at(i), note), s,
                             [&](double d) { p((i + d) / worlds.size(), {}); });
        return error;
    }, [this, then](const QString &e) {
        if (!e.isEmpty() && e != QLatin1String("stopped")) emit message(tr("The worlds couldn't be backed up, so nothing was changed: %1").arg(e), true);
        then(e.isEmpty());
    });
}

void Worlds::backupPlayed(const QString &id, const QDateTime &since)
{
    const Instance *i = m_store->find(id);
    if (!i || i->backupKeep <= 0) return;
    const QString from = saves(id), to = store(id);
    QStringList worlds;
    for (const QString &n : QDir(from).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (QFileInfo(from + u'/' + n + QStringLiteral("/level.dat")).lastModified() >= since) worlds << n;
    if (worlds.isEmpty()) return;
    run(id, tr("Backing up"), [=, keep = i->backupKeep](const Stop &s, const auto &p) {
        for (int k = 0; k < worlds.size(); ++k) {
            const QString place = to + u'/' + worlds.at(k);
            const QString error = writeZip(from + u'/' + worlds.at(k), stamp(place, QStringLiteral("auto")), s, [&](double d) { p((k + d) / worlds.size(), {}); });
            if (!error.isEmpty()) return error;
            // Only automatic ones are thinned out, and only once there's a newer one.
            const QStringList old = QDir(place).entryList({ QStringLiteral("*_auto.zip") }, QDir::Files, QDir::Name | QDir::Reversed);
            for (int n = keep; n < old.size(); ++n) QFile::remove(place + u'/' + old.at(n));
        }
        return QString();
    }, [this](const QString &e) {
        if (!e.isEmpty() && e != QLatin1String("stopped")) emit message(tr("The automatic backup didn't work: %1").arg(e), true);
    });
}

QVariantList Worlds::backups(const QString &folder) const
{
    QVariantList out;
    const QString dir = Util::safeJoin(store(m_instance), folder);
    if (dir.isEmpty()) return out;
    for (const QFileInfo &f : QDir(dir).entryInfoList({ QStringLiteral("*.zip") }, QDir::Files, QDir::Name | QDir::Reversed)) {
        const QString n = f.completeBaseName(), note = n.section(u'_', 2);
        const QDateTime t = QDateTime::fromString(n.section(u'_', 0, 1), QStringLiteral("yyyy-MM-dd_HH-mm-ss"));
        out << QVariantMap{ { "file", f.fileName() }, { "date", QLocale(QLocale::English).toString(t.isValid() ? t : f.lastModified(), QStringLiteral("d MMM yyyy, HH:mm")) },
                            { "size", Util::bytes(f.size()) },
                            { "kind", note == QLatin1String("auto") ? tr("Automatic") : note.isEmpty() ? tr("Made by you")
                                        : note == QLatin1String("modpack update") ? tr("Before a modpack update") : tr("Before changing to %1").arg(note) } };
    }
    return out;
}

void Worlds::restore(const QString &folder, const QString &file)
{
    const QString to = Util::safeJoin(saves(m_instance), folder), zip = Util::safeJoin(store(m_instance), folder + u'/' + file);
    if (to.isEmpty() || zip.isEmpty()) return;
    run(m_instance, tr("Restoring"), [to, zip, root = saves(m_instance), folder](const Stop &s, const auto &) {
        const QString temp = root + QStringLiteral("/.louhos-restore");
        QDir(temp).removeRecursively();
        QString error = Util::extractZip(zip, [&](const QString &n) { return *s ? QString() : Util::safeJoin(temp, n); });
        const QString made = temp + u'/' + folder;
        if (error.isEmpty() && *s) error = QStringLiteral("stopped");
        if (error.isEmpty() && !QFileInfo::exists(made + QStringLiteral("/level.dat"))) error = tr("there's no world in it");
        // The world as it is now goes to the Trash, so this can be undone.
        if (error.isEmpty() && QFileInfo::exists(to) && !Util::trash(to)) error = tr("the current world couldn't be moved to the Trash");
        if (error.isEmpty() && !QFile::rename(made, to)) error = tr("couldn't write %1").arg(to);
        QDir(temp).removeRecursively();
        return error;
    }, [this, folder](const QString &e) {
        if (e.isEmpty()) emit message(tr("%1 is restored. The version it replaced is in the Trash.").arg(folder), false);
        else if (e != QLatin1String("stopped")) emit message(tr("%1 couldn't be restored: %2").arg(folder, e), true);
    });
}

void Worlds::removeBackup(const QString &folder, const QString &file)
{
    const QString p = Util::safeJoin(store(m_instance), folder + u'/' + file);
    if (p.isEmpty() || !Util::trash(p)) emit message(tr("Couldn't move the backup to the Trash."), true);
    refresh();
}

void Worlds::trash(const QString &folder)
{
    const Instance *i = m_store->find(m_instance);
    const QString p = Util::safeJoin(saves(m_instance), folder);
    if (!i || p.isEmpty()) return;
    if (i->state != QLatin1String("idle")) { emit message(tr("Close %1 first.").arg(i->name), true); return; }
    const QString name = read(p).name;
    if (Util::trash(p)) emit message(tr("%1 is in the Trash. Its backups are still here.").arg(name), false);
    else emit message(tr("Couldn't move %1 to the Trash.").arg(name), true);
    refresh();
}

void Worlds::add(const QList<QUrl> &urls)
{
    const QString root = saves(m_instance);
    QStringList files;
    for (const QUrl &u : urls) files << u.toLocalFile();
    run(m_instance, tr("Adding"), [root, files](const Stop &s, const auto &p) {
        for (const QString &f : files) {
            const QFileInfo fi(f);
            QString name = fi.isDir() ? fi.fileName() : fi.completeBaseName(), prefix, error;
            if (!fi.isDir()) {
                // The world can be at the top of the zip or in a folder. The level.dat nearest the top is it.
                bool found = false;
                error = Util::extractZip(f, [&](const QString &n) {
                    if (n == QLatin1String("level.dat") || n.endsWith(QLatin1String("/level.dat"))) {
                        const QString pre = n.chopped(9);
                        if (!found || pre.count(u'/') < prefix.count(u'/')) prefix = pre;
                        found = true;
                    }
                    return QString();
                });
                if (error.isEmpty() && !found) error = tr("there's no world in it");
                if (!prefix.isEmpty()) name = prefix.chopped(1).section(u'/', -1);
            } else if (!QFileInfo::exists(f + QStringLiteral("/level.dat"))) error = tr("it isn't a world");
            if (!error.isEmpty()) return tr("%1: %2").arg(fi.fileName(), error);
            QString to = root + u'/' + name;
            for (int n = 2; QFileInfo::exists(to); ++n) to = root + u'/' + name + QStringLiteral(" (%1)").arg(n);
            if (fi.isDir()) error = Packs::copyTree(f, to, false, s, [&](double d) { p(d, {}); });
            else error = Util::extractZip(f, [&](const QString &n) { return n.startsWith(prefix) && !*s ? Util::safeJoin(to, n.mid(prefix.size())) : QString(); });
            if (!error.isEmpty() || *s) { QDir(to).removeRecursively(); return tr("%1: %2").arg(fi.fileName(), error); }
        }
        return QString();
    }, [this](const QString &e) {
        if (e.isEmpty()) emit message(tr("Added."), false);
        else if (e != QLatin1String("stopped")) emit message(tr("Couldn't add %1").arg(e), true);
    });
}

void Worlds::pickFile()
{
    FilePicker::open(tr("Add a world"), false, tr("Zipped worlds"), { QStringLiteral("*.zip") }, [this](const QString &p) { add({ QUrl::fromLocalFile(p) }); },
                     [this] { emit message(tr("The system file picker isn't available (it needs xdg-desktop-portal). You can drop a zip or folder here instead."), true); });
}

void Worlds::openFolder()
{
    QDir().mkpath(saves(m_instance));
    QDesktopServices::openUrl(QUrl::fromLocalFile(saves(m_instance)));
}
