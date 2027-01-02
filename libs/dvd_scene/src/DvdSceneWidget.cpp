#include "dvd_scene/DvdSceneWidget.h"
#include "dvd_scene/DvdModelAsset.h"
#include "dvd_scene/CoverTextureCache.h"
#include "dvd_scene/DvdFrameScheduler.h"
#include "dvd_scene/DvdShelfController.h"
#include "DvdSceneResources.h"
#include "ShelfStreamPlanner.h"
#include "render3d/Raycaster.h"
#include <QElapsedTimer>
#include <QFile>
#include <QScopeGuard>
#include <QJsonArray>
#include <QMetaMethod>
#include <QGuiApplication>
#include <QScreen>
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
#include <QThread>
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
constexpr double hoverDelay=0.08;
constexpr double cameraResetDuration=0.25;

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
    using Motion=ShelfStreamPlanner::Motion;
    Motion motion=Motion::LayoutReset;
    ShelfStreamPlanner planner;
    QTimer dragIdle,replan,dragFrame,qualityIdle,warmIdle;
    int warmCursor=0,warmStart=0,warmCount=0;

    void restartWarmup() {
        warmIdle.stop();
        warmCursor=warmCount=0;
        if(optimized() && !shelf.items().isEmpty() && owner->isVisible())
            warmIdle.start(1500);
    }

    void warmNext() {
        if(!optimized() || streamSuspended || !owner->isVisible() || !factory
           || !factory->supportsSpine() || shelf.items().isEmpty()) return;
        if(owner->window()->isMinimized() || dragButton!=Qt::NoButton || shelfMoving()
           || previewHeight || cameraReset || interaction.active() || covers.pendingCount()
           || !readyCovers.isEmpty()) {
            warmIdle.start(1000);
            return;
        }
        if(!warmCount) {
            // Bound a pass even for very large libraries. Prefer the current
            // neighborhood so a sequential scan cannot evict the whole cache.
            const int n=int(shelf.items().size());
            warmCount=std::min(n,2048);
            warmStart=std::clamp(shelf.nearest(shelfOffset)-warmCount/4,0,n-warmCount);
        }
        const auto &item=shelf.items()[warmStart+warmCursor];
        const bool trim=(warmCursor+1)%64==0 || warmCursor+1==warmCount;
        if(covers.prewarmSpines(item.coverPath,item.alternateCoverPath,trim)) ++warmCursor;
        if(warmCursor<warmCount) warmIdle.start(40);
    }
    int previewHeight=0;
    double upgradeUntil=0;
    bool upgrading() const {
        return optimized() && !previewHeight && !shelfMoving() && now()<upgradeUntil;
    }
    void resetQuality() {
        qualityIdle.stop();
        upgradeUntil=0;
        previewHeight=0;
    }
    void finishPreview() {
        if(!previewHeight) return;
        resetQuality();
        upgradeUntil=now()+0.5;
        restoreResolution();
        if(!streamSuspended) {
            refreshVisible();
            canvas->requestFrame();
        }
    }
    void updateQuality() {
        if(!optimized()) return;
        const double speed=motion==Motion::DirectDrag ? std::abs(planner.speed)
            : motion==Motion::AnimatedTarget ? 16.*std::abs(shelfTargetOffset-shelfOffset)/DvdShelfController::spacing : 0.;
        const int height=ShelfStreamPlanner::previewHeight(speed);
        if(!height) return;
        // Hold the fastest tier across short pauses to avoid reallocating the
        // render target on each wheel notch or during inertial deceleration.
        previewHeight=previewHeight ? std::min(height,previewHeight) : height;
        qualityIdle.start(110);
    }
    bool desktopStreaming=false;
    bool optimized() const { return desktopStreaming && streamMode==StreamMode::Predict; }
    std::optional<float> pendingDrag;
    double nextDragFrame=-1;
    void cancelDragFrame() {
        dragFrame.stop();
        pendingDrag.reset();
        nextDragFrame=-1;
    }
    void flushDrag() {
        dragFrame.stop();
        if(!pendingDrag) return;
        const float target=*pendingDrag;
        pendingDrag.reset();
        // Carry fractional milliseconds forward instead of adding timer
        // rounding and event-loop latency to every display interval.
        const double time=now(), period=framePeriod();
        if(time-nextDragFrame>period*0.25) nextDragFrame=time;
        nextDragFrame+=period;
        directDrag=true;
        owner->setShelfOffset(target,true);
        directDrag=false;
    }
    void moveShelf(float delta) {
        covers.noteDrag();
        pendingDrag=shelf.clampShelfOffset(pendingDrag.value_or(shelfOffset)+delta);
        const double time=now();
        // Estimate velocity from input timestamps even when rendering is late.
        planner.sample(*pendingDrag/DvdShelfController::spacing,time,framePeriod());
        const double remaining=nextDragFrame-time;
        if(!optimized() || remaining<=0) flushDrag();
        else if(!dragFrame.isActive()) dragFrame.start(int(std::ceil(remaining*1000)));
    }

    QFile frameLog;
    int visibleMissing=0;
    double lastSubmit=-1,planMs=0;
    quint64 lastUploaded=0;
    void logSubmission() {
        if(!frameLog.isOpen()) return;
        const double time=now()*1000;
        const auto &s=canvas->statistics();
        const auto c=covers.statistics();
        QByteArray row;
        auto add=[&](auto value) { row+=QByteArray::number(value); row+=','; };
        row+=QByteArray::number(time,'f',3)+',';
        add(lastSubmit<0 ? 0 : time-lastSubmit);
        add(s.cpuFrameMs);
        add(planMs); add(c.dragEvents); add(c.plans); add(covers.pendingCount());
        add(readyCovers.size()); add(c.placeholdersOnScreen); add(c.decodes); add(c.diskHits);
        add(visibleMissing); add(previewHeight);
        add(s.textureUploadBytes>=lastUploaded ? s.textureUploadBytes-lastUploaded : s.textureUploadBytes);
        add(s.pixelSize.width()); add(s.pixelSize.height());
        row+=QByteArray::number(shelfOffset/DvdShelfController::spacing);
        frameLog.write(row+'\n');
        lastSubmit=time;
        lastUploaded=s.textureUploadBytes;
        planMs=0;
    }
    double lastPlan=-1;
    int lastDirection=0;
    double framePeriod() const { return 1./std::max(1.,double(currentRefreshRate())); }
    bool directDrag=false,selectingDestination=false,streamSuspended=false;
    QHash<QString,QList<QString>> subscribers;
    QHash<QString,int> priorities,origins;
    struct Sample {
        double demand=0,front=-1,bound=-1,finalBound=-1;
        int origin=2;
        QString version;
        quint64 generation=0;
        bool submitted=false;
    };
    QHash<QString,Sample> waiting;
    quint64 displayGeneration=0;

    bool frontFacing(int index,const std::optional<Camera::Matrices> &matrices) const
    {
        return !matrices || ShelfStreamPlanner::onScreen(*matrices,canvas->size(),
            shelf.center(index)-shelfOffset,shelf.extraHalf(index));
    }

    void bound(const QString &id,const DvdCaseInstance &instance,int origin,bool final)
    {
        if(owner->receiversForStream() && !appliedAt.contains(id)) appliedAt[id]=now()*1000;
        auto it=waiting.find(id);
        if(it==waiting.end() || !instance.displayedCover || instance.displayedCover==covers.placeholder()) return;
        if(it->bound<0 || it->version!=instance.sourceVersion) {
            it->bound=now();
            it->version=instance.sourceVersion;
            it->origin=origin;
        }
        if(final) it->finalBound=now();
    }

    QJsonObject recorded;
    QJsonArray uploadDemands;
    quint64 uploadWindow=0,uploadDraw=0;
    double clockBase=0,lastUpdate=-1;
    QHash<QString,double> requested,appliedAt;
    QHash<QString,QString> requestedKey;
    quint64 staleDiscarded=0,staleApplied=0;
    QList<QJsonObject> confirmed;
    void settleFrame()
    {
        const double time=now()*1000;
        QJsonArray samples;
        for(auto row:confirmed) {
            const auto id=row["id"].toString();
            const double elapsed=std::max(0.,time-row["frontMs"].toDouble());
            row["submitMs"]=elapsed;
            row["hdMs"]=row["final"].toBool()?time:-1.;
            if(row["first"].toBool()) covers.recordSubmission(elapsed,row["origin"].toInt());
            auto it=waiting.find(id);
            if(it!=waiting.end() && double(it->generation)==row["generation"].toDouble()
               && it->version==row["version"].toString()) {
                it->submitted=true;
                if(row["final"].toBool()) waiting.erase(it);
            }
            samples.append(row);
        }
        if(!recorded.isEmpty()) {
            recorded["samples"]=samples;
            recorded["submittedMs"]=time;
            recorded["frame"]=double(canvas->statistics().submittedFrames);
            emit owner->streamFrame(recorded);
        }
    }
    bool awaitingDraw=false;
    quint64 recordedDraw=0,recordedBatch=0,interactionEpoch=0;
    QHash<QString,QString> originalReasons;
    void publishDemands()
    {
        if(!budgeted()) return;
        QHash<NodeId,StreamDemand> demands;
        for(const auto &[id,instance]:cases) {
            const auto key=coverKeys.value(id);
            const auto version=covers.version(key);
            StreamDemand demand{id,version,originalReasons.value(id),interactionEpoch,priorities.value(key,3)};
            for(auto part:instance.coverPrimitives) demands.insert(part,demand);
            for(auto part:instance.discCoverPrimitives) demands.insert(part,demand);
        }
        canvas->setStreamDemands(std::move(demands));
    }
    double deliveryMs=0,readyWaitMs=0;
    int appliedCovers=0;
    QJsonArray deliveryBatches;
    QByteArray experiment;
    QSet<QString> frontMissing;
    QHash<QString,double> deliveryDistance;
    bool combineReady() const {
        return streamMode==StreamMode::Predict && (optimized() || experiment=="combine");
    }
    void noteBatch() {
        if(!owner->receiversForStream()) return;
        double oldest=0;
        const double start=now();
        for(const auto &r:readyCovers)
            if(frontMissing.contains(r.key))
                oldest=std::max(oldest,(start-queuedAt.value(r.key,start))*1000);
        deliveryBatches.append(QJsonObject{{"depth",int(readyCovers.size())},{"oldestVisibleMs",oldest},
                                            {"appliedBefore",appliedCovers},{"ms",start*1000}});
    }
    QHash<QString,double> queuedAt;
    bool budgeted() const { return streamMode>=StreamMode::Budget; }

    void queueCover(CoverTextureCache::Request request)
    {
        if(rejected.contains(request.key)) return;
        for(auto &existing:readyCovers) {
            if(existing.key==request.key) {
                if(!request.preview || existing.preview) existing=std::move(request);
                return;
            }
        }
        queuedAt.insert(request.key,now());
        readyCovers.append(std::move(request));
        if(!awaitingDraw && !coverUploadTimer.isActive()) coverUploadTimer.start(0);
    }

    void resumeDelivery()
    {
        awaitingDraw=false;
        if(!readyCovers.isEmpty() && !coverUploadTimer.isActive()) coverUploadTimer.start(0);
        syncInteraction();
    }

    quint64 uniqueImageBytes() const
    {
        QHash<qint64,quint64> images;
        covers.collectImages(images);
        canvas->collectStreamImages(images);
        for(const auto &request:readyCovers)
            images.insert(request.texture->image.cacheKey(),request.texture->image.sizeInBytes());
        for(const auto &[id,instance]:cases)
            if(auto t=instance.displayedCover) images.insert(t->image.cacheKey(),t->image.sizeInBytes());
        quint64 bytes=0;
        for(auto cost:images) bytes+=cost;
        return bytes;
    }

    void measureFrame()
    {
        confirmed.clear();
        const bool trace=owner->receiversForStream();
        visibleMissing=0;
        if(!trace && !frameLog.isOpen() && waiting.isEmpty()) return;
        const double frame=now();
        const auto matrices=camera.matrices(canvas->size());
        int visible=0,empty=0,failed=0;
        QJsonArray missing,bindingsUsed,frontIds,holes;
        int wrong=0,preview=0;
        for(const auto &[id,instance]:cases) {
            const int index=shelf.indexOf(id);
            if(index<0 || !frontFacing(index,matrices)) {
                if(waiting.value(id).front>=0) waiting.remove(id);
                continue;
            }
            const auto &item=shelf.items()[index];
            if(item.coverPath.isEmpty() && item.alternateCoverPath.isEmpty()) { ++empty; continue; }
            const auto key=coverKeys.value(id);
            if(!covers.error(key).isEmpty()) { ++failed; waiting.remove(id); continue; }
            ++visible;
            if(trace) frontIds.append(id);
            auto it=waiting.find(id);
            const auto *actual=instance.coverPrimitives.empty()?nullptr:canvas->drawnTexture(instance.coverPrimitives.front());
            if(!actual || actual==covers.placeholder().get()) {
                ++visibleMissing;
                if(trace) {
                    missing.append(id);
                    const auto stage=queuedAt.contains(key)?"ready":actual!=instance.displayedCover.get()?"draw":
                        !requested.contains(id) || requested.value(id)>=lastUpdate?"request":"decoding";
                    holes.append(QJsonObject{{"id",id},{"key",key},{"stage",stage},{"requestMs",requested.value(id,-1)}});
                }
                if(it==waiting.end()) it=waiting.insert(id,Sample{frame,frame,-1,-1,2,{},++displayGeneration});
                if(it->front<0) it->front=frame;
                continue;
            }
            if(trace) {
                const auto &src=actual->source;
                const bool final=covers.matches(key,instance.displayedCover) && actual==instance.displayedCover.get();
                const bool packed=actual->bandStart>0;
                const bool mismatch=(!instance.sourceVersion.isEmpty() && actual->streamVersion!=instance.sourceVersion)
                    || (src!=item.coverPath && src!=item.alternateCoverPath)
                    || (final && packed && !packedRequests.contains(id));
                wrong+=mismatch;
                preview+=!final;
                const auto &tl=actual->timeline;
                bindingsUsed.append(QJsonObject{{"id",id},{"version",actual->streamVersion},{"expected",instance.sourceVersion},
                    {"key",actual->streamKey},{"packed",packed},{"targetPacked",packedRequests.contains(id)},
                    {"alternate",src==item.alternateCoverPath},{"final",final},{"requestMs",requested.value(id,-1)},
                    {"queued",tl.queued-clockBase},{"worker",tl.worker-clockBase},{"disk",tl.disk-clockBase},
                    {"decoded",tl.decode?tl.decode-clockBase:-1.},{"diskHit",tl.diskHit},{"ready",tl.ready-clockBase},
                    {"applied",appliedAt.value(id,-1)},{"request",key}});

            }
            if(it==waiting.end() || it->bound<0 || it->version!=instance.sourceVersion) continue;
            if(it->front<0) it->front=frame;
            const auto start=it->front;
            if(!it->submitted || it->finalBound>=0) {
                confirmed.append(QJsonObject{{"id",id},{"version",it->version},{"generation",double(it->generation)},
                    {"origin",it->origin},{"demandMs",it->demand*1000},{"frontMs",start*1000},
                    {"boundMs",it->bound*1000},{"cpuMs",std::max(0.,(it->bound-start)*1000)},
                    {"first",!it->submitted},{"final",it->finalBound>=0 && actual==instance.displayedCover.get()},
                    {"finalBoundMs",it->finalBound<0 ? -1. : it->finalBound*1000}});
            }

        }
        const auto selected=interaction.selectedId();
        const auto focus=cases.find(selected);
        const bool full=trace && focus!=cases.end() && focus->second.displayedCover
            && focus->second.displayedCover!=covers.placeholder()
            && focus->second.displayedCover->bandStart==0
            && coverHeights.value(selected,-1)==0
            && covers.matches(coverKeys.value(selected),focus->second.displayedCover)
            && canvas->textureResident(focus->second.displayedCover.get());
        QJsonArray originals;
        if(trace) for(auto it=originalReasons.cbegin();it!=originalReasons.cend();++it) {
            const auto key=coverKeys.value(it.key());
            const auto box=cases.find(it.key());
            if(box==cases.end() || !box->second.displayedCover) continue;
            originals.append(QJsonObject{{"id",it.key()},{"reason",it.value()},{"version",covers.version(key)},
                {"key",box->second.displayedCover->streamKey},{"interaction",double(interactionEpoch)}});
        }
        // A framebuffer grab can record another draw before surface feedback.
        // Keep the demand snapshot from the actual debit, even after refocus.
        const auto &stats=canvas->statistics();
        if(trace && stats.oversizeUploads && stats.windowId!=uploadWindow
           && stats.proof["window"].toDouble()==double(stats.windowId)) {
            uploadWindow=stats.windowId;
            uploadDraw=stats.drawId;
            uploadDemands=originals;
        }
        if(trace) recorded=QJsonObject{{"originals",originals},{"staleDiscarded",double(staleDiscarded)},{"staleApplied",double(staleApplied)},{"updateMs",lastUpdate},{"selection",selected},{"full",full},{"cpuImageBytes",double(uniqueImageBytes())},
            {"deliveryBatches",deliveryBatches},{"appliedCovers",appliedCovers},{"front",frontIds},{"wrong",wrong},{"preview",preview},{"readyMaxMs",readyWaitMs},{"deliveryMs",deliveryMs},{"ms",frame*1000},{"frame",double(canvas->statistics().submittedFrames)},
            {"motion",int(motion)},{"slot",shelfOffset/DvdShelfController::spacing},
            {"resident",int(cases.size())},{"visible",visible},{"empty",empty},{"failed",failed},
            {"missing",missing},{"bindingsUsed",bindingsUsed},{"holes",holes},{"pending",owner->pendingCovers()}};
        if(trace && uploadDraw && uploadWindow==stats.windowId) {
            recorded["uploadDraw"]=double(uploadDraw);
            recorded["uploadDemands"]=uploadDemands;
        }
    }

    void countPlaceholders()
    {
        int count=0;
        for(const auto &[id,instance]:cases)
            count+=instance.displayedCover==covers.placeholder();
        covers.setPlaceholderCount(count);
    }

    int pending() const
    {
        return streamMode>=StreamMode::Predict ? covers.foregroundCount() : covers.pendingCount();
    }

    double horizon() const
    {
        const auto stats=covers.statistics();
        auto samples=stats.latencyMs[0]+stats.latencyMs[1]+stats.latencyMs[2];
        if(samples.size()<8) return 0.12;
        std::sort(samples.begin(),samples.end());
        return samples[int(std::ceil(samples.size()*0.95))-1]/1000+1.0/std::max(1.0,double(currentRefreshRate()));
    }

    void sortReady()
    {
        const double sortTime=now();
        std::stable_sort(readyCovers.begin(),readyCovers.end(),[this,sortTime](const auto &a,const auto &b) {
            auto rank=[&](const QString &key) {
                return budgeted() && queuedAt.value(key,sortTime)+0.25<sortTime ? -1 : priorities.value(key,3);
            };
            const auto ar=rank(a.key),br=rank(b.key);
            if(ar!=br) return ar<br;
            return combineReady() && deliveryDistance.value(a.key)<deliveryDistance.value(b.key);
        });
    }
    StreamMode streamMode=StreamMode::Legacy;
    QSet<QString> packedRequests,rejected;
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
    struct CameraReset { float yaw,pitch; double start; };
    std::optional<CameraReset> cameraReset;
    float shelfOffset=0,shelfTargetOffset=0;
    bool initialShelfPosition=true;
    QTimer timer;
    QTimer restoreResolutionTimer;
    DvdFrameScheduler scheduler;
    enum class WakeKind { None, Tick, FrameFallback, Hover };
    WakeKind wakeKind=WakeKind::None;
    bool inTick=false;
    motion::MotionLevel motionLevel=motion::MotionLevel::Full;
    int motionRenderPixelBudget=0;
    QHash<QString,int> coverHeights; // zero selects the original image
    QSize motionBufferSize;
    QElapsedTimer clock;
    double lastTick=0;
    QPointF pressPosition,lastPosition;
    QPointF hoverPosition;
    bool hoverPositionValid=false;
    bool keyboardShelfTarget=false;
    bool wheelScrolling=false;
    QString hoverCandidate;
    double hoverDeadline=0;
    struct PressedItem {
        QString id;
        NodeId root=0,part=0;
        bool wasSelected=false,wasExpanded=false,insideOpenCase=false;
    };
    PressedItem pressedItem;
    QString pendingOpenId;
    Qt::MouseButton dragButton=Qt::NoButton;
    bool suppressLeftClick=false;
    bool moved=false;
    double lastDragTime=0;
    float dragVelocity=0;
    QString lastSelection,lastState=QStringLiteral("Idle");
    bool lastExpanded=false;
    bool hasSparklingCases=false;
    struct VisibleRanges {
        std::pair<int,int> preload,retain,visible;
        QSize viewport;
        float yaw,pitch;
        bool operator==(const VisibleRanges &) const = default;
    };
    std::optional<VisibleRanges> visibleRanges;
    bool deferredUnload=false;
    bool expansionFits=true;
    std::vector<QVector3D> closedPoints,openPoints;
    float closedCenterX=0;
    int focusBottomInset=0;
    CaseSize focusSize=CaseSize::Single;
    std::optional<QSize> focusViewport;
    struct ProjectedPrimitive {
        MeshHandle mesh;
        QMatrix4x4 world;
        std::optional<QRectF> bounds;
    };
    struct ProjectionCache {
        NodeId root=0;
        QSize viewport;
        QMatrix4x4 viewProjection;
        std::map<NodeId,ProjectedPrimitive> primitives;
    };
    mutable ProjectionCache projectionCache;
    float lastShelfOffset=0,lastShelfTargetOffset=0;

    explicit Impl(DvdSceneWidget *widget):owner(widget),canvas(new RhiSceneWidget(widget)),covers(widget)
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
        clockBase=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
        camera.distance=defaultCameraDistance;
        camera.rotationMode=Camera::RotationMode::InPlace;
        camera.target={0,defaultCameraHeight,0};
        camera.verticalFov=60;
        camera.nearPlane=0.001f;
        camera.farPlane=100;
        canvas->setScene(scene);
        canvas->setCamera(camera);
        auto lighting=canvas->lighting();
        lighting.environmentIntensity=0.86f;
        lighting.environmentRotation=155;
        lighting.keyLightDirection={-0.62f,0.78f,1.12f};
        lighting.keyLightIntensity=2.8f;
        lighting.aoRadius=0.006f;
        lighting.aoStrength=1.10f;
        // The closed case extends right of the focus pivot. Place the strip
        // where its reflection reaches the outer third of the sleeve.
        lighting.stripLightPosition={0.35f,0.15f,0.38f};
        lighting.stripLightHalfSize={0.024f,0.16f};
        lighting.stripLightRadiance=2.6f;
        canvas->setLighting(lighting);
        canvas->setCursor(Qt::ArrowCursor);
        canvas->setMouseTracking(true);
        canvas->setFocusPolicy(Qt::StrongFocus);
        canvas->installEventFilter(owner);
        auto *layout=new QVBoxLayout(owner);
        layout->setContentsMargins(0,0,0,0);
        layout->addWidget(canvas);
        // Wakes are scheduled explicitly per frame feedback, bounded fallback
        // or a single hover deadline; start(delay) supplies each interval.
        timer.setSingleShot(true);
        timer.setTimerType(Qt::PreciseTimer);
        QObject::connect(&timer,&QTimer::timeout,owner,[this] { canvas->traceFrame("tick"); tick(); });
        restoreResolutionTimer.setSingleShot(true);
        restoreResolutionTimer.setInterval(120);
        QObject::connect(&restoreResolutionTimer,&QTimer::timeout,owner,[this] { restoreResolution(); });
        QObject::connect(canvas,&RhiSceneWidget::hiddenResourcesReleased,owner,[this] {
            if (!streamSuspended || !factory) return;
            // The scene and its materials also hold shared references to the
            // last visible covers, independently of the decoder cache.
            for (auto &[id, instance] : cases) {
                if (instance.displayedCover != covers.placeholder())
                    factory->setCover(*scene, instance, covers.placeholder());
            }
            coverKeys.clear();
        });
        QObject::connect(canvas,&RhiSceneWidget::beforeDraw,owner,[this] {
            if(!combineReady() || readyCovers.isEmpty() || streamSuspended || owner->window()->isMinimized()) return;
            // The fallback timer may already have delivered a batch for this draw.
            if(optimized() && appliedCovers) return;
            if(!upgrading() && std::none_of(readyCovers.cbegin(),readyCovers.cend(),
                            [this](const auto &r){ return frontMissing.contains(r.key); })) return;
            coverUploadTimer.stop();
            applyReadyCovers(true);
        });
        QObject::connect(canvas,&RhiSceneWidget::drawRecorded,owner,[this] {
            recorded={};
            recordedDraw=canvas->statistics().drawId;
            measureFrame();
            deliveryMs=readyWaitMs=0;
            appliedCovers=0;
            deliveryBatches={};
        });
        QObject::connect(canvas,&RhiSceneWidget::drawFailed,owner,[this](quint64 serial,quint64 draw) {
            if(serial!=canvas->statistics().windowId || draw!=canvas->statistics().drawId) return;
            recorded={};
            recordedDraw=0;
            if(budgeted() && awaitingDraw && recordedBatch<=draw) resumeDelivery();
        });
        QObject::connect(canvas,&RhiSceneWidget::drawClosed,owner,[this](quint64 draw,bool submitted) {
            if(draw!=recordedDraw) return;
            if(submitted) settleFrame();
            recorded={};
            if(budgeted() && awaitingDraw && recordedBatch<=draw) resumeDelivery();
            else if(budgeted() && !awaitingDraw) syncInteraction();
        });
        QObject::connect(canvas,&QRhiWidget::frameSubmitted,owner,[this]{onFrameSubmitted();});
        QObject::connect(canvas,&RhiSceneWidget::renderingError,owner,&DvdSceneWidget::sceneError);
        warmIdle.setSingleShot(true);
        QObject::connect(&warmIdle,&QTimer::timeout,owner,[this]{ warmNext(); });
        qualityIdle.setSingleShot(true);
        QObject::connect(&qualityIdle,&QTimer::timeout,owner,[this]{ finishPreview(); });
        dragFrame.setSingleShot(true);
        dragFrame.setTimerType(Qt::PreciseTimer);
        QObject::connect(&dragFrame,&QTimer::timeout,owner,[this]{flushDrag();});
        replan.setSingleShot(true);
        QObject::connect(&replan,&QTimer::timeout,owner,[this] { refreshVisible(); });
        dragIdle.setSingleShot(true);
        QObject::connect(&dragIdle,&QTimer::timeout,owner,[this] {
            if(motion==Motion::DirectDrag) {
                motion=Motion::Jump;
                planner={};
                refreshVisible();
            }
        });
        QObject::connect(&covers,&CoverTextureCache::pendingChanged,owner,[this] {
            if(!covers.foregroundCount()) syncInteraction();
        });
        QObject::connect(&covers,&CoverTextureCache::promotedFailure,owner,[this](const QString &key) {
            if(!subscribers.contains(key)) return;
            for(const auto &id:subscribers.value(key)) waiting.remove(id);
            const auto warning=covers.error(key);
            if(!warning.isEmpty()) emit owner->coverWarning(warning);
        });
        coverUploadTimer.setSingleShot(true);
        coverUploadTimer.setInterval(16);
        QObject::connect(&coverUploadTimer,&QTimer::timeout,owner,[this] { applyReadyCovers(); });
        QObject::connect(&covers,&CoverTextureCache::textureReady,owner,[this](const QString &key) {
            canvas->traceFrame("texture-ready");
            if(!subscribers.contains(key)) { ++staleDiscarded; return; }
            origins.insert(key,covers.deliveryOrigin());
            const auto texture=covers.find(key);
            if(!texture || !factory) return;
            if(budgeted()) queueCover({key,texture,covers.version(key)});
            else if(key==coverKeys.value(interaction.selectedId())) {
                if(applyCover({key,texture})) canvas->requestFrame();
            } else {
                readyCovers.removeIf([&](const auto &r){ return r.key==key; });
                readyCovers.append({key,texture});
                if(owner->receiversForStream()) queuedAt.insert(key,now());
                if(!combineReady()) sortReady();
                if(!coverUploadTimer.isActive()) {
                    coverUploadTimer.start();
                    if(upgrading()) canvas->requestFrame();
                }
            }
            syncInteraction();
            const auto warning=covers.error(key);
            if(!warning.isEmpty()) emit owner->coverWarning(warning);
        });
    }

    bool applyCover(const CoverTextureCache::Request &cover)
    {
        bool changed=false;
        const int origin=origins.take(cover.key);
        queuedAt.remove(cover.key);
        for(const auto &id:subscribers.value(cover.key)) {
            auto it=cases.find(id);
            if(it==cases.end() || coverKeys.value(id)!=cover.key) continue;
            auto &instance=it->second;
            const auto version=covers.version(cover.key);
            const bool same=version.isEmpty() || version==instance.sourceVersion;
            if(!version.isEmpty() && cover.texture!=covers.placeholder()
               && cover.texture->streamVersion!=version) {
                ++staleDiscarded;
                continue;
            }
            if(!version.isEmpty()) instance.sourceVersion=version;
            if(cover.preview && instance.displayedCover && instance.displayedCover!=covers.placeholder()) continue;
            if(cover.texture==covers.placeholder()) waiting.remove(id);
            if(instance.displayedCover==cover.texture) continue;
            if(same && cover.texture==covers.placeholder() && instance.displayedCover
               && instance.displayedCover->bandStart>0) continue;
            factory->setCover(*scene,instance,cover.texture);
            ++appliedCovers;
            if(coverKeys.value(id)!=cover.key || (!version.isEmpty() && instance.displayedCover!=covers.placeholder()
                && instance.displayedCover->streamVersion!=version)) ++staleApplied;
            if(owner->receiversForStream()) appliedAt[id]=now()*1000;
            bound(id,instance,origin,!cover.preview);
            changed=true;
        }
        countPlaceholders();
        return changed;
    }

    void applyReadyCovers(bool drawing=false)
    {
        canvas->traceFrame("delivery");
        if(!factory) {
            readyCovers.clear();
            return;
        }
        if(budgeted()) {
            if(awaitingDraw || streamSuspended || owner->window()->isMinimized()) return;
            noteBatch();
            const double start=now();
            sortReady();
            QSet<const TextureData *> uploads;
            quint64 bytes=0;
            bool changed=false;
            while(!readyCovers.isEmpty()) {
                const auto &next=readyCovers.front();
                const auto *texture=next.texture.get();
                const auto version=covers.version(next.key);
                if(!subscribers.contains(next.key) || (!version.isEmpty() && version!=next.sourceVersion)) {
                    ++staleDiscarded;
                    queuedAt.remove(next.key);
                    readyCovers.removeFirst();
                    continue;
                }
                if(texture!=covers.placeholder().get() && !uploads.contains(texture)
                   && !canvas->textureResident(texture)) {
                    const quint64 cost=texture->image.sizeInBytes();
                    if(cost>4194304) {
                        bool authorized=false;
                        for(const auto &id:subscribers.value(next.key)) {
                            const StreamDemand demand{id,version,originalReasons.value(id),interactionEpoch};
                            authorized|=coverKeys.value(id)==next.key && demand.allows(*texture);
                        }
                        if(!authorized) {
                            const auto key=next.key;
                            queuedAt.remove(key);
                            readyCovers.removeFirst();
                            if(!rejected.contains(key)) {
                                rejected.insert(key);
                                emit owner->coverWarning("Oversize cover without a current original request");
                            }
                            continue;
                        }
                    }
                    if(!uploads.isEmpty() && (uploads.size()>=8 || bytes+cost>4*1024*1024)) break;
                    uploads.insert(texture);
                    bytes+=cost;
                }
                readyWaitMs=std::max(readyWaitMs,1000*(start-queuedAt.take(next.key)));
                changed|=applyCover(readyCovers.takeFirst());
                if(changed && now()-start>=0.0015) break;
            }
            deliveryMs=(now()-start)*1000;
            if(changed) {
                awaitingDraw=true;
                publishDemands();
                deliveryMs=(now()-start)*1000;
                recordedBatch=canvas->statistics().drawId+1;
                lastUpdate=now()*1000;
                canvas->requestFrame();
            }
            syncInteraction();
            return;
        }
        // Leave room between batches for the renderer to create textures and mipmaps.
        noteBatch();
        const auto start=now();
        if(combineReady()) sortReady();
        // Briefly drain more ready images after release, keeping each batch
        // bounded by bytes as well as count. Always allow the first texture.
        const bool burst=upgrading() || (optimized() && previewHeight==256);
        const int maxCoversPerBatch=burst ? 8 : 4;
        qsizetype bytes=0;
        int applied=0;
        while(!readyCovers.isEmpty() && applied<maxCoversPerBatch) {
            const auto &image=readyCovers.front().texture;
            const auto cost=image ? image->image.sizeInBytes() : 0;
            if(burst && applied && bytes+cost>8*1024*1024) break;
            bytes+=cost;
            if(owner->receiversForStream())
                readyWaitMs=std::max(readyWaitMs,1000*(start-queuedAt.value(readyCovers.front().key,start)));
            if(applyCover(readyCovers.takeFirst())) ++applied;
        }
        deliveryMs+=(now()-start)*1000;
        if(applied>0 && !drawing) canvas->requestFrame();
        if(!readyCovers.isEmpty()) coverUploadTimer.start();
        syncInteraction();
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
    double currentRefreshRate() const
    {
        const QScreen *current=owner->screen();
        if(!current) current=QGuiApplication::primaryScreen();
        return current?current->refreshRate():0.0;
    }
    bool sparkleAnimated() const { return motionLevel==motion::MotionLevel::Full; }
    void resetScheduling()
    {
        timer.stop();
        wakeKind=WakeKind::None;
        scheduler.reset();
        lastTick=0;
        owner->setProperty("dvdWakeKind",0);
        owner->setProperty("dvdWakeDelayMs",-1);
    }
    void scheduleWake(WakeKind kind,int delayMs)
    {
        wakeKind=kind;
        owner->setProperty("dvdWakeKind",int(kind));
        owner->setProperty("dvdWakeDelayMs",std::max(0,delayMs));
        timer.start(std::max(0,delayMs));
    }
    void onFrameSubmitted()
    {
        logSubmission();
        if(upgrading() && !readyCovers.isEmpty() && !streamSuspended && !owner->window()->isMinimized())
            canvas->requestFrame();
        if(!owner->isVisible() || owner->window()->isMinimized() || !needsAnimationTick()) {
            scheduler.reset();
            return;
        }
        if(inTick) return;
        const double timeMs=now()*1000.0;
        scheduler.setRefreshRate(currentRefreshRate());
        if(!scheduler.waitingForFrame()) {
            if(!timer.isActive()) scheduleWake(WakeKind::Tick,0);
            return;
        }
        // Cancel the bounded fallback and queue exactly one next tick according
        // to the display's refresh cadence. timer.start replaces any pending wake.
        const int delay=scheduler.onFrameSubmitted(timeMs);
        scheduleWake(WakeKind::Tick,delay);
    }
    bool continuousMotion() const
    {
        return interaction.active() || shelfMoving() || cameraReset.has_value()
            || !caseFades.empty() || !layoutOffsets.isEmpty()
            || hasRefreshSnapshot() || hasSparklingCases;
    }
    void consumePendingOpen()
    {
        if(interaction.state()==DvdInteractionController::State::Focusing
            || pendingOpenId.isEmpty()) return;
        const auto id=std::exchange(pendingOpenId,QString());
        if(id==interaction.selectedId()
            && interaction.state()==DvdInteractionController::State::Focused) {
            if(expansionFits) interaction.toggleOpen(now());
            else emit owner->expansionBlocked();
        }
    }
    void updateFocusDistance()
    {
        const auto viewport=canvas->size();
        if(focusViewport==viewport) return;
        focusViewport=viewport;
        // Measure the authored geometry in camera space at the normal viewing
        // distance. Narrow panes keep a readable closed cover instead of zooming
        // out until an open case fits.
        const float focal=std::max(1,canvas->height())/(2*std::tan(camera.verticalFov*3.14159265f/360));
        constexpr float margin=16;
        // Only the spine width changes. Use the same framing for both panels.
        const float extra=extraMillimeters(focusSize)*0.001f;
        constexpr float baseDistance=0.19f;
        expansionFits=!openPoints.empty();
        for(const auto &point:openPoints) {
            const float depth=baseDistance-point.z();
            const float x=canvas->width()*0.5f+focal*(point.x()+0.0075f+(point.x()<0?-extra/2:extra/2))/depth;
            if(depth<=0 || x<margin || x>canvas->width()-margin) expansionFits=false;
        }
        float distance=baseDistance;
        if(!expansionFits) {
            for(const auto &point:closedPoints) {
                distance=std::max(distance,point.z()+focal*std::abs(point.x()-closedCenterX)
                    /std::max(1.0f,canvas->width()*0.5f-margin));
            }
        }
        if(focusBottomInset>0) {
            const float spaceBelowCenter=std::max(1.0f,canvas->height()*0.5f-focusBottomInset);
            const auto fitBottom=[&](const std::vector<QVector3D> &points) {
                for(const auto &point:points) {
                    const float y=point.y()+DvdInteractionController::focusVerticalOffset;
                    if(y<0) distance=std::max(distance,point.z()-focal*y/spaceBelowCenter);
                }
            };
            fitBottom(closedPoints);
            if(expansionFits) fitBottom(openPoints);
        }
        interaction.setFocusDistance(distance);
        interaction.setFocusHorizontalOffset(expansionFits?0.0075f+extra/2:-closedCenterX);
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
            && (interaction.active() || shelfMoving() || cameraReset || !hoverCandidate.isEmpty()
                || !caseFades.empty() || !layoutOffsets.isEmpty()
                || hasRefreshSnapshot() || hasSparklingCases);
    }

    void syncInteraction()
    {
        canvas->setInteractionActive(needsAnimationTick() || wheelScrolling || dragButton!=Qt::NoButton
            || !motionBufferSize.isEmpty() || owner->pendingCovers()>0);
    }

    void restoreResolution()
    {
        restoreResolutionTimer.stop();
        if(motionBufferSize.isEmpty()) return;
        motionBufferSize={};
        canvas->setFixedColorBufferSize(QSize());
        syncInteraction();
    }

    void updateMotionResolution()
    {
        if(motionRenderPixelBudget<=0 || !owner->isVisible() || owner->window()->isMinimized()) {
            restoreResolution();
            return;
        }
        if(optimized() && previewHeight && previewHeight<=512) {
            const QSize full=canvas->size()*canvas->devicePixelRatioF();
            const double pixels=double(full.width())*full.height();
            if(pixels>motionRenderPixelBudget) {
                restoreResolutionTimer.stop();
                const double scale=std::max(previewHeight==256 ? 0.60 : 0.80,
                                              std::sqrt(motionRenderPixelBudget/pixels));
                const QSize size=full*scale;
                if(size!=motionBufferSize) {
                    motionBufferSize=size;
                    canvas->setFixedColorBufferSize(size);
                }
                return;
            }
        }
        // Avoid shimmering thin gaps during slow scrolling.
        if(shelfMoving() || (moved && dragButton==Qt::MiddleButton)) {
            restoreResolution();
            return;
        }
        const auto selected=cases.find(interaction.selectedId());
        const bool caseMoving=selected!=cases.end() && interaction.active(selected->second);
        const bool rotating=cameraReset || (moved && dragButton==Qt::RightButton);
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
        syncInteraction();
        const bool active=needsAnimationTick();
        if(!active) {
            resetScheduling();
            return;
        }
        if(inTick) return;
        if(timer.isActive()) {
            // A single hover deadline must not delay the first continuous frame
            // when scrolling, selection or another switch starts meanwhile.
            if(wakeKind==WakeKind::Hover) {
                if(continuousMotion()) {
                    scheduler.reset();
                    const double time=now();
                    if(lastTick<=0) lastTick=time;
                    scheduler.setRefreshRate(currentRefreshRate());
                    scheduleWake(WakeKind::Tick,0);
                } else if(!hoverCandidate.isEmpty()) {
                    const int delay=DvdFrameScheduler::delayUntilMs(now(),hoverDeadline);
                    scheduleWake(WakeKind::Hover,delay);
                }
            }
            return;
        }
        if(scheduler.waitingForFrame()) return;
        // First frame is requested proactively; tick() issues canvas->update()
        // and arms the bounded fallback once. If the only pending work is a
        // hover deadline, arm exactly one wake at that monotonic time.
        const double time=now();
        if(!continuousMotion() && !hoverCandidate.isEmpty()) {
            scheduler.reset();
            scheduleWake(WakeKind::Hover,
                         DvdFrameScheduler::delayUntilMs(time,hoverDeadline));
            return;
        }
        if(lastTick<=0) lastTick=time;
        scheduler.setRefreshRate(currentRefreshRate());
        scheduleWake(WakeKind::Tick,0);
    }

    void applyMotionLevel(motion::MotionLevel level)
    {
        if(motionLevel==level) return;
        motionLevel=level;
        if(factory) {
            for(auto &[id,instance]:cases)
                factory->updateSparkle(*scene,instance,sparkleAnimated());
        }
        if(level!=motion::MotionLevel::Full) {
            // Finish decorative transitions and clear masks instead of leaving
            // a snapshot overlay or half-faded case behind.
            finishRefresh();
            hoverCandidate.clear();
            if(cameraReset) {
                camera.yaw=0;
                camera.pitch=0;
                cameraReset.reset();
                canvas->setCamera(camera);
            }
            shelfOffset=shelfTargetOffset;
            if(hoverInSound.isPlaying()) hoverInSound.stop();
            if(hoverOutSound.isPlaying()) hoverOutSound.stop();
        }
        interaction.setMotionLevel(level,camera,now());
        consumePendingOpen();
        interaction.followCamera(camera);
        updateHomes();
        refreshVisible(nullptr,true);
        canvas->requestFrame();
        notify(true);
        updateTimer();
    }

    void notify(bool projectionChanged=false)
    {
        const auto selected=interaction.selectedId();
        const auto state=DvdInteractionController::stateName(interaction.state());
        bool presentationChanged=projectionChanged;
        if(selected!=lastSelection) {
            presentationChanged=true;
            lastSelection=selected;
            emit owner->selectionChanged(selected);
        }
        if(state!=lastState) {
            presentationChanged=true;
            lastState=state;
            emit owner->stateChanged(state);
        }
        const bool expanded=owner->isExpanded();
        if(expanded!=lastExpanded) {
            presentationChanged=true;
            lastExpanded=expanded;
            if(!expanded) canvas->setCursor(Qt::ArrowCursor);
            emit owner->expandedChanged(expanded);
        }
        if(shelfOffset!=lastShelfOffset || shelfTargetOffset!=lastShelfTargetOffset) {
            lastShelfOffset=shelfOffset; lastShelfTargetOffset=shelfTargetOffset;
            emit owner->shelfOffsetChanged();
        }
        if(presentationChanged) emit owner->presentationChanged();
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
        const float midpoint=shelf.lastOffset()*0.5f;
        shelfOffset=shelfTargetOffset=shelf.clampShelfOffset(std::min(shelfHalfWidth(),midpoint));
    }

    Transform shelfHome(const DvdCaseInstance &instance,int index,float left,float right) const
    {
        auto home=instance.home;
        const float slotX=shelf.center(index);
        // An open case can outlive its slot. Send it just past the edge if
        // the slot has since scrolled away.
        home.translation.setX(std::clamp(slotX-shelfOffset,
            left-DvdShelfController::spacing,right+DvdShelfController::spacing));
        return home;
    }

    void updateHome(DvdCaseInstance &instance,int index,float left,float right)
    {
        auto home=shelfHome(instance,index,left,right);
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
        waiting.remove(it->first);
        coverKeys.remove(it->first);
        packedRequests.remove(it->first);
        coverHeights.remove(it->first);
        layoutOffsets.remove(it->first);
        cases.erase(it);
    }

    bool hasRefreshSnapshot() const
    {
        return refreshSnapshot && refreshSnapshot->isVisible();
    }

    bool snapshotDominates() const
    {
        return hasRefreshSnapshot() && refreshOpacity->opacity()>=0.5;
    }

    bool refreshing() const
    {
        return !caseFades.empty() || !layoutOffsets.isEmpty() || hasRefreshSnapshot();
    }

    void captureRefreshSnapshot()
    {
        QPixmap snapshot=QPixmap::fromImage(canvas->grabFramebuffer());
        if(snapshot.isNull()) return;
        if(hasRefreshSnapshot()) {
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
        // A refresh may replace the scene between a press and its release.
        if(dragButton==Qt::LeftButton) suppressLeftClick=true;
        clearHover(false);
        snapshotStarted=now();
        crossFadeStarted.reset();
    }

    void finishCaseTransitions()
    {
        if(!layoutOffsets.isEmpty()) visibleRanges.reset();
        layoutOffsets.clear();
        for(const auto &[root,fade]:caseFades) {
            if(fade.leaving) scene->removeNode(root);
            else scene->setOpacity(root,1);
        }
        caseFades.clear();
    }

    bool dismissRefreshSnapshot()
    {
        if(!refreshSnapshot || refreshSnapshot->isHidden()) return false;
        refreshSnapshot->hide();
        refreshSnapshot->clear();
        return true;
    }

    void finishRefresh()
    {
        finishCaseTransitions();
        dismissRefreshSnapshot();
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
        if(!hasRefreshSnapshot()) return;
        if(!crossFadeStarted && (owner->pendingCovers()==0 || time-snapshotStarted>=0.24))
            crossFadeStarted=time;
        if(!crossFadeStarted) return;
        const float progress=transitionProgress(time,*crossFadeStarted,crossFadeDuration);
        refreshOpacity->setOpacity(1-progress);
        if(progress>=1) dismissRefreshSnapshot();
    }

    int shelfCoverHeight(int index,const std::optional<Camera::Matrices> &matrices) const
    {
        // Use the spine at the front of the shelf. Its depth varies across
        // the viewport as the camera turns. Round up to avoid resize churn.
        double height=canvas->height();
        if(matrices) {
            const float x=shelf.center(index)-shelfOffset;
            const auto bottom=matrices->project({x,0,0},canvas->size());
            const auto top=matrices->project({x,2*defaultCameraHeight,0},canvas->size());
            if(top && bottom) height=QLineF(*top,*bottom).length();
        }
        return int(std::ceil(std::clamp(height*canvas->devicePixelRatioF(),1.0,32768.0)/128))*128;
    }

    void purgeCoverCache()
    {
        cancelDragFrame();
        warmIdle.stop();
        resetQuality();
        dragIdle.stop();
        replan.stop();
        waiting.clear();
        subscribers.clear();
        origins.clear();
        canvas->purgeColdTextures();
        canvas->setStreamDemands({});
        originalReasons.clear();
        requested.clear();
        requestedKey.clear();
        appliedAt.clear();
        rejected.clear();
        awaitingDraw=false;
        queuedAt.clear();
        covers.clear(budgeted());
        readyCovers.clear();
        coverKeys.clear();
        coverHeights.clear();
        packedRequests.clear();
        focusedCoverId.clear();
        visibleRanges.reset();
    }

    void refreshVisible(const DvdShelfController *previous=nullptr,bool force=true)
    {
        if(!factory) return;
        updateQuality();
        const double started=frameLog.isOpen()?now():0;
        const auto timing=qScopeGuard([&]{ if(frameLog.isOpen()) planMs+=(now()-started)*1000; });
        const auto [visibleLeft,visibleRight]=shelfBounds();
        const auto [left,right]=shelfBounds(preloadMargin);
        const auto [retainLeft,retainRight]=shelfBounds(unloadMargin);
        const VisibleRanges ranges{
            shelf.visibleRange(shelfOffset+(left+right)/2,(right-left)/2),
            shelf.visibleRange(shelfOffset+(retainLeft+retainRight)/2,(retainRight-retainLeft)/2),
            shelf.visibleRange(shelfOffset+(visibleLeft+visibleRight)/2,(visibleRight-visibleLeft)/2),
            canvas->size(),camera.yaw,camera.pitch
        };
        // Sub-slot movement updates transforms without changing residency.
        const bool predict=streamMode>=StreamMode::Predict;
        const int direction=(planner.speed>0)-(planner.speed<0);
        if(!force && !deferredUnload && visibleRanges==ranges) {
            if(!predict) return;
            const double remaining=framePeriod()-(now()-lastPlan);
            if(motion==Motion::DirectDrag && direction==lastDirection && remaining>0) {
                if(!replan.isActive()) replan.start(int(std::ceil(remaining*1000)));
                return;
            }
        }
        replan.stop();
        lastPlan=now();
        lastDirection=direction;
        covers.notePlan();
        if(!visibleRanges || visibleRanges->viewport!=ranges.viewport) planner={};
        const auto matrices=camera.matrices(canvas->size());
        visibleRanges=ranges;
        deferredUnload=false;
        const auto [start,count]=ranges.preload;
        const auto [retainStart,retainCount]=ranges.retain;
        QSet<QString> desired;
        for(int i=start;i<start+count;++i) desired.insert(shelf.items()[i].stableId);
        if(!interaction.selectedId().isEmpty()) desired.insert(interaction.selectedId());
        for(auto it=cases.begin();it!=cases.end();) {
            const int index=shelf.indexOf(it->first);
            if((index>=retainStart && index<retainStart+retainCount) || layoutOffsets.contains(it->first))
                desired.insert(it->first);
            const auto &instance=it->second;
            if(!desired.contains(it->first)) {
                if(!interaction.active(instance) || instance.hoverAnimating) {
                    removeCase(it++);
                    continue;
                }
                deferredUnload=true;
            }
            ++it;
        }
        // Submit the selected and nearest cases first. QSet iteration is arbitrary
        // and used to let off-screen prefetches occupy the first decode workers.
        const auto selected=interaction.selectedId();
        const auto hovered=interaction.hoveredId();
        const auto [firstVisible,visibleCount]=ranges.visible;
        const bool pack=streamMode!=StreamMode::Legacy && factory->supportsSpine();
        QSet<int> exposed{0,int(shelf.items().size())-1};
        if(pack) {
            for(const auto &id:desired) {
                const auto it=cases.find(id);
                const int index=shelf.indexOf(id);
                // Only the boundary of a shifting run opens a gap.
                const float offset=layoutOffsets.value(id);
                const auto gap=[&](int neighbor) {
                    return neighbor>=0 && neighbor<shelf.items().size()
                        && std::abs(offset-layoutOffsets.value(shelf.items()[neighbor].stableId))>0.0001f;
                };
                const bool moving=it!=cases.end() && interaction.active(it->second);
                if(id!=selected && id!=hovered && moving) deferredUnload=true;
                if(id!=selected && id!=hovered && !moving && !gap(index-1) && !gap(index+1)) continue;
                exposed.insert(index-1);
                exposed.insert(index);
                exposed.insert(index+1);
            }
        }
        const double slot=shelf.nearest(shelfOffset);
        const double target=shelf.nearest(shelfTargetOffset);
        int first=firstVisible,last=firstVisible+visibleCount-1;
        if(matrices && visibleCount) {
            const auto onScreen=[&](int i) {
                return ShelfStreamPlanner::onScreen(*matrices,canvas->size(),
                    shelf.center(i)-shelfOffset,shelf.extraHalf(i));
            };
            while(first<last && !onScreen(first)) ++first;
            while(last>first && !onScreen(last)) --last;
        }
        const auto window=ShelfStreamPlanner::plan(first,last,int(shelf.items().size()),motion,
            planner.speed,target-slot,predict ? horizon() : 0.12);
        if(predict) covers.beginBatch();
        priorities.clear();
        frontMissing.clear();
        deliveryDistance.clear();
        originalReasons.clear();
        ++interactionEpoch;
        QList<QString> ordered;
        for(const auto &id:desired) {
            const int index=shelf.indexOf(id);
            // Crossing the front plane need not change the requested height.
            // Timestamp it before the legacy unchanged-key shortcut as well.
            if(auto sample=waiting.find(id);sample!=waiting.end() && index>=first && index<=last && sample->front<0)
                sample->front=now();
            const auto it=cases.find(id);
            const bool returning=it!=cases.end() && it->second.detailed && interaction.active(it->second);
            const bool original=id==selected || id==hovered || returning;
            if(original) originalReasons.insert(id,id==selected?"focus":id==hovered?"hover":"return");
            if(predict && !original && coverKeys.contains(id) && it!=cases.end()
               && (index<start || index>=start+count) && it->second.displayedCover
               && it->second.displayedCover!=covers.placeholder() && !exposed.contains(index))
                continue;
            const bool visible=index>=firstVisible && index<firstVisible+visibleCount;
            const bool approaching=predict && index>=first-window.left && index<=last+window.right;
            const bool narrow=pack && !original && !exposed.contains(index);
            int height=original ? 0 : (visible || approaching) ? shelfCoverHeight(index,matrices) : 256;
            if(narrow && previewHeight) {
                const int current=coverHeights.value(id);
                const bool loaded=it!=cases.end() && it->second.displayedCover
                    && it->second.displayedCover!=covers.placeholder();
                // Only reuse a packed request for the same source generation.
                if(loaded && current>0 && packedRequests.contains(id) && coverKeys.contains(id))
                    height=current;
                else height=std::min(height,previewHeight);
            }
            // Benchmark variants only. The idle replan always restores the target.
            if(narrow && budgeted() && motion==Motion::DirectDrag && height>256) {
                const int current=coverHeights.value(id);
                if(experiment=="preview" && current<=256) height=256;
                if(experiment=="defer" && current>0 && current<height && it!=cases.end()
                   && it->second.displayedCover && it->second.displayedCover!=covers.placeholder())
                    height=current;
            }
            if(predict || !coverKeys.contains(id) || coverHeights.value(id,-1)!=height || packedRequests.contains(id)!=narrow) {
                if(narrow) packedRequests.insert(id);
                else packedRequests.remove(id);
                coverHeights.insert(id,height);
                ordered.append(id);
            }
        }
        std::sort(ordered.begin(),ordered.end(),[&](const QString &a,const QString &b) {
            if(a==selected || b==selected) return a==selected && b!=selected;
            if(a==hovered || b==hovered) return a==hovered && b!=hovered;
            const float da=std::abs(shelf.offsetAt(shelf.indexOf(a))-shelfOffset);
            const float db=std::abs(shelf.offsetAt(shelf.indexOf(b))-shelfOffset);
            return da==db?shelf.indexOf(a)<shelf.indexOf(b):da<db;
        });
        for(const auto &id:ordered) {
            const int index=shelf.indexOf(id);
            if(index<0) continue;
            const auto &item=shelf.items()[index];
            auto it=cases.find(id);
            const bool hasCoverKey=coverKeys.contains(id);
            const int height=coverHeights.value(id);
            const bool missing=!hasCoverKey || it==cases.end() || !it->second.displayedCover
                || it->second.displayedCover==covers.placeholder();
            const int priority=id==selected || (height==0 && id!=hovered) ? 0 : id==hovered ? 1 :
                window.priority(index,missing,exposed.contains(index));
            const auto kind=height==0 ? CoverTextureCache::Kind::Original :
                packedRequests.contains(id) ? CoverTextureCache::Kind::Spine : CoverTextureCache::Kind::Shelf;
            const double distance=index<first ? first-index : index>last ? index-last : std::abs(index-slot);
            if(missing && !waiting.contains(id) && (!item.coverPath.isEmpty() || !item.alternateCoverPath.isEmpty()))
                waiting.insert(id,Sample{now(),index>=first && index<=last ? now() : -1.,-1,-1,2,{},++displayGeneration});
            auto cover=predict
                ? covers.demand(item.coverPath,item.alternateCoverPath,height,kind,priority,missing,distance)
                : height==0
                ? covers.requestOriginal(item.coverPath,item.alternateCoverPath,true)
                : packedRequests.contains(id) ? covers.requestSpine(item.coverPath,height,item.alternateCoverPath)
                : covers.requestShelf(item.coverPath,height,item.alternateCoverPath);
            if(owner->receiversForStream() && requestedKey.value(id)!=cover.key) {
                appliedAt.remove(id);
                requestedKey[id]=cover.key;
                requested[id]=now()*1000;
            }
            QString previewVersion;
            if(predict && missing && pack && height!=0 && !cover.key.isEmpty() && cover.texture==covers.placeholder()) {
                if(auto preview=covers.preview(cover.sourceVersion,height,&previewVersion)) {
                    cover.texture=std::move(preview);
                    cover.preview=true;
                }
            }
            if(predict) {
                const auto version=covers.version(cover.key);
                if(!version.isEmpty()) cover.sourceVersion=version;
                else if(!previewVersion.isEmpty()) cover.sourceVersion=previewVersion;
                else if(hasCoverKey && it!=cases.end()) cover.sourceVersion=it->second.sourceVersion;
            }
            if(budgeted() && cover.texture && cover.texture!=covers.placeholder()
               && (it==cases.end() || it->second.displayedCover!=cover.texture)) {
                queueCover(cover);
                cover.texture=covers.placeholder();
            }
            if(missing && index>=first && index<=last) frontMissing.insert(cover.key);
            if(combineReady()) {
                const double next=slot+std::clamp(planner.speed*framePeriod(),-4.,4.);
                deliveryDistance[cover.key]=std::min(std::abs(index-next),deliveryDistance.value(cover.key,1e9));
            }
            priorities.insert(cover.key,std::min(priority,priorities.value(cover.key,3)));
            if(it==cases.end()) {
                auto instance=factory->create(*scene,item,index,cover.texture);
                instance.sourceVersion=cover.sourceVersion;
                updateHome(instance,index,retainLeft,retainRight);
                factory->updateSparkle(*scene,instance,sparkleAnimated());
                if(previous && previous->indexOf(id)<0) {
                    scene->setOpacity(instance.root,0);
                    caseFades.emplace(instance.root,CaseFade{layoutStart+layoutDuration/2,false});
                }
                for(const auto primitive:instance.primitives) primitiveIds.insert(primitive,id);
                coverKeys.insert(id,cover.key);
                cases.emplace(id,std::move(instance));
            } else {
                if(it->second.hasLocalVideo!=item.hasLocalVideo) {
                    interaction.setDiscHasLocalVideo(it->second,item.hasLocalVideo,now());
                    factory->updateSparkle(*scene,it->second,sparkleAnimated());
                }
                if(!hasCoverKey || coverKeys.value(id)!=cover.key) {
                    coverKeys.insert(id,cover.key);
                    const bool changed=it->second.sourceVersion!=cover.sourceVersion
                        || (predict && !hasCoverKey);
                    it->second.sourceVersion=cover.sourceVersion;
                    if(changed || cover.key.isEmpty() || cover.texture!=covers.placeholder()
                       || (!budgeted() && covers.find(cover.key) && (!it->second.displayedCover || it->second.displayedCover->bandStart==0)))
                        factory->setCover(*scene,it->second,cover.texture);
                }
            }
            if(cover.texture!=covers.placeholder() && cases.at(id).displayedCover==cover.texture)
                bound(id,cases.at(id),origins.value(cover.key,2),covers.find(cover.key)==cover.texture);
            if(!covers.error(cover.key).isEmpty()) waiting.remove(id);
        }
        countPlaceholders();
        subscribers.clear();
        for(auto it=coverKeys.cbegin();it!=coverKeys.cend();++it)
            if(!it.value().isEmpty()) subscribers[it.value()].append(it.key());
        if(predict) {
            const auto prefetch=[&](int i,int edge,int rank) {
                if(!pack || i<0 || i>=shelf.items().size()) return;
                const auto &item=shelf.items()[i];
                covers.candidate(desired.contains(item.stableId));
                if(desired.contains(item.stableId)) return;
                int height=budgeted() && motion==Motion::DirectDrag && experiment=="preview"
                    ? 256 : shelfCoverHeight(edge,matrices);
                if(previewHeight) height=std::min(height,previewHeight);
                covers.demand(item.coverPath,item.alternateCoverPath,height,
                              CoverTextureCache::Kind::Spine,3,true,rank,true);
            };
            for(int n=1;n<=window.left;++n) prefetch(first-n,first,n);
            for(int n=1;n<=window.right;++n) prefetch(last+n,last,n);
            if(motion==Motion::AnimatedTarget && std::abs(target-slot)>24)
                for(int n=-1;n<=1;++n) prefetch(qRound(target)+n,qRound(slot),std::abs(n));
            // A remote selection needs a root before select(). Its final batch
            // follows synchronously, including the rollback if selection fails.
            if(!selectingDestination && !streamSuspended) covers.endBatch();
            if(streamSuspended) waiting.clear();
            sortReady();
        }
        if(!budgeted() && selected!=focusedCoverId && !selected.isEmpty()) {
            const auto key=coverKeys.value(selected);
            const auto queued=std::find_if(readyCovers.begin(),readyCovers.end(),
                [&key](const auto &cover) { return cover.key==key; });
            if(queued!=readyCovers.end()) {
                const bool changed=applyCover(*queued);
                readyCovers.erase(queued);
                if(changed) canvas->requestFrame();
            }
        }
        focusedCoverId=selected;
        const QSet<QString> activeCoverKeys(coverKeys.cbegin(),coverKeys.cend());
        if(!predict) covers.retainRequests(activeCoverKeys);
        origins.removeIf([&](auto it){ return !activeCoverKeys.contains(it.key()); });
        queuedAt.removeIf([&](auto it){return !activeCoverKeys.contains(it.key());});
        readyCovers.removeIf([&activeCoverKeys](const auto &cover) {
            return !activeCoverKeys.contains(cover.key);
        });
        hasSparklingCases=false;
        for(auto &[id,instance]:cases) {
            // Cached covers skip the request queue, but still need LOD changes on return.
            const bool focused=id==selected;
            if(factory->hasShelfModel() && focused!=instance.detailed) {
                if(!focused && interaction.active(instance)) {
                    deferredUnload=true;
                } else {
                    for(const auto part:instance.primitives) primitiveIds.remove(part);
                    factory->setDetailed(*scene,instance,focused);
                    for(const auto part:instance.primitives) primitiveIds.insert(part,id);
                }
            }
            hasSparklingCases|=sparkleAnimated() && instance.hasLocalVideo && !instance.spineCoverPrimitives.empty();
        }
        publishDemands();
    }

    void tick()
    {
        if(inTick) return;
        inTick=true;
        const double time=now();
        const auto wake=std::exchange(wakeKind,WakeKind::None);
        if(wake==WakeKind::FrameFallback) scheduler.onFallback(time*1000.0);
        scheduler.setRefreshRate(currentRefreshRate());
        if(lastTick<=0) lastTick=time;
        const auto before=scene->revision();
        const double dt=std::max(0.0,time-lastTick);
        lastTick=time;
        const bool cameraChanged=cameraReset.has_value();
        if(cameraReset) {
            const float remaining=1-transitionProgress(time,cameraReset->start,cameraResetDuration);
            camera.yaw=cameraReset->yaw*remaining;
            camera.pitch=cameraReset->pitch*remaining;
            canvas->setCamera(camera);
            if(remaining==0) cameraReset.reset();
        }
        const bool shelfChanged=shelfMoving();
        if(shelfChanged) {
            float x=shelfOffset+(shelfTargetOffset-shelfOffset)*float(1-std::exp(-dt*16));
            if(std::abs(x-shelfTargetOffset)<1e-5f) x=shelfTargetOffset;
            shelfOffset=x;
        }
        const bool layoutChanged=!layoutOffsets.isEmpty();
        const bool layoutFinished=layoutChanged && time>=layoutStart+layoutDuration;
        if(layoutFinished) layoutOffsets.clear();
        if(shelfChanged || layoutChanged || cameraChanged) updateHomes();
        const bool wasSnapshotDominant=snapshotDominates();
        advanceRefresh(time);
        const auto previousSelection=interaction.selectedId();
        const auto selected=cases.find(previousSelection);
        const bool selectedWasAnimating=selected!=cases.end() && interaction.active(selected->second);
        using State=DvdInteractionController::State;
        if(interaction.active() || interaction.state()==State::Returning || interaction.state()==State::Focusing)
            interaction.advance(camera,time);
        if(cameraChanged) interaction.followCamera(camera);
        consumePendingOpen();
        const bool selectionChanged=previousSelection!=interaction.selectedId();
        if(shelfChanged || cameraChanged || layoutFinished || selectionChanged || deferredUnload)
            refreshVisible(nullptr,layoutFinished || selectionChanged);
        if(shelfChanged || layoutChanged || cameraChanged || (!hoverCandidate.isEmpty() && time>=hoverDeadline)
            || (wasSnapshotDominant && !snapshotDominates()) || selectionChanged
            || (owner->isExpanded() && selectedWasAnimating))
            refreshHover();
        if(cameraChanged || shelfChanged || selectedWasAnimating || selectionChanged)
            notify(cameraChanged || selectedWasAnimating);

        const bool active=needsAnimationTick();
        const bool continuous=continuousMotion();
        const bool needRender=scene->revision()!=before || cameraChanged || shelfChanged
            || selectionChanged || selectedWasAnimating || hasSparklingCases;
        updateMotionResolution();
        syncInteraction();
        inTick=false;
        if(!active) {
            if(needRender) canvas->requestFrame();
            resetScheduling();
            return;
        }
        if(continuous) {
            if(!scheduler.waitingForFrame()) {
                // Prefer actual frame feedback: issue one frame request and arm
                // a single bounded fallback that the feedback cancels.
                const int fallback=scheduler.onFrameRequested(time*1000.0);
                scheduleWake(WakeKind::FrameFallback,fallback);
                canvas->requestFrame();
            } else {
                if(needRender) canvas->requestFrame();
                if(!timer.isActive())
                    scheduleWake(WakeKind::FrameFallback,scheduler.fallbackDelayMs());
            }
        } else if(!hoverCandidate.isEmpty()) {
            if(needRender) canvas->requestFrame();
            scheduler.reset();
            const int delay=DvdFrameScheduler::delayUntilMs(time,hoverDeadline);
            scheduleWake(WakeKind::Hover,delay);
        } else {
            if(needRender) canvas->requestFrame();
            resetScheduling();
        }
    }

    std::optional<RayHit> pick(const QPointF &point,bool atRest=false) const
    {
        const auto ray=camera.ray(point,canvas->size());
        if(!ray) return {};
        // An open shell's bounding box contains the disc. Resolve its actual
        // surface so a tilted disc cannot be mistaken for the box around it.
        const auto mode=owner->isExpanded()?RaycastMode::Triangles:RaycastMode::Bounds;
        if(atRest) {
            // Hover motion should not change which shelf slot owns the pointer.
            QHash<NodeId,QVector3D> offsets;
            for(const auto &[id,instance]:cases) {
                if(!instance.hoverAnimating || id==interaction.selectedId()) continue;
                const auto *root=scene->node(instance.root);
                if(!root) continue;
                const QVector3D offset(0,0,instance.home.translation.z()-root->transform.translation.z());
                if(!offset.isNull())
                    for(const auto primitive:instance.primitives) offsets.insert(primitive,offset);
            }
            return raycast(*scene,*ray,mode,[this](NodeId node) { return primitiveIds.contains(node); },
                [&offsets](NodeId node) { return offsets.value(node); });
        }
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

    void setHover(const QString &id,double time,bool playFeedback=true)
    {
        if(id==interaction.hoveredId()) return;
        interaction.hover(id,time,playFeedback);
        if(owner->isVisible()) refreshVisible();
    }

    void clearHover(bool playFeedback)
    {
        keyboardShelfTarget=false;
        hoverCandidate.clear();
        setHover({},now(),playFeedback);
        if(!playFeedback) {
            if(hoverInSound.isPlaying()) hoverInSound.stop();
            if(hoverOutSound.isPlaying()) hoverOutSound.stop();
        }
        canvas->setCursor(Qt::ArrowCursor);
    }

    void refreshHover()
    {
        if(motionLevel!=motion::MotionLevel::Full || !owner->isEnabled()) {
            hoverCandidate.clear();
            if(!interaction.hoveredId().isEmpty()) interaction.hover({},now(),false);
            updateDiscCursor({});
            return;
        }
        if(snapshotDominates() || dragButton!=Qt::NoButton || wheelScrolling || shelfMoving() || cameraReset) return;
        if(keyboardShelfTarget) {
            const int index=shelfTargetIndex();
            if(index>=0 && index<shelf.items().size()
                && interaction.state()==DvdInteractionController::State::Idle)
                setHover(shelf.items()[index].stableId,now(),false);
            return;
        }
        if(!hoverPositionValid) return;
        const auto result=pick(hoverPosition,true);
        const auto id=result?primitiveIds.value(result->node):QString();
        updateDiscCursor(result);
        if(id==interaction.hoveredId()) {
            hoverCandidate.clear();
            return;
        }
        const auto time=now();
        setHover({},time);
        if(id.isEmpty() || id==interaction.selectedId()) {
            hoverCandidate.clear();
        } else if(id!=hoverCandidate) {
            hoverCandidate=id;
            hoverDeadline=time+hoverDelay;
        } else if(time>=hoverDeadline) {
            setHover(id,time);
            hoverCandidate.clear();
        }
    }

    int shelfTargetIndex() const
    {
        return shelf.nearest(shelfTargetOffset);
    }

    bool handleNavigationKey(int key,bool autoRepeat)
    {
        using State=DvdInteractionController::State;
        const int selected=shelf.indexOf(interaction.selectedId());
        const bool presenting=selected>=0 && interaction.state()!=State::Returning;
        const int current=presenting?selected:shelfTargetIndex();
        const int last=int(shelf.items().size())-1;
        int target=current;
        switch(key) {
        case Qt::Key_Escape:
            if(dismissRefreshSnapshot()) {
                refreshHover();
                updateTimer();
                return true;
            }
            hoverPositionValid=false;
            clearHover(false);
            owner->returnToShelf();
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if(autoRepeat || last<0) return true;
            if(presenting) owner->toggleOpen();
            else owner->focusItem(shelf.items()[std::clamp(current,0,last)].stableId);
            return true;
        case Qt::Key_Left: --target; break;
        case Qt::Key_Right: ++target; break;
        case Qt::Key_PageUp:
        case Qt::Key_PageDown: {
            const int direction=key==Qt::Key_PageUp?-1:1;
            target=shelf.nearest(shelf.offsetAt(current)+direction*2*shelfHalfWidth());
            if(target==current) target+=direction;
            break;
        }
        case Qt::Key_Home: target=0; break;
        case Qt::Key_End: target=last; break;
        default: return false;
        }
        if(last<0) return true;
        dismissRefreshSnapshot();
        target=std::clamp(target,0,last);
        if(presenting) {
            if(target!=current) owner->focusItem(shelf.items()[target].stableId);
        } else {
            clearHover(false);
            owner->setShelfOffset(shelf.offsetAt(target));
            keyboardShelfTarget=true;
            refreshHover();
            updateTimer();
        }
        return true;
    }

    void refreshPresentation(const DvdShelfController *previous=nullptr)
    {
        updateFocusDistance();
        interaction.followCamera(camera);
        updateHomes();
        refreshVisible(previous,false);
        canvas->requestFrame();
        refreshHover();
        notify(true);
        updateTimer();
    }
};

DvdSceneWidget::DvdSceneWidget(QWidget *parent):QWidget(parent),d(std::make_unique<Impl>(this)) {}
bool DvdSceneWidget::receiversForStream() const
{
    return isSignalConnected(QMetaMethod::fromSignal(&DvdSceneWidget::streamFrame));
}
DvdSceneWidget::~DvdSceneWidget()
{
    d->timer.stop();
    // A top-level scene filters its own window. ChildRemoved is delivered
    // synchronously while the cover cache inside Impl is being destroyed.
    if (d->trackedWindow) d->trackedWindow->removeEventFilter(this);
    d->canvas->removeEventFilter(this);
}

bool DvdSceneWidget::setModel(std::shared_ptr<const ModelAsset> model)
{
    QSet<QString> names;
    if(model) for(const auto &node:model->nodes) names.insert(node.name);
    if(!model || !names.contains("back") || !names.contains("front")
        || !names.contains("spine") || !names.contains("disc")) {
        emit sceneError(QStringLiteral("DVD model requires back/spine/front/disc nodes"));
        return false;
    }
    auto factory=std::make_unique<DvdCaseFactory>(model,d->covers.placeholder());
    if(model->sourcePath==":/dvd_scene/dvd-detailed.glb" && factory->hasShelfModel()) {
        GltfLoader loader;
        for(auto size:{CaseSize::Double,CaseSize::Triple}) {
            const auto variant=loadDvdModel(loader,size);
            if(!variant) { emit sceneError(variant.error); return false; }
            factory->setVariant(size,variant.asset);
        }
    }
    d->resetScheduling();
    d->interaction.reset();
    d->pressedItem={};
    d->pendingOpenId.clear();
    d->hoverCandidate.clear();
    d->finishRefresh();
    d->cancelDragFrame();
    d->resetQuality();
    d->restoreResolution();
    d->cases.clear();
    d->primitiveIds.clear();
    d->coverKeys.clear();
    d->coverHeights.clear();
    d->packedRequests.clear();
    d->readyCovers.clear();
    d->queuedAt.clear();
    d->awaitingDraw=false;
    d->canvas->purgeColdTextures();
    d->motion=Impl::Motion::LayoutReset;
    d->restartWarmup();
    d->waiting.clear();
    d->subscribers.clear();
    d->covers.resetDescriptors();
    d->covers.retainRequests({});
    d->scene->clear();
    d->closedPoints.clear(); d->openPoints.clear();
    d->focusViewport.reset();
    d->projectionCache={};
    d->focusedCoverId.clear();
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
            if(node.name=="disc" || node.name=="DVD_Shelf") continue;
            for(const auto &primitive:node.primitives) if(primitive.mesh)
                for(const auto &vertex:primitive.mesh->vertices)
                    points.push_back(rotation.rotatedVector(matrix.map(
                        {vertex.position[0],vertex.position[1],vertex.position[2]}))-pivot);
        }
    }
    float left=1e20f,right=-1e20f;
    for(const auto &point:d->closedPoints) { left=std::min(left,point.x()); right=std::max(right,point.x()); }
    d->closedCenterX=d->closedPoints.empty()?0:(left+right)*0.5f;
    d->factory=std::move(factory);
    d->updateFocusDistance();
    d->refreshVisible();
    d->canvas->requestFrame();
    d->notify(true);
    d->updateTimer();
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
    QSet<QString> resized;
    for(const auto &item:next.items()) {
        const int prior=previous.indexOf(item.stableId);
        if(prior>=0 && previous.items()[prior].caseSize!=item.caseSize) resized.insert(item.stableId);
    }
    const auto changes=removed+inserted+reordered+resized.size();
    const auto selected=d->interaction.selectedId();
    const bool selectionSurvives=!selected.isEmpty() && next.indexOf(selected)>=0 && !resized.contains(selected);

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
        && isVisible() && d->factory && d->motionLevel==motion::MotionLevel::Full;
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
                    next.lastOffset()*0.5f));
        } else {
            const float shift=next.offsetAt(next.indexOf(anchor))-previous.offsetAt(previous.indexOf(anchor));
            d->shelfOffset=d->shelfTargetOffset=next.clampShelfOffset(d->shelfOffset+shift);
        }
        d->initialShelfPosition=initial || next.items().isEmpty();
    }
    d->cancelDragFrame();
    d->resetQuality();
    d->restoreResolution();
    auto oldShelf=std::exchange(d->shelf,std::move(next));
    d->visibleRanges.reset();
    d->motion=Impl::Motion::LayoutReset;
    d->waiting.clear();
    d->covers.resetDescriptors();
    d->coverKeys.clear(); // re-check path versions after an explicit data update
    for(auto it=d->cases.begin();it!=d->cases.end();) {
        if(resized.contains(it->first)) d->removeCase(it++,false);
        else if(d->shelf.indexOf(it->first)<0) d->removeCase(it++,animateCases);
        else ++it;
    }
    if(!selected.isEmpty() && !selectionSurvives) {
        d->interaction.reset();
        d->pendingOpenId.clear();
    }
    if(animateCases) {
        d->layoutStart=d->now()+(removed?caseFadeDuration*0.8:0);
        const auto [left,right]=d->shelfBounds(unloadMargin);
        for(const auto &[id,instance]:d->cases) {
            if(id==selected) continue;
            const auto home=d->shelfHome(instance,d->shelf.indexOf(id),left,right);
            const float distance=instance.home.translation.x()-home.translation.x();
            if(std::abs(distance)>1e-5f) d->layoutOffsets.insert(id,distance);
        }
    }
    d->refreshPresentation(animateCases?&oldShelf:nullptr);
    d->restartWarmup();
    for(const auto &item:d->shelf.items())
        if(item.selected) { focusItem(item.stableId); break; }
    return true;
}

