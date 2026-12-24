#include "palladion/eval/opened_package.h"

#include <utility>

#include "scene_impl.h"

namespace palladion::eval {

std::shared_ptr<const OpenedPackage> OpenedPackage::open(std::vector<std::uint8_t> bytes, ir::Diagnostics& diagnostics,
                                                         Bytes known) {
  std::shared_ptr<OpenedPackage> out(new OpenedPackage());
  out->bytes_ = std::move(bytes);
  auto container = ir::parse_container(out->bytes_, known == Bytes::Known ? ir::Verify::Structure : ir::Verify::Full,
                                       diagnostics);
  if (!container) return nullptr;
  out->container_ = std::move(*container);
  if (known == Bytes::Known && out->container_.built()) out->container_.verified = ir::Verify::Full;
  return out;
}

const SceneEvaluator* OpenedPackage::evaluator(ir::Diagnostics& diagnostics) const {
  std::lock_guard lock(mutex_);
  if (!made_) {
    ir::Diagnostics said;
    evaluator_ = SceneEvaluator::create(container_, said);
    said_ = std::move(said);
    if (evaluator_) {
      const SceneEvaluator::Impl& e = impl_of(*evaluator_);
      std::size_t bytes = e.nodes.capacity() * sizeof(NodePrep) + e.order.capacity() * sizeof(EvalStep);
      bytes += e.facts.capacity() * sizeof(e.facts[0]);
      for (const NodePrep& n : e.nodes) bytes += n.base.bytes();
      for (const TrackEval& t : e.tracks) bytes += t.clips.capacity() * sizeof(ClipEval);
      evaluator_bytes_ = bytes;
    }
    made_ = true;
  }
  for (const ir::Diagnostic& x : said_.items()) diagnostics.add(*x.code, x.message) = x;
  return evaluator_ ? &*evaluator_ : nullptr;
}

}  // namespace palladion::eval
