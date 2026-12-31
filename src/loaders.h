#pragma once
#include <QAbstractListModel>
#include <QHash>
#include <QNetworkAccessManager>
#include <QUrl>
#include <functional>
#include <QVector>
#include <qqmlregistration.h>

// Which versions of a mod loader exist for a Minecraft version. Kinds: fabric, neoforge, forge, quilt.
class LoaderList : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.loaders")
    Q_PROPERTY(QString kind READ kind NOTIFY changed)
    Q_PROPERTY(QString best READ best NOTIFY changed) // newest stable one, else the newest
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
public:
    struct Entry { QString version; bool stable = false; };
    explicit LoaderList(QNetworkAccessManager *net, QObject *parent = nullptr) : QAbstractListModel(parent), m_net(net) {}

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return { { Qt::UserRole, "version" }, { Qt::UserRole + 1, "stable" } }; }
    int count() const { return int(m_rows.size()); }
    QString kind() const { return m_kind; }
    QString best() const;
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }

    Q_INVOKABLE void look(const QString &kind, const QString &game);
    Q_INVOKABLE static QString title(const QString &kind);

    // Is there something newer than have? Asks once per start and Minecraft version; newestChanged says when it's known.
    Q_INVOKABLE QString newer(const QString &kind, const QString &game, const QString &have);

    // Other launchers leave out the last part of some old Forge versions. Finds the full one.
    void resolve(const QString &kind, const QString &game, const QString &version, QObject *context, const std::function<void(const QString &)> &then);

    static QString neoForgeGame(const QString &version); // 21.1.5 -> 1.21.1, 26.3.0.101 -> 26.3
    static QVector<Entry> parse(const QString &kind, const QString &game, const QByteArray &list, const QByteArray &promotions = {});
    static QUrl profileUrl(const QString &kind, const QString &game, const QString &version);   // fabric, quilt
    static QUrl installerUrl(const QString &kind, const QString &game, const QString &version); // forge, neoforge

signals:
    void changed();
    void newestChanged();

private:
    void get(const QUrl &url, const std::function<void(int status, const QByteArray &, const QString &error)> &then);
    using Loaded = std::function<void(int status, const QByteArray &, const QString &error, const QByteArray &promotions)>;
    void fetch(const QString &kind, const QString &game, const Loaded &then);
    static QString bestOf(const QVector<Entry> &rows);
    QHash<QString, QString> m_newest; // by kind and Minecraft version; empty while it's being asked
    void show(const QVector<Entry> &rows, const QString &error = {});
    QNetworkAccessManager *m_net;
    QVector<Entry> m_rows;
    QHash<QUrl, QByteArray> m_cache;
    QString m_kind, m_game, m_error;
    bool m_busy = false;
    int m_gen = 0;
};