bool DvdSceneWidget::updateItem(const DvdItemViewModel &item)
{
    auto items=d->shelf.items();
    const auto index=d->shelf.indexOf(item.stableId);
    if(index<0) return false;
    if(d->streamMode>=StreamMode::Predict && items[index].coverPath==item.coverPath
       && items[index].alternateCoverPath==item.alternateCoverPath
       && items[index].displayOrder==item.displayOrder && items[index].selected==item.selected) {
        items[index]=item;
        if(!d->shelf.setItems(std::move(items))) return false;
        d->refreshVisible();
        d->canvas->requestFrame();
        return true;
    }
    items[index]=item;
    return setItems(std::move(items));
}

bool DvdSceneWidget::focusItem(const QString &id)
{
    if(!d->factory || d->shelf.indexOf(id)<0) return false;
    const auto size=d->shelf.items()[d->shelf.indexOf(id)].caseSize;
    if(size!=d->focusSize) {
        d->focusSize=size;
        d->focusViewport.reset();
    }
    d->updateFocusDistance();
    d->keyboardShelfTarget=false;
    if(id!=selectedId() || state()==DvdInteractionController::State::Returning)
        d->pendingOpenId.clear();
    const float slot=d->shelf.offsetAt(d->shelf.indexOf(id));
    const auto [left,right]=d->shelfBounds();
    const float localX=slot-d->shelfOffset;
    if(!d->cases.contains(id)
        || (id!=selectedId() && (localX<left || localX>right))) {
        d->selectingDestination=true;
        setShelfOffset(slot,true);
        d->selectingDestination=false;
    }
    const bool result=d->interaction.select(id,d->camera,d->now());
    d->refreshVisible();
    d->notify();
    d->canvas->requestFrame();
    d->updateTimer();
    return result;
}
void DvdSceneWidget::returnToShelf()
{
    d->pendingOpenId.clear();
    const auto prior=d->interaction.selectedId();
    d->interaction.returnToShelf(d->now());
    if(prior!=d->interaction.selectedId()) d->refreshVisible();
    d->notify();
    d->canvas->requestFrame();
    d->updateTimer();
}
bool DvdSceneWidget::canExpand() const { return d->expansionFits; }
void DvdSceneWidget::toggleOpen()
{
    if(state()==DvdInteractionController::State::Focusing) {
        d->pendingOpenId=selectedId();
        if(d->motionLevel!=motion::MotionLevel::Full) {
            d->interaction.setMotionLevel(d->motionLevel,d->camera,d->now());
            d->consumePendingOpen();
            d->notify();
            d->updateTimer();
        }
        return;
    }
    d->updateFocusDistance();
    if(!isExpanded() && !canExpand() && state()==DvdInteractionController::State::Focused) {
        emit expansionBlocked();
        return;
    }
    d->interaction.toggleOpen(d->now()); d->notify(); d->canvas->requestFrame(); d->updateTimer();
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
    return projectedBounds(true);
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
    return projectedBounds(false);
}
std::optional<QRectF> DvdSceneWidget::projectedBounds(bool frontOnly) const
{
    const auto it=d->cases.find(selectedId());
    if(it==d->cases.end()) return {};
    const auto viewport=d->canvas->size();
    const auto matrices=d->camera.matrices(viewport);
    if(!matrices) return {};
    auto &cache=d->projectionCache;
    if(cache.root!=it->second.root || cache.viewport!=viewport || cache.viewProjection!=matrices->viewProjection)
        cache={it->second.root,viewport,matrices->viewProjection,{}};
    std::optional<QRectF> bounds;
    const auto &parts=frontOnly ? it->second.coverPrimitives : it->second.primitives;
    for(const auto part:parts) {
        const auto *node=d->scene->node(part);
        if(!node) return {};
        if(!node->mesh) continue;
        if(frontOnly ? node->parent!=it->second.front : node->parent==it->second.disc) continue;
        const auto world=d->scene->worldMatrix(part);
        if(!world) return {};
        if(node->mesh->vertices.empty()) continue;
        auto &entry=cache.primitives[part];
        if(entry.mesh!=node->mesh || entry.world!=*world) {
            entry={node->mesh,*world,{}};
            auto localProjection=*matrices;
            localProjection.viewProjection*=*world;
            QPointF lower(1e20,1e20),upper(-1e20,-1e20);
            bool valid=true;
            for(const auto &vertex:node->mesh->vertices) {
                const auto point=localProjection.project(
                    {vertex.position[0],vertex.position[1],vertex.position[2]},viewport);
                if(!point) { valid=false; break; }
                lower.setX(std::min(lower.x(),point->x())); lower.setY(std::min(lower.y(),point->y()));
                upper.setX(std::max(upper.x(),point->x())); upper.setY(std::max(upper.y(),point->y()));
            }
            if(valid) entry.bounds=QRectF(lower,upper);
        }
        if(!entry.bounds) return {};
        if(!bounds) bounds=entry.bounds;
        else {
            bounds->setTopLeft({std::min(bounds->left(),entry.bounds->left()),
                std::min(bounds->top(),entry.bounds->top())});
            bounds->setBottomRight({std::max(bounds->right(),entry.bounds->right()),
                std::max(bounds->bottom(),entry.bounds->bottom())});
        }
    }
    return bounds;
}
std::optional<QPointF> DvdSceneWidget::selectedSpineCenter() const
{
    const auto it=d->cases.find(selectedId());
    if(it==d->cases.end()) return {};
    const auto world=d->scene->worldMatrix(it->second.spine);
    return world?d->camera.project(world->map(QVector3D(-it->second.backHomeTranslation.x(),0,0)),d->canvas->size()):std::nullopt;
}
void DvdSceneWidget::setFocusBottomInset(int pixels)
{
    pixels=std::max(0,pixels);
    if(d->focusBottomInset==pixels) return;
    d->focusBottomInset=pixels;
    d->focusViewport.reset();
    d->updateFocusDistance();
    d->interaction.followCamera(d->camera);
    d->canvas->requestFrame();
    emit presentationChanged();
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
    d->keyboardShelfTarget=false;
    d->initialShelfPosition=false;
    if(!std::isfinite(x)) { d->planner={}; return; }
    if(!d->directDrag) {
        d->cancelDragFrame();
        if(immediate && d->previewHeight) {
            d->resetQuality();
            d->restoreResolution();
        }
    }
    d->shelfTargetOffset=d->shelf.clampShelfOffset(x);
    d->motion=!immediate ? Impl::Motion::AnimatedTarget :
        d->directDrag ? Impl::Motion::DirectDrag : Impl::Motion::Jump;
    if(d->directDrag) {
        if(d->streamMode>=StreamMode::Predict) d->dragIdle.start(80);
    } else d->planner={};
    if(d->shelfMoving()) d->clearHover(false);
    if(immediate) {
        d->shelfOffset=d->shelfTargetOffset;
        d->lastUpdate=d->now()*1000;
        d->refreshPresentation();
    } else {
        if(d->streamMode>=StreamMode::Predict && !d->optimized()) d->refreshVisible();
        d->notify();
        d->updateTimer();
    }
}
float DvdSceneWidget::pixelsPerSlot() const
{
    return DvdShelfController::spacing*std::max(1,d->canvas->width())/(2*d->shelfHalfWidth());
}

