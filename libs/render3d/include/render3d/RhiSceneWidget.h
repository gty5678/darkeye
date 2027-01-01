#pragma once

#include "Mesh.h"
#include "Camera.h"
#include "Scene.h"
#include "Lighting.h"

#include <QColor>
#include <QHash>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QQuaternion>
#include <QRhiWidget>
#include <memory>
#include <source_location>

class QAction;
class QShowEvent;
class QHideEvent;

namespace darkeye::render3d {

class Renderer;

// An immutable demand belongs to a live node, never to the shared image.
struct StreamDemand {
    QString id,version,reason;
    quint64 interaction=0;
    int priority=3;
    bool allows(const TextureData &t) const {
        return t.original && t.stream==TextureData::Stream::Cover && !t.streamKey.isEmpty()
            && !id.isEmpty() && interaction && !version.isEmpty() && version==t.streamVersion
            && (reason=="focus" || reason=="hover" || reason=="return");
    }
};

struct StreamWindow {
    quint64 serial=1,draw=0,bytes=0;
    qint64 deadline=-1;
    int count=0;
    quint64 attempt=0;
    void begin(quint64 id) { attempt=id; }
    bool fail(quint64 expected,quint64 id) {
        if(serial!=expected || !id || id!=attempt) return false;
        reset();
        return true;
    }
    void record(quint64 id,qint64 now=0) {
        if(!draw) deadline=now+150;
        attempt=0;
        draw=id;
    }
    bool expired(quint64 expected,qint64 now) const {
        return draw && serial==expected && now>=deadline;
    }
    bool close(quint64 expected) {
        if(serial!=expected || !draw) return false;
        reset();
        return true;
    }
private:
    void reset() {
        ++serial;
        draw=attempt=bytes=count=0;
        deadline=-1;
    }
};

struct RenderStatistics {
    quint64 drawId=0,windowId=0,lostFeedback=0,unmatched=0,superseded=0,failedDraws=0;
    quint64 oversizeUploads=0,rejectedUploads=0;
    QJsonObject proof;
    int accumulationSamples=0;
    quint64 historyBytes=0, probeBytes=0;
    qint64 convergenceMs=0;
    QString accumulationReason;
    QString backend;
    QString deviceName;
    QString deviceType; // QRhiDriverInfo::DeviceType name (reported by driver, not inferred)
    quint64 deviceId = 0;
    quint64 vendorId = 0;
    QSize pixelSize;
    int samples = 1;
    quint64 submittedFrames = 0;
    quint64 resourceGenerations = 0;
    quint64 pipelineGenerations = 0;
    quint64 geometryUploads = 0;
    quint64 materialBindingBuilds = 0;
    quint64 spineBytes=0, coverBytes=0, placeholderBytes=0, whiteBytes=0, mipBytes=0;
    quint64 repeatUploadBytes=0;
    quint64 coldBytes=0, coldHits=0, deferredTextures=0, streamUploads=0;
    int coldCount=0;
    quint64 textureUploads = 0;
    quint64 textureUploadBytes = 0;
    // Only this renderer's buffers; excludes Qt render targets/driver overhead.
    quint64 bufferBytes = 0;
    quint64 textureBytes = 0; // source texels + renderer-owned linear targets
    quint64 sourceTextureBytes = 0; // excludes Qt targets, padding and driver allocations
    int geometryCount = 0;
    int textureCount = 0;
    int drawCalls = 0;
    int visibleItems = 0;
    int transmissionPasses = 0;
    int transmissionFallbackItems = 0; // distant overlaps sharing a merged snapshot
    // Orthographic shadow fit diagnostics (world units; 0 when shadows off).
    float shadowLightWidth = 0;
    float shadowLightHeight = 0;
    float shadowDepthRange = 0;
    float shadowWorldTexel = 0; // world units per 2048px shadow texel
    double cpuFrameMs = 0;
};

class RhiSceneWidget final : public QRhiWidget {
    Q_OBJECT
    Q_PROPERTY(bool statisticsVisible READ statisticsVisible WRITE setStatisticsVisible NOTIFY statisticsVisibleChanged)
public:
    explicit RhiSceneWidget(QWidget *parent = nullptr);
    ~RhiSceneWidget() override;

