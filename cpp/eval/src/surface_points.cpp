// The points of a surface that a formula gives, and what they are made from. Whoever keeps what he made of them names this file's
// text with them (cpp/daemon/jobs/CMakeLists.txt, a simulation's names), so what doesn't make a point stands elsewhere.
#include <algorithm>

#include "palladion/eval/expr_program.h"
#include "scene_impl.h"

namespace palladion::eval {

void surface_points(const Program& surface, const Program* bend, const KernelInfo& k, double seconds, std::span<const double> reads,
                    std::vector<double>& out) {
  out.clear();
  out.reserve(3 * std::size_t(k.u_samples) * k.v_samples);
  for (std::uint32_t j = 0; j < k.v_samples; ++j)
    for (std::uint32_t i = 0; i < k.u_samples; ++i) {
      const double params[2] = {k.domain[0] + (k.domain[1] - k.domain[0]) * i / (k.u_samples - 1),
                                k.domain[2] + (k.domain[3] - k.domain[2]) * j / (k.v_samples - 1)};
      double xyz[3];
      surface.evaluate(Point{seconds, params, reads}, std::span<double>(xyz, 3));
      if (const double at[3] = {xyz[0], xyz[1], xyz[2]}; bend) bend->evaluate(Point{seconds, at, reads}, std::span<double>(xyz, 3));
      out.insert(out.end(), xyz, xyz + 3);
    }
}

std::vector<double> leaf_values(const KernelInfo& k, std::int64_t time, std::span<const double> reads, std::vector<double>* tables) {
  const double seconds = FrameGrid::seconds(time);
  std::vector<double> values(k.values ? k.values->output_count() : 0), out;
  if (k.values) k.values->evaluate(Point{seconds, {}, reads}, std::span<double>(values));
  out.reserve(k.leaves.size());
  for (std::uint32_t leaf : k.leaves) {
    if (leaf != kTimeLeaf && !(leaf & kReadLeaf) && leaf & kShareLeaf) {
      const KernelInfo::Field& f = k.fields[leaf & ~kShareLeaf];
      out.push_back(f.field->rows().after(values[f.moment]).share);
      continue;
    }
    out.push_back(leaf == kTimeLeaf ? seconds : leaf & kReadLeaf ? reads[leaf & ~kReadLeaf] : values[leaf]);
  }
  if (tables) *tables = std::move(values);
  return out;
}

std::vector<double> SceneEvaluator::surface_inputs(std::uint32_t node, const EvaluatedScene& scene) const {
  return impl_->surface_values(node, scene);
}

std::vector<double> SceneEvaluator::surface_points(std::uint32_t node, const EvaluatedScene& scene) const {
  std::vector<double> out;
  const NodePrep& p = impl_->nodes[node];
  if (!p.surface) return out;
  const auto [time, reads] = impl_->taken_by(node, scene);
  eval::surface_points(*p.surface, p.bend.get(), p.kernel, FrameGrid::seconds(time), reads, out);
  return out;
}

std::vector<double> SceneEvaluator::surface_points_inputs(std::uint32_t node, const EvaluatedScene& scene) const {
  const NodePrep& p = impl_->nodes[node];
  const auto [time, reads] = impl_->taken_by(node, scene);
  return leaf_values(p.points_kernel ? *p.points_kernel : p.kernel, time, reads);
}

ir::Hash SceneEvaluator::surface_function(std::uint32_t node) const {
  const NodePrep& p = impl_->nodes[node];
  if (!p.surface) return {};
  const KernelInfo& k = p.points_kernel ? *p.points_kernel : p.kernel;
  std::vector<std::uint8_t> all(k.hash.bytes.begin(), k.hash.bytes.end());  // the sums that it does, and which of them are x, y and z
  for (const std::uint32_t o : k.outputs)
    for (int b = 0; b < 4; ++b) all.push_back(std::uint8_t(o >> 8 * b));
  return ir::blake3(all);
}

}  // namespace palladion::eval
