#include "packexport.h"
#include "filepicker.h"
#include "instances.h"
#include "util.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QPointer>
#include <QSet>
#include <QThreadPool>
#include <archive.h>
#include <archive_entry.h>

void PackExport::look(const QString &id)
{
    const int gen = ++m_gen;
    const Instance *i = m_store->find(id);
    m_instance = id;
    m_busy = i;
    m_error.clear();
    m_links.clear();
    m_loose.clear();
    m_extras.clear();
    emit changed();
    if (!i) return;
    QPointer<PackExport> self(this);
    QThreadPool::globalInstance()->start([self, gen, game = i->gameDir()] {
        QHash<QString, QString> sums; // sha1 -> path
        QStringList files;
        for (const auto &[dir, end] : { std::pair("mods", "*.jar"), { "resourcepacks", "*.zip" }, { "shaderpacks", "*.zip" } })
            for (const QString &f : QDir(game + u'/' + QLatin1String(dir)).entryList({ QLatin1String(end) }, QDir::Files)) {
                const QString rel = QLatin1String(dir) + (u'/' + f);
                files << rel;
                sums.insert(Util::sha1OfFile(game + u'/' + rel), rel);
            }
        // Never part of a pack: what belongs to this computer, or is made anew.
        static const QSet<QString> never{ "mods", "resourcepacks", "shaderpacks", "logs", "crash-reports", "screenshots", "quickPlay", "downloads", "server-resource-packs", "resources", "debug", "usercache.json",
                                          "usernamecache.json", "realms_persistence.json", "command_history.txt", "servers.dat_old", "clientId.txt", "launcher_profiles.json" };
        static const QSet<QString> usual{ "config", "defaultconfigs", "kubejs", "scripts", "global_packs", "datapacks", "openloader", "resourcepack", "patchouli_books" };
        QVariantList extras;
        for (const QFileInfo &f : QDir(game).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase)) {
            const QString n = f.fileName();
            if (never.contains(n) || n.startsWith(u'.') || n.endsWith(QLatin1String(".before-sharing")) || n.startsWith(QLatin1String("hs_err"))) continue;
            qint64 size = f.isDir() ? 0 : f.size();
            if (f.isDir()) {
                QDirIterator it(f.filePath(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
                while (it.hasNext()) { it.next(); size += it.fileInfo().size(); }
            }
            if (size > 0) extras << QVariantMap{ { "path", n }, { "folder", f.isDir() }, { "size", double(size) }, { "on", usual.contains(n) } };
        }
        QMetaObject::invokeMethod(qApp, [self, gen, sums, files, extras] {
            if (!self || self->m_gen != gen) return;
            self->m_extras = extras;
            if (sums.isEmpty()) { self->m_busy = false; emit self->changed(); return; }
            QNetworkRequest q = Util::request(QUrl(QStringLiteral("https://api.modrinth.com/v2/version_files")));
            q.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            QNetworkReply *r = self->m_net->post(q, QJsonDocument(QJsonObject{ { "algorithm", "sha1" }, { "hashes", QJsonArray::fromStringList(sums.keys()) } }).toJson(QJsonDocument::Compact));
            connect(r, &QNetworkReply::finished, self, [self, r, gen, sums, files] {
                r->deleteLater();
                if (self->m_gen != gen) return;
                self->m_busy = false;
                if (r->error() != QNetworkReply::NoError) self->m_error = tr("Couldn't reach Modrinth: %1").arg(r->errorString());
                const QJsonObject found = QJsonDocument::fromJson(r->readAll()).object();
                for (auto it = sums.begin(); it != sums.end(); ++it)
                    for (const QJsonValue &v : found.value(it.key()).toObject().value(QLatin1String("files")).toArray()) {
                        const QJsonObject f = v.toObject(), h = f.value(QLatin1String("hashes")).toObject();
                        const QUrl url(f.value(QLatin1String("url")).toString());
                        if (h.value(QLatin1String("sha1")).toString() != it.key() || url.scheme() != QLatin1String("https") || url.host() != QLatin1String("cdn.modrinth.com")) continue;
                        self->m_links.insert(it.value(), { { "path", it.value() }, { "hashes", QJsonObject{ { "sha1", it.key() }, { "sha512", h.value(QLatin1String("sha512")) } } },
                                                          { "downloads", QJsonArray{ url.toString(QUrl::FullyEncoded) } }, { "fileSize", f.value(QLatin1String("size")) } });
                    }
                for (const QString &f : files) if (!self->m_links.contains(f)) self->m_loose << f;
                emit self->changed();
            });
        }, Qt::QueuedConnection);
    });
}

void PackExport::save(const QString &name, const QString &version, const QString &summary, const QStringList &extras, bool loose)
{
    QString file = (name.trimmed() + u' ' + version.trimmed()).trimmed();
    for (QChar &c : file) if (c == u'/' || c == u'\\' || c == u':' || c.unicode() < 32) c = u'-';
    FilePicker::save(tr("Save the modpack"), file + QStringLiteral(".mrpack"), [=, this](const QString &to) { write(to, name, version, summary, extras, loose); },
                     [this] { emit message(tr("The system file picker isn't available (it needs xdg-desktop-portal)."), true); });
}

void PackExport::write(const QString &path, const QString &name, const QString &version, const QString &summary, const QStringList &extras, bool loose)
{
    const Instance *i = m_store->find(m_instance);
    if (!i || m_writing || m_busy) return;
    const QString to = path.endsWith(QLatin1String(".mrpack"), Qt::CaseInsensitive) ? path : path + QStringLiteral(".mrpack");
    QJsonObject needs{ { "minecraft", i->version } };
    if (!i->loader.isEmpty()) needs.insert(i->loader == QLatin1String("fabric") || i->loader == QLatin1String("quilt") ? i->loader + QStringLiteral("-loader") : i->loader, i->loaderVersion);
    QStringList paths = m_links.keys();
    paths.sort();
    QJsonArray files;
    for (const QString &p : std::as_const(paths)) files << m_links.value(p);
    QJsonObject index{ { "formatVersion", 1 }, { "game", "minecraft" }, { "versionId", version.trimmed().isEmpty() ? QStringLiteral("1.0") : version.trimmed() },
                       { "name", name.trimmed().isEmpty() ? i->name : name.trimmed() }, { "files", files }, { "dependencies", needs } };
    if (!summary.trimmed().isEmpty()) index.insert(QLatin1String("summary"), summary.trimmed());
    m_writing = true;
    emit changed();
    QPointer<PackExport> self(this);
    QThreadPool::globalInstance()->start([self, to, index, extras, game = i->gameDir(), inside = loose ? m_loose : QStringList()] {
        QStringList all = inside;
        for (const QString &x : extras) {
            const QString at = Util::safeJoin(game, x);
            if (at.isEmpty()) continue;
            if (!QFileInfo(at).isDir()) { all << x; continue; }
            QDirIterator it(at, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
            while (it.hasNext()) { const QString f = it.next(); if (it.fileName() != QLatin1String("session.lock")) all << QDir(game).relativeFilePath(f); }
        }
        const QString part = to + QStringLiteral(".part");
        QString error;
        archive *a = archive_write_new();
        archive_write_set_format_zip(a);
        if (archive_write_open_filename(a, QFile::encodeName(part).constData()) != ARCHIVE_OK) error = QString::fromUtf8(archive_error_string(a));
        auto add = [&](const QString &as, QIODevice &in) {
            archive_entry *e = archive_entry_new();
            archive_entry_set_pathname_utf8(e, as.toUtf8().constData());
            archive_entry_set_size(e, in.size());
            archive_entry_set_filetype(e, AE_IFREG);
            archive_entry_set_perm(e, 0644);
            archive_entry_set_mtime(e, QDateTime::currentSecsSinceEpoch(), 0);
            if (archive_write_header(a, e) != ARCHIVE_OK) error = QString::fromUtf8(archive_error_string(a));
            archive_entry_free(e);
            while (error.isEmpty() && !in.atEnd()) {
                const QByteArray d = in.read(1 << 20);
                if (d.isEmpty()) { error = tr("couldn't read %1").arg(as); break; }
                if (archive_write_data(a, d.constData(), size_t(d.size())) < 0) error = QString::fromUtf8(archive_error_string(a));
            }
        };
        if (error.isEmpty()) {
            QFile list(part + QStringLiteral(".json"));
            if (!list.open(QIODevice::ReadWrite | QIODevice::Truncate) || list.write(QJsonDocument(index).toJson()) < 0 || !list.seek(0)) error = tr("couldn't write %1").arg(to);
            else add(QStringLiteral("modrinth.index.json"), list);
            list.remove();
        }
        for (const QString &f : std::as_const(all)) {
            if (!error.isEmpty()) break;
            QFile in(game + u'/' + f);
            if (!in.open(QIODevice::ReadOnly)) { error = tr("couldn't read %1").arg(f); break; }
            add(QStringLiteral("overrides/") + f, in);
        }
        if (archive_write_close(a) != ARCHIVE_OK && error.isEmpty()) error = QString::fromUtf8(archive_error_string(a));
        archive_write_free(a);
        if (error.isEmpty()) {
            QFile::remove(to); // the picker asked already
            if (!QFile::rename(part, to)) error = tr("couldn't write %1").arg(to);
        }
        if (!error.isEmpty()) QFile::remove(part);
        QMetaObject::invokeMethod(qApp, [self, error, to] {
            if (!self) return;
            self->m_writing = false;
            emit self->changed();
            if (error.isEmpty()) { emit self->message(tr("%1 is saved.").arg(QFileInfo(to).fileName()), false); emit self->done(to); }
            else emit self->message(tr("The modpack wasn't saved: %1").arg(error), true);
        }, Qt::QueuedConnection);
    });
}
