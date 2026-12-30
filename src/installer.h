#pragma once
#include "downloader.h"
#include "mcversion.h"
#include <functional>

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

    struct Request {
        QString id;
        QUrl url;      // may be empty when the version list couldn't be loaded
        QString sha1;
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
    void gotVersion(const QJsonObject &v);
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
    int m_gen = 0;
};
