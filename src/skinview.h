#pragma once
#include <QImage>
#include <QQuickPaintedItem>

// A player in their skin, seen from any side. Drawn as flat pieces without a 3D engine: from straight
// ahead (no perspective), every side of a box is a parallelogram.
class SkinView : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString skin READ skin WRITE setSkin NOTIFY changed) // files
    Q_PROPERTY(QString cape READ cape WRITE setCape NOTIFY changed)
    Q_PROPERTY(bool slim MEMBER m_slim WRITE setSlim NOTIFY changed)
    Q_PROPERTY(qreal yaw MEMBER m_yaw WRITE setYaw NOTIFY changed)     // degrees; 0 is the front
    Q_PROPERTY(qreal pitch MEMBER m_pitch WRITE setPitch NOTIFY changed) // from above
    Q_PROPERTY(bool capeOnly MEMBER m_capeOnly WRITE setCapeOnly NOTIFY changed)
public:
    explicit SkinView(QQuickItem *parent = nullptr) : QQuickPaintedItem(parent) {}
    QString skin() const { return m_skin; }
    QString cape() const { return m_cape; }
    void setSkin(const QString &f);
    void setCape(const QString &f);
    void setSlim(bool s) { if (s != m_slim) { m_slim = s; again(); } }
    void setYaw(qreal y) { if (y != m_yaw) { m_yaw = y; again(); } }
    void setPitch(qreal p) { p = qBound<qreal>(0, p, 35); if (p != m_pitch) { m_pitch = p; again(); } }
    void setCapeOnly(bool c) { if (c != m_capeOnly) { m_capeOnly = c; again(); } }
    void paint(QPainter *p) override;

    static bool usable(const QImage &skin); // 64 × 64, or 64 × 32 from before 1.8
    static QImage modern(const QImage &skin); // 64 × 64, with nothing see-through under the outer layer
    static bool looksSlim(const QImage &skin);
    static QImage draw(const QImage &skin, const QImage &cape, bool slim, qreal yaw, qreal pitch, const QSize &size, bool capeOnly = false);
signals:
    void changed();
private:
    void again() { update(); emit changed(); }
    QString m_skin, m_cape;
    QImage m_skinImage, m_capeImage;
    bool m_slim = false, m_capeOnly = false;
    qreal m_yaw = 0, m_pitch = 0;
};
