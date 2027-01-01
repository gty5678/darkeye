#include "render3d/RhiSceneWidget.h"
#include "Renderer.h"
#ifdef DARKEYE_METAL_PROBE
#include "MetalFrameProbe.h"
#endif

#include <QLoggingCategory>
#include <QElapsedTimer>
#include <QAction>
#include <QFrame>
#include <QHideEvent>
#include <QLabel>
#include <QShowEvent>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QPointer>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <utility>

Q_DECLARE_LOGGING_CATEGORY(render3dLog)

namespace darkeye::render3d {

namespace {
class StatisticsPanel final : public QFrame {
public:
    explicit StatisticsPanel(QWidget *parent)
        : QFrame(parent,Qt::Tool|Qt::FramelessWindowHint|Qt::WindowDoesNotAcceptFocus) {}
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QColor(QStringLiteral("#596273")));
        painter.setBrush(QColor(20,24,33,225));
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5,0.5,-0.5,-0.5),6,6);
    }
};
}

struct RhiSceneWidget::StatisticsOverlay {
    RhiSceneWidget *owner;
    QPointer<QFrame> panel;
    QPointer<QWidget> trackedWindow;
    QLabel *values;
    QTimer timer;
    QElapsedTimer clock;
    quint64 previousFrames = 0;
    quint64 previousUploadBytes = 0;

    explicit StatisticsOverlay(RhiSceneWidget *widget)
        : owner(widget), panel(new StatisticsPanel(widget)),
          values(new QLabel(panel))
    {
        // Use a non-activating overlay window: repainting text in the canvas's
        // backing store would submit extra QRhi frames and skew the FPS count.
        panel->setAttribute(Qt::WA_ShowWithoutActivating);
        panel->setAttribute(Qt::WA_TranslucentBackground);
        panel->setObjectName(QStringLiteral("RhiStatisticsPanel"));
        panel->setStyleSheet(QStringLiteral(
            "QFrame#RhiStatisticsPanel QLabel { color:#e6edf3;background:transparent;"
            " border:0;font-size:12px; }"
            "QFrame#RhiStatisticsPanel QToolButton { color:#cbd5e1;background:transparent;"
            " border:0;font-size:16px; }"
            "QFrame#RhiStatisticsPanel QToolButton:hover { background:#465166; }"));
        auto *layout = new QVBoxLayout(panel);
        layout->setContentsMargins(4, 4, 4, 4);
        layout->setSpacing(4);
        auto *header = new QHBoxLayout;
        auto *title = new QLabel(QStringLiteral("渲染统计"),panel);
        title->setStyleSheet(QStringLiteral("font-weight:600;"));
        header->addWidget(title);
        header->addStretch();
        auto *close = new QToolButton(panel);
        close->setObjectName(QStringLiteral("RhiStatisticsClose"));
        close->setText(QStringLiteral("×"));
        close->setToolTip(QStringLiteral("关闭渲染统计"));
        close->setFixedSize(22,22);
        QObject::connect(close,&QToolButton::clicked,owner,[widget] { widget->setStatisticsVisible(false); });
        header->addWidget(close);
        layout->addLayout(header);
        values->setObjectName(QStringLiteral("RhiStatisticsValues"));
        values->setTextFormat(Qt::PlainText);
        values->setMinimumWidth(200);
        layout->addWidget(values);
        panel->move(12,12);
        panel->setToolTip(QStringLiteral(
            "FPS 按最近半秒的帧提交数统计；静止时按需渲染，可降至 0。\n"
            "CPU 为最近一帧的准备与命令录制耗时；纹理/目标为估算占用。"));
        timer.setInterval(500);
        QObject::connect(&timer,&QTimer::timeout,owner,[this] {
            const auto elapsed = clock.restart();
            const auto frames = owner->statistics().submittedFrames;
            const auto uploadBytes = owner->statistics().textureUploadBytes;
            update(elapsed>0 ? (frames-previousFrames)*1000.0/elapsed : 0,
                   elapsed>0 ? (uploadBytes-previousUploadBytes)*1000.0/elapsed/1048576.0 : 0);
            previousFrames = frames;
            previousUploadBytes = uploadBytes;
        });
        update(0);
    }

