#pragma once
#include <QAbstractListModel>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QHash>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVector>
#include <atomic>
#include <functional>
#include <memory>
#include <qqmlregistration.h>

class InstanceStore;

// The worlds of the instance being looked at, and their backups: ordinary zip files in
// instances/<id>/backups/<world>/.
class Worlds : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.worlds")
    Q_PROPERTY(QString instance READ instance WRITE setInstance NOTIFY placeChanged)
    Q_PROPERTY(int count READ count NOTIFY loaded)
    Q_PROPERTY(bool busy READ busy NOTIFY loaded)
    Q_PROPERTY(bool sizes MEMBER m_sizes WRITE setSizes NOTIFY loaded) // whether to add up how big they are, which takes reading every folder
    Q_PROPERTY(bool canOpen READ canOpen NOTIFY placeChanged) // Minecraft can be started right into a world
public:
    struct World {
        QString folder, name, mode, version, icon;
        QDateTime played;
        qint64 size = 0;
        int backups = 0;
        bool gone = false; // only its backups are left
    };
    explicit Worlds(InstanceStore *store, QObject *parent = nullptr);
    ~Worlds() override;

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_list.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(m_list.size()); }
    bool busy() const { return m_busy; }
    QString instance() const { return m_instance; }
    void setInstance(const QString &id);
    bool canOpen() const;
    void setSizes(bool on);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void backup(const QString &folder);
    Q_INVOKABLE QVariantList backups(const QString &folder) const; // newest first: { file, date, size, kind }
    Q_INVOKABLE void restore(const QString &folder, const QString &file);
    Q_INVOKABLE void removeBackup(const QString &folder, const QString &file);
    Q_INVOKABLE void trash(const QString &folder);
    Q_INVOKABLE void add(const QList<QUrl> &urls); // zips or folders
    Q_INVOKABLE void pickFile();
    Q_INVOKABLE void openFolder();

    // Worlds played since then, after a game ends. Keeps the newest few automatic ones.
    void backupPlayed(const QString &instance, const QDateTime &since);
    // Every world, then goes on. Tells whether that worked.
    void backupAll(const QString &instance, const QString &note, const std::function<void(bool)> &then);
    bool cancel(const QString &instance);
    int jobs() const { return int(m_jobs.size()); }

    static World read(const QString &dir); // no name: not a world
    static QVariantMap readNbt(const QByteArray &data, bool *ok = nullptr, const QStringList &without = {}); // without: groups to pass over. Then a file cut short gives what came before
    // The same with long lists of numbers in it, as they are in data. They point into it, so it has to stay around.
    static QVariantMap readNbtRaw(const QByteArray &data, bool *ok, const QStringList &without);
    static QByteArray gunzip(const QString &file, qsizetype most = 64 * 1024 * 1024);
    using Stop = std::shared_ptr<std::atomic<bool>>;
    static QString writeZip(const QString &dir, const QString &zip, const Stop &stop, const std::function<void(double)> &progress);

signals:
    void placeChanged();
    void loaded();
    void jobsChanged();
    void message(const QString &text, bool error);

private:
    QString saves(const QString &id) const;
    QString store(const QString &id) const;
    // Runs work off the interface's thread while the instance shows what's going on.
    void run(const QString &id, const QString &text, const std::function<QString(const Stop &, const std::function<void(double, QString)> &)> &work,
             const std::function<void(const QString &error)> &then);
    void measure();
    InstanceStore *m_store;
    Stop m_measuring;
    bool m_sizes = false;
    QString m_instance;
    QVector<World> m_list;
    QHash<QString, Stop> m_jobs;
    QFileSystemWatcher m_watch;
    QTimer m_debounce;
    bool m_busy = false;
    int m_gen = 0;
};
