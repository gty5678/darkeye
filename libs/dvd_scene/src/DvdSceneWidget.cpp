#include "dvd_scene/DvdSceneWidget.h"
#include "dvd_scene/CoverTextureCache.h"
#include "dvd_scene/DvdShelfController.h"
#include "DvdSceneResources.h"
#include "render3d/Raycaster.h"
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QGraphicsOpacityEffect>
#include <QHideEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QSet>
#include <QShowEvent>
#include <QSoundEffect>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <utility>

namespace darkeye::dvd_scene {
using namespace render3d;

namespace {
constexpr float defaultCameraDistance=0.22f;
constexpr float defaultCameraHeight=0.095f;
constexpr float scrollCloseSpeed=3.0f;
constexpr int preloadMargin=64;
constexpr int unloadMargin=128;
constexpr float caseDepth=0.135f;
// Allow for the width of the closed case and the insertion animation.
constexpr float caseEdgeMargin=0.03f;
constexpr int localChangeLimit=8;
constexpr double caseFadeDuration=0.16;
constexpr double layoutDuration=0.22;
constexpr double crossFadeDuration=0.26;

float transitionProgress(double time,double start,double duration)
{
    const float t=float(std::clamp((time-start)/duration,0.0,1.0));
    return t*t*(3-2*t);
}
}

struct DvdSceneWidget::Impl {
    using Sound = DvdInteractionController::Sound;

    DvdSceneWidget *owner;
    RhiSceneWidget *canvas;
    DvdShelfController shelf;
    std::shared_ptr<Scene> scene=std::make_shared<Scene>();
    std::map<QString,DvdCaseInstance> cases;
    QSoundEffect pullSound;
    QSoundEffect openSound;
    QSoundEffect closeSound;
    QSoundEffect insertSound;
    QSoundEffect hoverOutSound;
    QSoundEffect hoverInSound;
    DvdInteractionController interaction{*scene,cases,[this](Sound sound) { playSound(sound); }};
    std::unique_ptr<DvdCaseFactory> factory;
    CoverTextureCache covers;
    QList<CoverTextureCache::Request> readyCovers;
    QTimer coverUploadTimer;
    QHash<NodeId,QString> primitiveIds;
    QHash<QString,QString> coverKeys;
    QString focusedCoverId;
    struct CaseFade { double start; bool leaving; };
    std::map<NodeId,CaseFade> caseFades;
    QHash<QString,float> layoutOffsets;
    double layoutStart=0;
    QLabel *refreshSnapshot=nullptr;
    QGraphicsOpacityEffect *refreshOpacity=nullptr;
    double snapshotStarted=0;
    std::optional<double> crossFadeStarted;
    QPointer<QWidget> trackedWindow;
    Camera camera;
    float shelfOffset=0,shelfTargetOffset=0;
    bool initialShelfPosition=true;
    QTimer timer;
    QTimer restoreResolutionTimer;
    int motionRenderPixelBudget=0;
    QSize motionBufferSize;
    QElapsedTimer clock;
    double lastTick=0;
    QPointF pressPosition,lastPosition;
    QPointF hoverPosition;
    bool hoverPositionValid=false;
    Qt::MouseButton dragButton=Qt::NoButton;
    bool moved=false;
    double lastDragTime=0;
    float dragVelocity=0;
    QString lastSelection,lastState=QStringLiteral("Idle");
    bool lastExpanded=false;
    bool expansionFits=true;
    std::vector<QVector3D> closedPoints,openPoints;
    float closedCenterX=0;
    float lastShelfOffset=0,lastShelfTargetOffset=0;

    explicit Impl(DvdSceneWidget *widget):owner(widget),canvas(new RhiSceneWidget(widget))
    {
        initializeSceneResources();
        pullSound.setSource(QUrl(QStringLiteral("qrc:/dvd_scene/sounds/dvd-pull.wav")));
        openSound.setSource(QUrl(QStringLiteral("qrc:/dvd_scene/sounds/dvd-open.wav")));
        closeSound.setSource(QUrl(QStringLiteral("qrc:/dvd_scene/sounds/dvd-close.wav")));
        insertSound.setSource(QUrl(QStringLiteral("qrc:/dvd_scene/sounds/dvd-insert.wav")));
        hoverOutSound.setSource(QUrl(QStringLiteral("qrc:/dvd_scene/sounds/dvd-hover-out.wav")));
        hoverInSound.setSource(QUrl(QStringLiteral("qrc:/dvd_scene/sounds/dvd-hover-in.wav")));
        for(auto *effect:{&pullSound,&openSound,&closeSound,&insertSound}) effect->setVolume(0.45f);
        for(auto *effect:{&hoverOutSound,&hoverInSound}) effect->setVolume(0.13f);

        clock.start();
        camera.distance=defaultCameraDistance;
        camera.rotationMode=Camera::RotationMode::InPlace;
        camera.target={0,defaultCameraHeight,0};
        camera.verticalFov=60;
        camera.nearPlane=0.001f;
        camera.farPlane=100;
        canvas->setScene(scene);
        canvas->setCamera(camera);
        auto lighting=canvas->lighting();
        lighting.stripLightPosition={0.16f,0.15f,0.66f};
        lighting.stripLightHalfSize={0.038f,0.24f};
        lighting.stripLightRadiance=1.65f;
        lighting.stripLightFollowsCameraX=false;
        canvas->setLighting(lighting);
        canvas->setCursor(Qt::ArrowCursor);
        canvas->setMouseTracking(true);
        canvas->setFocusPolicy(Qt::StrongFocus);
        canvas->installEventFilter(owner);
        auto *layout=new QVBoxLayout(owner);
        layout->setContentsMargins(0,0,0,0);
        layout->addWidget(canvas);
        timer.setInterval(16);
        timer.setSingleShot(true);
        timer.setTimerType(Qt::PreciseTimer);
        QObject::connect(&timer,&QTimer::timeout,owner,[this] { tick(); });
        restoreResolutionTimer.setSingleShot(true);
        restoreResolutionTimer.setInterval(120);
        QObject::connect(&restoreResolutionTimer,&QTimer::timeout,owner,[this] { restoreResolution(); });
        QObject::connect(canvas,&QRhiWidget::frameSubmitted,owner,[this] {
            // Advance after the previous submission instead of competing with
            // it on an independent 16ms clock. Keep the timer as a fallback
            // for interaction states that do not produce a new frame.
            if(needsAnimationTick()) timer.start(0);
        });
        QObject::connect(canvas,&RhiSceneWidget::renderingError,owner,&DvdSceneWidget::sceneError);
        coverUploadTimer.setSingleShot(true);
        coverUploadTimer.setInterval(16);
        QObject::connect(&coverUploadTimer,&QTimer::timeout,owner,[this] { applyReadyCovers(); });
        QObject::connect(&covers,&CoverTextureCache::textureReady,owner,[this](const QString &key) {
            const auto texture=covers.find(key);
            if(!texture || !factory) return;
            readyCovers.append({key,texture});
            if(!coverUploadTimer.isActive()) coverUploadTimer.start();
            const auto warning=covers.error(key);
            if(!warning.isEmpty()) emit owner->coverWarning(warning);
        });
    }

