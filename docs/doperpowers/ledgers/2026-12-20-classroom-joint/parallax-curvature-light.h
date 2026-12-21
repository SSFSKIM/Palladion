#pragma once
// Private CPU quality policy after directpath.h and quality-score.h.
// Japanese Classroom by NovaZeeke via Benedikt Bitterli (CC BY 3.0).
// Keep the converted fixture licence and AgX notice with the inputs.
#include "centroid-quadrature.h"

namespace room::parallax {
struct Curved {
    Light q2,tensor,fine; // only .base varies; no coral comparison
    bool litMetal=false;
};

namespace curvature_detail {
// In this pinhole, raw.ray is affine over the aperture. Require strict
// agreement with the anchor at all four extrema, with slack for rounded
// rays. No decision from the reference quadrature or named chair IDs.
inline bool stable(const Camera& c,Pixel p,V raw,bool side){
    double margin=1e-10*peak(raw);
    for(int x:{0,1})for(int y:{0,1}){
        double d=dot(raw,c.ray(p.first+x,p.second+y));
        if((side?d:-d)<=margin)return false;
    }
    return true;
}

struct Gaps {
    long missing=0,extra=0,ratio=0,mismatchSteps=0,chargedSteps=0,unchanged=0;
    double maxMissing=0,maxRatioMass=0,maxCharge=0,maxRGB=0;
    Pixel worst{};

    // The observable here is a conditional light correction, NOT the
    // absolute accuracy of either support solver. Charge whole owners
    // with missing, extra or >1% discrepant masses. Never threshold a
    // positive triangle, replace All weights or drop an All anchor.
    double charge(double a,double b){
        check(a>=0&&b>=0&&std::isfinite(a+b)&&a+b>0,"invalid support comparison");
        double m=std::max(a,b);
        if(!a||!b){
            missing+=!b;extra+=!a;
            maxMissing=std::max(maxMissing,m);
        }else if(std::abs(a-b)>.01*a){
            ++ratio;maxRatioMass=std::max(maxRatioMass,m);
        }else return 0;
        return m;
    }

    // A single aggregate perturbation at the final pre-run RGB add.
    // Under the checked shader envelope, |L| < 4096 (see CENTROID.md).
    // Even changing an entire conditional distribution costs <=2*4096
    // per unit weight. For matched inliers, positive mass b >= .99*a:
    // restoring discarded signed mass d costs <=4*4096*d/b when
    // d<b/2, else use the full diameter. Include headroom as before.
    // W and all anchors remain fixed. No bound on arbitrary floating
    // reassociation, convergence error or unobserved geometry errors.
    void bound(Pixel p,double mass,const Curved& out){
        if(!mass)return;
        check(mass>0&&mass<1e-9,"large conditional support dispute");
        double radius=65536*mass;
        bool same=true;
        for(V rgb:{out.q2.base,out.tensor.base,out.fine.base})for(int i=0;i<3;++i)
            same&=rgb[i]-radius==rgb[i]&&rgb[i]+radius==rgb[i];
        ++chargedSteps;unchanged+=same;
        if(mass>maxCharge){maxCharge=mass;maxRGB=radius;worst=p;}
    }
};
} // namespace curvature_detail

inline void curvatureControls(const World& w){
    centroid::controls(); // signed wedge moments and a narrow GGX witness
    for(auto& m:w.meshes){
        auto color=lighting::f32(m.color);
        check(std::isfinite(dot2(color))&&peak(color)<=2&&
              illumination_detail::Material(m).rough>=.32f,"curvature material envelope");
    }
    check(peak(lighting::rig().energy)<=3&&peak(lighting::rig().env)<=1,"curvature lighting envelope");
    Camera c(30);
    using curvature_detail::stable;
    check(stable(c,{960,400},{0,0,1},true)&&stable(c,{960,541},{0,0,1},false)&&
          !stable(c,{960,539},{0,0,1},true)&&!stable(c,{960,540},{0,0,1},false),
          "lost grazing or tangent gate");
    curvature_detail::Gaps g;
    Light x;x.base={.125,.25,.5};
    double small=g.charge(0x1p-170,0);
    small+=g.charge(0,0x1p-170);
    g.bound({},small,{x,x,x});
    g.bound({},g.charge(0x1p-60,0x1p-59),{x,x,x});
    check(g.charge(.5,.5)==0&&g.extra==1&&g.missing==1&&g.ratio==1&&
          g.unchanged==1&&g.chargedSteps==2,"curvature support budget control");
    std::cout<<"curvatureControls stable=1 tangent=1 absent=1 relative=1 exposed=1\n";
}

struct Curvature {
    centroid::Partition partition;
    curvature_detail::Gaps gaps;
    LightBill anchors,nodes;
    long poses=0,hardPoses=0,owners=0,sky=0,litMetal=0,uncertain=0;
    long selected=0,selectedHard=0,selectedPoses=0,hardSelectedPoses=0;
    long triangles=0,qTriangles=0,qHard=0,flips=0,clamps=0;
    double minNV=1,step=0,tensorGap=0,qGap=0,range=0,skipped=0;
    Pixel at{};