void DvdSceneWidget::scrollShelf(float steps)
{
    if(!std::isfinite(steps) || steps==0) return;
    d->dismissRefreshSnapshot();
    d->clearHover(false);
    d->interaction.returnToShelf(d->now(),scrollCloseSpeed);
    setShelfOffset(d->shelfTargetOffset+steps*3*DvdShelfController::spacing);
    d->refreshHover();
    d->updateTimer();
}
void DvdSceneWidget::scrollToIndex(int index)
{
    d->finishRefresh();
    setShelfOffset(d->shelf.offsetAt(index),true);
}
void DvdSceneWidget::setDarkTheme(bool dark)
{
    d->canvas->setClearColor(QColor(dark?"#151c2b":"#eef1f7"));
}
void DvdSceneWidget::setMotionLevel(motion::MotionLevel level)
{
    d->applyMotionLevel(level);
}
motion::MotionLevel DvdSceneWidget::motionLevel() const
{
    return d->motionLevel;
}
void DvdSceneWidget::setMotionRenderPixelBudget(int maxPixels)
{
    d->motionRenderPixelBudget=maxPixels;
    d->updateMotionResolution();
}
void DvdSceneWidget::traceDiskKeys()
{
    d->experiment=qgetenv("DARKEYE_STREAM_EXPERIMENT");
    d->covers.traceDiskKeys(d->clockBase);
}
QJsonArray DvdSceneWidget::decodeTrace() const { return d->covers.decodeTrace(); }
QStringList DvdSceneWidget::diskKeys() const { return d->covers.diskKeys(); }
double DvdSceneWidget::streamTimeMs() const { return d->now()*1000; }
DvdSceneWidget::StreamMode DvdSceneWidget::streamMode() const { return d->streamMode; }

