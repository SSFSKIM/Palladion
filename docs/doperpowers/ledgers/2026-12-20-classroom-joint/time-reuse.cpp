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

#include "chair-glint.h"
#include "time-camera.h"
#include "../../../../perf/c11/pq_incremental/n1/beam_time.h"
#include "time-panel.h"
#include <sys/resource.h>

namespace room::phase {
namespace bd=room::boundary;
namespace bt=room::beam_trial;
using std::array;
using std::vector;
using std::cout;
using Tick=std::int64_t;
using Reader=pqbeam::time::Reader;
using sweep::count;
using sweep::width;
using sweep::height;
using sweep::pixel;
constexpr int left=918,top=344;
static_assert(width==16&&height==90&&count==width*height);
constexpr Tick frame=11760000,dt=91875;
static_assert(dt*128==frame);
constexpr int overlap=3,period=64,copies=4,extent=width+overlap*(copies-1);

inline bool same(double a,double b){
    return std::bit_cast<uint64_t>(a)==std::bit_cast<uint64_t>(b);
}
inline bool same(V a,V b){return same(a.x,b.x)&&same(a.y,b.y)&&same(a.z,b.z);}
inline bool same(const Light& a,const Light& b){
    return same(a.base,b.base)&&same(a.edit,b.edit)&&same(a.alpha,b.alpha)&&
           same(a.target,b.target)&&same(a.gain,b.gain);
}
inline int ordinal(Tick t,Tick start){
    check(t>=start&&t<start+2*frame&&(t-start)%dt==0,"invalid SDK tick");
    return int((t-start)/dt);
}

// No tolerant equality: changing a camera vector, translating by even a
// slightly fractional amount or changing the scene invalidates sharing.
// Increasing cx by d gives a ray at x-d in the base camera.
inline int translation(const Camera& base,const Camera& c){
    check(same(c.eye,base.eye)&&same(c.forward,base.forward)&&same(c.right,base.right)&&
          same(c.up,base.up)&&same(c.focal,base.focal),"not a horizontal sensor shift");
    double d=c.cx-base.cx;
    check(d>=0&&d<=extent-width&&d==int(d),"nonintegral source key");
    return int(d);
}
inline Pixel source(Pixel p,int d){return {p.first-d,p.second};}
inline int address(Pixel p){
    check(p.first>=left+width-extent&&p.first<left+width&&p.second>=top&&p.second<top+height,
          "phase key outside panel");
    return (p.first-(left+width-extent))*height+p.second-top;
}

// Cover actual lowest and highest ticks, the integer seam, one-Flick
// perturbations, the first repeated phase and its opposite panel edges.
inline void controls(const World& w,Tick start){
    auto rejects=[&](Tick t){
        try{(void)ordinal(t,start);}catch(const std::runtime_error&){return true;}
        return false;
    };
    check(rejects(start-1)&&rejects(start+1)&&rejects(start+255*dt+1)&&rejects(start+2*frame),
          "accepted off-grid or outside tick");
    check(ordinal(start,start)==0&&ordinal(start+255*dt,start)==255&&
          ordinal(start+frame,start)==128,"missed endpoint tick");
    auto low=sweep::pose(w,start,start),mid=sweep::pose(w,start+frame,start);
    auto high=sweep::pose(w,start+255*dt,start);
    check(low.cx==954&&mid.cx==960&&high.cx==966.-3./64,"wrong principal point extremes");
    auto base=sweep::pose(w,start+63*dt,start);
    check(translation(base,high)==9&&translation(low,mid)==6&&
          source(pixel(0),9)==Pixel{909,344}&&source(pixel(count-1),0)==Pixel{933,433},
          "wrong source shift sign");
    bool rejected=false;
    try{(void)translation(low,high);}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"aliased unequal phases");
    auto moved=mid;
    moved.eye.x=std::nextafter(mid.eye.x,100.);
    rejected=false;
    try{(void)translation(low,moved);}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"accepted moving pinhole");
    for(Pixel p:{pixel(0),pixel(count-1)}){
        auto r=source(p,9);
        check(same(base.ray(r.first,r.second),high.ray(p.first,p.second)),"translated ray changed");
    }
    cout<<"phaseControls low=0 high=255 offgrid=1 nonidentical=1 eye=1 shift=9\n";
}

