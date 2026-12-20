#include "LightingResources.h"
#include "render3d/Mesh.h"
#include "LtcLut.h"
#include <QFile>
#include <QFloat16>
#include <algorithm>
#include <cstring>

namespace darkeye::render3d {
namespace {
QShader loadShader(const char *name,QString &error)
{
    QFile file(QStringLiteral(":/render3d/shaders/%1.qsb").arg(QLatin1String(name)));
    if(!file.open(QIODevice::ReadOnly)) { error="Cannot load lighting shader "+file.fileName(); return {}; }
    const auto result=QShader::fromSerialized(file.readAll());
    if(!result.isValid()) error="Invalid lighting shader "+file.fileName();
    return result;
}
QRhiVertexInputLayout meshLayout()
{
    QRhiVertexInputLayout layout;
    layout.setBindings({{sizeof(Vertex)}});
    layout.setAttributes({{0,0,QRhiVertexInputAttribute::Float3,offsetof(Vertex,position)},
        {0,1,QRhiVertexInputAttribute::Float3,offsetof(Vertex,color)},
        {0,2,QRhiVertexInputAttribute::Float3,offsetof(Vertex,normal)},
        {0,3,QRhiVertexInputAttribute::Float2,offsetof(Vertex,uv)}});
    return layout;
}
}
LightingResources::~LightingResources()
{
    m_shadowPipeline.reset(); m_depthPipeline.reset(); m_aoPipeline.reset(); m_gtaoPipeline.reset(); m_aoBilateralPipeline.reset(); m_backgroundPipeline.reset();
    m_backgroundPass.reset(); m_aoBindings.reset(); m_gtaoBindings.reset(); m_aoBilateralBindings.reset(); m_backgroundBindings.reset();
}
bool LightingResources::resourcesWillChange(QSize size,const LightingSettings &settings,
    const std::shared_ptr<const EnvironmentMap> &environment) const
{
    return !m_initialized || (settings.stripLightMode==StripLightMode::Ltc && !m_ltcLut)
        || settings.probe!=m_settings.probe || environment!=m_environment || settings.shadows!=m_settings.shadows
        || settings.ambientOcclusion!=m_settings.ambientOcclusion
        || (settings.ambientOcclusion && size!=m_size)
        || (settings.ambientOcclusion && settings.aoMode!=m_settings.aoMode)
        || (settings.ambientOcclusion && settings.aoMode==AoMode::Legacy
            && settings.aoDepthAwareUpsampling!=m_settings.aoDepthAwareUpsampling);
}
bool LightingResources::makeTarget(Target &target,QSize size,QRhiTexture::Format format,bool depth,QString &error)
{
    target.color.reset(m_rhi->newTexture(format,size,1,QRhiTexture::RenderTarget));
    if(!target.color->create()) { error="Cannot create lighting color target"; return false; }
    if(depth) {
        target.depth.reset(m_rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil,size,1));
        if(!target.depth->create()) { error="Cannot create lighting depth target"; return false; }
    }
    target.target.reset(m_rhi->newTextureRenderTarget(
        QRhiTextureRenderTargetDescription(QRhiColorAttachment(target.color.get()),target.depth.get())));
    target.pass.reset(target.target->newCompatibleRenderPassDescriptor());
    target.target->setRenderPassDescriptor(target.pass.get());
    if(!target.target->create()) { error="Cannot create lighting framebuffer"; return false; }
    return true;
}
bool LightingResources::makeTexture(std::unique_ptr<QRhiTexture> &texture,const std::vector<QImage> &images,
                                    QRhiResourceUpdateBatch *updates,QString &error)
{
    if(images.empty() || images.front().isNull()) { error="Empty environment image"; return false; }
    texture.reset(m_rhi->newTexture(QRhiTexture::RGBA16F,images.front().size(),1,
        images.size()>1?QRhiTexture::MipMapped:QRhiTexture::Flags{}));
    if(!texture->create()) { error="Cannot create HDR environment texture"; return false; }
    QRhiTextureUploadDescription upload;
    std::vector<QRhiTextureUploadEntry> entries;
    for(std::size_t mip=0;mip<images.size();++mip) {
        // Already-half-float sources (the LTC LUT) are uploaded verbatim;
        // converting from RGBA32FPx4 through Qt's conversion is not reliable.
        const auto image=images[mip].format()==QImage::Format_RGBA16FPx4
            ? images[mip] : images[mip].convertToFormat(QImage::Format_RGBA16FPx4);
        const QByteArray bytes(reinterpret_cast<const char *>(image.constBits()),image.sizeInBytes());
        entries.emplace_back(0,int(mip),QRhiTextureSubresourceUploadDescription(bytes));
    }
    upload.setEntries(entries.begin(),entries.end());
    updates->uploadTexture(texture.get(),upload);
    return true;
}
bool LightingResources::prepare(QRhi *rhi,QSize size,const LightingSettings &settings,
    std::shared_ptr<const EnvironmentMap> environment,QRhiCommandBuffer *cb,QString &error)
{
    m_failure=Failure::None;
    m_rhi=rhi;
    bool changed=false;
    if(!m_initialized) {
        m_uniform.reset(rhi->newBuffer(QRhiBuffer::Dynamic,QRhiBuffer::UniformBuffer,frameUniformFloatCount*sizeof(float)));
        if(!m_uniform->create()) { error="Cannot create lighting frame uniform"; return false; }
        const auto sampler=[&](std::unique_ptr<QRhiSampler> &out,QRhiSampler::Filter filter,
                               QRhiSampler::Filter mip,QRhiSampler::AddressMode u) {
            out.reset(rhi->newSampler(filter,filter,mip,u,QRhiSampler::ClampToEdge));
            return out->create();
        };
        if(!sampler(m_linear,QRhiSampler::Linear,QRhiSampler::None,QRhiSampler::ClampToEdge)
            || !sampler(m_environmentSampler,QRhiSampler::Linear,QRhiSampler::None,QRhiSampler::Repeat)
            || !sampler(m_mipSampler,QRhiSampler::Linear,QRhiSampler::Linear,QRhiSampler::Repeat)
            || !sampler(m_nearest,QRhiSampler::Nearest,QRhiSampler::None,QRhiSampler::ClampToEdge)) {
            error="Cannot create lighting samplers"; return false;
        }
        auto *updates=rhi->nextResourceUpdateBatch();
        QImage white(1,1,QImage::Format_RGBA32FPx4); white.fill(Qt::white);
        const bool success=makeTexture(m_white,{white},updates,error);
        cb->resourceUpdate(updates);
        if(!success) return false;
        m_initialized=true;
        changed=true;
    }
    // Only an explicit selection requests a missing table. Renderer latches
    // legacy on failure, so subsequent frames do not repeat allocation.
    if(settings.stripLightMode==StripLightMode::Ltc && !m_ltcLut) {
        auto *updates=rhi->nextResourceUpdateBatch();
        // P1-A LTC LUT: 64x128 RGBA16F. Rows 0..63 hold the inverse matrix
        // terms, rows 64..127 hold Fresnel scale/bias and magnitude.
        QImage lut(64,128,QImage::Format_RGBA16FPx4);
        if(!lut.isNull()) lut.fill(Qt::transparent);
        const auto half=[](float value) {
            const qfloat16 converted(value);
            quint16 bits=0;
            std::memcpy(&bits,&converted,sizeof(bits));
            return bits;
        };
        for(int y=0;!lut.isNull() && y<64;++y) for(int x=0;x<64;++x) {
            const auto &e=ltcLut[x+y*64];
            auto *row0=reinterpret_cast<quint16 *>(lut.scanLine(y))+4*x;
            row0[0]=half(e.m00); row0[1]=half(e.m20); row0[2]=half(e.m02); row0[3]=half(e.m22);
            auto *row1=reinterpret_cast<quint16 *>(lut.scanLine(64+y))+4*x;
            row1[0]=half(e.fresnelScale); row1[1]=half(e.fresnelBias);
            row1[2]=half(e.magnitude); row1[3]=half(e.fresnelAvg);
        }
        QString lutError;
#ifdef DARKEYE_LIGHTING_TEST_HOOKS
        if(qEnvironmentVariableIsSet("DARKEYE_TEST_LTC_FAILURE")) lut=QImage();
#endif
        if(!makeTexture(m_ltcLut,{lut},updates,lutError)) {
            m_ltcLut.reset();
            qWarning() << "LTC disabled, using legacy strip:" << lutError;
        }
        cb->resourceUpdate(updates);
        changed=true;
    }
    if(settings.probe!=m_settings.probe) {
        m_probe.reset();
        probeBytes=0;
        if(settings.probe && settings.probe->valid() && rhi->isTextureFormatSupported(QRhiTexture::RGBA16F)) {
            auto *updates=rhi->nextResourceUpdateBatch();
            QString reason;
            const auto &levels=settings.probe->map->specular;
            if(makeTexture(m_probe,levels,updates,reason)) {
                cb->resourceUpdate(updates);
                for(const auto &image:levels) probeBytes+=quint64(image.width())*image.height()*8;
            } else {
                updates->release();
                m_probe.reset();
                qWarning()<<"Local reflection disabled"<<reason;
            }
        }
        changed=true;
    }
    if(environment!=m_environment) {
        std::unique_ptr<QRhiTexture> radiance, diffuse, specular, brdf;
        if (environment) {
            auto *updates = rhi->nextResourceUpdateBatch();
            if (!makeTexture(radiance, {environment->radiance}, updates, error)
                || !makeTexture(diffuse, {environment->irradiance}, updates, error)
                || !makeTexture(specular, environment->specular, updates, error)
                || !makeTexture(brdf, {environment->brdf}, updates, error)) {
                updates->release();
                return false;
            }
            cb->resourceUpdate(updates);
        }
        m_backgroundPipeline.reset();
        m_backgroundBindings.reset();
        m_radiance = std::move(radiance);
        m_diffuse = std::move(diffuse);
        m_specular = std::move(specular);
        m_brdf = std::move(brdf);
        m_environment = std::move(environment);
        changed = true;
    }
    const bool shadowsChanged = settings.shadows != m_settings.shadows;
    const bool aoChanged = settings.ambientOcclusion != m_settings.ambientOcclusion
        || (settings.ambientOcclusion && size != m_size)
        || (settings.ambientOcclusion && settings.aoMode != m_settings.aoMode)
        || (settings.ambientOcclusion && settings.aoMode == AoMode::Legacy
            && settings.aoDepthAwareUpsampling != m_settings.aoDepthAwareUpsampling);
    if (shadowsChanged || aoChanged) {
        Target shadow, normalDepth, ao, gtao;
        if(shadowsChanged && settings.shadows) {
            m_failure=Failure::Shadow;
#ifdef DARKEYE_LIGHTING_TEST_HOOKS
            if(qEnvironmentVariableIsSet("DARKEYE_TEST_SHADOW_FAILURE")) {
                error="Injected shadow target failure";
                return false;
            }
#endif
            if(!makeTarget(shadow,{2048,2048},QRhiTexture::R32F,true,error)) return false;
        }
        if (aoChanged && settings.ambientOcclusion) {
            m_failure=Failure::AmbientOcclusion;
            QSize half(std::max(1,size.width()/2),std::max(1,size.height()/2));
            if(half.width()>960 || half.height()>960) half=half.scaled(960,960,Qt::KeepAspectRatio);
            if(settings.aoMode==AoMode::Gtao) {
#ifdef DARKEYE_LIGHTING_TEST_HOOKS
                if(qEnvironmentVariableIsSet("DARKEYE_TEST_GTAO_FULL_SIZE")) half=size;
#endif
                // GTAO: normalDepth + raw GTAO target + bilateral-denoised AO,
                // all half resolution RGBA16F (AO packs depth/normal for the
                // edge-aware full-resolution reconstruction in unlit.frag).
                if(!makeTarget(normalDepth,half,QRhiTexture::RGBA16F,true,error)
                    || !makeTarget(gtao,half,QRhiTexture::RGBA16F,false,error)
                    || !makeTarget(ao,half,QRhiTexture::RGBA16F,false,error)) return false;
            } else {
                // Legacy AO only reads .r, so keep its historical RGBA8 target;
                // the opt-in bilateral path needs RGBA16F for depth/normal packing.
                const auto aoFormat = settings.aoDepthAwareUpsampling
                    ? QRhiTexture::RGBA16F : QRhiTexture::RGBA8;
                if(!makeTarget(normalDepth,half,QRhiTexture::RGBA16F,true,error)
                    || !makeTarget(ao,half,aoFormat,false,error)) return false;
            }
        }
        m_failure=Failure::None;
        m_shadowPipeline.reset(); m_depthPipeline.reset(); m_aoPipeline.reset(); m_aoBindings.reset();
        m_gtaoPipeline.reset(); m_gtaoBindings.reset(); m_aoBilateralPipeline.reset(); m_aoBilateralBindings.reset();
        if (shadowsChanged) {
            m_shadow.clear();
            m_shadow = std::move(shadow);
        }
        if (aoChanged) {
            m_normalDepth.clear();
            m_gtao.clear();
            m_ao.clear();
            m_normalDepth = std::move(normalDepth);
            m_gtao = std::move(gtao);
            m_ao = std::move(ao);
        }
        changed = true;
    }
    m_size=size; m_settings=settings;
    if(changed) { ++revision; m_pipelinesDirty=true; }
    textureBytes=8;
    if(m_ltcLut) textureBytes+=quint64(m_ltcLut->pixelSize().width())*m_ltcLut->pixelSize().height()*8;
    for(const auto *texture:{m_radiance.get(),m_diffuse.get(),m_brdf.get()})
        if(texture) textureBytes+=quint64(texture->pixelSize().width())*texture->pixelSize().height()*8;
    if(m_specular) for(const auto &image:m_environment->specular) textureBytes+=quint64(image.width())*image.height()*8;
    if(m_shadow.color) textureBytes+=quint64(2048)*2048*8;
    // RGBA16F = 8 bytes/texel; legacy RGBA8 AO target = 4 bytes/texel.
    if(m_normalDepth.color) textureBytes+=quint64(m_normalDepth.color->pixelSize().width())*m_normalDepth.color->pixelSize().height()*8;
    if(m_gtao.color) textureBytes+=quint64(m_gtao.color->pixelSize().width())*m_gtao.color->pixelSize().height()*8;
    if(m_ao.color) {
        const quint64 aoBytesPerTexel=(m_settings.aoMode==AoMode::Gtao || m_settings.aoDepthAwareUpsampling)?8:4;
        textureBytes+=quint64(m_ao.color->pixelSize().width())*m_ao.color->pixelSize().height()*aoBytesPerTexel;
    }
    return true;
}
std::vector<QRhiShaderResourceBinding> LightingResources::bindings() const
{
    const auto frag=QRhiShaderResourceBinding::FragmentStage;
    const auto texture=[&](int slot,QRhiTexture *image,QRhiSampler *sampler) {
        return QRhiShaderResourceBinding::sampledTexture(slot,frag,image?image:m_white.get(),sampler);
    };
    std::vector<QRhiShaderResourceBinding> result{texture(3,m_diffuse.get(),m_environmentSampler.get()),
        texture(4,m_specular.get(),m_specular?m_mipSampler.get():m_linear.get()),
        texture(5,m_brdf.get(),m_linear.get()),texture(6,m_shadow.color.get(),m_nearest.get()),
        QRhiShaderResourceBinding::uniformBuffer(7,QRhiShaderResourceBinding::VertexStage|frag,m_uniform.get()),
        texture(8,m_ao.color.get(),m_linear.get()),texture(9,m_ltcLut.get(),m_nearest.get())};
    if(m_probe) result.push_back(texture(16,m_probe.get(),m_mipSampler.get()));
    return result;
}
bool LightingResources::ensurePipelines(QRhiShaderResourceBindings *geometryLayout,
    QRhiRenderPassDescriptor *scenePass,int samples,QString &error)
{
    if(m_pipelinesDirty) {
        m_shadowPipeline.reset(); m_depthPipeline.reset(); m_aoPipeline.reset();
        m_aoBindings.reset(); m_gtaoPipeline.reset(); m_gtaoBindings.reset();
        m_aoBilateralPipeline.reset(); m_aoBilateralBindings.reset();
        m_backgroundPipeline.reset(); m_backgroundBindings.reset();
        m_pipelinesDirty=false;
    }
    const auto geometryPipeline=[&](std::unique_ptr<QRhiGraphicsPipeline> &pipeline,Target &target,const char *vert,const char *frag) {
        if(pipeline || !target.target || !geometryLayout) return true;
        auto vs=loadShader(vert,error),fs=loadShader(frag,error);
        if(!error.isEmpty()) return false;
        pipeline.reset(m_rhi->newGraphicsPipeline());
        pipeline->setShaderStages({{QRhiShaderStage::Vertex,vs},{QRhiShaderStage::Fragment,fs}});
        pipeline->setVertexInputLayout(meshLayout());
        pipeline->setShaderResourceBindings(geometryLayout);
        pipeline->setRenderPassDescriptor(target.pass.get());
        pipeline->setDepthTest(true); pipeline->setDepthWrite(true);
        pipeline->setDepthOp(QRhiGraphicsPipeline::Less); pipeline->setCullMode(QRhiGraphicsPipeline::None);
        if(!pipeline->create()) { pipeline.reset(); error="Cannot create geometry lighting pipeline"; return false; }
        return true;
    };
    m_failure=Failure::Shadow;
    if(!geometryPipeline(m_shadowPipeline,m_shadow,"shadow.vert","shadow.frag")) return false;
    m_failure=Failure::AmbientOcclusion;
    if(!geometryPipeline(m_depthPipeline,m_normalDepth,"depthnormal.vert","depthnormal.frag")) return false;
    const auto fullscreen=[&](std::unique_ptr<QRhiGraphicsPipeline> &pipeline,QRhiShaderResourceBindings *bindings,
                              QRhiRenderPassDescriptor *pass,int count,const char *frag) {
        auto vs=loadShader("lightingfullscreen.vert",error),fs=loadShader(frag,error);
        if(!error.isEmpty()) return false;
        pipeline.reset(m_rhi->newGraphicsPipeline());
        pipeline->setShaderStages({{QRhiShaderStage::Vertex,vs},{QRhiShaderStage::Fragment,fs}});
        pipeline->setShaderResourceBindings(bindings); pipeline->setRenderPassDescriptor(pass);
        pipeline->setSampleCount(count);
        if(!pipeline->create()) { pipeline.reset(); error="Cannot create fullscreen lighting pipeline"; return false; }
        return true;
    };
    if(m_ao.target && m_settings.aoMode==AoMode::Legacy && !m_aoPipeline) {
        m_aoBindings.reset(m_rhi->newShaderResourceBindings());
        m_aoBindings->setBindings({QRhiShaderResourceBinding::sampledTexture(0,QRhiShaderResourceBinding::FragmentStage,
            m_normalDepth.color.get(),m_nearest.get()),
            QRhiShaderResourceBinding::uniformBuffer(7,QRhiShaderResourceBinding::VertexStage|QRhiShaderResourceBinding::FragmentStage,m_uniform.get())});
        if(!m_aoBindings->create()) { error="Cannot create SSAO bindings"; return false; }
        if(!fullscreen(m_aoPipeline,m_aoBindings.get(),m_ao.pass.get(),1,"ssao.frag")) return false;
    }
    if(m_gtao.target && m_settings.aoMode==AoMode::Gtao && !m_gtaoPipeline) {
#ifdef DARKEYE_LIGHTING_TEST_HOOKS
        if(qEnvironmentVariableIsSet("DARKEYE_TEST_GTAO_FAILURE")) {
            error="Injected GTAO pipeline failure";
            return false;
        }
#endif
        m_gtaoBindings.reset(m_rhi->newShaderResourceBindings());
        m_gtaoBindings->setBindings({QRhiShaderResourceBinding::sampledTexture(0,QRhiShaderResourceBinding::FragmentStage,
            m_normalDepth.color.get(),m_nearest.get()),
            QRhiShaderResourceBinding::uniformBuffer(7,QRhiShaderResourceBinding::VertexStage|QRhiShaderResourceBinding::FragmentStage,m_uniform.get())});
        if(!m_gtaoBindings->create()) { error="Cannot create GTAO bindings"; return false; }
        if(!fullscreen(m_gtaoPipeline,m_gtaoBindings.get(),m_gtao.pass.get(),1,"gtao.frag")) return false;
    }
    if(m_ao.target && m_settings.aoMode==AoMode::Gtao && !m_aoBilateralPipeline) {
        m_aoBilateralBindings.reset(m_rhi->newShaderResourceBindings());
        m_aoBilateralBindings->setBindings({QRhiShaderResourceBinding::sampledTexture(0,QRhiShaderResourceBinding::FragmentStage,
            m_gtao.color.get(),m_nearest.get()),
            QRhiShaderResourceBinding::uniformBuffer(7,QRhiShaderResourceBinding::VertexStage|QRhiShaderResourceBinding::FragmentStage,m_uniform.get())});
        if(!m_aoBilateralBindings->create()) { error="Cannot create AO bilateral bindings"; return false; }
        if(!fullscreen(m_aoBilateralPipeline,m_aoBilateralBindings.get(),m_ao.pass.get(),1,"ao_bilateral.frag")) return false;
    }
    m_failure=Failure::None;
    if(!m_backgroundPipeline || !m_backgroundPass->isCompatible(scenePass) || m_backgroundPipeline->sampleCount()!=samples) {
        m_backgroundPipeline.reset(); m_backgroundPass.reset(scenePass->newCompatibleRenderPassDescriptor());
        if(!m_backgroundBindings) {
            auto bindings = std::unique_ptr<QRhiShaderResourceBindings>(m_rhi->newShaderResourceBindings());
            bindings->setBindings({QRhiShaderResourceBinding::uniformBuffer(7,
                QRhiShaderResourceBinding::VertexStage|QRhiShaderResourceBinding::FragmentStage,m_uniform.get()),
                QRhiShaderResourceBinding::sampledTexture(9,QRhiShaderResourceBinding::FragmentStage,
                    m_radiance?m_radiance.get():m_white.get(),m_environmentSampler.get())});
            if(!bindings->create()) { error="Cannot create background bindings"; return false; }
            m_backgroundBindings = std::move(bindings);
        }
        if(!fullscreen(m_backgroundPipeline,m_backgroundBindings.get(),scenePass,samples,"environment.frag")) return false;
    }
    return true;
}
void LightingResources::beforeScene(QRhiCommandBuffer *cb,const std::function<void(QRhiGraphicsPipeline *, bool cameraVisibleOnly)> &geometry)
{
    drawCalls=0;
    if(m_settings.shadows && m_shadow.target) {
        cb->beginPass(m_shadow.target.get(),Qt::white,{1,0});
        cb->setViewport({0,0,2048,2048}); if(m_shadowPipeline) geometry(m_shadowPipeline.get(),false); cb->endPass();
    }
    if(m_settings.ambientOcclusion && m_normalDepth.target) {
        const auto size=m_normalDepth.color->pixelSize();
        cb->beginPass(m_normalDepth.target.get(),Qt::transparent,{1,0});
        cb->setViewport({0,0,float(size.width()),float(size.height())}); if(m_depthPipeline) geometry(m_depthPipeline.get(),true); cb->endPass();
    }
    if(m_settings.ambientOcclusion && m_settings.aoMode==AoMode::Gtao) {
        const auto size=m_ao.color->pixelSize();
        if(m_gtaoPipeline && m_gtao.target) {
            cb->beginPass(m_gtao.target.get(),Qt::white,{1,0});
            cb->setGraphicsPipeline(m_gtaoPipeline.get()); cb->setShaderResources(m_gtaoBindings.get());
            cb->setViewport({0,0,float(size.width()),float(size.height())}); cb->draw(3); cb->endPass(); ++drawCalls;
        }
        if(m_aoBilateralPipeline && m_ao.target) {
            cb->beginPass(m_ao.target.get(),Qt::white,{1,0});
            cb->setGraphicsPipeline(m_aoBilateralPipeline.get()); cb->setShaderResources(m_aoBilateralBindings.get());
            cb->setViewport({0,0,float(size.width()),float(size.height())}); cb->draw(3); cb->endPass(); ++drawCalls;
        }
    } else if(m_settings.ambientOcclusion && m_aoPipeline) {
        const auto size=m_ao.color->pixelSize();
        cb->beginPass(m_ao.target.get(),Qt::white,{1,0});
        cb->setGraphicsPipeline(m_aoPipeline.get()); cb->setShaderResources(m_aoBindings.get());
        cb->setViewport({0,0,float(size.width()),float(size.height())}); cb->draw(3); cb->endPass(); ++drawCalls;
    }
}
void LightingResources::background(QRhiCommandBuffer *cb)
{
    if(!m_settings.environmentBackground || !m_environment) return;
    cb->setGraphicsPipeline(m_backgroundPipeline.get()); cb->setShaderResources(m_backgroundBindings.get());
    cb->draw(3); ++drawCalls;
}
}
