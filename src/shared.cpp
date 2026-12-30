#include "shared.h"
#include "util.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

static QString game(const QString &instance) { return Util::path(QStringLiteral("instances/%1/minecraft/").arg(instance)); }
static QString store(const QString &file) { return Util::path(QStringLiteral("shared/")) + file; }
static QString optionsFor(const QString &version) { return store(Shared::oldKeys(version) ? QStringLiteral("options-1.12.txt") : QStringLiteral("options.txt")); }

QStringList Shared::parts(const QString &list)
{
    QStringList out;
    for (const char *p : Parts)
        if (list.split(u',').contains(QLatin1String(p))) out << QLatin1String(p);
    return out;
}

bool Shared::oldKeys(const QString &version)
{
    static const QRegularExpression release(QStringLiteral("^1\\.(\\d+)")), snapshot(QStringLiteral("^(\\d\\d)w(\\d\\d)"));
    if (const auto m = release.match(version); m.hasMatch()) return m.captured(1).toInt() <= 12;
    if (const auto m = snapshot.match(version); m.hasMatch()) return m.captured(1).toInt() < 17 || (m.captured(1).toInt() == 17 && m.captured(2).toInt() < 43);
    return !version.isEmpty() && !version.at(0).isDigit(); // a1.0, b1.7.3, rd-132211
}

QString Shared::partOf(const QString &o)
{
    static const QSet<QString> own{ "version", "resourcePacks", "incompatibleResourcePacks", "lastServer", "fullscreen", "fullscreenResolution", "overrideWidth", "overrideHeight", "skin", "startedCleanly" };
    static const QSet<QString> controls{ "mouseSensitivity", "invertYMouse", "invertXMouse", "mouseWheelSensitivity", "discrete_mouse_scroll", "rawMouseInput", "autoJump", "toggleCrouch",
                                         "toggleSprint", "toggleAttack", "toggleUse", "sprintWindow", "touchscreen", "allowCursorChanges" };
    if (own.contains(o)) return {};
    return o.startsWith(QLatin1String("key_")) || controls.contains(o) ? QStringLiteral("controls") : QStringLiteral("video");
}

namespace {
struct Options {
    QList<std::pair<QString, QString>> lines;
    bool read(const QString &file)
    {
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return false;
        for (const QString &l : QString::fromUtf8(f.readAll()).split(u'\n')) {
            const qsizetype c = l.indexOf(u':');
            if (c > 0) lines << std::pair(l.left(c), l.mid(c + 1).remove(u'\r'));
        }
        return true;
    }
    QString value(const QString &key) const { for (const auto &l : lines) if (l.first == key) return l.second; return {}; }
    bool set(const QString &key, const QString &value, bool add)
    {
        for (auto &l : lines)
            if (l.first == key) { const bool other = l.second != value; l.second = value; return other; }
        if (add) lines << std::pair(key, value);
        return add;
    }
    bool write(const QString &file) const
    {
        QString out;
        for (const auto &l : lines) out += l.first + u':' + l.second + u'\n';
        return Util::writeFile(file, out.toUtf8());
    }
};
}

// What the instance had before it first got shared settings stays next to them.
static void setAside(const QString &file)
{
    const QString to = file + QStringLiteral(".before-sharing");
    if (QFileInfo::exists(file) && !QFileInfo::exists(to)) QFile::copy(file, to);
}

static bool copyOver(const QString &from, const QString &to)
{
    QFile f(from);
    return f.open(QIODevice::ReadOnly) && Util::writeFile(to, f.readAll());
}

void Shared::bring(const QString &instance, const QString &version, const QStringList &parts)
{
    const QString file = game(instance) + QStringLiteral("options.txt"), servers = game(instance) + QStringLiteral("servers.dat");
    Options common, mine;
    if (common.read(optionsFor(version))) {
        const bool have = mine.read(file);
        bool changed = false;
        // The number tells Minecraft how the rest is written.
        if (!have && !common.value(QStringLiteral("version")).isEmpty()) mine.set(QStringLiteral("version"), common.value(QStringLiteral("version")), true);
        for (const auto &[key, value] : std::as_const(common.lines)) {
            if (!parts.contains(partOf(key))) continue;
            // An option this version doesn't have stays out, but a key of a mod that's new here is welcome.
            changed |= mine.set(key, value, !have || key.startsWith(QLatin1String("key_")));
        }
        if (changed) { setAside(file); mine.write(file); }
    }
    if (parts.contains(QLatin1String("servers")) && QFileInfo::exists(store(QStringLiteral("servers.dat"))) && Util::sha1OfFile(servers) != Util::sha1OfFile(store(QStringLiteral("servers.dat")))) {
        setAside(servers);
        copyOver(store(QStringLiteral("servers.dat")), servers);
    }
}

void Shared::keep(const QString &instance, const QString &version, const QStringList &parts, const QDateTime &since)
{
    const QString file = game(instance) + QStringLiteral("options.txt"), servers = game(instance) + QStringLiteral("servers.dat");
    auto fresh = [&since](const QString &f) { const QFileInfo i(f); return i.exists() && (!since.isValid() || i.lastModified() >= since); };
    Options common, mine;
    if (fresh(file) && mine.read(file)) {
        common.read(optionsFor(version));
        bool changed = false;
        for (const auto &[key, value] : std::as_const(mine.lines))
            if (parts.contains(partOf(key))) changed |= common.set(key, value, true);
        const QString v = mine.value(QStringLiteral("version"));
        if (v.toInt() > common.value(QStringLiteral("version")).toInt()) changed |= common.set(QStringLiteral("version"), v, true);
        if (changed) common.write(optionsFor(version));
    }
    if (parts.contains(QLatin1String("servers")) && fresh(servers)) copyOver(servers, store(QStringLiteral("servers.dat")));
}

void Shared::seed(const QString &instance, const QString &version, const QString &part)
{
    if (part == QLatin1String("servers")) {
        if (!QFileInfo::exists(store(QStringLiteral("servers.dat")))) keep(instance, version, { part }, {});
        return;
    }
    Options common;
    common.read(optionsFor(version));
    for (const auto &l : std::as_const(common.lines))
        if (partOf(l.first) == part) return;
    keep(instance, version, { part }, {});
}
