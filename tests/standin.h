#pragma once
#include <QCryptographicHash>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <functional>

// Plays Mojang, Microsoft and Xbox Live on this computer. Paths are /host/path.
class StandIn : public QTcpServer
{
public:
    struct Answer { int status = 200; QByteArray body; };
    QHash<QString, QByteArray> files;
    QHash<QString, std::function<Answer(const QByteArray &request, const QByteArray &body)>> handlers;
    QHash<QString, int> damaged; // answer this many requests with the wrong bytes first
    QHash<QString, int> hits;

    StandIn()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = nextPendingConnection()) {
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
                connect(s, &QTcpSocket::readyRead, this, [this, s] { read(s); });
            }
        });
    }
    QString url() const { return QStringLiteral("http://127.0.0.1:%1").arg(serverPort()); }
    static QString sha1(const QByteArray &d) { return QString::fromLatin1(QCryptographicHash::hash(d, QCryptographicHash::Sha1).toHex()); }
    static QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

    // Serves data at https://<hostPath> and describes it the way version files do.
    QJsonObject add(const QString &hostPath, const QByteArray &data)
    {
        files.insert(QLatin1Char('/') + hostPath, data);
        return { { "url", QStringLiteral("https://") + hostPath }, { "sha1", sha1(data) }, { "size", data.size() } };
    }

private:
    void read(QTcpSocket *s)
    {
        QByteArray buf = s->property("buf").toByteArray() + s->readAll();
        for (;;) {
            const qsizetype end = buf.indexOf("\r\n\r\n");
            if (end < 0) break;
            const QByteArray head = buf.left(end);
            qsizetype len = 0;
            for (const QByteArray &l : head.split('\n'))
                if (l.toLower().startsWith("content-length:")) len = l.mid(15).trimmed().toInt();
            if (buf.size() < end + 4 + len) break;
            const QByteArray body = buf.mid(end + 4, len);
            buf.remove(0, end + 4 + len);
            const QString path = QString::fromUtf8(head.split(' ').value(1)).section(u'?', 0, 0);
            ++hits[path];
            Answer a;
            if (handlers.contains(path)) a = handlers.value(path)(head, body);
            else if (files.contains(path)) {
                a.body = files.value(path);
                if (damaged.value(path) > 0) { --damaged[path]; a.body[0] = char(a.body.at(0) ^ 1); }
            } else a.status = 404;
            s->write("HTTP/1.1 " + QByteArray::number(a.status) + " X\r\nContent-Length: " + QByteArray::number(a.body.size()) + "\r\n\r\n" + a.body);
        }
        s->setProperty("buf", buf);
    }
};
