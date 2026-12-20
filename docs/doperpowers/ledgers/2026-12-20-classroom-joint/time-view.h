#pragma once
// Same instantaneous Screen, geometry and light. Isolate the effect
// of tone-mapping before rather than after a maximal run. Diagnostic
// only: the per-step alternative is not the renderer's I4 contract.
namespace room::sweep {
struct Singletons {
    V sum{};
    int steps=0;
    void add(const ink::State& s,const Light& v,ink::TimeBill& bill){
        ink::TimeRuns one(1);
        one.add(s,v,bill);
        (void)one.finish(bill);
        sum+=one.closedBase;
        ++steps;
    }
    quality::Signal output(int n)const{
        check(n==steps&&steps>0,"missing per-step views");
        auto v=sum/double(n);
        return quality::make(ink::transfer_detail::codes(v),v);
    }
};

inline void singletonControls(){
    ink::TimeBill a,b;
    ink::TimeRuns pair(2);
    Singletons split;
    Light bright{};
    bright.alpha=1;bright.base={4,4,4};
    Light black{};black.alpha=1;
    for(auto light:{black,bright}){
        pair.add({},light,a);
        split.add({},light,b);
    }
    auto codes=pair.finish(a);
    check(a.runs==1&&a.views==1&&b.runs==2&&b.views==2&&
          peak(codes.base-split.output(2).rgb)>1,"lost nonlinear view control");
    std::cout<<"singletonControls grouped=1 separate=2 nonlinear=1\n";
}
} // namespace room::sweep
