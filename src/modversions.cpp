#include "modversions.h"
#include "instances.h"
#include "modrinth.h"
#include "util.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QUrlQuery>

static QString asList(const QStringList &l) { return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(l)).toJson(QJsonDocument::Compact)); }
static QString day(const QString &iso) { return QLocale(QLocale::English).toString(QDateTime::fromString(iso, Qt::ISODate).date(), QStringLiteral("d MMM yyyy")); }

void ModVersions::look(const QString &instance, const QString &kind, const QString &project)
{
    const Instance *i = m_store->find(instance);
    const QString key = instance + u'|' + kind + u'|' + project + (i ? u'|' + i->version + u'|' + i->loader : QString());
    if (key == m_key && (m_busy || m_error.isEmpty())) { emit changed(); return; }
    m_key = key;
    m_project = project;
    m_list.clear();
    m_error.clear();
    m_busy = i;
    emit changed();
    if (!i) return;
    const QStringList loaders = Modrinth::loadersFor(kind, i->loader);
    QUrl u(QStringLiteral("https://api.modrinth.com/v2/project/%1/version").arg(project));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("loaders"), QString::fromLatin1(QUrl::toPercentEncoding(asList(loaders))));
    q.addQueryItem(QStringLiteral("include_changelog"), QStringLiteral("false"));
    u.setQuery(q);
    QNetworkReply *r = m_net->get(Util::request(u));
    connect(r, &QNetworkReply::finished, this, [this, r, key, game = i->version] {
        r->deleteLater();
        if (key != m_key) return;
        m_busy = false;
        const QJsonArray all = QJsonDocument::fromJson(r->readAll()).array();
        if (r->error() != QNetworkReply::NoError) m_error = tr("Couldn't reach Modrinth: %1").arg(r->errorString());
        else if (all.isEmpty()) m_error = tr("It has no versions for this mod loader.");
        for (const QJsonValue &v : all) {
            const QJsonObject o = v.toObject();
            QStringList games;
            for (const QJsonValue &g : o.value(QLatin1String("game_versions")).toArray()) games << g.toString();
            const QString type = o.value(QLatin1String("version_type")).toString(), when = o.value(QLatin1String("date_published")).toString();
            m_list << QVariantMap{ { "id", o.value(QLatin1String("id")).toString() }, { "number", o.value(QLatin1String("version_number")).toString() }, { "name", o.value(QLatin1String("name")).toString() },
                                   { "date", day(when) }, { "time", when }, { "type", type }, { "stable", type == QLatin1String("release") }, { "games", games.join(QStringLiteral(", ")) }, { "fits", games.contains(game) } };
        }
        std::stable_sort(m_list.begin(), m_list.end(), [](const QVariant &a, const QVariant &b) { return a.toMap().value(QStringLiteral("time")).toString() > b.toMap().value(QStringLiteral("time")).toString(); });
        emit changed();
    });
}

// Written by anyone, so only text and links are left: no pictures (they'd be fetched from anywhere) and no HTML.
QString ModVersions::tidy(const QString &in)
{
    static const QRegularExpression linkedPicture(QStringLiteral("\\[!\\[[^\\]]*\\]\\([^)]*\\)\\]\\([^)]*\\)")), picture(QStringLiteral("!\\[[^\\]]*\\](\\([^)]*\\)|\\[[^\\]]*\\])")),
        comment(QStringLiteral("<!--.*?-->"), QRegularExpression::DotMatchesEverythingOption), lineBreak(QStringLiteral("<br\\s*/?>"), QRegularExpression::CaseInsensitiveOption),
        item(QStringLiteral("<li[^>]*>"), QRegularExpression::CaseInsensitiveOption), tag(QStringLiteral("</?[a-zA-Z][^>]*>")),
        heading(QStringLiteral("^ {0,3}#{1,6}[ \\t]+(.*?)[ \\t]*#*$"), QRegularExpression::MultilineOption), under(QStringLiteral("^(.+)\\n(=+|-{2,})[ \\t]*$"), QRegularExpression::MultilineOption),
        gaps(QStringLiteral("\\n{3,}"));
    QString s = in.left(20000);
    s.remove(u'\r');
    s.remove(linkedPicture).remove(picture).remove(comment);
    static const QRegularExpression address(QStringLiteral("<(https?://[^>\\s]+)>"));
    s.replace(address, QStringLiteral("\\1"));
    s.replace(lineBreak, QStringLiteral("\n")).replace(item, QStringLiteral("\n- ")).remove(tag);
    // Headings as bold lines: they'd be bigger than the dialog's own title.
    s.replace(under, QStringLiteral("\n**\\1**\n"));
    QString out;
    for (const QString &l : s.split(u'\n')) {
        const auto m = heading.match(l);
        const QString t = m.captured(1).remove(QStringLiteral("**")).trimmed();
        out += m.hasMatch() ? (t.isEmpty() ? QString() : QStringLiteral("\n**%1**\n").arg(t)) : l;
        out += u'\n';
    }
    static const QRegularExpression left(QStringLiteral("<(?=[a-zA-Z!/?])")); // a tag that never ended
    out.replace(left, QStringLiteral("&lt;"));
    return out.replace(gaps, QStringLiteral("\n\n")).trimmed();
}

void ModVersions::read(const QStringList &versions)
{
    const QStringList wanted = versions.mid(0, 15); // enough to read
    if (wanted == m_wanted && (m_reading || !m_notes.isEmpty())) return;
    m_wanted = wanted;
    QStringList ask;
    for (const QString &v : wanted) if (!v.isEmpty() && !m_known.contains(v)) ask << v;
    m_reading = !ask.isEmpty();
    if (!m_reading) { show(); return; }
    m_notes.clear();
    emit notesChanged();
    QUrl u(QStringLiteral("https://api.modrinth.com/v2/versions"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("ids"), QString::fromLatin1(QUrl::toPercentEncoding(asList(ask))));
    q.addQueryItem(QStringLiteral("include_changelog"), QStringLiteral("true"));
    u.setQuery(q);
    QNetworkReply *r = m_net->get(Util::request(u));
    connect(r, &QNetworkReply::finished, this, [this, r, wanted] {
        r->deleteLater();
        for (const QJsonValue &v : QJsonDocument::fromJson(r->readAll()).array()) {
            const QJsonObject o = v.toObject();
            m_known.insert(o.value(QLatin1String("id")).toString(), { o.value(QLatin1String("version_number")).toString(), day(o.value(QLatin1String("date_published")).toString()), tidy(o.value(QLatin1String("changelog")).toString()) });
        }
        if (wanted != m_wanted) return;
        m_reading = false;
        if (r->error() != QNetworkReply::NoError) { m_notes = tr("Couldn't reach Modrinth to read what changed."); m_wanted.clear(); emit notesChanged(); return; }
        show();
    });
}

void ModVersions::show()
{
    QString out;
    for (const QString &v : std::as_const(m_wanted)) {
        if (!m_known.contains(v)) continue;
        const Note n = m_known.value(v);
        QString number = n.number;
        number.replace(QRegularExpression(QStringLiteral("([\\\\`*_\\[\\]<>#])")), QStringLiteral("\\\\1"));
        if (m_wanted.size() > 1) out += QStringLiteral("### %1, %2\n\n").arg(number, n.date);
        out += (n.text.isEmpty() ? tr("*Its makers didn't write what changed.*") : n.text) + QStringLiteral("\n\n");
    }
    if (out.isEmpty() && !m_wanted.isEmpty()) out = tr("*Its makers didn't write what changed.*");
    m_notes = out.trimmed();
    m_reading = false;
    emit notesChanged();
}
