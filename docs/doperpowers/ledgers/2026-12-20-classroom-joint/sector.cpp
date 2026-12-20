// Private numerical discriminator only. Replays cbb57ca9b's exact hard
// population, not the independent direct producer. NovaZeeke's Japanese
// Classroom via Benedikt Bitterli (CC BY 3.0). Keep original notice at
// 01fd2283d:perf/c11/library/classroom/LICENSE.txt and AgX licence.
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
#include "checks.h"
#include "stockref.h"
#include "stock.h"
#include "film.h"
#include "fieldref.h"
#include "interface.h"
#include "../../../../perf/c11/pq_incremental/n1/wire.h"
#include "polygons.h"

namespace room::sector {
namespace bd=boundary;
namespace md=motion_detail;
using std::cout;
using std::vector;
using std::array;

struct Bill {
    long sites=0,edges=0,flat=0,wedges=0,scans=0,sorts=0,spans=0,crossed=0,negative=0;
    long emitted=0,pairs=0,tests=0,crossings=0,triangles=0;
    size_t scratch=0;
};
struct Answer {
    bd::Mass m{};
    bool suspect=false;
};

// Both paths have the same input narrowing, clipping, determinant,
// accumulation and output rounding. No wider scalar in the estimator.
template<class R> struct Estimator {
    struct V {
        R x=0,y=0;
        V operator+(V b)const{return {x+b.x,y+b.y};}
        V operator-(V b)const{return {x-b.x,y-b.y};}
        V operator*(R k)const{return {x*k,y*k};}
    };
    static V local(md::P p){return {R(p.x),R(p.y)};}
    static R cross(V a,V b){
        R p=a.y*b.x;
        return std::fma(a.x,b.y,-p)+std::fma(-a.y,b.x,p);
    }
    struct Segment {V a,b;R jump;};
    struct Sum {R m=0,x=0,y=0;};
    using Ring=vector<V>;
    Ring rays,q,next;
    vector<Segment> walls,active;
    std::map<int,Sum> sums;
    bool suspect=false;
    Bill& bill;

    explicit Estimator(Bill& b):bill(b){}
    void emit(const bd::Pieces& pieces,V a,V b,V c,V d,R weight){
        ++bill.emitted;
        for(const auto& piece:pieces){
            ++bill.pairs;
            q={a,b,c,d};
            V start=local(piece.polygon.back());
            for(auto raw:piece.polygon){
                if(q.size()<3)break;
                V end=local(raw),line=end-start,prev=q.back();
                R old=cross(line,prev-start);
                next.clear();
                for(auto p:q){
                    ++bill.tests;
                    R now=cross(line,p-start);
                    if((old<0&&now>0)||(old>0&&now<0)){
                        ++bill.crossings;
                        next.push_back(std::abs(old)<std::abs(now)
                            ?prev+(p-prev)*(old/(old-now)):p+(prev-p)*(now/(now-old)));
                    }
                    if(now>=0)next.push_back(p);
                    old=now;prev=p;
                }
                next.swap(q);start=end;
            }
            auto& sum=sums[piece.face];
            for(size_t k=2;k<q.size();++k){
                ++bill.triangles;
                R twice=cross(q[k-1]-q[0],q[k]-q[0])*weight;
                V v=q[0]+q[k-1]+q[k];
                sum.m+=twice;sum.x+=twice*v.x;sum.y+=twice*v.y;
            }
            bill.scratch=std::max(bill.scratch,(q.capacity()+next.capacity()+rays.capacity())*sizeof(V)
                                   +(walls.capacity()+active.capacity())*sizeof(Segment));
        }
    }
    static V at(Segment w,V r){
        R u=cross(w.a,r),v=cross(r,w.b);
        if(u==0)return w.a;
        if(v==0)return w.b;
        return u<v?w.a+(w.b-w.a)*(u/(u+v)):w.b+(w.a-w.b)*(v/(u+v));
    }
    static R radius(V v){return v.x+v.y;}
    void sweep(const bd::Pieces& pieces){
        // First quadrant. Radial edges need no jump: each open wedge
        // gets its own T from the outside. Never extrapolate across a ray.
        std::sort(rays.begin(),rays.end(),[&](V a,V b){++bill.sorts;return cross(a,b)>0;});
        for(size_t i=1;i<rays.size();++i){
            V l=rays[i-1],r=rays[i];
            if(cross(l,r)<=0)continue;
            ++bill.wedges;
            active.clear();
            for(auto w:walls){
                ++bill.scans;
                if(cross(w.a,l)>=0&&cross(r,w.b)>=0)
                    active.push_back({at(w,l),at(w,r),w.jump});
            }
            std::sort(active.begin(),active.end(),[&](Segment x,Segment y){
                ++bill.sorts;
                R a=radius(x.a),b=radius(y.a);
                return a==b?radius(x.b)>radius(y.b):a>b;
            });
            R t=0;
            for(size_t k=0;k<active.size();++k){
                ++bill.spans;
                auto outer=active[k];
                auto inner=k+1<active.size()?active[k+1]:Segment{};
                t+=outer.jump;
                if(radius(outer.b)<radius(inner.b)){
                    ++bill.crossed;suspect=true; // inconsistent radial ordering
                }
                if(outer.a.x==inner.a.x&&outer.a.y==inner.a.y&&
                   outer.b.x==inner.b.x&&outer.b.y==inner.b.y)continue;
                if(t<0){++bill.negative;suspect=true;}
                if(t>0)emit(pieces,inner.a,outer.a,outer.b,inner.b,t);
            }
        }
    }
    Answer solve(const bd::Edges& input,const bd::Pieces& pieces,bool sector){
        ++bill.sites;
        for(auto& edge:input){
            ++bill.edges;
            V a=local(edge.a),b=local(edge.b);
            R sign=cross(a,b),w=R(edge.weight);
            if(sign==0||w==0){++bill.flat;suspect=true;continue;}
            if(sign<0){std::swap(a,b);w=-w;}
            if(sector){
                rays.push_back(a);rays.push_back(b);
                walls.push_back({a,b,w});
            }else emit(pieces,{},a,b,{},w);
        }
        if(sector)sweep(pieces);
        Answer result;
        result.suspect=suspect;
        R z=0;
        for(auto& [id,s]:sums){
            if(s.m==0&&s.x==0&&s.y==0)continue;
            auto& m=result.m.weighted[id];
            m.mass=s.m/2;m.first={s.x/6,s.y/6};
            z+=s.m/2;
        }
        result.m.z=z;
        return result;
    }
};

// Audit only. Keep even invalid site counts visible, and do not
// silently project a signed sliver or use a full-field fallback.
struct Meter {
    Bill work;
    long invalid=0,suspect=0,negative=0,offPixel=0,ghost=0,missing=0,over=0,badZ=0;
    double peakGhost=0,peakMissing=0,peakZ=0,mass=0,first=0;
    Pixel worst{};
    void compare(const Answer& a,const bd::Mass& ref,Pixel p){
        auto& m=a.m;
        suspect+=a.suspect;
        bool usable=m.z>0&&std::isfinite(m.z);
        badZ+=!usable;
        for(auto& [id,v]:m.weighted){
            bool neg=v.mass<=0;
            bool out=!std::isfinite(v.mass+v.first.x+v.first.y)||
                     v.first.x<0||v.first.y<0||v.first.x>v.mass||v.first.y>v.mass;
            negative+=neg;offPixel+=!neg&&out;
            if(neg||out)usable=false;
            if(v.mass>0&&!ref.weighted.count(id)){
                ++ghost;peakGhost=std::max(peakGhost,v.mass/ref.z);
            }
        }
        for(auto& [id,v]:ref.weighted){
            auto it=m.weighted.find(id);
            if(it==m.weighted.end()||it->second.mass<=0){
                ++missing;peakMissing=std::max(peakMissing,v.mass/ref.z);
            }
        }
        invalid+=!usable;
        if(std::isfinite(m.z))peakZ=std::max(peakZ,std::abs(m.z-ref.z)/ref.z);
        if(!usable)return;
        joint::field_detail::Errors e;
        e.compare(m.weighted,m.z,ref.weighted,ref.z);
        if(std::max(e.area,e.first)>std::max(mass,first))worst=p;
        mass=std::max(mass,e.area);first=std::max(first,e.first);
        over+=std::max(e.area,e.first)>1e-8;
    }
    void print(const char* label)const{
        auto& b=work;
        cout<<"sectorScore "<<label<<" sites="<<b.sites<<" invalid="<<invalid
            <<" suspect="<<suspect<<" badZ="<<badZ<<" negative="<<negative<<" offPixel="<<offPixel
            <<" extra="<<ghost<<" extraPeak="<<peakGhost<<" missing="<<missing<<" missingPeak="<<peakMissing
            <<" relativeZ="<<peakZ<<" validOver1e-8="<<over<<" validL1="<<mass<<","<<first
            <<" worst="<<worst.first<<","<<worst.second<<'\n';
        cout<<"sectorWork "<<label<<" edges="<<b.edges<<" flat="<<b.flat
            <<" wedges="<<b.wedges<<" scans="<<b.scans<<" sorts="<<b.sorts<<" spans="<<b.spans
            <<" crossed="<<b.crossed<<" negativeLevels="<<b.negative<<" emitted="<<b.emitted
            <<" pairs="<<b.pairs<<" sideTests="<<b.tests<<" crossings="<<b.crossings
            <<" triangles="<<b.triangles<<" scratch="<<b.scratch<<'\n';
    }
};
struct Trial {
    Meter bill[4];
    array<Answer,4> solve(const bd::Edges& e,const bd::Pieces& pieces){
        return {Estimator<float>(bill[0].work).solve(e,pieces,false),
                Estimator<float>(bill[1].work).solve(e,pieces,true),
                Estimator<double>(bill[2].work).solve(e,pieces,false),
                Estimator<double>(bill[3].work).solve(e,pieces,true)};
    }
    void compare(const array<Answer,4>& a,const bd::Mass& ref,Pixel p){
        for(int i=0;i<4;++i)bill[i].compare(a[i],ref,p);
    }
    void print(const char* name)const{
        cout<<"sectorSet "<<name<<'\n';
        const char* labels[]{"fan32","sectors32","fan64","sectors64"};
        for(int i=0;i<4;++i)bill[i].print(labels[i]);
    }
};

inline void stress(){
    // Three distinct owners. A distant corner is the ONLY transmitted
    // region. Each of the other two receives opposing large fan terms.
    auto strip=[](int id,double l,double r){
        return bd::Piece{id,{{l,0},{r,0},{r,1},{l,1}}};
    };
    bd::Pieces pieces{strip(3,0,.31),strip(7,.31,.71),strip(-1,.71,1)};
    Trial trial;
    for(int k:{4,12,20,23,24,25,28,36,47}){
        double h=std::ldexp(1.,-k);
        md::P a{1-h,1},b{1,1-h},c{1,1};
        bd::Edges edges{{a,b,1},{b,c,1},{c,a,1}};
        bd::Mass truth{};
        truth.z=h*h*.5;
        double u=1-h/3;
        truth.weighted[-1]={truth.z,{truth.z*u,truth.z*u}};
        auto estimates=trial.solve(edges,pieces);
        trial.compare(estimates,truth,{k,0});
        cout<<"sectorCap exponent="<<k<<" z="<<truth.z;
        for(auto& result:estimates){
            auto& m=result.m;
            double ghost=0;
            for(auto& [id,v]:m.weighted)if(id!=-1)ghost+=std::max(0.,v.mass);
            auto sky=m.weighted.find(-1);
            double gap=-1;
            if(sky!=m.weighted.end()&&sky->second.mass>0){
                auto& s=sky->second;
                gap=std::max(std::abs(s.first.x/s.mass-u),std::abs(s.first.y/s.mass-u));
            }
            cout<<" result="<<m.z/truth.z<<","<<ghost/truth.z<<","<<gap;
        }
        cout<<'\n';
        if(k==23){
            auto& r=estimates[3].m;
            check(r.weighted.size()==1&&std::abs(r.z/truth.z-1)<1e-8&&
                  std::abs(r.weighted.at(-1).first.x/r.z-u)<1e-8&&
                  std::abs(r.weighted.at(-1).first.y/r.z-u)<1e-8,"lost far corner in sectors");
        }
    }
    trial.print("caps");
}

// Only the replay harness reads Step or runs the high-order reference.
// Preserve the prior 1,064-step population to isolate arithmetic.
inline void replay(const World& w,const film::Pair& pair){
    md::Window win(Set(pair.sites.begin(),pair.sites.end()));
    check(win.sites==pair.sites,"changed sector site order");
    Trial all;
    bd::Geometry geometry;
    joint::FieldRef audit;
    size_t n=pair.sites.size();
    for(int f=0;f<2;++f)for(int j=0;j<8;++j){
        using K=pqfilm::Kind;
        auto tick=timing::node(timing::Mid,j);
        Camera c(59+f+double(tick.ticks)/timing::length);
        vector<link::Decoded> rows;
        vector<bool> hard;
        vector<bd::Edges> input(n);
        for(size_t i=0;i<n;++i){
            auto& s=pair.step(i,f,j);
            rows.push_back(pair.read(i,f,j));
            bool complex=s.kind==K::Complex||s.kind==K::Uncertain;
            hard.push_back(complex&&rows.back().screen.a<1&&
                std::any_of(s.cells.begin(),s.cells.end(),[](auto& cell){return cell.t>0;}));
            if(hard.back()){
                bd::Wire wire;wire.send(s);input[i]=wire.read();
                check(!input[i].empty(),"lost sector packet");
            }
        }
        auto cells=geometry.solve(w,c,win.sites,rows,hard);
        auto bins=win.project(w,c,audit.geometry);
        for(size_t i=0;i<n;++i)if(hard[i]){
            auto p=win.sites[i];
            auto results=all.solve(input[i],cells.at(i).pieces);
            auto ref=audit.solve(w,c,p,bins[i],pair.step(i,f,j));
            check(ref.valid,"missing solved transmission");
            all.compare(results,{ref.z,ref.weighted},p);
        }
    }
    check(all.bill[0].work.sites==(pair.first==200?984:80),"changed sector cohort");
    all.print("replay");
    geometry.print();audit.print();
}
} // namespace room::sector

int main(int argc,char** argv)try{
    std::cout<<std::setprecision(15);
    room::check(argc==2,"expected film file or --caps");
    room::sector::stress();
    if(std::string(argv[1])!="--caps"){
        const room::film::Pair pair(argv[1]);
        const room::World w(std::cin);
        std::cout<<"sectorPair first="<<pair.first<<std::endl;
        room::sector::replay(w,pair);
    }
    std::cout<<"PASS sector\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL sector: "<<e.what()<<'\n';
    return 1;
}
