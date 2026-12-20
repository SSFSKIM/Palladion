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
#include "revision-check.h"
#include "refill.h"
#include "quality-score.h"
#include "chair-glint.h"
#include "time-camera.h"
#include "../../../../perf/c11/pq_incremental/n1/beam_eight.h"
#ifdef __linux__
#include <sys/resource.h>
#endif

namespace room::eight_trial {
namespace rv=revision;
namespace bt=beam_trial;
using std::array;
using std::vector;
using std::cout;
using Tick=std::int64_t;
using Reader=pqbeam::eight::Reader;
constexpr Tick frame=11760000,step=1470000;
static_assert(step*8==frame&&frame==sweep::duration);

constexpr int width=16,height=90,count=width*height;
inline Pixel pixel(int i){return {918+i/height,344+i%height};}
inline joint::Input read(const pqbeam::Record& r){
    auto h=[&](int k){return double(std::bit_cast<_Float16>(r.raw[k]));};
    return {{{h(0),h(1),h(2)},h(3),{h(4),h(5),h(6),h(7)}},{0,0,-1},0,false};
}
inline boundary::Edges edges(const pqbeam::Record& r){
    boundary::Edges out;
    out.reserve(r.edges.size());
    for(auto e:r.edges)out.push_back({{e.a.x,e.a.y},{e.b.x,e.b.y},e.weight});
    return out;
}

inline void requireOpen(int f,Tick t){
    check(t==(200+f)*frame,"opening is not SDK frame start");
}
inline void clockControls(){
    for(int f=0;f<2;++f){
        bool rejected=false;
        try{requireOpen(f,(200+f)*frame+step/2);}
        catch(const std::runtime_error&){rejected=true;}
        check(rejected,"accepted display midpoint as opening");
    }
}

// The candidate has no access to the other packet. Store only the
// selected tagged pick beside colour. Underlying depth, opening labels
// and first display labels below are separate, write-only audit data.
struct Audit {
    rv::RefillAudit hits;
    array<vector<uint32_t>,2> open,first;
    array<Tick,2> opening{},display{};
};
struct Result {
    array<quality::Field,2> output;
    array<vector<rv::Pick>,2> selected;
    Audit audit;
};
struct Trace {
    array<ink::State,8> states{};
    array<Light,8> light{};
};
inline Result seal(const World& w,const vector<Pixel>& sites,const char* path,bool mid){
    const Reader src(path);
    const char* name=mid?"MID":"LEFT";
    check(src.midpoint()==mid,"wrong packet role");
    Result out;
    rv::Refill opening;
    boundary::Geometry geometry;
    bt::Cost cost;
    ink::RunBill reverse;
    long visible=0,hardCount=0;
    double gap=0;
    for(int f=0;f<2;++f){
        Tick t=src.opening(f);
        requireOpen(f,t);
        opening.cameras[f]=sweep::pose(w,t,src.opening(0));
        out.audit.opening[f]=t;
        out.audit.display[f]=src.tick(f,0);
        vector<ink::Runs> stream(count);
        vector<Trace> trace(count);
        out.selected[f].reserve(count);
        out.output[f].reserve(count);
        for(int i=0;i<count;++i){
            uint32_t stock=src.label(i,f);
            out.selected[f].push_back(opening.solve(w,sites[i],f,stock,nullptr,&out.audit.hits));
            out.audit.open[f].push_back(stock);
        }
        for(int j=0;j<8;++j){
            auto tick=src.tick(f,j);
            check(tick==t+j*step+(mid?step/2:0)&&src.index(f,tick)==j,"wrong display tick");
            auto c=sweep::pose(w,tick,src.opening(0));
            vector<joint::Input> rows(count);
            vector<bool> hard(count);
            for(int i=0;i<count;++i){
                const auto& rec=src.at(i,f,j);
                if(!j)out.audit.first[f].push_back(rec.owner);
                rows[i]=read(rec);
                double a=rows[i].screen.a;
                check(a>=0&&a<=1&&(a==1||rec.type!=bt::Type::Zero),"invalid eight record");
                hard[i]=a<1&&rec.type==bt::Type::Boundary;
            }
            auto cells=geometry.solve(w,c,sites,rows,hard);
            check(cells.size()==count,"missing eight visibility");
            for(int i=0;i<count;++i){
                auto& state=rows[i].screen;
                Light v;
                if(state.a<1){
                    ++visible;
                    auto& cell=cells[i];
                    if(hard[i]){
                        ++hardCount;
                        boundary::Mass m;
                        v=cost.apply(w,c,sites[i],edges(src.at(i,f,j)),cell.pieces,m);
                    }else v=cost.whole(w,c,sites[i],cell.cut.whole);
                }
                stream[i].add(state,v,cost.runs);
                trace[i].states[j]=state;trace[i].light[j]=v;
            }
        }
        for(int i=0;i<count;++i){
            auto v=stream[i].finish(cost.runs);
            out.output[f].push_back(quality::make(v.base,stream[i].closedBase));
            auto r=ink::batch(trace[i].states,trace[i].light,reverse);
            gap=std::max({gap,peak(v.base-r.base),peak(v.edit-r.edit)});
        }
        cout<<"eightFrame "<<name<<" frame="<<200+f<<" opening="<<t<<" first="<<src.tick(f,0)
            <<" last="<<src.tick(f,7)<<" openingCx="<<opening.cameras[f].cx<<'\n';
    }
    check(gap<1e-8&&reverse.runs==cost.runs.runs&&cost.conditioned==hardCount&&
          geometry.scans==16*count&&geometry.visible==visible,"eight work or order drift");
    geometry.print();
    cost.print(bt::All,visible,2*count);
    opening.print(name,2*count);
    cout<<"eightAuditOnly "<<name<<" reverseGap="<<gap<<" reverseViews="<<reverse.views
        <<" peakTraceBytes="<<count*sizeof(Trace)<<" labelPayload="<<4*count*sizeof(uint32_t)<<'\n';
    cout<<"eightSeal "<<name<<" inputBytes="<<src.bytes()<<" displayRecords="<<geometry.scans
        <<" visible="<<visible<<" conditioned="<<hardCount<<" picks="<<2*count
        <<" underlying="<<opening.cost.rays<<" pickPayload="<<2*count*sizeof(rv::Pick)
        <<" colourPayload="<<2*count*sizeof(quality::Signal)<<std::endl;
    return out;
}

// Only after BOTH seals, use display owner zero from the independent
// LEFT record, not its derived label directory, and all four lane hits.
inline void verify(const World& w,const vector<Pixel>& sites,Result& mid,Result& left){
    picks::Bill oracle,late;
    long screen=0,sky=0,underlying=0,wrongStock=0,wrongPose=0,wrongBoth=0;
    long wrongTag=0,depthOnly=0;
    array<picks::Owners,2> truth,shifted;
    for(int f=0;f<2;++f){
        auto start=left.audit.display[0],t=left.audit.display[f];
        requireOpen(f,t);
        check(t==mid.audit.opening[f]&&t==left.audit.opening[f]&&
              mid.audit.display[f]==t+step/2,"opening key drift");
        auto c=sweep::pose(w,t,start),d=sweep::pose(w,mid.audit.display[f],start);
        check(d.cx-c.cx==.375,"wrong first display shift");
        truth[f]=oracle.solve(w,c,sites);
        shifted[f]=late.solve(w,d,sites);
    }
    for(int i=0;i<count;++i)for(int f=0;f<2;++f){
        uint32_t id=left.audit.first[f][i],later=mid.audit.first[f][i];
        auto& base=truth[f][i];auto& wrong=shifted[f][i];
        auto selected=rv::pick(id,base);
        for(auto* arm:{&mid,&left}){
            check(arm->audit.open[f][i]==id&&arm->selected[f][i]==selected,"wrong opening selection");
            arm->audit.hits.checkHit(sites[i],f,base[0]);
        }
        screen+=id!=0;sky+=!id&&base[0].face<0;underlying+=!id;
        wrongStock+=rv::pick(later,base)!=selected;
        wrongPose+=rv::pick(id,wrong)!=selected;
        wrongBoth+=rv::pick(later,wrong)!=selected;
        wrongTag+=bool(id)!=bool(later);
        depthOnly+=!id&&base[0].face==wrong[0].face&&!rv::same(base[0].depth,wrong[0].depth);
    }
    mid.audit.hits.finish("MID");left.audit.hits.finish("LEFT");
    oracle.print();late.print();
    cout<<"eightExact endpoints="<<2*count<<" screen="<<screen<<" underlyingOrSky="<<underlying
        <<" sky="<<sky<<" fourLaneAudit="<<oracle.matched<<" mismatches=0\n";
    cout<<"eightWrongTime screenOnly="<<wrongStock<<" screenTagSwitch="<<wrongTag
        <<" poseOnly="<<wrongPose<<" poseSameIDChangedDepth="<<depthOnly
        <<" both="<<wrongBoth<<" auditLanes="<<late.matched<<std::endl;
    check(screen+underlying==2*count&&oracle.matched==8*count&&late.matched==8*count&&
          wrongStock&&wrongPose&&wrongBoth,"vacuous opening controls");
}
inline void compare(const Result& mid,const Result& left){
    quality::Field previous(count);
    for(int f=0;f<3;++f){
        quality::Field field(count);
        for(int i=0;i<count;++i){
            if(f<2)field[i]=mid.output[f][i]-left.output[f][i];
            else field[i]=(mid.output[1][i]-left.output[1][i])-previous[i];
        }
        if(!f)previous=field;
        quality::Scores s;
        for(int i=0;i<count;++i){
            auto p=pixel(i);
            s.value.add(p,field[i]);
            if(i+height<count)s.dx.add(p,field[i+height]-field[i]);
            if(i%height+1<height)s.dy.add(p,field[i+1]-field[i]);
        }
        check(s.value.n==1440&&s.dx.n==1350&&s.dy.n==1424,"eight score population");
        s.print(std::string("MID-LEFT ")+(f==2?"jump":std::to_string(200+f)));
    }
}
} // namespace room::eight_trial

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
    std::ios::sync_with_stdio(false);std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::check(argc==3,"expected MID LEFT <room.txt");
    pqbeam::eight::controls();
    room::ink::controls();
    room::revision::checkControls();
    room::revision::refillControls();
    room::eight_trial::clockControls();
    const room::World w(std::cin);
    std::vector<room::Pixel> sites;
    for(int i=0;i<room::eight_trial::count;++i)sites.push_back(room::eight_trial::pixel(i));
    auto mid=room::eight_trial::seal(w,sites,argv[1],true);
    auto left=room::eight_trial::seal(w,sites,argv[2],false);
    room::eight_trial::verify(w,sites,mid,left);
    room::eight_trial::compare(mid,left);
#ifdef __linux__
    rusage usage{};
    room::check(getrusage(RUSAGE_SELF,&usage)==0&&usage.ru_maxrss>0,"missing peak RSS");
    std::cout<<"eightProcess softASBytes="<<limit.rlim_cur<<" peakRSSBytes="<<1024L*usage.ru_maxrss<<'\n';
#endif
    std::cout<<"PASS eight-quality sites=1440 frames=2\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL eight-quality: "<<e.what()<<'\n';
    return 1;
}
