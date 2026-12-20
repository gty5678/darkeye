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
layout(std140, binding = 0) uniform Object {
    mat4 mvp;
    mat4 model;
    mat4 normalMatrix;
    vec4 baseColor;
    vec4 eye;
    vec4 material;
    vec4 flags;
    vec4 surface; // normal scale, AO strength, normal texture present, tangent present
    vec4 emission; // linear RGB factor, strength
    vec4 transmission; // factor, IOR, model-space thickness, inverse attenuation distance
    vec4 attenuation; // linear absorption color, base-color anisotropy tap limit
    vec4 sparkle; // time, seed, enabled, base color tile aspect
    vec4 coat; // clearcoat strength, roughness, wrinkle height, diffuse fill
};
layout(binding = 1) uniform sampler2D colorTexture;
layout(binding = 2) uniform sampler2D metallicRoughnessTexture;
layout(binding = 3) uniform sampler2D irradianceMap;
layout(binding = 4) uniform sampler2D specularMap;
layout(binding = 5) uniform sampler2D brdfMap;
layout(binding = 6) uniform sampler2D shadowMap;
layout(binding = 8) uniform sampler2D aoMap;
layout(binding = 10) uniform sampler2D normalTexture;
layout(binding = 11) uniform sampler2D occlusionTexture;
layout(binding = 12) uniform sampler2D emissiveTexture;
layout(binding = 13) uniform sampler2D opaqueScene;
layout(binding = 14) uniform sampler2D transmissionTexture;
layout(binding = 15) uniform sampler2D thicknessTexture;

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

