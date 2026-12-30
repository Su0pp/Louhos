#pragma once
#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QVector>
#include <functional>
#include <qqmlregistration.h>

class InstanceStore;

// The mods, resource packs and shaders of the instance being looked at. The files in its folders are the
// truth; content.json next to instance.json remembers which Modrinth project each one came from.
class Content : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.content")
    Q_PROPERTY(QString instance READ instance WRITE setInstance NOTIFY placeChanged)
    Q_PROPERTY(QString kind READ kind WRITE setKind NOTIFY placeChanged) // mod, resourcepack, shader
    Q_PROPERTY(int count READ count NOTIFY loaded)
    Q_PROPERTY(bool busy READ busy NOTIFY loaded)
public:
    struct Item {
        QString file; // as on disk
        bool enabled = true;
        QString name, version, modId, project, icon, sha1;
        QStringList requires_;
        qint64 size = 0;
    };
    Content(QNetworkAccessManager *net, InstanceStore *store, QObject *parent = nullptr);

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_items.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(m_items.size()); }
    bool busy() const { return m_busy; }
    QString instance() const { return m_instance; }
    void setInstance(const QString &id);
    QString kind() const { return m_kind; }
    void setKind(const QString &k);

    Q_INVOKABLE void setEnabled(const QString &file, bool on);
    Q_INVOKABLE void remove(const QString &file); // to the Trash
    Q_INVOKABLE void addFiles(const QList<QUrl> &files);
    Q_INVOKABLE void openFolder();
    void refresh();

    static QString folder(const QString &kind);
    static QString indexFile(const QString &instance);
    static QJsonObject readIndex(const QString &instance);
    static bool addToIndex(const QString &instance, const QJsonObject &entries);
    static QSet<QString> installedProjects(const QString &instance);
    static Item read(const QString &path, const QString &kind); // what the file says about itself
    QStringList modIds(const QString &instance) const { return instance == m_instance ? m_modIds : QStringList(); }

signals:
    void placeChanged();
    void loaded();
    void message(const QString &text, bool error);

private:
    void scan();
    void identify();
    QString dir(const QString &kind) const;
    QNetworkAccessManager *m_net;
    InstanceStore *m_store;
    QString m_instance, m_kind = QStringLiteral("mod");
    QVector<Item> m_items;
    QStringList m_modIds;
    QSet<QString> m_asked; // files Modrinth was already asked about
    QFileSystemWatcher m_watch;
    QTimer m_debounce;
    bool m_busy = false;
    int m_gen = 0;
};
