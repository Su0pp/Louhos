#include "servers.h"
#include "instances.h"
#include "shared.h"
#include "util.h"

#include <QColor>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDnsLookup>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QtEndian>
#include <functional>

// ---- Asking a server

static constexpr int Patience = 6000, Biggest = 2 * 1024 * 1024;

bool ServerPing::split(const QString &in, QString &host, int &port)
{
    const QString a = in.trimmed();
    port = 0;
    QString p;
    if (a.startsWith(u'[')) { // [IPv6]:port
        const qsizetype end = a.indexOf(u']');
        if (end < 0) return false;
        host = a.mid(1, end - 1);
        p = a.mid(end + 1);
        if (!p.isEmpty() && !p.startsWith(u':')) return false;
        p = p.mid(1);
        if (QHostAddress(host).protocol() != QAbstractSocket::IPv6Protocol) return false;
    } else {
        if (a.count(u':') > 1) return false;
        host = a.section(u':', 0, 0);
        p = a.section(u':', 1);
        if (a.endsWith(u':')) return false;
    }
    if (!p.isEmpty()) {
        bool ok = false;
        port = p.toInt(&ok);
        if (!ok || port < 1 || port > 65535) return false;
    }
    if (host.isEmpty() || host.size() > 255) return false;
    for (const QChar c : host)
        if (c.isSpace() || c == u'/' || c == u'\\' || c == u'@' || c.unicode() < 32) return false;
    return true;
}

QByteArray ServerPing::number(quint32 n)
{
    QByteArray out;
    do {
        quint8 b = n & 0x7f;
        n >>= 7;
        if (n) b |= 0x80;
        out += char(b);
    } while (n);
    return out;
}

// -1: more is needed, -2: not a number
static qint64 takeNumber(const QByteArray &d, qsizetype &at)
{
    quint32 n = 0;
    for (int i = 0; i < 5; ++i) {
        if (at + i >= d.size()) return -1;
        const quint8 b = quint8(d.at(at + i));
        n |= quint32(b & 0x7f) << (7 * i);
        if (!(b & 0x80)) { at += i + 1; return qint64(n); }
    }
    return -2;
}

static QByteArray packet(const QByteArray &body) { return ServerPing::number(quint32(body.size())) + body; }

ServerPing::ServerPing(const QString &address, QObject *parent) : QObject(parent)
{
    int port = 0;
    if (!split(address, m_host, port)) {
        m_answer.problem = tr("That address doesn't look right");
        QTimer::singleShot(0, this, [this] { finish(m_answer); });
        return;
    }
    m_asked = m_host;
    QTimer::singleShot(Patience, this, [this] { if (!m_ended) { m_answer.problem = tr("No answer"); finish(m_answer); } });
    if (port || !QHostAddress(m_host).isNull() || m_host == QLatin1String("localhost")) {
        open(m_host, port ? port : 25565, false);
        return;
    }
    // A name can point at another address and port.
    auto *dns = new QDnsLookup(QDnsLookup::SRV, QStringLiteral("_minecraft._tcp.") + m_host, this);
    connect(dns, &QDnsLookup::finished, this, [this, dns] {
        if (m_ended) return;
        const auto found = dns->serviceRecords();
        if (dns->error() == QDnsLookup::NoError && !found.isEmpty()) {
            m_asked = found.first().target();
            if (m_asked.endsWith(u'.')) m_asked.chop(1);
            open(m_asked, found.first().port(), false);
        } else open(m_host, 25565, false);
    });
    dns->lookup();
}

