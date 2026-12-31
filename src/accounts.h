#pragma once
#include <QAbstractListModel>
#include <QDateTime>
#include <QImage>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QTcpServer>
#include <QUrl>
#include <QVector>
#include <functional>
#include <memory>
#include <qqmlregistration.h>

// Minecraft accounts. Signing in goes through the browser: Microsoft, then Xbox Live, then Minecraft.
// Only the Microsoft refresh token and the Minecraft token are kept, both in the keyring.
class Accounts : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.accounts")
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(QString current READ current WRITE setCurrent NOTIFY changed)
    Q_PROPERTY(QString currentName READ currentName NOTIFY changed)
    Q_PROPERTY(QString currentHead READ currentHead NOTIFY changed)
    Q_PROPERTY(bool signingIn READ signingIn NOTIFY signInChanged)
    Q_PROPERTY(QString step READ step NOTIFY signInChanged)
    Q_PROPERTY(QString signInUrl READ signInUrl NOTIFY signInChanged)
    Q_PROPERTY(QString error READ error NOTIFY signInChanged)
public:
    struct Session { QString name, uuid, token, xuid, clientId; bool offline = false; };
    Accounts(QNetworkAccessManager *net, const QString &clientId, QObject *parent = nullptr);

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_list.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(m_list.size()); }
    QString current() const { return m_current; }
    void setCurrent(const QString &uuid);
    QString currentName() const;
    QString currentHead() const { return headOf(m_current); }
    bool signingIn() const { return m_signingIn; }
    QString step() const { return m_step; }
    QString signInUrl() const { return m_url; }
    QString error() const { return m_error; }

    Q_INVOKABLE void signIn(bool openBrowser = true);
    Q_INVOKABLE void cancelSignIn();
    Q_INVOKABLE void signOut(const QString &uuid);

    // A fresh token for the current account. An empty session name and error: nobody is signed in.
    using Ready = std::function<void(const Session &, const QString &error)>;
    void session(QObject *context, const Ready &then);

    void fetchHeads(); // the player's face, from their skin
    static QImage face(const QImage &skin);
    void setFace(const QString &uuid, const QImage &skin); // known already, no need to ask

signals:
    void changed();
    void signInChanged();
    void signedIn(const QString &name);

private:
    struct Account { QString uuid, name, xuid; };
    struct Tokens { QString refresh, minecraft, xuid; QDateTime expires; };
    struct Failure { QString message; bool network = false; };
    using Reply = std::function<void(int status, const QJsonObject &, const Failure &)>;
    using Done = std::function<void(const Tokens &, const Account &, const Failure &)>;

    void send(const QUrl &url, const QByteArray &type, const QByteArray &body, const QString &bearer, const Reply &then);
    void microsoft(const QByteArray &form, const std::shared_ptr<bool> &alive, const Done &done);
    void xbox(const QString &msToken, Tokens t, const std::shared_ptr<bool> &alive, const Done &done);
    void incoming();
    void setStep(const QString &s);
    void endSignIn(const QString &error);
    void store(const Account &a, const Tokens &t);
    void saveList();
    static QString headOf(const QString &uuid);
    void fetchHead(const QString &uuid);

    QNetworkAccessManager *m_net;
    QString m_clientId;
    QVector<Account> m_list;
    QString m_current;
    QTcpServer m_server, m_server6;
    QString m_state, m_verifier, m_redirect;
    std::shared_ptr<bool> m_alive;
    bool m_signingIn = false;
    QString m_step, m_url, m_error;
};
