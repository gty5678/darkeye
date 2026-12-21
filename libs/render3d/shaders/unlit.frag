#version 440
#extension GL_GOOGLE_include_directive : enable
#include "lighting.glsl"
#include "coverage.glsl"
layout(location = 0) in vec3 vertexColor;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec3 worldPosition;
layout(location = 3) in vec3 worldNormal;
layout(location = 4) in vec4 worldTangent;
layout(location = 0) out vec4 fragColor;
#include "object.glsl"
layout(binding = 1) uniform sampler2D colorTexture;
layout(binding = 2) uniform sampler2D metallicRoughnessTexture;
layout(binding = 3) uniform sampler2D irradianceMap;
layout(binding = 4) uniform sampler2D specularMap;
layout(binding = 5) uniform sampler2D brdfMap;
layout(binding = 6) uniform sampler2D shadowMap;
layout(binding = 8) uniform sampler2D aoMap;
layout(binding = 9) uniform sampler2D ltcLut; // P1-A 64x128: rows 0..63 LTC matrix, 64..127 Fresnel/magnitude
layout(binding = 10) uniform sampler2D normalTexture;
layout(binding = 11) uniform sampler2D occlusionTexture;
layout(binding = 12) uniform sampler2D emissiveTexture;
layout(binding = 13) uniform sampler2D opaqueScene;
layout(binding = 14) uniform sampler2D transmissionTexture;
layout(binding = 15) uniform sampler2D thicknessTexture;
#ifdef LOCAL_PROBE
layout(binding = 16) uniform sampler2D localSpecular;
float interiorDistance(vec3 p)
{
    vec3 gap=min(p-frame.probeMin.xyz,frame.probeMax.xyz-p);
    return min(gap.x,min(gap.y,gap.z));
}
#endif
vec3 reflectedLight(vec3 ray,float rough)
{
    bool degenerate=dot(ray,ray)<1e-10;
    vec3 distant=textureLod(specularMap,environmentUv(degenerate?vec3(0,0,1):ray),rough*frame.environment.z).rgb;
#ifdef LOCAL_PROBE
    float gap=min(interiorDistance(eye.xyz),interiorDistance(worldPosition));
    if(gap<=0.0 || degenerate) return distant;
    // Both points inside: only the exit half of each slab can be hit.
    float t=1e30;
    for(int i=0;i<3;++i) {
        if(abs(ray[i])<1e-7) continue;
        float wall=ray[i]>0.0?frame.probeMax[i]:frame.probeMin[i];
        t=min(t,(wall-worldPosition[i])/ray[i]);
    }
    vec3 d=normalize(worldPosition+ray*t-frame.probeCenter.xyz);
    float lon=dot(d.xz,d.xz)>1e-12?atan(d.z,d.x):0.0;
    vec2 st=vec2(lon/(2.0*PI)+0.5,acos(clamp(d.y,-1.0,1.0))/PI);
    vec3 localLight=textureLod(localSpecular,st,rough*frame.probeMin.w).rgb;
    return mix(distant,localLight,smoothstep(0.0,frame.probeCenter.w,gap));
#else
    return distant;
#endif
}

vec3 transmittedLight(vec3 n,vec3 v,float roughness)
{
    float ior=transmission.y==0.0?10000.0:max(1.0,transmission.y);
    vec3 ray=refract(-v,n,1.0/ior);
    float localThickness=max(0.0,transmission.z)*texture(thicknessTexture,uv).g;
    // glTF volume thickness follows the mesh's model-space scale along the ray.
    vec3 travel=ray*localThickness*vec3(length(model[0].xyz),length(model[1].xyz),length(model[2].xyz));
    vec4 start=frame.projection*frame.view*vec4(worldPosition,1);
    vec4 end=frame.projection*frame.view*vec4(worldPosition+travel,1);
    vec2 coord=vec2(end.x/end.w*0.5+0.5,0.5-end.y/end.w*0.5);
    vec2 center=vec2(start.x/start.w*0.5+0.5,0.5-start.y/start.w*0.5);
    // Thickness zero is a thin sheet: no macroscopic displacement.
    if(localThickness<=0.0 || end.w<=0.0001) coord=center;
    vec3 light;
    if(any(lessThan(coord,vec2(0))) || any(greaterThan(coord,vec2(1)))) {
        light=frame.enabled.x>0.5?textureLod(specularMap,environmentUv(ray),roughness*frame.environment.z).rgb*frame.environment.x:
            texture(opaqueScene,textureUv(clamp(coord,vec2(0),vec2(1)))).rgb;
    } else {
        // Bounded screen-space blur for rough transmission (no scene mip-chain).
        vec2 radius=vec2(roughness*roughness*12.0*clamp(ior-1.0,0.0,1.0))/frame.viewport.xy;
        light=texture(opaqueScene,textureUv(coord)).rgb*0.2;
        for(int i=0;i<8;++i) {
            float angle=float(i)*PI/4.0;
            light+=texture(opaqueScene,textureUv(coord+vec2(cos(angle),sin(angle))*radius)).rgb*0.1;
        }
    }
    if(transmission.w>0.0 && localThickness>0.0)
        light*=pow(clamp(attenuation.rgb,vec3(0.000001),vec3(1)),vec3(length(travel)*transmission.w));
    return light;
}

