#pragma once
#include <QByteArray>
#include <QHash>
#include <QStringList>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QString>
#include <QUrl>
#include <QVector>
#include <functional>

// One file to have on disk, and what it must hash to.
struct FileTask {
    QUrl url;
    QString path;
    QString sha1; // lower-case hex, empty = not known
    qint64 size = -1;
    bool executable = false;
    bool sidecar = false; // no hash known: ask for <url>.sha1 first, the way Maven servers publish them
    QUrl fallback{};      // tried when the first address doesn't have it
};
Q_DECLARE_METATYPE(FileTask)

namespace Util {
// ~/.local/share/louhos, or $LOUHOS_DATA_DIR.
QString dataDir();
QString path(const QString &relative); // inside dataDir

// Joins a path that came from the network onto root. Empty if it would leave root.
QString safeJoin(const QString &root, const QString &relative);

QJsonObject readJson(const QString &file, bool *ok = nullptr);
bool writeFile(const QString &file, const QByteArray &data, QString *error = nullptr); // atomic, makes folders
bool writeJson(const QString &file, const QJsonObject &o, QString *error = nullptr);
QString sha1OfFile(const QString &file);
bool isSha1(const QString &s);

// Adds the user agent. With $LOUHOS_TEST_SERVER set (tests only), sends every request there instead,
// as /host/path.
QNetworkRequest request(const QUrl &url);
QString bytes(qint64 n);
// Unpacks the files that target() gives a place for. Returns what went wrong, or nothing.
QString extractZip(const QString &file, const std::function<QString(const QString &name)> &target, const std::function<void(double)> &progress = {});
bool trash(const QString &path);
// Chosen files from a zip or jar, by name. Anything over 4 MB is left out.
QHash<QString, QByteArray> readZip(const QString &file, const QStringList &names);
// -1, 0 or 1. Numbers count as numbers, and 1.0-beta comes before 1.0.
int compareVersions(const QString &a, const QString &b);
}
