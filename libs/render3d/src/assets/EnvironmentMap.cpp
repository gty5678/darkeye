#include "render3d/Lighting.h"
#include <QFile>
#include <QVector3D>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace darkeye::render3d {
namespace {
constexpr float pi=3.14159265358979323846f;
QVector3D pixel(const QImage &image,int x,int y)
{
    const auto *p=reinterpret_cast<const float *>(image.constScanLine(y))+4*x;
    return {p[0],p[1],p[2]};
}
void put(QImage &image,int x,int y,QVector3D color)
{
    auto *p=reinterpret_cast<float *>(image.scanLine(y))+4*x;
    p[0]=color.x(); p[1]=color.y(); p[2]=color.z(); p[3]=1;
}
QVector3D direction(float u,float v)
{
    const float phi=(u-0.5f)*2*pi,theta=v*pi;
    return {std::sin(theta)*std::cos(phi),std::cos(theta),std::sin(theta)*std::sin(phi)};
}
QVector3D sample(const QImage &image,const QVector3D &n)
{
    const float u=std::atan2(n.z(),n.x())/(2*pi)+0.5f;
    const float v=std::acos(std::clamp(n.y(),-1.0f,1.0f))/pi;
    const float x=u*image.width()-0.5f,y=v*image.height()-0.5f;
    const int ix=int(std::floor(x)),iy=int(std::floor(y));
    const auto texel=[&](int a,int b) { return pixel(image,(a%image.width()+image.width())%image.width(),
        std::clamp(b,0,image.height()-1)); };
    const float fx=x-std::floor(x),fy=y-std::floor(y);
    return (texel(ix,iy)*(1-fx)+texel(ix+1,iy)*fx)*(1-fy)
        +(texel(ix,iy+1)*(1-fx)+texel(ix+1,iy+1)*fx)*fy;
}
float radicalInverse(unsigned bits)
{
    bits=(bits<<16)|(bits>>16);
    bits=((bits&0x55555555u)<<1)|((bits&0xaaaaaaaau)>>1);
    bits=((bits&0x33333333u)<<2)|((bits&0xccccccccu)>>2);
    bits=((bits&0x0f0f0f0fu)<<4)|((bits&0xf0f0f0f0u)>>4);
    bits=((bits&0x00ff00ffu)<<8)|((bits&0xff00ff00u)>>8);
    return float(bits)*2.3283064365386963e-10f;
}
QVector3D localToWorld(QVector3D local,QVector3D n)
{
    const auto up=std::abs(n.y())<0.999f?QVector3D(0,1,0):QVector3D(1,0,0);
    const auto t=QVector3D::crossProduct(up,n).normalized();
    return t*local.x()+QVector3D::crossProduct(n,t)*local.y()+n*local.z();
}
QVector3D ggx(float x,float y,float roughness)
{
    const float a=roughness*roughness;
    const float cosine=std::sqrt((1-y)/(1+(a*a-1)*y));
    const float sine=std::sqrt(std::max(0.0f,1-cosine*cosine)),phi=2*pi*x;
    return {std::cos(phi)*sine,std::sin(phi)*sine,cosine};
}
QImage decode(const QString &path,QString &error)
{
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)) { error=file.errorString(); return {}; }
    if(file.size()>64*1024*1024) { error="HDR exceeds 64 MiB"; return {}; }
    const auto bytes=file.readAll();
    qsizetype cursor=0;
    const auto line=[&]() {
        const auto end=bytes.indexOf('\n',cursor);
        if(end<0) return QByteArray{};
        auto result=bytes.mid(cursor,end-cursor).trimmed(); cursor=end+1; return result;
    };
    const auto signature=line();
    if(signature!="#?RADIANCE" && signature!="#?RGBE") { error="Not a Radiance HDR file"; return {}; }
    bool format=false;
    while(cursor<bytes.size()) {
        const auto header=line();
        if(header.isEmpty()) break;
        if(header=="FORMAT=32-bit_rle_rgbe") format=true;
    }
    const auto resolution=line().simplified().split(' ');
    bool widthOk=false,heightOk=false;
    const int height=resolution.size()==4?resolution[1].toInt(&heightOk):0;
    const int width=resolution.size()==4?resolution[3].toInt(&widthOk):0;
    if(!format || !widthOk || !heightOk || resolution[0]!="-Y" || resolution[2]!="+X"
        || width<1 || height<1 || width>4096 || height>2048) {
        error="Unsupported HDR format/orientation/size (requires -Y +X, max 4096x2048)"; return {};
    }
    QImage result(width,height,QImage::Format_RGBA32FPx4);
    if(result.isNull()) { error="Cannot allocate HDR pixels"; return {}; }
    QByteArray scanline(width*4,0);
    const auto read=[&](int &value) {
        if(cursor>=bytes.size()) return false;
        value=static_cast<unsigned char>(bytes[cursor++]); return true;
    };
    for(int y=0;y<height;++y) {
        if(cursor+4>bytes.size()) { error="Truncated HDR scanline"; return {}; }
        const auto *head=reinterpret_cast<const unsigned char *>(bytes.constData()+cursor);
        const bool rle=width>=8 && head[0]==2 && head[1]==2 && !(head[2]&128);
        if(rle) {
            if((int(head[2])<<8|head[3])!=width) { error="HDR scanline width mismatch"; return {}; }
            cursor+=4;
            for(int channel=0;channel<4;++channel) {
                int x=0;
                while(x<width) {
                    int count=0,value=0;
                    if(!read(count) || !count) { error="Invalid HDR run"; return {}; }
                    const bool repeated=count>128;
                    if(repeated) count-=128;
                    if(x+count>width || (repeated && !read(value))) { error="Invalid HDR run length"; return {}; }
                    for(int i=0;i<count;++i) {
                        if(!repeated && !read(value)) { error="Truncated HDR literal"; return {}; }
                        scanline[4*x+channel]=char(value); ++x;
                    }
                }
            }
        } else {
            if(cursor+width*4>bytes.size()) { error="Truncated uncompressed HDR"; return {}; }
            std::memcpy(scanline.data(),bytes.constData()+cursor,std::size_t(width)*4); cursor+=width*4;
        }
        for(int x=0;x<width;++x) {
            const auto *p=reinterpret_cast<const unsigned char *>(scanline.constData())+4*x;
            const float scale=p[3]?std::ldexp(1.0f,int(p[3])-136):0;
            put(result,x,y,{std::min(65504.0f,p[0]*scale),std::min(65504.0f,p[1]*scale),std::min(65504.0f,p[2]*scale)});
        }
    }
    return result;
}
}
EnvironmentPreset EnvironmentPreset::legacy()
{
    return {};
}
EnvironmentPreset EnvironmentPreset::high()
{
    EnvironmentPreset preset;
    preset.name=QStringLiteral("high");
    preset.irradianceWidth=32;
    preset.irradianceHeight=16;
    preset.irradianceSamples=256;
    preset.specularWidth=256;
    preset.specularHeight=128;
    preset.specularLevels=9;
    preset.specularSamples=512;
    preset.specularMaxSamples=1024;
    preset.adaptiveSpecularSamples=true;
    preset.brdfWidth=128;
    preset.brdfHeight=128;
    preset.brdfSamples=512;
    return preset;
}
namespace {
QVector3D finiteColor(QVector3D color)
{
    const auto clean=[](float value) {
        return std::isfinite(value)?std::clamp(value,0.0f,65504.0f):0.0f;
    };
    return {clean(color.x()),clean(color.y()),clean(color.z())};
}
QVector3D sampleFiltered(const QImage &image,const QVector3D &direction,float angularRadius)
{
    if(!(angularRadius>0.0f)) return sample(image,direction);
    const float radius=std::min(angularRadius,0.5f);
    const float center=std::sqrt(std::max(0.0f,1.0f-radius*radius));
    const QVector3D sum=sample(image,direction)*2.0f
        +sample(image,localToWorld({radius,0,center},direction))
        +sample(image,localToWorld({-radius,0,center},direction))
        +sample(image,localToWorld({0,radius,center},direction))
        +sample(image,localToWorld({0,-radius,center},direction));
    return sum/6.0f;
}
QVector3D sampleFootprintFiltered(const QImage &image,const QVector3D &direction,
    float angularRadius)
{
    // Controlled downsample filter for the sharp top mip. A 5x5 grid spanning
    // the output texel footprint (spacing about one input texel for the usual
    // 4x equirect downsample) has partition-of-unity bilinear weights, so
    // constants are preserved while a single bright texel does not disappear
    // when its phase moves by half a texel. Longitude wrap is handled by
    // sample() and the sampling pattern is rotationally symmetric in the
    // tangent plane.
    const float radius=std::min(std::max(angularRadius,0.0f),0.6f);
    if(!(radius>0.0f)) return sample(image,direction);
    QVector3D sum;
    int taps=0;
    for(int y=-2;y<=2;++y) for(int x=-2;x<=2;++x) {
        const float tx=float(x)*radius*0.5f,ty=float(y)*radius*0.5f;
        const float tz=std::sqrt(std::max(0.0f,1.0f-tx*tx-ty*ty));
        sum+=sample(image,localToWorld({tx,ty,tz},direction));
        ++taps;
    }
    return sum/float(std::max(1,taps));
}
unsigned specularSampleCount(const EnvironmentPreset &preset,int level)
{
    if(level<=0) return 1;
    if(!preset.adaptiveSpecularSamples) return preset.specularSamples;
    // Narrow low-roughness mips need more integration samples; broad rough
    // lobes converge faster and use the preset base count.
    const unsigned count=level<=2?preset.specularMaxSamples
        :std::max(preset.specularSamples,preset.specularMaxSamples/2);
    return std::max(1u,count);
}
}
std::shared_ptr<const EnvironmentMap> EnvironmentMap::loadHdr(const QString &path,QString *error)
{
    return loadHdr(path,error,EnvironmentPreset::legacy());
}
std::shared_ptr<const EnvironmentMap> EnvironmentMap::loadHdr(const QString &path,QString *error,
    const EnvironmentPreset &preset)
{
    QString failure;
    auto radiance=decode(path,failure);
    if(radiance.isNull()) { if(error) *error=path+": "+failure; return {}; }
    auto result=std::make_shared<EnvironmentMap>();
    result->source=path;
    result->preset=preset.name;
    result->radiance=std::move(radiance);
    const bool legacy=preset.name==QStringLiteral("legacy");
    result->irradiance=QImage(std::max(1,preset.irradianceWidth),std::max(1,preset.irradianceHeight),
        QImage::Format_RGBA32FPx4);
    const unsigned irradianceSamples=std::max(1u,preset.irradianceSamples);
    for(int y=0;y<result->irradiance.height();++y) for(int x=0;x<result->irradiance.width();++x) {
        const auto n=direction((x+0.5f)/result->irradiance.width(),(y+0.5f)/result->irradiance.height());
        QVector3D sum;
        for(unsigned i=0;i<irradianceSamples;++i) {
            const float r=std::sqrt((i+0.5f)/irradianceSamples),phi=2*pi*radicalInverse(i);
            sum+=sample(result->radiance,localToWorld({r*std::cos(phi),r*std::sin(phi),std::sqrt(1-r*r)},n));
        }
        put(result->irradiance,x,y,finiteColor(sum/float(irradianceSamples)));
    }
    const int specularLevels=std::max(1,preset.specularLevels);
    const float inputTexelAngle=std::sqrt(2.0f*pi
        /float(std::max(1,result->radiance.width()*result->radiance.height())));
    const float filterRadius=inputTexelAngle*0.75f;
    int width=std::max(1,preset.specularWidth),height=std::max(1,preset.specularHeight);
    for(int level=0;level<specularLevels;++level) {
        QImage image(width,height,QImage::Format_RGBA32FPx4);
        const float roughness=specularLevels>1?float(level)/float(specularLevels-1):0.0f;
        const unsigned samples=specularSampleCount(preset,level);
        for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
            const auto n=direction((x+0.5f)/width,(y+0.5f)/height);
            QVector3D color;
            if(legacy) {
                QVector3D sum; float weight=0;
                for(unsigned i=0;i<(level? samples:1u);++i) {
                    const auto h=localToWorld(ggx(float(i)/samples,radicalInverse(i),roughness),n);
                    const auto l=(h*(2*QVector3D::dotProduct(n,h))-n).normalized();
                    const float ndl=std::max(0.0f,QVector3D::dotProduct(n,l));
                    sum+=sample(result->radiance,l)*ndl; weight+=ndl;
                }
                color=sum/std::max(weight,0.001f);
            } else if(level==0) {
                // The top mip stays sharp, but when it downsamples the input we
                // still filter over the output texel's input footprint instead
                // of picking one bilinear center that is phase-sensitive.
                const bool downsamples=width*height<result->radiance.width()*result->radiance.height();
                if(downsamples) {
                    const float outputHalfAngle=0.5f*std::max(2.0f*pi/float(width),
                        pi/float(height));
                    const float footprint=std::max(outputHalfAngle,inputTexelAngle*0.5f);
                    color=sampleFootprintFiltered(result->radiance,n,footprint);
                } else {
                    color=sample(result->radiance,n);
                }
            } else {
                QVector3D sum; double weight=0;
                for(unsigned i=0;i<samples;++i) {
                    const auto h=localToWorld(ggx(float(i)/float(samples),radicalInverse(i),roughness),n);
                    const auto l=(h*(2*QVector3D::dotProduct(n,h))-n);
                    if(l.lengthSquared()<1e-12f) continue;
                    const auto lightDirection=l.normalized();
                    const float ndl=std::max(0.0f,QVector3D::dotProduct(n,lightDirection));
                    if(ndl<=0.0f) continue;
                    // Lobe/input-texel aware lookup avoids skipping narrow
                    // bright peaks between discrete Monte Carlo directions.
                    const float radius=filterRadius*(0.5f+2.0f*roughness);
                    sum+=sampleFiltered(result->radiance,lightDirection,radius)*ndl;
                    weight+=ndl;
                }
                color=weight>1e-8?sum/float(weight):sample(result->radiance,n);
            }
            put(image,x,y,finiteColor(color));
        }
        result->specular.push_back(std::move(image));
        width=std::max(1,width/2); height=std::max(1,height/2);
    }
    const int brdfWidth=std::max(1,preset.brdfWidth),brdfHeight=std::max(1,preset.brdfHeight);
    const unsigned brdfSamples=std::max(1u,preset.brdfSamples);
    result->brdf=QImage(brdfWidth,brdfHeight,QImage::Format_RGBA32FPx4);
    for(int y=0;y<brdfHeight;++y) for(int x=0;x<brdfWidth;++x) {
        const float ndv=(x+0.5f)/brdfWidth,roughness=(y+0.5f)/brdfHeight;
        const QVector3D v(std::sqrt(std::max(0.0f,1-ndv*ndv)),0,ndv);
        if(legacy) {
            // Legacy contract: preserve the original single-precision BRDF
            // accumulation and output values bit-for-bit instead of the newer
            // double-accumulated/clamped path used by non-legacy presets.
            float a=0,b=0;
            for(unsigned i=0;i<brdfSamples;++i) {
                const auto h=ggx(float(i)/float(brdfSamples),radicalInverse(i),roughness);
                const float vdh=std::max(QVector3D::dotProduct(v,h),0.0f);
                const auto l=h*(2*vdh)-v;
                const float ndl=std::max(l.z(),0.0f),ndh=std::max(h.z(),0.001f);
                if(ndl<=0) continue;
                const float k=roughness*roughness/2;
                const float g=(ndv/(ndv*(1-k)+k))*(ndl/(ndl*(1-k)+k));
                const float visibility=g*vdh/(ndh*ndv),f=std::pow(1-vdh,5.0f);
                a+=(1-f)*visibility; b+=f*visibility;
            }
            put(result->brdf,x,y,{a/float(brdfSamples),b/float(brdfSamples),0});
            continue;
        }
        double a=0,b=0;
        for(unsigned i=0;i<brdfSamples;++i) {
            const auto h=ggx(float(i)/float(brdfSamples),radicalInverse(i),roughness);
            const float vdh=std::max(QVector3D::dotProduct(v,h),0.0f);
            const auto l=h*(2*vdh)-v;
            const float ndl=std::max(l.z(),0.0f),ndh=std::max(h.z(),0.001f);
            if(ndl<=0) continue;
            const float k=roughness*roughness/2;
            const float g=(ndv/(ndv*(1-k)+k))*(ndl/(ndl*(1-k)+k));
            const float visibility=g*vdh/(ndh*ndv),f=std::pow(1-vdh,5.0f);
            a+=(1-f)*visibility; b+=f*visibility;
        }
        const float scale=float(a/brdfSamples),bias=float(b/brdfSamples);
        put(result->brdf,x,y,{std::isfinite(scale)?std::clamp(scale,0.0f,1.0f):0.0f,
            std::isfinite(bias)?std::clamp(bias,0.0f,1.0f):0.0f,0});
    }
    if(error) error->clear();
    return result;
}
} // namespace darkeye::render3d

bool darkeye::render3d::ReflectionProbe::valid() const
{
    if(id.isEmpty() || !map || map->specular.empty()
       || !std::isfinite(blendDistance) || blendDistance<=0) return false;
    for(int i=0;i<3;++i)
        if(!std::isfinite(upper[i]-lower[i]) || !(lower[i]<center[i] && center[i]<upper[i]))
            return false;
    int width=map->specular.front().width();
    if(width<2 || width>1024 || (width & (width-1))) return false;
    for(const auto &image:map->specular) {
        if(!width || image.size()!=QSize(width,std::max(1,width/2))
           || (image.format()!=QImage::Format_RGBA32FPx4 && image.format()!=QImage::Format_RGBA16FPx4))
            return false;
        width/=2;
    }
    return width==0;
}