vec3 mappedNormal(vec3 n)
{
    if(surface.z<0.5 || abs(surface.x)<0.000001) return n;
    vec3 t,b;
    if(surface.w>0.5) {
        t=worldTangent.xyz-n*dot(n,worldTangent.xyz);
        if(dot(t,t)<0.00000001) return n;
        t=normalize(t); b=cross(n,t)*worldTangent.w;
    } else {
        vec3 dp1=dFdx(worldPosition),dp2=dFdy(worldPosition);
        vec2 duv1=dFdx(uv),duv2=dFdy(uv);
        float det=duv1.x*duv2.y-duv1.y*duv2.x;
        if(abs(det)<0.00000001) return n;
        t=(dp1*duv2.y-dp2*duv1.y)/det;
        b=(dp2*duv1.x-dp1*duv2.x)/det;
        t-=n*dot(n,t);
        if(dot(t,t)<0.00000001) return n;
        t=normalize(t);
        b=cross(n,t)*(dot(cross(n,t),b)<0.0?-1.0:1.0);
    }
    vec3 normal=texture(normalTexture,uv).xyz*2.0-1.0;
    normal.xy*=surface.x;
    if(dot(normal,normal)<0.00000001) return n;
    return normalize(t*normal.x+b*normal.y+n*normal.z);
}

float shadowBiasFor(vec3 n,vec3 l)
{
    // One receiver-side bias scaled by light-space texel depth footprint;
    // legacy rollback keeps the old constant write+receiver bias pair.
    return frame.debug.w>0.5?max(0.00012,0.00065*(1.0-max(dot(n,l),0.0)))
        :max(0.00004,frame.debug.z*(1.25+2.0*(1.0-max(dot(n,l),0.0))));
}
float shadowVisibility(vec3 n,vec3 l)
{
    if(frame.enabled.w<0.5) return 1.0;
    vec4 clip=frame.lightViewProjection*vec4(worldPosition,1);
    vec3 p=clip.xyz/clip.w;
    vec2 coord=p.xy*0.5+0.5;
    if(frame.viewport.w>0.5) coord.y=1.0-coord.y;
    float depth=frame.environment.w>0.5?p.z:p.z*0.5+0.5;
    if(depth<=0.0 || depth>=1.0 || any(lessThan(coord,vec2(0))) || any(greaterThan(coord,vec2(1)))) return 1.0;
    float bias=shadowBiasFor(n,l);
    vec2 texel=1.0/vec2(textureSize(shadowMap,0));
    float mode=frame.shadowParams.x;
    if(mode<1.5 || frame.shadowParams.z<=frame.shadowParams.y || frame.shadowParams2.x<=0.0) {
        float visible=0.0;
        for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x)
            visible+=depth-bias<=texture(shadowMap,coord+vec2(x,y)*texel).r?1.0:0.0;
        return visible/9.0;
    }
    // P1-B PCSS for an orthographic directional key light. Shadow-map depth is
    // linear in light space: linear = near + depth*(far-near). Penumbra grows
    // with receiver-minus-blocker linear distance times the light's angular
    // radius (a directional light has no finite light distance).
    float lightNear=frame.shadowParams.y;
    float lightFar=frame.shadowParams.z;
    float depthRange=max(lightFar-lightNear,1e-5);
    // Extrapolate the receiver plane at each tap. A wide disk on a sloping
    // receiver otherwise finds the receiver itself as a blocker.
    vec2 dx=dFdx(coord),dy=dFdy(coord);
    float zx=dFdx(depth),zy=dFdy(depth);
    float determinantUV=dx.x*dy.y-dx.y*dy.x;
    vec2 gradient=abs(determinantUV)>1e-12
        ?vec2(dy.y*zx-dx.y*zy,dx.x*zy-dy.x*zx)/determinantUV:vec2(0.0);
    float receiverLinear=lightNear+depth*depthRange;
    int blockerCount=clamp(int(frame.shadowParams3.x+0.5),8,16);
    int filterCount=clamp(int(frame.shadowParams3.y+0.5),12,32);
    float maxPenumbra=max(frame.shadowParams2.z,1.0);
    float angularRadius=max(frame.shadowParams2.x,0.0);
    // The nearest possible caster lies on the near plane. Bound the search
    // in metres, then convert each axis exactly as in the filter below.
    vec2 pixelWorld=max(vec2(frame.shadowParams2.w,frame.shadowParams3.w),vec2(1e-7));
    float maxWorld=(receiverLinear-lightNear)*tan(angularRadius);
    vec2 searchTexels=max(vec2(frame.shadowParams2.y),min(vec2(maxPenumbra),maxWorld/pixelWorld));
    // Keep a centre tap and inner probes for thin nearby casters. Spread
    // the remaining probes around the outer ring to cover straight edges.
    float blockerSum=0.0;
    float blockerWeight=0.0;
    for(int i=0;i<16;++i) {
        if(i>=blockerCount) break;
        int inner=blockerCount/3;
        bool outer=i>=inner;
        float a=outer?2.0*PI*float(i-inner)/float(blockerCount-inner):float(i)*2.39996323;
        vec2 radius=outer?searchTexels:vec2(frame.shadowParams2.y*float(i)/float(inner));
        vec2 offset=vec2(cos(a),sin(a))*radius*texel;
        vec2 c=coord+offset;
        if(any(lessThan(c,vec2(0))) || any(greaterThan(c,vec2(1)))) continue;
        float sampleDepth=texture(shadowMap,c).r;
        if(sampleDepth<depth+dot(gradient,offset)-bias) {
            float linear=lightNear+(sampleDepth-dot(gradient,offset))*depthRange;
            blockerSum+=linear;
            blockerWeight+=1.0;
        }
    }
    if(blockerWeight<0.5) return 1.0;
    float blockerLinear=blockerSum/blockerWeight;
    float distanceToBlocker=max(receiverLinear-blockerLinear,0.0);
    float penumbraWorld=distanceToBlocker*tan(angularRadius);
    vec2 filterTexels=clamp(penumbraWorld/pixelWorld,vec2(0.75),vec2(maxPenumbra));
    // PCF with a fixed low-discrepancy disk inside the estimated penumbra.
    float visible=0.0;
    float total=0.0;
    for(int i=0;i<32;++i) {
        if(i>=filterCount) break;
        float fi=float(i)+0.5;
        float r=sqrt(fi/float(filterCount));
        float a=fi*2.39996323;
        vec2 offset=vec2(cos(a),sin(a))*r*filterTexels*texel;
        vec2 c=coord+offset;
        if(any(lessThan(c,vec2(0))) || any(greaterThan(c,vec2(1)))) { total+=1.0; visible+=1.0; continue; }
        float sampleDepth=texture(shadowMap,c).r;
        visible+=depth+dot(gradient,offset)-bias<=sampleDepth?1.0:0.0;
        total+=1.0;
    }
    return total>0.0?visible/total:1.0;
}

