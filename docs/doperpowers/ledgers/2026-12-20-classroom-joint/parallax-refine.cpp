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
#if defined(PQ_STREAM_CLOCK) || defined(PQ_PANEL_STUDY)
#include "parallax-tiny.h"
#endif
#ifdef PQ_STREAM_CLOCK
#include "../../../../perf/c11/pq_incremental/n1/beam_open_stream.h"
#include "parallax-pick.h"
#endif
#include <functional>
#include <cstring>
#include <filesystem>
#ifdef __linux__
#include <sys/resource.h>
#endif

// A preview owns eight *unresolved* streams of visible lighting responses.
// Final runs may cross several triplets. The already tone-mapped pilot is
// never a donor; each centre re-enters with its original weight and order.
namespace room::refine {
using namespace std;
using sweep::count;
using sweep::pixel;
using sweep::duration;
using pqbeam::time::Reader;
using pqbeam::time::Reader48;
using illumination_detail::same;

struct Image {
    struct Site {ink::Value codes; V base,edit;};
    vector<Site> data=vector<Site>(count);
    quality::Signal signal(int i)const{return quality::make(data[i].codes.base,data[i].base);}
    void compare(const Image& stock)const{
        for(int i=0;i<count;++i){
            const auto& a=data[i];const auto& b=stock.data[i];
            check(same(a.codes.base,b.codes.base)&&same(a.codes.edit,b.codes.edit)&&
                  same(a.base,b.base)&&same(a.edit,b.edit),"nested resolve changed a bit");
        }
    }
};

struct Film {
    vector<ink::TimeRuns> runs;
    ink::TimeBill bill;
    explicit Film(int n):runs(count,ink::TimeRuns(n)){}
    void add(int i,const ink::State& state,const Light& light){runs[i].add(state,light,bill);}
    Image finish(const char* label){
        Image image;
        for(int i=0;i<count;++i){
            auto& r=runs[i];
            image.data[i]={r.finish(bill),r.closedBase,r.closedEdit};
        }
        bill.print(label);
        return image;
    }
};

// A logical odd slot refers to one real SDK record. There is no
// synthesized opening record in this transport; the camera epoch is
// fixed by the shot and checked against each timestamp.
struct Split {
    pqbeam::time::ClockReader<8> centres;
    optional<pqbeam::time::ClockReader<16>> sides;
    explicit Split(const char* file):centres(file){}
    static int side(int k){
        check(k>0&&k<48&&(k&1),"not a shutter midpoint");
        return k%6==3?-1:2*(k/6)+(k%6==5);
    }
    int64_t tick(int f,int k)const{
        const int q=side(k);
        const auto t=q<0?centres.tick(f,k/6):sides.value().tick(f,q);
        check(t==(200+f)*duration+k*(duration/48),"split phase mismatch");
        return t;
    }
    int index(int f,int64_t t)const{
        int k=int((t-(200+f)*duration)/(duration/48));
        check(tick(f,k)==t,"absent midpoint");
        return k;
    }
    const pqbeam::Record& at(int i,int f,int k)const{
        const int q=side(k);
        return q<0?centres.at(i,f,k/6):sides.value().at(i,f,q);
    }
};

#ifdef PQ_STREAM_CLOCK
void verifyPackets(const char* full,const char* centre,const char* side){
    Reader48 dense(full);
    const pqbeam::OpeningStream open(string(centre)+".open");
    for(int f=0;f<2;++f){
        check(open.opening(f)==dense.tick(f,0),"wrong opening time");
        for(int i=0;i<count;++i)
            check(open.label(i,f)==dense.at(i,f,0).owner,"opening label differs from stock");
    }
    Split src(centre);
    src.sides.emplace(side);
    long fans=0;
    for(int f=0;f<2;++f)for(int k=1;k<48;k+=2){
        check(src.tick(f,k)==dense.tick(f,k),"split SDK time disagreement");
        for(int i=0;i<count;++i){
            const auto& a=src.at(i,f,k);const auto& b=dense.at(i,f,k);
            check(a.raw==b.raw&&a.owner==b.owner&&a.type==b.type&&a.edges.size()==b.edges.size(),
                  "split raw/owner/field mismatch");
            static_assert(sizeof(pqbeam::Edge)==5*sizeof(double));
            for(size_t e=0;e<a.edges.size();++e){
                check(!std::memcmp(&a.edges[e],&b.edges[e],sizeof(pqbeam::Edge)),"split edge mismatch");
                ++fans;
            }
        }
    }
    cout<<"splitAgreement records="<<2*24*count<<" edges="<<fans
        <<" labels="<<2*count<<" mismatches=0\n";
}
#endif

// Chronological control: independent stock geometry, current All and
// unbroken resolve, with no path table, lighting cache or stored centres.
Image fresh(const World& w,const auto& src,const vector<Pixel>& sites,int f,int n,const char* name,
            const std::function<void(int,int,const Light&)>& audit={}){
    Film film(n);
    boundary::Geometry geometry;
    beam_trial::Cost cost;
    vector<joint::Input> rows(count);
    vector<bool> hard(count);
    for(int j=0;j<n;++j){
        const auto tick=(200+f)*duration+(2*j+1)*(duration/(2*n));
        int k=src.index(f,tick);
        check(src.tick(f,k)==tick,"missing stock midpoint");
        auto c=parallax::pose(w,tick,200*duration);
        for(int i=0;i<count;++i){
            const auto& r=src.at(i,f,k);
            rows[i]=sweep::read(r);
            hard[i]=rows[i].screen.a<1&&r.type==pqbeam::Type::Boundary;
        }
        auto cells=geometry.solve(w,c,sites,rows,hard);
        for(int i=0;i<count;++i){
            Light x;
            if(rows[i].screen.a<1){
                boundary::Mass m{};
                if(hard[i])x=cost.apply(w,c,sites[i],sweep::edges(src.at(i,f,k)),cells[i].pieces,m);
                else x=cost.whole(w,c,sites[i],cells[i].cut.whole);
            }
            if(audit)audit(j,i,x);
            film.add(i,rows[i].screen,x);
        }
    }
    cout<<"nestedAudit frame="<<200+f<<" n="<<n<<" visible="<<geometry.visible
        <<" calls="<<cost.lights.calls<<" ggx="<<cost.lights.lit<<'\n';
    return film.finish(name);
}

struct Pilot {
    struct Slab {int64_t tick=-1;vector<Light> visible;};
    array<Slab,8> slabs;
    size_t bytes()const{
        size_t n=sizeof(*this);
        for(auto& s:slabs)n+=s.visible.capacity()*sizeof(Light);
        return n;
    }
};

struct Exposure {
    parallax::Geometry geometry;
    parallax::ExactLight light;
    boundary::Integrator calc;
    vector<joint::Input> rows=vector<joint::Input>(count);
    vector<bool> hard=vector<bool>(count);
    unsigned visited=0;
    long edges=0,edgePeak=0,replayed=0;

