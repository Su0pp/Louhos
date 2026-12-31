#include "modclash.h"
#include "util.h"

#include <QDir>
#include <QRegularExpression>
#include <algorithm>

static bool number(const QString &v) { return !v.isEmpty() && v.at(0).isDigit(); }

// "2.0-" with nothing after the dash comes before every 2.0 there is, also its betas.
static int compare(const QString &version, const QString &bound)
{
    if (!bound.endsWith(u'-')) return Util::compareVersions(version, bound);
    const int c = Util::compareVersions(version.section(u'+', 0, 0).section(u'-', 0, 0), bound.chopped(1));
    return c == 0 ? 1 : c;
}

static QString next(const QString &v, int part) // 1.2.3, 1 -> 1.3-
{
    QStringList n = v.section(u'+', 0, 0).section(u'-', 0, 0).split(u'.');
    while (n.size() <= part) n << QStringLiteral("0");
    n = n.mid(0, part + 1);
    n[part] = QString::number(n.at(part).toInt() + 1);
    return n.join(u'.') + u'-';
}

static bool one(const QString &term, const QString &version)
{
    static const QRegularExpression split(QStringLiteral("^(>=|<=|>|<|=|~|\\^)?\\s*v?(.+)$")), any(QStringLiteral("^(\\d+(?:\\.\\d+)*)(?:\\.[xX*])+$"));
    if (term == QLatin1String("*") || term == version) return true;
    const auto m = split.match(term);
    const QString op = m.captured(1), v = m.captured(2);
    // Other names of versions can only be the same or not.
    if (!m.hasMatch() || !number(v) || !number(version)) return false;
    if (const auto x = any.match(v); x.hasMatch()) return compare(version, x.captured(1) + u'-') >= 0 && compare(version, next(x.captured(1), int(x.captured(1).count(u'.')))) < 0;
    const int c = compare(version, v);
    if (op == QLatin1String(">=")) return c >= 0;
    if (op == QLatin1String("<=")) return c <= 0;
    if (op == QLatin1String(">")) return c > 0;
    if (op == QLatin1String("<")) return c < 0;
    if (op == QLatin1String("~")) return c >= 0 && compare(version, next(v, 1)) < 0;
    if (op == QLatin1String("^")) return c >= 0 && compare(version, next(v, 0)) < 0;
    return c == 0;
}

bool ModClash::matches(const QString &range, const QString &version, bool maven)
{
    const QString r = range.trimmed();
    if (r == QLatin1String("*") || (maven && r.isEmpty())) return true;
    if (!maven) {
        static const QRegularExpression gap(QStringLiteral("(>=|<=|>|<|=|~|\\^)\\s+"));
        const QStringList terms = QString(r).replace(gap, QStringLiteral("\\1")).split(u' ', Qt::SkipEmptyParts);
        return !terms.isEmpty() && std::all_of(terms.cbegin(), terms.cend(), [&version](const QString &t) { return one(t, version); });
    }
    if (!number(version)) return false;
    static const QRegularExpression part(QStringLiteral("([\\[(])\\s*([^,\\])]*?)\\s*(?:(,)\\s*([^\\])]*?)\\s*)?([\\])])"));
    bool some = false;
    for (auto it = part.globalMatch(r); it.hasNext();) {
        const auto m = it.next();
        some = true;
        const QString lo = m.captured(2), hi = m.captured(4);
        if (m.captured(3).isEmpty()) { if (Util::compareVersions(version, lo) == 0) return true; continue; }
        const int a = lo.isEmpty() ? 1 : Util::compareVersions(version, lo), b = hi.isEmpty() ? -1 : Util::compareVersions(version, hi);
        if ((a > 0 || (a == 0 && m.captured(1) == QLatin1String("["))) && (b < 0 || (b == 0 && m.captured(5) == QLatin1String("]")))) return true;
    }
    return !some && Util::compareVersions(version, r) >= 0; // a version alone: from there on
}

QVector<ModClash::Clash> ModClash::find(const QVector<Content::Item> &mods)
{
    QVector<Clash> out;
    for (int a = 0; a < mods.size(); ++a) {
        if (!mods.at(a).enabled) continue;
        for (const Content::Item::Break &b : mods.at(a).breaks)
            for (int c = 0; c < mods.size(); ++c) {
                const Content::Item &m = mods.at(c);
                if (c == a || !m.enabled || !m.gives.contains(b.id) || !std::any_of(b.ranges.cbegin(), b.ranges.cend(), [&](const QString &r) { return matches(r, m.own, b.maven); })) continue;
                // Both can say it about each other.
                const auto same = std::find_if(out.begin(), out.end(), [&](const Clash &x) { return (x.one == a && x.other == c) || (x.one == c && x.other == a); });
                if (same == out.end()) out << Clash{ a, c, b.hard };
                else same->hard = same->hard || b.hard;
            }
    }
    return out;
}

QVector<Content::Item> ModClash::read(const QString &dir)
{
    QVector<Content::Item> out;
    for (const QString &f : QDir(dir).entryList({ QStringLiteral("*.jar") }, QDir::Files, QDir::Name | QDir::IgnoreCase)) out << Content::known(dir + u'/' + f, QStringLiteral("mod"));
    return out;
}
