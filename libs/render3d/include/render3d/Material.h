#pragma once

#include <QImage>
#include <QString>
#include <QVector4D>
#include <QVector3D>
#include <memory>

namespace darkeye::render3d {

// CPU asset. GPU textures are owned separately by each renderer/QRhi.
struct TextureData {
    enum class Filter { Nearest, Linear };
    enum class Wrap { Repeat, ClampToEdge, MirroredRepeat };
    enum class Mipmap { None, Nearest, Linear };
    QImage image;
    QString source;
    Filter minFilter = Filter::Linear;
    Filter magFilter = Filter::Linear;
    Mipmap mipmap = Mipmap::None;
    int maxAnisotropy = 1; // portable shader filtering, clamped to 1..8 taps
    Wrap wrapU = Wrap::Repeat;
    Wrap wrapV = Wrap::Repeat;
    // Original U boundaries of the uncompressed middle band (zero disables).
    float bandStart = 0, bandEnd = 0;
    bool srgb = true;
    enum class Stream { None, Placeholder, Cover, Spine };
    Stream stream = Stream::None;
    struct Timeline {
        double queued=0,worker=0,disk=0,decode=0,ready=0;
        bool diskHit=false;
    } timeline;
    bool original=false;
    QString streamVersion;
    QString streamKey; // resolved version, layout and size for upload diagnostics
    bool preserveSourceResolution = false; // keep original dimensions outside the resizable texture budget
};

struct Material {
    enum class Shading { Unlit, MetallicRoughness };
    enum class AlphaMode { Opaque, Mask, Blend };
    QString name;
    QVector4D baseColor{1, 1, 1, 1}; // glTF factors are linear, not display sRGB.
    std::shared_ptr<const TextureData> baseColorTexture;
    std::shared_ptr<const TextureData> metallicRoughnessTexture;
    std::shared_ptr<const TextureData> normalTexture;
    std::shared_ptr<const TextureData> occlusionTexture;
    std::shared_ptr<const TextureData> emissiveTexture;
    float normalScale = 1;
    float occlusionStrength = 1;
    QVector3D emissiveFactor{0,0,0}; // linear; does not depend on lighting/AO
    float emissiveStrength = 1;
    QVector4D sparkle{0,0,0,0}; // phase offset in seconds, seed, enabled, static-freeze flag
    // glTF transmission/IOR/volume. Thickness is in model-space length units.
    float transmission = 0;
    float ior = 1.5f;
    float thickness = 0;
    QVector3D attenuationColor{1,1,1};
    float attenuationDistance = 0; // 0 means infinite (no absorption).
    std::shared_ptr<const TextureData> transmissionTexture; // linear R
    std::shared_ptr<const TextureData> thicknessTexture; // linear G
    float metallic = 0;
    float roughness = 0.9f;
    float clearcoat = 0;
    float clearcoatRoughness = 0.22f;
    float clearcoatWrinkleHeight = 0; // World-space height amplitude in meters.
    float alphaCutoff = 0.5f;
    Shading shading = Shading::Unlit;
    AlphaMode alphaMode = AlphaMode::Opaque;
    bool doubleSided = false;
    float diffuseFill = 0; // Fraction of key irradiance bounced into unlit faces.
    bool supportsPackedCover = false;
    bool tileBaseColorToSquare = false;

    // P1-D thin-film iridescence (KHR_materials_iridescence scalar subset).
    // Film thickness is in nanometres; 0 iridescence keeps the legacy path.
    float iridescence = 0;
    float iridescenceIor = 1.3f;
    float iridescenceThicknessMin = 100.0f;
    float iridescenceThicknessMax = 400.0f;
    // P1-D anisotropic GGX (KHR_materials_anisotropy scalar subset). Rotation
    // follows glTF: radians counter-clockwise in the tangent plane.
    float anisotropy = 0;
    float anisotropyRotation = 0;
    // P1-D pressed-disc radial groove diffraction (opt-in, underside only).
    // This is a distinct effect from thin-film iridescence and never applied
    // to printed faces or the transparent rim.
    float discDiffraction = 0;

    // Fit the long edge into a square UV domain and repeat the short edge.
    float baseColorTileAspect() const
    {
        if (!tileBaseColorToSquare || !baseColorTexture || baseColorTexture->image.isNull())
            return 1.0f;
        const auto size = baseColorTexture->image.size();
        return float(size.width()) / float(size.height());
    }
};

} // namespace darkeye::render3d
