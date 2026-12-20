#include "QtTestEntry.h"
#include "LegacyLightingProbe.h"

#include "render3d/RhiSceneWidget.h"
#include <QFile>
#include <QDir>
#include <QFont>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <tuple>
#include <QTemporaryDir>
#include <QTest>
#include <QScopeGuard>
#include <QVBoxLayout>
#include <array>
#include <cmath>
#include <functional>
#include <limits>

using namespace darkeye::render3d;
namespace {
float channel(const QImage &image,int component)
{ return reinterpret_cast<const float *>(image.constScanLine(0))[component]; }
std::shared_ptr<const EnvironmentMap> constantEnvironment(const QString &directory,QString *error)
{
    QFile file(directory+"/constant.hdr");
    if(!file.open(QIODevice::WriteOnly)) return {};
    file.write("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 4 +X 8\n");
    for(int y=0;y<4;++y) {
        file.write(QByteArray::fromHex("02020008"));
        for(int value:{128,64,32,130}) { file.putChar(char(-120)); file.putChar(char(value)); }
    }
    file.close();
    return EnvironmentMap::loadHdr(file.fileName(),error);
}
std::shared_ptr<const EnvironmentMap> environment()
{
    static const auto result=[] {
        QTemporaryDir temp(QDir::currentPath()+"/lighting-XXXXXX");
        QString error;
        return constantEnvironment(temp.path(),&error);
    }();
    return result;
}
int brightness(QColor color) { return (color.red()+color.green()+color.blue())/3; }
QColor at(const QImage &image,const RhiSceneWidget &view,QVector3D point)
{
    const auto projected=view.camera().project(point,view.size());
    if(!projected) return {};
    const QPoint pixel(qRound(projected->x()*image.width()/view.width()),qRound(projected->y()*image.height()/view.height()));
    return image.rect().contains(pixel)?image.pixelColor(pixel):QColor{};
}
QVector3D floatPixel(const QImage &image,int x,int y)
{
    const auto *p=reinterpret_cast<const float *>(image.constScanLine(y))+4*x;
    return {p[0],p[1],p[2]};
}
bool writeRawHdr(const QString &path,int width,int height,
    const std::function<std::array<quint8,4>(int,int)> &texel)
{
    QFile file(path);
    if(!file.open(QIODevice::WriteOnly)) return false;
    file.write("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n");
    file.write(QByteArray("-Y ")+QByteArray::number(height)+" +X "+QByteArray::number(width)+"\n");
    for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
        const auto p=texel(x,y);
        for(const auto value:p) file.putChar(char(value));
    }
    return file.error()==QFileDevice::NoError;
}
std::shared_ptr<const EnvironmentMap> smallPresetEnvironment(const QString &path,QString *error)
{
    EnvironmentPreset preset;
    preset.name=QStringLiteral("test");
    preset.irradianceWidth=16; preset.irradianceHeight=8; preset.irradianceSamples=32;
    preset.specularWidth=32; preset.specularHeight=16; preset.specularLevels=5;
    preset.specularSamples=64; preset.specularMaxSamples=128; preset.adaptiveSpecularSamples=true;
    preset.brdfWidth=16; preset.brdfHeight=16; preset.brdfSamples=32;
    return EnvironmentMap::loadHdr(path,error,preset);
}
MeshData quadMesh(QVector3D a,QVector3D b,QVector3D c,QVector3D d)
{
    MeshData mesh;
    const auto normal=QVector3D::crossProduct(b-a,c-a).normalized();
    const std::array<QVector3D,4> points{a,b,c,d};
    const std::array<std::array<float,2>,4> uvs{{{0,1},{1,1},{1,0},{0,0}}};
    for(std::size_t i=0;i<points.size();++i)
        mesh.vertices.push_back({{points[i].x(),points[i].y(),points[i].z()},{1,1,1},
            {normal.x(),normal.y(),normal.z()},uvs[i]});
    mesh.indices={0,1,2,0,2,3};
    return mesh;
}

QVector2D octahedralSignNotZero(QVector2D v)
{
    return {v.x()<0.0f?-1.0f:1.0f,v.y()<0.0f?-1.0f:1.0f};
}
QVector2D octahedralEncodeCpu(QVector3D n)
{
    const float sum=std::max(std::abs(n.x())+std::abs(n.y())+std::abs(n.z()),0.00001f);
    n/=sum;
    if(n.z()<0.0f) {
        const auto sign=octahedralSignNotZero({n.x(),n.y()});
        const float oldX=n.x(),oldY=n.y();
        n.setX((1.0f-std::abs(oldY))*sign.x());
        n.setY((1.0f-std::abs(oldX))*sign.y());
    }
    return {n.x(),n.y()};
}
QVector3D octahedralDecodeCpu(QVector2D e)
{
    QVector3D n(e.x(),e.y(),1.0f-std::abs(e.x())-std::abs(e.y()));
    if(n.z()<0.0f) {
        const auto sign=octahedralSignNotZero({e.x(),e.y()});
        const float oldX=n.x(),oldY=n.y();
        n.setX((1.0f-std::abs(oldY))*sign.x());
        n.setY((1.0f-std::abs(oldX))*sign.y());
    }
    return n.normalized();
}
MeshData sphereMesh(int longitude=32,int latitude=16)
{
    MeshData mesh;
    mesh.vertexColorsSrgb=false;
    for(int y=0;y<=latitude;++y) {
        const float v=float(y)/float(latitude);
        const float theta=v*3.14159265358979323846f;
        for(int x=0;x<=longitude;++x) {
            const float u=float(x)/float(longitude);
            const float phi=u*2*3.14159265358979323846f;
            QVector3D n(std::sin(theta)*std::cos(phi),std::cos(theta),std::sin(theta)*std::sin(phi));
            mesh.vertices.push_back({{n.x()*0.5f,n.y()*0.5f,n.z()*0.5f},{1,1,1},
                {n.x(),n.y(),n.z()},{u,v}});
        }
    }
    for(int y=0;y<latitude;++y) for(int x=0;x<longitude;++x) {
        const int a=y*(longitude+1)+x,b=a+1,c=a+longitude+1,d=c+1;
        for(const int index:{a,c,b,b,c,d}) mesh.indices.push_back(quint32(index));
    }
    return mesh;
}
std::shared_ptr<TextureData> smallTextTexture()
{
    auto texture=std::make_shared<TextureData>();
    texture->image=QImage(256,128,QImage::Format_RGBA8888);
    texture->image.fill(QColor(210,210,210));
    QPainter painter(&texture->image);
    painter.setPen(QColor(20,20,20));
    painter.setFont(QFont(QStringLiteral("Arial"),18,QFont::Bold));
    painter.drawText(texture->image.rect(),Qt::AlignCenter,QStringLiteral("COAT 18% 0123"));
    painter.end();
    texture->mipmap=TextureData::Mipmap::Linear;
    return texture;
}
bool writeThemeHdr(const QString &path,int width,int height,float baseR,float baseG,float baseB,
    bool rotated=false)
{
    return writeRawHdr(path,width,height,[&](int x,int y) {
        const double sky=0.55+0.45*std::cos(3.141592653589793*y/std::max(1,height-1));
        const int sampleX=rotated?(x+width/2)%width:x;
        const double lon=0.65+0.35*std::cos(2*3.141592653589793*(sampleX+0.5)/width);
        const float r=float(baseR*(0.5+sky)*lon);
        const float g=float(baseG*(0.5+sky)*lon);
        const float b=float(baseB*(0.5+sky)*lon);
        return std::array<quint8,4>{{quint8(std::clamp(int(r*64),0,255)),
            quint8(std::clamp(int(g*64),0,255)),quint8(std::clamp(int(b*64),0,255)),130}};
    });
}
}

double srgbChannelToLinear(double c)
{
    return c<=0.04045?c/12.92:std::pow((c+0.055)/1.055,2.4);
}
std::shared_ptr<const EnvironmentMap> blackEnvironment()
{
    static const auto result=[] {
        QTemporaryDir temp(QDir::currentPath()+"/lighting-black-XXXXXX");
        QString error;
        const QString path=temp.path()+"/black.hdr";
        if(!writeRawHdr(path,4,4,[](int,int){return std::array<quint8,4>{0,0,0,0};})) return std::shared_ptr<const EnvironmentMap>{};
        return EnvironmentMap::loadHdr(path,&error);
    }();
    return result;
}
struct CpuLtcReference {
    double diffuse=0;
    double specular=0;
};
double cpuGgxBrdfNoFresnel(const QVector3D &n,const QVector3D &v,const QVector3D &l,double roughness)
{
    const double ndv=std::max(0.0,double(QVector3D::dotProduct(n,v)));
    const double ndl=std::max(0.0,double(QVector3D::dotProduct(n,l)));
    if(ndv<=0.0 || ndl<=0.0) return 0.0;
    const QVector3D h=(v+l).normalized();
    const double ndh=std::max(0.0,double(QVector3D::dotProduct(n,h)));
    const double a=roughness*roughness;
    const double a2=a*a;
    const double denom=ndh*ndh*(a2-1.0)+1.0;
    const double D=a2/(3.141592653589793*denom*denom);
    const double k=(roughness+1.0)*(roughness+1.0)/8.0;
    const double G=(ndv/(ndv*(1.0-k)+k))*(ndl/(ndl*(1.0-k)+k));
    return D*G/(4.0*ndv*ndl);
}
CpuLtcReference cpuLtcReference(const QVector3D &p,const QVector3D &n,const QVector3D &v,
    const QVector3D &center,const QVector3D &axisU,const QVector3D &axisV,
    float halfU,float halfV,double radiance,double albedo,double metallic,double roughness,int samples=96)
{
    CpuLtcReference result;
    const QVector3D emitting=QVector3D::crossProduct(axisU,axisV).normalized();
    const double dA=4.0*double(halfU)*double(halfV)/double(samples*samples);
    const QVector3D f0=QVector3D(0.04,0.04,0.04)*(1.0-metallic)+QVector3D(albedo,albedo,albedo)*metallic;
    const double pi=3.141592653589793;
    for(int j=0;j<samples;++j) for(int i=0;i<samples;++i) {
        const double u=(double(i)+0.5)/double(samples)*2.0-1.0;
        const double w=(double(j)+0.5)/double(samples)*2.0-1.0;
        const QVector3D q=center+axisU*(float(u*halfU))+axisV*(float(w*halfV));
        const QVector3D toSurface=p-q;
        const double dist2=double(QVector3D::dotProduct(toSurface,toSurface));
        const double dist=std::sqrt(dist2);
        if(dist<1e-6) continue;
        const double cosLight=double(QVector3D::dotProduct(emitting,toSurface))/dist;
        if(cosLight<=0.0) continue;
        // Direction from the surface toward the light sample.
        const QVector3D l=-toSurface/dist;
        const double ndl=std::max(0.0,double(QVector3D::dotProduct(n,l)));
        if(ndl<=0.0) continue;
        const double dOmega=cosLight/dist2*dA;
        result.diffuse+=(1.0-metallic)*albedo/pi*ndl*dOmega;
        const QVector3D h=(v+l).normalized();
        const double vdh=std::max(0.0,std::min(1.0,double(QVector3D::dotProduct(v,h))));
        const double fresnelTerm=std::pow(1.0-vdh,5.0);
        const double F=(double(f0.x())*(1.0-fresnelTerm)+fresnelTerm);
        result.specular+=cpuGgxBrdfNoFresnel(n,v,l,roughness)*ndl*F*dOmega;
    }
    result.diffuse*=radiance;
    result.specular*=radiance;
    return result;
}

