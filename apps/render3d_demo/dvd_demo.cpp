#include "dvd_scene/DvdShelfController.h"
#include "dvd_scene/DvdSceneWidget.h"
#include "DvdJsonLoader.h"
#ifdef DARKEYE_METAL_PROBE
#include "MetalFrameProbe.h"
#endif
#include "BuildIdentity.h"
#include "ProbeIdleGuard.h"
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
#include <QMouseEvent>
#include <QWheelEvent>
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

static QString fixUtf8(const char *value)
{
    return value ? QString::fromUtf8(value) : QString();
}

static QString buildCommit()
{
    return fixUtf8(darkeyeBuildIdentity().commit);
}

static QJsonObject buildIdentityJson()
{
    const auto &identity=darkeyeBuildIdentity();
    return QJsonObject{
        {"commit",buildCommit()},
        {"dirty",identity.dirty},
        {"patchSummary",fixUtf8(identity.patchSummary)},
        {"source",QStringLiteral("build-time git rev-parse HEAD + git status/diff")},
        {"executableSourceRoot",fixUtf8(identity.source)}
    };
}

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

static QJsonValue percentileJson(std::vector<double> values,double fraction)
{
    if(values.empty()) return QJsonValue::Null;
    std::sort(values.begin(),values.end());
    const auto index=std::size_t(std::clamp(int(std::ceil(values.size()*fraction))-1,0,int(values.size())-1));
    return values[index];
}

