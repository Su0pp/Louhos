#include "accounts.h"
#include "keyring.h"
#include "util.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QPointer>
#include <QRandomGenerator>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>

static const char Tenant[] = "https://login.microsoftonline.com/consumers/oauth2/v2.0/"; // XboxLive.signin only works here
static const char Scope[] = "XboxLive.signin offline_access";
static QString listFile() { return Util::path(QStringLiteral("accounts/accounts.json")); }

static QString random(int bytes)
{
    QByteArray b(bytes, 0);
    for (char &c : b) c = char(QRandomGenerator::system()->bounded(256));
    return QString::fromLatin1(b.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}
static QByteArray form(const QList<QPair<QString, QString>> &items)
{
    QByteArray out;
    for (const auto &i : items)
        out += (out.isEmpty() ? "" : "&") + QUrl::toPercentEncoding(i.first) + '=' + QUrl::toPercentEncoding(i.second);
    return out;
}

Accounts::Accounts(QNetworkAccessManager *net, const QString &clientId, QObject *parent)
    : QAbstractListModel(parent), m_net(net), m_clientId(clientId)
{
    const QJsonObject o = Util::readJson(listFile());
    for (const QJsonValue &v : o.value(QLatin1String("accounts")).toArray()) {
        const QJsonObject a = v.toObject();
        m_list << Account{ a.value(QLatin1String("uuid")).toString(), a.value(QLatin1String("name")).toString(),
                           a.value(QLatin1String("xuid")).toString() };
    }
    m_current = o.value(QLatin1String("current")).toString();
    if (currentName().isEmpty() && !m_list.isEmpty()) m_current = m_list.first().uuid;
    connect(&m_server, &QTcpServer::newConnection, this, &Accounts::incoming);
    connect(&m_server6, &QTcpServer::newConnection, this, &Accounts::incoming);
}

QHash<int, QByteArray> Accounts::roleNames() const { return { { Qt::UserRole, "uuid" }, { Qt::UserRole + 1, "name" }, { Qt::UserRole + 2, "head" } }; }

QVariant Accounts::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= m_list.size()) return {};
    return role == Qt::UserRole ? m_list.at(i.row()).uuid : role == Qt::UserRole + 1 ? m_list.at(i.row()).name : role == Qt::UserRole + 2 ? headOf(m_list.at(i.row()).uuid) : QVariant();
}

QString Accounts::currentName() const
{
    for (const Account &a : m_list)
        if (a.uuid == m_current) return a.name;
    return {};
}

void Accounts::setCurrent(const QString &uuid)
{
    if (uuid == m_current) return;
    m_current = uuid;
    saveList();
    emit changed();
}

void Accounts::saveList()
{
    QJsonArray a;
    for (const Account &x : std::as_const(m_list))
        a << QJsonObject{ { "uuid", x.uuid }, { "name", x.name }, { "xuid", x.xuid } };
    Util::writeJson(listFile(), { { "accounts", a }, { "current", m_current } });
}

void Accounts::signOut(const QString &uuid)
{
    for (int i = 0; i < m_list.size(); ++i) {
        if (m_list.at(i).uuid != uuid) continue;
        beginRemoveRows({}, i, i);
        m_list.removeAt(i);
        endRemoveRows();
        break;
    }
    Keyring::remove(uuid);
    if (const QString h = headOf(uuid); !h.isEmpty()) QFile::remove(h);
    if (m_current == uuid) m_current = m_list.isEmpty() ? QString() : m_list.first().uuid;
    saveList();
    emit changed();
}

void Accounts::store(const Account &a, const Tokens &t)
{
    Keyring::save(a.uuid, QString::fromUtf8(QJsonDocument(QJsonObject{ { "refresh", t.refresh }, { "minecraft", t.minecraft },
                                              { "expires", t.expires.toString(Qt::ISODate) } }).toJson(QJsonDocument::Compact)));
    beginResetModel();
    bool have = false;
    for (Account &x : m_list)
        if (x.uuid == a.uuid) { x = a; have = true; }
    if (!have) m_list << a;
    endResetModel();
    saveList();
    emit changed();
    fetchHead(a.uuid);
}

