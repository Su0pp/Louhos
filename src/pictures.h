#pragma once
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QQuickAsyncImageProvider>
#include <QRunnable>
#include <QThreadPool>
#include <QUrl>

// image://rounded/<percentage>/<path>: a local picture, scaled well and with round corners.
class RoundedPictures : public QQuickAsyncImageProvider
{
    class Response : public QQuickImageResponse, public QRunnable
    {
    public:
        Response(const QString &id, const QSize &size) : m_id(id), m_size(size) { setAutoDelete(false); }
        void run() override
        {
            const int cut = int(m_id.indexOf(u'/'));
            QImageReader r(QUrl::fromPercentEncoding(m_id.mid(cut + 1).toUtf8()));
            r.setAutoTransform(true);
            const QSize full = r.size();
            if (full.isValid() && m_size.isValid() && full.width() > m_size.width() * 2) // big ones: let the decoder help
                r.setScaledSize(full.scaled(m_size * 2, Qt::KeepAspectRatioByExpanding));
            const QImage img = r.read();
            if (!img.isNull()) {
                const QSize to = m_size.isValid() && !m_size.isEmpty() ? m_size : img.size();
                // Pixel art stays sharp when it's made bigger.
                const bool smooth = img.width() >= to.width();
                const QImage s = img.scaled(to, Qt::KeepAspectRatioByExpanding, smooth ? Qt::SmoothTransformation : Qt::FastTransformation);
                m_out = QImage(to, QImage::Format_ARGB32_Premultiplied);
                m_out.fill(Qt::transparent);
                QPainter p(&m_out);
                p.setRenderHint(QPainter::Antialiasing);
                QPainterPath path;
                const double radius = qMin(to.width(), to.height()) * m_id.left(cut).toInt() / 100.0;
                path.addRoundedRect(QRectF(QPointF(), to), radius, radius);
                p.setClipPath(path);
                p.drawImage((to.width() - s.width()) / 2, (to.height() - s.height()) / 2, s);
            }
            emit finished();
        }
        QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_out); }
        QString errorString() const override { return m_out.isNull() ? QStringLiteral("unreadable") : QString(); }
    private:
        QString m_id;
        QSize m_size;
        QImage m_out;
    };
public:
    RoundedPictures() { m_pool.setMaxThreadCount(4); }
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &size) override
    {
        auto *r = new Response(id, size);
        m_pool.start(r);
        return r;
    }
private:
    QThreadPool m_pool;
};
