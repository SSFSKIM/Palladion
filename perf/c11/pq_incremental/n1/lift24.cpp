// Private illustrated trajectory window. A and B never share an
// evaluator, package mapping, expanded path, strip or replay history.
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
#include "holdout_score.h"
#include "progress_check.h"
#include "lift24_support.h"
#include "lift24_replay.h"
#include "lift24_delivery.h"
#include "lift24_live.h"
#include "lift24_park.h"
#include "lift24_fold.h"
#include <memory>

namespace palladion::eval {
void holdout_routes(const SceneEvaluator&,int,std::span<const std::int64_t>);
std::vector<std::uint8_t> holdout_slice(const SceneEvaluator&,int,std::span<const std::int64_t>,bool);
}

namespace {
using namespace palladion;
namespace t=render::tier0;
namespace l=pqlift24;
using Tick=std::int64_t;
using Clock=std::span<const Tick>;
using Raw=std::array<uint16_t,8>;
using RGB=pqhold::RGB;
constexpr int defaultFrame=200;
constexpr size_t W=1920,H=1080,P=W*H,X=W/64,T=P/256;
using Tiles=std::vector<unsigned>;
using Live=pqlift::transit::Live;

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
constexpr size_t bankBudget=64*MiB,maxLocal=2048*256;
constexpr size_t siteBytes=2*sizeof(RGB)+sizeof(uint32_t);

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
    std::cout<<"lift24Budget phase="<<phase<<" limit_B="<<limit.rlim_cur<<" current_AS_B="<<used
             <<" requested_room_B="<<allowance<<std::endl;
    need(allowance<=limit.rlim_cur-used,"insufficient room for lift24 phase");
}

// A stage owns its file and evaluator. Only value data may leave it.
auto withSDK(const char* path,const char* hash,auto run){
    const auto length=std::filesystem::file_size(path);
    need(length&&length<=16*MiB,"unexpected illustration package size");
    admit("SDK",3*length+64*MiB);
    std::string error;
    auto file=ir::read_file(path,error);
    if(!file)throw std::runtime_error(error);
    ir::Diagnostics diag;
    auto pkg=ir::parse_container(*file,ir::Verify::Full,diag);
    need(pkg&&pkg->built()&&pkg->package_hash.hex()==hash,"invalid illustration package");
    auto e=eval::SceneEvaluator::create(*pkg,diag);
    need(e&&!diag.has_errors()&&e->duration()==360&&e->grid().num()==60*e->grid().den(),
         "wrong illustration timeline");
    for(int f=198;f<=202;++f)
        need(e->grid().frame_start(f)==Tick(f)*(eval::kFlicksPerSecond/60),"frame interval");
    std::cout<<"lift24SDK package="<<hash<<" file_B="<<length<<" capacity_B="<<bytes(*file)<<'\n';
    return run(std::as_const(*e));
}

struct Batch {
    std::vector<uint8_t> data;
    ir::Hash hash;
    const schema::FrameSnapshot& get()const{
        return *flatbuffers::GetRoot<schema::FrameSnapshot>(data.data());
    }
    void load(const eval::SceneEvaluator& e,Clock times,View& scene,const char* arm,int frameID){
        data=eval::holdout_slice(e,frameID,times,times.size()==1);
        hash=ir::blake3(data);
        scene.bind(get());
        need(get().overlay()->steps()->size()==times.size(),"unexpected collapse on moving lift");
        std::cout<<"lift24SDKBatch arm="<<arm<<" frame="<<frameID<<" ticks="<<times.size()<<" first="<<times.front()
                 <<" last="<<times.back()<<" snapshot_B="<<data.size()<<" capacity_B="<<bytes(data)
                 <<" hash="<<hash.hex()<<'\n';
    }
};

// Structural preflight of all 25 distinct times is paid on both arms.
// No side strip may be built before the corresponding preview is sealed.
struct Input {
    Batch opening,pilot,sides;
    View scene;
    Input(const eval::SceneEvaluator& e,const char* arm,int frameID){
        const auto full=ticks(e,frameID,24),small=ticks(e,frameID,8);
        eval::holdout_routes(e,frameID,full);
        opening.load(e,ticks(e,frameID,1),scene,arm,frameID);
        pilot.load(e,small,scene,arm,frameID);
        sides.load(e,complement(small,full),scene,arm,frameID);
    }
    l::Inputs groups()const{return {opening.get(),pilot.get(),sides.get()};}
};

struct Output {
    std::vector<RGB> pilot,final;
    std::vector<uint32_t> owners;
    Tiles tiles,oldOnly;
    std::optional<l::Support> support;
    View scene;
    ir::Hash openingHash,pilotHash;
    Output()=default;
    explicit Output(const Input& x):scene(x.scene),openingHash(x.opening.hash),pilotHash(x.pilot.hash){}
    size_t images()const{return bytes(owners)+bytes(pilot)+bytes(final);}
};