    ~StatisticsOverlay()
    {
        if(trackedWindow) trackedWindow->removeEventFilter(owner);
        delete panel.data();
    }

    void position()
    {
        auto *window=owner->window();
        if(trackedWindow!=window) {
            if(trackedWindow) trackedWindow->removeEventFilter(owner);
            trackedWindow=window;
            if(window!=owner) window->installEventFilter(owner);
        }
        panel->move(owner->mapToGlobal(QPoint(12,12)));
        const bool visible=owner->statisticsVisible() && owner->isVisible() && !window->isMinimized();
        panel->setVisible(visible);
        if(!visible) timer.stop();
        else if(!timer.isActive()) start();
    }

    void update(double fps,double uploadMiBPerSecond=0)
    {
        const auto &s = owner->statistics();
        const auto text = QStringLiteral(
            "FPS（提交）  %1\nCPU 帧耗时  %2 ms\n绘制调用  %3\n可见图元  %4\n"
            "透射遍数  %5\n纹理/目标  %6 MiB\n缓冲  %7 MiB\n纹理上传  %8 MiB/s\n%9 · %10×%11 · %12× MSAA")
            .arg(fps,0,'f',1).arg(s.cpuFrameMs,0,'f',2).arg(s.drawCalls).arg(s.visibleItems)
            .arg(s.transmissionPasses).arg(s.textureBytes/1048576.0,0,'f',1)
            .arg(s.bufferBytes/1048576.0,0,'f',1).arg(uploadMiBPerSecond,0,'f',1)
            .arg(s.backend.isEmpty()?QStringLiteral("初始化中"):s.backend)
            .arg(s.pixelSize.width()).arg(s.pixelSize.height()).arg(s.samples);
        if(values->text()!=text) {
            values->setText(text);
            panel->adjustSize();
        }
    }

    void start()
    {
        previousFrames = owner->statistics().submittedFrames;
        previousUploadBytes = owner->statistics().textureUploadBytes;
        clock.start();
        update(0);
        timer.start();
    }
};

RhiSceneWidget::RhiSceneWidget(QWidget *parent)
    : QRhiWidget(parent), m_scene(std::make_shared<Scene>()), m_renderer(std::make_unique<Renderer>())
{
#ifdef Q_OS_WIN
    setApi(Api::Direct3D11);
#endif
    setSampleCount(1);
    m_statisticsAction = new QAction(QStringLiteral("显示渲染统计"),this);
    m_statisticsAction->setObjectName(QStringLiteral("RhiToggleStatistics"));
    m_statisticsAction->setCheckable(true);
    connect(m_statisticsAction,&QAction::toggled,this,&RhiSceneWidget::setStatisticsVisible);
    addAction(m_statisticsAction);
    setContextMenuPolicy(Qt::ActionsContextMenu);
    connect(this, &QRhiWidget::frameSubmitted, this, [this] {
        ++m_statistics.submittedFrames;
        traceFrame("feedback");
        // Qt supplies no draw id. After an abandoned window the next signal
        // may belong to it. Sacrifice one acknowledgment and let the watchdog
        // retire the new draw if no further feedback arrives.
        if(std::exchange(m_uncertainFeedback,false)) {
            m_ignoredWindow=m_renderer->window.serial;
            ++m_statistics.unmatched;
        }
        else closeWindow(m_renderer->window.serial,true);
        scheduleSample();
    });
    connect(this, &QRhiWidget::renderFailed, this, [this] {
        resetAccumulation(QStringLiteral("submission"));
        m_blocked=true;
        reportError(QStringLiteral("QRhiWidget failed to initialize or submit a frame"));
    });
}

RhiSceneWidget::~RhiSceneWidget()
{
    if(m_statisticsOverlay) m_statisticsOverlay->timer.stop();
    // Renderer is destroyed before QRhiWidget releases its surface.
}

void RhiSceneWidget::setStatisticsVisible(bool visible)
{
    if(m_statisticsVisible==visible) return;
    m_statisticsVisible=visible;
    m_statisticsAction->setChecked(visible);
    if(visible && !m_statisticsOverlay)
        m_statisticsOverlay=std::make_unique<StatisticsOverlay>(this);
    if(m_statisticsOverlay) {
        if(visible) {
            m_statisticsOverlay->position();
        } else {
            m_statisticsOverlay->panel->hide();
            m_statisticsOverlay->timer.stop();
        }
    }
    emit statisticsVisibleChanged(visible);
}

