#include "../../libs/dvd_scene/src/ShelfStreamPlanner.h"
#include "../../libs/dvd_scene/src/SpineTexture.h"
#include <QSemaphore>
#include <QThread>
#include "dvd_scene/DvdSceneWidget.h"
#include "dvd_scene/DvdFrameScheduler.h"
#include "dvd_scene/DvdShelfController.h"
#include "dvd_scene/CoverTextureCache.h"
#include "dvd_scene/DvdModelAsset.h"
#include "render3d/GltfLoader.h"
#include "render3d/Raycaster.h"
#include "ProbeIdleGuard.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGraphicsOpacityEffect>
#include <QJsonDocument>
#include <QImageReader>
#include <QBuffer>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPainter>
#include <QProcess>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QScreen>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <functional>

using namespace darkeye::dvd_scene;
using namespace darkeye::render3d;

namespace {
// Native pointer entry may start an unrelated hover animation on show.
struct SyntheticInputOnly final:QObject {
    bool eventFilter(QObject *,QEvent *event) override {
        return event->spontaneous() && (event->type()==QEvent::MouseMove
            || event->type()==QEvent::Enter || event->type()==QEvent::Leave);
    }
};

// Hold the first queued cache delivery on the stack while the replacement
// finishes. This controls ordering without sleeps or hooks in the decoder.
class DelayedCoverDelivery final : public QObject {
public:
    std::function<void()> beforeDelivery;
    bool eventFilter(QObject *receiver,QEvent *event) override
    {
        if(event->type()==QEvent::MetaCall && qobject_cast<CoverTextureCache *>(receiver)
           && beforeDelivery) {
            auto callback=std::exchange(beforeDelivery,{});
            callback();
        }
        return false;
    }
};

QList<DvdItemViewModel> sampleItems(int count,const QString &cover={})
{
    QList<DvdItemViewModel> items;
    for(int i=0;i<count;++i)
        items.push_back({QString("dvd-%1").arg(i),cover,QString("DVD %1").arg(i),i,false});
    return items;
}
// Store the pixels unrotated and insert an EXIF Orientation=6 APP1 segment.
// QImageWriter::setTransformation would rotate the pixels before writing.
bool saveQuarterTurn(const QImage &raw,const QString &path)
{
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    if(!buffer.open(QIODevice::WriteOnly) || !raw.save(&buffer,"JPEG")) return false;
    jpeg.insert(2,QByteArray::fromHex(
        "ffe1002245786966000049492a0008000000010012010300010000000600000000000000"));
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(jpeg)==jpeg.size();
}

QImage numberedCover(int number,QSize size)
{
    QImage image(size,QImage::Format_RGBA8888);
    image.fill(Qt::red);
    QPainter p(&image);
    p.scale(size.width()/952.,size.height()/640.);
    p.fillRect(476,0,476,640,Qt::blue);
    p.fillRect(450,0,52,640,QColor::fromHsv(number*43%360,200,140));
    p.setPen(Qt::white);
    p.setFont(QFont("Arial",64));
    p.drawText(100,320,QString("B %1").arg(number));
    p.drawText(650,320,QString("F %1").arg(number));
    p.setFont(QFont("Arial",19));
    p.drawText(460,100,QString::number(number));
    p.drawLine(476,16,476,56);
    p.drawLine(476,16,464,32);
    p.drawLine(476,16,488,32);
    for(int x=458;x<494;x+=4) p.drawLine(x,140,x,560);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(10,10,25,25,Qt::transparent);
    return image;
}

QImage printedAtlas()
{
    QImage atlas(1200,800,QImage::Format_RGBA8888);
    atlas.fill(QColor("#102534"));
    QPainter painter(&atlas);
    painter.fillRect(0,545,1200,94,QColor("#197879"));
    painter.fillRect(0,535,1200,5,QColor("#ffbd6e"));
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#ffbd6e"));
    painter.drawEllipse(QPoint(880,345),125,125);
    painter.end();
    return atlas;
}
std::shared_ptr<const ModelAsset> model()
{
    GltfLoader loader;
    return loader.load(QStringLiteral(DARKEYE_DVD_SOURCE_DIR)
        +QStringLiteral("/tests/fixtures/render3d/dvd-case.glb")).asset;
}
}

class DvdSceneTest final:public QObject {
    Q_OBJECT
private slots:
    void mixedCaseSizes()
    {
        QTemporaryDir dir;
        auto items=sampleItems(4);
        const QSize sizes[]={{800,538},{800,501},{793,477},{1280,720}};
        for(int i=0;i<4;++i) {
            items[i].coverPath=dir.filePath(QString::number(i)+".jpg");
            auto image=numberedCover(i,sizes[i]);
            QVERIFY(image.save(items[i].coverPath));
            SpineTexture packed{image};
            packed.pack();
            QVERIFY(packed.valid());
            if(i==1 || i==2) {
                QVERIFY(packed.left()<(i==1?363:336));
                const QString key(64,QChar('a'+i));
                packed.save(dir.path(),key,10000000);
                SpineTexture restored;
                QVERIFY(restored.load(dir.path(),key,600));
                QCOMPARE(restored.image,packed.image);
            }
        }
        DvdShelfController shelf;
        QVERIFY(shelf.setItems(items));
        QCOMPARE(shelf.items()[0].caseSize,CaseSize::Single);
        QCOMPARE(shelf.items()[1].caseSize,CaseSize::Double);
        QCOMPARE(shelf.items()[2].caseSize,CaseSize::Triple);
        QCOMPARE(shelf.items()[3].caseSize,CaseSize::Single);
        QCOMPARE(shelf.offsetAt(1),0.021f);
        QCOMPARE(shelf.offsetAt(2),0.0545f);
        QCOMPARE(shelf.offsetAt(3),0.0815f);
        QCOMPARE(shelf.visibleRange(0.044f,0.001f),std::make_pair(2,1));
        GltfLoader loader;
        const auto model=loadDvdModel(loader);
        QVERIFY(model);
        for(int i:{1,2}) {
            const auto size=shelf.items()[i].caseSize;
            const auto loaded=loadDvdModel(loader,size);
            QVERIFY2(loaded,qPrintable(loaded.error));
            DvdCaseFactory factory(model.asset);
            factory.setVariant(size,loaded.asset);
            Scene scene;
            std::map<QString,DvdCaseInstance> cases;
            const auto id=items[i].stableId;
            auto &box=cases[id];
            box=factory.create(scene,shelf.items()[i],i,{});
            factory.setDetailed(scene,box,true);
            QCOMPARE(box.discCoverPrimitives.size(),1u);
            QCOMPARE(scene.node(box.disc)->parent,box.back);
            QCOMPARE(scene.node(box.discCoverPrimitives.front())->parent,box.disc);
            for(const auto &node:loaded.asset->nodes)
                QVERIFY(node.name=="back" || node.name=="front" || node.name=="spine"
                        || node.name=="disc" || node.name=="DVD_Shelf");
            DvdInteractionController controller(scene,cases);
            controller.setMotionLevel(darkeye::motion::MotionLevel::Off,{},0);
            QVERIFY(controller.select(id,{},0));
            controller.toggleOpen(0);
            QVERIFY(scene.node(box.disc)->visible);
            controller.closeToBack(0);
            QVERIFY(!scene.node(box.disc)->visible);
            QVERIFY(box.backFolded);
        }
    }

    void fc2CoversAlwaysUseSingleCases()
    {
        QTemporaryDir dir;
        auto items=sampleItems(2);
        items[0].coverPath=dir.filePath("FC2-1560667.jpg");
        items[1].coverPath=dir.filePath("fc2-1616189-upscale.jpg");
        QVERIFY(numberedCover(0,{1742,1057}).save(items[0].coverPath));
        QVERIFY(numberedCover(1,{1779,1072}).save(items[1].coverPath));
        DvdShelfController shelf;
        QVERIFY(shelf.setItems(items));
        for(const auto &item:shelf.items()) QCOMPARE(item.caseSize,CaseSize::Single);
        QCOMPARE(shelf.offsetAt(1),DvdShelfController::spacing);
    }

    void mixedShelfPresentation()
    {
        QTemporaryDir dir;
        auto items=sampleItems(3);
        for(int i=0;i<3;++i) {
            items[i].coverPath=dir.filePath(QString::number(i)+".jpg");
            QVERIFY(numberedCover(i,i==2?QSize(793,477):QSize(800,i==1?501:538)).save(items[i].coverPath));
        }
        GltfLoader loader;
        DvdSceneWidget view;
        view.resize(960,500);
        view.setMotionLevel(darkeye::motion::MotionLevel::Off);
        QVERIFY(view.setModel(loadDvdModel(loader).asset));
        QVERIFY(view.setItems(items));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto scene=view.renderWidget()->scene();
        const auto output=qEnvironmentVariable("DARKEYE_DVD_ARTIFACTS");
        QHash<QString,QSizeF> reference;
        for(int i:{0,1,2}) {
            view.scrollToIndex(i);
            QCOMPARE(view.nearestIndex(view.shelfOffset()),i);
            QVERIFY(view.focusItem(items[i].stableId));
            view.toggleOpen();
            QVERIFY(view.isExpanded());
            const auto viewport=view.renderWidget()->size();
            const auto camera=view.renderWidget()->camera();
            int panels=0;
            for(const auto &part:scene->renderItems()) {
                if(part.material->name!="cover") continue;
                const auto name=scene->node(part.node)->name;
                if(name!="dvd-detail-front" && name!="dvd-detail-back") continue;
                ++panels;
                QPointF lo(1e6,1e6),hi(-1e6,-1e6);
                for(const auto &vertex:part.mesh->vertices) {
                    const auto &p=vertex.position;
                    const auto point=camera.project(part.world.map(QVector3D(p[0],p[1],p[2])),viewport);
                    QVERIFY(point);
                    lo.setX(qMin(lo.x(),point->x())); lo.setY(qMin(lo.y(),point->y()));
                    hi.setX(qMax(hi.x(),point->x())); hi.setY(qMax(hi.y(),point->y()));
                }
                const auto size=QRectF(lo,hi).size();
                if(!i) reference.insert(name,size);
                QVERIFY(qAbs(size.width()-reference.value(name).width())<1);
                QVERIFY(qAbs(size.height()-reference.value(name).height())<1);
            }
            QCOMPARE(panels,2);
            QVERIFY(QRectF(QPointF(),viewport).contains(view.selectedCaseRect().value()));
            NodeId disc=0;
            for(const auto &part:scene->renderItems()) {
                if(part.material->name!="disc-cover") continue;
                QVERIFY(!disc);
                disc=scene->node(part.node)->parent;
                QCOMPARE(scene->node(disc)->name,QStringLiteral("disc"));
                QCOMPARE(scene->node(scene->node(disc)->parent)->name,QStringLiteral("back"));
            }
            QVERIFY(disc);
            const auto front=view.selectedFrontRect();
            const auto center=view.selectedDiscCenter();
            QVERIFY(front && center && front->right()<center->x());
            QTRY_COMPARE(view.pendingCovers(),0);
            if(!output.isEmpty()) {
                QVERIFY(QDir().mkpath(output));
                QVERIFY(view.renderWidget()->grabFramebuffer().save(QDir(output).filePath(QString("single-disc-%1.png").arg(i))));
            }
            auto *canvas=view.renderWidget();
            QSignalSpy clicks(&view,&DvdSceneWidget::discClicked);
            const auto point=camera.project(scene->worldMatrix(disc)->map({0,0.04f,0}),viewport);
            QVERIFY(point);
            QTest::mouseClick(canvas,Qt::LeftButton,{},point->toPoint());
            QCOMPARE(clicks.count(),1);
            QCOMPARE(clicks.first().first().toString(),items[i].stableId);
            QVERIFY(view.isFullyExpanded());
            QTest::mouseClick(canvas,Qt::LeftButton,{},front->center().toPoint());
            QVERIFY(!view.isExpanded());
            view.returnToShelf();
        }
    }

    void streamingFixture()
    {
        QTemporaryDir temp;
        QDir dir(qEnvironmentVariable("DARKEYE_STREAM_FIXTURE",temp.path()));
        QVERIFY(dir.mkpath("covers"));
        QJsonArray items;
        for(int i=0;i<80;++i) {
            const auto name=QString("covers/%1.%2").arg(i).arg(i==1?"jpg":"png");
            const auto image=numberedCover(i,i==2?QSize(1143,769):QSize(1523,1024));
            if(i==1) QVERIFY(saveQuarterTurn(image.transformed(QTransform().rotate(-90)),dir.filePath(name)));
            else QVERIFY(image.save(dir.filePath(name)));
            items.append(QJsonObject{{"stableId",QString("dvd-%1").arg(i)},{"displayOrder",i},{"coverPath",name}});
        }
        QFile file(dir.filePath("items.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(QJsonDocument(QJsonObject{{"items",items}}).toJson())>0);
    }

    void packedSpinePreservesChannels()
    {
        for(auto format:{QImage::Format_RGB32,QImage::Format_RGBA8888}) {
            QImage src(751,347,format);
            src.fill(QColor(23,103,211));
            for(int y=0;y<src.height();++y)
                for(int x=340;x<410;++x)
                    src.setPixelColor(x,y,QColor(x%256,y%256,70,(x+y)%256));
            SpineTexture packed{src};
            packed.pack();
            QCOMPARE(packed.image.format(),QImage::Format_RGBA8888);
            QCOMPARE(packed.image.copy(16,0,packed.right()-packed.left(),src.height()),
                     src.copy(packed.left(),0,packed.right()-packed.left(),src.height())
                        .convertToFormat(QImage::Format_RGBA8888));
            QCOMPARE(packed.image.pixelColor(0,20),src.pixelColor(0,20));
            QCOMPARE(packed.image.pixelColor(packed.packed()-1,30),src.pixelColor(750,30));
        }
    }

    void idleSpinesMatchForegroundKeys()
    {
        QTemporaryDir dir;
        const auto path=dir.filePath("alternate.png");
        QVERIFY(numberedCover(4,{1523,1024}).save(path));
        {
            CoverTextureCache cache;
            cache.setDiskCache(dir.path());
            QVERIFY(cache.prewarmSpines({},path,true));
            QCOMPARE(cache.pendingCount(),0);
        } // joins the single writer even during shutdown
        QCOMPARE(QDir(dir.path()).entryList({"*.rgba"},QDir::Files).size(),2);
        CoverTextureCache cache;
        cache.setDiskCache(dir.path());
        for(int height:{256,512}) {
            cache.beginBatch();
            auto req=cache.demand({},path,height,CoverTextureCache::Kind::Spine,1,true,0);
            cache.endBatch();
            QTRY_COMPARE(cache.pendingCount(),0);
            QVERIFY(cache.find(req.key));
            QCOMPARE(cache.find(req.key)->image.height(),height);
        }
        QCOMPARE(cache.statistics().diskHits,2);
        QCOMPARE(cache.statistics().decodes,0);
        cache.invalidate(path);
        cache.beginBatch();
        cache.demand({},path,256,CoverTextureCache::Kind::Spine,1,true,0);
        cache.endBatch();
        QTRY_COMPARE(cache.pendingCount(),0);
        QCOMPARE(cache.statistics().decodes,1);
    }

    void shelfCoalescesAndFlushesDrag()
    {
        QTemporaryDir dir;
        GltfLoader loader;
        DvdSceneWidget view;
        view.configureShelfStreaming(dir.path(),darkeye::motion::MotionLevel::Full);
        view.setFixedSize(800,480);
        QVERIFY(view.setModel(loadDvdModel(loader).asset));
        QVERIFY(view.setItems(sampleItems(300),false));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.scrollToIndex(80);
        auto *canvas=view.renderWidget();
        const float start=view.shelfOffset();
        const float expected=start+160*DvdShelfController::spacing/view.pixelsPerSlot();
        auto send=[&](QEvent::Type type,int x) {
            QPointF p(x,200);
            QMouseEvent event(type,p,canvas->mapToGlobal(p),type==QEvent::MouseMove ? Qt::NoButton : Qt::MiddleButton,
                type==QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MiddleButton,Qt::NoModifier);
            QApplication::sendEvent(canvas,&event);
        };
        send(QEvent::MouseButtonPress,600);
        const auto before=view.coverStatistics();
        for(int x=590;x>=440;x-=10) send(QEvent::MouseMove,x);
        send(QEvent::MouseButtonRelease,440);
        const auto after=view.coverStatistics();
        QCOMPARE(after.dragEvents-before.dragEvents,16);
        QVERIFY(after.plans-before.plans<16);
        QVERIFY(std::abs(view.shelfOffset()-expected)<0.0001f);
        view.scrollToIndex(150);
        QTest::qWait(180);
        QVERIFY(std::abs(view.shelfOffset()-150*DvdShelfController::spacing)<0.0001f);
        QVERIFY(canvas->fixedColorBufferSize().isEmpty());
    }

    void spineDiskBudgetAndDpr()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile old(dir.filePath("dvd-spines-v1.png"));
        QVERIFY(old.open(QIODevice::WriteOnly));
        QCOMPARE(old.write("2D"),2);
        old.close();
        const auto path=dir.filePath("cover.png");
        QVERIFY(numberedCover(4,{1523,1024}).save(path));
        {
            CoverTextureCache cache;
            cache.setDiskCache(dir.path(),500000);
            const auto low=cache.requestSpine(path,512);
            QTRY_COMPARE(cache.pendingCount(),0);
            const auto high=cache.requestSpine(path,768);
            QTRY_COMPARE(cache.pendingCount(),0);
            QVERIFY(low.key!=high.key);
            QCOMPARE(cache.find(high.key)->image.height(),768);
            QCOMPARE(cache.requestSpine(path,512).texture->image.height(),512);
            QCOMPARE(cache.statistics().decodes,2);
        }
        QCOMPARE(QDir(dir.path()).entryList({"*.rgba"},QDir::Files).size(),1);
        QCOMPARE(old.size(),2);
        QVERIFY(numberedCover(5,{32,24}).save(path));
        CoverTextureCache small;
        small.setDiskCache(dir.path());
        const auto full=small.requestSpine(path,512);
        QTRY_COMPARE(small.pendingCount(),0);
        QCOMPARE(small.find(full.key)->image.size(),QSize(32,24));
        QCOMPARE(small.find(full.key)->bandStart,0.f);
    }

    void spineDiskBudgetAcrossBatches()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path=dir.filePath("cover.png");
        QVERIFY(numberedCover(4,{952,640}).save(path));
        for(int i=0;i<40;++i) {
            QFile entry(dir.filePath(QString("dvd3d-v1-%1.rgba").arg(i,64,16,QChar('0'))));
            QVERIFY(entry.open(QIODevice::WriteOnly));
            QCOMPARE(entry.write("old"),3);
        }
        QFile unrelated(dir.filePath("dvd3d-v1-preview.rgba"));
        QVERIFY(unrelated.open(QIODevice::WriteOnly));
        QCOMPARE(unrelated.write("keep"),4);
        unrelated.close();
        {
            CoverTextureCache cache;
            cache.setDiskCache(dir.path(),1);
            auto request=cache.requestSpine(path,640);
            QTRY_COMPARE(cache.pendingCount(),0);
            QCOMPARE(cache.find(request.key)->image.size(),QSize(110,640));
        }
        QCOMPARE(QDir(dir.path()).entryList({"*.rgba"},QDir::Files),QStringList{"dvd3d-v1-preview.rgba"});
    }

    void packedColumns()
    {
        QTemporaryDir dir;
        CoverTextureCache cache;
        for(int height:{256,512,640,768,1024,1468}) {
            const int w=qRound(height*2184./1468);
            const auto image=numberedCover(height,{w,height});
            const auto path=dir.filePath(QString::number(height)+".png");
            QVERIFY(image.save(path));
            const auto key=cache.requestSpine(path,height).key;
            QTRY_COMPARE(cache.pendingCount(),0);
            const auto texture=cache.find(key);
            QVERIFY(texture);
            const int x0=w*46/100, x1=(w*54+99)/100, width=x1-x0+32;
            QCOMPARE(texture->image.size(),QSize(width,height));
            QCOMPARE(texture->image.copy(16,0,x1-x0,height),image.copy(x0,0,x1-x0,height));
            QCOMPARE(texture->wrapU,TextureData::Wrap::ClampToEdge);
            QVERIFY(texture->preserveSourceResolution);
            if(height==640) {
                QCOMPARE(x0,437); QCOMPARE(x1,515);
                QCOMPARE(image.sizeInBytes(),2437120);
                QCOMPARE(texture->image.sizeInBytes(),281600);
            }
            if(height==768) QCOMPARE(width,125);
            if(height>=512) QVERIFY(width*100<=w*15);
            const float a=texture->bandStart,b=texture->bandEnd,s=16.f/width;
            for(int x=0;x<w;++x) {
                const float u=(x+.5f)/w;
                const float mapped=u<a?s*u/a:u>b?1-s+(u-b)*s/(1-b):s+(u-a)*(1-2*s)/(b-a);
                const float original=mapped<s?mapped*a/s:mapped>1-s?b+(mapped-1+s)*(1-b)/s:
                    a+(mapped-s)*(b-a)/(1-2*s);
                QVERIFY(std::abs(original-u)*w<.01f);
            }
        }
    }

    void spineCacheRoundTrip()
    {
        QTemporaryDir dir;
        const auto path=dir.filePath("source.png"), alt=dir.filePath("turned.jpg");
        const auto image=numberedCover(7,{1143,769});
        QVERIFY(image.save(path));
        QString key;
        QImage packed;
        {
            CoverTextureCache cold;
            cold.setDiskCache(dir.path());
            key=cold.requestSpine(path,640,alt).key;
            QCOMPARE(cold.requestSpine(path,640).key,key);
            QTRY_COMPARE(cold.pendingCount(),0);
            QCOMPARE(cold.statistics().decodes,1);
            packed=cold.find(key)->image;
        }
        {
            CoverTextureCache hot;
            hot.setDiskCache(dir.path());
            QCOMPARE(hot.requestSpine(path,640).key,key);
            QTRY_COMPARE(hot.pendingCount(),0);
            QCOMPARE(hot.statistics().diskHits,1);
            QCOMPARE(hot.statistics().decodes,0);
            QCOMPARE(hot.find(key)->image,packed);
        }
        QFile broken(dir.filePath("dvd3d-v1-"+key+".rgba"));
        QVERIFY(broken.resize(30));
        CoverTextureCache cache;
        cache.setDiskCache(dir.path());
        cache.requestSpine(path,640);
        QTRY_COMPARE(cache.pendingCount(),0);
        QCOMPARE(cache.statistics().decodes,1);
        QCOMPARE(cache.find(key)->image,packed);
        QVERIFY(broken.size()>30);
        cache.invalidate(path);
        QVERIFY(cache.requestSpine(path,640).key!=key);
        QVERIFY(saveQuarterTurn(image,alt));
        QCOMPARE(QImageReader(alt).transformation(),QImageIOHandler::TransformationRotate90);
        const auto rotated=cache.requestSpine(path,640,alt);
        const auto full=cache.requestShelf(alt,640);
        QTRY_COMPARE(cache.pendingCount(),0);
        QCOMPARE(cache.find(rotated.key)->source,alt);
        const auto upright=cache.find(full.key)->image;
        QCOMPARE(upright.height(),640);
        QVERIFY(upright.width()<640);
        const int x=upright.width()*46/100;
        QCOMPARE(cache.find(rotated.key)->image.copy(16,0,upright.width()-2*x,640),
                 upright.copy(x,0,upright.width()-2*x,640));
        CoverTextureCache blocked;
        blocked.setDiskCache(path);
        const auto failedWrite=blocked.requestSpine(path,640);
        QTRY_COMPARE(blocked.pendingCount(),0);
        QCOMPARE(blocked.find(failedWrite.key)->image,packed);
    }

