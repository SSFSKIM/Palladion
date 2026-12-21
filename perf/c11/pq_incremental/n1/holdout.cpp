// Private, full-frame Screen clock holdout. One SDK pair per invocation.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <sys/resource.h>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/ir/self_check.h"
#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "holdout_light.h"
#include "holdout_open.h"
#include "holdout_score.h"

namespace palladion::eval {
void holdout_routes(const SceneEvaluator&,int,std::span<const std::int64_t>);
std::vector<std::uint8_t> holdout_slice(const SceneEvaluator&,int,std::span<const std::int64_t>,bool);
}

namespace {
using namespace palladion;
namespace t=render::tier0;
namespace opening=pq::holdout;
using Tick=std::int64_t;
using RGB=pqhold::RGB;
using Raw=std::array<uint16_t,8>;
using Background=std::array<float,3>;
using Pair=std::vector<RGB>;
using Clock=std::span<const Tick>;
constexpr int W=1920,H=1080;
constexpr size_t P=W*H;
void need(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}

struct Arm {const char* name; int n; bool mid;};
constexpr Arm reference{"64mid",64,true};
constexpr Arm candidates[]={{"16mid",16,true},{"8mid",8,true},{"8left",8,false}};
constexpr Arm selection{"opening",1,false};

// The SDK is the source of absolute times, including the actual
// frame interval. Request twice as many timestamps only, never twice
// as many evaluated scenes, for a midpoint arm.
std::vector<Tick> select(Clock grid,Arm arm){
    need(grid.size()==size_t(arm.n*(arm.mid?2:1)),"wrong timestamp count");
    std::vector<Tick> out(arm.n);
    for(int j=0;j<arm.n;++j)out[j]=grid[arm.mid?2*j+1:j];
    return out;
}
std::vector<Tick> times(const eval::SceneEvaluator& e,int frame,Arm arm){
    const auto start=e.grid().frame_start(frame);
    const auto span=e.grid().frame_start(frame+1)-start;
    need(span>0&&span%(2*arm.n)==0,"non-integral midpoint grid");
    auto out=select(e.step_times(frame,arm.mid?2*arm.n:arm.n),arm);
    for(int j=0;j<arm.n;++j)
        need(out[j]==start+(2*j+int(arm.mid))*(span/(2*arm.n)),"wrong absolute sample");
    return out;
}
int multiplicity(size_t stored,int logical){
    need(stored==1||stored==size_t(logical),"unexpected overlay extent");
    return stored==1?logical:1;
}

// The phase check uses independent integer offsets, including the
// midpoint at the start of a *later* realization group. Held weights
// count logical ticks, not the number of stored overlay steps.
void controls(){
    constexpr Tick start=2352000000LL,span=11760000;
    for(auto arm:{reference,candidates[0],candidates[1],candidates[2]}){
        std::vector<Tick> grid;
        for(int i=0;i<arm.n*(arm.mid?2:1);++i)
            grid.push_back(start+span*i/(arm.n*(arm.mid?2:1)));
        const auto ticks=select(grid,arm);
        for(int j=0;j<arm.n;++j)
            need(ticks.at(j)==start+span*j/arm.n+(arm.mid?span/(2*arm.n):0),
                 "shutter phase changed");
    }
    need(multiplicity(1,16)==16&&multiplicity(8,8)==1,"lost held weights");
    bool rejected=false;
    try{(void)multiplicity(2,16);}catch(const std::runtime_error&){rejected=true;}
    need(rejected,"ambiguous collapse accepted");
    std::cout<<"holdDriverControls absolute=1 phases=4 repeated=1 invalid_collapse=1\n";
    pqhold::lightControls();
    pqhold::scoreControls();
    opening::openingControls();
}

template<class T>size_t bytes(const std::vector<T>& v){return v.capacity()*sizeof(T);}

struct Work {
    size_t batches=0,snapshot=0,peakSnapshot=0,fetch=0,draws=0,points=0,expanded=0;
    size_t logical=0,builds=0,resolved=0,segments=0,commands=0,overflows=0,stripPeak=0;
    void strip(const t::StripBuffer& s){
        ++builds;
        segments+=s.stats.segments;
        commands+=s.commands.size()/2;
        stripPeak=std::max(stripPeak,bytes(s.tiles)+bytes(s.commands)+bytes(s.data)+
            bytes(s.paints)+bytes(s.positions)+bytes(s.simple)+bytes(s.complex));
    }
    void report(Arm arm)const{
        need(logical==size_t(2*arm.n)&&builds<=logical&&resolved==(arm.n==1?0:builds),
             "incomplete stock work");
        std::cout<<"holdWork arm="<<arm.name<<" poses="<<logical<<" batches="<<batches
                 <<" checked="<<batches<<" snapshot_B="<<snapshot<<" peak_snapshot_B="<<peakSnapshot
                 <<" fetched_B="<<fetch<<" draws="<<draws<<" points="<<points
                 <<" expanded_B="<<expanded<<" strip_builds="<<builds<<" resolved="<<resolved
                 <<" repeated_poses="<<logical-builds<<" resolved_pixels="<<resolved*P
                 <<" segments="<<segments<<" commands="<<commands<<" overflows="<<overflows
                 <<" peak_strip_B="<<stripPeak<<std::endl;
    }
};

// Identity for this experiment, not a production render key. Ordinary
// frame keys omit owner words and the absolute sample times. Include
// both as well as the physical group boundaries and shutter role.
struct Evidence {
    std::vector<uint8_t> key;
    void put(uint64_t u){for(int j=0;j<8;++j)key.push_back(uint8_t(u>>(8*j)));}
    void append(const ir::Hash& h){key.insert(key.end(),h.bytes.begin(),h.bytes.end());}
    Evidence(const ir::Hash& package,Arm arm,Clock ticks){
        append(package);put(W);put(H);put(arm.n);put(arm.mid);
        for(auto tick:ticks)put(uint64_t(tick));
    }
    void group(const schema::FrameSnapshot& s,int n){
        put(n);append(ir::frame_key(s));put(s.overlay()->steps()->size());
        for(auto step:*s.overlay()->steps()){
            const auto* draws=step->draws();
            put(draws?draws->size():0);
            if(draws)for(auto d:*draws)put(d->entity());
        }
    }
};

struct Trial {
    const eval::SceneEvaluator& e;
    const ir::Hash& package;
    int first;
    std::array<std::string,2> sdkKeys;
    t::ThreadPool pool{1};
    t::StripBuilder builder{pool};
    t::StripBuffer stock;
    t::Overlay layer;
    std::array<opening::Opening,2> openings;
    std::vector<pqhold::Fold> folds;
    std::vector<uint8_t> varied;
    bool bound=false;
    ir::Hash view{},tier{};
    Background background{};

