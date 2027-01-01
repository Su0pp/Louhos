#include "instances.h"
#include "filepicker.h"
#include "util.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QUrl>

static QString root() { return Util::path(QStringLiteral("instances")); }
static QString file(const QString &id) { return root() + QLatin1Char('/') + id + QStringLiteral("/instance.json"); }
QString Instance::gameDir() const { return root() + QLatin1Char('/') + id + QStringLiteral("/minecraft"); }

static const QString Unfinished = QStringLiteral("/.unfinished");

QString Instance::picturePath() const { return picture.isEmpty() ? QString() : root() + u'/' + id + u'/' + picture; }

static const char *const Roles[] = { "instanceId", "name", "version", "type", "colour", "iconIndex", "lastPlayed", "playSeconds",
                                     "memoryMb", "window", "width", "height", "javaPath", "javaArgs", "wrapper", "loader", "loaderVersion", "picture", "pack", "packVersion", "backupKeep", "group", "share", "created", "state_", "progress", "status", "gameMode", "mangoHud", "gpu", "graphics", "hunting" };

InstanceStore::InstanceStore(QObject *parent) : QAbstractListModel(parent)
{
    for (const QString &id : QDir(root()).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const QJsonObject o = Util::readJson(file(id), &ok);
        if (QFileInfo::exists(root() + u'/' + id + Unfinished)) { // Louhos was closed halfway
            QDir(root() + u'/' + id).removeRecursively();
            continue;
        }
        if (!ok) continue;
        auto s = [&o](const char *k) { return o.value(QLatin1String(k)).toString(); };
        Instance i;
        i.id = id;
        i.name = s("name").isEmpty() ? id : s("name");
        i.version = s("version");
        i.type = s("type");
        i.loader = s("loader");
        i.loaderVersion = s("loaderVersion");
        if (!s("colour").isEmpty()) i.colour = s("colour");
        i.icon = o.value(QLatin1String("icon")).toInt();
        i.created = QDateTime::fromString(s("created"), Qt::ISODate);
        i.lastPlayed = QDateTime::fromString(s("lastPlayed"), Qt::ISODate);
        i.playSeconds = o.value(QLatin1String("playSeconds")).toInteger();
        i.memoryMb = o.value(QLatin1String("memoryMb")).toInt();
        i.width = o.value(QLatin1String("windowWidth")).toInt();
        i.height = o.value(QLatin1String("windowHeight")).toInt();
        i.window = s("window");
        if (i.window.isEmpty() && i.width > 0 && i.height > 0) i.window = QStringLiteral("windowed"); // from before there was a choice
        i.group = s("group");
        i.share = s("share");
        i.javaPath = s("javaPath");
        i.javaArgs = s("javaArgs");
        i.wrapper = s("wrapper");
        i.gameMode = s("gameMode");
        i.mangoHud = s("mangoHud");
        i.gpu = s("gpu");
        i.graphics = s("graphics");
        i.hunting = QFileInfo::exists(root() + u'/' + id + QStringLiteral("/hunt.json"));
        i.pack = s("pack");
        i.backupKeep = o.value(QLatin1String("backupKeep")).toInt();
        i.pictureSet = o.contains(QLatin1String("picture"));
        i.picture = QFileInfo(s("picture")).fileName();
        if (!i.picture.isEmpty() && !QFileInfo::exists(i.picturePath())) i.picture.clear();
        i.packVersion = s("packVersion");
        m_list << i;
    }
    // Last played first; never played by when they were made.
    std::sort(m_list.begin(), m_list.end(), [](const Instance &a, const Instance &b) {
        return qMax(a.lastPlayed, a.created) > qMax(b.lastPlayed, b.created);
    });
}

QHash<int, QByteArray> InstanceStore::roleNames() const
{
    QHash<int, QByteArray> h;
    for (int i = 0; i < int(std::size(Roles)); ++i) h.insert(Qt::UserRole + i, Roles[i]);
    return h;
}

