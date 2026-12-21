// Private CPU experiment. Retain one compact proof operand per actual
// pilot event. Each new pose inherits only from its OWN centre. Keep
// the same clocks, delivery, sealing and independent controls as progress.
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
#include "anchor_light.h"
#include "anchor_replay.h"
#include "progress_check.h"
#include "progress_repeat.h"
#include "perf/pq_shot/progress_gate.h"
#include "correction_delivery.h"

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
constexpr const char* target="anchors";
constexpr size_t lightBudget=320*MiB,bankBudget=48*MiB;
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

// Only the two GPU dispatch lists are unused by the proof. Retain
// absolute tile indices, complex4 words, offsets, command/data planes,
// all paints and the sampling profile. Never reuse the builder's slack.
struct Bank {
    std::array<t::StripBuffer,8> pages;
    std::array<uint8_t,8> slot{};
    int covered=0,consumed=0,count=0;
    size_t live=0,peak=0,copied=0,discarded=0,sourceCapacity=0;
    size_t resident()const{return sizeof(*this)+live;}

    void keep(int j,int end,const t::StripBuffer& fb){
        need(j==covered&&j<end&&end<=8&&count<8,"pilot event interval");
        const size_t dispatch=(fb.simple.size()+fb.complex.size())*sizeof(uint32_t);
        const size_t payload=stripBytes(fb,false)-dispatch;
        need(payload<=bankBudget-resident(),"pilot strip budget");
        auto& dst=pages[count];
        dst.width=fb.width;dst.height=fb.height;dst.wide_w=fb.wide_w;
        dst.tiles_x=fb.tiles_x;dst.tiles_y=fb.tiles_y;
        dst.mode=fb.mode;dst.sample_bits=fb.sample_bits;dst.stats=fb.stats;
        dst.positions=fb.positions;dst.tiles=fb.tiles;dst.commands=fb.commands;
        dst.data=fb.data;dst.paints=fb.paints;
        live+=stripBytes(dst,true);
        need(resident()<=bankBudget&&stripBytes(dst,false)==payload,"pilot copy extent");
        peak=std::max(peak,resident());
        copied+=payload;discarded+=dispatch;sourceCapacity+=stripBytes(fb,true);
        std::fill(slot.begin()+j,slot.begin()+end,uint8_t(count));
        ++count;
        covered=end;
    }

    // Replay the same side again if it spans multiple centres. Neither
    // side adjacency nor a shared centre proves the other operand equal.
    void apply(int k,auto&& replay){
        need(covered==8&&k==consumed&&k<16,"side order");
        // k=2*j and 2*j+1 flank pilot j; both use that same
        // reference even after an erasure on the first side.
        const auto index=slot[k/2];
        auto& centre=pages[index];
        need(!centre.tiles.empty(),"premature anchor release");
        replay(std::as_const(centre));
        ++consumed;
        if(consumed==16||slot[consumed/2]!=index){
            live-=stripBytes(centre,true);
            centre=t::StripBuffer{};
        }
    }

    void finish(int frame,bool bypass){
        need(covered==8&&(bypass?consumed==0:consumed==16&&!live),"unfinished references");
        // A successful whole-schedule proof needs no individual side
        // comparisons. Release even its retained seed before final RGB.
        if(bypass){pages={};live=0;}
        std::cout<<"anchorBank frame="<<frame<<" events="<<count<<" slots="<<covered
                 <<" sideReferences="<<consumed<<" bypass="<<bypass
                 <<" sourceCapacitySum_B="<<sourceCapacity<<" skippedDispatch_B="<<discarded
                 <<" copyRead_B="<<copied<<" copyWrite_B="<<copied
                 <<" fixed_B="<<sizeof(*this)<<" peak_B="<<peak<<" cap_B="<<bankBudget<<'\n';
    }
};

void bankControls(){
    const auto sample=pqskip::check_detail::fixture();
    for(int split:{1,4,7,8}){
        Bank bank;
        auto src=sample;
        bank.keep(0,split,src);
        src.paints[0].entity=123456;
        if(split<8)bank.keep(split,8,src);
        // Overwrite builder scratch. A held side crossing this boundary
        // must see the first pilot up to 2*split, the second thereafter.
        src=t::StripBuffer{};
        for(int k=0;k<16;++k)bank.apply(k,[&](const auto& centre){
            auto restored=centre;
            restored.simple=sample.simple;restored.complex=sample.complex;
            auto expected=sample;
            if(k>=2*split)expected.paints[0].entity=123456;
            need(restored.same_content(expected),"wrong compacted pilot or side binding");
        });
        need(bank.live==0&&bank.count==(split==8?1:2),"anchor lifetime");
    }
    std::cout<<"anchorBankControls sideChecks=64 held=1 boundary=1 independentCopy=1\n";
}

