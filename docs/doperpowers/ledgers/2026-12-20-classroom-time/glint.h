#pragma once
// Synthetic visibility stress only. After pool/schedule.h. Classroom
// materials and camera: NovaZeeke via Benedikt Bitterli (CC BY 3.0);
// retain 01fd2283d:perf/c11/library/classroom/LICENSE.txt.
namespace room::glint {
using illumination_detail::Material;
using pool::Groups;
constexpr int dark=28,poses=8;
constexpr double broadArea=.4;

inline V ray(double frame,bool metal){
    return Camera(frame).ray(960+(metal?.5:.2),540.5);
}
inline double alpha(const Material& m){return std::max(.002,m.rough*m.rough);}

// 28 independently editable dark keys, plus two lit keys. Only the
// two lit keys can ever enter a Ward pair after exact coalescing.
struct Panel {
    Material broad{Mesh{"broad","matte",{.08,.08,.08}}};
    Material metal{Mesh{"foil","ChairStainlessBSDF",{.7,.55,.4}}};
    V n{},background{};
    double foil;
    explicit Panel(const World& w,double rough){
        metal.rough=rough;
        foil=4*lighting::pi*alpha(metal)*alpha(metal);
        check(foil>0&&foil<.2,"invalid glint strip");
        const auto& rig=lighting::rig();
        V eye=-normalize(ray(150.5,true));
        n=normalize(lighting::f32(normalize(eye+rig.sun)));
        // Synthetic lit IDs dark and dark+1 are local to the panel.
        LightBill cost;
        for(int i=0;i<dark;++i){
            auto value=pool::shade(w,{i,{}},-eye,cost);
            background+=value.base*((1-broadArea-foil)/dark);
        }
        check(cost.calls==dark&&!cost.lit&&!cost.sky,"nonconstant glint backing");
    }
    const Material& material(int id)const{
        check(id==dark||id==dark+1,"unknown glint material");
        return id==dark?broad:metal;
    }
    V sample(int id,V r)const{
        V v=-normalize(r);
        check(dot(n,v)>0,"backfacing glint");
        auto& rig=lighting::rig();
        return illumination_detail::shade(material(id),n,v,rig.sun,rig.energy,rig.env);
    }
    V dense(int f)const{
        V total=background;
        for(int i=0;i<192;++i){
            double t=f+(i+.5)/192;
            total+=sample(dark,ray(t,false))*(broadArea/192);
            total+=sample(dark+1,ray(t,true))*(foil/192);
        }
        return display(total);
    }
    Groups members(int f,int rule)const{
        Groups g;
        for(int j=0;j<poses;++j){
            auto s=timing::node(rule,j);
            double t=f+double(s.ticks)/timing::length;
            for(int k=0;k<2;++k){
                V r=ray(t,k);
                double mass=(k?foil:broadArea)*s.numerator/s.denominator;
                g.push_back({{dark+k,n},j,dark+k,r,mass,normalize(r)*mass,1});
            }
        }
        return g;
    }
};

struct Estimate {
    V scene{},code{};
    int metal=0;
};
// Near a GGX peak, amplitude scales as a^-2 and half-vector
// curvature relative to that amplitude as a^-2. This is a proxy,
// not a bound. Scale both sufficient statistics and undo at resolve.
inline Estimate resolve(const Panel& p,Groups g,int slots,bool sensitive=false){
    auto scale=[&](int id){
        if(!sensitive)return 1.;
        double a=alpha(p.material(id));
        return 1/(a*a*a*a);
    };
    for(auto& part:g){
        double k=scale(part.key.mesh);
        part.mass*=k;part.sum=part.sum*k;
    }
    pool::Prices price;
    price.reduce(g,slots-dark);
    Estimate out{p.background};
    double mass[2]{};
    for(auto& part:g){
        int id=part.key.mesh;
        double weight=part.mass/scale(id);
        mass[id-dark]+=weight;
        out.metal+=id==dark+1;
        out.scene+=p.sample(id,part.direction())*weight;
    }
    check(int(g.size())+dark==slots&&price.litJoins==2*poses+dark-slots&&
          std::abs(mass[0]-broadArea)<1e-13&&std::abs(mass[1]-p.foil)<1e-13,
          "glint budget or mass drift");
    out.code=display(out.scene);
    return out;
}

struct Error {
    V last{};
    double hi=0,jump=0;
    int changed=0;
    void add(int f,V v,V control){
        V e=v-control;
        hi=std::max(hi,peak(e));
        if(f>149)jump=std::max(jump,peak(e-last));
        last=e;changed+=lighting::differs(v,control);
    }
};

inline void run(const World& w){
    for(double rough:{double(.32f),double(.04f)}){
        Panel p(w,rough);
        // Cross-check the authored formula; the floor case deliberately
        // changes roughness and must not use the fixed-.32 evaluator.
        V r=ray(150.5,true);
        V authored=lighting::shade(lighting::f32({.7,.55,.4}),p.n,-normalize(r),true);
        double delta=peak(p.sample(dark+1,r)-authored);
        check(rough==double(.32f)?delta<1e-9:delta>1,"glint roughness control");
        for(int rule:{timing::Anchored,timing::Mid}){
            Error time,merge[3],total[3];
            double scene[3]{};
            int counts[3]{};
            for(int f=149;f<=151;++f){
                V ref=p.dense(f);
                Groups g=p.members(f,rule);
                auto full=resolve(p,g,dark+2*poses);
                time.add(f,full.code,ref);
                for(int i=0;i<3;++i){
                    auto v=resolve(p,g,i==2?30:32,i==1);
                    counts[i]+=v.metal;
                    scene[i]=std::max(scene[i],peak(v.scene-full.scene));
                    merge[i].add(f,v.code,full.code);
                    total[i].add(f,v.code,ref);
                }
            }
            check(counts[2]==3&&scene[2]>0,"lost glint view dependence");
            if(rough<.05)check(scene[0]>1e-4&&merge[0].hi>.01,
                              "thin mirror did not expose chord error");
            for(int i=0;i<3;++i){
                std::cout<<"glint "<<timing::names[rule]<<" rough="<<rough<<" area="<<p.foil
                    <<" arm="<<(i==0?"chord":i==1?"weighted":"minimum")
                    <<" frames=3 perFrame="<<(i==2?30:32)<<" metalTotal="<<counts[i]
                    <<" timePeak="<<time.hi<<" timeJump="<<time.jump
                    <<" mergeScene="<<scene[i]<<" mergePeak="<<merge[i].hi
                    <<" mergeJump="<<merge[i].jump<<" mergeChanged8="<<merge[i].changed
                    <<" totalPeak="<<total[i].hi<<" totalJump="<<total[i].jump
                    <<" totalChanged8="<<total[i].changed<<'\n';
            }
        }
    }
}
} // namespace room::glint