QVariantMap InstanceStore::map(const Instance &i) const
{
    return { { "instanceId", i.id }, { "name", i.name }, { "version", i.version }, { "type", i.type }, { "colour", i.colour },
             { "iconIndex", i.icon }, { "lastPlayed", i.lastPlayed }, { "playSeconds", i.playSeconds }, { "memoryMb", i.memoryMb },
             { "window", i.window }, { "width", i.width }, { "height", i.height }, { "javaPath", i.javaPath }, { "javaArgs", i.javaArgs },
             { "wrapper", i.wrapper }, { "loader", i.loader }, { "loaderVersion", i.loaderVersion },
             { "picture", i.picturePath() }, { "pack", i.pack }, { "packVersion", i.packVersion }, { "backupKeep", i.backupKeep }, { "group", i.group }, { "share", i.share }, { "created", i.created }, { "state_", i.state }, { "progress", i.progress }, { "status", i.status },
             { "gameMode", i.gameMode }, { "mangoHud", i.mangoHud }, { "gpu", i.gpu }, { "graphics", i.graphics }, { "hunting", i.hunting } };
}

QVariant InstanceStore::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= m_list.size() || role < Qt::UserRole || role >= Qt::UserRole + int(std::size(Roles))) return {};
    return map(m_list.at(i.row())).value(QLatin1String(Roles[role - Qt::UserRole]));
}

int InstanceStore::index(const QString &id) const
{
    for (int i = 0; i < m_list.size(); ++i)
        if (m_list.at(i).id == id) return i;
    return -1;
}

const Instance *InstanceStore::find(const QString &id) const
{
    const int i = index(id);
    return i < 0 ? nullptr : &m_list.at(i);
}

QVariantMap InstanceStore::get(const QString &id) const
{
    const Instance *i = find(id);
    return i ? map(*i) : QVariantMap();
}

QString InstanceStore::slug(const QString &name)
{
    QString out;
    for (QChar c : name.normalized(QString::NormalizationForm_KD).toLower()) {
        if ((c >= u'a' && c <= u'z') || (c >= u'0' && c <= u'9') || c == u'.') out += c;
        else if (!c.isMark() && !out.endsWith(u'-')) out += u'-';
    }
    while (out.startsWith(u'-') || out.startsWith(u'.')) out.remove(0, 1);
    while (out.endsWith(u'-') || out.endsWith(u'.')) out.chop(1);
    return out.isEmpty() ? QStringLiteral("instance") : out.left(60);
}

QString InstanceStore::create(const QString &name, const QString &version, const QString &type, int icon, const QString &colour,
                             const QString &loader, const QString &loaderVersion)
{
    Instance i;
    i.loader = loader;
    i.loaderVersion = loaderVersion;
    const QString base = slug(name);
    i.id = base;
    for (int n = 2; QFileInfo::exists(root() + QLatin1Char('/') + i.id); ++n) i.id = base + QLatin1Char('-') + QString::number(n);
    i.name = name.trimmed();
    i.version = version;
    i.type = type;
    i.icon = icon;
    i.colour = colour;
    i.created = QDateTime::currentDateTimeUtc();
    if (!save(i)) return {};
    QDir().mkpath(i.gameDir());
    beginInsertRows({}, 0, 0);
    m_list.prepend(i);
    endInsertRows();
    emit countChanged();
    return i.id;
}

QString InstanceStore::begin(const Instance &in)
{
    Instance i = in;
    const QString base = slug(i.name);
    i.id = base;
    for (int n = 2; QFileInfo::exists(root() + u'/' + i.id); ++n) i.id = base + u'-' + QString::number(n);
    if (!i.created.isValid()) i.created = QDateTime::currentDateTimeUtc();
    i.state = QStringLiteral("preparing");
    QString error;
    if (!Util::writeFile(root() + u'/' + i.id + Unfinished, "", &error)) { emit failed(error); return {}; }
    QDir().mkpath(i.gameDir());
    beginInsertRows({}, 0, 0);
    m_list.prepend(i);
    endInsertRows();
    emit countChanged();
    return i.id;
}

void InstanceStore::set(const Instance &in)
{
    const int n = index(in.id);
    if (n < 0) return;
    const Instance old = m_list.at(n);
    m_list[n] = in;
    m_list[n].state = old.state;
    m_list[n].progress = old.progress;
    m_list[n].status = old.status;
    touch(n);
}

