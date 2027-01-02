#pragma once

#include "render3d/GltfLoader.h"
#include <map>
#include "DvdItemViewModel.h"

// Adapt Blender exports to the shelf node/material contract without changing the file.
namespace darkeye::dvd_scene {
render3d::ModelLoadResult loadDvdModel(render3d::GltfLoader &loader, CaseSize size);
render3d::ModelLoadResult loadDetailedDvdModel(render3d::GltfLoader &loader);
render3d::ModelLoadResult loadDvdModel(render3d::GltfLoader &loader);

// Opt-in finish for the pressed underside only. Keep artwork and rim shared.
inline bool applyDiscOptics(render3d::ModelAsset &model)
{
    bool applied=false;
    for(auto &node:model.nodes) {
        if(node.name!="disc") continue;
        for(auto &part:node.primitives) {
            if(!part.material || part.material->name!="rainbow") continue;
            auto underside=std::make_shared<render3d::Material>(*part.material);
            underside->iridescence=0.35f;
            underside->iridescenceIor=1.55f;
            underside->iridescenceThicknessMax=420.0f;
            underside->discDiffraction=1.0f;
            part.material=std::move(underside);
            applied=true;
        }
    }
    return applied;
}

// Both LODs have the same artwork UVs. Use them for the sleeve reflection
// so the highlights survive the swap between folded and articulated panels.
inline void applySleeveFinish(render3d::Material &cover)
{
    cover.roughness = 0.86f;
    cover.clearcoat = 0.64f;
    cover.clearcoatRoughness = 0.115f;
    cover.clearcoatWrinkleHeight = 0.00010f;
}

inline darkeye::render3d::ModelLoadResult loadDvdModel(
    darkeye::render3d::GltfLoader &loader, const QString &path)
{
    using namespace darkeye::render3d;
    const auto loaded = loader.load(path);
    if (!loaded) return loaded;
    auto model = std::make_shared<ModelAsset>();
    model->sourcePath = loaded.asset->sourcePath;
    model->warnings = loaded.asset->warnings;
    bool hasSleeve = false;
    for (const auto &node : loaded.asset->nodes)
        for (const auto &part : node.primitives)
            if (part.material && part.material->name == "Clear sleeve") hasSleeve = true;
    std::vector<int> remap(loaded.asset->nodes.size(), -1);
    std::map<const Material *, MaterialHandle> materials;
    for (std::size_t i = 0; i < loaded.asset->nodes.size(); ++i) {
        const auto &source = loaded.asset->nodes[i];
        const bool child = source.parent >= 0 && remap[std::size_t(source.parent)] >= 0;
        if (!child && source.name != "back" && source.name != "disc") continue;
        auto node = source;
        node.parent = child ? remap[std::size_t(source.parent)] : -1;
        // Reject wrappers rather than silently discarding their transforms.
        if (!child && source.parent >= 0) {
            return {{}, QStringLiteral("DVD model expects back and disc at the scene root; export their parent transforms first.")};
        }
        for (auto &primitive : node.primitives) {
            if (primitive.material && (primitive.material->name == "Clear sleeve"
                                       || primitive.material->name == "Heat weld")) {
                // Keep the raised edges and translucent seams. The underlying
                // coat handles specular reflection independently of this tint.
                auto film = std::make_shared<Material>(*primitive.material);
                const bool seam = film->name == "Heat weld";
                film->baseColor = {1, 1, 1, seam ? 0.14f : 0.015f};
                film->alphaMode = Material::AlphaMode::Blend;
                film->roughness = seam ? 0.28f : 0.14f;
                primitive.material = std::move(film);
                continue;
            }
            // The exported disc has a separate printable face, clear rim and
            // reflective underside. Only the printable face takes the artwork.
            if(source.name=="disc" && primitive.material && primitive.material->name=="Material") {
                auto label=std::make_shared<Material>(*primitive.material);
                label->name=QStringLiteral("disc-cover");
                label->tileBaseColorToSquare=true;
                label->clearcoat=0.62f;
                label->clearcoatRoughness=0.22f;
                primitive.material=std::move(label);
            }
            if(source.name=="disc" && primitive.material && primitive.material->name=="transparent") {
                // The rim and hub share a closed polycarbonate mesh. Shade its
                // entry surface once, with transmission carrying the background.
                auto plastic=std::make_shared<Material>(*primitive.material);
                plastic->baseColor={1,1,1,1};
                plastic->alphaMode=Material::AlphaMode::Opaque;
                plastic->doubleSided=false;
                plastic->transmission=1;
                plastic->ior=1.58f;
                plastic->thickness=0.0012f;
                plastic->roughness=0.09f;
                primitive.material=std::move(plastic);
            }
            if (!primitive.material || primitive.material->name != "pic") continue;
            auto &cover = materials[primitive.material.get()];
            if (!cover) {
                auto copy = std::make_shared<Material>(*primitive.material);
                copy->name = QStringLiteral("cover");
                copy->roughness = 0.9f;
                copy->clearcoat = 0.58f;
                copy->clearcoatRoughness = 0.16f;
                copy->clearcoatWrinkleHeight = 0.000075f;
                if (hasSleeve) applySleeveFinish(*copy);
                cover = std::move(copy);
            }
            primitive.material = cover;
        }
        remap[i] = int(model->nodes.size());
        model->nodes.push_back(std::move(node));
    }
    for (const auto &name : {"back", "spine", "front", "disc"}) {
        bool found = false;
        for (const auto &node : model->nodes) found |= node.name == name;
        if (!found) return {{}, QStringLiteral("DVD GLB is missing node: %1").arg(QString::fromLatin1(name))};
    }
    return {std::move(model), {}};
}

} // namespace darkeye::dvd_scene
