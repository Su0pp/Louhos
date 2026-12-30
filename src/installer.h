#pragma once
#include "downloader.h"
#include "mcversion.h"
#include <functional>

class QProcess;

struct Installed {
    QJsonObject version;
    QStringList classpath;
    QString java, nativesDir, legacyAssets, logArg;
    bool legacyResources = false; // very old versions read sounds from the game folder
};

// Brings one Minecraft version up to date on disk: version file, libraries, assets, Java.
// Works without a network once everything is there.
class Installer : public QObject
{
    Q_OBJECT
public:
    Installer(QNetworkAccessManager *net, QObject *parent = nullptr);
    ~Installer() override { cancel(); }

    struct Request {
        QString id;
        QUrl url;      // may be empty when the version list couldn't be loaded
        QString sha1;
        QString loader, loaderVersion; // fabric, neoforge, forge, quilt or nothing
        QString customJava;
        QString gameDir;
        bool verify = false; // read every file back and compare, for "Repair"
    };
    void start(const Request &r);
    void cancel();

signals:
    void progress(double fraction, const QString &text); // fraction < 0: not known
    void finished(const Installed &result);
    void failed(const QString &message);

private:
    using Json = std::function<void(const QJsonObject &)>;
    void fetchJson(const FileTask &t, bool useOldCopy, const Json &then);
    void addLoader(const QJsonObject &game);
    void openForgeInstaller(const QJsonObject &game);
    void gotForge(const QJsonObject &game);
    void gotVersion(const QJsonObject &v);
    void runProcessors();
    void nextProcessor();
    void gotAssets(const QJsonObject &index);
    void java();
    void gotJavaManifest(const QJsonObject &m);
    void check();
    void unpack();
    void fail(const QString &m);

    Request m_req;
    Installed m_out;
    Downloader m_dl;
    QNetworkAccessManager *m_net;
    QVector<FileTask> m_tasks;
    QVector<McVersion::Native> m_natives;
    QVector<QPair<QString, QString>> m_copies, m_links; // from -> to, link -> target
    QString m_javaMarker;
    // Mod loader
    QString m_loaderDir;
    QJsonObject m_forge;  // install_profile.json
    QVector<FileTask> m_tools; // what the installer's programs need
    QStringList m_made;   // libraries Forge's installer makes instead of downloading
    struct Step { QStringList args; QHash<QString, QString> outputs; };
    QVector<Step> m_steps;
    int m_step = 0;
    QProcess *m_proc = nullptr;
    int m_gen = 0;
};
