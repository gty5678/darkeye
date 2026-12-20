layout(std140, binding = 7) uniform Frame {
    mat4 view;
    mat4 projection;
    mat4 inverseProjection;
    mat4 inverseViewProjection;
    mat4 lightViewProjection;
    vec4 enabled; // IBL, HDR background, AO, shadows
    vec4 environment; // intensity, rotation radians, max specular mip, zero-to-one clip
    vec4 viewport; // width, height, framebuffer Y up, shadow UV Y flip
    vec4 ao; // radius, strength, tone map, exposure
    vec4 keyLight; // world direction toward source, intensity
    vec4 stripLight; // world center, radiance
    vec4 stripSize; // rectangle half width and half height, reserved
    vec4 debug; // debug view enum, AO bilateral flag, shadow bias per texel, reserved
} frame;
const float PI = 3.14159265359;
vec2 octahedralSignNotZero(vec2 v)
{
    // sign(0)==0 in GLSL, which folds axis/zero-component normals onto the
    // wrong octahedral half. Zero must map to +1 for a bijective fold.
    return vec2(v.x<0.0?-1.0:1.0,v.y<0.0?-1.0:1.0);
}
vec2 encodeOctahedral(vec3 n)
{
    n/=max(abs(n.x)+abs(n.y)+abs(n.z),0.00001);
    if(n.z<0.0) n.xy=(1.0-abs(n.yx))*octahedralSignNotZero(n.xy);
    return n.xy;
}
vec3 decodeOctahedral(vec2 e)
{
    vec3 n=vec3(e,1.0-abs(e.x)-abs(e.y));
    if(n.z<0.0) n.xy=(1.0-abs(n.yx))*octahedralSignNotZero(n.xy);
    return normalize(n);
}
vec2 environmentUv(vec3 d)
{
    float c=cos(frame.environment.y),s=sin(frame.environment.y);
    d=vec3(c*d.x+s*d.z,d.y,-s*d.x+c*d.z);
    return vec2(atan(d.z,d.x)/(2.0*PI)+0.5,acos(clamp(d.y,-1.0,1.0))/PI);
}
vec2 textureUv(vec2 topDown)
{
    return vec2(topDown.x,frame.viewport.z>0.5?1.0-topDown.y:topDown.y);
}
