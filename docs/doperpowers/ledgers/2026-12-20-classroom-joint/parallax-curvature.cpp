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
#include "time-resolve.h"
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
#include "revision-check.h"
#include "quality-score.h"
#include "chair-glint.h"
#include "time-camera.h"
#include "../../../../perf/c11/pq_incremental/n1/beam_time.h"
#include "time-panel.h"
#include "time-view.h"
#include "parallax-camera.h"
#include "parallax-curvature-light.h"
#include <optional>
#ifdef __linux__
#include <sys/resource.h>
#endif

namespace room::curvature_trial {
using std::array;
using std::cout;
using std::string;
using std::vector;
using sweep::count;
using sweep::height;
using sweep::pixel;
using sweep::duration;
using Reader=pqbeam::time::Reader;
using Reader48=pqbeam::time::Reader48;
namespace bt=beam_trial;
namespace q=quality;
enum Arm {All,Q2,Tensor,Fine,Arms};
constexpr const char* names[]{"All","litQ2","Tensor","Fine"};
enum : unsigned {Rail=1,Crossing=2,Boundary=4,Lit=8,NotClear=16};
struct Frame {
    array<q::Field,Arms> field;
    vector<unsigned> flags=vector<unsigned>(count);
    Frame(){for(auto& x:field)x.resize(count);}
};
using Pair=array<Frame,2>;

inline void clock(const Reader& src){
    check(src.tick(0,0)==200*duration&&pixel(0)==Pixel{918,344}&&pixel(89)==Pixel{918,433}&&
          pixel(90)==Pixel{919,344}&&pixel(count-1)==Pixel{933,433},"wrong panel");
    for(int f=0;f<2;++f)for(int j=0;j<128;++j){
        auto t=src.tick(f,j);
        check(t==(200+f)*duration+j*(duration/128)&&src.index(f,t)==j,"wrong SDK grid");
    }
    cout<<"curvatureClock sites="<<count<<" ticks=256 first="<<src.tick(0,0)
        <<" last="<<src.tick(1,127)<<" decodedBytes="<<src.bytes()<<'\n';
}
// The two left-edge grids intersect at 16 instants per frame. Check
// every packed word, label and signed edge bit, not just decoded colour.
inline void common(const Reader& src,const Reader48& extra){
    static_assert(duration%48==0);
    for(int f=0;f<2;++f){
        long checked=0,pilot=0,raw=0,owners=0,fields=0;
        for(int j=0;j<48;++j){
            auto tick=extra.tick(f,j);
            check(tick==(200+f)*duration+j*(duration/48)&&extra.index(f,tick)==j,
                  "wrong CLOCK48 grid");
            if(j%3)continue;
            int k=8*(j/3);
            check(src.tick(f,k)==tick&&src.index(f,tick)==k,"common instant drift");
            for(int i=0;i<count;++i){
                const auto& a=src.at(i,f,k);
                const auto& b=extra.at(i,f,j);
                ++checked;pilot+=j%2;
                raw+=a.raw!=b.raw;owners+=a.owner!=b.owner;fields+=!revision::sameField(a,b);
            }
        }
        cout<<"curvatureCommon frame="<<200+f<<" records="<<checked<<" nested8mid="<<pilot
            <<" wrongRaw="<<raw<<" wrongOwners="<<owners<<" wrongFields="<<fields
            <<" first="<<extra.tick(f,0)<<" last="<<extra.tick(f,47)
            <<" decodedBytes48="<<extra.bytes()<<std::endl;
        check(checked==16*count&&pilot==8*count&&!raw&&!owners&&!fields,"CLOCK48 record drift");
    }
}
inline bool exact(double a,double b){
    return std::bit_cast<std::uint64_t>(a)==std::bit_cast<std::uint64_t>(b);
}
inline void invariant(const Light& l,const Light& original){
    check(std::isfinite(dot2(l.base))&&exact(l.alpha,original.alpha)&&
          exact(l.target,original.target)&&exact(l.gain,original.gain),"changed weight or metadata");
    for(int k=0;k<3;++k)check(exact(l.edit[k],original.edit[k]),"changed non-base response");
}

// Standard discovery requests pieces only for nonopaque Boundary.
// Keep a separate bill for retaining Constant polygons as well. All
// shades the standard cut; no auxiliary cell may alter its result.
inline void render(const World& w,const auto& src,const vector<Pixel>& sites,
                   int f,int n,Frame& out){
    boundary::Geometry standard,expanded;
    bt::Cost cost;
    parallax::Curvature curve;
    parallax::Selective selective;
    array<ink::TimeBill,Arms> bills{};
    array<vector<ink::TimeRuns>,Arms> streams;
    for(auto& s:streams)s.assign(count,ink::TimeRuns(n));
    vector<joint::Input> rows(count);
    vector<bool> hard(count),visible(count);
    long seen=0,cuts=0,metal=0,metalCuts=0,rail=0,railCuts=0;
    const char* label=n==8?"8mid":n==24?"24mid":"64mid";
    for(int j=0;j<n;++j){
        auto requested=src.tick(f,0)+(2*j+1)*(duration/(2*n));
        int k=n==24?2*j+1:src.index(f,requested);
        auto t=src.tick(f,k);
        check(t==requested&&k*2*n==(2*j+1)*(n==24?48:128),"not synchronized midpoints");
        auto c=parallax::pose(w,t,src.tick(0,0));
        for(int i=0;i<count;++i){
            const auto& r=src.at(i,f,k);
            rows[i]=sweep::read(r);
            double a=rows[i].screen.a;
            visible[i]=a<1;hard[i]=visible[i]&&r.type==bt::Type::Boundary;
            check(a>=0&&a<=1&&!rows[i].cut&&(!visible[i]||r.type!=bt::Type::Zero),
                  "invalid curvature input");
        }
        auto base=standard.solve(w,c,sites,rows,hard);
        // Selective runs independently; base is its bit audit, not a
        // source of expanded polygons. Account the reference separately.
        auto reduced=selective.solve(w,c,sites,rows,hard,base,
                                    [&](int i){return sweep::edges(src.at(i,f,k));});
        check(reduced.size()==count,"incomplete selective result");
        auto cells=expanded.solve(w,c,sites,rows,visible);
        check(base.size()==count&&cells.size()==count,"incomplete discovery");
        for(int i=0;i<count;++i)try{
            array<Light,Arms> light{};
            if(visible[i]){
                ++seen;
                auto p=sites[i];
                const auto& a=base[i];const auto& cell=cells[i];
                check(a.uniform==cell.uniform&&joint::sameCut(a.cut,cell.cut)&&
                      !cell.pieces.empty()&&(!a.pieces.empty())==hard[i],"retained cut drift");
                auto edges=sweep::edges(src.at(i,f,k));
                check((!edges.empty())==hard[i],"missing transmitted edge");
                boundary::Mass m{};
                double share=0;
                if(hard[i]){
                    ++cuts;out.flags[i]|=Boundary;
                    light[All]=cost.apply(w,c,p,edges,a.pieces,m);
                    for(auto& [id,r]:m.weighted)if(glint::rail(id))share+=r.mass/m.z;
                }else{
                    light[All]=cost.whole(w,c,p,a.cut.whole);
                    for(auto& part:a.cut.whole)if(glint::rail(part.face))share+=part.mass;
                }
                if(share>motion_detail::eps){
                    out.flags[i]|=Rail;++rail;
                    if(hard[i]){out.flags[i]|=Crossing;++railCuts;}
                }
                auto response=curve.shade(w,c,p,cell,edges,hard[i]?&m:nullptr,light[All]);
                selective.compare(reduced[i],response.q2);
                light[Q2]=reduced[i];light[Tensor]=response.tensor;light[Fine]=response.fine;
                if(response.litMetal){
                    out.flags[i]|=Lit;++metal;metalCuts+=hard[i];
                }
                for(int arm=1;arm<Arms;++arm)invariant(light[arm],light[All]);
            }
            for(int arm=0;arm<Arms;++arm)
                streams[arm][i].add(rows[i].screen,light[arm],bills[arm]);
        }catch(const std::exception&){
            std::cerr<<"curvatureFailure arm="<<label<<" frame="<<200+f<<" j="<<j<<" slot="<<k
                     <<" xy="<<sites[i].first<<","<<sites[i].second<<" boundary="<<hard[i]<<'\n';
            throw;
        }
    }
    for(int arm=0;arm<Arms;++arm)for(int i=0;i<count;++i){
        auto& run=streams[arm][i];
        auto codes=run.finish(bills[arm]);
        out.field[arm][i]=q::make(codes.base,run.closedBase);
    }
    check(standard.scans==n*count&&expanded.scans==standard.scans&&
          standard.visible==seen&&expanded.visible==seen&&standard.cost.requests==cuts&&
          expanded.cost.requests==seen&&cost.conditioned==cuts&&curve.poses==seen&&
          curve.hardPoses==cuts&&curve.owners==cost.lights.calls,"curvature work drift");
    cout<<"curvaturePanel arm="<<label<<" frame="<<200+f<<" visible="<<seen<<" boundary="<<cuts
        <<" transmitted="<<rail<<" crossing="<<railCuts<<" litMetal="<<metal
        <<" litConstant="<<metal-metalCuts<<" litBoundary="<<metalCuts<<std::endl;
    check(railCuts>0&&rail>railCuts&&metalCuts>0&&metal>metalCuts,
          "missing Constant or clipped glint support");
    cout<<"curvatureGeometry standard\n";standard.print();
    cout<<"curvatureGeometry expanded\n";expanded.print();
    cost.print(bt::All,seen,0);
    curve.print(label,200+f);
    selective.print(label,200+f,curve);
    for(int arm=0;arm<Arms;++arm){
        auto& b=bills[arm];
        check(b.pixels==count&&b.steps==n*count&&b.runs==bills[All].runs&&
              b.views==bills[All].views&&b.audit8.pixels==(n==8?count:0),"curvature run drift");
        b.print((string(label)+"-"+names[arm]).c_str());
    }
}

// All rows use 64mid cohorts, independent of the compared policies.
// The jump belongs to either endpoint's cohort; clear requires both.
struct Scores {
    q::Scores panel;
    q::Score rail,cross,clear,edge,lit;
    void add(const q::Field& d,int i,unsigned flags){
        Pixel p=pixel(i);
        panel.value.add(p,d[i]);
        if(i+height<count)panel.dx.add(p,d[i+height]-d[i]);
        if(i%height+1<height)panel.dy.add(p,d[i+1]-d[i]);
        if(flags&Rail)rail.add(p,d[i]);
        if(flags&Crossing)cross.add(p,d[i]);
        if((flags&Rail)&&!(flags&NotClear))clear.add(p,d[i]);
        if(flags&Boundary)edge.add(p,d[i]);
        if(flags&Lit)lit.add(p,d[i]);
    }
    void print(const string& label)const{
        check(panel.value.n==1440&&panel.dx.n==1350&&panel.dy.n==1424,"curvature score extent");
        panel.print(label);
        rail.print(label+" rail64");cross.print(label+" crossing64");clear.print(label+" clearRail64");
        edge.print(label+" boundary64");lit.print(label+" lit64");
    }
};
inline void compare(const string& label,const Pair& ref,auto difference){
    q::Field jump(count),d(count);
    for(int f=0;f<2;++f){
        for(int i=0;i<count;++i){
            d[i]=difference(f,i);
            jump[i]=f?d[i]-jump[i]:d[i];
        }
        Scores s;
        for(int i=0;i<count;++i)s.add(d,i,ref[f].flags[i]);
        s.print(label+" "+std::to_string(200+f));
    }
    Scores s;
    for(int i=0;i<count;++i)s.add(jump,i,ref[0].flags[i]|ref[1].flags[i]);
    s.print(label+" jump");
}

// A correction can worsen the finite-clock comparison by removing
// cancellation. Count improvements and regressions pixel by pixel.
inline void paired(const Pair& x,const Pair& y,const string& label){
    for(int t=0;t<3;++t){
        long better=0,worse=0,tie=0;
        double largest=0;
        Pixel at{};
        for(int i=0;i<count;++i){
            auto residual=[&](int arm,int f){return x[f].field[arm][i]-y[f].field[Fine][i];};
            auto get=[&](int arm){
                return t==2?residual(arm,1)-residual(arm,0):residual(arm,t);
            };
            auto a=get(All),b=get(Q2);
            double diff=peak(b.bytes)-peak(a.bytes);
            better+=diff<0;worse+=diff>0;tie+=diff==0;
            if(diff>largest){largest=diff;at=pixel(i);}
        }
        cout<<"curvatureChoice "<<label<<" field="<<(t==2?"jump":std::to_string(200+t))
            <<" better="<<better<<" tie="<<tie<<" worse="<<worse
            <<" maxExtraLevels="<<largest<<" at="<<at.first<<","<<at.second<<'\n';
    }
}
inline void report(const Pair& lo,const Pair& hi,int n){
    const string rate=std::to_string(n),label=rate+"mid";
    for(int arm:{All,Q2,Tensor})
        compare(label+" "+names[arm]+"-Fine",hi,[&](int f,int i){
            return lo[f].field[arm][i]-lo[f].field[Fine][i];
        });
    paired(lo,lo,label+"-Fine"+rate);
    if(n==64)return;
    for(int arm:{All,Q2,Fine})
        compare(label+"-64mid "+names[arm],hi,[&](int f,int i){
            return lo[f].field[arm][i]-hi[f].field[arm][i];
        });
    for(int arm:{All,Q2}){
        compare(string(names[arm])+rate+"-Fine64",hi,[&](int f,int i){
            return lo[f].field[arm][i]-hi[f].field[Fine][i];
        });
        compare(string(n==8?"interaction ":"interaction24 ")+names[arm],hi,[&](int f,int i){
            auto bias=[&](const Pair& s){return s[f].field[arm][i]-s[f].field[Fine][i];};
            return bias(lo)-bias(hi);
        });
    }
    paired(lo,hi,label+"-Fine64");
}

inline void run(const World& w,const Reader& src,const Reader48* extra){
    clock(src);
    if(extra)common(src,*extra);
    parallax::admit(w,src);
    parallax::curvatureControls(w);
    vector<Pixel> sites;
    for(int i=0;i<count;++i)sites.push_back(pixel(i));
    Pair lo,hi;
    std::optional<Pair> mid;
    if(extra)mid.emplace();
    for(int f=0;f<2;++f){
        render(w,src,sites,f,8,lo[f]);
        if(extra)render(w,*extra,sites,f,24,(*mid)[f]);
        render(w,src,sites,f,64,hi[f]);
        auto mark=[&](const auto& packet,int slots){
            for(int i=0;i<count;++i)for(int j=0;j<slots;++j){
                const auto& r=packet.at(i,f,j);
                if(r.type!=bt::Type::Constant||!(sweep::read(r).screen==ink::State{})){
                    hi[f].flags[i]|=NotClear;break;
                }
            }
        };
        mark(src,128);
        if(extra)mark(*extra,48);
    }
    report(lo,hi,8);
    if(mid)report(*mid,hi,24);
    report(hi,hi,64);
}
} // namespace room::curvature_trial