float sampleAmbientOcclusion(vec2 coord)
{
    if(frame.debug.y<0.5) return texture(aoMap,coord).r;
    // Depth/normal-aware bilateral upsample of the half-resolution AO target.
    // texelFetch keeps each half-resolution sample's own depth/normal so
    // foreground AO does not bleed across silhouettes onto the background.
    vec2 size=vec2(textureSize(aoMap,0));
    vec2 p=coord*size-0.5;
    vec2 base=floor(p);
    vec2 fraction=fract(p);
    float currentDepth=-(frame.view*vec4(worldPosition,1)).z;
    if(!(dot(worldNormal,worldNormal)>0.000001)) return 1.0;
    vec3 geometryNormal=normalize(worldNormal);
    if(!gl_FrontFacing) geometryNormal=-geometryNormal;
    vec3 currentNormal=normalize(mat3(frame.view)*geometryNormal);
    float tolerance=max(frame.ao.x,currentDepth*0.035);
    // A hard maximum depth difference rejects far/background taps outright;
    // only reducing their weight would be cancelled by normalization.
    float maximumTolerance=tolerance*4.0;
    float sum=0.0,weight=0.0;
    for(int y=0;y<2;++y) for(int x=0;x<2;++x) {
        ivec2 tc=clamp(ivec2(base)+ivec2(x,y),ivec2(0),ivec2(size)-ivec2(1));
        vec4 tap=texelFetch(aoMap,tc,0);
        float bilinear=(x==0?1.0-fraction.x:fraction.x)*(y==0?1.0-fraction.y:fraction.y);
        float delta=abs(tap.g-currentDepth);
        float depthWeight=1.0/(1.0+(delta/tolerance)*(delta/tolerance));
        if(tap.g<=0.0 || delta>maximumTolerance) depthWeight=0.0;
        vec3 tapNormal=decodeOctahedral(tap.ba);
        float alignment=max(dot(currentNormal,tapNormal),0.0);
        float normalWeight=alignment>0.5?pow(alignment,4.0):0.0;
        float tapWeight=bilinear*depthWeight*normalWeight;
        sum+=tap.r*tapWeight;
        weight+=tapWeight;
    }
    if(weight>0.00001) return clamp(sum/weight,0.0,1.0);
    // No valid depth+normal tap: use neutral AO instead of sampling a nearest
    // half-resolution texel across the silhouette/background boundary.
    return 1.0;
}

