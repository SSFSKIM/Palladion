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

#include "interface.h"
#include "../../../../perf/c11/pq_incremental/n1/wire.h"
#include "integral.h"
#include "boundary-controls.h"
#include "polygons.h"
#include "boundaryscore.h"

namespace room::edge_trial {
// Only the producer sees arrangement cells. An inactive row has
// no packet; a hard positive row must never become an empty packet.
struct Packet {
    vector<jn::Input> rows;
    vector<bool> hard;
    vector<bd::Edges> edges;
    long peakBytes=0;
    Packet(const film::Pair& pair,int f,int j,bd::WireBill& bill){
        size_t n=pair.sites.size();
        rows.reserve(n);hard.reserve(n);edges.resize(n);
        for(size_t i=0;i<n;++i){
            auto& s=pair.step(i,f,j);
            auto d=pair.read(i,f,j);
            rows.push_back(d);
            bool complex=s.kind==Kind::Complex||s.kind==Kind::Uncertain;
            bool send=complex&&d.screen.a<1&&std::any_of(s.cells.begin(),s.cells.end(),
                                                       [](auto& cell){return cell.t>0;});
            hard.push_back(send);
            if(!send)continue;
            bd::Wire wire;wire.send(s);
            edges[i]=wire.read();bill.add(wire);
            check(!edges[i].empty(),"empty positive boundary");
            peakBytes+=long(edges[i].capacity()*sizeof(bd::Edge));
        }
        peakBytes+=long(edges.capacity()*sizeof(bd::Edges)+(hard.capacity()+7)/8);
    }
};

// Keep three independent shade bills. The guarded path avoids the
// signed integral only when a conservative single-owner proof holds.
// It still pays for the wire and the full polygon adapter.
struct Path {
    jn::Work shade;
    bd::Integrator integrator;
    long repairs=0,contributors=0;
    Light ordinary(const World& w,const Camera& c,Pixel p,const jn::Input& d,const ink::Cut& cut){
        jn::Sample s;
        jn::consume(jn::Move,w,c,p,d,&cut,false,shade,s);
        return s.v[jn::Move];
    }
    Light repair(const World& w,const Camera& c,Pixel p,const bd::Mass& mass){
        ++repairs;
        check(mass.z>0&&std::isfinite(mass.z)&&!mass.weighted.empty(),"lost transmitted owner");
        Light unit;
        double sum=0;
        for(auto& [face,m]:mass.weighted){
            check(std::isfinite(m.mass)&&m.mass>0,"invalid signed owner");
            md::P pos{m.first.x/m.mass,m.first.y/m.mass};
            check(pos.x>=-1e-8&&pos.x<=1+1e-8&&pos.y>=-1e-8&&pos.y<=1+1e-8,
                  "signed centroid outside pixel");
            double weight=m.mass/mass.z;
            unit.add(radiance(w,c,face,md::rayAt(c,p,pos),shade.light),weight);
            sum+=weight;++contributors;
        }
        check(std::abs(sum-1)<1e-9,"signed normalization lost sky or owner");
        return unit;
    }
    void print(Method k,long n,long opaque)const{
        check(shade.skips==opaque&&shade.whole+shade.weighted+shade.skips+repairs==n,
              "missing boundary shade");
        cout<<"boundaryPaid "<<names[k]<<" skipped="<<shade.skips<<" whole="<<shade.whole
            <<" line="<<shade.weighted<<" lineParts="<<shade.inputs<<" repairs="<<repairs
            <<" signedOwners="<<contributors<<'\n';
        shade.light.print(names[k]);
        if(k!=Reduced)integrator.print();
    }
};

struct Bill {
    picks::Bill picks;
    jn::FieldRef truth;
    jn::Discovery baseline;
    bd::Geometry geometry;
    bd::WireBill wire;
    Path reduced,guarded,all;
    jn::field_detail::Errors parts,normalized;
    array<ink::RunBill,Count> runs{};
    ink::RunBill offline;
    long hard=0,uniform=0,mixed=0,uncertain=0,clear=0,poses=0,checked=0;
    long opaque=0,visibleMissing=0,visibleZero=0,valid=0,decodedPeak=0;
    double peakBatch=0,peakZ=0;

