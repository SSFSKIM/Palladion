// Private TU shared by the CPU holdout targets. Use exactly the
// evaluator's Realizer (same FP flags as pld_eval), not an engine API
// or a second implementation of its resource or collapse semantics.
#include "cpp/eval/src/frame_snapshot.cpp"
#include <iostream>
#include <stdexcept>

namespace palladion::eval {

// Realizer::inline_ can choose a different representation when another
// tick in the same batch uses a trimmed path. Check the actual requested
// instants, not the package-wide existence of Create or Write. Refuse
// a path/resource transition conservatively, even on an invisible draw.
// Inspect the whole 24mid or 64mid grid. In particular, the 24mid
// split into pilot and repair is not a partition by contiguous time.
void holdout_routes(const SceneEvaluator& e,int frame,std::span<const std::int64_t> times){
    const auto& impl=impl_of(e);
    if((times.size()!=24&&times.size()!=64)||!ir::self_check()||!impl.unbaked.empty()||
       frame<0||frame>=e.duration())
        throw std::runtime_error("invalid holdout reference");
    const auto grid=e.step_times(frame,2*std::uint32_t(times.size()));
    for(size_t j=0;j<times.size();++j)
        if(times[j]!=grid.at(2*j+1))throw std::runtime_error("incomplete midpoint route audit");
    const auto& ids=impl.ops_on_resources;
    std::vector<unsigned char> routes(ids.size());
    size_t checks=0;
    if(!ids.empty())for(auto tick:times){
        auto scene=impl.evaluate(tick);
        for(size_t k=0;k<ids.size();++k){
            const auto kind=scene.nodes.at(ids[k]).geometry.kind;
            routes[k]|=kind==NodeGeometry::Kind::Path?1:kind==NodeGeometry::Kind::PathResource?2:0;
            ++checks;
            if(routes[k]==3){
                std::cerr<<"holdResourceConflict frame="<<frame<<" node="<<ids[k]<<" at="<<tick<<'\n';
                throw std::runtime_error("group-dependent trim at holdout ticks");
            }
        }
    }
    std::cout<<"holdRoutes frame="<<frame<<" midpoints="<<times.size()<<" resource_nodes="<<ids.size()
             <<" audit_evaluations="<<(ids.empty()?0:times.size())<<" checks="<<checks<<'\n';
}

std::vector<std::uint8_t> holdout_slice(const SceneEvaluator& e,int frame,
                                        std::span<const std::int64_t> times,bool regular){
    const auto& impl=impl_of(e);
    const auto n=std::uint32_t(times.size());
    if(!ir::self_check()||!impl.unbaked.empty()||(n!=1&&n!=8&&n!=16))
        throw std::runtime_error("invalid holdout slice");
    std::vector<std::uint8_t> data;
    if(regular){
        const auto ticks=e.step_times(frame,n);
        if(!std::equal(ticks.begin(),ticks.end(),times.begin(),times.end()))
            throw std::runtime_error("misaligned SDK clock");
        ir::Diagnostics diag;
        auto plain=e.snapshot(frame,n,diag);
        if(!plain||diag.has_errors())throw std::runtime_error("SDK snapshot refused");
        data=std::move(*plain);
    }else{
        auto fast=realize(impl,times,false);
        if(!fast.unresolved.empty())throw std::runtime_error("unresolved midpoint curve");
        data=std::move(fast.bytes);
    }
    auto ref=realize(impl,times,true);
    if(!ref.unresolved.empty()||data!=ref.bytes||
       ir::validate_snapshot(data,n,ir::SnapshotChecks::Full).has_errors())
        throw std::runtime_error("invalid or reference-disagreeing snapshot");
    return data;
}
} // namespace palladion::eval
