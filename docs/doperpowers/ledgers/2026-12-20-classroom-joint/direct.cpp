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
#include "consume.h"
#include "interface.h"
#include "beam.h"
#include "polygons.h"
#include "integral.h"
#include "directscore.h"
#include "directpath.h"

// Deliberately introduce the oracle types only after the candidate.
#include "film.h"
#include "stockref.h"
#include "fieldref.h"

namespace room::beam_trial {
enum Level { NoLight,Flat,Varying,Missing };
inline Level classify(const pqfilm::Step& step,const jn::FieldTruth& ref){
    if(!ref.known)return Missing;
    if(!ref.valid)return NoLight;
    for(auto& c:step.cells)if(c.t!=ref.scale)return Varying;
    return Flat;
}
struct Check {
    jn::FieldRef ref;
    jn::field_detail::Errors visibility,constant,signedField;
    long table[3][4]{};
    long y5=0,whole=0,signedChecks=0,flatChecks=0,conflicts=0,falseFlat=0;
    long proofMixed=0,visibleMixed=0,visibleZero=0,missing=0,large=0;
    double relativeZ=0,peakBatch=0;
    ink::RunBill online,offline,low;
    void pose(Pixel p,int f,int j,const pqbeam::Record& r,const pqfilm::Step& step,
              const Trace& log,const Rendered& frame,const jn::FieldTruth& truth,Truth& out){
        check(r.raw==step.raw&&r.owner==step.owner,"stock half words or owner changed");
        ++y5;
        const auto level=classify(step,truth);
        ++table[size_t(r.type)][level];
        if(level!=Missing){
            conflicts+=(r.type==Type::Zero)!=(level==NoLight);
            falseFlat+=r.type==Type::Constant&&level==Varying;
        }
        unsigned bit=1u<<j;
        if(film::selected(step))out.selected|=bit;
        double alpha=film::decode(step).screen.a;
        if(alpha==1)return;
        if(step.kind==pqfilm::Kind::Complex||step.kind==pqfilm::Kind::Uncertain)out.hard|=bit;
        if(level==Missing){++missing;out.missing|=bit;}
        if(level==NoLight){++visibleZero;out.zero|=bit;}
        if(truth.valid&&truth.high.target>md::eps)out.target|=bit;

        ink::Moments complete;
        for(auto& m:log.whole)complete[m.face].add(m.mass,m.center);
        ++whole;
        long owners=0;
        for(auto& entry:truth.whole)owners+=entry.second.mass>md::eps;
        if(owners>1){
            out.mixed|=bit;
            if(frame.boundary&bit){
                ++visibleMixed;
                proofMixed+=!(frame.repair&bit);
            }
        }
        // No fallback, no resampling and no suppression of a mismatch.
        // Accumulate first, then reject at the end to preserve diagnostics.
        jn::field_detail::Errors raw,unit;
        raw.compare(complete,1,truth.whole,1);
        auto update=[](auto& dst,const auto& e){
            dst.area=std::max(dst.area,e.area);dst.first=std::max(dst.first,e.first);
        };
        update(visibility,raw);
        if(truth.valid&&r.type==Type::Boundary){
            ++signedChecks;
            unit.compare(log.mass.weighted,log.mass.z,truth.weighted,truth.z);
            update(signedField,unit);
            relativeZ=std::max(relativeZ,std::abs(log.mass.z-truth.z)/truth.z);
        }
        if(truth.valid&&r.type==Type::Constant){
            ++flatChecks;
            // Constants carry no absolute T. Only its normalized
            // moments are implied by the direct representation.
            unit.compare(complete,1,truth.weighted,truth.z);
            update(constant,unit);
        }
        if(std::max({raw.area,raw.first,unit.area,unit.first})>=1e-8&&++large<=6)
            cout<<"directMismatch f="<<f<<" j="<<j<<" p="<<p.first<<","<<p.second
                <<" type="<<int(r.type)<<" level="<<level<<" owners="<<owners
                <<" whole="<<raw.area<<","<<raw.first<<" unit="<<unit.area<<","<<unit.first
                <<" z="<<truth.z<<","<<log.mass.z<<'\n';
    }
    void report(long steps)const{
        check(y5==steps&&ref.sites==steps&&ref.geometry.poses==16,"direct reference population");
        constexpr const char* labels[]{"zero","constant","boundary"};
        for(int k=0;k<3;++k)
            cout<<"directType "<<labels[k]<<" trueZero="<<table[k][NoLight]
                <<" trueConstant="<<table[k][Flat]<<" trueVarying="<<table[k][Varying]
                <<" unknown="<<table[k][Missing]<<'\n';
        cout<<"directAudit y5AndOwner="<<y5<<" whole="<<whole<<" signed="<<signedChecks
            <<" constant="<<flatChecks<<" zeroDisagreements="<<conflicts<<" falseConstant="<<falseFlat
            <<" visibleZero="<<visibleZero<<" unknownVisible="<<missing
            <<" mixedBoundary="<<visibleMixed<<" provedMixed="<<proofMixed
            <<" wholeL1="<<visibility.area<<","<<visibility.first
            <<" flatL1="<<constant.area<<","<<constant.first
            <<" signedL1="<<signedField.area<<","<<signedField.first
            <<" relativeZ="<<relativeZ<<" mismatches="<<large<<" batchGap="<<peakBatch<<'\n';
        ref.print();online.print("high");offline.print("offline");low.print("low");
    }
};

struct ReferenceFrame {
    Truth result;
    array<ink::State,8> keys{};
    array<Light,8> high{},low{};
    Truth finish(Check& b){
        if(result.zero||result.missing)return result;
        ink::Runs stream,coarse;
        for(int j=0;j<8;++j){
            stream.add(keys[j],high[j],b.online);
            coarse.add(keys[j],low[j],b.low);
        }
        auto on=stream.finish(b.online);
        result.low=coarse.finish(b.low);
        result.high=ink::batch(keys,high,b.offline);
        b.peakBatch=std::max({b.peakBatch,peak(result.high.base-on.base),peak(result.high.edit-on.edit)});
        check(b.peakBatch<1e-8,"direct reference run mismatch");
        return result;
    }
};

inline void verify(const World& w,const beam::Pair& src,const Playback& frozen,const char* path){
    const film::Pair reference(path,true);
    check(src.first==reference.first&&src.sites==reference.sites,"beam and film addresses differ");
    md::Window win{Set(reference.sites.begin(),reference.sites.end())};
    check(win.sites==reference.sites,"reference site order");
    auto n=win.sites.size();
    References values;
    Check b;
    for(int f=0;f<2;++f){
        vector<ReferenceFrame> active(n);
        for(int j=0;j<8;++j){
            auto c=pose(f,j);
            auto bins=win.project(w,c,b.ref.geometry);
            for(size_t i=0;i<n;++i)try{
                auto p=win.sites[i];
                auto& step=reference.step(i,f,j);
                auto truth=b.ref.solve(w,c,p,bins[i],step);
                auto& row=active[i];
                row.keys[j]=film::decode(step).screen;
                row.high[j]=truth.high;row.low[j]=truth.low;
                b.pose(p,59+f,j,src.step(i,f,j),step,frozen.audit[8*f+j][i],
                       frozen.frames[f][i],truth,row.result);
            }catch(const std::exception&){
                auto p=win.sites[i];
                std::cerr<<"beam reference frame="<<src.first+f<<" pose="<<j
                         <<" p="<<p.first<<","<<p.second<<'\n';
                throw;
            }
        }
        values[f].reserve(n);
        for(auto& x:active)values[f].push_back(x.finish(b));
    }
    b.report(16*long(n));
    compare(src.sites,frozen.frames,values);
    check(!b.conflicts&&!b.falseFlat&&!b.proofMixed&&!b.large,"direct field or visibility mismatch");
}
} // namespace room::beam_trial

int main(int argc,char** argv)try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::check(argc==3,"expected beam file then film file");
    room::motion_detail::controls(room::motion_detail::fixture);
    room::picks::controls();
    room::ink::controls();
    room::joint::sparseControls();
    room::boundary::polygonControls();
    room::beam_trial::scoreControl();
    const room::beam::Pair src(argv[1]);
    const room::World w(std::cin);
    const auto frozen=room::beam_trial::render(w,src);
    room::joint::fieldRefControls();
    room::beam_trial::verify(w,src,frozen,argv[2]);
    std::cout<<"PASS direct first="<<src.first<<" sites="<<src.sites.size()<<" steps=16\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL classroom direct: "<<e.what()<<'\n';
    return 1;
}