void RhiSceneWidget::traceFrame(const char *event,std::source_location from) const
{
    static const bool enabled=qEnvironmentVariableIsSet("DARKEYE_TRACE_FRAMES");
    if(enabled) qInfo() << "frame-trace" << (m_animationClock.isValid()?m_animationClock.elapsed():-1)
        << event << from.function_name() << from.line() << "draw" << m_statistics.drawId
        << "submitted" << m_statistics.submittedFrames << "samples" << m_statistics.accumulationSamples
        << "epoch" << m_epoch << "pending" << m_pending << "active" << m_interacting;
}

void RhiSceneWidget::requestFrame(std::source_location from)
{
    traceFrame("update",from);
    update();
}

void RhiSceneWidget::setSceneSampleCount(int samples)
{
    if (samples < 0 || samples == m_sceneSamples) return;
    m_sceneSamples = samples;
    requestFrame();
}

void RhiSceneWidget::resetAccumulation(const QString &reason)
{
    ++m_epoch;
    m_pending=m_advance=m_blocked=false;
    m_stable.invalidate();
    m_statistics.accumulationSamples=0;
    m_statistics.convergenceMs=0;
    m_statistics.accumulationReason=reason;
    m_statistics.textureBytes-=std::min(m_statistics.historyBytes,m_statistics.textureBytes);
    m_statistics.historyBytes=0;
    m_renderer->discardHistory();
}

void RhiSceneWidget::setProgressiveEnabled(bool enabled)
{
    if(m_progressive==enabled) return;
    m_progressive=enabled;
    resetAccumulation(enabled?QStringLiteral("enabled"):QStringLiteral("disabled"));
    requestFrame();
}

void RhiSceneWidget::setInteractionActive(bool active)
{
    if(m_interacting==active) return;
    m_interacting=active;
    if(!m_progressive) return;
    const bool hadHistory=m_statistics.accumulationSamples>0;
    resetAccumulation(active?QStringLiteral("interaction"):QStringLiteral("settling"));
    if(!active || hadHistory) requestFrame();
}

void RhiSceneWidget::expireSamples()
{
    // One terminal transition per epoch. Even a lost paint must release pending.
    const auto elapsed=m_stable.elapsed();
    resetAccumulation(QStringLiteral("deadline"));
    m_statistics.convergenceMs=elapsed;
    m_blocked=true;
}

void RhiSceneWidget::scheduleSample()
{
    if(!m_progressive || m_interacting || m_pending || m_blocked || !isVisible()
       || window()->isMinimized() || m_statistics.accumulationSamples>=8) return;
    if(!m_stable.isValid()) m_stable.start();
    if(!m_statistics.accumulationSamples) {
        QTimer::singleShot(int(std::max<qint64>(0,750-m_stable.elapsed())),Qt::PreciseTimer,
                           this,[this,epoch=m_epoch] {
            if(epoch!=m_epoch || m_blocked || m_statistics.accumulationSamples>=8) return;
            const bool redraw=m_statistics.accumulationSamples>0;
            expireSamples();
            if(redraw && isVisible() && !window()->isMinimized()) requestFrame();
        });
    }
    traceFrame("sample-timer");
    m_pending=true;
    const int delay=int(std::max<qint64>(0,180-m_stable.elapsed()));
    QTimer::singleShot(delay,Qt::PreciseTimer,this,[this,epoch=m_epoch] {
        if(epoch!=m_epoch) return;
        if(!isVisible() || window()->isMinimized() || m_stable.elapsed()>=750) {
            const bool redraw=m_statistics.accumulationSamples>0;
            expireSamples();
            if(redraw && isVisible() && !window()->isMinimized()) requestFrame();
            return;
        }
        m_advance=true;
        requestFrame();
    });
}

void RhiSceneWidget::showEvent(QShowEvent *event)
{
    ++m_visibilityGeneration;
    QRhiWidget::showEvent(event);
    requestFrame(); // Rebuild GPU resources after an idle hidden page was trimmed.
    if(m_statisticsVisible && m_statisticsOverlay) {
        m_statisticsOverlay->position();
    }
}

