// Private falsification on illustration 116/117. Only the stroke bridge
// differs for colour. Opening uses stock geometry in both arms; the
// candidate evaluates only the label taps, the control all planes.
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
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/self_check.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "holdout_light.h"
#include "holdout_open.h"
#include "shape_cache.h"
#include "shape_score.h"

namespace palladion::eval {
std::vector<std::uint8_t> holdout_slice(const SceneEvaluator&,int,std::span<const std::int64_t>,bool);
}
namespace palladion::render::tier0 {
void shape_lists(::pqshape::Cache&,const schema::FrameSnapshot&,int,int,const PathResource&,float,OverlayLists&);
}

namespace {
using namespace palladion;
namespace t=render::tier0;
using Tick=std::int64_t;
constexpr int W=1920,H=1080,first=116,N=16;
constexpr size_t P=W*H;
void need(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}

template<class T>std::string digest(const std::vector<T>& values,int f){
    return ir::blake3({reinterpret_cast<const uint8_t*>(values.data()+P*f),P*sizeof(T)}).hex();
}

struct Pair {
    std::vector<pqhold::RGB> codes=std::vector<pqhold::RGB>(2*P);
    std::vector<uint32_t> owners=std::vector<uint32_t>(2*P);
    std::array<ir::Hash,4> snapshots;
    std::array<float,3> background;
};

// Independent complete frame checks from events.counts at 7da19149b.
// A shared schedule, picking or fold error could otherwise cancel on
// both sides. Only the fresh stock audit must reproduce these hashes.
void checkStock(const Pair& dense){
    const char* rgb[]={"0e9f19c6353707a7f1d61c7693241538ce594242a38b56fb8f7f0811337eacee",
                       "d1796f1458a07f681386e944b9cad4c9234510696ddb896d6d3abfc752284ae9"};
    const char* owners[]={"29b1c8e0832f52beb3af4811d8bd5192e547c162ddbd65f7a26cae3e441c4902",
                          "927dabfa5e90754c469b8919c67b09f0b0374b19a89b2b9e583329df4c5fa6bc"};
    for(int f=0;f<2;++f){
        need(digest(dense.codes,f)==rgb[f],"dense midpoint fold drift");
        need(digest(dense.owners,f)==owners[f],"dense opening drift");
    }
}

std::vector<uint8_t> snapshot(const eval::SceneEvaluator& e,int frame,bool opening){
    constexpr Tick length=eval::kFlicksPerSecond/60;
    static_assert(length%(2*N)==0);
    const Tick start=frame*length;
    need(e.grid().frame_start(frame)==start&&e.grid().frame_start(frame+1)==start+length,
         "wrong frame interval");
    const auto grid=e.step_times(frame,opening?1:2*N);
    std::vector<Tick> ticks(opening?1:N);
    for(size_t j=0;j<ticks.size();++j){
        ticks[j]=grid.at(opening?0:2*j+1);
        need(ticks[j]==start+(opening?0:(2*Tick(j)+1)*(length/(2*N))),"wrong shutter phase");
    }
    return eval::holdout_slice(e,frame,ticks,opening);
}

// Stroke point visits include hits. The cache separately reports actual
// construction work, including abandoned attempts and stock fallbacks.
struct Cost {
    size_t draws=0,points=0,strokes=0,strokePoints=0,segments=0,commands=0,overflow=0;
    void visit(const schema::OverlayStep& step,const t::DisplayList& list){
        const auto* source=step.draws();
        need(source&&source->size()==list.draws.size(),"draw count drift");
        draws+=list.draws.size();
        for(uint32_t i=0;i<source->size();++i){
            const auto& d=list.draws[i];
            need(d.path&&d.entity==source->Get(i)->entity(),"missing path or changed owner");
            const auto n=d.path->points().size();
            points+=n;
            if(source->Get(i)->stroke()){++strokes;strokePoints+=n;}
        }
    }
};

Pair renderPair(const ir::Container& package,pqshape::Cache* cache){
    ir::Diagnostics diag;
    auto e=eval::SceneEvaluator::create(package,diag);
    need(e&&!diag.has_errors()&&e->duration()==360&&e->grid().num()==60*e->grid().den(),"wrong SDK timeline");
    const char* arm=cache?"shape":"stock";
    t::ThreadPool pool{1};
    t::StripBuilder builder(pool);
    t::StripBuffer strip;
    t::Overlay layer;
    std::vector<pqhold::Fold> fold(P);
    pqhold::LightBill bill;
    Pair result;
    ir::Hash view,tier;
    for(int batch=0;batch<4;++batch){
        const int f=batch/2,frame=first+f;
        const bool opening=batch%2==0;
        const auto data=snapshot(*e,frame,opening);
        result.snapshots[batch]=ir::blake3(data);
        const auto& s=*flatbuffers::GetRoot<schema::FrameSnapshot>(data.data());
        auto empty=[](auto v){return !v||!v->size();};
        need(empty(s.tier1()->draws())&&empty(s.tier1()->cards()),"non-Screen input");
        const auto v=ir::canonical_hash(*s.view()),t1=ir::canonical_hash(*s.tier1());
        if(!batch){
            view=v;tier=t1;
            const auto& c=*s.view()->background();
            result.background={c.x(),c.y(),c.z()};
        }
        need(v==view&&t1==tier,"changing view or backdrop");
        const pqhold::Backdrop bg(result.background,N);
        const t::PathResource fetch=[&](const schema::Hash256& h){
            ir::Hash id;
            std::memcpy(id.bytes.data(),h.bytes()->data(),32);
            return e->resource(id).value();
        };
        t::OverlayLists lists;
        if(cache&&!opening)t::shape_lists(*cache,s,W,H,fetch,t::kFlattenTolerance,lists);
        else t::overlay_lists(s,W,H,fetch,t::kFlattenTolerance,lists);
        const int poses=opening?1:N;
        const auto* steps=s.overlay()->steps();
        need(steps->size()==unsigned(poses)&&lists.steps.size()==steps->size(),"unexpected pose count");
        Cost cost;
        for(int j=0;j<poses;++j){
            const auto& list=lists.steps[j];
            cost.visit(*steps->Get(j),list);
            builder.build(list,{},strip);
            need(strip.width==W&&strip.height==H&&strip.mode==t::Mode::Hybrid64&&strip.wide_w==64&&
                 !strip.stats.gap_violations,"unexpected stock program");
            cost.segments+=strip.stats.segments;
            cost.commands+=strip.stats.commands;
            if(cache&&opening){
                pq::holdout::opening_detail::Plane tap;
                tap.gather(strip);
                need(tap.owners.size()==P,"wrong opening extent");
                std::copy(tap.owners.begin(),tap.owners.end(),result.owners.begin()+P*f);
                std::cout<<"shapeTap frame="<<frame<<" labels="<<P<<" visited="<<tap.visited
                         <<" claimed="<<tap.wins<<" stock_strokes="<<cost.strokes<<'\n';
                continue;
            }
            t::resolve(strip,pool,layer);
            need(layer.entity.size()==P&&layer.rgba.size()==4*P&&layer.alpha_at.size()==4*P,"invalid planes");
            cost.overflow+=layer.overflows;
            if(opening){
                std::copy(layer.entity.begin(),layer.entity.end(),result.owners.begin()+P*f);
                continue;
            }
            for(size_t i=0;i<P;++i){
                std::array<uint16_t,8> raw;
                for(int c=0;c<4;++c){
                    raw[c]=std::bit_cast<uint16_t>(_Float16(layer.rgba[4*i+c]));
                    raw[4+c]=std::bit_cast<uint16_t>(_Float16(layer.alpha_at[4*i+c]));
                }
                fold[i].add(j,raw,bg,bill);
            }
        }
        std::cout<<"shapeWork arm="<<arm<<" frame="<<frame<<" opening="<<opening
                 <<" builds="<<poses<<" resolved_pixels="<<(cache&&opening?0:poses*P)<<" draws="<<cost.draws
                 <<" point_visits="<<cost.points<<" strokes="<<cost.strokes
                 <<" outline_point_visits="<<cost.strokePoints<<" segments="<<cost.segments
                 <<" commands="<<cost.commands<<" overflows="<<cost.overflow
                 <<" snapshot="<<result.snapshots[batch].hex()<<'\n';
        if(!opening){
            for(size_t i=0;i<P;++i)result.codes[P*f+i]=fold[i].finish(bg,bill);
            std::cout<<"shapeFrame arm="<<arm<<" frame="<<frame<<" RGB="<<digest(result.codes,f)
                     <<" owners="<<digest(result.owners,f)<<std::endl;
        }
    }
    need(bill.pixels==2*P&&bill.steps==2*P*N,"incomplete shutter pair");
    bill.print(arm);
    if(cache)cache->report();
    return result;
}

Pair candidate(const ir::Container& package){
    pqshape::Cache cache;
    return renderPair(package,&cache);
}

long peak(){
    struct rusage ru{};
    need(!getrusage(RUSAGE_SELF,&ru),"process usage");
    return ru.ru_maxrss;
}
} // namespace