    Trial(const eval::SceneEvaluator& evaluator,const ir::Hash& hash,int frame,
          const char* left0,const char* left1)
        :e(evaluator),package(hash),first(frame),sdkKeys{left0,left1}{}

    void bind(const schema::FrameSnapshot& s){
        auto any=[](auto v){return v&&v->size();};
        need(!any(s.tier1()->draws())&&!any(s.tier1()->cards()),"Tier 1 is outside Screen holdout");
        const auto v=ir::canonical_hash(*s.view()),t1=ir::canonical_hash(*s.tier1());
        const auto& bg=*s.view()->background();
        Background values{bg.x(),bg.y(),bg.z()};
        if(!bound){
            view=v;tier=t1;background=values;bound=true;
            std::cout<<"holdBackdrop srgb="<<bg.x()<<','<<bg.y()<<','<<bg.z()
                     <<" view="<<view.hex()<<" tier="<<tier.hex()<<'\n';
        }
        need(view==v&&tier==t1&&background==values,"view, background or Tier 1 varied");
    }

    void resolve(int f,Arm arm,int j,int n,Tick tick,const pqhold::Backdrop& bg,
                 pqhold::LightBill& bill,Work& work){
        t::resolve(stock,pool,layer);
        need(layer.width==W&&layer.height==H&&layer.rgba.size()==4*P&&
             layer.alpha_at.size()==4*P&&layer.entity.size()==P,"wrong stock planes");
        ++work.resolved;work.overflows+=layer.overflows;
        if(arm.n==8&&j==0){
            if(arm.mid)openings[f].proxy(tick,layer);
            else openings[f].verify(tick,layer);
        }
        for(size_t i=0;i<P;++i){
            Raw raw;
            for(unsigned c=0;c<4;++c){
                raw[c]=std::bit_cast<uint16_t>(_Float16(layer.rgba[4*i+c]));
                raw[4+c]=std::bit_cast<uint16_t>(_Float16(layer.alpha_at[4*i+c]));
            }
            auto& flag=varied[P*f+i];
            if(!flag&&folds[i].changesLight(raw,bg))flag=1;
            folds[i].repeat(j,n,raw,bg,bill);
        }
    }