void RhiSceneWidget::hideEvent(QHideEvent *event)
{
    if(m_statisticsOverlay) {
        m_statisticsOverlay->timer.stop();
        m_statisticsOverlay->panel->hide();
    }
    resetAccumulation(QStringLiteral("hidden"));
    QRhiWidget::hideEvent(event);
    // Keep short page switches cheap, but do not retain a hidden scene's
    // full-size HDR/MSAA/transmission targets indefinitely. CPU scene state
    // survives; prepare() recreates resources on the next visible frame.
    const auto generation = ++m_visibilityGeneration;
    QTimer::singleShot(1000, this, [this, generation] {
        if (generation != m_visibilityGeneration || isVisible()) return;
        const bool hadTextures = m_statistics.textureBytes > 0;
        releaseResources();
        // An idle window may not submit another frame to retire Metal's
        // deferred resources. Drain them only after the hide grace period.
        if (auto *device = rhi(); hadTextures && device && device->backend() == QRhi::Metal && !device->isRecordingFrame())
            device->finish();
        emit hiddenResourcesReleased();
    });
}

bool RhiSceneWidget::event(QEvent *event)
{
    if(m_progressive && (event->type()==QEvent::Resize || event->type()==QEvent::ParentChange
       || event->type()==QEvent::DevicePixelRatioChange || event->type()==QEvent::WindowStateChange))
        resetAccumulation(QStringLiteral("surface"));
    if(event->type()==QEvent::Paint || event->type()==QEvent::Expose || event->type()==QEvent::UpdateRequest)
        traceFrame(event->type()==QEvent::Paint?"paint":event->type()==QEvent::Expose?"expose":"request");
    const bool handled=QRhiWidget::event(event);
    if(m_statisticsOverlay && (event->type()==QEvent::Move || event->type()==QEvent::Resize
                              || event->type()==QEvent::ParentChange))
        m_statisticsOverlay->position();
    return handled;
}

bool RhiSceneWidget::eventFilter(QObject *object,QEvent *event)
{
    if(m_statisticsOverlay && object==m_statisticsOverlay->trackedWindow
       && (event->type()==QEvent::Move || event->type()==QEvent::Resize
           || event->type()==QEvent::WindowStateChange))
        m_statisticsOverlay->position();
    return QRhiWidget::eventFilter(object,event);
}

bool RhiSceneWidget::setMesh(MeshData mesh)
{
    auto scene = std::make_shared<Scene>();
    if (!mesh.empty()) {
        const auto node = scene->createNode();
        auto material = std::make_shared<Material>();
        material->doubleSided = true;
        QString error;
        if (!scene->setMesh(node, std::make_shared<const MeshData>(std::move(mesh)), material, &error)) {
            reportError(error);
            return false;
        }
    }
    setScene(std::move(scene));
    return true;
}

void RhiSceneWidget::checkWindow(quint64 serial)
{
    const auto &batch=m_renderer->window;
    if(serial!=batch.serial || !batch.draw) return;
    if(batch.expired(serial,m_animationClock.elapsed())) {
        closeWindow(serial,false);
        return;
    }
    QTimer::singleShot(std::max<qint64>(1,batch.deadline-m_animationClock.elapsed()),Qt::PreciseTimer,
                       this,[this,serial]{checkWindow(serial);});
}

void RhiSceneWidget::closeWindow(quint64 serial,bool submitted)
{
    auto &batch=m_renderer->window;
    const auto draw=batch.draw;
    if(!batch.close(serial)) {
        if(submitted) ++m_statistics.unmatched;
        return;
    }
    if(!submitted) {
        ++m_statistics.lostFeedback;
        m_uncertainFeedback=m_ignoredWindow!=serial;
    }
    emit drawClosed(draw,submitted);
}

void RhiSceneWidget::setStreamDemands(QHash<NodeId,StreamDemand> demands)
{
    m_renderer->demands=std::move(demands);
}

void RhiSceneWidget::setStreamBudget(bool enabled,quint64 bytes)
{
    m_renderer->setStreamBudget(enabled,bytes);
    m_renderer->trimCold(m_statistics);
    requestFrame();
}

