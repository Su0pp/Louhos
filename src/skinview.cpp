#include "skinview.h"
#include <QImageReader>
#include <QPainter>
#include <QVector3D>
#include <QtMath>
#include <algorithm>

bool SkinView::usable(const QImage &s) { return s.width() == 64 && (s.height() == 64 || s.height() == 32); }

bool SkinView::looksSlim(const QImage &s)
{
    // The back of the right arm: with thin arms its last two columns aren't used.
    if (s.width() != 64 || s.height() != 64 || !s.hasAlphaChannel()) return false;
    for (int y = 20; y < 32; ++y)
        for (int x = 54; x < 56; ++x)
            if (s.pixelColor(x, y).alpha() > 0) return false;
    return true;
}

QImage SkinView::modern(const QImage &in)
{
    if (!usable(in)) return {};
    const QImage s = in.convertToFormat(QImage::Format_ARGB32);
    QImage out(64, 64, QImage::Format_ARGB32);
    out.fill(Qt::transparent);
    for (int y = 0; y < s.height(); ++y)
        for (int x = 0; x < 64; ++x) out.setPixel(x, y, s.pixel(x, y));
    if (s.height() == 32) {
        // The left arm and leg were the right ones mirrored.
        auto limb = [&out](int fx, int fy, int tx, int ty) {
            struct Part { int x, y, w, h, to; };
            for (const Part &p : { Part{ 4, 0, 4, 4, 4 }, { 8, 0, 4, 4, 8 }, { 0, 4, 4, 12, 8 }, { 4, 4, 4, 12, 4 }, { 8, 4, 4, 12, 0 }, { 12, 4, 4, 12, 12 } })
                for (int y = 0; y < p.h; ++y)
                    for (int x = 0; x < p.w; ++x) out.setPixel(tx + p.to + p.w - 1 - x, ty + p.y + y, out.pixel(fx + p.x + x, fy + p.y + y));
        };
        limb(0, 16, 16, 48);
        limb(40, 16, 32, 48);
        // A hat that's a solid block wasn't meant to be one.
        bool solid = true;
        for (int y = 0; y < 16 && solid; ++y)
            for (int x = 32; x < 64; ++x) solid &= qAlpha(out.pixel(x, y)) >= 128;
        if (solid)
            for (int y = 0; y < 16; ++y)
                for (int x = 32; x < 64; ++x) out.setPixel(x, y, 0);
    }
    for (const QRect &r : { QRect(0, 0, 32, 16), QRect(0, 16, 56, 16), QRect(16, 48, 32, 16) })
        for (int y = r.top(); y <= r.bottom(); ++y)
            for (int x = r.left(); x <= r.right(); ++x) out.setPixel(x, y, out.pixel(x, y) | 0xff000000);
    return out;
}

void SkinView::setSkin(const QString &f)
{
    if (f == m_skin) return;
    m_skin = f;
    m_skinImage = f.isEmpty() ? QImage() : modern(QImageReader(f).read());
    again();
}

void SkinView::setCape(const QString &f)
{
    if (f == m_cape) return;
    m_cape = f;
    m_capeImage = f.isEmpty() ? QImage() : QImageReader(f).read().convertToFormat(QImage::Format_ARGB32);
    again();
}

void SkinView::paint(QPainter *p)
{
    const qreal dpr = p->device()->devicePixelRatioF();
    const QSize size = (boundingRect().size() * dpr).toSize();
    if (size.isEmpty()) return;
    p->setRenderHint(QPainter::SmoothPixmapTransform);
    p->drawImage(boundingRect(), draw(m_skinImage, m_capeImage, m_slim, m_yaw, m_pitch, size, m_capeOnly));
}

namespace {
struct Box {
    QVector3D at;       // its middle; x to the viewer's right from the front, y up, z to the viewer
    float w, h, d, grow;
    int u, v;
    bool cape = false;
};
struct Side { QVector3D corner, right, down, out; QRect from; int shade; };

// The six sides without the bottom, which can't be seen from here. corner, right and down: how its picture lies on it.
QList<Side> sidesOf(const Box &b)
{
    const float x = b.w / 2 + b.grow, y = b.h / 2 + b.grow, z = b.d / 2 + b.grow;
    const int w = int(b.w), h = int(b.h), d = int(b.d), u = b.u, v = b.v;
    const QVector3D c = b.at, dn(0, -2 * y, 0);
    QList<Side> s{
        { c + QVector3D(-x, y, z), { 2 * x, 0, 0 }, dn, { 0, 0, 1 }, { u + d, v + d, w, h }, 0 },
        { c + QVector3D(x, y, -z), { -2 * x, 0, 0 }, dn, { 0, 0, -1 }, { u + 2 * d + w, v + d, w, h }, 20 },
        { c + QVector3D(-x, y, -z), { 0, 0, 2 * z }, dn, { -1, 0, 0 }, { u, v + d, d, h }, 45 },
        { c + QVector3D(x, y, z), { 0, 0, -2 * z }, dn, { 1, 0, 0 }, { u + d + w, v + d, d, h }, 45 },
        { c + QVector3D(-x, y, -z), { 2 * x, 0, 0 }, { 0, 0, 2 * z }, { 0, 1, 0 }, { u + d, v, w, d }, 0 },
    };
    if (b.cape) { // hangs with its front to the back
        std::swap(s[0].from, s[1].from);
        std::swap(s[2].from, s[3].from);
    }
    return s;
}
}