struct Source {
    const eval::SceneEvaluator& e;
    t::ThreadPool pool{1};
    t::StripBuilder builder{pool};
    View scene;
    explicit Source(const eval::SceneEvaluator& evaluator):e(evaluator){}

    ir::Hash batch(int frame,Pass pass,Clock times,auto consume,r::Repeat* repeatProof=nullptr){
        const bool opening=pass==Pass::Opening||pass==Pass::CheckOpening;
        const bool extra=pass==Pass::Extra;
        const bool dense=pass==Pass::CheckOpening||pass==Pass::CheckPilot||pass==Pass::CheckFull;
        const char* arm=names[int(pass)];
        need(times.size()==(opening?1u:extra?16u:8u)&&bool(repeatProof)==(!opening&&!dense),
             "invalid progress batch");
        auto data=eval::holdout_slice(e,frame,times,opening);
        const auto& s=*flatbuffers::GetRoot<schema::FrameSnapshot>(data.data());
        scene.bind(s);
        const size_t stored=s.overlay()->steps()->size();
        need(stored==times.size()||stored==1,"unexpected SDK collapse");
        if(extra){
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
        t::OverlayLists lists;
        if(repeatProof){
            gate.emplace().gather(s,fetch,lists);
            gate->report(frame,arm);
        }else t::overlay_lists(s,W,H,fetch,t::kFlattenTolerance,lists);
        const size_t runs=lists.steps.size();
        need(runs&&runs<=stored&&(gate||runs==stored),"incorrect representative count");

        // Count the backing list storage once: this includes the paths
        // reported by the gate, not a second copy of its geometry.
        size_t listBytes=sizeof(lists)+bytes(lists.steps);
        for(const auto& path:lists.paths)
            listBytes+=sizeof(path)+bytes(path.points())+bytes(path.verbs());
        for(const auto& list:lists.steps)listBytes+=bytes(list.draws);
        t::StripBuffer stockPage;
        t::Overlay layer;
        size_t draws=0,segments=0,commands=0,payload=0,overflows=0;
        size_t peakCapacity=0;
        const auto ordinal=[&](size_t run){
            if(run==runs)return int(times.size());
            return gate?gate->index(run):int(run);
        };
        need(ordinal(0)==0,"missing seed");
        for(size_t run=0;run<runs;++run){
            const int j=ordinal(run),end=ordinal(run+1);
            need(j>=0&&j<int(stored)&&j<end&&end<=int(times.size()),"invalid event bounds");
            const auto& list=lists.steps[run];
            auto& fb=stockPage;
            builder.build(list,{},fb);
            need(fb.width==int(W)&&fb.height==int(H)&&fb.mode==t::Mode::Hybrid64&&
                 fb.wide_w==64&&!fb.stats.gap_violations,"invalid stock program");
            draws+=list.draws.size();segments+=fb.stats.segments;commands+=fb.stats.commands;
            peakCapacity=std::max(peakCapacity,stripBytes(fb,true));
            payload=std::max(payload,stripBytes(fb,false));
            if(dense){
                t::resolve(fb,pool,layer);
                need(layer.rgba.size()==4*P&&layer.alpha_at.size()==4*P&&layer.entity.size()==P,
                     "stock plane extent");
                overflows+=layer.overflows;
            }
            consume(std::as_const(fb),std::as_const(layer),j,end-j);
        }
        const auto hash=ir::blake3(data);
        std::cout<<"progressWork frame="<<frame<<" arm="<<arm<<" tick0="<<times.front()
                 <<" tickN="<<times.back()<<" logical="<<times.size()<<" sdk_held="<<times.size()-stored
                 <<" repeated="<<stored-runs<<" builds="<<runs<<" draws="<<draws
                 <<" segments="<<segments<<" commands="<<commands<<" dense_pixels="<<(dense?P*runs:0)
                 <<" dense_walk="<<(dense?256*commands:0)<<" dense_overflows="<<overflows
                 <<" lists_B="<<listBytes<<" snapshot_B="<<data.size()<<" fetched_B="<<fetched<<" strip_capacity_B="<<peakCapacity
                 <<" peak_strip_payload_B="<<payload
                 <<" layer_B="<<bytes(layer.rgba)+bytes(layer.alpha_at)+bytes(layer.entity)
                 <<" hash="<<hash.hex()<<'\n';
        if(pass==Pass::Pilot)repeatProof->pilot=std::move(data);
        return hash;
    }
};

struct Frame {
    std::vector<uint32_t> owners;
    std::vector<RGB> pilot,final;
    ir::Hash opening;
    ir::Hash input;
    size_t size()const{return bytes(owners)+bytes(pilot)+bytes(final);}
};
struct Pair {Frame frames[2];View scene;};

Frame publish(Source& src,int frame){
    Frame out;
    out.opening=src.batch(frame,Pass::Opening,ticks(src.e,frame,1),
        [&](const auto& fb,const auto&,int,int){
            pq::holdout::opening_detail::Plane tap;
            tap.gather(fb);
            need(tap.owners.size()==P,"wrong opening size");
            out.owners=std::move(tap.owners);
            std::cout<<"progressTap frame="<<frame<<" visited="<<tap.visited<<" claimed="<<tap.wins
                     <<" nil="<<tap.nil<<" owners="<<digest<uint32_t>(out.owners)<<'\n';
        });
    const auto small=ticks(src.e,frame,8);
    r::AnchorLight history(src.scene.bg);
    r::Repeat repeatProof;
    Bank bank;
    {
        r::Replay pilot;
        out.input=src.batch(frame,Pass::Pilot,small,
            [&](const auto& strip,const auto&,int j,int n){
                const auto* old=bank.count?&bank.pages[bank.count-1]:nullptr;
                pilot.step(old,strip,j,[&](size_t i,const Raw& raw){history.pilot(j,i,raw);});
                bank.keep(j,j+n,strip);
            },&repeatProof);
        pilot.report(frame,"pilot");
    }
    out.pilot.resize(P);
    history.preview(out.pilot);
    const auto pilotHash=digest<RGB>(out.pilot);
    std::cout<<"progressPilot frame="<<frame<<" RGB="<<pilotHash<<" state_B="<<history.bytes()
             <<" anchors_B="<<bank.resident()<<" published_B="<<out.size()<<std::endl;

    const auto extra=complement(small,ticks(src.e,frame,24));
    {
        std::optional<r::AnchorReplay> sides;
        src.batch(frame,Pass::Extra,extra,[&](const auto& strip,const auto&,int j,int n){
            if(!sides)sides.emplace();
            for(int k=j;k<j+n;++k)bank.apply(k,[&](const auto& centre){
                sides->step(centre,strip,k,[&](size_t i,const Raw& raw){history.side(k,i,raw);});
            });
        },&repeatProof);
        if(sides)sides->report(frame,"sides");
    }
    bank.finish(frame,repeatProof.matched);
    // Even on a proved triple the retained pilot work must be billed.
    out.final.resize(P);
    history.finish(Image(out.pilot),out.final);
    history.report();
    need(digest<RGB>(out.pilot)==pilotHash,"pilot drift");
    const auto statePeak=history.peakBytes();
    need(statePeak<=lightBudget,"light budget");
    std::cout<<"progressFinal frame="<<frame<<" RGB="<<digest<RGB>(out.final)
             <<" history_peak_B="<<statePeak
             <<" output_B="<<out.size()<<std::endl;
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
        const auto opening=src.batch(id,Pass::CheckOpening,ticks(e,id,1),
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
                const auto hash=src.batch(id,pass,Clock(times).subspan(start,8),
                    [&](const auto&,const auto& layer,int j,int repeat){
                        for(size_t i=0;i<P;++i)
                            folds[i].repeat(start+j,repeat,pack(layer,i),bg,bill);
                    });
                if(n==8)need(hash==frame.input,"display snapshot drift");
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
    pq::holdout::openingControls();
    pqhold::lightControls();
    r::gateControls();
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
    r::repeatControls();
    bankControls();
    r::anchorLightControls();
    r::anchorReplayControls();
    pqrefine::delivery::controls();
    pqcorrect::controls();
}

void delivery(const Pair& sealed,int first){
    // No mask or dirty-lane hints from either solve. Charge comparison
    // of every 4x4 and reconstruct the entire delivered frame.
    const std::vector<uint8_t> all(B,1);
    std::cout<<"progressDelivery all_blocks_B="<<bytes(all)<<'\n';
    for(int f=0;f<2;++f){
        const auto& frame=sealed.frames[f];
        pqrefine::delivery::check(first+f,frame.pilot,frame.final,all);
        pqcorrect::check(first+f,frame.pilot,frame.final);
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

    // Both outputs persist; only one light state and one sparse batch live.
    // Room for the compact bank in addition to one working strip and SDK scratch.
    admit("candidate",pairBytes+lightBudget+bankBudget+128*MiB);
    const auto sealed=job.produce();
    std::cout<<"progressSealed pair_B="<<sealed.frames[0].size()+sealed.frames[1].size()
             <<" package_B="<<bytes(*file)<<" before_audit_KiB="<<peak()<<std::endl;
    admit("delivery",192*MiB+B);
    controls();
    delivery(sealed,first);
    std::cout<<"progressDelivered peak_KiB="<<peak()<<std::endl;
    admit("audit",288*MiB);
    audit(job,sealed);
    std::cout<<"PASS "<<target<<" first="<<first<<" frames=2 sites="<<P
             <<" schedules=8,24 audit_peak_KiB="<<peak()<<'\n';
}catch(const std::exception& e){
    std::cerr<<target<<": "<<e.what()<<'\n';
    return 1;
}