    void applyReadyCovers()
    {
        if(!factory) {
            readyCovers.clear();
            return;
        }
        const auto selectedKey=coverKeys.value(interaction.selectedId());
        const auto selected=std::find_if(readyCovers.begin(),readyCovers.end(),
            [&selectedKey](const auto &cover) { return cover.key==selectedKey; });
        if(selected!=readyCovers.end()) std::rotate(readyCovers.begin(),selected,selected+1);

        // Leave room between batches for the renderer to create textures and mipmaps.
        constexpr int maxCoversPerBatch=4;
        int applied=0;
        while(!readyCovers.isEmpty() && applied<maxCoversPerBatch) {
            const auto cover=readyCovers.takeFirst();
            bool changed=false;
            for(const auto &[id,instance]:cases) {
                if(coverKeys.value(id)!=cover.key) continue;
                factory->setCover(*scene,instance,cover.texture);
                changed=true;
            }
            if(changed) ++applied;
        }
        if(applied>0) canvas->update();
        if(!readyCovers.isEmpty()) coverUploadTimer.start();
    }

    void playSound(Sound sound)
    {
        if(!owner->isVisible()) return;
        switch(sound) {
        case Sound::Pull: pullSound.play(); break;
        case Sound::Open: openSound.play(); break;
        case Sound::Close: closeSound.play(); break;
        case Sound::Insert: insertSound.play(); break;
        case Sound::HoverOut:
            if(!hoverOutSound.isPlaying()) hoverOutSound.play();
            break;
        case Sound::HoverIn:
            if(!hoverInSound.isPlaying()) hoverInSound.play();
            break;
        }
    }

    double now() const { return double(clock.nsecsElapsed())/1e9; }
    void updateFocusDistance()
    {
        // Measure the authored geometry in camera space at the normal viewing
        // distance. Narrow panes keep a readable closed cover instead of zooming
        // out until an open case fits.
        const float focal=std::max(1,canvas->height())/(2*std::tan(camera.verticalFov*3.14159265f/360));
        constexpr float margin=16;
        expansionFits=!openPoints.empty();
        for(const auto &point:openPoints) {
            const float depth=0.19f-point.z();
            const float x=canvas->width()*0.5f+focal*(point.x()+0.0075f)/depth;
            if(depth<=0 || x<margin || x>canvas->width()-margin) expansionFits=false;
        }
        float distance=0.19f;
        if(!expansionFits) {
            for(const auto &point:closedPoints) {
                distance=std::max(distance,point.z()+focal*std::abs(point.x()-closedCenterX)
                    /std::max(1.0f,canvas->width()*0.5f-margin));
            }
        }
        interaction.setFocusDistance(distance);
        interaction.setFocusHorizontalOffset(expansionFits?0.0075f:-closedCenterX);
        if(!expansionFits && owner->isExpanded()) {
            interaction.toggleOpen(now());
            emit owner->expansionBlocked();
        }
    }

    bool shelfMoving() const
    {
        return std::abs(shelfOffset-shelfTargetOffset)>1e-5f;
    }

    bool needsAnimationTick() const
    {
        return owner->isVisible() && !owner->window()->isMinimized()
            && (interaction.active() || shelfMoving() || !caseFades.empty() || !layoutOffsets.isEmpty()
                || (refreshSnapshot && refreshSnapshot->isVisible()) || std::any_of(cases.begin(),cases.end(),
                [](const auto &entry) { return entry.second.hasLocalVideo; }));
    }

    void restoreResolution()
    {
        restoreResolutionTimer.stop();
        if(motionBufferSize.isEmpty()) return;
        motionBufferSize={};
        canvas->setFixedColorBufferSize(QSize());
    }

    void updateMotionResolution()
    {
        if(motionRenderPixelBudget<=0 || !owner->isVisible() || owner->window()->isMinimized()) {
            restoreResolution();
            return;
        }
        // Downsampling the moving shelf makes thin gaps between cases shimmer.
        if(shelfMoving() || (moved && dragButton==Qt::MiddleButton)) {
            restoreResolution();
            return;
        }
        const auto selected=cases.find(interaction.selectedId());
        const bool caseMoving=selected!=cases.end() && interaction.active(selected->second);
        const bool rotating=moved && dragButton==Qt::RightButton;
        if(!caseMoving && !rotating) {
            if(!motionBufferSize.isEmpty() && !restoreResolutionTimer.isActive())
                restoreResolutionTimer.start();
            return;
        }
        restoreResolutionTimer.stop();
        const QSize fullSize=canvas->size()*canvas->devicePixelRatioF();
        const double pixels=double(fullSize.width())*fullSize.height();
        if(pixels<=motionRenderPixelBudget) {
            restoreResolution();
            return;
        }
        const QSize size=fullSize*std::sqrt(motionRenderPixelBudget/pixels);
        if(size!=motionBufferSize) {
            motionBufferSize=size;
            canvas->setFixedColorBufferSize(size);
        }
    }

