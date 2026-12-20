// NovaZeeke's Japanese Classroom, CC BY 3.0; Mitsuba version by
// Benedikt Bitterli. Stage the credited conversion including LICENSE.txt.
// Private CPU discriminator, no native path or timing.
#include "../2026-12-20-classroom/room.h"
#include "../2026-12-20-classroom/index.h"
#include "../2026-12-20-classroom/light.h"
#include "../2026-12-20-classroom/motion.h"
#include "../2026-12-20-classroom-clock/clock.h"
#include "../2026-12-20-classroom-moments/geometry.h"
#include "../2026-12-20-classroom-moments/illumination.h"
#include "../2026-12-20-classroom-pool/batch.h"
#include "../2026-12-20-classroom-pool/response.h"
#include "../2026-12-20-classroom-pool/schedule.h"
#include "../2026-12-20-classroom-time/picks.h"
#include "../2026-12-20-classroom-ink/transfer.h"
#include "../2026-12-20-classroom-ink/cut.h"
#include "../2026-12-20-classroom-ink/plane.h"
#include "../2026-12-20-classroom-ink/reference.h"
#include "../2026-12-20-classroom-ink/measure.h"
#include "../2026-12-20-classroom-ink/evaluate.h"
#include "../2026-12-20-classroom-ink/compare.h"

#include "link.h"
#include "sparse.h"
#include "consume.h"
#include "interface.h"
#include "beam.h"
#include "polygons.h"
#include "integral.h"
#include "directscore.h"
#include "directpath.h"
#ifdef PLD_CHAIR_GLINT
#include "chair-glint.h"
#endif
#include "quality-score.h"
#include "centroid-quadrature.h"

namespace room::centroid {
using std::string;
constexpr int All=Rules,FixedSpec=Rules+1,Arms=Rules+2;
enum : unsigned {Boundary=1,Mixed=2,LitMetal=4,Grazing=8};
#ifdef PLD_CHAIR_GLINT
constexpr unsigned Chair=16;
constexpr Pixel crossing{926,421};
#endif
using Change=array<V,Arms>;
struct PointLight {V total,diffuse;};

// Use radiance itself for the comparison. Also integrate just the
// diffuse correction to hold specular fixed at its centroid. Constant
// environment cancels face-wise; all samples stay on this face even
// for a disconnected owner whose centroid is behind another object.
struct Surface {
    const World& w;
    const Camera& c;
    Pixel pixel;
    int face;
    illumination_detail::Material m;
    V raw,n;
    double minNV=1;
    bool flipped=false;
    Surface(const World& world,const Camera& camera,Pixel p,int id)
        :w(world),c(camera),pixel(p),face(id),m(w.meshes.at(w.triangles.at(id).mesh)){
        auto& t=w.triangles.at(id);
        raw=cross(t.b-t.a,t.c-t.a);
        n=normalize(lighting::f32(normalize(raw)));
    }
    PointLight at(P p,LightBill& bill){
        V ray=md::rayAt(c,pixel,p),view=-normalize(ray);
        V normal=dot(raw,ray)>0?-n:n;
        const auto& r=lighting::rig();
        minNV=std::min(minNV,dot(normal,view));
        double nl=dot(normal,r.sun);
        V diffuse{};
        if(nl>0){
            double vh=std::clamp(dot(view,normalize(view+r.sun)),0.,1.);
            V f=m.f0+(lighting::one-m.f0)*std::pow(1-vh,5);
            diffuse=((lighting::one-f)*m.diff/lighting::pi)*r.energy*nl;
        }
        V total=radiance(w,c,face,ray,bill).base;
        check(std::isfinite(dot2(total)+dot2(diffuse)),"nonfinite light node");
        return {total,diffuse};
    }
    void corner(P p,bool side){
        V ray=md::rayAt(c,pixel,p);
        flipped|=(dot(raw,ray)>0)!=side;
        minNV=std::min(minNV,std::abs(dot(n,normalize(ray))));
    }
};
struct Owner {int id;double mass;P center;};
#include "centroid-exact.h"
struct Study {
    Partition partition;
    Escalation audit;
    LightBill anchors,nodes;
    bt::Cost all;
    array<ink::RunBill,Arms> bills{};
    bd::Geometry standard,expanded;
    long visible=0,boundary=0,mixed=0,sky=0,litMetal=0,grazing=0,flips=0;
    long quadratureTriangles=0;
    double maxStep=0,maxSpec=0,maxTensor=0,maxRange=0,minNV=1;
    Pixel peakPixel{};
    int peakSlot=-1;
#ifdef PLD_CHAIR_GLINT
    long chairOwners=0,chairEdges=0,crossings=0;
    double chairMass=0,chairPeak=0;
#endif

