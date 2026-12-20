#include "dvd_scene/DvdSceneWidget.h"
#include "DvdJsonLoader.h"
#include "render3d/GltfLoader.h"
#include "dvd_scene/DvdModelAsset.h"
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCommandLineParser>
#include <QDir>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QCryptographicHash>
#include <QDateTime>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QScreen>
#include <QSysInfo>
#include <QMainWindow>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QSlider>
#include <QScrollArea>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <ctime>
#include <cmath>
#include <functional>
#include <vector>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

using namespace darkeye::dvd_scene;
using namespace darkeye::render3d;

#ifndef DARKEYE_GIT_COMMIT
#define DARKEYE_GIT_COMMIT "unknown"
#endif

static QString fileDigest(const QString &path)
{
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)) return {};
    return QString::fromLatin1(QCryptographicHash::hash(file.readAll(),QCryptographicHash::Sha256).toHex());
}

static QJsonArray vectorJson(const QVector3D &v)
{
    return QJsonArray{v.x(),v.y(),v.z()};
}

static QString debugViewName(DebugView view)
{
    switch(view) {
    case DebugView::Off: return QStringLiteral("off");
    case DebugView::Normals: return QStringLiteral("normals");
    case DebugView::LinearDepth: return QStringLiteral("depth");
    case DebugView::AmbientOcclusion: return QStringLiteral("ao");
    case DebugView::Shadows: return QStringLiteral("shadows");
    case DebugView::IblOnly: return QStringLiteral("ibl");
    case DebugView::Clearcoat: return QStringLiteral("coat");
    }
    return QStringLiteral("off");
}

static DebugView parseDebugView(const QString &name,bool *ok)
{
    *ok=true;
    if(name==QStringLiteral("off")) return DebugView::Off;
    if(name==QStringLiteral("normals")) return DebugView::Normals;
    if(name==QStringLiteral("depth")) return DebugView::LinearDepth;
    if(name==QStringLiteral("ao")) return DebugView::AmbientOcclusion;
    if(name==QStringLiteral("shadows")) return DebugView::Shadows;
    if(name==QStringLiteral("ibl")) return DebugView::IblOnly;
    if(name==QStringLiteral("coat")) return DebugView::Clearcoat;
    *ok=false; return DebugView::Off;
}

static QString motionLevelName(darkeye::motion::MotionLevel level)
{
    switch(level) {
    case darkeye::motion::MotionLevel::Full: return QStringLiteral("full");
    case darkeye::motion::MotionLevel::Reduced: return QStringLiteral("reduced");
    case darkeye::motion::MotionLevel::Off: return QStringLiteral("off");
    }
    return QStringLiteral("unknown");
}

static double percentile(std::vector<double> values,double fraction)
{
    if(values.empty()) return 0;
    std::sort(values.begin(),values.end());
    const auto index=std::size_t(std::clamp(int(std::ceil(values.size()*fraction))-1,0,int(values.size())-1));
    return values[index];
}

static double processCpuSeconds()
{
#ifdef Q_OS_WIN
    FILETIME created{},exited{},kernel{},user{};
    if(GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user)) {
        const auto ticks=[](const FILETIME &t) { return (quint64(t.dwHighDateTime)<<32)|t.dwLowDateTime; };
        return double(ticks(kernel)+ticks(user))/1e7;
    }
    return 0;
#else
    return double(std::clock())/CLOCKS_PER_SEC;
#endif
}

