#include "downloader.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QTimer>

static constexpr int Parallel = 24;
static constexpr int Attempts = 4;

Downloader::Downloader(QNetworkAccessManager *net, QObject *parent) : QObject(parent), m_net(net) {}
Downloader::~Downloader() { cancel(); }

void Downloader::start(const QVector<FileTask> &tasks)
{
    cancel();
    m_running = true;
    m_total = m_done = 0;
    for (const FileTask &t : tasks) {
        m_queue.enqueue({ t, 1 });
        m_total += qMax<qint64>(0, t.size);
    }
    m_told.invalidate();
    emit progress(0, m_total);
    QMetaObject::invokeMethod(this, [this, gen = m_generation] { if (gen == m_generation) pump(); }, Qt::QueuedConnection);
}

void Downloader::cancel()
{
    ++m_generation;
    m_running = false;
    m_queue.clear();
    m_retries = 0;
    const auto active = std::exchange(m_active, {});
    for (auto it = active.begin(); it != active.end(); ++it) {
        it.key()->disconnect(this);
        it.key()->abort();
        it.key()->deleteLater();
    }
}

void Downloader::pump()
{
    while (m_running && m_active.size() < Parallel && !m_queue.isEmpty()) begin(m_queue.dequeue());
    if (m_running && m_active.isEmpty() && m_queue.isEmpty() && m_retries == 0) {
        m_running = false;
        emit progress(m_total, m_total);
        emit finished();
    }
}

void Downloader::begin(const Waiting &w)
{
    auto a = std::make_shared<Active>();
    a->task = w.task;
    a->attempt = w.attempt;
    if (w.task.sidecar && w.task.sha1.isEmpty()) {
        a->sum = true;
        QUrl u = w.task.url;
        u.setPath(u.path() + QStringLiteral(".sha1"));
        QNetworkReply *r = m_net->get(Util::request(u));
        m_active.insert(r, a);
        connect(r, &QNetworkReply::finished, this, [this, r] { ended(r); });
        return;
    }
    QDir().mkpath(QFileInfo(w.task.path).path());
    a->file = std::make_unique<QSaveFile>(w.task.path);
    if (!a->file->open(QIODevice::WriteOnly)) {
        fail(tr("Couldn't write %1: %2").arg(w.task.path, a->file->errorString()));
        return;
    }
    QNetworkReply *r = m_net->get(Util::request(w.task.url));
    m_active.insert(r, a);
    connect(r, &QNetworkReply::readyRead, this, [this, r, a] {
        const QByteArray d = r->readAll();
        a->hash.addData(d);
        a->got += d.size();
        m_done += d.size();
        if (a->file->write(d) != d.size()) {
            fail(tr("Couldn't write %1: %2").arg(a->task.path, a->file->errorString()));
            return;
        }
        // Every few hundred kilobytes there's a piece; a bar needs far fewer.
        if (m_told.isValid() && m_told.elapsed() < 100) return;
        m_told.start();
        emit progress(qMin(m_done, m_total), m_total);
    });
    connect(r, &QNetworkReply::finished, this, [this, r] { ended(r); });
}

void Downloader::ended(QNetworkReply *r)
{
    const std::shared_ptr<Active> a = m_active.take(r);
    r->deleteLater();
    if (!a) return;
    if (a->sum) {
        // Without a usable checksum the file is still fetched, over HTTPS.
        FileTask t = a->task;
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString sum = QString::fromLatin1(r->read(256)).trimmed().left(40).toLower();
        if (r->error() == QNetworkReply::NoError && Util::isSha1(sum)) t.sha1 = sum;
        if (status == 0 && a->attempt < Attempts) { retry({ a->task, a->attempt + 1 }); pump(); return; }
        t.sidecar = false;
        if (status == 404 && !t.fallback.isEmpty()) { t.url = t.fallback; t.fallback.clear(); t.sidecar = true; }
        m_queue.prepend({ t, 1 });
        pump();
        return;
    }
    const FileTask &t = a->task;
    QString why;
    if (r->error() != QNetworkReply::NoError)
        why = r->errorString();
    else if (!t.sha1.isEmpty() && QString::fromLatin1(a->hash.result().toHex()) != t.sha1)
        why = tr("it arrived damaged");
    if (!why.isEmpty()) {
        a->file->cancelWriting();
        m_done -= a->got;
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 404 && !t.fallback.isEmpty()) {
            FileTask n = t;
            n.url = t.fallback;
            n.fallback.clear();
            m_queue.prepend({ n, 1 });
            pump();
            return;
        }
        if (a->attempt >= Attempts || status == 404 || status == 403) {
            fail(tr("Couldn't download %1: %2").arg(t.url.fileName(), why));
            return;
        }
        retry({ t, a->attempt + 1 });
    } else {
        if (t.executable)
            a->file->setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup
                                    | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther);
        if (!a->file->commit()) {
            fail(tr("Couldn't write %1: %2").arg(t.path, a->file->errorString()));
            return;
        }
    }
    pump();
}

void Downloader::retry(const Waiting &w)
{
    ++m_retries;
    QTimer::singleShot(250 << w.attempt, this, [this, w, gen = m_generation] {
        if (gen != m_generation) return;
        --m_retries;
        m_queue.enqueue(w);
        pump();
    });
}

void Downloader::fail(const QString &message)
{
    if (!m_running) return;
    cancel();
    emit failed(message);
}