    void updateTimer()
    {
        updateMotionResolution();
        const bool active=needsAnimationTick();
        if(active && !timer.isActive()) {
            if(lastTick<=0) lastTick=now();
            timer.start(16);
        }
        else if(!active) timer.stop();
        if(!active) lastTick=0;
    }

    void notify()
    {
        const auto selected=interaction.selectedId();
        const auto state=DvdInteractionController::stateName(interaction.state());
        if(selected!=lastSelection) {
            lastSelection=selected;
            emit owner->selectionChanged(selected);
        }
        if(state!=lastState) {
            lastState=state;
            emit owner->stateChanged(state);
        }
        const bool expanded=owner->isExpanded();
        if(expanded!=lastExpanded) {
            lastExpanded=expanded;
            if(!expanded) canvas->setCursor(Qt::ArrowCursor);
            emit owner->expandedChanged(expanded);
        }
        if(shelfOffset!=lastShelfOffset || shelfTargetOffset!=lastShelfTargetOffset) {
            lastShelfOffset=shelfOffset; lastShelfTargetOffset=shelfTargetOffset;
            emit owner->shelfOffsetChanged();
        }
        emit owner->presentationChanged();
    }

    float shelfHalfWidth(int margin=0) const
    {
        const float width=std::max(1,canvas->width())+2.0f*margin;
        return camera.distance*std::tan(camera.verticalFov*3.14159265f/360)
            *width/std::max(1,canvas->height());
    }

    std::pair<float,float> shelfBounds(int margin=0) const
    {
        const float aspect=(std::max(1,canvas->width())+2.0f*margin)
            /std::max(1,canvas->height());
        const auto matrices=camera.matrices(aspect);
        if(!matrices) {
            const float halfWidth=shelfHalfWidth(margin)+caseEdgeMargin;
            return {-halfWidth,halfWidth};
        }
        const auto &projection=matrices->viewProjection;
        const auto center=projection*QVector4D(0,defaultCameraHeight,-caseDepth/2,1);
        const auto alongShelf=projection*QVector4D(1,0,0,0);
        const auto alongHeight=projection*QVector4D(0,defaultCameraHeight,0,0);
        const auto alongDepth=projection*QVector4D(0,0,caseDepth/2,0);
        float left=-camera.farPlane,right=camera.farPlane;
        for(const float sign:{1.0f,-1.0f}) {
            // Clip w +/- x is linear along the shelf. Use the outer bound
            // over the box so its back edge stays loaded as the camera turns.
            const float centerDistance=center.w()+sign*center.x()
                +std::abs(alongHeight.w()+sign*alongHeight.x())
                +std::abs(alongDepth.w()+sign*alongDepth.x());
            const float slope=alongShelf.w()+sign*alongShelf.x();
            if(slope>0) left=std::max(left,-centerDistance/slope);
            if(slope<0) right=std::min(right,-centerDistance/slope);
        }
        return {left-caseEdgeMargin,right+caseEdgeMargin};
    }

    void positionInitialShelf()
    {
        const float midpoint=(shelf.items().size()-1)*DvdShelfController::spacing*0.5f;
        shelfOffset=shelfTargetOffset=shelf.clampShelfOffset(std::min(shelfHalfWidth(),midpoint));
    }

    Transform shelfHome(int index,float left,float right) const
    {
        auto home=DvdCaseFactory::shelfTransform(index);
        // An open case can outlive its slot. Send it just past the edge if
        // the slot has since scrolled away.
        home.translation.setX(std::clamp(home.translation.x()-shelfOffset,
            left-DvdShelfController::spacing,right+DvdShelfController::spacing));
        return home;
    }

    void updateHome(DvdCaseInstance &instance,int index,float left,float right)
    {
        auto home=shelfHome(index,left,right);
        if(instance.stableId!=interaction.selectedId()) {
            const float offset=layoutOffsets.value(instance.stableId);
            if(offset!=0) home.translation.setX(home.translation.x()
                +offset*(1-transitionProgress(now(),layoutStart,layoutDuration)));
        }
        interaction.setHome(instance,home);
    }

    void updateHomes()
    {
        const auto [left,right]=shelfBounds(unloadMargin);
        for(auto &[id,instance]:cases)
            updateHome(instance,shelf.indexOf(id),left,right);
    }

    void removeCase(std::map<QString,DvdCaseInstance>::iterator it,bool fade=false)
    {
        for(const auto primitive:it->second.primitives) primitiveIds.remove(primitive);
        const auto root=it->second.root;
        if(fade) caseFades.insert_or_assign(root,CaseFade{now(),true});
        else {
            caseFades.erase(root);
            scene->removeNode(root);
        }
        coverKeys.remove(it->first);
        layoutOffsets.remove(it->first);
        cases.erase(it);
    }

    bool refreshing() const
    {
        return !caseFades.empty() || !layoutOffsets.isEmpty()
            || (refreshSnapshot && refreshSnapshot->isVisible());
    }

    void captureRefreshSnapshot()
    {
        QPixmap snapshot=QPixmap::fromImage(canvas->grabFramebuffer());
        if(snapshot.isNull()) return;
        if(refreshSnapshot && refreshSnapshot->isVisible()) {
            const auto previous=refreshSnapshot->pixmap();
            QPainter painter(&snapshot);
            painter.setOpacity(refreshOpacity->opacity());
            painter.drawPixmap(QRectF(QPointF(),snapshot.deviceIndependentSize()),previous,
                QRectF(previous.rect()));
        }
        if(!refreshSnapshot) {
            refreshSnapshot=new QLabel(owner);
            refreshSnapshot->setObjectName(QStringLiteral("ShelfRefreshSnapshot"));
            refreshSnapshot->setAttribute(Qt::WA_TransparentForMouseEvents);
            refreshSnapshot->setScaledContents(true);
            refreshOpacity=new QGraphicsOpacityEffect(refreshSnapshot);
            refreshSnapshot->setGraphicsEffect(refreshOpacity);
        }
        refreshSnapshot->setGeometry(canvas->geometry());
        refreshSnapshot->setPixmap(snapshot);
        refreshSnapshot->raise();
        refreshOpacity->setOpacity(1);
        refreshSnapshot->show();
        snapshotStarted=now();
        crossFadeStarted.reset();
    }

