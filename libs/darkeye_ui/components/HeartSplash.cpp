#include "darkeye_ui/components/HeartSplash.h"

#include <QColor>
#include <QPainter>
#include <QPointF>
#include <QTransform>

#include <algorithm>
#include <cmath>

namespace darkeye::HeartSplash {
namespace {

constexpr qreal kDesignWidth = 26.0;
constexpr qreal kDesignHeight = 27.0;
const QPointF kDesignCenter(0.0, -1.5);

QPainterPath designHeart()
{
    QPainterPath heart;
    heart.moveTo(0, 12);
    heart.cubicTo(-2, 9, -13, 2, -13, -5);
    heart.cubicTo(-13, -13, -3, -15, 0, -8);
    heart.cubicTo(3, -15, 13, -13, 13, -5);
    heart.cubicTo(13, 2, 2, 9, 0, 12);
    return heart;
}

struct SplashParticle
{
    qreal pathPercent;
    qreal angleJitter;
    qreal distance;
    qreal radius;
    qreal delay;
    int colorIndex;
};

// Hand-tuned droplets keep the burst irregular while remaining deterministic
// across frames and platforms.
constexpr SplashParticle kSplashParticles[] = {
    {0.03, -0.10, 8.5, 1.7, 0.00, 0},
    {0.10, 0.22, 6.5, 1.1, 0.08, 1},
    {0.17, -0.18, 7.5, 1.5, 0.02, 0},
    {0.24, 0.10, 5.5, 1.0, 0.14, 2},
    {0.31, -0.24, 8.0, 1.8, 0.05, 1},
    {0.39, 0.15, 6.5, 1.2, 0.11, 0},
    {0.46, -0.12, 7.2, 1.4, 0.00, 3},
    {0.54, 0.20, 6.0, 1.0, 0.12, 1},
    {0.62, -0.16, 8.2, 1.6, 0.04, 0},
    {0.70, 0.12, 5.8, 1.1, 0.15, 2},
    {0.78, -0.22, 7.8, 1.7, 0.03, 1},
    {0.85, 0.18, 6.2, 1.2, 0.09, 0},
    {0.92, -0.08, 7.0, 1.4, 0.06, 3},
    {0.97, 0.14, 5.8, 1.0, 0.13, 1},
};

} // namespace

QPainterPath heartPath(const QRectF &bounds)
{
    const qreal scale =
        std::min(bounds.width() / kDesignWidth, bounds.height() / kDesignHeight);
    if (scale <= 0.0) return {};
    QTransform transform;
    transform.translate(bounds.center().x(), bounds.center().y());
    transform.scale(scale, scale);
    transform.translate(-kDesignCenter.x(), -kDesignCenter.y());
    return transform.map(designHeart());
}

void paint(QPainter &painter, const QRectF &heartBounds, const QRectF &clipBounds,
           qreal progress)
{
    if (progress <= 0.0 || progress >= 1.0) return;

    static const QColor colors[] = {
        QColor(0xff, 0x2a, 0x2a),
        QColor(0xff, 0x57, 0x4d),
        QColor(0xff, 0x7d, 0x7d),
        QColor(0xe6, 0x1e, 0x3c),
    };
    const QPainterPath heart = heartPath(heartBounds);
    const QPointF heartCenter = heartBounds.center();
    const QRectF safeClip = clipBounds.adjusted(1.0, 1.0, -1.0, -1.0);

    painter.save();
    painter.setPen(Qt::NoPen);
    for (const SplashParticle &particle : kSplashParticles) {
        const qreal local =
            (progress - particle.delay) / (1.0 - particle.delay);
        if (local <= 0.0) continue;
        const qreal t = qBound<qreal>(0.0, local, 1.0);
        const qreal eased = 1.0 - std::pow(1.0 - t, 3.0);

        const QPointF edge = heart.pointAtPercent(particle.pathPercent);
        QPointF radial = edge - heartCenter;
        const qreal length = std::hypot(radial.x(), radial.y());
        if (length < 0.001) continue;
        radial /= length;

        const qreal cs = std::cos(particle.angleJitter);
        const qreal sn = std::sin(particle.angleJitter);
        const QPointF direction(radial.x() * cs - radial.y() * sn,
                                radial.x() * sn + radial.y() * cs);

        const QPointF start = heartCenter + (edge - heartCenter) * 0.94;
        QPointF target = start + direction * particle.distance;
        target.setX(qBound(safeClip.left(), target.x(), safeClip.right()));
        target.setY(qBound(safeClip.top(), target.y(), safeClip.bottom()));
        const QPointF position = start + (target - start) * eased;

        const qreal fade = qBound<qreal>(0.0, (t - 0.32) / 0.68, 1.0);
        const qreal smoothFade = fade * fade * (3.0 - 2.0 * fade);
        const qreal radius = particle.radius * (1.0 - 0.45 * t);
        QColor color = colors[particle.colorIndex];
        color.setAlphaF(1.0 - smoothFade);

        painter.setBrush(color);
        painter.drawEllipse(position, radius, radius);
    }
    painter.restore();
}

} // namespace darkeye::HeartSplash
