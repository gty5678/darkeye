#pragma once
#include "render3d/Camera.h"

namespace darkeye::dvd_scene {
struct ShelfStreamPlanner {
    enum class Motion { DirectDrag, AnimatedTarget, Jump, LayoutReset, CameraOnly };
    struct Window {
        int first,last,left,right;
        int priority(int index,bool missing,bool exposed) const;
    };
    double anchor=0,time=0,speed=0,last=0,lastTime=0;
    void sample(double slot,double seconds,double frame=1./60);
    // Slots per second. Zero means use the projected size.
    static int previewHeight(double speed) {
        return speed>=140 ? 256 : speed>=80 ? 512 : speed>=20 ? 768 : 0;
    }
    static Window plan(int first,int last,int count,Motion motion,double velocity,
                       double remaining,double horizon=0.12);
    static bool onScreen(const render3d::Camera::Matrices &camera,QSize size,float x,float extraHalf=0);
};
}