const TextureData *RhiSceneWidget::drawnTexture(NodeId node) const
{
    return m_renderer->drawnTexture(node);
}

void RhiSceneWidget::notifyMemoryPressure()
{
    QMetaObject::invokeMethod(this,&RhiSceneWidget::purgeColdTextures,Qt::AutoConnection);
}

void RhiSceneWidget::purgeColdTextures()
{
    m_renderer->purgeCold();
    m_renderer->trimCold(m_statistics);
}

void RhiSceneWidget::collectStreamImages(QHash<qint64,quint64> &images) const
{
    m_renderer->collectStreamImages(images);
}

bool RhiSceneWidget::textureResident(const TextureData *source) const
{
    return m_renderer->resident(source);
}

void RhiSceneWidget::setScene(std::shared_ptr<Scene> scene)
{
    if(scene!=m_scene) { purgeColdTextures(); invalidateReflectionProbe(); }
    if(m_progressive) resetAccumulation(QStringLiteral("scene"));
    m_scene = scene ? std::move(scene) : std::make_shared<Scene>();
    requestFrame();
}

bool RhiSceneWidget::setCamera(const Camera &camera)
{
    QString error;
    if (!camera.matrices(1.0f, &error)) {
        reportError(error);
        return false;
    }
    if(m_progressive) resetAccumulation(QStringLiteral("camera"));
    m_camera = camera;
    requestFrame();
    return true;
}

void RhiSceneWidget::setRotation(const QQuaternion &rotation)
{
    if (rotation.isNull() || !std::isfinite(rotation.lengthSquared()))
        return;
    const auto normalized = rotation.normalized();
    if (m_rotation == normalized)
        return;
    if(m_progressive) resetAccumulation(QStringLiteral("rotation"));
    m_rotation = normalized;
    requestFrame();
}

bool RhiSceneWidget::setCameraDistance(float distance)
{
    if (std::isfinite(distance))
        distance = std::clamp(distance, 3.5f, 30.0f);
    if (m_camera.distance == distance)
        return true;
    auto camera = m_camera;
    camera.distance = distance;
    return setCamera(camera);
}

void RhiSceneWidget::setClearColor(const QColor &color)
{
    if (!color.isValid() || color == m_clearColor)
        return;
    if(m_progressive) resetAccumulation(QStringLiteral("background"));
    m_clearColor = color;
    requestFrame();
}

void RhiSceneWidget::setTextureBudget(quint64 bytes)
{
    if(m_progressive) resetAccumulation(QStringLiteral("textures"));
    m_renderer->setTextureBudget(bytes);
    requestFrame();
}

const RenderStatistics &RhiSceneWidget::statistics() const { return m_statistics; }
void RhiSceneWidget::setEnvironment(std::shared_ptr<const EnvironmentMap> environment)
{
    if(environment==m_renderer->environment()) return;
    invalidateReflectionProbe();
    if(m_progressive) resetAccumulation(QStringLiteral("environment"));
    m_renderer->setEnvironment(std::move(environment)); requestFrame();
}
QString RhiSceneWidget::environmentSource() const
{
    if (!m_renderer) return {};
    const auto &environment = m_renderer->environment();
    return environment ? environment->source : QString();
}

void RhiSceneWidget::invalidateReflectionProbe()
{
    auto settings=lighting();
    if(!settings.probe) return;
    settings.probe.reset();
    setLighting(settings);
}

