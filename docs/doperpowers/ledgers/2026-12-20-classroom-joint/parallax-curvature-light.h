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
inline bool stable(const Camera& c,Pixel p,V raw,bool side,long* dots=nullptr){
    double margin=1e-10*peak(raw);
    for(int x:{0,1})for(int y:{0,1}){
        if(dots)++*dots;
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

inline void selectiveControls();
inline void curvatureControls(const World& w){
    selectiveControls();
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

// One-pass replacement for standard geometry + All + selected Q2.
// Rank every visible site once. Use the same raw candidates (including
// occluded masks which can affect triangulation) as the unfiltered cut.
// Only the oracle independently exports rings at every Constant step.
struct Selective {
    joint::Ranked dispatch;
    boundary::polygon_detail::Cost constant,boundaryCost;
    boundary::Integrator integral;
    centroid::Partition partition;
    LightBill anchors,nodes;
    long scans=0,verified=0,selected=0,selectedHard=0,selectedPoses=0,hardPoses=0;
    long gateDots=0,uncertain=0,squares=0,filtered=0,bypassed=0,tests=0;
    long edgeCopies=0,triangles=0,hardTriangles=0,held=0;
    long pieces=0,hardPieces=0,vertices=0,hardVertices=0;
    size_t peakMap=0,peakLight=0,peakRings=0,peakSelection=0,peakEdges=0,peakTriangles=0;

    void compare(const Light& x,const Light& y){
        auto bits=[](double a){return std::bit_cast<std::uint64_t>(a);};
        check(illumination_detail::same(x.base,y.base)&&illumination_detail::same(x.edit,y.edit)&&
              bits(x.alpha)==bits(y.alpha)&&bits(x.target)==bits(y.target)&&bits(x.gain)==bits(y.gain),
              "selective Q2 changed ordered Light");
        ++verified;
    }

private:
    friend void selectiveControls();
    struct Active {int face;double weight;V anchor;};

    // Specialize sparse_detail::collect to a clear line. Reduce before
    // releasing each owner's live rings. There is no second clipping pass
    // or panel-sized collection of polygons. take() also pays the exact
    // ordered anchor, so it must run even if the answer is false.
    void clear(const std::vector<joint::sparse_detail::Raw>& raw,boundary::Cell& dst,auto&& take){
        namespace sd=joint::sparse_detail;
        namespace co=moments::cone;
        auto& s=dispatch.bill.work;
        ++s.constant;
        int winner=sd::certify(raw,s);
        dst.uniform=winner!=-2;
        auto& parts=dst.cut.whole;
        bool wanted=false;
        if(dst.uniform){
            ++s.proof;
            sd::append(parts,winner,{1,.5,.5});
            wanted=take(parts.back());
        }else{
            ++s.unknown;
            co::Faces faces(1);
            for(const auto& input:raw){
                co::Face f;
                if(!sd::aperture(input,f,s))continue;
                faces.push_back(std::move(f));
                check(faces.size()<=129,"selective face capacity");
            }
            long bytes=long(faces.capacity()*sizeof(co::Face));
            for(const auto& f:faces)bytes+=long(f.start.capacity()*sizeof(co::XY));
            s.faceBytes=std::max(s.faceBytes,bytes);
            std::sort(faces.begin(),faces.end(),[&](const auto& a,const auto& b){
                ++s.clip.orders;
                double x=a.depth.high(),y=b.depth.high();
                return x==y?a.id<b.id:x>y;
            });
            co::Sum covered;
            for(const auto& f:faces){
                co::Pieces live{f.start};
                for(const auto& rival:faces){
                    if(live.empty())break;
                    if(rival.id>=0&&rival.id!=f.id)sd::removeMask(live,f,rival,s);
                }
                s.clip.pieces+=long(live.size());
                co::Sum total;
                for(auto& ring:live){
                    auto m=sd::moment(ring,s);
                    sd::plus(total,m);
                    if(!m.area)ring.clear();
                }
                if(!total.area)continue;
                sd::plus(covered,total);
                sd::append(parts,f.id,total);
                s.tiny+=total.area<=1e-14;
                s.minOwner=std::min(s.minOwner,total.area);
                if(!take(parts.back()))continue;
                wanted=true;
                for(auto& ring:live)if(!ring.empty())
                    boundary::polygon_detail::emit(dst.pieces,f.id,ring,constant);
            }
            s.single+=parts.size()==1;
            s.maxLoss=std::max({s.maxLoss,std::abs(covered.area-1),
                                std::abs(covered.x-.5),std::abs(covered.y-.5)});
            check(!parts.empty()&&s.maxLoss<1e-9,"lost selective coverage");
        }
        // The expanded exporter canonicalizes even unresolved singles.
        if(wanted&&parts.size()==1){
            ++squares;
            boundary::polygon_detail::square(dst,parts.front().face);
        }
        dst.cut.out=parts;
        s.owners+=long(parts.size());s.out+=long(parts.size());
    }

    Light pixel(const World& w,const Camera& c,Pixel p,const std::vector<joint::sparse_detail::Raw>& raw,
                const boundary::Edges& edges,const boundary::Cell& audit){
        const bool hard=!edges.empty();
        boundary::Cell cell;
        std::vector<Active> live;
        Light sum;
        double z=1,total=0;
        auto take=[&](const moments::Part& part){
            V ray=motion_detail::rayAt(c,p,part.center);
            long metal=anchors.metal,sun=anchors.lit;
            auto x=radiance(w,c,part.face,ray,anchors);
            sum.add(x,part.mass);
            total+=part.mass;
            if(metal==anchors.metal)return false;
            if(sun==anchors.lit){
                const auto& t=w.triangles.at(part.face);
                V normal=cross(t.b-t.a,t.c-t.a);
                if(curvature_detail::stable(c,p,normal,dot(normal,ray)>0,&gateDots))return false;
                ++uncertain;
            }
            live.push_back({part.face,part.mass,x.base});
            return true;
        };
        if(!hard)clear(raw,cell,take);
        else{
            // Every Boundary needs its full current geometry for the
            // signed All integral. Do not infer selected mass from whole.
            boundary::polygon_detail::retain(raw,cell,dispatch.bill.work,boundaryCost);
            edgeCopies+=long(edges.size());
            peakEdges=std::max(peakEdges,edges.capacity()*sizeof(boundary::Edge));
            auto m=integral.solve(edges,cell.pieces);
            z=m.z;
            for(const auto& [id,r]:m.weighted)
                take({id,r.mass/z,{r.first.x/r.mass,r.first.y/r.mass}});
        }
        check(std::abs(total-1)<1e-9,"selective weight imbalance");
        check(cell.uniform==audit.uniform&&joint::sameCut(cell.cut,audit.cut),"selective cut mismatch");
        auto& s=dispatch.bill.work;
        s.outBytes=std::max(s.outBytes,long((cell.cut.whole.capacity()+cell.cut.out.capacity())*
                                            sizeof(moments::Part)));
        auto& rings=cell.pieces;
        size_t bytes=rings.capacity()*sizeof(boundary::Piece);
        for(const auto& r:rings)bytes+=r.polygon.capacity()*sizeof(boundary::P);
        peakRings=std::max(peakRings,bytes);
        if(live.empty()){
            if(hard)bypassed+=long(rings.size());
            sum.base+=V{}; // same final correction add, including signed zeros
            return sum;
        }
        selected+=long(live.size());++selectedPoses;
        peakSelection=std::max(peakSelection,live.capacity()*sizeof(Active));
        if(hard){
            ++hardPoses;selectedHard+=long(live.size());
            // Preserve the original within-face order through compaction.
            std::erase_if(rings,[&](const auto& r){
                for(const auto& a:live){++tests;if(a.face==r.face)return false;}
                ++filtered;return true;
            });
        }
        for(const auto& r:rings){
            ++pieces;hardPieces+=hard;
            vertices+=long(r.polygon.size());
            if(hard)hardVertices+=long(r.polygon.size());
        }
        auto shapes=partition.build(rings,edges,z);
        size_t triBytes=0;
        V delta{};
        for(auto a:live){
            auto it=shapes.find(a.face);
            if(it==shapes.end()){++held;continue;} // same held anchor as the full diagnostic
            const auto& region=it->second;
            triBytes+=region.triangles.capacity()*sizeof(centroid::TriangleQ);
            for(const auto& t:region.triangles){
                ++triangles;hardTriangles+=hard;
                double scale=a.weight*double(t.area/region.area);
                // Emit ONLY the three Q2 nodes in the reference order.
                constexpr double x=2./3,y=(1-x)/2;
                auto sample=[&](motion_detail::P u){
                    V ray=motion_detail::rayAt(c,p,u);
                    V d=radiance(w,c,a.face,ray,nodes).base-a.anchor;
                    delta+=d*(scale*(1./3));
                };
                sample(t.a*x+(t.b+t.c)*y);
                sample(t.b*x+(t.a+t.c)*y);
                sample(t.c*x+(t.a+t.b)*y);
            }
        }
        peakTriangles=std::max(peakTriangles,triBytes);
        sum.base+=delta;
        return sum;
    }

public:
    std::vector<Light> solve(const World& w,const Camera& c,const std::vector<Pixel>& sites,
                             const std::vector<joint::Input>& rows,const std::vector<bool>& hard,
                             const std::vector<boundary::Cell>& audit,auto&& edgeAt){
        namespace rd=joint::rank_detail;
        namespace sd=joint::sparse_detail;
        using moments::cone::Cone;
        check(rows.size()==sites.size()&&hard.size()==sites.size()&&audit.size()==sites.size(),
              "selective input size");
        std::vector<Light> out(sites.size());
        std::vector<Pixel> keys;
        std::vector<int> back;
        for(size_t i=0;i<sites.size();++i){
            ++scans;
            if(rows[i].screen.a==1)continue;
            const auto& row=rows[i];
            check(!row.cut&&row.line.x==0&&row.line.y==0&&row.line.b<0,"expected clear line");
            keys.push_back(sites[i]);back.push_back(int(i));
        }
        peakLight=std::max(peakLight,out.capacity()*sizeof(Light));
        peakMap=std::max(peakMap,keys.capacity()*sizeof(Pixel)+back.capacity()*sizeof(int));
        if(keys.empty())return out;
        // Same rank/event walk as joint::Ranked, consuming each slot
        // immediately rather than retaining its cut until end-of-pose.
        rd::Grid grid(keys,dispatch.traffic);
        auto& bill=dispatch.bill;
        auto& d=bill.query;
        auto& g=d.geometry;
        ++d.poses;d.slots+=long(keys.size());
        Cone global(c,{0,0});
        auto visit=[&](auto&& self,int idx)->void{
            const auto& node=w.tree[idx];
            ++g.boxes;
            if(!grid.intersects(bill.canonical.node(node.box,c)))return;
            if(node.right){self(self,idx+1);self(self,node.right);return;}
            for(int j=node.begin;j<node.end;++j){
                ++g.leaves;
                int id=w.indices[j];
                rd::emit(c,global,w.triangles[id],id,grid,bill);
            }
        };
        visit(visit,0);
        std::vector<sd::Raw> raw;
        for(int y=grid.t;y<grid.b;y=grid.next[y+1]){
            auto& active=grid.active;
            active.clear();
            for(int k=grid.row[y].first;k<grid.row[y].last;++k){
                std::erase_if(active,[&](int j){++d.activeTests;return grid.spans[j].end<=k;});
                const auto& slot=grid.slots[k];
                for(int j=slot.head;j>=0;j=grid.spans[j].next)active.push_back(j);
                d.peakActive=std::max(d.peakActive,long(active.size()));
                ++g.pixels;
                int i=back[slot.site];
                Cone local(c,sites[i]);
                raw.clear();
                for(int j:active){
                    int id=grid.spans[j].id;
                    ++bill.work.setups;
                    raw.push_back(sd::setup(local,c.eye,w.triangles[id],id));
                }
                auto edges=hard[i]?edgeAt(i):boundary::Edges{};
                check(hard[i]==!edges.empty(),"selective edge mismatch");
                out[i]=pixel(w,c,sites[i],raw,edges,audit[i]);
            }
        }
        d.peakQueue=std::max(d.peakQueue,grid.payload());
        bill.work.rawBytes=std::max(bill.work.rawBytes,long(raw.capacity()*sizeof(sd::Raw)));
        return out;
    }

    void print(const char* label,int frame,const Curvature& ref)const{
        check(verified==ref.poses&&verified==dispatch.traffic.inputs&&anchors.calls==ref.owners&&
              anchors.lit==ref.anchors.lit&&anchors.metal==ref.anchors.metal&&anchors.sky==ref.sky&&
              integral.sites==ref.hardPoses&&boundaryCost.requests==ref.hardPoses&&
              selected==ref.selected&&selectedHard==ref.selectedHard&&uncertain==ref.uncertain&&
              selectedPoses==ref.selectedPoses&&hardPoses==ref.hardSelectedPoses&&
              triangles==ref.qTriangles&&hardTriangles==ref.qHard&&nodes.calls==3*triangles&&
              boundaryCost.emitted==hardPieces+filtered+bypassed&&
              partition.triangles==triangles,"selective Q2 accounting");
        std::cout<<"curvatureSelective arm="<<label<<" frame="<<frame<<" scans="<<scans
            <<" verifiedLight="<<verified<<" anchors="<<anchors.calls
            <<" gateNormalRebuilds="<<anchors.metal-ref.litMetal<<" cornerDots="<<gateDots
            <<" uncertain="<<uncertain<<" selectedOwners="<<selected<<" selectedHard="<<selectedHard
            <<" selectedPoses="<<selectedPoses<<" selectedHardPoses="<<hardPoses
            <<" keptAnchorsWithoutShape="<<held<<" triangles="<<triangles
            <<" boundaryTriangles="<<hardTriangles<<" qNodes="<<nodes.calls
            <<" refPartitionTriangles="<<ref.partition.triangles<<" splits="<<partition.splits
            <<" refSplits="<<ref.partition.splits<<" negative="<<partition.negative
            <<" maxNegativeLoss="<<partition.worstLoss<<" maxTiles="<<partition.maxTiles<<'\n';
        std::cout<<"curvatureSelectiveRings constantEmit="<<constant.source
            <<" constantSquares="<<squares<<" constantTurns="<<constant.turns
            <<" constantFanTests="<<constant.fans<<" boundaryAll="<<boundaryCost.emitted
            <<" boundaryAllVertices="<<boundaryCost.vertices<<" boundaryTurns="<<boundaryCost.turns
            <<" boundaryFanTests="<<boundaryCost.fans<<" boundaryFilterTests="<<tests
            <<" boundaryFiltered="<<filtered<<" boundaryBypassed="<<bypassed
            <<" partitionPieces="<<pieces<<" boundaryPieces="<<hardPieces
            <<" partitionVertices="<<vertices<<" boundaryVertices="<<hardVertices
            <<" edgeCopies="<<edgeCopies<<'\n';
        // Independent component capacities at handoff, not allocation
        // high water (maps, temporary clips and allocator not included).
        std::cout<<"curvatureSelectiveCapacity peakMap="<<peakMap<<" peakLights="<<peakLight
            <<" peakExportedRings="<<peakRings<<" peakSelection="<<peakSelection<<" peakEdges="<<peakEdges
            <<" peakTriangleVectors="<<peakTriangles<<" fixed="<<sizeof(*this)<<'\n';
        dispatch.print();integral.print();
        anchors.print("selectiveAnchor");nodes.print("selectiveQ2");
    }
};

inline void selectiveControls(){
    // Two disconnected selected rear fragments and a rejected foreground.
    // Reversing the gate must not replace their union by a full square.
    using joint::sparse_detail::Raw;
    Raw rear{0,{0,0,.25},{},true},bar{1,{0,0,.5},{},false};
    bar.wall[0]={1,0,-.25};bar.wall[1]={-1,0,.75};
    Selective probe;
    auto inspect=[&](std::vector<Raw> raw,int id,size_t expected){
        boundary::Cell cell;
        probe.clear(raw,cell,[&](const moments::Part& a){return a.face==id;});
        check(cell.pieces.size()==expected,"selective constant pieces");
        for(const auto& r:cell.pieces)check(r.face==id,"selective rejected face");
        bool uniform=false;
        joint::sparse_detail::Stats stats;
        auto fresh=joint::sparse_detail::collect(raw,{0,0,-1},stats,uniform);
        check(uniform==cell.uniform&&joint::sameCut(fresh,cell.cut),"selective synthetic cut drift");
    };
    inspect({rear,bar},0,2);inspect({rear,bar},1,1);
    inspect({rear},1,0);inspect({rear},0,1);
    Light zero,bad;
    bad.gain=-0.;
    bool refused=false;
    try{probe.compare(zero,bad);}catch(const std::runtime_error&){refused=true;}
    check(refused,"selective comparison missed signed zero");
    std::cout<<"curvatureSelectiveControls disconnected=1 constant=1 noSelection=1 signedZero=1\n";
}
} // namespace room::parallax
