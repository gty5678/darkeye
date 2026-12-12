#include "dvd_scene/DvdCaseFactory.h"
#include "dvd_scene/DvdShelfController.h"
#include <QCryptographicHash>
#include <QtEndian>

namespace darkeye::dvd_scene {
using namespace render3d;
DvdCaseFactory::DvdCaseFactory(std::shared_ptr<const ModelAsset> asset):m_asset(std::move(asset)) {}

void DvdCaseFactory::updateSparkle(Scene &scene,const DvdCaseInstance &instance) const
{
    const float seed=float(qHash(instance.stableId)%65536);
    for(const auto id:instance.spineCoverPrimitives) {
        const auto *node=scene.node(id);
        if(!node || !node->material) continue;
        const auto sparkle=instance.hasLocalVideo?QVector4D(0,seed,1,0):QVector4D();
        if(node->material->sparkle==sparkle) continue;
        auto material=std::make_shared<Material>(*node->material);
        material->sparkle=sparkle;
        scene.setMesh(id,node->mesh,std::move(material));
    }
}

Transform DvdCaseFactory::shelfTransform(int index,const QString &stableId)
{
    // Preserve the QML model pivot for both creation and later layout updates.
    Transform transform;
    transform.translation={index*DvdShelfController::spacing+0.006707f,0,0.000293f};
    if(!stableId.isEmpty()) {
        constexpr float maxDepthOffset=0.0015f;
        constexpr float maxPitch=0.3f;
        const auto hash=QCryptographicHash::hash(stableId.toUtf8(),QCryptographicHash::Sha256);
        const float depth=qFromBigEndian<quint16>(hash.constData())/65535.0f;
        const float pitch=qFromBigEndian<quint16>(hash.constData()+2)/65535.0f;
        transform.translation.setZ(transform.translation.z()+depth*maxDepthOffset);
        // Tilt along the shelf axis to keep the lateral gaps between cases.
        transform.rotation=QQuaternion::fromAxisAndAngle(1,0,0,(2*pitch-1)*maxPitch);
    }
    return transform;
}

DvdCaseInstance DvdCaseFactory::create(Scene &scene,const DvdItemViewModel &item,
    int index,std::shared_ptr<const TextureData> cover) const
{
    DvdCaseInstance result;
    if (!m_asset) return result;
    result.stableId=item.stableId;
    result.hasLocalVideo=item.hasLocalVideo;
    result.home=shelfTransform(index,item.stableId);
    result.root=scene.createNode(0,item.stableId);
    scene.setTransform(result.root,result.home);
    std::vector<NodeId> nodes;
    for (const auto &source:m_asset->nodes) {
        // GltfLoader outputs validated pre-order nodes.
        if (source.parent>=int(nodes.size())) {
            scene.removeNode(result.root);
            return {};
        }
        const auto id=scene.createNode(source.parent<0?result.root:nodes[source.parent],source.name);
        scene.setTransform(id,source.transform);
        nodes.push_back(id);
        if (source.name=="back") {
            result.back=id;
            result.backHomeTranslation=source.transform.translation;
        }
        if (source.name=="spine") result.spine=id;
        if (source.name=="front") result.front=id;
        if (source.name=="disc") {
            result.disc=id;
            result.discHome=source.transform;
            scene.setVisible(id,false);
        }
        for (const auto &primitive:source.primitives) {
            const auto part=scene.createNode(id);
            auto material=primitive.material;
            auto mesh=primitive.mesh;
            if (material && material->name=="cover") {
                auto copy=std::make_shared<Material>(*material);
                copy->baseColorTexture=cover;
                material=copy;
                result.coverPrimitives.push_back(part);
                result.artworkBaseColors.emplace_back(part,copy->baseColor);
                if(source.name=="spine") result.spineCoverPrimitives.push_back(part);
            }
            if(material && material->name=="disc-cover") {
                auto copy=std::make_shared<Material>(*material);
                copy->baseColorTexture=cover;
                result.artworkBaseColors.emplace_back(part,copy->baseColor);
                material=std::move(copy);
                result.discCoverPrimitives.push_back(part);
            }
            scene.setMesh(part,std::move(mesh),std::move(material));
            result.primitives.push_back(part);
        }
    }
    if(result.disc) {
        // Attach the disc to the back hinge so the clearance follows the panel when folded.
        if(const auto *back=scene.node(result.back)) {
            result.discHome.translation-=back->transform.translation;
            constexpr float discLiftMeters=0.001f;
            // Positive local X points from the tray floor into the case.
            result.discHome.translation+=QVector3D(discLiftMeters,0,0);
            scene.setParent(result.disc,result.back);
        }
        auto pose=result.discHome;
        pose.rotation=QQuaternion::fromAxisAndAngle(1,0,0,item.hasLocalVideo?0:30)*pose.rotation;
        scene.setTransform(result.disc,pose);
    }
    return result;
}

void DvdCaseFactory::setCover(Scene &scene,const DvdCaseInstance &instance,
                             std::shared_ptr<const TextureData> cover) const
{
    for (const auto id:instance.coverPrimitives) {
        const auto *node=scene.node(id);
        if (!node || !node->material) continue;
        auto material=std::make_shared<Material>(*node->material);
        material->baseColorTexture=cover;
        scene.setMesh(id,node->mesh,std::move(material));
    }
    for(const auto id:instance.discCoverPrimitives) {
        const auto *node=scene.node(id);
        if(!node || !node->material || !node->mesh) continue;
        auto material=std::make_shared<Material>(*node->material);
        material->baseColorTexture=cover;
        scene.setMesh(id,node->mesh,std::move(material));
    }
}

void DvdCaseFactory::setArtworkDimmed(Scene &scene,DvdCaseInstance &instance,bool dimmed) const
{
    if(instance.artworkDimmed==dimmed) return;
    instance.artworkDimmed=dimmed;
    const float scale=dimmed?0.74f:1.0f;
    for(const auto &[id,baseColor]:instance.artworkBaseColors) {
        const auto *node=scene.node(id);
        if(!node || !node->material) continue;
        auto material=std::make_shared<Material>(*node->material);
        material->baseColor={baseColor.toVector3D()*scale,baseColor.w()};
        scene.setMesh(id,node->mesh,std::move(material));
    }
}
} // namespace darkeye::dvd_scene
