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
        emit finished();
    }
}

void Downloader::begin(const Waiting &w)
{
    auto a = std::make_shared<Active>();
    a->task = w.task;
    a->attempt = w.attempt;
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
        emit progress(qMin(m_done, m_total), m_total);
    });
    connect(r, &QNetworkReply::finished, this, [this, r] { ended(r); });
}

void Downloader::ended(QNetworkReply *r)
{
    const std::shared_ptr<Active> a = m_active.take(r);
    r->deleteLater();
    if (!a) return;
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
        if (a->attempt >= Attempts || status == 404 || status == 403) {
            fail(tr("Couldn't download %1: %2").arg(t.url.fileName(), why));
            return;
        }
        ++m_retries;
        QTimer::singleShot(500 << a->attempt, this, [this, t, n = a->attempt + 1, gen = m_generation] {
            if (gen != m_generation) return;
            --m_retries;
            m_queue.enqueue({ t, n });
            pump();
        });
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

void Downloader::fail(const QString &message)
{
    if (!m_running) return;
    cancel();
    emit failed(message);
}