int main(int argc,char** argv)try{
#ifdef __linux__
    rlimit limit{};
    room::check(getrlimit(RLIMIT_AS,&limit)==0,"missing AS limit");
    constexpr rlim_t cap=960UL<<20;
    if(limit.rlim_cur>cap){
        limit.rlim_cur=cap;
        room::check(setrlimit(RLIMIT_AS,&limit)==0,"cannot lower AS limit");
    }
#endif
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::check(argc==2||argc==3,"expected CLOCK [CLOCK48] < room.txt");
    pqbeam::time::controls();
    if(argc==3){
        pqbeam::time::controls48();
        room::revision::checkControls(); // includes a signed-zero edge mismatch
    }
    room::ink::timeControls();
    room::joint::sparseControls();
    room::joint::rankControls();
    room::boundary::polygonControls();
    const room::World w(std::cin);
    const pqbeam::time::Reader src(argv[1]);
    std::optional<pqbeam::time::Reader48> extra;
    if(argc==3)extra.emplace(argv[2]);
    room::curvature_trial::run(w,src,extra?&*extra:nullptr);
#ifdef __linux__
    rusage usage{};
    room::check(getrusage(RUSAGE_SELF,&usage)==0&&usage.ru_maxrss>0,"missing peak RSS");
    std::cout<<"curvatureProcess softASBytes="<<limit.rlim_cur<<" peakRSSBytes="<<1024L*usage.ru_maxrss<<'\n';
#endif
    std::cout<<"PASS parallax-curvature sites=1440 clocks="<<(extra?"8,24,64":"8,64")
             <<" scope=conditional-light absoluteSupport=not-assessed\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL parallax-curvature: "<<e.what()<<'\n';
    return 1;
}