void RhiSceneWidget::setLighting(const LightingSettings &settings)
{
    if(settings.probe && settings==lighting()) return;
    auto valid=settings;
    const auto clamp=[](float value,float low,float high,float fallback) {
        return std::isfinite(value)?std::clamp(value,low,high):fallback;
    };
    valid.exposure=clamp(valid.exposure,0.05f,8.0f,1);
    valid.environmentIntensity=clamp(valid.environmentIntensity,0,8,1);
    valid.environmentRotation=clamp(valid.environmentRotation,-360,360,0);
    valid.keyLightIntensity=clamp(valid.keyLightIntensity,0,8,2.4f);
    if(!std::isfinite(valid.keyLightDirection.lengthSquared()) || valid.keyLightDirection.lengthSquared()<1e-8f)
        valid.keyLightDirection={0.5f,1,0.6f};
    valid.keyLightDirection.normalize();
    if(!std::isfinite(valid.stripLightPosition.lengthSquared())) valid.stripLightPosition={};
    valid.stripLightHalfSize={clamp(valid.stripLightHalfSize.x(),0,100,0),clamp(valid.stripLightHalfSize.y(),0,100,0)};
    valid.stripLightRadiance=clamp(valid.stripLightRadiance,0,100,0);
    valid.aoRadius=clamp(valid.aoRadius,0.0001f,10,0.025f);
    valid.aoStrength=clamp(valid.aoStrength,0,3,1);
    valid.stripLightMode=static_cast<StripLightMode>(std::clamp(static_cast<int>(valid.stripLightMode),0,1));
    if(valid.stripLightMode==StripLightMode::Ltc) {
        const auto finiteVector=[](const QVector3D &v) {
            return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z());
        };
        bool validAxes=finiteVector(valid.ltcLightCenter) && finiteVector(valid.ltcLightAxisU)
            && finiteVector(valid.ltcLightAxisV);
        if(validAxes) {
            const float uLength=valid.ltcLightAxisU.lengthSquared();
            if(!std::isfinite(uLength) || uLength<1e-8f) validAxes=false;
            else {
                valid.ltcLightAxisU.normalize();
                valid.ltcLightAxisV-=valid.ltcLightAxisU*QVector3D::dotProduct(valid.ltcLightAxisU,valid.ltcLightAxisV);
                const float vLength=valid.ltcLightAxisV.lengthSquared();
                if(!std::isfinite(vLength) || vLength<1e-8f) validAxes=false;
                else valid.ltcLightAxisV.normalize();
            }
        }
        if(!validAxes) {
            // Degenerate/non-finite orientation or centre: fall back to the
            // legacy strip path with its own sanitized fields.
            valid.stripLightMode=StripLightMode::LegacyStrip;
        } else {
            valid.ltcLightHalfSize={clamp(valid.ltcLightHalfSize.x(),0,100,0),clamp(valid.ltcLightHalfSize.y(),0,100,0)};
            valid.ltcLightRadiance={clamp(valid.ltcLightRadiance.x(),0,100,0),
                clamp(valid.ltcLightRadiance.y(),0,100,0),clamp(valid.ltcLightRadiance.z(),0,100,0)};
            // Zero-area rectangles contribute no energy.
            if(valid.ltcLightHalfSize.x()<=0.0f || valid.ltcLightHalfSize.y()<=0.0f)
                valid.ltcLightRadiance={0,0,0};
        }
    }
    valid.shadowMode=static_cast<ShadowMode>(std::clamp(static_cast<int>(valid.shadowMode),0,2));
    if(valid.shadowMode==ShadowMode::Off) valid.shadows=false;
    valid.shadowLightAngularRadius=clamp(valid.shadowLightAngularRadius,0,30,1.0f);
    valid.shadowSearchRadiusTexels=clamp(valid.shadowSearchRadiusTexels,1,64,16.0f);
    valid.shadowMaxPenumbraTexels=clamp(valid.shadowMaxPenumbraTexels,1,128,48.0f);
    valid.shadowBlockerSamples=std::clamp(valid.shadowBlockerSamples,8,16);
    valid.shadowFilterSamples=std::clamp(valid.shadowFilterSamples,12,32);
    valid.aoMode=static_cast<AoMode>(std::clamp(static_cast<int>(valid.aoMode),0,1));
    valid.aoThickness=clamp(valid.aoThickness,0,10,0.01f);
    valid.aoGtaoDirections=std::clamp(valid.aoGtaoDirections,4,6);
    valid.aoGtaoSteps=std::clamp(valid.aoGtaoSteps,4,6);
    valid.debugView=static_cast<DebugView>(std::clamp(static_cast<int>(valid.debugView),0,6));
    valid.transmissionPassLimit=std::clamp(valid.transmissionPassLimit,1,16);
    const auto previous=lighting();
    if(valid.probe && valid==previous) return;
    // A copied settings object carries the old bake. Only a fresh snapshot
    // can publish a room for changed lighting.
    if(valid.probe==previous.probe) valid.probe.reset();
    if(m_progressive) resetAccumulation(QStringLiteral("lighting"));
    m_renderer->setLighting(valid); requestFrame();
}
LightingSettings RhiSceneWidget::lighting() const { return m_renderer->lighting(); }
QString RhiSceneWidget::lastError() const { return m_lastError; }

