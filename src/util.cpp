#include "util.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocale>
#include <QSaveFile>
#include <QStandardPaths>

namespace Util {

QString dataDir()
{
    const QString env = qEnvironmentVariable("LOUHOS_DATA_DIR");
    if (!env.isEmpty()) return QDir::cleanPath(QDir(env).absolutePath());
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/louhos");
}

QString path(const QString &relative) { return dataDir() + QLatin1Char('/') + relative; }

QString safeJoin(const QString &root, const QString &relative)
{
    if (relative.isEmpty() || relative.startsWith(QLatin1Char('/')) || relative.contains(QChar(0))
        || relative.contains(QLatin1Char('\\')))
        return {};
    const QString r = QDir::cleanPath(root), full = QDir::cleanPath(r + QLatin1Char('/') + relative);
    return full.startsWith(r + QLatin1Char('/')) ? full : QString();
}

QJsonObject readJson(const QString &file, bool *ok)
{
    QFile f(file);
    QJsonDocument d;
    if (f.open(QIODevice::ReadOnly)) d = QJsonDocument::fromJson(f.readAll());
    if (ok) *ok = d.isObject();
    return d.object();
}

bool writeFile(const QString &file, const QByteArray &data, QString *error)
{
    QDir().mkpath(QFileInfo(file).path());
    QSaveFile f(file);
    if (f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit()) return true;
    if (error) *error = QStringLiteral("Couldn't write %1: %2").arg(file, f.errorString());
    return false;
}

bool writeJson(const QString &file, const QJsonObject &o, QString *error)
{
    return writeFile(file, QJsonDocument(o).toJson(), error);
}

QString sha1OfFile(const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha1);
    if (!h.addData(&f)) return {};
    return QString::fromLatin1(h.result().toHex());
}

bool isSha1(const QString &s)
{
    if (s.size() != 40) return false;
    for (QChar c : s)
        if (!((c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f') || (c >= u'A' && c <= u'F'))) return false;
    return true;
}

QNetworkRequest request(const QUrl &url)
{
    QUrl u = url;
    static const QString test = qEnvironmentVariable("LOUHOS_TEST_SERVER");
    if (!test.isEmpty()) {
        u = QUrl(test + QLatin1Char('/') + url.host() + url.path(QUrl::FullyEncoded));
        u.setQuery(url.query(QUrl::FullyEncoded));
    }
    QNetworkRequest r(u);
    r.setHeader(QNetworkRequest::UserAgentHeader,
                QStringLiteral("Su0pp/Louhos/" LOUHOS_VERSION " (https://github.com/Su0pp)"));
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    r.setTransferTimeout(30000);
    return r;
}

QString bytes(qint64 n) { return QLocale(QLocale::English).formattedDataSize(n, 1, QLocale::DataSizeSIFormat); }

}