void InstanceStore::finish(const QString &id)
{
    const int n = index(id);
    if (n < 0) return;
    if (save(m_list.at(n))) {
        QFile::remove(root() + u'/' + id + Unfinished);
        // Programs like Pelihalli watch the folder of instances. Only now is there something to see.
        QFile nudge(root() + QStringLiteral("/.changed"));
        if (nudge.open(QIODevice::WriteOnly)) nudge.remove();
    }
    setState(id, QStringLiteral("idle"));
}

void InstanceStore::discard(const QString &id)
{
    const int n = index(id);
    if (n < 0 || !QFileInfo::exists(root() + u'/' + id + Unfinished)) return;
    beginRemoveRows({}, n, n);
    m_list.removeAt(n);
    endRemoveRows();
    emit countChanged();
    QDir(root() + u'/' + id).removeRecursively();
}

bool InstanceStore::save(const Instance &i)
{
    QString error;
    // Keep anything a newer Louhos wrote.
    QJsonObject o = Util::readJson(file(i.id));
    const QJsonObject mine{ { "name", i.name }, { "version", i.version }, { "type", i.type }, { "colour", i.colour }, { "icon", i.icon },
                            { "created", i.created.toString(Qt::ISODate) }, { "lastPlayed", i.lastPlayed.toString(Qt::ISODate) },
                            { "playSeconds", i.playSeconds }, { "memoryMb", i.memoryMb }, { "window", i.window }, { "windowWidth", i.width },
                            { "windowHeight", i.height }, { "javaPath", i.javaPath }, { "javaArgs", i.javaArgs }, { "wrapper", i.wrapper },
                            { "loader", i.loader }, { "loaderVersion", i.loaderVersion },
                            { "pack", i.pack }, { "packVersion", i.packVersion }, { "group", i.group }, { "share", i.share },
                            { "gameMode", i.gameMode }, { "mangoHud", i.mangoHud }, { "gpu", i.gpu }, { "graphics", i.graphics } };
    if (i.pictureSet) o.insert(QStringLiteral("picture"), i.picture);
    o.insert(QStringLiteral("backupKeep"), i.backupKeep);
    for (auto it = mine.begin(); it != mine.end(); ++it) o.insert(it.key(), it.value());
    if (Util::writeJson(file(i.id), o, &error)) return true;
    emit failed(error);
    return false;
}

void InstanceStore::touch(int row)
{
    emit dataChanged(QAbstractListModel::index(row), QAbstractListModel::index(row));
    emit instanceChanged(m_list.at(row).id);
}

void InstanceStore::update(const QString &id, const QVariantMap &v)
{
    const int n = index(id);
    if (n < 0) return;
    Instance &i = m_list[n];
    auto text = [&v](const char *k, QString &to) { if (v.contains(QLatin1String(k))) to = v.value(QLatin1String(k)).toString().trimmed(); };
    auto number = [&v](const char *k, int &to) { if (v.contains(QLatin1String(k))) to = v.value(QLatin1String(k)).toInt(); };
    QString name = i.name;
    text("name", name);
    if (!name.isEmpty()) i.name = name;
    text("version", i.version);
    text("type", i.type);
    text("loader", i.loader);
    text("loaderVersion", i.loaderVersion);
    text("colour", i.colour);
    text("packVersion", i.packVersion);
    number("backupKeep", i.backupKeep);
    if (v.contains(QLatin1String("picture"))) { // only ever cleared this way: back to a glyph
        if (!i.picture.isEmpty()) QFile::remove(i.picturePath());
        i.picture.clear();
        i.pictureSet = true;
    }
    number("iconIndex", i.icon);
    number("memoryMb", i.memoryMb);
    text("group", i.group);
    text("share", i.share);
    text("window", i.window);
    number("width", i.width);
    number("height", i.height);
    text("javaPath", i.javaPath);
    text("javaArgs", i.javaArgs);
    text("wrapper", i.wrapper);
    text("gameMode", i.gameMode);
    text("mangoHud", i.mangoHud);
    text("gpu", i.gpu);
    text("graphics", i.graphics);
    save(i);
    touch(n);
}

