#include "modhunt.h"
#include "content.h"
#include "history.h"
#include "instances.h"
#include "util.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QPointer>
#include <QTemporaryDir>
#include <QThreadPool>
#include <algorithm>

static const QString Off = QStringLiteral(".disabled");
QString ModHunt::file(const QString &id) { return Util::path(QStringLiteral("instances/%1/hunt.json").arg(id)); }
bool ModHunt::running(const QString &id) { return !id.isEmpty() && QFileInfo::exists(file(id)); }

// Halving a list where the needed ones come first: any beginning of it can start. The last mod of the shortest
// beginning with the problem is part of it. If it does it alone, that's all; if not, it takes two (or more), and
// the same is done again among the ones before it, with that one always on.
ModHunt::Now ModHunt::work(const QVector<QVector<int>> &needs, const QVector<bool> &answers)
{
    struct Known { QSet<int> on; bool there; };
    QVector<Known> known;
    const int n = int(needs.size());
    qsizetype used = 0;
    Now now;
    const auto with = [&needs](QVector<int> todo) {
        QSet<int> s;
        while (!todo.isEmpty()) {
            const int i = todo.takeLast();
            if (s.contains(i)) continue;
            s.insert(i);
            todo += needs.at(i);
        }
        return s;
    };
    // 1 or 0 for what's been answered; -1: that's the next start.
    const auto ask = [&](const QSet<int> &on) {
        for (const Known &k : std::as_const(known)) if (k.on == on) return int(k.there);
        if (used < answers.size()) { known << Known{ on, answers.at(used++) }; return int(known.last().there); }
        now.on = on;
        return -1;
    };
    const auto steps = [](int k) { int s = 0; while ((1 << s) < k) ++s; return s; };

    QVector<int> rest(n);
    for (int i = 0; i < n; ++i) rest[i] = i;
    for (int round = 0; round < 4; ++round) {
        int lo = 0, hi = int(rest.size());
        while (hi - lo > 1) {
            const int mid = (lo + hi) / 2;
            now.left = steps(hi - lo) + 1;
            now.suspects = hi - lo;
            const int a = ask(with(now.found + rest.mid(0, mid)));
            if (a < 0) return now;
            (a ? hi : lo) = mid;
        }
        now.left = 1;
        now.suspects = hi - lo;
        // Always there, or never: that says something else than which mod it is.
        if (round == 0 && lo == 0) {
            const int a = ask({});
            if (a < 0) return now;
            if (a) { now.verdict = QStringLiteral("none"); return now; }
        }
        if (round == 0 && hi == n) {
            const int a = ask(with(rest));
            if (a < 0) return now;
            if (!a) { now.verdict = QStringLiteral("gone"); return now; }
        }
        now.found << rest.at(hi - 1);
        const QSet<int> alone = with(now.found);
        QVector<int> before;
        for (const int i : rest.mid(0, hi - 1)) if (!alone.contains(i)) before << i;
        if (before.isEmpty()) { now.verdict = QStringLiteral("mods"); return now; }
        const int a = ask(alone);
        if (a < 0) return now;
        if (a) { now.verdict = QStringLiteral("mods"); return now; }
        rest = before;
    }
    now.verdict = QStringLiteral("unclear");
    return now;
}

// The mods inside a mod's own file, which others may count on.
static QStringList inside(const QString &jar, int depth = 0)
{
    QTemporaryDir tmp;
    if (depth > 1 || !tmp.isValid()) return {};
    QStringList files, ids;
    Util::extractZip(jar, [&](const QString &n) {
        if (!n.endsWith(QLatin1String(".jar")) || !(n.startsWith(QLatin1String("META-INF/jars/")) || n.startsWith(QLatin1String("META-INF/jarjar/")))) return QString();
        files << tmp.filePath(QString::number(files.size()) + QStringLiteral(".jar"));
        return files.last();
    });
    for (const QString &f : std::as_const(files)) ids += Content::read(f, QStringLiteral("mod")).gives + inside(f, depth + 1);
    return ids;
}

