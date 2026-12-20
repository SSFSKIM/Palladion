// Private target only. Build the *unmodified* evaluator TU here so this
// test can pass exact tick spans to its internal realizer. The executable
// links this object directly; pld_eval is a static archive and its normal
// frame_snapshot.o is therefore not extracted. No added engine entry point.
#include "cpp/eval/src/frame_snapshot.cpp"
#include <stdexcept>

namespace palladion::eval {
std::vector<std::uint8_t> clock_slice(const SceneEvaluator& e,std::span<const std::int64_t> times) {
  if (!ir::self_check() || (times.size()!=8 && times.size()!=16))
    throw std::runtime_error("clock needs self-check and bounded groups");
  const auto& impl=impl_of(e);
  // Reject group-dependent path representation choices (Realizer::inline_).
  // The caller also checks that Tier 1 is empty and the view is invariant.
  if (!impl.ops_on_resources.empty() || !impl.unbaked.empty())
    throw std::runtime_error("cross-step path choice or unbaked scene");
  Realized got=realize(impl,times,false);
  const Realized ref=realize(impl,times,true);
  if (!got.unresolved.empty() || !ref.unresolved.empty() || got.bytes!=ref.bytes)
    throw std::runtime_error("clock realization refused or reference disagreement");
  if (ir::validate_snapshot(got.bytes,std::uint32_t(times.size()),ir::SnapshotChecks::Full).has_errors())
    throw std::runtime_error("invalid clock slice");
  return std::move(got.bytes);
}
} // namespace palladion::eval