    // Invalid CPU data is rejected without replacing the current scene.
    bool setMesh(MeshData mesh);
    void setScene(std::shared_ptr<Scene> scene);
    [[nodiscard]] std::shared_ptr<Scene> scene() const { return m_scene; }
    bool setCamera(const Camera &camera);
    [[nodiscard]] Camera camera() const { return m_camera; }
    void setRotation(const QQuaternion &rotation);
    bool setCameraDistance(float distance);
    void requestFrame(std::source_location from=std::source_location::current());
    void traceFrame(const char *event,std::source_location from=std::source_location::current()) const;
    void setClearColor(const QColor &color);
    // Apply MSAA to the linear scene independently of the final fullscreen
    // presentation. Zero follows the QRhiWidget target for existing callers.
    void setSceneSampleCount(int samples);
    int sceneSampleCount() const { return m_sceneSamples ? m_sceneSamples : sampleCount(); }
    // Source texture budget excludes render targets and driver allocations.
    void setStreamDemands(QHash<NodeId,StreamDemand> demands);
    void setStreamBudget(bool enabled,quint64 coldBytes=0);
    void purgeColdTextures();
    void notifyMemoryPressure();
    const TextureData *drawnTexture(NodeId node) const;
    void collectStreamImages(QHash<qint64,quint64> &images) const;
    bool textureResident(const TextureData *source) const;
    void setTextureBudget(quint64 bytes);
    void setEnvironment(std::shared_ptr<const EnvironmentMap> environment);
    [[nodiscard]] QColor clearColor() const { return m_clearColor; }
    [[nodiscard]] QString environmentSource() const;
    // Experimental. Hosts can pause refinement without changing user preferences.
    void setProgressiveEnabled(bool enabled);
    void setInteractionActive(bool active);
    bool progressiveEnabled() const { return m_progressive; }
    // Call when baked room geometry or materials change in place.
    void invalidateReflectionProbe();
    void setLighting(const LightingSettings &settings);
    [[nodiscard]] LightingSettings lighting() const;
    [[nodiscard]] const RenderStatistics &statistics() const;
    [[nodiscard]] QString lastError() const;
    // Optional overlay, disabled by default. The action can be shared with a host menu.
    void setStatisticsVisible(bool visible);
    [[nodiscard]] bool statisticsVisible() const { return m_statisticsVisible; }
    [[nodiscard]] QAction *statisticsAction() const { return m_statisticsAction; }

signals:
    // The hide grace period expired. Hosts can drop reloadable CPU images.
    void hiddenResourcesReleased();
    void beforeDraw();
    void drawFailed(quint64 windowId,quint64 drawId);
    void drawRecorded();
    void drawClosed(quint64 drawId,bool submitted);
    void renderingError(const QString &message);
    void renderingRecovered();
    void statisticsVisibleChanged(bool visible);

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;
    void render(QRhiCommandBuffer *cb) override;
    void releaseResources() override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    bool m_retryDraw=false;
    bool m_uncertainFeedback=false;
    quint64 m_ignoredWindow=0;
    void closeWindow(quint64 serial,bool submitted);
    void checkWindow(quint64 serial);
    void resetAccumulation(const QString &reason);
    void scheduleSample();
    void expireSamples();
    bool m_progressive=false, m_interacting=false, m_pending=false, m_advance=false;
    bool m_blocked=false;
    quint64 m_epoch=0, m_sceneRevision=0;
    qreal m_dpr=0;
    int m_sceneSamples=0;
    QElapsedTimer m_stable;
    void reportError(const QString &message);

    // CPU state survives releaseResources(); Renderer owns all GPU resources.
    std::shared_ptr<Scene> m_scene;
    QQuaternion m_rotation;
    Camera m_camera;
    QColor m_clearColor{QStringLiteral("#151c2b")};
    std::unique_ptr<Renderer> m_renderer;
    QElapsedTimer m_animationClock;
    RenderStatistics m_statistics;
    QString m_lastError;
    struct StatisticsOverlay;
    std::unique_ptr<StatisticsOverlay> m_statisticsOverlay;
    QAction *m_statisticsAction = nullptr;
    bool m_statisticsVisible = false;
    quint64 m_visibilityGeneration = 0;
};

} // namespace darkeye::render3d