// P1-A LTC LUT: two 64x64 RGBA16F tables packed in one 64x128 texture.
// Manual bilinear keeps each table clamped to its own half (no cross-table bleed).
vec4 ltcFetch(vec2 uv,int table)
{
    vec2 f=clamp(uv,vec2(0.0),vec2(1.0))*63.0;
    int x0=int(floor(f.x)),y0=int(floor(f.y));
    int x1=min(x0+1,63),y1=min(y0+1,63);
    float fx=f.x-float(x0),fy=f.y-float(y0);
    int base=table*64;
    vec4 a=texelFetch(ltcLut,ivec2(x0,base+y0),0);
    vec4 b=texelFetch(ltcLut,ivec2(x1,base+y0),0);
    vec4 c=texelFetch(ltcLut,ivec2(x0,base+y1),0);
    vec4 d=texelFetch(ltcLut,ivec2(x1,base+y1),0);
    return mix(mix(a,b,fx),mix(c,d,fx),fy);
}
// Evaluates the rectangular LTC light for a surface point. diffuse is the
// clamped-cosine polygon form factor, spec the LTC-transformed form factor,
// fresnelTerms = (magnitude*(1-avgFresnel), magnitude*avgFresnel).
void ltcEvaluateRect(vec3 n,vec3 v,vec3 p,float roughness,
    out float diffuse,out float spec,out vec2 fresnelTerms)
{
    diffuse=0.0; spec=0.0; fresnelTerms=vec2(0.0);
    if(frame.ltcCenter.w<0.5) return;
    vec3 center=frame.ltcCenter.xyz;
    vec3 U=frame.ltcAxisU.xyz;
    vec3 V=frame.ltcAxisV.xyz;
    float halfU=frame.ltcAxisU.w;
    float halfV=frame.ltcAxisV.w;
    vec3 emitting=normalize(cross(U,V));
    // One-sided emitter: points behind the emitting face receive no energy.
    if(dot(emitting,p-center)<=0.0) return;
    vec3 ex=U*halfU,ey=V*halfV;
    vec3 p0=center-ex+ey;
    vec3 p1=center+ex+ey;
    vec3 p2=center+ex-ey;
    vec3 p3=center-ex-ey;
    diffuse=ltcEvaluate(n,v,p,mat3(1.0),p0,p1,p2,p3,false);
    float ndv=clamp(dot(n,v),0.0,1.0);
    vec2 uv=vec2(clamp(roughness,0.0,1.0),sqrt(max(0.0,1.0-ndv)));
    vec4 t1=ltcFetch(uv,0);
    vec4 t2=ltcFetch(uv,1);
    mat3 Minv=mat3(vec3(t1.x,0.0,t1.y),vec3(0.0,1.0,0.0),vec3(t1.z,0.0,t1.w));
    spec=ltcEvaluate(n,v,p,Minv,p0,p1,p2,p3,false);
    fresnelTerms=vec2(t2.x,t2.y);
}
// Thin-film interference approximation for three RGB wavelengths (air film,
// normal-incidence two-beam Airy reflectance with angle-dependent path).
vec3 thinFilmColor(float cosTheta,float iorFilm,float thicknessNm)
{
    if(thicknessNm<=0.0 || iorFilm<=1.0) return vec3(1.0);
    float n=max(iorFilm,1.001);
    float c=clamp(cosTheta,0.0,1.0);
    float sin2=(1.0-c*c)/(n*n);
    float cosT=sqrt(max(0.0,1.0-sin2));
    float R0=(n-1.0)/(n+1.0);
    R0=R0*R0;
    vec3 lambda=vec3(650.0,550.0,450.0);
    vec3 phase=4.0*PI*n*max(thicknessNm,0.0)*cosT/lambda;
    vec3 s=sin(phase*0.5);
    vec3 s2=s*s;
    vec3 R=4.0*R0*s2/max((1.0-R0)*(1.0-R0)+4.0*R0*s2,vec3(1e-5));
    // Normalize around its mean so the effect tints rather than adds energy.
    float mean=max((R.r+R.g+R.b)/3.0,0.02);
    return clamp(R/mean,vec3(0.0),vec3(2.0));
}
// Pressed-disc radial groove diffraction approximation (P1-D). Uses UV centre
// to build radial/tangential directions and a wavelength-dependent grating
// phase from the reflected direction; deterministic (no time/frame noise).
vec3 discDiffractionColor(vec3 n,vec3 v,vec3 incident,vec2 texcoord,float roughness)
{
    vec3 dp1=dFdx(worldPosition),dp2=dFdy(worldPosition);
    vec2 duv1=dFdx(texcoord),duv2=dFdy(texcoord);
    float det=duv1.x*duv2.y-duv1.y*duv2.x;
    if(abs(det)<1e-10) return vec3(1.0);
    vec3 dPdu=(dp1*duv2.y-dp2*duv1.y)/det;
    vec3 dPdv=(dp2*duv1.x-dp1*duv2.x)/det;
    vec2 ruv=texcoord-vec2(0.5);
    float rlen=length(ruv);
    if(rlen<1e-4) return vec3(1.0);
    if(dot(cross(dPdu,dPdv),cross(dPdu,dPdv))<1e-16) return vec3(1.0);
    vec3 radial=normalize(dPdu*ruv.x+dPdv*ruv.y);
    vec3 tangential=normalize(dPdu*(-ruv.y)+dPdv*ruv.x);
    vec3 R=reflect(-v,n)-incident;
    float groove=dot(R,tangential);
    float radialCoord=dot(R,radial);
    // Track pitch ~1.6 um; RGB wavelengths in um. The phase is intentionally
    // bounded so the effect stays a subtle spectral sheen.
    float pitch=1.6;
    vec3 lambda=vec3(0.65,0.55,0.45);
    vec3 order=pitch*(groove+0.18*radialCoord*rlen)/lambda;
    vec3 band=cos(2.0*PI*order);
    vec3 spectral=0.5+0.5*band;
    // Suppress at grazing and smooth with roughness so it never sparkles.
    float envelope=(1.0-roughness)*(1.0-roughness)*(0.25+0.75*clamp(dot(n,v),0.0,1.0));
    float mean=max((spectral.r+spectral.g+spectral.b)/3.0,0.02);
    return clamp(mix(vec3(1.0),spectral/max(mean,0.35),envelope),vec3(0.0),vec3(1.75));
}
float specularOcclusionApprox(float ao,float roughness,float ndv)
{
    // Practical specular occlusion approximation (Lagarde/GTSO-inspired), not
    // a full GTSO implementation: more occlusion at rough, grazing surfaces.
    float x=clamp(ndv+ao,0.0,2.0);
    float k=exp2(-16.0*roughness-1.0);
    return clamp(pow(max(x,1e-4),k)-1.0+ao,0.0,1.0);
}
bool anisotropicBasis(vec3 n,float rotation,out vec3 T,out vec3 B)
{
    vec3 t;
    if(surface.w>0.5) {
        t=worldTangent.xyz-n*dot(n,worldTangent.xyz);
        if(dot(t,t)<1e-10) return false;
        t=normalize(t);
        B=cross(n,t)*worldTangent.w;
    } else {
        vec3 dp1=dFdx(worldPosition),dp2=dFdy(worldPosition);
        vec2 duv1=dFdx(uv),duv2=dFdy(uv);
        float det=duv1.x*duv2.y-duv1.y*duv2.x;
        if(abs(det)<1e-10) return false;
        t=(dp1*duv2.y-dp2*duv1.y)/det;
        t-=n*dot(n,t);
        if(dot(t,t)<1e-10) return false;
        t=normalize(t);
        vec3 b=(dp2*duv1.x-dp1*duv2.x)/det;
        B=cross(n,t)*(dot(cross(n,t),b)<0.0?-1.0:1.0);
    }
    float c=cos(rotation),s=sin(rotation);
    vec3 rt=c*t+s*B;
    vec3 rb=-s*t+c*B;
    T=normalize(rt-n*dot(n,rt));
    B=cross(n,T)*(dot(cross(n,T),rb)<0.0?-1.0:1.0);
    return true;
}
vec3 srgbToLinear(vec3 c)
{
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c));
}