    Curved shade(const World& w,const Camera& c,Pixel p,const boundary::Cell& cell,
                 const boundary::Edges& edges,const boundary::Mass* hard,const Light& all){
        namespace cq=centroid;
        namespace md=motion_detail;
        ++poses;hardPoses+=hard!=nullptr;
        check(!cell.pieces.empty()&&edges.empty()==(hard==nullptr),"missing curvature geometry");
        double z=hard?hard->z:1;
        // The partition is paid on ALL visible steps for the reference.
        // Save the normalized absolute negative loss of this step alone.
        double prior=std::exchange(partition.worstLoss,0.);
        auto shapes=partition.build(cell.pieces,edges,z);
        double charge=partition.worstLoss;
        partition.worstLoss=std::max(prior,charge);

        long previous=selected,bad=gaps.extra+gaps.missing;
        double dm=0,df=0,total=0;
        Curved out{all,all,all};
        std::array<V,cq::Rules> delta{};
        Light replay;
        auto owner=[&](int id,double weight,md::P center){
            check(id>=-1&&weight>0&&std::isfinite(weight),"invalid curvature owner");
            ++owners;total+=weight;
            auto it=shapes.find(id);
            bool found=it!=shapes.end();
            double mass=found?double(it->second.area/z):0;
            double u=found?double(it->second.x/z):0,v=found?double(it->second.y/z):0;
            dm+=std::abs(weight-mass);
            df+=std::abs(weight*center.x-u)+std::abs(weight*center.y-v);
            charge+=gaps.charge(weight,mass);
            if(found)partition.maxRatio=std::max(partition.maxRatio,std::abs(weight-mass)/weight);

            // Anchor replay is billed separately. A fused policy could use
            // the live All anchor, never the result of a new visibility ray.
            V ray=md::rayAt(c,p,center);
            long litBefore=anchors.lit,metalBefore=anchors.metal;
            Light anchor=radiance(w,c,id,ray,anchors);
            check(std::isfinite(dot2(anchor.base))&&peak(anchor.base)<4096,"invalid curvature anchor");
            replay.add(anchor,weight);
            if(id<0){++sky;if(found)shapes.erase(it);return;}
            const auto& t=w.triangles.at(id);
            V raw=cross(t.b-t.a,t.c-t.a),n=normalize(lighting::f32(normalize(raw)));
            bool side=dot(raw,ray)>0,metal=metalBefore!=anchors.metal;
            bool direct=litBefore!=anchors.lit;
            bool guard=metal&&!direct&&!curvature_detail::stable(c,p,raw,side);
            bool refine=metal&&(direct||guard);
            out.litMetal|=metal&&direct;
            litMetal+=metal&&direct;uncertain+=guard;
            selected+=refine;selectedHard+=refine&&hard;
            if(!found)return; // retain anchor, charge the entire missing domain

            bool flipped=false,clamped=false;
            auto observe=[&](V r){
                bool reverse=dot(raw,r)>0;
                double nv=dot(reverse?-n:n,-normalize(r));
                minNV=std::min(minNV,nv);clamped|=nv<1e-4;flipped|=reverse!=side;
            };
            observe(ray);
            const auto& region=it->second;
            for(const auto& tri:region.triangles){
                ++triangles;qTriangles+=refine;qHard+=refine&&hard;
                // Preserve each normalized All weight, only distributing
                // its correction among this owner's positive fragments.
                double scale=weight*double(tri.area/region.area);
                cq::sample(tri,[&](cq::Rule k,md::P pos,double coeff){
                    if(k==cq::Q5||(k==cq::Q2&&!refine))return;
                    V r=md::rayAt(c,p,pos);
                    observe(r);
                    V x=radiance(w,c,id,r,nodes).base;
                    check(std::isfinite(dot2(x))&&peak(x)<4096,"invalid curvature sample");
                    V d=x-anchor.base;
                    if(metal&&!refine)check(peak(d)==0,"dark metal changed at audit node");
                    if(!refine)skipped=std::max(skipped,peak(d));
                    range=std::max(range,peak(d));
                    delta[k]+=d*(scale*coeff);
                });
            }
            flips+=flipped;clamps+=clamped;
            shapes.erase(it);
        };
        if(hard){
            for(const auto& [id,r]:hard->weighted)
                owner(id,r.mass/z,{r.first.x/r.mass,r.first.y/r.mass});
        }else for(const auto& r:cell.cut.whole)owner(r.face,r.mass,r.center);
        for(const auto& entry:shapes){ // positive support with zero All weight
            const auto& r=entry.second;
            dm+=double(r.area/z);df+=double((std::abs(r.x)+std::abs(r.y))/z);
            charge+=gaps.charge(0,double(r.area/z));
        }
        gaps.mismatchSteps+=bad!=gaps.extra+gaps.missing;
        partition.massL1=std::max(partition.massL1,dm);
        partition.firstL1=std::max(partition.firstL1,df);
        check(dm<1e-9&&df<1e-9&&std::abs(total-1)<1e-9,"curvature moment drift");
        check(illumination_detail::same(replay.base,all.base)&&replay.alpha==all.alpha,
              "curvature replay changed All");
        selectedPoses+=selected!=previous;hardSelectedPoses+=hard&&selected!=previous;
        for(auto d:delta)check(std::isfinite(dot2(d)),"nonfinite curvature correction");
        out.q2.base+=delta[cq::Q2];
        out.tensor.base+=delta[cq::Tensor];
        out.fine.base+=delta[cq::Fine];
        if(peak(delta[cq::Fine])>step){step=peak(delta[cq::Fine]);at=p;}
        tensorGap=std::max(tensorGap,peak(delta[cq::Tensor]-delta[cq::Fine]));
        qGap=std::max(qGap,peak(delta[cq::Q2]-delta[cq::Fine]));
        gaps.bound(p,charge,out);
        return out;
    }