QJsonArray ModHunt::gather(const QString &id, const QString &mods)
{
    struct Mod { Content::Item item; QString project, version, icon; QStringList wants; };
    QVector<Mod> list;
    const QJsonObject idx = Content::readIndex(id);
    QHash<QString, int> byId, byProject;
    for (const QString &f : QDir(mods).entryList({ QStringLiteral("*.jar") }, QDir::Files, QDir::Name | QDir::IgnoreCase)) {
        const QJsonObject o = idx.value(QStringLiteral("mods/") + f).toObject();
        Mod m{ Content::known(mods + u'/' + f, QStringLiteral("mod")), o.value(QLatin1String("project")).toString(), o.value(QLatin1String("version")).toString(), o.value(QLatin1String("icon")).toString(), {} };
        if (const QString t = o.value(QLatin1String("title")).toString(); !t.isEmpty()) m.item.name = t;
        for (const QJsonValue &r : o.value(QLatin1String("requires")).toArray()) m.wants << r.toString();
        for (const QString &g : m.item.gives) byId.insert(g, int(list.size()));
        if (!m.project.isEmpty()) byProject.insert(m.project, int(list.size()));
        list << m;
    }
    static const QSet<QString> always{ QStringLiteral("minecraft"), QStringLiteral("java"), QStringLiteral("fabricloader"), QStringLiteral("fabric-loader"), QStringLiteral("quilt_loader"), QStringLiteral("forge"), QStringLiteral("neoforge") };
    // Opening every file takes a while, so only when something is needed that no mod says it is.
    if (std::any_of(list.cbegin(), list.cend(), [&](const Mod &m) { return std::any_of(m.item.needs.cbegin(), m.item.needs.cend(), [&](const QString &w) { return !always.contains(w) && !byId.contains(w); }); }))
        for (int i = 0; i < list.size(); ++i)
            for (const QString &g : inside(mods + u'/' + list.at(i).item.file)) if (!byId.contains(g)) byId.insert(g, i);
    QVector<QVector<int>> needs(list.size());
    for (int i = 0; i < list.size(); ++i) {
        for (const QString &w : list.at(i).item.needs) if (const int j = byId.value(w, -1); j >= 0 && j != i && !always.contains(w) && !needs.at(i).contains(j)) needs[i] << j;
        for (const QString &w : list.at(i).wants) if (const int j = byProject.value(w, -1); j >= 0 && j != i && !needs.at(i).contains(j)) needs[i] << j;
    }
    // Needed ones first
    QVector<int> order, place(list.size(), -1);
    QVector<bool> seen(list.size(), false);
    const std::function<void(int)> visit = [&](int i) {
        if (seen.at(i)) return;
        seen[i] = true;
        for (const int j : needs.at(i)) visit(j);
        place[i] = int(order.size());
        order << i;
    };
    for (int i = 0; i < list.size(); ++i) visit(i);
    QJsonArray out;
    for (const int i : std::as_const(order)) {
        QJsonArray n;
        for (const int j : needs.at(i)) n << place.at(j);
        const Mod &m = list.at(i);
        out << QJsonObject{ { "file", m.item.file }, { "name", m.item.name }, { "project", m.project }, { "versionId", m.version }, { "icon", m.icon }, { "needs", n } };
    }
    return out;
}

void ModHunt::setInstance(const QString &id)
{
    m_instance = id;
    m_data = running(id) ? Util::readJson(file(id)) : QJsonObject();
    think();
}

void ModHunt::think()
{
    QVector<QVector<int>> needs;
    const QJsonArray mods = m_data.value(QLatin1String("mods")).toArray();
    for (const QJsonValue &m : mods) {
        QVector<int> n;
        for (const QJsonValue &v : m.toObject().value(QLatin1String("needs")).toArray()) if (const int i = v.toInt(-1); i >= 0 && i < mods.size()) n << i;
        needs << n;
    }
    QVector<bool> answers;
    for (const QJsonValue &a : m_data.value(QLatin1String("answers")).toArray()) answers << a.toBool();
    m_now = needs.isEmpty() ? Now() : work(needs, answers);
    emit changed();
}

QSet<int> ModHunt::dependents(int mod) const
{
    const QJsonArray mods = m_data.value(QLatin1String("mods")).toArray();
    QSet<int> out;
    QVector<int> todo{ mod };
    while (!todo.isEmpty()) {
        const int of = todo.takeLast();
        for (int i = 0; i < mods.size(); ++i)
            if (i != mod && !out.contains(i) && mods.at(i).toObject().value(QLatin1String("needs")).toArray().contains(QJsonValue(of))) { out.insert(i); todo << i; }
    }
    return out;
}

QVariantList ModHunt::found() const
{
    QVariantList out;
    const QJsonArray mods = m_data.value(QLatin1String("mods")).toArray();
    for (const int i : m_now.found) {
        QVariantMap m = mods.at(i).toObject().toVariantMap();
        QStringList along;
        for (const int d : dependents(i)) along << mods.at(d).toObject().value(QLatin1String("name")).toString();
        along.sort(Qt::CaseInsensitive);
        m.insert(QStringLiteral("along"), along);
        out << m;
    }
    return out;
}

bool ModHunt::save()
{
    QString error;
    if (Util::writeJson(file(m_instance), m_data, &error)) return true;
    emit message(error, true);
    return false;
}