class DvdDemoWindow final:public QMainWindow {
public:
    DvdDemoWindow():m_temp(QDir(QCoreApplication::applicationDirPath()).filePath("dvd-demo-XXXXXX"))
    {
        setWindowTitle(QStringLiteral("DarkEye · 独立 QRhi DVD 书架"));
        resize(1280,760);
        auto *central=new QWidget(this);
        auto *layout=new QHBoxLayout(central);
        m_host=new QWidget(central);
        m_viewLayout=new QVBoxLayout(m_host);
        m_viewLayout->setContentsMargins(0,0,0,0);
        m_view=new DvdSceneWidget(m_host);
        if(!reloadEnvironment(false)) m_modelReady=false;
        auto lighting=m_view->renderWidget()->lighting();
        lighting.environmentBackground=lighting.imageBasedLighting=lighting.ambientOcclusion=lighting.shadows=lighting.toneMapping=true;
        m_view->renderWidget()->setLighting(lighting);
        m_view->setDarkTheme(false);
        m_view->setMinimumSize(400,300);
        m_viewLayout->addWidget(m_view);
        layout->addWidget(m_host,1);
        auto *panel=new QWidget(central);
        panel->setFixedWidth(270);
        auto *controls=new QVBoxLayout(panel);
        auto *heading=new QLabel(QStringLiteral("DVD · QRhi 3D"),panel);
        heading->setStyleSheet(QStringLiteral("font-size:22px;font-weight:600;"));
        controls->addWidget(heading);
        auto *description=new QLabel(QStringLiteral("原 DVD 模型与封面\n独立场景 · 合成数据"),panel);
        controls->addWidget(description);
        m_count=new QComboBox(panel);
        for(int count:{0,1,10,100,500,1000}) m_count->addItem(QStringLiteral("%1 件 DVD").arg(count),count);
        m_count->setCurrentIndex(3);
        controls->addWidget(m_count);
        auto *regenerate=new QPushButton(QStringLiteral("重置样本"),panel);
        auto *load=new QPushButton(QStringLiteral("载入 JSON…"),panel);
        const auto pair=[controls](QWidget *first,QWidget *second) {
            auto *row=new QHBoxLayout;
            row->addWidget(first); row->addWidget(second); controls->addLayout(row);
        };
        pair(regenerate,load);
        auto *loadModelButton=new QPushButton(QStringLiteral("载入 DVD GLB…"),panel);
        m_shellPreset=new QComboBox(panel);
        m_shellPreset->setObjectName(QStringLiteral("shell-material"));
        m_shellPreset->addItems({QStringLiteral("模型原材质"),QStringLiteral("透明塑料盒壳"),QStringLiteral("薄片透射预览"),QStringLiteral("透明盒壳＋外膜预览")});
        m_shellPreset->setToolTip(QStringLiteral("透明预设覆盖 shell；外膜预览另建偏移薄面。薄片透射预览不新增外膜。切换会重置开盒姿态。"));
        controls->addWidget(m_shellPreset);
        controls->addWidget(loadModelButton);
        auto *transmissionPasses=new QSpinBox(panel);
        transmissionPasses->setObjectName(QStringLiteral("transmission-passes"));
        transmissionPasses->setRange(1,16); transmissionPasses->setValue(8);
        transmissionPasses->setPrefix(QStringLiteral("透射合成上限 ")); transmissionPasses->setSuffix(QStringLiteral(" 次"));
        transmissionPasses->setToolTip(QStringLiteral("重叠透明表面逐次合成；超限时优先保留近景层，远景合并并报告回退数。"));
        controls->addWidget(transmissionPasses);
        connect(transmissionPasses,&QSpinBox::valueChanged,this,[this](int limit) {
            auto settings=m_view->renderWidget()->lighting(); settings.transmissionPassLimit=limit;
            m_view->renderWidget()->setLighting(settings); m_statsFingerprint.clear();
        });
        connect(m_shellPreset,&QComboBox::currentIndexChanged,this,[this](int preset) { applyShellPreset(preset); });
        connect(loadModelButton,&QPushButton::clicked,this,[this] {
            const auto path=QFileDialog::getOpenFileName(this,QStringLiteral("载入 DVD 模型"),{},"glTF (*.glb *.gltf)");
            if(!path.isEmpty()) loadModel(path);
        });
        controls->addWidget(new QLabel(QStringLiteral("作品序号"),panel));
        m_index=new QSpinBox(panel);
        m_index->setRange(1,1000);
        controls->addWidget(m_index);
        auto *focus=new QPushButton(QStringLiteral("聚焦作品"),panel);
        auto *open=new QPushButton(QStringLiteral("开盒 / 关盒"),panel);
        auto *back=new QPushButton(QStringLiteral("返回（Esc）"),panel);
        auto *reset=new QPushButton(QStringLiteral("回到书架起点"),panel);
        pair(focus,open);
        pair(back,reset);
        auto *light=new QCheckBox(QStringLiteral("明亮场景"),panel);
        light->setObjectName(QStringLiteral("light-theme"));
        light->setChecked(true);
        light->setToolTip(QStringLiteral("明亮主题使用 lebombo HDR；暗色主题使用 fireplace HDR"));
        controls->addWidget(light);
        auto *effects=new QGridLayout;
        controls->addLayout(effects);
        int effectIndex=0;
        const auto effect=[&](const QString &text,const QString &name,bool LightingSettings::*field) {
            auto *box=new QCheckBox(text,panel); box->setChecked(true);
            box->setObjectName(name);
            effects->addWidget(box,effectIndex/2,effectIndex%2); ++effectIndex;
            connect(box,&QCheckBox::toggled,this,[this,field](bool enabled) {
                auto settings=m_view->renderWidget()->lighting(); settings.*field=enabled;
                m_view->renderWidget()->setLighting(settings); m_statsFingerprint.clear();
            });
        };
        effect(QStringLiteral("HDR 环境背景"),"hdr-background",&LightingSettings::environmentBackground);
        effect(QStringLiteral("IBL 环境光照"),"ibl",&LightingSettings::imageBasedLighting);
        effect(QStringLiteral("AO 环境遮蔽"),"ao",&LightingSettings::ambientOcclusion);
        effect(QStringLiteral("方向光阴影"),"shadows",&LightingSettings::shadows);
        effect(QStringLiteral("HDR 色调映射"),"tone-mapping",&LightingSettings::toneMapping);
        auto *exposure=new QSpinBox(panel);
        exposure->setRange(10,400); exposure->setValue(100);
        exposure->setPrefix(QStringLiteral("曝光 ")); exposure->setSuffix(QStringLiteral("%"));
        controls->addWidget(exposure);
        connect(exposure,&QSpinBox::valueChanged,this,[this](int percent) {
            auto settings=m_view->renderWidget()->lighting(); settings.exposure=percent/100.0f;
            m_view->renderWidget()->setLighting(settings); m_statsFingerprint.clear();
        });
        controls->addWidget(new QLabel(QStringLiteral("环境旋转"),panel));
        auto *environmentRotation=new QSlider(Qt::Horizontal,panel);
        environmentRotation->setRange(0,360);
        environmentRotation->setSingleStep(1); environmentRotation->setPageStep(15);
        auto *environmentAngle=new QSpinBox(panel);
        environmentAngle->setObjectName(QStringLiteral("environment-rotation"));
        environmentAngle->setRange(0,360); environmentAngle->setSuffix(QStringLiteral("°"));
        environmentAngle->setWrapping(true);
        environmentAngle->setToolTip(QStringLiteral("HDR 背景与 IBL 光照同步绕竖轴旋转"));
        pair(environmentRotation,environmentAngle);
        connect(environmentRotation,&QSlider::valueChanged,environmentAngle,&QSpinBox::setValue);
        connect(environmentAngle,&QSpinBox::valueChanged,environmentRotation,&QSlider::setValue);
        connect(environmentAngle,&QSpinBox::valueChanged,this,[this](int degrees) {
            auto settings=m_view->renderWidget()->lighting(); settings.environmentRotation=float(degrees);
            m_view->renderWidget()->setLighting(settings); m_statsFingerprint.clear();
        });
        auto *budget=new QSpinBox(panel);
        budget->setRange(1,128);
        budget->setValue(32);
        budget->setPrefix(QStringLiteral("封面缓存预算 "));
        budget->setSuffix(QStringLiteral(" MiB"));
        controls->addWidget(budget);
        connect(budget,&QSpinBox::valueChanged,this,[this](int mb) {
            m_view->setCoverBudget(quint64(mb)*1024*1024);
            m_statsFingerprint.clear();
        });
        auto *hide=new QPushButton(QStringLiteral("隐藏 / 恢复"),panel);
        auto *reparent=new QPushButton(QStringLiteral("移动窗口"),panel);
        auto *screenshot=new QPushButton(QStringLiteral("保存场景截图…"),panel);
        pair(hide,reparent);
        controls->addWidget(screenshot);
        m_selection=new QLabel(QStringLiteral("未选择作品"),panel);
        m_selection->setWordWrap(true);
        controls->addWidget(m_selection);
        m_stats=new QLabel(panel);
        m_stats->setWordWrap(true);
        m_stats->setTextInteractionFlags(Qt::TextSelectableByMouse);
        controls->addWidget(m_stats);
        m_error=new QLabel(panel);
        m_error->setWordWrap(true);
        m_error->setStyleSheet(QStringLiteral("color:#d85867"));
        controls->addWidget(m_error);
        controls->addStretch();
        auto *help=new QLabel(QStringLiteral(
            "单击选择，再次单击开盒\n双击聚焦 · 右键拖动旋转镜头\n滚轮、中键拖动或方向键横移书架"),panel);
        help->setWordWrap(true);
        controls->addWidget(help);
        auto *panelScroll=new QScrollArea(central);
        panelScroll->setWidgetResizable(true);
        panelScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        panelScroll->setFixedWidth(292);
        panelScroll->setFrameShape(QFrame::NoFrame);
        panelScroll->setWidget(panel);
        layout->addWidget(panelScroll);
        setCentralWidget(central);
        m_other.setWindowTitle(QStringLiteral("QRhi DVD · 第二个窗口"));
        m_other.resize(1000,720);
        m_otherLayout=new QVBoxLayout(&m_other);
        m_other.installEventFilter(this);

        connect(regenerate,&QPushButton::clicked,this,[this] { setSampleCount(m_count->currentData().toInt()); });
        connect(load,&QPushButton::clicked,this,[this] {
            const auto path=QFileDialog::getOpenFileName(this,QStringLiteral("载入 DVD 样本"),{},"JSON (*.json)");
            if(!path.isEmpty()) loadItems(path);
        });
        connect(focus,&QPushButton::clicked,this,[this] {
            const int index=m_index->value()-1;
            if(index>=0 && index<m_view->items().size()) m_view->focusItem(m_view->items()[index].stableId);
        });
        connect(open,&QPushButton::clicked,m_view,&DvdSceneWidget::toggleOpen);
        connect(back,&QPushButton::clicked,m_view,&DvdSceneWidget::returnToShelf);
        connect(reset,&QPushButton::clicked,this,[this] { m_view->scrollToIndex(0); });
        connect(light,&QCheckBox::toggled,this,[this](bool enabled) { applyTheme(!enabled); });
        connect(hide,&QPushButton::clicked,this,[this] {
            m_view->hide();
            QTimer::singleShot(800,this,[this] { m_view->show(); });
        });
        connect(reparent,&QPushButton::clicked,this,[this] { moveCanvas(); });
        connect(screenshot,&QPushButton::clicked,this,[this] {
            const auto path=QFileDialog::getSaveFileName(this,QStringLiteral("保存截图"),"dvd-scene.png","PNG (*.png)");
            if(!path.isEmpty() && !m_view->renderWidget()->grabFramebuffer().save(path))
                m_error->setText(QStringLiteral("无法保存截图"));
        });
        connect(m_view,&DvdSceneWidget::selectionChanged,this,[this](const QString &id) {
            QString title;
            for(const auto &item:m_view->items()) if(item.stableId==id) { title=item.title; break; }
            m_selection->setText(id.isEmpty()?QStringLiteral("未选择作品"):QStringLiteral("%1\n%2").arg(id,title));
        });
        connect(m_view,&DvdSceneWidget::sceneError,m_error,&QLabel::setText);
        connect(m_view,&DvdSceneWidget::coverWarning,this,[this](const QString &) {
            m_error->setText(QStringLiteral("部分封面无法读取，已使用占位图。"));
        });
        m_statsTimer.setInterval(400);
        connect(&m_statsTimer,&QTimer::timeout,this,[this] { updateStatistics(); });
        m_statsTimer.start();

        GltfLoader loader;
        const auto model=darkeye::dvd_scene::loadDvdModel(loader);
        if(!model || !m_view->setModel(model.asset)) {
            m_error->setText(model.error);
            m_modelReady=false;
            return;
        }
        m_sourceModel=model.asset;
        m_shellPreset->setCurrentIndex(0);
        m_error->setText(model.asset->warnings.join('\n'));
        generateCovers();
        setSampleCount(100);
    }

    bool loadModel(const QString &path)
    {
        GltfLoader loader;
        const auto result=loader.load(path);
        if(!result) { m_error->setText(result.error); return false; }
        if(!m_view->setModel(result.asset)) return false;
        m_sourceModel=result.asset;
        m_shellPreset->setCurrentIndex(0); // respect Blender's authored materials
        m_error->setText(result.asset->warnings.join('\n'));
        return true;
    }

    void applyShellPreset(int preset)
    {
        if(!m_sourceModel) return;
        if(preset==0) { m_view->setModel(m_sourceModel); return; }
        auto model=std::make_shared<ModelAsset>(*m_sourceModel);
        std::map<const Material *,MaterialHandle> replacements;
        for(auto &node:model->nodes) for(auto &primitive:node.primitives) {
            const auto &source=primitive.material;
            if(!source || source->name!="shell") continue;
            auto &replacement=replacements[source.get()];
            if(!replacement) {
                auto material=std::make_shared<Material>(*source);
                material->shading=Material::Shading::MetallicRoughness;
                material->baseColor={0.98f,0.99f,1,1}; material->baseColorTexture.reset();
                material->metallic=0; material->roughness=preset==2?0.07f:0.12f;
                material->metallicRoughnessTexture.reset(); material->transmissionTexture.reset();
                material->transmission=1; material->ior=1.49f;
                material->thickness=preset==2?0:0.0008f;
                material->thicknessTexture.reset();
                material->attenuationColor={0.9f,0.96f,1}; material->attenuationDistance=0.1f;
                material->alphaMode=Material::AlphaMode::Opaque;
                // A volume is rendered at its entry surface; avoid a second full transmission on exit.
                material->doubleSided=false;
                replacement=std::move(material);
            }
            primitive.material=replacement;
        }
        if(preset==3) {
            // Demo-only film: offset the existing paper surfaces, keeping the
            // original GLB and its hinges untouched. Authored films can be loaded.
            auto wrinkles=std::make_shared<TextureData>(); wrinkles->srgb=false;
            wrinkles->mipmap=TextureData::Mipmap::Linear;
            wrinkles->image=QImage(128,128,QImage::Format_RGBA8888);
            for(int y=0;y<128;++y) for(int x=0;x<128;++x) {
                const float edge=0.2f+0.8f*std::pow(std::abs(x/63.5f-1),6)+0.8f*std::pow(std::abs(y/63.5f-1),6);
                constexpr float step=6.28318530718f/128;
                const float nx=edge*(0.022f*std::sin((6*x+y)*step)+0.006f*std::sin(14*y*step));
                const float ny=edge*0.012f*std::sin((4*y+x)*step);
                const auto normal=QVector3D(nx,ny,1).normalized();
                wrinkles->image.setPixelColor(x,y,QColor::fromRgbF(normal.x()*0.5f+0.5f,normal.y()*0.5f+0.5f,normal.z()*0.5f+0.5f));
            }
            auto film=std::make_shared<Material>(); film->name=QStringLiteral("demo-film");
            film->shading=Material::Shading::MetallicRoughness; film->transmission=1;
            film->roughness=0.1f; film->ior=1.49f; film->normalTexture=wrinkles;
            for(auto &node:model->nodes) {
                if(node.name!="back" && node.name!="front") continue;
                const auto originals=node.primitives;
                for(const auto &primitive:originals) {
                    if(!primitive.material || primitive.material->name!="cover") continue;
                    auto surface=std::make_shared<MeshData>(*primitive.mesh);
                    for(auto &vertex:surface->vertices)
                        for(int axis=0;axis<3;++axis) vertex.position[axis]+=vertex.normal[axis]*0.00025f;
                    node.primitives.push_back({surface,film});
                }
            }
        }
        m_view->setModel(std::move(model)); m_statsFingerprint.clear();
    }