struct Arm {
    const char* name;
    int n;
    bool screenMid,sceneMid;
    int index(int i,bool mid)const{return (128/n)*i+(mid?64/n:0);}
};
// Independent workloads, no reuse or amortisation between estimators.
constexpr Arm arms[]{
    {"8left",8,false,false},{"8mixed",8,false,true},{"8mid",8,true,true},
    {"16mid",16,true,true},{"32mid",32,true,true},{"64mid",64,true,true},
    {"128left",128,false,false}
};

inline void compare(const bd::Cell& a,const bd::Cell& b,bool hard){
    check(a.uniform==b.uniform&&joint::sameCut(a.cut,b.cut),"phase proof or ordered moments");
    if(!hard)return; // A constant may borrow a whole cut with unused rings.
    check(!a.pieces.empty()&&a.pieces.size()==b.pieces.size(),"phase polygon count");
    for(size_t i=0;i<a.pieces.size();++i){
        auto& l=a.pieces[i];auto& r=b.pieces[i];
        check(l.face==r.face&&l.polygon.size()==r.polygon.size(),"phase polygon owner");
        for(size_t k=0;k<l.polygon.size();++k){
            auto x=l.polygon[k],y=r.polygon[k];
            check(same(x.x,y.x)&&same(x.y,y.y),"phase ring coordinates");
        }
    }
}

// Borrow from the immutable decoded Reader. Four slices of geometry
// inputs per phase; only tail tuples are decoded a second time.
struct Slice {
    int f,j,k; // exposure, selected ordinal, backdrop SDK index within exposure
    Tick tick;
    Camera c;
    vector<const pqbeam::Record*> records;
    vector<joint::Input> rows;
    vector<bool> hard;
    int visible=0;
    Slice(const World& w,const Reader& data,Tick start,Arm arm,int frameIndex,int ordinalIndex)
        :f(frameIndex),j(ordinalIndex),k(arm.index(j,arm.sceneMid)),tick(data.tick(f,k)),
         c(sweep::pose(w,tick,start)){
        int s=arm.index(j,arm.screenMid);
        records.reserve(count);rows.reserve(count);hard.reserve(count);
        for(int i=0;i<count;++i){
            const auto& r=data.at(i,f,s);
            records.push_back(&r);
            auto d=sweep::read(r);
            const auto& state=d.screen;
            check(state.a>=0&&state.a<=1&&(state.a==1||r.type!=pqbeam::Type::Zero),
                  "invalid or undefined Screen step");
            rows.push_back(d);
            visible+=state.a<1;
            hard.push_back(state.a<1&&r.type==pqbeam::Type::Boundary);
        }
    }
    size_t bytes()const{
        return records.capacity()*sizeof(const pqbeam::Record*)+rows.capacity()*sizeof(joint::Input)
                +(hard.capacity()+7)/8;
    }
};

// Only the second half of each exposure is out of order. Re-read
// those stock tuples rather than copying them into a second buffer.
// Hold unrounded pre-film values for nonopaque tail steps only.
struct Tail {
    vector<Light> light;
    size_t bytes()const{return light.capacity()*sizeof(Light);}
};
struct Replay {
    vector<ink::TimeRuns> stream;
    vector<Tail> tails;
    ink::TimeBill work;
    long stored=0;
    explicit Replay(Arm a):stream(2*count,ink::TimeRuns(a.n)),tails(a.n){}
    void push(const Slice& s,int i,const Light& v){
        int h=int(tails.size())/2;
        if(s.j<h){stream[s.f*count+i].add(s.rows[i].screen,v,work);return;}
        auto& tail=tails[s.f*h+s.j-h];
        if(i==0)tail.light.reserve(s.visible);
        if(s.rows[i].screen.a<1){tail.light.push_back(v);++stored;}
    }
    void flush(Arm a,const Reader& src){
        int h=int(tails.size())/2;
        for(int f=0;f<2;++f)for(int j=0;j<h;++j){
            const auto& t=tails[f*h+j];
            int step=a.index(j+h,a.screenMid);
            size_t at=0;
            for(int i=0;i<count;++i){
                auto state=sweep::read(src.at(i,f,step)).screen;
                stream[f*count+i].add(state,state.a==1?Light{}:t.light.at(at++),work);
            }
            check(at==t.light.size(),"phase tail length");
        }
    }
    size_t tailBytes()const{
        size_t n=tails.capacity()*sizeof(Tail);
        for(auto& t:tails)n+=t.bytes();
        return n;
    }
};

