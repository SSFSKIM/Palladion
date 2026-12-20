#pragma once
#include "packed.h"
namespace room::ink {
enum Method { Point4,Independent,Conditional,UncutHigh,Low,Reference,Methods };
inline constexpr const char* methods[]{"point4","independent","conditional","independentHigh","low","clipped"};
struct Result {
    array<Value,Methods> value{};
    unsigned edge=0,sliver=0,overlap=0,hidden=0,partialReturn=0;
    int runs=0;
};
struct Shade {
    LightBill bill;
    long inputs=0,contributors=0,hiddenCenter=0,projectedTests=0;
    double hiddenMass=0;
    size_t maxOwners=0;
    Light through(const World& w,const Camera& c,Pixel p,const vector<md::Sheet>& sheets,
                  const moments::Parts& open,const moments::Parts& covered,double transmission,
                  const State& state){
        // q is normalized EACH POSE before the run accumulator sees it.
        // Combine fragments of the same flat triangle, never meshes or
        // different times. The supplied first moment is pixel-relative.
        Moments m;
        auto add=[&](const moments::Parts& parts,double scale){
            if(scale==0)return;
            for(auto& part:parts){
                ++inputs;m[part.face].add(scale*part.mass,part.center);
            }
        };
        add(open,1);add(covered,transmission);
        Light integral;
        double total=0;
        maxOwners=std::max(maxOwners,m.size());
        for(auto& [face,v]:m){
            check(v.mass>0,"empty conditional owner");
            auto pos=v.first*(1/v.mass);
            V ray=md::rayAt(c,p,pos);
            integral.add(radiance(w,c,face,ray,bill),v.mass);
            total+=v.mass;++contributors;
            // Independent diagnostic only; this hit never changes a shade.
            projectedTests+=long(sheets.size());
            if(md::projected(sheets,pos).face!=face){++hiddenCenter;hiddenMass+=v.mass;}
        }
        return condition(state,integral,total);
    }
    void print()const{
        check(contributors==bill.calls,"conditional work mismatch");
        cout<<"conditionalWork weightedParts="<<inputs<<" owners="<<contributors<<" maxOwners="<<maxOwners
            <<" auditSheets="<<projectedTests<<" hiddenCenter="<<hiddenCenter
            <<" hiddenCenterMass="<<hiddenMass<<'\n';
        bill.print("conditional");
    }
};
struct Meter {
    bool usePacked=false;
    Shade shade;
    array<RunBill,Methods> runs{};
    RunBill offline;
    long pixels=0,expectedRuns=0,returns=0,partialReturns=0,slivers=0,overlaps=0;
    long hidden=0,partial=0,alphaOnly=0;
    long leak[3]{},miss[3]{};
    double targetGap[3]{};
    double minVisible=1,maxBatch=0;
    void print(long sites)const{
        check(pixels==sites&&runs[Point4].sliver==slivers,"bad fallback or population");
        cout<<"inkStates pixels="<<pixels<<" partial="<<partial<<" slivers="<<slivers
            <<" noInkLane="<<alphaOnly<<" overlap="<<overlaps<<" hiddenTarget="<<hidden
            <<" minVisible="<<minVisible<<" runs="<<expectedRuns<<" returns="<<returns
            <<" partialReturns="<<partialReturns<<" maxBatch="<<maxBatch<<'\n';
        for(int k=0;k<=Conditional;++k)
            cout<<"inkSupport "<<methods[k]<<" partialLeak="<<leak[k]<<" partialMiss="<<miss[k]
                <<" peakConditionalMassError="<<targetGap[k]<<'\n';
        shade.print();
        for(int k=0;k<Methods;++k){
            auto& b=runs[k];
            check(b.pixels==sites&&b.steps==8*sites&&b.runs==expectedRuns,"nonmaximal overlay run");
            b.print(methods[k]);
        }
        check(offline.runs==expectedRuns,"batch partition drift");
        offline.print("offline");
    }
};
struct Stream {
    array<Runs,Methods> stream;
    array<State,8> keys{};
    array<Light,8> control{};
    Result out{};
    void step(int j,const World& w,const Camera& c,Pixel p,const vector<md::Sheet>& bin,
              md::Line edge,const Ink& ink,const Cut& cut,const Split& ref,
              const array<Light,4>& lanes,const Light& whole,Meter& work){
        const State analytic=ink.record(edge);
        auto& s=keys[j];s=analytic;
        if(work.usePacked){
            // Same half records as the stock ScreenEdge control. The
            // four point alphas are already exactly representable.
            const float p=float(ink.opacity);
            auto rgba=packedColour({p*float(pigment.x),p*float(pigment.y),p*float(pigment.z),p},
                                   ink.fraction(edge));
            s.o={rgba[0],rgba[1],rgba[2]};
            s.a=rgba[3];
        }
        auto& in=ink.reverse?ref.out:ref.in;
        auto& open=ink.reverse?ref.in:ref.out;
        double tr=1-ink.opacity,a=ink.fraction(edge);
        auto reference=[&](const Light& outside,const Light& inside){
            // Denominator from the frozen plane CDF, not the candidate
            // integral, the four samples or a packed overlay field.
            double z=1-ink.opacity*a;
            Light v;
            if(z>0){v.add(outside,1/z);v.add(inside,tr/z);}
            return v;
        };
        Light independentHigh;
        independentHigh.add(in.high,1);independentHigh.add(open.high,1);
        control[j]=reference(open.high,in.high);
        auto conditioned=work.shade.through(w,c,p,bin,ink.reverse?cut.in:cut.out,
                                           ink.reverse?cut.out:cut.in,tr,analytic);
        array<Light,Methods> v{point(s,lanes,work.runs[Point4]),whole,conditioned,independentHigh,
                               reference(open.low,in.low),control[j]};
        for(int k=0;k<Methods;++k)stream[k].add(s,v[k],work.runs[k]);
        if(a>0&&a<1){
            out.edge|=1u<<j;++work.partial;
            work.alphaOnly+=ink.mask(edge)==0;
            if(s.a<1)for(int k=0;k<=Conditional;++k){
                work.leak[k]+=v[k].target>md::eps&&control[j].target<=md::eps;
                work.miss[k]+=v[k].target<=md::eps&&control[j].target>md::eps;
                work.targetGap[k]=std::max(work.targetGap[k],std::abs(v[k].target-control[j].target));
            }
            if(in.high.target+open.high.target>md::eps){out.overlap|=1u<<j;++work.overlaps;}
            if(s.a<1&&std::all_of(s.b.begin(),s.b.end(),[](double b){return b==1;})){
                out.sliver|=1u<<j;++work.slivers;
            }
            if(ink.opacity==1&&in.high.target>md::eps&&open.high.target<=md::eps){
                out.hidden|=1u<<j;++work.hidden;
            }
            work.minVisible=std::min(work.minVisible,1-s.a);
        }
        if(!j||!(keys[j-1]==s)){
            ++out.runs;
            for(int h=0;h<j-1;++h)if(keys[h]==s){
                ++work.returns;
                if(a>0&&a<1){out.partialReturn|=1u<<j;++work.partialReturns;}
                break;
            }
        }
    }
    Result finish(Meter& work){
        ++work.pixels;work.expectedRuns+=out.runs;
        check(keys[0]==keys[1]&&keys[0]==keys[7]&&keys[2]==keys[6]&&keys[3]==keys[5],
              "trajectory state not stable");
        for(int k=0;k<Methods;++k)out.value[k]=stream[k].finish(work.runs[k]);
        auto online=out.value[Reference],offline=batch(keys,control,work.offline);
        double gap=std::max(peak(offline.base-online.base),peak(offline.edit-online.edit));
        work.maxBatch=std::max(work.maxBatch,gap);
        check(gap<1e-8,"offline and streaming disagreement");
        out.value[Reference]=offline;
        return out;
    }
};
} // namespace room::ink