struct Resources {
    const eval::SceneEvaluator& e;
    size_t fetched=0;
    t::PathResource fetch=[this](const schema::Hash256& h){
        ir::Hash key;
        std::memcpy(key.bytes.data(),h.bytes()->data(),32);
        auto value=e.resource(key).value();
        fetched+=value.size();
        return value;
    };
    explicit Resources(const eval::SceneEvaluator& evaluator):e(evaluator){}
};

// A compact pilot keeps just the operands of the scalar equality proof.
// Drop only the dispatch queues, never the complex classification words.
struct Centres {
    std::array<t::StripBuffer,8> pages;
    size_t live=0,peak=0,copied=0;
    void retain(int j,const t::StripBuffer& fb){
        const size_t omit=(fb.simple.size()+fb.complex.size())*sizeof(uint32_t);
        const size_t payload=stripBytes(fb,false)-omit;
        need(payload<=bankBudget-sizeof(*this)-live,"pilot strip budget");
        auto& dst=pages[j];
        dst.width=fb.width;dst.height=fb.height;dst.wide_w=fb.wide_w;
        dst.tiles_x=fb.tiles_x;dst.tiles_y=fb.tiles_y;
        dst.mode=fb.mode;dst.sample_bits=fb.sample_bits;dst.stats=fb.stats;
        dst.positions=fb.positions;dst.tiles=fb.tiles;dst.commands=fb.commands;
        dst.data=fb.data;dst.paints=fb.paints;
        live+=stripBytes(dst,true);
        need(live+sizeof(*this)<=bankBudget&&stripBytes(dst,false)==payload,"pilot storage");
        peak=std::max(peak,live+sizeof(*this));copied+=payload;
    }
    void release(int j){
        live-=stripBytes(pages[j],true);
        pages[j]=t::StripBuffer{};
    }
};

void validTiles(const Tiles& ids){
    for(size_t i=0;i<ids.size();++i)
        need(ids[i]<T&&(!i||ids[i-1]<ids[i]),"invalid patch order");
}
constexpr size_t origin(unsigned id){return id/X*4*W+id%X*64;}

// LocalRows emits 64 x (4 * tile count). Each output version starts
// from its matching immutable donor; never use B8 as a base for B24.
template<class V>
void scatter(const Tiles& ids,const V& patch,V& dest){
    need(dest.size()==P&&patch.size()==256*ids.size(),"bad scatter extent");
    for(size_t i=0;i<ids.size();++i)
        for(size_t row=0;row<4;++row)
            std::copy_n(patch.data()+256*i+64*row,64,dest.data()+origin(ids[i])+row*W);
}

// B stores only local replacements. Each logical plane inherits its
// own A plane: no conversion between finished colour schedules.
using Directory=std::array<uint16_t,T>;
template<class Value> struct Patched {
    const Directory& directory;
    const std::vector<Value>& base;
    const std::vector<Value>& local;
    size_t size()const{return base.size();}
    const Value& operator[](size_t i)const{
        const size_t x=i%W,y=i/W;
        const size_t slot=directory[(y/4)*X+x/64];
        return slot?local[256*(slot-1)+64*(y%4)+x%64]:base[i];
    }
};
struct Revision {
    Directory directory{};
    Patched<RGB> pilot,final;
    Patched<uint32_t> owners;
    const Tiles& tiles;
    Revision(const Output& a,const Output& b)
        :pilot{directory,a.pilot,b.pilot},final{directory,a.final,b.final},
         owners{directory,a.owners,b.owners},tiles(b.tiles){
        validTiles(tiles);
        need(a.owners.size()==P&&a.pilot.size()==P&&a.final.size()==P&&
             b.owners.size()==256*tiles.size()&&b.pilot.size()==b.owners.size()&&
             b.final.size()==b.owners.size(),"revision extent");
        static_assert(T<65536);
        for(size_t j=0;j<tiles.size();++j)directory[tiles[j]]=uint16_t(j+1);
    }
    Revision(const Revision&)=delete;
};

// Only the verifier assembles revised full planes. Use a separate
// forward scatter and check the address map, including every inherited
// bit and label, before comparing with the dense SDK render.
void materialize(const Output& a,Output& b){
    const Revision view(a,b);
    auto full=[&](const auto& src,auto& dst,const auto& expected){
        auto image=src;
        scatter(b.tiles,dst,image);
        for(size_t i=0;i<P;++i)
            need(!std::memcmp(&image[i],&expected[i],sizeof(image[i])),"revision map drift");
        dst=std::move(image);
    };
    full(a.pilot,b.pilot,view.pilot);
    full(a.final,b.final,view.final);
    full(a.owners,b.owners,view.owners);
}