    ~DvdDemoWindow() override
    {
        m_statsTimer.stop();
        m_benchmarkTimer.stop();
        delete m_view; // finish decoder jobs before deleting temporary covers
        m_view=nullptr;
    }
    DvdSceneWidget *view() const { return m_view; }
    bool modelReady() const { return m_modelReady; }
    bool setThemeDark(bool dark)
    {
        if(!reloadEnvironment(dark)) return false;
        applyThemeState(dark);
        return true;
    }
    bool setIblPreset(const QString &name)
    {
        if(name==QStringLiteral("legacy")) m_iblPreset=EnvironmentPreset::legacy();
        else if(name==QStringLiteral("high")) m_iblPreset=EnvironmentPreset::high();
        else return false;
        return reloadEnvironment(m_themeDark);
    }
    void configureBenchmark(int width,int height,int warmupMs,int roundMs,int rounds)
    {
        m_benchmarkWidth=width; m_benchmarkHeight=height;
        m_benchmarkWarmupMs=warmupMs; m_benchmarkRoundMs=roundMs; m_benchmarkRounds=rounds;
    }
    void beginVisualProbe(const QString &directory)
    {
        m_visualOutputDir=directory;
        m_statsTimer.stop();
        m_view->setEnabled(false);
        QTimer::singleShot(0,this,[this] { runVisualProbe(); });
    }

    void setSampleCount(int count)
    {
        QList<DvdItemViewModel> items;
        for(int i=0;i<count;++i)
            items.push_back({QStringLiteral("DVD-%1").arg(i+1,4,10,QChar('0')),
                m_coverPaths.isEmpty()?QString():m_coverPaths[i%m_coverPaths.size()],
                QStringLiteral("合成作品 %1").arg(i+1),i,false});
        m_error->clear();
        const int combo=m_count->findData(count);
        if(combo>=0) m_count->setCurrentIndex(combo);
        m_view->setItems(std::move(items));
        m_index->setRange(1,std::max(count,1));
        m_index->setValue(count?count/2+1:1);
    }

    bool loadItems(const QString &path)
    {
        const auto result=darkeye::render3d_demo::loadDvdItemsFromJson(path);
        if(!result) { m_error->setText(result.error); return false; }
        if(!m_view->setItems(result.items)) return false;
        m_index->setRange(1,std::max(1,m_view->itemCount()));
        return true;
    }

    void beginSmoke(const QString &screenshot, const QString &closedScreenshot = {})
    {
        m_view->setEnabled(false); // deterministic replay; mouse input has separate tests
        if(!screenshot.isEmpty() || !closedScreenshot.isEmpty()) {
            m_view->renderWidget()->setSampleCount(4);
            setPhysicalViewport(1280,720);
        }
        connect(m_view,&DvdSceneWidget::sceneError,qApp,[](const QString &) { qApp->exit(2); },Qt::QueuedConnection);
        QTimer::singleShot(400,this,[this] {
            if(!m_view->items().isEmpty()) m_view->focusItem(m_view->items()[m_view->itemCount()/2].stableId);
        });
        QTimer::singleShot(1500,this,[this,closedScreenshot] {
            if(!closedScreenshot.isEmpty()
                && !m_view->renderWidget()->grabFramebuffer().save(closedScreenshot,"PNG")) qApp->exit(3);
        });
        QTimer::singleShot(1700,this,[this] { m_view->toggleOpen(); });
        QTimer::singleShot(3500,Qt::PreciseTimer,this,[this,screenshot] {
            const auto image=m_view->renderWidget()->grabFramebuffer();
            const auto &stats=m_view->renderWidget()->statistics();
            if(image.isNull() || !m_view->renderWidget()->lastError().isEmpty()
                || (m_view->itemCount() && (m_view->state()!=DvdInteractionController::State::Focused
                    || !stats.geometryCount || m_view->pendingCovers()))) {
                qCritical("DVD demo smoke test failed before framebuffer capture: state=%s error=%s geometry=%d pending=%d",
                    qPrintable(DvdInteractionController::stateName(m_view->state())),
                    qPrintable(m_view->renderWidget()->lastError()),
                    stats.geometryCount,m_view->pendingCovers());
                qApp->exit(2); return;
            }
            if(!screenshot.isEmpty() && !image.save(screenshot,"PNG")) { qApp->exit(3); return; }
            m_view->returnToShelf();
        });
        QTimer::singleShot(5500,Qt::PreciseTimer,this,[this] {
            if(m_view->state()!=DvdInteractionController::State::Idle
                || !m_view->renderWidget()->lastError().isEmpty()) {
                qCritical("DVD demo smoke test failed while returning: state=%s error=%s",
                    qPrintable(DvdInteractionController::stateName(m_view->state())),
                    qPrintable(m_view->renderWidget()->lastError()));
                qApp->exit(2); return;
            }
            qInfo("DVD demo smoke test passed: %d items, %d visible",m_view->itemCount(),m_view->visibleItemCount());
            qApp->exit(0);
        });
        QTimer::singleShot(18000,qApp,[] { qApp->exit(4); });
    }