    void finishCaseTransitions()
    {
        layoutOffsets.clear();
        for(const auto &[root,fade]:caseFades) {
            if(fade.leaving) scene->removeNode(root);
            else scene->setOpacity(root,1);
        }
        caseFades.clear();
    }

    void finishRefresh()
    {
        finishCaseTransitions();
        if(refreshSnapshot) {
            refreshSnapshot->hide();
            refreshSnapshot->clear();
        }
    }

    void advanceRefresh(double time)
    {
        for(auto it=caseFades.begin();it!=caseFades.end();) {
            const auto [root,fade]=*it;
            const float progress=transitionProgress(time,fade.start,caseFadeDuration);
            if(fade.leaving && progress>=1) scene->removeNode(root);
            else scene->setOpacity(root,fade.leaving?1-progress:progress);
            if(progress>=1) it=caseFades.erase(it);
            else ++it;
        }
        if(!refreshSnapshot || !refreshSnapshot->isVisible()) return;
        if(!crossFadeStarted && (owner->pendingCovers()==0 || time-snapshotStarted>=0.24))
            crossFadeStarted=time;
        if(!crossFadeStarted) return;
        const float progress=transitionProgress(time,*crossFadeStarted,crossFadeDuration);
        refreshOpacity->setOpacity(1-progress);
        if(progress>=1) {
            refreshSnapshot->hide();
            refreshSnapshot->clear();
        }
    }

    void refreshVisible(const DvdShelfController *previous=nullptr)
    {
        if(!factory) return;
        const auto [left,right]=shelfBounds(preloadMargin);
        const auto [start,count]=shelf.visibleRange(shelfOffset+(left+right)/2,(right-left)/2);
        const auto [retainLeft,retainRight]=shelfBounds(unloadMargin);
        QSet<QString> desired;
        for(int i=start;i<start+count;++i) desired.insert(shelf.items()[i].stableId);
        if(!interaction.selectedId().isEmpty()) desired.insert(interaction.selectedId());
        for(auto it=cases.begin();it!=cases.end();) {
            const int index=shelf.indexOf(it->first);
            const float x=index*DvdShelfController::spacing-shelfOffset;
            if((x>=retainLeft && x<=retainRight) || layoutOffsets.contains(it->first))
                desired.insert(it->first);
            const auto &instance=it->second;
            if(!desired.contains(it->first) && (!interaction.active(instance) || instance.hoverAnimating)) {
                removeCase(it++);
            } else ++it;
        }
        // Submit the selected and nearest cases first. QSet iteration is arbitrary
        // and used to let off-screen prefetches occupy the first decode workers.
        auto ordered=desired.values();
        const auto selected=interaction.selectedId();
        std::sort(ordered.begin(),ordered.end(),[&](const QString &a,const QString &b) {
            if(a==selected || b==selected) return a==selected && b!=selected;
            const float da=std::abs(shelf.indexOf(a)*DvdShelfController::spacing-shelfOffset);
            const float db=std::abs(shelf.indexOf(b)*DvdShelfController::spacing-shelfOffset);
            return da==db?shelf.indexOf(a)<shelf.indexOf(b):da<db;
        });
        for(const auto &id:ordered) {
            const int index=shelf.indexOf(id);
            if(index<0) continue;
            const auto &item=shelf.items()[index];
            auto it=cases.find(id);
            const bool focused=id==selected;
            const bool hasCoverKey=coverKeys.contains(id);
            const bool request=!hasCoverKey || (focused && id!=focusedCoverId);
            const auto cover=request?covers.requestOriginal(item.coverPath,item.alternateCoverPath,focused)
                :CoverTextureCache::Request{coverKeys.value(id),covers.placeholder()};
            if(it==cases.end()) {
                auto instance=factory->create(*scene,item,index,cover.texture);
                updateHome(instance,index,retainLeft,retainRight);
                if(previous && previous->indexOf(id)<0) {
                    scene->setOpacity(instance.root,0);
                    caseFades.emplace(instance.root,CaseFade{layoutStart+layoutDuration/2,false});
                }
                for(const auto primitive:instance.primitives) primitiveIds.insert(primitive,id);
                coverKeys.insert(id,cover.key);
                cases.emplace(id,std::move(instance));
            } else {
                interaction.setDiscHasLocalVideo(it->second,item.hasLocalVideo,now());
                if(!hasCoverKey || coverKeys.value(id)!=cover.key) {
                    coverKeys.insert(id,cover.key);
                    // Keep an existing image while a replacement file is
                    // decoding; cached errors and explicit empty paths still
                    // replace it with the placeholder deterministically.
                    if(cover.key.isEmpty() || covers.find(cover.key))
                        factory->setCover(*scene,it->second,cover.texture);
                }
            }
        }
        focusedCoverId=selected;
        const QSet<QString> activeCoverKeys(coverKeys.cbegin(),coverKeys.cend());
        covers.retainRequests(activeCoverKeys);
        readyCovers.removeIf([&activeCoverKeys](const auto &cover) {
            return !activeCoverKeys.contains(cover.key);
        });
        for(const auto &[id,instance]:cases) factory->updateSparkle(*scene,instance,now());
    }

    void tick()
    {
        updateFocusDistance();
        const auto time=now();
        const auto before=scene->revision();
        const double dt=std::max(0.0,time-lastTick);
        lastTick=time;
        const bool shelfChanged=shelfMoving();
        if(shelfChanged) {
            float x=shelfOffset+(shelfTargetOffset-shelfOffset)*float(1-std::exp(-dt*16));
            if(std::abs(x-shelfTargetOffset)<1e-5f) x=shelfTargetOffset;
            shelfOffset=x;
        }
        const bool layoutChanged=!layoutOffsets.isEmpty();
        if(layoutChanged && time>=layoutStart+layoutDuration) layoutOffsets.clear();
        if(shelfChanged || layoutChanged) updateHomes();
        advanceRefresh(time);
        const auto previousSelection=interaction.selectedId();
        const bool wasAnimating=interaction.active();
        interaction.advance(camera,time);
        interaction.followCamera(camera);
        refreshVisible();
        if(shelfChanged || layoutChanged || previousSelection!=interaction.selectedId()
            || (owner->isExpanded() && wasAnimating))
            refreshHover();
        if(scene->revision()!=before) canvas->update();
        notify();
        updateTimer();
    }

