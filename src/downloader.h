#pragma once
#include "util.h"
#include <QElapsedTimer>
#include <QCryptographicHash>
#include <QHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QQueue>
#include <memory>

class QSaveFile;

// Fetches a list of files side by side. Nothing lands under its real name until its hash matches,
// so stopping halfway is always safe.
class Downloader : public QObject
{
    Q_OBJECT
public:
    explicit Downloader(QNetworkAccessManager *net, QObject *parent = nullptr);
    ~Downloader() override;

    void start(const QVector<FileTask> &tasks);
    void cancel(); // no signal afterwards

signals:
    void progress(qint64 done, qint64 total);
    void finished();
    void failed(const QString &message);

private:
    struct Active {
        FileTask task;
        int attempt = 0;
        std::unique_ptr<QSaveFile> file;
        QCryptographicHash hash{ QCryptographicHash::Sha1 };
        qint64 got = 0;
        bool sum = false; // this request is for the .sha1 next to the file
    };
    struct Waiting { FileTask task; int attempt; };

    void pump();
    void begin(const Waiting &w);
    void ended(QNetworkReply *r);
    void retry(const Waiting &w);
    void fail(const QString &message);

    QNetworkAccessManager *m_net;
    QQueue<Waiting> m_queue;
    QHash<QNetworkReply *, std::shared_ptr<Active>> m_active;
    qint64 m_total = 0, m_done = 0;
    QElapsedTimer m_told;
    int m_retries = 0; // waiting for their pause to end
    int m_generation = 0;
    bool m_running = false;
};
