#include "schematics.h"
#include "content.h"
#include "filepicker.h"
#include "instances.h"
#include "util.h"
#include "worlds.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QPointer>
#include <QThreadPool>
#include <QtEndian>
#include <algorithm>
#include <cmath>

const QStringList &Schematics::globs()
{
    static const QStringList g{ QStringLiteral("*.litematic"), QStringLiteral("*.schem"), QStringLiteral("*.schematic"), QStringLiteral("*.nbt") };
    return g;
}

Schematics::Schematics(InstanceStore *store, QObject *parent) : QAbstractListModel(parent), m_store(store)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(400);
    connect(&m_debounce, &QTimer::timeout, this, &Schematics::refresh);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, &m_debounce, qOverload<>(&QTimer::start));
}

QString Schematics::dir(const QString &id) const { return Util::path(QStringLiteral("instances/%1/minecraft/schematics").arg(id)); }

QHash<int, QByteArray> Schematics::roleNames() const
{
    return { { Qt::UserRole, "file" }, { Qt::UserRole + 1, "name" }, { Qt::UserRole + 2, "folder" }, { Qt::UserRole + 3, "author" }, { Qt::UserRole + 4, "picture" },
             { Qt::UserRole + 5, "dimensions" }, { Qt::UserRole + 6, "blocks" }, { Qt::UserRole + 7, "size" }, { Qt::UserRole + 8, "ending" } };
}

QVariant Schematics::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= m_list.size()) return {};
    const Item &s = m_list.at(i.row());
    const QFileInfo f(s.file);
    switch (role - Qt::UserRole) {
    case 0: return s.file;
    case 1: return f.completeBaseName();
    case 2: return f.path() == QLatin1String(".") ? QString() : f.path();
    case 3: return s.author;
    case 4: return s.picture;
    case 5: return s.x > 0 ? QStringLiteral("%1 × %2 × %3").arg(s.x).arg(s.y).arg(s.z) : QString();
    case 6: return s.blocks;
    case 7: return Util::bytes(s.size);
    case 8: return f.suffix().toLower();
    }
    return {};
}

void Schematics::setInstance(const QString &id)
{
    if (id == m_instance) return;
    m_instance = id;
    beginResetModel();
    m_list.clear();
    endResetModel();
    refresh();
}

Schematics::Item Schematics::read(const QString &path)
{
    static QMutex lock;
    static QHash<QString, Item> cache;
    const QFileInfo f(path);
    const QString key = f.absoluteFilePath() + u'|' + QString::number(f.size()) + u'|' + QString::number(f.lastModified().toMSecsSinceEpoch());
    { QMutexLocker l(&lock); if (cache.contains(key)) return cache.value(key); }
    Item s;
    s.size = f.size();
    s.date = f.lastModified();
    // The blocks themselves can be many millions of numbers, and nothing here needs them.
    QVariantMap n = Worlds::readNbt(Worlds::gunzip(path), nullptr, { QStringLiteral("Regions"), QStringLiteral("Blocks"), QStringLiteral("BlockData"), QStringLiteral("Data"), QStringLiteral("Palette"),
        QStringLiteral("BlockEntities"), QStringLiteral("TileEntities"), QStringLiteral("Entities"), QStringLiteral("Biomes"), QStringLiteral("blocks"), QStringLiteral("palette"), QStringLiteral("palettes"), QStringLiteral("entities") });
    if (n.contains(QStringLiteral("Schematic"))) n = n.value(QStringLiteral("Schematic")).toMap(); // Sponge's third version
    const QVariantMap about = n.value(QStringLiteral("Metadata")).toMap(), box = about.value(QStringLiteral("EnclosingSize")).toMap();
    const QVariantList size = n.value(QStringLiteral("size")).toList();
    if (!box.isEmpty()) { s.x = box.value(QStringLiteral("x")).toInt(); s.y = box.value(QStringLiteral("y")).toInt(); s.z = box.value(QStringLiteral("z")).toInt(); }
    else if (size.size() == 3) { s.x = size.at(0).toInt(); s.y = size.at(1).toInt(); s.z = size.at(2).toInt(); }
    else { s.x = quint16(n.value(QStringLiteral("Width")).toInt()); s.y = quint16(n.value(QStringLiteral("Height")).toInt()); s.z = quint16(n.value(QStringLiteral("Length")).toInt()); }
    s.author = about.value(QStringLiteral("Author")).toString().simplified().left(80);
    s.blocks = about.value(QStringLiteral("TotalBlocks")).toLongLong();
    // Litematica can keep a square picture inside.
    const QByteArray px = about.value(QStringLiteral("PreviewImageData")).toByteArray();
    if (const int side = int(std::lround(std::sqrt(double(px.size() / 4)))); side >= 8 && qsizetype(side) * side * 4 == px.size()) {
        QImage img(side, side, QImage::Format_ARGB32);
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) img.setPixel(x, y, qFromBigEndian<quint32>(px.constData() + (qsizetype(y) * side + x) * 4));
        QByteArray png;
        QBuffer b(&png);
        b.open(QIODevice::WriteOnly);
        img.save(&b, "PNG");
        s.picture = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
    }
    QMutexLocker l(&lock);
    cache.insert(key, s);
    return s;
}

