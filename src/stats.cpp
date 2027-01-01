#include "stats.h"
#include "accounts.h"
#include "util.h"
#include "worlds.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QLocale>
#include <QPointer>
#include <QRegularExpression>
#include <QThreadPool>
#include <algorithm>

static QString store() { return Util::path(QStringLiteral("playtime.json")); }
static QString iso(const QDate &d) { return d.toString(Qt::ISODate); }

Stats::Stats(InstanceStore *s, Accounts *accounts, QObject *parent) : QObject(parent), m_store(s), m_accounts(accounts), m_data(Util::readJson(store())) {}

// A new instance can get the folder name of one that's gone.
QString Stats::key(const Instance &i) { return i.id + u'@' + QString::number(i.created.toSecsSinceEpoch()); }

void Stats::save() { Util::writeJson(store(), m_data); }

void Stats::add(const QString &key, const Instance &i, const QString &day, const QString &version, qint64 seconds)
{
    QJsonObject one = m_data.value(key).toObject(), days = one.value(QLatin1String("days")).toObject(), d = days.value(day).toObject();
    d.insert(version, d.value(version).toInteger() + seconds);
    days.insert(day, d);
    one.insert(QLatin1String("days"), days);
    one.insert(QLatin1String("id"), i.id);
    one.insert(QLatin1String("name"), i.name);
    m_data.insert(key, one);
}

void Stats::record(const Instance &i, const QDateTime &from, qint64 seconds)
{
    // Past midnight, each day gets its part.
    QDateTime at = from.toLocalTime();
    while (seconds > 0) {
        const qint64 today = qBound<qint64>(1, at.secsTo(at.date().addDays(1).startOfDay()), seconds);
        add(key(i), i, iso(at.date()), i.version, today);
        at = at.addSecs(today);
        seconds -= today;
    }
    save();
    emit changed();
}

QMap<QString, QMap<QString, qint64>> Stats::fromLogs(const QString &dir, const QString &version)
{
    QMap<QString, QMap<QString, qint64>> out;
    static const QRegularExpression time(QStringLiteral("^\\[(?:\\d\\d\\w{3}\\d{4} )?(\\d\\d):(\\d\\d):(\\d\\d)"), QRegularExpression::MultilineOption),
        date(QStringLiteral("^(\\d{4}-\\d\\d-\\d\\d)-\\d+\\.log\\.gz$")), which(QStringLiteral("Loading Minecraft (\\S+) with"));
    for (const QFileInfo &f : QDir(dir).entryInfoList({ QStringLiteral("*.log.gz"), QStringLiteral("latest.log") }, QDir::Files)) {
        QString day = date.match(f.fileName()).captured(1);
        QByteArray d;
        if (f.fileName() == QLatin1String("latest.log")) {
            day = iso(f.lastModified().date());
            if (QFile l(f.filePath()); l.open(QIODevice::ReadOnly)) d = l.read(64 * 1024 * 1024);
        } else if (!day.isEmpty()) d = Worlds::gunzip(f.filePath());
        if (d.isEmpty()) continue;
        const QString head = QString::fromUtf8(d.left(65536)), tail = QString::fromUtf8(d.right(65536));
        const auto seconds = [](const QRegularExpressionMatch &m) { return m.captured(1).toInt() * 3600 + m.captured(2).toInt() * 60 + m.captured(3).toInt(); };
        const auto first = time.match(head);
        QRegularExpressionMatch last;
        for (auto it = time.globalMatch(tail); it.hasNext();) last = it.next();
        if (!first.hasMatch() || !last.hasMatch()) continue;
        const int took = (seconds(last) - seconds(first) + 86400) % 86400;
        const auto v = which.match(head);
        if (took > 0) out[day][v.hasMatch() ? v.captured(1) : version] += took;
    }
    return out;
}

