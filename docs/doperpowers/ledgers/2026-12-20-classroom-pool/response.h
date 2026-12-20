#pragma once
// NovaZeeke, Japanese Classroom via Benedikt Bitterli (CC BY 3.0).
// Retain the staged notice at 01fd2283d:perf/c11/library/classroom/LICENSE.txt.
// Private control. After classroom-moments/illumination.h. No tolerance bins.
#include <tuple>

namespace room::pool {
struct Key {
    int mesh=-1;
    V n{}; // oriented, narrowed then normalized; zero iff view-independent
    bool constant()const{return n.x==0&&n.y==0&&n.z==0;}
    auto tuple()const{return std::make_tuple(mesh,n.x,n.y,n.z);}
    bool operator==(const Key& b)const{return tuple()==b.tuple();}
    bool operator<(const Key& b)const{return tuple()<b.tuple();}
};

namespace response_detail {
inline V normal(const Triangle& t){
    V raw=cross(t.b-t.a,t.c-t.a);
    check(dot2(raw)>0&&std::isfinite(dot2(raw)),"invalid pooled triangle");
    return raw;
}
inline Key oriented(int mesh,V raw,bool flip){
    V n=normalize(lighting::f32(normalize(raw)));
    if(flip)n=-n;
    // The authored directional term returns before any view operations.
    // The only remaining term is a per-material constant.
    if(dot(n,lighting::rig().sun)<=0)n={};
    return {mesh,n};
}
} // namespace response_detail

inline Key key(const World& w,int face,V ray){
    if(face<0)return {};
    const auto& t=w.triangles.at(face);
    V raw=response_detail::normal(t);
    return response_detail::oriented(t.mesh,raw,dot(raw,ray)>0);
}

// Use the first original member's camera and triangle for
// Illumination::add, which orients via eye position. The pooled view is
// for evaluating the BRDF, NOT for determining a new visible side.
// Return whether the latter shortcut would reverse the original side.
inline bool pivot(const World& w,const Camera& first,int face,Key k,V meanRay){
    if(face<0){check(k==Key{},"wrong pooled sky");return false;}
    const auto& t=w.triangles.at(face);
    V raw=response_detail::normal(t);
    bool flip=dot(raw,first.eye-t.a)<0;
    check(k==response_detail::oriented(t.mesh,raw,flip),"lost representative side");
    return flip!=(dot(raw,meanRay)>0);
}

inline Light shade(const World& w,Key k,V ray,LightBill& bill){
    ++bill.calls;
    if(k.mesh<0){++bill.sky;return {};}
    const auto& mesh=w.meshes.at(k.mesh);
    bool metal=mesh.material=="ChairStainlessBSDF"||mesh.material=="ChairFrameBSDF"||
               mesh.material=="WindowFrameBSDF";
    const bool lit=!k.constant();
    bill.metal+=metal;bill.lit+=lit;
    V view=-normalize(ray);
    check(!lit||(dot2(view)>0&&dot(k.n,lighting::rig().sun)>0),"invalid lit representative");
    Light out;
    out.alpha=1;
    out.base=lighting::shade(lighting::f32(mesh.color),k.n,view,metal);
    out.edit=out.base;
    if(k.mesh==w.target){
        check(mesh.name=="FoamEraser"&&!metal,"unexpected eraser");
        ++bill.eraser;bill.eraserLit+=lit;
        out.target=1;out.gain=lighting::gain(k.n,view);
        out.edit=lighting::shade(lighting::coral,k.n,view,false);
        double delta=peak(relit(w,out)-out.edit);
        check(delta<1e-10,"non-affine pooled eraser response");
        bill.maxHitError=std::max(bill.maxHitError,delta);
    }
    return out;
}

// Synthetic material checks, not scene counts. Two different dark faces
// can share a value, even when their mean view is behind the first face.
// One lit face need not equal the mean of two nearby views on that face.
inline void controls(){
    const V s=normalize(lighting::rig().sun),t=normalize(cross(s,{0,0,1}));
    const V a=normalize(t-s*.001),b=normalize(-t-s*.001);
    const V va=normalize(s+t*.01),vb=normalize(s-t*.02),mean=normalize(va+vb);
    const V color{.7,.55,.4};
    auto lit=[&](V n,V v){return lighting::shade(color,n,v,true);};
    const auto left=response_detail::oriented(0,a,false),right=response_detail::oriented(0,b,false);
    check(left==right&&left.constant()&&!(left==Key{})&&
          !(left==response_detail::oriented(0,a,true))&&
          !(left==response_detail::oriented(1,a,false)),"bad constant class");
    check(dot(a,va)>0&&dot(b,vb)>0&&dot(a,mean)<0,"lost synthetic side flip");
    check(peak(lit(a,va)-lit(b,vb))==0&&peak(lit(a,mean)-lit({},mean))==0,
          "unexpected view dependence below terminator");
    double wrong=peak(lit(-a,mean)-lit(a,mean));
    auto error=[&](double u){
        V p=normalize(s+t*u),q=normalize(s-t*u);
        return peak((lit(s,p)+lit(s,q))*.5-lit(s,normalize(p+q)));
    };
    double narrow=error(.00025),wide=error(.05);
    check(wrong>0&&narrow>0&&wide>narrow,"lost nonlinear light control");
    std::cout<<"poolLightControl wrongSide="<<wrong<<" nearGloss="<<narrow
             <<" wideGloss="<<wide<<" keyBytes="<<sizeof(Key)<<'\n';
}
} // namespace room::pool