// build(k) returns a full A or compact B strip, valid to the next call.
// The slot binding is opening, pilots 0..7, then chronological sides 0..15.
void publish(Output& out,const Output* donor,const char* arm,int id,Live* live,ir::Hash prior,auto build){
    const size_t n=donor?256*out.tiles.size():P;
    if(!n){
        need(donor&&!live,"empty original or unsupported live no-op");
        std::cout<<"lift24NoChange copied_B=0\n";
        return;
    }
    const int w=donor?64:int(W),h=int(n/w);
    l::Replay replay(out.scene.bg,w,h);
    Centres bank;
    auto& labels=out.owners;
    auto& low=out.pilot;
    auto& high=out.final;
    size_t capacity=0,segments=0,commands=0,payload=0;
    auto strip=[&](unsigned k)->const t::StripBuffer&{
        const auto& s=build(k);
        need(s.width==w&&s.height==h&&s.mode==t::Mode::Hybrid64&&s.wide_w==64&&
             !s.stats.gap_violations,"wrong replay grid");
        capacity=std::max(capacity,stripBytes(s,true));
        segments+=s.stats.segments;commands+=s.commands.size()/2;
        payload+=stripBytes(s,false);
        return s;
    };
    labels.resize(n);
    replay.opening(strip(0),labels);
    for(int j=0;j<8;++j){
        const auto& fb=strip(1+j);
        replay.pilot(j?&bank.pages[j-1]:nullptr,fb,j);
        bank.retain(j,fb);
    }
    low.resize(n);
    replay.preview(low);
    if(live)live->preview(arm,prior,out);
    const auto preview=digest<RGB>(out.pilot);
    std::cout<<"lift24Preview arm="<<arm<<" frame="<<id<<" local="<<bool(donor)<<" RGB="<<preview<<" owners="<<digest<uint32_t>(out.owners)
             <<" bank_B="<<bank.peak<<" beforeSides_KiB="<<peak()<<std::endl;
    for(int k=0;k<16;++k){
        replay.side(bank.pages[k/2],strip(9+k),k);
        if(k%2)bank.release(k/2);
    }
    need(!bank.live,"pilot pages retained");
    high.resize(n);
    replay.finish(low,high);
    need(preview==digest<RGB>(out.pilot),"changed sealed preview");
    replay.report(arm,id);
    need(replay.peakBytes()<=(donor?128:336)*MiB,"replay budget");
    std::cout<<"lift24Render arm="<<arm<<" frame="<<id<<" builds=25 sites="<<n<<" segments="<<segments
             <<" commands="<<commands<<" strip_payload_B="<<payload<<" peak_strip_capacity_B="<<capacity
             <<" bank_peak_B="<<bank.peak<<" bank_copy_B="<<bank.copied
             <<" replay_peak_B="<<replay.peakBytes()<<" donor_copy_B=0 scatter_B=0"
             <<" local_planes_B="<<(donor?out.images():0)
             <<" output_B="<<out.images()<<" final="<<digest<RGB>(out.final)<<std::endl;
}

Output cold(const eval::SceneEvaluator& e,Live* live=nullptr,int id=defaultFrame){
    admit("A",P*siteBytes+bankBudget+(336+160)*MiB);
    Input input(e,"A",id);
    const auto groups=input.groups();
    Output out(input);
    out.support.emplace(groups);
    Resources resources(e);
    t::ThreadPool pool{1};
    t::StripBuilder builder(pool);
    t::StripBuffer fb;
    t::OverlayLists lists;
    size_t draws=0,expanded=0,strokes=0,points=0;
    publish(out,nullptr,"A",id,live,{},[&](unsigned k)->const t::StripBuffer&{
        const auto& batch=k==0?input.opening:k<=8?input.pilot:input.sides;
        const unsigned j=k==0?0:k<=8?k-1:k-9;
        if(!j){
            t::overlay_lists(batch.get(),W,H,resources.fetch,t::kFlattenTolerance,lists);
            need(lists.steps.size()==batch.get().overlay()->steps()->size(),"cold group extent");
            size_t capacity=sizeof(lists)+bytes(lists.steps);
            for(const auto& p:lists.paths)capacity+=sizeof(p)+bytes(p.verbs())+bytes(p.points());
            for(const auto& list:lists.steps)capacity+=bytes(list.draws);
            expanded=std::max(expanded,capacity);
        }
        const auto& list=lists.steps.at(j);
        const auto* source=batch.get().overlay()->steps()->Get(j)->draws();
        need(source&&source->size()==list.draws.size(),"cold ordinal drift");
        draws+=list.draws.size();
        for(unsigned i=0;i<source->size();++i)if(source->Get(i)->stroke()){
            ++strokes;points+=list.draws[i].path->points().size();
        }
        out.support->capture(k,list);
        builder.build(list,{},fb);
        return fb;
    });
    out.support->seal();
    out.support->report();
    std::cout<<"lift24Cold draws="<<draws<<" strokes="<<strokes<<" outline_points="<<points
             <<" fetched_B="<<resources.fetched<<" peak_lists_B="<<expanded
             <<" support_B="<<out.support->bytes()<<'\n';
    return out;
}