static QString stringDigest(const QString &value)
{
    return QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(),QCryptographicHash::Sha256).toHex());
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
    explicit DvdDemoWindow(DvdSceneWidget::StreamMode mode):m_temp(QDir(QCoreApplication::applicationDirPath()).filePath("dvd-demo-XXXXXX"))
    {
        setWindowTitle(QStringLiteral("DarkEye · 独立 QRhi DVD 书架"));
        resize(1280,760);
        auto *central=new QWidget(this);
        auto *layout=new QHBoxLayout(central);
        m_host=new QWidget(central);
        m_viewLayout=new QVBoxLayout(m_host);
        m_viewLayout->setContentsMargins(0,0,0,0);
        m_view=new DvdSceneWidget(m_host);
        if(m_temp.isValid()) m_view->setSpineCacheDirectory(m_temp.filePath("dvd-spines-3d-v1"));
        m_view->setStreamMode(mode);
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
        connect(light,&QCheckBox::toggled,this,[this](bool enabled) {
            const bool dark=!enabled;
            if(!applyTheme(dark)) {
                // Restore the checkbox to the still-active theme without recursing.
                if(auto *box=findChild<QCheckBox *>(QStringLiteral("light-theme"))) {
                    const QSignalBlocker blocker(box);
                    box->setChecked(!m_themeDark);
                }
            }
        });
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
        // main installs the requested dataset before showing the window.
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

    bool enableDiscOptics()
    {
        auto model=std::make_shared<ModelAsset>(*m_sourceModel);
        if(!applyDiscOptics(*model) || !m_view->setModel(model)) return false;
        m_sourceModel=model;
        m_discOptics=true;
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
        return themeStateMatches(dark);
    }
    bool setIblPreset(const QString &name)
    {
        if(name==QStringLiteral("legacy")) m_iblPreset=EnvironmentPreset::legacy();
        else if(name==QStringLiteral("high")) m_iblPreset=EnvironmentPreset::high();
        else return false;
        return reloadEnvironment(m_themeDark) && themeStateMatches(m_themeDark);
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
        // Disabling the canvas can move keyboard focus to a side-panel spin
        // box; its blinking caret repaints the parent window and would submit
        // extra QRhi frames, contaminating the idle observation.
        if(auto *focus=QApplication::focusWidget()) focus->clearFocus();
        QTimer::singleShot(0,this,[this] { runVisualProbe(); });
    }

    void setSampleCount(int count)
    {
        QList<DvdItemViewModel> items;
        for(int i=0;i<count;++i)
            items.push_back({QStringLiteral("DVD-%1").arg(i+1,4,10,QChar('0')),
                m_coverPaths.isEmpty()?QString():m_coverPaths[i%m_coverPaths.size()],
                QStringLiteral("合成作品 %1").arg(i+1),i,false,false,{}});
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

    int streamBenchmark(QFile &out,const QString &mode,int width,int height,const QString &captures)
    {
        m_statsTimer.stop();
        auto *canvas=m_view->renderWidget();
        setPhysicalViewport(width,height);
        auto ms=[&]{return m_view->streamTimeMs();};
        auto slot=[&]{return m_view->shelfOffset()/DvdShelfController::spacing;};
        QJsonArray frames,segments,clicks,inputs;
        QString phase="startup",error;
        auto capture=[&](const QString &name) {
            if(!captures.isEmpty() && !canvas->grabFramebuffer().save(QDir(captures).filePath(name+".png")))
                error="capture failed";
        };
        QObject scope;
        connect(m_view,&DvdSceneWidget::sceneError,&scope,[&]{error="render failure";});
        RenderStatistics prev,frozen;
        CoverTextureCache::Statistics c;
        double last=-1,cacheBytes=0,lastInput=-1;
        QString recordedPhase;
        int selectionRequest=0,recordedRequest=0;
        connect(canvas,&RhiSceneWidget::drawRecorded,&scope,[&]{
            frozen=canvas->statistics();
            c=m_view->coverStatistics();
            cacheBytes=double(m_view->cachedCoverBytes());
            recordedPhase=phase;
            recordedRequest=selectionRequest;
            lastInput=inputs.isEmpty()?-1:inputs.last().toObject()["ms"].toDouble();
        });
        connect(m_view,&DvdSceneWidget::streamFrame,&scope,[&](QJsonObject row){
            const auto &s=frozen;
            const double t=row["submittedMs"].toDouble();
            if(t<last || t<row["ms"].toDouble()) error="non-monotonic feedback";
            row["elapsed"]=t;
            row["drawId"]=double(s.drawId);
            row["window"]=double(s.windowId);
            row["inputMs"]=lastInput;
            row["renderStartMs"]=row["ms"].toDouble()-s.cpuFrameMs;
            row["selectionRequest"]=recordedRequest;
            row["lostFeedback"]=double(s.lostFeedback);
            row["superseded"]=double(s.superseded);
            row["failedDraws"]=double(s.failedDraws);
            row["unmatched"]=double(s.unmatched);
            row["workerMs"]=c.workerMs;
            row["queueMs"]=c.queueMs;
            row["decodeMs"]=c.decodeMs;
            row["repeatedBytes"]=double(s.repeatUploadBytes-prev.repeatUploadBytes);
            row["diskHits"]=double(c.diskHits);
            row["diskMisses"]=double(c.diskMisses);
            row["memoryHits"]=double(c.memoryHits);
            row["late"]=double(c.late);
            row["cancelled"]=double(c.cancelled);
            row["interval"]=last<0 ? 0 : t-last;
            last=t;
            row["phase"]=recordedPhase;
            row["cpu"]=s.cpuFrameMs;
            row["generation"]=double(s.resourceGenerations);
            row["activeBytes"]=double(s.sourceTextureBytes);
            row["coldBytes"]=double(s.coldBytes);
            row["coldCount"]=s.coldCount;
            row["deferred"]=double(s.deferredTextures);
            row["cacheBytes"]=cacheBytes;
            row["targets"]=double(s.textureBytes-s.sourceTextureBytes-s.coldBytes);
            row["uploads"]=double(s.textureUploadBytes-prev.textureUploadBytes);
            row["spine"]=double(s.spineBytes-prev.spineBytes);
            row["cover"]=double(s.coverBytes-prev.coverBytes);
            const auto cost=s.spineBytes-prev.spineBytes+s.coverBytes-prev.coverBytes;
            const auto count=s.streamUploads-prev.streamUploads;
            row["oversizeCount"]=int(s.oversizeUploads-prev.oversizeUploads);
            if(s.oversizeUploads>prev.oversizeUploads) row["proof"]=s.proof;
            row["excess"]=cost>4194304 ? double(cost-4194304) : 0.;
            if((mode=="budget" || mode=="resident") && (count>8 || (cost>4194304 && (count!=1 || s.oversizeUploads!=prev.oversizeUploads+1 || s.proof["base"].toDouble()!=cost))))
                error="upload budget exceeded";
            if(row["wrong"].toInt() || row["staleApplied"].toDouble()) error="wrong cover";
            if(s.oversizeUploads>prev.oversizeUploads) {
                bool valid=false;
                for(const auto &entry:row["uploadDemands"].toArray()) {
                    const auto o=entry.toObject();
                    bool match=true;
                    for(auto k:{"key","reason","id","interaction","version"}) match&=o[k]==s.proof[k];
                    valid|=match;
                }
                if(!valid) error="missing original demand";
            }
            if(s.coldCount>64 || s.coldBytes>8388608) error="cold limit exceeded";
            row["placeholder"]=double(s.placeholderBytes-prev.placeholderBytes);
            row["white"]=double(s.whiteBytes-prev.whiteBytes);
            row["count"]=double(s.streamUploads-prev.streamUploads);
            row["mips"]=double(s.mipBytes-prev.mipBytes);
            row["bindings"]=double(s.materialBindingBuilds-prev.materialBindingBuilds);
            row["geometry"]=double(s.geometryUploads-prev.geometryUploads);
            row["pipelines"]=double(s.pipelineGenerations);
            row["hits"]=double(s.coldHits-prev.coldHits);
            prev=s;
            frames.append(row);
        });
        auto segment=[&](QString name,auto action) {
            if(!error.isEmpty()) return;
            phase=name;
            const double start=ms(),from=slot();
            const auto begin=frames.size();
            action();
            if(name!="hide" && name!="position") capture(name);
            QList<double> times;
            double total=0,missing=0,bytes=0,base=0,slow=0,verySlow=0,hits=0;
            for(auto i=begin;i<frames.size();++i) {
                const auto row=frames.at(i).toObject();
                if(i>begin) {
                    double dt=row["interval"].toDouble();
                    times.append(dt);
                    slow+=dt>33.3;
                    verySlow+=dt>50;
                }
                total+=row["visible"].toInt();
                missing+=row["missing"].toArray().size();
                bytes+=row["spine"].toDouble()+row["cover"].toDouble();
                base+=row["uploads"].toDouble();
                hits+=row["hits"].toDouble();
            }
            std::sort(times.begin(),times.end());
            auto p=[&](double f){return times.isEmpty()?QJsonValue():QJsonValue(times.at(int(std::ceil(times.size()*f))-1));};
            if(name!="hide" && (frames.size()==begin || !total)) error="empty required segment "+name;
            if(name=="stop" && (frames.size()==begin || !frames.last().toObject()["missing"].toArray().isEmpty()))
                error="stop did not settle";
            if(name.startsWith("drag") && (times.isEmpty() || !total)) error="empty drag";
            if(ms()>90000) error="timeout";
            segments.append(QJsonObject{{"phase",name},{"start",start},{"end",ms()},{"from",from},{"to",slot()},
                {"target",m_view->shelfTargetOffset()/DvdShelfController::spacing},{"frames",int(frames.size()-begin)},
                {"visible",total},{"missing",missing},{"business",bytes},{"all",base},{"hits",hits},
                {"p50",p(.50)},{"p95",p(.95)},{"p99",p(.99)},{"over33",slow},{"over50",verySlow}});
        };
        auto settle=[&] {
            waitProbeMs(120);
            if(!waitProbeUntil([&]{return !m_view->pendingCovers();},8000)) error="cover timeout";
        };
        segment("startup",[&]{show(); settle();});
        if(!isVisible() || frames.isEmpty() || !canvas->lastError().isEmpty()) error="window or renderer unavailable";
        segment("position",[&]{m_view->scrollToIndex(80); settle();});
        const QPointF center=canvas->rect().center();
        QPointF pos=center;
        auto mouse=[&](QEvent::Type type) {
            inputs.append(QJsonObject{{"ms",ms()},{"phase",phase},{"event",int(type)},{"x",pos.x()}});
            QMouseEvent e(type,pos,canvas->mapToGlobal(pos),type==QEvent::MouseMove?Qt::NoButton:Qt::MiddleButton,
                type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::MiddleButton,Qt::NoModifier);
            QApplication::sendEvent(canvas,&e);
        };
        mouse(QEvent::MouseButtonPress);
        auto drag=[&](QString name,int velocity,int duration){
            segment(name,[&]{
                const double start=ms(),origin=slot(),startX=pos.x();
                double elapsed=0;
                do {
                    elapsed=std::min(double(duration),ms()-start);
                    // Drive the pointer independently of the display. A pending
                    // coalesced move must not feed back into the next delta.
                    pos.setX(startX-velocity*elapsed/1000*m_view->pixelsPerSlot());
                    mouse(QEvent::MouseMove);
                    if(elapsed<duration) waitProbeMs(8);
                } while(elapsed<duration);
                if(!waitProbeUntil([&]{return std::abs(slot()-origin-velocity*duration/1000.)<=1;},100))
                    error="drag displacement";
            });
        };
        drag("drag60",60,5000);
        drag("drag180",180,2000);
        drag("dragReverse",-180,2000);
        segment("stop",[&]{mouse(QEvent::MouseButtonRelease); settle();});
        for(int index:{6,750,30}) segment(QString("jump%1").arg(index),[&]{m_view->scrollToIndex(index); settle();});
        for(auto modifier:{Qt::NoModifier,Qt::ShiftModifier}) segment(modifier==Qt::NoModifier?"wheel":"shift",[&]{
            inputs.append(QJsonObject{{"ms",ms()},{"phase",phase},{"event","wheel"},{"shift",modifier==Qt::ShiftModifier}});
            QWheelEvent e(center,canvas->mapToGlobal(center),{},QPoint(0,-120),Qt::NoButton,modifier,Qt::NoScrollPhase,false);
            QApplication::sendEvent(canvas,&e);
            waitProbeMs(350);
        });
        segment("keyboard",[&]{
            inputs.append(QJsonObject{{"ms",ms()},{"phase",phase},{"event","right"}});
            QKeyEvent e(QEvent::KeyPress,Qt::Key_Right,Qt::NoModifier);
            QApplication::sendEvent(canvas,&e);
            waitProbeMs(350);
        });
        segment("focus",[&]{
            for(int i:{30,31,32}) {
                const auto id=m_view->items()[i].stableId;
                clicks.append(QJsonObject{{"id",id},{"elapsed",ms()},{"request",++selectionRequest}});
                if(!m_view->focusItem(id)) error="selection failed";
                waitProbeMs(130);
            }
            waitProbeMs(650);
            settle();
        });
        segment("open",[&]{
            m_view->toggleOpen();
            if(!waitProbeUntil([&]{return m_view->isFullyExpanded();},4000)) error="open timeout";
            waitProbeMs(150);
        });
        segment("return",[&]{m_view->returnToShelf(); waitProbeMs(100); m_view->scrollShelf(-5); waitProbeMs(650);});
        segment("revisit",[&]{m_view->scrollToIndex(80); settle();});
        segment("hide",[&]{hide(); waitProbeMs(1300);});
        segment("restore",[&]{show(); settle();});
        if(!captures.isEmpty() && error.isEmpty()) {
            for(int i:{0,999}) {
                m_view->scrollToIndex(i);
                settle();
                capture(QString("edge%1").arg(i));
            }
            auto camera=canvas->camera();
            camera.yaw=15;
            canvas->setCamera(camera);
            capture("side");
            auto sparse=m_view->items().mid(0,10);
            sparse[4].coverPath.clear();
            if(!m_view->setItems(sparse,false)) error="sparse input failed";
            m_view->scrollToIndex(4);
            settle();
            capture("empty");
        }
        const auto s=m_view->coverStatistics();
        if(s.failures) error="decode failure";
        if(error.isEmpty() && (segments.size()!=18 || clicks.size()!=3 || inputs.size()<8))
            error="incomplete actions";
        if(error.isEmpty() && canvas->statistics().pixelSize!=QSize(width,height))
            error="unexpected viewport";
        auto environment=metadata();
        auto build=environment["build"].toObject();
        build.remove("executableSourceRoot");
        environment["build"]=build;
        environment["cpuBudget"]=double(m_view->findChild<CoverTextureCache *>()->budget());
        if(QCoreApplication::arguments().contains("--stream-shelf")) environment["shelfProfile"]="P3";
        environment["frameLimit"]="Qt surface feedback";
        environment["host"]=QCoreApplication::arguments().contains("--stream-shelf")?"shelf-init":"demo";
        QJsonArray order;
        for(const auto &item:m_view->items()) order.append(item.stableId);
        QJsonObject report{{"version",2},{"pendingAtRecord",frames.isEmpty() ? -1 : frames.last().toObject()["pending"].toInt()},
            {"pendingAfterFeedback",m_view->pendingCovers()},{"inputs",inputs},{"order",order},
            {"decodeTrace",m_view->decodeTrace()},{"diskKeys",QJsonArray::fromStringList(m_view->diskKeys())},{"captures",!captures.isEmpty()},{"mode",mode},{"error",error},{"environment",environment},
            {"clicks",clicks},{"refresh",canvas->screen()->refreshRate()},{"segments",segments},{"frames",frames},
            {"diskMisses",double(s.diskMisses)},{"decodes",double(s.decodes)},{"diskHits",double(s.diskHits)},{"peak",double(s.maxQueue)},
            {"prefetchHits",double(s.prefetchHits)},{"obsolete",double(s.obsoleteBytes)},{"waste",double(s.wastedBytes)}};
        const auto bytes=QJsonDocument(report).toJson(QJsonDocument::Compact);
        if(!out.resize(0) || !out.seek(0) || out.write(bytes)!=bytes.size() || !out.flush()) return 4;
        return error.isEmpty()?0:5;
    }

    void streamReport(const QString &path)
    {
        QTimer::singleShot(0,this,[this,path] {
            QDir out(path);
            if(path.isEmpty() || out.exists() || !QDir().mkpath(path) || m_view->itemCount()<80)
                return qApp->exit(2);
            auto *canvas=m_view->renderWidget();
            m_view->setEnabled(false);
            setPhysicalViewport(1280,720);
            QJsonArray samples,frames,inputs;
            QString phase="startup";
            QObject scope;
            QElapsedTimer timer;
            timer.start();
            int worst=-1;
            QImage worstImage;
            double worstFrame=0;
            connect(m_view,&DvdSceneWidget::streamFrame,&scope,[&](QJsonObject row) {
                row["phase"]=phase;
                row["elapsed"]=timer.nsecsElapsed()/1e6;
                frames.append(row);
                const int holes=row["missing"].toArray().size();
                if((phase.endsWith("Drag") || phase.endsWith("ReverseDrag")) && holes>worst) {
                    worst=holes;
                    worstFrame=row["frame"].toDouble();
                    // Read the desktop surface without causing a second render.
                    const auto p=canvas->mapToGlobal(QPoint());
                    worstImage=canvas->screen()->grabWindow(0,p.x(),p.y(),canvas->width(),canvas->height()).toImage();
                }
            });
            const QPointF center=canvas->rect().center();
            auto mouse=[&](QEvent::Type type,QPointF pos,Qt::MouseButton button) {
                QMouseEvent event(type,pos,canvas->mapToGlobal(pos),type==QEvent::MouseMove ? Qt::NoButton : button,
                                  type==QEvent::MouseButtonRelease ? Qt::NoButton : button,Qt::NoModifier);
                QApplication::sendEvent(canvas,&event);
                inputs.append(QJsonObject{{"phase",phase},{"elapsed",timer.nsecsElapsed()/1e6},
                    {"type",int(type)},{"button",int(button)},{"x",pos.x()},{"y",pos.y()},
                    {"slot",m_view->shelfOffset()/DvdShelfController::spacing}});
            };
            quint64 previous=0;
            auto record=[&](const QString &name) {
                const auto s=m_view->coverStatistics();
                const auto &gpu=canvas->statistics();
                auto times=s.latencyMs[0]+s.latencyMs[1]+s.latencyMs[2];
                std::sort(times.begin(),times.end());
                const auto percentile=[&](double q) {
                    return times.isEmpty() ? -1.0 : times[int(std::ceil(q*times.size()))-1];
                };
                samples.append(QJsonObject{{"sample",name},{"frame",double(gpu.submittedFrames)},
                    {"events",double(s.dragEvents)},{"plans",double(s.plans)},{"candidates",double(s.candidates)},
                    {"overlap",double(s.overlap)},{"issued",double(s.issued)},{"completed",double(s.completed)},
                    {"promoted",double(s.promoted)},{"previews",double(s.previews)},{"p50Ms",percentile(0.5)},{"p95Ms",percentile(0.95)},
                    {"cold",int(s.latencyMs[0].size())},{"diskSamples",int(s.latencyMs[1].size())},
                    {"memory",int(s.latencyMs[2].size())},{"obsoleteBytes",double(s.obsoleteBytes)},
                    {"prefetchHits",double(s.prefetchHits)},{"wastedBytes",double(s.wastedBytes)},
                    {"placeholders",s.placeholdersOnScreen},{"maxQueue",double(s.maxQueue)},{"placeholderRequests",double(s.placeholders)},{"backend",gpu.backend},
                    {"uploaded",double(gpu.textureUploadBytes)},{"delta",double(gpu.textureUploadBytes)-previous},
                    {"cpu",double(s.outputBytes)},{"packed",double(s.packedBytes)},
                    {"equivalent",double(s.equivalentBytes)},{"decoded",int(s.decodes)},
                    {"disk",int(s.diskHits)},{"failures",int(s.failures)},{"pending",m_view->pendingCovers()}});
                previous=quint64(gpu.textureUploadBytes);
            };
            auto capture=[&](const QString &name) {
                waitProbeMs(180);
                if(!waitProbeUntil([&] { return !m_view->pendingCovers(); },10000)) return false;
                waitProbeMs(150);
                const auto frame=canvas->grabFramebuffer();
                record(name);
                return frame.save(out.filePath(name+".png"));
            };
            using State=DvdInteractionController::State;
            m_view->scrollToIndex(24);
            const auto before=canvas->statistics().submittedFrames;
            if(!waitProbeUntil([&] { return canvas->statistics().submittedFrames>before && !frames.isEmpty(); },5000))
                return qApp->exit(11);
            record("first");
            if(!capture("initial")) return qApp->exit(3);
            auto replay=[&](QString prefix) {
                m_view->setEnabled(true);
                phase=prefix+"Position";
                m_view->scrollToIndex(std::min(90,m_view->itemCount()/2));
                if(!waitProbeUntil([&]{ return !m_view->pendingCovers(); },10000)) return false;
                const auto count=m_view->coverStatistics().dragEvents;
                QPointF pos=center;
                phase=prefix+"Drag";
                mouse(QEvent::MouseButtonPress,pos,Qt::LeftButton);
                auto move=[&](int sign,int n) {
                    for(int i=0;i<n;++i) {
                        pos.rx()+=sign*canvas->width()*0.12;
                        mouse(QEvent::MouseMove,pos,Qt::LeftButton);
                        waitProbeMs(17);
                    }
                };
                move(-1,16);
                phase=prefix+"Stop";
                inputs.append(QJsonObject{{"phase",phase},{"elapsed",timer.nsecsElapsed()/1e6}});
                waitProbeMs(350);
                phase=prefix+"ReverseDrag";
                move(-1,4);
                move(1,16);
                phase=prefix+"Inertia";
                mouse(QEvent::MouseButtonRelease,pos,Qt::LeftButton);
                if(m_view->coverStatistics().dragEvents-count!=36) return false;
                waitProbeMs(500);
                phase=prefix+"Wheel";
                QWheelEvent wheel(center,canvas->mapToGlobal(center),{},QPoint(0,-360),Qt::NoButton,Qt::NoModifier,
                                  Qt::NoScrollPhase,false);
                QApplication::sendEvent(canvas,&wheel);
                inputs.append(QJsonObject{{"phase",phase},{"elapsed",timer.nsecsElapsed()/1e6},
                    {"type",int(QEvent::Wheel)},{"angleY",-360},{"target",m_view->shelfTargetOffset()}});
                waitProbeMs(500);
                phase=prefix+"Focus";
                inputs.append(QJsonObject{{"phase",phase},{"elapsed",timer.nsecsElapsed()/1e6},
                    {"targetId",m_view->items().last().stableId}});
                if(!m_view->focusItem(m_view->items().last().stableId)
                   || !waitProbeUntil([&]{return m_view->state()==State::Focused && !m_view->pendingCovers();},8000))
                    return false;
                m_view->returnToShelf();
                if(!waitProbeUntil([&]{return m_view->state()==State::Idle;},5000)) return false;
                record(prefix+"Input");
                m_view->setEnabled(false);
                return true;
            };
            if(!replay("cold")) return qApp->exit(12);
            phase="jump";
            m_view->scrollToIndex(24);
            for(int i=25;i<=54;++i) { m_view->scrollToIndex(i); waitProbeMs(16); }
            record("jump30");
            for(int i=53;i>=24;--i) { m_view->scrollToIndex(i); waitProbeMs(16); }
            if(!capture("reverse")) return qApp->exit(3);
            phase="animatedReverse";
            m_view->setShelfOffset((m_view->itemCount()-8)*DvdShelfController::spacing);
            waitProbeMs(90);
            m_view->setShelfOffset(12*DvdShelfController::spacing);
            if(!capture("animatedReverse")) return qApp->exit(3);
            m_view->scrollToIndex(24);
            if(!m_view->focusItem(m_view->items()[24].stableId)
               || !waitProbeUntil([&] { return m_view->state()==State::Focused; },5000)
               || !capture("selected")) return qApp->exit(4);
            m_view->toggleOpen();
            if(!waitProbeUntil([&] { return m_view->isFullyExpanded(); },5000) || !capture("open"))
                return qApp->exit(5);
            m_view->returnToShelf();
            if(!waitProbeUntil([&] { return m_view->state()==State::Idle; },5000) || !capture("returned"))
                return qApp->exit(6);
            phase="edges";
            for(int i:{0,79,int(m_view->itemCount()-1),24}) {
                m_view->scrollToIndex(i);
                if(!capture(QString::number(i))) return qApp->exit(7);
            }
            phase="camera";
            m_view->setEnabled(true);
            for(int sign:{-1,1,0}) {
                mouse(QEvent::MouseButtonPress,center,Qt::RightButton);
                const auto delta=QPointF((canvas->camera().yaw-sign*15)/0.15,
                                         (canvas->camera().pitch-sign*10)/0.15);
                mouse(QEvent::MouseMove,center+delta,Qt::RightButton);
                mouse(QEvent::MouseButtonRelease,center+delta,Qt::RightButton);
                if(sign && !capture(sign<0?"minus":"plus")) return qApp->exit(8);
            }
            QMouseEvent hover(QEvent::MouseMove,center,canvas->mapToGlobal(center),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(canvas,&hover);
            waitProbeMs(500);
            if(!capture("hover")) return qApp->exit(9);
            QEvent leave(QEvent::Leave);
            QApplication::sendEvent(canvas,&leave);
            m_view->setEnabled(false);
            phase="warmStartup";
            const auto items=m_view->items();
            m_view->setItems({},false);
            waitProbeMs(300);
            m_view->purgeCoverCache();
            m_view->setItems(items,false);
            m_view->scrollToIndex(24);
            if(!capture("warm")) return qApp->exit(10);
            if(!replay("warm")) return qApp->exit(13);
            phase="drained";
            const auto *cache=m_view->findChild<CoverTextureCache *>();
            if(!cache || !waitProbeUntil([&] {
                return !m_view->pendingCovers() && !cache->pendingCount();
            },10000)) return qApp->exit(16);
            record(phase);
            if(!worstImage.save(out.filePath("worst.png"))) return qApp->exit(14);
            QFile trace(out.filePath("trace.json"));
            const auto raw=QJsonDocument(QJsonObject{{"frames",frames},{"inputs",inputs},{"worstFrame",worstFrame},
                {"width",canvas->width()},{"height",canvas->height()},{"dpr",canvas->devicePixelRatioF()},
                {"backend",canvas->statistics().backend}}).toJson(QJsonDocument::Compact);
            if(!trace.open(QIODevice::WriteOnly) || trace.write(raw)!=raw.size()) return qApp->exit(15);
            QFile report(out.filePath("samples.json"));
            const auto json=QJsonDocument(samples).toJson();
            qApp->exit(report.open(QIODevice::WriteOnly) && report.write(json)==json.size() ? 0 : 10);
        });
    }

    void beginSmoke(const QString &screenshot, const QString &closedScreenshot, QSize resolution, const QString &report)
    {
        m_view->setEnabled(false); // deterministic replay; mouse input has separate tests
        m_view->renderWidget()->setSceneSampleCount(4);
        setPhysicalViewport(resolution.width(),resolution.height());
        connect(m_view,&DvdSceneWidget::sceneError,qApp,[](const QString &) { qApp->exit(2); },Qt::QueuedConnection);
        // Pipeline compilation can delay focus beyond a fixed capture time.
        // Advance the replay only after the requested pose has settled.
        QTimer::singleShot(400,this,[this,screenshot,closedScreenshot,report] {
            using State=DvdInteractionController::State;
            if(m_view->itemCount() && (!m_view->focusItem(m_view->items()[m_view->itemCount()/2].stableId)
                || !waitProbeUntil([this] { return m_view->state()==State::Focused && !m_view->pendingCovers(); },5000))) {
                qCritical("DVD focus did not settle");
                qApp->exit(2); return;
            }
            auto *canvas=m_view->renderWidget();
            const auto settle=[&] {
                if(canvas->progressiveEnabled())
                    waitProbeUntil([&] { return canvas->statistics().accumulationSamples==8; },1000);
            };
            waitProbeMs(150);
            settle();
            QJsonObject poses;
            if(!report.isEmpty()) poses["closed"]=metadata();
            if(!closedScreenshot.isEmpty() && !m_view->renderWidget()->grabFramebuffer().save(closedScreenshot,"PNG")) {
                qApp->exit(3); return;
            }
            // Narrow panes deliberately block opening. In closed-only P2
            // captures record the actual host capability and stay closed.
            const bool closedOnly=!report.isEmpty() && screenshot.isEmpty() && !m_view->canExpand();
            if(m_view->itemCount() && !closedOnly) {
                m_view->toggleOpen();
                if(!waitProbeUntil([this] { return m_view->isFullyExpanded(); },5000)) {
                    qCritical("DVD open did not settle");
                    qApp->exit(2); return;
                }
            }
            waitProbeMs(120);
            settle();
            if(!report.isEmpty()) {
                if(!closedOnly) poses["open"]=metadata();
                QFile file(report);
                if(!file.open(QIODevice::WriteOnly|QIODevice::NewOnly) || file.write(QJsonDocument(poses).toJson())<0) {
                    qApp->exit(3); return;
                }
            }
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
            if(!waitProbeUntil([this] { return m_view->state()==State::Idle; },5000)
                || !m_view->renderWidget()->lastError().isEmpty()) {
                qCritical("DVD return did not settle");
                qApp->exit(2); return;
            }
            qInfo("DVD demo smoke test passed: %d items, %d visible",m_view->itemCount(),m_view->visibleItemCount());
            qApp->exit(0);
        });
        QTimer::singleShot(18000,qApp,[] { qApp->exit(4); });
    }

    void beginBenchmark(const QString &path)
    {
        m_fixedOpen=QCoreApplication::arguments().contains("--benchmark-fixed-open");
        if(m_fixedOpen) m_view->setMotionLevel(darkeye::motion::MotionLevel::Off);
        m_benchmarkPath=path;
        m_benchmarkItems=m_view->items();
        m_statsTimer.stop();
        m_view->setEnabled(false);
        m_view->renderWidget()->setSceneSampleCount(4);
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
    QString environmentPath(bool dark) const
    {
        // Test-only override used to inject an unreadable theme HDR without
        // replacing the embedded product resources.
        const QString overridePath=dark?qEnvironmentVariable("DARKEYE_DVD_DEMO_DARK_HDR")
                                      :qEnvironmentVariable("DARKEYE_DVD_DEMO_LIGHT_HDR");
        if(!overridePath.isEmpty()) return overridePath;
        return dark?QStringLiteral(":/dvd_scene_demo/fireplace_1k.hdr")
                   :QStringLiteral(":/dvd_scene_demo/lebombo_1k.hdr");
    }
    QString expectedEnvironmentName(bool dark) const
    {
        return dark?QStringLiteral("fireplace_1k.hdr"):QStringLiteral("lebombo_1k.hdr");
    }
    bool reloadEnvironment(bool dark)
    {
        const QString path=environmentPath(dark);
        QString error;
        auto environment=EnvironmentMap::loadHdr(path,&error,m_iblPreset);
        if(!environment) {
            m_environmentError=error.isEmpty()?QStringLiteral("Environment load failed"):error;
            qCritical().noquote()<<m_environmentError;
            return false;
        }
        m_view->renderWidget()->setEnvironment(environment);
        if(m_view->renderWidget()->environmentSource()!=path) {
            m_environmentError=QStringLiteral("Environment source mismatch: expected %1, got %2")
                .arg(path,m_view->renderWidget()->environmentSource());
            qCritical().noquote()<<m_environmentError;
            return false;
        }
        m_themeDark=dark;
        m_environmentName=expectedEnvironmentName(dark);
        m_environmentPresetName=m_iblPreset.name;
        m_environmentError.clear();
        return true;
    }
    bool themeStateMatches(bool dark) const
    {
        const auto *canvas=m_view->renderWidget();
        return m_themeDark==dark
            && m_environmentName==expectedEnvironmentName(dark)
            && m_environmentPresetName==m_iblPreset.name
            && canvas->environmentSource()==environmentPath(dark);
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
    bool applyTheme(bool dark)
    {
        if(!reloadEnvironment(dark)) {
            m_error->setText(m_environmentError);
            return false;
        }
        applyThemeState(dark);
        if(!themeStateMatches(dark)) {
            m_environmentError=QStringLiteral("Theme state mismatch after applying %1")
                .arg(dark?QStringLiteral("dark"):QStringLiteral("light"));
            m_error->setText(m_environmentError);
            return false;
        }
        return true;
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
        result["probeRequested"]=bool(lighting.probe);
        result["probeId"]=lighting.probe?lighting.probe->id:QString();
        result["hdrBackground"]=lighting.environmentBackground;
        result["ibl"]=lighting.imageBasedLighting;
        result["ltc"]=lighting.stripLightMode==StripLightMode::Ltc;
        result["pcss"]=lighting.shadows && lighting.shadowMode==ShadowMode::Pcss;
        result["gtao"]=lighting.ambientOcclusion && lighting.aoMode==AoMode::Gtao;
        result["discOptics"]=m_discOptics;
        result["keyCoat"]=lighting.keyLightClearcoat;
        const auto args=QCoreApplication::arguments();
        QJsonArray fallbacks;
        for(const auto &mode:{"ltc","pcss","gtao"})
            if(args.contains("--"+QString::fromLatin1(mode)) && !result[mode].toBool())
                fallbacks.append(QString::fromLatin1(mode));
        result["requestedButInactive"]=fallbacks;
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
    QJsonObject sceneMetadataJson(const QString &kind) const
    {
        const auto covers=coverHashesJson();
        QStringList coverTokens;
        for(const auto &entry:covers) {
            const auto object=entry.toObject();
            coverTokens.append(object.value(QStringLiteral("name")).toString()+QStringLiteral(":")+
                object.value(QStringLiteral("sha256")).toString());
        }
        const auto *canvas=m_view->renderWidget();
        const auto camera=canvas->camera();
        QJsonObject result;
        result["kind"]=kind;
        result["pose"]=m_fixedOpen?QStringLiteral("fixed-open"):QStringLiteral("fixed-camera-indexed-shelf");
        result["datasetDigest"]=stringDigest(coverTokens.join(QLatin1Char('|')));
        result["camera"]=QJsonObject{{"yaw",camera.yaw},{"pitch",camera.pitch},
            {"distance",camera.distance},{"verticalFov",camera.verticalFov},
            {"target",vectorJson(camera.target)}};
        result["coverCount"]=covers.size();
        result["shellPreset"]=m_shellPreset?m_shellPreset->currentText():QString();
        result["theme"]=m_themeDark?QStringLiteral("dark"):QStringLiteral("light");
        result["motionLevel"]=motionLevelName(m_view->motionLevel());
        return result;
    }
    QJsonObject metadata() const
    {
        const auto *canvas=m_view->renderWidget();
        const auto &stats=canvas->statistics();
        const auto camera=canvas->camera();
        QJsonObject result;
        result["baselineOrCandidateCommit"]=buildCommit();
        result["build"]=buildIdentityJson();
        result["qtVersion"]=QString::fromLatin1(qVersion());
        result["os"]=QSysInfo::prettyProductName();
        result["kernel"]=QSysInfo::kernelVersion();
        result["architecture"]=QSysInfo::currentCpuArchitecture();
        result["backend"]=stats.backend;
        result["deviceName"]=stats.deviceName;
        result["deviceId"]=QString::number(stats.deviceId);
        result["vendorId"]=QString::number(stats.vendorId);
        result["deviceType"]=stats.deviceType;
        result["driverVersion"]=QJsonValue::Null;
        result["driverVersionUnavailableReason"]=QStringLiteral(
            "QRhiDriverInfo exposes deviceName/deviceId/vendorId/deviceType but no driver version.");
        result["gpuTimeMs"]=QJsonValue::Null;
        result["gpuMemoryBytes"]=QJsonValue::Null;
        result["gpuFeatureStatus"]=QJsonObject{
            {"backendSource",QStringLiteral("QRhi::backendName() via canvas statistics")},
            {"deviceSource",QStringLiteral("QRhi::driverInfo() via canvas statistics")},
            {"timestampQuerySource",QJsonValue::Null},
            {"timestampQueryUnavailableReason",QStringLiteral(
                "QRhi public API exposes no portable GPU timestamp query; EnableTimestamps is backend-specific and not queryable here.")},
            {"driverMemorySource",QJsonValue::Null},
            {"driverMemoryUnavailableReason",QStringLiteral(
                "Driver allocation totals are not exposed by QRhi; textureEstimateBytes is a renderer-owned estimate only.")}
        };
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
        state["canExpand"]=m_view->canExpand();
        state["progressive"]=canvas->progressiveEnabled();
        state["accumulationSamples"]=stats.accumulationSamples;
        state["historyBytes"]=double(stats.historyBytes);
        state["probeBytes"]=double(stats.probeBytes);
        state["resetReason"]=stats.accumulationReason;
        state["convergenceMs"]=double(stats.convergenceMs);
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
            const auto &stats=m_view->renderWidget()->statistics();
            report["schemaVersion"]=2;
            report["kind"]=QStringLiteral("render3d-p0-benchmark");
            report["baselineSha"]=buildCommit();
            report["gitCommit"]=buildCommit();
            report["build"]=buildIdentityJson();
            report["qtVersion"]=QString::fromLatin1(qVersion());
            report["os"]=QSysInfo::prettyProductName();
            report["kernel"]=QSysInfo::kernelVersion();
            report["architecture"]=QSysInfo::currentCpuArchitecture();
            report["backend"]=stats.backend;
            report["deviceName"]=stats.deviceName;
            report["deviceId"]=QString::number(stats.deviceId);
            report["vendorId"]=QString::number(stats.vendorId);
            report["deviceType"]=stats.deviceType;
            report["driverVersion"]=QJsonValue::Null;
            report["driverVersionUnavailableReason"]=QStringLiteral(
                "QRhiDriverInfo exposes deviceName/deviceId/vendorId/deviceType but no driver version.");
            report["lighting"]=lightingJson();
            report["shellPreset"]=m_shellPreset?m_shellPreset->currentText():QString();
            report["theme"]=m_themeDark?QStringLiteral("dark"):QStringLiteral("light");
            report["motionLevel"]=motionLevelName(m_view->motionLevel());
            report["dpr"]=m_view->renderWidget()->devicePixelRatioF();
            report["requestedPhysicalWidth"]=m_benchmarkWidth;
            report["requestedPhysicalHeight"]=m_benchmarkHeight;
            report["logicalWidth"]=m_view->renderWidget()->width();
            report["logicalHeight"]=m_view->renderWidget()->height();
            report["pixelWidth"]=stats.pixelSize.width();
            report["pixelHeight"]=stats.pixelSize.height();
            report["samples"]=stats.samples;
            report["benchmarkConfig"]=QJsonObject{{"warmupMs",m_benchmarkWarmupMs},
                {"roundMs",m_benchmarkRoundMs},{"rounds",m_benchmarkRounds}};
            report["scene"]=sceneMetadataJson(QStringLiteral("dvd-shelf-benchmark"));
            report["covers"]=coverHashesJson();
            report["metadataAtEnd"]=meta;
            report["measurements"]=m_benchmarkMeasurements;
            report["gpuTimeMs"]=QJsonValue::Null;
            report["gpuMemoryBytes"]=QJsonValue::Null;
            report["gpuTimeUnavailableReason"]=QStringLiteral(
                "QRhi public API exposes no portable GPU timestamp query; use PIX/Xcode GPU capture for GPU time.");
            report["gpuMemoryUnavailableReason"]=QStringLiteral(
                "Driver allocation totals are not exposed by QRhi; textureEstimateBytes is a renderer-owned estimate only.");
            report["gpuFeatureStatus"]=QJsonObject{
                {"backendSource",QStringLiteral("QRhi::backendName() via canvas statistics")},
                {"deviceSource",QStringLiteral("QRhi::driverInfo() via canvas statistics")},
                {"timestampQuerySource",QJsonValue::Null},
                {"timestampQueryUnavailableReason",QStringLiteral(
                    "QRhi public API exposes no portable GPU timestamp query; use PIX/Xcode GPU capture.")},
                {"driverMemorySource",QJsonValue::Null},
                {"driverMemoryUnavailableReason",QStringLiteral(
                    "Driver allocation totals are not exposed by QRhi; textureEstimateBytes is a renderer-owned estimate only.")}
            };
            report["passed"]=m_benchmarkInvalidReasons.isEmpty();
            report["invalidReasons"]=QJsonArray::fromStringList(m_benchmarkInvalidReasons);
            report["note"]=QStringLiteral(
                "Actual backend=%1; 4x MSAA; requested %2x%3 physical pixels; eight deterministic synthetic covers; "
                "See scene.pose for indexed scroll or stationary redraw. Measured rounds per count after warm-up: %4; frameSubmissions is CPU submission, "
                "not presentation FPS; Portable GPU fields remain null. See rounds[].metalCommandBuffer for native samples when available. Demo flags differ from formal shelf host flags.")
                .arg(stats.backend).arg(m_benchmarkWidth).arg(m_benchmarkHeight).arg(m_benchmarkRounds);
            file.write(QJsonDocument(report).toJson());
            file.close();
            if(!m_benchmarkInvalidReasons.isEmpty()) {
                qCritical("DVD benchmark failed validation: %s",
                    qPrintable(m_benchmarkInvalidReasons.join(QStringLiteral("; "))));
            }
            qApp->exit(m_benchmarkInvalidReasons.isEmpty()?0:3); return;
        }
        const int count=counts[m_benchmarkIndex];
        if(m_fixedOpen) m_view->returnToShelf();
        m_view->setItems(m_benchmarkItems.mid(0,count));
        m_benchmarkCenter=std::min(count/2,30);
        m_view->scrollToIndex(m_benchmarkCenter);
        if(m_fixedOpen) {
            if(!m_view->focusItem(m_benchmarkItems[m_benchmarkCenter].stableId)) {
                qCritical("Cannot focus fixed benchmark case");
                qApp->exit(3);
                return;
            }
            m_view->toggleOpen();
        }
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
        m_benchmarkTotalCpuSamples=0;
        m_benchmarkTotalFrameIntervalSamples=0;
        m_benchmarkTotalTickSamples=0;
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
#ifdef DARKEYE_METAL_PROBE
        metalProbe::begin(m_view->renderWidget());
#endif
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
        QJsonArray roundInvalidReasons;
        if(m_fixedOpen && (!m_view->isFullyExpanded() || m_view->pendingCovers()))
            roundInvalidReasons.append(QStringLiteral("fixed_open_pose_unsettled"));
        if(duration<=0.0) roundInvalidReasons.append(QStringLiteral("non_positive_duration"));
        if(frames<2) roundInvalidReasons.append(QStringLiteral("too_few_frame_submissions:%1").arg(frames));
        if(m_benchmarkRoundCpuFrames.empty()) roundInvalidReasons.append(QStringLiteral("empty_cpu_submission_samples"));
        if(m_benchmarkRoundFrameIntervals.empty()) roundInvalidReasons.append(QStringLiteral("empty_frame_interval_samples"));
        if(m_benchmarkRoundTickIntervals.empty()) roundInvalidReasons.append(QStringLiteral("empty_interaction_tick_samples"));
        if(steps<1) roundInvalidReasons.append(QStringLiteral("zero_interaction_steps"));
        QJsonObject round;
        round["round"]=m_benchmarkRound;
        const int currentCount=m_view->itemCount();
        round["databaseIndex"]=currentCount;
        round["durationSeconds"]=duration;
        round["frameSubmissions"]=double(frames);
        round["frameSubmissionHz"]=duration>0?QJsonValue(double(frames)/duration):QJsonValue::Null;
        round["interactionStepHz"]=duration>0?QJsonValue(double(steps)/duration):QJsonValue::Null;
        round["interactionStepSamples"]=int(m_benchmarkRoundTickIntervals.size());
        round["frameIntervalSamples"]=int(m_benchmarkRoundFrameIntervals.size());
        round["cpuSubmissionSamples"]=int(m_benchmarkRoundCpuFrames.size());
        round["p50InteractionStepMs"]=percentileJson(m_benchmarkRoundTickIntervals,0.50);
        round["p95InteractionStepMs"]=percentileJson(m_benchmarkRoundTickIntervals,0.95);
        round["p50FrameIntervalMs"]=percentileJson(m_benchmarkRoundFrameIntervals,0.50);
        round["p95FrameIntervalMs"]=percentileJson(m_benchmarkRoundFrameIntervals,0.95);
        round["p50CpuSubmissionMs"]=percentileJson(m_benchmarkRoundCpuFrames,0.50);
        round["p95CpuSubmissionMs"]=percentileJson(m_benchmarkRoundCpuFrames,0.95);
        round["processCpuSeconds"]=cpuSeconds;
        round["valid"]=roundInvalidReasons.isEmpty();
        round["invalidReasons"]=roundInvalidReasons;
        for(const auto &reasonValue:roundInvalidReasons) {
            const auto reason=reasonValue.toString();
            m_benchmarkInvalidReasons.append(QStringLiteral("count %1 round %2: %3")
                .arg(currentCount).arg(m_benchmarkRound).arg(reason));
        }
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
#ifdef DARKEYE_METAL_PROBE
        const auto native=metalProbe::finish();
        if(!native.isEmpty()) round["metalCommandBuffer"]=native;
#endif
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
        m_benchmarkTotalCpuSamples+=m_benchmarkRoundCpuFrames.size();
        m_benchmarkTotalFrameIntervalSamples+=m_benchmarkRoundFrameIntervals.size();
        m_benchmarkTotalTickSamples+=m_benchmarkRoundTickIntervals.size();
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
        QJsonArray measurementInvalidReasons;
        if(m_benchmarkTotalDuration<=0.0) measurementInvalidReasons.append(QStringLiteral("non_positive_total_duration"));
        if(m_benchmarkTotalFrames<quint64(m_benchmarkRounds)*2)
            measurementInvalidReasons.append(QStringLiteral("too_few_total_frame_submissions:%1").arg(m_benchmarkTotalFrames));
        if(m_benchmarkAllCpuFrames.empty()) measurementInvalidReasons.append(QStringLiteral("empty_cpu_submission_samples"));
        if(m_benchmarkAllFrameIntervals.empty()) measurementInvalidReasons.append(QStringLiteral("empty_frame_interval_samples"));
        if(m_benchmarkAllTickIntervals.empty()) measurementInvalidReasons.append(QStringLiteral("empty_interaction_tick_samples"));
        if(m_benchmarkTotalSteps<quint64(m_benchmarkRounds))
            measurementInvalidReasons.append(QStringLiteral("too_few_interaction_steps:%1").arg(m_benchmarkTotalSteps));
        const int totalCount=m_view->itemCount();
        QJsonObject measurement;
        measurement["totalDvdCount"]=totalCount;
        measurement["visibleDvdCount"]=m_view->visibleItemCount();
        measurement["pixelWidth"]=stats.pixelSize.width();
        measurement["pixelHeight"]=stats.pixelSize.height();
        measurement["dpr"]=canvas.devicePixelRatioF();
        measurement["samples"]=stats.samples;
        measurement["frameSubmissions"]=double(m_benchmarkTotalFrames);
        measurement["frameSubmissionHz"]=m_benchmarkTotalDuration>0
            ?QJsonValue(double(m_benchmarkTotalFrames)/m_benchmarkTotalDuration):QJsonValue::Null;
        measurement["interactionStepHz"]=m_benchmarkTotalDuration>0
            ?QJsonValue(double(m_benchmarkTotalSteps)/m_benchmarkTotalDuration):QJsonValue::Null;
        measurement["interactionStepSamples"]=int(m_benchmarkTotalTickSamples);
        measurement["frameIntervalSamples"]=int(m_benchmarkTotalFrameIntervalSamples);
        measurement["cpuSubmissionSamples"]=int(m_benchmarkTotalCpuSamples);
        measurement["p50InteractionStepMs"]=percentileJson(m_benchmarkAllTickIntervals,0.50);
        measurement["p95InteractionStepMs"]=percentileJson(m_benchmarkAllTickIntervals,0.95);
        measurement["p50FrameIntervalMs"]=percentileJson(m_benchmarkAllFrameIntervals,0.50);
        measurement["p95FrameIntervalMs"]=percentileJson(m_benchmarkAllFrameIntervals,0.95);
        measurement["p50CpuSubmissionMs"]=percentileJson(m_benchmarkAllCpuFrames,0.50);
        measurement["p95CpuSubmissionMs"]=percentileJson(m_benchmarkAllCpuFrames,0.95);
        measurement["processCpuSeconds"]=m_benchmarkTotalProcessCpu;
        measurement["valid"]=measurementInvalidReasons.isEmpty();
        measurement["invalidReasons"]=measurementInvalidReasons;
        for(const auto &reasonValue:measurementInvalidReasons) {
            const auto reason=reasonValue.toString();
            m_benchmarkInvalidReasons.append(QStringLiteral("count %1: %2")
                .arg(totalCount).arg(reason));
        }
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
        if(m_fixedOpen) {
            m_view->renderWidget()->update();
            ++m_benchmarkStep;
            return;
        }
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
                QStringLiteral("PROBE %1").arg(i+1),i,false,false,{}});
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
        const auto entryMetadata=metadata();
        if(extra.contains(QStringLiteral("theme"))
           && entryMetadata.value(QStringLiteral("theme")).toString()!=extra.value(QStringLiteral("theme")).toString()) {
            error=QStringLiteral("Theme metadata mismatch for %1: expected %2, got %3")
                .arg(name,extra.value(QStringLiteral("theme")).toString(),
                     entryMetadata.value(QStringLiteral("theme")).toString());
            return false;
        }
        if(extra.contains(QStringLiteral("environment"))
           && entryMetadata.value(QStringLiteral("environment")).toString()!=extra.value(QStringLiteral("environment")).toString()) {
            error=QStringLiteral("Environment metadata mismatch for %1: expected %2, got %3")
                .arg(name,extra.value(QStringLiteral("environment")).toString(),
                     entryMetadata.value(QStringLiteral("environment")).toString());
            return false;
        }
        const auto path=QDir(m_visualOutputDir).filePath(name+QStringLiteral(".png"));
        if(QFileInfo::exists(path)) { error=QStringLiteral("Refusing to overwrite existing file ")+path; return false; }
        if(!image.save(path,"PNG")) { error=QStringLiteral("Cannot save ")+path; return false; }
        QJsonObject entry;
        entry["scenario"]=name;
        entry["file"]=name+QStringLiteral(".png");
        entry["sha256"]=fileDigest(path);
        entry["imageWidth"]=image.width();
        entry["imageHeight"]=image.height();
        entry["metadata"]=entryMetadata;
        entry["extra"]=extra;
        entries.append(entry);
        return true;
    }
    QString writeProbeFailure(const QString &reason,const QString &detail,const QJsonObject &context)
    {
        if(m_visualOutputDir.isEmpty()) return {};
        if(!QDir().mkpath(m_visualOutputDir)) return {};
        const auto base=QDir(m_visualOutputDir);
        if(QFileInfo::exists(base.filePath(QStringLiteral("manifest.json")))) {
            // Never overwrite a completed evidence directory.
            return {};
        }
        QString path;
        QFile file;
        for(int index=0;index<1000;++index) {
            const QString name=index==0?QStringLiteral("failure.json")
                :QStringLiteral("failure-%1.json").arg(index);
            path=base.filePath(name);
            file.setFileName(path);
            if(file.open(QIODevice::WriteOnly|QIODevice::NewOnly)) break;
        }
        if(!file.isOpen()) return {};
        QJsonObject failure;
        failure["schemaVersion"]=2;
        failure["kind"]=QStringLiteral("render3d-p0-visual-probe-failure");
        failure["status"]=QStringLiteral("failed");
        failure["passed"]=false;
        failure["reason"]=reason;
        failure["detail"]=detail;
        failure["context"]=context;
        failure["runMetadata"]=metadata();
        failure["overwroteExistingFiles"]=false;
        file.write(QJsonDocument(failure).toJson());
        file.close();
        return path;
    }
    void runVisualProbe()
    {
        m_statsTimer.stop();
        m_benchmarkTimer.stop();
        // The probe is fully scripted. Remove keyboard focus from side-panel
        // editors: a blinking spin-box caret repaints the parent window (and
        // therefore the QRhi child) even when the 3D scene is truly idle.
        for(auto *widget:findChildren<QWidget *>()) widget->setFocusPolicy(Qt::NoFocus);
        if(auto *focus=QApplication::focusWidget()) focus->clearFocus();
        bool failed=false;
        QString failureReason;
        auto fail=[&](const QString &reason,const QString &detail,const QJsonObject &context={}) {
            if(failed) return;
            failed=true;
            failureReason=reason;
            const auto failurePath=writeProbeFailure(reason,detail,context);
            qCritical().noquote()<<QStringLiteral("DVD visual probe failed [%1]: %2 (failure record: %3)")
                .arg(reason,detail,failurePath.isEmpty()?QStringLiteral("not written"):failurePath);
            // Stop all probe-side scheduling; the application exits without
            // rewriting or replacing any previous evidence directory.
            m_statsTimer.stop();
            m_benchmarkTimer.stop();
            m_view->setEnabled(true);
            qApp->exit(2);
        };
        if(!m_modelReady) return fail(QStringLiteral("model_not_ready"),QStringLiteral("Demo model not ready"));
        if(!QDir().mkpath(m_visualOutputDir))
            return fail(QStringLiteral("output_not_writable"),
                QStringLiteral("Cannot create visual probe directory ")+m_visualOutputDir);
        if(QFileInfo::exists(QDir(m_visualOutputDir).filePath(QStringLiteral("manifest.json"))))
            return fail(QStringLiteral("refuse_overwrite"),
                QStringLiteral("Refusing to overwrite existing manifest.json"));
        const auto covers=makeProbeCovers();
        if(covers.size()<6) return fail(QStringLiteral("cover_generation_failed"),
            QStringLiteral("Cannot generate synthetic probe covers"));
        auto *canvas=m_view->renderWidget();
        canvas->setSceneSampleCount(4);
        m_view->setMotionLevel(darkeye::motion::MotionLevel::Full);
        setPhysicalViewport(1280,720);
        if(!applyTheme(false) || !themeStateMatches(false))
            return fail(QStringLiteral("theme_load_failed"),
                m_environmentError.isEmpty()?QStringLiteral("Light theme failed to apply"):m_environmentError,
                QJsonObject{{"expectedTheme",QStringLiteral("light")},
                    {"expectedEnvironment",expectedEnvironmentName(false)}});
        m_view->setItems(probeItems(20,covers));
        if(!waitProbeUntil([this] { return m_view->pendingCovers()==0; },8000))
            return fail(QStringLiteral("cover_load_timeout"),
                QStringLiteral("Probe covers did not finish loading"),
                QJsonObject{{"pendingCovers",m_view->pendingCovers()}});
        waitProbeMs(700);
        QWidget *topLevel=m_view->window();
        if(!m_view->isVisible() || !topLevel || !topLevel->isVisible() || !topLevel->windowHandle())
            return fail(QStringLiteral("window_not_created"),
                QStringLiteral("Probe window is not visible or has no native handle"));
        if(!canvas->lastError().isEmpty())
            return fail(QStringLiteral("renderer_error"),canvas->lastError());
        {
            QElapsedTimer firstFrame; firstFrame.start();
            while(canvas->statistics().submittedFrames==0 && firstFrame.elapsed()<5000)
                waitProbeMs(50);
            if(canvas->statistics().submittedFrames==0)
                return fail(QStringLiteral("no_frame_submitted"),
                    QStringLiteral("No frame was submitted within 5000 ms; window/rendering unavailable"),
                    QJsonObject{{"submittedFrames",double(canvas->statistics().submittedFrames)}});
            if(canvas->statistics().geometryCount==0)
                return fail(QStringLiteral("scene_geometry_missing"),
                    QStringLiteral("First frame submitted without scene geometry"));
        }
        // Wait until scene/cover transitions stop requesting frames before the
        // 2 s static observation window. The total deadline never resets; only
        // the quiet window restarts when submittedFrames changes.
        QJsonObject idleWaitInfo;
        {
            ProbeIdleGuard guard(600,60000,canvas->statistics().submittedFrames);
            QElapsedTimer stable; stable.start();
            while(true) {
                waitProbeMs(50);
                const auto current=canvas->statistics().submittedFrames;
                const auto observation=guard.observe(stable.elapsed(),current);
                if(observation.state==ProbeIdleGuard::State::Quiet) {
                    idleWaitInfo=QJsonObject{
                        {"state",QStringLiteral("quiet")},
                        {"elapsedMs",double(observation.elapsedMs)},
                        {"quietElapsedMs",double(observation.quietElapsedMs)},
                        {"submittedFramesDelta",double(observation.framesDelta)},
                        {"quietWindowMs",double(guard.quietMs())},
                        {"absoluteDeadlineMs",double(guard.totalTimeoutMs())}};
                    break;
                }
                if(observation.state==ProbeIdleGuard::State::TimedOut) {
                    return fail(QStringLiteral("idle_timeout"),
                        QStringLiteral("Scene kept submitting frames until the absolute idle deadline (%1 ms); frames delta %2, quiet elapsed %3 ms")
                            .arg(observation.elapsedMs).arg(observation.framesDelta)
                            .arg(observation.quietElapsedMs),
                        QJsonObject{
                            {"state",QStringLiteral("timed_out")},
                            {"reason",observation.reason},
                            {"elapsedMs",double(observation.elapsedMs)},
                            {"quietElapsedMs",double(observation.quietElapsedMs)},
                            {"submittedFramesDelta",double(observation.framesDelta)},
                            {"submittedFrames",double(current)},
                            {"quietWindowMs",double(guard.quietMs())},
                            {"absoluteDeadlineMs",double(guard.totalTimeoutMs())}});
                }
            }
        }
        const QJsonObject runMetadata=metadata();
        if(runMetadata.value(QStringLiteral("theme")).toString()!=QStringLiteral("light")
           || runMetadata.value(QStringLiteral("environment")).toString()!=expectedEnvironmentName(false)) {
            return fail(QStringLiteral("theme_metadata_mismatch"),
                QStringLiteral("Run metadata does not match the applied light theme"),
                QJsonObject{{"expectedTheme",QStringLiteral("light")},
                    {"expectedEnvironment",expectedEnvironmentName(false)}});
        }
        const quint64 idleBefore=canvas->statistics().submittedFrames;
        waitProbeMs(2000);
        const quint64 idleAfter=canvas->statistics().submittedFrames;
        const quint64 idleDelta=idleAfter-idleBefore;
        if(idleDelta!=0) {
            return fail(QStringLiteral("idle_observation_nonzero"),
                QStringLiteral("Static observation observed %1 submitted frames").arg(idleDelta),
                QJsonObject{{"submittedFramesBefore",double(idleBefore)},
                    {"submittedFramesAfter",double(idleAfter)},
                    {"submittedFramesDelta",double(idleDelta)}});
        }
        QJsonArray entries;
        QString error;
        const auto capture=[&](const QString &name,const QJsonObject &extra={}) {
            if(!captureProbe(name,extra,entries,error)) {
                fail(QStringLiteral("capture_failed"),error,QJsonObject{{"scenario",name}});
                return false;
            }
            return true;
        };
        if(!capture(QStringLiteral("shelf-light-1280x720"),
            QJsonObject{{"theme",QStringLiteral("light")},
                {"environment",expectedEnvironmentName(false)},
                {"requestedPhysicalWidth",1280},{"requestedPhysicalHeight",720}})) return;
        setPhysicalViewport(1920,1080);
        waitProbeMs(350);
        if(!capture(QStringLiteral("shelf-light-1920x1080"),
            QJsonObject{{"theme",QStringLiteral("light")},
                {"environment",expectedEnvironmentName(false)},
                {"requestedPhysicalWidth",1920},{"requestedPhysicalHeight",1080}})) return;
        setPhysicalViewport(1280,720);
        waitProbeMs(150);
        if(!applyTheme(true) || !themeStateMatches(true))
            return fail(QStringLiteral("theme_load_failed"),
                m_environmentError.isEmpty()?QStringLiteral("Dark theme failed to apply"):m_environmentError,
                QJsonObject{{"expectedTheme",QStringLiteral("dark")},
                    {"expectedEnvironment",expectedEnvironmentName(true)},
                    {"actualMetadata",metadata()}});
        waitProbeMs(450);
        if(!capture(QStringLiteral("shelf-dark-1280x720"),
            QJsonObject{{"theme",QStringLiteral("dark")},
                {"environment",expectedEnvironmentName(true)},
                {"requestedPhysicalWidth",1280},{"requestedPhysicalHeight",720}})) return;
        if(!applyTheme(false) || !themeStateMatches(false))
            return fail(QStringLiteral("theme_load_failed"),
                m_environmentError.isEmpty()?QStringLiteral("Light theme restore failed"):m_environmentError,
                QJsonObject{{"expectedTheme",QStringLiteral("light")},
                    {"expectedEnvironment",expectedEnvironmentName(false)}});
        waitProbeMs(250);
        // Black/white/checker/gray/color-text synthetic covers.
        m_view->setItems(probeItems(6,covers));
        if(!waitProbeUntil([this] { return m_view->pendingCovers()==0; },8000))
            return fail(QStringLiteral("cover_load_timeout"),
                QStringLiteral("Cover probe did not finish loading"),
                QJsonObject{{"pendingCovers",m_view->pendingCovers()}});
        m_view->scrollToIndex(2);
        waitProbeMs(500);
        if(!capture(QStringLiteral("covers-black-white-checker"),
            QJsonObject{{"theme",QStringLiteral("light")},
                {"coverScenario",QStringLiteral("black white checker gray color-text color-bars")}})) return;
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
        if(items.isEmpty()) return fail(QStringLiteral("scene_empty"),QStringLiteral("Probe item list is empty"));
        const QString middleId=items[items.size()/2].stableId;
        if(!m_view->focusItem(middleId))
            return fail(QStringLiteral("focus_failed"),QStringLiteral("Cannot focus probe DVD ")+middleId);
        if(!waitProbeUntil([this] {
            return m_view->state()==DvdInteractionController::State::Focused && m_view->pendingCovers()==0;
        },6000)) return fail(QStringLiteral("focus_timeout"),
            QStringLiteral("Probe focus did not settle"),
            QJsonObject{{"state",DvdInteractionController::stateName(m_view->state())}});
        waitProbeMs(150);
        if(!capture(QStringLiteral("focused-closed"),QJsonObject{{"selectedId",middleId}})) return;
        m_view->toggleOpen();
        if(!waitProbeUntil([this] { return m_view->isFullyExpanded(); },6000))
            return fail(QStringLiteral("open_timeout"),QStringLiteral("Probe open did not settle"));
        waitProbeMs(120);
        if(!capture(QStringLiteral("opened"),QJsonObject{{"selectedId",middleId}})) return;
        m_view->returnToShelf();
        waitProbeMs(190);
        if(!capture(QStringLiteral("return-mid"),
            QJsonObject{{"selectedId",middleId},
                {"interactionState",DvdInteractionController::stateName(m_view->state())}})) return;
        if(!waitProbeUntil([this] { return m_view->state()==DvdInteractionController::State::Idle; },6000))
            return fail(QStringLiteral("return_timeout"),QStringLiteral("Probe return did not settle"));
        setPhysicalViewport(480,720);
        waitProbeMs(350);
        if(!capture(QStringLiteral("narrow-480x720"),
            QJsonObject{{"requestedPhysicalWidth",480},{"requestedPhysicalHeight",720}})) return;
        QJsonObject manifest;
        manifest["schemaVersion"]=2;
        manifest["kind"]=QStringLiteral("render3d-p0-visual-probe");
        manifest["status"]=QStringLiteral("passed");
        manifest["passed"]=true;
        manifest["runMetadata"]=runMetadata;
        manifest["scene"]=sceneMetadataJson(QStringLiteral("visual-probe"));
        manifest["build"]=buildIdentityJson();
        manifest["idleObservation"]=QJsonObject{{"durationMs",2000},
            {"preQuiet",idleWaitInfo},
            {"submittedFramesBefore",double(idleBefore)},{"submittedFramesAfter",double(idleAfter)},
            {"submittedFramesDelta",double(idleDelta)},{"passed",idleDelta==0},
            {"motionLevel",motionLevelName(m_view->motionLevel())}};
        manifest["themeVerification"]=QJsonArray{
            QJsonObject{{"theme",QStringLiteral("light")},{"environment",expectedEnvironmentName(false)},{"verified",true}},
            QJsonObject{{"theme",QStringLiteral("dark")},{"environment",expectedEnvironmentName(true)},{"verified",true}},
            QJsonObject{{"theme",QStringLiteral("light")},{"environment",expectedEnvironmentName(false)},{"verified",true}}};
        manifest["scenarios"]=entries;
        manifest["overwroteExistingFiles"]=false;
        const auto manifestPath=QDir(m_visualOutputDir).filePath(QStringLiteral("manifest.json"));
        if(QFileInfo::exists(manifestPath))
            return fail(QStringLiteral("refuse_overwrite"),
                QStringLiteral("Refusing to overwrite ")+manifestPath);
        QFile file(manifestPath);
        if(!file.open(QIODevice::WriteOnly|QIODevice::NewOnly))
            return fail(QStringLiteral("manifest_write_failed"),QStringLiteral("Cannot write ")+manifestPath);
        file.write(QJsonDocument(manifest).toJson());
        file.close();
        qInfo("DVD visual probe wrote %d scenarios to %s (idle delta %llu)",
            int(entries.size()),qPrintable(m_visualOutputDir),static_cast<unsigned long long>(idleDelta));
        qApp->exit(0);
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
    bool m_discOptics=false;
    bool m_modelReady=true;
    QTimer m_benchmarkTimer;
    QElapsedTimer m_benchmarkClock;
    bool m_fixedOpen=false;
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
    int m_benchmarkTotalCpuSamples=0,m_benchmarkTotalFrameIntervalSamples=0,m_benchmarkTotalTickSamples=0;
    QStringList m_benchmarkInvalidReasons;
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



#include "StreamFixture.h"
#include <QImageReader>

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    QCoreApplication::setApplicationName(QStringLiteral("darkeye_dvd_scene_demo"));
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.setApplicationDescription(QStringLiteral("Independent QRhi DVD shelf; synthetic/JSON data only."));
    parser.addOption({"count","Synthetic DVD count (0..1000).","number","100"});
    parser.addOption({"dvd-stream-report","Capture streaming samples in a new directory.","directory"});
    parser.addOption({"dvd-stream-mode","Cover streaming mode.","legacy|spine|predict|budget|resident","legacy"});
    parser.addOption({"items","Load standalone DVD items JSON.","path"});
    parser.addOption({"model","Load a DVD GLB/glTF (back/spine/front/disc nodes).","path"});
    parser.addOption({"shell-material","Shell preview: original, plastic, thin, film.","preset"});
    parser.addOption({"transmission-passes","Maximum transmission composition passes (1..16).","number","8"});
    parser.addOption({"smoke-test","Exercise focus/open/return and exit."});
    parser.addOption({"screenshot","Capture an opened DVD and exit.","path"});
    parser.addOption({"screenshot-closed","Also capture the focused closed DVD during smoke replay.","path"});
    parser.addOption({"progressive","Refine stationary frames with eight HDR samples."});
    parser.addOption({"probe-hdr","World-aligned offline room panorama for the focused demo.","path"});
    parser.addOption({"p2-report","Write closed/open smoke metadata to JSON.","path"});
    parser.addOption({"benchmark-fixed-open","Redraw a stationary opened case instead of scrolling during benchmark rounds."});
    parser.addOption({"benchmark","Record 1/10/100/500/1000 DVD measurements and exit.","path"});
    parser.addOption({"visual-probe","Capture deterministic P0 visual scenarios and manifest into a new directory.","dir"});
    parser.addOption({"theme","Demo theme: light (lebombo HDR) or dark (fireplace HDR).","name","light"});
    parser.addOption({"ibl-preset","CPU HDR prefilter preset: legacy or high.","name","legacy"});
    parser.addOption({"key-coat","Enable the directional clearcoat lobe."});
    parser.addOption({"ltc","Replace the strip with a rectangular LTC emitter."});
    parser.addOption({"pcss","Filter directional shadows with PCSS."});
    parser.addOption({"gtao","Use horizon AO and bilateral reconstruction."});
    parser.addOption({"disc-optics","Enable underside interference and diffraction."});
    parser.addOption({"debug-view","Shader debug view: off, normals, depth, ao, shadows, ibl, coat.","name","off"});
    parser.addOption({"legacy-shadow-bias","Opt-in A/B: use the old two-sided constant shadow bias."});
    parser.addOption({"ao-depth-aware-upsampling","Opt-in A/B: use depth/normal-aware AO upsampling (not implied by --debug-view ao)."});
    parser.addOption({"resolution","Physical render viewport WxH for screenshots and benchmark.","size","1280x720"});
    parser.addOption({"benchmark-warmup-ms","Benchmark warm-up duration per DVD count.","ms","2000"});
    parser.addOption({"benchmark-round-ms","Benchmark measured duration per round.","ms","10000"});
    parser.addOption({"benchmark-rounds","Benchmark measured rounds per DVD count.","number","3"});
    for(const auto &effect:QStringList{"hdr-background","ibl","ao","shadows","tone-mapping"})
        parser.addOption({"no-"+effect,"Disable "+effect+" for visual comparison."});
    parser.addOption({"stream-generate","Create a numbered 1000 cover fixture.","directory"});
    parser.addOption({"stream-benchmark","Write a new streaming benchmark.","file"});
    parser.addOption({"stream-shelf","Use desktop shelf initialization on synthetic items."});
    parser.addOption({"stream-captures","Separate untimed screenshot replay.","new-directory"});
    parser.addOption({"stream-cache","Isolated streaming cache.","directory"});
    parser.process(app);
    if(parser.isSet("stream-generate")) return generateStreamFixture(parser.value("stream-generate"));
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
    for(const auto &path:QStringList{parser.value("screenshot"),parser.value("screenshot-closed"),parser.value("p2-report")})
        if(!path.isEmpty() && QFileInfo::exists(path)) {
            qCritical("Refusing to overwrite existing screenshot: %s",qPrintable(path));
            return 3;
        }
    const auto mode=parser.value("dvd-stream-mode");
    const int index=QStringList{"legacy","spine","predict","budget","resident"}.indexOf(mode);
    const bool streaming=parser.isSet("stream-benchmark");
    QFile output(parser.value("stream-benchmark"));
    if(streaming && !output.open(QFile::NewOnly|QFile::WriteOnly)) return 3;
    if(streaming) {
        output.write(R"({"version":2,"error":"invalid input or initialization failure"})");
        output.flush();
    }
    if(index<0) return 2;
    DvdDemoWindow window(static_cast<DvdSceneWidget::StreamMode>(index));
    const QString cache=parser.value("stream-cache");
    if(streaming) {
        if(cache.isEmpty() || !parser.isSet("items") || !QDir().mkpath(cache)) return 2;
        window.view()->traceDiskKeys();
        if(parser.isSet("stream-shelf")) {
            window.view()->configureShelfStreaming(cache,darkeye::motion::MotionLevel::Full);
            if(mode!="predict" && mode!="budget" && mode!="legacy") return 2;
            window.view()->setStreamMode(static_cast<DvdSceneWidget::StreamMode>(index));
        } else window.view()->setSpineCacheDirectory(cache);
        if(int(window.view()->streamMode())!=index) return 2;
        if(!parser.isSet("stream-shelf")) window.view()->setMotionRenderPixelBudget(0);
        window.view()->renderWidget()->setSceneSampleCount(4);
    }
    if(!window.modelReady()) return 2;
    window.findChild<QSpinBox *>(QStringLiteral("transmission-passes"))->setValue(passLimit);
    if(parser.isSet("model") && !window.loadModel(parser.value("model"))) return 2;
    if(parser.isSet("disc-optics") && !window.enableDiscOptics()) return 2;
    if(parser.isSet("shell-material")) {
        const int preset=QStringList{"original","plastic","thin","film"}.indexOf(parser.value("shell-material"));
        if(preset<0) return 2;
        window.findChild<QComboBox *>(QStringLiteral("shell-material"))->setCurrentIndex(preset);
    }
    for(const auto &effect:QStringList{"hdr-background","ibl","ao","shadows","tone-mapping"})
        if(parser.isSet("no-"+effect)) window.findChild<QCheckBox *>(effect)->setChecked(false);
    if(!window.setIblPreset(presetName)) return 2;
    if(!window.setThemeDark(themeName==QStringLiteral("dark"))) return 2;
    {
        auto settings=window.view()->renderWidget()->lighting();
        bool changed=false;
        window.view()->renderWidget()->setProgressiveEnabled(parser.isSet("progressive"));
        if(parser.isSet("probe-hdr")) {
            auto probe=std::make_shared<ReflectionProbe>();
            probe->id=QStringLiteral("demo-room");
            probe->lower={-1,-0.6f,-0.5f};
            probe->upper={1,0.6f,1};
            probe->blendDistance=0.1f;
            QString error;
            probe->map=EnvironmentMap::loadHdr(parser.value("probe-hdr"),&error);
            if(!probe->valid()) { qCritical()<<error; return 2; }
            settings.probe=probe;
            changed=true;
        }
        if(parser.isSet("key-coat")) { settings.keyLightClearcoat=true; changed=true; }
        if(parser.isSet("ltc")) {
            settings.stripLightMode=StripLightMode::Ltc;
            settings.ltcLightCenter=settings.stripLightPosition;
            settings.ltcLightHalfSize=settings.stripLightHalfSize;
            settings.ltcLightRadiance=QVector3D(1,1,1)*settings.stripLightRadiance;
            changed=true;
        }
        if(parser.isSet("pcss")) { settings.shadowMode=ShadowMode::Pcss; changed=true; }
        if(parser.isSet("gtao")) { settings.aoMode=AoMode::Gtao; changed=true; }
        if(debugView!=DebugView::Off) { settings.debugView=debugView; changed=true; }
        if(parser.isSet("legacy-shadow-bias")) { settings.legacyShadowBias=true; changed=true; }
        if(parser.isSet("ao-depth-aware-upsampling")) { settings.aoDepthAwareUpsampling=true; changed=true; }
        if(changed) window.view()->renderWidget()->setLighting(settings);
    }
    if(streaming) {
        const auto input=darkeye::render3d_demo::loadDvdItemsFromJson(parser.value("items"));
        if(!input || input.items.size()!=1000) return 2;
        QSet<QString> files;
        for(const auto &item:input.items) {
            QImageReader reader(item.coverPath);
            if(reader.size()!=QSize(2184,1468)) return 2;
            files.insert(QFileInfo(item.coverPath).canonicalFilePath());
        }
        if(files.size()!=1000) return 2;
        const auto captures=parser.value("stream-captures");
        if(parser.isSet("stream-captures") && (captures.isEmpty() || QFileInfo::exists(captures)
            || !QDir().mkpath(captures))) return 3;
        if(!window.view()->setItems(input.items,false)) return 2;
        return window.streamBenchmark(output,mode,resolutionWidth,resolutionHeight,captures);
    }
    if(parser.isSet("items")) {
        if(!window.loadItems(parser.value("items"))) return 2;
    } else window.setSampleCount(parser.isSet("benchmark")?1000:count);
    window.show();
    if(parser.isSet("dvd-stream-report")) {
        window.streamReport(parser.value("dvd-stream-report"));
        return app.exec();
    }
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
    else if(parser.isSet("p2-report") || parser.isSet("smoke-test") || parser.isSet("screenshot") || parser.isSet("screenshot-closed"))
        window.beginSmoke(parser.value("screenshot"),parser.value("screenshot-closed"),{resolutionWidth,resolutionHeight},parser.value("p2-report"));
    return app.exec();
}
