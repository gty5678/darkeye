#include "DvdSceneResources.h"
#include "dvd_scene/DvdModelAsset.h"

#include <QResource>

// Q_INIT_RESOURCE must resolve the generated symbol in the global namespace.
static void registerSceneResources()
{
    Q_INIT_RESOURCE(dvd_scene_defaults);
}

namespace darkeye::dvd_scene {

void initializeSceneResources()
{
    static const bool initialized = [] {
        registerSceneResources();
        return true;
    }();
    Q_UNUSED(initialized);
}

render3d::ModelLoadResult loadDetailedDvdModel(render3d::GltfLoader &loader)
{
    initializeSceneResources();
    return loadDvdModel(loader, QStringLiteral(":/dvd_scene/dvd-detailed.glb"));
}

render3d::ModelLoadResult loadDvdModel(render3d::GltfLoader &loader)
{
    return loadDvdModel(loader,CaseSize::Single);
}

render3d::ModelLoadResult loadDvdModel(render3d::GltfLoader &loader, CaseSize size)
{
    initializeSceneResources();
    const auto suffix=size==CaseSize::Double ? QStringLiteral("-double") :
                      size==CaseSize::Triple ? QStringLiteral("-triple") : QString();
    const auto detailed = loadDvdModel(loader, QStringLiteral(":/dvd_scene/dvd-detailed%1.glb").arg(suffix));
    if (!detailed) return detailed;
    const auto shelf = loader.load(QStringLiteral(":/dvd_scene/dvd-shelf%1.glb").arg(suffix));
    if (!shelf) return shelf;
    if (shelf.asset->nodes.size() != 1 || shelf.asset->nodes.front().name != "DVD_Shelf")
        return {{}, QStringLiteral("Expected a single DVD_Shelf node")};

    auto model = std::make_shared<render3d::ModelAsset>(*detailed.asset);
    // The shelf mesh bakes the closed hinges. Reuse the detailed materials
    // so changes to the film, welds or print cannot drift between LODs.
    std::map<QString,render3d::MaterialHandle> exterior;
    for (auto &node : model->nodes) {
        if (node.name == "disc") continue;
        for (auto &part : node.primitives) {
            if (!part.material) continue;
            const auto name = part.material->name;
            if (name == "cover" && part.material->alphaMode == render3d::Material::AlphaMode::Opaque) {
                auto print = std::make_shared<render3d::Material>(*part.material);
                print->supportsPackedCover = true;
                part.material = std::move(print);
            }
            if (name == "Moulded PP") {
                auto plastic = std::make_shared<render3d::Material>(*part.material);
                plastic->diffuseFill = 0.22f;
                part.material = std::move(plastic);
                continue;
            }
            if (name == "trans" || name == "Tray liner") {
                auto plastic = std::make_shared<render3d::Material>(*part.material);
                // The liner texture already contains the shell tint plus baked
                // contact shading. Applying the tint twice darkens the panel.
                plastic->baseColor = plastic->baseColorTexture ? QVector4D(1,1,1,1)
                                                              : QVector4D(0.81f,0.835f,0.85f,1);
                plastic->alphaMode = render3d::Material::AlphaMode::Opaque;
                plastic->roughness = 0.54f;
                plastic->diffuseFill = 0.20f;
                plastic->clearcoat = 0.06f;
                plastic->clearcoatRoughness = 0.34f;
                part.material = std::move(plastic);
                if (part.material->name == "trans")
                    part.material = exterior.try_emplace(part.material->name,part.material).first->second;
                continue;
            }
            if (name == "cover" || name == "Clear sleeve" || name == "Heat weld")
                part.material = exterior.try_emplace(name,part.material).first->second;
        }
    }
    auto &shell = model->nodes.emplace_back(shelf.asset->nodes.front());
    if (exterior.size() != 4 || shell.primitives.size() != exterior.size())
        return {{}, QStringLiteral("DVD exterior requires shell, cover, sleeve and weld")};
    for (auto &part : shell.primitives) {
        if (!part.material) return {{}, QStringLiteral("Missing shelf material")};
        const auto name = part.material->name == "pic" ? QStringLiteral("cover") : part.material->name;
        const auto found = exterior.find(name);
        if (found == exterior.end())
            return {{}, QStringLiteral("Unknown DVD exterior material: %1").arg(name)};
        part.material = found->second;
        exterior.erase(found);
    }
    return {std::move(model), {}};
}

} // namespace darkeye::dvd_scene
