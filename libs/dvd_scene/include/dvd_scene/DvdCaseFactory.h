#pragma once
#include "DvdItemViewModel.h"
#include "render3d/ModelAsset.h"

namespace darkeye::dvd_scene {
struct DvdCaseInstance {
    QString stableId;
    CaseSize caseSize=CaseSize::Single;
    std::shared_ptr<const render3d::TextureData> displayedCover;
    QString sourceVersion;
    render3d::NodeId root=0, back=0, spine=0, front=0, disc=0;
    render3d::Transform home;
    render3d::Transform discHome;
    QVector3D backHomeTranslation;
    bool hasLocalVideo=false;
    bool expanded=false;
    bool backFolded=false;
    bool hoverAnimating=false;
    std::vector<render3d::NodeId> primitives;
    bool detailed=false;
    std::vector<render3d::NodeId> coverPrimitives;
    std::vector<render3d::NodeId> spineCoverPrimitives;
    std::vector<render3d::NodeId> discCoverPrimitives;
};

class DvdCaseFactory {
public:
    explicit DvdCaseFactory(std::shared_ptr<const render3d::ModelAsset> asset,
        std::shared_ptr<const render3d::TextureData> placeholder={});
    [[nodiscard]] static render3d::Transform shelfTransform(int index,const QString &stableId={});
    [[nodiscard]] DvdCaseInstance create(render3d::Scene &scene,
        const DvdItemViewModel &item,int index,std::shared_ptr<const render3d::TextureData> cover) const;
    void setVariant(CaseSize size,std::shared_ptr<const render3d::ModelAsset> model);
    void setCover(render3d::Scene &scene,DvdCaseInstance &instance,
                  std::shared_ptr<const render3d::TextureData> cover) const;
    void updateSparkle(render3d::Scene &scene,const DvdCaseInstance &instance,bool animated=true) const;
    bool supportsSpine() const { return m_supportsSpine; }
    bool hasShelfModel() const { return m_hasShelf; }
    void setDetailed(render3d::Scene &scene,DvdCaseInstance &instance,bool detailed) const;
private:
    std::shared_ptr<const render3d::TextureData> m_placeholder;
    bool m_supportsSpine=false;
    bool m_hasShelf=false;
    const render3d::ModelAsset *assetFor(CaseSize size) const;
    std::shared_ptr<const render3d::ModelAsset> m_asset,m_double,m_triple;
};
} // namespace darkeye::dvd_scene
