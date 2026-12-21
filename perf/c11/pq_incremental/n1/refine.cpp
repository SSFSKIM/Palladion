// Private CPU policy, not a replacement for either uniform shutter.
// Only pilot data can select work. After BOTH frames are sealed we
// regenerate the opening and all three uniform schedules from scratch.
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
#include "holdout_score.h"
#include "holdout_crop.h"
#include "refine_light.h"
#include "refine_score.h"
#include "refine_replay.h"
#include "perf/pq_shot/refine_gate.h"
#include "refine_delivery.h"

namespace palladion::eval {
void holdout_routes(const SceneEvaluator&,int,std::span<const std::int64_t>);
std::vector<std::uint8_t> holdout_slice(const SceneEvaluator&,int,std::span<const std::int64_t>,bool);
}

namespace {
using namespace palladion;
namespace t=render::tier0;
namespace r=pqrefine;
using Tick=std::int64_t;
using Clock=std::span<const Tick>;
using Raw=std::array<uint16_t,8>;
using RGB=pqhold::RGB;
using Mask=std::span<const uint8_t>;
using Image=std::span<const RGB>;
constexpr size_t W=1920,H=1080,P=W*H,B=P/16;
constexpr size_t block(size_t i){return i/(4*W)*(W/4)+(i%W)/4;}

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

// One byte per site, for one exposure only. These flags describe
// instantaneous linear light, not the packed changes used by the policy.
constexpr uint8_t At8=1,At24=2,At64=4;
struct Within {
    struct Counts {
        size_t both=0,missed=0,extra=0,flat=0;
        void add(bool test,bool ref){
            if(ref)++(test?both:missed);
            else ++(test?extra:flat);
        }
        void report(int frame,bool selected,const char* arm)const{
            std::cout<<"refineWithin frame="<<frame<<" selected="<<selected<<" arm="<<arm
                     <<" pixels="<<both+missed+extra+flat<<" refVaries="<<both+missed
                     <<" testVaries="<<both+extra<<" both="<<both<<" missed="<<missed
                     <<" extra="<<extra<<" flatBoth="<<flat<<'\n';
        }
    };
    Counts low[2],high[2];
    void add(uint8_t flags,bool selected){
        low[selected].add(flags&At8,flags&At64);
        high[selected].add(flags&At24,flags&At64);
    }
    const Counts& mixed(bool selected)const{return selected?high[1]:low[0];}
    void report(int frame)const{
        for(bool selected:{false,true}){
            low[selected].report(frame,selected,"8mid");
            high[selected].report(frame,selected,"24mid");
            mixed(selected).report(frame,selected,"mixed");
        }
    }
};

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
    Within w;
    for(bool selected:{false,true}){
        w.add(At24|At64,selected); // a flash the pilot missed
        w.add(At24,selected);      // 64 is not a superset of 24
        w.add(At8|At24|At64,selected);
    }
    need(w.mixed(false).missed==1&&w.mixed(false).flat==1&&w.mixed(false).both==1&&
         w.mixed(true).missed==0&&w.mixed(true).extra==1&&w.mixed(true).both==2,
         "wrong intra-exposure cohorts");
    std::cout<<"refineClockControls rates=2 shifted=2 variation=1\n";
    pq::holdout::openingControls();
    pqhold::lightControls();
    r::lightControls();
    r::scoreControls();
    r::replayControls();
    r::gateControls();
    r::delivery::controls();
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

enum class Pass {Tap,Pilot,Extra,Opening,Eight,TwentyFour,Reference};
constexpr const char* names[]={"opening","pilot","extra","auditOpening","dense8","dense24","dense64"};

struct Source {
    const eval::SceneEvaluator& e;
    t::ThreadPool pool{1};
    t::StripBuilder builder{pool};
    t::StripBuffer strip;
    View scene;
    explicit Source(const eval::SceneEvaluator& evaluator):e(evaluator){}

