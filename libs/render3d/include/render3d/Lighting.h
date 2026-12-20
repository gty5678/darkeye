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
// Immutable, offline GGX panorama in world space. Publish a fresh snapshot
// after rebaking. The box doubles as the influence region.
struct ReflectionProbe {
    QString id;
    quint64 revision=0;
    QVector3D center, lower, upper;
    float blendDistance=0;
    std::shared_ptr<const EnvironmentMap> map;
    bool valid() const;
};
enum class DebugView : int {
    Off=0, Normals=1, LinearDepth=2, AmbientOcclusion=3, Shadows=4, IblOnly=5, Clearcoat=6
};
// P1-A: legacy analytical strip approximation vs. LTC rectangular area light.
// LegacyStrip keeps the pre-P1 shader path; Ltc replaces (never adds to) it.
enum class StripLightMode : int { LegacyStrip=0, Ltc=1 };
// P1-B: shadow filter mode. Off disables shadows (same as shadows=false);
// Pcf is the existing 3x3 filter; Pcss adds blocker search + penumbra filter.
enum class ShadowMode : int { Off=0, Pcf=1, Pcss=2 };
// P1-C: ambient occlusion algorithm. Legacy is the original 24-sample SSAO.
enum class AoMode : int { Legacy=0, Gtao=1 };
struct LightingSettings {
    bool operator==(const LightingSettings &) const = default;
    std::shared_ptr<const ReflectionProbe> probe;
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
    // P1-A LTC rectangular emitter (used only when stripLightMode==Ltc).
    // The rectangle lies in the plane spanned by axisU/axisV; its one-sided
    // emission direction is normalize(cross(axisU,axisV)). Radiance is linear
    // RGB scene-referred radiance. Invalid/non-finite/degenerate input safely
    // falls back to LegacyStrip (or off when radiance is zero).
    StripLightMode stripLightMode=StripLightMode::LegacyStrip;
    QVector3D ltcLightCenter{0.35f,0.15f,0.38f};
    QVector3D ltcLightAxisU{1,0,0};
    QVector3D ltcLightAxisV{0,-1,0}; // cross(U,V) is the emitting direction (-Z by default)
    QVector2D ltcLightHalfSize{0.024f,0.16f};
    QVector3D ltcLightRadiance{0,0,0}; // linear RGB, energy calibrated separately from legacy radiance
    // P1-B PCSS (used when shadows==true && shadowMode==Pcss).
    ShadowMode shadowMode=ShadowMode::Pcf;
    float shadowLightAngularRadius=1.0f; // degrees; directional light half-angle
    float shadowSearchRadiusTexels=16.0f; // minimum search, expanded to cover possible penumbra
    float shadowMaxPenumbraTexels=48.0f;
    int shadowBlockerSamples=12; // clamped to 8..16
    int shadowFilterSamples=24; // clamped to 12..32
    // P1-C GTAO (used when aoMode==Gtao). Radius/strength reuse aoRadius/aoStrength.
    AoMode aoMode=AoMode::Legacy;
    float aoThickness=0.01f; // world-unit horizon thickness heuristic
    int aoGtaoDirections=4; // 4 or 6 slices
    int aoGtaoSteps=4; // 4..6 steps per side
    bool keyLightClearcoat=false; // legacy coat receives only strip and IBL
};
} // namespace darkeye::render3d
