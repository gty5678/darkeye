// Offline generator for DarkEye's GGX Linearly Transformed Cosines (LTC) LUT.
// Self-contained implementation of the fit described in:
//   Heitz et al., "Real-Time Polygonal-Light Shading with Linearly Transformed
//   Cosines", ACM TOG 35(4), SIGGRAPH 2016.
// The output (libs/render3d/src/renderer/LtcLut.h) is generated from this tool;
// no third-party LUT data is copied. Build: c++ -O3 -std=c++17 ltc_fit.cpp -o ltc_fit
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>

static const int N = 64;
static const int Nsample = 32;
static const float MIN_ALPHA = 0.00001f;
static const float PI = 3.14159265358979323846f;

struct V3 { float x=0,y=0,z=0; };
static V3 operator+(V3 a,V3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
static V3 operator-(V3 a,V3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
static V3 operator*(V3 a,float s){return {a.x*s,a.y*s,a.z*s};}
static float dot(V3 a,V3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static V3 cross(V3 a,V3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static float length(V3 a){return std::sqrt(dot(a,a));}
static V3 normalize(V3 a){float l=length(a);return l>0? a*(1.0f/l):V3{0,0,0};}

struct M3 { float m[3][3]{}; }; // m[row][col]
static V3 mul(const M3 &a, V3 v){return {a.m[0][0]*v.x+a.m[0][1]*v.y+a.m[0][2]*v.z,
    a.m[1][0]*v.x+a.m[1][1]*v.y+a.m[1][2]*v.z,a.m[2][0]*v.x+a.m[2][1]*v.y+a.m[2][2]*v.z};}
static M3 mul(const M3 &a, const M3 &b){M3 r;for(int i=0;i<3;++i)for(int j=0;j<3;++j){float s=0;for(int k=0;k<3;++k)s+=a.m[i][k]*b.m[k][j];r.m[i][j]=s;}return r;}
static float det(const M3 &a){return a.m[0][0]*(a.m[1][1]*a.m[2][2]-a.m[1][2]*a.m[2][1])
    -a.m[0][1]*(a.m[1][0]*a.m[2][2]-a.m[1][2]*a.m[2][0])+a.m[0][2]*(a.m[1][0]*a.m[2][1]-a.m[1][1]*a.m[2][0]);}
static M3 inverse(const M3 &a){M3 r;float d=det(a);if(std::abs(d)<1e-20f)d=1e-20f;
    r.m[0][0]=(a.m[1][1]*a.m[2][2]-a.m[1][2]*a.m[2][1])/d;
    r.m[0][1]=(a.m[0][2]*a.m[2][1]-a.m[0][1]*a.m[2][2])/d;
    r.m[0][2]=(a.m[0][1]*a.m[1][2]-a.m[0][2]*a.m[1][1])/d;
    r.m[1][0]=(a.m[1][2]*a.m[2][0]-a.m[1][0]*a.m[2][2])/d;
    r.m[1][1]=(a.m[0][0]*a.m[2][2]-a.m[0][2]*a.m[2][0])/d;
    r.m[1][2]=(a.m[0][2]*a.m[1][0]-a.m[0][0]*a.m[1][2])/d;
    r.m[2][0]=(a.m[1][0]*a.m[2][1]-a.m[1][1]*a.m[2][0])/d;
    r.m[2][1]=(a.m[0][1]*a.m[2][0]-a.m[0][0]*a.m[2][1])/d;
    r.m[2][2]=(a.m[0][0]*a.m[1][1]-a.m[0][1]*a.m[1][0])/d;
    return r;}

struct LTC {
    float magnitude=1, fresnel=1;
    float m11=1, m22=1, m13=0;
    V3 X{1,0,0}, Y{0,1,0}, Z{0,0,1};
    M3 M, invM; float detM=1;
    void update(){
        M3 R; // columns X,Y,Z
        R.m[0][0]=X.x;R.m[0][1]=Y.x;R.m[0][2]=Z.x;
        R.m[1][0]=X.y;R.m[1][1]=Y.y;R.m[1][2]=Z.y;
        R.m[2][0]=X.z;R.m[2][1]=Y.z;R.m[2][2]=Z.z;
        M3 L; L.m[0][0]=m11;L.m[0][2]=m13;L.m[1][1]=m22;L.m[2][2]=1;
        M=mul(R,L); invM=inverse(M); detM=std::abs(det(M));
    }
    float eval(V3 L) const {
        V3 Lorig=normalize(mul(invM,L));
        V3 Lp=mul(M,Lorig);
        float l=length(Lp);
        float jac=detM/(l*l*l);
        float D=std::max(0.0f,Lorig.z)/PI;
        return magnitude*D/std::max(jac,1e-20f);
    }
    V3 sample(float U1,float U2) const {
        float theta=std::acos(std::sqrt(std::max(0.0f,std::min(1.0f,U1))));
        float phi=2*PI*U2;
        V3 d{std::sin(theta)*std::cos(phi),std::sin(theta)*std::sin(phi),std::cos(theta)}; return normalize(mul(M,d));
    }
};

static float lambdaGGX(float alpha,float cosTheta){
    if(cosTheta>=1.0f) return 0.0f;
    if(cosTheta<=0.0f) return 1e9f;
    float tanTheta=std::sqrt(std::max(0.0f,1.0f-cosTheta*cosTheta))/cosTheta;
    float a=1.0f/alpha/std::max(tanTheta,1e-20f);
    return 0.5f*(-1.0f+std::sqrt(1.0f+1.0f/(a*a)));
}
static float brdfEval(V3 V,V3 L,float alpha,float &pdf){
    if(V.z<=0.0f){pdf=0;return 0;}
    float LambdaV=lambdaGGX(alpha,V.z);
    float G2;
    if(L.z<=0.0f) G2=0;
    else {float LambdaL=lambdaGGX(alpha,L.z);G2=1.0f/(1.0f+LambdaV+LambdaL);}
    V3 H=normalize(V+L);
    float slopex=H.x/std::max(H.z,1e-20f), slopey=H.y/std::max(H.z,1e-20f);
    float D=1.0f/(1.0f+(slopex*slopex+slopey*slopey)/(alpha*alpha));
    D=D*D;
    D=D/(PI*alpha*alpha*H.z*H.z*H.z*H.z);
    pdf=std::abs(D*H.z/4.0f/std::max(dot(V,H),1e-20f));
    return D*G2/4.0f/std::max(V.z,1e-20f);
}
static V3 brdfSample(V3 V,float alpha,float U1,float U2){
    float phi=2*PI*U1;
    // GGX half-vector sampling: tan(theta) = alpha * sqrt(u/(1-u)), with u
    // clamped (not the ratio) so the upper tail stays finite.
    const float u=std::min(0.999999f,std::max(U2,1e-6f));
    float r=alpha*std::sqrt(u/(1.0f-u));
    V3 Nn=normalize({r*std::cos(phi),r*std::sin(phi),1.0f});
    return normalize(V*(-1.0f)+Nn*(2.0f*dot(Nn,V)));
}
static void computeAvgTerms(V3 V,float alpha,float &norm,float &fresnel,V3 &avgDir){
    norm=0;fresnel=0;avgDir={0,0,0};
    for(int j=0;j<Nsample;++j)for(int i=0;i<Nsample;++i){
        float U1=(i+0.5f)/Nsample,U2=(j+0.5f)/Nsample;
        V3 L=brdfSample(V,alpha,U1,U2);
        float pdf; float eval=brdfEval(V,L,alpha,pdf);
        if(pdf>0){
            float w=eval/pdf;
            V3 H=normalize(V+L);
            norm+=w;
            fresnel+=w*std::pow(1.0f-std::max(dot(V,H),0.0f),5.0f);
            avgDir=avgDir+L*w;
        }
    }
    norm/=Nsample*Nsample; fresnel/=Nsample*Nsample;
    avgDir.y=0; avgDir=normalize(avgDir);
}
static float computeError(const LTC &ltc,V3 V,float alpha){
    double error=0;
    for(int j=0;j<Nsample;++j)for(int i=0;i<Nsample;++i){
        float U1=(i+0.5f)/Nsample,U2=(j+0.5f)/Nsample;
        {
            V3 L=ltc.sample(U1,U2);
            float pdf_brdf; float eval_brdf=brdfEval(V,L,alpha,pdf_brdf);
            float eval_ltc=ltc.eval(L);
            float pdf_ltc=eval_ltc/std::max(ltc.magnitude,1e-20f);
            double e=std::abs(eval_brdf-eval_ltc); e=e*e*e;
            error+=e/std::max(pdf_ltc+pdf_brdf,1e-20f);
        }
        {
            V3 L=brdfSample(V,alpha,U1,U2);
            float pdf_brdf; float eval_brdf=brdfEval(V,L,alpha,pdf_brdf);
            float eval_ltc=ltc.eval(L);
            float pdf_ltc=eval_ltc/std::max(ltc.magnitude,1e-20f);
            double e=std::abs(eval_brdf-eval_ltc); e=e*e*e;
            error+=e/std::max(pdf_ltc+pdf_brdf,1e-20f);
        }
    }
    return float(error/double(Nsample*Nsample));
}
struct FitLTC {
    LTC &ltc; V3 V; float alpha; bool isotropic;
    void update(const float *p){
        float m11=std::max(p[0],1e-7f),m22=std::max(p[1],1e-7f),m13=p[2];
        if(isotropic){ltc.m11=m11;ltc.m22=m11;ltc.m13=0;}
        else {ltc.m11=m11;ltc.m22=m22;ltc.m13=m13;}
        ltc.update();
    }
    float operator()(const float *p){update(p);return computeError(ltc,V,alpha);}
};
template<int DIM,typename F>
static float nelderMead(float *pmin,const float *start,float delta,float tolerance,int maxIters,F fn){
    const float reflect=1,expand=2,contract=0.5f,shrink=0.5f;
    const int NB=DIM+1;
    float s[NB][DIM],f[NB];
    for(int i=0;i<DIM;++i)s[0][i]=start[i];
    for(int i=1;i<NB;++i){for(int d=0;d<DIM;++d)s[i][d]=start[d];s[i][i-1]+=delta;}
    for(int i=0;i<NB;++i)f[i]=fn(s[i]);
    int lo=0,hi=0,nh=0;
    for(int it=0;it<maxIters;++it){
        lo=hi=nh=0;
        for(int i=1;i<NB;++i){
            if(f[i]<f[lo])lo=i;
            if(f[i]>f[hi]){nh=hi;hi=i;} else if(f[i]>f[nh])nh=i;
        }
        float a=std::abs(f[lo]),b=std::abs(f[hi]);
        if(2.0f*std::abs(a-b)<(a+b)*tolerance)break;
        float o[DIM]={0};
        for(int i=0;i<NB;++i){if(i==hi)continue;for(int d=0;d<DIM;++d)o[d]+=s[i][d];}
        for(int d=0;d<DIM;++d)o[d]/=DIM;
        float r[DIM];for(int d=0;d<DIM;++d)r[d]=o[d]+reflect*(o[d]-s[hi][d]);
        float fr=fn(r);
        if(fr<f[nh]){
            if(fr<f[lo]){
                float e[DIM];for(int d=0;d<DIM;++d)e[d]=o[d]+expand*(o[d]-s[hi][d]);
                float fe=fn(e);
                if(fe<fr){for(int d=0;d<DIM;++d)s[hi][d]=e[d];f[hi]=fe;continue;}
            }
            for(int d=0;d<DIM;++d)s[hi][d]=r[d];f[hi]=fr;continue;
        }
        float c[DIM];for(int d=0;d<DIM;++d)c[d]=o[d]-contract*(o[d]-s[hi][d]);
        float fc=fn(c);
        if(fc<f[hi]){for(int d=0;d<DIM;++d)s[hi][d]=c[d];f[hi]=fc;continue;}
        for(int k=0;k<NB;++k){
            if(k==lo)continue;
            for(int d=0;d<DIM;++d)s[k][d]=s[lo][d]+shrink*(s[k][d]-s[lo][d]);
            f[k]=fn(s[k]);
        }
    }
    for(int d=0;d<DIM;++d)pmin[d]=s[lo][d];
    return f[lo];
}
int main(int argc,char **argv){
    const std::string outPath=argc>1?argv[1]:"LtcLut.h";
    static float tab[N*N][4]; // per cell: t1.x,t1.y,t1.z,t1.w
    static float tab2[N*N][4]; // per cell: x=fresnelScale, y=fresnelBias, z=magnitude, w=fresnelAvg
    LTC ltc;
    float previousRowM11=1.0f;
    for(int a=N-1;a>=0;--a){
        for(int t=0;t<=N-1;++t){
            float x=t/float(N-1);
            float ct=1.0f-x*x;
            float theta=std::min<float>(1.5707963f,std::acos(ct));
            V3 V={std::sin(theta),0,std::cos(theta)};
            float roughness=a/float(N-1);
            float alpha=std::max(roughness*roughness,MIN_ALPHA);
            V3 avgDir;
            computeAvgTerms(V,alpha,ltc.magnitude,ltc.fresnel,avgDir);
            bool isotropic;
            if(t==0){
                ltc.X={1,0,0};ltc.Y={0,1,0};ltc.Z={0,0,1};
                if(a==N-1){ltc.m11=1;ltc.m22=1;}
                else {ltc.m11=previousRowM11;ltc.m22=previousRowM11;}
                ltc.m13=0;ltc.update();isotropic=true;
            } else {
                V3 L=avgDir;
                V3 T1={L.z,0,-L.x}; V3 T2={0,1,0};
                ltc.X=T1;ltc.Y=T2;ltc.Z=L;
                ltc.update();isotropic=false;
            }
            float start[3]={ltc.m11,ltc.m22,ltc.m13},result[3];
            FitLTC fitter{ltc,V,alpha,isotropic};
            nelderMead<3>(result,start,0.05f,1e-5f,100,fitter);
            fitter.update(result);
            M3 M=ltc.M;
            M.m[0][1]=0;M.m[1][0]=0;M.m[2][1]=0;M.m[1][2]=0;
            M3 invM=inverse(M);
            invM=inverse(M);
            float mid=invM.m[1][1];
            if(std::abs(mid)<1e-12f) mid=1e-12f;
            for(int i=0;i<3;++i)for(int j=0;j<3;++j)invM.m[i][j]/=mid;
            int idx=a+t*N;
            // Shader builds mat3(vec3(x,0,y), vec3(0,1,0), vec3(z,0,w)):
            // x=m00, y=m20, z=m02, w=m22.
            tab[idx][0]=invM.m[0][0]; tab[idx][1]=invM.m[2][0];
            tab[idx][2]=invM.m[0][2]; tab[idx][3]=invM.m[2][2];
            float mag=ltc.magnitude, fres=ltc.fresnel;
            tab2[idx][0]=mag*(1.0f-fres);
            tab2[idx][1]=mag*fres;
            tab2[idx][2]=mag;
            tab2[idx][3]=fres;
            if(t==0) previousRowM11=ltc.m11;
        }
        std::fprintf(stderr,"row %d/%d done\n",a,N-1);
    }
    std::ofstream f(outPath);
    f<<std::fixed<<std::setprecision(8);
    f<<"// Generated by tools/ltc_fit/ltc_fit.cpp (GGX LTC fit, 64x64, Heitz et al. 2016).\n";
    f<<"// Index = roughnessIndex + thetaIndex*64, thetaIndex from sqrt(1-cos(theta)).\n";
    f<<"#pragma once\nnamespace darkeye::render3d {\n";
    f<<"struct LtcLutEntry { float m00,m20,m02,m22; float fresnelScale,fresnelBias,magnitude,fresnelAvg; };\n";
    f<<"inline constexpr LtcLutEntry ltcLut[64*64] = {\n";
    for(int i=0;i<N*N;++i){
        f<<"{"<<tab[i][0]<<","<<tab[i][1]<<","<<tab[i][2]<<","<<tab[i][3]<<","
         <<tab2[i][0]<<","<<tab2[i][1]<<","<<tab2[i][2]<<","<<tab2[i][3]<<"}";
        if(i<N*N-1)f<<",\n";
    }
    f<<"\n};\n}\n";
    return 0;
}
