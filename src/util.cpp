#include "util.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocale>
#include <QSaveFile>
#include <QStandardPaths>
#include <archive.h>
#include <archive_entry.h>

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

bool trash(const QString &path)
{
    // Without this folder Qt can't make a Trash in it, and puts files in the current folder instead.
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    return QFile::moveToTrash(path);
}

QString bytes(qint64 n) { return QLocale(QLocale::English).formattedDataSize(n, 1, QLocale::DataSizeSIFormat); }

QHash<QString, QByteArray> readZip(const QString &file, const QStringList &names)
{
    QHash<QString, QByteArray> out;
    archive *a = archive_read_new();
    archive_read_support_format_zip(a);
    if (archive_read_open_filename(a, QFile::encodeName(file).constData(), 65536) == ARCHIVE_OK) {
        archive_entry *e = nullptr;
        while (out.size() < names.size()) {
            const int r = archive_read_next_header(a, &e);
            if (r != ARCHIVE_OK && r != ARCHIVE_WARN) break;
            const char *raw = archive_entry_pathname(e);
            const QString name = raw ? QFile::decodeName(raw) : QString();
            if (!names.contains(name)) continue;
            QByteArray d;
            char buf[16384];
            la_ssize_t n;
            while ((n = archive_read_data(a, buf, sizeof buf)) > 0 && d.size() <= 4 * 1024 * 1024) d.append(buf, n);
            if (n == 0) out.insert(name, d);
        }
    }
    archive_read_free(a);
    return out;
}

int compareVersions(const QString &a, const QString &b)
{
    auto split = [](const QString &s) {
        QStringList out;
        QString cur;
        bool digit = false;
        for (QChar c : s) {
            if (!c.isLetterOrNumber()) { if (!cur.isEmpty()) out << cur; cur.clear(); continue; }
            if (!cur.isEmpty() && c.isDigit() != digit) { out << cur; cur.clear(); }
            digit = c.isDigit();
            cur += c;
        }
        if (!cur.isEmpty()) out << cur;
        return out;
    };
    const QStringList x = split(a.section(u'+', 0, 0)), y = split(b.section(u'+', 0, 0));
    for (int i = 0; i < qMax(x.size(), y.size()); ++i) {
        const QString p = x.value(i), q = y.value(i);
        bool pn = false, qn = false;
        const qlonglong pv = p.toLongLong(&pn), qv = q.toLongLong(&qn);
        if (pn && qn) { if (pv != qv) return pv < qv ? -1 : 1; continue; }
        // A word (beta, rc) comes before nothing at all, and nothing before a further number.
        if (p.isEmpty()) return qn ? -1 : 1;
        if (q.isEmpty()) return pn ? 1 : -1;
        if (pn != qn) return pn ? 1 : -1;
        if (const int c = p.compare(q)) return c < 0 ? -1 : 1;
    }
    return 0;
}

QString extractZip(const QString &file, const std::function<QString(const QString &)> &target, const std::function<void(double)> &progress)
{
    QString error;
    qint64 total = 0, done = 0;
    if (progress) { // how much there is; only the list at the end is read for this
        archive *a = archive_read_new();
        archive_read_support_format_zip(a);
        archive_entry *e = nullptr;
        if (archive_read_open_filename(a, QFile::encodeName(file).constData(), 65536) == ARCHIVE_OK)
            while (archive_read_next_header(a, &e) == ARCHIVE_OK)
                if (const char *raw = archive_entry_pathname(e); raw && !target(QFile::decodeName(raw)).isEmpty()) total += archive_entry_size(e);
        archive_read_free(a);
    }
    archive *a = archive_read_new();
    archive_read_support_format_zip(a);
    if (archive_read_open_filename(a, QFile::encodeName(file).constData(), 65536) != ARCHIVE_OK) error = QString::fromUtf8(archive_error_string(a));
    archive_entry *e = nullptr;
    while (error.isEmpty()) {
        const int r = archive_read_next_header(a, &e);
        if (r == ARCHIVE_EOF) break;
        if (r != ARCHIVE_OK && r != ARCHIVE_WARN) { error = QString::fromUtf8(archive_error_string(a)); break; }
        const char *raw = archive_entry_pathname(e);
        if (!raw || archive_entry_filetype(e) != AE_IFREG) continue; // no links
        const QString to = target(QFile::decodeName(raw));
        if (to.isEmpty()) continue;
        QDir().mkpath(QFileInfo(to).path());
        QSaveFile f(to);
        if (!f.open(QIODevice::WriteOnly)) { error = QStringLiteral("couldn't write %1").arg(to); break; }
        char buf[65536];
        la_ssize_t n;
        while ((n = archive_read_data(a, buf, sizeof buf)) > 0) {
            if (f.write(buf, n) != n) break;
            done += n;
            if (total > 0) progress(qMin(1.0, double(done) / double(total)));
        }
        if (n != 0) error = QStringLiteral("it's damaged, or the disk is full");
        else if (!f.commit()) error = QStringLiteral("couldn't write %1").arg(to);
    }
    archive_read_free(a);
    return error;
}

}