void ServerPing::open(const QString &host, int port, bool old)
{
    m_port = port;
    m_old = old;
    m_in.clear();
    m_asked = host;
    if (m_socket) { m_socket->disconnect(this); m_socket->abort(); m_socket->deleteLater(); }
    m_socket = new QTcpSocket(this);
    connect(m_socket, &QTcpSocket::connected, this, [this] {
        m_sent = QDateTime::currentMSecsSinceEpoch();
        if (m_old) { m_socket->write("\xfe\x01"); return; }
        const QByteArray name = m_asked.toUtf8();
        QByteArray hello = number(0) + number(0xffffffffu) + number(quint32(name.size())) + name;
        hello += char(m_port >> 8);
        hello += char(m_port & 0xff);
        hello += number(1);
        m_socket->write(packet(hello) + packet(number(0)));
    });
    connect(m_socket, &QTcpSocket::readyRead, this, &ServerPing::incoming);
    auto gone = [this] {
        if (m_ended) return;
        m_socket->disconnect(this); // a hang-up is told twice: as an error too
        if (m_answer.on) { finish(m_answer); return; } // it only didn't say how long the way is
        // Before 1.7 servers only know the older question.
        if (!m_old && m_sent) { m_sent = 0; QTimer::singleShot(0, this, [this] { if (!m_ended) open(m_asked, m_port, true); }); return; }
        m_answer.problem = m_socket->error() == QAbstractSocket::HostNotFoundError ? tr("There's no such address") : tr("No answer");
        finish(m_answer);
    };
    connect(m_socket, &QTcpSocket::errorOccurred, this, gone);
    connect(m_socket, &QTcpSocket::disconnected, this, gone);
    m_socket->connectToHost(host, quint16(port));
}

void ServerPing::incoming()
{
    m_in += m_socket->readAll();
    if (m_in.size() > Biggest) { m_answer.problem = tr("Its answer made no sense"); finish(m_answer); return; }
    if (m_old) {
        if (m_in.size() < 3 || m_in.size() < 3 + 2 * qFromBigEndian<quint16>(m_in.constData() + 1)) return;
        const int ms = int(QDateTime::currentMSecsSinceEpoch() - m_sent);
        m_answer = readOld(m_in);
        m_answer.ms = ms;
        finish(m_answer);
        return;
    }
    for (;;) {
        qsizetype at = 0;
        const qint64 size = takeNumber(m_in, at);
        if (size == -1) return;
        if (size <= 0 || size > Biggest) { m_answer = {}; m_answer.problem = tr("Its answer made no sense"); finish(m_answer); return; }
        if (m_in.size() < at + size) return;
        const QByteArray p = m_in.mid(at, size);
        m_in.remove(0, at + size);
        qsizetype in = 0;
        const qint64 kind = takeNumber(p, in);
        if (kind == 0 && !m_answer.on) {
            const qint64 n = takeNumber(p, in);
            m_answer = n >= 0 ? read(p.mid(in, n)) : Answer();
            if (!m_answer.on) { m_answer.problem = tr("Its answer made no sense"); finish(m_answer); return; }
            m_sent = QDateTime::currentMSecsSinceEpoch();
            m_socket->write(packet(number(1) + QByteArray(8, '\7')));
        } else if (kind == 1 && m_answer.on) {
            m_answer.ms = int(QDateTime::currentMSecsSinceEpoch() - m_sent);
            finish(m_answer);
            return;
        }
    }
}

void ServerPing::finish(const Answer &a)
{
    if (m_ended) return;
    m_ended = true;
    if (m_socket) { m_socket->disconnect(this); m_socket->abort(); }
    const Answer copy = a;
    emit done(copy);
    deleteLater();
}

// Minecraft's sixteen colours; the darkest are lifted so they can be read on a dark card.
static QString colourOf(const QString &name)
{
    static const QHash<QString, QString> known{ { "black", "#565f89" }, { "dark_blue", "#5a6fd8" }, { "dark_green", "#4fae4f" }, { "dark_aqua", "#2aa9a9" }, { "dark_red", "#d05050" }, { "dark_purple", "#b45ac8" },
        { "gold", "#ffaa00" }, { "gray", "#aaaaaa" }, { "dark_gray", "#7a7f99" }, { "blue", "#8c8cff" }, { "green", "#55ff55" }, { "aqua", "#55ffff" }, { "red", "#ff6b6b" }, { "light_purple", "#ff7bff" }, { "yellow", "#ffff55" }, { "white", "#ffffff" } };
    if (known.contains(name)) return known.value(name);
    if (name.size() != 7 || !name.startsWith(u'#')) return {};
    QColor c = QColor::fromString(name);
    if (!c.isValid()) return {};
    if (c.lightnessF() < 0.5f) c = QColor::fromHslF(c.hslHueF() < 0 ? 0 : c.hslHueF(), c.hslSaturationF(), 0.6f);
    return c.name();
}