vec4 sampleBaseColor()
{
    // Let the repeat sampler wrap continuous coordinates, including at mip seams.
    vec2 coord=uv;
    float aspect=sparkle.w;
    if(aspect!=1.0)
        coord=0.5+(uv-0.5)*max(vec2(1.0),vec2(1.0/aspect,aspect));
    if(anisotropy.z>0.0) {
        float lo=anisotropy.z, hi=anisotropy.w;
        float side=16.0/float(textureSize(colorTexture,0).x);
        coord.x=side*min(uv.x/lo,1.0)
              +(1.0-2.0*side)*clamp((uv.x-lo)/(hi-lo),0.0,1.0)
              +side*max(uv.x-hi,0.0)/(1.0-hi);
    }
    if(attenuation.w<1.5) return texture(colorTexture,coord);
    vec2 size=vec2(textureSize(colorTexture,0));
    vec2 dx=dFdx(coord)*size,dy=dFdy(coord)*size;
    // Eigenvectors of the texel-space pixel footprint preserve detail along
    // the short axis instead of choosing a blurry mip from its long axis.
    float a=dx.x*dx.x+dy.x*dy.x;
    float b=dx.x*dx.y+dy.x*dy.y;
    float c=dx.y*dx.y+dy.y*dy.y;
    float delta=sqrt(max(0.0,(a-c)*(a-c)+4.0*b*b));
    float major2=max(0.0,0.5*(a+c+delta));
    float minor=max(1.0,sqrt(max(0.0,0.5*(a+c-delta))));
    float major=sqrt(major2);
    vec2 axis=abs(b)>0.00001?normalize(vec2(b,major2-a)):(a>=c?vec2(1,0):vec2(0,1));
    int taps=int(ceil(clamp(major/minor,1.0,attenuation.w)));
    vec2 stepAxis=axis*major/size;
    vec2 gx=stepAxis/float(taps);
    vec2 gy=vec2(-axis.y,axis.x)*minor/size;
    vec4 sum=vec4(0);
    for(int i=0;i<8;++i) {
        if(i>=taps) break;
        float offset=(float(i)+0.5)/float(taps)-0.5;
        sum+=textureGrad(colorTexture,coord+stepAxis*offset,gx,gy);
    }
    return sum/float(taps);
}

float sparkleHash(vec2 p)
{
    vec3 q=fract(vec3(p.xyx)*0.1031);
    q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}

vec3 sparkleLight()
{
    // Each jittered cell has its own event duration, delay and orientation.
    // The next event changes position and brightness while fully faded out.
    vec2 grid=uv*16.0;
    vec2 cell=floor(grid);
    vec2 key=cell+vec2(sparkle.y*0.013,sparkle.y*0.037);
    float period=mix(1.4,4.7,sparkleHash(key));
    float clock=sparkle.x+sparkleHash(key+17.0)*period;
    float event=floor(clock/period);
    float local=mod(clock,period);
    vec2 eventKey=key+event*vec2(7.31,13.71);
    float duration=mix(0.45,1.1,sparkleHash(eventKey+31.0));
    float delay=sparkleHash(eventKey+47.0)*(period-duration);
    float t=clamp((local-delay)/duration,0.0,1.0);
    float envelope=pow(max(0.0,sin(t*PI)),2.0);
    vec2 center=vec2(sparkleHash(eventKey+3.0),sparkleHash(eventKey+5.0))*0.6+0.2;
    vec2 p=fract(grid)-center;
    float angle=sparkleHash(eventKey+11.0)*PI;
    p=mat2(cos(angle),-sin(angle),sin(angle),cos(angle))*p;
    float radius=mix(0.065,0.14,sparkleHash(eventKey+23.0));
    float aa=max(length(fwidth(grid))*0.5,0.008);
    float core=1.0-smoothstep(radius*0.08,radius*0.08+aa,length(p));
    float arms=exp(-min(abs(p.x),abs(p.y))/max(aa,radius*0.09))
        *(1.0-smoothstep(radius*0.35,radius,length(p)));
    float halo=exp(-dot(p,p)/(radius*radius*0.35))*0.22;
    float brightness=mix(2.5,6.0,sparkleHash(eventKey+59.0));
    return vec3(1.0,0.85,0.5)*(core+arms*0.7+halo)*envelope*brightness;
}