class LightingTest final:public QObject {
    Q_OBJECT
private slots:
    void translatedMirrorSphereMatchesRoom()
    {
        // Encode hit X on the z=2 wall as linear red. The odd viewport puts
        // the optical axis exactly through the sphere pole, so the reflected
        // centre ray points along +Z at every translated pose.
        auto room=std::make_shared<EnvironmentMap>();
        for(int w=128;w;w/=2) {
            QImage mip(w,std::max(1,w/2),QImage::Format_RGBA32FPx4);
            for(int x=0;x<w;++x) {
                const double phi=2*3.141592653589793*((x+0.5)/w-0.5);
                const double hitX=2*std::cos(phi)/std::max(1e-6,std::sin(phi));
                const auto color=QColor::fromRgbF(float(std::clamp(0.5+0.25*hitX,0.0,1.0)),0,0);
                for(int y=0;y<mip.height();++y) mip.setPixelColor(x,y,color);
            }
            room->specular.push_back(mip);
        }
        room->radiance=room->irradiance=room->specular.front();
        room->brdf=QImage(2,2,QImage::Format_RGBA32FPx4);
        room->brdf.fill(Qt::red);
        auto probe=std::make_shared<ReflectionProbe>();
        probe->id=QStringLiteral("wall-ramp");
        probe->map=room;
        probe->lower={-2,-2,-2};
        probe->upper={2,2,2};
        probe->blendDistance=0.1f;
        QVERIFY(probe->valid());

        RhiSceneWidget view;
        view.setFixedColorBufferSize({321,321});
        view.setEnvironment(room);
        auto mesh=std::make_shared<MeshData>(sphereMesh(96,48));
        for(size_t i=0;i<mesh->indices.size();i+=3)
            std::swap(mesh->indices[i+1],mesh->indices[i+2]);
        auto mirror=std::make_shared<Material>();
        mirror->shading=Material::Shading::MetallicRoughness;
        mirror->metallic=1;
        mirror->roughness=0.04f;
        const auto node=view.scene()->createNode();
        QVERIFY(view.scene()->setMesh(node,mesh,mirror));
        LightingSettings light;
        light.imageBasedLighting=true;
        light.keyLightIntensity=0;
        light.probe=probe;
        view.setLighting(light);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        for(float x:{-1.f,0.f,1.f}) {
            Transform pose;
            pose.translation.setX(x);
            QVERIFY(view.scene()->setTransform(node,pose));
            Camera camera;
            camera.distance=1.5f;
            camera.target=pose.translation;
            QVERIFY(view.setCamera(camera));
            const auto image=view.grabFramebuffer();
            QCOMPARE(image.size(),QSize(321,321));
            const double encoded=image.pixelColor(160,160).redF();
            const double measured=4*(std::pow((encoded+0.055)/1.055,2.4)-0.5);
            qInfo()<<"Wall X reference"<<x<<"measured"<<measured;
            QVERIFY(std::abs(measured-x)<0.05);
            QVERIFY(view.statistics().probeBytes>0);
        }
    }

    void environmentPresetIntegrityRotationAndExtremePeak()
    {
        const auto legacy=environment();
        QVERIFY(legacy);
        QCOMPARE(legacy->preset,QStringLiteral("legacy"));
        QCOMPARE(int(legacy->specular.size()),8);
        QCOMPARE(legacy->specular.front().size(),QSize(128,64));
        QCOMPARE(legacy->irradiance.size(),QSize(32,16));
        QCOMPARE(legacy->brdf.size(),QSize(64,64));
        QTemporaryDir temp(QDir::currentPath()+"/lighting-XXXXXX");
        QVERIFY(temp.isValid());
        QString error;
        QVERIFY(constantEnvironment(temp.path(),&error));
        const auto high=EnvironmentMap::loadHdr(temp.filePath("constant.hdr"),&error,EnvironmentPreset::high());
        QVERIFY2(high,qPrintable(error));
        QCOMPARE(high->preset,QStringLiteral("high"));
        QCOMPARE(int(high->specular.size()),9);
        QCOMPARE(high->specular.front().size(),QSize(256,128));
        QCOMPARE(high->irradiance.size(),QSize(32,16));
        QCOMPARE(high->brdf.size(),QSize(128,128));
        const auto checkImage=[&](const QImage &image,const QVector3D &expected,bool constant) {
            QVERIFY(image.width()>0 && image.height()>0);
            for(int y=0;y<image.height();++y) for(int x=0;x<image.width();++x) {
                const auto c=floatPixel(image,x,y);
                QVERIFY2(std::isfinite(c.x())&&std::isfinite(c.y())&&std::isfinite(c.z()),
                    qPrintable(QString("non-finite at %1,%2").arg(x).arg(y)));
                QVERIFY(c.x()>=0 && c.y()>=0 && c.z()>=0);
                QVERIFY(c.x()<=65504 && c.y()<=65504 && c.z()<=65504);
                if(constant) {
                    QVERIFY2(std::abs(c.x()-expected.x())<0.01f&&std::abs(c.y()-expected.y())<0.01f
                        &&std::abs(c.z()-expected.z())<0.01f,qPrintable(QString("constant mismatch %1,%2").arg(x).arg(y)));
                }
            }
        };
        checkImage(high->irradiance,{2,1,0.5f},true);
        checkImage(high->brdf,{},false);
        for(const auto &mip:high->specular) {
            QVERIFY(mip.width()<=256 && mip.height()<=128);
            checkImage(mip,{2,1,0.5f},true);
        }
        QCOMPARE(high->specular.back().size(),QSize(1,1));
        // Longitude rotation equivalence on an even-width periodic input.
        const int width=16,height=8;
        const auto gradient=[&](int x,int y) {
            const double wave=0.5+0.5*std::cos(2*3.141592653589793*(x+0.5)/width);
            const int value=int(std::lround(35.0+150.0*wave+0.5*y));
            return std::array<quint8,4>{{quint8(value),quint8(120+y),quint8(240-value),136}};
        };
        const auto rotatedGradient=[&](int x,int y) { return gradient((x+width/2)%width,y); };
        QVERIFY(writeRawHdr(temp.filePath("gradient.hdr"),width,height,gradient));
        QVERIFY(writeRawHdr(temp.filePath("gradient-rotated.hdr"),width,height,rotatedGradient));
        const auto base=smallPresetEnvironment(temp.filePath("gradient.hdr"),&error);
        QVERIFY2(base,qPrintable(error));
        const auto rotated=smallPresetEnvironment(temp.filePath("gradient-rotated.hdr"),&error);
        QVERIFY2(rotated,qPrintable(error));
        const auto compareRotated=[&](const QImage &a,const QImage &b,float tolerance) {
            QCOMPARE(a.size(),b.size());
            for(int y=0;y<a.height();++y) for(int x=0;x<a.width();++x) {
                const auto expected=floatPixel(a,(x+a.width()/2)%a.width(),y);
                const auto actual=floatPixel(b,x,y);
                QVERIFY2(std::abs(actual.x()-expected.x())<tolerance
                    &&std::abs(actual.y()-expected.y())<tolerance
                    &&std::abs(actual.z()-expected.z())<tolerance,
                    qPrintable(QString("rotation mismatch %1,%2: %3 vs %4").arg(x).arg(y)
                        .arg(actual.x()).arg(expected.x())));
            }
        };
        compareRotated(base->irradiance,rotated->irradiance,0.5f);
        QCOMPARE(int(base->specular.size()),int(rotated->specular.size()));
        for(std::size_t level=0;level<base->specular.size();++level)
            compareRotated(base->specular[level],rotated->specular[level],2.0f);
        // A single extreme texel must stay finite and bounded in every mip.
        QVERIFY(writeRawHdr(temp.filePath("peak.hdr"),8,4,[](int x,int y) {
            if(x==0&&y==0) return std::array<quint8,4>{{255,255,255,255}};
            return std::array<quint8,4>{{0,0,0,0}};
        }));
        const auto peak=smallPresetEnvironment(temp.filePath("peak.hdr"),&error);
        QVERIFY2(peak,qPrintable(error));
        float peakValue=0;
        for(const auto &image:peak->specular) for(int y=0;y<image.height();++y) for(int x=0;x<image.width();++x) {
            const auto c=floatPixel(image,x,y);
            QVERIFY(std::isfinite(c.x())&&std::isfinite(c.y())&&std::isfinite(c.z()));
            QVERIFY(c.x()>=0 && c.y()>=0 && c.z()>=0 && c.x()<=65504 && c.y()<=65504 && c.z()<=65504);
            peakValue=std::max({peakValue,c.x(),c.y(),c.z()});
        }
        QVERIFY2(peakValue>1000.0f,qPrintable(QString("peak response %1").arg(peakValue)));
        for(int y=0;y<peak->irradiance.height();++y) for(int x=0;x<peak->irradiance.width();++x) {
            const auto c=floatPixel(peak->irradiance,x,y);
            QVERIFY(std::isfinite(c.x())&&std::isfinite(c.y())&&std::isfinite(c.z()));
        }
    }

    void shadowBiasUsesTexelFootprintAndKeepsContact()
    {
        RhiSceneWidget view;
        view.resize(800,600);
        auto scene=std::make_shared<Scene>();
        auto material=std::make_shared<Material>();
        material->shading=Material::Shading::MetallicRoughness;
        material->doubleSided=true;
        material->baseColor={0.65f,0.65f,0.65f,1};
        material->roughness=0.9f;
        auto floor=std::make_shared<MeshData>(quadMesh(
            {-0.4f,0,0.4f},{0.4f,0,0.4f},{0.4f,0,-0.4f},{-0.4f,0,-0.4f}));
        scene->setMesh(scene->createNode(),floor,material);
        auto cube=std::make_shared<MeshData>(coloredCube());
        for(auto &vertex:cube->vertices) vertex.color={1,1,1};
        const auto blocker=scene->createNode();
        scene->setMesh(blocker,cube,material);
        Transform initialBlocker;
        initialBlocker.scale={0.05f,0.015f,0.05f};
        initialBlocker.translation={0,0.015f,0};
        scene->setTransform(blocker,initialBlocker);
        view.setScene(scene);
        Camera camera;
        camera.target={0,0.055f,0};
        camera.distance=1.25f;
        camera.pitch=-32.0f;
        view.setCamera(camera);
        LightingSettings settings;
        settings.keyLightDirection={-0.6f,1.0f,0.25f};
        settings.keyLightIntensity=3.0f;
        settings.ambientOcclusion=false;
        settings.imageBasedLighting=false;
        settings.environmentBackground=false;
        settings.toneMapping=false;
        view.setLighting(settings);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto unshadowed=view.grabFramebuffer();
        const auto checkHeight=[&](float halfHeight) {
            Transform transform;
            transform.scale={0.05f,halfHeight,0.05f};
            transform.translation={0,halfHeight,0};
            scene->setTransform(blocker,transform);
            view.update();
            settings.shadows=true;
            view.setLighting(settings);
            const auto shadowed=view.grabFramebuffer();
            QVERIFY(!shadowed.isNull());
            // A floor point just outside the base on the shadow side (clear of camera
            // occlusion by the blocker) must
            // stay in contact with the blocker's cast shadow (no peter-panning).
            const QVector3D contactPoint(0.058f,0.0f,0.0f);
            const auto before=at(unshadowed,view,contactPoint);
            const auto after=at(shadowed,view,contactPoint);
            QVERIFY2(brightness(after)<brightness(before)-12,
                qPrintable(QString("height %1 contact %2 -> %3")
                    .arg(halfHeight).arg(before.name(),after.name())));
            const auto &stats=view.statistics();
            QVERIFY(stats.shadowWorldTexel>0);
            QVERIFY(stats.shadowDepthRange>0);
            QVERIFY(stats.shadowLightWidth>0 && stats.shadowLightHeight>0);
            QVERIFY(std::abs(stats.shadowWorldTexel
                - std::max(stats.shadowLightWidth,stats.shadowLightHeight)/2048.0f)<0.0001f);
        };
        checkHeight(0.015f); // thin card
        checkHeight(0.09f);  // thick case
        // A/B rollback: the legacy double constant bias shrinks the rendered
        // shadow near the contact edge relative to the texel-scaled path.
        {
            Transform clearTransform;
            clearTransform.scale={0.05f,0.015f,0.05f};
            clearTransform.translation={0,0.015f,0};
            scene->setTransform(blocker,clearTransform);
            view.update();
            settings.shadows=true; settings.legacyShadowBias=false; view.setLighting(settings);
            const auto corrected=view.grabFramebuffer();
            settings.legacyShadowBias=true; view.setLighting(settings);
            const auto legacy=view.grabFramebuffer();
            int correctedDarker=0,legacyDarker=0,maxDiff=0;
            for(int y=0;y<corrected.height();++y) for(int x=0;x<corrected.width();++x) {
                const int a=brightness(corrected.pixelColor(x,y));
                const int b=brightness(legacy.pixelColor(x,y));
                if(a<b-5) ++correctedDarker;
                if(b<a-5) ++legacyDarker;
                maxDiff=std::max(maxDiff,std::abs(a-b));
            }
            QVERIFY2(correctedDarker>legacyDarker*4&&correctedDarker>50&&maxDiff>=8,
                qPrintable(QString("shadow A/B correctedDarker %1 legacyDarker %2 maxDiff %3")
                    .arg(correctedDarker).arg(legacyDarker).arg(maxDiff)));
            const auto artifacts=qEnvironmentVariable("DARKEYE_RENDER3D_P0_VISUAL_ARTIFACTS");
            if(!artifacts.isEmpty()) {
                QVERIFY(QDir().mkpath(artifacts));
                QVERIFY(corrected.save(QDir(artifacts).filePath(QStringLiteral("shadow-corrected.png"))));
                QVERIFY(legacy.save(QDir(artifacts).filePath(QStringLiteral("shadow-legacy.png"))));
                QJsonObject metrics{{"category",QStringLiteral("shadow-texel-bias-contact")},
                    {"correctedDarkerPixels",correctedDarker},{"legacyDarkerPixels",legacyDarker},
                    {"maxChannelDelta",maxDiff},
                    {"roi",QJsonObject{{"width",corrected.width()},{"height",corrected.height()}}}};
                QFile file(QDir(artifacts).filePath(QStringLiteral("shadow-metrics.json")));
                QVERIFY(file.open(QIODevice::WriteOnly));
                file.write(QJsonDocument(metrics).toJson());
            }
            settings.legacyShadowBias=false; settings.shadows=false;
        }
        settings.shadows=false;
        view.setLighting(settings);
        QVERIFY(!view.grabFramebuffer().isNull());
        QCOMPARE(view.statistics().shadowWorldTexel,0.0f);
        QVERIFY(view.lastError().isEmpty());
    }