void DvdSceneWidget::configureShelfStreaming(const QString &directory,motion::MotionLevel level)
{
    d->desktopStreaming=true;
    setMotionRenderPixelBudget(1920*1080);
    const auto logPath=qEnvironmentVariable("DARKEYE_DVD_FRAME_LOG");
    if(!logPath.isEmpty() && !d->frameLog.isOpen()) {
        d->frameLog.setFileName(logPath);
        if(d->frameLog.open(QIODevice::WriteOnly|QIODevice::NewOnly))
            d->frameLog.write("ms,intervalMs,renderCpuMs,planMs,dragTotal,plansTotal,pending,ready,placeholders,decodesTotal,diskHitsTotal,visibleMissing,previewHeight,uploadBytes,width,height,slot\n");
    }
    setStreamMode(StreamMode::Predict);
    setSpineCacheDirectory(directory,2LL*1024*1024*1024);
    d->covers.setWorkers(std::clamp(QThread::idealThreadCount()-2,1,8));
    d->covers.enableBackgroundWrites();
    d->covers.setPrefetchBudget(32ULL*1024*1024);
    renderWidget()->setSceneSampleCount(4);
    renderWidget()->setStatisticsVisible(false);
    // Keep about two 4K shelf views in the LRU. Visible cases own their
    // current textures independently and retain full resolution on eviction.
    setCoverBudget(96ULL*1024*1024);
    setMotionLevel(level);
}