void Schematics::refresh()
{
    if (!m_watch.directories().isEmpty()) m_watch.removePaths(m_watch.directories());
    const int gen = ++m_gen;
    const Instance *i = m_store->find(m_instance);
    if (!i) { m_busy = false; emit loaded(); return; }
    m_busy = m_list.isEmpty();
    emit loaded();
    QPointer<Schematics> self(this);
    QThreadPool::globalInstance()->start([self, gen, root = dir(m_instance), mods = i->gameDir() + QStringLiteral("/mods/")] {
        QVector<Item> list;
        QStringList folders;
        if (QFileInfo(root).isDir()) folders << root;
        for (QDirIterator it(root, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories); it.hasNext() && folders.size() < 200;) folders << it.next();
        for (const QString &d : std::as_const(folders))
            for (const QFileInfo &f : QDir(d).entryInfoList(globs(), QDir::Files)) {
                Item s = read(f.absoluteFilePath());
                s.file = QDir(root).relativeFilePath(f.absoluteFilePath());
                list << s;
            }
        std::sort(list.begin(), list.end(), [](const Item &a, const Item &b) { return a.file.compare(b.file, Qt::CaseInsensitive) < 0; });
        static const QStringList readers{ QStringLiteral("litematica"), QStringLiteral("forgematica"), QStringLiteral("create"), QStringLiteral("schematica") };
        bool usable = false;
        for (const QString &m : QDir(mods).entryList({ QStringLiteral("*.jar") }, QDir::Files)) usable = usable || readers.contains(Content::known(mods + m, QStringLiteral("mod")).modId);
        QMetaObject::invokeMethod(qApp, [self, gen, list, folders, usable] {
            if (!self || self->m_gen != gen) return;
            self->beginResetModel();
            self->m_list = list;
            self->endResetModel();
            self->m_busy = false;
            self->m_usable = usable;
            if (!folders.isEmpty()) self->m_watch.addPaths(folders);
            emit self->loaded();
        }, Qt::QueuedConnection);
    });
}

QString Schematics::put(const QString &from, const QString &folder, QString *error)
{
    const QFileInfo f(from);
    QDir().mkpath(folder);
    QString name = f.fileName();
    for (int n = 2; QFileInfo::exists(folder + u'/' + name); ++n) {
        const QFileInfo there(folder + u'/' + name);
        if (there.size() == f.size() && Util::sha1OfFile(there.filePath()) == Util::sha1OfFile(from)) return name; // it's there already
        name = QStringLiteral("%1 (%2).%3").arg(f.completeBaseName()).arg(n).arg(f.suffix());
    }
    if (!QFile::copy(from, folder + u'/' + name)) { *error = tr("%1 couldn't be copied.").arg(f.fileName()); return {}; }
    return name;
}

void Schematics::add(const QList<QUrl> &urls)
{
    if (!m_store->find(m_instance)) return;
    int done = 0;
    QString error;
    for (const QUrl &u : urls) {
        const QString path = u.toLocalFile();
        if (!QDir::match(globs(), QFileInfo(path).fileName()) || !QFileInfo(path).isFile()) { error = tr("%1 isn't a schematic.").arg(QFileInfo(path).fileName()); continue; }
        done += !put(path, dir(m_instance), &error).isEmpty();
    }
    if (!error.isEmpty()) emit message(error, true);
    if (done) refresh();
}

void Schematics::pickFile()
{
    FilePicker::open(tr("Add a schematic"), false, tr("Schematics"), globs(), [this](const QString &p) { add({ QUrl::fromLocalFile(p) }); },
                     [this] { emit message(tr("The system file picker isn't available (it needs xdg-desktop-portal)."), true); });
}

void Schematics::rename(const QString &file, const QString &to)
{
    const QString from = Util::safeJoin(dir(m_instance), file);
    QString name = to.trimmed();
    if (from.isEmpty() || !QFileInfo::exists(from) || name.isEmpty()) return;
    if (name.contains(u'/') || name.startsWith(u'.')) { emit message(tr("A name can't have / in it or start with a dot."), true); return; }
    const QString path = QFileInfo(from).path() + u'/' + name + u'.' + QFileInfo(from).suffix();
    if (path == from) return;
    if (QFileInfo::exists(path)) emit message(tr("There's already a file called %1.").arg(QFileInfo(path).fileName()), true);
    else if (!QFile::rename(from, path)) emit message(tr("Couldn't rename %1.").arg(QFileInfo(from).fileName()), true);
    refresh();
}

void Schematics::trash(const QString &file)
{
    const QString path = Util::safeJoin(dir(m_instance), file);
    if (path.isEmpty()) return;
    if (Util::trash(path)) emit message(tr("%1 is in the Trash.").arg(QFileInfo(path).fileName()), false);
    else emit message(tr("Couldn't move it to the Trash."), true);
    refresh();
}

void Schematics::copyTo(const QString &file, const QStringList &instances)
{
    const QString from = Util::safeJoin(dir(m_instance), file);
    if (from.isEmpty() || !QFileInfo::exists(from)) return;
    // In the same folder there
    const QString sub = QFileInfo(file).path();
    int done = 0;
    QString error, last;
    for (const QString &id : instances) {
        const Instance *i = m_store->find(id);
        if (!i || id == m_instance) continue;
        if (put(from, sub == QLatin1String(".") ? dir(id) : dir(id) + u'/' + sub, &error).isEmpty()) continue;
        ++done;
        last = i->name;
    }
    if (!error.isEmpty()) emit message(error, true);
    else if (done) emit message(done == 1 ? tr("%1 is in %2 too.").arg(QFileInfo(file).completeBaseName(), last) : tr("%1 is in %2 more instances.").arg(QFileInfo(file).completeBaseName()).arg(done), false);
}

void Schematics::openFolder()
{
    if (!m_store->find(m_instance)) return;
    QDir().mkpath(dir(m_instance));
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir(m_instance)));
}
