#pragma once
#include "DvdItemViewModel.h"
#include "render3d/ModelAsset.h"
#include <utility>

namespace darkeye::dvd_scene {
struct DvdCaseInstance {
    QString stableId;
    render3d::NodeId root=0, back=0, spine=0, front=0, disc=0;
    render3d::Transform home;
    render3d::Transform discHome;
    QVector3D backHomeTranslation;
    bool hasLocalVideo=false;
    bool expanded=false;
    bool backFolded=false;
    bool hoverAnimating=false;
    bool artworkDimmed=false;
    std::vector<render3d::NodeId> primitives;
    std::vector<render3d::NodeId> coverPrimitives;
    std::vector<render3d::NodeId> spineCoverPrimitives;
    std::vector<render3d::NodeId> discCoverPrimitives;
    std::vector<std::pair<render3d::NodeId,QVector4D>> artworkBaseColors;
};

class DvdCaseFactory {
public:
    explicit DvdCaseFactory(std::shared_ptr<const render3d::ModelAsset> asset);
    [[nodiscard]] static render3d::Transform shelfTransform(int index,const QString &stableId={});
    [[nodiscard]] DvdCaseInstance create(render3d::Scene &scene,
        const DvdItemViewModel &item,int index,std::shared_ptr<const render3d::TextureData> cover) const;
    void setCover(render3d::Scene &scene,const DvdCaseInstance &instance,
                  std::shared_ptr<const render3d::TextureData> cover) const;
    void setArtworkDimmed(render3d::Scene &scene,DvdCaseInstance &instance,bool dimmed) const;
    void updateSparkle(render3d::Scene &scene,const DvdCaseInstance &instance) const;
private:
    std::shared_ptr<const render3d::ModelAsset> m_asset;
};
} // namespace darkeye::dvd_scene
