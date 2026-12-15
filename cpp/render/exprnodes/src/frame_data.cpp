#include "palladion/render/exprnodes/frame_data.h"

#include <bit>
#include <algorithm>

namespace palladion::render::exprnodes {

std::array<std::uint32_t, expr::abi::kJobWords> job_record(const Values& v) {
  namespace abi = expr::abi;
  const StreamsLayout l = streams_layout(v.u, v.v, v.leaf_steps);
  std::array<std::uint32_t, abi::kJobWords> job{};
  job[abi::kJobCount] = l.count;
  job[abi::kJobMode] = abi::kModeGrid;
  job[abi::kJobGridU] = v.u;
  job[abi::kJobGridV] = v.v;
  job[abi::kJobU0] = std::bit_cast<std::uint32_t>(v.domain[0]);
  job[abi::kJobU1] = std::bit_cast<std::uint32_t>(v.domain[1]);
  job[abi::kJobV0] = std::bit_cast<std::uint32_t>(v.domain[2]);
  job[abi::kJobV1] = std::bit_cast<std::uint32_t>(v.domain[3]);
  job[abi::kJobSurface] = 1;
  job[abi::kJobLeafStride] = l.steps > 1 ? v.leaf_count : 0;
  job[abi::kJobOutA] = std::uint32_t(l.draw_offset(0) / 4);
  job[abi::kJobOutB] = abi::kNoRegion;
  job[abi::kJobOutF] = std::uint32_t(l.flags_offset(0) / 4);
  job[abi::kJobOutI] = std::uint32_t(l.index_offset(0) / 4);
  job[abi::kJobOutS] = l.seam_words != 0 ? std::uint32_t(l.seam_offset(0) / 4) : abi::kNoRegion;
  return job;
}

namespace {

/// Parameters equal bit for bit, as the graph hashes them: Value's own equality compares floats as numbers, so +0 and
/// -0 (two distinct nodes) would compare equal and NaNs unequal.
bool same_bits(const graph::Params& a, const graph::Params& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t k = 0; k < a.size(); ++k) {
    const graph::Value &x = a[k], &y = b[k];
    if (x.type != y.type || x.count != y.count || x.u != y.u || x.i != y.i || x.hash != y.hash) return false;
    for (std::size_t j = 0; j < x.f.size(); ++j)
      if (std::bit_cast<std::uint32_t>(x.f[j]) != std::bit_cast<std::uint32_t>(y.f[j])) return false;
  }
  return true;
}

}  // namespace

std::shared_ptr<const FrameData> FrameData::make(const scene::FrameDescription& d, std::shared_ptr<const Package> package) {
  auto f = std::make_shared<FrameData>();
  f->package_ = std::move(package);
  // Nodes of equal parameters, bit for bit, are one node.
  if (d.scene3)
    for (const scene::Draw3& draw : d.scene3->draws) {
      if (draw.kind != scene::Draw3::Kind::Kernel) continue;
      if (std::uint64_t(draw.kernel.u_samples) * draw.kernel.v_samples == 0) continue;
      Described n = describe(draw.kernel);
      const Values v = values_of(n.params);
      f->leaves_.try_emplace(v.leaves, n.leaves.begin(), n.leaves.end());
      if (std::any_of(f->nodes_.begin(), f->nodes_.end(), [&](const Node& m) { return same_bits(m.params, n.params); })) continue;
      f->nodes_.push_back({std::move(n.params), job_record(v)});
    }
  return f;
}

const std::vector<float>* FrameData::leaves(const ir::Hash& h) const {
  auto it = leaves_.find(h);
  return it == leaves_.end() ? nullptr : &it->second;
}

Counters FrameData::counters() const { return {tape_.load(), kernel_.load(), ns_.load(), bytes_.load()}; }

void FrameData::count(bool kernel, std::uint64_t ns, std::uint64_t bytes) const {
  ++(kernel ? kernel_ : tape_);
  ns_ += ns;
  bytes_ += bytes;
}

}  // namespace palladion::render::exprnodes
