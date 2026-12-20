#include "MetalFrameProbe.h"
#include <rhi/qrhi_platform.h>
#import <Metal/Metal.h>
#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <vector>

namespace darkeye::render3d::metalProbe {
namespace {
struct Round {
    const RhiSceneWidget *widget=nullptr;
    int submitted=0;
    quint64 peakBytes=0;
    std::mutex mutex;
    std::vector<double> times;
};
// Only the demo's GUI thread selects rounds. Each completion retains its
// original round, never a widget or the next round's counters.
thread_local std::shared_ptr<Round> active;
}

void begin(const RhiSceneWidget *widget)
{
    active=std::make_shared<Round>();
    active->widget=widget;
}

void observe(const RhiSceneWidget *widget, QRhi *rhi, QRhiCommandBuffer *commands)
{
    if(!active || active->widget!=widget || rhi->backend()!=QRhi::Metal) return;
    const auto *handles=static_cast<const QRhiMetalCommandBufferNativeHandles *>(commands->nativeHandles());
    if(!handles || !handles->commandBuffer) return;
    id<MTLCommandBuffer> buffer=(id<MTLCommandBuffer>)handles->commandBuffer;
    const auto round=active;
    ++round->submitted;
    round->peakBytes=std::max(round->peakBytes,quint64(buffer.device.currentAllocatedSize));
    [buffer addCompletedHandler:^(id<MTLCommandBuffer> completed) {
        if(completed.status!=MTLCommandBufferStatusCompleted) return;
        const double ms=(completed.GPUEndTime-completed.GPUStartTime)*1000.0;
        if(!(ms>0) || !std::isfinite(ms)) return;
        std::lock_guard lock(round->mutex);
        round->times.push_back(ms);
    }];
}

QJsonObject finish()
{
    const auto round=std::move(active);
    if(!round || !round->submitted) return {};
    // Don't stall the GPU. Record coverage so in-flight frames at the
    // boundary are visible and never counted as zero-duration frames.
    std::lock_guard lock(round->mutex);
    QJsonArray samples;
    for(double ms:round->times) samples.append(ms);
    return {{"submitted",round->submitted},{"completedMs",samples},
            {"peakDeviceAllocatedBytes",double(round->peakBytes)},
            {"source","MTLCommandBuffer GPUEndTime - GPUStartTime, MTLDevice currentAllocatedSize"}};
}
}