void DvdSceneWidget::setStreamMode(StreamMode mode)
{
    if(d->streamMode!=mode) {
        d->resetQuality();
        d->restoreResolution();
        d->coverKeys.clear();
        d->coverUploadTimer.stop();
        d->readyCovers.clear();
        d->queuedAt.clear();
        d->rejected.clear();
        d->covers.resetDescriptors();
        d->canvas->setStreamDemands({});
    }
    d->streamMode=mode;
    d->restartWarmup();
    d->canvas->setStreamBudget(d->budgeted(),mode==StreamMode::Resident ? 8*1024*1024 : 0);
    d->coverUploadTimer.setInterval(d->budgeted()?0:16);
    d->awaitingDraw=false;
    d->refreshVisible();
    if(!d->readyCovers.isEmpty()) d->coverUploadTimer.start();
    d->canvas->requestFrame();
}

void DvdSceneWidget::setSpineCacheDirectory(const QString &directory,qint64 budget)
{
    d->covers.setDiskCache(directory,budget);
}

CoverTextureCache::Statistics DvdSceneWidget::coverStatistics() const { return d->covers.statistics(); }

void DvdSceneWidget::invalidateCover(const QString &path)
{
    d->covers.invalidate(path);
    for(const auto &item:d->shelf.items()) {
        if(item.coverPath==path || item.alternateCoverPath==path) {
            setItems(d->shelf.items(),false);
            return;
        }
    }
    d->restartWarmup();
    d->coverKeys.clear();
    d->refreshVisible();
    d->canvas->requestFrame();
}

