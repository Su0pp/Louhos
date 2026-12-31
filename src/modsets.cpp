#include "modsets.h"
#include "content.h"
#include "instances.h"
#include "modhunt.h"
#include "util.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

static const QString Off = QStringLiteral(".disabled");
static QString file(const QString &id) { return Util::path(QStringLiteral("instances/%1/sets.json").arg(id)); }

void ModSets::setInstance(const QString &id)
{
    m_instance = id;
    m_data = id.isEmpty() ? QJsonObject() : Util::readJson(file(id));
    emit changed();
}

QStringList ModSets::names() const
{
    QStringList n = m_data.value(QLatin1String("sets")).toObject().keys();
    n.sort(Qt::CaseInsensitive);
    return n;
}

// By project or the mod's own id, so a set still knows a mod after an update.
QList<ModSets::File> ModSets::files() const
{
    QList<File> out;
    const Instance *i = m_store->find(m_instance);
    if (!i) return out;
    const QJsonObject idx = Content::readIndex(m_instance);
    const QString dir = i->gameDir() + QStringLiteral("/mods/");
    for (const QString &f : QDir(dir).entryList({ QStringLiteral("*.jar"), QStringLiteral("*.jar") + Off }, QDir::Files)) {
        const bool on = !f.endsWith(Off);
        const QString plain = on ? f : f.chopped(Off.size());
        QString key = idx.value(QStringLiteral("mods/") + plain).toObject().value(QLatin1String("project")).toString();
        if (key.isEmpty()) key = Content::known(dir + f, QStringLiteral("mod")).modId;
        out << File{ key.isEmpty() ? plain : key, dir + plain, on };
    }
    return out;
}

QJsonObject ModSets::now() const
{
    QJsonObject o;
    for (const File &f : files()) o.insert(f.key, f.on || o.value(f.key).toBool());
    return o;
}

void ModSets::put(const QString &name, const QJsonValue &set, const QString &current)
{
    QJsonObject sets = m_data.value(QLatin1String("sets")).toObject();
    if (set.isUndefined()) sets.remove(name);
    else sets.insert(name, set);
    m_data.insert(QLatin1String("sets"), sets);
    m_data.insert(QLatin1String("current"), current);
    QString error;
    if (!Util::writeJson(file(m_instance), m_data, &error)) emit message(error, true);
    emit changed();
}

void ModSets::create(const QString &in, const QString &other)
{
    const QString name = in.trimmed();
    if (name.isEmpty() || !m_store->find(m_instance) || ModHunt::running(m_instance)) return;
    if (names().contains(name, Qt::CaseInsensitive)) { emit message(tr("There's already a set called %1.").arg(name), true); return; }
    if (names().isEmpty()) { if (name.compare(other, Qt::CaseInsensitive) != 0) put(other, now(), other); }
    else put(current(), now(), current());
    put(name, now(), name);
}

void ModSets::use(const QString &name)
{
    const Instance *i = m_store->find(m_instance);
    if (!i || name == current() || !names().contains(name) || ModHunt::running(m_instance)) return;
    if (i->state != QLatin1String("idle")) { emit message(tr("Close %1 first.").arg(i->name), true); return; }
    put(current(), now(), current()); // what's been switched since
    const QJsonObject set = m_data.value(QLatin1String("sets")).toObject().value(name).toObject();
    QStringList wrong;
    for (const File &f : files()) {
        // Mods added since then stay as they are.
        const bool on = set.value(f.key).toBool(f.on);
        if (on == f.on) continue;
        const QString from = f.path + (f.on ? QString() : Off), to = f.path + (on ? QString() : Off);
        if (QFileInfo::exists(to) || !QFile::rename(from, to)) wrong << QFileInfo(f.path).fileName();
    }
    put(name, set, name);
    emit switched(m_instance);
    if (!wrong.isEmpty()) emit message(tr("Couldn't switch %1.").arg(wrong.join(QStringLiteral(", "))), true);
}

void ModSets::rename(const QString &name, const QString &in)
{
    const QString to = in.trimmed();
    if (to.isEmpty() || to == name || !names().contains(name)) return;
    if (to.compare(name, Qt::CaseInsensitive) != 0 && names().contains(to, Qt::CaseInsensitive)) { emit message(tr("There's already a set called %1.").arg(to), true); return; }
    const QJsonValue set = m_data.value(QLatin1String("sets")).toObject().value(name);
    const QString c = current() == name ? to : current();
    put(name, QJsonValue(QJsonValue::Undefined), c);
    put(to, set, c);
}

void ModSets::remove(const QString &name)
{
    if (!names().contains(name) || (name == current() && names().size() > 1)) return;
    put(name, QJsonValue(QJsonValue::Undefined), name == current() ? QString() : current());
}