Output repair(const eval::SceneEvaluator& e,const Output& a,const char* arm="B",
              const ir::Hash* predecessor=nullptr,Live* live=nullptr,ir::Hash prior={},int id=defaultFrame){
    admit(arm,maxLocal*siteBytes+bankBudget+(128+128)*MiB);
    Input input(e,arm,id);
    need(input.scene==a.scene&&a.support.has_value(),"unbound donor");
    const auto groups=input.groups();
    Resources resources(e);
    t::ThreadPool pool{1};
    l::Plan plan(*a.support,groups,resources.fetch,pool);
    Output b(input);
    b.tiles=plan.tiles();
    b.oldOnly=plan.oldOnly();
    validTiles(b.tiles);validTiles(b.oldOnly);
    need(b.tiles.size()<=maxLocal/256&&
         std::includes(b.tiles.begin(),b.tiles.end(),b.oldOnly.begin(),b.oldOnly.end()),"bad damage plan");
    t::StripBuffer local;
    publish(b,&a,arm,id,live,prior,[&](unsigned k)->const t::StripBuffer&{
        local=t::StripBuffer{};
        local=plan.build(k);
        return local;
    });
    if(predecessor)b.support.emplace(plan.successor(*predecessor));
    plan.report();
    std::cout<<"lift24Repair tiles="<<b.tiles.size()<<" departure="<<b.oldOnly.size()
             <<" selection_B="<<bytes(b.tiles)+bytes(b.oldOnly)<<" plan_B="<<plan.bytes()
             <<" fetched_B="<<resources.fetched<<" support_B="<<a.support->bytes()<<'\n';
    return b;
}

// Complete fresh SDK and stock solve; no support, anchor, emitted
// command, or candidate half enters the reference fold.
void audit(const eval::SceneEvaluator& e,const Output& sealed,const char* arm,int frameID=defaultFrame){
    const auto full=ticks(e,frameID,24);
    eval::holdout_routes(e,frameID,full);
    Resources resources(e);
    t::ThreadPool pool{1};
    t::StripBuilder builder(pool);
    t::StripBuffer fb;
    t::Overlay layer;
    View view;
    std::vector<uint32_t> labels;
    std::vector<RGB> codes(P);
    std::vector<pqhold::Fold> folds(P);
    size_t builds=0,segments=0,commands=0,overflows=0;
    for(int n:{1,8,24}){
        const auto schedule=n==24?full:ticks(e,frameID,n);
        const int group=n==1?1:8;
        pqhold::LightBill bill;
        const pqhold::Backdrop bg(view.bg,n);
        for(int start=0;start<n;start+=group){
            Batch batch;
            batch.load(e,Clock(schedule).subspan(start,group),view,arm,frameID);
            need(view==sealed.scene,"audit view drift");
            if(n==1)need(batch.hash==sealed.openingHash,"audit opening drift");
            if(n==8)need(batch.hash==sealed.pilotHash,"audit pilot drift");
            t::OverlayLists lists;
            t::overlay_lists(batch.get(),W,H,resources.fetch,t::kFlattenTolerance,lists);
            need(lists.steps.size()==size_t(group),"wrong audit extent");
            for(int j=0;j<group;++j){
                builder.build(lists.steps[j],{},fb);
                need(fb.width==int(W)&&fb.height==int(H)&&fb.mode==t::Mode::Hybrid64&&
                     fb.wide_w==64&&!fb.stats.gap_violations,"invalid dense strips");
                t::resolve(fb,pool,layer);
                ++builds;segments+=fb.stats.segments;commands+=fb.commands.size()/2;
                overflows+=layer.overflows;
                need(layer.entity.size()==P&&layer.rgba.size()==4*P&&layer.alpha_at.size()==4*P,
                     "invalid dense planes");
                if(n==1)labels=layer.entity;
                else for(size_t i=0;i<P;++i)folds[i].add(start+j,pack(layer,i),bg,bill);
            }
        }
        if(n==1)continue;
        for(size_t i=0;i<P;++i)codes[i]=folds[i].finish(bg,bill);
        need(bill.pixels==P&&bill.steps==P*n,"audit fold extent");
        bill.print(n==8?"lift8":"lift24");
        std::cout<<"lift24Check arm="<<arm<<" frame="<<frameID<<" n="<<n<<'\n';
        pqprogress::checkFrame(frameID,n,n==8?sealed.pilot:sealed.final,codes,sealed.owners,labels);
    }
    std::cout<<"lift24Audit arm="<<arm<<" frame="<<frameID<<" dense_builds="<<builds<<" dense_pixels="<<builds*P
             <<" segments="<<segments<<" commands="<<commands<<" dense_walk="<<commands*256
             <<" overflows="<<overflows<<" fetched_B="<<resources.fetched
             <<" planes_B="<<bytes(codes)+bytes(folds)+bytes(labels)
                            +bytes(layer.rgba)+bytes(layer.alpha_at)+bytes(layer.entity)<<'\n';
}

bool changed(const RGB& a,const RGB& b){
    for(size_t c=0;c<3;++c)
        if(std::bit_cast<uint64_t>(a[c])!=std::bit_cast<uint64_t>(b[c]))return true;
    return false;
}