    void print(long n)const{
        long steps=n*16;
        check(poses==16&&picks.matched==n*8&&truth.sites==steps&&checked==steps-opaque&&
              baseline.scans==steps&&baseline.requests==checked&&all.repairs==hard&&
              guarded.repairs==hard-uniform&&reduced.repairs==0,"boundary population");
        cout<<"boundaryCensus sites="<<n<<" records="<<steps<<" opaque="<<opaque
            <<" hard="<<hard<<" clearHard="<<clear<<" uncertainHard="<<uncertain
            <<" uniformProof="<<uniform<<" mixed="<<mixed<<" canonicalChecks="<<checked
            <<" zeroConflict="<<visibleZero<<" unknownVisible="<<visibleMissing
            <<" validFrames="<<valid<<" invalidFrames="<<2*n-valid<<'\n';
        cout<<"boundaryAudit partsL1="<<parts.area<<","<<parts.first
            <<" normalizedL1="<<normalized.area<<","<<normalized.first
            <<" relativeZ="<<peakZ<<" batchGap="<<peakBatch<<" peakDecodedBytes="<<decodedPeak<<'\n';
        wire.print();picks.print();truth.print();
        cout<<"boundaryDiscovery reduced bands="<<baseline.poses<<" scans="<<baseline.scans
            <<" peakCompactBytes="<<baseline.peakBytes<<'\n';
        baseline.geometry.print();
        cout<<"boundaryDiscovery adapter poses="<<poses<<'\n';
        geometry.print();
        reduced.print(Reduced,steps,opaque);guarded.print(Guarded,steps,opaque);all.print(All,steps,opaque);
        for(auto k:methods){
            check(runs[k].pixels==valid&&runs[k].runs==offline.runs,"boundary runs");
            runs[k].print(names[k]);
        }
        offline.print("offline");
    }
};

// The baseline and adapter use independent discovery. The packet and
// adapter are the sole geometric inputs to the two boundary estimators.
struct Samples {
    array<Light,Count> v{};
    bd::Mass mass{};
    bool guarded=false;
};
inline Samples shade(const World& w,const Camera& c,Pixel p,const jn::Input& d,
                     const bd::Edges& edges,const bd::Cell& cell,const ink::Cut* baseline,Bill& b){
    Samples s;
    // For an opaque row the ordinary path skips before reading a cut.
    s.v[Reduced]=b.reduced.ordinary(w,c,p,d,baseline?*baseline:cell.cut);
    if(edges.empty()){
        s.v[Guarded]=b.guarded.ordinary(w,c,p,d,cell.cut);
        s.v[All]=b.all.ordinary(w,c,p,d,cell.cut);
        return s;
    }
    check(!d.cut&&d.screen.a<1&&!cell.pieces.empty(),"bad boundary request");
    s.mass=b.all.integrator.solve(edges,cell.pieces);
    s.v[All]=b.all.repair(w,c,p,s.mass);
    if(cell.uniform)s.v[Guarded]=b.guarded.ordinary(w,c,p,d,cell.cut);
    else{
        s.guarded=true;
        auto m=b.guarded.integrator.solve(edges,cell.pieces);
        s.v[Guarded]=b.guarded.repair(w,c,p,m);
        // Both calls receive identical data, independently charged.
        jn::field_detail::Errors gap;
        gap.compare(m.weighted,m.z,s.mass.weighted,s.mass.z);
        check(gap.area==0&&gap.first==0,"nondeterministic signed mass");
    }
    return s;
}

struct Exposure {
    Picture out;
    array<ink::State,8> keys{};
    array<array<Light,8>,Count> light{};

