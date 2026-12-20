#version 440
#extension GL_GOOGLE_include_directive : enable
#include "lighting.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 fragColor;
layout(binding=0) uniform sampler2D normalDepth;
vec3 gtaoReconstruct(vec2 tex,float depth)
{
    vec2 top=textureUv(tex);
    vec4 ray=frame.inverseProjection*vec4(top.x*2.0-1.0,1.0-top.y*2.0,1,1);
    return ray.xyz*(depth/max(-ray.z,0.0001));
}
void main()
{
    vec4 data=texture(normalDepth,uv);
    // Same empty-background contract as legacy SSAO: R=1, G=0, neutral normal.
    if(data.w<=0.0) { fragColor=vec4(1.0,0.0,0.0,0.0); return; }
    vec3 n=normalize(data.xyz);
    float depth=data.w;
    vec3 P=gtaoReconstruct(uv,depth);
    float radius=frame.ao.x;
    vec2 size=vec2(textureSize(normalDepth,0));
    float thickness=frame.aoExt.y>0.0?frame.aoExt.y:radius;
    int dirCount=clamp(int(frame.aoExt2.x+0.5),4,6);
    int stepCount=clamp(int(frame.aoExt2.y+0.5),4,6);
    // View-space directions corresponding to +uv.x and +uv.y, so the screen
    // slice direction matches the reconstructed slice plane on every backend
    // (including Y-up framebuffers).
    vec3 Px=gtaoReconstruct(uv+vec2(1.0/max(size.x,1.0),0.0),depth)-P;
    vec3 Py=gtaoReconstruct(uv+vec2(0.0,1.0/max(size.y,1.0)),depth)-P;
    vec3 Rv=dot(Px,Px)>1e-12?normalize(Px):vec3(1.0,0.0,0.0);
    vec3 Uv=dot(Py,Py)>1e-12?normalize(Py):vec3(0.0,1.0,0.0);
    // World-unit radius projected through the perspective projection. Using the
    // half-resolution target height keeps the radius physical (metres), not a
    // screen-space distance.
    float projScale=frame.projection[1][1]*size.y*0.5;
    float radiusPx=radius*projScale/max(depth,1e-4);
    // Fixed per-pixel rotation (interleaved gradient noise, no temporal seed)
    // hides slice banding without introducing per-frame flicker.
    float rotation=fract(52.9829189*fract(dot(gl_FragCoord.xy,vec2(0.06711056,0.00583715))));
    float visibilitySum=0.0;
    float weightSum=0.0;
    for(int d=0;d<6;++d) {
        if(d>=dirCount) break;
        float phi=(float(d)+0.5+rotation)*PI/float(dirCount);
        vec2 screenDir=vec2(cos(phi),sin(phi));
        vec3 viewDir=Rv*screenDir.x+Uv*screenDir.y;
        vec3 sliceDir=viewDir-n*dot(viewDir,n);
        float sliceLength=dot(sliceDir,sliceDir);
        if(sliceLength<1e-8) {
            visibilitySum+=1.0; weightSum+=1.0; continue;
        }
        sliceDir*=inversesqrt(sliceLength);
        float e1=0.0,e2=0.0;
        for(int s=0;s<6;++s) {
            if(s>=stepCount) break;
            float t=(float(s)+0.5)/float(stepCount);
            // Midpoint samples avoid the central texel at large radii.
            float distPx=radiusPx*t;
            vec2 stepUv=screenDir*distPx/size;
            for(int side=0;side<2;++side) {
                vec2 suv=side==0?uv+stepUv:uv-stepUv;
                if(any(lessThan(suv,vec2(0.0))) || any(greaterThan(suv,vec2(1.0)))) continue;
                suv=(floor(suv*size)+0.5)/size;
                vec4 tap=texture(normalDepth,suv);
                if(tap.w<=0.0) continue;
                vec3 Q=gtaoReconstruct(suv,tap.w);
                vec3 W=Q-P;
                float dist2=dot(W,W);
                if(dist2>radius*radius || dist2<1e-12) continue;
                float sideSign=side==0?1.0:-1.0;
                float x=dot(W,sliceDir)*sideSign;
                float z=dot(W,n)-radius*0.01;
                if(x<=1e-5 || z<=0.0) continue;
                // Thickness heuristic: occluders farther behind the tangent
                // plane than the configured thickness are clamped so distant
                // background geometry cannot over-darken.
                z=min(z,thickness);
                float elevation=atan(z,x);
                if(side==0) e1=max(e1,elevation); else e2=max(e2,elevation);
            }
        }
        e1=clamp(e1,0.0,PI*0.5);
        e2=clamp(e2,0.0,PI*0.5);
        float c1=cos(e1),c2=cos(e2);
        // Exact cosine-weighted horizon visibility for this slice:
        // 0.5*(cos^2(e1)+cos^2(e2)); no occluder (e=0) gives 1.
        visibilitySum+=0.5*(c1*c1+c2*c2);
        weightSum+=1.0;
    }
    float ao=weightSum>0.0?visibilitySum/weightSum:1.0;
    ao=clamp(1.0-frame.ao.y*(1.0-clamp(ao,0.0,1.0)),0.0,1.0);
    // R: AO, G: linear view depth, BA: view-space normal octahedral.
    fragColor=vec4(ao,depth,encodeOctahedral(n));
}
