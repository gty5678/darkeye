#include "Renderer.h"

#include <QFile>
#include <QLoggingCategory>
#include <QResource>
#include <QRectF>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <set>

static void initializeShaderResources()
{
    static const bool initialized = [] { Q_INIT_RESOURCE(render3d_shaders); Q_INIT_RESOURCE(render3d_probe); return true; }();
    Q_UNUSED(initialized);
}
Q_LOGGING_CATEGORY(render3dLog, "darkeye.render3d")

namespace darkeye::render3d {
#ifdef Q_OS_MACOS
std::shared_ptr<QRhiTexture> memorylessSceneColor(QRhi *rhi, QSize size, int samples);
#endif
namespace {
constexpr quint32 uniformBytes = 96 * sizeof(float);

std::array<std::shared_ptr<const TextureData>,8> materialTextures(const Material &material)
{
    return {material.baseColorTexture,material.metallicRoughnessTexture,material.normalTexture,
        material.occlusionTexture,material.emissiveTexture,material.transmissionTexture,material.thicknessTexture,
        std::shared_ptr<const TextureData>{}};
}
std::array<const TextureData *,7> materialKey(const Material &material)
{
    return {material.baseColorTexture.get(),material.metallicRoughnessTexture.get(),material.normalTexture.get(),
        material.occlusionTexture.get(),material.emissiveTexture.get(),material.transmissionTexture.get(),material.thicknessTexture.get()};
}

bool transmissive(const Material &material)
{
    return material.shading==Material::Shading::MetallicRoughness && material.transmission>0 && material.metallic<1;
}

QShader shader(const QString &name, QString &error)
{
    QFile file(QStringLiteral(":/render3d/shaders/%1.qsb").arg(name));
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Cannot open embedded shader %1: %2").arg(file.fileName(), file.errorString());
        return {};
    }
    auto result = QShader::fromSerialized(file.readAll());
    if (!result.isValid())
        error = QStringLiteral("Invalid embedded QShader: %1").arg(file.fileName());
    return result;
}

const Material &materialOf(const RenderItem &item)
{
    static const Material fallback;
    return item.material ? *item.material : fallback;
}

QRhiSampler::AddressMode wrap(TextureData::Wrap mode)
{
    switch (mode) {
    case TextureData::Wrap::ClampToEdge: return QRhiSampler::ClampToEdge;
    case TextureData::Wrap::MirroredRepeat: return QRhiSampler::Mirror;
    default: return QRhiSampler::Repeat;
    }
}

float linearChannel(float display)
{
    return display <= 0.04045f ? display / 12.92f : std::pow((display + 0.055f) / 1.055f, 2.4f);
}

quint64 textureCost(QSize size,bool mipmapped)
{
    quint64 bytes=0;
    do {
        bytes+=quint64(size.width())*size.height()*4;
        if(!mipmapped || (size.width()==1 && size.height()==1)) break;
        size={std::max(1,size.width()/2),std::max(1,size.height()/2)};
    } while(true);
    return bytes;
}
}

Renderer::~Renderer() { release(); }

void Renderer::clearMaterialBindings()
{
    m_bindings.clear();
    m_opaqueBindings.clear();
    m_reverseBindings.clear();
}

void Renderer::invalidateGeometryBindings()
{
    m_lighting->invalidateGeometryPipelines();
    m_pipelines.clear();
    m_auxBindings.clear();
    m_auxLayout.reset();
    m_layoutBindings.reset();
    clearMaterialBindings();
}

void Renderer::clearTransmissionTargets()
{
    clearMaterialBindings();
    m_copyPipeline.reset(); m_transmissionPresentBindings.reset();
    m_transmissionTarget.reset();
    m_transmissionColor.reset();
}

bool Renderer::ensureTransmissionTargets(bool enabled, RenderStatistics &stats, QString &error)
{
    if (enabled == bool(m_transmissionTarget))
        return true;
    discardHistory();
    if (!enabled) {
        clearTransmissionTargets();
        return true;
    }
    auto color = std::unique_ptr<QRhiTexture>(m_rhi->newTexture(
        QRhiTexture::RGBA16F,m_size,1,QRhiTexture::RenderTarget));
    if(!color->create()) { error="Cannot allocate transmission color"; return false; }
    // Each pass clears and redraws the scene. Only the two resolved snapshots
    // have to alternate. The multisample attachment is never sampled directly.
    QRhiColorAttachment attachment(color.get());
    if (m_msaaColor) {
        attachment = QRhiColorAttachment(m_msaaColor.get());
        attachment.setResolveTexture(color.get());
    }
    auto target = std::unique_ptr<QRhiTextureRenderTarget>(m_rhi->newTextureRenderTarget(
        QRhiTextureRenderTargetDescription(attachment,m_depth.get()),
        QRhiTextureRenderTarget::DoNotStoreDepthStencilContents));
    target->setRenderPassDescriptor(m_scenePass.get());
    if(!target->create()) { error="Cannot create transmission framebuffer"; return false; }
    if(!m_transmissionSampler) {
        auto sampler = std::unique_ptr<QRhiSampler>(m_rhi->newSampler(QRhiSampler::Linear,
            QRhiSampler::Linear,QRhiSampler::None,QRhiSampler::ClampToEdge,QRhiSampler::ClampToEdge));
        if(!sampler->create()) { error="Cannot create transmission sampler"; return false; }
        m_transmissionSampler = std::move(sampler);
    }
    auto bindings = std::unique_ptr<QRhiShaderResourceBindings>(m_rhi->newShaderResourceBindings());
    bindings->setBindings({QRhiShaderResourceBinding::sampledTexture(0,
        QRhiShaderResourceBinding::FragmentStage,
        color.get(),m_presentSampler.get()),
        QRhiShaderResourceBinding::uniformBuffer(1,QRhiShaderResourceBinding::VertexStage|QRhiShaderResourceBinding::FragmentStage,
            m_presentUniform.get())});
    if(!bindings->create()) { error="Cannot create transmission presentation bindings"; return false; }
    const auto vert=shader(QStringLiteral("present.vert"),error),frag=shader(QStringLiteral("copylinear.frag"),error);
    if(!error.isEmpty()) return false;
    auto pipeline = std::unique_ptr<QRhiGraphicsPipeline>(m_rhi->newGraphicsPipeline());
    pipeline->setShaderStages({{QRhiShaderStage::Vertex,vert},{QRhiShaderStage::Fragment,frag}});
    pipeline->setShaderResourceBindings(m_presentBindings.get());
    pipeline->setRenderPassDescriptor(m_scenePass.get());
    pipeline->setSampleCount(m_samples);
    if(!pipeline->create()) { error="Cannot create linear composition copy pipeline"; return false; }
    clearMaterialBindings();
    m_transmissionColor = std::move(color);
    m_transmissionPresentBindings = std::move(bindings);
    m_copyPipeline = std::move(pipeline);
    m_transmissionTarget = std::move(target);
    ++stats.pipelineGenerations;
    return true;
}

void Renderer::release()
{
    discardHistory();
    clearTransmissionTargets(); m_transmissionSampler.reset();
    m_presentPipeline.reset();
    m_presentPass.reset();
    m_presentBindings.reset();
    m_presentUniform.reset();
    m_presentSampler.reset();
    m_pipelines.clear();
    m_layoutBindings.reset();
    m_auxBindings.clear();
    m_shadowFit={};
    m_lighting.reset();
    m_auxLayout.reset();
    m_uniform.reset();
    m_sceneTarget.reset();
    m_scenePass.reset();
    m_depth.reset();
    m_msaaColor.reset();
    m_color.reset();
    m_textures.clear();
    m_cold.clear();
    m_failed.clear();
    m_failures.clear();
    m_recentUploads.clear();
    m_geometry.clear();
    m_items.clear();
    m_rhi = nullptr;
    m_uniformStride = 0;
    m_uniformCapacity = 0;
    m_samples = 0;
    m_size = {};
    m_textureBudgetDirty=true;
    m_shadowFit = {};
}