    // Audit only, after scheduling and shading. The independent
    // projected partition cannot veto a difficult site or pick an arm.
    void add(int j,const pqfilm::Step& step,const jn::Input& d,const bd::Cell& cell,
             const Samples& s,const jn::FieldTruth& ref,Bill& b){
        unsigned bit=1u<<j;
        keys[j]=d.screen;
        long positive=0;
        for(auto& [id,m]:ref.whole)positive+=m.mass>md::eps;
        out.flags.note(j,step.kind,step.certified,d.screen.a,ref.known,ref.valid,positive>1);
        bool hard=step.kind==Kind::Complex||step.kind==Kind::Uncertain;
        bool repaired=s.mass.z>0;
        check(repaired==(hard&&ref.valid&&d.screen.a<1),"boundary coverage mismatch");
        if(d.screen.a==1){++b.opaque;return;}
        ++b.checked;
        b.truth.compare(ref,cell.cut,step.scale,d.opacity,d.cut||step.kind==Kind::Uniform);
        if(!ref.known){++b.visibleMissing;return;}
        if(!ref.valid){++b.visibleZero;return;}
        if(repaired){
            ++b.hard;out.hard|=bit;
            b.clear+=d.screen.a==0;b.uncertain+=step.kind==Kind::Uncertain;
            b.uniform+=cell.uniform;b.mixed+=positive>1;
            if(s.guarded)out.guarded|=bit;
            check(s.guarded!=cell.uniform,"guarded routing");
            ink::Moments parts;
            for(auto& piece:cell.pieces){
                check(piece.polygon.size()>=3,"invalid visibility polygon");
                auto m=jn::stock_ref_detail::boundary(piece.polygon);
                jn::stock_ref_detail::add(parts[piece.face],m);
            }
            b.parts.compare(parts,1,ref.whole,1);
            b.normalized.compare(s.mass.weighted,s.mass.z,ref.weighted,ref.z);
            b.peakZ=std::max(b.peakZ,std::abs(s.mass.z-ref.z)/ref.z);
            check(b.parts.area<1e-8&&b.parts.first<1e-8,"boundary polygon mismatch");
            check(b.normalized.area<1e-8&&b.normalized.first<1e-8,"transmitted moment mismatch");
        }
        for(auto k:{Reduced,Guarded,All})light[k][j]=s.v[k];
        light[High][j]=ref.high;light[Low][j]=ref.low;
    }
    Picture finish(Bill& b){
        if(!out.flags.valid())return out;
        ++b.valid;
        for(auto k:methods){
            ink::Runs stream;
            for(int j=0;j<8;++j)stream.add(keys[j],light[k][j],b.runs[k]);
            out.out.value[k]=stream.finish(b.runs[k]);
        }
        auto offline=ink::batch(keys,light[High],b.offline);
        auto& high=out.out.value[High];
        b.peakBatch=std::max({b.peakBatch,peak(high.base-offline.base),peak(high.edit-offline.edit)});
        check(b.peakBatch<1e-8,"boundary run partition or transfer");
        high=offline;
        return out;
    }
};

constexpr int bandHeight=96;
using Bands=array<vector<size_t>,(Camera::height+bandHeight-1)/bandHeight>;
inline vector<Picture> frame(const World& w,const film::Pair& pair,const md::Window& win,
                             const Bands& bands,int f,Bill& b){
    auto n=win.sites.size();
    check(b.picks.solve(w,Camera(59+f),win.sites).size()==n,"boundary opening picks");
    vector<Exposure> active(n);
    for(int j=0;j<8;++j){
        auto tick=timing::node(timing::Mid,j);
        Camera c(59+f+double(tick.ticks)/timing::length);
        Packet data(pair,f,j,b.wire);
        b.decodedPeak=std::max(b.decodedPeak,data.peakBytes);
        auto cells=b.geometry.solve(w,c,win.sites,data.rows,data.hard);
        check(cells.size()==n,"boundary adapter size");
        ++b.poses;
        auto bins=win.project(w,c,b.truth.geometry);
        for(auto& band:bands)if(!band.empty()){
            vector<Pixel> sites;
            vector<jn::Input> rows;
            for(size_t i:band){sites.push_back(win.sites[i]);rows.push_back(data.rows[i]);}
            auto base=b.baseline.solve(jn::Move,w,c,sites,rows);
            for(size_t h=0;h<band.size();++h){
                auto i=band[h];auto p=sites[h];auto& d=rows[h];auto& cell=cells[i];
                try{
                    auto* cut=base.get(h);
                    check(bool(cut)==(d.screen.a<1)&&data.hard[i]==!cell.pieces.empty(),
                          "unexpected polygon admission");
                    if(cut){
                        bool proved=b.baseline.geometry.uniform[base.index[h]];
                        check(proved==cell.uniform&&jn::sameCut(*cut,cell.cut),"adapter changed visibility");
                    }
                    auto s=shade(w,c,p,d,data.edges[i],cell,cut,b);
                    auto& step=pair.step(i,f,j);
                    auto truth=b.truth.solve(w,c,p,bins[i],step);
                    active[i].add(j,step,d,cell,s,truth,b);
                }catch(const std::exception&){
                    std::cerr<<"boundary context screen="<<pair.first+f<<" j="<<j
                             <<" p="<<p.first<<","<<p.second<<" edges="<<data.edges[i].size()
                             <<" pieces="<<cell.pieces.size()<<" uniform="<<cell.uniform<<'\n';
                    throw;
                }
            }
        }
    }
    vector<Picture> result;result.reserve(n);
    for(auto& x:active)result.push_back(x.finish(b));
    return result;
}

inline void run(const World& w,const film::Pair& pair){
    md::Window win{Set(pair.sites.begin(),pair.sites.end())};
    check(win.sites==pair.sites,"boundary address order");
    Bands bands;
    for(size_t i=0;i<win.sites.size();++i)bands[win.sites[i].second/bandHeight].push_back(i);
    cout<<"boundaryPair first="<<pair.first<<" classroom=59,60 sites="<<win.sites.size()
        <<" auditBytes="<<sizeof(Exposure)<<" runBytes="<<sizeof(ink::Runs)<<std::endl;
    Bill bill;
    auto a=frame(w,pair,win,bands,0,bill);
    auto z=frame(w,pair,win,bands,1,bill);
    bill.print(long(a.size()));
    compare(win.sites,a,z);
}
} // namespace room::edge_trial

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
    room::boundary::controls();
    room::boundary::polygonControls();
    room::edge_trial::scoreControls();
    const room::film::Pair pair(argv[1]);
    const room::World w(std::cin);
    room::edge_trial::run(w,pair);
    std::cout<<"PASS boundary first="<<pair.first<<" sites="<<pair.sites.size()<<" steps=16\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL classroom boundary: "<<e.what()<<'\n';
    return 1;
}
