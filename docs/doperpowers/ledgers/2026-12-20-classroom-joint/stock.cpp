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
#include "../2026-12-20-classroom-ink/cut.h"
#include "../2026-12-20-classroom-ink/plane.h"
#include "../2026-12-20-classroom-ink/reference.h"
#include "../2026-12-20-classroom-ink/measure.h"
#include "../2026-12-20-classroom-ink/evaluate.h"
#include "../2026-12-20-classroom-ink/compare.h"

#include "link.h"
#include "sparse.h"
#include "rank.h"
#include <optional>
#include "multi.h"
#include "consume.h"
#include "checks.h"
#include "report.h"
#include "frame.h"

#include "stockref.h"
#include "stock.h"
#include "stockscore.h"

namespace room::recorded {
constexpr int bandHeight=96;
static_assert(Camera::width*bandHeight<=200000); // batch_detail::Queue limit
using Bands=array<vector<size_t>,(Camera::height+bandHeight-1)/bandHeight>;

// Request the full sampled pose once per alternative. The old dispatch
// still drives all scores; verify ordered geometric records *and* the
// resulting shader inputs/outputs while its actual 96-row bands are live.
struct RankPass {
    jn::Ranked engine;
    vector<int> lookup;
    vector<ink::Cut> ordered;
    long scans=0,requests=0,poses=0,peakCompact=0,checks=0,sitesChecked=0,proved=0;
    jn::Work audit;

    void prepare(jn::Arm k,const World& w,const Camera& c,const stock::Pair& pair,int f,int j){
        ++poses;
        vector<ink::Cut>().swap(ordered);
        vector<Pixel> keys;
        vector<md::Line> lines;
        lookup.clear();
        for(size_t i=0;i<pair.sites.size();++i){
            ++scans;
            auto d=pair.read(i,f,j);
            bool selected=d.screen.a<1&&(k==Move||d.cut);
            lookup.push_back(selected?int(keys.size()):-1);
            if(!selected)continue;
            keys.push_back(pair.sites[i]);lines.push_back(d.line);
        }
        peakCompact=std::max(peakCompact,long(lookup.capacity()*sizeof(int)+
            keys.capacity()*sizeof(Pixel)+lines.capacity()*sizeof(md::Line)));
        ordered=engine.solve(w,c,keys,lines);
        requests+=long(keys.size());
        check(keys.size()==ordered.size()&&keys.size()==engine.uniform.size(),"rank population");
    }

    void verify(jn::Arm k,size_t i,const jn::Discovery& old,const jn::Discovery::Map& map,
                size_t h,const World& w,const Camera& c,Pixel p,const jn::Input& d,
                const jn::Sample& sample){
        ++sitesChecked;
        int r=lookup.at(i);
        auto* expected=map.get(h);
        check(bool(expected)==(r>=0),"rank admission");
        if(!expected)return;
        bool single=engine.uniform[r];
        check(single==old.geometry.uniform.at(map.index[h])&&jn::sameCut(ordered[r],*expected),
              "rank ordered moment or uniform disagreement");
        ++checks;proved+=single;
        jn::Sample replay;
        // As in the paid stock arm, use every certified edge regardless
        // of the proof. This second shade is verification only.
        jn::consume(k,w,c,p,d,&ordered[r],false,audit,replay);
        auto bits=[](double x){return std::bit_cast<std::uint64_t>(x);};
        auto equal=[&](V a,V b){
            return bits(a.x)==bits(b.x)&&bits(a.y)==bits(b.y)&&bits(a.z)==bits(b.z);
        };
        auto& a=sample.v[k];auto& b=replay.v[k];
        check(equal(a.base,b.base)&&equal(a.edit,b.edit)&&bits(a.target)==bits(b.target)&&
              bits(a.gain)==bits(b.gain)&&bits(a.alpha)==bits(b.alpha)&&
              bits(sample.transmission[k])==bits(replay.transmission[k]),"rank light mismatch");
    }

    void print(jn::Arm k,const jn::Discovery& old)const{
        check(poses==16&&sitesChecked==scans&&scans==old.scans&&requests==old.requests&&
              checks==requests&&proved==engine.bill.work.proof&&
              engine.bill.work.owners==old.geometry.work.owners&&
              audit.rays.rays==0&&audit.weighted+audit.whole==checks,"rank control accounting");
        cout<<"stockRank "<<jn::names[k]<<" poses="<<poses<<" scans="<<scans
            <<" requests="<<requests<<" peakCompactBytes="<<peakCompact<<'\n';
        engine.print();
        cout<<"rankAuditOnly "<<jn::names[k]<<" sites="<<sitesChecked<<" bitwise="<<checks
            <<" uniform="<<proved<<" mixedOrUncertain="<<checks-proved
            <<" controlShades="<<audit.light.calls<<" inputs="<<audit.inputs<<'\n';
    }
};
struct RankComparison {RankPass patch,move;};


struct Bill {
    picks::Bill picks;
    jn::StockRef ref;
    jn::Discovery sparse,baseline,fused;
    array<jn::Work,jn::Count> work{};
    array<jn::Support,jn::Count> support{};
    ink::RunBill offline;
    long bands=0,certified=0,opaque=0,saturated=0,clear=0,partialUnknown=0;
    long mixed=0,unseen=0,equalIDs=0,slivers=0,checks=0;
    long transitions=0,certChanges=0,sameKeyChange=0,sameKeyOwner=0,returns=0;
    double areaGap=0,exportZGap=0,transmissionGap=0,packedGap=0,batchGap=0;