QStringList InstanceStore::ids() const
{
    QStringList out;
    for (const Instance &i : m_list) out << i.id;
    return out;
}

static constexpr qint64 MaxPicture = 32 * 1024 * 1024;

bool InstanceStore::setPicture(const QString &id, const QByteArray &data)
{
    const int n = index(id);
    QImage img = QImage::fromData(data);
    if (n < 0 || img.isNull()) return false;
    if (img.width() > 512 || img.height() > 512) img = img.scaled(512, 512, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    Instance &i = m_list[n];
    // A new name each time, so nothing shows a remembered old one.
    const QString name = QStringLiteral("icon-%1.png").arg(QDateTime::currentMSecsSinceEpoch(), 0, 36);
    if (!img.save(root() + u'/' + id + u'/' + name, "PNG")) return false;
    if (!i.picture.isEmpty()) QFile::remove(i.picturePath());
    i.picture = name;
    i.pictureSet = true;
    if (!QFileInfo::exists(root() + u'/' + id + Unfinished)) save(i);
    touch(n);
    return true;
}

void InstanceStore::askPicture(const std::function<void(const QString &path)> &then)
{
    FilePicker::open(tr("Choose a picture"), false, tr("Pictures"), { QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.webp"), QStringLiteral("*.gif"), QStringLiteral("*.svg") },
        then, [this] { emit failed(tr("The system file picker isn't available (it needs xdg-desktop-portal).")); });
}

void InstanceStore::pickPicture(const QString &id)
{
    askPicture([this, id](const QString &p) { usePicture(id, p); });
}

void InstanceStore::choosePicture()
{
    askPicture([this](const QString &p) {
        QFile f(p);
        if (!f.open(QIODevice::ReadOnly) || QImage::fromData(f.read(MaxPicture)).isNull()) emit failed(tr("%1 couldn't be read as a picture.").arg(QFileInfo(p).fileName()));
        else emit pictureChosen(p);
    });
}

bool InstanceStore::usePicture(const QString &id, const QString &path)
{
    QFile f(path);
    if (f.open(QIODevice::ReadOnly) && setPicture(id, f.read(MaxPicture))) return true;
    emit failed(tr("%1 couldn't be read as a picture.").arg(QFileInfo(path).fileName()));
    return false;
}

bool InstanceStore::trash(const QString &id)
{
    const int n = index(id);
    if (n < 0 || m_list.at(n).state != QLatin1String("idle")) return false;
    if (!Util::trash(root() + QLatin1Char('/') + id)) {
        emit failed(tr("Couldn't move %1 to the Trash. Nothing was removed.").arg(m_list.at(n).name));
        return false;
    }
    beginRemoveRows({}, n, n);
    m_list.removeAt(n);
    endRemoveRows();
    emit countChanged();
    return true;
}

void InstanceStore::openFolder(const QString &id)
{
    if (const Instance *i = find(id)) {
        QDir().mkpath(i->gameDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(i->gameDir()));
    }
}

void InstanceStore::setState(const QString &id, const QString &state, double progress, const QString &status)
{
    const int n = index(id);
    if (n < 0) return;
    Instance &i = m_list[n];
    if (i.state == state && i.status == status && qAbs(i.progress - progress) < 0.002) return;
    i.state = state;
    i.progress = progress;
    i.status = status;
    touch(n);
}

void InstanceStore::setHunting(const QString &id, bool on)
{
    const int n = index(id);
    if (n < 0 || m_list.at(n).hunting == on) return;
    m_list[n].hunting = on;
    touch(n);
}

void InstanceStore::started(const QString &id)
{
    const int n = index(id);
    if (n < 0) return;
    m_list[n].lastPlayed = QDateTime::currentDateTimeUtc();
    save(m_list.at(n));
    touch(n);
    if (n > 0) {
        beginMoveRows({}, n, n, {}, 0);
        m_list.move(n, 0);
        endMoveRows();
    }
}

void InstanceStore::addPlaytime(const QString &id, qint64 seconds)
{
    const int n = index(id);
    if (n < 0) return;
    m_list[n].playSeconds += seconds;
    save(m_list.at(n));
    touch(n);
}