    void discOpticsOnlyChangeUnderside()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY(loaded);
        auto model=*loaded.asset;
        QVERIFY(applyDiscOptics(model));
        int changed=0;
        for(size_t i=0;i<model.nodes.size();++i) {
            const auto &node=model.nodes[i];
            for(size_t j=0;j<node.primitives.size();++j) {
                const auto &part=node.primitives[j];
                const auto &original=loaded.asset->nodes[i].primitives[j];
                QCOMPARE(part.mesh,original.mesh);
                if(part.material==original.material) continue;
                QCOMPARE(node.name,QString("disc"));
                QCOMPARE(part.material->name,QString("rainbow"));
                QCOMPARE(original.material->discDiffraction,0.f);
                QCOMPARE(part.material->discDiffraction,1.f);
                ++changed;
            }
        }
        QCOMPARE(changed,1);
    }

    void detailedDiscTurntable()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY(loaded);
        auto model=*loaded.asset;
        QVERIFY(applyDiscOptics(model));
        auto scene=std::make_shared<Scene>();
        const auto root=scene->createNode();
        for(const auto &node:model.nodes) {
            if(node.name!="disc") continue;
            for(const auto &part:node.primitives)
                scene->setMesh(scene->createNode(root),part.mesh,part.material);
        }
        RhiSceneWidget view;
        view.setScene(scene);
        view.resize(300,300);
        view.setFixedColorBufferSize(480,480);
        Camera camera;
        camera.distance=0.18f;
        view.setCamera(camera);
        LightingSettings lighting;
        lighting.keyLightDirection={0.25f,0.1f,1};
        lighting.keyLightIntensity=1;
        lighting.toneMapping=true;
        view.setLighting(lighting);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto output=qEnvironmentVariable("DARKEYE_LIGHTING_PROBE");
        if(!output.isEmpty()) QVERIFY(QDir().mkpath(output));
        QImage first;
        // The detailed GLB has the printed face at +X and underside at -X.
        for(int degrees=0;degrees<=360;degrees+=30) {
            Transform pose;
            pose.rotation=QQuaternion::fromAxisAndAngle(0,1,0,float((90+degrees)%360));
            scene->setTransform(root,pose);
            const auto image=view.grabFramebuffer();
            QVERIFY(!image.isNull());
            if(degrees==0) {
                first=image;
                QVERIFY(image.pixelColor(150,240)!=image.pixelColor(0,0));
            }
            if(degrees==180) QVERIFY(image!=first);
            if(degrees==360) {
                QCOMPARE(image,first);
                break;
            }
            if(!output.isEmpty())
                QVERIFY(image.save(QDir(output).filePath(QString("disc-%1.png").arg(degrees,3,10,QChar('0')))));
        }
        QVERIFY(view.lastError().isEmpty());
    }

    void clearSleeveTracksCoverAcrossLods()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        Scene scene;
        DvdCaseFactory factory(loaded.asset);
        auto box=factory.create(scene,sampleItems(1).first(),0,{});
        QCOMPARE(box.primitives.size(),4u);
        QCOMPARE(box.coverPrimitives.size(),1u);
        std::map<QString,MaterialHandle> exterior;
        for(const auto id:box.primitives) {
            const auto mat=scene.node(id)->material;
            exterior.emplace(mat->name,mat);
        }
        QVERIFY(exterior.contains("trans") && exterior.contains("Clear sleeve") && exterior.contains("Heat weld"));
        const auto shelf=scene.node(box.coverPrimitives.front())->material;
        QCOMPARE(shelf->alphaMode,Material::AlphaMode::Opaque);
        QVERIFY(shelf->clearcoat>0 && shelf->clearcoatRoughness<0.2f);
        QVERIFY(shelf->clearcoatWrinkleHeight>0);
        factory.setDetailed(scene,box,true);
        QCOMPARE(box.coverPrimitives.size(),3u);
        for(const auto id:box.coverPrimitives) {
            const auto surface=scene.node(id)->material;
            QCOMPARE(surface->clearcoat,shelf->clearcoat);
            QCOMPARE(surface->clearcoatRoughness,shelf->clearcoatRoughness);
            QCOMPARE(surface->clearcoatWrinkleHeight,shelf->clearcoatWrinkleHeight);
        }
        int sleeves=0, seams=0, shellPanels=0;
        for(const auto id:box.primitives) {
            const auto mat=scene.node(id)->material;
            if(mat->name!="cover" && exterior.contains(mat->name))
                QCOMPARE(mat,exterior.at(mat->name));
            QVERIFY(mat->name!="Tray liner");
            if(mat->name=="trans") {
                ++shellPanels;
            } else if(mat->name=="Clear sleeve") {
                ++sleeves;
                QCOMPARE(mat->alphaMode,Material::AlphaMode::Blend);
                QVERIFY(mat->baseColor.w()>0 && mat->baseColor.w()<0.03f);
            } else if(mat->name=="Heat weld") {
                ++seams;
                QVERIFY(mat->baseColor.w()>0.03f && mat->baseColor.w()<0.2f);
            }
        }
        QCOMPARE(sleeves,3);
        QCOMPARE(seams,3);
        QCOMPARE(shellPanels,3);
    }

    void closedExteriorMatchesAtSamePose()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        auto scene=std::make_shared<Scene>();
        auto texture=std::make_shared<TextureData>();
        texture->image=printedAtlas();
        DvdCaseFactory factory(loaded.asset);
        auto box=factory.create(*scene,sampleItems(1).first(),0,texture);
        Transform pose;
        pose.rotation=QQuaternion::fromAxisAndAngle(0,1,0,-78);
        pose.translation=-pose.rotation.rotatedVector({0,0.095f,-0.0675f});
        scene->setTransform(box.root,pose);
        RhiSceneWidget canvas;
        canvas.resize(480,540);
        canvas.setScene(scene);
        Camera camera;
        camera.distance=0.27f;
        QVERIFY(canvas.setCamera(camera));
        auto lights=canvas.lighting();
        lights.stripLightPosition={0.25f,0.05f,0.36f};
        lights.stripLightHalfSize={0.02f,0.16f};
        lights.stripLightRadiance=2.6f;
        canvas.setLighting(lights);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));
        const auto shelf=canvas.grabFramebuffer();
        factory.setDetailed(*scene,box,true);
        const auto detail=canvas.grabFramebuffer();
        QVERIFY(!shelf.isNull());
        QCOMPARE(shelf.size(),detail.size());
        const auto artifacts=qEnvironmentVariable("DARKEYE_DVD_ARTIFACTS");
        if(!artifacts.isEmpty()) {
            QVERIFY(QDir().mkpath(artifacts));
            QVERIFY(shelf.save(QDir(artifacts).filePath("exterior-shelf.png")));
            QVERIFY(detail.save(QDir(artifacts).filePath("exterior-detail.png")));
        }
        // Allow small rasterization differences around the folded edges.
        qint64 difference=0;
        for(int y=0;y<shelf.height();++y) for(int x=0;x<shelf.width();++x) {
            const auto a=shelf.pixel(x,y), b=detail.pixel(x,y);
            difference+=std::abs(qRed(a)-qRed(b))+std::abs(qGreen(a)-qGreen(b))+std::abs(qBlue(a)-qBlue(b));
        }
        QVERIFY(difference<3LL*shelf.width()*shelf.height());
    }

    void interiorDetailsFollowFocusedCase()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        DvdSceneWidget view;
        view.resize(960,500);
        QVERIFY(view.setModel(loaded.asset));
        QVERIFY(view.setItems(sampleItems(2)));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto scene=view.renderWidget()->scene();
        const auto backgroundColor=[&]() -> QVector4D {
            for(const auto &item:scene->renderItems()) {
                const auto *node=scene->node(item.node);
                if(node->material->name=="cover" && scene->node(node->parent)->name=="dvd-1")
                    return node->material->baseColor;
            }
            return {};
        };
        const auto originalColor=backgroundColor();
        QVERIFY(originalColor.w()>0);
        const auto detailedHinges=[&] {
            QSet<QString> names;
            for(const auto &item:scene->renderItems()) {
                const auto *node=scene->node(item.node);
                if(!node->name.startsWith(QStringLiteral("dvd-detail-"))) continue;
                const auto *hinge=scene->node(node->parent);
                while(hinge && hinge->parent) hinge=scene->node(hinge->parent);
                if(hinge) names.insert(hinge->name+QLatin1Char('/')+node->name);
            }
            return names;
        };
        QCOMPARE(scene->renderItems().size(),8u);
        QVERIFY(detailedHinges().isEmpty());
        QVERIFY(view.focusItem(QStringLiteral("dvd-0")));
        const QSet<QString> expected={"dvd-0/dvd-detail-back","dvd-0/dvd-detail-spine","dvd-0/dvd-detail-front"};
        QCOMPARE(detailedHinges(),expected);
        QTRY_COMPARE(view.state(),DvdInteractionController::State::Focused);
        QCOMPARE(backgroundColor(),originalColor);
        QVERIFY(view.canExpand());
        view.toggleOpen();
        QTRY_VERIFY(view.isFullyExpanded());
        QCOMPARE(backgroundColor(),originalColor);
        view.returnToShelf();
        QTRY_VERIFY(view.selectedId().isEmpty());
        QVERIFY(detailedHinges().isEmpty());
        QCOMPARE(scene->renderItems().size(),8u);
    }

    void localVideoSparkleTracksAvailability()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        Scene scene;
        DvdCaseFactory factory(loaded.asset);
        auto item=sampleItems(1).first();
        auto instance=factory.create(scene,item,0,{});
        QVERIFY(!instance.coverPrimitives.empty());
        QVERIFY(!instance.spineCoverPrimitives.empty());
        const auto part=instance.spineCoverPrimitives.front();
        factory.updateSparkle(scene,instance);
        QCOMPARE(scene.node(part)->material->sparkle.z(),0.0f);
        instance.hasLocalVideo=true;
        factory.updateSparkle(scene,instance);
        const auto first=scene.node(part)->material;
        QCOMPARE(first->sparkle.z(),1.0f);
        for(const auto id:instance.coverPrimitives) {
            const auto *node=scene.node(id);
            if(id!=part) QCOMPARE(node->material->sparkle.z(),0.0f);
        }
        factory.updateSparkle(scene,instance);
        QCOMPARE(scene.node(part)->material.get(),first.get());
        auto cover=std::make_shared<TextureData>();
        factory.setCover(scene,instance,cover);
        QCOMPARE(scene.node(part)->material->sparkle.z(),1.0f);
        instance.hasLocalVideo=false;
        factory.updateSparkle(scene,instance);
        QCOMPARE(scene.node(part)->material->sparkle.z(),0.0f);
        QCOMPARE(scene.node(part)->material->baseColorTexture.get(),cover.get());
    }

    void sparkleFramesLeaveExpandedPresentationClean()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        DvdSceneWidget view;
        view.resize(QSize(1000,500).boundedTo(view.screen()->availableGeometry().size()-QSize(80,80)));
        auto items=sampleItems(1);
        items.first().hasLocalVideo=true;
        QVERIFY(view.setModel(loaded.asset));
        QVERIFY(view.setItems(items));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(view.focusItem("dvd-0"));
        QTRY_COMPARE(view.state(),DvdInteractionController::State::Focused);
        view.toggleOpen();
        QTRY_VERIFY(view.isFullyExpanded());

        const auto bounds=view.selectedFrontRect();
        QVERIFY(bounds);
        auto *canvas=view.renderWidget();
        const auto revision=canvas->scene()->revision();
        const auto frames=canvas->statistics().submittedFrames;
        QSignalSpy presentations(&view,&DvdSceneWidget::presentationChanged);
        QTRY_VERIFY(canvas->statistics().submittedFrames>=frames+5);
        QCOMPARE(presentations.count(),0);
        QCOMPARE(canvas->scene()->revision(),revision);
        QVERIFY(view.selectedFrontRect()==bounds);

        view.resize(view.width(),view.height()-30);
        QVERIFY(presentations.count()>0);
        const auto resized=view.selectedFrontRect();
        QVERIFY(resized);
        QVERIFY(resized!=bounds);
    }

    void idleSparkleFreezesInReducedAndOffModes()
    {
        using namespace darkeye::motion;
        Motion::setLevel(MotionLevel::Full);
        const auto restore=qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        DvdSceneWidget view;
        // Keep desktop resize and activation paints out of the idle interval.
        view.setWindowFlag(Qt::FramelessWindowHint);
        view.setAttribute(Qt::WA_ShowWithoutActivating);
        view.setFixedSize(QSize(1000,500).boundedTo(view.screen()->availableGeometry().size()-QSize(80,80)));
        auto items=sampleItems(2);
        items.first().hasLocalVideo=true;
        view.setMotionLevel(MotionLevel::Reduced);
        QVERIFY(view.setModel(loaded.asset));
        QVERIFY(view.setItems(items));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *canvas=view.renderWidget();
        QTRY_VERIFY(canvas->statistics().submittedFrames>0);
        QTRY_COMPARE_WITH_TIMEOUT(view.pendingCovers(),0,5000);
        QTest::qWait(120);
        const auto sparkleFrozen=[&] {
            for(const auto &part:canvas->scene()->renderItems()) {
                const auto *node=canvas->scene()->node(part.node);
                if(!node || !node->material) continue;
                auto ancestor=node;
                while(ancestor && !ancestor->name.startsWith(QStringLiteral("dvd-")))
                    ancestor=canvas->scene()->node(ancestor->parent);
                if(ancestor && ancestor->name==QStringLiteral("dvd-0")
                    && node->material->sparkle.z()>0.5f)
                    return node->material->sparkle.w()>0.5f;
            }
            return false;
        };
        QVERIFY(sparkleFrozen());
        const auto waitQuiet=[&](int quietMs=800,int timeoutMs=4000) {
            QElapsedTimer total,quiet;
            total.start(); quiet.start();
            auto last=canvas->statistics().submittedFrames;
            while(total.elapsed()<timeoutMs) {
                QTest::qWait(10);
                const auto current=canvas->statistics().submittedFrames;
                if(current!=last) { last=current; quiet.restart(); }
                else if(quiet.elapsed()>=quietMs) return true;
            }
            return false;
        };
        QVERIFY(waitQuiet());
        const auto reducedFrames=canvas->statistics().submittedFrames;
        const auto reducedSize=canvas->statistics().pixelSize;
        QVERIFY(!reducedSize.isEmpty());
        QTest::qWait(300);
        QCOMPARE(canvas->statistics().submittedFrames,reducedFrames);
        QCOMPARE(canvas->statistics().pixelSize,reducedSize);

        view.setMotionLevel(MotionLevel::Off);
        QTRY_VERIFY(canvas->statistics().submittedFrames>reducedFrames);
        QVERIFY(waitQuiet());
        QVERIFY(sparkleFrozen());
        const auto offFrames=canvas->statistics().submittedFrames;
        const auto offSize=canvas->statistics().pixelSize;
        QTest::qWait(300);
        QCOMPARE(canvas->statistics().submittedFrames,offFrames);
        QCOMPARE(canvas->statistics().pixelSize,offSize);

        // Full keeps the existing active local-video decoration contract, and
        // switching away from it stops the idle frame stream again.
        view.setMotionLevel(MotionLevel::Full);
        QTRY_VERIFY(canvas->statistics().submittedFrames>=offFrames+5);
        auto enabled=false;
        for(const auto &part:canvas->scene()->renderItems()) {
            const auto *node=canvas->scene()->node(part.node);
            if(node && node->material && node->material->sparkle.z()>0.5f) {
                enabled=true;
                QVERIFY(node->material->sparkle.w()<0.5f);
            }
        }
        QVERIFY(enabled);
        view.setMotionLevel(MotionLevel::Reduced);
        QVERIFY(waitQuiet());
        const auto frozenFrames=canvas->statistics().submittedFrames;
        QTest::qWait(250);
        QCOMPARE(canvas->statistics().submittedFrames,frozenFrames);
    }

    void progressiveHonorsMotionAndVisibility()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        DvdSceneWidget view;
        view.resize(640,400);
        auto *canvas=view.renderWidget();
        SyntheticInputOnly input;
        canvas->installEventFilter(&input);
        canvas->setFixedColorBufferSize({640,400});
        canvas->setProgressiveEnabled(true);
        auto items=sampleItems(2);
        items.first().hasLocalVideo=true;
        view.setMotionLevel(darkeye::motion::MotionLevel::Reduced);
        QVERIFY(view.setModel(loaded.asset));
        QVERIFY(view.setItems(items));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_COMPARE(canvas->statistics().accumulationSamples,8);
        view.setMotionLevel(darkeye::motion::MotionLevel::Full);
        const auto before=canvas->statistics().submittedFrames;
        QTRY_VERIFY(canvas->statistics().submittedFrames>before+10);
        QCOMPARE(canvas->statistics().accumulationSamples,0);
        view.setMotionLevel(darkeye::motion::MotionLevel::Off);
        QTRY_COMPARE(canvas->statistics().accumulationSamples,8);
        view.hide();
        QCOMPARE(canvas->statistics().historyBytes,0);
        view.show();
        QTRY_COMPARE(canvas->statistics().accumulationSamples,8);
    }

    void hoverDeadlinePreemptedByContinuousMotion()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        DvdSceneWidget view;
        SyntheticInputOnly input;
        view.renderWidget()->installEventFilter(&input);
        view.resize(900,560);
        QVERIFY(view.setModel(loaded.asset));
        QVERIFY(view.setItems(sampleItems(40)));
        view.resize(view.size().boundedTo(view.screen()->availableGeometry().size()-QSize(80,80)));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_VERIFY(view.renderWidget()->statistics().submittedFrames>0);
        QTest::qWait(120);
        view.setShelfOffset(12*DvdShelfController::spacing,true);
        // Discard native pointer entry and allow the offset transition to finish
        // before testing the isolated hover deadline.
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(view.renderWidget(),&leave);
        QTRY_COMPARE(view.property("dvdWakeKind").toInt(),0);
        QCOMPARE(view.property("dvdWakeDelayMs").toInt(),-1);
        auto scene=view.renderWidget()->scene();
        QPointF point;
        for(const auto &part:scene->renderItems()) {
            const auto *node=scene->node(part.node);
            const auto *parent=node?scene->node(node->parent):nullptr;
            if(!parent || node->name!="DVD_Shelf") continue;
            auto ancestor=parent;
            while(ancestor && !ancestor->name.startsWith("dvd-")) ancestor=scene->node(ancestor->parent);
            if(!ancestor) continue;
            QVector3D center;
            for(const auto &v:part.mesh->vertices) center+=QVector3D(v.position[0],v.position[1],v.position[2]);
            center/=float(part.mesh->vertices.size());
            const auto projected=view.renderWidget()->camera().project(part.world.map(center),view.renderWidget()->size());
            if(!projected) continue;
            const QPoint p=projected->toPoint();
            if(view.renderWidget()->rect().contains(p)) { point=*projected; break; }
        }
        QVERIFY(!point.isNull());
        auto *canvas=view.renderWidget();
        QMouseEvent move(QEvent::MouseMove,point,canvas->mapToGlobal(point),
                         Qt::NoButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(canvas,&move);
        // The 80ms single hover deadline is armed as the only pending wake.
        QTRY_COMPARE_WITH_TIMEOUT(view.property("dvdWakeKind").toInt(),3,1000);
        QVERIFY(view.property("dvdWakeDelayMs").toInt()>0);

        QSignalSpy frames(canvas,SIGNAL(frameSubmitted()));
        QWheelEvent wheel(point,canvas->mapToGlobal(point),{},QPoint(0,120),
                          Qt::NoButton,Qt::NoModifier,Qt::ScrollUpdate,false);
        QApplication::sendEvent(canvas,&wheel);
        // Scrolling upgrades the pending hover wake to the first continuous
        // frame immediately instead of waiting for the hover deadline.
        QCOMPARE(view.property("dvdWakeKind").toInt(),1);
        QCOMPARE(view.property("dvdWakeDelayMs").toInt(),0);
        QTRY_VERIFY_WITH_TIMEOUT(!frames.isEmpty(),1000);
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(view.shelfOffset()-view.shelfTargetOffset())<1e-5f,2000);
    }

    void modifiedScrollEndResumesProgressive()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        DvdSceneWidget view;
        // Keep desktop resize and activation paints out of the idle interval.
        view.setWindowFlag(Qt::FramelessWindowHint);
        view.setAttribute(Qt::WA_ShowWithoutActivating);
        view.setFixedSize(640,480);
        view.setMotionLevel(darkeye::motion::MotionLevel::Off);
        QVERIFY(view.setModel(loaded.asset));
        QVERIFY(view.setItems(sampleItems(10)));
        auto *canvas=view.renderWidget();
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto wheel=[&](Qt::ScrollPhase phase,Qt::KeyboardModifiers mods=Qt::NoModifier) {
            QWheelEvent event({1,1},canvas->mapToGlobal(QPoint(1,1)),{},{},
                              Qt::NoButton,mods,phase,false);
            QApplication::sendEvent(canvas,&event);
        };
        canvas->setFixedColorBufferSize({640,480});
        canvas->setProgressiveEnabled(true);
        QTRY_COMPARE(canvas->statistics().accumulationSamples,8);
        const auto offset=view.shelfOffset();
        const auto selected=view.selectedId();
        for(auto mods:{Qt::ControlModifier,Qt::NoModifier}) {
            wheel(Qt::ScrollBegin);
            if(mods==Qt::NoModifier) wheel(Qt::ScrollMomentum);
            QTest::qWait(300);
            QCOMPARE(canvas->statistics().accumulationSamples,0);
            wheel(Qt::ScrollEnd,mods);
            QTRY_COMPARE(canvas->statistics().accumulationSamples,8);
            QCOMPARE(view.shelfOffset(),offset);
            QCOMPARE(view.selectedId(),selected);
        }
        const auto frames=canvas->statistics().submittedFrames;
        QTest::qWait(2000);
        QCOMPARE(canvas->statistics().submittedFrames,frames);
    }

    void wheelRefreshesHoverWithoutMouseMovement()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        DvdSceneWidget view;
        view.resize(900,650);
        struct SyntheticHoverOnly final:QObject {
            bool synthetic=false;
            bool eventFilter(QObject *,QEvent *event) override {
                return !synthetic && (event->type()==QEvent::MouseMove
                    || event->type()==QEvent::Enter || event->type()==QEvent::Leave);
            }
        } input;
        view.renderWidget()->installEventFilter(&input);
        QVERIFY(view.setModel(loaded.asset));
        QVERIFY(view.setItems(sampleItems(80)));
        // Keep the requested viewport inside the native desktop so Cocoa
        // cannot resize it after the picking coordinates have been calculated.
        view.resize(view.size().boundedTo(view.screen()->availableGeometry().size()-QSize(80,80)));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.setShelfOffset(25*DvdShelfController::spacing,true);
        auto scene=view.renderWidget()->scene();
        QPointF point;
        NodeId originalRoot=0;
        for(const auto &part:scene->renderItems()) {
            const auto *node=scene->node(part.node);
            const auto *parent=node?scene->node(node->parent):nullptr;
            if(!parent || node->name!="DVD_Shelf") continue;
            auto ancestor=parent;
            while(ancestor && ancestor->name!="dvd-25") ancestor=scene->node(ancestor->parent);
            if(!ancestor) continue;
            originalRoot=ancestor->id;
            QVector3D center;
            for(const auto &v:part.mesh->vertices) center+=QVector3D(v.position[0],v.position[1],v.position[2]);
            center/=float(part.mesh->vertices.size());
            const auto projected=view.renderWidget()->camera().project(part.world.map(center),view.renderWidget()->size());
            QVERIFY(projected); point=*projected; break;
        }
        QVERIFY(originalRoot);
        // Send only wheel events: there is no mouse move before or during scroll.
        const auto wheel=[&](Qt::ScrollPhase phase=Qt::NoScrollPhase,int amount=120) {
            QWheelEvent event(point,view.renderWidget()->mapToGlobal(point.toPoint()),{},QPoint(0,amount),
                Qt::NoButton,Qt::NoModifier,phase,false);
            QApplication::sendEvent(view.renderWidget(),&event);
        };
        wheel(Qt::ScrollBegin);
        QTRY_VERIFY(std::abs(view.shelfOffset()-view.shelfTargetOffset())<1e-5f);
        const auto localHome=[&](const QString &id) {
            return DvdCaseFactory::shelfTransform(id.mid(4).toInt(),id).translation
                -QVector3D(view.shelfOffset(),0,0);
        };
        QTest::qWait(250);
        for(const auto &part:scene->renderItems()) {
            auto root=scene->node(part.node);
            while(root && !root->name.startsWith("dvd-")) root=scene->node(root->parent);
            if(root) QCOMPARE(root->transform.translation,localHome(root->name));
        }
        // Hover uses the resting pose, so capture the target before it moves.
        const auto ray=view.renderWidget()->camera().ray(point,view.renderWidget()->size());
        QVERIFY(ray);
        const auto hit=raycast(*scene,*ray);
        QVERIFY(hit);
        auto root=scene->node(hit->node);
        while(root && !root->name.startsWith("dvd-")) root=scene->node(root->parent);
        QVERIFY(root && root->id!=originalRoot);
        const auto hoveredRoot=root->id;
        const auto pulled=localHome(root->name)+QVector3D(0,0,0.015f);
        wheel(Qt::ScrollEnd,0);
        QTRY_VERIFY_WITH_TIMEOUT((scene->node(hoveredRoot)->transform.translation-pulled).length()<1e-5f,3000);
        QCOMPARE(scene->node(originalRoot)->transform.translation,localHome("dvd-25"));
        QCOMPARE(view.renderWidget()->cursor().shape(),Qt::ArrowCursor);
        wheel();
        QEvent leave(QEvent::Leave);
        input.synthetic=true; QApplication::sendEvent(view.renderWidget(),&leave); input.synthetic=false;
        QTRY_VERIFY(std::abs(view.shelfOffset()-view.shelfTargetOffset())<1e-5f);
        QTest::qWait(300);
        for(const auto &part:scene->renderItems()) {
            auto ancestor=scene->node(part.node);
            while(ancestor && !ancestor->name.startsWith("dvd-")) ancestor=scene->node(ancestor->parent);
            if(ancestor) QCOMPARE(ancestor->transform.translation,
                localHome(ancestor->name));
        }
        QCOMPARE(view.renderWidget()->cursor().shape(),Qt::ArrowCursor);
    }

    void narrowPaneBlocksExpansionAndCentersCover()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        DvdSceneWidget view;
        view.resize(1200,600);
        QVERIFY(view.setModel(loaded.asset));
        QVERIFY(view.setItems(sampleItems(1)));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(view.focusItem("dvd-0"));
        QTRY_COMPARE(view.state(),DvdInteractionController::State::Focused);
        QVERIFY(view.canExpand());
        view.toggleOpen();
        QTRY_VERIFY(view.isFullyExpanded());
        QSignalSpy blocked(&view,&DvdSceneWidget::expansionBlocked);
        view.resize(300,600);
        QTRY_VERIFY(!view.canExpand());
        QTRY_VERIFY(view.isNearlyClosed());
        QCOMPARE(blocked.count(),1);
        // The nearly-closed pose can still be a few degrees from the final
        // position. Wait for the projected cover to finish moving into place.
        std::optional<QRectF> cover;
        QTRY_VERIFY((cover=view.selectedCaseRect())
            && cover->right()<=view.renderWidget()->width()-10);
        QVERIFY(std::abs(cover->center().x()-view.renderWidget()->width()*0.5)<5);
        QVERIFY(cover->left()>=10);
        view.toggleOpen();
        QVERIFY(!view.isExpanded());
        QCOMPARE(blocked.count(),2);
        view.resize(1200,600);
        QTRY_VERIFY(view.canExpand());
        view.toggleOpen();
        QTRY_VERIFY(view.isFullyExpanded());
    }

    void focusedCaseClearsBottomOverlay()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        DvdSceneWidget view;
        constexpr int inset=58;
        view.setFocusBottomInset(inset);
        // The inset and projected bounds are in logical pixels. Keep the
        // requested viewport even on a small or scaled runner desktop.
        view.setFixedSize(1250,890);
        QVERIFY(view.setModel(loaded.asset));
        QVERIFY(view.setItems(sampleItems(2)));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(view.focusItem("dvd-0"));
        QTRY_COMPARE(view.state(),DvdInteractionController::State::Focused);
        const auto clearsOverlay=[&] {
            const auto bounds=view.selectedCaseRect();
            return bounds && bounds->bottom()<=view.renderWidget()->height()-inset+1;
        };
        QTRY_VERIFY(clearsOverlay());
        const auto focusedBounds=view.selectedCaseRect();
        QVERIFY(focusedBounds->top()>=0);
        QVERIFY2(focusedBounds->top()<=40,qPrintable(QString::number(focusedBounds->top())));
        QVERIFY(view.canExpand());
        view.toggleOpen();
        QTRY_VERIFY(view.isFullyExpanded());
        QTRY_VERIFY(clearsOverlay());
        view.setFixedSize(900,500);
        QTRY_VERIFY(clearsOverlay());
        QVERIFY(view.isFullyExpanded());
    }

    void openCaseClosesToTheClickedSide()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        DvdSceneWidget view;
        const auto desktop=view.screen()->availableGeometry().size()-QSize(80,80);
        const int width=std::min(1000,desktop.width());
        view.resize(width,std::min(width/2,desktop.height()));
        QVERIFY(view.setModel(loaded.asset));
        QVERIFY(view.setItems(sampleItems(1)));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(view.focusItem("dvd-0"));
        QTRY_COMPARE(view.state(),DvdInteractionController::State::Focused);
        view.toggleOpen();
        QTRY_VERIFY(view.isFullyExpanded());

        auto *canvas=view.renderWidget();
        const auto scene=canvas->scene();
        NodeId back=0,frontPanel=0;
        for(const auto &part:scene->renderItems()) {
            const auto *panel=scene->node(scene->node(part.node)->parent);
            if(panel && panel->name=="back") back=panel->id;
            if(panel && panel->name=="front") frontPanel=panel->id;
        }
        QVERIFY(back);
        QVERIFY(frontPanel);
        const auto openFront=scene->worldMatrix(frontPanel).value();
        float maxFrontMovement=0;
        int movingFrames=0;
        const auto trackFront=connect(&view,&DvdSceneWidget::presentationChanged,&view,[&] {
            const auto frontPose=scene->worldMatrix(frontPanel).value();
            for(const auto &point:{QVector3D(),QVector3D(0,0.08f,-0.12f),QVector3D(0,-0.08f,-0.12f)})
                maxFrontMovement=std::max(maxFrontMovement,(frontPose.map(point)-openFront.map(point)).length());
            const float turn=std::abs(scene->node(back)->transform.rotation.y());
            if(turn>0.1f && turn<0.9f) ++movingFrames;
        });
        const auto panelPoint=[&] {
            // Stay clear of the disc to click the right panel itself.
            const auto world=scene->worldMatrix(back).value().map({0,0.08f,-0.10f});
            return canvas->camera().project(world,canvas->size());
        };
        const auto right=panelPoint();
        QVERIFY(right);
        const auto spine=view.selectedSpineCenter();
        QVERIFY(spine);
        QSignalSpy clicked(&view,&DvdSceneWidget::dvdClicked);
        QTest::mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,spine->toPoint());
        QVERIFY(view.isFullyExpanded());
        QCOMPARE(clicked.count(),0);

        QTest::mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,right->toPoint());
        QVERIFY(!view.isExpanded());
        QTRY_VERIFY(view.isNearlyClosed());
        QTRY_VERIFY(std::abs(scene->node(back)->transform.rotation.y())>0.99999f);
        const auto folded=panelPoint();
        QVERIFY(folded);
        QVERIFY(folded->x()<right->x());
        const auto ray=canvas->camera().ray(*folded,canvas->size());
        QVERIFY(ray);
        const auto hit=raycast(*scene,*ray,RaycastMode::Triangles);
        QVERIFY(hit);
        QCOMPARE(scene->node(hit->node)->parent,back);
        disconnect(trackFront);
        QVERIFY(movingFrames>0);
        QVERIFY2(maxFrontMovement<1e-5f,qPrintable(QString::number(maxFrontMovement)));

        QTest::mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,folded->toPoint());
        QTRY_VERIFY(view.isFullyExpanded());
        const auto front=view.selectedFrontRect();
        QVERIFY(front);
        QTest::mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,front->center().toPoint());
        QVERIFY(!view.isExpanded());
        QTRY_VERIFY(view.isNearlyClosed());
        QTRY_VERIFY(scene->node(back)->transform.rotation.isIdentity());

        view.toggleOpen();
        QTRY_VERIFY(view.isFullyExpanded());
        QTest::mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,right->toPoint());
        QTRY_VERIFY(std::abs(scene->node(back)->transform.rotation.y())>0.99999f);
        view.returnToShelf();
        QTRY_COMPARE(view.state(),DvdInteractionController::State::Idle);
        QVERIFY(scene->node(back)->transform.rotation.isIdentity());
    }

    void discClickKeepsCaseOpen()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        DvdSceneWidget view;
        view.resize(1000,700);
        SyntheticInputOnly input;
        view.renderWidget()->installEventFilter(&input);
        QVERIFY(view.setModel(loaded.asset));
        auto items=sampleItems(1);
        QVERIFY(view.setItems(items));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(view.focusItem(items.first().stableId));
        QTRY_COMPARE(view.state(),DvdInteractionController::State::Focused);
        view.toggleOpen();
        QTRY_VERIFY(view.isFullyExpanded());
        auto scene=view.renderWidget()->scene();
        NodeId disc=0;
        for(const auto &part:scene->renderItems()) {
            const auto *node=scene->node(part.node);
            const auto *parent=node?scene->node(node->parent):nullptr;
            if(parent && parent->name=="disc") { disc=parent->id; break; }
        }
        QVERIFY(disc);
        QSignalSpy discClicked(&view,&DvdSceneWidget::discClicked);
        QSignalSpy boxClicked(&view,&DvdSceneWidget::dvdClicked);
        int boundsMismatch=0;
        for(const bool hasVideo:{false,true}) {
            items[0].hasLocalVideo=hasVideo;
            QVERIFY(view.updateItem(items[0]));
            QTest::qWait(450);
            std::optional<QPointF> clickPoint;
            for(int i=0;i<8;++i) {
                const float angle=float(i)*3.14159265f/4;
                const auto world=scene->worldMatrix(disc).value().map({0,0.04f*std::cos(angle),0.04f*std::sin(angle)});
                const auto point=view.renderWidget()->camera().project(world,view.renderWidget()->size());
                QVERIFY(point);
                const auto ray=view.renderWidget()->camera().ray(*point,view.renderWidget()->size());
                QVERIFY(ray);
                const auto exact=raycast(*scene,*ray,RaycastMode::Triangles);
                QVERIFY(exact);
                QCOMPARE(scene->node(exact->node)->parent,disc);
                const auto bounds=raycast(*scene,*ray);
                if(bounds && scene->node(bounds->node)->parent!=disc) ++boundsMismatch;
                QMouseEvent move(QEvent::MouseMove,*point,view.renderWidget()->mapToGlobal(point->toPoint()),
                    Qt::NoButton,Qt::NoButton,Qt::NoModifier);
                QApplication::sendEvent(view.renderWidget(),&move);
                QCOMPARE(view.renderWidget()->cursor().shape(),Qt::PointingHandCursor);
                clickPoint=point;
            }
            QVERIFY(clickPoint);
            QTest::mouseClick(view.renderWidget(),Qt::LeftButton,Qt::NoModifier,clickPoint->toPoint());
            QVERIFY(view.isFullyExpanded());
            QCOMPARE(discClicked.count(),hasVideo?2:1);
            QCOMPARE(discClicked.last().first().toString(),items[0].stableId);
            QCOMPARE(boxClicked.count(),0);
        }
        QVERIFY(boundsMismatch>0); // reproduce the old shell bounding-box interception
    }

    void discPoseTracksLocalVideo()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        Scene scene;
        DvdCaseFactory factory(loaded.asset);
        auto item=sampleItems(1).first();
        std::map<QString,DvdCaseInstance> cases;
        cases.emplace(item.stableId,factory.create(scene,item,0,{}));
        auto &instance=cases.begin()->second;
        DvdInteractionController controller(scene,cases);
        Camera camera;
        const auto checkPose=[&](float angle) {
            const auto pose=scene.node(instance.disc)->transform;
            QCOMPARE(pose.translation,instance.discHome.translation);
            QCOMPARE(pose.scale,instance.discHome.scale);
            const auto expected=QQuaternion::fromAxisAndAngle(1,0,0,angle)*instance.discHome.rotation;
            QVERIFY(std::abs(QQuaternion::dotProduct(pose.rotation,expected))>0.99999f);
        };
        checkPose(30);
        controller.setDiscHasLocalVideo(instance,true,0);
        controller.advance(camera,0.19);
        QVERIFY(controller.active());
        const auto mid=scene.node(instance.disc)->transform.rotation;
        QVERIFY(std::abs(QQuaternion::dotProduct(mid,instance.discHome.rotation))<0.99999f);
        controller.setDiscHasLocalVideo(instance,true,0.19); // refresh must not restart animation
        controller.advance(camera,0.4);
        QVERIFY(!controller.active());
        checkPose(0);
        controller.setDiscHasLocalVideo(instance,false,1);
        controller.advance(camera,1.4);
        checkPose(30);
        controller.setDiscHasLocalVideo(instance,true,2);
        controller.advance(camera,2.1);
        controller.reset();
        checkPose(0);
        item.stableId="with-video";
        item.hasLocalVideo=true;
        const auto withVideo=factory.create(scene,item,1,{});
        QCOMPARE(scene.node(withVideo.disc)->transform.rotation,withVideo.discHome.rotation);
    }

    void discArtworkTilesWithoutStretching()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        auto scene=std::make_shared<Scene>();
        DvdCaseFactory factory(loaded.asset);
        auto box=factory.create(*scene,sampleItems(1).first(),0,{});
        factory.setDetailed(*scene,box,true);
        QCOMPARE(box.discCoverPrimitives.size(),1u);
        scene->setVisible(box.root,false);
        const auto label=scene->createNode(0);
        Transform pose;
        pose.rotation=QQuaternion::fromAxisAndAngle(0,1,0,-90);
        scene->setTransform(label,pose);
        RhiSceneWidget canvas;
        canvas.resize(360,360);
        canvas.setScene(scene);
        Camera camera;
        camera.distance=0.16f;
        QVERIFY(canvas.setCamera(camera));
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));
        for(const bool wide:{true,false}) {
            auto tex=std::make_shared<TextureData>();
            tex->image=QImage(wide?640:320,wide?320:640,QImage::Format_RGBA8888);
            // Sample at texel centers so the reference circle is exactly
            // symmetric even when each source texel spans several pixels.
            for(int y=0;y<tex->image.height();++y) for(int x=0;x<tex->image.width();++x) {
                const float u=(wide?x:y)+0.5f, v=(wide?y:x)+0.5f;
                const bool dot=std::hypot(u-480,v-160)<44;
                // A second mark should repeat on both sides of the hub.
                const bool mark=std::hypot(u-320,v-32)<20;
                tex->image.setPixelColor(x,y,dot?Qt::green:mark?Qt::red:Qt::black);
            }
            tex->maxAnisotropy=wide?8:1;
            factory.setCover(*scene,box,tex);
            const auto *face=scene->node(box.discCoverPrimitives.front());
            auto mat=std::make_shared<Material>(*face->material);
            mat->shading=Material::Shading::Unlit;
            scene->setMesh(label,face->mesh,mat);
            const auto frame=canvas.grabFramebuffer().convertToFormat(QImage::Format_RGB32);
            QVERIFY(!frame.isNull());
            const auto artifacts=qEnvironmentVariable("DARKEYE_DVD_ARTIFACTS");
            if(!artifacts.isEmpty()) {
                QVERIFY(QDir().mkpath(artifacts));
                QVERIFY(frame.save(QDir(artifacts).filePath(wide?"tile-wide.png":"tile-tall.png")));
            }
            QRect dot;
            bool before=false,after=false;
            for(int y=0;y<frame.height();++y) for(int x=0;x<frame.width();++x) {
                const auto pixel=frame.pixel(x,y);
                if(qGreen(pixel)>qRed(pixel)+100) dot|=QRect(x,y,1,1);
                if(qRed(pixel)>qGreen(pixel)+100) {
                    if(wide?y<frame.height()/2:x<frame.width()/2) before=true;
                    else after=true;
                }
            }
            QVERIFY(dot.width()>10);
            QVERIFY2(std::abs(dot.width()-dot.height())<=2,
                     qPrintable(QString("frame %1x%2, dot %3x%4, wide=%5").arg(frame.width()).arg(frame.height())
                                .arg(dot.width()).arg(dot.height()).arg(wide)));
            QVERIFY(before && after);
        }
    }

    void discArtworkPreservesAuthoredUvAndUpdates()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        DvdCaseFactory factory(loaded.asset); Scene scene;
        auto first=std::make_shared<TextureData>(); first->image=QImage(1600,1000,QImage::Format_RGBA8888);
        auto replacement=std::make_shared<TextureData>(); replacement->image=QImage(1000,1600,QImage::Format_RGBA8888);
        auto instance=factory.create(scene,sampleItems(1).first(),0,first);
        auto other=factory.create(scene,sampleItems(2).last(),1,first);
        QCOMPARE(instance.primitives.size(),4u);
        QVERIFY(instance.discCoverPrimitives.empty());
        factory.setDetailed(scene,instance,true);
        factory.setDetailed(scene,other,true);
        QCOMPARE(instance.discCoverPrimitives.size(),std::size_t(1));
        const auto face=instance.discCoverPrimitives.front();
        MeshHandle authored;
        for(const auto &node:loaded.asset->nodes) for(const auto &primitive:node.primitives)
            if(primitive.material->name=="disc-cover") authored=primitive.mesh;
        QVERIFY(authored);
        // The original full jacket spans the 120 mm disc. glTF maps local
        // Blender Y to -Z and stores V from the top of the image.
        for(const auto &v:authored->vertices) {
            QVERIFY(std::abs(v.uv[0]-(0.5f-v.position[2]/0.12f))<1e-5f);
            QVERIFY(std::abs(v.uv[1]-(0.5f-v.position[1]/0.12f))<1e-5f);
        }
        QVERIFY(scene.node(face)->material->clearcoat>0);
        const auto check=[&](const auto &texture) {
            const auto *node=scene.node(face);
            QCOMPARE(node->material->baseColorTexture,texture);
            // Replacing artwork must preserve the full-jacket UV mapping.
            QCOMPARE(node->mesh,authored);
        };
        check(first);
        QCOMPARE(scene.node(face)->material->baseColorTileAspect(),1.6f);
        QCOMPARE(scene.node(instance.coverPrimitives.front())->material->baseColorTileAspect(),1.0f);
        factory.setCover(scene,instance,replacement);
        check(replacement);
        QCOMPARE(scene.node(face)->material->baseColorTileAspect(),0.625f);
        QCOMPARE(scene.node(other.discCoverPrimitives.front())->material->baseColorTexture,first);
        for(const auto id:instance.primitives) {
            const auto *node=scene.node(id);
            if(node->parent==instance.disc && id!=face) QVERIFY(!node->material->baseColorTexture);
        }
        for(const auto &node:loaded.asset->nodes) for(const auto &primitive:node.primitives)
            if(primitive.material->name=="disc-cover") QVERIFY(!primitive.material->baseColorTexture);
        instance.hasLocalVideo=true;
        factory.setDetailed(scene,instance,false);
        QCOMPARE(instance.primitives.size(),4u);
        QCOMPARE(instance.coverPrimitives.size(),1u);
        const auto part=instance.coverPrimitives.front();
        QCOMPARE(scene.node(part)->material->sparkle.z(),1.0f);
        QVERIFY(!scene.node(face));
        QCOMPARE(scene.node(instance.coverPrimitives.front())->material->baseColorTexture,replacement);
    }

    void hoverStaysPulledOutUntilPointerLeaves()
    {
        QTemporaryDir directory;
        const auto path=directory.filePath("sleeve.png");
        QImage sleeve(3072,2048,QImage::Format_RGBA8888);
        sleeve.fill(Qt::blue);
        QVERIFY(sleeve.save(path));
        DvdSceneWidget view; view.resize(700,500);
        struct SyntheticHoverOnly final:QObject {
            bool synthetic=false;
            bool eventFilter(QObject *,QEvent *event) override {
                return !synthetic && (event->type()==QEvent::MouseMove
                    || event->type()==QEvent::Enter || event->type()==QEvent::Leave);
            }
        } input;
        // Keep desktop pointer movement separate from this synthetic hover test.
        view.renderWidget()->installEventFilter(&input);
        QVERIFY(view.setModel(model())); QVERIFY(view.setItems(sampleItems(1,path)));
        view.resize(view.size().boundedTo(view.screen()->availableGeometry().size()-QSize(80,80)));
        view.show(); QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_VERIFY(view.renderWidget()->statistics().submittedFrames>0);
        const auto scene=view.renderWidget()->scene();
        const auto coverSize=[&]() -> QSize {
            for(const auto &item:scene->renderItems())
                if(item.material && item.material->name=="cover" && item.material->baseColorTexture
                    && item.material->baseColorTexture->source==path)
                    return item.material->baseColorTexture->image.size();
            return {};
        };
        QTRY_VERIFY(!coverSize().isEmpty());
        const auto shelfSize=coverSize();
        QVERIFY(shelfSize.height()>=std::min(2048,int(view.renderWidget()->height()
            *view.renderWidget()->devicePixelRatioF()*0.74)));
        QCOMPARE(shelfSize.width()*2,shelfSize.height()*3);
        NodeId root=0;
        QPointF point;
        for(const auto &item:scene->renderItems()) {
            const auto *part=scene->node(item.node);
            const auto *parent=part?scene->node(part->parent):nullptr;
            if(!parent || parent->name!="spine") continue;
            auto ancestor=parent;
            while(ancestor && ancestor->name!="dvd-0") ancestor=scene->node(ancestor->parent);
            if(!ancestor) continue;
            root=ancestor->id;
            QVector3D center;
            for(const auto &vertex:item.mesh->vertices)
                center+=QVector3D(vertex.position[0],vertex.position[1],vertex.position[2]);
            center/=float(item.mesh->vertices.size());
            const auto projected=view.renderWidget()->camera().project(item.world.map(center),view.renderWidget()->size());
            QVERIFY(projected); point=*projected; break;
        }
        QVERIFY(root);
        const auto ray=view.renderWidget()->camera().ray(point,view.renderWidget()->size());
        QVERIFY(ray);
        QVERIFY(raycast(*scene,*ray));
        const auto home=DvdCaseFactory::shelfTransform(0,"dvd-0");
        const auto move=[&] {
            const auto global=view.renderWidget()->mapToGlobal(point.toPoint());
            QMouseEvent event(QEvent::MouseMove,point,QPointF(global),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
            input.synthetic=true; QApplication::sendEvent(view.renderWidget(),&event); input.synthetic=false;
        };
        const auto leave=[&] {
            QEvent event(QEvent::Leave);
            input.synthetic=true; QApplication::sendEvent(view.renderWidget(),&event); input.synthetic=false;
        };
        move();
        QCOMPARE(scene->node(root)->transform.translation,home.translation);
        leave();
        QTest::qWait(250);
        QCOMPARE(scene->node(root)->transform.translation,home.translation);
        move();
        const auto pulled=home.translation+QVector3D(0,0,0.015f);
        QTRY_COMPARE_WITH_TIMEOUT(scene->node(root)->transform.translation,pulled,3000);
        QTRY_COMPARE(coverSize(),sleeve.size());
        for(int i=0;i<3;++i) { move(); QTest::qWait(100); }
        QVERIFY((scene->node(root)->transform.translation-pulled).length()<1e-5f);
        // Data/layout refresh while stationary must also preserve the hover pose.
        QVERIFY(view.setItems(sampleItems(1,path)));
        QCOMPARE(scene->node(root)->transform.translation,pulled);
        leave();
        QTest::qWait(350);
        QCOMPARE(scene->node(root)->transform.translation,home.translation);
        QTRY_COMPARE(coverSize(),shelfSize);
        QVERIFY(view.focusItem("dvd-0"));
        QTRY_COMPARE_WITH_TIMEOUT(view.state(),DvdInteractionController::State::Focused,3000);
        QTRY_COMPARE(coverSize(),sleeve.size());
        const auto focused=scene->node(root)->transform;
        move(); leave(); QTest::qWait(350);
        QCOMPARE(scene->node(root)->transform.translation,focused.translation);
        QCOMPARE(scene->node(root)->transform.rotation,focused.rotation);
        QCOMPARE(view.selectedId(),QStringLiteral("dvd-0"));
        view.returnToShelf();
        QTRY_VERIFY(view.selectedId().isEmpty());
        QTRY_COMPARE(coverSize(),shelfSize);
        QVERIFY(view.renderWidget()->lastError().isEmpty());
    }

    void coverReplacementPreservesSurfaceMaterials()
    {
        auto asset=std::make_shared<ModelAsset>(*model());
        auto surface=std::make_shared<Material>();
        surface->name="cover"; surface->roughness=0.7f;
        surface->baseColor={0.8f,0.6f,0.4f,0.7f};
        surface->normalTexture=std::make_shared<TextureData>();
        surface->occlusionTexture=std::make_shared<TextureData>();
        surface->emissiveTexture=std::make_shared<TextureData>();
        surface->normalScale=0.4f; surface->occlusionStrength=0.6f;
        surface->emissiveFactor={0.1f,0.2f,0.3f}; surface->emissiveStrength=2;
        surface->transmission=0.9f; surface->ior=1.49f; surface->thickness=0.0008f;
        surface->attenuationColor={0.8f,0.9f,1}; surface->attenuationDistance=0.1f;
        surface->transmissionTexture=std::make_shared<TextureData>();
        surface->thicknessTexture=std::make_shared<TextureData>();
        for(auto &node:asset->nodes)
            for(auto &primitive:node.primitives)
                if(primitive.material && primitive.material->name=="cover") primitive.material=surface;
        Scene scene; DvdCaseFactory factory(asset);
        const auto firstCover=std::make_shared<TextureData>();
        const auto secondCover=std::make_shared<TextureData>();
        const auto items=sampleItems(2);
        auto first=factory.create(scene,items[0],0,firstCover);
        const auto second=factory.create(scene,items[1],1,firstCover);
        QVERIFY(!first.coverPrimitives.empty());
        factory.setCover(scene,first,secondCover);
        for(const auto id:first.coverPrimitives) {
            const auto &material=*scene.node(id)->material;
            QCOMPARE(material.baseColorTexture,secondCover);
            QCOMPARE(material.baseColor,surface->baseColor);
            QCOMPARE(material.baseColor.w(),surface->baseColor.w());
            QCOMPARE(material.roughness,surface->roughness);
            QCOMPARE(material.normalTexture,surface->normalTexture);
            QCOMPARE(material.normalScale,surface->normalScale);
            QCOMPARE(material.occlusionTexture,surface->occlusionTexture);
            QCOMPARE(material.occlusionStrength,surface->occlusionStrength);
            QCOMPARE(material.emissiveTexture,surface->emissiveTexture);
            QCOMPARE(material.emissiveFactor,surface->emissiveFactor);
            QCOMPARE(material.emissiveStrength,surface->emissiveStrength);
            QCOMPARE(material.transmission,surface->transmission);
            QCOMPARE(material.ior,surface->ior);
            QCOMPARE(material.thickness,surface->thickness);
            QCOMPARE(material.attenuationColor,surface->attenuationColor);
            QCOMPARE(material.attenuationDistance,surface->attenuationDistance);
            QCOMPARE(material.transmissionTexture,surface->transmissionTexture);
            QCOMPARE(material.thicknessTexture,surface->thicknessTexture);
        }
        for(const auto id:first.coverPrimitives) {
            QCOMPARE(scene.node(id)->material->baseColor,surface->baseColor);
            QCOMPARE(scene.node(id)->material->baseColorTexture,secondCover);
        }
        for(const auto id:second.coverPrimitives) {
            QCOMPARE(scene.node(id)->material->baseColorTexture,firstCover);
            QCOMPARE(scene.node(id)->material->baseColor,surface->baseColor);
        }
        QVERIFY(!surface->baseColorTexture);
    }

    void dataContractAndJson()
    {
        DvdShelfController shelf;
        auto items=sampleItems(1000);
        std::reverse(items.begin(),items.end());
        QVERIFY(shelf.setItems(items));
        QCOMPARE(shelf.items().first().stableId,QStringLiteral("dvd-0"));
        constexpr float spacing=DvdShelfController::spacing;
        QCOMPARE(shelf.visibleRange(999*spacing,9.5f*spacing),std::make_pair(990,10));
        QCOMPARE(shelf.visibleRange(0,9.5f*spacing),std::make_pair(0,10));
        QCOMPARE(shelf.visibleRange(500*spacing,9.5f*spacing),std::make_pair(491,19));
        QCOMPARE(shelf.clampShelfOffset(-100),0.0f);
        items[0].stableId=items[1].stableId;
        QVERIFY(!shelf.setItems(items));
        QCOMPARE(shelf.items().size(),1000);
    }

    void asynchronousCoverBudgetAndInvalidPaths()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        CoverTextureCache cache;
        const auto legacyDefault=QImage(QStringLiteral(DARKEYE_DVD_SOURCE_DIR)+"/resources/maps/0.png")
            .convertToFormat(QImage::Format_RGBA8888);
        QVERIFY(!legacyDefault.isNull());
        QCOMPARE(cache.placeholder()->image,legacyDefault);
        QCOMPARE(cache.request({}).texture,cache.placeholder());
        cache.setBudget(2*256*128*4);
        QSignalSpy spy(&cache,&CoverTextureCache::textureReady);
        for(int i=0;i<8;++i) {
            QImage image(1024,512,QImage::Format_RGBA8888);
            image.fill(QColor::fromHsv(i*40,150,200));
            const auto path=temporary.filePath(QStringLiteral("封面-%1.png").arg(i));
            QVERIFY(image.save(path));
            cache.request(path,256);
        }
        QTRY_COMPARE_WITH_TIMEOUT(cache.pendingCount(),0,5000);
        QCOMPARE(spy.size(),8);
        QVERIFY(cache.bytes()<=2*256*128*4);
        const auto missing=cache.request(temporary.filePath("missing.png"));
        QTRY_COMPARE_WITH_TIMEOUT(cache.pendingCount(),0,5000);
        QVERIFY(!cache.error(missing.key).isEmpty());
        QCOMPARE(cache.find(missing.key).get(),cache.placeholder().get());
        QFile corrupt(temporary.filePath("corrupt.png"));
        QVERIFY(corrupt.open(QIODevice::WriteOnly));
        corrupt.write("not a PNG"); corrupt.close();
        const auto broken=cache.request(corrupt.fileName());
        QTRY_COMPARE_WITH_TIMEOUT(cache.pendingCount(),0,5000);
        QVERIFY(!cache.error(broken.key).isEmpty());
        auto *pending=new CoverTextureCache;
        pending->request(temporary.filePath(QStringLiteral("封面-0.png")),1024);
        delete pending; // queued completion cannot use the destroyed cache
    }

    static std::pair<NodeId,std::shared_ptr<const TextureData>> sleeve(DvdSceneWidget &view,int i)
    {
        auto scene=view.renderWidget()->scene();
        for(const auto &part:scene->renderItems()) {
            if(!part.material || part.material->name!="cover") continue;
            auto *node=scene->node(part.node);
            while(node && node->name!=view.items()[i].stableId) node=scene->node(node->parent);
            if(node) return {node->id,part.material->baseColorTexture};
        }
        return {};
    }

    void revalidateSource()
    {
        for(auto mode:{DvdSceneWidget::StreamMode::Spine,DvdSceneWidget::StreamMode::Predict}) {
            QTemporaryDir dir;
            const auto a=dir.filePath("A.png"),alt=dir.filePath("alt.png");
            auto write=[&](QString path,QColor color) {
                QImage image(952,640,QImage::Format_RGB32);
                image.fill(color);
                return image.save(path);
            };
            auto corrupt=[](QString path) {
                QFile file(path);
                return file.open(QIODevice::WriteOnly) && file.write("broken")==6;
            };
            QVERIFY(write(a,Qt::red));
            GltfLoader loader;
            DvdSceneWidget view;
            view.setStreamMode(mode);
            QVERIFY(view.setModel(loadDvdModel(loader).asset));
            auto items=sampleItems(7);
            items[3].coverPath=a;
            items[3].alternateCoverPath=alt;
            auto refresh=[&] {
                QVERIFY(view.setItems(items,false));
                QTRY_COMPARE(view.pendingCovers(),0);
                QVERIFY(sleeve(view,3).second);
            };
            refresh();
            const auto original=sleeve(view,3).second;
            QVERIFY(original->bandStart>0);
            QCOMPARE(original->image.pixelColor(20,20),QColor(Qt::red));
            for(const auto &path:{a,alt}) {
                QVERIFY(corrupt(path));
                refresh();
                auto failed=sleeve(view,3).second;
                QCOMPARE(failed->source,QString("DVD placeholder"));
                QCOMPARE(failed->bandStart,0.f);
                QVERIFY(failed->image!=original->image);
                QVERIFY(write(path,Qt::blue));
                refresh();
                QCOMPARE(sleeve(view,3).second->source,path);
                QCOMPARE(sleeve(view,3).second->image.pixelColor(20,20),QColor(Qt::blue));
            }
            if(mode==DvdSceneWidget::StreamMode::Predict) {
                items[2].coverPath=alt;
                auto before=view.coverStatistics().decodes;
                refresh();
                QVERIFY(view.coverStatistics().decodes-before<=1);
                QCOMPARE(sleeve(view,2).second,sleeve(view,3).second);
                before=view.coverStatistics().decodes;
                items[2].hasLocalVideo=true;
                QVERIFY(view.updateItem(items[2]));
                QTRY_COMPARE(view.pendingCovers(),0);
                QCOMPARE(view.coverStatistics().decodes,before);
            }
        }
    }

    void destinationFirst()
    {
        QTemporaryDir dir;
        auto items=sampleItems(1000);
        QImage image(96,64,QImage::Format_RGB32);
        for(int i=0;i<items.size();++i) {
            image.fill(QColor::fromRgb(i));
            items[i].coverPath=dir.filePath(QString::number(i)+".png");
            QVERIFY(image.save(items[i].coverPath));
        }
        GltfLoader loader;
        auto asset=loadDvdModel(loader).asset;
        for(int workers:{1,2}) {
            QSemaphore gate;
            DvdSceneWidget view;
            view.setStreamMode(DvdSceneWidget::StreamMode::Predict);
            QVERIFY(view.setModel(asset));
            view.setFixedSize(1000,700);
            view.show();
            QVERIFY(QTest::qWaitForWindowExposed(&view));
            QVERIFY(view.setItems(items,false));
            view.scrollToIndex(6);
            auto *cache=view.findChild<CoverTextureCache *>();
            QVERIFY(cache);
            QTRY_COMPARE(cache->pendingCount(),0);
            cache->setWorkers(workers,[&](QString path) {
                if(path!=items[750].coverPath) gate.tryAcquire(1,3000);
            });
            QSignalSpy dispatch(cache,&CoverTextureCache::dispatched);
            QVERIFY(view.focusItem(items[750].stableId));
            QVERIFY(!dispatch.isEmpty());
            const auto first=dispatch.first();
            gate.release(items.size());
            QCOMPARE(first[0].toString(),items[750].coverPath);
            QCOMPARE(first[1].toInt(),int(CoverTextureCache::Kind::Original));
            QCOMPARE(first[2].toInt(),0);
            QVERIFY(first[3].toULongLong() && first[4].toULongLong());
            QTRY_COMPARE(cache->pendingCount(),0);
            for(const auto &row:dispatch) QVERIFY(row[0].toString()!=items[375].coverPath);
            QVERIFY(!sleeve(view,375).first);
            QCOMPARE(sleeve(view,750).second->source,items[750].coverPath);
        }
    }

    void predictionWindows()
    {
        using P=ShelfStreamPlanner;
        using M=P::Motion;
        QCOMPARE(P::previewHeight(0),0);
        QCOMPARE(P::previewHeight(60),768);
        QCOMPARE(P::previewHeight(100),512);
        QCOMPARE(P::previewHeight(180),256);
        const auto forward=P::plan(30,60,100,M::DirectDrag,100,0);
        QCOMPARE(forward.right,14);
        QCOMPARE(forward.left,2);
        QCOMPARE(P::plan(30,60,100,M::DirectDrag,-100,0).left,14);
        QCOMPARE(P::plan(30,60,100,M::AnimatedTarget,0,30).right,24);
        QCOMPARE(P::plan(0,98,100,M::AnimatedTarget,0,30).right,1);
        QCOMPARE(P::plan(730,770,1000,M::Jump,0,-744).left,2);
        QCOMPARE(P::plan(0,-1,0,M::Jump,0,0).right,0);
        for(double direction:{-1.,1.}) {
            P motion;
            motion.sample(100,1);
            motion.sample(100+direction*2,1.020);
            motion.sample(100+direction*3,1.030);
            motion.sample(100+direction*2.6,1.034);
            QVERIFY(std::abs(motion.speed+direction*100)<0.001);
            motion.sample(100,2);
            QCOMPARE(motion.speed,0.);
            motion.sample(101,2.010,1./120);
            QVERIFY(std::abs(motion.speed-100)<0.001);
            motion.sample(qQNaN(),2.02);
            QCOMPARE(motion.speed,0.);
        }
        P p;
        p.sample(10,1);
        p.sample(12,1.02);
        QVERIFY(p.speed>0);
        p.sample(11.9,1.021);
        QVERIFY(p.speed<0);
        p.sample(12,1.021);
        QCOMPARE(p.speed,0.0);
    }

    void batchScheduling()
    {
        using K=CoverTextureCache::Kind;
        QSemaphore entered,release;
        CoverTextureCache cache;
        cache.setWorkers(1,[&](QString path) {
            if(path=="block") { entered.release(); release.tryAcquire(1,5000); }
        });
        QSignalSpy ready(&cache,&CoverTextureCache::textureReady);
        cache.beginBatch();
        cache.demand("block",{},256,K::Spine,3,true,0,true);
        cache.demand("old",{},0,K::Original,3,true,1,true);
        cache.endBatch();
        QVERIFY(entered.tryAcquire(1,3000));
        QCOMPARE(cache.foregroundCount(),0);
        cache.beginBatch();
        cache.demand("old",{},0,K::Original,0,true,1);
        cache.endBatch();
        cache.beginBatch();
        cache.demand("old",{},0,K::Original,3,true,1);
        auto selected=cache.demand("new",{},0,K::Original,0,true,2);
        cache.demand("new",{},0,K::Original,3,true,1);
        cache.endBatch();
        release.release();
        QTRY_COMPARE(cache.pendingCount(),0);
        QCOMPARE(ready.size(),2);
        QCOMPARE(ready.first().first().toString(),selected.key);
        cache.setPrefetchBudget(0);
        cache.beginBatch();
        cache.demand("idle",{},256,K::Spine,3,true,0,true);
        cache.endBatch();
        QCOMPARE(cache.pendingCount(),0);
    }

    void batchResubscription()
    {
        using K=CoverTextureCache::Kind;
        QSemaphore entered,release;
        CoverTextureCache cache;
        cache.setWorkers(2,[&](QString path) {
            if(path=="A" || path=="B") { entered.release(); release.tryAcquire(1,5000); }
        });
        QSignalSpy ready(&cache,&CoverTextureCache::textureReady);
        cache.beginBatch();
        auto a=cache.demand("A",{},256,K::Spine,3,true,0,true);
        cache.demand("B",{},256,K::Spine,3,true,1,true);
        cache.endBatch();
        QVERIFY(entered.tryAcquire(1,3000));
        cache.beginBatch();
        cache.demand("B",{},256,K::Spine,3,true,1,true);
        cache.demand("urgent",{},0,K::Original,0,true,0);
        cache.endBatch();
        QTRY_COMPARE(ready.size(),1);
        QCOMPARE(entered.available(),0);
        cache.beginBatch();
        cache.demand("A",{},256,K::Spine,1,true,0);
        cache.endBatch();
        release.release(2);
        QTRY_COMPARE(cache.pendingCount(),0);
        QCOMPARE(ready.size(),2);
        QCOMPARE(ready.last().first().toString(),a.key);
        QCOMPARE(entered.available(),0);
    }

    void reverseBudget()
    {
        QTemporaryDir dir;
        auto a=dir.filePath("A.png"),b=dir.filePath("B.png");
        QVERIFY(numberedCover(1,{952,640}).save(a));
        QVERIFY(numberedCover(2,{952,640}).save(b));
        CoverTextureCache cache;
        cache.setPrefetchBudget(96000);
        for(const auto &path:{a,b,b}) {
            cache.beginBatch();
            cache.demand(path,{},640,CoverTextureCache::Kind::Spine,3,true,0,true);
            cache.endBatch();
            QTRY_COMPARE(cache.pendingCount(),0);
            QCOMPARE(cache.bytes(),64512ULL);
        }
        QCOMPARE(cache.statistics().wastedBytes,64512ULL);
        QCOMPARE(cache.statistics().decodes,2);
        cache.beginBatch();
        auto high=cache.demand(b,{},640,CoverTextureCache::Kind::Spine,1,true,0);
        QVERIFY(cache.preview(high.sourceVersion,640));
        cache.endBatch();
        QTRY_COMPARE(cache.pendingCount(),0);
        QCOMPARE(cache.find(high.key)->image.height(),640);
        QSemaphore gate;
        cache.setWorkers(1,[&](QString){ gate.tryAcquire(1,3000); });
        cache.setPrefetchBudget(1000000);
        cache.beginBatch();
        for(auto path:{a,b}) cache.demand(path,{},512,CoverTextureCache::Kind::Spine,3,true,0,true);
        cache.endBatch();
        QCOMPARE(cache.pendingCount(),2);
        cache.setPrefetchBudget(0);
        QCOMPARE(cache.pendingCount(),1);
        gate.release(2);
        QTRY_COMPARE(cache.pendingCount(),0);
        QCOMPARE(cache.statistics().decodes,4);
    }

    void previewWhileUpgradeBlocked()
    {
        QTemporaryDir dir;
        const auto path=dir.filePath("low.png");
        const auto alternate=dir.filePath("other.png");
        QVERIFY(numberedCover(1,{952,640}).save(path));
        QVERIFY(numberedCover(2,{952,640}).save(alternate));
        using K=CoverTextureCache::Kind;
        QSemaphore entered,release;
        CoverTextureCache cache;
        QSignalSpy ready(&cache,&CoverTextureCache::textureReady);
        cache.setPrefetchBudget(96000);
        cache.beginBatch();
        cache.demand(path,{},640,K::Spine,3,true,0,true);
        cache.endBatch();
        QTRY_COMPARE(cache.pendingCount(),0);
        QCOMPARE(ready.size(),0);
        cache.setWorkers(1,[&](QString) { entered.release(); release.tryAcquire(1,5000); });
        cache.beginBatch();
        const auto high=cache.demand(path,{},640,K::Spine,1,true,0);
        cache.endBatch();
        QVERIFY(entered.tryAcquire(1,3000));
        const auto low=cache.preview(high.sourceVersion,640);
        QVERIFY(low);
        QCOMPARE(low->image.height(),256);
        QTest::qWait(300);
        QCOMPARE(cache.preview(high.sourceVersion,640),low);
        QCOMPARE(ready.size(),0);
        release.release();
        QTRY_COMPARE(ready.size(),1);
        QCOMPARE(cache.preview(high.sourceVersion,640)->image.height(),640);
        QCOMPARE(cache.statistics().prefetchHits,1);
        cache.beginBatch();
        const auto changed=cache.demand(path,alternate,640,K::Spine,1,true,0);
        QVERIFY(changed.key!=high.key);
        cache.endBatch();
        QVERIFY(entered.tryAcquire(1,3000));
        cache.clear();
        release.release();
        QTRY_COMPARE(cache.pendingCount(),0);
        QCOMPARE(ready.size(),1);
        QVERIFY(!cache.find(changed.key));
        QVERIFY(cache.statistics().obsoleteBytes>0);
        cache.setWorkers(1);
        cache.beginBatch();
        const auto replacement=cache.demand(path,alternate,640,K::Spine,1,true,0);
        cache.endBatch();
        QTRY_COMPARE(ready.size(),2);
        QCOMPARE(cache.find(replacement.key)->source,alternate);
        cache.invalidate(alternate);
        cache.beginBatch();
        QVERIFY(cache.demand(path,alternate,640,K::Spine,1,true,0).key!=replacement.key);
    }

    void submittedOnlyAfterBinding()
    {
        QTemporaryDir dir;
        const auto path=dir.filePath("shared.png");
        QVERIFY(numberedCover(1,{952,640}).save(path));
        GltfLoader loader;
        DvdSceneWidget view;
        view.setStreamMode(DvdSceneWidget::StreamMode::Predict);
        view.setFixedSize(960,540);
        QVERIFY(view.setModel(loadDvdModel(loader).asset));
        QVERIFY(view.setItems(sampleItems(5,path),false));
        QTRY_COMPARE(view.pendingCovers(),0);
        QCOMPARE(view.coverStatistics().latencyMs[0].size(),0);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_VERIFY(view.coverStatistics().latencyMs[0].size()>=1);
    }

    void forecastFailureAndLatePreview()
    {
        QTemporaryDir dir;
        const auto path=dir.filePath("cover.png");
        QFile bad(path);
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("bad");
        bad.close();
        QSemaphore entered,release;
        GltfLoader loader;
        DvdSceneWidget view;
        view.setFixedSize(1280,720);
        view.setStreamMode(DvdSceneWidget::StreamMode::Predict);
        QVERIFY(view.setModel(loadDvdModel(loader).asset));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto items=sampleItems(300);
        items[200].coverPath=path;
        QVERIFY(view.setItems(items,false));
        auto *cache=view.findChild<CoverTextureCache *>();
        QVERIFY(cache);
        QSignalSpy warnings(&view,&DvdSceneWidget::coverWarning);
        cache->beginBatch();
        for(int height:{640,896,1024})
            cache->demand(path,{},height,CoverTextureCache::Kind::Spine,3,true,0,true);
        cache->endBatch();
        QTRY_COMPARE(cache->pendingCount(),0);
        QCOMPARE(warnings.size(),0);
        view.scrollToIndex(200);
        QTRY_COMPARE(warnings.size(),1);
        view.scrollToIndex(200);
        QTRY_COMPARE(view.pendingCovers(),0);
        QCOMPARE(warnings.size(),1);
        view.scrollToIndex(10);
        QVERIFY(numberedCover(2,{952,640}).save(path));
        view.invalidateCover(path);
        cache->setWorkers(2,[&](QString) {
            if(!entered.available()) { entered.release(); release.tryAcquire(1,3000); }
        });
        cache->beginBatch();
        cache->demand(path,{},256,CoverTextureCache::Kind::Spine,3,true,0,true);
        cache->endBatch();
        QTRY_VERIFY(entered.available());
        view.scrollToIndex(200);
        QTRY_COMPARE(view.pendingCovers(),0);
        const auto high=sleeve(view,200).second;
        QVERIFY(high);
        QCOMPARE(high->image.height(),640);
        QCOMPARE(cache->pendingCount(),1);
        release.release();
        QTRY_COMPARE(cache->pendingCount(),0);
        QCOMPARE(sleeve(view,200).second,high);
        QVERIFY(cache->statistics().obsoleteBytes>0);
        cache->setWorkers(2);
    }

    void sharedSourceDuringReplacement()
    {
        QTemporaryDir dir;
        auto a=dir.filePath("red.png"),b=dir.filePath("blue.png");
        QImage image(1904,1280,QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(a));
        image.fill(Qt::blue);
        QVERIFY(image.save(b));
        QSemaphore entered,release,large,finish;
        GltfLoader loader;
        auto asset=loadDvdModel(loader).asset;
        DvdSceneWidget view;
        view.setStreamMode(DvdSceneWidget::StreamMode::Predict);
        view.setFixedSize(960,540);
        QVERIFY(view.setModel(asset));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *cache=view.findChild<CoverTextureCache *>();
        QVERIFY(cache);
        cache->setWorkers(2,[&](QString path) {
            if(path==a) { entered.release(); release.tryAcquire(1,5000); }
        });
        auto items=sampleItems(9);
        items[3].coverPath=items[4].coverPath=a;
        QVERIFY(view.setItems(items,false));
        QVERIFY(entered.tryAcquire(1,2000));
        const auto root=sleeve(view,3).first;
        const auto removed=items.takeAt(4);
        items[3].alternateCoverPath=b;
        QVERIFY(view.setItems(items,false));
        QTRY_COMPARE(view.pendingCovers(),0);
        QCOMPARE(sleeve(view,3).second->image.pixelColor(20,20),QColor(Qt::blue));
        QCOMPARE(cache->pendingCount(),1);
        items.insert(4,removed);
        items[3].alternateCoverPath.clear();
        QVERIFY(view.setItems(items,false));
        QVERIFY(cache->pendingCount()>0);
        release.release(4);
        QTRY_COMPARE(cache->pendingCount(),0);
        QTRY_COMPARE(view.pendingCovers(),0);
        QCOMPARE(sleeve(view,3).first,root);
        QCOMPARE(sleeve(view,3).second,sleeve(view,4).second);
        QCOMPARE(sleeve(view,3).second->image.pixelColor(20,20),QColor(Qt::red));

        // Drive the same 1 : 1.5 : 1 physical-height sequence on either test
        // screen, including the DPR event while the larger decode is blocked.
        const auto height=sleeve(view,3).second->image.height();
        cache->setWorkers(2,[&](QString) { large.release(); finish.tryAcquire(1,3000); });
        view.setFixedSize(1440,810);
        QEvent changed(QEvent::DevicePixelRatioChange);
        QApplication::sendEvent(view.renderWidget(),&changed);
        QVERIFY(large.tryAcquire(1,2000));
        view.setFixedSize(960,540);
        QApplication::sendEvent(view.renderWidget(),&changed);
        finish.release(4);
        QTRY_COMPARE(cache->pendingCount(),0);
        QTRY_COMPARE(view.pendingCovers(),0);
        QCOMPARE(sleeve(view,3).second->image.height(),height);
        QCOMPARE(sleeve(view,3).first,root);
        cache->setWorkers(2);
        view.hide();
        QVERIFY(view.setModel(asset));
        QCOMPARE(cache->pendingCount(),0);
        view.show();
        QTRY_COMPARE(cache->pendingCount(),0);
        QTRY_COMPARE(view.pendingCovers(),0);
        QCOMPARE(sleeve(view,3).second->source,a);
    }

    void realPrefetch()
    {
        QTemporaryDir dir;
        auto path=dir.filePath("remote.png");
        QVERIFY(numberedCover(3,{952,640}).save(path));
        auto items=sampleItems(300);
        items[121].coverPath=path;
        GltfLoader loader;
        QSemaphore entered,release;
        DvdSceneWidget view;
        view.setStreamMode(DvdSceneWidget::StreamMode::Predict);
        view.setFixedSize(1280,720);
        auto *canvas=view.renderWidget();
        canvas->setProgressiveEnabled(false);
        QVERIFY(view.setModel(loadDvdModel(loader).asset));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(view.setItems(items,false));
        view.scrollToIndex(80);
        auto *cache=view.findChild<CoverTextureCache *>();
        QVERIFY(cache);
        QTRY_COMPARE(cache->pendingCount(),0);
        QTest::qWait(250);
        cache->setWorkers(1,[&](QString){ entered.release(); release.tryAcquire(1,3000); });
        auto send=[&](QEvent::Type type,int x) {
            QPointF p(x,300);
            QMouseEvent event(type,p,canvas->mapToGlobal(p),type==QEvent::MouseMove ? Qt::NoButton : Qt::MiddleButton,
                type==QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MiddleButton,Qt::NoModifier);
            QApplication::sendEvent(canvas,&event);
        };
        send(QEvent::MouseButtonPress,900);
        const auto before=view.coverStatistics();
        for(int i=0;i<16;++i) send(QEvent::MouseMove,890-i%2);
        const auto after=view.coverStatistics();
        QCOMPARE(after.dragEvents-before.dragEvents,16);
        QVERIFY(after.plans-before.plans<16);
        send(QEvent::MouseButtonRelease,-1);
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(canvas,&leave);
        view.scrollToIndex(80);
        QTest::qWait(500);

        // Reserve the far target, then service only its queued completion.
        // No animation tick may move the shelf into the destination first.
        view.setShelfOffset(121*DvdShelfController::spacing);
        QVERIFY(entered.tryAcquire(1,1000));
        QCOMPARE(view.pendingCovers(),0);
        QVERIFY(!sleeve(view,121).first);
        const auto nodes=view.visibleItemCount();
        const auto revision=canvas->scene()->revision();
        auto drainWorker=[&] {
            release.release();
            QElapsedTimer deadline;
            deadline.start();
            while(cache->pendingCount() && deadline.elapsed()<3000) {
                QCoreApplication::sendPostedEvents(cache,QEvent::MetaCall);
                QThread::msleep(1);
            }
            QCOMPARE(cache->pendingCount(),0);
        };
        drainWorker();
        QVERIFY(cache->statistics().completed>0);
        QCOMPARE(canvas->scene()->revision(),revision);
        QCOMPARE(view.visibleItemCount(),nodes);
        view.scrollToIndex(80);
        QTest::qWait(500);
        const auto idleRevision=canvas->scene()->revision();
        const auto frames=canvas->statistics().submittedFrames;
        const auto uploads=canvas->statistics().textureUploadBytes;
        cache->beginBatch();
        cache->demand(path,{},256,CoverTextureCache::Kind::Spine,3,true,0,true);
        cache->endBatch();
        QVERIFY(entered.tryAcquire(1,1000));
        QCOMPARE(view.pendingCovers(),0);
        drainWorker();
        QTest::qWait(200);
        QCOMPARE(canvas->statistics().submittedFrames,frames);
        QCOMPARE(canvas->statistics().textureUploadBytes,uploads);
        QCOMPARE(canvas->scene()->revision(),idleRevision);
        cache->setWorkers(1);
        view.scrollToIndex(121);
        QTRY_COMPARE(view.pendingCovers(),0);
        QCOMPARE(sleeve(view,121).second->source,path);
        QCOMPARE(cache->statistics().prefetchHits,1);
        QCOMPARE(cache->statistics().decodes,2);
        qInfo()<<"CPU-only completions"<<cache->statistics().completed<<"reused"<<cache->statistics().prefetchHits
               <<"events"<<after.dragEvents-before.dragEvents<<"plans"<<after.plans-before.plans;
        canvas->setProgressiveEnabled(true);
        QTRY_VERIFY(canvas->statistics().submittedFrames>frames);
    }

    void widgetPreviewAndReturn()
    {
        QTemporaryDir dir;
        auto path=dir.filePath("sleeve.png");
        QVERIFY(numberedCover(3,{952,640}).save(path));
        GltfLoader loader;
        QSemaphore entered,release;
        DvdSceneWidget view;
        view.setStreamMode(DvdSceneWidget::StreamMode::Predict);
        view.setFixedSize(1280,720);
        QVERIFY(view.setModel(loadDvdModel(loader).asset));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto items=sampleItems(300);
        for(int i=199;i<=201;++i) items[i].coverPath=path;
        QVERIFY(view.setItems(items,false));
        auto *cache=view.findChild<CoverTextureCache *>();
        QVERIFY(cache);
        cache->beginBatch();
        cache->demand(path,{},256,CoverTextureCache::Kind::Spine,3,true,0,true);
        cache->endBatch();
        QTRY_COMPARE(cache->pendingCount(),0);
        cache->setWorkers(1,[&](QString){ entered.release(); release.tryAcquire(1,3000); });
        view.scrollToIndex(200);
        QVERIFY(entered.tryAcquire(1,2000));
        const auto [root,low]=sleeve(view,200);
        QVERIFY(root && low && low->bandStart>0);
        QCOMPARE(low->image.height(),256);
        QTest::qWait(300);
        QCOMPARE(sleeve(view,200).second,low);
        release.release();
        QTRY_COMPARE(view.pendingCovers(),0);
        QCOMPARE(sleeve(view,200).second->image.height(),640);
        QCOMPARE(sleeve(view,200).first,root);
        cache->setWorkers(2);
        using darkeye::motion::MotionLevel;
        for(auto level:{MotionLevel::Reduced,MotionLevel::Off}) {
            view.setMotionLevel(level);
            QVERIFY(view.focusItem(items[200].stableId));
            QTRY_COMPARE(view.pendingCovers(),0);
            for(int i:{199,200,201}) QCOMPARE(sleeve(view,i).second->bandStart,0.f);
            view.returnToShelf();
            QTRY_COMPARE(view.pendingCovers(),0);
            for(int i:{199,200,201}) QVERIFY(sleeve(view,i).second->bandStart>0);
            QCOMPARE(sleeve(view,200).first,root);
        }
        view.invalidateCover(path);
        view.purgeCoverCache();
        QTRY_COMPARE(cache->pendingCount(),0);
        QTRY_COMPARE(view.pendingCovers(),0);
        QCOMPARE(sleeve(view,200).second->source,path);
        view.hide();
        view.purgeCoverCache();
        QTRY_COMPARE(cache->pendingCount(),0);
        view.show();
        QTRY_COMPARE(view.pendingCovers(),0);
        QCOMPARE(sleeve(view,200).second->source,path);
    }

    void predictiveJump()
    {
        GltfLoader loader;
        DvdSceneWidget view;
        SyntheticInputOnly input;
        view.renderWidget()->installEventFilter(&input);
        view.setStreamMode(DvdSceneWidget::StreamMode::Predict);
        view.setFixedSize(1000,700);
        QVERIFY(view.setModel(loadDvdModel(loader).asset));
        auto items=sampleItems(1000);
        view.renderWidget()->setProgressiveEnabled(false);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        items[375].coverPath="unexpected";
        QVERIFY(view.setItems(items,false));
        view.scrollToIndex(6);
        view.scrollToIndex(750);
        QVERIFY(view.visibleItemCount()>0 && view.visibleItemCount()<60);
        QCOMPARE(view.coverStatistics().failures,0);
        QCOMPARE(view.pendingCovers(),0);
        QCOMPARE(view.coverStatistics().requests[3],0);
        QTRY_COMPARE(view.renderWidget()->statistics().geometryCount,4);
        QTRY_COMPARE(view.property("dvdWakeKind").toInt(),0);
        QTest::qWait(250);
        auto frames=view.renderWidget()->statistics().submittedFrames;
        const auto revision=view.renderWidget()->scene()->revision();
        QTest::qWait(200);
        QCOMPARE(view.renderWidget()->statistics().submittedFrames,frames);
        QCOMPARE(view.renderWidget()->scene()->revision(),revision);
    }

    void coverCacheDiscardsObsoleteRequests()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        CoverTextureCache cache;
        QSignalSpy ready(&cache, &CoverTextureCache::textureReady);
        const int decodeThreads = std::max(1, QThread::idealThreadCount());
        for (int index = 0; index < decodeThreads + 2; ++index)
            cache.request(temporary.filePath(QString::number(index)));
        const auto wanted = cache.request(temporary.filePath("wanted.png"));
        cache.retainRequests({wanted.key});

        QCOMPARE(cache.pendingCount(), decodeThreads + 1);
        QTRY_COMPARE(cache.pendingCount(), 0);
        QCOMPARE(ready.size(), 1);
        QCOMPARE(ready.first().first().toString(), wanted.key);
    }

    void shelfTextureUsesHeightAndReusesLiveImages()
    {
        QTemporaryDir directory;
        const auto path=directory.filePath("wide.png");
        QVERIFY(printedAtlas().save(path));
        CoverTextureCache cache;
        const auto key=cache.requestShelf(path,256).key;
        QTRY_COMPARE(cache.pendingCount(),0);
        auto live=cache.find(key);
        QVERIFY(live);
        QCOMPARE(live->image.size(),QSize(384,256));
        cache.clear();
        QCOMPARE(cache.bytes(),quint64(0));
        QCOMPARE(cache.requestShelf(path,256).texture,live);
        QCOMPARE(cache.pendingCount(),0);
        live.reset();
        QVERIFY(!cache.find(key));
        const auto small=cache.requestShelf(path,1024);
        QTRY_COMPARE(cache.pendingCount(),0);
        QVERIFY(cache.find(small.key));
        QCOMPARE(cache.find(small.key)->image.size(),QSize(1200,800));
    }

    void coversKeepSourceResolution()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        CoverTextureCache cache;
        QImage large(3072,1920,QImage::Format_RGBA8888);
        large.fill(Qt::red);
        const auto path=temporary.filePath("large.png");
        QVERIFY(large.save(path));
        const auto request=cache.requestOriginal(path,temporary.filePath("missing-alternate.png"),true);
        QTRY_COMPARE(cache.pendingCount(),0);
        QVERIFY(cache.find(request.key));
        QCOMPARE(cache.find(request.key)->image.size(),large.size());
        QVERIFY(cache.find(request.key)->preserveSourceResolution);
        QImage small(320,200,QImage::Format_RGBA8888);
        small.fill(Qt::blue);
        const auto smallPath=temporary.filePath("small.png");
        QVERIFY(small.save(smallPath));
        const auto smallRequest=cache.requestOriginal(smallPath);
        QTRY_COMPARE(cache.pendingCount(),0);
        QVERIFY(cache.find(smallRequest.key));
        QCOMPARE(cache.find(smallRequest.key)->image.size(),small.size());
        QVERIFY(cache.find(smallRequest.key)->preserveSourceResolution);
        QCOMPARE(cache.requestOriginal(path).texture,cache.find(request.key));
    }

    void hoverSoundsFollowCaseMotion()
    {
        using Sound = DvdInteractionController::Sound;
        Scene scene;
        DvdCaseFactory factory(model());
        const auto items=sampleItems(2);
        std::map<QString,DvdCaseInstance> cases;
        for(int index=0;index<items.size();++index)
            cases.emplace(items[index].stableId,factory.create(scene,items[index],index,{}));
        QList<Sound> played;
        DvdInteractionController interaction(scene,cases,[&](Sound sound) { played.append(sound); });
        const auto first=items[0].stableId;
        const auto second=items[1].stableId;

        interaction.hover(first,0);
        interaction.hover(first,0.02);
        QCOMPARE(played,QList<Sound>{Sound::HoverOut});
        interaction.hover(second,0.04);
        interaction.hover({},0.06);
        interaction.hover({},0.08);
        QCOMPARE(played,(QList<Sound>{Sound::HoverOut,Sound::HoverIn,Sound::HoverOut,Sound::HoverIn}));

        interaction.hover(second,0.10);
        played.clear();
        QVERIFY(interaction.select(second,Camera{},0.12));
        interaction.hover(second,0.14);
        interaction.hover({},0.16);
        QCOMPARE(played,QList<Sound>{Sound::Pull});
    }

    void soundFollowsCaseMotion()
    {
        using Sound = DvdInteractionController::Sound;
        Scene scene;
        DvdCaseFactory factory(model());
        const auto item=sampleItems(1).first();
        std::map<QString,DvdCaseInstance> cases;
        cases.emplace(item.stableId,factory.create(scene,item,0,{}));
        QList<Sound> played;
        DvdInteractionController interaction(scene,cases,[&](Sound sound) { played.append(sound); });
        Camera camera;

        QVERIFY(!interaction.select(QStringLiteral("missing"),camera,0));
        QVERIFY(interaction.select(item.stableId,camera,0));
        QVERIFY(interaction.select(item.stableId,camera,0.1));
        interaction.toggleOpen(0.1);
        QCOMPARE(played,QList<Sound>{Sound::Pull});

        interaction.advance(camera,0.2);
        interaction.advance(camera,0.6);
        interaction.toggleOpen(0.7);
        interaction.advance(camera,1.14);
        QCOMPARE(played,QList<Sound>{Sound::Pull});
        interaction.advance(camera,1.16);
        QCOMPARE(played,(QList<Sound>{Sound::Pull,Sound::Open}));

        interaction.closeToBack(1.3);
        interaction.advance(camera,1.64);
        QCOMPARE(played,(QList<Sound>{Sound::Pull,Sound::Open}));
        interaction.advance(camera,1.66);
        QCOMPARE(played,(QList<Sound>{Sound::Pull,Sound::Open,Sound::Close}));

        interaction.toggleOpen(1.9);
        interaction.advance(camera,2.41);
        interaction.toggleOpen(2.5);
        interaction.returnToShelf(2.6);
        QCOMPARE(played,(QList<Sound>{Sound::Pull,Sound::Open,Sound::Close,Sound::Open}));
        interaction.advance(camera,2.96);
        QCOMPARE(played,(QList<Sound>{Sound::Pull,Sound::Open,Sound::Close,Sound::Open,Sound::Close}));

        interaction.reset();
        played.clear();
        QVERIFY(interaction.select(item.stableId,camera,3));
        interaction.advance(camera,3.2);
        interaction.advance(camera,3.6);
        interaction.toggleOpen(3.7);
        interaction.returnToShelf(3.8,3.0f);
        interaction.returnToShelf(3.9);
        interaction.advance(camera,3.91);
        QCOMPARE(played,QList<Sound>{Sound::Pull});
        interaction.advance(camera,3.92);
        QCOMPARE(played,(QList<Sound>{Sound::Pull,Sound::Close}));
        interaction.advance(camera,4.14);
        QCOMPARE(played,(QList<Sound>{Sound::Pull,Sound::Close}));
        interaction.advance(camera,4.15);
        QCOMPARE(played,(QList<Sound>{Sound::Pull,Sound::Close,Sound::Insert}));
        interaction.advance(camera,4.50);
        QCOMPARE(played.count(Sound::Insert),1);

        played.clear();
        QVERIFY(interaction.select(item.stableId,camera,5.0));
        interaction.advance(camera,5.2);
        interaction.advance(camera,5.6);
        interaction.returnToShelf(5.7);
        interaction.advance(camera,6.03);
        QCOMPARE(played,(QList<Sound>{Sound::Pull,Sound::Insert}));
    }

    void returnAlignsBeforeInsertion_data()
    {
        QTest::addColumn<double>("openSeconds");
        QTest::addColumn<float>("closeSpeed");
        QTest::newRow("closed")<<0.0<<1.0f;
        QTest::newRow("open")<<0.6<<1.0f;
        QTest::newRow("interrupted-opening")<<0.1<<1.0f;
        QTest::newRow("wheel-fast-close")<<0.6<<3.0f;
    }

    void returnAlignsBeforeInsertion()
    {
        QFETCH(double,openSeconds);
        QFETCH(float,closeSpeed);
        Scene scene;
        std::map<QString,DvdCaseInstance> cases;
        const auto item=sampleItems(1).first();
        DvdCaseFactory factory(model());
        cases.emplace(item.stableId,factory.create(scene,item,0,{}));
        const auto &instance=cases.at(item.stableId);
        DvdInteractionController interaction(scene,cases);
        Camera camera;
        camera.distance=0.25f;
        camera.target={0,0.1f,0};
        QVERIFY(interaction.select(item.stableId,camera,0));
        interaction.advance(camera,0.2);
        interaction.advance(camera,0.6);
        double returnTime=1;
        if(openSeconds>0) {
            interaction.toggleOpen(0.7);
            returnTime=0.7+openSeconds;
            interaction.advance(camera,returnTime);
        }
        const auto focused=scene.node(instance.root)->transform;
        interaction.returnToShelf(returnTime,closeSpeed);
        const double closeEnd=returnTime+(openSeconds>0?0.35/closeSpeed:0);
        if(openSeconds>0) {
            interaction.advance(camera,closeEnd-0.01);
            QCOMPARE(scene.node(instance.root)->transform.translation,focused.translation);
        }
        interaction.advance(camera,closeEnd+0.23);
        const auto aligned=scene.node(instance.root)->transform;
        QVERIFY((aligned.translation-(instance.home.translation+QVector3D(0,0,0.14f))).length()<1e-5f);
        QVERIFY(std::abs(QQuaternion::dotProduct(aligned.rotation,instance.home.rotation))>0.99999f);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Returning);
        interaction.advance(camera,closeEnd+0.31);
        const auto inserting=scene.node(instance.root)->transform;
        QCOMPARE(inserting.translation.x(),instance.home.translation.x());
        QCOMPARE(inserting.translation.y(),instance.home.translation.y());
        QVERIFY(inserting.translation.z()>instance.home.translation.z());
        interaction.advance(camera,closeEnd+0.41);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Idle);
        QCOMPARE(scene.node(instance.root)->transform.translation,instance.home.translation);
    }

    void switchingCasesReturnsOldBoxAlongDepth()
    {
        using Sound=DvdInteractionController::Sound;
        Scene scene;
        DvdCaseFactory factory(model());
        const auto items=sampleItems(3);
        std::map<QString,DvdCaseInstance> cases;
        for(int index=0;index<items.size();++index)
            cases.emplace(items[index].stableId,factory.create(scene,items[index],index,{}));
        QList<Sound> played;
        DvdInteractionController interaction(scene,cases,[&](Sound sound) { played.append(sound); });
        Camera camera;
        camera.distance=0.25f;
        camera.target={0,0.1f,0};
        const auto &first=cases.at(items[0].stableId);
        const auto &second=cases.at(items[1].stableId);
        QVERIFY(interaction.select(first.stableId,camera,0));
        interaction.advance(camera,0.2);
        interaction.advance(camera,0.6);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Focused);
        interaction.toggleOpen(0.7);
        interaction.advance(camera,1.2);
        QVERIFY(first.expanded);
        const auto startPose=scene.node(first.root)->transform;
        played.clear();
        QVERIFY(interaction.select(second.stableId,camera,1.2));
        QCOMPARE(interaction.selectedId(),second.stableId);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Focusing);
        QCOMPARE(played,QList<Sound>{Sound::Pull});
        const auto aligned=first.home.translation+QVector3D(0,0,0.14f);

        // Closed case stays frozen until alignment starts; selection B does not
        // pull the old box toward the camera.
        interaction.advance(camera,1.27);
        QVERIFY((scene.node(first.root)->transform.translation-startPose.translation).length()<1e-5f);

        // Alignment is still in progress before 280 ms: not yet inserted.
        interaction.advance(camera,1.41);
        const auto aligning=scene.node(first.root)->transform;
        QVERIFY((aligning.translation-first.home.translation).length()>0.02f);
        QVERIFY(aligning.translation.z()>first.home.translation.z()+0.05f);
        for(const auto hinge:{first.back,first.spine,first.front}) {
            const auto rotation=scene.node(hinge)->transform.rotation;
            QVERIFY(std::abs(QQuaternion::dotProduct(rotation,QQuaternion()))>0.99999f);
        }
        QVERIFY(played.contains(Sound::Close));
        const auto secondPose=scene.node(second.root)->transform;
        QVERIFY((secondPose.translation-second.home.translation).length()>0.02f);

        // At 280 ms the old box is aligned outside the shelf and starts its
        // straight depth insertion.
        interaction.advance(camera,1.48);
        const auto insertedStart=scene.node(first.root)->transform;
        QVERIFY((insertedStart.translation-aligned).length()<1e-5f);
        QCOMPARE(insertedStart.translation.x(),first.home.translation.x());
        QCOMPARE(insertedStart.translation.y(),first.home.translation.y());
        QVERIFY(std::abs(QQuaternion::dotProduct(insertedStart.rotation,first.home.rotation))>0.99999f);
        QCOMPARE(played.count(Sound::Pull),1);
        QCOMPARE(played.count(Sound::Close),1);
        QCOMPARE(played.count(Sound::Insert),1);

        interaction.advance(camera,1.54);
        const auto inserting=scene.node(first.root)->transform;
        QCOMPARE(inserting.translation.x(),first.home.translation.x());
        QCOMPARE(inserting.translation.y(),first.home.translation.y());
        QVERIFY(std::abs(QQuaternion::dotProduct(inserting.rotation,first.home.rotation))>0.99999f);
        QVERIFY(inserting.translation.z()<aligned.z()-1e-4f);
        QVERIFY(inserting.translation.z()>first.home.translation.z()+1e-4f);

        interaction.advance(camera,1.61);
        QCOMPARE(scene.node(first.root)->transform.translation,first.home.translation);
        QVERIFY(!first.expanded);
        QVERIFY(!scene.node(first.disc)->visible);
        interaction.advance(camera,1.7);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Focused);
        QCOMPARE(interaction.selectedId(),second.stableId);
        QCOMPARE(played.count(Sound::Insert),1);
        QCOMPARE(scene.node(first.root)->transform.translation,first.home.translation);
    }

    void rapidSwitchingKeepsLatestSelection()
    {
        Scene scene;
        DvdCaseFactory factory(model());
        const auto items=sampleItems(3);
        std::map<QString,DvdCaseInstance> cases;
        for(int index=0;index<items.size();++index)
            cases.emplace(items[index].stableId,factory.create(scene,items[index],index,{}));
        DvdInteractionController interaction(scene,cases);
        Camera camera;
        camera.distance=0.25f;
        camera.target={0,0.1f,0};
        const auto &a=cases.at(items[0].stableId);
        const auto &b=cases.at(items[1].stableId);
        const auto &c=cases.at(items[2].stableId);

        QVERIFY(interaction.select(a.stableId,camera,0));
        interaction.advance(camera,0.2);
        interaction.advance(camera,0.6);
        QVERIFY(interaction.select(b.stableId,camera,1.0));
        interaction.advance(camera,1.05);
        QVERIFY(interaction.select(c.stableId,camera,1.1));
        QCOMPARE(interaction.selectedId(),c.stableId);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Focusing);
        // A completes at 1.4 while C is still focusing; completion must not
        // clear or rewrite the newer selection.
        interaction.advance(camera,1.4);
        QCOMPARE(interaction.selectedId(),c.stableId);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Focusing);
        QCOMPARE(scene.node(a.root)->transform.translation,a.home.translation);
        QVERIFY((scene.node(c.root)->transform.translation-c.home.translation).length()>0.02f);
        QVERIFY(scene.node(b.root)->transform.translation.z()>b.home.translation.z()+0.01f);
        interaction.advance(camera,1.51);
        QCOMPARE(interaction.selectedId(),c.stableId);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Focusing);
        QCOMPARE(scene.node(b.root)->transform.translation,b.home.translation);
        QCOMPARE(scene.node(a.root)->transform.translation,a.home.translation);
        interaction.advance(camera,1.7);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Focused);
        QCOMPARE(interaction.selectedId(),c.stableId);
    }

    void reselectingReturningBoxContinuesFromCurrentPose()
    {
        Scene scene;
        DvdCaseFactory factory(model());
        const auto items=sampleItems(2);
        std::map<QString,DvdCaseInstance> cases;
        for(int index=0;index<items.size();++index)
            cases.emplace(items[index].stableId,factory.create(scene,items[index],index,{}));
        DvdInteractionController interaction(scene,cases);
        Camera camera;
        camera.distance=0.25f;
        camera.target={0,0.1f,0};
        const auto &a=cases.at(items[0].stableId);
        const auto &b=cases.at(items[1].stableId);

        QVERIFY(interaction.select(a.stableId,camera,0));
        interaction.advance(camera,0.2);
        interaction.advance(camera,0.6);
        QVERIFY(interaction.select(b.stableId,camera,1.0));
        interaction.advance(camera,1.15);
        const auto beforeReselect=scene.node(a.root)->transform;
        QVERIFY((beforeReselect.translation-a.home.translation).length()>0.02f);
        QVERIFY(interaction.select(a.stableId,camera,1.15));
        const auto afterReselect=scene.node(a.root)->transform;
        QVERIFY((afterReselect.translation-beforeReselect.translation).length()<1e-5f);
        QVERIFY(std::abs(QQuaternion::dotProduct(afterReselect.rotation,beforeReselect.rotation))>0.99999f);
        QCOMPARE(interaction.selectedId(),a.stableId);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Focusing);

        // The canceled old trajectory no longer drags A into the shelf; the new
        // selection pulls it to the shelf-front pose and then focuses.
        interaction.advance(camera,1.35);
        const auto pulled=scene.node(a.root)->transform;
        const auto expectedPull=a.home.translation+QVector3D(0,0,0.14f);
        QVERIFY((pulled.translation-expectedPull).length()<1e-4f);
        interaction.advance(camera,1.56);
        QCOMPARE(scene.node(b.root)->transform.translation,b.home.translation);
        interaction.advance(camera,1.7);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Focused);
        QCOMPARE(interaction.selectedId(),a.stableId);
        QVERIFY((scene.node(a.root)->transform.translation-a.home.translation).length()>0.02f);
    }

    void interruptedOpenAndPullResumeWithoutJumps()
    {
        Scene scene;
        DvdCaseFactory factory(model());
        const auto items=sampleItems(2);
        std::map<QString,DvdCaseInstance> cases;
        for(int index=0;index<items.size();++index)
            cases.emplace(items[index].stableId,factory.create(scene,items[index],index,{}));
        DvdInteractionController interaction(scene,cases);
        Camera camera;
        camera.distance=0.25f;
        camera.target={0,0.1f,0};
        const auto &a=cases.at(items[0].stableId);
        const auto &b=cases.at(items[1].stableId);

        // Half-open case: hinges close while the root begins aligning, with no
        // pose jump at the switch and consistent final hinge/disc state.
        QVERIFY(interaction.select(a.stableId,camera,0));
        interaction.advance(camera,0.2);
        interaction.advance(camera,0.6);
        interaction.toggleOpen(0.7);
        interaction.advance(camera,0.85);
        const auto rootBefore=scene.node(a.root)->transform;
        QVERIFY(interaction.select(b.stableId,camera,0.85));
        const auto rootAfter=scene.node(a.root)->transform;
        QVERIFY((rootAfter.translation-rootBefore.translation).length()<1e-5f);
        interaction.advance(camera,1.0);
        for(const auto hinge:{a.back,a.spine,a.front}) {
            const auto rotation=scene.node(hinge)->transform.rotation;
            QVERIFY(std::abs(QQuaternion::dotProduct(rotation,QQuaternion()))>0.99999f);
        }
        QVERIFY(!a.expanded);
        QVERIFY(!scene.node(a.disc)->visible);
        interaction.advance(camera,1.35);
        QCOMPARE(scene.node(a.root)->transform.translation,a.home.translation);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Focusing);
        interaction.advance(camera,1.7);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Focused);
        QCOMPARE(interaction.selectedId(),b.stableId);

        // Pull-out interruption: old case freezes at its current pose rather
        // than completing the focus move toward the camera.
        Scene pullScene;
        std::map<QString,DvdCaseInstance> pullCases;
        for(int index=0;index<items.size();++index)
            pullCases.emplace(items[index].stableId,factory.create(pullScene,items[index],index,{}));
        DvdInteractionController pullInteraction(pullScene,pullCases);
        const auto &pullA=pullCases.at(items[0].stableId);
        const auto &pullB=pullCases.at(items[1].stableId);
        QVERIFY(pullInteraction.select(pullA.stableId,camera,0));
        pullInteraction.advance(camera,0.08);
        const auto pullBefore=pullScene.node(pullA.root)->transform;
        QVERIFY(pullInteraction.select(pullB.stableId,camera,0.08));
        pullInteraction.advance(camera,0.15);
        const auto frozen=pullScene.node(pullA.root)->transform;
        QVERIFY((frozen.translation-pullBefore.translation).length()<1e-5f);
        pullInteraction.advance(camera,0.36);
        const auto aligned=pullA.home.translation+QVector3D(0,0,0.14f);
        QVERIFY((pullScene.node(pullA.root)->transform.translation-aligned).length()<1e-5f);
        pullInteraction.advance(camera,0.49);
        QCOMPARE(pullScene.node(pullA.root)->transform.translation,pullA.home.translation);
        pullInteraction.advance(camera,0.65);
        QCOMPARE(pullInteraction.state(),DvdInteractionController::State::Focused);
        QCOMPARE(pullInteraction.selectedId(),pullB.stableId);
    }

    void insertingCaseFollowsMovedSlot()
    {
        using Sound=DvdInteractionController::Sound;
        Scene scene;
        DvdCaseFactory factory(model());
        const auto items=sampleItems(2);
        std::map<QString,DvdCaseInstance> cases;
        for(int index=0;index<items.size();++index)
            cases.emplace(items[index].stableId,factory.create(scene,items[index],index,{}));
        QList<Sound> played;
        DvdInteractionController interaction(scene,cases,[&](Sound sound) { played.append(sound); });
        Camera camera;
        camera.distance=0.25f;
        camera.target={0,0.1f,0};
        auto &a=cases.at(items[0].stableId);
        const auto &b=cases.at(items[1].stableId);
        QVERIFY(interaction.select(a.stableId,camera,0));
        interaction.advance(camera,0.2);
        interaction.advance(camera,0.6);
        interaction.toggleOpen(0.7);
        interaction.advance(camera,1.15);
        QVERIFY(a.expanded);
        played.clear();

        // Switch to B: the displaced A close/align/insert phases run in the
        // traditional 0.14/0.20/0.12 offsets, so 1.30..1.36 is inside insert.
        QVERIFY(interaction.select(b.stableId,camera,1.2));
        interaction.advance(camera,1.50);
        const auto localPose=[&] {
            const auto &home=a.home;
            const auto pose=scene.node(a.root)->transform;
            return home.rotation.conjugated().rotatedVector(pose.translation-home.translation);
        };
        const auto assertAligned=[&] {
            const auto pose=scene.node(a.root)->transform;
            const auto &home=a.home;
            QVERIFY(std::abs(localPose().x())<1e-4f);
            QVERIFY(std::abs(QQuaternion::dotProduct(pose.rotation.normalized(),
                                                      home.rotation.normalized()))>0.99999f);
        };
        assertAligned();
        float previousDepth=localPose().z();
        QVERIFY(previousDepth>0.0f);

        // First slot move at 300ms into the displaced switch (insert active).
        const QVector3D beforeFirstMove=localPose();
        auto moved=a.home;
        moved.translation.setX(moved.translation.x()-0.09f);
        moved.translation.setY(moved.translation.y()+0.012f);
        moved.rotation=(QQuaternion::fromAxisAndAngle(0,1,0,7)*moved.rotation).normalized();
        interaction.setHome(a,moved);
        interaction.advance(camera,1.50);
        assertAligned();
        QVERIFY((localPose()-beforeFirstMove).length()<1e-4f);
        previousDepth=localPose().z();

        // Second move at 330ms keeps the same local lateral/rotation relation.
        interaction.advance(camera,1.53);
        assertAligned();
        QVERIFY(localPose().z()<=previousDepth+1e-5f);
        previousDepth=localPose().z();
        const QVector3D beforeSecondMove=localPose();
        auto movedAgain=a.home;
        movedAgain.translation.setX(movedAgain.translation.x()+0.07f);
        movedAgain.translation.setY(movedAgain.translation.y()-0.01f);
        movedAgain.rotation=(QQuaternion::fromAxisAndAngle(0,0,1,-4)*movedAgain.rotation).normalized();
        interaction.setHome(a,movedAgain);
        interaction.advance(camera,1.53);
        assertAligned();
        QVERIFY((localPose()-beforeSecondMove).length()<1e-4f);

        // Depth remains monotonic through 360ms and lands on the current slot.
        interaction.advance(camera,1.56);
        assertAligned();
        QVERIFY(localPose().z()<previousDepth-1e-4f);
        previousDepth=localPose().z();
        interaction.advance(camera,1.61);
        QCOMPARE(scene.node(a.root)->transform.translation,movedAgain.translation);
        QVERIFY(std::abs(QQuaternion::dotProduct(scene.node(a.root)->transform.rotation,
                                                  movedAgain.rotation))>0.99999f);
        QCOMPARE(played.count(Sound::Close),1);
        QCOMPARE(played.count(Sound::Insert),1);

        // Crossing 500ms later does not replay completion sounds or move the
        // returned case, while the new selection settles normally.
        const auto returned=scene.node(a.root)->transform;
        interaction.advance(camera,2.11);
        QCOMPARE(played.count(Sound::Close),1);
        QCOMPARE(played.count(Sound::Insert),1);
        QCOMPARE(scene.node(a.root)->transform.translation,returned.translation);
        QCOMPARE(interaction.selectedId(),b.stableId);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Focused);
    }

    void returnTrajectoriesHandleHomeChangesDeletionAndLargeSteps()
    {
        using Sound=DvdInteractionController::Sound;
        Camera camera;
        camera.distance=0.25f;
        camera.target={0,0.1f,0};
        const auto items=sampleItems(3);

        // Scroll/reorder updates retarget a moving return to the latest home.
        {
            Scene scene;
            DvdCaseFactory factory(model());
            std::map<QString,DvdCaseInstance> cases;
            for(int index=0;index<items.size();++index)
                cases.emplace(items[index].stableId,factory.create(scene,items[index],index,{}));
            DvdInteractionController interaction(scene,cases);
            auto &a=cases.at(items[0].stableId);
            QVERIFY(interaction.select(a.stableId,camera,0));
            interaction.advance(camera,0.2);
            interaction.advance(camera,0.6);
            QVERIFY(interaction.select(cases.at(items[1].stableId).stableId,camera,1.0));
            interaction.advance(camera,1.1);
            auto scrolled=a.home;
            scrolled.translation.setX(scrolled.translation.x()-0.1f);
            interaction.setHome(a,scrolled);
            interaction.advance(camera,1.28);
            auto aligned=scene.node(a.root)->transform;
            QVERIFY(std::abs(aligned.translation.x()-scrolled.translation.x())<1e-5f);
            QVERIFY(std::abs(aligned.translation.z()-(scrolled.translation.z()+0.14f))<1e-5f);
            interaction.advance(camera,1.34);
            auto reordered=scrolled;
            reordered.translation.setX(reordered.translation.x()+0.05f);
            interaction.setHome(a,reordered);
            interaction.advance(camera,1.42);
            QVERIFY((scene.node(a.root)->transform.translation-reordered.translation).length()<1e-5f);
        }

        // Deleting a returning old case with a fading node must clear its
        // trajectory and sound cues without touching the current selection.
        {
            Scene scene;
            DvdCaseFactory factory(model());
            std::map<QString,DvdCaseInstance> cases;
            for(int index=0;index<items.size();++index)
                cases.emplace(items[index].stableId,factory.create(scene,items[index],index,{}));
            QList<Sound> played;
            DvdInteractionController interaction(scene,cases,[&](Sound sound) { played.append(sound); });
            auto &a=cases.at(items[0].stableId);
            QVERIFY(interaction.select(a.stableId,camera,0));
            interaction.advance(camera,0.2);
            interaction.advance(camera,0.6);
            interaction.toggleOpen(0.7);
            interaction.advance(camera,1.2);
            played.clear();
            const auto root=a.root;
            const QString oldId=a.stableId;
            const auto oldRoot=scene.node(root)->transform;
            QVERIFY(interaction.select(cases.at(items[1].stableId).stableId,camera,1.2));
            // Remove the case record but keep its scene nodes alive like a fade.
            cases.erase(oldId);
            interaction.advance(camera,1.9);
            QCOMPARE(scene.node(root)->transform.translation,oldRoot.translation);
            QCOMPARE(played.count(Sound::Close),0);
            QCOMPARE(played.count(Sound::Insert),0);
            QCOMPARE(played.count(Sound::Pull),1);
        }

        // One frame crossing all deadlines still lands at home and plays each
        // phase sound once.
        {
            Scene scene;
            DvdCaseFactory factory(model());
            std::map<QString,DvdCaseInstance> cases;
            for(int index=0;index<items.size();++index)
                cases.emplace(items[index].stableId,factory.create(scene,items[index],index,{}));
            QList<Sound> played;
            DvdInteractionController interaction(scene,cases,[&](Sound sound) { played.append(sound); });
            auto &a=cases.at(items[0].stableId);
            auto &b=cases.at(items[1].stableId);
            QVERIFY(interaction.select(a.stableId,camera,0));
            interaction.advance(camera,0.2);
            interaction.advance(camera,0.6);
            played.clear();
            QVERIFY(interaction.select(b.stableId,camera,1.0));
            interaction.advance(camera,1.5);
            QCOMPARE(scene.node(a.root)->transform.translation,a.home.translation);
            QCOMPARE(played.count(Sound::Insert),1);
            QCOMPARE(played.count(Sound::Pull),1);
            QCOMPARE(interaction.selectedId(),b.stableId);
            interaction.advance(camera,1.8);
            QCOMPARE(interaction.state(),DvdInteractionController::State::Focused);
            QVERIFY(!interaction.active());
        }

        // An expanded old box interrupted by one large frame still closes,
        // inserts and suppresses its disc, with Close before Insert.
        {
            Scene scene;
            DvdCaseFactory factory(model());
            std::map<QString,DvdCaseInstance> cases;
            for(int index=0;index<items.size();++index)
                cases.emplace(items[index].stableId,factory.create(scene,items[index],index,{}));
            QList<Sound> played;
            DvdInteractionController interaction(scene,cases,[&](Sound sound) { played.append(sound); });
            auto &a=cases.at(items[0].stableId);
            QVERIFY(interaction.select(a.stableId,camera,0));
            interaction.advance(camera,0.2);
            interaction.advance(camera,0.6);
            interaction.toggleOpen(0.7);
            interaction.advance(camera,1.2);
            QVERIFY(a.expanded);
            played.clear();
            QVERIFY(interaction.select(cases.at(items[1].stableId).stableId,camera,1.2));
            interaction.advance(camera,1.7);
            QCOMPARE(scene.node(a.root)->transform.translation,a.home.translation);
            QVERIFY(!a.expanded);
            QVERIFY(!scene.node(a.disc)->visible);
            QCOMPARE(played.count(Sound::Close),1);
            QCOMPARE(played.count(Sound::Insert),1);
            QVERIFY(played.indexOf(Sound::Close)<played.indexOf(Sound::Insert));
        }

        // Replacing an instance with the same stable id drops the old root's
        // trajectory without moving the replacement case.
        {
            Scene scene;
            DvdCaseFactory factory(model());
            std::map<QString,DvdCaseInstance> cases;
            for(int index=0;index<items.size();++index)
                cases.emplace(items[index].stableId,factory.create(scene,items[index],index,{}));
            DvdInteractionController interaction(scene,cases);
            const QString id=items[0].stableId;
            QVERIFY(interaction.select(id,camera,0));
            interaction.advance(camera,0.2);
            interaction.advance(camera,0.6);
            QVERIFY(interaction.select(cases.at(items[1].stableId).stableId,camera,1.0));
            interaction.advance(camera,1.1);
            cases.erase(id);
            auto replacement=factory.create(scene,items[0],0,{});
            const auto replacementRoot=replacement.root;
            const auto replacementHome=replacement.home;
            cases.emplace(id,std::move(replacement));
            interaction.advance(camera,1.5);
            QCOMPARE(scene.node(replacementRoot)->transform.translation,replacementHome.translation);
            QCOMPARE(interaction.selectedId(),items[1].stableId);
        }
    }

    void displacedReturnKeepsOldCaseLoadedThenReleasesIt()
    {
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        DvdSceneWidget view;
        view.resize(900,650);
        QVERIFY(view.setModel(loaded.asset));
        QVERIFY(view.setItems(sampleItems(40)));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.scrollToIndex(0);
        QVERIFY(view.focusItem(QStringLiteral("dvd-0")));
        QTRY_COMPARE_WITH_TIMEOUT(view.state(),DvdInteractionController::State::Focused,3000);
        const auto scene=view.renderWidget()->scene();
        const auto caseRoot=[&](const QString &id) -> NodeId {
            for(const auto &part:scene->renderItems()) {
                const auto *node=scene->node(part.node);
                while(node && node->name!=id) node=scene->node(node->parent);
                if(node) return node->id;
            }
            return 0;
        };
        const auto oldRoot=caseRoot(QStringLiteral("dvd-0"));
        QVERIFY(oldRoot);
        QSignalSpy selections(&view,&DvdSceneWidget::selectionChanged);
        QVERIFY(view.focusItem(QStringLiteral("dvd-39")));
        QCOMPARE(view.selectedId(),QStringLiteral("dvd-39"));
        // The old off-screen case stays resident while its independent return
        // trajectory is active even though it is outside the retain range.
        QVERIFY(scene->node(oldRoot));
        QTRY_COMPARE_WITH_TIMEOUT(view.state(),DvdInteractionController::State::Focused,3000);
        QTRY_VERIFY_WITH_TIMEOUT(!scene->node(oldRoot),3000);
        QCOMPARE(selections.count(),1);
        QCOMPARE(selections.last().at(0).toString(),QStringLiteral("dvd-39"));

        // A queued open request must not open the old case or the new one
        // after fast switching.
        view.scrollToIndex(5);
        QVERIFY(view.focusItem(QStringLiteral("dvd-5")));
        QCoreApplication::processEvents();
        view.toggleOpen();
        QVERIFY(view.focusItem(QStringLiteral("dvd-6")));
        QTRY_COMPARE_WITH_TIMEOUT(view.state(),DvdInteractionController::State::Focused,3000);
        QVERIFY(!view.isExpanded());
        QCOMPARE(view.selectedId(),QStringLiteral("dvd-6"));
    }

    void shelfPoseRemainsStableAcrossRefreshAndReturn()
    {
        DvdSceneWidget view;
        QVERIFY(view.setModel(model()));
        auto items=sampleItems(10);
        QVERIFY(view.setItems(items));
        const auto scene=view.renderWidget()->scene();
        const auto findRoot=[&](const QString &name) {
            for(const auto &item:scene->renderItems())
                for(auto *node=scene->node(item.node);node;node=scene->node(node->parent))
                    if(node->name==name) return node->id;
            return NodeId(0);
        };
        const auto root=findRoot("dvd-5");
        QVERIFY(root);
        const auto original=scene->node(root)->transform;
        const auto nominal=DvdCaseFactory::shelfTransform(5);
        const float depthOffset=original.translation.z()-nominal.translation.z();
        QVERIFY(depthOffset>=0 && depthOffset<=0.0015f);
        const float pitch=original.rotation.toEulerAngles().x();
        QVERIFY(std::abs(pitch)<=0.30001f);
        const auto neighborRoot=findRoot("dvd-6");
        QVERIFY(neighborRoot);
        const auto neighbor=scene->node(neighborRoot)->transform;
        QVERIFY(neighbor.translation.z()!=original.translation.z());
        QVERIFY(neighbor.rotation!=original.rotation);
        QVERIFY(std::abs(neighbor.translation.x()-original.translation.x()-DvdShelfController::spacing)<1e-6f);
        // Explicit refresh used to overwrite the pivot-adjusted home pose.
        QVERIFY(view.setItems(items));
        QCOMPARE(scene->node(root)->transform.translation,original.translation);
        QCOMPARE(scene->node(root)->transform.rotation,original.rotation);
        const float originalShelfOffset=view.shelfOffset();
        std::swap(items[5].displayOrder,items[6].displayOrder);
        QVERIFY(view.setItems(items));
        QVERIFY(std::abs(scene->node(root)->transform.translation.x()+view.shelfOffset()
            -original.translation.x()-originalShelfOffset
            -DvdShelfController::spacing)<1e-6f);
        QCOMPARE(scene->node(root)->transform.translation.z(),original.translation.z());
        QCOMPARE(scene->node(root)->transform.rotation,original.rotation);
        std::swap(items[5].displayOrder,items[6].displayOrder);
        QVERIFY(view.setItems(items));
        view.resize(800,600);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTest::mouseMove(view.renderWidget(),QPoint(1,1));
        for(int i=0;i<2;++i) {
            QVERIFY(view.focusItem("dvd-5"));
            QTRY_COMPARE_WITH_TIMEOUT(view.state(),DvdInteractionController::State::Focused,3000);
            if(i==1) { view.toggleOpen(); QTest::qWait(550); }
            view.returnToShelf();
            QTRY_COMPARE_WITH_TIMEOUT(view.state(),DvdInteractionController::State::Idle,3000);
            QCOMPARE(scene->node(root)->transform.translation,original.translation);
            QCOMPARE(scene->node(root)->transform.rotation,original.rotation);
        }
    }

    void interruptionAndRestore()
    {
        const auto asset=model();
        QVERIFY(asset);
        Scene scene;
        std::map<QString,DvdCaseInstance> cases;
        DvdCaseFactory factory(asset);
        const auto items=sampleItems(2);
        cases.emplace(items[0].stableId,factory.create(scene,items[0],0,{}));
        cases.emplace(items[1].stableId,factory.create(scene,items[1],1,{}));
        DvdInteractionController interaction(scene,cases);
        Camera camera;
        camera.distance=0.25f;
        camera.target={0,0.1f,0};
        for(int i=0;i<20;++i) {
            const double start=i*3;
            QVERIFY(interaction.select(items[0].stableId,camera,start));
            interaction.advance(camera,start+0.2);
            QVERIFY(interaction.select(items[1].stableId,camera,start+0.25));
            interaction.advance(camera,start+0.5);
            interaction.advance(camera,start+0.9);
            QCOMPARE(interaction.state(),DvdInteractionController::State::Focused);
            // The original QML inner pivot is translated before rotation.
            const auto rootTransform=scene.node(cases.at(items[1].stableId).root)->transform;
            const auto pivotWorld=rootTransform.matrix().map(QVector3D(-0.006707f,0,-0.000293f));
            const float focusY=camera.target.y()+DvdInteractionController::focusVerticalOffset;
            QVERIFY((pivotWorld-QVector3D(0.0075f,focusY,0.05f)).length()<1e-5f);
            interaction.toggleOpen(start+1);
            interaction.advance(camera,start+1.15);
            interaction.returnToShelf(start+1.2);
            interaction.advance(camera,start+2.3);
            QCOMPARE(interaction.state(),DvdInteractionController::State::Idle);
            for(const auto &[_,instance]:cases) {
                QCOMPARE(scene.node(instance.root)->transform.translation,instance.home.translation);
                QCOMPARE(scene.node(instance.root)->transform.rotation,instance.home.rotation);
            }
        }
    }

    void actualShelfSelectionOpenReturnAndVirtualization()
    {
        DvdSceneWidget view;
        view.setFixedSize(1000,700);
        GltfLoader loader;
        const auto loaded=loadDvdModel(loader);
        QVERIFY2(loaded,qPrintable(loaded.error));
        QVERIFY(view.setModel(loaded.asset));
        auto *renderer=view.renderWidget();
        auto env=EnvironmentMap::loadHdr(QStringLiteral(DARKEYE_DVD_SOURCE_DIR "/resources/hdr/lebombo_1k.hdr"));
        QVERIFY(env);
        renderer->setEnvironment(env);
        auto light=renderer->lighting();
        light.environmentBackground=light.imageBasedLighting=true;
        light.ambientOcclusion=light.toneMapping=true;
        light.exposure=0.95f;
        renderer->setLighting(light);
        // A dark printed atlas makes sleeve reflections and washed-out blacks
        // visible in the framebuffer captures, including on the narrow spine.
        QTemporaryDir dir;
        const auto path=dir.filePath("atlas.png");
        const auto atlas=printedAtlas();
        QVERIFY(atlas.save(path));
        QVERIFY(view.setItems(sampleItems(1000,path)));
        QSignalSpy errors(&view,&DvdSceneWidget::sceneError);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.scrollToIndex(6);
        QTest::mouseMove(view.renderWidget(),QPoint(1,1));
        QTRY_VERIFY(view.renderWidget()->statistics().submittedFrames>0);
        QVERIFY(view.visibleItemCount()>0 && view.visibleItemCount()<60);
        QCOMPARE(view.renderWidget()->statistics().geometryCount,4);
        QTRY_COMPARE(view.pendingCovers(),0);
        const auto artifacts=qEnvironmentVariable("DARKEYE_DVD_ARTIFACTS");
        if(!artifacts.isEmpty()) {
            QVERIFY(QDir().mkpath(artifacts));
            QVERIFY(view.renderWidget()->grabFramebuffer().save(QDir(artifacts).filePath("shelf.png")));
        }
        const auto uploads=view.renderWidget()->statistics().geometryUploads;
        const auto fullSize=view.renderWidget()->statistics().pixelSize;
        const auto beforeScroll=view.renderWidget()->statistics().submittedFrames;
        const auto camera=view.renderWidget()->camera();
        const auto scene=view.renderWidget()->scene();
        const auto caseRoot=[&](const QString &id) -> NodeId {
            for(const auto &part:scene->renderItems()) {
                const auto *node=scene->node(part.node);
                while(node && node->name!=id) node=scene->node(node->parent);
                if(node) return node->id;
            }
            return 0;
        };
        const auto first=caseRoot(QStringLiteral("dvd-6"));
        QVERIFY(first);
        const float firstX=scene->node(first)->transform.translation.x();
        view.setMotionRenderPixelBudget(640*400);
        view.scrollShelf(1);
        QVERIFY(view.renderWidget()->fixedColorBufferSize().isEmpty());
        QTRY_VERIFY(view.renderWidget()->statistics().submittedFrames>beforeScroll);
        QCOMPARE(view.renderWidget()->statistics().pixelSize,fullSize);
        QTRY_COMPARE(view.shelfOffset(),view.shelfTargetOffset());
        QCOMPARE(view.renderWidget()->camera().position(),camera.position());
        QCOMPARE(caseRoot(QStringLiteral("dvd-6")),first);
        QVERIFY(scene->node(first)->transform.translation.x()<firstX);
        view.scrollToIndex(750);
        QVERIFY(!scene->node(first));
        QVERIFY(caseRoot(QStringLiteral("dvd-750")));
        QVERIFY(!caseRoot(QStringLiteral("dvd-375")));
        QVERIFY(view.visibleItemCount()>0 && view.visibleItemCount()<60);
        QCOMPARE(view.renderWidget()->statistics().geometryUploads,uploads);
        QVERIFY(view.focusItem("dvd-999"));
        QVERIFY(!view.renderWidget()->fixedColorBufferSize().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(view.state(),DvdInteractionController::State::Focused,3000);
        QCOMPARE(view.selectedId(),QStringLiteral("dvd-999"));
        QTRY_VERIFY(view.renderWidget()->fixedColorBufferSize().isEmpty());
        const auto closed=view.renderWidget()->grabFramebuffer();
        view.toggleOpen();
        QTest::qWait(650);
        const auto opened=view.renderWidget()->grabFramebuffer();
        QVERIFY(!opened.isNull());
        QVERIFY(opened!=closed);
        // Four shared shelf primitives, two panels, the plain spine and the disc.
        QCOMPARE(view.renderWidget()->statistics().geometryCount,4+3*4+3);
        if(!artifacts.isEmpty()) {
            QVERIFY(closed.save(QDir(artifacts).filePath("focused-closed.png")));
            QVERIFY(opened.save(QDir(artifacts).filePath("focused-open.png")));
        }
        const auto selected=caseRoot(QStringLiteral("dvd-999"));
        QVERIFY(selected);
        const auto openPose=scene->node(selected)->transform.translation;
        view.scrollToIndex(750);
        QVERIFY(view.isExpanded());
        QCOMPARE(scene->node(selected)->transform.translation,openPose);
        view.scrollShelf(-3);
        QCOMPARE(view.state(),DvdInteractionController::State::Returning);
        QTRY_COMPARE_WITH_TIMEOUT(view.state(),DvdInteractionController::State::Idle,3000);
        QVERIFY(view.selectedId().isEmpty());
        QVERIFY(!scene->node(selected));
        QVERIFY(view.visibleItemCount()>0 && view.visibleItemCount()<60);
        // Return can expose a different case under the native cursor. Drain
        // its 200ms hover transition before testing an otherwise idle canvas.
        view.setEnabled(false);
        QTest::qWait(250);
        const auto frames=view.renderWidget()->statistics().submittedFrames;
        QTest::qWait(200);
        QCOMPARE(view.renderWidget()->statistics().submittedFrames,frames);
        view.setEnabled(true);
        QVERIFY(view.focusItem("dvd-500"));
        QVERIFY(view.setItems(sampleItems(10))); // removing selected data is safe
        QVERIFY(view.selectedId().isEmpty());
        QCOMPARE(view.itemCount(),10);
        auto invalid=sampleItems(2);
        invalid[0].stableId=invalid[1].stableId;
        QVERIFY(!view.setItems(invalid));
        QCOMPARE(view.itemCount(),10);
        QCOMPARE(errors.size(),1); // only the intentional duplicate-ID error
        QVERIFY(view.renderWidget()->lastError().isEmpty());
    }

    void datasetRefreshKeepsSelectionAndAnimatesLocalChanges()
    {
        DvdSceneWidget view;
        view.resize(1000,700);
        const auto original=sampleItems(30);
        QVERIFY(view.setModel(model()));
        QVERIFY(view.setItems(original));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.scrollToIndex(10);
        QVERIFY(view.focusItem("dvd-10"));
        QTRY_COMPARE(view.state(),DvdInteractionController::State::Focused);
        view.toggleOpen();
        QTRY_VERIFY(view.isFullyExpanded());
        const auto selectedRect=view.selectedCaseRect();
        QVERIFY(selectedRect);

        const auto scene=view.renderWidget()->scene();
        const auto rootFor=[&](const QString &id) -> NodeId {
            for(const auto &part:scene->renderItems()) {
                const auto *node=scene->node(part.node);
                while(node && node->name!=id) node=scene->node(node->parent);
                if(node) return node->id;
            }
            return 0;
        };
        const auto selected=rootFor("dvd-10");
        const auto removed=rootFor("dvd-11");
        const auto adjacent=rootFor("dvd-12");
        QVERIFY(selected && removed && adjacent);
        const float originalX=scene->node(adjacent)->transform.translation.x();
        auto filtered=original;
        filtered.removeAt(11);
        QVERIFY(view.setItems(filtered));
        QVERIFY(scene->node(removed));
        QCOMPARE(scene->node(adjacent)->transform.translation.x(),originalX);
        QTRY_VERIFY(scene->node(removed) && scene->node(removed)->opacity<1);
        QTRY_VERIFY(!scene->node(removed));
        QTRY_VERIFY(std::abs(scene->node(adjacent)->transform.translation.x()
            -(originalX-DvdShelfController::spacing))<1e-5f);
        QCOMPARE(rootFor("dvd-10"),selected);
        QCOMPARE(view.selectedCaseRect(),selectedRect);

        QVERIFY(view.setItems(original));
        QTRY_VERIFY(rootFor("dvd-11"));
        QTRY_VERIFY(std::abs(scene->node(adjacent)->transform.translation.x()-originalX)<1e-5f);
        QTRY_COMPARE(scene->node(rootFor("dvd-11"))->opacity,1.0f);
        auto reordered=original;
        std::swap(reordered[12].displayOrder,reordered[13].displayOrder);
        QVERIFY(view.setItems(reordered));
        QTRY_VERIFY(std::abs(scene->node(adjacent)->transform.translation.x()
            -(originalX+DvdShelfController::spacing))<1e-5f);

        QVERIFY(view.setItems(original.mid(8,4)));
        auto *snapshot=view.findChild<QLabel *>("ShelfRefreshSnapshot");
        QVERIFY(snapshot && snapshot->isVisible());
        QVERIFY(view.isFullyExpanded());
        QCOMPARE(rootFor("dvd-10"),selected);
        QCOMPARE(view.selectedCaseRect(),selectedRect);
        QCOMPARE(view.shelfOffset(),2*DvdShelfController::spacing);
        QTRY_VERIFY(!snapshot->isVisible());
        QCOMPARE(view.itemCount(),4);
    }

    void refreshSnapshotGatesMousePicking()
    {
        DvdSceneWidget view;
        view.resize(1000,700);
        const auto original=sampleItems(30);
        const auto filtered=original.mid(8,12);
        QVERIFY(view.setModel(model()));
        QVERIFY(view.setItems(original));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(view.focusItem("dvd-10"));
        QTRY_COMPARE(view.state(),DvdInteractionController::State::Focused);

        auto *canvas=view.renderWidget();
        QSignalSpy clicked(&view,&DvdSceneWidget::dvdClicked);
        QSignalSpy doubled(&view,&DvdSceneWidget::dvdDoubleClicked);
        auto front=view.selectedFrontRect();
        QVERIFY(front);
        QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,front->center().toPoint());
        QVERIFY(view.setItems(filtered));
        auto *snapshot=view.findChild<QLabel *>("ShelfRefreshSnapshot");
        QVERIFY(snapshot && snapshot->isVisible());
        QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,front->center().toPoint());
        QCOMPARE(clicked.size(),0);

        front=view.selectedFrontRect();
        QVERIFY(front);
        const auto point=front->center().toPoint();
        QTest::mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,point);
        QVERIFY(!snapshot->isVisible());
        QTest::mouseDClick(canvas,Qt::LeftButton,Qt::NoModifier,point);
        QCOMPARE(clicked.size(),0);
        QCOMPARE(doubled.size(),0);
        QVERIFY(!view.isExpanded());

        QVERIFY(view.setItems(original));
        QVERIFY(snapshot->isVisible());
        QTest::keyClick(canvas,Qt::Key_Escape);
        QVERIFY(!snapshot->isVisible());
        QCOMPARE(view.selectedId(),QStringLiteral("dvd-10"));
        QCOMPARE(view.state(),DvdInteractionController::State::Focused);

        QVERIFY(view.setItems(filtered));
        QVERIFY(snapshot->isVisible());
        auto *opacity=qobject_cast<QGraphicsOpacityEffect *>(snapshot->graphicsEffect());
        QVERIFY(opacity);
        opacity->setOpacity(0.4);
        front=view.selectedFrontRect();
        QVERIFY(front);
        QTest::mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,front->center().toPoint());
        QVERIFY(!snapshot->isVisible());
        QCOMPARE(clicked.size(),1);
        QCOMPARE(clicked.first().first().toString(),QStringLiteral("dvd-10"));

        QVERIFY(view.setItems(original));
        QVERIFY(snapshot->isVisible());
        const auto offset=view.shelfTargetOffset();
        QWheelEvent scroll(point,canvas->mapToGlobal(point),{},QPoint(0,-120),
            Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(canvas,&scroll);
        QVERIFY(!snapshot->isVisible());
        QVERIFY(view.shelfTargetOffset()>offset);
    }

    void keyboardBrowsingKeepsDvdInPresentation()
    {
        using State=DvdInteractionController::State;
        DvdSceneWidget view;
        view.resize(1100,500);
        QVERIFY(view.setModel(model()));
        const auto items=sampleItems(100);
        QVERIFY(view.setItems(items));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto press=[&](Qt::Key key) { QTest::keyClick(view.renderWidget(),key); };

        press(Qt::Key_Home);
        QCOMPARE(view.shelfTargetOffset(),0.0f);
        press(Qt::Key_PageDown);
        const auto page=qRound(view.shelfTargetOffset()/DvdShelfController::spacing);
        QVERIFY(page>1 && page<items.size()-1);
        press(Qt::Key_PageUp);
        QCOMPARE(view.shelfTargetOffset(),0.0f);
        press(Qt::Key_Right);
        press(Qt::Key_Escape);
        QVERIFY(view.selectedId().isEmpty());
        press(Qt::Key_Return);
        QCOMPARE(view.selectedId(),items[1].stableId);
        QTRY_COMPARE(view.state(),State::Focused);
        press(Qt::Key_Enter);
        QVERIFY(view.isExpanded());
        press(Qt::Key_Return);
        QVERIFY(!view.isExpanded());
        press(Qt::Key_Return);
        QVERIFY(view.isExpanded());
        QSignalSpy selections(&view,&DvdSceneWidget::selectionChanged);
        press(Qt::Key_Right);
        QCOMPARE(view.selectedId(),items[2].stableId);
        QVERIFY(!view.isExpanded());
        press(Qt::Key_Left);
        QCOMPARE(view.selectedId(),items[1].stableId);
        press(Qt::Key_PageDown);
        QCOMPARE(view.selectedId(),items[1+page].stableId);
        press(Qt::Key_PageUp);
        QCOMPARE(view.selectedId(),items[1].stableId);
        press(Qt::Key_End);
        QCOMPARE(view.selectedId(),items.last().stableId);
        press(Qt::Key_Right);
        QCOMPARE(view.selectedId(),items.last().stableId);
        press(Qt::Key_Home);
        QCOMPARE(view.selectedId(),items.first().stableId);
        for(const auto &selection:selections)
            QVERIFY(!selection.first().toString().isEmpty());

        press(Qt::Key_Escape);
        QTRY_COMPARE(view.state(),State::Idle);
        QVERIFY(view.selectedId().isEmpty());
        press(Qt::Key_End);
        press(Qt::Key_Return);
        QCOMPARE(view.selectedId(),items.last().stableId);
    }

    void pickingAndCameraInput()
    {
        DvdSceneWidget view;
        view.resize(1100,500);
        QVERIFY(view.setModel(model()));
        QVERIFY(view.setItems(sampleItems(10)));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_VERIFY(view.renderWidget()->statistics().submittedFrames>0);
        const auto projectedPart=[&](const QString &part) {
            const auto scene=view.renderWidget()->scene();
            for(const auto &item:scene->renderItems()) {
                const auto *node=scene->node(item.node);
                if(!node) continue;
                const auto *parent=scene->node(node->parent);
                if(!parent || parent->name!=part) continue;
                bool belongs=false;
                for(auto ancestor=node;ancestor;ancestor=scene->node(ancestor->parent))
                    if(ancestor->name=="dvd-5") { belongs=true; break; }
                if(!belongs) continue;
                QVector3D lower(1e30f,1e30f,1e30f),upper(-1e30f,-1e30f,-1e30f);
                for(auto index:item.mesh->indices) {
                    const auto &p=item.mesh->vertices[index].position;
                    for(int axis=0;axis<3;++axis) {
                        lower[axis]=std::min(lower[axis],p[axis]);
                        upper[axis]=std::max(upper[axis],p[axis]);
                    }
                }
                const auto screen=view.renderWidget()->camera().project(item.world.map((lower+upper)*0.5f),
                    view.renderWidget()->size());
                if(screen) return screen->toPoint();
            }
            return QPoint(-1,-1);
        };
        QSignalSpy clicked(&view,&DvdSceneWidget::dvdClicked);
        const auto spine=projectedPart("spine");
        QVERIFY(spine.x()>=0);
        QTest::mousePress(view.renderWidget(),Qt::LeftButton,Qt::NoModifier,spine);
        view.setShelfOffset(view.shelfOffset()+DvdShelfController::spacing,true);
        QTest::mouseRelease(view.renderWidget(),Qt::LeftButton,Qt::NoModifier,spine);
        QCOMPARE(view.selectedId(),QStringLiteral("dvd-5"));
        QCOMPARE(clicked.size(),1);
        QCOMPARE(clicked[0][0].toString(),QStringLiteral("dvd-5"));
        QCOMPARE(view.state(),DvdInteractionController::State::Focusing);
        QVERIFY(view.canExpand());
        const auto movingSpine=projectedPart("spine");
        QVERIFY(movingSpine.x()>=0);
        QTest::mouseClick(view.renderWidget(),Qt::LeftButton,Qt::NoModifier,movingSpine);
        QCOMPARE(clicked.size(),2);
        QCOMPARE(clicked[1][0].toString(),QStringLiteral("dvd-5"));
        QTRY_VERIFY(view.isFullyExpanded());
        view.toggleOpen();
        QTRY_VERIFY(view.isNearlyClosed());
        QSignalSpy doubled(&view,&DvdSceneWidget::dvdDoubleClicked);
        const auto front=projectedPart("front");
        QTest::mouseDClick(view.renderWidget(),Qt::LeftButton,Qt::NoModifier,front);
        QCOMPARE(doubled.size(),1);
        QCOMPARE(doubled[0][0].toString(),QStringLiteral("dvd-5"));
        QTest::keyClick(view.renderWidget(),Qt::Key_Escape);
        QTRY_COMPARE_WITH_TIMEOUT(view.state(),DvdInteractionController::State::Idle,3000);
        const auto camera=view.renderWidget()->camera();
        const auto offsetBeforeRotation=view.shelfOffset();
        QTest::mousePress(view.renderWidget(),Qt::RightButton,Qt::NoModifier,QPoint(100,100));
        QTest::mouseMove(view.renderWidget(),QPoint(150,120));
        QTest::mouseRelease(view.renderWidget(),Qt::RightButton,Qt::NoModifier,QPoint(150,120));
        QCOMPARE(view.renderWidget()->camera().yaw,camera.yaw-7.5f);
        QCOMPARE(view.renderWidget()->camera().pitch,camera.pitch-3.0f);
        QCOMPARE(view.renderWidget()->camera().position(),camera.position());
        QCOMPARE(view.shelfOffset(),offsetBeforeRotation);

        const QPoint from(100,100),to(1100,1100);
        QTest::mousePress(view.renderWidget(),Qt::RightButton,Qt::NoModifier,from);
        QMouseEvent turn(QEvent::MouseMove,to,view.renderWidget()->mapToGlobal(to),
            Qt::NoButton,Qt::RightButton,Qt::NoModifier);
        QApplication::sendEvent(view.renderWidget(),&turn);
        QTest::mouseRelease(view.renderWidget(),Qt::RightButton,Qt::NoModifier,to);
        QCOMPARE(view.renderWidget()->camera().yaw,-15.0f);
        QCOMPARE(view.renderWidget()->camera().pitch,-10.0f);
        QCOMPARE(view.renderWidget()->camera().position(),camera.position());
        const auto offsetBeforeReset=view.shelfOffset();
        QTest::mouseDClick(view.renderWidget(),Qt::RightButton,Qt::NoModifier,from);
        QCOMPARE(view.renderWidget()->camera().yaw,-15.0f);
        QTRY_COMPARE(view.renderWidget()->camera().yaw,0.0f);
        QCOMPARE(view.renderWidget()->camera().pitch,0.0f);
        QCOMPARE(view.shelfOffset(),offsetBeforeReset);
        const auto beforeDrag=view.shelfOffset();
        QTest::mousePress(view.renderWidget(),Qt::MiddleButton,Qt::NoModifier,QPoint(100,100));
        QTest::mouseMove(view.renderWidget(),QPoint(120,120));
        QTest::mouseRelease(view.renderWidget(),Qt::MiddleButton,Qt::NoModifier,QPoint(120,120));
        QVERIFY(view.shelfOffset()<beforeDrag);
        QWheelEvent zoom(QPointF(200,200),view.renderWidget()->mapToGlobal(QPoint(200,200)),
            {},QPoint(0,120),Qt::NoButton,Qt::ControlModifier,Qt::NoScrollPhase,false);
        QCoreApplication::sendEvent(view.renderWidget(),&zoom);
        QCOMPARE(view.renderWidget()->camera().distance,camera.distance);
        const auto offset=view.shelfOffset();
        QWheelEvent scroll(QPointF(200,200),view.renderWidget()->mapToGlobal(QPoint(200,200)),
            {},QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QCoreApplication::sendEvent(view.renderWidget(),&scroll);
        QTRY_VERIFY(view.shelfOffset()<offset);
        QCOMPARE(view.renderWidget()->camera().position(),camera.position());

        QVERIFY(view.setItems(sampleItems(1000)));
        view.scrollToIndex(500);
        const auto *canvas=view.renderWidget();
        const auto scene=canvas->scene();
        QSet<QString> loaded;
        for(const auto &part:scene->renderItems()) {
            const auto *node=scene->node(part.node);
            while(node && !node->name.startsWith("dvd-")) node=scene->node(node->parent);
            if(node) loaded.insert(node->name);
        }
        int visible=0;
        for(int index=430;index<570;++index) {
            const float x=(index-500)*DvdShelfController::spacing;
            const auto pixel=canvas->camera().project({x,0.095f,-0.12f},canvas->size());
            if(pixel && canvas->rect().contains(pixel->toPoint())) {
                ++visible;
                QVERIFY2(loaded.contains(QString("dvd-%1").arg(index)),qPrintable(QString::number(index)));
            }
        }
        QVERIFY(visible>10);
        QVERIFY(loaded.size()<100);
    }

    void packedDiscFallback()
    {
        GltfLoader loader;
        const auto asset=loadDvdModel(loader);
        QVERIFY(asset);
        CoverTextureCache cache;
        DvdCaseFactory factory(asset.asset,cache.placeholder());
        auto packed=std::make_shared<TextureData>();
        packed->bandStart=.46f;
        packed->bandEnd=.54f;
        packed->image=numberedCover(1,{110,640});
        Scene scene;
        auto box=factory.create(scene,sampleItems(1).first(),0,packed);
        factory.setDetailed(scene,box,true);
        QVERIFY(!box.discCoverPrimitives.empty());
        for(auto id:box.discCoverPrimitives)
            QCOMPARE(scene.node(id)->material->baseColorTexture,cache.placeholder());
        for(auto id:box.coverPrimitives)
            QCOMPARE(scene.node(id)->material->baseColorTexture.get(),packed.get());
        auto full=std::make_shared<TextureData>();
        full->image=numberedCover(1,{952,640});
        factory.setCover(scene,box,full);
        for(auto id:box.discCoverPrimitives) {
            const auto &material=scene.node(id)->material;
            QCOMPARE(material->baseColorTexture.get(),full.get());
            QCOMPARE(material->baseColorTileAspect(),952.f/640);
        }
    }

    void spineLateDelivery()
    {
        QTemporaryDir dir;
        const auto a=dir.filePath("a.png"),b=dir.filePath("b.png");
        QVERIFY(numberedCover(1,{952,640}).save(a));
        QVERIFY(numberedCover(2,{953,641}).save(b));
        GltfLoader loader;
        DvdSceneWidget view;
        view.setStreamMode(DvdSceneWidget::StreamMode::Spine);
        view.setSpineCacheDirectory(dir.path());
        view.resize(960,540);
        QVERIFY(view.setModel(loadDvdModel(loader).asset));
        auto items=sampleItems(5);
        items[2].coverPath=a;
        const auto scene=view.renderWidget()->scene();
        auto selectedCover=[&]() -> std::shared_ptr<const TextureData> {
            for(const auto &part:scene->renderItems()) {
                if(!part.material || part.material->name!="cover") continue;
                auto *node=scene->node(part.node);
                while(node && node->name!=items[2].stableId) node=scene->node(node->parent);
                if(node) return part.material->baseColorTexture;
            }
            return {};
        };
        DelayedCoverDelivery delay;
        std::shared_ptr<const TextureData> replacement;
        delay.beforeDelivery=[&] {
            QCOMPARE(view.coverStatistics().decodes,0);
            items[2].coverPath=b;
            QVERIFY(view.setItems(items,false));
            QVERIFY(view.focusItem(items[2].stableId));
            QTRY_VERIFY(selectedCover() && selectedCover()->source==b && selectedCover()->bandStart==0);
            replacement=selectedCover();
            QCOMPARE(replacement->image.size(),QSize(953,641));
            QVERIFY(view.pendingCovers()>0);
        };
        qApp->installEventFilter(&delay);
        QVERIFY(view.setItems(items,false));
        QCOMPARE(view.pendingCovers(),1);
        QTRY_COMPARE(view.pendingCovers(),0);
        QVERIFY(replacement);
        QCOMPARE(selectedCover(),replacement);
        QVERIFY(view.coverStatistics().decodes>=2);
    }

    void spineSceneTransitions_data()
    {
        QTest::addColumn<bool>("predict");
        QTest::newRow("spine")<<false;
        QTest::newRow("predict")<<true;
    }

    void spineSceneTransitions()
    {
        QFETCH(bool,predict);
        QTemporaryDir dir;
        const auto slow=dir.filePath("large.png"),fast=dir.filePath("small.png");
        QVERIFY(numberedCover(1,{3000,2015}).save(slow));
        QVERIFY(numberedCover(2,{953,641}).save(fast));
        GltfLoader loader;
        const auto asset=loadDvdModel(loader);
        QVERIFY(asset);
        QVERIFY(!DvdCaseFactory(model()).supportsSpine());
        DvdSceneWidget view;
        view.setStreamMode(predict ? DvdSceneWidget::StreamMode::Predict : DvdSceneWidget::StreamMode::Spine);
        view.setSpineCacheDirectory(dir.path());
        view.resize(960,540);
        QVERIFY(view.setModel(asset.asset));
        auto items=sampleItems(9,slow);
        QVERIFY(view.setItems(items,false));
        const auto scene=view.renderWidget()->scene();
        using Texture=std::shared_ptr<const TextureData>;
        auto lookup=[&](int index) -> std::pair<NodeId,Texture> {
            for(const auto &part:scene->renderItems()) {
                if(!part.material || part.material->name!="cover") continue;
                auto *node=scene->node(part.node);
                while(node && node->name!=items[index].stableId) node=scene->node(node->parent);
                if(node) return {node->id,part.material->baseColorTexture};
            }
            return {};
        };
        const auto root=lookup(4).first;
        bool stale=false;
        const auto guard=connect(view.renderWidget(),&QRhiWidget::frameSubmitted,&view,[&] {
            const auto [id,texture]=lookup(4);
            if(id!=root || !texture || texture->source==slow) stale=true;
            if(view.selectedId()==items[4].stableId && texture && texture->source==fast
                && texture->bandStart!=0) stale=true;
        });
        QVERIFY(root);
        items[4].coverPath=fast;
        QVERIFY(view.setItems(items,false));
        QVERIFY(view.focusItem(items[4].stableId));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_COMPARE(view.pendingCovers(),0);
        QCOMPARE(lookup(4).first,root);
        QCOMPARE(lookup(4).second->source,fast);
        QCOMPARE(lookup(4).second->image.size(),QSize(953,641));
        for(int i:{0,3,4,5,8}) QCOMPARE(lookup(i).second->bandStart,0.f);
        QVERIFY(lookup(2).second->bandStart>0);
        QTRY_COMPARE(view.state(),DvdInteractionController::State::Focused);
        view.returnToShelf();
        QTest::qWait(40);
        QCOMPARE(lookup(4).second->image.size(),QSize(953,641));
        QVERIFY(view.focusItem(items[4].stableId));
        QTRY_COMPARE(view.state(),DvdInteractionController::State::Focused);
        QCOMPARE(lookup(4).first,root);
        view.returnToShelf();
        QTRY_COMPARE(view.state(),DvdInteractionController::State::Idle);
        QTRY_VERIFY(lookup(4).second->bandStart>0);
        QCOMPARE(lookup(4).first,root);
        disconnect(guard);
        QVERIFY(!stale);
        QVERIFY(view.setItems({},false));
        QVERIFY(view.setItems(items,false));
        QVERIFY(lookup(4).first!=root);
        QTRY_COMPARE(view.pendingCovers(),0);
        QCOMPARE(lookup(4).second->source,fast);
        QVERIFY(view.setModel(model()));
        QTRY_COMPARE(view.pendingCovers(),0);
        QCOMPARE(lookup(4).second->bandStart,0.f);
    }

    void switchModeWithUnsubmittedCovers()
    {
        using Mode=DvdSceneWidget::StreamMode;
        QTemporaryDir dir;
        const auto path=dir.filePath("source.png");
        QVERIFY(numberedCover(1,{1280,1024}).save(path));
        DvdSceneWidget view;
        QCOMPARE(view.streamMode(),Mode::Legacy);
        view.configureShelfStreaming(dir.path(),darkeye::motion::MotionLevel::Full);
        QCOMPARE(view.streamMode(),Mode::Predict);
        GltfLoader loader;
        QVERIFY(view.setModel(loadDvdModel(loader).asset));
        view.resize(800,480);
        auto items=sampleItems(50,path);
        QVERIFY(view.setItems(items,false));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *canvas=view.renderWidget();
        canvas->setUpdatesEnabled(false);
        view.setStreamMode(Mode::Resident);
        QVERIFY(view.focusItem(items[10].stableId));
        QTest::qWait(180);
        for(auto mode:{Mode::Budget,Mode::Predict,Mode::Spine,Mode::Legacy}) {
            view.setStreamMode(mode);
            QCOMPARE(view.streamMode(),mode);
        }
        canvas->setUpdatesEnabled(true);
        QTRY_COMPARE_WITH_TIMEOUT(view.pendingCovers(),0,8000);
        QCOMPARE(canvas->statistics().coldCount,0);
        QVERIFY(canvas->lastError().isEmpty());
    }

    void budgetedFirstDebitFailure()
    {
        QTemporaryDir dir;
        GltfLoader loader;
        DvdSceneWidget view;
        view.resize(640,360);
        view.setStreamMode(DvdSceneWidget::StreamMode::Budget);
        QVERIFY(view.setModel(loadDvdModel(loader).asset));
        auto items=sampleItems(12,QString());
        for(int i=0;i<items.size();++i) {
            items[i].coverPath=dir.filePath(QString::number(i)+".png");
            QVERIFY(numberedCover(i,{476,320}).save(items[i].coverPath));
        }
        auto *canvas=view.renderWidget();
        canvas->setUpdatesEnabled(false);
        canvas->setProperty("_testFailAfterDebit",true);
        QSignalSpy failures(canvas,&RhiSceneWidget::drawFailed);
        QSignalSpy closed(canvas,&RhiSceneWidget::drawClosed);
        QVERIFY(view.setItems(items,false));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTest::qWait(300);
        QCOMPARE(canvas->statistics().drawId,0);
        canvas->setUpdatesEnabled(true);
        QTRY_COMPARE_WITH_TIMEOUT(failures.size(),1,5000);
        QCOMPARE(failures.first().at(1).toULongLong(),1);
        QTRY_VERIFY_WITH_TIMEOUT(!view.pendingCovers() && canvas->lastError().isEmpty(),10000);
        QCOMPARE(canvas->statistics().failedDraws,1);
        for(const auto &args:closed) QVERIFY(args.first().toULongLong()!=1);
    }

    void budgetedWarmJumpAndRestore()
    {
        QTemporaryDir dir;
        GltfLoader loader;
        DvdSceneWidget view;
        view.setFixedSize(960,540);
        view.setStreamMode(DvdSceneWidget::StreamMode::Budget);
        view.setCoverBudget(128*1024*1024);
        QVERIFY(view.setModel(loadDvdModel(loader).asset));
        auto items=sampleItems(120,QString());
        for(int i=0;i<items.size();++i) {
            items[i].coverPath=dir.filePath(QString::number(i)+".png");
            QVERIFY(numberedCover(i,{476,320}).save(items[i].coverPath));
        }
        auto *canvas=view.renderWidget();
        quint64 uploads=0,bytes=0;
        int batches=0;
        connect(canvas,&QRhiWidget::frameSubmitted,&view,[&]{
            const auto &s=canvas->statistics();
            const auto n=s.streamUploads-uploads;
            const auto cost=s.spineBytes+s.coverBytes-bytes;
            uploads=s.streamUploads;
            bytes=s.spineBytes+s.coverBytes;
            batches+=n>0;
            QVERIFY(n<=8);
            QVERIFY(n==1 || cost<=4194304);
            if(cost>4194304) {
                QCOMPARE(s.proof["purpose"].toString(),"original");
                QCOMPARE(s.proof["base"].toDouble(),double(cost));
                QVERIFY(!s.proof["reason"].toString().isEmpty());
            }
        });
        QVERIFY(view.setItems(items,false));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_VERIFY_WITH_TIMEOUT(uploads>8 && !view.pendingCovers(),10000);
        QVERIFY(batches>=2);
        for(int target:{100,20}) {
            const auto prior=uploads;
            canvas->setUpdatesEnabled(false);
            view.scrollToIndex(target);
            QTest::qWait(200);
            QCOMPARE(uploads,prior);
            QSet<const TextureData *> staged;
            for(const auto &item:canvas->scene()->renderItems()) {
                if(!item.material) continue;
                const auto &t=item.material->baseColorTexture;
                if(t && t->stream>=TextureData::Stream::Cover && !canvas->textureResident(t.get()))
                    staged.insert(t.get());
            }
            QVERIFY(staged.size()<=8);
            canvas->setUpdatesEnabled(true);
            QTRY_VERIFY_WITH_TIMEOUT(uploads>prior && !view.pendingCovers(),10000);
        }
        QVERIFY(view.coverStatistics().memoryHits>0);
        const auto hasCover = [canvas] {
            for (const auto &item : canvas->scene()->renderItems()) {
                const auto &material = item.material;
                if (material && material->baseColorTexture
                    && material->baseColorTexture->stream >= TextureData::Stream::Cover) return true;
            }
            return false;
        };
        QVERIFY(hasCover());
        view.hide();
        QTRY_COMPARE_WITH_TIMEOUT(canvas->statistics().textureBytes,0,3000);
        QVERIFY(!hasCover());
        QCOMPARE(view.cachedCoverBytes(),0);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_VERIFY_WITH_TIMEOUT(!view.pendingCovers() && canvas->statistics().textureBytes>0,10000);
        QVERIFY(hasCover());
        QVERIFY(canvas->lastError().isEmpty());
    }

    void pendingCoverDataReplacement()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        QImage image(512,320,QImage::Format_RGBA8888);
        image.fill(Qt::red);
        const auto red=temporary.filePath("red.png");
        const auto blue=temporary.filePath("blue.png");
        QVERIFY(image.save(red));
        image.fill(Qt::blue);
        QVERIFY(image.save(blue));
        DvdSceneWidget view;
        view.resize(600,500);
        QVERIFY(view.setModel(model()));
        auto items=sampleItems(1,red);
        items.first().alternateCoverPath=temporary.filePath("missing.png");
        QVERIFY(view.setItems(items));
        items.first().alternateCoverPath=blue;
        QVERIFY(view.setItems(items));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_COMPARE_WITH_TIMEOUT(view.pendingCovers(),0,5000);
        bool checked=false;
        for(const auto &item:view.renderWidget()->scene()->renderItems())
            if(item.material && item.material->name=="cover") {
                QVERIFY(item.material->baseColorTexture);
                QCOMPARE(item.material->baseColorTexture->source,blue);
                QCOMPARE(item.material->baseColorTexture->image.pixelColor(0,0),QColor(Qt::blue));
                checked=true;
            }
        QVERIFY(checked);
        view.setDarkTheme(false);
        const auto light=view.renderWidget()->grabFramebuffer().pixelColor(0,0);
        QVERIFY(std::abs(light.red()-238)<=2 && std::abs(light.green()-241)<=2 && std::abs(light.blue()-247)<=2);
        view.setDarkTheme(true);
        const auto dark=view.renderWidget()->grabFramebuffer().pixelColor(0,0);
        QVERIFY(std::abs(dark.red()-21)<=2 && std::abs(dark.green()-28)<=2 && std::abs(dark.blue()-43)<=2);
    }

    void offscreenCoverWaitsForViewport()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path=directory.filePath("cover.png");
        QImage image(4608,128,QImage::Format_RGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(path));

        auto items=sampleItems(80);
        items.last().coverPath=path;
        DvdSceneWidget view;
        view.resize(600,500);
        view.renderWidget()->setTextureBudget(64*1024);
        QVERIFY(view.setModel(model()));
        QVERIFY(view.setItems(items));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_VERIFY(view.renderWidget()->statistics().submittedFrames>0);
        QCOMPARE(view.pendingCovers(),0);
        QCOMPARE(view.cachedCoverBytes(),quint64(0));

        view.scrollToIndex(items.size()-1);
        QTRY_COMPARE(view.cachedCoverBytes(),quint64(image.sizeInBytes()));
        const auto frame=view.renderWidget()->grabFramebuffer();
        QVERIFY(!frame.isNull());
        QVERIFY(view.renderWidget()->statistics().sourceTextureBytes>=quint64(image.sizeInBytes()));
        QVERIFY(view.renderWidget()->lastError().isEmpty());
    }

    void wholeWidgetReparentAndHiddenAnimation()
    {
        QWidget first,second;
        first.resize(700,500);
        second.resize(700,500);
        QVBoxLayout firstLayout(&first),secondLayout(&second);
        auto *view=new DvdSceneWidget(&first);
        QVERIFY(view->setModel(model()));
        QVERIFY(view->setItems(sampleItems(10)));
        firstLayout.addWidget(view);
        first.show(); second.show();
        QVERIFY(QTest::qWaitForWindowExposed(&first));
        QVERIFY(QTest::qWaitForWindowExposed(&second));
        QTRY_VERIFY(view->renderWidget()->statistics().submittedFrames>0);
        const auto generation=view->renderWidget()->statistics().resourceGenerations;
        QVERIFY(view->focusItem("dvd-5"));
        view->hide(); QTest::qWait(300); view->show();
        QTRY_COMPARE_WITH_TIMEOUT(view->state(),DvdInteractionController::State::Focused,3000);
        view->setParent(&second); secondLayout.addWidget(view); view->show();
        QTRY_VERIFY(view->renderWidget()->statistics().resourceGenerations>generation);
        QCOMPARE(view->selectedId(),QStringLiteral("dvd-5"));
        QVERIFY(!view->renderWidget()->grabFramebuffer().isNull());
        QVERIFY(view->renderWidget()->lastError().isEmpty());
        delete view;
    }

    void frameSchedulerTracksFeedbackRateAndFallback()
    {
        DvdFrameScheduler scheduler;
        QCOMPARE(scheduler.refreshRateHz(), 60.0);
        QVERIFY(std::abs(scheduler.frameIntervalMs() - 1000.0 / 60.0) < 1e-6);
        QCOMPARE(scheduler.fallbackDelayMs(), 34);
        scheduler.setRefreshRate(120.0);
        QCOMPARE(scheduler.refreshRateHz(), 120.0);
        QVERIFY(std::abs(scheduler.frameIntervalMs() - 1000.0 / 120.0) < 1e-6);
        QCOMPARE(scheduler.fallbackDelayMs(), 17);
        for (const double invalid : {0.0, -60.0, 5.0, 2000.0,
                                     std::numeric_limits<double>::quiet_NaN()}) {
            scheduler.setRefreshRate(invalid);
            QCOMPARE(scheduler.refreshRateHz(), 60.0);
        }
        scheduler.setRefreshRate(144.01);
        QVERIFY(scheduler.fallbackDelayMs() >= DvdFrameScheduler::minFallbackDelayMs);
        QVERIFY(scheduler.fallbackDelayMs() <= DvdFrameScheduler::maxFallbackDelayMs);

        scheduler.reset();
        QVERIFY(!scheduler.waitingForFrame());
        QVERIFY(!scheduler.hasSubmissionClock());
        scheduler.setRefreshRate(120.0);
        QCOMPARE(scheduler.onFrameRequested(1000.254), 17);
        QVERIFY(scheduler.waitingForFrame());
        scheduler.onFallback(1017.254);
        QVERIFY(!scheduler.waitingForFrame());
        QVERIFY(!scheduler.hasSubmissionClock());
        scheduler.reset();

        // Injected monotonic times: feedback faster than the display cadence is
        // delayed, while feedback already slower than a refresh needs no wait.
        QCOMPARE(scheduler.onFrameRequested(5000.0), 17);
        QCOMPARE(scheduler.onFrameSubmitted(5004.0), 5);
        QCOMPARE(scheduler.onFrameRequested(5009.0), 17);
        QCOMPARE(scheduler.onFrameSubmitted(5012.0), 6);
        QCOMPARE(scheduler.onFrameRequested(5018.0), 17);
        QCOMPARE(scheduler.onFrameSubmitted(5030.0), 0);
        QCOMPARE(scheduler.onFrameSubmitted(5030.0), 0);
        const int hoverDelayMs = DvdFrameScheduler::delayUntilMs(1.0, 1.05);
        QVERIFY(hoverDelayMs >= 50 && hoverDelayMs <= 51);
        QCOMPARE(DvdFrameScheduler::delayUntilMs(1.0, 1.0), 0);
        QCOMPARE(DvdFrameScheduler::delayUntilMs(1.0, 0.5), 0);
        scheduler.setRefreshRate(60.0);
        QCOMPARE(scheduler.onFrameRequested(5040.0), 34);
        QCOMPARE(scheduler.onFrameSubmitted(5048.0), 9);
    }

    void motionCurvesKeepDefaultAndCloseSettle()
    {
        Scene scene;
        const auto id=scene.createNode();
        Animator animator;
        Transform from;
        Transform to;
        to.translation={0,0,1};
        QVERIFY(animator.animateTo(scene,id,to,0,1));
        float previous=-1.0f;
        for(const float p:{0.0f,0.25f,0.5f,0.75f,1.0f}) {
            animator.advance(scene,p);
            const auto t=scene.node(id)->transform;
            QVERIFY(t.isFinite());
            const float expected=p*p*(3-2*p);
            QVERIFY(std::abs(t.translation.z()-expected)<1e-5f);
            QVERIFY(t.translation.z()>=previous);
            previous=t.translation.z();
        }
        QCOMPARE(scene.node(id)->transform.translation,to.translation);

        scene.setTransform(id,from);
        QVERIFY(animator.animateTo(scene,id,to,0,1,Animator::Easing::EaseInOutQuint));
        previous=-1.0f;
        float atThreeQuarters=0;
        for(const float p:{0.0f,0.25f,0.5f,0.75f,1.0f}) {
            animator.advance(scene,p);
            const auto t=scene.node(id)->transform;
            QVERIFY(t.isFinite());
            const float expected=p*p*p*(p*(p*6-15)+10);
            QVERIFY(std::abs(t.translation.z()-expected)<1e-5f);
            QVERIFY(t.translation.z()>=previous);
            previous=t.translation.z();
            if(p==0.75f) atThreeQuarters=t.translation.z();
        }
        QVERIFY(atThreeQuarters>0.75f*0.75f*(3-2*0.75f));
        QCOMPARE(scene.node(id)->transform.translation,to.translation);
    }

    void mechanicalMotionSegmentsStayMonotonicAndExact()
    {
        const auto items=sampleItems(1);
        Scene scene;
        DvdCaseFactory factory(model());
        std::map<QString,DvdCaseInstance> cases;
        const auto id=items[0].stableId;
        cases.emplace(id,factory.create(scene,items[0],0,{}));
        DvdInteractionController interaction(scene,cases);
        Camera camera;
        camera.distance=0.25f;
        camera.target={0,0.1f,0};
        const auto &instance=cases.at(id);
        const auto home=instance.home;
        const auto moved=[](const Transform &a,const Transform &b) {
            return (a.translation-b.translation).length()>1e-6f;
        };

        // Pull-out (170ms) starts gently and reaches the aligned direction.
        QVERIFY(interaction.select(id,camera,0));
        float previousZ=-1e9f;
        for(const float p:{0.0f,0.25f,0.5f,0.75f,1.0f}) {
            interaction.advance(camera,p*0.17);
            const auto t=scene.node(instance.root)->transform;
            QVERIFY(t.isFinite());
            QVERIFY(t.translation.z()>=previousZ-1e-5f);
            QVERIFY(t.translation.z()<=home.translation.z()+0.1401f);
            previousZ=t.translation.z();
        }
        const auto focusStart=scene.node(instance.root)->transform;
        QVERIFY(moved(focusStart,home));

        // Focus (270ms) ends on the exact settled focus transform.
        Transform focused;
        for(const float p:{0.0f,0.25f,0.5f,0.75f,1.0f}) {
            interaction.advance(camera,0.17+p*0.27);
            const auto t=scene.node(instance.root)->transform;
            QVERIFY(t.isFinite());
            if(p==1.0f) focused=t;
        }
        QCOMPARE(interaction.state(),DvdInteractionController::State::Focused);

        // Open (450ms) stays finite and monotonic within hinge limits.
        double openStart=0.17+0.27;
        interaction.toggleOpen(openStart);
        const auto hingeAngle=[&](NodeId node) {
            const auto r=scene.node(node)->transform.rotation;
            return 2.0*std::acos(std::clamp(std::abs(double(r.scalar())),0.0,1.0))*180.0/std::numbers::pi;
        };
        double lastFront=-1.0, lastSpine=-1.0;
        for(const float p:{0.0f,0.25f,0.5f,0.75f,1.0f}) {
            interaction.advance(camera,openStart+p*0.45);
            for(const auto hinge:{instance.back,instance.spine,instance.front}) {
                const auto r=scene.node(hinge)->transform.rotation;
                QVERIFY(std::isfinite(r.scalar()) && std::isfinite(r.x()) && std::isfinite(r.y()) && std::isfinite(r.z()));
                QVERIFY(hingeAngle(hinge)<=90.0+1e-3);
            }
            const double frontAngle=hingeAngle(instance.front);
            const double spineAngle=hingeAngle(instance.spine);
            QVERIFY(frontAngle>=lastFront-1e-3);
            QVERIFY(spineAngle>=lastSpine-1e-3);
            lastFront=frontAngle; lastSpine=spineAngle;
            QVERIFY((scene.node(instance.root)->transform.translation-focused.translation).length()<1e-5f);
        }
        QVERIFY(std::abs(lastFront-90.0)<1e-3);
        const double openEnd=openStart+0.45;

        // Close (350ms) returns monotonically to the hinge limit with a gentle
        // final absorption (smootherstep spends more time near closed).
        interaction.toggleOpen(openEnd);
        double lastClose=91.0;
        double angleAt75=90.0;
        for(const float p:{0.0f,0.25f,0.5f,0.75f,1.0f}) {
            interaction.advance(camera,openEnd+p*0.35);
            const double angle=hingeAngle(instance.front);
            QVERIFY(angle<=90.0+1e-3 && angle>=-1e-3);
            QVERIFY(angle<=lastClose+1e-3);
            lastClose=angle;
            if(p==0.75f) angleAt75=angle;
        }
        QVERIFY(angleAt75<14.0);
        QVERIFY(angleAt75>0.0);
        QVERIFY(lastClose<1e-3);
        const double closeEnd=openEnd+0.35;

        // Return: align (230ms), then insert (170ms) with exact final home.
        interaction.returnToShelf(closeEnd);
        QCOMPARE(interaction.state(),DvdInteractionController::State::Returning);
        const Transform aligned=instance.home;
        double lastDistance=1e9;
        for(const float p:{0.0f,0.25f,0.5f,0.75f,1.0f}) {
            interaction.advance(camera,closeEnd+p*0.23);
            const auto t=scene.node(instance.root)->transform;
            QVERIFY(t.isFinite());
            const float distance=(t.translation-(aligned.translation+QVector3D(0,0,0.14f))).length();
            QVERIFY(distance<=lastDistance+1e-5f);
            lastDistance=distance;
            if(p==1.0f) QVERIFY(distance<1e-5f);
        }
        const double insertStart=closeEnd+0.23;
        lastDistance=1e9;
        for(const float p:{0.0f,0.25f,0.5f,0.75f,1.0f}) {
            interaction.advance(camera,insertStart+p*0.17);
            const auto t=scene.node(instance.root)->transform;
            QVERIFY(t.isFinite());
            const float distance=(t.translation-home.translation).length();
            QVERIFY(distance<=lastDistance+1e-5f);
            lastDistance=distance;
        }
        QCOMPARE(interaction.state(),DvdInteractionController::State::Idle);
        QCOMPARE(scene.node(instance.root)->transform.translation,home.translation);
    }

    void motionPreferencesCompleteDvdActionsImmediately()
    {
        using State = DvdInteractionController::State;
        DvdSceneWidget view;
        view.resize(960, 500);
        QVERIFY(view.setModel(model()));
        QVERIFY(view.setItems(sampleItems(4)));
        view.setMotionLevel(darkeye::motion::MotionLevel::Off);
        QCOMPARE(view.motionLevel(), darkeye::motion::MotionLevel::Off);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_VERIFY(view.renderWidget()->statistics().submittedFrames > 0);

        QVERIFY(view.focusItem(QStringLiteral("dvd-1")));
        QCOMPARE(view.state(), State::Focused);
        QCOMPARE(view.selectedId(), QStringLiteral("dvd-1"));
        view.toggleOpen();
        QCOMPARE(view.state(), State::Focused);
        QVERIFY(view.isExpanded());
        QVERIFY(view.isFullyExpanded());
        view.returnToShelf();
        QCOMPARE(view.state(), State::Idle);
        QVERIFY(view.selectedId().isEmpty());
        QVERIFY(!view.isExpanded());
        auto *snapshot = view.findChild<QLabel *>(QStringLiteral("ShelfRefreshSnapshot"));
        QVERIFY(!snapshot || snapshot->isHidden());

        // Switching Off mid-focus consumes a queued open request and leaves no
        // Focusing/Returning state or unconsumed request behind.
        view.setMotionLevel(darkeye::motion::MotionLevel::Full);
        QVERIFY(view.focusItem(QStringLiteral("dvd-2")));
        QCOMPARE(view.state(), State::Focusing);
        view.toggleOpen();
        QCOMPARE(view.state(), State::Focusing);
        view.setMotionLevel(darkeye::motion::MotionLevel::Off);
        QCOMPARE(view.state(), State::Focused);
        QVERIFY(view.isExpanded());
        QVERIFY(view.isFullyExpanded());
        view.returnToShelf();
        QCOMPARE(view.state(), State::Idle);

        // Switching Off mid-return lands on the shelf immediately.
        view.setMotionLevel(darkeye::motion::MotionLevel::Full);
        QVERIFY(view.focusItem(QStringLiteral("dvd-3")));
        QTRY_COMPARE_WITH_TIMEOUT(view.state(), State::Focused, 2000);
        view.returnToShelf();
        QCOMPARE(view.state(), State::Returning);
        view.setMotionLevel(darkeye::motion::MotionLevel::Off);
        QCOMPARE(view.state(), State::Idle);
        QVERIFY(view.selectedId().isEmpty());

        // Reduced mode also completes actions directly without residual overlays.
        view.setMotionLevel(darkeye::motion::MotionLevel::Reduced);
        QVERIFY(view.focusItem(QStringLiteral("dvd-0")));
        QCOMPARE(view.state(), State::Focused);
        view.toggleOpen();
        QVERIFY(view.isFullyExpanded());
        const auto frames = view.renderWidget()->statistics().submittedFrames;
        view.setItems(sampleItems(5));
        QVERIFY(!view.findChild<QLabel *>(QStringLiteral("ShelfRefreshSnapshot"))
                 || view.findChild<QLabel *>(QStringLiteral("ShelfRefreshSnapshot"))->isHidden());
        QVERIFY(view.renderWidget()->statistics().submittedFrames >= frames);
        view.returnToShelf();
        QCOMPARE(view.state(), State::Idle);
    }
    void visualProbeIdleGuardUsesIndependentDeadline()
    {
        // Quiet scene: no frame increments reach the quiet window immediately.
        {
            ProbeIdleGuard guard(600,60000,10);
            ProbeIdleGuard::Observation last;
            for(qint64 time=0;time<=700;time+=50) {
                last=guard.observe(time,10);
                if(time<600) QCOMPARE(last.state,ProbeIdleGuard::State::Waiting);
            }
            QCOMPARE(last.state,ProbeIdleGuard::State::Quiet);
            QCOMPARE(last.framesDelta,quint64(0));
            QVERIFY(last.elapsedMs<60000);
        }
        // Negative control: a frame every 100 ms keeps the quiet window reset,
        // but the absolute deadline is independent and still fires at 60 s.
        {
            ProbeIdleGuard guard(600,60000,30);
            ProbeIdleGuard::Observation last;
            quint64 frames=30;
            for(qint64 time=0;time<=60100;time+=50) {
                if(time>0 && time%100==0) ++frames;
                last=guard.observe(time,frames);
                QVERIFY2(last.state!=ProbeIdleGuard::State::Quiet,
                    qPrintable(QString("unexpected quiet at %1 ms").arg(time)));
                if(time>=60000) break;
            }
            QCOMPARE(last.state,ProbeIdleGuard::State::TimedOut);
            QVERIFY(last.elapsedMs>=60000);
            QCOMPARE(last.framesDelta,quint64(600));
            QCOMPARE(last.reason,QStringLiteral("scene_never_idle_before_absolute_deadline"));
        }
        // Frames stop after 500 ms: quiet succeeds well before the total deadline.
        {
            ProbeIdleGuard guard(600,60000,0);
            ProbeIdleGuard::Observation last;
            quint64 frames=0;
            for(qint64 time=0;time<=1200;time+=50) {
                if(time>0 && time<=500 && time%100==0) ++frames;
                last=guard.observe(time,frames);
                if(time>=1100) break;
            }
            QCOMPARE(last.state,ProbeIdleGuard::State::Quiet);
            QVERIFY(last.elapsedMs<60000);
            QCOMPARE(last.framesDelta,quint64(5));
        }
        // A fresh guard after cancellation/timeout succeeds in a new run.
        {
            ProbeIdleGuard retry(600,60000,630);
            QCOMPARE(retry.observe(0,630).state,ProbeIdleGuard::State::Waiting);
            const auto result=retry.observe(600,630);
            QCOMPARE(result.state,ProbeIdleGuard::State::Quiet);
            QCOMPARE(result.framesDelta,quint64(0));
        }
    }