    void beginBenchmark(const QString &path)
    {
        m_benchmarkPath=path;
        m_benchmarkItems=m_view->items();
        m_statsTimer.stop();
        m_view->setEnabled(false);
        m_view->renderWidget()->setSampleCount(4);
        setPhysicalViewport(m_benchmarkWidth,m_benchmarkHeight);
        m_benchmarkTimer.setInterval(16);
        m_benchmarkTimer.setTimerType(Qt::PreciseTimer);
        connect(&m_benchmarkTimer,&QTimer::timeout,this,[this] { benchmarkTick(); });
        connect(m_view->renderWidget(),&QRhiWidget::frameSubmitted,this,[this] { benchmarkFrameSubmitted(); });
        startBenchmarkScene();
        const qint64 timeoutMs=60000+qint64(5)
            *qint64(m_benchmarkWarmupMs+qint64(m_benchmarkRounds)*m_benchmarkRoundMs)*3;
        QTimer::singleShot(int(std::clamp<qint64>(timeoutMs,30000,3600000)),qApp,[] { qApp->exit(4); });
    }

protected:
    void closeEvent(QCloseEvent *event) override
    {
        m_other.hide();
        QMainWindow::closeEvent(event);
    }
    bool eventFilter(QObject *object,QEvent *event) override
    {
        if(object==&m_other && event->type()==QEvent::Close) {
            if(m_view && m_view->parentWidget()==&m_other) moveCanvas();
            event->ignore(); return true;
        }
        return QMainWindow::eventFilter(object,event);
    }
private:
    bool reloadEnvironment(bool dark)
    {
        const QString path=dark?QStringLiteral(":/dvd_scene_demo/fireplace_1k.hdr")
                              :QStringLiteral(":/dvd_scene_demo/lebombo_1k.hdr");
        QString error;
        auto environment=EnvironmentMap::loadHdr(path,&error,m_iblPreset);
        if(!environment) {
            m_environmentError=error;
            qCritical().noquote()<<error;
            return false;
        }
        m_view->renderWidget()->setEnvironment(environment);
        m_themeDark=dark;
        m_environmentName=dark?QStringLiteral("fireplace_1k.hdr"):QStringLiteral("lebombo_1k.hdr");
        m_environmentPresetName=m_iblPreset.name;
        m_environmentError.clear();
        return true;
    }
    void applyThemeState(bool dark)
    {
        m_view->setDarkTheme(dark);
        m_themeDark=dark;
        if(auto *light=findChild<QCheckBox *>(QStringLiteral("light-theme"))) {
            const QSignalBlocker blocker(light);
            light->setChecked(!dark);
        }
        m_statsFingerprint.clear();
    }
    void applyTheme(bool dark)
    {
        if(!reloadEnvironment(dark)) { m_error->setText(m_environmentError); return; }
        applyThemeState(dark);
    }
    void setPhysicalViewport(int width,int height)
    {
        const qreal dpr=m_view->devicePixelRatioF()>0?m_view->devicePixelRatioF():devicePixelRatioF();
        const QSize logical(std::max(1,qRound(width/dpr)),std::max(1,qRound(height/dpr)));
        m_view->setFixedSize(logical);
        resize(logical.width()+310,std::max(400,logical.height()+60));
        QCoreApplication::processEvents(QEventLoop::AllEvents);
    }
    QJsonObject lightingJson() const
    {
        const auto lighting=m_view->renderWidget()->lighting();
        QJsonObject result;
        result["hdrBackground"]=lighting.environmentBackground;
        result["ibl"]=lighting.imageBasedLighting;
        result["ao"]=lighting.ambientOcclusion;
        result["shadows"]=lighting.shadows;
        result["toneMapping"]=lighting.toneMapping;
        result["exposure"]=lighting.exposure;
        result["environmentIntensity"]=lighting.environmentIntensity;
        result["environmentRotation"]=lighting.environmentRotation;
        result["environment"]=m_environmentName;
        result["environmentPreset"]=m_environmentPresetName;
        result["keyLightDirection"]=vectorJson(lighting.keyLightDirection);
        result["keyLightIntensity"]=lighting.keyLightIntensity;
        result["keyLightCameraRelative"]=lighting.keyLightCameraRelative;
        result["aoRadius"]=lighting.aoRadius;
        result["aoStrength"]=lighting.aoStrength;
        result["aoDepthAwareUpsampling"]=lighting.aoDepthAwareUpsampling;
        result["legacyShadowBias"]=lighting.legacyShadowBias;
        result["transmissionPassLimit"]=lighting.transmissionPassLimit;
        result["stripLightPosition"]=vectorJson(lighting.stripLightPosition);
        result["stripLightHalfSize"]=QJsonArray{lighting.stripLightHalfSize.x(),lighting.stripLightHalfSize.y()};
        result["stripLightRadiance"]=lighting.stripLightRadiance;
        result["debugView"]=debugViewName(lighting.debugView);
        return result;
    }
    QJsonArray coverHashesJson() const
    {
        QStringList paths;
        for(const auto &item:m_view->items())
            if(!item.coverPath.isEmpty() && !paths.contains(item.coverPath)) paths.append(item.coverPath);
        paths.sort();
        QJsonArray result;
        for(const auto &path:paths) {
            QJsonObject cover;
            cover["name"]=QFileInfo(path).fileName();
            cover["sha256"]=fileDigest(path);
            cover["exists"]=QFileInfo::exists(path);
            result.append(cover);
        }
        return result;
    }
    QJsonObject metadata() const
    {
        const auto *canvas=m_view->renderWidget();
        const auto &stats=canvas->statistics();
        const auto camera=canvas->camera();
        QJsonObject result;
        result["baselineOrCandidateCommit"]=QStringLiteral(DARKEYE_GIT_COMMIT);
        result["qtVersion"]=QString::fromLatin1(qVersion());
        result["os"]=QSysInfo::prettyProductName();
        result["kernel"]=QSysInfo::kernelVersion();
        result["architecture"]=QSysInfo::currentCpuArchitecture();
        result["backend"]=stats.backend;
        result["deviceName"]=stats.deviceName;
        result["pixelWidth"]=stats.pixelSize.width();
        result["pixelHeight"]=stats.pixelSize.height();
        result["logicalWidth"]=canvas->width();
        result["logicalHeight"]=canvas->height();
        result["dpr"]=canvas->devicePixelRatioF();
        result["samples"]=stats.samples;
        result["theme"]=m_themeDark?QStringLiteral("dark"):QStringLiteral("light");
        result["environment"]=m_environmentName;
        result["environmentPreset"]=m_environmentPresetName;
        result["motionLevel"]=motionLevelName(m_view->motionLevel());
        result["shellPreset"]=m_shellPreset?m_shellPreset->currentText():QString();
        result["lighting"]=lightingJson();
        QJsonObject cameraJson;
        cameraJson["yaw"]=camera.yaw; cameraJson["pitch"]=camera.pitch;
        cameraJson["distance"]=camera.distance; cameraJson["verticalFov"]=camera.verticalFov;
        cameraJson["target"]=vectorJson(camera.target);
        result["camera"]=cameraJson;
        QJsonObject state;
        state["itemCount"]=m_view->itemCount();
        state["visibleItemCount"]=m_view->visibleItemCount();
        state["pendingCovers"]=m_view->pendingCovers();
        state["interactionState"]=DvdInteractionController::stateName(m_view->state());
        state["selectedId"]=m_view->selectedId();
        state["expanded"]=m_view->isExpanded();
        state["submittedFrames"]=double(stats.submittedFrames);
        state["drawCalls"]=stats.drawCalls;
        state["geometryCount"]=stats.geometryCount;
        state["transmissionPasses"]=stats.transmissionPasses;
        state["transmissionFallbackItems"]=stats.transmissionFallbackItems;
        state["bufferBytes"]=double(stats.bufferBytes);
        state["textureEstimateBytes"]=double(stats.textureBytes);
        state["sourceTextureBytes"]=double(stats.sourceTextureBytes);
        state["coverCacheBytes"]=double(m_view->cachedCoverBytes());
        state["resourceGenerations"]=double(stats.resourceGenerations);
        state["pipelineGenerations"]=double(stats.pipelineGenerations);
        state["geometryUploads"]=double(stats.geometryUploads);
        state["materialBindingBuilds"]=double(stats.materialBindingBuilds);
        state["textureUploads"]=double(stats.textureUploads);
        state["textureUploadBytes"]=double(stats.textureUploadBytes);
        state["shadowWorldTexel"]=double(stats.shadowWorldTexel);
        state["shadowLightWidth"]=double(stats.shadowLightWidth);
        state["shadowLightHeight"]=double(stats.shadowLightHeight);
        state["shadowDepthRange"]=double(stats.shadowDepthRange);
        result["state"]=state;
        result["covers"]=coverHashesJson();
        return result;
    }
    void startBenchmarkScene()
    {
        static constexpr int counts[]={1,10,100,500,1000};
        if(m_benchmarkIndex>=5) {
            QFile file(m_benchmarkPath);
            if(!QDir().mkpath(QFileInfo(file).absolutePath()) || !file.open(QIODevice::WriteOnly)) {
                qApp->exit(3); return;
            }
            const auto meta=metadata();
            QJsonObject report;
            report["schemaVersion"]=2;
            report["kind"]=QStringLiteral("render3d-p0-benchmark");
            report["baselineSha"]=QStringLiteral(DARKEYE_GIT_COMMIT);
            report["qtVersion"]=QString::fromLatin1(qVersion());
            report["os"]=QSysInfo::prettyProductName();
            report["kernel"]=QSysInfo::kernelVersion();
            report["architecture"]=QSysInfo::currentCpuArchitecture();
            report["backend"]=m_view->renderWidget()->statistics().backend;
            report["deviceName"]=m_view->renderWidget()->statistics().deviceName;
            report["lighting"]=lightingJson();
            report["shellPreset"]=m_shellPreset?m_shellPreset->currentText():QString();
            report["theme"]=m_themeDark?QStringLiteral("dark"):QStringLiteral("light");
            report["motionLevel"]=motionLevelName(m_view->motionLevel());
            report["dpr"]=m_view->renderWidget()->devicePixelRatioF();
            report["requestedPhysicalWidth"]=m_benchmarkWidth;
            report["requestedPhysicalHeight"]=m_benchmarkHeight;
            report["logicalWidth"]=m_view->renderWidget()->width();
            report["logicalHeight"]=m_view->renderWidget()->height();
            report["pixelWidth"]=m_view->renderWidget()->statistics().pixelSize.width();
            report["pixelHeight"]=m_view->renderWidget()->statistics().pixelSize.height();
            report["samples"]=m_view->renderWidget()->statistics().samples;
            report["benchmarkConfig"]=QJsonObject{{"warmupMs",m_benchmarkWarmupMs},
                {"roundMs",m_benchmarkRoundMs},{"rounds",m_benchmarkRounds}};
            report["covers"]=coverHashesJson();
            report["metadataAtEnd"]=meta;
            report["measurements"]=m_benchmarkMeasurements;
            report["gpuTimeMs"]=QJsonValue::Null;
            report["gpuMemoryBytes"]=QJsonValue::Null;
            report["gpuTimeUnavailableReason"]=QStringLiteral(
                "QRhi public API exposes no portable GPU timestamp query; use PIX/Xcode GPU capture for GPU time.");
            report["gpuMemoryUnavailableReason"]=QStringLiteral(
                "Driver allocation totals are not exposed by QRhi; textureEstimateBytes is a renderer-owned estimate only.");
            report["note"]=QStringLiteral(
                "Actual backend=%1; 4x MSAA; requested %2x%3 physical pixels; eight deterministic synthetic covers; "
                "fixed camera with indexed shelf steps. Warm-up and 3 rounds per count; frameSubmissions is CPU submission, "
                "not presentation FPS; GPU time/memory remain null with reasons. Demo flags differ from formal shelf host flags.")
                .arg(m_view->renderWidget()->statistics().backend).arg(m_benchmarkWidth).arg(m_benchmarkHeight);
            file.write(QJsonDocument(report).toJson());
            file.close();
            qApp->exit(0); return;
        }
        const int count=counts[m_benchmarkIndex];
        m_view->setItems(m_benchmarkItems.mid(0,count));
        m_benchmarkCenter=std::min(count/2,30);
        m_view->scrollToIndex(m_benchmarkCenter);
        m_benchmarkStep=0;
        m_benchmarkRound=0;
        m_benchmarkPhase=BenchmarkPhase::Settle;
        m_benchmarkTimer.stop();
        m_benchmarkRoundResults=QJsonArray();
        m_benchmarkAllTickIntervals.clear();
        m_benchmarkAllFrameIntervals.clear();
        m_benchmarkAllCpuFrames.clear();
        m_benchmarkTotalFrames=0;
        m_benchmarkTotalDuration=0;
        m_benchmarkTotalSteps=0;
        m_benchmarkTotalProcessCpu=0;
        m_benchmarkTotalUploads=0;
        m_benchmarkTotalUploadBytes=0;
        m_benchmarkTotalBindings=0;
        m_benchmarkTotalResources=0;
        m_benchmarkTotalPipelines=0;
        m_benchmarkTotalGeometryUploads=0;
        QTimer::singleShot(400,this,[this] {
            m_benchmarkClock.restart();
            m_benchmarkLastTickNs=0;
            m_benchmarkPhase=BenchmarkPhase::Warmup;
            m_benchmarkPhaseStartNs=0;
            m_benchmarkTimer.start();
        });
    }
    void beginBenchmarkRound(qint64 nowNs)
    {
        const auto &stats=m_view->renderWidget()->statistics();
        m_benchmarkPhase=BenchmarkPhase::Round;
        m_benchmarkPhaseStartNs=nowNs;
        m_benchmarkRoundTickIntervals.clear();
        m_benchmarkRoundFrameIntervals.clear();
        m_benchmarkRoundCpuFrames.clear();
        m_benchmarkLastFrameNs=0;
        m_roundFrames0=stats.submittedFrames;
        m_roundUploads0=stats.textureUploads;
        m_roundUploadBytes0=stats.textureUploadBytes;
        m_roundBindings0=stats.materialBindingBuilds;
        m_roundResources0=stats.resourceGenerations;
        m_roundPipelines0=stats.pipelineGenerations;
        m_roundGeometryUploads0=stats.geometryUploads;
        m_roundCpuStart=processCpuSeconds();
        m_roundStep0=m_benchmarkStep;
    }
    void benchmarkFrameSubmitted()
    {
        if(m_benchmarkPhase!=BenchmarkPhase::Round) return;
        const qint64 now=m_benchmarkClock.nsecsElapsed();
        const auto &stats=m_view->renderWidget()->statistics();
        if(m_benchmarkLastFrameNs>0)
            m_benchmarkRoundFrameIntervals.push_back(double(now-m_benchmarkLastFrameNs)/1e6);
        m_benchmarkLastFrameNs=now;
        m_benchmarkRoundCpuFrames.push_back(stats.cpuFrameMs);
    }
    void finishBenchmarkRound(qint64 nowNs)
    {
        const auto &stats=m_view->renderWidget()->statistics();
        const double duration=double(nowNs-m_benchmarkPhaseStartNs)/1e9;
        const quint64 frames=stats.submittedFrames-m_roundFrames0;
        const int steps=m_benchmarkStep-m_roundStep0;
        const double cpuSeconds=processCpuSeconds()-m_roundCpuStart;
        QJsonObject round;
        round["round"]=m_benchmarkRound;
        round["durationSeconds"]=duration;
        round["frameSubmissions"]=double(frames);
        round["frameSubmissionHz"]=frames/std::max(duration,1e-6);
        round["interactionStepHz"]=steps/std::max(duration,1e-6);
        round["p50InteractionStepMs"]=percentile(m_benchmarkRoundTickIntervals,0.50);
        round["p95InteractionStepMs"]=percentile(m_benchmarkRoundTickIntervals,0.95);
        round["p50FrameIntervalMs"]=percentile(m_benchmarkRoundFrameIntervals,0.50);
        round["p95FrameIntervalMs"]=percentile(m_benchmarkRoundFrameIntervals,0.95);
        round["p50CpuSubmissionMs"]=percentile(m_benchmarkRoundCpuFrames,0.50);
        round["p95CpuSubmissionMs"]=percentile(m_benchmarkRoundCpuFrames,0.95);
        round["processCpuSeconds"]=cpuSeconds;
        round["drawCalls"]=stats.drawCalls;
        round["drawnPrimitives"]=stats.visibleItems;
        round["visibleDvdCount"]=m_view->visibleItemCount();
        round["transmissionPasses"]=stats.transmissionPasses;
        round["transmissionFallbackItems"]=stats.transmissionFallbackItems;
        round["textureUploads"]=double(stats.textureUploads-m_roundUploads0);
        round["textureUploadBytes"]=double(stats.textureUploadBytes-m_roundUploadBytes0);
        round["materialBindingBuilds"]=double(stats.materialBindingBuilds-m_roundBindings0);
        round["resourceGenerations"]=double(stats.resourceGenerations-m_roundResources0);
        round["pipelineGenerations"]=double(stats.pipelineGenerations-m_roundPipelines0);
        round["geometryUploads"]=double(stats.geometryUploads-m_roundGeometryUploads0);
        round["gpuTimeMs"]=QJsonValue::Null;
        round["gpuMemoryBytes"]=QJsonValue::Null;
        m_benchmarkRoundResults.append(round);
        m_benchmarkTotalFrames+=frames;
        m_benchmarkTotalDuration+=duration;
        m_benchmarkTotalSteps+=steps;
        m_benchmarkTotalProcessCpu+=cpuSeconds;
        m_benchmarkTotalUploads+=stats.textureUploads-m_roundUploads0;
        m_benchmarkTotalUploadBytes+=stats.textureUploadBytes-m_roundUploadBytes0;
        m_benchmarkTotalBindings+=stats.materialBindingBuilds-m_roundBindings0;
        m_benchmarkTotalResources+=stats.resourceGenerations-m_roundResources0;
        m_benchmarkTotalPipelines+=stats.pipelineGenerations-m_roundPipelines0;
        m_benchmarkTotalGeometryUploads+=stats.geometryUploads-m_roundGeometryUploads0;
        m_benchmarkAllTickIntervals.insert(m_benchmarkAllTickIntervals.end(),
            m_benchmarkRoundTickIntervals.begin(),m_benchmarkRoundTickIntervals.end());
        m_benchmarkAllFrameIntervals.insert(m_benchmarkAllFrameIntervals.end(),
            m_benchmarkRoundFrameIntervals.begin(),m_benchmarkRoundFrameIntervals.end());
        m_benchmarkAllCpuFrames.insert(m_benchmarkAllCpuFrames.end(),
            m_benchmarkRoundCpuFrames.begin(),m_benchmarkRoundCpuFrames.end());
        if(++m_benchmarkRound<m_benchmarkRounds) {
            beginBenchmarkRound(nowNs);
            return;
        }
        finishBenchmarkCount();
    }
    void finishBenchmarkCount()
    {
        m_benchmarkTimer.stop();
        m_benchmarkPhase=BenchmarkPhase::Settle;
        const auto &canvas=*m_view->renderWidget();
        const auto &stats=canvas.statistics();
        QJsonObject measurement;
        measurement["totalDvdCount"]=m_view->itemCount();
        measurement["visibleDvdCount"]=m_view->visibleItemCount();
        measurement["pixelWidth"]=stats.pixelSize.width();
        measurement["pixelHeight"]=stats.pixelSize.height();
        measurement["dpr"]=canvas.devicePixelRatioF();
        measurement["samples"]=stats.samples;
        measurement["frameSubmissions"]=double(m_benchmarkTotalFrames);
        measurement["frameSubmissionHz"]=m_benchmarkTotalFrames/std::max(m_benchmarkTotalDuration,1e-6);
        measurement["interactionStepHz"]=m_benchmarkTotalSteps/std::max(m_benchmarkTotalDuration,1e-6);
        measurement["p50InteractionStepMs"]=percentile(m_benchmarkAllTickIntervals,0.50);
        measurement["p95InteractionStepMs"]=percentile(m_benchmarkAllTickIntervals,0.95);
        measurement["p50FrameIntervalMs"]=percentile(m_benchmarkAllFrameIntervals,0.50);
        measurement["p95FrameIntervalMs"]=percentile(m_benchmarkAllFrameIntervals,0.95);
        measurement["p50CpuSubmissionMs"]=percentile(m_benchmarkAllCpuFrames,0.50);
        measurement["p95CpuSubmissionMs"]=percentile(m_benchmarkAllCpuFrames,0.95);
        measurement["processCpuSeconds"]=m_benchmarkTotalProcessCpu;
        measurement["drawCalls"]=stats.drawCalls;
        measurement["drawnPrimitives"]=stats.visibleItems;
        measurement["transmissionPasses"]=stats.transmissionPasses;
        measurement["transmissionFallbackItems"]=stats.transmissionFallbackItems;
        measurement["geometryCount"]=stats.geometryCount;
        measurement["bufferBytes"]=double(stats.bufferBytes);
        measurement["textureEstimateBytes"]=double(stats.textureBytes);
        measurement["sourceTextureBytes"]=double(stats.sourceTextureBytes);
        measurement["coverCacheBytes"]=double(m_view->cachedCoverBytes());
        measurement["textureUploads"]=double(m_benchmarkTotalUploads);
        measurement["textureUploadBytes"]=double(m_benchmarkTotalUploadBytes);
        measurement["materialBindingBuilds"]=double(m_benchmarkTotalBindings);
        measurement["resourceGenerations"]=double(m_benchmarkTotalResources);
        measurement["pipelineGenerations"]=double(m_benchmarkTotalPipelines);
        measurement["geometryUploads"]=double(m_benchmarkTotalGeometryUploads);
        measurement["shadowWorldTexel"]=double(stats.shadowWorldTexel);
        measurement["shadowLightWidth"]=double(stats.shadowLightWidth);
        measurement["shadowLightHeight"]=double(stats.shadowLightHeight);
        measurement["shadowDepthRange"]=double(stats.shadowDepthRange);
        measurement["gpuTimeMs"]=QJsonValue::Null;
        measurement["gpuMemoryBytes"]=QJsonValue::Null;
        measurement["gpuTimeUnavailableReason"]=QStringLiteral(
            "QRhi public API exposes no portable GPU timestamp query; use PIX/Xcode GPU capture.");
        measurement["gpuMemoryUnavailableReason"]=QStringLiteral(
            "Driver allocation totals are not exposed by QRhi; textureEstimateBytes is an estimate only.");
        measurement["rounds"]=m_benchmarkRoundResults;
        m_benchmarkMeasurements.append(measurement);
        ++m_benchmarkIndex;
        startBenchmarkScene();
    }
    void benchmarkTick()
    {
        const qint64 now=m_benchmarkClock.nsecsElapsed();
        if(m_benchmarkLastTickNs>0 && m_benchmarkPhase==BenchmarkPhase::Round)
            m_benchmarkRoundTickIntervals.push_back(double(now-m_benchmarkLastTickNs)/1e6);
        m_benchmarkLastTickNs=now;
        if(m_benchmarkPhase==BenchmarkPhase::Warmup) {
            driveBenchmarkScroll();
            if(double(now)/1e6>=m_benchmarkWarmupMs) beginBenchmarkRound(now);
            return;
        }
        if(m_benchmarkPhase==BenchmarkPhase::Round) {
            driveBenchmarkScroll();
            if(double(now-m_benchmarkPhaseStartNs)/1e6>=m_benchmarkRoundMs) finishBenchmarkRound(now);
        }
    }
    void driveBenchmarkScroll()
    {
        // Keep the automated benchmark window from being occluded/App-Napped
        // during the long multi-round run.
        if(m_benchmarkStep%120==0) { raise(); activateWindow(); }
        const int index=m_benchmarkCenter+m_benchmarkStep%15-7;
        m_view->scrollToIndex(index);
        ++m_benchmarkStep;
    }
    void waitProbeMs(int ms)
    {
        QElapsedTimer timer; timer.start();
        while(timer.elapsed()<ms) {
            const int remaining=std::max(1,int(ms-timer.elapsed()));
            QEventLoop loop;
            QTimer::singleShot(std::min(20,remaining),&loop,&QEventLoop::quit);
            loop.exec();
        }
    }
    bool waitProbeUntil(const std::function<bool()> &predicate,int timeoutMs)
    {
        QElapsedTimer timer; timer.start();
        while(!predicate() && timer.elapsed()<timeoutMs) {
            QEventLoop loop;
            QTimer::singleShot(20,&loop,&QEventLoop::quit);
            loop.exec();
        }
        return predicate();
    }
    QStringList makeProbeCovers()
    {
        if(!m_probeCoverPaths.isEmpty()) return m_probeCoverPaths;
        if(!m_temp.isValid()) return {};
        const auto saveCover=[&](const QString &name,const std::function<void(QImage &,QPainter &)> &paint) {
            QImage image(512,320,QImage::Format_RGBA8888);
            image.fill(QColor(30,30,30));
            QPainter painter(&image);
            paint(image,painter);
            painter.end();
            const auto path=m_temp.filePath(QStringLiteral("probe-%1.png").arg(name));
            if(image.save(path)) m_probeCoverPaths.push_back(path);
        };
        saveCover(QStringLiteral("black"),[](QImage &image,QPainter &painter) {
            image.fill(QColor(4,4,4));
            painter.setPen(QColor(90,90,90)); painter.setFont(QFont(QStringLiteral("Arial"),12,QFont::Bold));
            painter.drawText(image.rect().adjusted(0,0,-256,0),Qt::AlignCenter,QStringLiteral("BLACK"));
            painter.drawText(image.rect().adjusted(256,0,0,0),Qt::AlignCenter,QStringLiteral("000"));
        });
        saveCover(QStringLiteral("white"),[](QImage &image,QPainter &painter) {
            image.fill(QColor(252,252,252));
            painter.setPen(QColor(200,40,40)); painter.setFont(QFont(QStringLiteral("Arial"),9,QFont::Bold));
            painter.drawText(image.rect().adjusted(0,0,-256,0),Qt::AlignCenter,QStringLiteral("SMALL RED 012345"));
            painter.setPen(QColor(30,70,190));
            painter.drawText(image.rect().adjusted(256,0,0,0),Qt::AlignCenter,QStringLiteral("SMALL BLUE 6789"));
        });
        saveCover(QStringLiteral("checker"),[](QImage &image,QPainter &painter) {
            for(int y=0;y<image.height();y+=32) for(int x=0;x<image.width();x+=32)
                painter.fillRect(x,y,32,32,((x/32+y/32)&1)?QColor(225,225,225):QColor(24,24,24));
            painter.fillRect(246,0,20,320,QColor(20,30,45));
        });
        saveCover(QStringLiteral("gray"),[](QImage &image,QPainter &painter) {
            for(int y=0;y<image.height();y+=20) {
                const int value=std::clamp(y*255/(image.height()-1),0,255);
                painter.fillRect(0,y,image.width(),20,QColor(value,value,value));
            }
            painter.setPen(QColor(255,80,40)); painter.setFont(QFont(QStringLiteral("Arial"),10,QFont::Bold));
            painter.drawText(image.rect(),Qt::AlignCenter,QStringLiteral("GRAY 18% TEST"));
        });
        saveCover(QStringLiteral("color-text"),[](QImage &image,QPainter &painter) {
            image.fill(QColor(18,42,78));
            const QStringList colors{QStringLiteral("#ffd166"),QStringLiteral("#ffffff"),
                QStringLiteral("#ff6b6b"),QStringLiteral("#7bdff2")};
            painter.setFont(QFont(QStringLiteral("Arial"),7,QFont::Bold));
            for(int line=0;line<8;++line) {
                painter.setPen(QColor(colors[line%colors.size()]));
                painter.drawText(QRect(8,12+line*36,480,28),Qt::AlignLeft|Qt::AlignVCenter,
                    QStringLiteral("Line %1 abcdefghijklmnopqrstuvwxyz 0123456789").arg(line));
            }
        });
        saveCover(QStringLiteral("color-bars"),[](QImage &image,QPainter &painter) {
            const QList<QColor> bars{QColor(240,240,240),QColor(240,240,30),QColor(30,220,220),
                QColor(30,220,30),QColor(220,40,220),QColor(220,40,40),QColor(40,40,220),QColor(20,20,20)};
            const int barWidth=image.width()/bars.size();
            for(int i=0;i<bars.size();++i) painter.fillRect(i*barWidth,0,barWidth,image.height(),bars[i]);
            painter.setPen(Qt::black); painter.setFont(QFont(QStringLiteral("Arial"),11,QFont::Bold));
            painter.drawText(image.rect(),Qt::AlignCenter,QStringLiteral("COLOR BARS"));
        });
        return m_probeCoverPaths;
    }
    QList<DvdItemViewModel> probeItems(int count,const QStringList &covers)
    {
        QList<DvdItemViewModel> items;
        for(int i=0;i<count;++i)
            items.push_back({QStringLiteral("probe-%1").arg(i+1,4,10,QChar('0')),
                covers.isEmpty()?QString():covers[i%covers.size()],
                QStringLiteral("PROBE %1").arg(i+1),i,false});
        return items;
    }
    bool captureProbe(const QString &name,const QJsonObject &extra,QJsonArray &entries,QString &error)
    {
        auto *canvas=m_view->renderWidget();
        canvas->update();
        waitProbeMs(160);
        const auto image=canvas->grabFramebuffer();
        if(image.isNull()) { error=QStringLiteral("Null framebuffer for %1").arg(name); return false; }
        if(!canvas->lastError().isEmpty()) { error=QStringLiteral("Renderer error: ")+canvas->lastError(); return false; }
        const auto path=QDir(m_visualOutputDir).filePath(name+QStringLiteral(".png"));
        if(QFileInfo::exists(path)) { error=QStringLiteral("Refusing to overwrite existing file ")+path; return false; }
        if(!image.save(path,"PNG")) { error=QStringLiteral("Cannot save ")+path; return false; }
        QJsonObject entry;
        entry["scenario"]=name;
        entry["file"]=name+QStringLiteral(".png");
        entry["sha256"]=fileDigest(path);
        entry["imageWidth"]=image.width();
        entry["imageHeight"]=image.height();
        entry["metadata"]=metadata();
        entry["extra"]=extra;
        entries.append(entry);
        return true;
    }
    void runVisualProbe()
    {
        auto fail=[](const QString &message) {
            qCritical().noquote()<<message;
            qApp->exit(2);
        };
        if(!m_modelReady) return fail(QStringLiteral("Demo model not ready"));
        if(!QDir().mkpath(m_visualOutputDir))
            return fail(QStringLiteral("Cannot create visual probe directory ")+m_visualOutputDir);
        if(QFileInfo::exists(QDir(m_visualOutputDir).filePath(QStringLiteral("manifest.json"))))
            return fail(QStringLiteral("Refusing to overwrite existing manifest.json"));
        const auto covers=makeProbeCovers();
        if(covers.size()<6) return fail(QStringLiteral("Cannot generate synthetic probe covers"));
        auto *canvas=m_view->renderWidget();
        canvas->setSampleCount(4);
        m_view->setMotionLevel(darkeye::motion::MotionLevel::Full);
        setPhysicalViewport(1280,720);
        applyTheme(false);
        m_view->setItems(probeItems(20,covers));
        if(!waitProbeUntil([this] { return m_view->pendingCovers()==0; },8000))
            return fail(QStringLiteral("Probe covers did not finish loading"));
        waitProbeMs(700);
        // Wait until scene/cover transitions stop requesting frames before the
        // 2 s static observation window.
        {
            QElapsedTimer stable; stable.start();
            quint64 last=canvas->statistics().submittedFrames;
            while(stable.elapsed()<60000) {
                waitProbeMs(50);
                const auto current=canvas->statistics().submittedFrames;
                if(current!=last) { last=current; stable.restart(); }
                if(stable.elapsed()>=600) break;
            }
        }
        const QJsonObject runMetadata=metadata();
        const quint64 idleBefore=canvas->statistics().submittedFrames;
        waitProbeMs(2000);
        const quint64 idleAfter=canvas->statistics().submittedFrames;
        const quint64 idleDelta=idleAfter-idleBefore;
        QJsonArray entries;
        QString error;
        const auto capture=[&](const QString &name,const QJsonObject &extra={}) {
            if(!captureProbe(name,extra,entries,error)) {
                fail(error);
                return false;
            }
            return true;
        };
        if(!capture(QStringLiteral("shelf-light-1280x720"),
            QJsonObject{{"theme",QStringLiteral("light")},
                {"requestedPhysicalWidth",1280},{"requestedPhysicalHeight",720}})) return;
        setPhysicalViewport(1920,1080);
        waitProbeMs(350);
        if(!capture(QStringLiteral("shelf-light-1920x1080"),
            QJsonObject{{"theme",QStringLiteral("light")},
                {"requestedPhysicalWidth",1920},{"requestedPhysicalHeight",1080}})) return;
        setPhysicalViewport(1280,720);
        waitProbeMs(150);
        applyTheme(true);
        waitProbeMs(450);
        if(!capture(QStringLiteral("shelf-dark-1280x720"),
            QJsonObject{{"theme",QStringLiteral("dark")},
                {"requestedPhysicalWidth",1280},{"requestedPhysicalHeight",720}})) return;
        applyTheme(false);
        waitProbeMs(250);
        // Black/white/checker/gray/color-text synthetic covers.
        m_view->setItems(probeItems(6,covers));
        if(!waitProbeUntil([this] { return m_view->pendingCovers()==0; },8000))
            return fail(QStringLiteral("Cover probe did not finish loading"));
        m_view->scrollToIndex(2);
        waitProbeMs(500);
        if(!capture(QStringLiteral("covers-black-white-checker"),
            QJsonObject{{"coverScenario",QStringLiteral("black white checker gray color-text color-bars")}})) return;
        // Twenty adjacent cases zoomed in; same shelf pose camera is restored.
        m_view->setItems(probeItems(20,covers));
        m_view->scrollToIndex(10);
        waitProbeMs(500);
        const auto originalCamera=canvas->camera();
        auto closeCamera=originalCamera;
        closeCamera.distance=0.15f;
        canvas->setCamera(closeCamera);
        if(!capture(QStringLiteral("gaps-20-closeup"),
            QJsonObject{{"closeupCases",20},{"cameraDistance",closeCamera.distance}})) return;
        auto grazingCamera=originalCamera;
        grazingCamera.yaw=34.0f; grazingCamera.pitch=-9.0f;
        grazingCamera.distance=0.21f;
        canvas->setCamera(grazingCamera);
        if(!capture(QStringLiteral("shelf-grazing"),
            QJsonObject{{"cameraYaw",grazingCamera.yaw},{"cameraPitch",grazingCamera.pitch}})) return;
        canvas->setCamera(originalCamera);
        waitProbeMs(120);
        // Focused closed, opened, and mid-return states.
        const auto items=m_view->items();
        if(items.isEmpty()) return fail(QStringLiteral("Probe item list is empty"));
        const QString middleId=items[items.size()/2].stableId;
        if(!m_view->focusItem(middleId)) return fail(QStringLiteral("Cannot focus probe DVD ")+middleId);
        if(!waitProbeUntil([this] {
            return m_view->state()==DvdInteractionController::State::Focused && m_view->pendingCovers()==0;
        },6000)) return fail(QStringLiteral("Probe focus did not settle"));
        waitProbeMs(150);
        if(!capture(QStringLiteral("focused-closed"),QJsonObject{{"selectedId",middleId}})) return;
        m_view->toggleOpen();
        if(!waitProbeUntil([this] { return m_view->isFullyExpanded(); },6000))
            return fail(QStringLiteral("Probe open did not settle"));
        waitProbeMs(120);
        if(!capture(QStringLiteral("opened"),QJsonObject{{"selectedId",middleId}})) return;
        m_view->returnToShelf();
        waitProbeMs(190);
        if(!capture(QStringLiteral("return-mid"),
            QJsonObject{{"selectedId",middleId},
                {"interactionState",DvdInteractionController::stateName(m_view->state())}})) return;
        if(!waitProbeUntil([this] { return m_view->state()==DvdInteractionController::State::Idle; },6000))
            return fail(QStringLiteral("Probe return did not settle"));
        setPhysicalViewport(480,720);
        waitProbeMs(350);
        if(!capture(QStringLiteral("narrow-480x720"),
            QJsonObject{{"requestedPhysicalWidth",480},{"requestedPhysicalHeight",720}})) return;
        QJsonObject manifest;
        manifest["schemaVersion"]=2;
        manifest["kind"]=QStringLiteral("render3d-p0-visual-probe");
        manifest["runMetadata"]=runMetadata;
        manifest["idleObservation"]=QJsonObject{{"durationMs",2000},
            {"submittedFramesBefore",double(idleBefore)},{"submittedFramesAfter",double(idleAfter)},
            {"submittedFramesDelta",double(idleDelta)},{"passed",idleDelta==0},
            {"motionLevel",motionLevelName(m_view->motionLevel())}};
        manifest["scenarios"]=entries;
        manifest["overwroteExistingFiles"]=false;
        const auto manifestPath=QDir(m_visualOutputDir).filePath(QStringLiteral("manifest.json"));
        QFile file(manifestPath);
        if(!file.open(QIODevice::WriteOnly)) return fail(QStringLiteral("Cannot write ")+manifestPath);
        file.write(QJsonDocument(manifest).toJson());
        file.close();
        qInfo("DVD visual probe wrote %d scenarios to %s (idle delta %llu)",
            int(entries.size()),qPrintable(m_visualOutputDir),static_cast<unsigned long long>(idleDelta));
        qApp->exit(idleDelta==0?0:2);
    }

