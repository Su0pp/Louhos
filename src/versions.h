#pragma once
#include <QAbstractListModel>
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QUrl>
#include <QVector>
#include <qqmlregistration.h>

// Mojang's list of Minecraft versions, filtered for the picker. Kept on disk for offline starts.
class VersionList : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.versions")
    Q_PROPERTY(QString search MEMBER m_search WRITE setSearch NOTIFY filterChanged)
    Q_PROPERTY(QString kind MEMBER m_kind WRITE setKind NOTIFY filterChanged) // release, snapshot, old
    Q_PROPERTY(QString latestRelease MEMBER m_latest NOTIFY loaded)
    Q_PROPERTY(QString error MEMBER m_error NOTIFY loaded)
    Q_PROPERTY(bool busy MEMBER m_busy NOTIFY loaded)
    Q_PROPERTY(int count READ count NOTIFY filterChanged)
public:
    struct Entry { QString id, type, sha1; QUrl url; QDateTime released; };
    explicit VersionList(QNetworkAccessManager *net, QObject *parent = nullptr);

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(m_rows.size()); }

    bool busy() const { return m_busy; }
    QString latest(bool snapshot) const;
    Entry find(const QString &id) const;
    void setSearch(const QString &s);
    void setKind(const QString &k);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QStringList releases() const; // the newest first

signals:
    void filterChanged();
    void loaded();

private:
    bool parse(const QByteArray &json);
    void filter();
    QNetworkAccessManager *m_net;
    QVector<Entry> m_all;
    QVector<int> m_rows;
    QString m_search, m_kind = QStringLiteral("release"), m_latest, m_error;
    bool m_busy = false;
};