void RhiSceneWidget::reportError(const QString &message)
{
    if (m_lastError == message)
        return;
    m_lastError = message;
    qCCritical(render3dLog).noquote() << message;
    emit renderingError(message);
}

void RhiSceneWidget::render(QRhiCommandBuffer *cb)
{
    auto *target = renderTarget();
    if (!target || target->pixelSize().isEmpty())
        return;
    traceFrame("render");
    emit beforeDraw();
    const auto size = target->pixelSize();
    int samples = target->sampleCount();
    if (m_sceneSamples) {
        samples = 1;
        for (int supported : rhi()->supportedSampleCounts())
            if (supported <= m_sceneSamples) samples = std::max(samples, supported);
    }
    QElapsedTimer frameTimer;
    frameTimer.start();
    if(m_progressive) {
        if(m_statistics.pixelSize!=size || m_statistics.samples!=samples || m_dpr!=devicePixelRatioF())
            resetAccumulation(QStringLiteral("surface"));
        else if(m_sceneRevision!=m_scene->revision())
            resetAccumulation(QStringLiteral("scene"));
        m_sceneRevision=m_scene->revision();
        m_dpr=devicePixelRatioF();
    }
    if (m_statistics.pixelSize != size) {
        qCInfo(render3dLog) << "Surface size" << size << "DPR" << devicePixelRatioF();
        m_statistics.pixelSize = size;
    }
    m_statistics.samples = samples;
    if (!m_animationClock.isValid())
        m_animationClock.start();
    const float animationTime = float(double(m_animationClock.nsecsElapsed()) / 1e9);
    QString error;
    ++m_statistics.drawId;
    auto &batch=m_renderer->window;
    const auto serial=batch.serial,draw=m_statistics.drawId;
    batch.begin(draw);
    m_statistics.windowId=serial;
    auto items=m_scene->renderItems();
    m_renderer->filterStream(rhi(),items,m_statistics);
    if(m_renderer->rejected) reportError(QStringLiteral("Oversize stream texture lacks original demand"));
    if(m_progressive && !m_interacting && !m_blocked) {
        if(quint64(size.width())*size.height()*16>32*1024*1024) {
            m_blocked=true;
            m_statistics.accumulationReason=QStringLiteral("budget");
        } else if(std::any_of(items.begin(),items.end(),[](const RenderItem &item) {
            return item.material && item.material->sparkle.z()>0.5f && item.material->sparkle.w()<=0.5f;
        })) {
            m_blocked=true;
            m_statistics.accumulationReason=QStringLiteral("sparkle");
        }
    }
    const auto prepare = [&] { return m_renderer->prepare(rhi(),target,samples,items,cb,m_statistics,error); };
    bool ready=prepare();
    // Each retry either removes one failed stream texture from all passes
    // or steps down one optional lighting feature. Keep the draw's debit.
    while(!ready) {
        if(m_renderer->streamFailed) {
            reportError(error);
            error.clear();
            const auto deferred=m_statistics.deferredTextures;
            m_renderer->filterStream(rhi(),items,m_statistics);
            m_statistics.deferredTextures+=deferred;
            ready=prepare();
            continue;
        }
        auto settings=lighting();
        const auto failure=m_renderer->lightingFailure();
        if(failure==LightingResources::Failure::Shadow && settings.shadows) {
            qCWarning(render3dLog) << "Disabling shadow map:" << error;
            settings.shadows=false;
        } else if(failure==LightingResources::Failure::AmbientOcclusion && settings.ambientOcclusion) {
            if(settings.aoMode==AoMode::Gtao) {
                qCWarning(render3dLog) << "Falling back to legacy SSAO:" << error;
                settings.aoMode=AoMode::Legacy;
            } else {
                qCWarning(render3dLog) << "Disabling ambient occlusion:" << error;
                settings.ambientOcclusion=false;
            }
        } else if(settings.probe) {
            qCWarning(render3dLog)<<"Disabling reflection probe:"<<error;
            settings.probe.reset();
        } else break;
        resetAccumulation(QStringLiteral("fallback"));
        m_renderer->setLighting(settings);
        error.clear();
        ready=prepare();
    }
    const bool advance=m_advance && !m_blocked && isVisible() && !window()->isMinimized()
        && m_stable.elapsed()<750;
    if(m_advance) {
        m_pending=m_advance=false;
        if(!advance) expireSamples();
    }
#ifdef DARKEYE_STREAM_TEST_HOOKS
    if(ready && batch.count && property("_testFailAfterDebit").toBool()) {
        setProperty("_testFailAfterDebit",false);
        ready=false;
        error=QStringLiteral("Injected failure after stream debit");
    }
#endif
    if (!ready || !m_renderer->draw(advance,target, cb, m_camera, m_rotation, m_clearColor, animationTime, m_statistics, error)) {
        ++m_statistics.failedDraws;
        resetAccumulation(QStringLiteral("error"));
        m_blocked=true;
        cb->beginPass(target, QColor(Qt::darkRed), {1.0f, 0});
        cb->endPass();
        // prepare commits successful resource updates even on failure. Keep
        // those resources, retire this debit once, and re-filter on retry.
        if(batch.fail(serial,draw)) {
            m_uncertainFeedback=true;
            m_statistics.deferredTextures=0;
            emit drawFailed(serial,draw);
            if(!m_retryDraw) {
                m_retryDraw=true;
                QTimer::singleShot(0,this,[this,draw] {
                    if(m_retryDraw && draw==m_statistics.drawId && isVisible()) requestFrame();
                });
            }
        }
        reportError(error);
        return;
    }
    m_retryDraw=false;
    if(advance) {
        m_blocked=m_statistics.accumulationSamples==0;
        m_statistics.convergenceMs=m_stable.elapsed();
        if(!m_blocked && m_statistics.convergenceMs>=750) {
            expireSamples();
            requestFrame();
        }
    }
    // Some surfaces omit submission feedback. Allow one fallback per rendered
    // sample. The epoch watchdog handles a lost paint independently.
    if(m_progressive && !m_interacting && !m_blocked && !m_pending
       && m_statistics.accumulationSamples<8) {
        if(!m_stable.isValid()) m_stable.start();
        QTimer::singleShot(60,this,[this,epoch=m_epoch,frames=m_statistics.submittedFrames] {
            if(epoch==m_epoch && frames==m_statistics.submittedFrames) scheduleSample();
        });
    }
    m_statistics.cpuFrameMs = double(frameTimer.nsecsElapsed()) / 1e6;
#ifdef DARKEYE_METAL_PROBE
    metalProbe::observe(this,rhi(),cb);
#endif
    if (!m_lastError.isEmpty()) {
        m_lastError.clear();
        emit renderingRecovered();
    }
    const bool first=!batch.draw;
    if(!first) ++m_statistics.superseded;
    batch.record(m_statistics.drawId,m_animationClock.elapsed());
    if(first) checkWindow(batch.serial);
    emit drawRecorded();
    if(m_statistics.deferredTextures) QTimer::singleShot(0,this,[this]{ requestFrame(); });
}

void RhiSceneWidget::releaseResources()
{
    m_statistics.transmissionPasses=0;
    m_statistics.transmissionFallbackItems=0;
    qCInfo(render3dLog) << "Release GPU resources" << this;
    resetAccumulation(QStringLiteral("release"));
    m_statistics.probeBytes=0;
    closeWindow(m_renderer->window.serial,false);
    m_renderer->release();
    m_statistics.deferredTextures=0;
    m_statistics.coldCount=0;
    m_statistics.coldBytes=0;
    m_statistics.bufferBytes = 0;
    m_statistics.textureBytes = 0;
    m_statistics.sourceTextureBytes = 0;
    m_statistics.geometryCount = 0;
    m_statistics.textureCount = 0;
    m_statistics.shadowLightWidth = 0;
    m_statistics.shadowLightHeight = 0;
    m_statistics.shadowDepthRange = 0;
    m_statistics.shadowWorldTexel = 0;
}

} // namespace darkeye::render3d
