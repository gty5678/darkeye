#pragma once

// This fixture also compiles against the pre-P1 public headers (9a9f1bb).
#include "render3d/RhiSceneWidget.h"
#include <QDir>
#include <QTest>
#include <cmath>

namespace darkeye::render3d {
template<class Settings=LightingSettings,class Surface=Material>
void legacyLightingProbe()
{
    auto plane=std::make_shared<MeshData>();
    plane->vertices={{{-1,-1,0},{1,1,1},{0,0,1},{0,0}},{{1,-1,0},{1,1,1},{0,0,1},{1,0}},
                     {{1,1,0},{1,1,1},{0,0,1},{1,1}},{{-1,1,0},{1,1,1},{0,0,1},{0,1}}};
    plane->indices={0,1,2,0,2,3};
    auto scene=std::make_shared<Scene>();
    const auto node=scene->createNode();
    RhiSceneWidget view;
    view.resize(192,192);
    view.setScene(scene);
    Camera camera;
    camera.distance=2;
    view.setCamera(camera);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    Settings s;
    s.keyLightDirection={0,0,1};
    s.keyLightIntensity=0.15f;
    const auto output=qEnvironmentVariable("DARKEYE_LIGHTING_PROBE");
    if(!output.isEmpty()) QVERIFY(QDir().mkpath(output));
    const auto capture=[&](Surface m) {
        scene->setMesh(node,plane,std::make_shared<Surface>(m));
        view.setLighting(s);
        return view.grabFramebuffer();
    };
    Surface m;
    m.shading=Material::Shading::MetallicRoughness;
    m.baseColor={0.32f,0.32f,0.32f,1};
    m.clearcoatRoughness=0.22f;
    for(float coat:{0.f,0.64f}) for(bool debug:{false,true}) {
        m.clearcoat=coat;
        s.debugView=debug?DebugView::Clearcoat:DebugView::Off;
        const auto original=capture(m);
        QVERIFY(!original.isNull());
        const auto center=original.rect().center();
        const int value=original.pixelColor(center).red();
        const QString label=QString("coat-%1-debug-%2").arg(coat>0).arg(debug);
        if(!output.isEmpty()) QVERIFY(original.save(QDir(output).filePath(label+".png")));
        if(debug) QCOMPARE(value,0);
        if constexpr(requires { s.keyLightClearcoat; }) {
            s.keyLightClearcoat=true;
            const auto enabled=capture(m);
            const int lit=enabled.pixelColor(center).red();
            if(coat==0) QCOMPARE(enabled,original);
            else QVERIFY(lit>value+5);
            qInfo()<<label<<value<<lit;
            if(!output.isEmpty()) QVERIFY(enabled.save(QDir(output).filePath(label+"-enabled.png")));
            s.keyLightClearcoat=false;
        } else qInfo()<<label<<value;
    }
    s.debugView=DebugView::Off;
    s.keyLightIntensity=0.0015f;
    m.clearcoat=0;
    for(float roughness:{0.1f,0.15f,0.22f}) for(float angle:{0.f,1.57079633f}) {
        m.roughness=roughness;
        QImage reference;
        for(float strength:{0.f,0.001f,0.0011f,0.01f}) {
            if constexpr(requires { m.anisotropy; }) {
                m.anisotropy=strength;
                m.anisotropyRotation=angle;
            } else if(strength!=0) continue;
            const auto image=capture(m);
            QVERIFY(!image.isNull());
            if(strength==0) {
                reference=image;
                if(angle==0 && !output.isEmpty())
                    QVERIFY(image.save(QDir(output).filePath(QString("isotropic-%1.png").arg(roughness))));
            }
            double linear=0;
            int maxDiff=0;
            for(int y=-2;y<=2;++y) for(int x=-2;x<=2;++x) {
                const auto pos=image.rect().center()+QPoint(x,y);
                const auto color=image.pixelColor(pos);
                const double c=color.redF();
                linear+=(c<=0.04045?c/12.92:std::pow((c+0.055)/1.055,2.4))/25;
                maxDiff=std::max(maxDiff,std::abs(color.red()-reference.pixelColor(pos).red()));
            }
            qInfo()<<"NDF roughness/angle/strength/linearROI/maxCodeDelta"<<roughness<<angle<<strength<<linear<<maxDiff;
            QVERIFY(maxDiff<=1);
        }
    }
    QVERIFY(view.lastError().isEmpty());
}
} // namespace darkeye::render3d