void Stats::look()
{
    count(m_instance, m_world);
    struct Todo { Instance i; bool own = false; QString other; };
    QVector<Todo> todo;
    QStringList copies;
    for (const QString &id : m_store->ids()) {
        const Instance *i = m_store->find(id);
        if (!i) continue;
        const QJsonObject d = m_data.value(key(*i)).toObject();
        qint64 dated = 0;
        const QJsonObject days = d.value(QLatin1String("days")).toObject();
        for (const QJsonValue &day : days) { const QJsonObject v = day.toObject(); for (const QJsonValue &n : v) dated += n.toInteger(); }
        if (i->playSeconds - dated > 3600 && !d.value(QLatin1String("elsewhere")).toBool()) copies << id;
        todo << Todo{ *i, !d.value(QLatin1String("logs")).toBool(), {} };
    }
    if (!m_reading && elsewhere && !copies.isEmpty()) {
        const QHash<QString, QString> from = elsewhere(copies);
        for (Todo &t : todo) t.other = from.value(t.i.id);
    }
    todo.removeIf([](const Todo &t) { return !t.own && t.other.isEmpty(); });
    if (m_reading || todo.isEmpty()) return;
    m_reading = true;
    emit changed();
    QPointer<Stats> self(this);
    QThreadPool::globalInstance()->start([self, todo] {
        using Days = QMap<QString, QMap<QString, qint64>>;
        QVector<std::pair<Days, Days>> found;
        for (const Todo &t : todo) found << std::pair(t.own ? fromLogs(t.i.gameDir() + QStringLiteral("/logs"), t.i.version) : Days(), t.other.isEmpty() ? Days() : fromLogs(t.other, t.i.version));
        QMetaObject::invokeMethod(qApp, [self, todo, found] {
            if (!self) return;
            for (int n = 0; n < todo.size(); ++n) {
                const Instance &i = todo.at(n).i;
                const QString k = key(i);
                const auto counted = [&] { return self->m_data.value(k).toObject().value(QLatin1String("days")).toObject().keys(); }; // sorted, as the dates are
                const auto take = [&](const Days &days, const std::function<bool(const QString &)> &wanted) {
                    for (auto day = days.cbegin(); day != days.cend(); ++day)
                        if (wanted(day.key()))
                            for (auto v = day->cbegin(); v != day->cend(); ++v) self->add(k, i, day.key(), v.key(), v.value());
                };
                const QStringList exact = counted();
                take(found.at(n).first, [&exact](const QString &d) { return !exact.contains(d); });
                // The original may have been played after the copy was made, which isn't this one's time.
                const QString first = counted().value(0);
                take(found.at(n).second, [&first](const QString &d) { return first.isEmpty() || d < first; });
                QJsonObject one = self->m_data.value(k).toObject();
                one.insert(QLatin1String("logs"), true);
                if (!todo.at(n).other.isEmpty()) one.insert(QLatin1String("elsewhere"), true);
                one.insert(QLatin1String("id"), i.id);
                one.insert(QLatin1String("name"), i.name);
                self->m_data.insert(k, one);
            }
            self->m_reading = false;
            self->save();
            emit self->changed();
        }, Qt::QueuedConnection);
    });
}

QVariantMap Stats::sum(const QJsonObject &data, const QString &range, const QDate &today) const
{
    const bool all = range == QLatin1String("all"), months = all || range == QLatin1String("year");
    QDate from = range == QLatin1String("week") ? today.addDays(-6) : range == QLatin1String("month") ? today.addDays(-29) : QDate(today.year(), today.month(), 1).addMonths(-11);
    QMap<QDate, qint64> days;
    QMap<QString, qint64> versions;
    struct One { QString id, name; qint64 seconds; };
    QVector<One> list;
    qint64 total = 0, undated = 0;
    QSet<QString> seen;
    const auto also = [&](const Instance *i, qint64 dated, One &o) {
        // From before Louhos kept count by day
        const qint64 more = i && all ? i->playSeconds - dated : 0;
        if (more <= 0) return;
        o.seconds += more;
        total += more;
        undated += more;
        versions[i->version] += more;
    };
    for (auto it = data.begin(); it != data.end(); ++it) {
        const QJsonObject d = it.value().toObject(), dated = d.value(QLatin1String("days")).toObject();
        const Instance *i = m_store->find(d.value(QLatin1String("id")).toString());
        if (i && key(*i) != it.key()) i = nullptr;
        One o{ i ? i->id : QString(), i ? i->name : d.value(QLatin1String("name")).toString(), 0 };
        for (auto day = dated.begin(); day != dated.end(); ++day) {
            const QDate at = QDate::fromString(day.key(), Qt::ISODate);
            if (!at.isValid() || at > today || (!all && at < from)) continue;
            const QJsonObject v = day.value().toObject();
            for (auto s = v.begin(); s != v.end(); ++s) {
                const qint64 n = s.value().toInteger();
                days[at] += n;
                versions[s.key()] += n;
                o.seconds += n;
                total += n;
            }
        }
        if (i) seen.insert(i->id);
        also(i, o.seconds, o);
        if (o.seconds > 0) list << o;
    }
    for (const QString &id : m_store->ids()) {
        if (seen.contains(id)) continue;
        One o{ id, m_store->find(id)->name, 0 };
        also(m_store->find(id), 0, o);
        if (o.seconds > 0) list << o;
    }
    std::sort(list.begin(), list.end(), [](const One &a, const One &b) { return a.seconds > b.seconds; });
    QVariantList instances, byVersion, bars;
    for (const One &o : std::as_const(list)) instances << QVariantMap{ { "id", o.id }, { "name", o.name }, { "seconds", o.seconds } };
    QStringList names = versions.keys();
    std::sort(names.begin(), names.end(), [&versions](const QString &a, const QString &b) { return versions.value(a) > versions.value(b); });
    for (const QString &v : std::as_const(names)) byVersion << QVariantMap{ { "name", v }, { "seconds", versions.value(v) } };

    const QLocale en(QLocale::English);
    if (all && !days.isEmpty()) from = qMax(QDate(today.year(), today.month(), 1).addMonths(-23), qMin(from, QDate(days.firstKey().year(), days.firstKey().month(), 1)));
    for (QDate d = from; d <= today; d = months ? d.addMonths(1) : d.addDays(1)) {
        qint64 n = 0;
        if (months) { for (auto it = days.lowerBound(d); it != days.cend() && it.key() < d.addMonths(1); ++it) n += it.value(); }
        else n = days.value(d);
        bars << QVariantMap{ { "seconds", n }, { "label", months ? en.toString(d, QStringLiteral("MMM")) : range == QLatin1String("week") ? en.toString(d, QStringLiteral("ddd")) : QString::number(d.day()) },
                             { "tip", en.toString(d, months ? QStringLiteral("MMMM yyyy") : QStringLiteral("dddd d MMMM")) } };
    }
    QDate longest;
    int streak = 0, run = 0;
    QDate before;
    for (auto it = days.cbegin(); it != days.cend(); ++it) {
        run = before.isValid() && before.addDays(1) == it.key() ? run + 1 : 1;
        streak = qMax(streak, run);
        before = it.key();
        if (!longest.isValid() || it.value() > days.value(longest)) longest = it.key();
    }
    return { { "total", total }, { "days", int(days.size()) }, { "streak", streak }, { "undated", undated },
             { "longest", longest.isValid() ? days.value(longest) : 0 }, { "longestDay", longest.isValid() ? en.toString(longest, QStringLiteral("d MMM yyyy")) : QString() },
             { "bars", bars }, { "instances", instances }, { "versions", byVersion } };
}

