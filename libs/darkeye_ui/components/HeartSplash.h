#pragma once

#include <QPainterPath>
#include <QRectF>

class QPainter;

namespace darkeye::HeartSplash {

// Heart path in the design box, mapped to the tight bounds and centered while
// preserving aspect ratio.
QPainterPath heartPath(const QRectF &bounds);

// Paints the outward splash droplets around a heart occupying heartBounds.
// Particles are clamped to clipBounds so callers can keep them inside a widget.
void paint(QPainter &painter, const QRectF &heartBounds, const QRectF &clipBounds,
           qreal progress);

} // namespace darkeye::HeartSplash