    void generateCovers()
    {
        if(!m_temp.isValid()) return;
        for(int i=0;i<8;++i) {
            QImage image(512,320,QImage::Format_RGBA8888);
            image.fill(QColor::fromHsv(i*43,155,185));
            QPainter painter(&image);
            painter.fillRect(246,0,20,320,QColor("#17202f"));
            painter.setPen(Qt::white);
            painter.setFont(QFont("Arial",22,QFont::Bold));
            painter.drawText(QRect(0,0,245,320),Qt::AlignCenter,QString("DARKEYE\nBACK %1\nTOP ↑").arg(i+1));
            painter.drawText(QRect(267,0,245,320),Qt::AlignCenter,QString("QRhi DVD\nFRONT %1\nTOP ↑").arg(i+1));
            painter.end();
            const auto path=m_temp.filePath(QString("cover-%1.png").arg(i));
            if(image.save(path)) m_coverPaths.push_back(path);
        }
    }

    void moveCanvas()
    {
        const bool toOther=m_view->parentWidget()!=&m_other;
        m_view->setParent(toOther?&m_other:m_host);
        (toOther?m_otherLayout:m_viewLayout)->addWidget(m_view);
        m_other.setVisible(toOther);
        m_view->show();
    }

    void updateStatistics()
    {
        const auto *canvas=m_view->renderWidget();
        const auto &s=canvas->statistics();
        const auto camera=canvas->camera();
        // A changing frame counter/CPU time would repaint the stats label and
        // can itself wake the canvas. Only refresh after meaningful scene/input
        // changes, so the diagnostics do not create a static render loop.
        const QString fingerprint=QString("%1|%2|%3|%4|%5|%6|%7|%8|%9|%10|%11")
            .arg(canvas->scene()->revision()).arg(s.pixelSize.width()).arg(s.pixelSize.height())
            .arg(s.samples).arg(camera.target.x()).arg(camera.target.y()).arg(camera.yaw)
            .arg(camera.pitch).arg(camera.distance).arg(m_view->cachedCoverBytes()).arg(m_view->pendingCovers());
        if(fingerprint==m_statsFingerprint) return;
        m_statsFingerprint=fingerprint;
        m_stats->setText(QStringLiteral(
            "%1 · %2 × %3 px\nDPR %4 · %5\n"
            "总数 %6 · 驻留 %7\nDraw %8 · 几何 %9\n"
            "CPU %10 ms · GPU 未采集\n"
            "Buffer %11 KiB\n纹理/目标估算 %12 MiB\n封面缓存 %13 MiB · 排队 %14\n透射 %15 次 · 超限 %16 件")
            .arg(s.backend).arg(s.pixelSize.width()).arg(s.pixelSize.height())
            .arg(canvas->devicePixelRatioF(),0,'f',2)
            .arg(DvdInteractionController::stateName(m_view->state()))
            .arg(m_view->itemCount()).arg(m_view->visibleItemCount()).arg(s.drawCalls).arg(s.geometryCount)
            .arg(s.cpuFrameMs,0,'f',2).arg(s.bufferBytes/1024)
            .arg(double(s.textureBytes)/1048576,0,'f',1)
            .arg(double(m_view->cachedCoverBytes())/1048576,0,'f',1).arg(m_view->pendingCovers())
            .arg(s.transmissionPasses).arg(s.transmissionFallbackItems));
    }