    void render(int f,Arm arm,Work& work,pqhold::LightBill& bill,Pair& output){
        const int frame=first+f;
        const auto ticks=times(e,frame,arm);
        if(arm.n==64)eval::holdout_routes(e,frame,ticks);
        Evidence trace(package,arm,ticks);
        const int batch=std::min(16,arm.n);
        for(int base=0;base<arm.n;base+=batch){
            const auto group=Clock(ticks).subspan(base,batch);
            auto data=eval::holdout_slice(e,frame,group,!arm.mid);
            const auto& s=*flatbuffers::GetRoot<schema::FrameSnapshot>(data.data());
            bind(s);
            trace.group(s,batch);
            if(arm.n==8&&!arm.mid)
                need(ir::frame_key(s).hex()==sdkKeys[f],"left key differs from pld-ir");
            ++work.batches;work.snapshot+=data.size();
            work.peakSnapshot=std::max(work.peakSnapshot,data.size());
            work.logical+=batch;
            const auto* steps=s.overlay()->steps();
            const int repeat=multiplicity(steps->size(),batch);
            t::OverlayLists lists;
            t::overlay_lists(s,W,H,[&](const schema::Hash256& h){
                ir::Hash id;
                std::memcpy(id.bytes.data(),h.bytes()->data(),32);
                auto value=e.resource(id).value();
                work.fetch+=value.size();
                return value;
            },t::kFlattenTolerance,lists);
            need(lists.steps.size()==steps->size(),"missing expanded steps");
            for(const auto& path:lists.paths){
                work.points+=path.points().size();
                work.expanded+=path.points().size()*sizeof(curve::Point)+path.verbs().size()*sizeof(curve::Verb);
            }
            int j=base;
            for(const auto& list:lists.steps){
                work.draws+=list.draws.size();
                work.expanded+=list.draws.size()*sizeof(t::Draw);
                builder.build(list,{},stock);
                need(stock.width==W&&stock.height==H&&stock.mode==t::Mode::Hybrid64&&
                     stock.wide_w==64&&!stock.stats.gap_violations,"invalid stock program");
                work.strip(stock);
                if(arm.n==1)openings[f].capture(ticks[j],stock);
                else resolve(f,arm,j,repeat,ticks[j],pqhold::Backdrop(background,arm.n),bill,work);
                j+=repeat;
            }
            need(j==base+batch,"missing holdout weights");
        }
        std::cout<<"holdFrame arm="<<arm.name<<" frame="<<frame<<" tick0="<<ticks.front()
                 <<" tickN="<<ticks.back()<<" key="<<ir::blake3(trace.key).hex()<<std::endl;
        if(arm.n>1){
            const pqhold::Backdrop bg(background,arm.n);
            for(size_t i=0;i<P;++i)output[P*f+i]=folds[i].finish(bg,bill);
        }
    }

    Pair pair(Arm arm){
        Pair result(arm.n==1?0:2*P);
        varied.assign(result.size(),0);
        pqhold::LightBill bill;
        stock=t::StripBuffer{}; // capacity high-water mark for this arm only
        Work work;
        for(int f=0;f<2;++f)render(f,arm,work,bill,result);
        work.report(arm);
        if(arm.n>1){
            need(bill.pixels==2*P&&bill.steps==2*P*arm.n,"incomplete pair");
            bill.print(arm.name);
        }
        return result;
    }