void DvdSceneWidget::setCoverBudget(quint64 bytes)
{
    d->covers.setBudget(bytes);
}
void DvdSceneWidget::purgeCoverCache()
{
    d->purgeCoverCache();
    if(isVisible()) {
        d->refreshVisible();
        d->canvas->requestFrame();
    }
}
QString DvdSceneWidget::selectedId() const { return d->interaction.selectedId(); }
DvdInteractionController::State DvdSceneWidget::state() const { return d->interaction.state(); }
float DvdSceneWidget::offsetAt(int index) const { return d->shelf.offsetAt(index); }
int DvdSceneWidget::nearestIndex(float offset) const { return d->shelf.nearest(offset); }
int DvdSceneWidget::itemCount() const { return int(d->shelf.items().size()); }
int DvdSceneWidget::visibleItemCount() const { return int(d->cases.size()); }
int DvdSceneWidget::pendingCovers() const { return d->pending()+int(d->readyCovers.size())+int(d->awaitingDraw)+int(d->canvas->statistics().deferredTextures); }
quint64 DvdSceneWidget::cachedCoverBytes() const { return d->covers.bytes(); }
RhiSceneWidget *DvdSceneWidget::renderWidget() const { return d->canvas; }
const QList<DvdItemViewModel> &DvdSceneWidget::items() const { return d->shelf.items(); }