static QString wrap(const QString &plain, const QString &colour, bool bold)
{
    if (plain.isEmpty()) return {};
    QString s = plain.toHtmlEscaped().replace(u'\n', QLatin1String("<br>"));
    if (bold) s = QStringLiteral("<b>") + s + QStringLiteral("</b>");
    return colour.isEmpty() ? s : QStringLiteral("<font color=\"%1\">%2</font>").arg(colour, s);
}

// Text with codes in it, like §a for green
static QString coded(const QString &text, QString colour, bool bold)
{
    static const QString keys = QStringLiteral("0123456789abcdef");
    static const char *const names[] = { "black", "dark_blue", "dark_green", "dark_aqua", "dark_red", "dark_purple", "gold", "gray", "dark_gray", "blue", "green", "aqua", "red", "light_purple", "yellow", "white" };
    QString out, part;
    const QString first = colour;
    const bool firstBold = bold;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text.at(i) != u'§') { part += text.at(i); continue; }
        if (++i >= text.size()) break;
        const QChar k = text.at(i).toLower();
        out += wrap(part, colour, bold);
        part.clear();
        if (const qsizetype n = keys.indexOf(k); n >= 0) { colour = colourOf(QLatin1String(names[n])); bold = false; }
        else if (k == u'l') bold = true;
        else if (k == u'r') { colour = first; bold = firstBold; }
    }
    return out + wrap(part, colour, bold);
}

static QString component(const QJsonValue &v, const QString &colour, bool bold, int depth)
{
    if (depth > 32) return {};
    if (v.isString()) return coded(v.toString(), colour, bold);
    QString out;
    if (v.isArray()) {
        for (const QJsonValue &x : v.toArray()) out += component(x, colour, bold, depth + 1);
        return out;
    }
    const QJsonObject o = v.toObject();
    const QString own = colourOf(o.value(QLatin1String("color")).toString()), c = own.isEmpty() ? colour : own;
    const bool b = o.value(QLatin1String("bold")).toBool(bold);
    out = coded(o.value(QLatin1String("text")).toString(o.value(QLatin1String("translate")).toString()), c, b);
    for (const QJsonValue &x : o.value(QLatin1String("extra")).toArray()) out += component(x, c, b, depth + 1);
    return out;
}

QString ServerPing::styled(const QJsonValue &text) { return component(text, {}, false, 0).left(4000); }

static QString plainText(const QString &s)
{
    QString out;
    for (qsizetype i = 0; i < s.size(); ++i) {
        if (s.at(i) == u'§') { ++i; continue; }
        out += s.at(i);
    }
    return out.simplified().left(64);
}

ServerPing::Answer ServerPing::read(const QByteArray &json)
{
    Answer a;
    QJsonParseError e;
    const QJsonDocument d = QJsonDocument::fromJson(json, &e);
    if (!d.isObject()) return a;
    const QJsonObject o = d.object(), p = o.value(QLatin1String("players")).toObject();
    a.on = true;
    a.motd = styled(o.value(QLatin1String("description")));
    a.version = plainText(o.value(QLatin1String("version")).toObject().value(QLatin1String("name")).toString());
    a.online = p.value(QLatin1String("online")).toInt(-1);
    a.max = p.value(QLatin1String("max")).toInt(-1);
    for (const QJsonValue &s : p.value(QLatin1String("sample")).toArray()) {
        // Some use this for advertising: only what could be a player's name counts.
        const QString n = s.toObject().value(QLatin1String("name")).toString();
        const bool name = n.size() >= 2 && n.size() <= 20 && n != QLatin1String("Anonymous Player") && std::all_of(n.cbegin(), n.cend(), [](QChar c) { return c.isLetterOrNumber() || c == u'_' || c == u'.' || c == u'-' || c == u'*'; });
        if (name && !a.names.contains(n) && a.names.size() < 200) a.names << n;
    }
    const QString icon = o.value(QLatin1String("favicon")).toString(), start = QStringLiteral("data:image/png;base64,");
    if (icon.startsWith(start) && icon.size() < 512 * 1024) a.icon = QByteArray::fromBase64(icon.mid(start.size()).remove(u'\n').toLatin1());
    return a;
}

