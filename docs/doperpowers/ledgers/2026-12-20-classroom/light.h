#pragma once
// NovaZeeke, Japanese Classroom, CC BY 3.0, Mitsuba version by
// Benedikt Bitterli. Modified geometry and material substitutions:
// 01fd2283d:perf/c11/library/classroom/{LICENSE.txt,scene.py}.
// Private CPU analytical control, not native sample/half arithmetic.
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numbers>
#include <sstream>
#include <string>

namespace room {
struct Light {
    V base{},edit{}; // pre-exposed premultiplied RGB, before AgX
    double alpha=0,target=0,gain=0;
    void add(const Light& b,double w){
        base=base+b.base*w;edit=edit+b.edit*w;
        alpha+=b.alpha*w;target+=b.target*w;gain+=b.gain*w;
    }
};

struct LightBill {
    long calls=0,sky=0,metal=0,lit=0,eraser=0,eraserLit=0;
    long pixels=0,updates=0,changedBytes=0,byteDisagreement=0;
    double mass=0,maxHitError=0,maxSceneError=0,maxFilmError=0;
    LightBill& operator+=(const LightBill& b){
        calls+=b.calls;sky+=b.sky;metal+=b.metal;lit+=b.lit;
        eraser+=b.eraser;eraserLit+=b.eraserLit;
        pixels+=b.pixels;updates+=b.updates;changedBytes+=b.changedBytes;
        byteDisagreement+=b.byteDisagreement;mass+=b.mass;
        maxHitError=std::max(maxHitError,b.maxHitError);
        maxSceneError=std::max(maxSceneError,b.maxSceneError);
        maxFilmError=std::max(maxFilmError,b.maxFilmError);
        return *this;
    }
    void print(const char* name)const{
        std::cout<<"light "<<name<<" calls="<<calls<<" sky="<<sky<<" baseShades="<<calls-sky
                 <<" direct="<<lit<<" metal="<<metal<<" editControlShades="<<eraser
                 <<" editDirect="<<eraserLit<<" reusableHits="<<calls-sky-eraser
                 <<" verifiedPixels="<<pixels<<" targetMass="<<mass<<" updates="<<updates
                 <<" responseBytes="<<2*sizeof(double)*updates<<" changedPixels8="<<changedBytes
                 <<" mismatch8="<<byteDisagreement<<" maxHitError="<<maxHitError
                 <<" maxSceneError="<<maxSceneError<<" maxFilmError="<<maxFilmError<<'\n';
    }
};

namespace lighting {
inline V f32(V v){return {float(v.x),float(v.y),float(v.z)};}
constexpr V one{1,1,1},coral{1,.065f,.025f};
constexpr double pi=std::numbers::pi;
struct Rig {
    V sun{},energy{},env{};
    Rig(){
        // Light points down local -Z. Use +Z for direction TO the source.
        // EV100=0. Match the two narrows at snapshot and uniform upload.
        constexpr double x=.23,y=-.48;
        double w=std::sqrt(1-x*x-y*y);
        V z{2*y*w,-2*x*w,1-2*(x*x+y*y)};
        sun=f32(normalize(f32(normalize(z))));
        energy=f32(V{1,.92f,.79f}*(double(2.6f)/1.2));
        env=f32(f32(V{.70,.84,1}*.52)/1.2);
    }
};
inline const Rig& rig(){static const Rig r;return r;}

// Independent full shade for either base colour, following
// shaders/tier1/tier1_geometry.slang. No shadow, bounce or texture.
inline V shade(V color,V n,V v,bool metallic){
    const auto& r=rig();
    double metal=metallic?.8f:0.f,rough=metallic?.32f:.68f;
    V f0=one*(.04*(1-metal))+color*metal,diff=color*(1-metal);
    V L=r.env*(diff*(one-f0)+f0);
    double nl=dot(n,r.sun);
    if(nl<=0)return L;
    double nv=std::max(dot(n,v),1e-4);
    V h=normalize(v+r.sun);
    double nh=std::clamp(dot(n,h),0.,1.),vh=std::clamp(dot(v,h),0.,1.);
    double a=std::max(.002,rough*rough),a2=a*a,d=nh*nh*(a2-1)+1;
    double D=a2/(pi*d*d);
    double smith=.5/std::max(1e-7,nl*std::sqrt(nv*nv*(1-a2)+a2)+nv*std::sqrt(nl*nl*(1-a2)+a2));
    V F=f0+(one-f0)*std::pow(1-vh,5);
    return L+((one-F)*diff/pi+F*(D*smith))*r.energy*nl;
}

// Base colour changes on the dielectric eraser leave the entire GGX
// term unchanged. The only varying per-hit coefficient beyond coverage
// is nl times the Schlick diffuse factor. Compute it without a second
// GGX evaluation; in a fused pass nl and vh are already available.
inline double gain(V n,V v){
    V l=rig().sun;
    double nl=dot(n,l);
    if(nl<=0)return 0;
    double t=1-std::clamp(dot(v,normalize(v+l)),0.,1.);
    return nl*(1-t*t*t*t*t)/pi;
}

struct Matrix {
    V x,y,z;
    V apply(V p)const{return {dot(x,p),dot(y,p),dot(z,p)};}
    V inverse(V p)const{
        return (cross(y,z)*p.x+cross(z,x)*p.y+cross(x,y)*p.z)/dot(x,cross(y,z));
    }
};
template<class F> inline V each(V v,F f){return {f(v.x),f(v.y),f(v.z)};}

// Same view as master-1080p. Read repository coefficients and table;
// preserve the adjacent colour/NOTICE.md when staging the inputs.
struct AgX {
    Matrix rec2020{},inset{},outset{};
    std::array<double,4096> contrast{};
    AgX(){
        const std::string dir="cpp/render/frame/colour/";
        std::ifstream config(dir+"agx.ocio"),lut(dir+"agx_contrast.spi1d");
        std::string line;
        for(auto* matrix:{&rec2020,&inset,&outset}){
            while(std::getline(config,line)&&line.find("matrix: [")==std::string::npos){}
            check(bool(config),"missing AgX matrix");
            std::string rows=line.substr(line.find('[')+1);
            for(int k=0;k<2;++k){std::getline(config,line);rows+=" "+line;}
            std::replace(rows.begin(),rows.end(),',',' ');
            std::istringstream values(rows);
            for(V* row:{&matrix->x,&matrix->y,&matrix->z}){
                double offset;
                check(bool(values>>row->x>>row->y>>row->z>>offset)&&offset==0,"AgX row");
            }
        }
        while(std::getline(lut,line)&&line!="{"){}
        for(double& value:contrast)check(bool(lut>>value),"missing AgX contrast table");
    }
    V apply(V scene)const{
        auto positive=[](double a){return std::max(a,0.);};
        V u=inset.apply(each(rec2020.apply(scene),positive));
        V t=each(u,[&](double a){
            double x=4095*std::clamp((std::log2(std::max(a,1e-10))+12.47393)/16.499999,0.,1.);
            int i=std::min(int(x),4094);
            return contrast[i]+(contrast[i+1]-contrast[i])*(x-i);
        });
        return rec2020.inverse(each(outset.inverse(t),[&](double a){return std::pow(positive(a),2.2);}));
    }
};
inline bool differs(V x,V y){
    auto q=[](double a){return int(std::floor(a+.5));};
    return q(x.x)!=q(y.x)||q(x.y)!=q(y.y)||q(x.z)!=q(y.z);
}
} // namespace lighting

inline V display(V rgb,double alpha=1){
    check(std::isfinite(dot2(rgb))&&alpha>=-1e-8&&alpha<=1+1e-8,"invalid integrated light");
    static const lighting::AgX view;
    static const V sky=lighting::each(V{.64f,.78f,1},[](double a){
        return a<=.04045?a/12.92:std::pow((a+.055)/1.055,2.4);
    });
    alpha=std::clamp(alpha,0.,1.);
    V linear=sky*(1-alpha);
    if(alpha>0)linear=linear+view.apply(rgb/alpha)*alpha;
    return lighting::each(linear,[](double a){
        a=std::clamp(a,0.,1.);
        return 255*(a<=.0031308?12.92*a:1.055*std::pow(a,1/2.4)-.055);
    });
}

inline V relit(const World& world,const Light& value){
    if(!value.target)return value.base;
    V before=lighting::f32(world.meshes.at(world.target).color);
    const auto& rig=lighting::rig();
    return value.base+(lighting::coral-before)*(rig.env*value.target+rig.energy*value.gain)*.96;
}

inline Light radiance(const World& world,const Camera&,int face,V ray,LightBill& bill){
    ++bill.calls;
    if(face==-1){++bill.sky;return {};}
    const auto& t=world.triangles.at(face);
    const auto& mesh=world.meshes.at(t.mesh);
    bool metal=mesh.material=="ChairStainlessBSDF"||mesh.material=="ChairFrameBSDF"||
               mesh.material=="WindowFrameBSDF";
    // mesh_cache.cpp: no imported normals. Unit face normal from the
    // double positions, narrowed on upload, then normalized and flipped.
    V raw=cross(t.b-t.a,t.c-t.a);
    check(dot2(raw)>0,"degenerate winning face");
    V n=normalize(lighting::f32(normalize(raw)));
    if(dot(raw,ray)>0)n=n*(-1);
    V v=normalize(ray)*(-1);
    bool lit=dot(n,lighting::rig().sun)>0;
    bill.lit+=lit;bill.metal+=metal;
    Light out;
    out.alpha=1;
    out.base=lighting::shade(lighting::f32(mesh.color),n,v,metal);
    out.edit=out.base;
    if(t.mesh==world.target){
        check(mesh.name=="FoamEraser"&&!metal,"unsupported edit material");
        ++bill.eraser;bill.eraserLit+=lit;
        out.target=1;out.gain=lighting::gain(n,v);
        out.edit=lighting::shade(lighting::coral,n,v,false);
        double delta=peak(relit(world,out)-out.edit);
        check(delta<1e-10,"non-affine eraser response");
        bill.maxHitError=std::max(bill.maxHitError,delta);
    }
    return out;
}

// Once per normalized pixel exposure. Conditional sparse payload excludes
// indexing and the original pre-film (RGB,alpha), not available from bytes.
inline void verify(const World& world,const Light& value,LightBill& bill){
    check(value.target>=0&&value.target<=value.alpha+1e-8&&
          value.gain>=0&&value.gain<=value.target*.32+1e-8,"invalid edit moments");
    ++bill.pixels;bill.mass+=value.target;
    bill.updates+=value.target>0;
    V patch=relit(world,value);
    double delta=peak(patch-value.edit);
    check(delta<1e-8,"integrated relight disagrees with reshade");
    bill.maxSceneError=std::max(bill.maxSceneError,delta);
    V before=display(value.base,value.alpha),after=display(value.edit,value.alpha);
    V reused=display(patch,value.alpha);
    bill.maxFilmError=std::max(bill.maxFilmError,peak(reused-after));
    bill.changedBytes+=lighting::differs(before,after);
    bill.byteDisagreement+=lighting::differs(reused,after);
    check(value.target>0||peak(before-after)==0,"change outside eraser support");
}
} // namespace room