    void print(long sites)const{
        long steps=16*sites,visible=certified-saturated;
        check(picks.matched==8*sites&&ref.sites==steps&&ref.geometry.poses==16&&
              ref.cuts==certified&&ref.wholeChecks==2*(steps-opaque)+visible&&
              ref.sideChecks==4*visible&&checks==visible,"stock checks incomplete");
        check(work[Point].runs.points==steps-opaque&&work[Point].runs.sliver==slivers&&
              work[Area].whole==steps-opaque&&work[Patch].weighted==visible&&
              work[Move].weighted==visible&&transitions==offline.runs-2*sites,"routing or run drift");
        cout<<"stockCensus sites="<<sites<<" steps="<<steps<<" bands="<<bands
            <<" certified="<<certified<<" opaque="<<opaque<<" saturated="<<saturated
            <<" roundedClear="<<clear<<" visibleCuts="<<visible<<" mixed="<<mixed
            <<" equalIDsMixed="<<equalIDs<<" unseen="<<unseen<<" unknownPartial="<<partialUnknown
            <<" slivers="<<slivers<<" canonicalChecks="<<checks<<'\n';
        cout<<"stockAudit areaGap="<<areaGap<<" exportZGap="<<exportZGap
            <<" transmittedGap="<<transmissionGap<<" packedGap="<<packedGap
            <<" batchGap="<<batchGap<<" boundaries="<<transitions<<" returns="<<returns
            <<" certChanges="<<certChanges<<" sameKeySwitch="<<sameKeyChange
            <<" sameKeyOwnerChange="<<sameKeyOwner<<'\n';
        picks.print();ref.print();
        auto geometry=[&](jn::Arm k,const jn::Discovery& d,long n){
            check(d.poses==bands&&d.scans==steps&&d.requests==n&&
                  d.geometry.query.geometry.pixels==n,"stock geometry bill");
            cout<<"stockDiscovery "<<jn::names[k]<<" scans="<<d.scans<<" requests="<<n
                <<" peakCompactBytes="<<d.peakBytes<<'\n';
            d.geometry.print();
        };
        geometry(Patch,sparse,visible);
        geometry(Area,baseline,steps-opaque);
        geometry(Move,fused,steps-opaque);
        for(auto k:paid){
            check(work[k].skips==opaque,"unexpected shade omission");
            work[k].print(k,steps);
            auto& s=support[k];
            cout<<"stockSupport "<<jn::names[k]<<" leak="<<s.leak<<" miss="<<s.miss
                <<" targetGap="<<s.targetGap<<" alphaGap="<<s.alphaGap<<'\n';
        }
        for(auto k:arms){
            auto& r=work[k].runs;
            check(r.steps==steps&&r.runs==offline.runs,"stock run partition");
            r.print(jn::names[k]);
        }
        offline.print("offline");
    }
};

struct Stream {
    Picture picture;
    array<ink::Runs,jn::Count> runs{};
    array<ink::State,8> keys{};
    array<Light,8> controls{};
    uint32_t owner=0;

