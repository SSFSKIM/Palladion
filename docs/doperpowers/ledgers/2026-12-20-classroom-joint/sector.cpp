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
    long guards=0,reversed=0,balance=0;
    double maxRemoved=0,maxBalance=0;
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

    bool guard=false;
    R expected=0,removed=0;
    explicit Estimator(Bill& b,bool checked=false):bill(b),guard(checked){}
    void emit(const bd::Pieces& pieces,V a,V b,V c,V d,R weight){
        ++bill.emitted;
        if(guard){
            ++bill.guards;
            // The sectors are positive convex strips. Independently
            // price the uncut mass before looping over visible owners.
            expected+=(cross(b-a,c-a)+cross(c-a,d-a))*weight;
        }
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
                // A reversed triangle here is roundoff, not a signed
                // hole. Retain all positive terms, charge lost balance.
                if(guard&&twice<0){++bill.reversed;removed-=twice;continue;}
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
        if(guard){
            if(!(expected>0)){result.suspect=true;return result;}
            R drift=std::abs(2*z-expected)/expected,loss=removed/expected;
            bill.maxRemoved=std::max(bill.maxRemoved,double(loss));
            bill.maxBalance=std::max(bill.maxBalance,double(drift));
            if(!(drift+loss<=R(8e-6))){++bill.balance;result.suspect=true;}
        }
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
    void print(const char* label,bool includeWork=true)const{
        auto& b=work;
        cout<<"sectorScore "<<label<<" sites="<<b.sites<<" invalid="<<invalid
            <<" suspect="<<suspect<<" badZ="<<badZ<<" negative="<<negative<<" offPixel="<<offPixel
            <<" extra="<<ghost<<" extraPeak="<<peakGhost<<" missing="<<missing<<" missingPeak="<<peakMissing
            <<" relativeZ="<<peakZ<<" validOver1e-8="<<over<<" validL1="<<mass<<","<<first
            <<" worst="<<worst.first<<","<<worst.second<<'\n';
        if(includeWork)printWork(label);
    }
    void printWork(const char* label)const{
        auto& b=work;
        cout<<"sectorWork "<<label<<" sites="<<b.sites<<" edges="<<b.edges<<" flat="<<b.flat
            <<" wedges="<<b.wedges<<" scans="<<b.scans<<" sorts="<<b.sorts<<" spans="<<b.spans
            <<" crossed="<<b.crossed<<" negativeLevels="<<b.negative<<" emitted="<<b.emitted
            <<" pairs="<<b.pairs<<" sideTests="<<b.tests<<" crossings="<<b.crossings
            <<" triangles="<<b.triangles<<" scratch="<<b.scratch
            <<" checks="<<b.guards<<" reversed="<<b.reversed<<" removed="<<b.maxRemoved
            <<" balanceFail="<<b.balance<<" drift="<<b.maxBalance<<'\n';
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

inline bool physical(const bd::Mass& m){
    if(!(m.z>0&&std::isfinite(m.z)))return false;
    for(auto& [id,v]:m.weighted)
        if(!(v.mass>0&&std::isfinite(v.mass)&&v.first.x>=0&&v.first.x<=v.mass&&
             v.first.y>=0&&v.first.y<=v.mass))return false;
    return true;
}

// A collapsed clipping plane evaluates to 0 everywhere, so using a
// point-like ring as a mask can admit a second copy of a whole strip.
// Check before the first clip; large-area positive turns are cheap.
struct Guard {
    Meter fast,wide,score;
    long turns=0,early=0,late=0;
    bool narrow(const bd::Pieces& pieces){
        using F=Estimator<float>;
        for(auto& piece:pieces){
            auto& q=piece.polygon;
            for(size_t k=0;k<q.size();++k){
                ++turns;
                auto a=F::local(q[k]);
                auto u=F::local(q[(k+1)%q.size()])-a,v=F::local(q[(k+2)%q.size()])-a;
                // Roundoff scale for unit-square coordinates. Not
                // an area cutoff: ambiguous pieces go to binary64.
                float length=std::abs(u.x)+std::abs(u.y)+std::abs(v.x)+std::abs(v.y);
                if(!(F::cross(u,v)>4*std::numeric_limits<float>::epsilon()*length))return false;
            }
        }
        return true;
    }
    Answer solve(const bd::Edges& edges,const bd::Pieces& pieces){
        ++score.work.sites;
        if(!narrow(pieces))++early;
        else{
            auto a=Estimator<float>(fast.work,true).solve(edges,pieces,true);
            if(!a.suspect&&physical(a.m))return a;
            ++late;
        }
        return Estimator<double>(wide.work,true).solve(edges,pieces,true);
    }
    void print()const{
        check(early+fast.work.sites==score.work.sites&&early+late==wide.work.sites,"sector charges");
        cout<<"sectorGuard turns="<<turns<<" early="<<early<<" late="<<late<<'\n';
        score.print("adaptive",false);fast.printWork("attempt32");wide.printWork("attempt64");
    }
};

inline void collapsed(){
    // A 2^-60 owner inside an opaque area. Its four corners all
    // become (.5,.5) at f32. Transmission is 1 for x>=.75 only.
    auto box=[](int id,double x,double y,double r,double b){
        return bd::Piece{id,{{x,y},{r,y},{r,b},{x,b}}};
    };
    double r=.5+0x1p-30;
    bd::Pieces pieces{box(0,0,0,.5,1),box(1,r,0,1,1),box(2,.5,0,r,.5),
                      box(3,.5,.5,r,r),box(4,.5,r,r,1)};
    bd::Edges edges{{{1,0},{1,1},1},{{1,1},{.75,1},1},{{.75,1},{.75,0},1}};
    Guard test;
    Bill work;
    auto before=Estimator<float>(work).solve(edges,pieces,true);
    auto result=test.solve(edges,pieces);
    double wrong=before.m.weighted.at(3).mass/before.m.z;
    check(wrong>.49&&test.early==1&&physical(result.m)&&!result.suspect&&
          std::abs(result.m.z-.25)<1e-12&&!result.m.weighted.count(3),"collapsed mask control");
    cout<<"sectorCollapsed beforeZ="<<before.m.z<<" hiddenShare="<<wrong
        <<" afterZ="<<result.m.z<<" early="<<test.early<<'\n';
}

inline void stress(){
    collapsed();
    // Three distinct owners. A distant corner is the ONLY transmitted
    // region. Each of the other two receives opposing large fan terms.
    auto strip=[](int id,double l,double r){
        return bd::Piece{id,{{l,0},{r,0},{r,1},{l,1}}};
    };
    bd::Pieces pieces{strip(3,0,.31),strip(7,.31,.71),strip(-1,.71,1)};
    Trial trial;
    Guard guard;
    for(int k:{4,12,20,23,24,25,28,36,47}){
        double h=std::ldexp(1.,-k);
        md::P a{1-h,1},b{1,1-h},c{1,1};
        bd::Edges edges{{a,b,1},{b,c,1},{c,a,1}};
        bd::Mass truth{};
        truth.z=h*h*.5;
        double u=1-h/3;
        truth.weighted[-1]={truth.z,{truth.z*u,truth.z*u}};
        auto estimates=trial.solve(edges,pieces);
        auto safe=guard.solve(edges,pieces);
        guard.score.compare(safe,truth,{k,0});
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
    guard.print();
}

// After all admission decisions. Reconstruct the reported outlier's
// complete shutter using the unchanged baseline on non-hard poses.
struct Witness {
    array<ink::State,8> states{};
    array<array<Light,8>,3> rows{};
    array<bool,3> valid{true,true,true};
    LightBill shades;
    joint::Work common;
    int steps=0;

    void add(const World& w,const Camera& c,Pixel p,int j,const link::Decoded& d,
             const bd::Cell& cell,const Answer& old,const Answer& safe,const joint::FieldTruth& ref,
             bool early,bool late){
        ++steps;states[j]=d.screen;rows[2][j]=ref.high;
        if(d.screen.a==1)return;
        check(ref.valid,"witness needs positive transmission");
        if(cell.pieces.empty()){
            joint::Sample s;
            joint::consume(joint::Move,w,c,p,d,&cell.cut,false,common,s);
            rows[0][j]=rows[1][j]=s.v[joint::Move];
            return;
        }
        cout<<"sectorWitness t="<<c.frame<<" j="<<j<<" alpha="<<d.screen.a
            <<" oldPhysical="<<physical(old.m)<<" early="<<early<<" late="<<late
            <<" zOldSafeTrue="<<old.m.z<<","<<safe.m.z<<","<<ref.z<<'\n';
        using F=Estimator<float>;
        for(auto& piece:cell.pieces){
            auto& q=piece.polygon;
            auto origin=F::local(q[0]);
            int distinct=0;
            float area=0;
            for(size_t i=0;i<q.size();++i){
                auto b=F::local(q[i]),e=F::local(q[(i+1)%q.size()]);
                distinct+=b.x!=e.x||b.y!=e.y;
                area+=.5f*F::cross(b-origin,e-origin);
            }
            auto share=[&](auto& m,double z){
                auto it=m.find(piece.face);
                return it==m.end()?0.:it->second.mass/z;
            };
            cout<<"sectorMask face="<<piece.face<<" edges32="<<distinct
                <<" area64="<<md::area(q)<<" area32="<<area<<" ownerShareOldSafeTrue="
                <<share(old.m.weighted,old.m.z)<<","<<share(safe.m.weighted,safe.m.z)
                <<","<<share(ref.weighted,ref.z)<<" vertices=";
            for(auto v:q)cout<<v.x<<","<<v.y<<"/";
            cout<<" vertices32=";
            for(auto v:q)cout<<float(v.x)<<","<<float(v.y)<<"/";
            cout<<'\n';
        }
        for(int k=0;k<2;++k){
            auto& answer=k?safe:old;
            auto& m=answer.m;
            if(!physical(m)||answer.suspect){valid[k]=false;continue;}
            for(auto& [id,v]:m.weighted){
                auto center=v.first*(1/v.mass);
                rows[k][j].add(radiance(w,c,id,md::rayAt(c,p,center),shades),v.mass/m.z);
            }
        }
    }
    void print(int f)const{
        if(!steps)return;
        check(steps==8,"witness missing poses");
        ink::RunBill audit;
        auto ref=ink::batch(states,rows[2],audit);
        cout<<"sectorDisplay f="<<f<<" p=1745,557 high="<<ref.base.x<<","<<ref.base.y<<","<<ref.base.z
            <<" auditCalls="<<common.light.calls+shades.calls;
        for(int k=0;k<2;++k){
            cout<<(k?" adaptive=":" original=");
            if(!valid[k]){cout<<"invalid";continue;}
            auto v=ink::batch(states,rows[k],audit);
            cout<<v.base.x<<","<<v.base.y<<","<<v.base.z<<" peak="<<peak(v.base-ref.base)
                <<" different="<<lighting::differs(v.base,ref.base);
        }
        cout<<'\n';
    }
};

// Only the replay harness reads Step or runs the high-order reference.
// Preserve the prior 1,064-step population to isolate arithmetic.
inline void replay(const World& w,const film::Pair& pair){
    md::Window win(Set(pair.sites.begin(),pair.sites.end()));
    check(win.sites==pair.sites,"changed sector site order");
    Trial all;
    Guard guard;
    Witness witness[2];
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
        for(size_t i=0;i<n;++i){
            auto p=win.sites[i];
            bool trace=pair.first==200&&p==Pixel{1745,557};
            if(!hard[i]&&!trace)continue;
            auto ne=guard.early,nl=guard.late;
            array<Answer,4> results{};
            Answer adaptive;
            if(hard[i]){
                results=all.solve(input[i],cells.at(i).pieces);
                adaptive=guard.solve(input[i],cells.at(i).pieces);
            }
            auto ref=audit.solve(w,c,p,bins[i],pair.step(i,f,j));
            if(trace)witness[f].add(w,c,p,j,rows[i],cells[i],results[1],adaptive,ref,
                                    guard.early!=ne,guard.late!=nl);
            if(!hard[i])continue;
            check(ref.valid,"missing solved transmission");
            all.compare(results,{ref.z,ref.weighted},p);
            guard.score.compare(adaptive,{ref.z,ref.weighted},p);
            if(!physical(results[1].m)||!physical(results[3].m)||!physical(adaptive.m)||adaptive.suspect)
                cout<<"sectorFault p="<<p.first<<","<<p.second<<" t="<<c.frame
                    <<" valid32="<<physical(results[1].m)<<" valid64="<<physical(results[3].m)
                    <<" early="<<(guard.early!=ne)<<" late="<<(guard.late!=nl)
                    <<" validAdaptive="<<physical(adaptive.m)<<" suspect="<<adaptive.suspect<<'\n';
        }
    }
    check(all.bill[0].work.sites==(pair.first==200?984:80),"changed sector cohort");
    all.print("replay");
    guard.print();
    for(int f=0;f<2;++f)witness[f].print(59+f);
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