void ModHunt::apply(const std::function<bool(int)> &on)
{
    const Instance *i = m_store->find(m_instance);
    if (!i) return;
    const QString dir = i->gameDir() + QStringLiteral("/mods");
    const QJsonArray mods = m_data.value(QLatin1String("mods")).toArray();
    QStringList wrong;
    for (int n = 0; n < mods.size(); ++n) {
        const QString path = Util::safeJoin(dir, mods.at(n).toObject().value(QLatin1String("file")).toString());
        if (path.isEmpty()) continue;
        const QString from = on(n) ? path + Off : path, to = on(n) ? path : path + Off;
        if (QFileInfo::exists(from) && (QFileInfo::exists(to) || !QFile::rename(from, to))) wrong << QFileInfo(path).fileName();
    }
    if (!wrong.isEmpty()) emit message(tr("Couldn't switch %1.").arg(wrong.join(QStringLiteral(", "))), true);
    emit switched(m_instance);
}

void ModHunt::start(const QString &id)
{
    const Instance *i = m_store->find(id);
    if (!i || !m_reading.isEmpty() || running(id)) return;
    if (i->state != QLatin1String("idle")) { emit message(tr("Close %1 first.").arg(i->name), true); return; }
    m_reading = id;
    emit changed();
    QPointer<ModHunt> self(this);
    QThreadPool::globalInstance()->start([self, id, dir = i->gameDir() + QStringLiteral("/mods"), why = tr("Before looking for the broken mod")] {
        const QJsonArray mods = gather(id, dir);
        if (!mods.isEmpty()) History::take(id, why);
        QMetaObject::invokeMethod(qApp, [self, id, mods] {
            if (!self) return;
            self->m_reading.clear();
            const Instance *i = self->m_store->find(id);
            if (!i || i->state != QLatin1String("idle") || mods.isEmpty()) {
                if (mods.isEmpty()) emit self->message(tr("No mods are switched on, so it can't be one of them."), true);
                emit self->changed();
                return;
            }
            const QString shown = self->m_instance;
            self->m_instance = id;
            self->m_data = { { "mods", mods }, { "answers", QJsonArray() } };
            if (self->save()) {
                self->m_store->setHunting(id, true);
                self->think();
                self->apply([&](int n) { return self->m_now.on.contains(n); });
            }
            if (shown != id) self->setInstance(shown); // another one has been opened meanwhile
        }, Qt::QueuedConnection);
    });
}

void ModHunt::answer(bool there)
{
    const Instance *i = m_store->find(m_instance);
    if (!i || !active() || !m_now.verdict.isEmpty() || i->state != QLatin1String("idle")) return;
    QJsonArray a = m_data.value(QLatin1String("answers")).toArray();
    a << there;
    m_data.insert(QLatin1String("answers"), a);
    m_data.remove(QLatin1String("played"));
    m_data.remove(QLatin1String("crashed"));
    save();
    think();
    // Once it's known, everything is on again until the person decides.
    apply([this](int n) { return !m_now.verdict.isEmpty() || m_now.on.contains(n); });
}

void ModHunt::back()
{
    const Instance *i = m_store->find(m_instance);
    QJsonArray a = m_data.value(QLatin1String("answers")).toArray();
    if (!i || a.isEmpty() || i->state != QLatin1String("idle")) return;
    a.removeLast();
    m_data.insert(QLatin1String("answers"), a);
    m_data.insert(QLatin1String("played"), true); // it was, to be answered
    m_data.remove(QLatin1String("crashed"));
    save();
    think();
    apply([this](int n) { return m_now.on.contains(n); });
}

void ModHunt::stop(const QStringList &off)
{
    const Instance *i = m_store->find(m_instance);
    if (!i || !active()) return;
    if (i->state != QLatin1String("idle")) { emit message(tr("Close %1 first.").arg(i->name), true); return; }
    const QJsonArray mods = m_data.value(QLatin1String("mods")).toArray();
    QSet<int> without;
    for (int n = 0; n < mods.size(); ++n)
        if (off.contains(mods.at(n).toObject().value(QLatin1String("file")).toString())) { without.insert(n); without += dependents(n); }
    apply([&](int n) { return !without.contains(n); });
    QFile::remove(file(m_instance));
    m_store->setHunting(m_instance, false);
    setInstance(m_instance);
}

void ModHunt::ended(const QString &id, bool crashed)
{
    if (!running(id)) return;
    QJsonObject d = Util::readJson(file(id));
    d.insert(QLatin1String("played"), true);
    d.insert(QLatin1String("crashed"), crashed);
    Util::writeJson(file(id), d);
    if (id == m_instance) setInstance(id);
    emit finished(id);
}
