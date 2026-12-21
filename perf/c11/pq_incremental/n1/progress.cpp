// Independent private CPU arm: publish 8mid before preparing any of
// the sixteen missing poses. No selector, halo or inferred support.
#include <filesystem>
#include <fstream>
#include <optional>
#include <unistd.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <sys/resource.h>
#include <utility>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/self_check.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "holdout_light.h"
#include "holdout_open.h"
#include "progress_light.h"
#include "progress_replay.h"
#include "progress_check.h"
#include "progress_repeat.h"
#include "perf/pq_shot/progress_gate.h"
#include "refine_delivery.h"

namespace palladion::eval {
void holdout_routes(const SceneEvaluator&,int,std::span<const std::int64_t>);
std::vector<std::uint8_t> holdout_slice(const SceneEvaluator&,int,std::span<const std::int64_t>,bool);
}

namespace {
using namespace palladion;
namespace t=render::tier0;
namespace r=pqprogress;
using Tick=std::int64_t;
using Clock=std::span<const Tick>;
using Raw=std::array<uint16_t,8>;
using RGB=pqhold::RGB;
using Image=std::span<const RGB>;
constexpr size_t W=1920,H=1080,P=W*H,B=P/16;

void need(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
template<class T>size_t bytes(const std::vector<T>& v){return v.capacity()*sizeof(T);}
size_t stripBytes(const t::StripBuffer& s,bool capacity){
    auto measure=[&]<class T>(const std::vector<T>& v){
        return capacity?bytes(v):v.size()*sizeof(T);
    };
    return measure(s.tiles)+measure(s.commands)+measure(s.data)+measure(s.paints)+
           measure(s.positions)+measure(s.simple)+measure(s.complex);
}
template<class T>std::string digest(std::span<const T> v){
    return ir::blake3({reinterpret_cast<const uint8_t*>(v.data()),v.size_bytes()}).hex();
}
long peak(){
    struct rusage ru{};
    need(!getrusage(RUSAGE_SELF,&ru),"missing process usage");
    return ru.ru_maxrss;
}
Raw pack(const t::Overlay& layer,size_t i){
    Raw raw;
    for(int c=0;c<4;++c){
        raw[c]=std::bit_cast<uint16_t>(_Float16(layer.rgba[4*i+c]));
        raw[4+c]=std::bit_cast<uint16_t>(_Float16(layer.alpha_at[4*i+c]));
    }
    return raw;
}

std::vector<Tick> ticks(const eval::SceneEvaluator& e,int frame,int n){
    const Tick a=e.grid().frame_start(frame),length=e.grid().frame_start(frame+1)-a;
    need(length>0&&length%(2*n)==0,"non-integral shutter");
    const auto grid=e.step_times(frame,n==1?1:2*n);
    std::vector<Tick> out(n);
    for(int j=0;j<n;++j){
        out[j]=grid.at(n==1?0:2*j+1);
        need(out[j]==a+(n==1?0:(2*j+1)*(length/(2*n))),"wrong SDK instant");
    }
    return out;
}

// The slot is not the index in the 16-element missing batch. Validate
// the actual union, including order, before any admission to replay.
std::vector<Tick> complement(Clock pilot,Clock full){
    need(pilot.size()==8&&full.size()==24,"bad nested shutter sizes");
    std::vector<Tick> extra;
    for(size_t j=0;j<24;++j)
        if(j%3!=1)extra.push_back(full[j]);
    size_t k=0;
    for(size_t i=0;i<8;++i){
        need(extra.at(k++)==full[3*i]&&pilot[i]==full[3*i+1]&&extra.at(k++)==full[3*i+2],
             "wrong 8-to-24 interleave");
    }
    need(k==extra.size(),"unconsumed shutter step");
    return extra;
}

struct View {
    bool bound=false;
    ir::Hash view,tier;
    std::array<float,3> bg{};
    void bind(const schema::FrameSnapshot& s){
        auto empty=[](auto v){return !v||!v->size();};
        need(empty(s.tier1()->draws())&&empty(s.tier1()->cards()),"expected Screen only");
        const auto v=ir::canonical_hash(*s.view()),t1=ir::canonical_hash(*s.tier1());
        const auto& c=*s.view()->background();
        const std::array<float,3> values{c.x(),c.y(),c.z()};
        if(!bound){bound=true;view=v;tier=t1;bg=values;}
        need(v==view&&t1==tier&&bg==values,"changed view, tier or backdrop");
    }
    bool operator==(const View&)const=default;
};

constexpr size_t MiB=1u<<20;
constexpr size_t pairBytes=2*P*(2*sizeof(RGB)+sizeof(uint32_t));

// Conservative admission by phase. The named allowances are not RSS
// measurements. RLIMIT_AS also covers library scratch and the allocator.
void admit(const char* phase,size_t allowance){
    struct rlimit limit{};
    need(!getrlimit(RLIMIT_AS,&limit)&&limit.rlim_cur>0&&limit.rlim_cur<=1024*MiB,
         "expected the guarded 1 GiB address-space limit");
    std::ifstream memory("/proc/self/statm");
    const long page=sysconf(_SC_PAGESIZE);
    size_t pages=0;
    need(page>0&&(memory>>pages)&&pages<=limit.rlim_cur/size_t(page),"unknown memory usage");
    const size_t used=pages*size_t(page);
    std::cout<<"progressBudget phase="<<phase<<" limit_B="<<limit.rlim_cur<<" current_AS_B="<<used
             <<" requested_room_B="<<allowance<<std::endl;
    need(allowance<=limit.rlim_cur-used,"insufficient room for progress phase");
}

enum class Pass {Opening,Pilot,Extra,CheckOpening,CheckPilot,CheckFull};
constexpr const char* names[]={"opening","pilot","extra","auditOpening","dense8","dense24"};

struct Source {
    const eval::SceneEvaluator& e;
    t::ThreadPool pool{1};
    t::StripBuilder builder{pool};
    View scene;
    explicit Source(const eval::SceneEvaluator& evaluator):e(evaluator){}

    // Each stream owns its proof and both rotating pages. The first
    // residual starts from transparent, not from the last pilot pose.
    ir::Hash batch(int frame,Pass pass,Clock times,r::History* history,auto stock,r::Repeat* repeatProof=nullptr){
        const bool opening=pass==Pass::Opening||pass==Pass::CheckOpening;
        const bool extra=pass==Pass::Extra;
        const bool dense=pass==Pass::CheckOpening||pass==Pass::CheckPilot||pass==Pass::CheckFull;
        const char* arm=names[int(pass)];
        need(times.size()==(opening?1u:extra?16u:8u)&&bool(history)==(!opening&&!dense),
             "invalid progress batch");
        auto data=eval::holdout_slice(e,frame,times,opening);
        const auto& s=*flatbuffers::GetRoot<schema::FrameSnapshot>(data.data());
        scene.bind(s);
        const size_t stored=s.overlay()->steps()->size();
        need(stored==times.size()||stored==1,"unexpected SDK collapse");
        if(extra&&repeatProof){
            repeatProof->compare(frame,s);
            if(repeatProof->matched){
                const auto hash=ir::blake3(data);
                std::cout<<"progressBypass frame="<<frame<<" snapshot_B="<<data.size()
                         <<" extra_ticks="<<times.size()<<" builds=0 copied_B="<<P*sizeof(RGB)
                         <<" hash="<<hash.hex()<<'\n';
                return hash;
            }
        }
        size_t fetched=0;
        const t::PathResource fetch=[&](const schema::Hash256& h){
            ir::Hash key;
            std::memcpy(key.bytes.data(),h.bytes()->data(),32);
            auto value=e.resource(key).value();
            fetched+=value.size();
            return value;
        };
        std::optional<r::Gate> gate;
        std::optional<r::Replay> replay;
        t::OverlayLists lists;
        if(history){
            gate.emplace().gather(s,fetch,lists);
            gate->report(frame,arm);
            replay.emplace();
        }else t::overlay_lists(s,W,H,fetch,t::kFlattenTolerance,lists);
        const size_t runs=lists.steps.size();
        need(runs&&runs<=stored&&(history||runs==stored),"incorrect representative count");

        // Count the backing list storage once: this includes the paths
        // reported by the gate, not a second copy of its geometry.
        size_t listBytes=sizeof(lists)+bytes(lists.steps);
        for(const auto& path:lists.paths)
            listBytes+=sizeof(path)+bytes(path.points())+bytes(path.verbs());
        for(const auto& list:lists.steps)listBytes+=bytes(list.draws);
        std::array<t::StripBuffer,2> pages;
        t::Overlay layer;
        size_t draws=0,segments=0,commands=0,capacity=0,payload=0,overflows=0;
        int previous=-1;
        for(size_t run=0;run<runs;++run){
            // Page parity follows physical builds. Shutter time follows
            // the *first logical index* of the run (e.g. 0,4 not 0,1).
            const int j=history?int(gate->index(run)):int(run);
            need(j>previous&&j<int(stored)&&(run||j==0),"lost or reordered event");
            previous=j;
            const auto& list=lists.steps[run];
            auto& fb=pages[history?run%2:0];
            builder.build(list,{},fb);
            need(fb.width==int(W)&&fb.height==int(H)&&fb.mode==t::Mode::Hybrid64&&
                 fb.wide_w==64&&!fb.stats.gap_violations,"invalid stock program");
            draws+=list.draws.size();segments+=fb.stats.segments;commands+=fb.stats.commands;
            capacity=std::max(capacity,stripBytes(pages[0],true)+stripBytes(pages[1],true));
            payload=std::max(payload,stripBytes(fb,false));
            if(history){
                replay->step(run?&pages[(run-1)%2]:nullptr,fb,j,[&](size_t i,const Raw& raw){
                    if(extra)history->extra(j,i,raw);
                    else history->pilot(j,i,raw);
                });
                continue;
            }
            if(dense){
                t::resolve(fb,pool,layer);
                need(layer.rgba.size()==4*P&&layer.alpha_at.size()==4*P&&layer.entity.size()==P,
                     "stock plane extent");
                overflows+=layer.overflows;
            }
            stock(std::as_const(fb),std::as_const(layer),j,int(times.size()/stored));
        }
        if(replay)replay->report(frame,arm);
        const auto hash=ir::blake3(data);
        std::cout<<"progressWork frame="<<frame<<" arm="<<arm<<" tick0="<<times.front()
                 <<" tickN="<<times.back()<<" logical="<<times.size()<<" sdk_held="<<times.size()-stored
                 <<" repeated="<<stored-runs<<" builds="<<runs<<" draws="<<draws
                 <<" segments="<<segments<<" commands="<<commands<<" dense_pixels="<<(dense?P*runs:0)
                 <<" dense_walk="<<(dense?256*commands:0)<<" dense_overflows="<<overflows
                 <<" lists_B="<<listBytes<<" snapshot_B="<<data.size()<<" fetched_B="<<fetched<<" strip_capacity_B="<<capacity
                 <<" peak_strip_payload_B="<<payload<<" proof_B="<<(replay?replay->bytes():0)
                 <<" layer_B="<<bytes(layer.rgba)+bytes(layer.alpha_at)+bytes(layer.entity)
                 <<" hash="<<hash.hex()<<'\n';
        if(pass==Pass::Pilot&&repeatProof)repeatProof->pilot=std::move(data);
        return hash;
    }
};

struct Frame {
    std::vector<uint32_t> owners;
    std::vector<RGB> pilot,final;
    ir::Hash opening,input;
    size_t size()const{return bytes(owners)+bytes(pilot)+bytes(final);}
};
struct Pair {Frame frames[2];View scene;};

Frame publish(Source& src,int frame){
    Frame out;
    out.opening=src.batch(frame,Pass::Opening,ticks(src.e,frame,1),nullptr,
        [&](const auto& fb,const auto&,int,int){
            pq::holdout::opening_detail::Plane tap;
            tap.gather(fb);
            need(tap.owners.size()==P,"wrong opening size");
            out.owners=std::move(tap.owners);
            std::cout<<"progressTap frame="<<frame<<" visited="<<tap.visited<<" claimed="<<tap.wins
                     <<" nil="<<tap.nil<<" owners="<<digest<uint32_t>(out.owners)<<'\n';
        });
    const auto small=ticks(src.e,frame,8);
    r::History history(src.scene.bg);
    auto forbid=[](const auto&,const auto&,int,int){throw std::logic_error("dense candidate");};
    r::Repeat repeatProof;
    out.input=src.batch(frame,Pass::Pilot,small,&history,forbid,&repeatProof);
    out.pilot.resize(P);
    history.preview(out.pilot);
    const auto pilotHash=digest<RGB>(out.pilot);
    std::cout<<"progressPilot frame="<<frame<<" RGB="<<pilotHash<<" state_B="<<history.bytes()
             <<" published_B="<<out.size()<<std::endl;

    const auto extra=complement(small,ticks(src.e,frame,24));
    src.batch(frame,Pass::Extra,extra,&history,forbid,&repeatProof);
    if(repeatProof.matched){
        out.final=out.pilot;
    }else{
        out.final.resize(P);
        history.finish(Image(out.pilot),out.final);
        history.report();
    }
    need(history.peakBytes()<=320*MiB&&digest<RGB>(out.pilot)==pilotHash,"history budget or pilot drift");
    std::cout<<"progressFinal frame="<<frame<<" RGB="<<digest<RGB>(out.final)
             <<" history_peak_B="<<history.peakBytes()<<" output_B="<<out.size()<<std::endl;
    return out;
}

struct Job {
    const ir::Container& package;
    int first,duration,fps;
    eval::SceneEvaluator load()const{
        ir::Diagnostics diag;
        auto e=eval::SceneEvaluator::create(package,diag);
        need(e&&!diag.has_errors()&&e->duration()==duration&&e->grid().num()==fps*e->grid().den(),
             "wrong SDK timeline");
        for(int f=first;f<=first+2;++f)
            need(e->grid().frame_start(f)==Tick(f)*(eval::kFlicksPerSecond/fps),"frame interval");
        return std::move(*e);
    }
    Pair produce()const{
        auto e=load();
        Source src(e);
        Pair pair;
        for(int f=0;f<2;++f)pair.frames[f]=publish(src,first+f);
        pair.scene=src.scene;
        return pair;
    }
};

// Independent complete controls. The 24mid solve uses three contiguous
// groups of eight, not a pilot/extra split and not candidate events.
void audit(const Job& job,const Pair& sealed){
    auto e=job.load();
    Source src(e);
    for(int f=0;f<2;++f){
        const auto& frame=sealed.frames[f];
        const int id=job.first+f;
        const auto full=ticks(e,id,24);
        eval::holdout_routes(e,id,full);
        std::vector<uint32_t> owners;
        const auto opening=src.batch(id,Pass::CheckOpening,ticks(e,id,1),nullptr,
            [&](const auto&,const auto& layer,int,int){owners=layer.entity;});
        need(opening==frame.opening&&src.scene==sealed.scene,"opening or view drift");
        std::vector<RGB> dense(P);
        std::vector<pqhold::Fold> folds(P);
        for(int n:{8,24}){
            const auto times=n==8?ticks(e,id,8):full;
            const pqhold::Backdrop bg(src.scene.bg,n);
            pqhold::LightBill bill;
            const auto pass=n==8?Pass::CheckPilot:Pass::CheckFull;
            for(int start=0;start<n;start+=8){
                const auto hash=src.batch(id,pass,Clock(times).subspan(start,8),nullptr,
                    [&](const auto&,const auto& layer,int j,int repeat){
                        for(size_t i=0;i<P;++i)
                            folds[i].repeat(start+j,repeat,pack(layer,i),bg,bill);
                    });
                if(n==8)need(hash==frame.input,"pilot snapshot drift");
            }
            for(size_t i=0;i<P;++i)dense[i]=folds[i].finish(bg,bill);
            need(bill.pixels==P&&bill.steps==P*n,"incomplete reference shutter");
            bill.print(names[int(pass)]);
            r::checkFrame(id,n,n==8?frame.pilot:frame.final,dense,frame.owners,owners);
        }
        std::cout<<"progressAudit frame="<<id<<" dense_B="<<bytes(dense)<<" owners_B="<<bytes(owners)
                 <<" folds_B="<<bytes(folds)<<'\n';
    }
}

void controls(){
    // Hand-built tick order; a retained pilot endpoint shifted by a
    // single Flick must fail, even if it was part of an SDK hold.
    for(Tick step:{245000,490000}){
        std::array<Tick,8> small;
        std::array<Tick,24> full;
        const Tick a=522*48*step;
        for(int i=0;i<24;++i)full[i]=a+(2*i+1)*step;
        for(int i=0;i<8;++i)small[i]=a+(6*i+3)*step;
        const auto extra=complement(small,full);
        for(int k=0;k<16;++k)
            need(extra[k]==a+(6*(k/2)+(k%2?5:1))*step,"missing tick order");
        ++small[7];
        bool rejected=false;
        try{(void)complement(small,full);}catch(const std::runtime_error&){rejected=true;}
        need(rejected,"accepted inexact nested pilot");
    }
    std::cout<<"progressClockControls rates=2 shifted=2\n";
    pq::holdout::openingControls();
    pqhold::lightControls();
    r::repeatControls();
    r::lightControls();
    r::gateControls();
    r::replayControls();
    r::checkControls();
    pqrefine::delivery::controls();
}

void delivery(const Pair& sealed,int first){
    // No mask or dirty-lane hints from either solve. Charge comparison
    // of every 4x4 and reconstruct the entire delivered frame.
    const std::vector<uint8_t> all(B,1);
    std::cout<<"progressDelivery all_blocks_B="<<bytes(all)<<'\n';
    for(int f=0;f<2;++f){
        const auto& frame=sealed.frames[f];
        pqrefine::delivery::check(first+f,frame.pilot,frame.final,all);
    }
}
} // namespace

int main(int argc,char** argv)try{
    using namespace palladion;
    need(argc==8&&ir::self_check(),"expected holdout SDK harness with self-check");
    const int first=std::stoi(argv[3]),duration=std::stoi(argv[4]),fps=std::stoi(argv[5]);
    need(first>=0&&first<duration-1&&(fps==30||fps==60),"wrong pair");
    std::cout<<std::setprecision(15);
    const auto length=std::filesystem::file_size(argv[1]);
    need(length&&length<=96*MiB,"package outside progress budget");
    admit("package",3*length);
    std::string error;
    auto file=ir::read_file(argv[1],error);
    if(!file)throw std::runtime_error(error);
    ir::Diagnostics diag;
    auto pkg=ir::parse_container(*file,ir::Verify::Full,diag);
    need(pkg&&pkg->built()&&pkg->package_hash.hex()==argv[2],"invalid package");
    const Job job{*pkg,first,duration,fps};

    // Both frames persist; only one history and one sparse batch live.
    // Leave room for SDK, bridge, two strips, proof and builder scratch.
    admit("candidate",pairBytes+(320+128)*MiB);
    const auto sealed=job.produce();
    std::cout<<"progressSealed pair_B="<<sealed.frames[0].size()+sealed.frames[1].size()
             <<" package_B="<<bytes(*file)<<" before_audit_KiB="<<peak()<<std::endl;
    admit("delivery",192*MiB+B);
    controls();
    delivery(sealed,first);
    std::cout<<"progressDelivered peak_KiB="<<peak()<<std::endl;
    admit("audit",288*MiB);
    audit(job,sealed);
    std::cout<<"PASS progress first="<<first<<" frames=2 sites="<<P
             <<" schedules=8,24 audit_peak_KiB="<<peak()<<'\n';
}catch(const std::exception& e){
    std::cerr<<"progress: "<<e.what()<<'\n';
    return 1;
}