bool Renderer::ensureTargets(QSize size, int samples, QString &error)
{
    if (m_sceneTarget && m_size == size && m_samples == samples)
        return true;
    discardHistory();
    if (m_transmissionTarget)
        clearTransmissionTargets();
    m_sceneTarget.reset();
    auto color = std::unique_ptr<QRhiTexture>(m_rhi->newTexture(
        QRhiTexture::RGBA16F, size, 1, QRhiTexture::RenderTarget));
    auto depth = std::unique_ptr<QRhiRenderBuffer>(m_rhi->newRenderBuffer(
        QRhiRenderBuffer::DepthStencil, size, samples));
    if (!color->create() || !depth->create()) {
        error = QStringLiteral("Failed to allocate linear scene color/depth targets");
        return false;
    }
    QRhiColorAttachment attachment(color.get());
    std::shared_ptr<QRhiTexture> msaaColor;
    bool memorylessMsaa = false;
    if (samples > 1) {
#ifdef Q_OS_MACOS
        msaaColor = memorylessSceneColor(m_rhi, size, samples);
        memorylessMsaa = bool(msaaColor);
#endif
        if (!msaaColor) {
            msaaColor.reset(m_rhi->newTexture(QRhiTexture::RGBA16F, size, samples, QRhiTexture::RenderTarget));
            if (!msaaColor->create()) {
                error = QStringLiteral("Failed to allocate scene MSAA attachment");
                return false;
            }
        }
        attachment = QRhiColorAttachment(msaaColor.get());
        attachment.setResolveTexture(color.get());
    }
    QRhiTextureRenderTargetDescription description(attachment, depth.get());
    auto framebuffer = std::unique_ptr<QRhiTextureRenderTarget>(m_rhi->newTextureRenderTarget(
        description, QRhiTextureRenderTarget::DoNotStoreDepthStencilContents));
    auto pass = std::unique_ptr<QRhiRenderPassDescriptor>(framebuffer->newCompatibleRenderPassDescriptor());
    // Render-pass compatibility alone does not guarantee the pipeline sample count matches.
    if (!m_scenePass || m_samples != samples || !m_scenePass->isCompatible(pass.get())) {
        m_pipelines.clear();
        m_scenePass = std::move(pass);
    }
    framebuffer->setRenderPassDescriptor(m_scenePass.get());
    if (!framebuffer->create()) {
        error = QStringLiteral("Failed to create linear scene render target");
        return false;
    }
    // Reuse the SRB object/layout across resize. The presentation pipeline does
    // not need to be rebuilt when only the sampled render-target size changes.
    if (!m_presentSampler) {
        m_presentSampler.reset(m_rhi->newSampler(QRhiSampler::Nearest, QRhiSampler::Nearest,
            QRhiSampler::None, QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
        if (!m_presentSampler->create()) {
            m_presentSampler.reset();
            error = QStringLiteral("Failed to create presentation sampler");
            return false;
        }
    }
    if (!m_presentBindings)
        m_presentBindings.reset(m_rhi->newShaderResourceBindings());
    if (!m_presentUniform) {
        m_presentUniform.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 32));
        if (!m_presentUniform->create()) {
            m_presentUniform.reset();
            error = QStringLiteral("Failed to create presentation uniform");
            return false;
        }
    }
    m_presentBindings->setBindings({QRhiShaderResourceBinding::sampledTexture(
        0, QRhiShaderResourceBinding::FragmentStage,
        color.get(), m_presentSampler.get()),
        QRhiShaderResourceBinding::uniformBuffer(1, QRhiShaderResourceBinding::VertexStage|QRhiShaderResourceBinding::FragmentStage,
            m_presentUniform.get())});
    if (!m_presentBindings->create()) {
        m_presentPipeline.reset();
        m_presentBindings.reset();
        error = QStringLiteral("Failed to create presentation bindings");
        return false;
    }
    m_color = std::move(color);
    m_msaaColor = std::move(msaaColor);
    m_depth = std::move(depth);
    m_sceneTarget = std::move(framebuffer);
    m_size = size;
    m_samples = samples;
    m_memorylessMsaa = memorylessMsaa;
    return true;
}

bool Renderer::ensurePresentation(QRhiRenderTarget *target, RenderStatistics &stats, QString &error)
{
    if (m_presentPipeline && m_presentPipeline->sampleCount() == target->sampleCount()
        && m_presentPass->isCompatible(target->renderPassDescriptor()))
        return true;
    m_presentPipeline.reset();
    m_presentPass.reset(target->renderPassDescriptor()->newCompatibleRenderPassDescriptor());
    auto vert = shader(QStringLiteral("present.vert"), error);
    auto frag = shader(QStringLiteral("present.frag"), error);
    if (!error.isEmpty())
        return false;
    auto pipeline = std::unique_ptr<QRhiGraphicsPipeline>(m_rhi->newGraphicsPipeline());
    pipeline->setShaderStages({{QRhiShaderStage::Vertex, vert}, {QRhiShaderStage::Fragment, frag}});
    pipeline->setShaderResourceBindings(m_presentBindings.get());
    pipeline->setRenderPassDescriptor(m_presentPass.get());
    pipeline->setSampleCount(target->sampleCount());
    if (!pipeline->create()) {
        error = QStringLiteral("Failed to create linear-to-display presentation pipeline");
        return false;
    }
    m_presentPipeline = std::move(pipeline);
    ++stats.pipelineGenerations;
    return true;
}

void Renderer::collectStreamImages(QHash<qint64,quint64> &images) const
{
    for(const auto *pool:{&m_textures,&m_cold})
        for(const auto &[source,record]:*pool)
            if(source && source->stream!=TextureData::Stream::None)
                images.insert(source->image.cacheKey(),source->image.sizeInBytes());
}

bool Renderer::resident(const TextureData *source) const
{
    // TextureData is immutable and the record owns it throughout this generation.
    auto it=m_textures.find(source);
    if(it!=m_textures.end()) return source && it->second.texture->pixelSize()==source->image.size();
    auto cold=m_cold.find(source);
    return cold!=m_cold.end() && m_clock.elapsed()-cold->second.lastUse<750
        && cold->second.texture->pixelSize()==source->image.size();
}

void Renderer::trimCold(RenderStatistics &stats)
{
    stats.textureBytes-=std::min(stats.textureBytes,stats.coldBytes);
    stats.coldBytes=0;
    for(const auto &[_,record]:m_cold) stats.coldBytes+=record.bytes;
    while(m_cold.size()>64 || stats.coldBytes>m_coldLimit) {
        auto oldest=std::min_element(m_cold.begin(),m_cold.end(),[](const auto &a,const auto &b){
            return a.second.evictionOrder<b.second.evictionOrder;
        });
        stats.coldBytes-=oldest->second.bytes;
        m_cold.erase(oldest);
    }
    stats.coldCount=int(m_cold.size());
    stats.textureBytes+=stats.coldBytes;
}

static QString failureKey(const TextureData &source)
{
    if(source.streamKey.isEmpty()) return {};
    return source.streamKey+'|'+source.streamVersion+'|'+QString::number(int(source.stream))
        +'|'+QString::number(source.image.width())+'x'+QString::number(source.image.height());
}

// Retrying prepare must never refill the submission window.
void Renderer::filterStream(QRhi *rhi,std::vector<RenderItem> &items,RenderStatistics &stats)
{
    stats.deferredTextures=0;
    streamFailed=rejected=false;
    if(!m_streamBudget) return;
    if(!m_clock.isValid()) m_clock.start();
    std::erase_if(m_cold,[&](const auto &entry){return !resident(entry.first);});
    std::erase_if(m_failed,[](const auto &entry){return entry.second.expired();});
    if(rhi!=m_rhi) { m_failures.clear(); m_failed.clear(); }
    m_grants.clear();
    QList<const TextureData *> order;
    for(const auto &item:items) {
        const auto *source=item.material ? item.material->baseColorTexture.get() : nullptr;
        if(!source || source->stream<TextureData::Stream::Cover) continue;
        const auto demand=demands.value(item.node);
        if(!m_grants.contains(source)) {
            order.append(source);
            m_grants.insert(source,demand);
        } else {
            auto &best=m_grants[source];
            if(demand.allows(*source) || (!best.allows(*source) && demand.priority<best.priority)) best=demand;
        }
    }
    std::stable_sort(order.begin(),order.end(),[&](auto a,auto b){
        return m_grants.value(a).priority<m_grants.value(b).priority;
    });
    quint64 bytes=window.bytes;
    int count=window.count;
    QSet<const TextureData *> blocked;
    for(auto source:order) {
        if(rhi==m_rhi && resident(source)) continue;
        const auto cost=quint64(source->image.sizeInBytes());
        const auto key=failureKey(*source);
        if(m_failed.contains(source) || m_failures.contains(key)) blocked.insert(source);
        else if(cost>4194304 && !m_grants.value(source).allows(*source)) {
            blocked.insert(source);
            if(!source->original && !key.isEmpty()) m_failures.insert(key);
            if(!source->original) { rejected=true; ++stats.rejectedUploads; }
        } else if(count && (count>=8 || bytes+cost>4194304)) {
            blocked.insert(source);
            ++stats.deferredTextures;
        } else { ++count; bytes+=cost; }
    }
    for(auto &item:items) {
        if(!item.material) continue;
        const auto &source=item.material->baseColorTexture;
        if(!source || !blocked.contains(source.get())) continue;
        if(!source->original && source->image.sizeInBytes()>4194304) m_failed[source.get()]=source;
        auto fallback=std::make_shared<Material>(*item.material);
        fallback->baseColorTexture.reset();
        // Never carry a packed spine onto a full face or disc.
        if(!source->streamVersion.isEmpty() && rhi==m_rhi) {
            for(const auto &old:m_items) {
                if(old.node!=item.node || !old.material) continue;
                const auto &prior=old.material->baseColorTexture;
                if(prior && prior->streamVersion==source->streamVersion && prior->source==source->source
                   && prior->bandStart==source->bandStart && prior->bandEnd==source->bandEnd
                   && resident(prior.get())) fallback->baseColorTexture=prior;
                break;
            }
        }
        item.material=std::move(fallback);
    }
}