    Change solve(const World& w,const Camera& c,Pixel p,int slot,const bd::Cell& cell,
                 const bd::Edges& edges,Light& original,unsigned& flags){
        ++visible;
        vector<Owner> owners;
        double z=1;
        if(edges.empty()){
            original=all.whole(w,c,p,cell.cut.whole);
            for(auto& r:cell.cut.whole)owners.push_back({r.face,r.mass,r.center});
        }else{
            ++boundary;flags|=Boundary;
            bd::Mass m{};
            original=all.apply(w,c,p,edges,cell.pieces,m);
            z=m.z;
            for(auto& [id,v]:m.weighted)owners.push_back({id,v.mass/z,
                {v.first.x/v.mass,v.first.y/v.mass}});
        }
        if(owners.size()>1){++mixed;flags|=Mixed;}
        long before=partition.negative;
        auto shapes=partition.build(cell.pieces,edges,z);
        double disputed=audit.audit(shapes,owners,z,cell.pieces,edges,p,slot,partition.negative!=before);
        double dm=0,df=0;
        for(auto o:owners){
            auto it=shapes.find(o.id);
            if(it==shapes.end()){
                check(disputed>0,"unreported missing support");
                dm+=o.mass;df+=o.mass*(std::abs(o.center.x)+std::abs(o.center.y));
                continue;
            }
            auto& r=it->second;
            double a=double(r.area/z);
            check(a>0&&o.mass>0&&std::isfinite(a+o.mass),"bad reference owner mass");
            dm+=std::abs(a-o.mass);
            df+=std::abs(double(r.x/z)-o.mass*o.center.x)+std::abs(double(r.y/z)-o.mass*o.center.y);
            partition.maxRatio=std::max(partition.maxRatio,std::abs(a-o.mass)/o.mass);
        }
        if(disputed>0){
            for(auto& [id,r]:shapes)
                if(std::none_of(owners.begin(),owners.end(),[&](Owner o){return o.id==id;})){
                    check(disputed>0,"unreported extra support");
                    dm+=double(r.area/z);df+=double((r.x+r.y)/z);
                }
        }
        partition.massL1=std::max(partition.massL1,dm);
        partition.firstL1=std::max(partition.firstL1,df);
        check(dm<1e-9&&df<1e-9,"light support drift");

        Change change{};
        for(auto o:owners){
            if(o.id<0){++sky;continue;}
            Surface face(w,c,p,o.id);
            auto litBefore=anchors.lit;
            auto center=face.at(o.center,anchors);
            if(anchors.lit!=litBefore&&face.m.rough==double(.32f)){++litMetal;flags|=LitMetal;}
            // A primary-only owner has no exact domain to sample. Hold
            // its anchor, and bound *every* possible missing correction
            // before emitting this step. Never call it a support match.
            if(!shapes.count(o.id))continue;
            const auto& r=shapes.at(o.id);
#ifdef PLD_CHAIR_GLINT
            V chairDelta{};
#endif
            bool side=dot(face.raw,md::rayAt(c,p,o.center))>0;
            for(auto t:r.triangles){
                ++quadratureTriangles;
                for(auto v:{t.a,t.b,t.c})face.corner(v,side);
                // The partition determines only the distribution *within*
                // this owner, never its All weight, opacity or sky share.
                double scale=o.mass*double(t.area/r.area);
                sample(t,[&](Rule k,P u,double coeff){
                    auto value=face.at(u,nodes);
                    auto d=value.total-center.total;
                    maxRange=std::max(maxRange,peak(d));
                    change[k]+=d*(scale*coeff);
#ifdef PLD_CHAIR_GLINT
                    if(k==Fine&&o.id==45550)chairDelta+=d*(scale*coeff);
#endif
                    if(k==Fine)change[FixedSpec]+=(value.diffuse-center.diffuse)*(scale*coeff);
                });
            }
#ifdef PLD_CHAIR_GLINT
            if(o.id==45550){
                flags|=Chair;
                ++chairOwners;chairEdges+=!edges.empty();chairMass+=o.mass;
                chairPeak=std::max(chairPeak,peak(chairDelta));
                if(p==crossing){
                    ++crossings;
                    cout<<"centroidChairPose slot="<<slot<<" mass="<<o.mass
                        <<" boundary="<<!edges.empty()<<" minNV="<<face.minNV
                        <<" peakSceneCorrection="<<peak(chairDelta)<<'\n';
                }
            }
#endif
            minNV=std::min(minNV,face.minNV);
            if(face.minNV<=1e-4||face.flipped){++grazing;flags|=Grazing;}
            flips+=face.flipped;
        }
        for(auto v:change)check(std::isfinite(dot2(v)),"nonfinite centroid correction");
        audit.bound(disputed,original,change);
        if(peak(change[Fine])>maxStep){
            maxStep=peak(change[Fine]);peakPixel=p;peakSlot=slot;
        }
        maxSpec=std::max(maxSpec,peak(change[Fine]-change[FixedSpec]));
        maxTensor=std::max(maxTensor,peak(change[Fine]-change[Tensor]));
        return change;
    }
    void print(const string& label)const{
        check(anchors.calls+sky==all.lights.calls&&nodes.calls==54*quadratureTriangles,
              "quadrature calls");
        cout<<"centroidScene "<<label<<" visible="<<visible<<" boundary="<<boundary
            <<" mixed="<<mixed<<" skyOwners="<<sky<<" anchors="<<anchors.calls
            <<" lit="<<anchors.lit<<" metal="<<anchors.metal<<" litMetal="<<litMetal
            <<" grazing="<<grazing<<" faceFlips="<<flips<<" minNV="<<minNV
            <<" shadedTriangles="<<quadratureTriangles<<" nodes="<<nodes.calls
            <<" nodeRange="<<maxRange<<" maxStep="<<maxStep<<" maxStepSpec="<<maxSpec
            <<" maxStepTensorGap="<<maxTensor<<" peakAt="<<peakPixel.first<<","<<peakPixel.second
            <<","<<peakSlot<<'\n';
        partition.print();
        audit.print();
#ifdef PLD_CHAIR_GLINT
        cout<<"centroidChair "<<label<<" positive="<<chairOwners<<" boundary="<<chairEdges
            <<" crossing="<<crossings<<" summedMass="<<chairMass<<" peakScene="<<chairPeak<<'\n';
#endif
        all.print(bt::All,visible,2*ql::count);
        for(int i=0;i<Arms;++i)
            check(bills[i].steps==16*ql::count&&bills[i].runs==bills[All].runs,"run drift");
    }
};

struct FrameScores {
    array<ql::Field,Arms> images;
    vector<unsigned> flags=vector<unsigned>(ql::count);
    FrameScores(){for(auto& f:images)f.resize(ql::count);}
    void print(const string& label)const{
        auto residual=ql::delta(images[All],images[Fine]);
        ql::report(label+" All-Fine",residual);
        auto subset=[&](const string& name,unsigned bit){
            ql::score(residual,[&](int i){return flags[i]&bit;}).value.print(label+" All-Fine "+name);
        };
        subset("boundary",Boundary);subset("mixed",Mixed);
        subset("litMetal",LitMetal);subset("grazing",Grazing);
#ifdef PLD_CHAIR_GLINT
        subset("face45550",Chair);
        auto near=[](int i){
            auto p=ql::pixel(i);
            return std::abs(p.first-crossing.first)<=1&&std::abs(p.second-crossing.second)<=1;
        };
        ql::score(residual,near).value.print(label+" All-Fine crossing3x3");
        ql::score(residual,[](int i){return ql::pixel(i)==crossing;}).value.print(label+" All-Fine crossing");
#endif
        for(auto [arm,name]:{std::pair{int(Q2)," Q2-Fine"},std::pair{int(Q5)," Q5-Fine"},
                             std::pair{int(Tensor)," Tensor-Fine"},std::pair{FixedSpec," FixedSpec-Fine"}}){
            auto d=ql::delta(images[arm],images[Fine]);
            ql::score(d,[](int){return true;}).value.print(label+name);
        }
    }
};
inline FrameScores difference(const FrameScores& a,const FrameScores& b){
    FrameScores out;
    for(int k=0;k<Arms;++k)out.images[k]=ql::delta(a.images[k],b.images[k]);
    for(int i=0;i<ql::count;++i)out.flags[i]=a.flags[i]|b.flags[i];
    return out;
}

using PairScores=array<FrameScores,2>;
inline PairScores render(const World& w,const char* path,const string& label){
    cout<<"centroidBegin "<<label<<std::endl;
    const beam::Pair src(path);
    check(src.first==200&&src.sites.size()==ql::count,"wrong centroid pair");
    for(int i=0;i<ql::count;++i)check(src.sites[i]==ql::pixel(i),"not the fixed crop");
    Study s;
    PairScores out;
    for(int f=0;f<2;++f){
        vector<array<ink::Runs,Arms>> stream(ql::count);
        for(int j=0;j<8;++j){
#ifdef PLD_CHAIR_GLINT
            Camera camera=room::glint::pose(w,f,j);
#else
            Camera camera=bt::pose(f,j);
#endif
            vector<joint::Input> rows;
            vector<bool> cut(ql::count),active(ql::count);
            for(int i=0;i<ql::count;++i){
                rows.push_back(src.read(i,f,j));
                auto type=src.step(i,f,j).type;
                active[i]=rows.back().screen.a<1;
                check(!active[i]||type!=pqbeam::Type::Zero,"visible zero in crop");
                cut[i]=active[i]&&type==pqbeam::Type::Boundary;
            }
            auto base=s.standard.solve(w,camera,src.sites,rows,cut);
            auto cells=s.expanded.solve(w,camera,src.sites,rows,active);
            for(int i=0;i<ql::count;++i)try{
                Light original;
                Change change{};
                if(active[i]){
                    check(joint::sameCut(base[i].cut,cells[i].cut)&&base[i].uniform==cells[i].uniform,
                          "retaining constant polygons changed visibility");
                    auto edges=src.edges(i,f,j);
                    check(cut[i]==!edges.empty(),"invalid decoded edges");
                    change=s.solve(w,camera,src.sites[i],8*f+j,cells[i],edges,original,out[f].flags[i]);
                }
                for(int k=0;k<Arms;++k){
                    Light x=original;
                    if(k!=All)x.base+=change[k];
                    stream[i][k].add(rows[i].screen,x,s.bills[k]);
                }
            }catch(const std::exception&){
                auto p=src.sites[i];
                std::cerr<<"centroid failure "<<label<<" p="<<p.first<<","<<p.second<<" f="<<f<<" j="<<j<<'\n';
                s.partition.print();throw;
            }
        }
        for(int i=0;i<ql::count;++i)for(int k=0;k<Arms;++k){
            auto& run=stream[i][k];
            auto v=run.finish(s.bills[k]);
            out[f].images[k][i]=ql::make(v.base,run.closedBase);
        }
    }
    s.all.runs=s.bills[All];
    s.print(label);
    return out;
}
inline void report(const PairScores& frames,const string& label){
    frames[0].print(label+" 200");
    frames[1].print(label+" 201");
    difference(frames[1],frames[0]).print(label+" 201-200");
}
inline void run(const World& w,char** argv){
    PairScores prev;
    for(int k=0;k<3;++k){
        string label(1,char('A'+k));
        auto current=render(w,argv[k+1],label);
        report(current,label);
        if(k){
            PairScores edit{difference(current[0],prev[0]),difference(current[1],prev[1])};
            report(edit,label+"-"+char('A'+k-1));
        }
        prev=std::move(current);
    }
}
} // namespace room::centroid

int main(int argc,char** argv)try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::check(argc==5,"use centroid-exact.py ./centroid COLD FRESH1 FRESH2 room.txt");
    room::quality::scoreControls();
    room::centroid::controls();
    room::centroid::boundControls();
    std::ifstream file(argv[4]);
    const room::World w(file);
#ifdef PLD_CHAIR_GLINT
    room::glint::admit(w);
#endif
    for(auto& m:w.meshes)room::check(room::peak(room::lighting::f32(m.color))<=2,"material bound");
    room::check(room::peak(room::lighting::rig().energy)<=3&&room::peak(room::lighting::rig().env)<=1,
                "rig bound");
    room::centroid::run(w,argv);
    std::cout<<"PASS centroid versions=3 revisions=2 scope=bounded-output\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL centroid: "<<e.what()<<'\n';
    return 1;
}