    void aoDepthAwareUpsamplingPreservesSilhouetteBackground()
    {
        auto material=std::make_shared<Material>();
        material->shading=Material::Shading::MetallicRoughness;
        material->doubleSided=true;
        material->baseColor={0.65f,0.65f,0.65f,1};
        material->roughness=0.95f;
        auto scene=std::make_shared<Scene>();
        const auto background=quadMesh({-1.2f,-1.2f,-0.8f},{1.2f,-1.2f,-0.8f},
            {1.2f,1.2f,-0.8f},{-1.2f,1.2f,-0.8f});
        scene->setMesh(scene->createNode(),std::make_shared<MeshData>(background),material);
        RhiSceneWidget view;
        view.resize(640,480);
        view.setScene(scene);
        Camera camera;
        camera.target={0,0,0};
        camera.distance=2.5f;
        view.setCamera(camera);
        LightingSettings settings;
        settings.ambientOcclusion=true;
        settings.aoRadius=0.35f;
        settings.aoStrength=3.0f;
        settings.keyLightIntensity=0.0f;
        settings.toneMapping=false;
        settings.debugView=DebugView::AmbientOcclusion;
        view.setLighting(settings);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto flatLegacy=view.grabFramebuffer();
        settings.aoDepthAwareUpsampling=true;
        view.setLighting(settings);
        const auto flatBilateral=view.grabFramebuffer();
        QVERIFY(!flatLegacy.isNull() && !flatBilateral.isNull());
        const auto flatCenter=flatBilateral.pixelColor(flatBilateral.width()/2,flatBilateral.height()/2);
        QVERIFY2(brightness(flatCenter)>=252,qPrintable(QString("flat AO %1").arg(flatCenter.name())));
        // Two narrow walls forming a V produce a dark 90-degree crevice whose
        // outer silhouette borders the flat bright background plane.
        const auto walls=scene->createNode();
        const auto left=quadMesh({-0.04f,-0.35f,0.06f},{0, -0.35f,-0.12f},
            {0,0.35f,-0.12f},{-0.04f,0.35f,0.06f});
        const auto right=quadMesh({0.04f,-0.35f,0.06f},{0.04f,0.35f,0.06f},
            {0,0.35f,-0.12f},{0,-0.35f,-0.12f});
        const auto leftNode=scene->createNode(walls);
        const auto rightNode=scene->createNode(walls);
        scene->setMesh(leftNode,std::make_shared<MeshData>(left),material);
        scene->setMesh(rightNode,std::make_shared<MeshData>(right),material);
        settings.aoDepthAwareUpsampling=false;
        view.setLighting(settings);
        const auto legacy=view.grabFramebuffer();
        settings.aoDepthAwareUpsampling=true;
        view.setLighting(settings);
        const auto bilateral=view.grabFramebuffer();
        int changed=0,maxPositive=0,maxNegative=0;
        for(int y=0;y<legacy.height();++y) for(int x=0;x<legacy.width();++x) {
            const int delta=brightness(bilateral.pixelColor(x,y))-brightness(legacy.pixelColor(x,y));
            if(delta!=0) ++changed;
            maxPositive=std::max(maxPositive,delta);
            maxNegative=std::max(maxNegative,-delta);
        }
        // Legacy linear upsampling bleeds dark crevice AO onto the bright
        // background and bright background AO into the dark edge. The
        // bilateral path rejects cross-silhouette taps and reduces both errors.
        QVERIFY2(changed>16,qPrintable(QString("bilateral edge changes %1").arg(changed)));
        QVERIFY2(maxPositive>=2,qPrintable(QString("background halo reduction %1").arg(maxPositive)));
        QVERIFY2(maxNegative>=2,qPrintable(QString("foreground edge correction %1").arg(maxNegative)));
        const auto flatLegacyCenter=flatLegacy.pixelColor(flatLegacy.width()/2,flatLegacy.height()/2);
        QVERIFY2(brightness(flatLegacyCenter)>=252&&brightness(flatCenter)>=252,
            qPrintable(QString("flat AO legacy %1 bilateral %2").arg(brightness(flatLegacyCenter)).arg(brightness(flatCenter))));
        const auto seam=at(bilateral,view,{0,0,-0.12f});
        QVERIFY2(brightness(seam)<235,qPrintable(QString("V crevice AO %1").arg(seam.name())));
        const auto artifacts=qEnvironmentVariable("DARKEYE_RENDER3D_P0_VISUAL_ARTIFACTS");
        if(!artifacts.isEmpty()) {
            QVERIFY(QDir().mkpath(artifacts));
            QVERIFY(legacy.save(QDir(artifacts).filePath(QStringLiteral("ao-legacy.png"))));
            QVERIFY(bilateral.save(QDir(artifacts).filePath(QStringLiteral("ao-bilateral.png"))));
            QImage difference(legacy.size(),QImage::Format_RGB888);
            difference.fill(Qt::black);
            for(int y=0;y<legacy.height();++y) for(int x=0;x<legacy.width();++x) {
                const auto a=legacy.pixelColor(x,y),b=bilateral.pixelColor(x,y);
                difference.setPixelColor(x,y,QColor(
                    std::clamp(std::abs(a.red()-b.red())*4,0,255),
                    std::clamp(std::abs(a.green()-b.green())*4,0,255),
                    std::clamp(std::abs(a.blue()-b.blue())*4,0,255)));
            }
            QVERIFY(difference.save(QDir(artifacts).filePath(QStringLiteral("ao-diff-x4.png"))));
            QJsonObject metrics{{"category",QStringLiteral("ao-bilateral-silhouette")},
                {"changedPixels",changed},{"maxPositiveDelta",maxPositive},
                {"maxNegativeDelta",maxNegative},
                {"flatLegacyLuma",brightness(flatLegacyCenter)},
                {"flatBilateralLuma",brightness(flatCenter)},
                {"creviceBilateralLuma",brightness(seam)},
                {"roi",QJsonObject{{"width",legacy.width()},{"height",legacy.height()}}}};
            QFile file(QDir(artifacts).filePath(QStringLiteral("ao-metrics.json")));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(QJsonDocument(metrics).toJson());
        }
        QVERIFY(view.lastError().isEmpty());
    }

    void debugViewsAreOptInAndDistinct()
    {
        const auto env=environment();
        QVERIFY(env);
        RhiSceneWidget view;
        view.resize(320,240);
        view.setEnvironment(env);
        auto scene=std::make_shared<Scene>();
        auto material=std::make_shared<Material>();
        material->shading=Material::Shading::MetallicRoughness;
        material->baseColor={0.45f,0.55f,0.65f,1};
        material->roughness=0.35f; material->clearcoat=0.6f; material->clearcoatRoughness=0.15f;
        auto mesh=std::make_shared<MeshData>(coloredCube());
        for(auto &vertex:mesh->vertices) vertex.color={1,1,1};
        scene->setMesh(scene->createNode(),mesh,material);
        view.setScene(scene);
        LightingSettings settings;
        settings.imageBasedLighting=true;
        settings.keyLightIntensity=2.0f;
        view.setLighting(settings);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto off=view.grabFramebuffer();
        QVERIFY(!off.isNull());
        const auto differs=[](const QImage &a,const QImage &b) {
            for(int y=16;y<a.height()-16;y+=7) for(int x=16;x<a.width()-16;x+=7)
                if(std::abs(brightness(a.pixelColor(x,y))-brightness(b.pixelColor(x,y)))>1) return true;
            return false;
        };
        QImage previous=off;
        for(const auto mode:{DebugView::Normals,DebugView::LinearDepth,DebugView::IblOnly,DebugView::Clearcoat}) {
            settings.debugView=mode;
            view.setLighting(settings);
            const auto image=view.grabFramebuffer();
            QVERIFY(!image.isNull());
            QVERIFY2(differs(image,previous),qPrintable(QString("debug view %1 unchanged").arg(int(mode))));
            previous=image;
        }
        settings.debugView=DebugView::Off;
        view.setLighting(settings);
        const auto restored=view.grabFramebuffer();
        QVERIFY(!restored.isNull());
        for(int y=16;y<restored.height()-16;y+=11) for(int x=16;x<restored.width()-16;x+=11)
            QCOMPARE(restored.pixelColor(x,y),off.pixelColor(x,y));
        QVERIFY(view.lastError().isEmpty());
    }

    void aoCullsOffscreenMeshesButShadowsKeepCasters()
    {
        RhiSceneWidget view;
        view.resize(320,240);
        auto scene=std::make_shared<Scene>();
        const auto mesh=std::make_shared<const MeshData>(coloredCube());
        QVERIFY(scene->setMesh(scene->createNode(),mesh));
        view.setScene(scene);
        LightingSettings settings;
        settings.ambientOcclusion=true;
        view.setLighting(settings);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(!view.grabFramebuffer().isNull());
        const auto visibleDraws=view.statistics().drawCalls;
        const auto offscreen=scene->createNode();
        QVERIFY(scene->setMesh(offscreen,mesh));
        Transform pose;
        pose.translation={100,0,0};
        QVERIFY(scene->setTransform(offscreen,pose));
        QVERIFY(!view.grabFramebuffer().isNull());
        QCOMPARE(view.statistics().visibleItems,1);
        QCOMPARE(view.statistics().drawCalls,visibleDraws);
        settings.shadows=true;
        view.setLighting(settings);
        QVERIFY(!view.grabFramebuffer().isNull());
        // Both meshes must still be submitted to the light's shadow pass.
        QCOMPARE(view.statistics().drawCalls,visibleDraws+2);
        QVERIFY(view.lastError().isEmpty());
    }