QImage SkinView::draw(const QImage &skin, const QImage &cape, bool slim, qreal yaw, qreal pitch, const QSize &size, bool capeOnly)
{
    constexpr int Finer = 2; // drawn bigger and made smaller, for smooth edges
    QImage out(size * Finer, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    const bool haveCape = cape.width() >= 64 && cape.height() >= 32 && cape.width() % 64 == 0;
    if (capeOnly ? !haveCape : skin.isNull()) return out.scaled(size);

    const int a = slim ? 3 : 4;
    QList<QPair<Box, Box>> boxes; // each with its outer layer
    auto add = [&boxes](QVector3D at, float w, float h, float d, int u, int v, int u2, int v2, float grow) {
        boxes << qMakePair(Box{ at, w, h, d, 0, u, v }, Box{ at, w, h, d, grow, u2, v2 });
    };
    if (!capeOnly) {
        add({ 0, 12, 0 }, 8, 8, 8, 0, 0, 32, 0, 0.5f);
        add({ 0, 2, 0 }, 8, 12, 4, 16, 16, 16, 32, 0.25f);
        add({ -4 - a / 2.f, 2, 0 }, float(a), 12, 4, 40, 16, 40, 32, 0.25f);
        add({ 4 + a / 2.f, 2, 0 }, float(a), 12, 4, 32, 48, 48, 48, 0.25f);
        add({ -2, -10, 0 }, 4, 12, 4, 0, 16, 0, 32, 0.25f);
        add({ 2, -10, 0 }, 4, 12, 4, 16, 48, 0, 48, 0.25f);
    }
    if (haveCape) boxes << qMakePair(Box{ capeOnly ? QVector3D(0, 0, 0) : QVector3D(0, 0, -2.8f), 10, 16, 1, 0, 0, 0, true }, Box{ {}, 0, 0, 0, 0, 0, 0 });

    const float cy = float(qCos(qDegreesToRadians(yaw))), sy = float(qSin(qDegreesToRadians(yaw))), cp = float(qCos(qDegreesToRadians(pitch))), sp = float(qSin(qDegreesToRadians(pitch)));
    auto turn = [=](const QVector3D &q) {
        const float x = q.x() * cy + q.z() * sy, z = -q.x() * sy + q.z() * cy;
        return QVector3D(x, q.y() * cp - z * sp, q.y() * sp + z * cp); // z: nearer is more
    };
    std::sort(boxes.begin(), boxes.end(), [&](const auto &l, const auto &r) { return turn(l.first.at).z() < turn(r.first.at).z(); });

    const qreal wide = capeOnly ? 11 : 19, high = capeOnly ? 17 : 35;
    const qreal scale = qMin(out.width() / wide, out.height() / high);
    const QPointF middle(out.width() / 2.0, out.height() / 2.0);
    QPainter p(&out);
    auto side = [&](const Side &s, const QImage &from, bool facing) {
        if ((turn(s.out).z() > 0.0001f) != facing) return;
        const int u = from.width() / 64;
        QImage part = from.copy(QRect(s.from.topLeft() * u, s.from.size() * u)).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        const int dark = facing ? s.shade : 70;
        if (dark) {
            QPainter q(&part);
            q.setCompositionMode(QPainter::CompositionMode_SourceAtop);
            q.fillRect(part.rect(), QColor(0, 0, 0, dark));
        }
        const QVector3D c = turn(s.corner), r = turn(s.right) / float(part.width()), d = turn(s.down) / float(part.height());
        p.setTransform(QTransform(r.x() * scale, -r.y() * scale, d.x() * scale, -d.y() * scale, middle.x() + c.x() * scale, middle.y() - c.y() * scale));
        p.drawImage(0, 0, part);
    };
    for (const auto &[inner, outer] : std::as_const(boxes)) {
        const QImage &from = inner.cape ? cape : skin;
        const QList<Side> over = outer.w > 0 ? sidesOf(outer) : QList<Side>();
        for (const Side &s : over) side(s, from, false);
        for (const Side &s : sidesOf(inner)) side(s, from, true);
        for (const Side &s : over) side(s, from, true);
    }
    p.end();
    return out.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}