struct Delta {
    size_t pixels=0,low=0,high=0,p6Low=0,p6High=0,labels=0;
    size_t noLow=0,noHigh=0,noBits=0,noRoundedLow=0,noRoundedHigh=0,noRounded=0;
    void add(const Output& a,const Output& b,size_t p){
        using pqhold::score_detail::p6;
        const bool x=changed(a.pilot[p],b.pilot[p]),y=changed(a.final[p],b.final[p]);
        const bool u=p6(a.pilot[p])!=p6(b.pilot[p]),v=p6(a.final[p])!=p6(b.final[p]);
        ++pixels;low+=x;high+=y;p6Low+=u;p6High+=v;
        if(a.owners[p]!=b.owners[p]){
            ++labels;noLow+=!x;noHigh+=!y;noBits+=!x&&!y;
            noRoundedLow+=!u;noRoundedHigh+=!v;noRounded+=!u&&!v;
        }
    }
    void report(const char* name)const{
        std::cout<<"lift24Delta region="<<name<<" pixels="<<pixels<<" bits8="<<low<<" bits24="<<high
                 <<" rounded8="<<p6Low<<" rounded24="<<p6High<<" labels="<<labels
                 <<" labelOnlyBits8="<<noLow<<" labelOnlyBits24="<<noHigh<<" labelOnlyBitsBoth="<<noBits
                 <<" labelOnlyRounded8="<<noRoundedLow<<" labelOnlyRounded24="<<noRoundedHigh
                 <<" labelOnlyRoundedBoth="<<noRounded<<'\n';
    }
};

void deltas(const Output& a,const Output& b){
    Delta all,departure,outside;
    size_t wrongBase=0;
    for(unsigned id=0;id<T;++id){
        const bool selected=std::binary_search(b.tiles.begin(),b.tiles.end(),id);
        const bool oldOnly=std::binary_search(b.oldOnly.begin(),b.oldOnly.end(),id);
        for(size_t y=0;y<4;++y)for(size_t x=0;x<64;++x){
            const size_t i=origin(id)+y*W+x;
            all.add(a,b,i);
            if(oldOnly)departure.add(a,b,i);
            if(!selected){
                outside.add(a,b,i);
                wrongBase+=changed(b.pilot[i],b.final[i]);
            }
        }
    }
    all.report("all");departure.report("oldOnly");outside.report("outside");
    need(!outside.low&&!outside.high&&!outside.labels&&departure.pixels==256*b.oldOnly.size(),
         "damage escaped the planned domain");
    need(all.p6Low&&all.p6High&&all.noBits&&departure.p6High&&departure.labels&&wrongBase,
         "frozen edit lacks local colour, pick or inheritance witnesses");
    std::cout<<"lift24WrongBase outside24From8_bits="<<wrongBase<<'\n';
}

void controls(){
    pq::holdout::openingControls();
    pqhold::lightControls();
    l::replayControls();
    l::supportControls();

    // Exercise a row wrap, two non-neighbouring bands, both ends of
    // the raster and an explicit zero replacement in a nonzero donor.
    Tiles ids{0,29,30,4217,8099};
    validTiles(ids);
    std::vector<uint32_t> full(P,UINT32_MAX),local(ids.size()*256);
    for(size_t i=0;i<local.size();++i)local[i]=uint32_t(i);
    scatter(ids,local,full);
    for(size_t i=0;i<P;++i){
        const size_t x=i%W,y=i/W;
        const auto tile=unsigned(y/4*30+x/64);
        auto it=std::find(ids.begin(),ids.end(),tile);
        const auto expected=it==ids.end()?UINT32_MAX:uint32_t((it-ids.begin())*256+(y%4)*64+x%64);
        need(full[i]==expected,"nonlocal or shifted scatter");
    }
    bool reject=false;
    try{validTiles({29,29});}catch(const std::runtime_error&){reject=true;}
    need(reject,"duplicate repair tile accepted");
    std::cout<<"lift24Controls mapped="<<local.size()<<" clear=1 outside=1 wrap=1 duplicate=1\n";
}

