#include <rhi/qrhi_platform.h>
#import <Metal/Metal.h>
#include <memory>

namespace darkeye::render3d {

// Every pass clears this attachment and resolves to a separate single-sample
// texture. On Apple GPUs the individual samples can stay in tile memory.
std::shared_ptr<QRhiTexture> memorylessSceneColor(QRhi *rhi, QSize size, int samples)
{
    if (rhi->backend() != QRhi::Metal || samples <= 1) return {};
    const auto *handles = static_cast<const QRhiMetalNativeHandles *>(rhi->nativeHandles());
    if (!handles) return {};
    id<MTLDevice> device = (id<MTLDevice>)handles->dev;
    if (![device supportsFamily:MTLGPUFamilyApple1] || ![device supportsTextureSampleCount:samples])
        return {};

    auto *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
        width:size.width() height:size.height() mipmapped:NO];
    desc.textureType = MTLTextureType2DMultisample;
    desc.sampleCount = samples;
    desc.usage = MTLTextureUsageRenderTarget;
    desc.storageMode = MTLStorageModeMemoryless;
    id<MTLTexture> native = [device newTextureWithDescriptor:desc];
    if (!native) return {};

    // createFrom borrows its handle. Keep the Metal allocation alive through
    // destruction of the QRhi wrapper, including on failed imports.
    auto color = std::shared_ptr<QRhiTexture>(
        rhi->newTexture(QRhiTexture::RGBA16F, size, samples, QRhiTexture::RenderTarget),
        [native](QRhiTexture *texture) { delete texture; (void)native; });
    if (!color->createFrom({quint64((__bridge void *)native), 0})) return {};
    return color;
}

} // namespace darkeye::render3d
