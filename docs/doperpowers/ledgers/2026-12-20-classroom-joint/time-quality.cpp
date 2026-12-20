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
#include "quality-score.h"
#include "chair-glint.h"
#include "time-camera.h"
#include "../../../../perf/c11/pq_incremental/n1/beam_time.h"
#include "time-panel.h"
#include "time-view.h"
#ifdef __linux__
#include <sys/resource.h>
#endif

namespace room::sweep {
namespace bt=beam_trial;
using Reader=pqbeam::time::Reader;
using std::vector;
using std::cout;
using std::string;
using std::array;

// A midpoint at order n is the odd member of each pair at order 2n.
// Ask the packet for these exact instants; reject a missing sample.
struct Rule {
    const char* name;
    int n;
    bool screenMid,sceneMid;
    int slot(const Reader& src,int f,int j,bool mid)const{
        auto numerator=duration*(2*j+int(mid));
        check(numerator%(2*n)==0,"fractional SDK tick");
        auto tick=src.tick(f,0)+numerator/(2*n);
        int k=src.index(f,tick);
        check(src.tick(f,k)==tick&&k*2*n==128*(2*j+int(mid)),"wrong panel phase");
        return k;
    }
};
enum { Left,Mixed,Mid,M16,M32,M64,Dense,Rules };
constexpr Rule rules[Rules]={
    {"8left",8,false,false},{"8mixed",8,false,true},{"8mid",8,true,true},
    {"16mid",16,true,true},{"32mid",32,true,true},{"64mid",64,true,true},
    {"128left",128,false,false}
};
inline void clockControls(const Reader& src){
    for(int f=0;f<2;++f){
        for(int j=0;j<8;++j){
            check(rules[Left].slot(src,f,j,false)==j*16&&rules[Mid].slot(src,f,j,true)==j*16+8,
                  "eight-step control");
        }
        check(rules[M64].slot(src,f,63,true)==127&&rules[Dense].slot(src,f,127,false)==127,
              "missed final real tick");
    }
}

// Diagnostic cohorts only. For comparisons, always use flags from the
// 128-left pass so even an event missed by the sparse arm is included.
enum : unsigned { Rail=1,Crossing=2,NotClear=4,Edge=8 };
struct Frame {
    quality::Field field=quality::Field(count),single=quality::Field(count);
    vector<unsigned> flags=vector<unsigned>(count);
};
using Pair=array<Frame,2>;
struct Work {
    boundary::Geometry geometry;
    bt::Cost cost;
    ink::TimeBill runs;
    long visible=0,cuts=0,geometric=0,transmitted=0,crossings=0,offset=0;
    double area=0,share=0;
    void print(const Rule& rule,int f)const{
        check(geometry.scans==count*rule.n&&geometry.visible==visible&&
              cost.conditioned==cuts&&runs.steps==geometry.scans&&runs.pixels==count&&
              runs.audit8.pixels==(rule.n==8?count:0)&&
              offset==(rule.screenMid==rule.sceneMid?0:rule.n),"time panel work drift");
        cout<<"sweepWork arm="<<rule.name<<" frame="<<200+f<<" poses="<<rule.n
            <<" offsetPoses="<<offset<<" visible="<<visible<<" boundary="<<cuts
            <<" rail="<<geometric<<" transmitted="<<transmitted<<" crossing="<<crossings
            <<" railAreaSum="<<area<<" railShareSum="<<share<<'\n';
        geometry.print();
        // No fixed-size Runs are charged to Cost. TimeBill owns the
        // resolved streams and the n=8 bitwise audit separately.
        cost.print(bt::All,visible,0);
        runs.print(rule.name);
    }
};

inline Frame render(const World& w,const Reader& src,const vector<Pixel>& sites,int f,Rule rule){
    Frame out;
    Work work;
    ink::TimeBill alternative;
    vector<Singletons> split(count);
    vector<ink::TimeRuns> streams(count,ink::TimeRuns(rule.n));
    vector<joint::Input> rows(count);
    vector<bool> hard(count);
    for(int j=0;j<rule.n;++j){
        int s=rule.slot(src,f,j,rule.screenMid),k=rule.slot(src,f,j,rule.sceneMid);
        auto screen=src.tick(f,s),scene=src.tick(f,k);
        check(scene-screen==(rule.screenMid==rule.sceneMid?0:duration/16),"phase offset drift");
        work.offset+=screen!=scene;
        auto c=pose(w,scene,src.tick(0,0));
        if(!j||j==rule.n-1)
            cout<<"sweepSample arm="<<rule.name<<" frame="<<200+f<<" j="<<j
                <<" screen="<<screen<<" scene="<<scene<<" dx="<<c.cx-960<<'\n';
        for(int i=0;i<count;++i){
            auto& r=src.at(i,f,s);
            auto& d=rows[i];d=read(r);
            check(!d.cut&&d.screen.a>=0&&d.screen.a<=1,"invalid time record");
            if(r.type!=bt::Type::Constant||!(d.screen==ink::State{}))out.flags[i]|=NotClear;
            hard[i]=d.screen.a<1&&r.type==bt::Type::Boundary;
            check(d.screen.a==1||r.type!=bt::Type::Zero,"exposed zero-mass field");
        }
        auto cells=work.geometry.solve(w,c,sites,rows,hard);
        check(cells.size()==count,"truncated time visibility");
        for(int i=0;i<count;++i){
            auto p=sites[i];
            auto& state=rows[i].screen;
            Light light;
            if(state.a<1){
                ++work.visible;
                auto& cell=cells[i];
                double rail=0,through=0;
                for(auto& part:cell.cut.whole)if(glint::rail(part.face))rail+=part.mass;
                if(hard[i]){
                    ++work.cuts;out.flags[i]|=Edge;
                    boundary::Mass m;
                    light=work.cost.apply(w,c,p,edges(src.at(i,f,s)),cell.pieces,m);
                    for(auto& [id,r]:m.weighted)if(glint::rail(id))through+=r.mass/m.z;
                }else{
                    light=work.cost.whole(w,c,p,cell.cut.whole);
                    through=rail;
                }
                work.area+=rail;work.share+=through;
                work.geometric+=rail>motion_detail::eps;
                if(through>motion_detail::eps){
                    ++work.transmitted;out.flags[i]|=Rail;
                    if(hard[i]){++work.crossings;out.flags[i]|=Crossing;}
                }
            }
            streams[i].add(state,light,work.runs);
            split[i].add(state,light,alternative);
        }
    }
    for(int i=0;i<count;++i){
        auto value=streams[i].finish(work.runs);
        out.field[i]=quality::make(value.base,streams[i].closedBase);
        out.single[i]=split[i].output(rule.n);
    }
    work.print(rule,f);
    check(alternative.runs==count*rule.n&&alternative.views>=work.runs.views,"missing singleton bill");
    cout<<"singletonWork arm="<<rule.name<<" frame="<<200+f<<" viewsPerColour="<<alternative.views
        <<" groupedViewsPerColour="<<work.runs.views<<'\n';
    return out;
}

// Scores use the actual 16-column footprint, not the surrounding 180.
// Byte differences are taken on rounded endpoints before subtraction.
inline void describe(const string& label,const Frame& d){
    quality::Scores all;
    quality::Score rail,clearRail,cross,edge,offRail;
    for(int i=0;i<count;++i){
        auto p=pixel(i);
        unsigned flags=d.flags[i];
        auto a=d.field[i];
        all.value.add(p,a);
        if(i+height<count)all.dx.add(p,d.field[i+height]-a);
        if(i%height+1<height)all.dy.add(p,d.field[i+1]-a);
        if(flags&Edge)edge.add(p,a);
        if(flags&Rail){
            rail.add(p,a);
            if(!(flags&NotClear))clearRail.add(p,a);
            if(flags&Crossing)cross.add(p,a);
        }else offRail.add(p,a);
    }
    check(all.value.n==1440&&all.dx.n==1350&&all.dy.n==1424&&rail.n+offRail.n==count,
          "wrong time score population");
    all.print(label);
    rail.print(label+" rail128");clearRail.print(label+" clearRail128");
    cross.print(label+" crossing128");edge.print(label+" boundary128");
    offRail.print(label+" other128");
}
inline void compare(const array<Pair,Rules>& images,int a,int b){
    string label=string(rules[a].name)+"-"+rules[b].name;
    Frame jump;
    for(int f=0;f<2;++f){
        Frame d;
        for(int i=0;i<count;++i){
            d.field[i]=images[a][f].field[i]-images[b][f].field[i];
            d.flags[i]=images[Dense][f].flags[i];
            jump.flags[i]|=d.flags[i];
            if(!f)jump.field[i]=d.field[i];
            else jump.field[i]=d.field[i]-jump.field[i];
        }
        describe(label+" "+std::to_string(200+f),d);
    }
    describe(label+" jump",jump);
}
// Given C = grouped code and S = independent instantaneous views,
// C(n)-C(64) = (S(n)-S(64)) + [(C(n)-S(n))-(C(64)-S(64))].
// Evaluate both terms before accumulating SSE; RMS is not additive.
inline void attribution(const array<Pair,Rules>& images,int a){
    quality::Score groupedVsSingle[3],singleVsMid[3],interaction[3];
    for(int i=0;i<count;++i){
        quality::Signal prevView{},prevSampling{},prevInteraction{};
        for(int f=0;f<2;++f){
            auto& x=images[a][f];auto& y=images[M64][f];
            auto v=x.field[i]-x.single[i];
            auto sample=x.single[i]-y.single[i];
            auto changed=v-(y.field[i]-y.single[i]);
            auto expected=x.field[i]-y.field[i];
            auto checkSum=expected-sample-changed;
            check(peak(checkSum.rgb)<1e-10&&peak(checkSum.bytes)==0,"view decomposition");
            auto p=pixel(i);
            groupedVsSingle[f].add(p,v);singleVsMid[f].add(p,sample);interaction[f].add(p,changed);
            if(f){
                groupedVsSingle[2].add(p,v-prevView);
                singleVsMid[2].add(p,sample-prevSampling);
                interaction[2].add(p,changed-prevInteraction);
            }
            prevView=v;prevSampling=sample;prevInteraction=changed;
        }
    }
    for(int f=0;f<3;++f){
        string label=string("viewTerm ")+rules[a].name+" "+(f==2?"jump":std::to_string(200+f));
        groupedVsSingle[f].print(label+" within");
        if(a!=M64){
            singleVsMid[f].print(label+" sampling");
            interaction[f].print(label+" interaction");
        }
    }
}

inline void run(const World& w,const Reader& src){
    admit(w,src);
    clockControls(src);
    singletonControls();
    vector<Pixel> sites;
    for(int i=0;i<count;++i)sites.push_back(pixel(i));
    array<Pair,Rules> images;
    for(int a=0;a<Rules;++a)for(int f=0;f<2;++f)
        images[a][f]=render(w,src,sites,f,rules[a]);
    // Freeze every frame before scoring. 64mid is a common comparator,
    // not a continuous reference. 128left includes all of its ticks.
    for(int a=0;a<Rules;++a)if(a!=M64)compare(images,a,M64);
    compare(images,Mixed,Left); // move only the backdrop phase
    compare(images,Mixed,Mid);  // move only the Screen phase
    compare(images,Left,Mid);
    for(int a=0;a<Rules;++a)attribution(images,a);
}
} // namespace room::sweep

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
    room::check(argc==2,"expected TIME_PACKET < room.txt");
    pqbeam::time::controls();
    room::ink::timeControls();
    room::joint::sparseControls();
    room::joint::rankControls();
    room::boundary::polygonControls();
    const room::World w(std::cin);
    const pqbeam::time::Reader src(argv[1]);
    room::sweep::run(w,src);
#ifdef __linux__
    rusage usage{};
    room::check(getrusage(RUSAGE_SELF,&usage)==0&&usage.ru_maxrss>0,"missing peak RSS");
    std::cout<<"sweepProcess softASBytes="<<limit.rlim_cur<<" peakRSSBytes="<<1024L*usage.ru_maxrss<<'\n';
#endif
    std::cout<<"PASS time-quality arms="<<room::sweep::Rules<<" sites="<<room::sweep::count<<'\n';
}catch(const std::exception& e){
    std::cerr<<"FAIL time-quality: "<<e.what()<<'\n';
    return 1;
}