    void add(int j,const jn::Input& d,uint32_t id,const jn::Sample& sample,Bill& bill){
        const auto& s=d.screen;
        unsigned bit=1u<<j;
        if(j){
            bool same=s==keys[j-1];
            bool switched=d.cut!=bool(picture.certified&(bit>>1));
            bill.transitions+=!same;bill.certChanges+=switched;
            bill.sameKeyOwner+=same&&id!=owner;
            if(same&&switched){++bill.sameKeyChange;picture.sameKeySwitch=true;}
            if(!same)for(int h=0;h<j-1;++h)if(s==keys[h]){++bill.returns;break;}
        }
        if(d.cut)picture.certified|=bit;
        if(d.cut&&s.a<1)picture.visible|=bit;
        if(!d.cut&&s.a>0&&s.a<1){picture.unknownPartial|=bit;++bill.partialUnknown;}
        if(s.a<1&&std::all_of(s.b.begin(),s.b.end(),[](double b){return b==1;})){
            picture.sliver|=bit;++bill.slivers;
        }
        bill.opaque+=s.a==1;
        bill.certified+=d.cut;
        bill.saturated+=d.cut&&s.a==1;
        bill.clear+=d.cut&&s.a==0;
        owner=id;keys[j]=s;controls[j]=sample.v[Reference];
        for(auto k:arms)runs[k].add(s,sample.v[k],bill.work[k].runs);
    }
    Picture finish(Bill& bill){
        for(auto k:arms)picture.display.v[k]=runs[k].finish(bill.work[k].runs);
        auto& high=picture.display.v[Reference];
        auto batch=ink::batch(keys,controls,bill.offline);
        bill.batchGap=std::max({bill.batchGap,peak(high.base-batch.base),peak(high.edit-batch.edit)});
        check(bill.batchGap<1e-8,"stock backwards run mismatch");
        high=batch;
        return picture;
    }
};

inline void streamControl(){
    // Eight different annotations on one packed state must not force
    // eight views, even if the classifications alternate.
    Stream stream;Bill b;
    for(int j=0;j<8;++j){
        jn::Input d{ink::state({0,0,0},1,.5,5),{-2,-1,1.5},1,j%2==0};
        jn::Sample s;
        Light x;x.alpha=1;x.base=x.edit=V{1,1,1}*(d.cut?2.:.1);
        for(auto k:arms)s.v[k]=x;
        stream.add(j,d,uint32_t(j),s,b);
    }
    auto p=stream.finish(b);
    check(p.certified==85&&p.sameKeySwitch&&b.sameKeyChange==7&&b.sameKeyOwner==7&&
          b.offline.runs==1&&b.work[Move].runs.views==1,"metadata split a packed run");
}

inline bool identical(const Light& a,const Light& b){
    return peak(a.base-b.base)==0&&peak(a.edit-b.edit)==0&&a.alpha==b.alpha&&
           a.target==b.target&&a.gain==b.gain;
}

inline void audit(Stream& stream,Bill& bill,int j,const jn::Input& d,double exportedArea,
                  const jn::StockTruth& ref,const ink::Cut* patch,const ink::Cut* area,
                  const ink::Cut* move,jn::Sample& sample){
    auto& a=bill.ref;
    bool visible=d.screen.a<1;
    check(bool(area)==visible&&bool(move)==visible&&bool(patch)==(visible&&d.cut)&&
          sample.patch==bool(patch),"invalid stock dispatch");
    sample.v[Reference]=ref.high;sample.v[Low]=ref.low;
    bill.areaGap=std::max(bill.areaGap,std::abs(exportedArea-ref.area));
    double z=d.cut?1-d.opacity*exportedArea:1;
    bill.exportZGap=std::max(bill.exportZGap,std::abs(z-ref.z));
    check(bill.areaGap<1e-8&&bill.exportZGap<1e-8,"independent export coverage mismatch");
    if(d.cut)bill.packedGap=std::max(bill.packedGap,std::abs(1-d.screen.a-ref.z));
    if(!visible)return;
    check(ref.z>0,"visible stock row lacks geometric transmission");
    a.compare(ref,*area,false);a.compare(ref,*move);
    auto bit=1u<<j;
    if(ref.high.target>md::eps)stream.picture.target|=bit;
    if(!patch){
        check(identical(sample.v[Point],sample.v[Patch])&&identical(sample.v[Area],sample.v[Move]),
              "uncertified input altered candidate");
        return;
    }
    ++bill.checks;
    a.compare(ref,*patch);
    check(jn::sameCut(*patch,*move)&&identical(sample.v[Patch],sample.v[Move]),
          "sparse and fused certified paths differ");
    for(auto k:{Patch,Move}){
        double gap=std::abs(sample.transmission[k]-ref.z);
        bill.transmissionGap=std::max(bill.transmissionGap,gap);
        check(gap<1e-8,"wrong measured stock transmission");
    }
    for(auto k:paid)bill.support[k].add(sample.v[k],ref.high);
    long positive=0;
    bool missing=false;
    auto& ids=sample.face;
    for(auto& [face,m]:ref.whole)if(m.mass>md::eps){
        ++positive;
        missing|=std::find(ids.begin(),ids.end(),face)==ids.end();
    }
    if(positive>1){
        ++bill.mixed;stream.picture.mixed|=bit;
        bill.equalIDs+=std::all_of(ids.begin(),ids.end(),[&](int v){return v==ids[0];});
        if(missing){++bill.unseen;stream.picture.unseen|=bit;}
    }
}

inline vector<Picture> frame(const World& w,const stock::Pair& pair,const md::Window& win,
                             const Bands& bands,int f,Bill& bill,std::optional<RankComparison>& rank){
    const auto n=win.sites.size();
    check(bill.picks.solve(w,Camera(59+f),win.sites).size()==n,"stock opening picks");
    vector<Stream> streams(n);
    for(int j=0;j<8;++j){
        auto node=timing::node(timing::Mid,j);
        Camera c(59+f+double(node.ticks)/timing::length);
        if(rank){
            rank->patch.prepare(Patch,w,c,pair,f,j);
            rank->move.prepare(Move,w,c,pair,f,j);
        }
        auto bins=win.project(w,c,bill.ref.geometry);
        for(const auto& band:bands)if(!band.empty()){
            ++bill.bands;
            vector<Pixel> sites;vector<jn::Input> rows;
            sites.reserve(band.size());rows.reserve(band.size());
            for(size_t i:band){
                sites.push_back(win.sites[i]);
                rows.push_back(pair.read(i,f,j));
            }
            size_t h=0;
            try{
                auto sparse=bill.sparse.solve(Patch,w,c,sites,rows);
                auto baseline=bill.baseline.solve(Area,w,c,sites,rows);
                auto fused=bill.fused.solve(Move,w,c,sites,rows);
                for(;h<sites.size();++h){
                    size_t i=band[h];
                    auto p=sites[h];auto& d=rows[h];
                    auto* patch=sparse.get(h);auto* area=baseline.get(h);auto* move=fused.get(h);
                    jn::Sample sample;
                    auto take=[&](jn::Arm k,const ink::Cut* cut){
                        // All certified visible rows, even proved single owners.
                        jn::consume(k,w,c,p,d,cut,false,bill.work[k],sample);
                    };
                    take(Point,nullptr);take(Patch,patch);take(Area,area);take(Move,move);
                    if(rank){
                        rank->patch.verify(Patch,i,bill.sparse,sparse,h,w,c,p,d,sample);
                        rank->move.verify(Move,i,bill.fused,fused,h,w,c,p,d,sample);
                    }
                    auto ref=bill.ref.solve(w,c,p,bins[i],d.line,d.opacity,d.cut);
                    audit(streams[i],bill,j,d,pair.area(i,f,j),ref,patch,area,move,sample);
                    streams[i].add(j,d,pair.owner(i,f,j),sample,bill);
                }
            }catch(const std::exception&){
                auto p=sites.at(h);
                std::cerr<<"stock context frame="<<pair.first+f<<" j="<<j<<" band="<<p.second/bandHeight
                         <<" siteOrBandStart="<<p.first<<","<<p.second<<'\n';
                throw;
            }
        }
    }
    vector<Picture> result;result.reserve(n);
    for(auto& stream:streams)result.push_back(stream.finish(bill));
    return result;
}

inline void run(const World& w,const stock::Pair& pair,bool checkRank){
    md::Window win{Set(pair.sites.begin(),pair.sites.end())};
    check(win.sites==pair.sites,"stock sites must be unique x,y ordered");
    Bands bands;
    for(size_t i=0;i<win.sites.size();++i)bands[win.sites[i].second/bandHeight].push_back(i);
    cout<<"stockPair screen="<<pair.first<<","<<pair.first+1<<" classroom=59,60"
        <<" sites="<<win.sites.size()<<" width="<<win.stride<<" height="<<win.bottom-win.top
        <<" bandHeight="<<bandHeight<<" streamBytes="<<sizeof(ink::Runs)
        <<" decodedRowBytes="<<sizeof(jn::Input)<<std::endl;
    Bill bill;
    std::optional<RankComparison> rank;
    if(checkRank)rank.emplace();
    auto a=frame(w,pair,win,bands,0,bill,rank);
    auto b=frame(w,pair,win,bands,1,bill,rank);
    bill.print(long(win.sites.size()));
    compare(win.sites,a,b);
    if(rank){
        rank->patch.print(Patch,bill.sparse);
        rank->move.print(Move,bill.fused);
        cout<<"PASS rank first="<<pair.first<<" strategies=patch,move steps=16\n";
    }
}
} // namespace room::recorded

int main(int argc,char** argv)try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    bool rank=argc==3&&std::string(argv[2])=="--rank";
    room::check(argc==2||rank,"expected stock pair file [--rank]");
    if(rank)room::joint::rankControls();
    room::motion_detail::controls(room::motion_detail::fixture);
    room::picks::controls();
    room::ink::controls();
    room::joint::sparseControls();
    room::joint::rampControl();
    room::joint::stockRefControls();
    room::recorded::scoreControl();
    room::recorded::streamControl();
    const room::stock::Pair pair(argv[1]);
    const room::World w(std::cin);
    room::recorded::run(w,pair,rank);
    std::cout<<"PASS stock first="<<pair.first<<" sites="<<pair.sites.size()<<" steps=16\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL classroom stock: "<<e.what()<<'\n';
    return 1;
}
