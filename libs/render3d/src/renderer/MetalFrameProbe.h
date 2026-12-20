#pragma once

#include <QJsonObject>
class QRhi;
class QRhiCommandBuffer;

namespace darkeye::render3d {
class RhiSceneWidget;
namespace metalProbe {
void begin(const RhiSceneWidget *widget);
void observe(const RhiSceneWidget *widget, QRhi *rhi, QRhiCommandBuffer *commands);
QJsonObject finish();
}
}