float stripLightReflection(vec3 toLight, vec3 reflection, float roughness)
{
    if(toLight.z<=0.0 || reflection.z<=0.0) return 0.0;
    // Intersect the reflected ray with the emitter plane. Filter the
    // rectangle across the reflection footprint as roughness increases.
    float travel=toLight.z/max(reflection.z,0.001);
    vec2 hit=travel*reflection.xy-toLight.xy;
    float spread=max(0.001,travel*roughness*roughness*1.8);
    vec2 low=hit+frame.stripSize.xy;
    vec2 high=hit-frame.stripSize.xy;
    vec2 coverage=smoothstep(vec2(-spread),vec2(spread),low)-smoothstep(vec2(-spread),vec2(spread),high);
    return frame.stripLight.w*coverage.x*coverage.y;
}

vec3 filmNormal(vec3 n)
{
    // Shallow, uneven waves collect near the sleeve's top and bottom edges.
    float edge=0.24+0.76*pow(abs(2.0*clamp(uv.y,0.0,1.0)-1.0),5.0);
    // Long folds in the tensioned film, with smaller ripples at the welds.
    float phase=dot(uv,vec2(108.0,12.0))+1.6*sin(dot(uv,vec2(19.0,-7.0)));
    float finePhase=dot(uv,vec2(205.0,-29.0))+1.2*sin(dot(uv,vec2(13.0,17.0)));
    float height=coat.z*edge*(sin(phase)+0.22*edge*sin(finePhase));
    vec3 dx=dFdx(worldPosition), dy=dFdy(worldPosition);
    vec3 across=cross(dy,n), along=cross(n,dx);
    float area=dot(dx,across);
    vec3 gradient=across*dFdx(height)+along*dFdy(height);
    // Fade subpixel wrinkles as the case turns edge-on or recedes.
    float detail=1.0-smoothstep(0.4,2.4,max(fwidth(phase),fwidth(finePhase)));
    if(abs(area)<1e-12) return n;
    return normalize(n-detail*gradient/area);
}