    // One complete group. Preserve all logical weights on SDK collapse,
    // but expand and build only the actual stored programs.
    ir::Hash batch(int frame,Pass pass,Clock times,Mask mask,auto consume){
        const bool opening=pass==Pass::Tap||pass==Pass::Opening;
        const bool sparse=pass==Pass::Extra,dense=!sparse&&pass!=Pass::Tap;
        need(mask.size()==(sparse?B:0)&&opening==(times.size()==1),"invalid batch role");
        const auto data=eval::holdout_slice(e,frame,times,opening);
        const auto& s=*flatbuffers::GetRoot<schema::FrameSnapshot>(data.data());
        scene.bind(s);
        size_t fetched=0;
        const t::PathResource fetch=[&](const schema::Hash256& h){
            ir::Hash key;
            std::memcpy(key.bytes.data(),h.bytes()->data(),32);
            auto value=e.resource(key).value();
            fetched+=value.size();
            return value;
        };
        t::OverlayLists lists;
        if(sparse){
            r::Gate gate;
            gate.gather(s,fetch,mask,lists);
            gate.report(frame);
        }else t::overlay_lists(s,W,H,fetch,t::kFlattenTolerance,lists);
        const size_t stored=lists.steps.size();
        need(stored==s.overlay()->steps()->size()&&(stored==1||stored==times.size()),"bad collapse");
        const int repeat=int(times.size()/stored);
        // The gate reports its own expansion and rejection counts;
        // its lists_B already includes the backing capacities below.
        if(!sparse){
            size_t strokes=0,outline=0;
            for(size_t k=0;k<stored;++k){
                const auto* input=s.overlay()->steps()->Get(k)->draws();
                const auto& draws=lists.steps[k].draws;
                need(draws.size()==(input?input->size():0),"stock draw drift");
                for(size_t d=0;d<draws.size();++d)if(input->Get(d)->stroke()){
                    ++strokes;
                    outline+=draws[d].path->points().size();
                }
            }
            std::cout<<"refineExpansion arm="<<names[int(pass)]<<" frame="<<frame
                     <<" expanded="<<strokes<<" outline_points="<<outline<<'\n';
        }
        t::Overlay layer;
        size_t points=0,expanded=0,draws=0,commands=0,segments=0,overflows=0;
        for(const auto& path:lists.paths){
            points+=path.points().size();
            expanded+=bytes(path.points())+bytes(path.verbs());
        }
        size_t peakPayload=0;
        int j=0;
        for(const auto& list:lists.steps){
            expanded+=bytes(list.draws);
            draws+=list.draws.size();
            builder.build(list,{},strip);
            need(strip.width==int(W)&&strip.height==int(H)&&strip.mode==t::Mode::Hybrid64&&
                 strip.wide_w==64&&!strip.stats.gap_violations,"invalid stock geometry");
            commands+=strip.stats.commands;
            segments+=strip.stats.segments;
            peakPayload=std::max(peakPayload,stripBytes(strip,false));
            if(dense){
                t::resolve(strip,pool,layer);
                need(layer.rgba.size()==4*P&&layer.alpha_at.size()==4*P&&layer.entity.size()==P,
                     "stock plane extent");
                overflows+=layer.overflows;
            }
            consume(std::as_const(strip),std::as_const(layer),j,repeat);
            j+=repeat;
        }
        need(size_t(j)==times.size(),"missing weights");
        const auto hash=ir::blake3(data);
        std::cout<<"refineWork arm="<<names[int(pass)]<<" frame="<<frame<<" tick0="<<times.front()
                 <<" tickN="<<times.back()<<" logical="<<times.size()<<" builds="<<stored
                 <<" snapshot_B="<<data.size()<<" fetched_B="<<fetched<<" draws="<<draws
                 <<" path_points="<<points<<" expanded_capacity_B="<<expanded
                 <<" segments="<<segments<<" commands="<<commands<<" dense_pixels="<<(dense?P*stored:0)
                 <<" dense_walk="<<(dense?256*commands:0)<<" dense_overflows="<<overflows
                 <<" shared_strip_capacity_B="<<stripBytes(strip,true)
                 <<" batch_peak_strip_payload_B="<<peakPayload
                 <<" layer_B="<<bytes(layer.rgba)+bytes(layer.alpha_at)+bytes(layer.entity)
                 <<" hash="<<hash.hex()<<'\n';
        return hash;
    }
};

struct Output {
    std::vector<RGB> pilot=std::vector<RGB>(2*P),mixed=std::vector<RGB>(2*P);
    std::vector<uint8_t> mask=std::vector<uint8_t>(2*B);
    std::array<std::vector<uint32_t>,2> owners;
    std::array<ir::Hash,2> opening,preview;
    View scene;
    size_t size()const{
        return bytes(pilot)+bytes(mixed)+bytes(mask)+bytes(owners[0])+bytes(owners[1]);
    }
};

void preview(Source& src,int frame,int f,Output& out){
    const auto opening=ticks(src.e,frame,1);
    out.opening[f]=src.batch(frame,Pass::Tap,opening,{},[&](const auto& strip,const auto&,int,int){
        pq::holdout::opening_detail::Plane tap;
        tap.gather(strip);
        need(tap.owners.size()==P,"wrong opening extent");
        out.owners[f]=std::move(tap.owners);
        std::cout<<"refineTap frame="<<frame<<" visited="<<tap.visited<<" claimed="<<tap.wins
                 <<" claimedZero="<<tap.nil<<" owners="<<digest<uint32_t>(out.owners[f])<<'\n';
    });
    const auto small=ticks(src.e,frame,8);
    const auto extra=complement(small,ticks(src.e,frame,24));
    r::Pilot retained(src.scene.bg);
    auto pilot=std::span(out.pilot).subspan(f*P,P);
    auto mixed=std::span(out.mixed).subspan(f*P,P);
    auto mask=std::span(out.mask).subspan(f*B,B);
    out.preview[f]=src.batch(frame,Pass::Pilot,small,{},[&](const auto&,const auto& layer,int j,int n){
        // Only an SDK-collapsed eight-step snapshot admits a single
        // packed slab. A visually static pilot is not such a proof.
        if(n==8){
            need(j==0,"invalid held pilot");
            for(size_t i=0;i<P;++i)retained.putHeld(i,pack(layer,i));
        }else{
            need(n==1,"unexpected pilot multiplicity");
            for(size_t i=0;i<P;++i)retained.put(j,i,pack(layer,i));
        }
    });
    retained.preview(pilot);
    const auto pilotHash=digest<RGB>(pilot);
    std::cout<<"refinePilot frame="<<frame<<" RGB="<<pilotHash
             <<" state_B="<<retained.bytes()<<std::endl;
    r::selectMask(std::as_const(retained),mask);
    const size_t blocks=std::count(mask.begin(),mask.end(),uint8_t(1));
    need(blocks+std::count(mask.begin(),mask.end(),uint8_t(0))==B,"non-binary mask");
    retained.begin(mask);
    if(blocks){
        r::Replay replay;
        replay.bind(mask);
        src.batch(frame,Pass::Extra,extra,mask,[&](const auto& strip,const auto&,int j,int n){
            for(int k=j;k<j+n;++k)replay.play(strip,[&](size_t i,const Raw& raw){
                retained.submit(k,i,raw);
            });
        });
        replay.report(frame);
    }
    retained.finish(Image(pilot),mixed);
    retained.report();
    need(digest<RGB>(pilot)==pilotHash,"pilot mutated during refinement");
    std::cout<<"refineFrame frame="<<frame<<" mixed="<<digest<RGB>(mixed)
             <<" selected_blocks="<<blocks<<" missing_ticks="<<(blocks?16:0)
             <<" missing_pixels="<<blocks*16*16<<" retained_peak_B="<<retained.peakBytes()
             <<" retained_final_B="<<retained.bytes()<<std::endl;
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
    Output publish()const{
        auto e=load();
        Source src(e);
        Output out;
        for(int f=0;f<2;++f)preview(src,first+f,f,out);
        out.scene=src.scene;
        return out;
    }
};

// The reference groups use contiguous SDK times, never the pilot
// complement. An open packed run can span multiple held groups.
void uniform(Source& src,int frame,Pass pass,Clock times,std::span<RGB> dest,
             const Output& sealed,int f,std::span<uint8_t> varied){
    const int n=int(times.size()),batch=n==64?16:8;
    const uint8_t flag=n==8?At8:n==24?At24:At64;
    const bool checkPilot=pass==Pass::Eight;
    need(dest.size()==P&&((n==8&&checkPilot)||(n==24&&pass==Pass::TwentyFour)||
                          (n==64&&pass==Pass::Reference)),"unknown reference");
    std::vector<pqhold::Fold> folds(P);
    const pqhold::Backdrop bg(src.scene.bg,n);
    pqhold::LightBill bill;
    std::vector<Raw> first(checkPilot?P:0);
    std::vector<uint8_t> changed(checkPilot?B:0);
    for(int start=0;start<n;start+=batch){
        const auto hash=src.batch(frame,pass,times.subspan(start,batch),{},
            [&](const auto&,const auto& layer,int j,int repeat){
                for(size_t i=0;i<P;++i){
                    const auto raw=pack(layer,i);
                    if(checkPilot){
                        if(j==0)first[i]=raw;
                        else if(first[i]!=raw)changed[block(i)]=1;
                    }
                    // Check before replacing the open run, including
                    // the first stored step after a batch boundary.
                    if(!(varied[i]&flag)&&folds[i].changesLight(raw,bg))varied[i]|=flag;
                    folds[i].repeat(start+j,repeat,raw,bg,bill);
                }
            });
        if(checkPilot)need(hash==sealed.preview[f],"pilot input drift");
    }
    if(checkPilot)need(std::equal(changed.begin(),changed.end(),sealed.mask.begin()+f*B),
                       "policy differs from independent raw mask");
    for(size_t i=0;i<P;++i)dest[i]=folds[i].finish(bg,bill);
    need(bill.pixels==P&&bill.steps==P*n,"incomplete reference");
    bill.print(names[int(pass)]);
    std::cout<<"refineUniform frame="<<frame<<" n="<<n<<" RGB="<<digest<RGB>(dest)
             <<" folds_B="<<bytes(folds)<<" policy_check_B="<<bytes(first)+bytes(changed)<<'\n';
}

struct Difference {
    size_t sites=0,bits=0,rounded=0,first=P;
    void add(size_t index,const RGB& a,const RGB& b){
        ++sites;
        const auto x=pqhold::score_detail::p6(a),y=pqhold::score_detail::p6(b);
        for(int c=0;c<3;++c){
            bits+=std::bit_cast<uint64_t>(a[c])!=std::bit_cast<uint64_t>(b[c]);
            rounded+=x[c]!=y[c];
        }
        if(first==P&&(bits||rounded))first=index;
    }
    void report(int frame,const char* region)const{
        std::cout<<"refineExact frame="<<frame<<" region="<<region<<" pixels="<<sites
                 <<" wrongChannels="<<bits<<" wrongBytes="<<rounded<<std::endl;
        if(first!=P)std::cerr<<"refineFirstMismatch xy="<<first%W<<','<<first/W<<'\n';
        need(!bits&&!rounded,"wrong regional output");
    }
};

void audit(const Job& job,const Output& sealed){
    auto e=job.load();
    Source src(e);
    std::vector<RGB> high(2*P),reference(2*P);
    for(int f=0;f<2;++f){
        const int frame=job.first+f;
        const auto full=ticks(e,frame,24),ref=ticks(e,frame,64);
        // Admission is a charge to this audit. The sealed result cannot
        // pass if either clock mixes path/resource routes across groups.
        eval::holdout_routes(e,frame,full);
        eval::holdout_routes(e,frame,ref);
        const auto h=src.batch(frame,Pass::Opening,ticks(e,frame,1),{},
            [&](const auto&,const auto& layer,int,int){
                need(layer.entity==sealed.owners[f],"opening owner drift");
            });
        need(h==sealed.opening[f]&&src.scene==sealed.scene,"opening snapshot drift");
        auto fine=std::span(high).subspan(f*P,P);
        auto comparator=std::span(reference).subspan(f*P,P);
        // Reuse this endpoint's unfilled reference slice for the 8mid
        // check. Its RGB stays live only until the regional comparisons.
        std::vector<uint8_t> varied(P);
        uniform(src,frame,Pass::Eight,ticks(e,frame,8),comparator,sealed,f,varied);
        uniform(src,frame,Pass::TwentyFour,full,fine,sealed,f,varied);
        Difference pilot,low,selected;
        for(size_t i=0;i<P;++i){
            const size_t p=f*P+i;
            pilot.add(i,sealed.pilot[p],comparator[i]);
            if(sealed.mask[f*B+block(i)])selected.add(i,sealed.mixed[p],fine[i]);
            else low.add(i,sealed.mixed[p],comparator[i]);
        }
        pilot.report(frame,"pilot8");low.report(frame,"mixed8");selected.report(frame,"mixed24");
        std::cout<<"refineAudit frame="<<frame<<" labels="<<P<<" policy_blocks="<<B
                 <<" wrongOwners=0 wrongBlocks=0\n";
        uniform(src,frame,Pass::Reference,ref,comparator,sealed,f,varied);
        Within within;
        for(size_t i=0;i<P;++i)within.add(varied[i],sealed.mask[f*B+block(i)]!=0);
        within.report(frame);
        std::cout<<"refineWithinAudit frame="<<frame<<" flags_B="<<bytes(varied)
                 <<" counts_B="<<sizeof(within)<<'\n';
    }
    const auto bg=pqhold::Backdrop(src.scene.bg,64).codes();
    for(int n:{8,24,64}){
        const auto c=pqhold::Backdrop(src.scene.bg,n).codes();
        std::cout<<"refineBackground n="<<n<<" RGB="<<c[0]<<','<<c[1]<<','<<c[2]<<'\n';
    }
    r::score(sealed.pilot,sealed.mixed,high,reference,sealed.mask,bg);
    pqhold::inspect(job.first,sealed.pilot,"8mid");
    pqhold::inspect(job.first,sealed.mixed,"mixed");
    pqhold::inspect(job.first,high,"24mid");
    pqhold::inspect(job.first,reference,"64mid");
    std::cout<<"refineAuditMemory uniform_pairs_B="<<bytes(high)+bytes(reference)<<'\n';
}
} // namespace