    void sample(const World& w,const auto& src,const vector<Pixel>& sites,
                int f,int j,Film& film,Pilot::Slab* save){
        const int k=2*j+1;
        const auto tick=src.tick(f,k);
        check(tick==(200+f)*duration+k*(duration/48)&&!(visited&(1u<<j))&&
              bool(save)==(j%3==1),"duplicate or misplaced nested pose");
        visited|=1u<<j;
        auto c=parallax::pose(w,tick,200*duration);
        size_t visible=0;
        for(int i=0;i<count;++i){
            const auto& r=src.at(i,f,k);
            rows[i]=sweep::read(r);
            double a=rows[i].screen.a;
            check(a>=0&&a<=1&&(a==1||r.type!=pqbeam::Type::Zero),"bad nested transmission");
            visible+=a<1;
            hard[i]=a<1&&r.type==pqbeam::Type::Boundary;
        }
        if(save){
            check(save->tick==-1,"overwriting pilot");
            save->tick=tick;
            save->visible.reserve(visible);
        }
        auto cells=geometry.solve(w,c,sites,rows,hard);
        for(int i=0;i<count;++i){
            Light x;
            if(rows[i].screen.a<1){
                boundary::Mass m{};
                if(hard[i]){
                    auto e=sweep::edges(src.at(i,f,k));
                    edges+=long(e.size());
                    edgePeak=max(edgePeak,long(e.capacity()*sizeof(boundary::Edge)));
                    m=calc.solve(e,cells[i].pieces);
                }
                x=light.shade(w,c,sites[i],cells[i].cut.whole,hard[i]?&m:nullptr);
                if(save)save->visible.push_back(x);
            }
            film.add(i,rows[i].screen,x);
        }
        if(save)check(save->visible.size()==visible,"pilot response count");
    }
    void replay(const auto& src,int f,int j,Film& film,const Pilot::Slab& slab){
        const int k=2*j+1;
        check(j%3==1&&slab.tick==src.tick(f,k),"wrong pilot position");
        size_t index=0;
        for(int i=0;i<count;++i){
            const auto state=sweep::read(src.at(i,f,k)).screen;
            Light x;
            if(state.a<1)x=slab.visible.at(index++);
            film.add(i,state,x);
        }
        check(index==slab.visible.size(),"unused pilot responses");
        replayed+=long(index);
    }
};

struct Pair {Image preview,final;};
struct Stage {
    Exposure work;
    Pilot pilot;
    long saved=0,owners=0,lit=0;

