#include "ShelfStreamPlanner.h"
#include <algorithm>
#include <cmath>

namespace darkeye::dvd_scene {
void ShelfStreamPlanner::sample(double slot,double seconds,double frame)
{
    const double dt=seconds-time;
    if(!std::isfinite(slot) || !std::isfinite(seconds)) { *this={}; return; }
    const double eventDt=seconds-lastTime;
    const double change=slot-last;
    last=slot;
    lastTime=seconds;
    if(eventDt<=0 || eventDt>0.2 || dt<=0) {
        speed=0;
    } else if(change*speed<0) {
        speed=change/std::max(eventDt,0.0001);
    } else {
        if(dt<frame) return;
        const double instant=(slot-anchor)/dt;
        speed=speed*instant>0 ? 0.4*speed+0.6*instant : instant;
    }
    speed=std::clamp(speed,-4000.,4000.);
    anchor=slot;
    time=seconds;
}

ShelfStreamPlanner::Window ShelfStreamPlanner::plan(int first,int last,int count,Motion motion,
                                                    double velocity,double remaining,double horizon)
{
    if(count<=1 || last<first) return {0,count-1,0,0};
    horizon=std::clamp(horizon,0.06,0.30);
    double delta=motion==Motion::DirectDrag ? velocity*horizon :
        motion==Motion::AnimatedTarget ? remaining*(1-std::exp(-16*horizon)) : 0;
    if(!std::isfinite(delta)) delta=0;
    const int lead=2+int(std::ceil(std::min(22.0,std::abs(delta))));
    return {first,last,std::clamp(first,0,delta<0 ? lead : 2),
                       std::clamp(count-last-1,0,delta>0 ? lead : 2)};
}

int ShelfStreamPlanner::Window::priority(int index,bool missing,bool exposed) const
{
    if(index>=first && index<=last) return missing ? 1 : 2;
    if(exposed || (missing && index>=first-left && index<=last+right)) return 2;
    return 3;
}

bool ShelfStreamPlanner::onScreen(const render3d::Camera::Matrices &camera,QSize size,float x,float extraHalf)
{
    // Include half a slot of padding, hinge rounding, pitch and depth jitter.
    double lo=size.width(),hi=0;
    for(float dx:{-0.015f-extraHalf,0.015f+extraHalf})
        for(float y:{-0.002f,0.192f})
            for(float z:{-0.005f,0.004f}) {
                const auto clip=camera.viewProjection*QVector4D(x+dx,y,z,1);
                if(clip.w()<=0 || std::abs(clip.z())>=0.995f*clip.w()) return true;
                auto p=camera.project({x+dx,y,z},size);
                if(!p || !std::isfinite(p->x())) return true;
                lo=std::min(lo,p->x());
                hi=std::max(hi,p->x());
            }
    return lo<size.width() && hi>0;
}
}