// Only the viewer retains decoded planes. Never pass that state to the
// producer. The independent full-frame verifier expires after each edit.
using Proof=std::array<std::string,5>;
void auditCurrent(const l::Store& store,const ir::Hash& key,const Output& state,const Live& live,
                  const char* path,const char* hash,const char* arm,int id,Proof* proof=nullptr){
    admit("store audit",P*(siteBytes+1)+400*MiB);
    Output decoded;
    decoded.scene=state.scene;
    decoded.openingHash=state.openingHash;
    decoded.pilotHash=state.pilotHash;
    decoded.pilot.resize(P);decoded.final.resize(P);decoded.owners.resize(P);
    std::vector<uint8_t> seen(P);
    size_t visits=0;
    store.visit(key,[&](uint32_t i,const RGB& low,const RGB& high,uint32_t owner){
        need(i<P&&!seen[i],"duplicate or misplaced resident sample");
        seen[i]=1;++visits;
        decoded.pilot[i]=low;decoded.final[i]=high;decoded.owners[i]=owner;
    });
    need(visits==P&&!live.waiting,"incomplete resident raster");
    live.viewer.audit(decoded);
    // A repeated (package,frame) has a fresh dense reference from its
    // first visit in this process. Compare against that identity, not
    // the preceding editor generation or any receiver state.
    if(proof){
        Proof now{key.hex(),state.support->key().hex(),digest<RGB>(decoded.pilot),
                  digest<RGB>(decoded.final),digest<uint32_t>(decoded.owners)};
        bool repeat=!proof->front().empty();
        if(repeat)need(*proof==now,"revisited frame differs from dense publication");
        else *proof=now;
        std::cout<<"liftRevisit arm="<<arm<<" frame="<<id<<" repeat="<<repeat
                 <<" key="<<now[0]<<" support="<<now[1]<<" low="<<now[2]
                 <<" high="<<now[3]<<" labels="<<now[4]<<std::endl;
        if(repeat)return;
    }
    const auto fetched=withSDK(path,hash,[&](const auto& e){
        Resources resources(e);
        {
            Input input(e,"checkSupport",id);
            state.support->verifyFresh(input.groups(),resources.fetch);
        }
        audit(e,decoded,arm,id);
        return resources.fetched;
    });
    std::cout<<"liftStoreAudit arm="<<arm<<" frame="<<id<<" visited="<<visits<<" decoded_B="<<decoded.images()
             <<" seen_B="<<bytes(seen)<<" fetch_support_B="<<fetched<<'\n';
}

// A frame cannot be moved after construction: Live borrows its store.
// The package hash alone collides at all four output positions.
struct Resident {
    const int id;
    l::Store store;
    Live live;
    Output state;
    ir::Hash generation{},support{};
    explicit Resident(int frame):id(frame),live(store,uint32_t(frame)){}
    Resident(const Resident&)=delete;
    ir::Hash key(ir::Hash package)const{
        std::array<uint8_t,36> input{};
        std::copy(package.bytes.begin(),package.bytes.end(),input.begin());
        for(int j=0;j<4;++j)input[32+j]=uint8_t(uint32_t(id)>>(8*j));
        return ir::blake3(input);
    }
    size_t binding()const{
        return sizeof(*this)-sizeof(store)-sizeof(l::Support)-sizeof(live.viewer);
    }
    size_t retained()const{return binding()+store.bytes()+state.support->bytes();}
    size_t update(const eval::SceneEvaluator& e,ir::Hash package,ir::Hash previous,const char* arm){
        const auto target=key(package);
        const bool first=previous.is_zero();
        need(first?generation.is_zero()&&!state.support:
             generation==key(previous)&&state.support&&state.support->key()==support&&!state.images(),
             "wrong current frame or support generation");
        const auto before=live.wireBytes();
        std::cout<<"liftStoreBegin arm="<<arm<<" frame="<<id<<" key="<<target.hex()<<std::endl;
        {
            auto candidate=first?cold(e,&live,id):repair(e,state,arm,&support,&live,generation,id);
            need(candidate.support.has_value(),"missing next support");
            auto next=candidate.support->key();
            admit("store commit",96*MiB);
            if(!first){
                need(target!=generation&&next!=support&&!candidate.tiles.empty()&&!candidate.oldOnly.empty(),
                     "expected a real trajectory change");
                store.replace(generation,target,candidate.tiles,candidate.pilot,candidate.final,candidate.owners);
            }else store.seed(target,candidate.pilot,candidate.final,candidate.owners);
            live.finish(arm,candidate);
            store.report(arm);
            std::cout<<"liftStoreInput arm="<<arm<<" frame="<<id<<" planes_B="<<candidate.images()
                     <<" selection_B="<<bytes(candidate.tiles)+bytes(candidate.oldOnly)
                     <<" previous_support_B="<<(state.support?state.support->bytes():0)
                     <<" next_support_B="<<candidate.support->bytes()<<'\n';
            state.support=std::move(candidate.support);
            state.scene=candidate.scene;
            state.openingHash=candidate.openingHash;
            state.pilotHash=candidate.pilotHash;
            generation=target;support=next;
        }
        need(!state.images()&&store.peakBytes()<=96*MiB&&live.wireBytes()>before,"resident state cap");
        std::cout<<"liftStoreSealed arm="<<arm<<" frame="<<id<<" binding_B="<<binding()
                 <<" support_B="<<state.support->bytes()<<" store_B="<<store.bytes()
                 <<" total_B="<<retained()<<" wire_B="<<live.wireBytes()-before
                 <<" support="<<support.hex()<<" peak_KiB="<<peak()<<std::endl;
        return live.wireBytes()-before;
    }
};