    QTemporaryDir m_temp;
    QStringList m_coverPaths,m_probeCoverPaths;
    QWidget m_other;
    QWidget *m_host=nullptr;
    QVBoxLayout *m_viewLayout=nullptr,*m_otherLayout=nullptr;
    DvdSceneWidget *m_view=nullptr;
    QComboBox *m_count=nullptr;
    QComboBox *m_shellPreset=nullptr;
    std::shared_ptr<const ModelAsset> m_sourceModel;
    QSpinBox *m_index=nullptr;
    QLabel *m_selection=nullptr,*m_stats=nullptr,*m_error=nullptr;
    QTimer m_statsTimer;
    QString m_statsFingerprint;
    bool m_modelReady=true;
    QTimer m_benchmarkTimer;
    QElapsedTimer m_benchmarkClock;
    QString m_benchmarkPath;
    QJsonArray m_benchmarkMeasurements;
    QList<DvdItemViewModel> m_benchmarkItems;
    enum class BenchmarkPhase { Settle, Warmup, Round };
    BenchmarkPhase m_benchmarkPhase=BenchmarkPhase::Settle;
    int m_benchmarkWidth=1280,m_benchmarkHeight=720;
    int m_benchmarkWarmupMs=2000,m_benchmarkRoundMs=10000,m_benchmarkRounds=3;
    int m_benchmarkCenter=0;
    int m_benchmarkIndex=0,m_benchmarkStep=0,m_benchmarkRound=0;
    qint64 m_benchmarkPhaseStartNs=0,m_benchmarkLastTickNs=0,m_benchmarkLastFrameNs=0;
    QJsonArray m_benchmarkRoundResults;
    std::vector<double> m_benchmarkAllTickIntervals,m_benchmarkAllFrameIntervals,m_benchmarkAllCpuFrames;
    std::vector<double> m_benchmarkRoundTickIntervals,m_benchmarkRoundFrameIntervals,m_benchmarkRoundCpuFrames;
    quint64 m_benchmarkTotalFrames=0,m_benchmarkTotalSteps=0;
    quint64 m_benchmarkTotalUploads=0,m_benchmarkTotalUploadBytes=0,m_benchmarkTotalBindings=0;
    quint64 m_benchmarkTotalResources=0,m_benchmarkTotalPipelines=0,m_benchmarkTotalGeometryUploads=0;
    double m_benchmarkTotalDuration=0,m_benchmarkTotalProcessCpu=0;
    quint64 m_roundFrames0=0,m_roundUploads0=0,m_roundUploadBytes0=0,m_roundBindings0=0;
    quint64 m_roundResources0=0,m_roundPipelines0=0,m_roundGeometryUploads0=0;
    double m_roundCpuStart=0;
    int m_roundStep0=0;
    EnvironmentPreset m_iblPreset;
    bool m_themeDark=false;
    QString m_environmentName=QStringLiteral("lebombo_1k.hdr");
    QString m_environmentPresetName=QStringLiteral("legacy");
    QString m_environmentError;
    QString m_visualOutputDir;
};

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    QCoreApplication::setApplicationName(QStringLiteral("darkeye_dvd_scene_demo"));
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.setApplicationDescription(QStringLiteral("Independent QRhi DVD shelf; synthetic/JSON data only."));
    parser.addOption({"count","Synthetic DVD count (0..1000).","number","100"});
    parser.addOption({"items","Load standalone DVD items JSON.","path"});
    parser.addOption({"model","Load a DVD GLB/glTF (back/spine/front/disc nodes).","path"});
    parser.addOption({"shell-material","Shell preview: original, plastic, thin, film.","preset"});
    parser.addOption({"transmission-passes","Maximum transmission composition passes (1..16).","number","8"});
    parser.addOption({"smoke-test","Exercise focus/open/return and exit."});
    parser.addOption({"screenshot","Capture an opened DVD and exit.","path"});
    parser.addOption({"screenshot-closed","Also capture the focused closed DVD during smoke replay.","path"});
    parser.addOption({"benchmark","Record 1/10/100/500/1000 DVD measurements and exit.","path"});
    parser.addOption({"visual-probe","Capture deterministic P0 visual scenarios and manifest into a new directory.","dir"});
    parser.addOption({"theme","Demo theme: light (lebombo HDR) or dark (fireplace HDR).","name","light"});
    parser.addOption({"ibl-preset","CPU HDR prefilter preset: legacy or high.","name","legacy"});
    parser.addOption({"debug-view","Shader debug view: off, normals, depth, ao, shadows, ibl, coat.","name","off"});
    parser.addOption({"resolution","Physical render viewport WxH for screenshots, benchmark and probe.","size","1280x720"});
    parser.addOption({"benchmark-warmup-ms","Benchmark warm-up duration per DVD count.","ms","2000"});
    parser.addOption({"benchmark-round-ms","Benchmark measured duration per round.","ms","10000"});
    parser.addOption({"benchmark-rounds","Benchmark measured rounds per DVD count.","number","3"});
    for(const auto &effect:QStringList{"hdr-background","ibl","ao","shadows","tone-mapping"})
        parser.addOption({"no-"+effect,"Disable "+effect+" for visual comparison."});
    parser.process(app);
    bool countOk=false;
    const int count=parser.value("count").toInt(&countOk);
    if(!countOk || count<0 || count>1000) return 2;
    bool passesOk=false;
    const int passLimit=parser.value("transmission-passes").toInt(&passesOk);
    if(!passesOk || passLimit<1 || passLimit>16) return 2;
    int resolutionWidth=1280,resolutionHeight=720;
    const auto resolutionParts=parser.value("resolution").toLower().split(QLatin1Char('x'));
    if(resolutionParts.size()!=2) return 2;
    bool widthOk=false,heightOk=false;
    resolutionWidth=resolutionParts[0].toInt(&widthOk);
    resolutionHeight=resolutionParts[1].toInt(&heightOk);
    if(!widthOk||!heightOk||resolutionWidth<64||resolutionHeight<64
       ||resolutionWidth>4096||resolutionHeight>4096) return 2;
    bool warmupOk=false,roundOk=false,roundsOk=false;
    const int warmupMs=parser.value("benchmark-warmup-ms").toInt(&warmupOk);
    const int roundMs=parser.value("benchmark-round-ms").toInt(&roundOk);
    const int rounds=parser.value("benchmark-rounds").toInt(&roundsOk);
    if(!warmupOk||!roundOk||!roundsOk||warmupMs<0||roundMs<100||rounds<1||rounds>10) return 2;
    bool debugOk=false;
    const auto debugView=parseDebugView(parser.value("debug-view"),&debugOk);
    if(!debugOk) return 2;
    const auto themeName=parser.value("theme").toLower();
    if(themeName!=QStringLiteral("light")&&themeName!=QStringLiteral("dark")) return 2;
    const auto presetName=parser.value("ibl-preset").toLower();
    if(presetName!=QStringLiteral("legacy")&&presetName!=QStringLiteral("high")) return 2;
    if(parser.isSet("visual-probe")) {
        const QDir probeDir(parser.value("visual-probe"));
        if(QFileInfo(probeDir.path()).exists()
           && (!QFileInfo(probeDir.path()).isDir()
               || !probeDir.entryList(QDir::AllEntries|QDir::NoDotAndDotDot).isEmpty())) {
            qCritical("Refusing to write visual probe into a non-empty path: %s",
                qPrintable(probeDir.path()));
            return 2;
        }
    }
    for(const auto &path:QStringList{parser.value("screenshot"),parser.value("screenshot-closed")})
        if(!path.isEmpty() && QFileInfo::exists(path)) {
            qCritical("Refusing to overwrite existing screenshot: %s",qPrintable(path));
            return 3;
        }
    DvdDemoWindow window;
    if(!window.modelReady()) return 2;
    window.findChild<QSpinBox *>(QStringLiteral("transmission-passes"))->setValue(passLimit);
    if(parser.isSet("model") && !window.loadModel(parser.value("model"))) return 2;
    if(parser.isSet("shell-material")) {
        const int preset=QStringList{"original","plastic","thin","film"}.indexOf(parser.value("shell-material"));
        if(preset<0) return 2;
        window.findChild<QComboBox *>(QStringLiteral("shell-material"))->setCurrentIndex(preset);
    }
    for(const auto &effect:QStringList{"hdr-background","ibl","ao","shadows","tone-mapping"})
        if(parser.isSet("no-"+effect)) window.findChild<QCheckBox *>(effect)->setChecked(false);
    if(!window.setIblPreset(presetName)) return 2;
    if(!window.setThemeDark(themeName==QStringLiteral("dark"))) return 2;
    if(debugView!=DebugView::Off) {
        auto settings=window.view()->renderWidget()->lighting();
        settings.debugView=debugView;
        window.view()->renderWidget()->setLighting(settings);
    }
    if(parser.isSet("items")) {
        if(!window.loadItems(parser.value("items"))) return 2;
    } else window.setSampleCount(parser.isSet("benchmark")?1000:count);
    window.show();
    if(parser.isSet("benchmark")) {
        if(window.view()->itemCount()<1000) {
            qCritical("Benchmark input requires at least 1000 DVD items");
            return 2;
        }
        window.configureBenchmark(resolutionWidth,resolutionHeight,warmupMs,roundMs,rounds);
        window.beginBenchmark(parser.value("benchmark"));
    }
    else if(parser.isSet("visual-probe"))
        window.beginVisualProbe(parser.value("visual-probe"));
    else if(parser.isSet("smoke-test") || parser.isSet("screenshot") || parser.isSet("screenshot-closed"))
        window.beginSmoke(parser.value("screenshot"),parser.value("screenshot-closed"));
    return app.exec();
}