struct Work {
    bd::Geometry geometry;
    bt::Cost cost;
    Light shade(const World& w,const Slice& s,int i,const bd::Cell& cell){
        // Only the unconditioned geometry is reusable. Use the actual
        // destination pixel, tick, Screen coordinates and ordered fans.
        Pixel p=pixel(i);
        if(!s.hard[i])return cost.whole(w,s.c,p,cell.cut.whole);
        bd::Mass mass;
        return cost.apply(w,s.c,p,sweep::edges(*s.records[i]),cell.pieces,mass);
    }
    void print(const char* label,Arm a,long n)const{
        check(cost.independent+cost.conditioned==n,"phase shading census");
        cout<<"phasePath arm="<<a.name<<" route="<<label<<" shaded="<<n
            <<" whole="<<cost.independent<<" conditioned="<<cost.conditioned
            <<" edgeCopies="<<cost.edgeCopies<<'\n';
        geometry.print();
        cost.calc.print();cost.lights.print(label);
    }
};

// Direct verification holds the direct Light (not visible to replay)
// at its chronological position. No sum from the grouped order is
// substituted for a chronological addition.
struct Audit {
    struct Sample {ink::State state;Light value;};
    vector<Sample> log;
    vector<Pixel> xy;
    ink::TimeBill bill;
    long checked=0,rings=0,vertices=0,ordered=0;
    explicit Audit(Arm a):log(2*a.n*count){
        for(int i=0;i<count;++i)xy.push_back(pixel(i));
    }
    void compareSite(const Slice& s,int i,Pixel src,const Camera& base,
                     const bd::Cell& got,const bd::Cell& expected){
        Pixel p=pixel(i);
        check(same(base.ray(src.first,src.second),s.c.ray(p.first,p.second)),
              "translated origin mismatch");
        compare(got,expected,s.hard[i]);
        ++checked;
        ordered+=long(got.cut.whole.size());
        if(s.hard[i])for(auto& piece:got.pieces){++rings;vertices+=long(piece.polygon.size());}
    }
    void finish(Arm a,Replay& candidate){
        for(int f=0;f<2;++f)for(int i=0;i<count;++i){
            ink::TimeRuns expected(a.n);
            for(int j=0;j<a.n;++j){
                const auto& sample=log[(f*a.n+j)*count+i];
                expected.add(sample.state,sample.value,bill);
            }
            auto& stream=candidate.stream[f*count+i];
            auto got=stream.finish(candidate.work);
            auto ref=expected.finish(bill);
            check(same(got.base,ref.base)&&same(got.edit,ref.edit)&&
                  same(stream.closedBase,expected.closedBase)&&same(stream.closedEdit,expected.closedEdit),
                  "phase linear or continuous colour mismatch");
        }
        check(bill.pixels==2*count&&candidate.work.pixels==bill.pixels&&
              candidate.work.runs==bill.runs&&candidate.work.steps==2*a.n*count,
              "phase chronological closure");
    }
};

struct Trial {
    Arm arm;
    Replay output;
    Work shared,fresh;
    Audit audit;
    long groups=0,visible=0,hard=0,distinct=0,hardKeys=0,hidden=0;
    long scatter=0,slotVisits=0;
    size_t peakBatch=0,peakRouting=0;
    array<long,5> fanout{};
    explicit Trial(Arm a):arm(a),output(a),audit(a){}

