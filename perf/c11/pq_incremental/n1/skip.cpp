// Private CPU holdout: every SDK pose builds the ordinary full stock
// program (once for a collapsed shutter). Only replay may be skipped.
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
#include "palladion/ir/keys.h"
#include "palladion/ir/self_check.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "holdout_light.h"
#include "holdout_open.h"
#include "skip_proof.h"
#include "skip_light.h"
#include "skip_check.h"
#include "skip_resolve.h"
#ifdef PQ_EARLY_EVENTS
#include "event_pose.h"
#endif

namespace palladion::eval {
std::vector<std::uint8_t> holdout_slice(const SceneEvaluator&,int,std::span<const std::int64_t>,bool);
}

namespace {
using namespace palladion;
namespace t=render::tier0;
using Opening=pq::holdout::opening_detail::Plane;
using U=uint32_t;
using Tick=int64_t;
using RGB=pqhold::RGB;
using Background=std::array<float,3>;
using Raw=std::array<uint16_t,8>;
using Tile=std::array<uint64_t,4>;
constexpr int W=1920,H=1080;
constexpr size_t P=W*H;
void need(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
template<class T>size_t bytes(const std::vector<T>& v){return v.capacity()*sizeof(T);}

using PixelCost=pqskip::scalar::Cost;
using Program=pqskip::scalar::Program;

Raw pack(const t::Overlay& layer,size_t p){
    Raw r;
    for(int c=0;c<4;++c){
        r[c]=std::bit_cast<uint16_t>(_Float16(layer.rgba[4*p+c]));
        r[4+c]=std::bit_cast<uint16_t>(_Float16(layer.alpha_at[4*p+c]));
    }
    return r;
}

size_t footprint(const t::StripBuffer& s){
    return sizeof(s)+bytes(s.positions)+bytes(s.tiles)+bytes(s.commands)+bytes(s.data)
           +bytes(s.paints)+bytes(s.simple)+bytes(s.complex);
}

struct Walk {
    const int width,height;
    std::vector<Tile> dirty;
#ifdef PQ_EARLY_EVENTS
    pqskip::RankProof proof;
#else
    pqskip::Proof proof;
#endif
    pqskip::Stream stream;
    PixelCost cost;
    size_t first=0,seedCommands=0,firstTiles=0,erase=0,peakBuffers=0,steps=0;
    int last=-1;
    template<class... Options>
    Walk(Background bg,int w,int h,Options&... args)
        :width(w),height(h),dirty(size_t(w/64)*(h/4)),stream(bg,args...,size_t(w)*h){}

    void step(const t::StripBuffer* old,const t::StripBuffer& fb,int j){
        need(j>last&&j<16&&bool(old)==(j>0)&&bool(old)==bool(steps),"invalid candidate sequence");
        last=j;
        need(fb.width==width&&fb.height==height&&fb.tiles_x*64==width&&fb.tiles_y*4==height&&
             fb.mode==t::Mode::Hybrid64&&fb.wide_w==64&&fb.tiles.size()==4*dirty.size()&&
             fb.positions==t::standard_pattern().positions&&!fb.stats.gap_violations,"unexpected strip");
        for(int k=0;k<4;++k)need(((fb.sample_bits>>(8*k))&255u)==U(t::standard_pattern().bits[k]),
                                  "wrong stock sample bits");
        peakBuffers=std::max(peakBuffers,footprint(fb)+(old?footprint(*old):0));
        if(old)proof.compare(*old,fb,dirty);
        else for(size_t tile=0;tile<dirty.size();++tile){
            const bool active=fb.tiles[4*tile+1]!=0;
            firstTiles+=active;
            dirty[tile].fill(active?~uint64_t{0}:0);
        }
        Program p(fb,cost);
        for(size_t tile=0;tile<dirty.size();++tile){
            const auto& row=dirty[tile];
            if(!(row[0]|row[1]|row[2]|row[3]))continue;
            // Read one header per visited tile, as charged in skipPixel.
            const auto* src=fb.tiles.data()+4*tile;
            const U h[]{src[0],src[1],src[2],src[3]};
            ++cost.tiles;
            const size_t base=(tile/fb.tiles_x)*4*width+(tile%fb.tiles_x)*64;
            for(int ly=0;ly<4;++ly){
                auto todo=row[ly];
                while(todo){
                    const int lx=std::countr_zero(todo);
                    todo&=todo-1;
                    // A newly empty tile still owes a zero sample.
                    // The stock reset with no commands produces it.
                    const auto lane=p.read(h,lx,ly);
                    stream.submit(base+size_t(ly)*width+lx,j,lane.first);
                    erase+=!h[1];
                }
            }
        }
        if(!j){first=cost.pixels;seedCommands=cost.commands;}
        ++steps;
    }
    void report(int frame,size_t stored=0){
        if(!stored)stored=steps;
        need(first==256*firstTiles&&(stored==1||stored==16)&&steps&&steps<=stored,
             "missing first tile or pose");
        std::cout<<"skipWalk frame="<<frame<<" built="<<steps<<" held="<<16-steps
                 <<" logical="<<size_t(width)*height*16
                 <<" collapsed_pixels="<<size_t(width)*height*(16-stored)
                 <<" early_pixels="<<size_t(width)*height*(stored-steps)
                 <<" replay_saved_pixels="<<size_t(width)*height*steps-cost.pixels
                 <<" first_pixels="<<first
                 <<" first_walk="<<seedCommands<<" first_empty="<<size_t(width)*height-first<<" later_dirty="<<cost.pixels-first
                 <<" dirty_into_empty="<<erase<<" masks_B="<<bytes(dirty)
                 <<" first_mask_input_B="<<dirty.size()*sizeof(U)
                 <<" mask_reads_B="<<steps*dirty.size()*sizeof(Tile)
                 <<" first_mask_writes_B="<<dirty.size()*sizeof(Tile)
                 <<" strip_pair_peak_B="<<peakBuffers<<" stream_B="<<stream.bytes()<<'\n';
        proof.report();
        stream.report();
        cost.print("candidate",frame);
    }
};

// Exercise the actual skip pipeline: initially empty, unchanged,
// palette-only replacement, erasure, then return at the final tick.
// The nonzero tile row and column catch local vs absolute indexing.
void stress(t::ThreadPool& pool){
    constexpr int w=128,h=8,n=w*h;
    const Background bg{.25f,.5f,.75f};
    std::array<t::StripBuffer,16> input;
#ifdef PQ_EARLY_EVENTS
    pqskip::HalfLight table;
    Walk walk(bg,w,h,table);
#else
    Walk walk(bg,w,h);
#endif
    const t::StripBuffer* last=nullptr;
    for(int j=0;j<16;++j){
        auto& s=input[j];
        s.width=w;s.height=h;s.tiles_x=2;s.tiles_y=2;
        const auto& pattern=t::standard_pattern();
        s.positions=pattern.positions;
        for(U k=0;k<4;++k)s.sample_bits|=U(pattern.bits[k])<<(8*k);
        s.tiles.resize(16);
        if((j>=2&&j<=4)||j==15){
            auto& p=s.paints.emplace_back();
            p.color[j==4?2:0]=1.f;p.color[3]=1.f;
            p.entity=19;p.flags=t::kPaintOpaque;
            for(int k=0;k<4;++k)p.fixed[k]=t::to_fixed(p.color[k]);
            s.commands={t::command_word(t::kOpFill,7,34,0),0};
            s.tiles[13]=1;
        }
#ifdef PQ_EARLY_EVENTS
        if(j&&j!=2&&j!=4&&j!=5&&j!=15)continue;
#endif
        walk.step(last,s,j);
        last=&s;
    }
    std::vector<RGB> got(n);
    walk.stream.finish(got);
    const pqhold::Backdrop light(bg,16);
    std::vector<pqhold::Fold> dense(n);
    pqhold::LightBill bill;
    t::Overlay layer;
    for(int j=0;j<16;++j){
        t::resolve(input[j],pool,layer);
        for(size_t i=0;i<n;++i)dense[i].add(j,pack(layer,i),light,bill);
    }
    using Bits=std::array<uint64_t,3>;
    for(size_t i=0;i<n;++i)
        need(std::bit_cast<Bits>(dense[i].finish(light,bill))==std::bit_cast<Bits>(got[i]),
             "dirty lane hold, index, palette or erasure");
    need(got[4*w+71]!=got[3*w+71]&&got[4*w+71]!=got[4*w+70],"vacuous spatial control");
    std::cout<<"skipPipelineControl pixels="<<n<<" implicit=1 palette=1 erase=1 return=1 exact=1\n";
}

void controls(){
    t::ThreadPool pool{1};
    PixelCost cost;
    pqskip::checkResolver(pool,[&](const t::StripBuffer& fb,int x,int y){
        const size_t tile=(y/4)*fb.tiles_x+(x/64);
        return Program(fb,cost).read(fb.tiles.data()+4*tile,x%64,y%4);
    });
    need(cost.pixels==1024&&cost.overflows>0,"missing stress overflow");
    pqskip::proofControls();
    pqskip::lightControls();
    pqskip::checkControls();
    stress(pool);
#ifdef PQ_EARLY_EVENTS
    pqevent::eventControls([](const auto& a,const auto& b){
        pqevent::Proof proof;
        return proof.same(a,b);
    });
#endif
}

// Match the holdout's real one-step opening and single 16-instant
// display realization. Check the uncollapsed timestamps independently.
// Full snapshot bytes bind the nonsemantic owner words as well.
std::vector<uint8_t> realization(const eval::SceneEvaluator& e,int f,bool opening){
    const size_t poses=opening?1:16;
    const auto a=e.grid().frame_start(f),b=e.grid().frame_start(f+1);
    need(b>a&&(b-a)%32==0,"unsupported grid");
    const auto sdk=e.step_times(f,opening?1:32);
    std::vector<Tick> ticks;
    for(size_t j=0;j<poses;++j){
        const Tick instant=sdk.at(opening?0:2*j+1);
        need(instant==(opening?a:a+(2*Tick(j)+1)*((b-a)/32)),"wrong SDK instant");
        ticks.push_back(instant);
    }
    return eval::holdout_slice(e,f,ticks,opening);
}

struct Batch {
    t::OverlayLists lists;
    ir::Hash view,tier,identity;
    Background bg;
    int frame;
    size_t poses,fetch=0,expanded=0,snapshot=0,commands=0,segments=0,peak=0;
    Batch(const eval::SceneEvaluator& e,int f,bool opening):frame(f),poses(opening?1:16){
        const auto data=realization(e,f,opening);
        snapshot=data.size();
        identity=ir::blake3(data);
        const auto& s=*flatbuffers::GetRoot<schema::FrameSnapshot>(data.data());
        auto any=[](auto v){return v&&v->size();};
        need(!any(s.tier1()->draws())&&!any(s.tier1()->cards()),"unexpected Tier 1");
        view=ir::canonical_hash(*s.view());
        tier=ir::canonical_hash(*s.tier1());
        const auto& c=*s.view()->background();
        bg={c.x(),c.y(),c.z()};
        t::overlay_lists(s,W,H,[&](const schema::Hash256& h){
            ir::Hash id;
            std::memcpy(id.bytes.data(),h.bytes()->data(),32);
            auto value=e.resource(id).value();
            fetch+=value.size();
            return value;
        },t::kFlattenTolerance,lists);
        need(lists.steps.size()==s.overlay()->steps()->size()&&
             (lists.steps.size()==1||lists.steps.size()==poses),"bad overlay collapse");
#ifdef PQ_EARLY_EVENTS
        if(!opening)pqevent::census(f,s,lists);
#endif
        for(const auto& list:lists.steps)expanded+=list.draws.size()*sizeof(t::Draw);
        for(const auto& path:lists.paths)
            expanded+=path.points().size()*sizeof(curve::Point)+path.verbs().size()*sizeof(curve::Verb);
    }
    void build(t::StripBuilder& builder,size_t j,t::StripBuffer& fb){
        builder.build(lists.steps.at(j),{},fb);
        need(fb.width==W&&fb.height==H&&fb.wide_w==64&&fb.mode==t::Mode::Hybrid64&&
             !fb.stats.gap_violations,"unexpected stock geometry");
        commands+=fb.commands.size()/2;segments+=fb.stats.segments;
        peak=std::max(peak,footprint(fb));
    }
    void report(const char* arm)const{
        std::cout<<"skipSource arm="<<arm<<" frame="<<frame<<" poses="<<poses
                 <<" builds="<<lists.steps.size()<<" snapshot_B="<<snapshot<<" fetched_B="<<fetch
                 <<" expanded_B="<<expanded<<" segments="<<segments<<" commands="<<commands
                 <<" peak_single_strip_B="<<peak<<" hash="<<identity.hex()<<'\n';
    }
};

template<class T>ir::Hash hash(const std::vector<T>& v){
    return ir::blake3({reinterpret_cast<const uint8_t*>(v.data()),v.size()*sizeof(T)});
}

struct Output {
    std::vector<U> owners;
    std::vector<RGB> codes;
    ir::Hash opening,display,view,tier;
    size_t size()const{return bytes(owners)+bytes(codes);}
};

#ifdef PQ_EARLY_EVENTS
#include "events.inc"
#else
Output candidate(const eval::SceneEvaluator& e,int frame,t::StripBuilder& builder){
    Output out;
    {
        Batch b(e,frame,true);
        t::StripBuffer fb;
        b.build(builder,0,fb);
        Opening opening;
        opening.gather(fb);
        b.report("opening");
        out.owners=std::move(opening.owners);
        out.opening=b.identity;out.view=b.view;out.tier=b.tier;
        std::cout<<"skipOpening frame="<<frame<<" labels="<<out.owners.size()
                 <<" visited="<<opening.visited<<" culled="<<opening.culled
                 <<" fill="<<opening.fill<<" mask="<<opening.mask<<" alpha="<<opening.alpha
                 <<" claimed="<<opening.wins<<" claimedZero="<<opening.nil<<'\n';
    }
    Batch b(e,frame,false);
    need(b.view==out.view&&b.tier==out.tier,"opening/display backdrop mismatch");
    out.display=b.identity;
    Walk walk(b.bg,W,H);
    std::array<t::StripBuffer,2> pages;
    for(size_t j=0;j<b.lists.steps.size();++j){
        auto& current=pages[j%2];
        b.build(builder,j,current);
        walk.step(j?&pages[1-j%2]:nullptr,current,int(j));
    }
    out.codes.resize(P);
    walk.stream.finish(out.codes);
    b.report("candidate");walk.report(frame);
    need(out.owners.size()==P,"wrong opening size");
    std::cout<<"skipPublish frame="<<frame<<" RGB="<<hash(out.codes).hex()
             <<" owners="<<hash(out.owners).hex()<<" bytes="<<out.size()<<std::endl;
    return out;
}

std::array<Output,2> publish(const ir::Container& package,int first,int fps,int duration){
    ir::Diagnostics diag;
    auto e=eval::SceneEvaluator::create(package,diag);
    need(e&&!diag.has_errors()&&e->duration()==duration&&e->grid().num()==fps*e->grid().den(),
         "wrong grid");
    for(int f=first;f<=first+2;++f)
        need(e->grid().frame_start(f)==Tick(f)*(eval::kFlicksPerSecond/fps),"frame bounds");
    t::ThreadPool pool{1};
    t::StripBuilder builder(pool);
    return {candidate(*e,first,builder),candidate(*e,first+1,builder)};
}

#endif

// Audit uses a new evaluator and the full stock resolver and holdout
// fold, never the candidate's masks, programs or event stream.
void audit(const eval::SceneEvaluator& e,int frame,const Output& sealed,t::ThreadPool& pool,
           t::StripBuilder& builder){
    t::StripBuffer fb;
    t::Overlay layer;
    std::vector<U> labels;
    {
        Batch b(e,frame,true);
        need(b.identity==sealed.opening,"opening snapshot drift");
        b.build(builder,0,fb);
        t::resolve(fb,pool,layer);
        labels=std::move(layer.entity);
        b.report("auditOpening");
    }
    Batch b(e,frame,false);
    need(b.identity==sealed.display,"display snapshot drift");
    pqhold::Backdrop bg(b.bg,16);
    pqhold::LightBill bill;
    std::vector<pqhold::Fold> fold(P);
    PixelCost cost;
#ifdef PQ_EARLY_EVENTS
    t::StripBuffer previous;
    pqskip::Proof direct;
    pqskip::RankProof ranked;
    std::vector<Tile> expected(P/256),observed(P/256);
    size_t maskPairs=0;
#endif
    const int repeat=b.lists.steps.size()==1?16:1;
    for(size_t j=0;j<b.lists.steps.size();++j){
#ifdef PQ_EARLY_EVENTS
        if(j)std::swap(fb,previous);
#endif
        b.build(builder,j,fb);
#ifdef PQ_EARLY_EVENTS
        if(j){
            direct.compare(previous,fb,expected);
            ranked.compare(previous,fb,observed);
            need(expected==observed,"rank comparison changed a lane decision");
            ++maskPairs;
        }
#endif
        t::resolve(fb,pool,layer);
        cost.dense(fb,layer.overflows);
        for(size_t i=0;i<P;++i)fold[i].repeat(int(j),repeat,pack(layer,i),bg,bill);
    }
    std::vector<RGB> dense(P);
    for(size_t i=0;i<P;++i)dense[i]=fold[i].finish(bg,bill);
#ifdef PQ_EARLY_EVENTS
    std::cout<<"eventRankAudit frame="<<frame<<" pairs="<<maskPairs
             <<" lane_checks="<<maskPairs*P<<" mask_B="<<bytes(expected)+bytes(observed)
             <<" previous_strip_B="<<footprint(previous)<<" mismatches=0\n";
#endif
    b.report("dense");cost.print("dense",frame);
    bill.print("dense16");
    std::cout<<"skipAuditMemory frame="<<frame<<" layer_B="<<bytes(layer.entity)+bytes(layer.alpha_at)+bytes(layer.rgba)
             <<" folds_B="<<bytes(fold)<<" output_B="<<bytes(labels)+bytes(dense)<<'\n';
    pqskip::checkFrame(frame,sealed.codes,dense,sealed.owners,labels);
}
} // namespace

int main(int argc,char** argv)try{
    using namespace palladion;
    // The shared SDK harness also logs two eight-left keys. They are
    // provenance only: neither those keys nor any eight-pose pixels
    // participate in deciding which 16-midpoint lanes to resolve.
    need(argc==8&&ir::self_check(),"expected holdout SDK harness with self-check");
    const int first=std::stoi(argv[3]),duration=std::stoi(argv[4]),fps=std::stoi(argv[5]);
    need(first>=0&&first<duration-1&&(fps==60||fps==30),"bad timeline");
    std::string error;
    auto file=ir::read_file(argv[1],error);
    if(!file)throw std::runtime_error(error);
    ir::Diagnostics diag;
    auto pkg=ir::parse_container(*file,ir::Verify::Full,diag);
    need(pkg&&pkg->built()&&pkg->package_hash.hex()==argv[2],"wrong package");
    const auto sealed=publish(*pkg,first,fps,duration);
    need(sealed[0].view==sealed[1].view&&sealed[0].tier==sealed[1].tier,"changing scene background");
    struct rusage ru{};
    need(!getrusage(RUSAGE_SELF,&ru),"usage");
    std::cout<<"skipSealed pair_B="<<sealed[0].size()+(&sealed[0]==&sealed[1]?0:sealed[1].size())
             <<" before_dense_KiB="<<ru.ru_maxrss<<std::endl;
    controls();
    auto e=eval::SceneEvaluator::create(*pkg,diag);
    need(e&&!diag.has_errors(),"audit SDK load");
    t::ThreadPool pool{1};
    t::StripBuilder builder(pool);
    for(int i=0;i<2;++i)audit(*e,first+i,sealed[i],pool,builder);
    need(!getrusage(RUSAGE_SELF,&ru),"usage");
#ifdef PQ_EARLY_EVENTS
    std::cout<<"PASS events first="
#else
    std::cout<<"PASS skip first="
#endif
             <<first<<" sites="<<P<<" frames=2 audit_peak_KiB="<<ru.ru_maxrss<<'\n';
}catch(const std::exception& e){
    std::cerr<<"skip: "<<e.what()<<'\n';
    return 1;
}