namespace wire=pqlift::transit;
struct FoldProbe final:wire::Observer {
    wire::Fold receiver;
    size_t peakEdit=0;
    explicit FoldProbe(int id):receiver(uint32_t(id)){}
    void receive(bool final,const wire::d::Bytes& a,const wire::d::Bytes& b)override{
        if(final)receiver.finish(a,b);
        else receiver.preview(a,b);
        peakEdit=std::max(peakEdit,receiver.peakBytes());
    }
    void compare(bool final,const wire::Viewer& oracle,bool scrub)const{
        const auto held=receiver.bytes(),before=receiver.wireBytes();
        wire::Viewer out(oracle.layout.frame);
        std::cout<<"liftFoldRead frame="<<oracle.layout.frame<<" final="<<final<<" scrub="<<scrub<<'\n';
        receiver.inspect(out);
        need(out.low.pixels==oracle.low.pixels&&out.ids==oracle.ids&&
             out.low.id==oracle.low.id&&out.labelReceipt==oracle.labelReceipt&&
             (final?(out.high.pixels==oracle.high.pixels&&out.high.id==oracle.high.id):
                    out.high.pixels.empty()&&out.high.id.is_zero()),"folded receiver differs from live viewer");
        need(receiver.bytes()==held&&receiver.wireBytes()==before,"seek changed folded receiver");
        std::cout<<"liftFoldChecked frame="<<oracle.layout.frame<<" final="<<final<<" scrub="<<scrub
                 <<" channels="<<(final?6:3)*P<<" labels="<<P<<" mismatch=0"<<std::endl;
    }
    void verify(bool final,const wire::Viewer& oracle)const override{compare(final,oracle,false);}
};

void chain(char** argv,bool window,bool parking,bool fold){
    controls();
    l::storeControls();
    constexpr int order[3][4]={{198,199,200,201},{201,198,200,199},{200,201,199,198}};
    const int first=window?198:200,n=window?4:1;
    std::array<std::optional<Resident>,4> slots;
    for(int i=0;i<n;++i)slots[i].emplace(first+i);
    std::array<std::unique_ptr<FoldProbe>,4> probes;
    std::array<std::array<Proof,4>,3> verified;
    if(fold)for(int i=0;i<n;++i){
        probes[i]=std::make_unique<FoldProbe>(first+i);
        slots[i]->live.observer=probes[i].get();
    }
    // A read-only seek must not re-encode the three planes. Keep the
    // cold record through presentation, consume it only on an edit.
    std::array<pqlift::transit::Park,4> cache;
    auto held=[&](int except){
        size_t sum=0;
        for(int i=0;i<n;++i)if(i!=except){
            const auto& v=slots[i]->live.viewer;
            need(v.bytes()==sizeof(v)&&cache[i].parked()==!slots[i]->generation.is_zero(),
                 "another viewer still decoded or missing");
            sum+=cache[i].bytes()+v.bytes();
        }
        return sum;
    };
    ir::Hash previous{};
    // Exercise both directions of every transition, including two
    // distinct routes back to the original. No cache reset at a return.
    constexpr int tour[]={0,1,2,0,2,1,0};
    const int rounds=fold?int(std::size(tour)):3;
    for(int step=0;step<rounds;++step){
        const int version=tour[step];
        const auto path=argv[1+2*version],hash=argv[2+2*version];
        const auto package=ir::Hash::from_hex(hash).value();
        const char* arm=std::array{"A","B","C"}[version];
        if(fold)std::cout<<"liftTour step="<<step<<" arm="<<arm<<std::endl;
        size_t wire=0,producer=0,consumer=0,editPeak=0,seekPeak=0,active=0;
        // One evaluator per version. Revise in non-playback order;
        // never expose an incomplete group as a finished window.
        withSDK(path,hash,[&](const auto& e){
            unsigned done=0;
            for(int j=0;j<n;++j){
                const auto i=window?order[step%3][j]-first:0;
                need(i>=0&&i<n&&!(done&(1u<<i)),"duplicate or missing position");
                auto& frame=*slots[i];
                auto& v=frame.live.viewer;
                if(parking&&step){
                    admit("restore",96*MiB);
                    cache[i].restore(v);
                    editPeak=std::max(editPeak,held(i)+cache[i].peakBytes());
                }
                if(fold)probes[i]->peakEdit=0;
                wire+=frame.update(e,package,previous,arm);
                if(fold){
                    auto& probe=*probes[i];
                    size_t other=0;
                    for(int r=0;r<n;++r)if(r!=i)other+=probes[r]->receiver.bytes();
                    editPeak=std::max(editPeak,other+probe.peakEdit);
                    need(probe.receiver.wireBytes()==frame.live.wireBytes(),"fold wire mismatch");
                }
                if(parking){
                    need(!frame.live.waiting,"incomplete viewer at eviction");
                    admit("park",96*MiB);
                    cache[i].park(v);
                    editPeak=std::max(editPeak,held(i)+cache[i].peakBytes());
                }
                done|=1u<<i;
            }
            need(done==(1u<<n)-1,"missing window publication");
        });
        for(int i=0;i<n;++i){
            const auto& frame=*slots[i];
            need(frame.id==first+i&&frame.generation==frame.key(package)&&!frame.live.waiting,
                 "incomplete window");
            producer+=frame.retained();
            consumer+=frame.live.viewer.bytes()+(parking?cache[i].bytes():0);
        }
        std::cout<<"liftWindow arm="<<arm<<" first="<<first<<" frames="<<n<<" producer_B="<<producer
                 <<" viewer_B="<<consumer<<" wire_B="<<wire<<" peak_KiB="<<peak()<<std::endl;
        size_t folded=0;
        if(fold)for(const auto& p:probes)folded+=p->receiver.bytes();
        // Cold playback seeks backwards, then revisits 201 and 198.
        // Only the first visit needs the independent dense render.
        if(parking)need(held(-1)==consumer,"parked byte census");
        constexpr int seeks[]={3,2,1,0,3,0};
        const int visits=(parking||fold)?int(std::size(seeks)):n;
        for(int j=0;j<visits;++j){
            const int i=(parking||fold)?seeks[j]:j;
            auto& f=*slots[i];
            const auto wireBefore=f.live.wireBytes();
            auto present=[&]{
                if(fold){
                    const auto& probe=*probes[i];
                    probe.compare(true,f.live.viewer,true);
                    seekPeak=std::max(seekPeak,folded-probe.receiver.bytes()+probe.receiver.peakBytes());
                }
                if(j<n)auditCurrent(f.store,f.generation,f.state,f.live,path,hash,arm,f.id,
                                   fold?&verified[version][i]:nullptr);
                if(parking){
                    const auto decoded=held(i)+cache[i].bytes()+f.live.viewer.bytes();
                    active=std::max(active,decoded);
                    std::cout<<"liftSeek arm="<<arm<<" frame="<<f.id<<" decoded_window_B="<<decoded
                             <<" revisit="<<(j>=n)<<'\n';
                }
            };
            if(parking){
                admit("seek",96*MiB);
                cache[i].inspect(f.live.viewer,present);
                seekPeak=std::max(seekPeak,held(i)+cache[i].peakBytes());
                need(held(-1)==consumer&&wireBefore==f.live.wireBytes(),"seek changed resident or wire");
            }else present();
        }
        if(parking)std::cout<<"liftParkWindow arm="<<arm<<" retained_B="<<consumer
                            <<" active_B="<<active<<" edit_codec_peak_B="<<editPeak
                            <<" seek_codec_peak_B="<<seekPeak<<" seeks="<<visits<<std::endl;
        if(fold)std::cout<<"liftFoldWindow step="<<step<<" arm="<<arm<<" retained_B="<<folded
                         <<" edit_peak_B="<<editPeak<<" seek_peak_B="<<seekPeak
                         <<" oracle_B="<<consumer<<" wire_B="<<wire<<" seeks="<<visits<<std::endl;
        previous=package;
    }
    if(fold)wire::foldControls();
    std::cout<<"PASS liftChain first="<<first<<" frames="<<n<<" states=3 rounds="<<rounds
             <<" schedules=8,24 sites="<<P
             <<" peak_KiB="<<peak()<<'\n';
}
} // namespace

