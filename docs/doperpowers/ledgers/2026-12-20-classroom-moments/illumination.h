#pragma once
// After classroom/light.h. NovaZeeke's Japanese Classroom via
// Benedikt Bitterli (CC BY 3.0): preserve the adapted geometry notice
// at 01fd2283d:perf/c11/library/classroom/LICENSE.txt.
#include <bit>
#include <cstdint>

namespace room {
namespace illumination_detail {
constexpr int empty=254,mixed=255;
struct Material {
    V f0,diff;
    double rough;
    explicit Material(const Mesh& m){
        const bool metal=m.material=="ChairStainlessBSDF"||m.material=="ChairFrameBSDF"||
                         m.material=="WindowFrameBSDF";
        double k=metal?.8f:0.f;
        rough=metal?.32f:.68f;
        V color=lighting::f32(m.color);
        diff=color*(1-k);f0=lighting::one*(.04*(1-k))+color*k;
    }
    V fill()const{return diff*(lighting::one-f0)+f0;}
};

// A real change of both spectra and powers: exchange the authored
// spectra, halve the sun and double the fill. No albedo edit here.
struct Revision {
    V sun,sky,ratio,shift;
    Revision(){
        const auto& before=lighting::rig();
        sun=lighting::f32(V{.70f,.84f,1}*(double(1.3f)/1.2));
        sky=lighting::f32(lighting::f32(V{1,.92,.79}*1.04)/1.2);
        const auto& d=before.energy;
        check(d.x>0&&d.y>0&&d.z>0,"no pivot for a dark sun channel");
        ratio={sun.x/d.x,sun.y/d.y,sun.z/d.z};
        shift=sky-ratio*before.env;
    }
};
inline const Revision& revision(){static const Revision value;return value;}

// Independent of the cache reconstruction. Reverse the orientation
// test via the eye and shade the supplied face, not the nearest hit
// at a potentially hidden conditional centroid.
inline V shade(const Material& m,V n,V v,V dir,V source,V fill){
    V value=fill*m.fill();
    double nl=dot(n,dir);
    if(nl<=0)return value;
    double nv=std::max(1e-4,dot(n,v));
    V h=normalize(dir+v);
    double nh=std::clamp(dot(n,h),0.,1.),vh=std::clamp(dot(v,h),0.,1.);
    double a=std::max(.002,m.rough*m.rough),a2=a*a;
    double d=1+nh*nh*(a2-1);
    double distribution=a2/(lighting::pi*d*d);
    auto lambda=[&](double c){return std::sqrt(c*c*(1-a2)+a2);};
    double smith=.5/std::max(nl*lambda(nv)+nv*lambda(nl),1e-7);
    V F=m.f0+(lighting::one-m.f0)*std::pow(1-vh,5);
    return value+((lighting::one-F)*m.diff/lighting::pi+F*(distribution*smith))*source*nl;
}

inline bool same(V a,V b){
    for(int i=0;i<3;++i)
        if(std::bit_cast<std::uint64_t>(a[i])!=std::bit_cast<std::uint64_t>(b[i]))return false;
    return true;
}

// Sequential exposure records. Use the original mesh table as codebook,
// no additional colour dictionary. A mixed key carries three binary64s.
using Bytes=std::vector<std::uint8_t>;
inline V store(Bytes& stream,const World& w,int key,V field,double coverage){
    check(w.meshes.size()<empty,"mesh ID too wide for response");
    auto offset=stream.size();
    stream.push_back(std::uint8_t(key));
    if(key==mixed)for(int i=0;i<3;++i){
        auto u=std::bit_cast<std::uint64_t>(field[i]);
        for(int b=0;b<8;++b)stream.push_back(std::uint8_t(u>>(8*b)));
    }
    int id=stream.at(offset++);
    if(id==empty)return {};
    if(id!=mixed)return Material(w.meshes.at(id)).fill()*coverage;
    auto read=[&](){
        std::uint64_t u=0;
        for(int b=0;b<8;++b)u|=std::uint64_t(stream.at(offset++))<<(8*b);
        return std::bit_cast<double>(u);
    };
    return {read(),read(),read()};
}
} // namespace illumination_detail

struct IlluminationBill {
    illumination_detail::Bytes stream;
    long pixels=0,hits=0,sky=0,single=0,mixtures=0,changed=0,noTargetChanged=0;
    long mismatch=0,basisMismatch=0,rotatedMismatch=0,switches=0;
    double sourceError=0,sceneError=0,codeError=0,basisError=0,negativePeak=0,negativeSSE=0;
    void print(const char* name)const{
        check(long(stream.size())==pixels+24*mixtures,"illumination stream sizing");
        std::cout<<"illumination "<<name<<" pixels="<<pixels<<" hits="<<hits<<" skyHits="<<sky
                 <<" single="<<single<<" mixed="<<mixtures<<" skyOnly="<<pixels-single-mixtures
                 <<" retainedBytes="<<32*pixels<<" basisBytes="<<48*pixels
                 <<" fieldBytes="<<24*pixels<<" codedFieldBytes="<<stream.size()
                 <<" unitAudit="<<hits<<" editedAudit="<<hits<<" yawAudit="<<hits
                 <<" changed8="<<changed<<" noTargetChanged8="<<noTargetChanged
                 <<" sourceError="<<sourceError<<" sceneError="<<sceneError
                 <<" codeError="<<codeError<<" mismatch8="<<mismatch
                 <<" basisError="<<basisError<<" basisMismatch8="<<basisMismatch
                 <<" nlSwitches="<<switches<<" yawMismatch8="<<rotatedMismatch
                 <<" yawSSE="<<negativeSSE<<" yawPeak="<<negativePeak<<'\n';
    }
};

struct Illumination {
    int key=illumination_detail::empty;
    long hits=0,sky=0,switches=0;
    double coverage=0,total=0;
    V field{},direct{},fresh{},yaw{};
    void add(const World& world,const Camera& c,int face,V ray,double weight){
        check(weight>=0&&std::isfinite(weight),"invalid lighting weight");
        if(!weight)return;
        total+=weight;
        if(face<0){++sky;return;}
        ++hits;coverage+=weight;
        const auto& t=world.triangles.at(face);
        if(key==illumination_detail::empty)key=t.mesh;
        else if(key!=t.mesh)key=illumination_detail::mixed;
        illumination_detail::Material m(world.meshes.at(t.mesh));
        field+=m.fill()*weight;

        // These three shades are verification costs, not new samples in
        // the estimator. The cache needs only the field and original L,W.
        V raw=cross(t.b-t.a,t.c-t.a);
        check(dot2(raw)>0,"invalid illumination face");
        V n=normalize(lighting::f32(normalize(raw)));
        if(dot(raw,c.eye-t.a)<0)n=-n;
        V v=-normalize(ray),l=lighting::rig().sun,turned{-l.y,l.x,l.z};
        switches+=(dot(n,l)>0)!=(dot(n,turned)>0);
        const auto& edit=illumination_detail::revision();
        direct+=illumination_detail::shade(m,n,v,l,lighting::one,{})*weight;
        fresh+=illumination_detail::shade(m,n,v,l,edit.sun,edit.sky)*weight;
        yaw+=illumination_detail::shade(m,n,v,turned,edit.sun,edit.sky)*weight;
    }