    std::optional<RayHit> pick(const QPointF &point) const
    {
        const auto ray=camera.ray(point,canvas->size());
        if(!ray) return {};
        // An open shell's bounding box contains the disc. Resolve its actual
        // surface so a tilted disc cannot be mistaken for the box around it.
        const auto mode=owner->isExpanded()?RaycastMode::Triangles:RaycastMode::Bounds;
        if(caseFades.empty()) return raycast(*scene,*ray,mode);
        return raycast(*scene,*ray,mode,
            [this](NodeId node) { return primitiveIds.contains(node); });
    }

    bool hitsSelectedDisc(const RayHit &hit) const
    {
        const auto selected=cases.find(interaction.selectedId());
        if(selected==cases.end() || !selected->second.expanded) return false;
        const auto *node=scene->node(hit.node);
        return node && node->parent==selected->second.disc;
    }

    void updateDiscCursor(const std::optional<RayHit> &hit)
    {
        const auto cursor=hit && hitsSelectedDisc(*hit)?Qt::PointingHandCursor:Qt::ArrowCursor;
        if(canvas->cursor().shape()!=cursor) canvas->setCursor(cursor);
    }

    QString hit(const QPointF &point) const
    {
        const auto result=pick(point);
        return result?primitiveIds.value(result->node):QString();
    }

    void refreshHover()
    {
        if(!hoverPositionValid || dragButton!=Qt::NoButton) return;
        const auto result=pick(hoverPosition);
        const auto id=result?primitiveIds.value(result->node):QString();
        interaction.hover(id,now());
        updateDiscCursor(result);
    }

