#include "gamelog.h"
#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QXmlStreamReader>

static constexpr int Limit = 12000;

QVariant GameLog::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= m_lines.size()) return {};
    return role == Qt::UserRole ? m_lines.at(i.row()).text : role == Qt::UserRole + 1 ? m_lines.at(i.row()).level : QVariant();
}

void GameLog::feed(const QByteArray &data)
{
    m_rest += data;
    QVector<Line> out;
    qsizetype at = 0, nl;
    while ((nl = m_rest.indexOf('\n', at)) >= 0) {
        take(QString::fromUtf8(m_rest.constData() + at, nl - at), out);
        at = nl + 1;
    }
    m_rest.remove(0, at);
    append(out);
}

void GameLog::finish()
{
    QVector<Line> out;
    if (!m_rest.isEmpty()) take(QString::fromUtf8(m_rest), out);
    m_rest.clear();
    if (!m_event.isEmpty()) out << Line{ m_event, m_level };
    m_event.clear();
    append(out);
}

void GameLog::take(const QString &raw, QVector<Line> &out)
{
    QString line = raw;
    while (line.endsWith(u'\r')) line.chop(1);
    if (!m_event.isEmpty() || line.trimmed().startsWith(QLatin1String("<log4j:Event"))) {
        m_event += line + u'\n';
        if (line.contains(QLatin1String("</log4j:Event>")) || m_event.size() > 1000000) {
            event(m_event, out);
            m_event.clear();
        }
        return;
    }
    if (line.isEmpty()) return;
    // Older versions print plain lines: "[12:00:00] [main/WARN]: ...". What follows without a
    // bracket (a stack trace) belongs to the line before.
    if (line.contains(QLatin1String("/ERROR]")) || line.contains(QLatin1String("/FATAL]")) || line.startsWith(QLatin1String("Exception in")))
        m_level = QStringLiteral("error");
    else if (line.contains(QLatin1String("/WARN]"))) m_level = QStringLiteral("warn");
    else if (line.startsWith(u'[')) m_level = QStringLiteral("info");
    out << Line{ line, m_level };
}

void GameLog::event(const QString &xml, QVector<Line> &out)
{
    QXmlStreamReader r(xml);
    r.setNamespaceProcessing(false);
    QString head, message, thrown, level;
    while (!r.atEnd()) {
        if (r.readNext() != QXmlStreamReader::StartElement) continue;
        const auto name = r.qualifiedName();
        if (name == QLatin1String("log4j:Event")) {
            const auto a = r.attributes();
            level = a.value(QLatin1String("level")).toString();
            const QDateTime t = QDateTime::fromMSecsSinceEpoch(a.value(QLatin1String("timestamp")).toLongLong());
            head = QStringLiteral("[%1] [%2/%3]: ").arg(t.toString(QStringLiteral("HH:mm:ss")), a.value(QLatin1String("thread")).toString(), level);
        } else if (name == QLatin1String("log4j:Message")) message = r.readElementText();
        else if (name == QLatin1String("log4j:Throwable")) thrown = r.readElementText();
    }
    const QString l = level == QLatin1String("ERROR") || level == QLatin1String("FATAL") ? QStringLiteral("error")
                    : level == QLatin1String("WARN") ? QStringLiteral("warn") : QStringLiteral("info");
    if (head.isEmpty()) { out << Line{ xml.trimmed(), l }; return; }
    bool first = true;
    for (const QString &s : message.split(u'\n')) {
        out << Line{ (first ? head : QString()) + s, l };
        first = false;
    }
    for (const QString &s : thrown.split(u'\n', Qt::SkipEmptyParts)) out << Line{ s, l };
}

void GameLog::append(QVector<Line> lines)
{
    if (lines.isEmpty()) return;
    if (lines.size() > Limit) lines = lines.mid(lines.size() - Limit);
    if (m_secret.size() > 8)
        for (Line &l : lines) l.text.replace(m_secret, QLatin1String("<your sign-in>"));
    const int over = int(m_lines.size() + lines.size()) - Limit;
    if (over > 0) {
        const int drop = qMin<int>(m_lines.size(), over + 500); // some at a time, not one for each line
        beginRemoveRows({}, 0, drop - 1);
        m_lines.remove(0, drop);
        endRemoveRows();
    }
    beginInsertRows({}, int(m_lines.size()), int(m_lines.size() + lines.size()) - 1);
    m_lines += lines;
    endInsertRows();
    emit countChanged();
    QStringList said;
    for (const Line &l : std::as_const(lines)) said << l.text;
    emit printed(said);
}

void GameLog::note(const QString &text, const QString &level) { append({ Line{ text, level } }); }

void GameLog::clear()
{
    beginResetModel();
    m_lines.clear();
    m_rest.clear();
    m_event.clear();
    endResetModel();
    emit countChanged();
}

QString GameLog::text() const
{
    QString all;
    for (const Line &l : m_lines) all += l.text + u'\n';
    return all;
}

void GameLog::copyAll() const { QGuiApplication::clipboard()->setText(text()); }
