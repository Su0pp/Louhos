#pragma once
#include <QAbstractListModel>
#include <QPointer>
#include <QTcpSocket>
#include <QTimer>
#include <qqmlregistration.h>

class InstanceStore;

// Asks one server how it's doing, the way Minecraft's own list does. Deletes itself after done().
class ServerPing : public QObject
{
    Q_OBJECT
public:
    struct Answer {
        bool on = false;
        QString motd, version, problem; // motd: with colours, for a styled Text
        int online = -1, max = -1;      // -1: it doesn't say
        QStringList names;              // some of who's there
        QByteArray icon;                // PNG
        int ms = -1;
    };
    ServerPing(const QString &address, QObject *parent);
    static bool split(const QString &address, QString &host, int &port); // port 0: not given
    static Answer read(const QByteArray &json);
    static Answer readOld(const QByteArray &kick); // before Minecraft 1.7
    static QString styled(const QJsonValue &text);
    static QByteArray number(quint32 n); // VarInt
signals:
    void done(const ServerPing::Answer &answer);
private:
    void open(const QString &host, int port, bool old);
    void incoming();
    void finish(const Answer &a);
    QString m_asked, m_host;
    int m_port = 25565;
    bool m_old = false, m_ended = false;
    QTcpSocket *m_socket = nullptr;
    QByteArray m_in;
    qint64 m_sent = 0;
    Answer m_answer;
};

// The servers in an instance's multiplayer list. That list is Minecraft's own servers.dat.
class Servers : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.servers")
    Q_PROPERTY(QString instance READ instance WRITE setInstance NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(bool damaged READ damaged NOTIFY changed) // the file can't be read, so it's left alone
public:
    struct Tag { int type = 0; QByteArray name, value; }; // value: as it is in the file
    struct Entry { QList<Tag> tags; ServerPing::Answer answer; bool asking = false; };
    explicit Servers(InstanceStore *store, QObject *parent = nullptr) : QAbstractListModel(parent), m_store(store) {}

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_shown.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(m_shown.size()); }
    bool damaged() const { return m_damaged; }
    QString instance() const { return m_instance; }
    void setInstance(const QString &id);

    Q_INVOKABLE void look(); // reads the file again and asks every server
    Q_INVOKABLE void save(int row, const QString &name, const QString &address); // row -1: a new one
    Q_INVOKABLE void remove(int row);
    Q_INVOKABLE bool usable(const QString &address) const { QString h; int p; return ServerPing::split(address, h, p); }

    // The file as pieces, so whatever Louhos doesn't know stays as it was.
    static bool parse(const QByteArray &file, QList<Tag> &root, QList<QList<Tag>> &servers);
    static QByteArray write(const QList<Tag> &root, const QList<QList<Tag>> &servers);
    static QString text(const QList<Tag> &tags, const char *name);

signals:
    void changed();
    void message(const QString &text, bool error);

private:
    QString file() const;
    bool put(const QList<QList<Tag>> &servers);
    void ask(int entry);
    InstanceStore *m_store;
    QString m_instance;
    QList<Tag> m_root;
    QList<Entry> m_list;
    QList<int> m_shown; // rows -> m_list; Minecraft keeps hidden ones too
    bool m_damaged = false;
    int m_gen = 0;
};
