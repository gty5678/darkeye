#version 440
#extension GL_GOOGLE_include_directive : enable
#include "lighting.glsl"
layout(location=0) in vec3 position;
layout(location=3) in vec2 texcoord;
layout(location=0) out vec2 uv;
#include "object.glsl"
void main()
{
    uv=texcoord;
    gl_Position=frame.lightViewProjection*model*vec4(position,1);
}
