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
    Q_PROPERTY(QString kind READ kind WRITE setKind NOTIFY placeChanged) // mod, resourcepack, shader, datapack
    Q_PROPERTY(QString world READ world WRITE setWorld NOTIFY placeChanged) // whose data packs, for the kind datapack
    Q_PROPERTY(int count READ count NOTIFY loaded)
    Q_PROPERTY(int updates READ updates NOTIFY updatesChanged) // how many have a newer version
    Q_PROPERTY(QVariantMap sorts READ sorts NOTIFY updatesChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY loaded)
    Q_PROPERTY(bool switches READ switches NOTIFY loaded) // whether things can be switched on and off here
public:
    struct Item {
        QString file; // as on disk
        bool enabled = true;
        QString name, version, modId, project, versionId, icon, sha1, channel;
        QStringList games, loaders;
        bool details = false; // the index knows games and channel
        QStringList requires_;          // projects, as Modrinth has them
        QStringList needs, gives;       // mod ids, as the file itself says
        struct Break { QString id; QStringList ranges; bool hard = true, maven = false; };
        QVector<Break> breaks;          // mods it doesn't work with
        QString own;                    // its version, as the file says
        int oldest = 0, newest = 0;     // resource packs: the pack formats it's for
        int place = -1;                 // resource packs that are on: 0 is on top
        bool locked = false, library = false;
        qint64 size = 0;
    };
    Content(QNetworkAccessManager *net, InstanceStore *store, QObject *parent = nullptr);

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_items.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(m_items.size()); }
    struct Update { QString version, number; };
    int updates() const { return int(updateList().size()); }
    // all, on, off, newer, locked, unknown (not from Modrinth), spare (a library nothing here seems to need)
    bool is(int row, const QString &what) const;
    QVariantMap sorts() const; // how many of each
    Q_INVOKABLE void setLocked(const QString &project, bool on);
    QHash<QString, Update> updateList() const ; // by project, without the locked ones
    QString fileOf(const QString &project) const;
    bool busy() const { return m_busy; }
    bool switches() const;
    QString instance() const { return m_instance; }
    void setInstance(const QString &id);
    QString kind() const { return m_kind; }
    void setKind(const QString &k);
    QString world() const { return m_world; }
    void setWorld(const QString &folder);

    Q_INVOKABLE void setEnabled(const QString &file, bool on);
    Q_INVOKABLE void move(const QString &file, bool up); // among the resource packs that are on
    Q_INVOKABLE void remove(const QString &file); // to the Trash
    Q_INVOKABLE void addFiles(const QList<QUrl> &files);
    Q_INVOKABLE void openFolder();
    void refresh();

    static QString folder(const QString &kind, const QString &world = {});
    static QString indexFile(const QString &instance);
    static QJsonObject readIndex(const QString &instance);
    static QJsonObject indexEntry(const QJsonObject &version, const QJsonObject &project, const QString &sha1);
    static bool addToIndex(const QString &instance, const QJsonObject &entries);
    static QSet<QString> installedProjects(const QString &instance, const QString &world = {}); // world: only its data packs
    static Item read(const QString &path, const QString &kind); // what the file says about itself
    static Item known(const QString &path, const QString &kind); // the same, remembered until the file changes
    QStringList modIds(const QString &instance) const { return instance == m_instance ? m_modIds : QStringList(); }

signals:
    void placeChanged();
    void loaded();
    void updatesChanged();
    void message(const QString &text, bool error);

private:
    void scan();
    void identify();
    void checkUpdates();
    void findSpare();
    void findClashes();
    void learnLibraries();
    void post(const QString &path, const QJsonObject &body, const std::function<void(const QJsonObject &)> &then);
    QString dir() const;
    QString place() const { return folder(m_kind, m_world); }
    QNetworkAccessManager *m_net;
    InstanceStore *m_store;
    QString m_instance, m_kind = QStringLiteral("mod"), m_world;
    QVector<Item> m_items;
    QStringList m_modIds;
    QHash<QString, Update> m_updates;
    QString m_checked; // what the last look for updates was about
    QSet<QString> m_spare; // files
    QHash<QString, QStringList> m_clash; // files, and the names of the mods they don't go with
    QSet<QString> m_learned; // instances
    QSet<QString> m_asked; // files Modrinth was already asked about
    QFileSystemWatcher m_watch;
    QTimer m_debounce;
    bool m_busy = false;
    int m_gen = 0;
};