// ---- Faces. Skins are public, so this needs no sign-in.

QString Accounts::headOf(const QString &uuid)
{
    if (uuid.isEmpty()) return {};
    // Named by time as well, so a new one isn't mistaken for a remembered old one.
    const QFileInfoList all = QDir(Util::path(QStringLiteral("accounts"))).entryInfoList({ uuid + QStringLiteral("-*.png") }, QDir::Files, QDir::Time);
    return all.isEmpty() ? QString() : all.first().absoluteFilePath();
}

QImage Accounts::face(const QImage &skin)
{
    if (skin.width() < 64 || skin.height() < 32 || skin.width() % 64) return {};
    const int u = skin.width() / 64; // some mods allow bigger ones
    QImage out = skin.copy(8 * u, 8 * u, 8 * u, 8 * u).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPainter p(&out);
    p.drawImage(0, 0, skin.copy(40 * u, 8 * u, 8 * u, 8 * u)); // hat or hair, over it
    p.end();
    return out.scaled(128, 128, Qt::IgnoreAspectRatio, Qt::FastTransformation);
}

void Accounts::fetchHeads()
{
    for (const Account &a : std::as_const(m_list)) {
        const QString have = headOf(a.uuid);
        if (have.isEmpty() || QFileInfo(have).lastModified().daysTo(QDateTime::currentDateTime()) >= 1) fetchHead(a.uuid);
    }
}

void Accounts::setFace(const QString &uuid, const QImage &skin)
{
    const QImage f = face(skin);
    const bool still = std::any_of(m_list.cbegin(), m_list.cend(), [&](const Account &a) { return a.uuid == uuid; });
    if (f.isNull() || !still) return;
    const QString old = headOf(uuid), to = Util::path(QStringLiteral("accounts/%1-%2.png").arg(uuid, QString::number(QDateTime::currentMSecsSinceEpoch(), 36)));
    if (!f.save(to, "PNG")) return;
    if (!old.isEmpty() && old != to) QFile::remove(old);
    for (int i = 0; i < m_list.size(); ++i)
        if (m_list.at(i).uuid == uuid) emit dataChanged(index(i), index(i));
    emit changed();
}

void Accounts::fetchHead(const QString &uuid)
{
    QNetworkReply *r = m_net->get(Util::request(QUrl(QStringLiteral("https://sessionserver.mojang.com/session/minecraft/profile/") + uuid)));
    connect(r, &QNetworkReply::finished, this, [this, r, uuid] {
        r->deleteLater();
        QUrl url;
        for (const QJsonValue &v : QJsonDocument::fromJson(r->readAll()).object().value(QLatin1String("properties")).toArray()) {
            if (v.toObject().value(QLatin1String("name")).toString() != QLatin1String("textures")) continue;
            const QByteArray t = QByteArray::fromBase64(v.toObject().value(QLatin1String("value")).toString().toLatin1());
            url = QUrl(QJsonDocument::fromJson(t).object().value(QLatin1String("textures")).toObject().value(QLatin1String("SKIN")).toObject().value(QLatin1String("url")).toString());
        }
        if (url.host() != QLatin1String("textures.minecraft.net")) return; // none of their own
        url.setScheme(QStringLiteral("https"));
        QNetworkReply *p = m_net->get(Util::request(url));
        connect(p, &QNetworkReply::finished, this, [this, p, uuid] {
            p->deleteLater();
            setFace(uuid, QImage::fromData(p->readAll()));
        });
    });
}

// ---- Signing in

void Accounts::setStep(const QString &s) { m_step = s; emit signInChanged(); }