ServerPing::Answer ServerPing::readOld(const QByteArray &d)
{
    Answer a;
    if (d.size() < 3 || quint8(d.at(0)) != 0xff) { a.problem = tr("Its answer made no sense"); return a; }
    const int n = qMin<int>(qFromBigEndian<quint16>(d.constData() + 1), int(d.size() - 3) / 2);
    QString s;
    for (int i = 0; i < n; ++i) s += QChar(qFromBigEndian<quint16>(d.constData() + 3 + 2 * i));
    QStringList p;
    if (s.startsWith(QStringLiteral("§1"))) {
        const QStringList all = s.split(QChar(0));
        if (all.size() >= 6) { a.version = plainText(all.at(2)); p = all.mid(3); }
    } else p = s.split(u'§');
    if (p.size() < 3) { a.problem = tr("Its answer made no sense"); return a; }
    a.on = true;
    a.motd = coded(p.at(0), {}, false);
    a.online = p.at(p.size() - 2).toInt();
    a.max = p.last().toInt();
    return a;
}

// ---- servers.dat

// Java writes text its own way: a pair of surrogates as two characters, and zero as two bytes.
static QByteArray javaText(const QString &s)
{
    QByteArray out;
    for (const QChar q : s) {
        const ushort c = q.unicode();
        if (c && c < 0x80) out += char(c);
        else if (c < 0x800) { out += char(0xc0 | (c >> 6)); out += char(0x80 | (c & 0x3f)); }
        else { out += char(0xe0 | (c >> 12)); out += char(0x80 | ((c >> 6) & 0x3f)); out += char(0x80 | (c & 0x3f)); }
    }
    return out;
}
static QString fromJava(const QByteArray &d)
{
    QString out;
    for (qsizetype i = 0; i < d.size();) {
        const quint8 a = quint8(d.at(i));
        auto next = [&](qsizetype n) { return i + n < d.size() ? quint8(d.at(i + n)) & 0x3f : 0; };
        if (a < 0x80) { out += QChar(a); ++i; }
        else if ((a & 0xe0) == 0xc0) { out += QChar(ushort(((a & 0x1f) << 6) | next(1))); i += 2; }
        else if ((a & 0xf0) == 0xe0) { out += QChar(ushort(((a & 0x0f) << 12) | (next(1) << 6) | next(2))); i += 3; }
        else { out += QChar(0xfffd); ++i; }
    }
    return out;
}
static QByteArray big16(qsizetype n) { QByteArray b(2, 0); qToBigEndian<quint16>(quint16(n), b.data()); return b; }
static QByteArray big32(qsizetype n) { QByteArray b(4, 0); qToBigEndian<qint32>(qint32(n), b.data()); return b; }
static QByteArray textValue(const QString &s) { const QByteArray d = javaText(s).left(65535); return big16(d.size()) + d; }

namespace {
struct Walk {
    const QByteArray &d;
    qsizetype at = 0;
    bool bad = false;
    qint64 num(int bytes)
    {
        if (bad || at + bytes > d.size()) { bad = true; return 0; }
        qint64 v = 0;
        for (int i = 0; i < bytes; ++i) v = (v << 8) | quint8(d.at(at + i));
        at += bytes;
        return bytes == 4 ? qint32(v) : v;
    }
    void skip(qint64 n) { if (bad || n < 0 || at + n > d.size()) bad = true; else at += n; }
    QByteArray name() { const qint64 n = num(2); const qsizetype from = at; skip(n); return bad ? QByteArray() : d.mid(from, n); }
    void value(int type, int depth)
    {
        if (depth > 64) bad = true;
        if (bad) return;
        switch (type) {
        case 1: skip(1); break;
        case 2: skip(2); break;
        case 3: case 5: skip(4); break;
        case 4: case 6: skip(8); break;
        case 7: skip(num(4)); break;
        case 8: skip(num(2)); break;
        case 9: {
            const int t = int(num(1));
            const qint64 n = num(4);
            if (t == 0 && n > 0) bad = true;
            for (qint64 i = 0; i < n && !bad; ++i) value(t, depth + 1);
            break;
        }
        case 10: tags(depth + 1); break;
        case 11: skip(num(4) * 4); break;
        case 12: skip(num(4) * 8); break;
        default: bad = true;
        }
    }
    QList<Servers::Tag> tags(int depth)
    {
        QList<Servers::Tag> out;
        while (!bad) {
            const int t = int(num(1));
            if (bad || t == 0) break;
            Servers::Tag x;
            x.type = t;
            x.name = name();
            const qsizetype from = at;
            value(t, depth);
            if (!bad) { x.value = d.mid(from, at - from); out << x; }
        }
        return out;
    }
};
}