    // Inspection only, after scoring. Never change viewport or re-rasterize
    // a crop: show the same rounded endpoint pixels that the score uses.
    void inspect(const Pair& pair,const char* arm)const{
        auto root=std::getenv("PLD_HOLDOUT_CROPS");
        if(!root)return;
        const std::filesystem::path dir(root);
        need(dir.is_absolute()&&std::filesystem::is_directory(dir),"missing inspection directory");
        const auto [x0,y0]=[&]() -> std::pair<int,int>{
            switch(first){
            case 116:return {696,440};
            case 522:return {360,96};
            case 158:return {1504,432};
            default:throw std::runtime_error("no inspection window for this pair");
            }
        }();
        for(int f=0;f<2;++f){
            const auto dst=dir/(std::to_string(first+f)+"-"+arm+".ppm");
            need(!std::filesystem::exists(dst),"occupied crop");
            std::ofstream out(dst,std::ios::binary);
            out<<"P6\n256 144\n255\n";
            for(int y=y0;y<y0+144;++y)for(int x=x0;x<x0+256;++x){
                auto rgb=pqhold::score_detail::p6(pair[P*f+y*W+x]);
                out.write(reinterpret_cast<const char*>(rgb.data()),3);
            }
            out.close();
            need(bool(out),"cannot export crop");
        }
    }

    void run(){
        (void)pair(selection);
        folds.resize(P);
        const auto ref=pair(reference);
        const auto refVaried=varied;
        const auto bg=pqhold::Backdrop(background,reference.n).codes();
        for(auto arm:candidates){
            const auto test=pair(arm);
            need(pqhold::Backdrop(background,arm.n).codes()==bg,"background changes with sampling");
            for(int f=0;f<2;++f){
                size_t both=0,miss=0,extra=0;
                for(size_t i=P*f;i<P*(f+1);++i){
                    both+=refVaried[i]&&varied[i];
                    miss+=refVaried[i]&&!varied[i];
                    extra+=!refVaried[i]&&varied[i];
                }
                std::cout<<"holdWithin "<<arm.name<<" frame="<<first+f<<" refVaries="<<both+miss
                         <<" testVaries="<<both+extra<<" both="<<both<<" missed="<<miss
                         <<" extra="<<extra<<" flatBoth="<<P-both-miss-extra
                         <<" audit_B="<<bytes(refVaried)+bytes(varied)<<'\n';
            }
            pqhold::Score score;
            for(int y=0;y<H;++y)for(int x=0;x<W;++x){
                const size_t i=y*W+x;
                score.add(x,y,test[i],test[P+i],ref[i],ref[P+i],bg);
            }
            score.finish(arm.name);
            inspect(test,arm.name);
            std::cout<<"holdMemory arm="<<arm.name<<" pair_B="<<bytes(test)<<" reference_B="<<bytes(ref)
                     <<" folds_B="<<bytes(folds)<<" overlay_B="<<bytes(layer.rgba)+bytes(layer.alpha_at)+bytes(layer.entity)
                     <<std::endl;
        }
        inspect(ref,reference.name);
    }
};
} // namespace

int main(int argc,char** argv)try{
    using namespace palladion;
    need(argc==8,"expected PACKAGE HASH FIRST DURATION FPS LEFT0_KEY LEFT1_KEY");
    need(ir::self_check(),"holdout requires PALLADION_SELF_CHECK");
    std::cout<<std::setprecision(15);
    const int first=std::stoi(argv[3]),duration=std::stoi(argv[4]),fps=std::stoi(argv[5]);
    need(first>=0&&first<duration-1&&(fps==60||fps==30),"wrong schedule");
    controls();
    std::string error;
    auto file=ir::read_file(argv[1],error);
    if(!file)throw std::runtime_error(error);
    ir::Diagnostics diag;
    auto pkg=ir::parse_container(*file,ir::Verify::Full,diag);
    need(pkg&&pkg->built()&&pkg->package_hash.hex()==argv[2],"wrong package");
    auto e=eval::SceneEvaluator::create(*pkg,diag);
    need(e&&!diag.has_errors()&&e->duration()==duration&&e->grid().num()==fps*e->grid().den(),
         "unexpected timeline");
    for(int f=first;f<=first+2;++f)
        need(e->grid().frame_start(f)==Tick(f)*(eval::kFlicksPerSecond/fps),"wrong frame bounds");
    Trial trial(*e,pkg->package_hash,first,argv[6],argv[7]);
    trial.run();
    struct rusage ru{};
    need(!getrusage(RUSAGE_SELF,&ru),"missing process bill");
    std::cout<<"holdProcess peak_KiB="<<ru.ru_maxrss<<"\nPASS holdout first="<<first
             <<" frames=2 sites="<<P<<" reference=64mid comparisons=3\n";
}catch(const std::exception& e){
    std::cerr<<"holdout: "<<e.what()<<'\n';
    return 1;
}