void Accounts::signIn(bool openBrowser)
{
    cancelSignIn();
    m_error.clear();
    if (!m_server.listen(QHostAddress::LocalHost, 0)) { endSignIn(tr("Couldn't wait for the browser: %1").arg(m_server.errorString())); return; }
    m_server6.listen(QHostAddress::LocalHostIPv6, m_server.serverPort()); // where some systems send "localhost"
    m_signingIn = true;
    m_alive = std::make_shared<bool>(true);
    m_state = random(24);
    m_verifier = random(48);
    m_redirect = QStringLiteral("http://localhost:%1").arg(m_server.serverPort());
    const QByteArray challenge = QCryptographicHash::hash(m_verifier.toLatin1(), QCryptographicHash::Sha256)
                                     .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    m_url = QLatin1String(Tenant) + QStringLiteral("authorize?")
        + QString::fromLatin1(form({ { "client_id", m_clientId }, { "response_type", "code" }, { "redirect_uri", m_redirect },
                                     { "scope", QLatin1String(Scope) }, { "state", m_state }, { "prompt", "select_account" },
                                     { "code_challenge", QString::fromLatin1(challenge) }, { "code_challenge_method", "S256" } }));
    setStep(tr("Waiting for you to sign in, in your browser"));
    if (openBrowser) QDesktopServices::openUrl(QUrl(m_url));
}

void Accounts::cancelSignIn()
{
    if (m_alive) *m_alive = false;
    m_server.close();
    m_server6.close();
    m_signingIn = false;
    m_url.clear();
    setStep({});
}

void Accounts::endSignIn(const QString &error) { m_error = error; cancelSignIn(); }

void Accounts::incoming()
{
    auto *server = static_cast<QTcpServer *>(sender());
    while (QTcpSocket *s = server->nextPendingConnection()) {
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        QTimer::singleShot(10000, s, [s] { s->abort(); });
        connect(s, &QTcpSocket::readyRead, this, [this, s] {
            if (!s->canReadLine()) { if (s->bytesAvailable() > 16384) s->abort(); return; }
            const QList<QByteArray> line = s->readLine().split(' ');
            s->disconnect(this);
            const QUrlQuery q(QUrl(QString::fromLatin1(line.value(1))));
            const bool ours = m_signingIn && line.value(0) == "GET" && q.queryItemValue(QStringLiteral("state")) == m_state;
            const QString code = q.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);
            const QString problem = q.queryItemValue(QStringLiteral("error"));
            const QByteArray text = !ours ? "Nothing to see here." : code.isEmpty() ? "Sign-in was cancelled. You can close this tab."
                                                                                    : "Signed in. You can close this tab and go back to Louhos.";
            const QByteArray page = "<!doctype html><meta charset=utf-8><title>Louhos</title><body style=\"background:#1a1b26;color:#c0caf5;"
                                    "font:20px sans-serif;display:grid;place-items:center;height:90vh\"><p>" + text + "</p>";
            s->write("HTTP/1.1 " + QByteArray(ours ? "200 OK" : "404 Not Found") + "\r\nContent-Type: text/html\r\nConnection: close\r\nContent-Length: "
                     + QByteArray::number(page.size()) + "\r\n\r\n" + page);
            s->disconnectFromHost();
            if (!ours) return;
            if (code.isEmpty()) {
                endSignIn(problem == QLatin1String("access_denied") ? tr("Sign-in was cancelled.") : tr("Microsoft reported a problem: %1").arg(problem));
                return;
            }
            m_server.close();
            m_server6.close();
            m_state.clear();
            setStep(tr("Signing in to Minecraft"));
            microsoft(form({ { "client_id", m_clientId }, { "grant_type", "authorization_code" }, { "code", code },
                             { "redirect_uri", m_redirect }, { "code_verifier", m_verifier }, { "scope", QLatin1String(Scope) } }),
                      m_alive, [this](const Tokens &t, const Account &a, const Failure &f) {
                if (!f.message.isEmpty()) { endSignIn(f.message); return; }
                m_current = a.uuid;
                store(a, t);
                endSignIn({});
                emit signedIn(a.name);
            });
        });
    }
}

void Accounts::send(const QUrl &url, const QByteArray &type, const QByteArray &body, const QString &bearer, const Reply &then)
{
    QNetworkRequest q = Util::request(url);
    q.setRawHeader("Accept", "application/json");
    if (!bearer.isEmpty()) q.setRawHeader("Authorization", "Bearer " + bearer.toLatin1());
    if (!type.isEmpty()) q.setHeader(QNetworkRequest::ContentTypeHeader, type);
    QNetworkReply *r = type.isEmpty() ? m_net->get(q) : m_net->post(q, body);
    connect(r, &QNetworkReply::finished, this, [r, then] {
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        Failure f;
        if (status == 0) f = { tr("Couldn't reach %1: %2").arg(r->url().host(), r->errorString()), true };
        else if (status >= 500 || status == 429) f = { tr("%1 is having trouble right now (%2). Try again in a while.").arg(r->url().host()).arg(status), true };
        then(status, QJsonDocument::fromJson(r->readAll()).object(), f);
    });
}