bool Servers::parse(const QByteArray &file, QList<Tag> &root, QList<QList<Tag>> &servers)
{
    root.clear();
    servers.clear();
    Walk w{ file };
    if (w.num(1) != 10) return false;
    w.name();
    root = w.tags(0);
    if (w.bad) return false;
    for (const Tag &t : std::as_const(root)) {
        if (t.name != "servers") continue;
        if (t.type != 9) return false;
        Walk l{ t.value };
        const int type = int(l.num(1));
        const qint64 n = l.num(4);
        if (n > 0 && type != 10) return false;
        for (qint64 i = 0; i < n && !l.bad; ++i) servers << l.tags(1);
        if (l.bad) return false;
    }
    return true;
}

static QByteArray pack(const QList<Servers::Tag> &tags)
{
    QByteArray out;
    for (const Servers::Tag &t : tags) out += char(t.type) + big16(t.name.size()) + t.name + t.value;
    return out + char(0);
}

QByteArray Servers::write(const QList<Tag> &in, const QList<QList<Tag>> &servers)
{
    QByteArray list(1, char(10));
    list += big32(servers.size());
    for (const auto &s : servers) list += pack(s);
    QList<Tag> root = in;
    bool put = false;
    for (Tag &t : root)
        if (t.name == "servers") { t = { 9, "servers", list }; put = true; }
    if (!put) root << Tag{ 9, "servers", list };
    return QByteArray("\x0a\0\0", 3) + pack(root);
}

QString Servers::text(const QList<Tag> &tags, const char *name)
{
    for (const Tag &t : tags)
        if (t.type == 8 && t.name == name) return fromJava(t.value.mid(2));
    return {};
}

static void setText(QList<Servers::Tag> &tags, const char *name, const QString &s)
{
    for (Servers::Tag &t : tags)
        if (t.name == name) { t = { 8, name, textValue(s) }; return; }
    tags << Servers::Tag{ 8, name, textValue(s) };
}

// ---- The list

QHash<int, QByteArray> Servers::roleNames() const
{
    return { { Qt::UserRole, "name" }, { Qt::UserRole + 1, "address" }, { Qt::UserRole + 2, "icon" }, { Qt::UserRole + 3, "asking" }, { Qt::UserRole + 4, "on" }, { Qt::UserRole + 5, "motd" },
             { Qt::UserRole + 6, "online" }, { Qt::UserRole + 7, "max" }, { Qt::UserRole + 8, "names" }, { Qt::UserRole + 9, "ms" }, { Qt::UserRole + 10, "version" }, { Qt::UserRole + 11, "problem" } };
}

// Pictures come from outside, so they're only shown, never trusted: small, and a PNG by its first bytes.
static QString keepIcon(const QByteArray &png)
{
    if (!png.startsWith("\x89PNG\r\n\x1a\n") || png.size() > 256 * 1024) return {};
    const QString f = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/servers/")
        + QString::fromLatin1(QCryptographicHash::hash(png, QCryptographicHash::Sha1).toHex()) + QStringLiteral(".png");
    return QFileInfo::exists(f) || Util::writeFile(f, png) ? f : QString();
}

QVariant Servers::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= m_shown.size()) return {};
    const Entry &e = m_list.at(m_shown.at(i.row()));
    const auto &a = e.answer;
    switch (role - Qt::UserRole) {
    case 0: { const QString n = plainText(text(e.tags, "name")); return n.isEmpty() ? text(e.tags, "ip") : n; }
    case 1: return text(e.tags, "ip");
    case 2: return keepIcon(a.icon.isEmpty() ? QByteArray::fromBase64(text(e.tags, "icon").remove(u'\n').toLatin1()) : a.icon);
    case 3: return e.asking;
    case 4: return a.on;
    case 5: return a.motd;
    case 6: return a.online;
    case 7: return a.max;
    case 8: return a.names;
    case 9: return a.ms;
    case 10: return a.version;
    case 11: return a.problem;
    }
    return {};
}