int main(int argc,char** argv)try{
    if(argc==8){
        const bool parking=std::string(argv[7])=="park";
        const bool fold=std::string(argv[7])=="fold";
        const bool window=fold||parking||std::string(argv[7])=="window";
        need(palladion::ir::self_check()&&(window||std::string(argv[7])=="200"),"wrong chain job");
        std::cout<<std::setprecision(15);
        chain(argv,window,parking,fold);
        return 0;
    }
    need(argc==6&&palladion::ir::self_check()&&std::string(argv[5])=="200"&&
         std::string(argv[2])!=argv[4],"expected A.pkg HASH_A B.pkg HASH_B 200 and self-check");
    std::cout<<std::setprecision(15);
    const auto a=withSDK(argv[1],argv[2],[](const auto& e){return cold(e);});
    std::cout<<"lift24Retired A_planes_B="<<a.images()<<" A_support_B="<<a.support->bytes()
             <<" peak_KiB="<<peak()<<std::endl;
    auto b=withSDK(argv[3],argv[4],[&](const auto& e){return repair(e,a);});
    std::cout<<"lift24Sealed B_planes_B="<<b.images()<<" before_audit_KiB="<<peak()<<std::endl;

    admit("delivery",224*MiB);
    controls();
    pqlift::delivery(a,Revision(a,b));
    std::cout<<"lift24Delivered peak_KiB="<<peak()<<std::endl;
    admit("rejoin",P*siteBytes+sizeof(Revision));
    std::cout<<"lift24Rejoin audit_only_B="<<P*siteBytes<<" view_B="<<sizeof(Revision)<<'\n';
    materialize(a,b);
    auto check=[](const auto& e,const Output& out,const char* name){
        admit(name,288*MiB);
        audit(e,out,name);
    };
    withSDK(argv[1],argv[2],[&](const auto& e){check(e,a,"auditA");});
    withSDK(argv[3],argv[4],[&](const auto& e){check(e,b,"auditB");});
    deltas(a,b);
    std::cout<<"PASS lift24 frame=200 schedules=8,24 sites="<<P<<" audit_peak_KiB="<<peak()<<'\n';
}catch(const std::exception& e){
    std::cerr<<"lift24: "<<e.what()<<'\n';
    return 1;
}