    void refreshPresentation(const DvdShelfController *previous=nullptr)
    {
        updateFocusDistance();
        interaction.followCamera(camera);
        updateHomes();
        refreshVisible(previous);
        canvas->update();
        refreshHover();
        notify();
        updateTimer();
    }
};

DvdSceneWidget::DvdSceneWidget(QWidget *parent):QWidget(parent),d(std::make_unique<Impl>(this)) {}
DvdSceneWidget::~DvdSceneWidget() { d->timer.stop(); }

bool DvdSceneWidget::setModel(std::shared_ptr<const ModelAsset> model)
{
    QSet<QString> names;
    if(model) for(const auto &node:model->nodes) names.insert(node.name);
    if(!model || !names.contains("back") || !names.contains("front")
        || !names.contains("spine") || !names.contains("disc")) {
        emit sceneError(QStringLiteral("DVD model requires back/spine/front/disc nodes"));
        return false;
    }
    d->interaction.reset();
    d->finishRefresh();
    d->cases.clear();
    d->primitiveIds.clear();
    d->coverKeys.clear();
    d->scene->clear();
    d->closedPoints.clear(); d->openPoints.clear();
    const auto rotation=QQuaternion::fromAxisAndAngle(0,1,0,-90);
    const auto pivot=rotation.rotatedVector({-0.006707f,0,-0.000293f});
    for(const bool open:{false,true}) {
        std::vector<QMatrix4x4> matrices;
        auto &points=open?d->openPoints:d->closedPoints;
        for(const auto &node:model->nodes) {
            auto transform=node.transform;
            if(open && (node.name=="front" || node.name=="spine"))
                transform.rotation=QQuaternion::fromAxisAndAngle(0,1,0,-90);
            const auto matrix=node.parent<0?transform.matrix():matrices.at(node.parent)*transform.matrix();
            matrices.push_back(matrix);
            if(node.name=="disc") continue;
            for(const auto &primitive:node.primitives) if(primitive.mesh)
                for(const auto &vertex:primitive.mesh->vertices)
                    points.push_back(rotation.rotatedVector(matrix.map(
                        {vertex.position[0],vertex.position[1],vertex.position[2]}))-pivot);
        }
    }
    float left=1e20f,right=-1e20f;
    for(const auto &point:d->closedPoints) { left=std::min(left,point.x()); right=std::max(right,point.x()); }
    d->closedCenterX=d->closedPoints.empty()?0:(left+right)*0.5f;
    d->factory=std::make_unique<DvdCaseFactory>(std::move(model));
    d->updateFocusDistance();
    d->refreshVisible();
    d->canvas->update();
    d->notify();
    for(const auto &item:d->shelf.items())
        if(item.selected) { focusItem(item.stableId); break; }
    return true;
}

bool DvdSceneWidget::setItems(QList<DvdItemViewModel> items,bool animateChanges)
{
    DvdShelfController next;
    QString error;
    if(!next.setItems(std::move(items),&error)) { emit sceneError(error); return false; }
    const auto &previous=d->shelf;
    const bool initial=previous.items().isEmpty();
    QList<QString> beforeOrder,afterOrder;
    for(const auto &item:previous.items()) {
        if(next.indexOf(item.stableId)>=0) beforeOrder.append(item.stableId);
    }
    for(const auto &item:next.items()) {
        if(previous.indexOf(item.stableId)>=0) afterOrder.append(item.stableId);
    }
    const auto removed=previous.items().size()-beforeOrder.size();
    const auto inserted=next.items().size()-afterOrder.size();
    qsizetype reordered=0;
    for(qsizetype i=0;i<beforeOrder.size();++i)
        if(beforeOrder[i]!=afterOrder[i]) ++reordered;
    const auto changes=removed+inserted+reordered;
    const auto selected=d->interaction.selectedId();
    const bool selectionSurvives=!selected.isEmpty() && next.indexOf(selected)>=0;

    QString anchor=selectionSurvives?selected:QString();
    if(changes && anchor.isEmpty()) {
        float nearest=d->shelfHalfWidth();
        for(const auto &[id,instance]:d->cases) {
            const float distance=std::abs(instance.home.translation.x());
            if(distance<=nearest && next.indexOf(id)>=0) {
                nearest=distance;
                anchor=id;
            }
        }
    }
    const bool animate=animateChanges && changes && (!initial || d->refreshing())
        && isVisible() && d->factory;
    const bool crossFade=animate && (changes>localChangeLimit || d->refreshing());
    const bool animateCases=animate && !crossFade;
    if(crossFade) {
        d->captureRefreshSnapshot();
        d->finishCaseTransitions();
    } else if(changes) {
        d->finishRefresh();
    }

    if(changes) {
        if(anchor.isEmpty()) {
            d->shelfOffset=d->shelfTargetOffset=next.clampShelfOffset(
                std::min(d->shelfHalfWidth(),
                    (next.items().size()-1)*DvdShelfController::spacing*0.5f));
        } else {
            const float shift=(next.indexOf(anchor)-previous.indexOf(anchor))*DvdShelfController::spacing;
            d->shelfOffset=d->shelfTargetOffset=next.clampShelfOffset(d->shelfOffset+shift);
        }
        d->initialShelfPosition=initial || next.items().isEmpty();
    }
    auto oldShelf=std::exchange(d->shelf,std::move(next));
    d->coverKeys.clear(); // re-check path versions after an explicit data update
    for(auto it=d->cases.begin();it!=d->cases.end();) {
        if(d->shelf.indexOf(it->first)<0) d->removeCase(it++,animateCases);
        else ++it;
    }
    if(!selected.isEmpty() && !selectionSurvives) d->interaction.reset();
    if(animateCases) {
        d->layoutStart=d->now()+(removed?caseFadeDuration*0.8:0);
        const auto [left,right]=d->shelfBounds(unloadMargin);
        for(const auto &[id,instance]:d->cases) {
            if(id==selected) continue;
            const auto home=d->shelfHome(d->shelf.indexOf(id),left,right);
            const float distance=instance.home.translation.x()-home.translation.x();
            if(std::abs(distance)>1e-5f) d->layoutOffsets.insert(id,distance);
        }
    }
    d->refreshPresentation(animateCases?&oldShelf:nullptr);
    for(const auto &item:d->shelf.items())
        if(item.selected) { focusItem(item.stableId); break; }
    return true;
}

bool DvdSceneWidget::updateItem(const DvdItemViewModel &item)
{
    auto items=d->shelf.items();
    const auto index=d->shelf.indexOf(item.stableId);
    if(index<0) return false;
    items[index]=item;
    return setItems(std::move(items));
}

bool DvdSceneWidget::focusItem(const QString &id)
{
    d->updateFocusDistance();
    if(!d->factory || d->shelf.indexOf(id)<0) return false;
    const float slot=d->shelf.indexOf(id)*DvdShelfController::spacing;
    const auto [left,right]=d->shelfBounds();
    const float localX=slot-d->shelfOffset;
    if(!d->cases.contains(id)
        || (id!=selectedId() && (localX<left || localX>right)))
        setShelfOffset(slot,true);
    const bool result=d->interaction.select(id,d->camera,d->now());
    d->refreshVisible();
    d->notify();
    d->canvas->update();
    d->updateTimer();
    return result;
}
void DvdSceneWidget::returnToShelf()
{
    d->interaction.returnToShelf(d->now());
    d->notify();
    d->updateTimer();
}
bool DvdSceneWidget::canExpand() const { return d->expansionFits; }
void DvdSceneWidget::toggleOpen()
{
    d->updateFocusDistance();
    if(!isExpanded() && !canExpand() && state()==DvdInteractionController::State::Focused) {
        emit expansionBlocked();
        return;
    }
    d->interaction.toggleOpen(d->now()); d->notify(); d->updateTimer();
}
bool DvdSceneWidget::isExpanded() const
{
    const auto it=d->cases.find(selectedId());
    return it!=d->cases.end() && it->second.expanded;
}
bool DvdSceneWidget::isFullyExpanded() const
{
    const auto it=d->cases.find(selectedId());
    return it!=d->cases.end() && it->second.expanded
        && d->interaction.state()==DvdInteractionController::State::Focused
        && !d->interaction.active(it->second);
}
bool DvdSceneWidget::isNearlyClosed() const
{
    const auto it=d->cases.find(selectedId());
    if(it==d->cases.end() || it->second.expanded) return false;
    // Use the actual animated pose, so interruptions and slow frames do not
    // reveal overlays while the lid is still visibly open.
    const float minimumDot=std::cos(8.0f*3.14159265f/360.0f);
    for(const auto hinge:{it->second.back,it->second.spine,it->second.front}) {
        const auto *node=d->scene->node(hinge);
        if(!node) return false;
        const auto &rotation=node->transform.rotation;
        const float alignment=hinge==it->second.back && it->second.backFolded
            ? rotation.y() : rotation.scalar();
        if(std::abs(alignment)<minimumDot)
            return false;
    }
    return true;
}
std::optional<QRectF> DvdSceneWidget::selectedFrontRect() const
{
    const auto it=d->cases.find(selectedId());
    if(it==d->cases.end()) return {};
    const auto viewport=d->canvas->size();
    const auto matrices=d->camera.matrices(viewport);
    if(!matrices) return {};
    QPointF lower(1e20,1e20),upper(-1e20,-1e20);
    bool found=false;
    for(const auto part:it->second.coverPrimitives) {
        const auto *node=d->scene->node(part);
        if(!node) return {};
        if(node->parent!=it->second.front || !node->mesh) continue;
        const auto world=d->scene->worldMatrix(part);
        for(const auto &vertex:node->mesh->vertices) {
            const auto point=matrices->project(world->map({vertex.position[0],vertex.position[1],vertex.position[2]}),viewport);
            if(!point) return {};
            lower.setX(std::min(lower.x(),point->x())); lower.setY(std::min(lower.y(),point->y()));
            upper.setX(std::max(upper.x(),point->x())); upper.setY(std::max(upper.y(),point->y()));
            found=true;
        }
    }
    return found?std::optional<QRectF>(QRectF(lower,upper)):std::nullopt;
}
std::optional<QPointF> DvdSceneWidget::selectedDiscCenter() const
{
    const auto it=d->cases.find(selectedId());
    if(it==d->cases.end()) return {};
    const auto world=d->scene->worldMatrix(it->second.disc);
    return world?d->camera.project(world->map(QVector3D()),d->canvas->size()):std::nullopt;
}
std::optional<QRectF> DvdSceneWidget::selectedCaseRect() const
{
    const auto it=d->cases.find(selectedId());
    if(it==d->cases.end()) return {};
    const auto viewport=d->canvas->size();
    const auto matrices=d->camera.matrices(viewport);
    if(!matrices) return {};
    QPointF lower(1e20,1e20),upper(-1e20,-1e20);
    bool found=false;
    for(const auto part:it->second.primitives) {
        const auto *node=d->scene->node(part);
        if(!node) return {};
        if(node->parent==it->second.disc || !node->mesh) continue;
        const auto world=d->scene->worldMatrix(part);
        for(const auto &vertex:node->mesh->vertices) {
            const auto point=matrices->project(world->map({vertex.position[0],vertex.position[1],vertex.position[2]}),viewport);
            if(!point) return {};
            lower.setX(std::min(lower.x(),point->x())); lower.setY(std::min(lower.y(),point->y()));
            upper.setX(std::max(upper.x(),point->x())); upper.setY(std::max(upper.y(),point->y()));
            found=true;
        }
    }
    return found?std::optional<QRectF>(QRectF(lower,upper)):std::nullopt;
}
std::optional<QPointF> DvdSceneWidget::selectedSpineCenter() const
{
    const auto it=d->cases.find(selectedId());
    if(it==d->cases.end()) return {};
    const auto world=d->scene->worldMatrix(it->second.spine);
    return world?d->camera.project(world->map(QVector3D(0.006707f,0,0)),d->canvas->size()):std::nullopt;
}
float DvdSceneWidget::shelfOffset() const { return d->shelfOffset; }
std::optional<QPointF> DvdSceneWidget::selectedInfoAnchor() const
{
    const auto it=d->cases.find(selectedId());
    if(it==d->cases.end()) return {};
    const auto *front=d->scene->node(it->second.front);
    if(!front) return {};
    // Legacy frontInfoAnchor was a sibling of front under spine, rather than
    // the center of the front mesh. It follows the spine's rotation only.
    const auto local=front->transform.translation+QVector3D(0.0675f,0,0);
    const auto world=d->scene->worldMatrix(it->second.spine);
    return world?d->camera.project(world->map(local),d->canvas->size()):std::nullopt;
}
float DvdSceneWidget::shelfTargetOffset() const { return d->shelfTargetOffset; }
void DvdSceneWidget::setShelfOffset(float x,bool immediate)
{
    d->initialShelfPosition=false;
    d->shelfTargetOffset=d->shelf.clampShelfOffset(x);
    if(immediate) {
        d->shelfOffset=d->shelfTargetOffset;
        d->refreshPresentation();
    } else {
        d->notify();
        d->updateTimer();
    }
}
void DvdSceneWidget::scrollShelf(float steps)
{
    if(!std::isfinite(steps) || steps==0) return;
    d->interaction.returnToShelf(d->now(),scrollCloseSpeed);
    setShelfOffset(d->shelfTargetOffset+steps*3*DvdShelfController::spacing);
}
void DvdSceneWidget::scrollToIndex(int index)
{
    d->finishRefresh();
    setShelfOffset(index*DvdShelfController::spacing,true);
}
void DvdSceneWidget::setDarkTheme(bool dark)
{
    d->canvas->setClearColor(QColor(dark?"#151c2b":"#eef1f7"));
}
void DvdSceneWidget::setMotionRenderPixelBudget(int maxPixels)
{
    d->motionRenderPixelBudget=maxPixels;
    d->updateMotionResolution();
}
void DvdSceneWidget::setCoverBudget(quint64 bytes)
{
    d->covers.setBudget(bytes);
}
QString DvdSceneWidget::selectedId() const { return d->interaction.selectedId(); }
DvdInteractionController::State DvdSceneWidget::state() const { return d->interaction.state(); }
int DvdSceneWidget::itemCount() const { return int(d->shelf.items().size()); }
int DvdSceneWidget::visibleItemCount() const { return int(d->cases.size()); }
int DvdSceneWidget::pendingCovers() const { return d->covers.pendingCount()+int(d->readyCovers.size()); }
quint64 DvdSceneWidget::cachedCoverBytes() const { return d->covers.bytes(); }
RhiSceneWidget *DvdSceneWidget::renderWidget() const { return d->canvas; }
const QList<DvdItemViewModel> &DvdSceneWidget::items() const { return d->shelf.items(); }

void DvdSceneWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if(d->trackedWindow!=window()) {
        if(d->trackedWindow) d->trackedWindow->removeEventFilter(this);
        d->trackedWindow=window();
        d->trackedWindow->installEventFilter(this);
    }
    d->tick();
}
void DvdSceneWidget::hideEvent(QHideEvent *event)
{
    d->timer.stop();
    d->restoreResolution();
    QWidget::hideEvent(event);
}

