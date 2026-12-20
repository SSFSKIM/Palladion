// NovaZeeke's Japanese Classroom, CC BY 3.0; Mitsuba adaptation by
// Benedikt Bitterli. Preserve the conversion, licence and AgX notice.
// Private CPU trial. No colour, area solve or full-frame step cache.
// Include openplan's prerequisites, but instantiate only its lane plan,
// never its legacy ribbon cache or the old 59/60 opening cameras.
#include <sys/resource.h>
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
#include "../../../../perf/c11/pq_incremental/n1/beam_store.h"
#include "revision-check.h"
#include "refill.h"
#include "compact-light.h"
#include "compact-check.h"
#include "ribbon.h"
#include "openplan.h"
#include "chair-glint.h"
#include "time-camera.h"
#include "../../../../perf/c11/pq_incremental/n1/beam_eight.h"

namespace room::eight_open {
namespace op=openplan;
namespace rv=revision;
namespace md=motion_detail;
using std::array;
using std::cout;
using Tick=std::int64_t;
using Reader=pqbeam::eight::Reader;
constexpr Tick frame=705600000/60,step=frame/8,start=200*frame;
static_assert(step==1470000&&frame==sweep::duration);
constexpr int width=16,height=90,count=width*height,shift=6;
constexpr int stride=shift*height,unionSize=count+stride;
static_assert(0<stride&&stride<count);
inline Pixel pixel(int i){return {918+i/height,344+i%height};}
inline Pixel source(int u){return {918-shift+u/height,344+u%height};}
inline int dest(int u,int f){return u-(1-f)*stride;}
inline V lane(const Camera& c,Pixel p){return md::rayAt(c,p,md::lanes[0]);}

inline bool clockOK(const array<Tick,2>& t){
    return t[0]==start&&t[1]==start+frame;
}
inline bool foldable(const Camera& a,const Camera& b){
    return a.cx==954&&b.cx-a.cx==shift&&rv::same(a.eye,b.eye)&&
           rv::same(a.right,b.right)&&rv::same(a.up,b.up)&&
           rv::same(a.forward,b.forward)&&rv::same(a.focal,b.focal);
}

inline void controls(const World& w){
    auto a=sweep::pose(w,start,start),b=sweep::pose(w,start+frame,start);
    auto moved=b;moved.eye.y=std::nextafter(b.eye.y,100.);
    auto drift=b;drift.cx=std::nextafter(b.cx,1000.);
    auto late=sweep::pose(w,start+frame+step/2,start);
    check(clockOK({start,start+frame})&&!clockOK({start+step/2,start+frame+step/2})&&
          !clockOK({start,start+frame+1})&&!clockOK({start+frame,start})&&
          foldable(a,b)&&!foldable(a,moved)&&!foldable(a,drift)&&!foldable(a,late),
          "wrong-time or moved-eye alias");
    check(source(0)==Pixel{912,344}&&source(unionSize-1)==Pixel{933,433}&&
          dest(0,1)==0&&dest(stride,0)==0&&dest(count-1,1)==count-1&&
          dest(unionSize-1,0)==count-1,"wrong opening union edges");
    Pixel p{926,421};
    check(!rv::same(lane(late,p),lane(b,p))&&
          rv::same(md::rayAt(late,p,{.75,.125}),lane(b,p)),"wrong midpoint shift");
    cout<<"foldControls offGrid=1 swapped=1 midpoint=1 eye=1 fractional=1 edges=1\n";
}

struct Output {
    array<rv::Pick,2*count> tag;
    Output(){tag.fill({0,true});} // an unwritten selection must not match sky
    // Audit-only, never read by the publisher or used as a ray cache.
    array<double,2*count> depth{};
};

// Replay each requested ray twice: ordinary nearest and the same
// cold Plan without folding. After both seals take the reference
// from LEFT display slot zero, bypassing the label accessor.
inline void verify(const World& w,const Reader& left,const Output& mid,const Output& old){
    auto base=sweep::pose(w,start,start);
    op::Plan plan;
    op::Build build;
    plan.build({w.triangles,w.indices,w.tree},base,{912,344},{933,433},build);
    op::Query unfolded;
    RayBill fresh;
    long screen=0,sky=0,identities=0;
    for(int f=0;f<2;++f){
        auto c=sweep::pose(w,left.tick(f,0),start);
        for(int i=0;i<count;++i){
            int j=f*count+i;
            auto p=pixel(i);
            auto ray=lane(c,p);
            if(!rv::same(ray,lane(base,{p.first-shift*f,p.second})))
                rv::Comparison::fail(p,f,0,"translated lane ray");
            ++identities;
            auto stock=left.at(i,f,0).owner;
            rv::Pick truth{stock,true};
            if(stock)++screen;
            else{
                auto h=nearest(w,c,ray,fresh);
                auto v=plan.point(w.tree,c.eye,ray,unfolded);
                if(h.face!=v.face||!rv::same(h.depth,v.depth)||
                   !rv::same(h.depth,mid.depth[j])||!rv::same(h.depth,old.depth[j]))
                    rv::Comparison::fail(p,f,0,"opening depth or unfolded hit");
                sky+=h.face<0;
                truth={std::uint32_t(h.face+1),false};
            }
            if(mid.tag[j]!=truth||old.tag[j]!=truth)
                rv::Comparison::fail(p,f,0,"opening tagged selection");
        }
    }
    check(identities==2*count&&fresh.rays+screen==identities&&
          unfolded.work.rays==fresh.rays&&fresh.rays>0,"incomplete opening control");
    // The no-fold route pays one identical build, not two builds.
    unfolded.print("unfolded");
    fresh.print("foldNearest");
    cout<<"foldExact selectionsPerArm="<<identities<<" screen="<<screen
        <<" checkedIDDepthPerArm="<<fresh.rays<<" sky="<<sky
        <<" translatedRays="<<identities<<" mismatches=0\n";
}

// Invert the translation instead of storing a directory. At source
// column X only (X,200) and (X+6,201) can demand this ray. Read
// each label once; scatter before advancing. No hit survives a key.
inline Output seal(const World& w,const Reader& src,bool mid){
    const char* name=mid?"MID":"LEFT";
    check(src.midpoint()==mid,"wrong eight packet role");
    array<Tick,2> times{src.opening(0),src.opening(1)};
    check(clockOK(times),"not SDK opening ticks");
    for(int f=0;f<2;++f)for(int j=0;j<8;++j){
        Tick t=times[f]+j*step+(mid?step/2:0);
        check(src.tick(f,j)==t&&src.index(f,t)==j,"display clock mismatch");
    }
    const auto base=sweep::pose(w,times[0],times[0]);
    check(foldable(base,sweep::pose(w,times[1],times[0])),"non-translating opening pair");
    op::Plan plan;
    op::Build build;
    plan.build({w.triangles,w.indices,w.tree},base,source(0),source(unionSize-1),build);
    auto& b=build.broad;
    check(b.faces==build.degenerate+b.ranges&&b.ranges==b.rejected+b.emitted&&
          size_t(b.emitted)==plan.candidates.size(),"fold construction accounting");
    cout<<"foldBuild arm="<<name<<" first="<<times[0]<<" next="<<times[1]
        <<" corners=4 boxes="<<b.boxes<<" slabAxes="<<b.slabAxes
        <<" leaves="<<build.leaves<<" faces="<<b.faces<<" degenerate="<<build.degenerate
        <<" setups="<<b.ranges<<" signDots="<<b.signDots<<" rejected="<<b.rejected
        <<" retainedLeaves="<<build.retainedLeaves<<" retained="<<b.emitted
        <<" recordBytes="<<sizeof(picks::detail::Primitive)
        <<" movedBytes="<<build.moved*sizeof(picks::detail::Primitive)
        <<" planBytes="<<sizeof(plan)+plan.bytes()<<'\n';

    Output out;
    op::Query q;
    long reads=0,screen=0,shared=0,none=0,sky=0;
    array<long,2> requested{};
    for(int u=0;u<unionSize;++u){
        int slots[2],n=0;
        for(int f=0;f<2;++f){
            int i=dest(u,f);
            if(i<0||i>=count)continue;
            ++reads;
            auto stock=src.label(i,f);
            if(stock){
                out.tag[f*count+i]={stock,true};
                ++screen;
            }else{
                ++requested[f];
                slots[n++]=f*count+i;
            }
        }
        if(!n){++none;continue;}
        shared+=n==2;
        auto h=plan.point(w.tree,base.eye,lane(base,source(u)),q);
        for(int k=0;k<n;++k){
            out.tag[slots[k]]={std::uint32_t(h.face+1),false};
            out.depth[slots[k]]=h.depth;
            sky+=h.face<0;
        }
    }
    long scatter=requested[0]+requested[1];
    check(reads==2*count&&reads==screen+scatter&&scatter==q.work.rays+shared&&
          q.work.rays+none==unionSize&&shared<=count-stride&&
          q.scanned==q.work.rays*b.emitted,"fold routing accounting");
    q.print(name);
    cout<<"foldSeal arm="<<name<<" slots="<<unionSize<<" routeTests="<<unionSize*2
        <<" labels="<<reads<<" screen="<<screen<<" requested200="<<requested[0]
        <<" requested201="<<requested[1]<<" scatter="<<scatter<<" sky="<<sky
        <<" unused="<<none<<" distinct="<<q.work.rays<<" reused="<<shared
        <<" readerBytes="<<src.bytes()<<" outputBytes="<<sizeof(out.tag)
        <<" directoryBytes=0 cachedHitBytes=0 auditDepthBytes="<<sizeof(out.depth)<<std::endl;
    return out;
}
} // namespace room::eight_open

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
    room::check(argc==3,"expected MID LEFT <room.txt");
    pqbeam::eight::controls();
    room::revision::checkControls();
    room::openplan::controls();
    const room::World w(std::cin);
    namespace trial=room::eight_open;
    trial::controls(w);
    const auto mid=trial::seal(w,trial::Reader(argv[1]),true);
    const trial::Reader src(argv[2]);
    const auto left=trial::seal(w,src,false);
    trial::verify(w,src,mid,left);
#ifdef __linux__
    rusage usage{};
    room::check(getrusage(RUSAGE_SELF,&usage)==0&&usage.ru_maxrss>0,"missing peak RSS");
    std::cout<<"foldProcess softASBytes="<<limit.rlim_cur<<" peakRSSBytes="<<1024L*usage.ru_maxrss<<'\n';
#endif
    std::cout<<"PASS eight-open arms=2 sites="<<trial::count<<'\n';
}catch(const std::exception& e){
    std::cerr<<"FAIL eight-open: "<<e.what()<<'\n';
    return 1;
}
