#include "palladion/eval/opened_package.h"

#include <utility>

#include "palladion/eval/view_scene.h"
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
  if (const schema::Composition* comp = out->container_.package()->composition()) out->views_ = views_shown(*comp, std::nullopt);
  return out;
}

std::shared_ptr<const OpenedPackage> OpenedPackage::view(const std::shared_ptr<const OpenedPackage>& package, std::uint32_t node,
                                                         ir::Diagnostics& diagnostics) {
  std::shared_ptr<OpenedPackage> out(new OpenedPackage());
  std::shared_ptr<const OpenedPackage> own = package->of_ ? package->of_ : package;
  if (const schema::View& v = *view_of(*own->container_.package()->composition(), node); v.given() && v.given()->size()) own = given(own, node);
  const schema::ScenePackage& whole = *own->container_.package();
  if (const schema::View& v = *view_of(*whole.composition(), node); v.shot()) {
    auto shot = shot_of(own->container_, v, diagnostics);
    if (!shot) return nullptr;
    out->around_ = own, out->container_ = std::move(*shot);
    out->views_ = views_shown(*out->container_.package()->composition(), std::nullopt);
    return out;
  }
  out->of_ = own;
  auto made = view_scene(whole, node, diagnostics);
  if (!made) return nullptr;
  out->bytes_ = std::move(*made);
  out->container_ = out->of_->container_;
  out->container_.ir = out->bytes_;
  const std::string name = "palladion.view.v0 " + out->container_.package_hash.hex() + " " + std::to_string(node);
  out->container_.package_hash = ir::blake3({reinterpret_cast<const std::uint8_t*>(name.data()), name.size()});
  out->views_ = views_shown(*whole.composition(), node);
  return out;
}

std::shared_ptr<const OpenedPackage> OpenedPackage::given(const std::shared_ptr<const OpenedPackage>& package, std::uint32_t node) {
  std::shared_ptr<OpenedPackage> out(new OpenedPackage());
  out->around_ = package;
  out->bytes_ = given_scene(*package->container_.package(), node);
  out->container_ = package->container_;
  out->container_.ir = out->bytes_;
  const std::string name = "palladion.given.v0 " + package->container_.package_hash.hex() + " " + std::to_string(node);
  out->container_.package_hash = ir::blake3({reinterpret_cast<const std::uint8_t*>(name.data()), name.size()});
  return out;
}

const SceneEvaluator* OpenedPackage::evaluator(ir::Diagnostics& diagnostics) const {
  std::lock_guard lock(mutex_);
  if (!made_) {
    ir::Diagnostics said;
    EvaluatorOptions options;
    if (of_) {
      const std::lock_guard scenes(of_->mutex_);
      if (of_->evaluator_) options.scene = &*of_->evaluator_;  // never made for this alone; once made it stays
    }
    evaluator_ = SceneEvaluator::create(container_, said, options);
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