void Accounts::microsoft(const QByteArray &body, const std::shared_ptr<bool> &alive, const Done &done)
{
    send(QUrl(QLatin1String(Tenant) + QStringLiteral("token")), "application/x-www-form-urlencoded", body, {},
         [this, alive, done](int status, const QJsonObject &o, const Failure &f) {
        if (!*alive) return;
        if (!f.message.isEmpty()) { done({}, {}, f); return; }
        const QString token = o.value(QLatin1String("access_token")).toString();
        if (status != 200 || token.isEmpty()) {
            const QString e = o.value(QLatin1String("error")).toString();
            done({}, {}, { e == QLatin1String("invalid_grant") ? tr("Your sign-in has expired. Sign in again.")
                                                              : tr("Microsoft turned the sign-in down: %1").arg(
                                                                    o.value(QLatin1String("error_description")).toString(e).section(QLatin1Char('\n'), 0, 0)) });
            return;
        }
        Tokens t;
        t.refresh = o.value(QLatin1String("refresh_token")).toString();
        xbox(token, t, alive, done);
    });
}

static QString xboxProblem(qint64 code)
{
    switch (code) {
    case 2148916227: return Accounts::tr("This account is banned from Xbox Live.");
    case 2148916233: return Accounts::tr("This account has no Xbox profile yet. Sign in once at xbox.com to make one, then try again.");
    case 2148916235: return Accounts::tr("Xbox Live isn't available in this account's country.");
    case 2148916236:
    case 2148916237: return Accounts::tr("This account needs to confirm its age at xbox.com first.");
    case 2148916238: return Accounts::tr("This is a child account. An adult has to add it to a Microsoft family first.");
    }
    return Accounts::tr("Xbox Live turned the sign-in down (%1).").arg(code);
}

