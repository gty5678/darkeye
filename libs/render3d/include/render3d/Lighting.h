#pragma once
#include <QImage>
#include <QString>
#include <QVector2D>
#include <QVector3D>
#include <memory>
#include <vector>

namespace darkeye::render3d {
// Offline/CPU prefilter recipe. "legacy" keeps the original 128x64/128-sample
// specular, 32x16 irradiance and single-precision 64x64 BRDF arithmetic, so its
// CPU images match the pre-P0 implementation bit-for-bit (GPU upload still
// converts to RGBA16F as before). Calibrated presets are opt-in until accepted.
// "high" filters the top mip over the output footprint to avoid single-pixel
// phase aliasing; it is not a default and does not replace legacy automatically.
struct EnvironmentPreset {
    QString name=QStringLiteral("legacy");
    int irradianceWidth=32;
    int irradianceHeight=16;
    unsigned irradianceSamples=128;
    int specularWidth=128;
    int specularHeight=64;
    int specularLevels=8;
    unsigned specularSamples=128; // base for non-top levels
    unsigned specularMaxSamples=128; // adaptive upper bound for small rough mips
    bool adaptiveSpecularSamples=false;
    int brdfWidth=64;
    int brdfHeight=64;
    unsigned brdfSamples=128;
    static EnvironmentPreset legacy();
    static EnvironmentPreset high();
};
// Linear scene-referred radiance. CPU data survives GPU/window recreation.
struct EnvironmentMap {
    QImage radiance;
    QImage irradiance; // cosine convolution / pi
    std::vector<QImage> specular; // GGX prefilter, roughness = mip/(count-1)
    QImage brdf; // split-sum scale/bias
    QString source;
    QString preset=QStringLiteral("legacy");
    static std::shared_ptr<const EnvironmentMap> loadHdr(const QString &path,QString *error=nullptr);
    static std::shared_ptr<const EnvironmentMap> loadHdr(const QString &path,QString *error,
                                                         const EnvironmentPreset &preset);
};
enum class DebugView : int {
    Off=0, Normals=1, LinearDepth=2, AmbientOcclusion=3, Shadows=4, IblOnly=5, Clearcoat=6
};
struct LightingSettings {
    bool environmentBackground=false;
    bool imageBasedLighting=false;
    bool ambientOcclusion=false;
    bool shadows=false;
    // Rollback switch: reproduce the previous two-sided constant shadow bias.
    bool legacyShadowBias=false;
    bool toneMapping=false;
    float exposure=1;
    float environmentIntensity=1;
    float environmentRotation=0; // degrees around +Y
    QVector3D keyLightDirection{0.5f,1,0.6f}; // surface toward light source
    float keyLightIntensity=2.4f;
    bool keyLightCameraRelative=false;
    float aoRadius=0.025f; // world units (DVD is 0.19m tall)
    float aoStrength=1;
    // Opt-in A/B: depth/normal-sensitive bilateral upsampling of half-resolution
    // AO. Legacy bilinear sampling stays the default until accepted per host.
    bool aoDepthAwareUpsampling=false;
    int transmissionPassLimit=8; // bounded screen-space layers, clamped to [1,16]
    bool displayClearColor=false; // composite an sRGB clear color after tone mapping
    QVector3D stripLightPosition; // XY rectangle facing -Z, in world units
    QVector2D stripLightHalfSize;
    float stripLightRadiance=0;
    bool stripLightFollowsCameraX=false;
    DebugView debugView=DebugView::Off; // diagnostic only; Off in products
};
} // namespace darkeye::render3d