    Image preview(const World& w,const auto& src,const vector<Pixel>& sites,int f){
        Film first(8);
        for(int a=0;a<8;++a)work.sample(w,src,sites,f,3*a+1,first,&pilot.slabs[a]);
        auto result=first.finish("nested8");
        saved=work.light.poses;owners=work.light.owners;lit=work.light.lit;
        check(work.geometry.scans==8*count&&saved>0&&lit>0,"missing pilot");
        cout<<"nestedPreview frame="<<200+f<<" poses=8 sides=0 visible="<<saved
            <<" owners="<<owners<<" ggx="<<lit<<" retainedLight_B="<<pilot.bytes()
            <<" writes_B="<<saved*sizeof(Light)<<endl;
        return result;
    }
    Image finish(const World& w,const auto& src,const vector<Pixel>& sites,int f){
        Film final(24);
        for(int j=0;j<24;++j){
            if(j%3==1)work.replay(src,f,j,final,pilot.slabs[j/3]);
            else work.sample(w,src,sites,f,j,final,nullptr);
        }
        auto result=final.finish("nested24");
        check(work.visited==(1u<<24)-1&&work.replayed==saved&&work.geometry.scans==24*count&&
              work.geometry.visible==work.light.poses&&work.geometry.used==24&&!work.geometry.bypass,
              "incomplete nested work");
        cout<<"nestedFinal frame="<<200+f<<" poses=16 replayed="<<saved<<" visible="<<work.light.poses-saved
            <<" owners="<<work.light.owners-owners<<" ggx="<<work.light.lit-lit
            <<" reads_B="<<saved*sizeof(Light)<<" centreStateReads="<<8*count
            <<" streamCapacity_B="<<final.runs.capacity()*sizeof(ink::TimeRuns)
            <<" bothEdgeCopies="<<work.edges<<" edgePeak_B="<<work.edgePeak<<'\n';
        work.geometry.print();
        work.light.print("nested24",200+f);
        work.calc.print();
        return result;
    }
};

void run(const World& w,const Reader& reference,const Reader48& src){
    parallax::admit(w,reference);
    vector<Pixel> sites;
    for(int i=0;i<count;++i)sites.push_back(pixel(i));
    array<quality::Score,2> jumps{};
    array<quality::Field,2> prior{quality::Field(count),quality::Field(count)};
    for(int f=0;f<2;++f){
        for(int j=0;j<48;++j){
            auto tick=src.tick(f,j);
            check(tick==(200+f)*duration+j*(duration/48)&&src.index(f,tick)==j,"48-left grid");
        }
        Stage stage;
        const Pair pair{stage.preview(w,src,sites,f),stage.finish(w,src,sites,f)};
        pair.preview.compare(fresh(w,reference,sites,f,8,"stock8"));
        pair.final.compare(fresh(w,src,sites,f,24,"stock24"));
        auto fine=fresh(w,reference,sites,f,64,"stock64");
        cout<<"nestedExact frame="<<200+f<<" pixels="<<count<<" rates=8,24"
            <<" channelsPerPixel=12 mismatches=0\n";
        for(int a=0;a<2;++a){
            quality::Score endpoint;
            for(int i=0;i<count;++i){
                auto d=(a?pair.final:pair.preview).signal(i)-fine.signal(i);
                endpoint.add(sites[i],d);
                if(f)jumps[a].add(sites[i],d-prior[a][i]);
                prior[a][i]=d;
            }
            endpoint.print(string(a?"24mid":"8mid")+"-64mid All "+to_string(200+f)+" value");
        }
    }
    jumps[0].print("8mid-64mid All jump value");
    jumps[1].print("24mid-64mid All jump value");
}
} // namespace room::refine