bool DvdSceneWidget::eventFilter(QObject *object,QEvent *event)
{
    if(object==d->trackedWindow && event->type()==QEvent::WindowStateChange)
        QTimer::singleShot(0,this,[this] { d->tick(); });
    if(object!=d->canvas) return QWidget::eventFilter(object,event);
    switch(event->type()) {
    case QEvent::Resize:
        if(d->refreshSnapshot) d->refreshSnapshot->setGeometry(d->canvas->geometry());
        if(d->initialShelfPosition) d->positionInitialShelf();
        d->refreshPresentation();
        break;
    case QEvent::MouseButtonPress: {
        const auto *mouse=static_cast<QMouseEvent *>(event);
        d->dragButton=mouse->button();
        d->pressPosition=d->lastPosition=mouse->position();
        d->moved=false;
        d->lastDragTime=d->now();
        d->dragVelocity=0;
        if(d->dragButton==Qt::LeftButton && d->shelfMoving())
            setShelfOffset(d->shelfOffset,true);
        if(d->dragButton!=Qt::LeftButton) d->canvas->setCursor(Qt::ArrowCursor);
        d->canvas->setFocus();
        return true;
    }
    case QEvent::MouseMove: {
        const auto *mouse=static_cast<QMouseEvent *>(event);
        const auto delta=mouse->position()-d->lastPosition;
        d->lastPosition=mouse->position();
        if((mouse->position()-d->pressPosition).manhattanLength()>5) d->moved=true;
        if(d->dragButton==Qt::RightButton && d->moved) {
            d->camera.yaw=std::clamp(d->camera.yaw-float(delta.x())*0.15f,-15.0f,15.0f);
            d->camera.pitch=std::clamp(d->camera.pitch-float(delta.y())*0.15f,-10.0f,10.0f);
            d->canvas->setCamera(d->camera);
            d->refreshPresentation();
        } else if((d->dragButton==Qt::MiddleButton || d->dragButton==Qt::LeftButton) && d->moved) {
            const float unitsPerPixel=2*d->shelfHalfWidth()/std::max(1,d->canvas->width());
            if(delta.x()!=0) d->interaction.returnToShelf(d->now(),scrollCloseSpeed);
            const float distance=-float(delta.x())*unitsPerPixel;
            const double time=d->now();
            d->dragVelocity=distance/float(std::max(0.008,time-d->lastDragTime));
            d->lastDragTime=time;
            setShelfOffset(d->shelfOffset+distance,true);
        } else if(mouse->buttons()==Qt::NoButton) {
            d->hoverPosition=mouse->position();
            d->hoverPositionValid=true;
            d->refreshHover();
            d->updateTimer();
        }
        return true;
    }
    case QEvent::MouseButtonRelease: {
        const auto *mouse=static_cast<QMouseEvent *>(event);
        if(mouse->button()==Qt::LeftButton && d->moved && d->now()-d->lastDragTime<0.1) {
            const float limit=d->shelfHalfWidth();
            setShelfOffset(d->shelfOffset+std::clamp(d->dragVelocity*0.12f,-limit,limit));
        }
        d->dragButton=Qt::NoButton;
        d->updateMotionResolution();
        if(mouse->button()==Qt::LeftButton && !d->moved) {
            const auto hit=d->pick(mouse->position());
            const auto id=hit?d->primitiveIds.value(hit->node):QString();
            if(hit && d->hitsSelectedDisc(*hit)) {
                emit discClicked(id);
                return true;
            }
            if(isExpanded()) {
                const auto &instance=d->cases.at(selectedId());
                if(id==selectedId()) {
                    const auto *node=d->scene->node(hit->node);
                    if(node->parent==instance.front) {
                        toggleOpen();
                    } else if(node->parent==instance.back) {
                        d->interaction.closeToBack(d->now());
                        d->notify();
                        d->updateTimer();
                    } else {
                        return true;
                    }
                    emit dvdClicked(id);
                    return true;
                }
                const auto bounds=selectedCaseRect();
                if(bounds && bounds->contains(mouse->position())) return true;
            }
            if(id.isEmpty()) returnToShelf();
            else {
                if(id==selectedId() && state()==DvdInteractionController::State::Focused) {
                    toggleOpen();
                } else {
                    focusItem(id);
                }
                emit dvdClicked(id);
            }
        } else if(isExpanded() && (mouse->button()==Qt::RightButton || mouse->button()==Qt::MiddleButton)) {
            d->updateDiscCursor(d->pick(mouse->position()));
        }
        return true;
    }
    case QEvent::MouseButtonDblClick: {
        if(isExpanded()) {
            d->moved=true;
            return true;
        }
        const auto *mouse=static_cast<QMouseEvent *>(event);
        const auto id=d->hit(mouse->position());
        if(!id.isEmpty()) { focusItem(id); emit dvdDoubleClicked(id); }
        return true;
    }
    case QEvent::Wheel: {
        const auto *wheel=static_cast<QWheelEvent *>(event);
        d->hoverPosition=wheel->position();
        d->hoverPositionValid=d->canvas->rect().contains(wheel->position().toPoint());
        const bool pixels=!wheel->pixelDelta().isNull();
        const QPoint delta=pixels?wheel->pixelDelta():wheel->angleDelta();
        const int amount=std::abs(delta.y())>=std::abs(delta.x())?delta.y():delta.x();
        const float speed=wheel->modifiers().testFlag(Qt::ShiftModifier)?4.0f:1.0f;
        if(!wheel->modifiers().testFlag(Qt::ControlModifier))
            scrollShelf(-amount*speed/(pixels?60.0f:120.0f));
        return true;
    }
    case QEvent::KeyPress: {
        const auto *key=static_cast<QKeyEvent *>(event);
        if(key->key()==Qt::Key_Escape) { returnToShelf(); return true; }
        if(key->key()==Qt::Key_Left || key->key()==Qt::Key_Right) {
            const float direction=key->key()==Qt::Key_Left?-1.0f:1.0f;
            d->interaction.returnToShelf(d->now(),scrollCloseSpeed);
            const int index=qRound(d->shelfTargetOffset/DvdShelfController::spacing);
            setShelfOffset((index+direction)*DvdShelfController::spacing);
            return true;
        }
        if(key->key()==Qt::Key_Home || key->key()==Qt::Key_End) {
            d->interaction.returnToShelf(d->now(),scrollCloseSpeed);
            scrollToIndex(key->key()==Qt::Key_Home?0:int(d->shelf.items().size())-1);
            return true;
        }
        break;
    }
    case QEvent::Enter:
        d->hoverPosition=static_cast<QEnterEvent *>(event)->position();
        d->hoverPositionValid=true;
        d->refreshHover(); d->updateTimer(); break;
    case QEvent::Leave:
        d->hoverPositionValid=false;
        d->interaction.hover({},d->now());
        d->canvas->setCursor(Qt::ArrowCursor);
        d->updateTimer(); break;
    default:break;
    }
    return QWidget::eventFilter(object,event);
}
} // namespace darkeye::dvd_scene