    void verify(const World& w,const Light& base,IlluminationBill& bill)const{
        namespace id=illumination_detail;
        check(std::abs(total-1)<1e-8&&std::abs(base.alpha-coverage)<1e-8,
              "lighting exposure coverage mismatch");
        ++bill.pixels;bill.hits+=hits;bill.sky+=sky;bill.switches+=switches;
        bill.single+=key<id::empty;bill.mixtures+=key==id::mixed;
        // Canonicalize constant material response as W times its value.
        // This changes accumulation order, not the mathematical integral.
        V H=key<id::empty?id::Material(w.meshes.at(key)).fill()*base.alpha:field;
        V decoded=id::store(bill.stream,w,key,H,base.alpha);
        check(id::same(H,decoded)&&peak(decoded-field)<1e-8,"changed illumination field");
        const auto& old=lighting::rig();
        const auto& edit=id::revision();
        V source=old.env*field+old.energy*direct;
        V explicitBasis=edit.sky*field+edit.sun*direct;
        V patch=edit.ratio*base.base+edit.shift*decoded;
        double src=peak(source-base.base),err=peak(patch-fresh);
        check(src<1e-8&&peak(explicitBasis-fresh)<1e-8&&err<1e-8,
              "fixed-direction response disagrees with reshade");
        bill.sourceError=std::max(bill.sourceError,src);
        bill.sceneError=std::max(bill.sceneError,err);
        auto film=[&](V x){return display(x,base.alpha);};
        V goal=film(fresh),cached=film(patch),six=film(explicitBasis),turned=film(yaw);
        bool change=lighting::differs(goal,film(base.base));
        bill.changed+=change;bill.noTargetChanged+=change&&base.target==0;
        bill.codeError=std::max(bill.codeError,peak(cached-goal));
        bill.basisError=std::max(bill.basisError,peak(six-goal));
        bill.mismatch+=lighting::differs(cached,goal);
        bill.basisMismatch+=lighting::differs(six,goal);
        bill.rotatedMismatch+=lighting::differs(cached,turned);
        bill.negativePeak=std::max(bill.negativePeak,peak(cached-turned));
        bill.negativeSSE+=dot2(cached-turned);
    }
};
} // namespace room