// ---- What Minecraft counts

QStringList Stats::files(const QString &world, const QStringList &players)
{
    // Moved in 26.1
    for (const char *d : { "/players/stats", "/stats" }) {
        QStringList all, own;
        for (const QFileInfo &f : QDir(world + QLatin1String(d)).entryInfoList({ QStringLiteral("*.json") }, QDir::Files)) {
            all << f.absoluteFilePath();
            if (players.contains(f.completeBaseName().remove(u'-'), Qt::CaseInsensitive)) own << all.last();
        }
        // Friends who joined have files there too. If none is an account's, it's from playing without one.
        if (!all.isEmpty()) return own.isEmpty() ? all : own;
    }
    return {};
}

static QString snake(const QString &camel)
{
    QString out;
    for (const QChar c : camel) { if (c.isUpper() && !out.isEmpty() && !out.endsWith(u'_')) out += u'_'; out += c.toLower(); }
    return out;
}

void Stats::read(const QJsonObject &file, Numbers &into)
{
    const auto bare = [](const QString &k) { return k.startsWith(QLatin1String("minecraft:")) ? k.mid(10) : k; };
    if (file.contains(QLatin1String("stats"))) {
        const QJsonObject s = file.value(QLatin1String("stats")).toObject();
        for (auto g = s.begin(); g != s.end(); ++g) {
            const QJsonObject o = g.value().toObject();
            for (auto it = o.begin(); it != o.end(); ++it) into[bare(g.key())][bare(it.key())] += it.value().toInteger();
        }
        return;
    }
    // 1.12 and older: "stat.mineBlock.minecraft.stone"
    static const QHash<QString, QString> groups{ { "mineBlock", "mined" }, { "craftItem", "crafted" }, { "useItem", "used" }, { "breakItem", "broken" }, { "pickup", "picked_up" }, { "drop", "dropped" }, { "killEntity", "killed" }, { "entityKilledBy", "killed_by" } };
    for (auto it = file.begin(); it != file.end(); ++it) {
        if (!it.key().startsWith(QLatin1String("stat.")) || !it.value().isDouble()) continue;
        const QString what = it.key().section(u'.', 1, 1);
        QString of = it.key().section(u'.', 2);
        if (of.startsWith(QLatin1String("minecraft."))) of = of.mid(10);
        const QString group = groups.value(what);
        if (!group.isEmpty() && !of.isEmpty()) into[group][snake(of)] += it.value().toInteger();
        else if (group.isEmpty()) into[QStringLiteral("custom")][snake(what)] += it.value().toInteger();
    }
}

QString Stats::title(const QString &name)
{
    QString s = name.section(u':', -1);
    s.replace(u'_', u' ').replace(u'.', u' ');
    if (!s.isEmpty()) s[0] = s.at(0).toUpper();
    return s;
}