void DvdSceneWidget::showEvent(QShowEvent *event)
{
    d->streamSuspended=false;
    if(d->budgeted()) d->resumeDelivery();
    QWidget::showEvent(event);
    d->restartWarmup();
    if(d->trackedWindow!=window()) {
        if(d->trackedWindow) d->trackedWindow->removeEventFilter(this);
        d->trackedWindow=window();
        d->trackedWindow->installEventFilter(this);
    }
    d->resetScheduling();
    d->scheduler.setRefreshRate(d->currentRefreshRate());
    d->tick();
    // Re-request covers after a hide released the CPU cache.
    d->refreshVisible(nullptr,true);
    d->syncInteraction();
    d->canvas->requestFrame();
}
void DvdSceneWidget::hideEvent(QHideEvent *event)
{
    d->streamSuspended=true;
    d->dragButton=Qt::NoButton;
    d->suppressLeftClick=false;
    d->pressedItem={};
    d->hoverPositionValid=false;
    d->wheelScrolling=false;
    d->clearHover(false);
    d->resetScheduling();
    d->restoreResolution();
    d->purgeCoverCache();
    QWidget::hideEvent(event);
}

bool DvdSceneWidget::eventFilter(QObject *object,QEvent *event)
{
    if(object==d->trackedWindow && event->type()==QEvent::WindowStateChange) {
        if(window()->isMinimized()) d->canvas->setInteractionActive(true);
        d->resetScheduling();
        QTimer::singleShot(0,this,[this] {
            if(isVisible() && !window()->isMinimized()) {
                if(d->budgeted() && !d->awaitingDraw) d->resumeDelivery();
                d->scheduler.setRefreshRate(d->currentRefreshRate());
                d->refreshPresentation();
                d->canvas->requestFrame();
            } else {
                d->resetScheduling();
            }
        });
    }
    if(object==d->trackedWindow && event->type()==QEvent::ScreenChangeInternal) {
        d->resetScheduling();
        d->scheduler.setRefreshRate(d->currentRefreshRate());
        QTimer::singleShot(0,this,[this] {
            if(isVisible() && !window()->isMinimized()) {
                if(d->budgeted() && !d->awaitingDraw) d->resumeDelivery();
                d->refreshPresentation();
                d->canvas->requestFrame();
            }
        });
    }
    if(object!=d->canvas) return QWidget::eventFilter(object,event);
    switch(event->type()) {
    case QEvent::Resize:
        if(d->refreshSnapshot) d->refreshSnapshot->setGeometry(d->canvas->geometry());
        if(d->initialShelfPosition) d->positionInitialShelf();
        d->refreshPresentation();
        break;
    case QEvent::ScreenChangeInternal:
        d->resetScheduling();
        d->scheduler.setRefreshRate(d->currentRefreshRate());
        QTimer::singleShot(0,this,[this] {
            if(isVisible() && !window()->isMinimized()) {
                if(d->budgeted() && !d->awaitingDraw) d->resumeDelivery();
                d->refreshPresentation();
                d->canvas->requestFrame();
            }
        });
        break;
    case QEvent::DevicePixelRatioChange:
        d->planner={};
        d->refreshVisible(nullptr,true);
        break;
    case QEvent::MouseButtonPress: {
        const auto *mouse=static_cast<QMouseEvent *>(event);
        if(d->dragButton!=Qt::NoButton) return true;
        const bool snapshotDominated=d->snapshotDominates();
        d->dismissRefreshSnapshot();
        d->keyboardShelfTarget=false;
        d->dragButton=mouse->button();
        d->syncInteraction();
        d->cancelDragFrame();
        d->pressPosition=d->lastPosition=mouse->position();
        d->moved=false;
        d->lastDragTime=d->now();
        d->planner={};
        d->planner.anchor=d->planner.last=d->shelfOffset/DvdShelfController::spacing;
        d->planner.time=d->planner.lastTime=d->lastDragTime;
        d->dragVelocity=0;
        d->pressedItem={};
        d->hoverCandidate.clear();
        if(d->dragButton==Qt::LeftButton) d->suppressLeftClick=snapshotDominated;
        if(d->dragButton==Qt::LeftButton && !d->suppressLeftClick) {
            if(d->shelfMoving()) setShelfOffset(d->shelfOffset,true);
            const auto hit=d->pick(mouse->position());
            if(hit) {
                const auto id=d->primitiveIds.value(hit->node);
                if(const auto it=d->cases.find(id);it!=d->cases.end())
                    d->pressedItem={id,it->second.root,d->scene->node(hit->node)->parent,
                        id==selectedId(),isExpanded(),false};
            }
            if(isExpanded()) {
                const auto bounds=selectedCaseRect();
                d->pressedItem.insideOpenCase=bounds && bounds->contains(mouse->position());
            }
        }
        if(d->dragButton!=Qt::LeftButton) d->canvas->setCursor(Qt::ArrowCursor);
        d->canvas->setFocus();
        return true;
    }
    case QEvent::MouseMove: {
        d->keyboardShelfTarget=false;
        const auto *mouse=static_cast<QMouseEvent *>(event);
        // Accumulate sub-threshold motion until the gesture becomes a drag.
        const auto delta=mouse->position()-(d->moved ? d->lastPosition : d->pressPosition);
        d->lastPosition=mouse->position();
        if((mouse->position()-d->pressPosition).manhattanLength()>5) d->moved=true;
        if(d->dragButton==Qt::RightButton && d->moved) {
            d->dismissRefreshSnapshot();
            d->cameraReset.reset();
            d->clearHover(false);
            d->motion=Impl::Motion::CameraOnly;
            d->camera.yaw=std::clamp(d->camera.yaw-float(delta.x())*0.15f,-15.0f,15.0f);
            d->camera.pitch=std::clamp(d->camera.pitch-float(delta.y())*0.15f,-10.0f,10.0f);
            d->canvas->setCamera(d->camera);
            d->refreshPresentation();
        } else if((d->dragButton==Qt::MiddleButton || d->dragButton==Qt::LeftButton) && d->moved) {
            d->dismissRefreshSnapshot();
            d->clearHover(false);
            const float unitsPerPixel=2*d->shelfHalfWidth()/std::max(1,d->canvas->width());
            if(delta.x()!=0) d->interaction.returnToShelf(d->now(),scrollCloseSpeed);
            const float distance=-float(delta.x())*unitsPerPixel;
            const double time=d->now();
            d->dragVelocity=distance/float(std::max(0.008,time-d->lastDragTime));
            d->lastDragTime=time;
            d->moveShelf(distance);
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
        if(mouse->button()!=d->dragButton) return true;
        d->flushDrag();
        if((mouse->position()-d->pressPosition).manhattanLength()>5) d->moved=true;
        if(mouse->button()==Qt::LeftButton && d->moved && d->now()-d->lastDragTime<0.1) {
            const float limit=d->shelfHalfWidth();
            setShelfOffset(d->shelfOffset+std::clamp(d->dragVelocity*0.12f,-limit,limit));
        }
        d->dragButton=Qt::NoButton;
        if(d->previewHeight && !d->shelfMoving()) {
            d->dragIdle.stop();
            d->motion=Impl::Motion::Jump;
            d->planner={};
            d->finishPreview();
        }
        d->hoverPosition=mouse->position();
        d->hoverPositionValid=d->canvas->rect().contains(mouse->position().toPoint());
        d->refreshHover();
        d->updateTimer();
        const auto pressed=std::exchange(d->pressedItem,Impl::PressedItem{});
        if(mouse->button()==Qt::LeftButton && !d->suppressLeftClick && !d->moved && d->hoverPositionValid) {
            const auto &id=pressed.id;
            if(id.isEmpty()) {
                if(!pressed.insideOpenCase) returnToShelf();
                return true;
            }
            const auto it=d->cases.find(id);
            if(it==d->cases.end() || it->second.root!=pressed.root
                || (pressed.wasSelected && id!=selectedId())) return true;
            if(pressed.wasSelected && pressed.wasExpanded!=isExpanded()) return true;
            if(pressed.wasSelected && pressed.wasExpanded) {
                const auto &instance=it->second;
                if(pressed.part==instance.disc) {
                    emit discClicked(id);
                    return true;
                }
                if(pressed.part==instance.front) {
                    toggleOpen();
                } else if(pressed.part==instance.back) {
                    d->interaction.closeToBack(d->now());
                    d->notify();
                    d->updateTimer();
                } else {
                    return true;
                }
            } else if(pressed.insideOpenCase) {
                return true;
            } else if(pressed.wasSelected && state()!=DvdInteractionController::State::Returning) {
                toggleOpen();
            } else if(!focusItem(id)) {
                return true;
            }
            emit dvdClicked(id);
        }
        return true;
    }
    case QEvent::MouseButtonDblClick: {
        const auto *mouse=static_cast<QMouseEvent *>(event);
        const bool snapshotDominated=d->snapshotDominates();
        d->dismissRefreshSnapshot();
        d->dragButton=Qt::NoButton;
        d->pressedItem={};
        if(mouse->button()==Qt::RightButton) {
            d->clearHover(false);
            d->hoverPosition=mouse->position();
            d->hoverPositionValid=d->canvas->rect().contains(mouse->position().toPoint());
            if(d->camera.yaw!=0 || d->camera.pitch!=0)
                d->cameraReset=Impl::CameraReset{d->camera.yaw,d->camera.pitch,d->now()};
            d->refreshHover();
            d->updateTimer();
            return true;
        }
        // Qt delivers a double-click in place of the second press.
        if(mouse->button()!=Qt::LeftButton || std::exchange(d->suppressLeftClick,false)
            || snapshotDominated || isExpanded()) return true;
        if(d->shelfMoving()) setShelfOffset(d->shelfOffset,true);
        const auto id=d->hit(mouse->position());
        if(!id.isEmpty()) {
            if(id==selectedId() && state()==DvdInteractionController::State::Focusing) {
                toggleOpen();
            } else if(!focusItem(id)) {
                return true;
            }
            emit dvdDoubleClicked(id);
        }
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
        const auto phase=wheel->phase();
        if(phase==Qt::ScrollEnd && d->wheelScrolling) {
            d->wheelScrolling=false;
            d->updateTimer();
        }
        if(!wheel->modifiers().testFlag(Qt::ControlModifier)) {
            d->wheelScrolling=phase==Qt::ScrollBegin || phase==Qt::ScrollUpdate || phase==Qt::ScrollMomentum;
            if(amount!=0) {
                scrollShelf(-amount*speed/(pixels?60.0f:120.0f));
            } else {
                if(d->wheelScrolling) d->clearHover(false);
                d->refreshHover();
                d->updateTimer();
            }
        }
        return true;
    }
    case QEvent::KeyPress: {
        const auto *key=static_cast<QKeyEvent *>(event);
        if(!(key->modifiers() & ~Qt::KeypadModifier)
            && d->handleNavigationKey(key->key(),key->isAutoRepeat())) return true;
        break;
    }
    case QEvent::Enter:
        d->hoverPosition=static_cast<QEnterEvent *>(event)->position();
        d->hoverPositionValid=true;
        d->refreshHover(); d->updateTimer(); break;
    case QEvent::Leave:
        d->hoverPositionValid=false;
        d->clearHover(d->dragButton==Qt::NoButton && !d->shelfMoving() && !d->cameraReset);
        d->updateTimer(); break;
    case QEvent::UngrabMouse:
        d->flushDrag();
        d->dragButton=Qt::NoButton;
        d->pressedItem={};
        d->refreshHover(); d->updateTimer(); break;
    default:break;
    }
    return QWidget::eventFilter(object,event);
}
} // namespace darkeye::dvd_scene