    void keyLightDirectionFollowsCamera()
    {
        RhiSceneWidget view; view.resize(320,240);
        auto scene=std::make_shared<Scene>();
        auto material=std::make_shared<Material>();
        material->shading=Material::Shading::MetallicRoughness;
        material->baseColor={0.25f,0.25f,0.25f,1}; material->roughness=0.9f;
        auto cube=coloredCube();
        for(auto &vertex:cube.vertices) vertex.color={1,1,1};
        scene->setMesh(scene->createNode(),std::make_shared<MeshData>(cube),material);
        view.setScene(scene);
        LightingSettings light; light.keyLightDirection={0,0,1};
        view.setLighting(light); view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto center=[&] {const auto image=view.grabFramebuffer(); return brightness(image.pixelColor(image.width()/2,image.height()/2));};
        const int front=center();
        light.keyLightDirection={0,0,-1}; view.setLighting(light);
        const int back=center(); QVERIFY(front>back+25);
        auto camera=view.camera(); camera.yaw=180; view.setCamera(camera);
        light.keyLightDirection={0,0,1}; view.setLighting(light);
        const int fixed=center();
        light.keyLightCameraRelative=true; view.setLighting(light);
        QVERIFY(center()>fixed+25);
        QVERIFY(view.lastError().isEmpty());
    }