#ifdef DARKEYE_DVD_DEMO_EXECUTABLE
    void visualProbeFailsCleanlyWhenDarkHdrCannotLoad()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString failedDirectory=directory.filePath(QStringLiteral("failed-run"));
        QProcess process;
        auto environment=QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("DARKEYE_DVD_DEMO_DARK_HDR"),
            directory.filePath(QStringLiteral("missing-dark.hdr")));
        process.setProcessEnvironment(environment);
        process.start(QStringLiteral(DARKEYE_DVD_DEMO_EXECUTABLE),
            {QStringLiteral("--visual-probe"),failedDirectory});
        QVERIFY(process.waitForFinished(45000));
        QVERIFY2(process.exitStatus()==QProcess::NormalExit,
            qPrintable(QString::fromLocal8Bit(process.readAllStandardError())));
        QVERIFY2(process.exitCode()!=0,
            qPrintable(QString::fromLocal8Bit(process.readAllStandardOutput())));
        QVERIFY(!QFileInfo::exists(QDir(failedDirectory).filePath(QStringLiteral("manifest.json"))));
        QFile failureFile(QDir(failedDirectory).filePath(QStringLiteral("failure.json")));
        QVERIFY2(failureFile.open(QIODevice::ReadOnly),
            qPrintable(QString::fromLocal8Bit(process.readAllStandardError())));
        const auto failure=QJsonDocument::fromJson(failureFile.readAll()).object();
        QCOMPARE(failure.value(QStringLiteral("status")).toString(),QStringLiteral("failed"));
        QVERIFY(!failure.value(QStringLiteral("passed")).toBool());
        QCOMPARE(failure.value(QStringLiteral("reason")).toString(),QStringLiteral("theme_load_failed"));
        QCOMPARE(failure.value(QStringLiteral("context")).toObject()
            .value(QStringLiteral("expectedTheme")).toString(),QStringLiteral("dark"));
        const auto metadata=failure.value(QStringLiteral("runMetadata")).toObject();
        QVERIFY(metadata.value(QStringLiteral("theme")).toString()!=QStringLiteral("dark"));
        QVERIFY(!metadata.value(QStringLiteral("environment")).toString().contains(QStringLiteral("fireplace")));
        failureFile.close();
        QVERIFY(failureFile.open(QIODevice::ReadOnly));
        const auto failureBytes=failureFile.readAll();
        failureFile.close();
        // A retry into a fresh directory must pass and leave the failed run's
        // independent evidence untouched. Run once per DPR suite (scale 1) to
        // keep the duplicate DPR 1.5 suite bounded.
        if(qEnvironmentVariable("QT_SCALE_FACTOR")!=QStringLiteral("1.5")) {
            const QString retryDirectory=directory.filePath(QStringLiteral("retry-run"));
            process.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
            process.start(QStringLiteral(DARKEYE_DVD_DEMO_EXECUTABLE),
                {QStringLiteral("--visual-probe"),retryDirectory});
            QVERIFY2(process.waitForFinished(60000),
                qPrintable(QString::fromLocal8Bit(process.readAllStandardError())));
            QVERIFY2(process.exitStatus()==QProcess::NormalExit && process.exitCode()==0,
                qPrintable(QString::fromLocal8Bit(process.readAllStandardError())));
            QFile manifestFile(QDir(retryDirectory).filePath(QStringLiteral("manifest.json")));
            QVERIFY(manifestFile.open(QIODevice::ReadOnly));
            const auto manifest=QJsonDocument::fromJson(manifestFile.readAll()).object();
            QVERIFY(manifest.value(QStringLiteral("passed")).toBool());
            QCOMPARE(manifest.value(QStringLiteral("status")).toString(),QStringLiteral("passed"));
            QVERIFY(!QFileInfo::exists(QDir(retryDirectory).filePath(QStringLiteral("failure.json"))));
            QVERIFY(!QFileInfo::exists(QDir(failedDirectory).filePath(QStringLiteral("manifest.json"))));
            QVERIFY(failureFile.open(QIODevice::ReadOnly));
            QCOMPARE(failureFile.readAll(),failureBytes);
        }
    }
#endif

};
QTEST_MAIN(DvdSceneTest)
#include "DvdSceneTest.moc"
