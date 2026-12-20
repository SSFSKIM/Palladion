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
#include "multi.h"
#include "consume.h"
#include "checks.h"
#include "report.h"
#include "frame.h"

#include "stockref.h"
#include "stock.h"
#include "film.h"
#include "fieldref.h"
#include "fieldscore.h"

namespace room::fields {
constexpr int bandHeight=96;
static_assert(Camera::width*bandHeight<=200000);
using Bands=array<vector<size_t>,(Camera::height+bandHeight-1)/bandHeight>;

struct Population {
    long n=0,certified=0,partial=0,opaque=0,clear=0,known=0,mixed=0,unseen=0;
    long zero=0,unknown=0,scored=0;
    long previousPartial=0,previousMixed=0,neverMixed=0;
    double wholeWeightGap=0,reducedWeightGap=0,packedGap=0;
    void print(const char* name)const{
        cout<<"fieldClass "<<name<<" n="<<n<<" certified="<<certified
            <<" uncertifiedPartial="<<partial<<" previousPartial="<<previousPartial
            <<" neverPartial="<<partial-previousPartial<<" previousPartialMixed="<<previousMixed
            <<" neverPartialMixed="<<neverMixed<<" opaque="<<opaque<<" clear="<<clear
            <<" known="<<known<<" zeroConflict="<<zero<<" unknownVisible="<<unknown
            <<" comparableSteps="<<scored<<" mixed="<<mixed<<" unseen="<<unseen
            <<" peakWholeWeight="<<wholeWeightGap<<" peakReducedWeight="<<reducedWeightGap
            <<" peakPackedGap="<<packedGap<<'\n';
    }
};
struct Bill {
    picks::Bill ids;
    jn::FieldRef ref;
    LightBill centers;
    jn::Discovery whole,lines;
    jn::Work points,area,move;
    array<Population,5> classes{};
    array<ink::RunBill,Count> transfer{};
    ink::RunBill offline;
    long bands=0,valid=0,legacy=0,changes=0,sameStateSwitch=0,sameStateOwner=0;
    double peakZ=0,batchGap=0;
    void print(long n)const{
        constexpr const char* kinds[]{"zero","uniform","line","complex","uncertain"};
        long all=0,opaque=0,zero=0,unknown=0,certified=0;
        for(size_t k=0;k<classes.size();++k){
            auto& r=classes[k];r.print(kinds[k]);
            all+=r.n;opaque+=r.opaque;zero+=r.zero;unknown+=r.unknown;certified+=r.certified;
        }
        long steps=16*n,expected=steps-opaque;
        auto& line=classes[size_t(Kind::Line)];
        auto& uniform=classes[size_t(Kind::Uniform)];
        check(all==steps&&ids.matched==8*n&&ref.geometry.poses==16&&ref.sites==steps&&
              ref.wholeChecks==2*expected&&ref.reducedChecks==line.n-line.opaque+uniform.n-uniform.opaque&&
              points.runs.points==expected&&area.whole==expected&&
              move.weighted==line.n-line.opaque&&move.whole+move.weighted==expected,
              "field population or dispatch");
        cout<<"fieldSummary sites="<<n<<" previouslySelected="<<legacy<<" never="<<n-legacy
            <<" steps="<<steps<<" certified="<<certified<<" opaque="<<opaque
            <<" zeroConflict="<<zero<<" unknownVisible="<<unknown<<" validFrames="<<valid
            <<" invalidFrames="<<2*n-valid<<" bands="<<bands<<" peakNormalizedZGap="<<peakZ
            <<" transitions="<<changes<<" sameKeyKindChange="<<sameStateSwitch
            <<" sameKeyOwnerChange="<<sameStateOwner<<" batchGap="<<batchGap<<'\n';
        ids.print();ref.print();centers.print("fullCenterAudit");
        auto printGeometry=[&](const char* name,const jn::Discovery& d){
            check(d.poses==bands&&d.scans==steps&&d.requests==expected&&
                  d.geometry.query.geometry.pixels==expected,"field discovery bill");
            cout<<"fieldDiscovery "<<name<<" scans="<<d.scans<<" requests="<<d.requests
                <<" peakCompactBytes="<<d.peakBytes<<'\n';
            d.geometry.print();
        };
        printGeometry("whole",whole);printGeometry("reduced",lines);
        // Candidate work is charged even on a site later censored
        // for a missing or undefined reference. Views are separate.
        auto paid=[&](const char* name,const jn::Work& w){
            check(w.skips==opaque&&w.runs.points+w.whole+w.weighted==expected&&
                  w.rays.rays==4*w.runs.points,"field work bill");
            cout<<"fieldPaid "<<name<<" pointSteps="<<w.runs.points<<" fallback="<<w.runs.fallback
                <<" wholeSteps="<<w.whole<<" weightedSteps="<<w.weighted<<" parts="<<w.inputs
                <<" rays="<<w.rays.rays<<" boxes="<<w.rays.boxes<<" tests="<<w.rays.tests<<'\n';
            w.light.print(name);
        };
        paid("point4",points);paid("whole",area);paid("reduced",move);
        for(int k=0;k<Count;++k){
            auto& r=transfer[k];
            check(r.pixels==valid&&r.runs==offline.runs,"field maximal runs");
            r.print(names[k]);
        }
        offline.print("offline");
    }
};

// Positive T, integrated on the reference partition. This diagnostic
// is never available to a candidate. It isolates the error remaining
// if every owner could supply its exact transmitted first moment.
inline Light fullCenter(const World& w,const Camera& c,Pixel p,const jn::FieldTruth& ref,LightBill& bill){
    Light v;
    for(auto& [face,m]:ref.weighted){
        check(m.mass>0,"nonpositive field moment");
        md::P pos{m.first.x/m.mass,m.first.y/m.mass};
        v.add(radiance(w,c,face,md::rayAt(c,p,pos),bill),m.mass/ref.z);
    }
    return v;
}

struct Exposure {
    Flags flags;
    array<ink::State,8> keys{};
    array<array<Light,8>,Count> light{};
    Kind last=Kind::Uncertain;
    uint32_t owner=0;
    void add(int j,const pqfilm::Step& step,const ink::State& s,const jn::Sample& sample,
             const jn::FieldTruth& ref,const Light& center,Bill& bill){
        auto k=step.kind;
        auto& r=bill.classes.at(size_t(k));
        ++r.n;r.certified+=step.certified;r.known+=ref.known;
        r.partial+=!step.certified&&s.a>0&&s.a<1;
        r.clear+=s.a==0;r.opaque+=s.a==1;
        if(j){
            bool same=keys[j-1]==s;
            bill.changes+=!same;
            bill.sameStateSwitch+=same&&k!=last;
            bill.sameStateOwner+=same&&step.owner!=owner;
        }
        keys[j]=s;last=k;owner=step.owner;
        long owners=0;
        bool missing=false;
        if(s.a<1&&ref.valid){
            auto& ids=sample.face;
            for(auto& [face,m]:ref.whole)if(m.mass>md::eps){
                ++owners;
                missing|=std::find(ids.begin(),ids.end(),face)==ids.end();
            }
        }
        flags.note(j,k,step.certified,s.a,ref.known,ref.valid,owners>1);
        if(ref.known)r.packedGap=std::max(r.packedGap,std::abs(ref.z-(1-s.a)));
        if(s.a==1)return; // still a key and a pose; Light is ignored
        if(!ref.known){++r.unknown;return;}
        if(!ref.valid){++r.zero;return;}
        ++r.scored;r.mixed+=owners>1;r.unseen+=owners>1&&missing;
        r.wholeWeightGap=std::max(r.wholeWeightGap,std::abs(sample.v[jn::Area].alpha-ref.high.alpha));
        r.reducedWeightGap=std::max(r.reducedWeightGap,std::abs(sample.v[jn::Move].alpha-ref.high.alpha));
        light[Points][j]=sample.v[jn::Point];
        light[Whole][j]=sample.v[jn::Area];
        light[Reduced][j]=sample.v[jn::Move];
        light[OldHigh][j]=step.certified?ref.high:ref.independent;
        light[ReducedHigh][j]=k==Kind::Line?ref.high:ref.independent;
        light[FullCenter][j]=center;
        light[Low][j]=ref.low;
        light[High][j]=ref.high;
    }
    Picture finish(Bill& bill)const{
        Picture out;out.flags=flags;
        if(!flags.valid())return out; // never resolve a fabricated backdrop
        ++bill.valid;
        for(int k=0;k<Count;++k){
            ink::Runs runs;
            for(int j=0;j<8;++j)runs.add(keys[j],light[k][j],bill.transfer[k]);
            out.v[k]=runs.finish(bill.transfer[k]);
        }
        auto offline=ink::batch(keys,light[High],bill.offline);
        auto& online=out.v[High];
        bill.batchGap=std::max({bill.batchGap,peak(offline.base-online.base),peak(offline.edit-online.edit)});
        check(bill.batchGap<1e-8,"field backwards reduction mismatch");
        online=offline;
        return out;
    }
};

inline void exposureControl(){
    Bill bill;
    Exposure a,b;
    pqfilm::Step step;
    step.kind=Kind::Uniform;
    jn::Sample sample;
    jn::FieldTruth truth;
    truth.known=truth.valid=true;truth.z=1;
    truth.high.alpha=truth.independent.alpha=1;
    truth.high.base=truth.independent.base={1,1,1};
    for(int i=0;i<8;++i){
        step.kind=i%2?Kind::Line:Kind::Complex;
        step.owner=i;
        a.add(i,step,{},sample,truth,{},bill);
    }
    auto p=a.finish(bill);
    check(p.flags.valid()&&bill.transfer[High].runs==1&&bill.sameStateSwitch==7&&
          bill.sameStateOwner==7&&peak(p.v[High].base-p.v[ReducedHigh].base)==0,
          "field annotation split a run");
    truth.valid=false;truth.z=0;
    step.kind=Kind::Zero;
    b.add(0,step,{},sample,truth,{},bill);
    auto q=b.finish(bill);
    check(!q.flags.valid()&&bill.valid==1&&bill.transfer[High].steps==8,
          "resolved a nonopaque zero-transmission frame");
}

inline void checkRecord(const pqfilm::Step& s,const jn::Input& d){
    auto read=[&](int i){return double(std::bit_cast<_Float16>(s.raw[i]));};
    ink::State expected{{read(0),read(1),read(2)},read(3),{read(4),read(5),read(6),read(7)}};
    check(expected==d.screen&&d.cut==(s.kind==Kind::Line),"field record decode");
    if(d.cut)check(d.line.x==s.x&&d.line.y==s.y&&d.line.b==s.b&&d.opacity==s.opacity,
                   "reduced edge changed");
    else check(d.line.x==0&&d.line.y==0&&d.line.b<0,"unexpected fallback geometry");
}

// No reference cells, export scale, certificate flag, 3D labels or
// independently measured masses are visible to these estimators.
inline jn::Sample evaluate(const World& w,const Camera& c,Pixel p,const jn::Input& d,
                           const ink::Cut* whole,const ink::Cut* lines,Bill& b){
    jn::Sample sample;
    jn::consume(jn::Point,w,c,p,d,nullptr,false,b.points,sample);
    jn::consume(jn::Area,w,c,p,d,whole,false,b.area,sample);
    jn::consume(jn::Move,w,c,p,d,lines,false,b.move,sample);
    return sample;
}

inline vector<Picture> frame(const World& w,const film::Pair& pair,const md::Window& win,
                             const Bands& bands,int f,Bill& b){
    auto n=win.sites.size();
    check(b.ids.solve(w,Camera(59+f),win.sites).size()==n,"field opening picks");
    vector<Exposure> active(n);
    for(int j=0;j<8;++j){
        auto node=timing::node(timing::Mid,j);
        Camera c(59+f+double(node.ticks)/timing::length);
        auto bins=win.project(w,c,b.ref.geometry);
        for(auto& band:bands)if(!band.empty()){
            ++b.bands;
            vector<Pixel> sites;vector<jn::Input> rows;
            sites.reserve(band.size());rows.reserve(band.size());
            for(size_t i:band){
                sites.push_back(win.sites[i]);
                rows.push_back(pair.read(i,f,j));
            }
            size_t h=0;
            try{
                auto base=b.whole.solve(jn::Area,w,c,sites,rows);
                auto fused=b.lines.solve(jn::Move,w,c,sites,rows);
                for(;h<sites.size();++h){
                    auto i=band[h];auto p=sites[h];
                    const auto& d=rows[h];
                    auto* whole=base.get(h);auto* lines=fused.get(h);
                    auto sample=evaluate(w,c,p,d,whole,lines,b);
                    const auto& s=pair.step(i,f,j);
                    checkRecord(s,d);
                    auto truth=b.ref.solve(w,c,p,bins[i],s);
                    bool visible=d.screen.a<1;
                    check(bool(whole)==visible&&bool(lines)==visible,"field compaction");
                    Light center;
                    if(visible){
                        b.ref.compare(truth,*whole,s.scale,0,false);
                        bool reduce=d.cut||s.kind==Kind::Uniform;
                        b.ref.compare(truth,*lines,s.scale,d.opacity,reduce);
                        if(reduce){
                            check(truth.valid&&truth.scale>0&&s.scale>0&&
                                  std::abs(truth.scale-s.scale)<=1e-10*truth.scale,
                                  "field scale or positive transmission lost");
                            double z=d.cut?sample.transmission[jn::Move]:1;
                            double gap=std::abs(z-truth.z/s.scale);
                            b.peakZ=std::max(b.peakZ,gap);
                            check(gap<1e-8,"normalized field area mismatch");
                        }
                        if(truth.valid)center=fullCenter(w,c,p,truth,b.centers);
                    }
                    active[i].add(j,s,d.screen,sample,truth,center,b);
                }
            }catch(const std::exception&){
                auto p=sites.at(h);const auto& s=pair.step(band[h],f,j);
                std::cerr<<"field context frame="<<pair.first+f<<" pose="<<j
                         <<" band="<<p.second/bandHeight<<" siteOrBandStart="<<p.first<<","<<p.second
                         <<" kind="<<int(s.kind)<<" cells="<<s.cells.size()<<'\n';
                throw;
            }
        }
    }
    vector<Picture> result;
    result.reserve(n);
    for(auto& x:active)result.push_back(x.finish(b));
    return result;
}

inline void run(const World& w,const film::Pair& pair){
    md::Window win{Set(pair.sites.begin(),pair.sites.end())};
    check(win.sites==pair.sites,"expected unique sorted field sites");
    Bands bands;
    for(size_t i=0;i<win.sites.size();++i)bands[win.sites[i].second/bandHeight].push_back(i);
    cout<<"fieldPair screen="<<pair.first<<","<<pair.first+1<<" classroom=59,60"
        <<" retained="<<win.sites.size()<<" bandHeight="<<bandHeight
        <<" auditBundleBytes="<<sizeof(Exposure)<<" runBytes="<<sizeof(ink::Runs)<<std::endl;
    Bill b;
    auto a=frame(w,pair,win,bands,0,b);
    auto z=frame(w,pair,win,bands,1,b);
    // Classification only after both frames. Recover the previous
    // stock-pair cohort without using its selection for dispatch.
    for(size_t i=0;i<a.size();++i){
        bool previous=a[i].flags.old||z[i].flags.old;
        b.legacy+=previous;
        for(int f=0;f<2;++f){
            auto& flags=f?z[i].flags:a[i].flags;
            for(int j=0;j<8;++j)if(flags.partial&(1u<<j)){
                auto& r=b.classes.at(size_t(pair.step(i,f,j).kind));
                r.previousPartial+=previous;
                if(flags.mixed&(1u<<j))++(previous?r.previousMixed:r.neverMixed);
            }
        }
    }
    b.print(long(a.size()));
    compare(win.sites,a,z);
}
} // namespace room::fields

int main(int argc,char** argv)try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::check(argc==2,"expected one transmission pair file");
    room::motion_detail::controls(room::motion_detail::fixture);
    room::picks::controls();
    room::ink::controls();
    room::joint::sparseControls();
    room::joint::rampControl();
    room::joint::fieldRefControls();
    room::fields::scoreControls();
    room::fields::exposureControl();
    const room::film::Pair pair(argv[1]);
    const room::World w(std::cin);
    room::fields::run(w,pair);
    std::cout<<"PASS field first="<<pair.first<<" sites="<<pair.sites.size()<<" steps=16\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL classroom field: "<<e.what()<<'\n';
    return 1;
}
