#include "discord.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QtEndian>

static const char AppId[] = "1587912485996855521"; // Louhos at Discord. Not a secret.
enum Op : quint32 { Handshake, Frame, Close, Ping, Pong };

Discord::Discord(QObject *parent) : QObject(parent)
{
    // One that's opened later should see it too.
    m_timer.setInterval(15000);
    connect(&m_timer, &QTimer::timeout, this, &Discord::look);
}

Discord::~Discord()
{
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) { it.key()->disconnect(this); it.key()->abort(); }
}

QStringList Discord::sockets()
{
    QStringList out;
    QSet<QString> seen;
    const QString run = qEnvironmentVariable("XDG_RUNTIME_DIR", QStringLiteral("/tmp"));
    QStringList dirs{ run, run + QStringLiteral("/snap.discord") };
    for (const QString &d : QDir(run + QStringLiteral("/app")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) dirs << run + QStringLiteral("/app/") + d;
    for (const QString &d : QDir(run + QStringLiteral("/.flatpak")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) dirs << run + QStringLiteral("/.flatpak/") + d + QStringLiteral("/xdg-run");
    for (const QString &d : std::as_const(dirs))
        for (const QString &f : QDir(d).entryList({ QStringLiteral("discord-ipc-?") }, QDir::System | QDir::Files | QDir::Hidden)) {
            const QString real = QFileInfo(d + u'/' + f).canonicalFilePath();
            if (!real.isEmpty() && !seen.contains(real)) { seen.insert(real); out << real; }
        }
    return out;
}

QByteArray Discord::frame(quint32 op, const QJsonObject &o)
{
    const QByteArray d = QJsonDocument(o).toJson(QJsonDocument::Compact);
    QByteArray head(8, 0);
    qToLittleEndian(op, head.data());
    qToLittleEndian(quint32(d.size()), head.data() + 4);
    return head + d;
}

void Discord::show(const Activity &a)
{
    if (m_on && a == m_activity) return;
    m_on = true;
    m_activity = a;
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) if (it->ready) send(it.key());
    if (!m_timer.isActive()) { m_timer.start(); look(); }
}

void Discord::clear()
{
    if (!m_on) return;
    m_on = false;
    m_timer.stop();
    const auto all = std::exchange(m_clients, {});
    for (auto it = all.begin(); it != all.end(); ++it) {
        QLocalSocket *s = it.key();
        s->disconnect(this);
        connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
        if (it->ready) send(s);
        if (s->state() == QLocalSocket::ConnectedState) s->disconnectFromServer(); // after what's still to be written
        else s->deleteLater();
    }
}

void Discord::look()
{
    QSet<QString> have;
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) have.insert(it.key()->serverName());
    for (const QString &path : sockets()) {
        if (have.contains(path)) continue;
        auto *s = new QLocalSocket(this);
        m_clients.insert(s, {});
        auto gone = [this, s] { if (m_clients.remove(s)) s->deleteLater(); };
        connect(s, &QLocalSocket::connected, this, [s] { s->write(frame(Handshake, { { "v", 1 }, { "client_id", QLatin1String(AppId) } })); });
        connect(s, &QLocalSocket::readyRead, this, [this, s] { read(s); });
        connect(s, &QLocalSocket::disconnected, this, gone);
        connect(s, &QLocalSocket::errorOccurred, this, gone);
        s->connectToServer(path);
    }
}

void Discord::read(QLocalSocket *s)
{
    if (!m_clients.contains(s)) return;
    Client &c = m_clients[s];
    c.rest += s->readAll();
    while (c.rest.size() >= 8) {
        const quint32 op = qFromLittleEndian<quint32>(c.rest.constData()), size = qFromLittleEndian<quint32>(c.rest.constData() + 4);
        if (size > 1024 * 1024) { s->abort(); return; }
        if (quint32(c.rest.size()) < 8 + size) return;
        const QJsonObject o = QJsonDocument::fromJson(c.rest.mid(8, size)).object();
        c.rest.remove(0, 8 + size);
        if (op == Ping) s->write(frame(Pong, o));
        else if (op == Close) { s->disconnectFromServer(); return; }
        else if (!c.ready && o.value(QLatin1String("evt")).toString() == QLatin1String("READY")) { c.ready = true; send(s); }
    }
}

void Discord::send(QLocalSocket *s)
{
    QJsonObject args{ { "pid", m_activity.pid > 0 ? m_activity.pid : QCoreApplication::applicationPid() } };
    if (m_on) {
        // Between 2 and 128 characters, or the whole thing is refused.
        auto fit = [](const QString &t) { return t.size() < 2 ? t.leftJustified(2, QChar(0x2800)) : t.left(128); };
        QJsonObject a{ { "details", fit(m_activity.details) }, { "timestamps", QJsonObject{ { "start", m_activity.since.toSecsSinceEpoch() } } }, { "instance", false } };
        if (!m_activity.state.isEmpty()) a.insert(QStringLiteral("state"), fit(m_activity.state));
        const QString own = QStringLiteral("louhos");
        QJsonObject pictures{ { "large_image", m_activity.image.isEmpty() ? own : m_activity.image }, { "large_text", fit(m_activity.imageText) } };
        if (!m_activity.image.isEmpty()) { pictures.insert(QStringLiteral("small_image"), own); pictures.insert(QStringLiteral("small_text"), QStringLiteral("Louhos")); }
        a.insert(QStringLiteral("assets"), pictures);
        args.insert(QStringLiteral("activity"), a);
    }
    s->write(frame(Frame, { { "cmd", "SET_ACTIVITY" }, { "args", args }, { "nonce", QString::number(++m_nonce) } }));
}

QString Discord::place(const QString &line)
{
    // "[12:00:00] [Render thread/INFO]: what it says". Chat is in the log too, but then that starts with [CHAT].
    const qsizetype at = line.indexOf(QLatin1String("]: "));
    if (at < 0) return {};
    const QString said = line.mid(at + 3);
    static const QRegularExpression connecting(QStringLiteral("^Connecting to ([^\\s,]+), \\d+$"));
    if (const auto m = connecting.match(said); m.hasMatch()) return QStringLiteral("multi:") + m.captured(1);
    if (said.startsWith(QLatin1String("Starting integrated minecraft server"))) return QStringLiteral("single");
    if (said.startsWith(QLatin1String("Stopping singleplayer server")) || said == QLatin1String("Stopping server") || said.startsWith(QLatin1String("Client disconnected with reason"))) return QStringLiteral("menu");
    return {};
}

bool Discord::isAddress(const QString &host)
{
    QString h = host;
    if (h.endsWith(u'.')) h.chop(1);
    return !h.contains(u'.') || !QHostAddress(h).isNull() || h.contains(u':') || h.endsWith(QLatin1String(".local")) || h.endsWith(QLatin1String(".lan")) || h.endsWith(QLatin1String(".home.arpa"));
}