void Accounts::xbox(const QString &msToken, Tokens t, const std::shared_ptr<bool> &alive, const Done &done)
{
    auto json = [](const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); };
    send(QUrl(QStringLiteral("https://user.auth.xboxlive.com/user/authenticate")), "application/json",
         json({ { "Properties", QJsonObject{ { "AuthMethod", "RPS" }, { "SiteName", "user.auth.xboxlive.com" },
                                             { "RpsTicket", QStringLiteral("d=") + msToken } } },
                { "RelyingParty", "http://auth.xboxlive.com" }, { "TokenType", "JWT" } }), {},
         [=, this](int status, const QJsonObject &o, const Failure &f) {
        if (!*alive) return;
        const QString xbl = o.value(QLatin1String("Token")).toString();
        if (!f.message.isEmpty()) { done({}, {}, f); return; }
        if (xbl.isEmpty()) { done({}, {}, { tr("Xbox Live turned the sign-in down (%1).").arg(status) }); return; }
        send(QUrl(QStringLiteral("https://xsts.auth.xboxlive.com/xsts/authorize")), "application/json",
             json({ { "Properties", QJsonObject{ { "SandboxId", "RETAIL" }, { "UserTokens", QJsonArray{ xbl } } } },
                    { "RelyingParty", "rp://api.minecraftservices.com/" }, { "TokenType", "JWT" } }), {},
             [=, this](int status, const QJsonObject &o, const Failure &f) {
            if (!*alive) return;
            if (!f.message.isEmpty()) { done({}, {}, f); return; }
            const QString xsts = o.value(QLatin1String("Token")).toString();
            if (xsts.isEmpty()) { done({}, {}, { xboxProblem(o.value(QLatin1String("XErr")).toInteger(status)) }); return; }
            const QString uhs = o.value(QLatin1String("DisplayClaims")).toObject().value(QLatin1String("xui")).toArray()
                                    .first().toObject().value(QLatin1String("uhs")).toString();
            send(QUrl(QStringLiteral("https://api.minecraftservices.com/authentication/login_with_xbox")), "application/json",
                 json({ { "identityToken", QStringLiteral("XBL3.0 x=%1;%2").arg(uhs, xsts) } }), {},
                 [=, this](int status, const QJsonObject &o, const Failure &f) {
                if (!*alive) return;
                if (!f.message.isEmpty()) { done({}, {}, f); return; }
                Tokens full = t;
                full.minecraft = o.value(QLatin1String("access_token")).toString();
                full.expires = QDateTime::currentDateTimeUtc().addSecs(o.value(QLatin1String("expires_in")).toInteger(86400));
                if (full.minecraft.isEmpty()) {
                    // Its own words tell an app it doesn't know from any other reason.
                    const QString said = o.value(QLatin1String("errorMessage")).toString(o.value(QLatin1String("error")).toString()).simplified().left(300);
                    done({}, {}, { said.contains(QLatin1String("app registration"), Qt::CaseInsensitive)
                                       ? tr("Microsoft's part worked, but Minecraft's servers don't accept Louhos' app yet. After an approval that can take some hours. "
                                            "The app's ID is %1. Minecraft said: %2").arg(m_clientId, said)
                                   : said.isEmpty() ? tr("Minecraft turned the sign-in down (%1).").arg(status) : tr("Minecraft turned the sign-in down (%1): %2").arg(status).arg(said) });
                    return;
                }
                send(QUrl(QStringLiteral("https://api.minecraftservices.com/minecraft/profile")), {}, {}, full.minecraft,
                     [=](int status, const QJsonObject &o, const Failure &f) {
                    if (!*alive) return;
                    if (!f.message.isEmpty()) { done({}, {}, f); return; }
                    const Account a{ o.value(QLatin1String("id")).toString(), o.value(QLatin1String("name")).toString(), {} };
                    if (!a.uuid.isEmpty() && !a.name.isEmpty()) { done(full, a, {}); return; }
                    done({}, {}, { status == 404 ? tr("This account doesn't have Minecraft: Java Edition. With Game Pass, open the official launcher once first.")
                                                 : tr("Your Minecraft profile couldn't be loaded (%1).").arg(status) });
                });
            });
        });
    });
}

void Accounts::session(QObject *context, const Ready &then)
{
    Account a;
    for (const Account &x : std::as_const(m_list))
        if (x.uuid == m_current) a = x;
    if (a.uuid.isEmpty()) { then({}, {}); return; }
    QPointer<QObject> ctx(context);
    Keyring::load(a.uuid, this, [this, a, ctx, then](const QString &secret) {
        if (!ctx) return;
        const QJsonObject o = QJsonDocument::fromJson(secret.toUtf8()).object();
        const QString refresh = o.value(QLatin1String("refresh")).toString(), mc = o.value(QLatin1String("minecraft")).toString();
        const QDateTime expires = QDateTime::fromString(o.value(QLatin1String("expires")).toString(), Qt::ISODate);
        if (!mc.isEmpty() && QDateTime::currentDateTimeUtc().addSecs(3600) < expires) {
            then({ a.name, a.uuid, mc, a.xuid, m_clientId }, {});
            return;
        }
        if (refresh.isEmpty()) { then({}, tr("The sign-in for %1 isn't in your keyring any more. Sign in again.").arg(a.name)); return; }
        microsoft(form({ { "client_id", m_clientId }, { "grant_type", "refresh_token" }, { "refresh_token", refresh },
                         { "scope", QLatin1String(Scope) } }), std::make_shared<bool>(true),
                  [this, a, ctx, then, refresh](Tokens t, const Account &fresh, const Failure &f) {
            if (f.message.isEmpty()) {
                if (t.refresh.isEmpty()) t.refresh = refresh;
                store(fresh, t);
                if (ctx) then({ fresh.name, fresh.uuid, t.minecraft, fresh.xuid, m_clientId }, {});
            } else if (ctx) {
                // No network: the game itself still runs, single player only.
                if (f.network) then({ a.name, a.uuid, QStringLiteral("0"), a.xuid, m_clientId, true }, {});
                else then({}, f.message);
            }
        });
    });
}
