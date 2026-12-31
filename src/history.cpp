#include "history.h"
#include "content.h"
#include "instances.h"
#include "modhunt.h"
#include "util.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <sys/stat.h>
#include <unistd.h>

static const QStringList &folders()
{
    static const QStringList f{ QStringLiteral("mods"), QStringLiteral("resourcepacks"), QStringLiteral("shaderpacks") };
    return f;
}
static const QStringList &globs()
{
    static const QStringList g{ QStringLiteral("*.jar"), QStringLiteral("*.zip"), QStringLiteral("*.jar.disabled"), QStringLiteral("*.zip.disabled") };
    return g;
}
static QString root(const QString &instance) { return Util::path(QStringLiteral("instances/%1/.history").arg(instance)); }

static bool put(const QString &from, const QString &to)
{
    return ::link(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0 || QFile::copy(from, to);
}
static bool same(const QString &a, const QString &b)
{
    struct stat x{}, y{};
    if (::stat(QFile::encodeName(a).constData(), &x) || ::stat(QFile::encodeName(b).constData(), &y)) return false;
    return (x.st_ino == y.st_ino && x.st_dev == y.st_dev) || (x.st_size == y.st_size && Util::sha1OfFile(a) == Util::sha1OfFile(b));
}

History::History(InstanceStore *store, QObject *parent) : QObject(parent), m_store(store) {}

void History::take(const QString &instance, const QString &why)
{
    const QString game = Util::path(QStringLiteral("instances/%1/minecraft/").arg(instance));
    const QDateTime now = QDateTime::currentDateTime();
    QString id = now.toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    const QString to = root(instance) + u'/' + id;
    int mods = 0;
    for (const QString &f : folders()) {
        QDir().mkpath(to + u'/' + f);
        for (const QString &n : QDir(game + f).entryList(globs(), QDir::Files)) {
            put(game + f + u'/' + n, to + u'/' + f + u'/' + n);
            mods += f == QLatin1String("mods") && !n.endsWith(QLatin1String(".disabled"));
        }
    }
    const QJsonObject i = Util::readJson(Util::path(QStringLiteral("instances/%1/instance.json").arg(instance)));
    Util::writeJson(to + QStringLiteral("/content.json"), Content::readIndex(instance));
    QJsonObject about{ { "why", why }, { "when", now.toUTC().toString(Qt::ISODate) }, { "mods", mods } };
    for (const char *k : { "version", "type", "loader", "loaderVersion", "packVersion" }) about.insert(QLatin1String(k), i.value(QLatin1String(k)));
    Util::writeJson(to + QStringLiteral("/about.json"), about); // last: one without it isn't finished
    const QStringList all = QDir(root(instance)).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
    for (const QString &old : all.mid(Keep)) QDir(root(instance) + u'/' + old).removeRecursively();
}

QVariantList History::entries() const
{
    QVariantList out;
    if (m_instance.isEmpty()) return out;
    for (const QString &id : QDir(root(m_instance)).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed)) {
        const QJsonObject a = Util::readJson(root(m_instance) + u'/' + id + QStringLiteral("/about.json"));
        if (a.isEmpty()) continue;
        out << QVariantMap{ { "id", id }, { "why", a.value(QLatin1String("why")).toString() }, { "when", QDateTime::fromString(a.value(QLatin1String("when")).toString(), Qt::ISODate) },
                            { "version", a.value(QLatin1String("version")).toString() }, { "loader", a.value(QLatin1String("loader")).toString() }, { "mods", a.value(QLatin1String("mods")).toInt() } };
    }
    return out;
}

void History::restore(const QString &entry)
{
    const Instance *i = m_store->find(m_instance);
    const QString from = Util::safeJoin(root(m_instance), entry);
    const QJsonObject about = from.isEmpty() ? QJsonObject() : Util::readJson(from + QStringLiteral("/about.json"));
    if (!i || about.isEmpty() || ModHunt::running(m_instance)) return;
    if (i->state != QLatin1String("idle")) { emit message(tr("Close %1 first.").arg(i->name), true); return; }
    const QString id = m_instance, game = i->gameDir() + u'/';
    // The one gone back to may be the oldest, which the next one would push out.
    const QString keep = Util::path(QStringLiteral("instances/%1/.going-back").arg(id));
    QDir(keep).removeRecursively();
    if (!QDir().rename(from, keep)) { emit message(tr("Couldn't go back: the kept files can't be read."), true); return; }
    take(id, tr("Before going back"));
    QString wrong;
    for (const QString &f : folders()) {
        const QString kept = keep + u'/' + f + u'/', now = game + f + u'/';
        QDir().mkpath(now);
        // What's there now is in the entry just made, so nothing is lost here.
        for (const QString &n : QDir(now).entryList(globs(), QDir::Files))
            if (!same(kept + n, now + n)) QFile::remove(now + n);
        for (const QString &n : QDir(kept).entryList(globs(), QDir::Files))
            if (!QFileInfo::exists(now + n) && !put(kept + n, now + n) && wrong.isEmpty()) wrong = n;
    }
    Util::writeJson(Content::indexFile(id), Util::readJson(keep + QStringLiteral("/content.json")));
    QDir().rename(keep, from);
    QVariantMap values;
    for (const char *k : { "version", "type", "loader", "loaderVersion", "packVersion" }) values.insert(QLatin1String(k), about.value(QLatin1String(k)).toString());
    m_store->update(id, values);
    emit changed();
    emit restored(id);
    if (wrong.isEmpty()) emit message(tr("The mods are as they were. You can undo this in the same place."), false);
    else emit message(tr("Went back, but %1 couldn't be written.").arg(wrong), true);
}
