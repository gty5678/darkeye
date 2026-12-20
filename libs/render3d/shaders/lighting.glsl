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
    vec4 stripSize; // rectangle half width and half height, key-light coat enabled, reserved
    vec4 debug; // debug view enum, AO bilateral flag, shadow bias per texel, legacy shadow bias
    vec4 ltcCenter; // P1-A: world center xyz, w = 1 when LTC area light active
    vec4 ltcAxisU; // world tangent U (unit), w = half width
    vec4 ltcAxisV; // world tangent V (unit), w = half height
    vec4 ltcRadiance; // linear RGB radiance, w reserved
    vec4 shadowParams; // P1-B: mode (0 off,1 pcf,2 pcss), light near, light far, world texel
    vec4 shadowParams2; // angular radius rad, blocker search texels, max penumbra texels, texel width (m)
    vec4 shadowParams3; // blocker sample count, filter sample count, depth range, texel height (m)
    vec4 aoExt; // P1-C: aoMode (0 legacy,1 gtao), thickness, reserved, reserved
    vec4 aoExt2; // gtao direction count, step count, reserved, reserved
    vec4 probeCenter; // w = blend distance
    vec4 probeMin; // w = last GGX level
    vec4 probeMax;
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
// ---------------------------------------------------------------------------
// Linearly Transformed Cosines polygon integration (P1-A).
// Algorithm: Heitz et al., "Real-Time Polygonal-Light Shading with Linearly
// Transformed Cosines", ACM TOG 35(4), SIGGRAPH 2016. The edge integral and
// horizon-clipping formulation follow the paper's reference formulation.
// ---------------------------------------------------------------------------
float ltcIntegrateEdge(vec3 a,vec3 b)
{
    vec3 axis=cross(a,b);
    float sine=length(axis);
    if(sine<1e-7) return 0.0;
    return axis.z*atan(sine,clamp(dot(a,b),-1.0,1.0))/(2.0*PI*sine);
}
// Integrates the normalized clamped-cosine distribution transformed by Minv
// over the quad (p0..p3, in order around the rectangle). Returns a scalar
// visible form factor in [0,1]; caller multiplies by BRDF magnitude/Fresnel.
float ltcEvaluate(vec3 n,vec3 v,vec3 p,mat3 Minv,vec3 p0,vec3 p1,vec3 p2,vec3 p3,bool twoSided)
{
    vec3 t1=v-n*dot(v,n);
    float tl=dot(t1,t1);
    if(tl<1e-8) {
        vec3 axis=abs(n.y)<0.99?vec3(0.0,1.0,0.0):vec3(1.0,0.0,0.0);
        t1=cross(axis,n);
    }
    t1=normalize(t1);
    vec3 t2=cross(n,t1);
    mat3 basis=transpose(mat3(t1,t2,n));
    mat3 M=Minv*basis;
    // Clip the transformed polygon against the positive cosine hemisphere.
    vec3 corners[4]=vec3[4](M*(p0-p),M*(p1-p),M*(p2-p),M*(p3-p));
    vec3 clipped[5];
    int count=0;
    vec3 prev=corners[3];
    for(int i=0;i<4;++i) {
        vec3 cur=corners[i];
        if((prev.z>0.0)!=(cur.z>0.0))
            clipped[count++]=mix(prev,cur,prev.z/(prev.z-cur.z));
        if(cur.z>0.0) clipped[count++]=cur;
        prev=cur;
    }
    if(count<3) return 0.0;
    float sum=0.0;
    prev=clipped[count-1];
    prev*=inversesqrt(max(dot(prev,prev),1e-20));
    for(int i=0;i<5;++i) {
        if(i>=count) break;
        vec3 cur=clipped[i];
        cur*=inversesqrt(max(dot(cur,cur),1e-20));
        sum+=ltcIntegrateEdge(prev,cur);
        prev=cur;
    }
    return clamp(twoSided?abs(sum):sum,0.0,1.0);
}
