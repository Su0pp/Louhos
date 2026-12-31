#include "packorder.h"
#include "content.h"
#include "options.h"
#include "shared.h"

#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

static const QString Packs = QStringLiteral("resourcePacks"), Odd = QStringLiteral("incompatibleResourcePacks"), Prefix = QStringLiteral("file/");
static QString file(const QString &dir) { return dir + QStringLiteral("/options.txt"); }
static QStringList list(const Options &o, const QString &key)
{
    QStringList out;
    for (const QJsonValue &v : QJsonDocument::fromJson(o.value(key).toUtf8()).array()) out << v.toString();
    return out;
}
static QString text(const QStringList &l) { return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(l)).toJson(QJsonDocument::Compact)); }
static QString bare(const QString &n) { return n.startsWith(Prefix) ? n.mid(Prefix.size()) : n; }
// Up to 1.12.2 only the names of files are in there; afterwards also "vanilla" and packs of mods.
static bool isFile(const QString &n) { return n.startsWith(Prefix) || n.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive); }

bool PackOrder::can(const QString &version)
{
    static const QRegularExpression old(QStringLiteral("^1\\.(\\d+)"));
    if (version.isEmpty() || !version.at(0).isDigit()) return false;
    const auto m = old.match(version);
    return !m.hasMatch() || m.captured(1).toInt() >= 6;
}

QStringList PackOrder::on(const QString &dir)
{
    Options o;
    QStringList out;
    if (o.read(file(dir))) for (const QString &n : list(o, Packs)) out.prepend(bare(n)); // the last one is on top
    return out;
}

bool PackOrder::set(const QString &dir, const QString &version, const QString &name, bool on)
{
    Options o;
    o.read(file(dir));
    QStringList l = list(o, Packs);
    const QStringList before = l;
    l.removeAll(name);
    l.removeAll(Prefix + name);
    const bool old = Shared::oldKeys(version);
    if (on) {
        if (l.isEmpty() && !old) l << QStringLiteral("vanilla");
        l << (old ? name : Prefix + name);
    }
    if (l == before) return true;
    o.set(Packs, text(l), true);
    return o.write(file(dir));
}

bool PackOrder::move(const QString &dir, const QString &name, bool up)
{
    Options o;
    if (!o.read(file(dir))) return false;
    QStringList l = list(o, Packs);
    qsizetype at = l.indexOf(Prefix + name);
    if (at < 0) at = l.indexOf(name);
    // Past the next one the person sees; those of mods and Minecraft itself keep their places.
    qsizetype to = at;
    do to += up ? 1 : -1; while (to >= 0 && to < l.size() && !isFile(l.at(to)) && !QFileInfo::exists(dir + QStringLiteral("/resourcepacks/") + l.at(to)));
    if (at < 0 || to < 0 || to >= l.size()) return false;
    l.swapItemsAt(at, to);
    o.set(Packs, text(l), true);
    return o.write(file(dir));
}

void PackOrder::rename(const QString &dir, const QString &name, const QString &to)
{
    Options o;
    if (name == to || !o.read(file(dir))) return;
    bool any = false;
    for (const QString &key : { Packs, Odd }) {
        QStringList l = list(o, key);
        for (QString &n : l) if (bare(n) == name) { n = (n.startsWith(Prefix) ? Prefix : QString()) + to; any = true; }
        if (any) o.set(key, text(l), false);
    }
    if (any) o.write(file(dir));
}

int PackOrder::format(const QString &version)
{
    static const QRegularExpression old(QStringLiteral("^1\\.(\\d+)"));
    if (const auto m = old.match(version); m.hasMatch() && m.captured(1).toInt() < 15) {
        const int n = m.captured(1).toInt();
        return n < 6 ? 0 : n < 9 ? 1 : n < 11 ? 2 : n < 13 ? 3 : 4;
    }
    static QHash<QString, int> known;
    if (known.contains(version)) return known.value(version);
    // The game says it itself, once it's downloaded.
    const QString name = QStringLiteral("version.json"), jar = Util::path(QStringLiteral("versions/%1/%1.jar").arg(version));
    if (!QFileInfo::exists(jar)) return 0;
    const QJsonValue p = QJsonDocument::fromJson(Util::readZip(jar, { name }).value(name)).object().value(QLatin1String("pack_version"));
    const QJsonObject o = p.toObject();
    const int f = p.isDouble() ? p.toInt() : o.value(QLatin1String("resource_major")).toInt(o.value(QLatin1String("resource")).toInt());
    known.insert(version, f);
    return f;
}

void PackOrder::settle(const QString &dir, const QString &version)
{
    Options o;
    const int now = format(version);
    if (now <= 0 || !can(version) || !o.read(file(dir))) return;
    const QStringList before = list(o, Odd);
    QStringList odd;
    for (const QString &n : before) if (!isFile(n)) odd << n;
    for (const QString &n : list(o, Packs)) {
        const QString path = dir + QStringLiteral("/resourcepacks/") + bare(n);
        if (!QFileInfo::exists(path)) continue;
        const Content::Item i = Content::known(path, QStringLiteral("resourcepack"));
        if (i.oldest > 0 && (now < i.oldest || now > i.newest)) odd << n;
    }
    if (odd != before) { o.set(Odd, text(odd), true); o.write(file(dir)); }
}