int main(int argc,char** argv)try{
    using namespace palladion;
    // Eight-left keys from the shared harness are provenance only.
    need(argc==8&&ir::self_check()&&std::stoi(argv[3])==first&&std::stoi(argv[4])==360&&
         std::stoi(argv[5])==60,"expected illustration 116 SDK harness with self-check");
    std::cout<<std::setprecision(15);
    std::string error;
    auto file=ir::read_file(argv[1],error);
    if(!file)throw std::runtime_error(error);
    ir::Diagnostics diag;
    const auto pkg=ir::parse_container(*file,ir::Verify::Full,diag);
    need(pkg&&pkg->built()&&pkg->package_hash.hex()==argv[2]&&
         pkg->package_hash.hex()=="9ae07be58cc0fe0d56a1facb8bf3d2e0bacda3b50f440431644984c40d0560bd",
         "wrong package");

    const auto sealed=candidate(*pkg);
    std::cout<<"shapeSealed frames=2 pair_B="<<2*P*(sizeof(pqhold::RGB)+sizeof(uint32_t))
             <<" before_audit_KiB="<<peak()<<std::endl;
    pqshape::cacheControls();
    pqshape::shapeControls();
    pqhold::lightControls();
    const auto dense=renderPair(*pkg,nullptr);
    need(dense.snapshots==sealed.snapshots&&dense.background==sealed.background,"SDK drift");
    checkStock(dense);
    need(dense.owners==sealed.owners,"stock opening selection drift");
    pqshape::scorePair(sealed.codes,dense.codes,sealed.owners,dense.owners,
                       pqhold::Backdrop(dense.background,N).codes());
    std::cout<<"PASS shape first=116 frames=2 sites="<<P<<" stock_hashes=4 audit_peak_KiB="<<peak()
             <<" diagnostic_only=1\n";
}catch(const std::exception& e){
    std::cerr<<"shape: "<<e.what()<<'\n';
    return 1;
}