    void group(const World& w,const Reader& data,Tick start,int ordinalInHalf){
        ++groups;
        vector<Slice> batch;batch.reserve(copies);
        for(int f=0;f<2;++f)for(int h=0;h<2;++h)
            batch.emplace_back(w,data,start,arm,f,ordinalInHalf+h*(arm.n/2));
        const Slice& first=batch.front();
        size_t held=batch.capacity()*sizeof(Slice);
        vector<Pixel> keys;
        vector<joint::Input> rows;
        vector<bool> mask;
        array<int,extent*height> index;
        array<unsigned char,extent*height> uses{}; // diagnostic only
        index.fill(-1);
        array<int,copies> delta{};
        for(int b=0;b<copies;++b){
            auto& s=batch[b];
            held+=s.bytes();
            int steps=ordinal(s.tick,start)-ordinal(first.tick,start);
            delta[b]=translation(first.c,s.c);
            check(steps==b*period&&delta[b]==b*overlap,"invalid phase spacing");
            for(int i=0;i<count;++i){
                ++slotVisits;
                if(s.rows[i].screen.a==1){++hidden;continue;}
                ++visible;hard+=s.hard[i];
                auto p=source(pixel(i),delta[b]);
                int key=address(p);
                auto& k=index[key];
                if(k<0){
                    k=int(keys.size());keys.push_back(p);
                    rows.push_back(s.rows[i]);mask.push_back(false);
                }
                if(s.hard[i]&&!mask[k]){mask[k]=true;++hardKeys;}
                ++uses[k];
            }
        }
        for(size_t k=0;k<keys.size();++k)++fanout.at(uses[k]);
        peakBatch=std::max(peakBatch,held);
        peakRouting=std::max(peakRouting,sizeof(index)+sizeof(delta)+
            keys.capacity()*sizeof(Pixel)+rows.capacity()*sizeof(joint::Input)+(mask.capacity()+7)/8);
        distinct+=long(keys.size());
        // All geometry keys are determined before direct control.
        // One requested ring list suffices for every Boundary at that
        // address. Never merge Screen or light across these records.
        auto cells=shared.geometry.solve(w,first.c,keys,rows,mask);
        check(cells.size()==keys.size(),"missing translated cells");

        for(int b=0;b<copies;++b){
            auto& s=batch[b];
            auto direct=fresh.geometry.solve(w,s.c,audit.xy,s.rows,s.hard);
            check(direct.size()==count,"fresh cell count");
            for(int i=0;i<count;++i){
                auto& control=audit.log[(s.f*arm.n+s.j)*count+i];
                control.state=s.rows[i].screen;
                Light v;
                if(s.rows[i].screen.a<1){
                    auto p=source(pixel(i),delta[b]);
                    auto& cell=cells.at(index[address(p)]);
                    ++scatter;
                    try{
                        v=shared.shade(w,s,i,cell);
                        audit.compareSite(s,i,p,first.c,cell,direct[i]);
                        control.value=fresh.shade(w,s,i,direct[i]);
                        check(same(v,control.value),"phase pre-film light differs");
                    }catch(const std::exception&){
                        std::cerr<<"phase context arm="<<arm.name<<" tick="<<s.tick
                            <<" xy="<<pixel(i).first<<","<<pixel(i).second<<" sourceX="<<p.first
                            <<" shift="<<delta[b]<<" hard="<<s.hard[i]<<'\n';
                        throw;
                    }
                }
                output.push(s,i,v);
            }
        }
    }
    void finish(const Reader& data){
        output.flush(arm,data);
        audit.finish(arm,output);
        check(groups*copies==2*arm.n&&slotVisits==2*arm.n*count&&hidden+visible==slotVisits&&
              visible==scatter&&audit.checked==visible&&fresh.geometry.visible==visible&&
              shared.geometry.visible==distinct&&fresh.geometry.cost.requests==hard&&
              shared.geometry.cost.requests==hardKeys&&
              fanout[1]+fanout[2]+fanout[3]+fanout[4]==distinct&&
              fanout[1]+2*fanout[2]+3*fanout[3]+4*fanout[4]==visible,"phase key accounting");
        cout<<"phaseKeys arm="<<arm.name<<" groups="<<groups<<" input="<<slotVisits
            <<" hidden="<<hidden<<" visible="<<visible<<" distinct="<<distinct<<" reused="<<visible-distinct
            <<" boundary="<<hard<<" boundaryKeys="<<hardKeys<<" multiplicity="<<fanout[1]<<","<<fanout[2]
            <<","<<fanout[3]<<","<<fanout[4]<<" scatter="<<scatter<<'\n';
        cout<<"phaseMemory arm="<<arm.name<<" peakSlices="<<peakBatch<<" peakRouting="<<peakRouting
            <<" activeRuns="<<output.stream.capacity()*sizeof(ink::TimeRuns)
            <<" sourceLookups="<<slotVisits+arm.n*count<<" tailLights="<<output.stored
            <<" tailBytes="<<output.tailBytes()<<" tailReDecode="<<arm.n*count
            <<" indexInit="<<groups*extent*height<<" auditFanoutBytes="<<extent*height<<" auditLogBytes="<<audit.log.capacity()*sizeof(Audit::Sample)<<'\n';
        shared.print("shared",arm,visible);output.work.print("shared");
        fresh.print("fresh",arm,visible);audit.bill.print("fresh");
        cout<<"phaseExact arm="<<arm.name<<" cells="<<audit.checked<<" parts="<<audit.ordered
            <<" polygons="<<audit.rings<<" vertices="<<audit.vertices<<" endpoints="<<audit.bill.pixels
            <<" mismatches=0"<<std::endl;
    }
};

