#pragma once
#include "downloader.h"
#include "instances.h"
#include <QJsonObject>
#include <QObject>
#include <QVariantList>
#include <atomic>
#include <functional>
#include <memory>
#include <qqmlregistration.h>

class LoaderList;
class VersionList;
class Worlds;

// New instances made from something: a Modrinth modpack (.mrpack), or another launcher's instance.
class Packs : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.packs")
    // The versions of the modpack being looked at: { id, name, games, loaders, date, stable }
    Q_PROPERTY(QVariantList versions READ versions NOTIFY versionsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY versionsChanged)
    Q_PROPERTY(QString error READ error NOTIFY versionsChanged)
    // Instances of other launchers on this computer: { launcher, name, line, note, folder, imported, instance }
    Q_PROPERTY(QVariantList found READ found NOTIFY foundChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY foundChanged)
public:
    struct Found {
        QString launcher, note, folder; // folder: the game's own
        bool official = false;          // shares its folder with the launcher's files
        QString picture;                // file of theirs
        Instance instance;
    };
    Packs(QNetworkAccessManager *net, InstanceStore *store, LoaderList *loaders, VersionList *versions, Worlds *worlds, QObject *parent = nullptr);
    ~Packs() override;

    QVariantList versions() const { return m_versions; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    QVariantList found() const;
    bool scanning() const { return m_scanning; }

    Q_INVOKABLE void look(const QString &project);
    Q_INVOKABLE void install(const QString &project, const QString &title, const QString &version, const QString &icon = {});
    // Moves an instance to another version of the modpack it came from.
    Q_INVOKABLE void update(const QString &instance, const QString &version);
    // A newer stable version, if one is known: { id, name }. check() looks, and newer() changes.
    Q_INVOKABLE void check(const QString &instance);
    Q_INVOKABLE QVariantMap newer(const QString &instance) const { return m_newer.value(instance); }
    void fetchPictures(); // for modpacks installed before Louhos kept them
    Q_INVOKABLE void installFile(const QString &path);
    Q_INVOKABLE void pickFile();
    Q_INVOKABLE void installUrls(const QList<QUrl> &urls); // dropped on the window

    Q_INVOKABLE void scan();
    QVector<Found> look() const; // through the folders of other launchers
    Q_INVOKABLE void pickFolder();
    Q_INVOKABLE void import(int row);
    // A second instance like this one. Its worlds and screenshots only if wanted.
    Q_INVOKABLE void copy(const QString &instance, const QString &name, bool worlds, bool shots);
    bool cancel(const QString &instance); // false: nothing of ours

    // What another launcher has. Any folder of theirs will do.
    QHash<QString, QString> logsOf(const QStringList &instances) const; // where the originals of imported ones keep theirs
    static QVector<Found> readFolder(const QString &folder, const VersionList *versions);
    static void readVersionId(const QString &id, Instance &i); // "fabric-loader-0.15.0-1.20.1"
    static QString copyTree(const QString &from, const QString &to, bool official, const std::shared_ptr<std::atomic<bool>> &stop,
                            const std::function<void(double)> &progress, const QStringList &without = {}); // names at the top

signals:
    void versionsChanged();
    void foundChanged();
    void message(const QString &text, bool error);
    void newerChanged(const QString &instance);
    void created(const QString &instance); // appeared in the library

private:
    struct Job {
        QString id, archive;
        bool temporary = false;
        QString staging;        // when updating
        QString version;        // to this one
        double at = 0;          // how far the whole of it is
        std::unique_ptr<Downloader> dl;
        std::shared_ptr<std::atomic<bool>> stop = std::make_shared<std::atomic<bool>>(false);
    };
    using JobPtr = std::shared_ptr<Job>;
    static QVector<FileTask> packFiles(const QJsonObject &index, const QString &root, QString *error);
    void getPicture(const QString &instance, const QString &url);
    void startUpdate(const JobPtr &j);
    void planUpdate(const JobPtr &j);
    void applyUpdate(const JobPtr &j, const Instance &to, const QJsonObject &oldIndex, const QJsonObject &newIndex);
    JobPtr begin(const Instance &i);
    void openArchive(const JobPtr &j);
    void gotIndex(const JobPtr &j, const QJsonObject &index);
    void unpack(const JobPtr &j);
    // One bar for all of it: this part runs from one point to another. p: how far the part is.
    void step(const JobPtr &j, double from, double to, double p, const QString &text);
    void fail(const JobPtr &j, const QString &why);
    void done(const JobPtr &j);
    void clean(const JobPtr &j);

    QNetworkAccessManager *m_net;
    InstanceStore *m_store;
    LoaderList *m_loaders;
    VersionList *m_list;
    Worlds *m_worlds;
    QHash<QString, QVariantMap> m_newer;
    QSet<QString> m_checked;
    QVariantList m_versions;
    QString m_project, m_error;
    bool m_busy = false, m_scanning = false;
    QVector<Found> m_found;
    QHash<QString, QString> m_imported; // which found one -> the instance it became
    QStringList m_extra; // folders picked by hand
    QHash<QString, JobPtr> m_jobs;
};