bool Renderer::prepare(QRhi *rhi, QRhiRenderTarget *target, int sceneSamples,
                       const std::vector<RenderItem> &items, QRhiCommandBuffer *cb,
                       RenderStatistics &stats, QString &error)
{
    if (m_rhi != rhi) {
        if(m_rhi) release();
        m_rhi = rhi;
        ++stats.resourceGenerations;
        stats.backend = QString::fromLatin1(rhi->backendName());
        const auto driverInfo = rhi->driverInfo();
        stats.deviceName = QString::fromLatin1(driverInfo.deviceName);
        stats.deviceId = driverInfo.deviceId;
        stats.vendorId = driverInfo.vendorId;
        switch (driverInfo.deviceType) {
        case QRhiDriverInfo::IntegratedDevice: stats.deviceType = QStringLiteral("integrated"); break;
        case QRhiDriverInfo::DiscreteDevice: stats.deviceType = QStringLiteral("discrete"); break;
        case QRhiDriverInfo::ExternalDevice: stats.deviceType = QStringLiteral("external"); break;
        case QRhiDriverInfo::VirtualDevice: stats.deviceType = QStringLiteral("virtual"); break;
        case QRhiDriverInfo::CpuDevice: stats.deviceType = QStringLiteral("cpu"); break;
        case QRhiDriverInfo::UnknownDevice: stats.deviceType = QStringLiteral("unknown"); break;
        }
        qCInfo(render3dLog) << "QRhi generation" << stats.resourceGenerations
                           << stats.backend << "device" << driverInfo.deviceName;
    }
    initializeShaderResources();
    if(!m_lighting) m_lighting=std::make_unique<LightingResources>();
    if (m_lighting->resourcesWillChange(target->pixelSize(), m_lightingSettings, m_environment))
        invalidateGeometryBindings();
    const bool prepared=m_lighting->prepare(rhi,target->pixelSize(),m_lightingSettings,m_environment,cb,error);
    if(!m_lighting->hasLtc()) m_lightingSettings.stripLightMode=StripLightMode::LegacyStrip;
    if(!prepared) return false;
    if (!ensureTargets(target->pixelSize(), sceneSamples, error) || !ensurePresentation(target, stats, error))
        return false;
    const bool transmission = std::any_of(items.begin(), items.end(), [](const RenderItem &item) {
        return transmissive(materialOf(item));
    });
    if (!ensureTransmissionTargets(transmission, stats, error))
        return false;
    std::set<const MeshData *> activeGeometry;
    std::set<BindingKey> activeBindings;
    std::set<PipelineKey> activePipelines;
    if (items.empty() && m_uniformCapacity > 0) {
        invalidateGeometryBindings();
        m_uniform.reset();
        m_uniformCapacity=0;
        m_uniformStride=0;
    }
    std::map<const TextureData *,QSize> desiredSizes;
    quint64 resizableTextureBytes=0;
    if(!items.empty()) desiredSizes.emplace(nullptr,QSize(1,1));
    for(const auto &item:items) {
        const auto &material=materialOf(item);
        for(const auto &source:materialTextures(material))
            if(source && !desiredSizes.contains(source.get())) {
                const auto size=source->image.size();
                desiredSizes.emplace(source.get(),size);
                if(!size.isEmpty() && !source->preserveSourceResolution)
                    resizableTextureBytes+=textureCost(size,source->mipmap!=TextureData::Mipmap::None);
            }
    }
    const quint64 available=m_textureBudget-4;
    const double quality=std::min(1.0,std::sqrt(double(available)
        /double(std::max<quint64>(1,resizableTextureBytes))));
    // Reuse resident allocations as the active set changes. Restore their
    // original dimensions when there is enough spare budget to avoid churn.
    const bool restoreFullQuality=resizableTextureBytes<=available*3/4;
    for(auto &[source,size]:desiredSizes) {
        if(!source || source->preserveSourceResolution) continue;
        const auto resident=m_textures.find(source);
        if(!m_textureBudgetDirty && !restoreFullQuality && resident!=m_textures.end()
           && resident->second.sourceSize==size)
            size=resident->second.texture->pixelSize();
        else
            size={std::max(1,int(size.width()*quality)),std::max(1,int(size.height()*quality))};
    }
    const auto desiredCost=[&] {
        quint64 total=0;
        for(const auto &[source,size]:desiredSizes)
            if(!source || !source->preserveSourceResolution)
                total+=textureCost(size,source && source->mipmap!=TextureData::Mipmap::None);
        return total;
    };
    while(desiredCost()>m_textureBudget) {
        // Reclaim ordinary textures first, starting at the highest relative
        // resolution. 7/8 steps leave headroom for the next arrival.
        auto candidate=desiredSizes.end();
        double highestQuality=-1;
        quint64 largestCost=0;
        for(auto it=desiredSizes.begin();it!=desiredSizes.end();++it) {
            const auto &[source,size]=*it;
            if(!source || source->preserveSourceResolution || (size.width()<=1 && size.height()<=1)) continue;
            const auto original=source->image.size();
            const double relative=double(size.width())*size.height()
                /std::max(1.0,double(original.width())*original.height());
            const auto cost=textureCost(size,source->mipmap!=TextureData::Mipmap::None);
            if(relative<highestQuality || (relative==highestQuality && cost<=largestCost))
                continue;
            candidate=it; highestQuality=relative; largestCost=cost;
        }
        if(candidate==desiredSizes.end()) {
            error=QStringLiteral("Texture budget cannot fit one texel per active texture");
            return false;
        }
        auto &size=candidate->second;
        size={std::max(1,size.width()*7/8),std::max(1,size.height()*7/8)};
    }
    // Restore hits first. Keep streamed previews alive through allocation so
    // a failed replacement can bind the previously drawn image on retry.
    for(auto it=m_cold.begin();it!=m_cold.end();) {
        if(desiredSizes.contains(it->first)) {
            ++stats.coldHits;
            m_textures.insert(m_cold.extract(it++));
        } else ++it;
    }
    auto evict=[&](bool afterUpload) {
        for(auto it=m_textures.begin();it!=m_textures.end();) {
            if(!afterUpload && m_streamBudget && it->first && it->first->stream>=TextureData::Stream::Cover) {
                ++it;
                continue;
            }
            const auto desired=desiredSizes.find(it->first);
            if(desired==desiredSizes.end() || desired->second!=it->second.texture->pixelSize()) {
                // Scrolling changes only a few covers at a time. Preserve bindings
                // for every texture that is still resident, and release references
                // to the evicted GPU texture before destroying it.
                const auto referencesTexture=[source=it->first](const auto &entry) {
                    return std::find(entry.first.begin(),entry.first.end(),source)!=entry.first.end();
                };
                std::erase_if(m_bindings,referencesTexture);
                std::erase_if(m_opaqueBindings,referencesTexture);
                std::erase_if(m_reverseBindings,referencesTexture);
                std::erase_if(m_auxBindings,referencesTexture);
                if(m_coldLimit && !m_skipRetention && desired==desiredSizes.end() && it->first
                   && it->first->stream==TextureData::Stream::Spine && it->second.bytes<=m_coldLimit) {
                    it->second.lastUse=m_clock.elapsed();
                    it->second.evictionOrder=++m_evictionOrder;
                    m_cold.insert(m_textures.extract(it++));
                } else it=m_textures.erase(it);
            } else ++it;
        }
    };
    evict(false);
    auto *uploads = rhi->nextResourceUpdateBatch();
    const auto fail = [&](const QString &message) {
        // Commit earlier successful uploads even if a later asset failed, so
        // cache entries can never refer to buffers whose upload was discarded.
        cb->resourceUpdate(uploads);
        error = message;
        return false;
    };
    for (const auto &item : items) {
        activeGeometry.insert(item.mesh.get());
        if (!m_geometry.contains(item.mesh.get())) {
            Geometry geometry;
            geometry.source = item.mesh;
            geometry.lower=QVector3D(1e30f,1e30f,1e30f);
            geometry.upper=-geometry.lower;
            for(const auto &vertex:item.mesh->vertices)
                for(int axis=0;axis<3;++axis) {
                    geometry.lower[axis]=std::min(geometry.lower[axis],vertex.position[axis]);
                    geometry.upper[axis]=std::max(geometry.upper[axis],vertex.position[axis]);
                }
            const int vertexBytes = int(item.mesh->vertices.size() * sizeof(Vertex));
            const int indexBytes = int(item.mesh->indices.size() * sizeof(std::uint32_t));
            geometry.vertices.reset(rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, vertexBytes));
            geometry.indices.reset(rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer, indexBytes));
            if (!geometry.vertices->create() || !geometry.indices->create())
                return fail(QStringLiteral("Failed to create shared geometry buffers"));
            uploads->uploadStaticBuffer(geometry.vertices.get(), item.mesh->vertices.data());
            uploads->uploadStaticBuffer(geometry.indices.get(), item.mesh->indices.data());
            geometry.indexCount = quint32(item.mesh->indices.size());
            geometry.bytes = quint64(vertexBytes) + indexBytes;
            m_geometry.emplace(item.mesh.get(), std::move(geometry));
            ++stats.geometryUploads;
        }
        const auto &material = materialOf(item);
        activeBindings.insert(materialKey(material));
        activePipelines.emplace(material.alphaMode, material.doubleSided, item.world.determinant() < 0,transmissive(material));
        for (const auto &source : materialTextures(material)) {
            if (m_textures.contains(source.get()))
                continue;
            QImage image;
            if (source)
                image = source->image.convertToFormat(QImage::Format_RGBA8888);
            else {
                image = QImage(1, 1, QImage::Format_RGBA8888);
                image.fill(Qt::white);
            }
            if (image.isNull())
                return fail(QStringLiteral("Cannot upload an empty CPU texture"));
            const auto desired=desiredSizes.at(source.get());
            if(image.size()!=desired) image=image.scaled(desired,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
            Texture texture;
            texture.source = source;
            texture.sourceSize = source?source->image.size():QSize(1,1);
            QRhiTexture::Flags flags;
            if(source && source->srgb) flags|=QRhiTexture::sRGB;
            const bool mipmapped=source && source->mipmap!=TextureData::Mipmap::None
                && (image.width()>1 || image.height()>1);
            if(mipmapped) flags|=QRhiTexture::MipMapped|QRhiTexture::UsedWithGenerateMips;
            texture.texture.reset(rhi->newTexture(QRhiTexture::RGBA8, image.size(),1,flags));
            const auto mag = source && source->magFilter == TextureData::Filter::Nearest ? QRhiSampler::Nearest : QRhiSampler::Linear;
            const auto min = source && source->minFilter == TextureData::Filter::Nearest ? QRhiSampler::Nearest : QRhiSampler::Linear;
            const auto mip=mipmapped?(source->mipmap==TextureData::Mipmap::Nearest
                ?QRhiSampler::Nearest:QRhiSampler::Linear):QRhiSampler::None;
            texture.sampler.reset(rhi->newSampler(mag, min, mip,
                source ? wrap(source->wrapU) : QRhiSampler::Repeat,
                source ? wrap(source->wrapV) : QRhiSampler::Repeat));
            if (image.width()>rhi->resourceLimit(QRhi::TextureSizeMax)
                || image.height()>rhi->resourceLimit(QRhi::TextureSizeMax)
                || !texture.texture->create() || !texture.sampler->create()) {
                if(m_streamBudget && source && source->stream>=TextureData::Stream::Cover
                   && !m_failed.contains(source.get())) {
                    m_failed[source.get()]=source;
                    const auto failure=failureKey(*source);
                    if(!failure.isEmpty()) m_failures.insert(failure);
                    streamFailed=true;
                    return fail(QStringLiteral("Stream texture creation failed"));
                }
                return fail(QStringLiteral("Failed to create texture/sampler: %1").arg(source ? source->source : "white fallback"));
            }
            uploads->uploadTexture(texture.texture.get(), image);
            ++stats.textureUploads;
            stats.textureUploadBytes+=quint64(image.sizeInBytes());
            if(mipmapped) uploads->generateMips(texture.texture.get());
            texture.bytes = textureCost(image.size(),mipmapped);
            const auto base=quint64(image.sizeInBytes());
            stats.mipBytes+=texture.bytes-base;
            if(!source) stats.whiteBytes+=base;
            else if(source->stream==TextureData::Stream::Placeholder) stats.placeholderBytes+=base;
            else if(source->stream>=TextureData::Stream::Cover) {
                if(m_streamBudget) {
                    if(base>4194304) {
                        const auto grant=m_grants.value(source.get());
                        ++stats.oversizeUploads;
                        stats.proof={{"key",source->streamKey},{"version",grant.version},{"id",grant.id},
                            {"interaction",double(grant.interaction)},{"window",double(window.serial)},
                            {"purpose","original"},{"reason",grant.reason},{"base",double(base)},
                            {"excess",double(base-4194304)}};
                    }
                    if(!source->streamKey.isEmpty()) {
                        if(m_recentUploads.contains(source->streamKey)) stats.repeatUploadBytes+=base;
                        if(m_recentUploads.size()>=8192) m_recentUploads.clear();
                        m_recentUploads.insert(source->streamKey);
                    }
                    window.bytes+=base;
                    ++window.count;
                }
                ++stats.streamUploads;
                if(source->stream==TextureData::Stream::Spine) stats.spineBytes+=base;
                else stats.coverBytes+=base;
            }
            m_textures.emplace(source.get(), std::move(texture));
        }
    }
    cb->resourceUpdate(uploads);
    if(m_streamBudget) evict(true);
    m_skipRetention=false;
    trimCold(stats);
    // Bindings must die before the textures/buffers they reference.
    std::erase_if(m_bindings, [&](const auto &entry) { return !activeBindings.contains(entry.first); });
    std::erase_if(m_opaqueBindings, [&](const auto &entry) { return !activeBindings.contains(entry.first); });
    std::erase_if(m_reverseBindings, [&](const auto &entry) { return !activeBindings.contains(entry.first); });
    std::erase_if(m_auxBindings, [&](const auto &entry) { return !activeBindings.contains(entry.first); });
    std::erase_if(m_geometry, [&](const auto &entry) { return !activeGeometry.contains(entry.first); });
    if (!items.empty()) {
        const auto stride = quint32(rhi->ubufAligned(uniformBytes));
        if (m_uniformCapacity < items.size()) {
            quint32 capacity = 1;
            while (capacity < items.size()) capacity *= 2;
            auto uniform = std::unique_ptr<QRhiBuffer>(rhi->newBuffer(QRhiBuffer::Dynamic,
                QRhiBuffer::UniformBuffer, int(stride * capacity)));
            if (!uniform->create()) {
                error = QStringLiteral("Failed to allocate dynamic per-object uniforms");
                return false;
            }
            invalidateGeometryBindings();
            m_uniform = std::move(uniform);
            m_uniformStride = stride;
            m_uniformCapacity = capacity;
        }
        if(!m_layoutBindings) {
            auto layout=std::unique_ptr<QRhiShaderResourceBindings>(rhi->newShaderResourceBindings());
            const auto &white=m_textures.at(nullptr);
            std::vector<QRhiShaderResourceBinding> layoutEntries{
                QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0,
                    QRhiShaderResourceBinding::VertexStage|QRhiShaderResourceBinding::FragmentStage,
                    m_uniform.get(),uniformBytes),
                QRhiShaderResourceBinding::sampledTexture(1,QRhiShaderResourceBinding::FragmentStage,
                    white.texture.get(),white.sampler.get()),
                QRhiShaderResourceBinding::sampledTexture(2,QRhiShaderResourceBinding::FragmentStage,
                    white.texture.get(),white.sampler.get())};
            const auto lightingBindings=m_lighting->bindings();
            layoutEntries.insert(layoutEntries.end(),lightingBindings.begin(),lightingBindings.end());
            for(int slot=10;slot<=15;++slot)
                layoutEntries.push_back(QRhiShaderResourceBinding::sampledTexture(slot,QRhiShaderResourceBinding::FragmentStage,
                    white.texture.get(),white.sampler.get()));
            layout->setBindings(layoutEntries.begin(),layoutEntries.end());
            if(!layout->create()) { error=QStringLiteral("Failed to create persistent pipeline layout bindings"); return false; }
            m_layoutBindings=std::move(layout);
        }
        for (const auto &key : activeBindings) {
            if (m_bindings.contains(key))
                continue;
            auto bindings = std::unique_ptr<QRhiShaderResourceBindings>(rhi->newShaderResourceBindings());
            ++stats.materialBindingBuilds;
            const auto &base = m_textures.at(key[0]);
            const auto &mr = m_textures.at(key[1]);
            std::vector<QRhiShaderResourceBinding> entries{
                QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0,
                    QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage,
                    m_uniform.get(), uniformBytes),
                QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage,
                    base.texture.get(), base.sampler.get()),
                QRhiShaderResourceBinding::sampledTexture(2, QRhiShaderResourceBinding::FragmentStage,
                    mr.texture.get(), mr.sampler.get())};
            const auto lightingBindings=m_lighting->bindings();
            entries.insert(entries.end(),lightingBindings.begin(),lightingBindings.end());
            for(int i=2;i<7;++i) {
                const auto &texture=m_textures.at(key[i]);
                entries.push_back(QRhiShaderResourceBinding::sampledTexture(i<5?8+i:9+i,QRhiShaderResourceBinding::FragmentStage,
                    texture.texture.get(),texture.sampler.get()));
            }
            const auto &white=m_textures.at(nullptr);
            entries.push_back(QRhiShaderResourceBinding::sampledTexture(13,QRhiShaderResourceBinding::FragmentStage,
                white.texture.get(),white.sampler.get()));
            std::unique_ptr<QRhiShaderResourceBindings> opaque, reverse;
            if (transmission) {
                opaque.reset(rhi->newShaderResourceBindings());
                opaque->setBindings(entries.begin(),entries.end());
                if(!opaque->create()) { error="Cannot create opaque snapshot bindings"; return false; }
                entries.back()=QRhiShaderResourceBinding::sampledTexture(13,QRhiShaderResourceBinding::FragmentStage,
                    m_color.get(),m_transmissionSampler.get());
                reverse.reset(rhi->newShaderResourceBindings());
                reverse->setBindings(entries.begin(),entries.end());
                if(!reverse->create()) { error="Cannot create reverse transmission bindings"; return false; }
                entries.back()=QRhiShaderResourceBinding::sampledTexture(13,QRhiShaderResourceBinding::FragmentStage,
                    m_transmissionColor.get(),m_transmissionSampler.get());
            }
            bindings->setBindings(entries.begin(),entries.end());
            if (!bindings->create()) {
                error = QStringLiteral("Failed to create material resource bindings");
                return false;
            }
            if (transmission) {
                m_opaqueBindings.emplace(key, std::move(opaque));
                m_reverseBindings.emplace(key, std::move(reverse));
            }
            m_bindings.emplace(key, std::move(bindings));
        }
        if(!m_auxLayout) {
            auto layout = std::unique_ptr<QRhiShaderResourceBindings>(rhi->newShaderResourceBindings());
            const auto &white=m_textures.at(nullptr);
            layout->setBindings({QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0,
                QRhiShaderResourceBinding::VertexStage|QRhiShaderResourceBinding::FragmentStage,m_uniform.get(),uniformBytes),
                QRhiShaderResourceBinding::sampledTexture(1,QRhiShaderResourceBinding::FragmentStage,white.texture.get(),white.sampler.get()),
                QRhiShaderResourceBinding::uniformBuffer(7,QRhiShaderResourceBinding::VertexStage|QRhiShaderResourceBinding::FragmentStage,m_lighting->uniform())});
            if(!layout->create()) { error="Cannot create lighting geometry layout"; return false; }
            m_auxLayout = std::move(layout);
        }
        for(const auto &key:activeBindings) {
            if(m_auxBindings.contains(key)) continue;
            auto bindings=std::unique_ptr<QRhiShaderResourceBindings>(rhi->newShaderResourceBindings());
            const auto &base=m_textures.at(key[0]);
            bindings->setBindings({QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0,
                QRhiShaderResourceBinding::VertexStage|QRhiShaderResourceBinding::FragmentStage,m_uniform.get(),uniformBytes),
                QRhiShaderResourceBinding::sampledTexture(1,QRhiShaderResourceBinding::FragmentStage,base.texture.get(),base.sampler.get()),
                QRhiShaderResourceBinding::uniformBuffer(7,QRhiShaderResourceBinding::VertexStage|QRhiShaderResourceBinding::FragmentStage,m_lighting->uniform())});
            if(!bindings->create()) { error="Cannot create lighting geometry bindings"; return false; }
            m_auxBindings.emplace(key,std::move(bindings));
        }
        for (const auto &key : activePipelines) {
            if (m_pipelines.contains(key))
                continue;
            auto vert = shader(QStringLiteral("unlit.vert"), error);
            auto frag = shader(m_lighting->hasProbe()?QStringLiteral("probe.frag"):QStringLiteral("unlit.frag"), error);
            if (!error.isEmpty())
                return false;
            auto pipeline = std::unique_ptr<QRhiGraphicsPipeline>(rhi->newGraphicsPipeline());
            pipeline->setShaderStages({{QRhiShaderStage::Vertex, vert}, {QRhiShaderStage::Fragment, frag}});
            QRhiVertexInputLayout layout;
            layout.setBindings({{sizeof(Vertex)}});
            layout.setAttributes({
                {0, 0, QRhiVertexInputAttribute::Float3, offsetof(Vertex, position)},
                {0, 1, QRhiVertexInputAttribute::Float3, offsetof(Vertex, color)},
                {0, 2, QRhiVertexInputAttribute::Float3, offsetof(Vertex, normal)},
                {0, 3, QRhiVertexInputAttribute::Float2, offsetof(Vertex, uv)},
                {0, 4, QRhiVertexInputAttribute::Float4, offsetof(Vertex, tangent)}});
            pipeline->setVertexInputLayout(layout);
            pipeline->setShaderResourceBindings(m_layoutBindings.get());
            pipeline->setRenderPassDescriptor(m_scenePass.get());
            pipeline->setSampleCount(m_samples);
            pipeline->setDepthTest(true);
            pipeline->setDepthWrite(std::get<0>(key) != Material::AlphaMode::Blend && !std::get<3>(key));
            pipeline->setDepthOp(QRhiGraphicsPipeline::Less);
            pipeline->setCullMode(std::get<1>(key) ? QRhiGraphicsPipeline::None : QRhiGraphicsPipeline::Back);
            pipeline->setFrontFace(std::get<2>(key) ? QRhiGraphicsPipeline::CW : QRhiGraphicsPipeline::CCW);
            if (std::get<0>(key) == Material::AlphaMode::Blend) {
                QRhiGraphicsPipeline::TargetBlend blend;
                blend.enable = true;
                blend.srcColor = QRhiGraphicsPipeline::SrcAlpha;
                blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
                pipeline->setTargetBlends({blend});
            }
            if (!pipeline->create()) {
                error = QStringLiteral("Failed to create surface pipeline (alpha=%1, samples=%2)")
                    .arg(int(std::get<0>(key))).arg(m_samples);
                return false;
            }
            m_pipelines.emplace(key, std::move(pipeline));
            ++stats.pipelineGenerations;
            qCInfo(render3dLog) << "Surface pipeline generation" << stats.pipelineGenerations << "samples" << m_samples;
        }
    }
    if(!m_lighting->ensurePipelines(m_auxLayout.get(),m_scenePass.get(),m_samples,error)) return false;
    stats.bufferBytes = LightingResources::frameUniformFloatCount*sizeof(float) + quint64(m_uniformStride) * m_uniformCapacity;
    for (const auto &[_, geometry] : m_geometry) stats.bufferBytes += geometry.bytes;
    // Resolved RGBA16F, depth/stencil, and any device-backed multisample color.
    const int msaaBytes = m_samples > 1 && !m_memorylessMsaa ? 8 * m_samples : 0;
    stats.textureBytes = quint64(m_size.width()) * m_size.height() * (8 + 4 * m_samples + msaaBytes);
    if(m_transmissionTarget) stats.textureBytes+=quint64(m_size.width())*m_size.height()*8;
    stats.sourceTextureBytes=0;
    for (const auto &[_, texture] : m_textures) stats.sourceTextureBytes += texture.bytes;
    stats.textureBytes+=stats.sourceTextureBytes+stats.coldBytes;
    stats.probeBytes=m_lighting->probeBytes;
    stats.textureBytes+=m_lighting->textureBytes+stats.probeBytes;
    stats.geometryCount = int(m_geometry.size());
    stats.textureCount = int(m_textures.size());
    stats.visibleItems = int(items.size());
    m_textureBudgetDirty=false;
    m_items = items;
    return true;
}