    void print(const char* arm,int frame)const{
        check(anchors.calls==owners&&anchors.sky==sky&&selected==litMetal+uncertain&&
              qTriangles<=triangles&&qHard<=qTriangles&&nodes.calls==44*triangles+3*qTriangles,
              "curvature work drift");
        std::cout<<"curvatureLight arm="<<arm<<" frame="<<frame<<" poses="<<poses
            <<" boundary="<<hardPoses<<" owners="<<owners<<" sky="<<sky
            <<" auditAnchors="<<anchors.calls<<" lit="<<anchors.lit<<" metal="<<anchors.metal
            <<" litMetal="<<litMetal<<" darkMetalGateTests="<<anchors.metal-litMetal
            <<" uncertain="<<uncertain<<" selected="<<selected<<" selectedBoundary="<<selectedHard
            <<" selectedPoses="<<selectedPoses<<" selectedBoundaryPoses="<<hardSelectedPoses
            <<" qTriangles="<<qTriangles<<" qBoundaryTriangles="<<qHard<<" qNodes="<<3*qTriangles
            <<" refTriangles="<<triangles<<" tensorNodes="<<16*triangles<<" fineNodes="<<28*triangles
            <<" allNodeCalls="<<nodes.calls<<" litNodes="<<nodes.lit<<" flippedOwners="<<flips
            <<" clampOwners="<<clamps<<" minNV="<<minNV<<" maxNodeDelta="<<range
            <<" maxSkippedNodeDelta="<<skipped<<" peakScene="<<step<<" xy="<<at.first<<","<<at.second
            <<" peakSceneQGap="<<qGap<<" peakSceneTensorGap="<<tensorGap<<'\n';
        partition.print();
        std::cout<<"curvatureGaps arm="<<arm<<" frame="<<frame<<" absoluteSupport=untested"
            <<" rawIDs="<<(gaps.mismatchSteps?"FAIL":"PASS")<<" mismatchSteps="<<gaps.mismatchSteps
            <<" missing="<<gaps.missing<<" extra="<<gaps.extra<<" maxIDMass="<<gaps.maxMissing
            <<" relativeOver1pct="<<gaps.ratio<<" maxRatioMass="<<gaps.maxRatioMass
            <<" chargedSteps="<<gaps.chargedSteps<<" peakChargedMass="<<gaps.maxCharge
            <<" xy="<<gaps.worst.first<<","<<gaps.worst.second<<" fixedW=1"
            <<" preRunRGBRadius="<<gaps.maxRGB<<" postAddUnchanged="<<gaps.unchanged
            <<" postAddUnresolved="<<gaps.chargedSteps-gaps.unchanged<<'\n';
    }
};
} // namespace room::parallax