void main()
{
    vec4 sampleColor = sampleBaseColor();
    vec3 vertex = flags.x > 0.5 ? srgbToLinear(vertexColor) : vertexColor;
    vec3 textureColor = flags.z > 0.5 ? srgbToLinear(sampleColor.rgb) : sampleColor.rgb;
    vec3 albedo = textureColor * baseColor.rgb * vertex;
    float alpha = sampleColor.a * baseColor.a;
    if (flags.y > 0.5 && flags.y < 1.5 && alpha < material.z)
        discard;
    if (flags.y < 1.5)
        alpha = 1.0;
    vec3 result = albedo;
    if (material.w > 0.5) {
        const float pi = 3.14159265359;
        vec3 geometryNormal=normalize(worldNormal);
        vec3 n=mappedNormal(geometryNormal);
        if (!gl_FrontFacing) { geometryNormal=-geometryNormal; n=-n; }
        vec3 v = normalize(eye.xyz - worldPosition);
        vec3 l = normalize(frame.keyLight.xyz);
        vec3 h = dot(v+l,v+l)>1e-10?normalize(v+l):n;
        vec4 mr = texture(metallicRoughnessTexture, uv);
        float metallic = clamp(material.x * mr.b, 0.0, 1.0);
        float roughness = clamp(material.y * mr.g, 0.045, 1.0);
        float ndl = max(dot(n,l),0.0), ndv = max(dot(n,v),0.001);
        float ndh = max(dot(n,h),0.0), vdh = max(dot(v,h),0.0);
        float a = roughness * roughness;
        float a2 = a * a;
        // ax=a/aspect, ay=a*aspect. Express both NDFs with the same
        // numerator and denominator floor, including at small roughness.
        float denom=ndh*ndh*(a2-1.0)+1.0;
        if(anisotropy.x>0.0) {
            vec3 T,B;
            if(anisotropicBasis(n,anisotropy.y,T,B)) {
                float aspect2=1.0-0.9*anisotropy.x;
                float ht=dot(h,T),hb=dot(h,B);
                denom+=ht*ht*(aspect2-1.0)+hb*hb*(1.0/aspect2-1.0);
            }
        }
        float distribution=a2/max(pi*denom*denom,0.00001);
        float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
        float geometry = (ndv / (ndv * (1.0 - k) + k))
            * (ndl / (ndl * (1.0 - k) + k));
        float dielectricF0=transmission.y==0.0?1.0:pow((transmission.y-1.0)/(transmission.y+1.0),2.0);
        vec3 f0 = mix(vec3(dielectricF0), albedo, metallic);
        vec3 fresnelBase = f0 + (1.0 - f0) * pow(1.0 - vdh, 5.0);
        // P1-D spectral tint affects only specular (thin-film / disc diffraction).
        vec3 keyTint=vec3(1.0);
        if (iridescence.x > 0.0)
            keyTint *= mix(vec3(1.0), thinFilmColor(vdh, iridescence.y, iridescence.z), clamp(iridescence.x,0.0,1.0));
        if (iridescence.w > 0.0)
            keyTint *= mix(vec3(1.0), discDiffractionColor(n,v,l,uv,roughness), clamp(iridescence.w,0.0,1.0));
        vec3 fresnel = fresnelBase * keyTint;
        vec3 specular = distribution * geometry * fresnel / max(4.0 * ndv * ndl, 0.001);
        vec3 diffuse = (1.0 - fresnelBase) * (1.0 - metallic) * albedo / pi;
        vec3 diffuseAmbient = albedo * 0.22;
        vec3 specularAmbient = vec3(0.0);
        float transmissionAmount=clamp(transmission.x*texture(transmissionTexture,uv).r,0.0,1.0);
        if(frame.enabled.x>0.5) {
            vec3 f=f0+(max(vec3(1.0-roughness),f0)-f0)*pow(1.0-ndv,5.0);
            vec3 irradiance=texture(irradianceMap,environmentUv(n)).rgb;
            diffuseAmbient=(1.0-f)*(1.0-metallic)*irradiance*albedo*frame.environment.x;
            vec3 reflection=reflect(-v,n);
            vec3 filtered=reflectedLight(reflection,roughness);
            vec2 brdf=texture(brdfMap,vec2(ndv,roughness)).rg;
            // Approximate the filtered environment by its mirror direction.
            // Its half vector is the normal. Unresolved diffraction averages to neutral.
            vec3 environmentTint=vec3(1.0);
            if(iridescence.x>0.0)
                environmentTint=mix(environmentTint,thinFilmColor(ndv,iridescence.y,iridescence.z),iridescence.x);
            specularAmbient=filtered*(f*brdf.x+brdf.y)*frame.environment.x*environmentTint;
        }
        vec3 debugIbl=diffuseAmbient+specularAmbient;
        float occTex=mix(1.0,texture(occlusionTexture,uv).r,surface.y);
        float ambientOcclusion=1.0;
        if(frame.enabled.z>0.5) {
            vec4 clip=frame.projection*frame.view*vec4(worldPosition,1);
            vec2 coord=textureUv(vec2(clip.x/clip.w*0.5+0.5,0.5-clip.y/clip.w*0.5));
            // Transmissive surfaces are excluded from the auxiliary depth/AO
            // pass, so the bilateral path gives them neutral AO instead of
            // sampling the opaque background's packed AO.
            if(transmissionAmount>0.0 && frame.debug.y>0.5) ambientOcclusion=1.0;
            else ambientOcclusion=sampleAmbientOcclusion(coord);
        }
        float diffuseAO=occTex*ambientOcclusion;
        float specularAO=occTex;
        vec3 ambient;
        if(frame.aoExt.x>0.5) {
            // P1-C GTAO: apply AO once to indirect diffuse; specular uses a
            // roughness/view-dependent occlusion approximation.
            specularAO=occTex*specularOcclusionApprox(ambientOcclusion,roughness,ndv);
            ambient=diffuseAmbient*diffuseAO+specularAmbient*specularAO;
        } else {
            float ao=occTex*ambientOcclusion;
            ambient=(diffuseAmbient+specularAmbient)*ao;
        }
        float shadow=shadowVisibility(geometryNormal,l);
        result = ambient + (diffuse + specular) * ndl * frame.keyLight.w * shadow;
        float amount=transmissionAmount;
        // Approximate diffuse bounce from adjacent pale surfaces. Fade it
        // out on key-lit faces and keep the specular response unchanged.
        float shade=1.0-ndl;
        result+=diffuse*(1.0-amount)*frame.keyLight.w*coat.w*shade*shade;
        if(amount>0.0) {
            vec3 f=f0+(1.0-f0)*pow(1.0-ndv,5.0);
            // Only the diffuse portion is replaced; surface reflections survive full transmission.
            vec3 transDiffuseAmbient=diffuseAmbient*diffuseAO;
            // Reuse the same AO-modulated diffuse ambient; clamp so the
            // replacement can never drive the surface negative.
            result-=amount*(transDiffuseAmbient+diffuse*ndl*frame.keyLight.w*shadow);
            result+=amount*(1.0-metallic)*(1.0-f)*albedo*transmittedLight(n,v,roughness);
            result=max(result,vec3(0.0));
        }
        vec3 toStrip=frame.stripLight.xyz-worldPosition;
        bool stripEnabled=frame.ltcCenter.w<0.5 && frame.stripLight.w>0.0 && toStrip.z>0.0;
        if(frame.ltcCenter.w>0.5) {
            float ltcDiffuse=0.0,ltcSpec=0.0;
            vec2 ltcFresnel=vec2(0.0);
            ltcEvaluateRect(n,v,worldPosition,roughness,ltcDiffuse,ltcSpec,ltcFresnel);
            vec3 ltcRadiance=frame.ltcRadiance.rgb;
            // Sample spectral variation at the emitter centre, independently of the key.
            vec3 ltcTint=vec3(1.0);
            vec3 toLight=frame.ltcCenter.xyz-worldPosition;
            if(iridescence.x>0.0 || iridescence.w>0.0) {
                vec3 incident=toLight*inversesqrt(max(dot(toLight,toLight),1e-12));
                float vHalf=sqrt(clamp(0.5+0.5*dot(v,incident),0.0,1.0));
                if(iridescence.x>0.0)
                    ltcTint=mix(ltcTint,thinFilmColor(vHalf,iridescence.y,iridescence.z),iridescence.x);
                if(iridescence.w>0.0)
                    ltcTint*=mix(vec3(1.0),discDiffractionColor(n,v,incident,uv,roughness),iridescence.w);
            }
            vec3 ltcSpecular=(f0*ltcFresnel.x+vec3(ltcFresnel.y))*ltcSpec*ltcTint;
            result+=ltcRadiance*(albedo*(1.0-amount)*(1.0-metallic)*ltcDiffuse+ltcSpecular);
        } else if(stripEnabled) {
            float distanceSquared=dot(toStrip,toStrip);
            vec3 stripDirection=toStrip*inversesqrt(max(distanceSquared,0.000001));
            float area=4.0*frame.stripSize.x*frame.stripSize.y;
            float solidAngle=area*stripDirection.z/max(distanceSquared,area);
            result+=diffuse*(1.0-amount)*frame.stripLight.w*solidAngle*max(dot(n,stripDirection),0.0);
            vec3 stripFresnel=f0+(1.0-f0)*pow(1.0-ndv,5.0);
            result+=stripFresnel*stripLightReflection(toStrip,reflect(-v,n),roughness);
        }
        vec3 debugCoat=vec3(0.0);
        if(coat.x>0.0) {
            float coatAmount=clamp(coat.x,0.0,1.0);
            vec3 coatNormal=coat.z>0.0?filmNormal(geometryNormal):geometryNormal;
            float coatNdv=max(dot(coatNormal,v),0.001);
            float coatRoughness=clamp(coat.y,0.045,1.0);
            const float coatF0=0.04;
            float coatFresnel=coatF0+(1.0-coatF0)*pow(1.0-coatNdv,5.0);
            vec3 coatReflection=reflect(-v,coatNormal);
            vec3 coatLight=vec3(0.0);
            // Key-light clearcoat lobe (same GGX model as the base layer but
            // with independent normal/roughness/F0 for layer consistency).
            float coatNdl=max(dot(coatNormal,l),0.0);
            if(frame.stripSize.z>0.5 && coatNdl>0.0) {
                vec3 coatH=h;
                float ndhc=max(dot(coatNormal,coatH),0.0);
                float vdhc=max(dot(v,coatH),0.0);
                float ac=coatRoughness*coatRoughness;
                float ac2=ac*ac;
                float den=ndhc*ndhc*(ac2-1.0)+1.0;
                float Dc=ac2/max(pi*den*den,0.00001);
                float kc=(coatRoughness+1.0)*(coatRoughness+1.0)/8.0;
                float Gc=(coatNdv/(coatNdv*(1.0-kc)+kc))*(coatNdl/(coatNdl*(1.0-kc)+kc));
                float Fc=coatF0+(1.0-coatF0)*pow(1.0-vdhc,5.0);
                float coatSpec=Dc*Gc*Fc/max(4.0*coatNdv*coatNdl,0.001);
                coatLight+=vec3(coatSpec*coatNdl*frame.keyLight.w*shadow);
            }
            if(frame.ltcCenter.w>0.5) {
                float coatDiffuse=0.0,coatSpec=0.0;
                vec2 coatTerms=vec2(0.0);
                ltcEvaluateRect(coatNormal,v,worldPosition,coatRoughness,coatDiffuse,coatSpec,coatTerms);
                coatLight+=frame.ltcRadiance.rgb*((coatF0*coatTerms.x+coatTerms.y)*coatSpec);
            } else if(stripEnabled) {
                coatLight+=coatFresnel*stripLightReflection(toStrip,coatReflection,coatRoughness);
            }
            if(frame.enabled.x>0.5) {
                vec3 coatRadiance=reflectedLight(coatReflection,coatRoughness);
                vec2 coatBrdf=texture(brdfMap,vec2(coatNdv,coatRoughness)).rg;
                float coatAO=frame.aoExt.x>0.5?specularOcclusionApprox(ambientOcclusion,coatRoughness,coatNdv):1.0;
                coatLight+=coatAO*coatRadiance*(coatF0*coatBrdf.x+coatBrdf.y)*frame.environment.x;
            }
            // Energy-conserving layering: base is attenuated by coat reflectance,
            // never recolored, and emission is added after the coat layer.
            result=result*(1.0-coatAmount*coatFresnel)+coatAmount*coatLight;
            debugCoat=coatLight*coatAmount;
        }
        result+=emission.rgb*emission.w*texture(emissiveTexture,uv).rgb;
        result=max(result,vec3(0.0));
        int debugMode=int(frame.debug.x+0.5);
        if(debugMode==1) result=n*0.5+0.5;
        else if(debugMode==2) {
            float linearDepth=-(frame.view*vec4(worldPosition,1)).z;
            result=vec3(clamp(linearDepth/(linearDepth+1.0),0.0,1.0));
        } else if(debugMode==3) result=vec3(ambientOcclusion);
        else if(debugMode==4) result=vec3(shadow);
        else if(debugMode==5) result=debugIbl;
        else if(debugMode==6) result=debugCoat;
    }
    // The shelf LOD combines all three cover panels into one UV atlas.
    if(frame.debug.x<0.5 && sparkle.z>0.5 && uv.x>=0.4766 && uv.x<=0.5253) result+=sparkleLight();
    if(outsideCoverage(eye.w)) discard;
    // Linear output: transparent blending happens in RGBA16F, before the
    // separate presentation pass applies display sRGB encoding.
    fragColor = vec4(result, alpha);
}
