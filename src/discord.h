#pragma once
#include <QDateTime>
#include <QHash>
#include <QLocalSocket>
#include <QObject>
#include <QString>
#include <QTimer>

// Shows on Discord what's being played, through the socket its programs listen on. Every one that's open gets
// it: Discord itself, Vesktop, from a package or Flathub.
class Discord : public QObject
{
    Q_OBJECT
public:
    struct Activity {
        QString details, state, image, imageText; // image: a name uploaded with the app, or an address
        QDateTime since;
        qint64 pid = 0;
        bool operator==(const Activity &) const = default;
    };
    explicit Discord(QObject *parent = nullptr);
    ~Discord() override;
    void show(const Activity &a);
    void clear();

    // Where the player is, from a line of the game's log: "menu", "single", "multi:<host>", or nothing new.
    static QString place(const QString &line);
    static bool isAddress(const QString &host); // numbers or this network: not for others' eyes
    static QStringList sockets();
    static QByteArray frame(quint32 op, const QJsonObject &o);

private:
    struct Client { QByteArray rest; bool ready = false; };
    void look();
    void read(QLocalSocket *s);
    void send(QLocalSocket *s);
    Activity m_activity;
    bool m_on = false;
    QHash<QLocalSocket *, Client> m_clients;
    QTimer m_timer;
    int m_nonce = 0;
};