QString Servers::file() const { return Util::path(QStringLiteral("instances/%1/minecraft/servers.dat").arg(m_instance)); }

void Servers::setInstance(const QString &id)
{
    if (id == m_instance) return;
    m_instance = id;
    look();
}

void Servers::look()
{
    ++m_gen;
    const Instance *in = m_store->find(m_instance);
    // With shared servers, the common list is the one that counts.
    if (in && in->state == QLatin1String("idle") && Shared::parts(in->share).contains(QLatin1String("servers"))) Shared::bring(m_instance, in->version, { QStringLiteral("servers") });
    QHash<QString, ServerPing::Answer> before;
    for (const Entry &e : std::as_const(m_list)) before.insert(text(e.tags, "ip"), e.answer);
    beginResetModel();
    m_list.clear();
    m_shown.clear();
    m_root.clear();
    m_damaged = false;
    QFile f(file());
    if (in && f.open(QIODevice::ReadOnly)) {
        QList<QList<Tag>> all;
        const QByteArray d = f.read(64 * 1024 * 1024);
        m_damaged = !d.isEmpty() && !parse(d, m_root, all);
        if (!m_damaged)
            for (const auto &tags : std::as_const(all)) {
                const bool hidden = std::any_of(tags.cbegin(), tags.cend(), [](const Tag &t) { return t.type == 1 && t.name == "hidden" && t.value != QByteArray(1, 0); });
                if (!hidden) m_shown << int(m_list.size());
                Entry e;
                e.tags = tags;
                e.answer = before.value(text(tags, "ip"));
                m_list << e;
            }
    }
    endResetModel();
    emit changed();
    for (const int n : std::as_const(m_shown)) ask(n);
}

void Servers::ask(int n)
{
    m_list[n].asking = true;
    auto tell = [this, n] { if (const int row = int(m_shown.indexOf(n)); row >= 0) emit dataChanged(index(row), index(row)); };
    tell();
    auto *p = new ServerPing(text(m_list.at(n).tags, "ip"), this);
    connect(p, &ServerPing::done, this, [this, n, gen = m_gen, tell](const ServerPing::Answer &a) {
        if (gen != m_gen || n >= m_list.size()) return;
        m_list[n].answer = a;
        m_list[n].asking = false;
        tell();
    });
}

bool Servers::put(const QList<QList<Tag>> &servers)
{
    const Instance *in = m_store->find(m_instance);
    if (!in || m_damaged) return false;
    if (in->state != QLatin1String("idle")) { emit message(tr("Close %1 first. Minecraft writes the list when it closes.").arg(in->name), true); return false; }
    QString error;
    if (!Util::writeFile(file(), write(m_root, servers), &error)) { emit message(error, true); return false; }
    if (Shared::parts(in->share).contains(QLatin1String("servers"))) Shared::keep(m_instance, in->version, { QStringLiteral("servers") }, {});
    look();
    return true;
}

void Servers::save(int row, const QString &name, const QString &address)
{
    if (!usable(address)) { emit message(tr("That address doesn't look right."), true); return; }
    QList<QList<Tag>> all;
    for (const Entry &e : std::as_const(m_list)) all << e.tags;
    const bool fresh = row < 0 || row >= m_shown.size();
    QList<Tag> t = fresh ? QList<Tag>() : m_list.at(m_shown.at(row)).tags;
    const QString ip = address.trimmed(), title = name.trimmed().isEmpty() ? ip : name.trimmed();
    if (!fresh && text(t, "ip") != ip) // what was said about the old address doesn't go for the new one
        t.removeIf([](const Tag &x) { return x.name == "icon" || x.name == "acceptTextures" || x.name == "acceptedCodeOfConduct"; });
    setText(t, "name", title);
    setText(t, "ip", ip);
    if (fresh) all << t;
    else all[m_shown.at(row)] = t;
    put(all);
}

void Servers::remove(int row)
{
    if (row < 0 || row >= m_shown.size()) return;
    const QString name = data(index(row), Qt::UserRole).toString();
    QList<QList<Tag>> all;
    for (int i = 0; i < m_list.size(); ++i)
        if (i != m_shown.at(row)) all << m_list.at(i).tags;
    if (put(all)) emit message(tr("%1 is off the list.").arg(name), false);
}