    void hdrDecodeConvolutionAndInvalidInput()
    {
        QTemporaryDir temp(QDir::currentPath()+"/lighting-XXXXXX");
        QVERIFY(temp.isValid());
        QString error;
        const auto map=constantEnvironment(temp.path(),&error);
        QVERIFY2(map,qPrintable(error));
        QCOMPARE(map->radiance.size(),QSize(8,4));
        QCOMPARE(channel(map->radiance,0),2.0f);
        QCOMPARE(channel(map->radiance,1),1.0f);
        QCOMPARE(channel(map->radiance,2),0.5f);
        QVERIFY(std::abs(channel(map->irradiance,0)-2.0f)<0.001f);
        QCOMPARE(map->specular.size(),std::size_t(8));
        for(const auto &image:map->specular) QVERIFY(std::abs(channel(image,1)-1.0f)<0.001f);
        QVERIFY(channel(map->brdf,0)>=0 && channel(map->brdf,0)<=1);
        QFile corrupt(temp.filePath("corrupt.hdr"));
        QVERIFY(corrupt.open(QIODevice::WriteOnly)); corrupt.write("invalid"); corrupt.close();
        QVERIFY(!EnvironmentMap::loadHdr(corrupt.fileName(),&error)); QVERIFY(!error.isEmpty());
        QVERIFY(corrupt.open(QIODevice::WriteOnly));
        corrupt.write("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 4 +X 8\n");
        corrupt.write(QByteArray::fromHex("0202000880")); corrupt.close();
        QVERIFY(!EnvironmentMap::loadHdr(corrupt.fileName(),&error));
        QVERIFY(error.contains("HDR"));
    }
    void environmentBackgroundIblAndExposure()
    {
        QVERIFY(environment());
        QWidget first,second;
        QVBoxLayout firstLayout(&first),secondLayout(&second);
        RhiSceneWidget view;
        view.resize(320,240); view.setEnvironment(environment());
        LightingSettings settings;
        settings.environmentBackground=settings.toneMapping=true;
        view.setLighting(settings); view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_VERIFY(view.statistics().submittedFrames>0);
        const auto background=view.grabFramebuffer();
        const auto color=background.pixelColor(background.width()/2,background.height()/2);
        QVERIFY(color.red()>color.green() && color.green()>color.blue());
        QVERIFY(color.red()>240);
        settings.exposure=0.25f; view.setLighting(settings);
        const auto darker=view.grabFramebuffer();
        QVERIFY(brightness(darker.pixelColor(darker.width()/2,darker.height()/2))<brightness(color)-20);
        settings.toneMapping=false; settings.exposure=0.1f; view.setLighting(settings);
        const auto raw=view.grabFramebuffer();
        const auto rawColor=raw.pixelColor(raw.width()/2,raw.height()/2);
        QVERIFY(std::abs(rawColor.red()-124)<=3); // linear 2.0 * exposure .1, encoded as sRGB
        settings.toneMapping=true;
        auto scene=std::make_shared<Scene>();
        auto mesh=std::make_shared<MeshData>(coloredCube());
        for(auto &vertex:mesh->vertices) vertex.color={1,1,1};
        auto material=std::make_shared<Material>();
        material->shading=Material::Shading::MetallicRoughness; material->metallic=1;
        material->roughness=0.15f; material->doubleSided=true;
        scene->setMesh(scene->createNode(),mesh,material); view.setScene(scene);
        settings.environmentBackground=false; settings.exposure=1; settings.imageBasedLighting=false;
        view.setLighting(settings); const auto noIbl=view.grabFramebuffer();
        settings.imageBasedLighting=true; view.setLighting(settings); const auto ibl=view.grabFramebuffer();
        const auto before=noIbl.pixelColor(noIbl.width()/2,noIbl.height()/2);
        const auto after=ibl.pixelColor(ibl.width()/2,ibl.height()/2);
        QVERIFY2(after.red()>before.red()+30,qPrintable(QString("IBL %1 -> %2").arg(before.name(),after.name())));
        QVERIFY(after.red()>after.blue()+10);
        view.setFixedSize(320,240);
        view.setParent(&first); firstLayout.addWidget(&view); first.show(); view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&first));
        QVERIFY(!view.grabFramebuffer().isNull());
        const auto generation=view.statistics().resourceGenerations;
        view.setParent(&second); secondLayout.addWidget(&view); second.show(); view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&second));
        const auto recreated=view.grabFramebuffer();
        QVERIFY(view.statistics().resourceGenerations>generation);
        const auto recreatedColor=recreated.pixelColor(recreated.width()/2,recreated.height()/2);
        QVERIFY(recreatedColor.red()>recreatedColor.blue()+10);
        view.setEnvironment({});
        QVERIFY(!view.grabFramebuffer().isNull());
        view.setEnvironment(environment());
        QVERIFY(!view.grabFramebuffer().isNull());
        QVERIFY(view.lastError().isEmpty());
    }
    void failedEnvironmentUpdatePreservesUploadedTextures()
    {
        const auto valid = environment();
        QVERIFY(valid);
        RhiSceneWidget view;
        view.resize(320, 240);
        LightingSettings settings;
        settings.environmentBackground = true;
        view.setLighting(settings);
        view.setEnvironment(valid);
        const auto before = view.grabFramebuffer();
        QVERIFY(!before.isNull());
        QVERIFY(view.lastError().isEmpty());

        auto broken = std::make_shared<EnvironmentMap>(*valid);
        broken->irradiance = {};
        view.setEnvironment(broken);
        QVERIFY(!view.grabFramebuffer().isNull());
        QCOMPARE(view.lastError(), QStringLiteral("Empty environment image"));

        view.setEnvironment(valid);
        const auto recovered = view.grabFramebuffer();
        QVERIFY(!recovered.isNull());
        QVERIFY(view.lastError().isEmpty());
        const auto center = before.rect().center();
        QCOMPARE(recovered.pixelColor(center), before.pixelColor(center));
    }

    void environmentRotationMovesBackgroundAndIbl()
    {
        QVERIFY(environment());
        auto map=std::make_shared<EnvironmentMap>(*environment());
        const auto hemispheres=[](QImage &image) {
            for(int y=0;y<image.height();++y) {
                auto *row=reinterpret_cast<float *>(image.scanLine(y));
                for(int x=0;x<image.width();++x) {
                    row[4*x]=x<image.width()/2?2.0f:0.05f;
                    row[4*x+1]=0.05f;
                    row[4*x+2]=x<image.width()/2?0.05f:2.0f;
                    row[4*x+3]=1;
                }
            }
        };
        hemispheres(map->radiance); hemispheres(map->irradiance);
        for(auto &image:map->specular) hemispheres(image);
        RhiSceneWidget view;
        view.resize(320,240); view.setEnvironment(map);
        LightingSettings settings; settings.environmentBackground=settings.toneMapping=true;
        view.setLighting(settings); view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto center=[&] {
            const auto image=view.grabFramebuffer();
            return image.pixelColor(image.width()/2,image.height()/2);
        };
        const auto original=center();
        settings.environmentRotation=180; view.setLighting(settings);
        const auto rotated=center();
        QVERIFY(original.red()>original.blue()+80);
        QVERIFY(rotated.blue()>rotated.red()+80);
        settings.environmentRotation=360; view.setLighting(settings);
        const auto fullCircle=center();
        QVERIFY(std::abs(fullCircle.red()-original.red())<=2);
        QVERIFY(std::abs(fullCircle.blue()-original.blue())<=2);
        auto scene=std::make_shared<Scene>();
        auto mesh=std::make_shared<MeshData>(coloredCube());
        for(auto &vertex:mesh->vertices) vertex.color={1,1,1};
        auto material=std::make_shared<Material>();
        material->shading=Material::Shading::MetallicRoughness;
        material->metallic=1; material->roughness=0.1f;
        scene->setMesh(scene->createNode(),mesh,material); view.setScene(scene);
        settings.environmentBackground=false; settings.imageBasedLighting=true; settings.environmentRotation=0;
        view.setLighting(settings); const auto reflection=center();
        const auto uploads=view.statistics().geometryUploads;
        settings.environmentRotation=180; view.setLighting(settings);
        const auto rotatedReflection=center();
        QVERIFY(reflection.blue()>reflection.red()+50);
        QVERIFY(rotatedReflection.red()>rotatedReflection.blue()+50);
        QCOMPARE(view.statistics().geometryUploads,uploads);
        QVERIFY(view.lastError().isEmpty());
    }

    void aoAndDirectionalCastShadow()
    {
        RhiSceneWidget view; view.resize(640,480);
        auto scene=std::make_shared<Scene>();
        auto floor=std::make_shared<MeshData>(); floor->vertexColorsSrgb=false;
        floor->vertices={{{-1,0,1},{1,1,1},{0,1,0}},{{1,0,1},{1,1,1},{0,1,0}},
            {{1,0,-1},{1,1,1},{0,1,0}},{{-1,0,-1},{1,1,1},{0,1,0}}};
        floor->indices={0,1,2,0,2,3};
        auto material=std::make_shared<Material>(); material->shading=Material::Shading::MetallicRoughness;
        material->doubleSided=true; material->baseColor={0.6f,0.6f,0.6f,1};
        scene->setMesh(scene->createNode(),floor,material);
        auto cube=std::make_shared<MeshData>(coloredCube());
        for(auto &vertex:cube->vertices) vertex.color={1,1,1};
        const auto blocker=scene->createNode(); scene->setMesh(blocker,cube,material);
        Transform transform; transform.scale={0.18f,0.18f,0.18f}; transform.translation={0,0.18f,0};
        scene->setTransform(blocker,transform); view.setScene(scene);
        Camera camera; camera.target={0,0.12f,0}; camera.distance=2.3f; camera.pitch=-35; view.setCamera(camera);
        view.show(); QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_VERIFY(view.statistics().submittedFrames>0);
        const auto unshadowed=view.grabFramebuffer();
        LightingSettings settings; settings.shadows=true; view.setLighting(settings);
        const auto shadowed=view.grabFramebuffer();
        const QVector3D shadowPoint(-0.28f,0,-0.25f);
        const auto before=at(unshadowed,view,shadowPoint),after=at(shadowed,view,shadowPoint);
        QVERIFY2(brightness(after)<brightness(before)-20,qPrintable(QString("shadow %1 -> %2").arg(before.name(),after.name())));
        // Moving the occluder must move/remove the shadow, not bake it into a material.
        transform.translation.setX(0.65f); scene->setTransform(blocker,transform); view.update();
        const auto moved=view.grabFramebuffer();
        QVERIFY(brightness(at(moved,view,shadowPoint))>brightness(after)+20);
        transform.translation.setX(0); scene->setTransform(blocker,transform); view.update();
        settings.shadows=false; settings.ambientOcclusion=true; settings.aoRadius=0.2f; settings.aoStrength=2; view.setLighting(settings);
        const auto ao=view.grabFramebuffer();
        int darkening=0;
        for(float x=0.20f;x<0.40f;x+=0.02f) for(float z=0.08f;z<0.3f;z+=0.02f)
            darkening=std::max(darkening,brightness(at(unshadowed,view,{x,0,z}))-brightness(at(ao,view,{x,0,z})));
        QVERIFY2(darkening>=8,qPrintable(QString("AO contact darkening %1").arg(darkening)));
        QVERIFY(std::abs(brightness(at(unshadowed,view,{0.7f,0,0.6f}))-brightness(at(ao,view,{0.7f,0,0.6f})))<=3);
        const auto uploads=view.statistics().geometryUploads;
        view.resize(500,360); view.setSampleCount(4); settings.shadows=true; view.setLighting(settings);
        QVERIFY(!view.grabFramebuffer().isNull());
        QCOMPARE(view.statistics().geometryUploads,uploads);
        const auto effectBytes=view.statistics().textureBytes;
        settings.shadows=settings.ambientOcclusion=false; view.setLighting(settings);
        QVERIFY(!view.grabFramebuffer().isNull());
        QVERIFY(view.statistics().textureBytes<effectBytes);
        QVERIFY(view.lastError().isEmpty());
    }
    void octahedralRoundTripKeepsZeroAxes()
    {
        const QVector3D directions[]={
            {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1},
            {1,0,-1},{-1,0,-1},{0,1,-1},{0,-1,-1},{0.3f,0.4f,-0.5f}};
        for(const auto &direction:directions) {
            const auto n=direction.normalized();
            const auto decoded=octahedralDecodeCpu(octahedralEncodeCpu(n));
            QVERIFY2((decoded-n).length()<0.0002f,
                qPrintable(QString("oct roundtrip %1,%2,%3 -> %4,%5,%6")
                    .arg(n.x()).arg(n.y()).arg(n.z())
                    .arg(decoded.x()).arg(decoded.y()).arg(decoded.z())));
        }
        const auto negativeZ=octahedralDecodeCpu(octahedralEncodeCpu({0,0,-1}));
        QVERIFY(negativeZ.z()<-0.999f);
        const auto negativeY=octahedralDecodeCpu(octahedralEncodeCpu(QVector3D(0,1,-1).normalized()));
        QVERIFY(negativeY.y()>0.5f);
        const auto neutral=octahedralDecodeCpu({0,0});
        QVERIFY((neutral-QVector3D(0,0,1)).length()<0.0001f);
    }

    void aoBilateralRejectsEmptyBackgroundAndThinTransmissiveEdges()
    {
        auto material=std::make_shared<Material>();
        material->shading=Material::Shading::MetallicRoughness;
        material->doubleSided=true;
        material->baseColor={0.65f,0.65f,0.65f,1};
        material->roughness=0.95f;
        auto scene=std::make_shared<Scene>();
        const auto walls=scene->createNode();
        const auto left=quadMesh({-0.04f,-0.35f,0.06f},{0,-0.35f,-0.12f},
            {0,0.35f,-0.12f},{-0.04f,0.35f,0.06f});
        const auto right=quadMesh({0.04f,-0.35f,0.06f},{0.04f,0.35f,0.06f},
            {0,0.35f,-0.12f},{0,-0.35f,-0.12f});
        const auto leftNode=scene->createNode(walls);
        const auto rightNode=scene->createNode(walls);
        scene->setMesh(leftNode,std::make_shared<MeshData>(left),material);
        scene->setMesh(rightNode,std::make_shared<MeshData>(right),material);
        RhiSceneWidget view;
        view.resize(640,480);
        view.setEnvironment(environment());
        view.setScene(scene);
        Camera camera;
        camera.target={0,0,0};
        camera.distance=2.5f;
        view.setCamera(camera);
        LightingSettings settings;
        settings.ambientOcclusion=true;
        settings.aoRadius=0.35f;
        settings.aoStrength=3.0f;
        settings.environmentBackground=true;
        settings.keyLightIntensity=0.0f;
        settings.toneMapping=true;
        settings.debugView=DebugView::AmbientOcclusion;
        view.setLighting(settings);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto legacy=view.grabFramebuffer();
        settings.aoDepthAwareUpsampling=true;
        view.setLighting(settings);
        const auto bilateral=view.grabFramebuffer();
        QVERIFY(!legacy.isNull() && !bilateral.isNull());
        // With no geometry in the AO depth target, background G=0 must be
        // rejected. The foreground silhouette nearest the background must not
        // pick up the background's bright AO=1 tap and wash out its dark crevice.
        int bilateralDarker=0;
        for(int y=legacy.height()/4;y<legacy.height()*3/4;++y)
            for(int x=legacy.width()/4;x<legacy.width()*3/4;++x) {
                const int a=brightness(legacy.pixelColor(x,y));
                const int b=brightness(bilateral.pixelColor(x,y));
                if(b<a-2) ++bilateralDarker;
            }
        QVERIFY2(bilateralDarker>4,qPrintable(QString("empty-background changed %1").arg(bilateralDarker)));
        const auto seam=at(bilateral,view,{0,0,-0.12f});
        QVERIFY2(brightness(seam)<235,qPrintable(QString("V seam %1").arg(seam.name())));
        // Thin transmissive sheet in front of a dark background region: it is
        // excluded from the auxiliary depth/AO pass, and bilateral mode must
        // give it neutral AO instead of copying the opaque background's AO.
        auto sheetMaterial=std::make_shared<Material>(*material);
        sheetMaterial->transmission=1;
        sheetMaterial->ior=1.49f;
        sheetMaterial->thickness=0;
        sheetMaterial->roughness=0.1f;
        auto sheetScene=std::make_shared<Scene>();
        scene=sheetScene;
        auto planeMaterial=std::make_shared<Material>(*material);
        planeMaterial->baseColor={0.2f,0.2f,0.2f,1};
        const auto plane=quadMesh({-0.4f,-0.4f,-0.3f},{0.4f,-0.4f,-0.3f},
            {0.4f,0.4f,-0.3f},{-0.4f,0.4f,-0.3f});
        scene->setMesh(scene->createNode(),std::make_shared<MeshData>(plane),planeMaterial);
        const auto sheet=quadMesh({-0.25f,-0.25f,0.0f},{0.25f,-0.25f,0.0f},
            {0.25f,0.25f,0.0f},{-0.25f,0.25f,0.0f});
        const auto sheetNode=scene->createNode();
        scene->setMesh(sheetNode,std::make_shared<MeshData>(sheet),sheetMaterial);
        view.setScene(scene);
        settings.aoDepthAwareUpsampling=false;
        view.setLighting(settings);
        view.grabFramebuffer();
        settings.aoDepthAwareUpsampling=true;
        view.setLighting(settings);
        const auto sheetBilateral=view.grabFramebuffer();
        QVERIFY(!sheetBilateral.isNull());
        settings.aoMode=AoMode::Gtao;
        settings.toneMapping=false; // Read neutral visibility without the ACES curve.
        view.setLighting(settings);
        const auto sheetGtao=view.grabFramebuffer();
        QVERIFY(!sheetGtao.isNull());
        // The sheet's front face and silhouette edge receive neutral AO=1.
        for(const QVector3D point:{QVector3D(0,0,0),QVector3D(0.245f,0,0),
                                   QVector3D(-0.245f,0,0),QVector3D(0,0.245f,0)}) {
            QVERIFY(brightness(at(sheetGtao,view,point))>=245);
            const auto color=at(sheetBilateral,view,point);
            QVERIFY2(brightness(color)>=220,
                qPrintable(QString("transmissive sheet edge %1,%2,%3 -> %4")
                    .arg(point.x()).arg(point.y()).arg(point.z()).arg(color.name())));
        }
        QVERIFY(view.lastError().isEmpty());
    }

    void lightingFailureLatchesUntilExplicitRetry()
    {
        RhiSceneWidget view;
        view.resize(240,180);
        QVERIFY(view.setMesh(coloredCube()));
        LightingSettings requested;
        requested.stripLightMode=StripLightMode::Ltc;
        requested.ltcLightRadiance={1,1,1};
        requested.ambientOcclusion=true;
        requested.aoMode=AoMode::Gtao;
        requested.shadows=true;
        requested.shadowMode=ShadowMode::Pcss;
        const auto cleanup=qScopeGuard([] {
            qunsetenv("DARKEYE_TEST_SHADOW_FAILURE");
            qunsetenv("DARKEYE_TEST_LTC_FAILURE");
            qunsetenv("DARKEYE_TEST_GTAO_FAILURE");
        });
        qputenv("DARKEYE_TEST_SHADOW_FAILURE","1");
        qputenv("DARKEYE_TEST_LTC_FAILURE","1");
        qputenv("DARKEYE_TEST_GTAO_FAILURE","1");
        view.setLighting(requested);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto fallback=view.grabFramebuffer();
        QVERIFY(!fallback.isNull());
        QVERIFY(fallback.pixelColor(fallback.rect().center())!=fallback.pixelColor(0,0));
        QCOMPARE(view.lighting().stripLightMode,StripLightMode::LegacyStrip);
        QCOMPARE(view.lighting().aoMode,AoMode::Legacy);
        QVERIFY(!view.lighting().shadows);
        const auto pipelines=view.statistics().pipelineGenerations;
        qunsetenv("DARKEYE_TEST_SHADOW_FAILURE");
        qunsetenv("DARKEYE_TEST_LTC_FAILURE");
        qunsetenv("DARKEYE_TEST_GTAO_FAILURE");
        for(int i=0;i<3;++i) QCOMPARE(view.grabFramebuffer(),fallback);
        QCOMPARE(view.statistics().pipelineGenerations,pipelines);
        QCOMPARE(view.lighting().stripLightMode,StripLightMode::LegacyStrip);
        QCOMPARE(view.lighting().aoMode,AoMode::Legacy);
        view.setLighting(requested);
        QVERIFY(!view.grabFramebuffer().isNull());
        QCOMPARE(view.lighting().stripLightMode,StripLightMode::Ltc);
        QVERIFY(view.lighting().shadows);
        QCOMPARE(view.lighting().aoMode,AoMode::Gtao);
        QVERIFY(view.lastError().isEmpty());
    }

    void parentLightingCompatibility()
    {
        legacyLightingProbe();
    }

    void inactiveKeyDoesNotTintOtherLights()
    {
        auto scene=std::make_shared<Scene>();
        const auto node=scene->createNode();
        auto plane=std::make_shared<MeshData>(quadMesh({-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}));
        RhiSceneWidget view;
        view.resize(192,192);
        Camera camera;
        camera.distance=2;
        view.setCamera(camera);
        view.setScene(scene);
        QTemporaryDir temp;
        const auto path=temp.filePath("white.hdr");
        QVERIFY(writeRawHdr(path,8,4,[](int,int) { return std::array<quint8,4>{128,128,128,128}; }));
        QString error;
        const auto white=smallPresetEnvironment(path,&error);
        QVERIFY2(white,qPrintable(error));
        view.setEnvironment(white);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        for(bool ltc:{false,true}) {
            LightingSettings s;
            s.keyLightIntensity=0;
            s.imageBasedLighting=!ltc;
            if(ltc) {
                s.stripLightMode=StripLightMode::Ltc;
                s.ltcLightCenter={0,0,1};
                s.ltcLightHalfSize={0.3f,0.3f};
                s.ltcLightRadiance={0.6f,0.6f,0.6f};
            }
            QImage neutral;
            for(int mode=0;mode<6;++mode) {
                auto m=std::make_shared<Material>();
                m->shading=Material::Shading::MetallicRoughness;
                m->metallic=mode<4?1:0;
                m->roughness=0.3f;
                m->iridescence=(mode<4 && (mode&1))?0.35f:0;
                m->iridescenceIor=1.55f;
                m->iridescenceThicknessMax=420;
                m->discDiffraction=(mode<4 && (mode&2))?1:0;
                if(mode==4) m->baseColor={0,0,0,1};
                scene->setMesh(node,plane,m);
                s.keyLightDirection={0,0,1};
                view.setLighting(s);
                const auto a=view.grabFramebuffer();
                QVERIFY(!a.isNull());
                s.keyLightDirection={0.8660254f,0,0.5f};
                view.setLighting(s);
                QCOMPARE(view.grabFramebuffer(),a);
                if(mode==0) neutral=a;
                if(mode==1 || (ltc && mode==2)) QVERIFY(a!=neutral);
                if(!ltc && mode==2) QCOMPARE(a,neutral);
                if(ltc) QCOMPARE(view.lighting().stripLightMode,StripLightMode::Ltc);
            }
        }
        QVERIFY(view.lastError().isEmpty());
    }

    void pcssDefaultStraightEdge()
    {
        auto scene=std::make_shared<Scene>();
        auto material=std::make_shared<Material>();
        material->shading=Material::Shading::MetallicRoughness;
        material->doubleSided=true;
        const auto rect=[&](float left,float right,float height,float z) {
            auto node=scene->createNode();
            scene->setMesh(node,std::make_shared<MeshData>(quadMesh({left,-height,z},
                {right,-height,z},{right,height,z},{left,height,z})),material);
            return node;
        };
        // Offscreen geometry pins the orthographic depth range to 10 m
        // and the square extent to 2.048 m including the 3% fit padding.
        rect(-0.874f,0.874f,0.874f,0);
        for(float z:{-4.85f,4.85f}) rect(0.75f,0.8f,0.1f,z);
        const auto blocker=rect(-0.4f,0,0.4f,2.5f);
        RhiSceneWidget view;
        view.resize(384,256);
        Camera camera;
        camera.distance=6;
        camera.verticalFov=2;
        view.setCamera(camera);
        view.setScene(scene);
        LightingSettings s;
        s.shadows=true;
        s.shadowMode=ShadowMode::Pcss;
        s.keyLightDirection={0,0,1};
        s.debugView=DebugView::Shadows;
        view.setLighting(s);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto image=view.grabFramebuffer();
        QVERIFY(!image.isNull());
        const double pixel=view.statistics().shadowLightWidth/2048.;
        QVERIFY(std::abs(pixel-0.001)<0.000002);
        QVERIFY(std::abs(view.statistics().shadowDepthRange-10)<0.01);
        const auto visibility=[&](const QImage &frame,int i) {
            return srgbChannelToLinear(at(frame,view,{float(i*pixel),0,0}).redF());
        };
        s.shadowSearchRadiusTexels=48;
        view.setLighting(s);
        const auto wide=view.grabFramebuffer();
        const double radius=2.5*std::tan(3.141592653589793/180)/pixel;
        QByteArray profile="texel,default_linear,wide_linear,disk_linear\n";
        for(int i=0;i<=50;++i) {
            const double u=std::min(1.,i/radius);
            const double disk=1-(std::acos(u)-u*std::sqrt(1-u*u))/3.141592653589793;
            const double measured=visibility(image,i);
            profile+=QByteArray::number(i)+","+QByteArray::number(measured)+","
                +QByteArray::number(visibility(wide,i))+","+QByteArray::number(disk)+"\n";
            QVERIFY2(std::abs(measured-disk)<0.10,profile.constData());
            QVERIFY(std::abs(measured-visibility(wide,i))<0.05);
            if(i==14 || i==20) QVERIFY(measured<0.9);
        }
        const auto output=qEnvironmentVariable("DARKEYE_LIGHTING_PROBE");
        if(!output.isEmpty()) {
            QVERIFY(QDir().mkpath(output));
            QFile file(QDir(output).filePath("edge.csv"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(profile),profile.size());
        }
        s.shadowSearchRadiusTexels=16;
        view.setLighting(s);
        Transform pose;
        pose.translation={0,0,-2.498f};
        scene->setTransform(blocker,pose);
        QVERIFY(visibility(view.grabFramebuffer(),2)>0.98);
        scene->setTransform(blocker,Transform{});
        QCOMPARE(view.grabFramebuffer(),image);
        scene->removeNode(blocker);
        const auto clear=view.grabFramebuffer();
        for(int i=0;i<=50;++i) QVERIFY(visibility(clear,i)>0.99);
    }

    void spectralFinishRespondsToLightWithoutTemporalNoise()
    {
        auto scene=std::make_shared<Scene>();
        auto plane=std::make_shared<MeshData>(quadMesh({-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}));
        auto material=std::make_shared<Material>();
        material->shading=Material::Shading::MetallicRoughness;
        material->roughness=0.4f;
        material->metallic=0.68f;
        material->iridescence=0.35f;
        material->iridescenceIor=1.55f;
        material->iridescenceThicknessMax=420;
        material->discDiffraction=1;
        scene->setMesh(scene->createNode(),plane,material);
        RhiSceneWidget view;
        view.resize(300,300);
        Camera camera;
        camera.distance=2;
        view.setCamera(camera);
        view.setScene(scene);
        LightingSettings s;
        s.keyLightIntensity=0.35f;
        s.keyLightDirection={0.25f,0,1};
        view.setLighting(s);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto image=view.grabFramebuffer();
        QVERIFY(!image.isNull());
        QCOMPARE(view.grabFramebuffer(),image);
        s.keyLightDirection={0,0.25f,1};
        view.setLighting(s);
        const auto rotated=view.grabFramebuffer();
        // Compare chromaticity across a patch so intensity changes from
        // moving the GGX highlight alone cannot satisfy the assertion.
        int tinted=0;
        for(int i=-6;i<=6;++i) for(int j=-6;j<=6;++j) {
            const QVector3D point(i*0.09f,j*0.09f,0);
            const auto a=at(image,view,point), b=at(rotated,view,point);
            const auto chroma=[](QColor c) {
                return QVector3D(c.red(),c.green(),c.blue()).normalized();
            };
            if((chroma(a)-chroma(b)).length()>0.025f) ++tinted;
        }
        QVERIFY2(tinted>10,qPrintable(QString("spectral samples %1").arg(tinted)));
        QVERIFY(view.lastError().isEmpty());
    }

    void anisotropyRotatesWithTangentBasis()
    {
        auto scene=std::make_shared<Scene>();
        auto plane=std::make_shared<MeshData>(quadMesh({-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}));
        const auto node=scene->createNode();
        RhiSceneWidget view;
        view.resize(320,320);
        Camera camera;
        camera.distance=2;
        view.setCamera(camera);
        view.setScene(scene);
        LightingSettings s;
        s.keyLightDirection={0,0,1};
        s.keyLightIntensity=0.3f;
        view.setLighting(s);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto contrast=[&](float strength,float angle) {
            auto m=std::make_shared<Material>();
            m->shading=Material::Shading::MetallicRoughness;
            m->metallic=1;
            m->roughness=0.36f;
            m->anisotropy=strength;
            m->anisotropyRotation=angle;
            scene->setMesh(node,plane,m);
            const auto image=view.grabFramebuffer();
            return brightness(at(image,view,{0.5f,0,0}))-brightness(at(image,view,{0,0.5f,0}));
        };
        QVERIFY(std::abs(contrast(0,0))<4);
        QVERIFY(contrast(0.9f,0)>30);
        QVERIFY(contrast(0.9f,1.57079633f)<-30);
        plane=std::make_shared<MeshData>(*plane);
        for(auto &vertex:plane->vertices) vertex.uv={0,0};
        contrast(0,0);
        const auto isotropic=view.grabFramebuffer();
        contrast(0.9f,0);
        QCOMPARE(view.grabFramebuffer(),isotropic);
        QVERIFY(view.lastError().isEmpty());
    }

    void horizonVisibilityAgainstCosineRays()
    {
        // An elevated half-plane starts at x=0, 2 mm above the receiver.
        auto scene=std::make_shared<Scene>();
        auto m=std::make_shared<Material>();
        m->shading=Material::Shading::MetallicRoughness;
        m->doubleSided=true;
        for(float z:{0.f,0.002f}) {
            const float x=z>0?0.f:-0.05f;
            scene->setMesh(scene->createNode(),std::make_shared<MeshData>(quadMesh(
                {x,-0.05f,z},{0.05f,-0.05f,z},{0.05f,0.05f,z},{x,0.05f,z})),m);
        }
        RhiSceneWidget view;
        view.resize(480,360);
        Camera camera;
        camera.distance=0.12f;
        camera.verticalFov=18;
        view.setCamera(camera);
        view.setScene(scene);
        LightingSettings s;
        s.ambientOcclusion=true;
        s.aoRadius=0.006f;
        s.aoStrength=1;
        s.debugView=DebugView::AmbientOcclusion;
        view.setLighting(s);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto legacy=view.grabFramebuffer();
        s.aoMode=AoMode::Gtao;
        view.setLighting(s);
        const auto gtao=view.grabFramebuffer();
        QCOMPARE(view.lighting().aoMode,AoMode::Gtao);
        QVERIFY(!legacy.isNull() && !gtao.isNull());
        qputenv("DARKEYE_TEST_GTAO_FULL_SIZE","1");
        const auto cleanup=qScopeGuard([] { qunsetenv("DARKEYE_TEST_GTAO_FULL_SIZE"); });
        s.ambientOcclusion=false;
        view.setLighting(s);
        view.grabFramebuffer();
        s.ambientOcclusion=true;
        view.setLighting(s);
        const auto full=view.grabFramebuffer();
        QVERIFY(!full.isNull());
        QCOMPARE(view.lighting().aoMode,AoMode::Gtao);
        double legacyError=0,gtaoError=0;
        for(float gap:{0.001f,0.002f,0.006f,0.012f}) {
            int hits=0;
            constexpr int samples=8192;
            for(int i=0;i<samples;++i) {
                const double r2=(i+0.5)/samples;
                const double t=0.002/std::sqrt(1-r2);
                if(t<=s.aoRadius && t*std::sqrt(r2)*std::cos(i*2.39996323)>=gap) ++hits;
            }
            const double reference=1-double(hits)/samples;
            const auto mean=[&](const QImage &image) {
                double sum=0;
                for(int i=-10;i<=10;++i)
                    sum+=srgbChannelToLinear(at(image,view,{-gap,i*0.0005f,0}).redF());
                return sum/21;
            };
            const double visibility=mean(gtao);
            qInfo()<<"AO gap/reference/legacy/GTAO/full"<<gap<<reference<<mean(legacy)<<visibility<<mean(full);
            QVERIFY(std::abs(mean(full)-visibility)<0.08);
            legacyError+=std::abs(mean(legacy)-reference);
            gtaoError+=std::abs(visibility-reference);
            QVERIFY(std::abs(visibility-reference)<0.13);
            if(gap>=0.006f) QVERIFY(visibility>=0.98);
            else QVERIFY(visibility<0.96);
        }
        QVERIFY(gtaoError<legacyError);
        view.resize(510,380);
        s.aoMode=AoMode::Legacy;
        view.setLighting(s);
        QVERIFY(!view.grabFramebuffer().isNull());
        QVERIFY(view.lastError().isEmpty());
    }

    void pcssPenumbraGrowsWithSeparation()
    {
        auto scene=std::make_shared<Scene>();
        auto material=std::make_shared<Material>();
        material->shading=Material::Shading::MetallicRoughness;
        material->doubleSided=true;
        auto plane=[](float w) {
            return std::make_shared<MeshData>(quadMesh({-w,-w,0},{w,-w,0},{w,w,0},{-w,w,0}));
        };
        scene->setMesh(scene->createNode(),plane(1),material);
        const auto blocker=scene->createNode();
        scene->setMesh(blocker,plane(0.12f),material);
        RhiSceneWidget view;
        view.resize(640,480);
        Camera camera;
        camera.distance=2;
        view.setCamera(camera);
        view.setScene(scene);
        LightingSettings s;
        s.shadows=true;
        s.shadowMode=ShadowMode::Pcss;
        s.keyLightDirection={1,0,1};
        s.shadowLightAngularRadius=4;
        s.shadowSearchRadiusTexels=48;
        s.debugView=DebugView::Shadows;
        view.setLighting(s);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        int previous=-1;
        for(float z:{0.08f,0.22f,0.4f}) {
            Transform pose;
            pose.translation={0,0,z};
            scene->setTransform(blocker,pose);
            const auto image=view.grabFramebuffer();
            QVERIFY(!image.isNull());
            int width=0;
            for(int x=0;x<image.width()/2;++x) {
                const int value=brightness(image.pixelColor(x,image.height()/2));
                if(value>30 && value<245) ++width;
            }
            qInfo()<<"PCSS separation/partial pixels"<<z<<width;
            QVERIFY(width>previous);
            previous=width;
        }
        s.shadowMode=ShadowMode::Off;
        view.setLighting(s);
        QVERIFY(!view.lighting().shadows);
        QVERIFY(!view.grabFramebuffer().isNull());
        QCOMPARE(view.statistics().shadowWorldTexel,0.f);
    }

    void aoBilateralKeepsSixMillimeterGapDark()
    {
        auto material=std::make_shared<Material>();
        material->shading=Material::Shading::MetallicRoughness;
        material->doubleSided=true;
        material->baseColor={0.7f,0.7f,0.7f,1};
        material->roughness=0.95f;
        auto scene=std::make_shared<Scene>();
        const float gapHalf=0.003f; // 6 mm seam in scene metres
        const float recess=0.02f;
        const float halfHeight=0.22f;
        const float outer=0.22f;
        const auto leftFront=scene->createNode();
        scene->setMesh(leftFront,std::make_shared<MeshData>(quadMesh(
            {-outer,-halfHeight,0.0f},{-gapHalf,-halfHeight,0.0f},
            {-gapHalf,halfHeight,0.0f},{-outer,halfHeight,0.0f})),material);
        const auto rightFront=scene->createNode();
        scene->setMesh(rightFront,std::make_shared<MeshData>(quadMesh(
            {gapHalf,-halfHeight,0.0f},{outer,-halfHeight,0.0f},
            {outer,halfHeight,0.0f},{gapHalf,halfHeight,0.0f})),material);
        const auto grooveFloor=scene->createNode();
        scene->setMesh(grooveFloor,std::make_shared<MeshData>(quadMesh(
            {-gapHalf,-halfHeight,-recess},{gapHalf,-halfHeight,-recess},
            {gapHalf,halfHeight,-recess},{-gapHalf,halfHeight,-recess})),material);
        RhiSceneWidget view;
        view.resize(640,480);
        view.setScene(scene);
        Camera camera;
        camera.target={0,0,0};
        camera.distance=0.35f;
        camera.verticalFov=25.0f;
        view.setCamera(camera);
        LightingSettings settings;
        settings.ambientOcclusion=true;
        settings.aoRadius=0.04f;
        settings.aoStrength=2.5f;
        settings.keyLightIntensity=0.0f;
        settings.toneMapping=false;
        settings.debugView=DebugView::AmbientOcclusion;
        settings.aoDepthAwareUpsampling=true;
        view.setLighting(settings);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto image=view.grabFramebuffer();
        QVERIFY(!image.isNull());
        // Same-ROI comparison: the recessed 6 mm groove floor vs flat front face.
        const auto insideGap=at(image,view,{0.0f,0.0f,-recess+0.0005f});
        const auto farFace=at(image,view,{-0.06f,0.0f,0.0f});
        QVERIFY2(brightness(insideGap)+8<brightness(farFace),
            qPrintable(QString("6mm seam inside %1 far %2").arg(insideGap.name(),farFace.name())));
        QVERIFY2(brightness(farFace)>=235,
            qPrintable(QString("far flat AO %1").arg(farFace.name())));
        QVERIFY(view.lastError().isEmpty());
    }

    void highPresetHotspotPhaseWrapAndThemeRotation()
    {
        QTemporaryDir temp(QDir::currentPath()+"/lighting-XXXXXX");
        QVERIFY(temp.isValid());
        QString error;
        constexpr int width=256,height=128;
        QVERIFY(writeRawHdr(temp.filePath("hotspot-a.hdr"),width,height,[](int x,int y) {
            if(x==128&&y==64) return std::array<quint8,4>{{255,255,255,255}};
            return std::array<quint8,4>{{0,0,0,0}};
        }));
        QVERIFY(writeRawHdr(temp.filePath("hotspot-b.hdr"),width,height,[](int x,int y) {
            if(x==129&&y==65) return std::array<quint8,4>{{255,255,255,255}};
            return std::array<quint8,4>{{0,0,0,0}};
        }));
        QVERIFY(writeRawHdr(temp.filePath("hotspot-wrap-a.hdr"),width,height,[](int x,int y) {
            if(x==0&&y==64) return std::array<quint8,4>{{255,255,255,255}};
            return std::array<quint8,4>{{0,0,0,0}};
        }));
        QVERIFY(writeRawHdr(temp.filePath("hotspot-wrap-b.hdr"),width,height,[](int x,int y) {
            if(x==width-1&&y==64) return std::array<quint8,4>{{255,255,255,255}};
            return std::array<quint8,4>{{0,0,0,0}};
        }));
        EnvironmentPreset preset;
        preset.name=QStringLiteral("test-top-filter");
        preset.irradianceWidth=8; preset.irradianceHeight=4; preset.irradianceSamples=16;
        preset.specularWidth=64; preset.specularHeight=32; preset.specularLevels=2;
        preset.specularSamples=16; preset.specularMaxSamples=16;
        preset.brdfWidth=8; preset.brdfHeight=8; preset.brdfSamples=8;
        QString topError;
        const auto peakOfTop=[&](const QString &path) {
            const auto map=EnvironmentMap::loadHdr(temp.filePath(path),&error,preset);
            if(!map) { topError=error; return std::pair<float,std::shared_ptr<const EnvironmentMap>>{0,{}}; }
            if(map->specular.empty()) {
                topError=QStringLiteral("empty specular");
                return std::pair<float,std::shared_ptr<const EnvironmentMap>>{0,map};
            }
            float peak=0;
            bool finite=true;
            for(int y=0;y<map->specular.front().height();++y)
                for(int x=0;x<map->specular.front().width();++x) {
                    const auto c=floatPixel(map->specular.front(),x,y);
                    finite&=std::isfinite(c.x())&&std::isfinite(c.y())&&std::isfinite(c.z());
                    peak=std::max({peak,c.x(),c.y(),c.z()});
                }
            if(!finite) topError=QStringLiteral("non-finite top mip");
            return std::make_pair(peak,map);
        };
        const auto [peakA,mapA]=peakOfTop(QStringLiteral("hotspot-a.hdr"));
        const auto [peakB,mapB]=peakOfTop(QStringLiteral("hotspot-b.hdr"));
        QVERIFY2(topError.isEmpty(),qPrintable(topError));
        QVERIFY2(peakA>0.0f&&peakB>0.0f,
            qPrintable(QString("phase peaks %1 / %2").arg(peakA).arg(peakB)));
        // A single-pixel phase move must not make the hotspot vanish. Both
        // phases should be within the same order of magnitude, not one zero.
        const float ratio=std::max(peakA,peakB)/std::min(peakA,peakB);
        QVERIFY2(ratio<4.0f,qPrintable(QString("phase ratio %1 (%2/%3)")
            .arg(ratio).arg(peakA).arg(peakB)));
        // Longitude wrap near x=0 and x=width-1 must be finite, non-black and
        // comparable; no horizontal seam cancellation.
        const auto [wrapA,mapWrapA]=peakOfTop(QStringLiteral("hotspot-wrap-a.hdr"));
        const auto [wrapB,mapWrapB]=peakOfTop(QStringLiteral("hotspot-wrap-b.hdr"));
        QVERIFY2(topError.isEmpty(),qPrintable(topError));
        QVERIFY2(wrapA>0.0f&&wrapB>0.0f,
            qPrintable(QString("wrap peaks %1 / %2").arg(wrapA).arg(wrapB)));
        QVERIFY(std::max(wrapA,wrapB)/std::min(wrapA,wrapB)<4.0f);
        // Light/warm and dark/cool theme maps: rotated by half the longitude
        // width, both presets' irradiance and specular outputs must shift by
        // the same half-width while staying finite and non-black.
        for(const auto &theme:{std::tuple<QString,float,float,float>{
                QStringLiteral("light"),2.4f,1.9f,1.3f},
                std::tuple<QString,float,float,float>{QStringLiteral("dark"),0.6f,0.55f,0.8f}}) {
            const auto name=std::get<0>(theme);
            QVERIFY(writeThemeHdr(temp.filePath(name+QStringLiteral(".hdr")),width,height,
                std::get<1>(theme),std::get<2>(theme),std::get<3>(theme)));
            QVERIFY(writeThemeHdr(temp.filePath(name+QStringLiteral("-rot.hdr")),width,height,
                std::get<1>(theme),std::get<2>(theme),std::get<3>(theme),true));
            const auto base=EnvironmentMap::loadHdr(temp.filePath(name+QStringLiteral(".hdr")),&error,preset);
            const auto rotated=EnvironmentMap::loadHdr(temp.filePath(name+QStringLiteral("-rot.hdr")),&error,preset);
            QVERIFY2(base,qPrintable(error));
            QVERIFY2(rotated,qPrintable(error));
            const auto compareShifted=[&](const QImage &a,const QImage &b,float tolerance) {
                QCOMPARE(a.size(),b.size());
                for(int y=0;y<a.height();++y) for(int x=0;x<a.width();++x) {
                    const auto expected=floatPixel(a,(x+a.width()/2)%a.width(),y);
                    const auto actual=floatPixel(b,x,y);
                    QVERIFY2(std::abs(actual.x()-expected.x())<tolerance
                        &&std::abs(actual.y()-expected.y())<tolerance
                        &&std::abs(actual.z()-expected.z())<tolerance,
                        qPrintable(QString("%1 rotation mismatch %2,%3: %4 vs %5")
                            .arg(name).arg(x).arg(y).arg(actual.x()).arg(expected.x())));
                }
            };
            compareShifted(base->irradiance,rotated->irradiance,1.5f);
            QCOMPARE(base->specular.size(),rotated->specular.size());
            for(std::size_t level=0;level<base->specular.size();++level)
                compareShifted(base->specular[level],rotated->specular[level],3.0f);
            for(const auto &levelOf:std::array<std::pair<QString,const EnvironmentMap *>,2>{{
                    {name,base.get()},{name+QStringLiteral("-rot"),rotated.get()}}}) {
                for(const auto &level:levelOf.second->specular) {
                    QVERIFY(!level.isNull());
                    for(int y=0;y<level.height();y+=std::max(1,level.height()/8))
                        for(int x=0;x<level.width();x+=std::max(1,level.width()/8)) {
                            const auto c=floatPixel(level,x,y);
                            QVERIFY2(std::isfinite(c.x())&&c.x()>0,
                                qPrintable(levelOf.first+QStringLiteral(" non-finite/black")));
                        }
                }
            }
        }
        // Parse failure does not replace a working environment source.
        RhiSceneWidget view;
        view.resize(320,240);
        view.setEnvironment(mapA);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QVERIFY(!view.grabFramebuffer().isNull());
        QFile corrupt(temp.filePath("corrupt-theme.hdr"));
        QVERIFY(corrupt.open(QIODevice::WriteOnly));
        corrupt.write("not a radiance file");
        corrupt.close();
        QVERIFY(!EnvironmentMap::loadHdr(corrupt.fileName(),&error,preset));
        QVERIFY(!error.isEmpty());
        QCOMPARE(view.environmentSource(),mapA->source);
        QVERIFY(!view.grabFramebuffer().isNull());
        QVERIFY(view.lastError().isEmpty());
    }


    void ltcRectAreaMatchesCpuReferenceAndBackface()
    {
        const auto black=blackEnvironment();
        QVERIFY(black);
        const QVector3D sphereCenter(0,0,0);
        const float sphereRadius=0.5f;
        auto sphere=std::make_shared<MeshData>(sphereMesh(48,24));
        // sphereMesh winds triangles inward; flip so the outward-facing surface
        // is front-facing and the double-sided normal flip keeps normals out.
        for(std::size_t i=0;i+2<sphere->indices.size();i+=3)
            std::swap(sphere->indices[i+1],sphere->indices[i+2]);
        auto scene=std::make_shared<Scene>();
        const auto sphereNode=scene->createNode();
        auto material=std::make_shared<Material>();
        material->shading=Material::Shading::MetallicRoughness;
        material->baseColor={0.6f,0.6f,0.6f,1};
        material->doubleSided=true;
        scene->setMesh(sphereNode,sphere,material);
        RhiSceneWidget view;
        view.resize(256,256);
        view.setEnvironment(black);
        view.setScene(scene);
        Camera camera;
        camera.target={0,0,0};
        camera.distance=2.0f;
        camera.verticalFov=45;
        view.setCamera(camera);
        LightingSettings settings;
        settings.environmentBackground=false;
        settings.imageBasedLighting=true;
        settings.ambientOcclusion=false;
        settings.shadows=false;
        settings.toneMapping=false;
        settings.exposure=1.0f;
        settings.environmentIntensity=1.0f;
        settings.keyLightIntensity=0.0f;
        settings.stripLightMode=StripLightMode::Ltc;
        settings.ltcLightAxisU={1,0,0};
        settings.ltcLightAxisV={0,-1,0};
        settings.ltcLightHalfSize={0.25f,0.18f};
        settings.ltcLightRadiance={2.0f,2.0f,2.0f};
        view.setLighting(settings);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto matrices=view.camera().matrices(view.size());
        QVERIFY(matrices);
        QVector<double> relativeErrors;
        int clamped=0;
        const float roughnesses[]={0.25f,0.5f,0.8f};
        const float distances[]={0.9f,1.4f,2.2f};
        for(const float metallic:{0.0f,1.0f}) {
            for(const float roughness:roughnesses) {
                material->metallic=metallic;
                material->roughness=roughness;
                for(const float lightZ:distances) {
                    settings.ltcLightCenter={0.15f,0.10f,lightZ};
                    view.setLighting(settings);
                    scene->setMesh(sphereNode,sphere,material);
                    view.update();
                    const auto image=view.grabFramebuffer();
                    QVERIFY(!image.isNull());
                    const int points[4][2]={{image.width()/2,image.height()/2},
                        {image.width()*2/5,image.height()*2/5},
                        {image.width()*3/5,image.height()*5/12},
                        {image.width()*9/20,image.height()*11/20}};
                    for(const auto &pt:points) {
                        const QPointF logical((pt[0]+0.5)*view.width()/double(image.width()),
                            (pt[1]+0.5)*view.height()/double(image.height()));
                        const auto ray=view.camera().ray(logical,view.size());
                        if(!ray) continue;
                        const QVector3D oc=ray->origin-sphereCenter;
                        const float b=float(QVector3D::dotProduct(oc,ray->direction));
                        const float c=float(QVector3D::dotProduct(oc,oc))-sphereRadius*sphereRadius;
                        const float disc=b*b-c;
                        if(disc<=0.0f) continue;
                        const float t=-b-std::sqrt(disc);
                        if(t<=0.0f) continue;
                        const QVector3D p=ray->origin+ray->direction*t;
                        const QVector3D n=(p-sphereCenter).normalized();
                        const QVector3D v=(matrices->eye-p).normalized();
                        if(QVector3D::dotProduct(n,v)<0.25f) continue;
                        const auto reference=cpuLtcReference(p,n,v,settings.ltcLightCenter,
                            settings.ltcLightAxisU,settings.ltcLightAxisV,
                            settings.ltcLightHalfSize.x(),settings.ltcLightHalfSize.y(),
                            2.0,0.6,metallic,roughness);
                        const double expected=reference.diffuse+reference.specular;
                        const QColor color=image.pixelColor(pt[0],pt[1]);
                        const double gpu=srgbChannelToLinear(color.redF());
                        if(expected>=0.85) { ++clamped; continue; }
                        if(expected<0.012) { QVERIFY(std::abs(gpu-expected)<0.012); continue; }
                        const double error=std::abs(gpu-expected)/expected;
                        relativeErrors.push_back(error);
                    }
                }
            }
        }
        QVERIFY2(relativeErrors.size()>=30,qPrintable(QString("LTC samples %1").arg(relativeErrors.size())));
        std::sort(relativeErrors.begin(),relativeErrors.end());
        const std::size_t sampleCount=std::size_t(relativeErrors.size());
        const double median=relativeErrors[sampleCount/2];
        const double p95=relativeErrors[std::min(sampleCount-1,std::size_t(double(sampleCount)*0.95))];
        qInfo().noquote()<<QString("LTC numeric: samples=%1 median=%2 p95=%3 max=%4 clamped=%5")
            .arg(relativeErrors.size()).arg(median).arg(p95).arg(relativeErrors.back()).arg(clamped);
        QVERIFY2(median<=0.10,qPrintable(QString("LTC median relative error %1").arg(median)));
        QVERIFY2(p95<=0.25,qPrintable(QString("LTC P95 relative error %1").arg(p95)));
        // Back face of the one-sided emitter must contribute no energy.
        settings.ltcLightCenter={0.0f,0.0f,0.8f};
        settings.ltcLightAxisV={0,1,0}; // emitting normal +Z, sphere is behind it
        view.setLighting(settings);
        view.update();
        const auto back=view.grabFramebuffer();
        QVERIFY(!back.isNull());
        const QColor backCenter=back.pixelColor(back.width()/2,back.height()/2);
        QVERIFY2(backCenter.red()<=2 && backCenter.green()<=2 && backCenter.blue()<=2,
            qPrintable(QString("LTC backface leaked %1").arg(backCenter.name())));
        // Degenerate/invalid inputs must degrade safely without shader failure.
        settings.ltcLightAxisU={0,0,0};
        settings.ltcLightAxisV={0,0,0};
        settings.ltcLightRadiance={std::numeric_limits<float>::quiet_NaN(),0,0};
        view.setLighting(settings);
        const auto fallback=view.grabFramebuffer();
        QVERIFY(!fallback.isNull());
        QVERIFY(view.lastError().isEmpty());
        QVERIFY(view.lighting().stripLightMode==StripLightMode::LegacyStrip);
        // Zero area contributes nothing.
        settings.stripLightMode=StripLightMode::Ltc;
        settings.ltcLightAxisU={1,0,0};
        settings.ltcLightAxisV={0,-1,0};
        settings.ltcLightRadiance={2,2,2};
        settings.ltcLightHalfSize={0,0.1f};
        view.setLighting(settings);
        view.update();
        const auto zeroArea=view.grabFramebuffer();
        QVERIFY(!zeroArea.isNull());
        const QColor zeroCenter=zeroArea.pixelColor(zeroArea.width()/2,zeroArea.height()/2);
        QVERIFY(zeroCenter.red()<=2 && zeroCenter.green()<=2 && zeroCenter.blue()<=2);
        QVERIFY(view.lastError().isEmpty());
    }

    void coatDiffuseFillReferenceAB()
    {
        QTemporaryDir temp(QDir::currentPath()+"/lighting-XXXXXX");
        QVERIFY(temp.isValid());
        QString error;
        QVERIFY(writeThemeHdr(temp.filePath("theme-light.hdr"),64,32,2.4f,1.9f,1.3f));
        QVERIFY(writeThemeHdr(temp.filePath("theme-dark.hdr"),64,32,0.6f,0.55f,0.8f));
        const auto lightEnvironment=EnvironmentMap::loadHdr(temp.filePath("theme-light.hdr"),&error,EnvironmentPreset::high());
        QVERIFY2(lightEnvironment,qPrintable(error));
        const auto darkEnvironment=EnvironmentMap::loadHdr(temp.filePath("theme-dark.hdr"),&error,EnvironmentPreset::high());
        QVERIFY2(darkEnvironment,qPrintable(error));
        auto scene=std::make_shared<Scene>();
        auto referenceMaterial=std::make_shared<Material>();
        referenceMaterial->shading=Material::Shading::MetallicRoughness;
        referenceMaterial->baseColor={0.6f,0.6f,0.6f,1};
        referenceMaterial->roughness=0.65f;
        referenceMaterial->clearcoat=0.6f;
        referenceMaterial->clearcoatRoughness=0.2f;
        referenceMaterial->diffuseFill=0.0f;
        // Reference sphere, grey card and small-text card.
        auto sphereNode=scene->createNode();
        scene->setMesh(sphereNode,std::make_shared<MeshData>(sphereMesh()),referenceMaterial);
        Transform spherePose; spherePose.translation={-0.55f,0,0};
        scene->setTransform(sphereNode,spherePose);
        auto cardNode=scene->createNode();
        auto cardMesh=std::make_shared<MeshData>(quadMesh({0.0f,-0.5f,0},{0.55f,-0.5f,0},
            {0.55f,0.5f,0},{0.0f,0.5f,0}));
        scene->setMesh(cardNode,cardMesh,referenceMaterial);
        auto textMaterial=std::make_shared<Material>(*referenceMaterial);
        textMaterial->baseColorTexture=smallTextTexture();
        textMaterial->baseColor={1,1,1,1};
        auto textQuad=std::make_shared<MeshData>(quadMesh({0.65f,-0.35f,0},{1.25f,-0.35f,0},
            {1.25f,0.35f,0},{0.65f,0.35f,0}));
        auto textNode=scene->createNode();
        scene->setMesh(textNode,textQuad,textMaterial);
        RhiSceneWidget view;
        view.resize(640,360);
        view.setScene(scene);
        Camera camera; camera.target={0.1f,0,0}; camera.distance=2.4f; view.setCamera(camera);
        LightingSettings settings;
        settings.imageBasedLighting=true;
        settings.keyLightDirection={0.8f,-0.2f,0.4f}; // raking key leaves shade side
        settings.keyLightIntensity=2.2f;
        settings.aoRadius=0.08f;
        settings.aoStrength=1.4f;
        settings.toneMapping=true;
        settings.exposure=1.0f;
        view.setLighting(settings);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QJsonObject results;
        for(const auto &[name,env]:{std::pair<QString,std::shared_ptr<const EnvironmentMap>>{QStringLiteral("light"),lightEnvironment},
                                    {QStringLiteral("dark"),darkEnvironment}}) {
            referenceMaterial->diffuseFill=0.0f;
            textMaterial->diffuseFill=0.0f;
            view.setEnvironment(env);
            view.setLighting(settings);
            const auto noFill=view.grabFramebuffer();
            referenceMaterial->diffuseFill=0.35f;
            textMaterial->diffuseFill=0.35f;
            view.setLighting(settings);
            const auto filled=view.grabFramebuffer();
            QVERIFY(!noFill.isNull() && !filled.isNull());
            int changed=0,maxDelta=0;
            qint64 sumDelta=0;
            for(int y=0;y<noFill.height();++y) for(int x=0;x<noFill.width();++x) {
                const int delta=brightness(filled.pixelColor(x,y))-brightness(noFill.pixelColor(x,y));
                if(delta>1) { ++changed; sumDelta+=delta; maxDelta=std::max(maxDelta,delta); }
            }
            // Fill must brighten unlit/shaded surfaces without blowing the
            // overall image; zero effect on key-lit specular is not asserted
            // here because the whole reference set is evaluated together.
            QVERIFY2(changed>50,qPrintable(QString("%1 changed %2").arg(name).arg(changed)));
            QVERIFY2(maxDelta>=2&&maxDelta<80,
                qPrintable(QString("%1 max delta %2").arg(name).arg(maxDelta)));
            results.insert(name,QJsonObject{{"changedPixels",changed},
                {"meanPositiveDelta",double(sumDelta)/std::max(1,changed)},
                {"maxDelta",maxDelta}});
            const auto artifacts=qEnvironmentVariable("DARKEYE_RENDER3D_COAT_ARTIFACTS");
            if(!artifacts.isEmpty()) {
                QVERIFY(QDir().mkpath(artifacts));
                QVERIFY(noFill.save(QDir(artifacts).filePath(name+QStringLiteral("-fill-off.png"))));
                QVERIFY(filled.save(QDir(artifacts).filePath(name+QStringLiteral("-fill-on.png"))));
            }
        }
        const auto artifacts=qEnvironmentVariable("DARKEYE_RENDER3D_COAT_ARTIFACTS");
        if(!artifacts.isEmpty()) {
            QVERIFY(QDir().mkpath(artifacts));
            QFile metrics(QDir(artifacts).filePath(QStringLiteral("coat-fill-ab.json")));
            QVERIFY(metrics.open(QIODevice::WriteOnly));
            metrics.write(QJsonDocument(QJsonObject{{"diffuseFillIsolated",true},
                {"diffuseFill",0.35},{"themes",results},
                {"note",QStringLiteral("Fixed synthetic sphere/grey card/small text; only coat.w diffuseFill changes between pair. Fill is added to shaded diffuse, not specular; legacy/environment and AO settings unchanged.")}}).toJson());
        }
        QVERIFY(view.lastError().isEmpty());
    }

};
DARKEYE_TEST_MAIN(LightingTest, QApplication)
#include "LightingTest.moc"