QVariantMap Stats::digest(const Numbers &n)
{
    const QMap<QString, qint64> own = n.value(QStringLiteral("custom"));
    const auto top = [](const QMap<QString, qint64> &m, const std::function<QString(const QString &)> &name) {
        QStringList k = m.keys();
        std::stable_sort(k.begin(), k.end(), [&m](const QString &a, const QString &b) { return m.value(a) > m.value(b); });
        QVariantList out;
        for (const QString &s : k.mid(0, 8)) if (m.value(s) > 0) out << QVariantMap{ { "name", name(s) }, { "count", m.value(s) } };
        return out;
    };
    static const QHash<QString, QString> ways{ { "walk", tr("On foot") }, { "sprint", tr("Sprinting") }, { "crouch", tr("Sneaking") }, { "swim", tr("Swimming") }, { "fly", tr("Flying") }, { "aviate", tr("With elytra") },
        { "climb", tr("Climbing") }, { "boat", tr("By boat") }, { "minecart", tr("By minecart") }, { "horse", tr("On horseback") }, { "pig", tr("On a pig") }, { "strider", tr("On a strider") }, { "happy_ghast", tr("On a happy ghast") },
        { "walk_under_water", tr("Walking under water") }, { "walk_on_water", tr("Walking in water") }, { "dive", tr("Diving") } };
    QMap<QString, qint64> moved;
    qint64 distance = 0;
    for (auto it = own.cbegin(); it != own.cend(); ++it) {
        QString way = it.key();
        if (!way.endsWith(QLatin1String("_one_cm")) || way.startsWith(QLatin1String("fall"))) continue; // falling isn't getting anywhere
        way.chop(7);
        moved.insert(way, it.value() / 100);
        distance += it.value();
    }
    const auto sum = [&n](const char *g) { qint64 s = 0; for (const qint64 v : n.value(QLatin1String(g))) s += v; return s; };
    QVariantMap lists;
    for (const char *g : { "mined", "crafted", "used", "killed", "killed_by" }) lists.insert(QLatin1String(g), top(n.value(QLatin1String(g)), &Stats::title));
    lists.insert(QStringLiteral("moved"), top(moved, [](const QString &w) { return ways.value(w, title(w)); }));
    const qint64 ticks = own.contains(QStringLiteral("play_time")) ? own.value(QStringLiteral("play_time")) + own.value(QStringLiteral("play_one_minute")) : own.value(QStringLiteral("play_one_minute")); // renamed in 1.17, and in ticks always
    return { { "time", ticks / 20 }, { "distance", distance / 100 }, { "deaths", own.value(QStringLiteral("deaths")) }, { "mobs", own.value(QStringLiteral("mob_kills")) },
             { "jumps", own.value(QStringLiteral("jump")) }, { "mined", sum("mined") }, { "crafted", sum("crafted") }, { "lists", lists } };
}

QVariantList Stats::worldsOf(const QString &id) const
{
    QVariantList out;
    const Instance *i = m_store->find(id);
    if (!i) return out;
    const QString saves = i->gameDir() + QStringLiteral("/saves/");
    for (const QString &w : QDir(saves).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (!files(saves + w, {}).isEmpty()) out << QVariantMap{ { "value", w }, { "text", Worlds::read(saves + w).name } };
    return out;
}

void Stats::count(const QString &instance, const QString &world)
{
    m_instance = m_store->find(instance) ? instance : QString();
    m_world = m_instance.isEmpty() ? QString() : world;
    const int gen = ++m_gen;
    m_counting = true;
    emit countedChanged();
    QStringList dirs, players;
    for (const QString &id : m_instance.isEmpty() ? m_store->ids() : QStringList(m_instance)) dirs << m_store->find(id)->gameDir() + QStringLiteral("/saves/");
    for (int r = 0; r < m_accounts->rowCount(); ++r) players << m_accounts->data(m_accounts->index(r), Qt::UserRole).toString().remove(u'-');
    QPointer<Stats> self(this);
    QThreadPool::globalInstance()->start([self, gen, dirs, players, only = m_world] {
        Numbers n;
        int worlds = 0;
        for (const QString &saves : dirs)
            for (const QString &w : QDir(saves).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                if (!only.isEmpty() && w != only) continue;
                const QStringList all = files(saves + w, players);
                for (const QString &f : all) read(Util::readJson(f), n);
                worlds += !all.isEmpty();
            }
        QVariantMap out = digest(n);
        out.insert(QStringLiteral("worlds"), worlds);
        QMetaObject::invokeMethod(qApp, [self, gen, out] {
            if (!self || self->m_gen != gen) return;
            self->m_counted = out;
            self->m_counting = false;
            emit self->countedChanged();
        }, Qt::QueuedConnection);
    });
}
