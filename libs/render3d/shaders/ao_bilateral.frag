#version 440
#extension GL_GOOGLE_include_directive : enable
#include "lighting.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 fragColor;
layout(binding=0) uniform sampler2D gtaoMap;
void main()
{
    ivec2 size=textureSize(gtaoMap,0);
    ivec2 centerCoord=clamp(ivec2(floor(uv*vec2(size))),ivec2(0),size-ivec2(1));
    vec4 center=texelFetch(gtaoMap,centerCoord,0);
    if(center.g<=0.0) { fragColor=vec4(1.0,0.0,0.0,0.0); return; }
    float depth=center.g;
    vec3 normal=decodeOctahedral(center.ba);
    float tolerance=max(frame.ao.x*0.12,depth*0.02);
    float maximumTolerance=tolerance*4.0;
    float sum=0.0,weight=0.0;
    for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x) {
        ivec2 tc=clamp(centerCoord+ivec2(x,y),ivec2(0),size-ivec2(1));
        vec4 tap=texelFetch(gtaoMap,tc,0);
        float spatial=(x==0?2.0:1.0)*(y==0?2.0:1.0);
        float delta=abs(tap.g-depth);
        float depthWeight=1.0/(1.0+(delta/tolerance)*(delta/tolerance));
        if(tap.g<=0.0 || delta>maximumTolerance) depthWeight=0.0;
        vec3 tapNormal=decodeOctahedral(tap.ba);
        float alignment=max(dot(normal,tapNormal),0.0);
        float normalWeight=alignment>0.5?pow(alignment,4.0):0.0;
        float w=spatial*depthWeight*normalWeight;
        sum+=tap.r*w;
        weight+=w;
    }
    float ao=weight>0.00001?clamp(sum/weight,0.0,1.0):center.r;
    // Keep the center's depth/normal packed for edge-aware full-res reconstruction.
    fragColor=vec4(ao,center.g,center.ba);
}