int main(int argc,char** argv)try{
    using namespace palladion;
    // The shared harness logs 8-left keys for provenance only.
    need(argc==8&&ir::self_check(),"expected holdout SDK harness with self-check");
    const int first=std::stoi(argv[3]),duration=std::stoi(argv[4]),fps=std::stoi(argv[5]);
    need(first>=0&&first<duration-1&&(fps==30||fps==60),"wrong pair");
    std::cout<<std::setprecision(15);
    std::string error;
    auto file=ir::read_file(argv[1],error);
    if(!file)throw std::runtime_error(error);
    ir::Diagnostics diag;
    auto pkg=ir::parse_container(*file,ir::Verify::Full,diag);
    need(pkg&&pkg->built()&&pkg->package_hash.hex()==argv[2],"invalid package");
    const Job job{*pkg,first,duration,fps};
    const auto sealed=job.publish();
    std::cout<<"refineSealed pair_B="<<sealed.size()<<" before_audit_KiB="<<peak()<<std::endl;
    controls();
    for(int f=0;f<2;++f)
        r::delivery::check(first+f,Image(sealed.pilot).subspan(f*P,P),Image(sealed.mixed).subspan(f*P,P),
                           Mask(sealed.mask).subspan(f*B,B));
    std::cout<<"refineDelivered peak_KiB="<<peak()<<std::endl;
    audit(job,sealed);
    std::cout<<"PASS refine first="<<first<<" frames=2 sites="<<P
             <<" schedules=8,24,64 audit_peak_KiB="<<peak()<<'\n';
}catch(const std::exception& e){
    std::cerr<<"refine: "<<e.what()<<'\n';
    return 1;
}