bool Renderer::createHistory()
{
#ifdef DARKEYE_LIGHTING_TEST_HOOKS
    if(qEnvironmentVariableIsSet("DARKEYE_TEST_HISTORY_FAILURE")) return false;
#endif
    auto history=std::make_unique<History>();
    using Binding=QRhiShaderResourceBinding;
    const auto uniform=Binding::uniformBuffer(1,Binding::VertexStage|Binding::FragmentStage,m_presentUniform.get());
    const auto sampled=[&](int slot,QRhiTexture *texture) {
        return Binding::sampledTexture(slot,Binding::FragmentStage,texture,m_presentSampler.get());
    };
    for(auto &buffer:history->buffers) {
        buffer.color.reset(m_rhi->newTexture(QRhiTexture::RGBA16F,m_size,1,QRhiTexture::RenderTarget));
        if(!buffer.color->create()) return false;
        buffer.target.reset(m_rhi->newTextureRenderTarget({QRhiColorAttachment(buffer.color.get())}));
        buffer.pass.reset(buffer.target->newCompatibleRenderPassDescriptor());
        buffer.target->setRenderPassDescriptor(buffer.pass.get());
        if(!buffer.target->create()) return false;
    }
    QRhiTexture *sources[]={m_color.get(),m_transmissionColor.get()};
    for(int i=0;i<2;++i) {
        auto &output=history->present[i];
        output.reset(m_rhi->newShaderResourceBindings());
        output->setBindings({sampled(0,history->buffers[i].color.get()),uniform});
        if(!output->create()) return false;
        for(int j=0;j<2;++j) {
            if(!sources[j]) continue;
            auto &input=history->inputs[i][j];
            input.reset(m_rhi->newShaderResourceBindings());
            input->setBindings({sampled(0,sources[j]),uniform,sampled(2,history->buffers[1-i].color.get())});
            if(!input->create()) return false;
        }
    }
    QString error;
    const auto vert=shader(QStringLiteral("present.vert"),error);
    const auto frag=shader(QStringLiteral("accumulate.frag"),error);
    if(!error.isEmpty()) return false;
    auto &pipeline=history->pipeline;
    pipeline.reset(m_rhi->newGraphicsPipeline());
    pipeline->setShaderStages({{QRhiShaderStage::Vertex,vert},{QRhiShaderStage::Fragment,frag}});
    pipeline->setShaderResourceBindings(history->inputs[0][0].get());
    pipeline->setRenderPassDescriptor(history->buffers[0].pass.get());
    if(!pipeline->create()) return false;
    m_history=std::move(history);
    return true;
}

