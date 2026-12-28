#include "palladion/render/exprnodes/frame_data.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace palladion::render::exprnodes {

std::array<std::uint32_t, expr::abi::kJobWords> job_record(const scene::Kernel& k, const StreamsLayout& l, std::uint64_t offset, std::uint32_t side) {
  namespace abi = expr::abi;
  const auto at = [&](std::uint64_t region) { return std::uint32_t((offset + region) / 4); };
  std::array<std::uint32_t, abi::kJobWords> job{};
  job[abi::kJobCount] = l.count;
  job[abi::kJobMode] = abi::kModeGrid | (l.shares_indices() ? l.steps << abi::kModeSteps : 0);
  job[abi::kJobGridU] = k.u_samples;
  job[abi::kJobGridV] = k.v_samples;
  job[abi::kJobU0] = std::bit_cast<std::uint32_t>(k.domain[0]);
  job[abi::kJobU1] = std::bit_cast<std::uint32_t>(k.domain[1]);
  job[abi::kJobV0] = std::bit_cast<std::uint32_t>(k.domain[2]);
  job[abi::kJobV1] = std::bit_cast<std::uint32_t>(k.domain[3]);
  job[abi::kJobSurface] = 1;
  job[abi::kJobLeafStride] = l.steps > 1 ? k.leaf_count : 0;
  job[abi::kJobTextureStride] = l.steps > 1 ? k.texture_count : 0;
  job[abi::kJobOutA] = at(l.draw_offset(side * l.steps));
  job[abi::kJobOutB] = abi::kNoRegion;
  job[abi::kJobOutF] = at(l.flags_offset(side * l.steps));
  job[abi::kJobOutI] = side ? abi::kNoRegion : at(l.index_offset(0));
  job[abi::kJobOutS] = l.seam_words != 0 && !side ? at(l.seam_offset(0)) : abi::kNoRegion;
  for (std::uint32_t axis = 0, way = side - 1; side && axis < 2; ++axis) {
    if (!(l.folds >> axis & 1)) continue;
    // Far enough that the parameters' rounding does not take it back over the line, where that is less than most of a cell.
    const double from = k.domain[2 * axis], to = k.domain[2 * axis + 1], cell = (to - from) / double((axis ? k.v_samples : k.u_samples) - 1);
    const double by = std::copysign(std::min(std::max(std::abs(cell) / 64, 0x1p-19 * std::max(std::abs(from), std::abs(to))), std::abs(cell) / 4), (way & 1) ? cell : -cell);
    job[(axis ? abi::kJobV0 : abi::kJobU0)] = std::bit_cast<std::uint32_t>(float(from + by));
    job[(axis ? abi::kJobV1 : abi::kJobU1)] = std::bit_cast<std::uint32_t>(float(to + by));
    way >>= 1;
  }
  return job;
}

std::shared_ptr<const FrameData> FrameData::make(const scene::FrameDescription& d, std::shared_ptr<const Package> package) {
  auto f = std::make_shared<FrameData>();
  f->package_ = std::move(package);
  if (!d.scene3) return f;
  for (const Group& g : groups_of(*d.scene3)) {
    Prepared p;
    p.hash = group_hash(*d.scene3, g);
    p.bytes = g.bytes;
    for (const auto& t : made_of(*d.scene3, g)) p.made.push_back(t.field->hash);
    for (const Member& m : g.members) {
      if (m.again) continue;
      const scene::Draw3& draw = d.scene3->draw(m.draw);
      const Entry own{f->package_ ? f->package_->find(draw.kernel.kernel, outputs_of(draw, m)) : nullptr, &draw.kernel, m.layout, m.offset};
      for (std::uint32_t side = 0; side <= m.layout.sides(); ++side) p.entries.push_back(own), p.entries.back().side = side;
    }
    std::ranges::stable_sort(p.entries, {}, [](const Entry& e) { return e.surface ? e.surface->kernel : 0; });
    for (Entry& e : p.entries) {
      Record r;
      r.job = job_record(*e.kernel, e.layout, e.offset, e.side);
      r.main = std::uint32_t(main_groups(e.layout)), r.seam = e.layout.seam_words;
      r.first_folds = std::uint32_t(p.fold_units);
      if (const std::uint64_t units = fold_extent(e.layout, e.side)) {
        p.fold_units += units, e.folds_at = std::uint32_t(p.folds.size());
        put_folds(p.folds, e.surface, *e.kernel, e.layout);
      }
      for (int axis = 0; axis < 2; ++axis) {
        r.first[axis] = std::uint32_t(p.units[axis]);
        p.units[axis] += extent(axis ? Pass::Fixup : Pass::Evaluate, e.layout, e.side);
      }
      p.leaves += e.kernel->params.size();
      r.textures = std::uint32_t(p.textures.size());
      p.textures.insert(p.textures.end(), e.kernel->textures.begin(), e.kernel->textures.end());
      p.records.push_back(r);
    }
    f->groups_.push_back(std::move(p));
  }
  return f;
}

const FrameData::Prepared* FrameData::find(const ir::Hash& surfaces) const {
  const auto it = std::ranges::find(groups_, surfaces, &Prepared::hash);
  return it == groups_.end() ? nullptr : &*it;
}

}  // namespace palladion::render::exprnodes