float shadowVisibility(vec3 n,vec3 l)
{
    if(frame.enabled.w<0.5) return 1.0;
    vec4 clip=frame.lightViewProjection*vec4(worldPosition,1);
    vec3 p=clip.xyz/clip.w;
    vec2 coord=p.xy*0.5+0.5;
    if(frame.viewport.w>0.5) coord.y=1.0-coord.y;
    float depth=frame.environment.w>0.5?p.z:p.z*0.5+0.5;
    if(depth<=0.0 || depth>=1.0 || any(lessThan(coord,vec2(0))) || any(greaterThan(coord,vec2(1)))) return 1.0;
    // One receiver-side bias scaled by light-space texel depth footprint;
    // legacy rollback keeps the old constant write+receiver bias pair.
    float bias=frame.debug.w>0.5?max(0.00012,0.00065*(1.0-max(dot(n,l),0.0)))
        :max(0.00004,frame.debug.z*(1.25+2.0*(1.0-max(dot(n,l),0.0))));
    vec2 texel=1.0/vec2(textureSize(shadowMap,0));
    float visible=0.0;
    for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x)
        visible+=depth-bias<=texture(shadowMap,coord+vec2(x,y)*texel).r?1.0:0.0;
    return visible/9.0;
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
        vec3 h = normalize(v + l);
        vec4 mr = texture(metallicRoughnessTexture, uv);
        float metallic = clamp(material.x * mr.b, 0.0, 1.0);
        float roughness = clamp(material.y * mr.g, 0.045, 1.0);
        float ndl = max(dot(n,l),0.0), ndv = max(dot(n,v),0.001);
        float ndh = max(dot(n,h),0.0), vdh = max(dot(v,h),0.0);
        float a = roughness * roughness;
        float a2 = a * a;
        float denom = ndh * ndh * (a2 - 1.0) + 1.0;
        float distribution = a2 / max(pi * denom * denom, 0.00001);
        float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
        float geometry = (ndv / (ndv * (1.0 - k) + k))
            * (ndl / (ndl * (1.0 - k) + k));
        float dielectricF0=transmission.y==0.0?1.0:pow((transmission.y-1.0)/(transmission.y+1.0),2.0);
        vec3 f0 = mix(vec3(dielectricF0), albedo, metallic);
        vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - vdh, 5.0);
        vec3 specular = distribution * geometry * fresnel / max(4.0 * ndv * ndl, 0.001);
        vec3 diffuse = (1.0 - fresnel) * (1.0 - metallic) * albedo / pi;
        vec3 debugIbl=vec3(0.0),debugCoat=vec3(0.0);
        float ambientOcclusion=1.0;
        float transmissionAmount=clamp(transmission.x*texture(transmissionTexture,uv).r,0.0,1.0);
        vec3 ambient=albedo*0.22;
        if(frame.enabled.x>0.5) {
            vec3 f=f0+(max(vec3(1.0-roughness),f0)-f0)*pow(1.0-ndv,5.0);
            vec3 indirectDiffuse=texture(irradianceMap,environmentUv(n)).rgb*albedo;
            vec3 reflection=reflect(-v,n);
            vec3 filtered=textureLod(specularMap,environmentUv(reflection),roughness*frame.environment.z).rgb;
            vec2 brdf=texture(brdfMap,vec2(ndv,roughness)).rg;
            vec3 indirect=((1.0-f)*(1.0-metallic)*indirectDiffuse+filtered*(f*brdf.x+brdf.y))*frame.environment.x;
            ambient=indirect;
            debugIbl=indirect;
        }
        ambient*=mix(1.0,texture(occlusionTexture,uv).r,surface.y);
        if(frame.enabled.z>0.5) {
            vec4 clip=frame.projection*frame.view*vec4(worldPosition,1);
            vec2 coord=textureUv(vec2(clip.x/clip.w*0.5+0.5,0.5-clip.y/clip.w*0.5));
            // Transmissive surfaces are excluded from the auxiliary depth/AO
            // pass, so the bilateral path gives them neutral AO instead of
            // sampling the opaque background's packed AO.
            if(transmissionAmount>0.0 && frame.debug.y>0.5) ambientOcclusion=1.0;
            else ambientOcclusion=sampleAmbientOcclusion(coord);
            ambient*=ambientOcclusion;
        }
        result = ambient + (diffuse + specular) * ndl * frame.keyLight.w * shadowVisibility(geometryNormal,l)
            + emission.rgb*emission.w*texture(emissiveTexture,uv).rgb;
        float amount=transmissionAmount;
        // Approximate diffuse bounce from adjacent pale surfaces. Fade it
        // out on key-lit faces and keep the specular response unchanged.
        float shade=1.0-ndl;
        result+=diffuse*(1.0-amount)*frame.keyLight.w*coat.w*shade*shade;
        if(amount>0.0) {
            vec3 f=f0+(1.0-f0)*pow(1.0-ndv,5.0);
            // Only the diffuse portion is replaced; surface reflections survive full transmission.
            vec3 diffuseAmbient=albedo*0.22;
            if(frame.enabled.x>0.5) {
                vec3 fi=f0+(max(vec3(1.0-roughness),f0)-f0)*pow(1.0-ndv,5.0);
                diffuseAmbient=(1.0-fi)*(1.0-metallic)*texture(irradianceMap,environmentUv(n)).rgb*albedo*frame.environment.x;
            }
            diffuseAmbient*=mix(1.0,texture(occlusionTexture,uv).r,surface.y);
            if(frame.enabled.z>0.5) diffuseAmbient*=ambientOcclusion;
            result-=amount*(diffuseAmbient+diffuse*ndl*frame.keyLight.w*shadowVisibility(geometryNormal,l));
            result+=amount*(1.0-metallic)*(1.0-f)*albedo*transmittedLight(n,v,roughness);
        }
        vec3 toStrip=frame.stripLight.xyz-worldPosition;
        bool stripEnabled=frame.stripLight.w>0.0 && toStrip.z>0.0;
        if(stripEnabled) {
            float distanceSquared=dot(toStrip,toStrip);
            vec3 stripDirection=toStrip*inversesqrt(max(distanceSquared,0.000001));
            float area=4.0*frame.stripSize.x*frame.stripSize.y;
            float solidAngle=area*stripDirection.z/max(distanceSquared,area);
            result+=diffuse*(1.0-amount)*frame.stripLight.w*solidAngle*max(dot(n,stripDirection),0.0);
            vec3 stripFresnel=f0+(1.0-f0)*pow(1.0-ndv,5.0);
            result+=stripFresnel*stripLightReflection(toStrip,reflect(-v,n),roughness);
        }
        if(coat.x>0.0) {
            vec3 coatNormal=coat.z>0.0?filmNormal(geometryNormal):geometryNormal;
            float coatNdv=max(dot(geometryNormal,v),0.001);
            float coatRoughness=clamp(coat.y,0.045,1.0);
            const float coatF0=0.04;
            float coatFresnel=coatF0+(1.0-coatF0)*pow(1.0-coatNdv,5.0);
            vec3 coatReflection=reflect(-v,coatNormal);
            vec3 coatLight=vec3(0.0);
            if(stripEnabled)
                coatLight+=coatFresnel*stripLightReflection(toStrip,coatReflection,coatRoughness);
            if(frame.enabled.x>0.5) {
                vec3 coatRadiance=textureLod(specularMap,environmentUv(coatReflection),coatRoughness*frame.environment.z).rgb;
                vec2 coatBrdf=texture(brdfMap,vec2(coatNdv,coatRoughness)).rg;
                coatLight+=coatRadiance*(coatF0*coatBrdf.x+coatBrdf.y)*frame.environment.x;
            }
            result=mix(result,result*(1.0-coatFresnel)+coatLight,coat.x);
            debugCoat=coatLight*coat.x;
        }
        int debugMode=int(frame.debug.x+0.5);
        if(debugMode==1) result=n*0.5+0.5;
        else if(debugMode==2) {
            float linearDepth=-(frame.view*vec4(worldPosition,1)).z;
            result=vec3(clamp(linearDepth/(linearDepth+1.0),0.0,1.0));
        } else if(debugMode==3) result=vec3(ambientOcclusion);
        else if(debugMode==4) result=vec3(shadowVisibility(geometryNormal,l));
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