bool Renderer::draw(bool advance,QRhiRenderTarget *target, QRhiCommandBuffer *cb,
                    const Camera &camera, const QQuaternion &rotation,
                    const QColor &clearColor, float animationTime,
                    RenderStatistics &stats, QString &error)
{
    const auto matrices = camera.matrices(float(m_size.width()) / m_size.height(), &error);
    if (!matrices)
        return false;
    const auto &view = matrices->view;
    if(!m_history) stats.accumulationSamples=0;
    if(advance && !m_history && !createHistory()) {
        stats.accumulationReason=QStringLiteral("allocation");
        advance=false;
    }
    stats.historyBytes=m_history?quint64(m_size.width())*m_size.height()*16:0;
    stats.textureBytes+=stats.historyBytes;
    QMatrix4x4 jitter;
    if(advance) {
        const auto halton=[](int index,int base) {
            float result=0, scale=1;
            while(index) {
                scale/=base;
                result+=scale*(index%base);
                index/=base;
            }
            return result-0.5f;
        };
        const int n=++stats.accumulationSamples;
        jitter.translate(2*halton(n,2)/m_size.width(),2*halton(n,3)/m_size.height());
    }
    const auto cpuProjection = jitter*matrices->projection;
    const auto renderVp=jitter*matrices->viewProjection;
    bool inverseProjectionOk = false;
    bool inverseViewProjectionOk = false;
    const auto inverseProjection = cpuProjection.inverted(&inverseProjectionOk);
    const auto inverseViewProjection = renderVp.inverted(&inverseViewProjectionOk);
    if (!inverseProjectionOk || !inverseViewProjectionOk) {
        error = QStringLiteral("Camera matrices are not invertible");
        return false;
    }
    QMatrix4x4 root;
    root.rotate(rotation);
    const auto viewProjection = m_rhi->clipSpaceCorrMatrix() * renderVp;
    // Conservative CPU frustum rejection. Mesh bounds are computed once per
    // shared asset, not once per instance or frame. Offscreen instances retain
    // their shared geometry cache entry to avoid scroll upload churn.
    QMatrix4x4 guard;
    if(advance) guard.scale(float(m_size.width())/(m_size.width()+1),
                            float(m_size.height())/(m_size.height()+1),1);
    const auto cullVp=guard*matrices->viewProjection;
    auto visible=m_items;
    std::erase_if(visible,[&](const RenderItem &item) {
        const auto &geometry=m_geometry.at(item.mesh.get());
        const auto clipMatrix=cullVp*root*item.world;
        unsigned outside=63;
        for(int corner=0;corner<8;++corner) {
            const QVector3D point(corner&1?geometry.upper.x():geometry.lower.x(),
                corner&2?geometry.upper.y():geometry.lower.y(),
                corner&4?geometry.upper.z():geometry.lower.z());
            const auto clip=clipMatrix*QVector4D(point,1);
            unsigned mask=0;
            if(clip.x() < -clip.w()) mask|=1;
            if(clip.x() > clip.w()) mask|=2;
            if(clip.y() < -clip.w()) mask|=4;
            if(clip.y() > clip.w()) mask|=8;
            if(clip.z() < -clip.w()) mask|=16;
            if(clip.z() > clip.w()) mask|=32;
            outside&=mask;
        }
        return outside!=0;
    });
    stats.visibleItems=int(visible.size());
    std::set<NodeId> visibleNodes;
    for(const auto &item:visible) visibleNodes.insert(item.node);
    // Opaque/mask first, then transparent objects far-to-near in camera space.
    std::stable_sort(m_items.begin(), m_items.end(), [&](const RenderItem &a, const RenderItem &b) {
        const bool transparentA = materialOf(a).alphaMode == Material::AlphaMode::Blend || transmissive(materialOf(a));
        const bool transparentB = materialOf(b).alphaMode == Material::AlphaMode::Blend || transmissive(materialOf(b));
        if (transparentA != transparentB) return !transparentA;
        if (!transparentA) return false;
        const auto center=[&](const RenderItem &item) {
            const auto &geometry=m_geometry.at(item.mesh.get());
            return (view*root*item.world).map((geometry.lower+geometry.upper)*0.5f).z();
        };
        return center(a)<center(b);
    });
    auto *updates=m_rhi->nextResourceUpdateBatch();
    std::array<float,LightingResources::frameUniformFloatCount> frame{};
    QVector3D lower(1e30f,1e30f,1e30f),upper=-lower;
    for(const auto &item:m_items) {
        const auto &geometry=m_geometry.at(item.mesh.get());
        for(int corner=0;corner<8;++corner) {
            const auto point=(root*item.world).map({corner&1?geometry.upper.x():geometry.lower.x(),
                corner&2?geometry.upper.y():geometry.lower.y(),corner&4?geometry.upper.z():geometry.lower.z()});
            for(int axis=0;axis<3;++axis) { lower[axis]=std::min(lower[axis],point[axis]); upper[axis]=std::max(upper[axis],point[axis]); }
        }
    }
    if(m_items.empty()) { lower={-1,-1,-1}; upper={1,1,1}; }
    const auto center=(lower+upper)*0.5f;
    const float radius=std::max(0.1f,(upper-lower).length()*0.5f);
    auto keyLight=m_lightingSettings.keyLightDirection.normalized();
    if(m_lightingSettings.keyLightCameraRelative)
        keyLight=QQuaternion::fromEulerAngles(camera.pitch,camera.yaw,0).rotatedVector(keyLight);
    // P1-B conservative shadow range: all loaded casters/receivers (m_items)
    // are included, not only on-screen ones. Reuse the previous fit while it
    // still contains the current bounds and is not excessively larger; texel-
    // snap new fits so virtualization changes do not shimmer.
    QMatrix4x4 lightView;
    QVector3D lightLower(1e30f,1e30f,1e30f),lightUpper=-lightLower;
    float lightNear=0.001f,lightFar=1.0f,padding=0.01f,worldTexel=1e-4f,lightWidth=1.0f,lightHeight=1.0f;
    const auto projectBounds=[&](const QMatrix4x4 &view) {
        QVector3D lo(1e30f,1e30f,1e30f),hi=-lo;
        for(int corner=0;corner<8;++corner) {
            const auto p=view.map({corner&1?upper.x():lower.x(),corner&2?upper.y():lower.y(),corner&4?upper.z():lower.z()});
            for(int axis=0;axis<3;++axis) { lo[axis]=std::min(lo[axis],p[axis]); hi[axis]=std::max(hi[axis],p[axis]); }
        }
        return std::pair{lo,hi};
    };
    bool reuseFit=false;
    if(m_shadowFit.valid && m_shadowFit.lightDir==keyLight) {
        const auto [curLo,curHi]=projectBounds(m_shadowFit.lightView);
        const float pad=0.5f*std::max(0.01f,radius*0.03f);
        const float curWidth=curHi.x()-curLo.x()+2*pad;
        const float curHeight=curHi.y()-curLo.y()+2*pad;
        const bool contained=curLo.x()-pad>=m_shadowFit.lightLower.x()
            && curHi.x()+pad<=m_shadowFit.lightUpper.x()
            && curLo.y()-pad>=m_shadowFit.lightLower.y()
            && curHi.y()+pad<=m_shadowFit.lightUpper.y()
            && curLo.z()-pad>=m_shadowFit.lightLower.z()-0.001f
            && curHi.z()+pad<=m_shadowFit.lightUpper.z()+0.001f;
        const float slack=m_shadowFit.worldTexel*2.0f;
        const bool notHuge=m_shadowFit.lightWidth<=curWidth*1.75f+slack
            && m_shadowFit.lightHeight<=curHeight*1.75f+slack;
        if(contained && notHuge) {
            reuseFit=true;
            lightView=m_shadowFit.lightView;
            lightLower=m_shadowFit.lightLower;
            lightUpper=m_shadowFit.lightUpper;
            lightNear=m_shadowFit.lightNear;
            lightFar=m_shadowFit.lightFar;
            padding=m_shadowFit.padding;
            worldTexel=m_shadowFit.worldTexel;
            lightWidth=m_shadowFit.lightWidth;
            lightHeight=m_shadowFit.lightHeight;
        }
    }
    if(!reuseFit) {
        lightView.lookAt(center+keyLight*(radius+1),center,std::abs(keyLight.y())>0.99f?QVector3D(0,0,1):QVector3D(0,1,0));
        // Snap in a world-anchored light basis, independent of the AABB centre.
        lightView(0,3)=lightView(1,3)=0;
        const auto [fitLower,fitUpper]=projectBounds(lightView);
        padding=std::max(0.01f,radius*0.03f);
        lightNear=std::max(0.001f,-fitUpper.z()-padding);
        lightFar=-fitLower.z()+padding;
        lightLower=fitLower-QVector3D(padding,padding,padding);
        lightUpper=fitUpper+QVector3D(padding,padding,padding);
        float texel=std::max(lightUpper.x()-lightLower.x(),lightUpper.y()-lightLower.y())/2048.0f;
        if(!(texel>1e-7f) || !std::isfinite(texel)) texel=1e-4f;
        lightLower.setX(std::floor(lightLower.x()/texel)*texel);
        lightLower.setY(std::floor(lightLower.y()/texel)*texel);
        lightUpper.setX(std::ceil(lightUpper.x()/texel)*texel);
        lightUpper.setY(std::ceil(lightUpper.y()/texel)*texel);
        lightWidth=lightUpper.x()-lightLower.x();
        lightHeight=lightUpper.y()-lightLower.y();
        worldTexel=std::max(lightWidth,lightHeight)/2048.0f;
        m_shadowFit.valid=true;
        m_shadowFit.lightDir=keyLight;
        m_shadowFit.lightView=lightView;
        m_shadowFit.lightLower=lightLower;
        m_shadowFit.lightUpper=lightUpper;
        m_shadowFit.lightNear=lightNear;
        m_shadowFit.lightFar=lightFar;
        m_shadowFit.padding=padding;
        m_shadowFit.worldTexel=worldTexel;
        m_shadowFit.lightWidth=lightWidth;
        m_shadowFit.lightHeight=lightHeight;
    }
    QMatrix4x4 lightProjection;
    lightProjection.ortho(lightLower.x(),lightUpper.x(),lightLower.y(),lightUpper.y(),lightNear,lightFar);
    const float depthRange=std::max(0.0001f,lightFar-lightNear);
    stats.shadowLightWidth=m_lightingSettings.shadows?lightWidth:0;
    stats.shadowLightHeight=m_lightingSettings.shadows?lightHeight:0;
    stats.shadowDepthRange=m_lightingSettings.shadows?depthRange:0;
    stats.shadowWorldTexel=m_lightingSettings.shadows?worldTexel:0;
    const auto lightVp=m_rhi->clipSpaceCorrMatrix()*lightProjection*lightView;
    for(const auto &[offset,matrix]:std::array<std::pair<int,QMatrix4x4>,5>{
            std::pair{0,view},{16,cpuProjection},{32,inverseProjection},{48,inverseViewProjection},{64,lightVp}})
        std::copy_n(matrix.constData(),16,frame.begin()+offset);
    frame[80]=m_lightingSettings.imageBasedLighting && m_environment?1.0f:0;
    frame[81]=m_lightingSettings.environmentBackground && m_environment?1.0f:0;
    frame[82]=m_lightingSettings.ambientOcclusion?1.0f:0;
    frame[83]=m_lightingSettings.shadows?1.0f:0;
    frame[84]=m_lightingSettings.environmentIntensity;
    frame[85]=m_lightingSettings.environmentRotation*3.14159265359f/180;
    frame[86]=m_environment?float(m_environment->specular.size()-1):0;
    frame[87]=m_rhi->isClipDepthZeroToOne()?1.0f:0;
    frame[88]=float(m_size.width()); frame[89]=float(m_size.height());
    frame[90]=m_rhi->isYUpInFramebuffer()?1.0f:0;
    frame[91]=m_rhi->isYUpInNDC()!=m_rhi->isYUpInFramebuffer()?1.0f:0;
    frame[92]=m_lightingSettings.aoRadius; frame[93]=m_lightingSettings.aoStrength;
    frame[94]=m_lightingSettings.toneMapping?1.0f:0; frame[95]=m_lightingSettings.exposure;
    frame[96]=keyLight.x(); frame[97]=keyLight.y(); frame[98]=keyLight.z();
    frame[99]=m_lightingSettings.keyLightIntensity;
    auto stripPosition=m_lightingSettings.stripLightPosition;
    if(m_lightingSettings.stripLightFollowsCameraX)
        stripPosition.setX(stripPosition.x()+matrices->eye.x());
    frame[100]=stripPosition.x(); frame[101]=stripPosition.y(); frame[102]=stripPosition.z();
    frame[103]=m_lightingSettings.stripLightRadiance;
    frame[104]=m_lightingSettings.stripLightHalfSize.x(); frame[105]=m_lightingSettings.stripLightHalfSize.y();
    frame[106]=m_lightingSettings.keyLightClearcoat?1.0f:0.0f;
    frame[108]=float(int(m_lightingSettings.debugView));
    const bool gtao=m_lightingSettings.ambientOcclusion && m_lightingSettings.aoMode==AoMode::Gtao;
    frame[109]=(m_lightingSettings.aoDepthAwareUpsampling||gtao)?1.0f:0.0f;
    frame[110]=m_lightingSettings.shadows?worldTexel/depthRange:0.0f;
    frame[111]=m_lightingSettings.legacyShadowBias && m_lightingSettings.shadowMode!=ShadowMode::Pcss?1.0f:0.0f;
    const bool ltc=m_lightingSettings.stripLightMode==StripLightMode::Ltc;
    auto ltcCenter=m_lightingSettings.ltcLightCenter;
    if(m_lightingSettings.stripLightFollowsCameraX) ltcCenter.setX(ltcCenter.x()+matrices->eye.x());
    frame[112]=ltcCenter.x(); frame[113]=ltcCenter.y(); frame[114]=ltcCenter.z();
    frame[115]=ltc?1.0f:0.0f;
    frame[116]=m_lightingSettings.ltcLightAxisU.x(); frame[117]=m_lightingSettings.ltcLightAxisU.y();
    frame[118]=m_lightingSettings.ltcLightAxisU.z(); frame[119]=m_lightingSettings.ltcLightHalfSize.x();
    frame[120]=m_lightingSettings.ltcLightAxisV.x(); frame[121]=m_lightingSettings.ltcLightAxisV.y();
    frame[122]=m_lightingSettings.ltcLightAxisV.z(); frame[123]=m_lightingSettings.ltcLightHalfSize.y();
    frame[124]=m_lightingSettings.ltcLightRadiance.x(); frame[125]=m_lightingSettings.ltcLightRadiance.y();
    frame[126]=m_lightingSettings.ltcLightRadiance.z(); frame[127]=0.0f;
    const int shadowMode=!m_lightingSettings.shadows?0
        :(m_lightingSettings.shadowMode==ShadowMode::Pcss?2:1);
    frame[128]=float(shadowMode);
    frame[129]=lightNear; frame[130]=lightFar; frame[131]=worldTexel;
    frame[132]=m_lightingSettings.shadowLightAngularRadius*3.14159265359f/180.0f;
    frame[133]=m_lightingSettings.shadowSearchRadiusTexels;
    frame[134]=m_lightingSettings.shadowMaxPenumbraTexels; frame[135]=lightWidth/2048.0f;
    frame[136]=float(m_lightingSettings.shadowBlockerSamples);
    frame[137]=float(m_lightingSettings.shadowFilterSamples);
    frame[138]=depthRange; frame[139]=lightHeight/2048.0f;
    frame[140]=gtao?1.0f:0.0f;
    frame[141]=m_lightingSettings.aoThickness;
    frame[144]=float(m_lightingSettings.aoGtaoDirections);
    frame[145]=float(m_lightingSettings.aoGtaoSteps); frame[146]=0.0f; frame[147]=0.0f;
    if(m_lighting->hasProbe()) {
        const auto &probe=*m_lightingSettings.probe;
        for(int i=0;i<3;++i) {
            frame[148+i]=probe.center[i];
            frame[152+i]=probe.lower[i];
            frame[156+i]=probe.upper[i];
        }
        frame[151]=probe.blendDistance;
        frame[155]=float(probe.map->specular.size()-1);
    }
    updates->updateDynamicBuffer(m_lighting->uniform(),0,frame.size()*sizeof(float),frame.data());
    const bool displayClearColor = m_lightingSettings.displayClearColor
        && !(m_lightingSettings.environmentBackground && m_environment);
    const std::array<float,8> presentParams{m_rhi->isYUpInFramebuffer()?1.0f:0,
        m_lightingSettings.toneMapping?1.0f:0,m_lightingSettings.exposure,advance?1.0f/stats.accumulationSamples:0.0f,
        clearColor.redF(), clearColor.greenF(), clearColor.blueF(),
        displayClearColor ? clearColor.alphaF() : 0.0f};
    updates->updateDynamicBuffer(m_presentUniform.get(),0,32,presentParams.data());
    if (!m_items.empty()) {
        QByteArray bytes(qsizetype(m_uniformStride) * m_items.size(), char(0));
        for (std::size_t i = 0; i < m_items.size(); ++i) {
            const auto &item = m_items[i];
            const auto &material = materialOf(item);
            const auto model = root * item.world;
            const auto normal = model.inverted().transposed();
            const auto mvp = viewProjection * model;
            std::array<float, uniformBytes / sizeof(float)> uniform{};
            std::copy_n(mvp.constData(), 16, uniform.begin());
            std::copy_n(model.constData(), 16, uniform.begin() + 16);
            std::copy_n(normal.constData(), 16, uniform.begin() + 32);
            auto base = material.baseColor;
            std::copy_n(&base[0], 4, uniform.begin() + 48);
            const auto &eye = matrices->eye;
            uniform[52] = eye.x(); uniform[53] = eye.y(); uniform[54] = eye.z();
            uniform[55] = item.opacity;
            uniform[56] = material.metallic; uniform[57] = material.roughness;
            uniform[58] = material.alphaCutoff;
            uniform[59] = material.shading == Material::Shading::MetallicRoughness ? 1.0f : 0.0f;
            uniform[60] = item.mesh->vertexColorsSrgb ? 1.0f : 0.0f;
            uniform[61] = float(material.alphaMode);
            // sRGB texture views perform the decode before filtering/mipmaps.
            uniform[62] = 0.0f;
            uniform[63] = model.determinant()<0?-1.0f:1.0f;
            uniform[64] = material.normalScale; uniform[65] = material.occlusionStrength;
            uniform[66] = material.normalTexture?1.0f:0.0f; uniform[67] = item.mesh->hasTangents?1.0f:0.0f;
            uniform[68] = material.emissiveFactor.x(); uniform[69] = material.emissiveFactor.y();
            uniform[79] = material.baseColorTexture?float(std::clamp(material.baseColorTexture->maxAnisotropy,1,8)):1.0f;
            uniform[70] = material.emissiveFactor.z(); uniform[71] = material.emissiveStrength;
            uniform[72] = transmissive(material)?std::clamp(material.transmission,0.0f,1.0f):0;
            uniform[73] = material.ior;
            uniform[74] = material.thickness;
            uniform[75] = material.attenuationDistance>0?1.0f/material.attenuationDistance:0;
            uniform[76] = material.attenuationColor.x(); uniform[77] = material.attenuationColor.y();
            uniform[78] = material.attenuationColor.z();
            uniform[80] = material.sparkle.x()
                + (material.sparkle.w() > 0.5f ? 0.0f : animationTime);
            uniform[81] = material.sparkle.y();
            uniform[82] = material.sparkle.z();
            uniform[83] = material.baseColorTileAspect();
            uniform[84] = material.clearcoat;
            uniform[85] = material.clearcoatRoughness;
            uniform[86] = material.clearcoatWrinkleHeight;
            uniform[87] = std::clamp(material.diffuseFill,0.0f,1.0f);
            uniform[88] = std::clamp(material.iridescence,0.0f,1.0f);
            uniform[89] = std::clamp(material.iridescenceIor,1.0f,3.0f);
            uniform[90] = std::clamp(material.iridescenceThicknessMax,0.0f,2000.0f);
            uniform[91] = std::clamp(material.discDiffraction,0.0f,1.0f);
            uniform[92] = std::clamp(material.anisotropy,0.0f,1.0f);
            uniform[93] = material.anisotropyRotation;
            const auto *band = material.supportsPackedCover && material.alphaMode == Material::AlphaMode::Opaque
                ? material.baseColorTexture.get() : nullptr;
            uniform[94] = band ? band->bandStart : 0;
            uniform[95] = band ? band->bandEnd : 0;
            std::memcpy(bytes.data() + qsizetype(i) * m_uniformStride, uniform.data(), uniformBytes);
        }
        updates->updateDynamicBuffer(m_uniform.get(), 0, bytes);
    }
    cb->resourceUpdate(updates);
    int auxiliaryDraws=0;
    m_lighting->beforeScene(cb,[&](QRhiGraphicsPipeline *pipeline,bool cameraVisibleOnly) {
        cb->setGraphicsPipeline(pipeline);
        for(std::size_t i=0;i<m_items.size();++i) {
            const auto &item=m_items[i];
            // SSAO uses camera depth. Shadows still need offscreen casters.
            if(cameraVisibleOnly && !visibleNodes.contains(item.node)) continue;
            const auto &material=materialOf(item);
            if(transmissive(material)) continue; // no opaque shadow/AO occluder for clear plastic
            const auto &geometry=m_geometry.at(item.mesh.get());
            const QRhiCommandBuffer::DynamicOffset offset{0,quint32(i)*m_uniformStride};
            cb->setShaderResources(m_auxBindings.at(materialKey(material)).get(),1,&offset);
            const QRhiCommandBuffer::VertexInput input(geometry.vertices.get(),0);
            cb->setVertexInput(0,1,&input,geometry.indices.get(),0,QRhiCommandBuffer::IndexUInt32);
            cb->drawIndexed(geometry.indexCount); ++auxiliaryDraws;
        }
    });
    const float clearAlpha = displayClearColor ? 0.0f : clearColor.alphaF();
    const auto linearClear = QColor::fromRgbF(linearChannel(float(clearColor.redF())) * clearAlpha,
        linearChannel(float(clearColor.greenF())) * clearAlpha,
        linearChannel(float(clearColor.blueF())) * clearAlpha, clearAlpha);
    stats.transmissionPasses=0;
    stats.transmissionFallbackItems=0;
    int sceneDraws=0;
    const auto drawItem=[&](std::size_t i,const auto &bindings) {
        const auto &item=m_items[i];
        const auto &material=materialOf(item);
        const auto &geometry=m_geometry.at(item.mesh.get());
        cb->setGraphicsPipeline(m_pipelines.at({material.alphaMode,material.doubleSided,
            item.world.determinant()<0,transmissive(material)}).get());
        const QRhiCommandBuffer::DynamicOffset offset{0,quint32(i)*m_uniformStride};
        cb->setShaderResources(bindings.at(materialKey(material)).get(),1,&offset);
        const QRhiCommandBuffer::VertexInput input(geometry.vertices.get(),0);
        cb->setVertexInput(0,1,&input,geometry.indices.get(),0,QRhiCommandBuffer::IndexUInt32);
        cb->drawIndexed(geometry.indexCount); ++sceneDraws;
    };
    const auto beginScene=[&](QRhiRenderTarget *sceneTarget) {
        cb->beginPass(sceneTarget,linearClear,{1.0f,0});
        cb->setViewport({0,0,float(m_size.width()),float(m_size.height())});
    };
    bool latestInScene=true;
    if(!m_transmissionTarget) {
        beginScene(m_sceneTarget.get()); m_lighting->background(cb);
        for(std::size_t i=0;i<m_items.size();++i)
            if(visibleNodes.contains(m_items[i].node)) drawItem(i,m_bindings);
        cb->endPass();
    } else {
        // The snapshot for a batch must contain every earlier overlapping surface.
        // Disjoint screen footprints can share a batch. Bounded passes avoid an
        // unbounded number of full-screen copies for a large shelf.
        std::vector<std::size_t> opaque;
        std::vector<std::vector<std::size_t>> batches;
        std::vector<QRectF> written;
        const QRectF viewport(0,0,m_size.width(),m_size.height());
        const auto bounds=[&](const RenderItem &item,float padding) {
            const auto &geometry=m_geometry.at(item.mesh.get());
            const auto model=root*item.world;
            const float scale=std::max({model.column(0).toVector3D().length(),
                model.column(1).toVector3D().length(),model.column(2).toVector3D().length()});
            const QVector3D expansion(padding*scale,padding*scale,padding*scale);
            QVector3D low(1e30f,1e30f,1e30f),high=-low;
            for(int corner=0;corner<8;++corner) {
                const auto point=model.map({corner&1?geometry.upper.x():geometry.lower.x(),
                    corner&2?geometry.upper.y():geometry.lower.y(),corner&4?geometry.upper.z():geometry.lower.z()});
                for(int axis=0;axis<3;++axis) { low[axis]=std::min(low[axis],point[axis]); high[axis]=std::max(high[axis],point[axis]); }
            }
            low-=expansion; high+=expansion;
            float left=1e30f,top=1e30f,right=-left,bottom=-top;
            for(int corner=0;corner<8;++corner) {
                const auto clip=cpuProjection*view*QVector4D(corner&1?high.x():low.x(),corner&2?high.y():low.y(),corner&4?high.z():low.z(),1);
                if(clip.w()<=camera.nearPlane) return viewport;
                const float x=(clip.x()/clip.w()*0.5f+0.5f)*m_size.width();
                const float y=(0.5f-clip.y()/clip.w()*0.5f)*m_size.height();
                left=std::min(left,x); right=std::max(right,x); top=std::min(top,y); bottom=std::max(bottom,y);
            }
            return QRectF(QPointF(left,top),QPointF(right,bottom)).intersected(viewport);
        };
        const int limit=std::clamp(m_lightingSettings.transmissionPassLimit,1,16);
        for(std::size_t i=0;i<m_items.size();++i) {
            const auto &item=m_items[i];
            if(!visibleNodes.contains(item.node)) continue;
            const auto &material=materialOf(item);
            if(!transmissive(material) && material.alphaMode!=Material::AlphaMode::Blend) { opaque.push_back(i); continue; }
            if(batches.empty()) batches.emplace_back();
            const auto drawn=bounds(item,0).adjusted(-1,-1,1,1);
            const float roughness=std::clamp(material.roughness,0.045f,1.0f);
            const float ior=material.ior==0?10000.0f:std::max(1.0f,material.ior);
            const float samplingRadius=1+12*roughness*roughness*std::clamp(ior-1,0.0f,1.0f);
            const auto sampled=bounds(item,std::max(0.0f,material.thickness)).adjusted(-samplingRadius,-samplingRadius,samplingRadius,samplingRadius);
            if(transmissive(material) && std::any_of(written.begin(),written.end(),[&](const QRectF &rect) { return sampled.intersects(rect); })) {
                batches.emplace_back(); written.clear();
            }
            batches.back().push_back(i); written.push_back(drawn);
        }
        if(int(batches.size())>limit) {
            // Spend the available passes on the nearest layers (e.g. the focused
            // DVD), rather than exhausting them on distant shelf surfaces.
            const auto mergedCount=batches.size()-std::size_t(limit)+1;
            for(std::size_t group=1;group<mergedCount;++group) {
                for(const auto i:batches[group])
                    if(transmissive(materialOf(m_items[i]))) ++stats.transmissionFallbackItems;
                batches.front().insert(batches.front().end(),batches[group].begin(),batches[group].end());
            }
            batches.erase(batches.begin()+1,batches.begin()+qsizetype(mergedCount));
        }
        beginScene(m_sceneTarget.get()); m_lighting->background(cb);
        for(const auto i:opaque) drawItem(i,m_opaqueBindings);
        cb->endPass();
        for(const auto &batch:batches) {
            auto *destination=latestInScene?m_transmissionTarget.get():m_sceneTarget.get();
            beginScene(destination);
            // Rebuild opaque depth instead of relying on non-portable preservation
            // of MSAA color and renderbuffer depth across render passes.
            for(const auto i:opaque) drawItem(i,m_opaqueBindings);
            cb->setGraphicsPipeline(m_copyPipeline.get());
            cb->setShaderResources(latestInScene?m_presentBindings.get():m_transmissionPresentBindings.get());
            cb->draw(3); ++sceneDraws;
            for(const auto i:batch) drawItem(i,latestInScene?m_reverseBindings:m_bindings);
            cb->endPass(); latestInScene=!latestInScene;
            ++stats.transmissionPasses;
        }
    }
    auto *display=latestInScene?m_presentBindings.get():m_transmissionPresentBindings.get();
    if(stats.accumulationSamples) {
        const int index=stats.accumulationSamples%2;
        if(advance) {
            cb->beginPass(m_history->buffers[index].target.get(),Qt::transparent,{1.0f,0});
            cb->setGraphicsPipeline(m_history->pipeline.get());
            cb->setViewport({0,0,float(m_size.width()),float(m_size.height())});
            cb->setShaderResources(m_history->inputs[index][latestInScene?0:1].get());
            cb->draw(3);
            cb->endPass();
            ++auxiliaryDraws;
        }
        display=m_history->present[index].get();
    }
    cb->beginPass(target,Qt::black,{1.0f,0});
    cb->setGraphicsPipeline(m_presentPipeline.get());
    cb->setViewport({0,0,float(m_size.width()),float(m_size.height())});
    cb->setShaderResources(display);
    cb->draw(3); cb->endPass();
    stats.drawCalls=sceneDraws+1+auxiliaryDraws+m_lighting->drawCalls;
    return true;
}
} // namespace darkeye::render3d