#ifdef PQ_STREAM_CLOCK
#include "parallax-display.h"
#include "parallax-revise.h"
void streamPlayback(const char* centres,const char* sides,const std::function<void(bool)>& emit){
    using namespace room::refine;
    const room::World w(std::cin);
    std::vector<room::Pixel> sites;
    for(int i=0;i<room::sweep::count;++i)sites.push_back(pixel(i));
    std::array<Stage,2> stages;
    std::array<Pair,2> images;
    emit(false);
    const auto labelPath=std::string(centres)+".open";
    const pqbeam::OpeningStream open(labelPath);
    const room::parallax::OpeningPicks picks(w,open);
    Split src(centres);
    std::array<display::Delivery,2> receivers{display::Delivery(0),display::Delivery(1)};
    for(int f=0;f<2;++f){
        images[f].preview=stages[f].preview(w,src,sites,f);
        receivers[f].preview(images[f].preview,picks,f);
    }
    room::check(!std::filesystem::exists(sides),"premature side packet");
    std::cout<<"splitReady frames=2 poses=16 pilot_B="<<std::filesystem::file_size(centres)
             <<" opening_B="<<std::filesystem::file_size(labelPath)<<" openingDecoded_B="<<open.bytes()
             <<" picks_B="<<picks.bytes()<<" auditDepth_B="<<picks.auditBytes()
             <<" decoded_B="<<src.centres.bytes()<<" side_B=0 retainedLight_B="
             <<stages[0].pilot.bytes()+stages[1].pilot.bytes()<<std::endl;
    emit(true);
    src.sides.emplace(sides);
    for(int f=0;f<2;++f){
        images[f].final=stages[f].finish(w,src,sites,f);
        receivers[f].finish(images[f].final,picks,f);
    }
    std::cout<<"splitComplete frames=2 newPoses=32 side_B="<<std::filesystem::file_size(sides)
             <<" decodedSide_B="<<src.sides->bytes()<<std::endl;
    picks.verify(w,open,src.centres);
    pqbeam::openingStreamControls();
    for(int f=0;f<2;++f){
        images[f].preview.compare(fresh(w,src,sites,f,8,"stock8"));
        images[f].final.compare(fresh(w,src,sites,f,24,"stock24"));
    }
    std::cout<<"splitExact frames=2 sites=1440 channelsPerPixel=12 rates=8,24 mismatches=0\n";
}
#else
#include "parallax-witness.h"
#include "parallax-nearby.h"
#include "parallax-soft.h"
#ifdef PQ_PANEL_STUDY
#include "parallax-study.h"
#else
int main(int argc,char** argv)try{
    using namespace room;
    const bool inspect=argc==4&&std::string(argv[3])=="--witness";
    check(argc==3||inspect,"expected CLOCK CLOCK48 [--witness] < room.txt");
    std::cout<<std::setprecision(15);
    pqbeam::time::controls();
    pqbeam::time::controls48();
    ink::timeControls();
    parallax::exactLightControls();
    const World w(std::cin);
    if(argc==3&&std::string(argv[1])=="--estimate"){
        refine::soft::estimate(w,argv[2]);
        std::cout<<"PASS estimate frames=2 versions=2 rate=24\n";
        return 0;
    }
    if(argc==3&&std::string(argv[1])=="--bracket"){
        refine::nearby::bracket(w,argv[2]);
        std::cout<<"PASS bracket pairs=5 rate=24\n";
        return 0;
    }
    if(argc==3&&std::string(argv[1])=="--nearby"){
        refine::nearby::inspect(w,argv[2]);
        std::cout<<"PASS nearby pairs=4 frames=2 rate=24\n";
        return 0;
    }
    const pqbeam::time::Reader full(argv[1]);
    const pqbeam::time::Reader48 nested(argv[2]);
    if(inspect)refine::witness::inspect(w,full,nested);
    else refine::run(w,full,nested);
    rusage usage{};
    check(!getrusage(RUSAGE_SELF,&usage),"nested RSS");
    std::cout<<"PASS parallax-refine frames=2 sites=1440 peak_KiB="<<usage.ru_maxrss<<'\n';
}catch(const std::exception& e){
    std::cerr<<"FAIL parallax-refine: "<<e.what()<<'\n';
    return 1;
}
#endif
#endif