inline void run(const World& w,const Reader& data){
    Tick start=data.tick(0,0);
    check(start>0&&start<=std::numeric_limits<Tick>::max()-2*frame,"unsafe clock range");
    for(int f=0;f<2;++f)for(int k=0;k<128;++k){
        Tick t=data.tick(f,k);
        check(ordinal(t,start)==128*f+k&&data.index(f,t)==k,"different SDK grid");
    }
    for(int i=0;i<count;++i)
        check(pixel(i)==Pixel{left+i/height,top+i%height},"wrong phase site order");
    cout<<"phaseInput first="<<start<<" last="<<data.tick(1,127)<<" tickSpacing="<<dt
        <<" readerBytes="<<data.bytes()<<'\n';
    controls(w,start);
    for(auto arm:arms){
        // Check the selected left or midpoint against the absolute
        // SDK timestamps. The pose above consumes tick(), not this
        // arithmetic. Only the deliberate mixed arm may pair phases.
        for(int f=0;f<2;++f)for(int j=0;j<arm.n;++j){
            for(bool mid:{arm.screenMid,arm.sceneMid}){
                Tick num=frame*(2*j+int(mid));
                check(num%(2*arm.n)==0&&data.tick(f,arm.index(j,mid))==
                      data.tick(f,0)+num/(2*arm.n),"arm not on SDK sample");
            }
        }
        Trial trial(arm);
        for(int j=0;j<arm.n/2;++j)trial.group(w,data,start,j);
        trial.finish(data);
    }
}
} // namespace room::phase

int main(int argc,char** argv)try{
#ifdef __linux__
    rlimit limit{};
    room::check(getrlimit(RLIMIT_AS,&limit)==0,"missing AS limit");
    constexpr rlim_t cap=960UL<<20;
    if(limit.rlim_cur>cap){
        limit.rlim_cur=cap;
        room::check(setrlimit(RLIMIT_AS,&limit)==0,"cannot lower AS limit");
    }
    room::check(getrlimit(RLIMIT_AS,&limit)==0&&limit.rlim_cur<=cap,"missing AS cap");
#endif
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::check(argc==2,"expected TIME_PACKET < room.txt");
    room::joint::sparseControls();
    room::joint::rankControls();
    room::boundary::polygonControls();
    room::ink::timeControls();
    pqbeam::time::controls();
    const room::World world(std::cin);
    const room::phase::Reader data(argv[1]);
    room::phase::run(world,data);
#ifdef __linux__
    rusage usage{};
    room::check(getrusage(RUSAGE_SELF,&usage)==0&&usage.ru_maxrss>0,"missing peak RSS");
    std::cout<<"phaseProcess softASBytes="<<limit.rlim_cur<<" peakRSSBytes="<<1024L*usage.ru_maxrss<<'\n';
#endif
    std::cout<<"PASS time-reuse arms="<<std::size(room::phase::arms)<<" sites="<<room::phase::count<<'\n';
}catch(const std::exception& e){
    std::cerr<<"FAIL time-reuse: "<<e.what()<<'\n';
    return 1;
}
