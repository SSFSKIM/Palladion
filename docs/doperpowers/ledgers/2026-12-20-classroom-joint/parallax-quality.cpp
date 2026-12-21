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
#include "parallax-camera.h"
#include "parallax-light.h"
#include "parallax-exact-light.h"
#include "parallax-geometry.h"
#ifdef __linux__
#include <sys/resource.h>
#endif

// Preserve the direct All baseline and phase controls from time-quality.cpp.
// Geometry and the ordinary view are fresh at every actual backdrop tick.
namespace room::eye_trial {
using sweep::width;
using sweep::height;
using sweep::count;
using sweep::pixel;
using sweep::duration;
using sweep::Singletons;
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
enum { Left,Mixed,Mid,M16,M32,M64,Rules };
constexpr Rule rules[Rules]={
    {"8left",8,false,false},{"8mixed",8,false,true},{"8mid",8,true,true},
    {"16mid",16,true,true},{"32mid",32,true,true},{"64mid",64,true,true}
};
inline void clockControls(const Reader& src){
    check(src.tick(0,0)==200*duration,"wrong CLOCK start");
    for(int f=0;f<2;++f)for(int j=0;j<128;++j){
        auto t=src.tick(f,j);
        check(t==(200+f)*duration+j*(duration/128)&&src.index(f,t)==j,"unexpected SDK tick");
    }
    check(pixel(0)==Pixel{918,344}&&pixel(89)==Pixel{918,433}&&
          pixel(90)==Pixel{919,344}&&pixel(count-1)==Pixel{933,433},"panel order");
    cout<<"parallaxClock sites="<<count<<" ticks=256 first="<<src.tick(0,0)<<" last="<<src.tick(1,127)
        <<" decodedBytes="<<src.bytes()<<" cohorts=64mid clearScreen=128\n";
    for(int f=0;f<2;++f){
        for(int j=0;j<8;++j){
            check(rules[Left].slot(src,f,j,false)==j*16&&rules[Mid].slot(src,f,j,true)==j*16+8,
                  "eight-step control");
        }
        check(rules[M64].slot(src,f,63,true)==127,
              "missed final real tick");
    }
}

// Diagnostic cohorts use the same finite 64mid geometry for every
// schedule. Clear Screen is checked on all 128 records after rendering.
enum : unsigned { Rail=1,Crossing=2,NotClear=4,Edge=8 };
struct Frame {
    quality::Field field=quality::Field(count),single=quality::Field(count),fixed=quality::Field(count);
    // Normalized owner share times the remaining Screen transmission.
    // This is an exposure diagnostic, not a colour compositing weight.
    vector<double> mean=vector<double>(count),maximum=vector<double>(count);
    vector<int> peakSlot=vector<int>(count,-1);
    vector<unsigned> flags=vector<unsigned>(count);
};
using Pair=array<Frame,2>;
struct Work {
    parallax::Geometry geometry;
    bt::Cost cost;
    ink::TimeBill runs;
    long visible=0,cuts=0,geometric=0,transmitted=0,crossings=0,offset=0;
    double area=0,share=0;
    void print(const Rule& rule,int f)const{
        check(geometry.scans==count*rule.n&&geometry.visible==visible&&
              cost.conditioned==cuts&&runs.steps==geometry.scans&&runs.pixels==count&&
              runs.audit8.pixels==(rule.n==8?count:0)&&
              offset==(rule.screenMid==rule.sceneMid?0:rule.n),"time panel work drift");
        cout<<"parallaxWork arm="<<rule.name<<" frame="<<200+f<<" poses="<<rule.n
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

inline bool same(double a,double b){
    return std::bit_cast<std::uint64_t>(a)==std::bit_cast<std::uint64_t>(b);
}
inline bool identical(const Light& a,const Light& b){
    for(int k=0;k<3;++k)
        if(!same(a.base[k],b.base[k])||!same(a.edit[k],b.edit[k]))return false;
    return same(a.alpha,b.alpha);
}

inline Frame render(const World& w,const Reader& src,const vector<Pixel>& sites,int f,Rule rule){
    Frame out;
    Work work;
    ink::TimeBill alternative,stationary;
    parallax::Frozen shadow;
    parallax::ExactLight exact;
    const auto start=src.tick(0,0);
    const auto frozen=parallax::pose(w,start+duration,start);
    vector<ink::TimeRuns> fixed(count,ink::TimeRuns(rule.n));
    vector<Singletons> split(count);
    vector<ink::TimeRuns> streams(count,ink::TimeRuns(rule.n));
    vector<joint::Input> rows(count);
    vector<bool> hard(count);
    for(int j=0;j<rule.n;++j){
        int s=rule.slot(src,f,j,rule.screenMid),k=rule.slot(src,f,j,rule.sceneMid);
        auto screen=src.tick(f,s),scene=src.tick(f,k);
        check(scene-screen==(rule.screenMid==rule.sceneMid?0:duration/16),"phase offset drift");
        work.offset+=screen!=scene;
        auto c=parallax::pose(w,scene,start);
        if(!j||j==rule.n-1)
            cout<<"parallaxSample arm="<<rule.name<<" frame="<<200+f<<" j="<<j
                <<" screen="<<screen<<" scene="<<scene<<" anchorDx="<<sweep::shift(scene,start)<<" eye="<<c.eye.x<<","<<c.eye.y<<","<<c.eye.z<<'\n';
        for(int i=0;i<count;++i){
            auto& r=src.at(i,f,s);
            auto& d=rows[i];d=sweep::read(r);
            check(!d.cut&&d.screen.a>=0&&d.screen.a<=1,"invalid time record");
            hard[i]=d.screen.a<1&&r.type==bt::Type::Boundary;
            check(d.screen.a==1||r.type!=bt::Type::Zero,"exposed zero-mass field");
        }
        auto cells=work.geometry.solve(w,c,sites,rows,hard);
        check(cells.size()==count,"truncated time visibility");
        for(int i=0;i<count;++i){
            auto p=sites[i];
            auto& state=rows[i].screen;
            Light light,still;
            if(state.a<1){
                ++work.visible;
                auto& cell=cells[i];
                double rail=0,through=0;
                for(auto& part:cell.cut.whole)if(glint::rail(part.face))rail+=part.mass;
                boundary::Mass m{};
                if(hard[i]){
                    ++work.cuts;out.flags[i]|=Edge;
                    light=work.cost.apply(w,c,p,sweep::edges(src.at(i,f,s)),cell.pieces,m);
                    for(auto& [id,r]:m.weighted)if(glint::rail(id))through+=r.mass/m.z;
                }else{
                    light=work.cost.whole(w,c,p,cell.cut.whole);
                    through=rail;
                }
                auto candidate=exact.shade(w,c,p,cell.cut.whole,hard[i]?&m:nullptr);
                check(parallax::sameLight(candidate,light),"cached current light changed an ordered response");
                light=candidate;
                // The only input changing in this shadow is the view
                // direction at the same moving surface centroids.
                still=shadow.shade(w,c,frozen,p,cell.cut.whole,hard[i]?&m:nullptr);
                check(identical(light,shadow.live)&&same(light.alpha,still.alpha),
                      "view diagnostic changed ordered live light or coverage");
                double exposed=through*(1-state.a);
                out.mean[i]+=exposed/rule.n;
                if(exposed>out.maximum[i]){out.maximum[i]=exposed;out.peakSlot[i]=k;}
                work.area+=rail;work.share+=through;
                work.geometric+=rail>motion_detail::eps;
                if(through>motion_detail::eps){
                    ++work.transmitted;out.flags[i]|=Rail;
                    if(hard[i]){++work.crossings;out.flags[i]|=Crossing;}
                }
            }
            streams[i].add(state,light,work.runs);
            split[i].add(state,light,alternative);
            fixed[i].add(state,still,stationary);
        }
    }
    for(int i=0;i<count;++i){
        auto value=streams[i].finish(work.runs);
        out.field[i]=quality::make(value.base,streams[i].closedBase);
        out.single[i]=split[i].output(rule.n);
        auto other=fixed[i].finish(stationary);
        out.fixed[i]=quality::make(other.base,fixed[i].closedBase);
    }
    work.print(rule,f);
    check(shadow.poses==work.visible&&shadow.hardPoses==work.cuts&&
          shadow.owners==work.cost.lights.calls&&
          stationary.runs==work.runs.runs&&stationary.views==work.runs.views&&
          stationary.steps==work.runs.steps,"frozen run support changed");
    check(exact.poses==shadow.poses&&exact.hardPoses==shadow.hardPoses&&
          exact.owners==shadow.owners&&exact.sky==work.cost.lights.sky&&
          exact.lit==work.cost.lights.lit,"cached current light changed support");
    exact.print(rule.name,200+f);
    shadow.print(rule.name,200+f);
    stationary.print((string("frozen-")+rule.name).c_str());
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
    rail.print(label+" rail64");clearRail.print(label+" clearRail64");
    cross.print(label+" crossing64");edge.print(label+" boundary64");
    offRail.print(label+" other64");
}
inline void compare(const array<Pair,Rules>& images,int a,int b){
    string label=string(rules[a].name)+"-"+rules[b].name;
    Frame jump;
    for(int f=0;f<2;++f){
        Frame d;
        for(int i=0;i<count;++i){
            d.field[i]=images[a][f].field[i]-images[b][f].field[i];
            d.flags[i]=images[M64][f].flags[i];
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


// Temporal exposure at the rail and actual horizontal image contrast
// are different questions. Flag a lost local maximum or minimum at
// the same rounded pixel-channel, not a claim about object identity.
inline int extremum(int l,int m,int r){
    return std::max(0,m-std::max(l,r))-std::max(0,std::min(l,r)-m);
}
struct Peaks {
    long total=0,lost=0,extra=0,opposite=0,halved=0,railLost=0;
    int worst=0,position=-1,channel=-1;
    void add(int i,int c,int a,int b,bool rail){
        total+=b!=0;
        if(b&&a*b<=0){
            ++lost;railLost+=rail;opposite+=a!=0;
            if(std::abs(b)>std::abs(worst)){worst=b;position=i;channel=c;}
        }
        extra+=a&&a*b<=0;
        halved+=b&&a*b>0&&2*std::abs(a)<=std::abs(b);
    }
};
inline void peakControls(){
    Peaks p;
    p.add(1,0,extremum(5,4,3),extremum(1,9,2),true);
    p.add(2,1,extremum(1,7,3),extremum(6,2,7),false);
    p.add(3,2,extremum(5,3,6),extremum(5,1,6),false);
    check(p.total==3&&p.lost==2&&p.railLost==1&&p.extra==1&&p.opposite==1&&p.halved==1&&
          p.worst==7&&p.position==1&&extremum(8,8,7)==0,"parallax peak control");
}
inline void coverage(const Frame& x,const Frame& ref,const Rule& rule,int f){
    Peaks peaks;
    int at=0;
    long seen=0,miss=0,extra=0,crossRef=0,crossMiss=0,half=0;
    double areaSSE=0,largestLoss=0,maximumSSE=0;
    for(int i=0;i<count;++i){
        bool a=x.flags[i]&Rail,b=ref.flags[i]&Rail;
        seen+=b;miss+=b&&!a;extra+=a&&!b;
        crossRef+=bool(ref.flags[i]&Crossing);
        crossMiss+=(ref.flags[i]&Crossing)&&!(x.flags[i]&Crossing);
        double delta=x.mean[i]-ref.mean[i],loss=ref.maximum[i]-x.maximum[i];
        areaSSE+=delta*delta;maximumSSE+=loss*loss;
        half+=ref.maximum[i]>motion_detail::eps&&2*x.maximum[i]<=ref.maximum[i];
        if(loss>largestLoss){largestLoss=loss;at=i;}
        if(i<height||i+height>=count)continue;
        for(int c=0;c<3;++c){
            auto peak=[&](const Frame& z){
                auto code=[&](int k){return int(z.field[k].bytes[c]);};
                return extremum(code(i-height),code(i),code(i+height));
            };
            peaks.add(i,c,peak(x),peak(ref),b);
        }
    }
    cout<<"parallaxCoverage "<<rule.name<<" frame="<<200+f
        <<" refRail="<<seen<<" missed="<<miss<<" extra="<<extra
        <<" refCrossing="<<crossRef<<" missedCrossing="<<crossMiss
        <<" meanRms="<<std::sqrt(areaSSE/count)<<" maxRms="<<std::sqrt(maximumSSE/count)
        <<" halvedPeak="<<half<<" largestLoss="<<largestLoss;
    if(largestLoss>0)cout<<" xy="<<pixel(at).first<<","<<pixel(at).second
        <<" test="<<x.maximum[at]<<" slot="<<x.peakSlot[at]
        <<" ref="<<ref.maximum[at]<<" refSlot="<<ref.peakSlot[at];
    cout<<"\nparallaxPeaks "<<rule.name<<" frame="<<200+f<<" ref="<<peaks.total
        <<" lost="<<peaks.lost<<" extra="<<peaks.extra<<" opposite="<<peaks.opposite
        <<" sameSignHalved="<<peaks.halved<<" lostOnRail="<<peaks.railLost;
    if(peaks.position>=0)cout<<" worstSigned="<<peaks.worst<<" at="<<pixel(peaks.position).first
        <<","<<pixel(peaks.position).second<<","<<"RGB"[peaks.channel];
    cout<<'\n';
}

// At a fixed clock, freeze only the view used for lighting. Then
// subtract that effect at 64mid to separate a change in the schedule
// comparison from a bias common to both rates. No subtraction of RMS.
inline void viewScores(const array<Pair,Rules>& images,int a){
    quality::Score bias[3],rail[3],frozen[3],interaction[3];
    for(int i=0;i<count;++i){
        Pixel p=pixel(i);
        quality::Signal prevBias{},prevFixed{},prevInteraction{};
        bool hit=false;
        for(int f=0;f<2;++f){
            const auto& x=images[a][f];const auto& ref=images[M64][f];
            auto d=x.fixed[i]-x.field[i];
            auto q=x.fixed[i]-ref.fixed[i];
            auto h=d-(ref.fixed[i]-ref.field[i]);
            auto checkSum=(q-h)-(x.field[i]-ref.field[i]);
            check(peak(checkSum.rgb)<1e-10&&peak(checkSum.bytes)==0,"parallax view decomposition");
            bias[f].add(p,d);frozen[f].add(p,q);interaction[f].add(p,h);
            if(ref.flags[i]&Rail){hit=true;rail[f].add(p,d);}
            if(f){
                bias[2].add(p,d-prevBias);
                frozen[2].add(p,q-prevFixed);
                interaction[2].add(p,h-prevInteraction);
                if(hit)rail[2].add(p,d-prevBias);
            }
            prevBias=d;prevFixed=q;prevInteraction=h;
        }
    }
    for(int f=0;f<3;++f){
        string label=string("eyeTerm ")+rules[a].name+" "+(f==2?"jump":std::to_string(200+f));
        bias[f].print(label+" frozen-live");
        rail[f].print(label+" frozen-live-rail64");
        if(a!=M64){
            frozen[f].print(label+" frozen-frozen64");
            interaction[f].print(label+" interaction");
        }
    }
}

inline void run(const World& w,const Reader& src){
    clockControls(src);
    peakControls();
    sweep::singletonControls();
    parallax::lightControls();
    parallax::exactLightControls();
    parallax::admit(w,src);
    parallax::geometryControls(w);
    vector<Pixel> sites;
    for(int i=0;i<count;++i)sites.push_back(pixel(i));
    array<Pair,Rules> images;
    for(int a=0;a<Rules;++a)for(int f=0;f<2;++f)
        images[a][f]=render(w,src,sites,f,rules[a]);
    // Freeze every image before comparing. No 128-left backdrop pass.
    for(int f=0;f<2;++f)for(int i=0;i<count;++i)for(int j=0;j<128;++j){
        const auto& rec=src.at(i,f,j);
        if(rec.type!=bt::Type::Constant||!(sweep::read(rec).screen==ink::State{})){
            images[M64][f].flags[i]|=NotClear;break;
        }
    }
    // Only the Screen tick changes here. A wholly clear Screen
    // must give the same colour at the identical backdrop poses.
    long controls=0;
    for(int f=0;f<2;++f)for(int i=0;i<count;++i)if(!(images[M64][f].flags[i]&NotClear)){
        auto d=images[Mixed][f].field[i]-images[Mid][f].field[i];
        check(peak(d.rgb)==0&&peak(d.bytes)==0&&d.y==0,"clear Screen phase affected display");
        ++controls;
    }
    check(controls>0,"vacuous clear Screen comparison");
    cout<<"parallaxClear identical="<<controls<<'\n';
    for(int a=0;a<Rules;++a){
        viewScores(images,a);
        if(a!=M64)for(int f=0;f<2;++f)
            coverage(images[a][f],images[M64][f],rules[a],f);
    }
    for(int a=0;a<Rules;++a)if(a!=M64)compare(images,a,M64);
    compare(images,Mixed,Left); // move only the backdrop phase
    compare(images,Mixed,Mid);  // move only the Screen phase
    compare(images,Left,Mid);
    for(int a=0;a<Rules;++a)attribution(images,a);
}
} // namespace room::eye_trial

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
    room::check(argc==2,"expected CLOCK < room.txt");
    pqbeam::time::controls();
    room::ink::timeControls();
    room::joint::sparseControls();
    room::joint::rankControls();
    room::boundary::polygonControls();
    const room::World w(std::cin);
    const pqbeam::time::Reader src(argv[1]);
    room::eye_trial::run(w,src);
#ifdef __linux__
    rusage usage{};
    room::check(getrusage(RUSAGE_SELF,&usage)==0&&usage.ru_maxrss>0,"missing peak RSS");
    std::cout<<"parallaxProcess softASBytes="<<limit.rlim_cur<<" peakRSSBytes="<<1024L*usage.ru_maxrss<<'\n';
#endif
    std::cout<<"PASS parallax-quality arms="<<room::eye_trial::Rules<<" sites="<<room::eye_trial::count<<'\n';
}catch(const std::exception& e){
    std::cerr<<"FAIL parallax-quality: "<<e.what()<<'\n';
    return 1;
}
