#version 440
#extension GL_GOOGLE_include_directive : enable
#include "lighting.glsl"
#include "coverage.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 fragColor;
layout(binding=1) uniform sampler2D colorTexture;
layout(std140,binding=0) uniform Object {
    mat4 mvp; mat4 model; mat4 normalMatrix;
    vec4 baseColor; vec4 eye; vec4 material; vec4 flags;
};
void main()
{
    if(outsideCoverage(eye.w)) discard;
    float alpha=texture(colorTexture,uv).a*baseColor.a;
    if((flags.y>0.5 && flags.y<1.5 && alpha<material.z) || (flags.y>1.5 && alpha<0.5)) discard;
    if(frame.debug.w>0.5) {
        // Legacy A/B rollback: two-sided constant write bias.
        float slope=max(abs(dFdx(gl_FragCoord.z)),abs(dFdy(gl_FragCoord.z)));
        fragColor=vec4(min(1.0,gl_FragCoord.z+max(0.0005,2.0*slope)));
    } else {
        // Store the unmodified light-space depth. The receiver applies one
        // world/texel-scaled normal bias; the previous two-sided constant bias
        // shrunk cast shadows and detached contact edges (peter-panning).
        fragColor=vec4(clamp(gl_FragCoord.z,0.0,1.0));
    }
}
