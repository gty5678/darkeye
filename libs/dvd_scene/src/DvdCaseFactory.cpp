#include "dvd_scene/DvdCaseFactory.h"
#include "dvd_scene/DvdShelfController.h"
#include <QCryptographicHash>
#include <QtEndian>

namespace darkeye::dvd_scene {
using namespace render3d;
DvdCaseFactory::DvdCaseFactory(std::shared_ptr<const ModelAsset> asset,
    std::shared_ptr<const TextureData> placeholder):m_placeholder(std::move(placeholder)),m_asset(std::move(asset))
{
    m_hasShelf=m_asset && !m_asset->nodes.empty() && m_asset->nodes.back().name=="DVD_Shelf";
    if(m_hasShelf) {
        for(const auto &node:m_asset->nodes) for(const auto &part:node.primitives) {
            if(!part.material || part.material->name!="cover") continue;
            if(!part.material->supportsPackedCover || part.material->alphaMode!=Material::AlphaMode::Opaque) return;
        }
        m_supportsSpine=true;
    }
}

void DvdCaseFactory::setVariant(CaseSize size,std::shared_ptr<const ModelAsset> model)
{
    if(size==CaseSize::Double) m_double=std::move(model);
    if(size==CaseSize::Triple) m_triple=std::move(model);
}

const ModelAsset *DvdCaseFactory::assetFor(CaseSize size) const
{
    if(size==CaseSize::Double && m_double) return m_double.get();
    if(size==CaseSize::Triple && m_triple) return m_triple.get();
    return m_asset.get();
}

void DvdCaseFactory::updateSparkle(Scene &scene,const DvdCaseInstance &instance,bool animated) const
{
    const float seed=float(qHash(instance.stableId)%65536);
    for(const auto id:instance.spineCoverPrimitives) {
        const auto *node=scene.node(id);
        if(!node || !node->material) continue;
        const auto sparkle=instance.hasLocalVideo?QVector4D(0,seed,1,animated?0:1):QVector4D();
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
    transform.translation={DvdShelfController::standardCenter(index),0,0.000293f};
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

static void attachParts(Scene &scene,DvdCaseInstance &instance,NodeId id,
                        const ModelNode &source,const std::shared_ptr<const TextureData> &cover)
{
    const QString name=instance.detailed && source.name!="disc" ? QStringLiteral("dvd-detail-")+source.name : source.name;
    for (const auto &primitive:source.primitives) {
        const auto part=scene.createNode(id,name);
        if(source.name=="DVD_Shelf") scene.setTransform(part,source.transform);
        auto material=primitive.material;
        auto mesh=primitive.mesh;
        if (material && material->name=="cover") {
            auto copy=std::make_shared<Material>(*material);
            copy->baseColorTexture=cover;
            material=copy;
            instance.coverPrimitives.push_back(part);
            if(source.name=="spine" || source.name=="DVD_Shelf") instance.spineCoverPrimitives.push_back(part);
        }
        if(material && material->name=="disc-cover") {
            auto copy=std::make_shared<Material>(*material);
            copy->baseColorTexture=cover;
            material=std::move(copy);
            instance.discCoverPrimitives.push_back(part);
        }
        scene.setMesh(part,std::move(mesh),std::move(material));
        instance.primitives.push_back(part);
    }
}

DvdCaseInstance DvdCaseFactory::create(Scene &scene,const DvdItemViewModel &item,
    int index,std::shared_ptr<const TextureData> cover) const
{
    DvdCaseInstance result;
    const auto *asset=assetFor(item.caseSize);
    if (!asset) return result;
    result.caseSize=item.caseSize;
    result.displayedCover=cover;
    result.stableId=item.stableId;
    result.hasLocalVideo=item.hasLocalVideo;
    result.home=shelfTransform(index,item.stableId);
    result.root=scene.createNode(0,item.stableId);
    scene.setTransform(result.root,result.home);
    std::vector<NodeId> nodes;
    for (const auto &source:asset->nodes) {
        // GltfLoader outputs validated pre-order nodes.
        if (source.parent>=int(nodes.size())) {
            scene.removeNode(result.root);
            return {};
        }
        if(source.name=="DVD_Shelf") {
            nodes.push_back(0);
            continue;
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
        if(!m_hasShelf) attachParts(scene,result,id,source,cover);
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
    if(m_hasShelf) attachParts(scene,result,result.root,asset->nodes.back(),cover);
    return result;
}

void DvdCaseFactory::setDetailed(Scene &scene,DvdCaseInstance &instance,bool detailed) const
{
    if(!m_hasShelf || instance.detailed==detailed) return;
    const auto *asset=assetFor(instance.caseSize);
    const auto cover=instance.displayedCover;
    // Keep the animated pivots and replace only their drawable children.
    for(const auto part:instance.primitives) scene.removeNode(part);
    instance.primitives.clear();
    instance.coverPrimitives.clear();
    instance.spineCoverPrimitives.clear();
    instance.discCoverPrimitives.clear();
    instance.detailed=detailed;
    if(!detailed) {
        attachParts(scene,instance,instance.root,asset->nodes.back(),cover);
    } else {
        for(const auto &node:asset->nodes) {
            NodeId parent=0;
            if(node.name=="back") parent=instance.back;
            else if(node.name=="spine") parent=instance.spine;
            else if(node.name=="front") parent=instance.front;
            else if(node.name=="disc") parent=instance.disc;
            if(parent) attachParts(scene,instance,parent,node,
                node.name=="disc" && cover && cover->bandStart>0 ? m_placeholder : cover);
        }
    }
    updateSparkle(scene,instance);
}

void DvdCaseFactory::setCover(Scene &scene,DvdCaseInstance &instance,
                             std::shared_ptr<const TextureData> cover) const
{
    instance.displayedCover=cover;
    for (const auto id:instance.coverPrimitives) {
        const auto *node=scene.node(id);
        if (!node || !node->material) continue;
        auto material=std::make_shared<Material>(*node->material);
        material->baseColorTexture=cover;
        scene.setMesh(id,node->mesh,std::move(material));
    }
    if(cover && cover->bandStart>0) cover=m_placeholder;
    for(const auto id:instance.discCoverPrimitives) {
        const auto *node=scene.node(id);
        if(!node || !node->material || !node->mesh) continue;
        auto material=std::make_shared<Material>(*node->material);
        material->baseColorTexture=cover;
        scene.setMesh(id,node->mesh,std::move(material));
    }
}
} // namespace darkeye::dvd_scene
