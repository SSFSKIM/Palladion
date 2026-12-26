#include "palladion/render/exprnodes/frame_data.h"

#include <algorithm>
#include <bit>

namespace palladion::render::exprnodes {

std::array<std::uint32_t, expr::abi::kJobWords> job_record(const scene::Kernel& k, const StreamsLayout& l, std::uint64_t offset) {
  namespace abi = expr::abi;
  const auto at = [&](std::uint64_t region) { return std::uint32_t((offset + region) / 4); };
  std::array<std::uint32_t, abi::kJobWords> job{};
  job[abi::kJobCount] = l.count;
  job[abi::kJobMode] = abi::kModeGrid;
  job[abi::kJobGridU] = k.u_samples;
  job[abi::kJobGridV] = k.v_samples;
  job[abi::kJobU0] = std::bit_cast<std::uint32_t>(k.domain[0]);
  job[abi::kJobU1] = std::bit_cast<std::uint32_t>(k.domain[1]);
  job[abi::kJobV0] = std::bit_cast<std::uint32_t>(k.domain[2]);
  job[abi::kJobV1] = std::bit_cast<std::uint32_t>(k.domain[3]);
  job[abi::kJobSurface] = 1;
  job[abi::kJobLeafStride] = l.steps > 1 ? k.leaf_count : 0;
  job[abi::kJobOutA] = at(l.draw_offset(0));
  job[abi::kJobOutB] = abi::kNoRegion;
  job[abi::kJobOutF] = at(l.flags_offset(0));
  job[abi::kJobOutI] = at(l.index_offset(0));
  job[abi::kJobOutS] = l.seam_words != 0 ? at(l.seam_offset(0)) : abi::kNoRegion;
  return job;
}

std::array<std::uint32_t, expr::abi::kJobWords> job_record(const scene::Kernel& k, const StreamsLayout& l, std::uint64_t offset, std::uint32_t step, std::uint32_t places) {
  namespace abi = expr::abi;
  auto job = job_record(k, l, offset);
  const auto at = [&](std::uint64_t region) { return std::uint32_t((offset + region) / 4); };
  job[abi::kJobMode] = abi::kModePoints;
  job[abi::kJobLeafStride] = 0;
  job[abi::kJobOutA] = at(l.draw_offset(step)), job[abi::kJobOutF] = at(l.flags_offset(step)), job[abi::kJobOutI] = at(l.index_offset(step));
  static_assert(kJobPlaces < abi::kJobWords && kJobPlaces > abi::kJobOutS);
  job[kJobPlaces] = places;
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
    p.cut = g.patches;
    std::uint64_t words = 0, places = 0;  // of the surface at hand
    for (const Member& m : g.members) {
      if (m.again) continue;
      const scene::Draw3& draw = d.scene3->draw(m.draw);
      const scene::Kernel& k = draw.kernel;
      const Surface* const surface = f->package_ ? f->package_->find(k.kernel, outputs_of(draw, m)) : nullptr;
      const std::uint32_t apart = m.layout.patches ? m.layout.steps : 1;
      if (m.layout.patches && !m.value) {
        words = p.patch_words, places = p.places;
        p.patches.push_back(k.patches);
        p.patch_words += k.patches->words.size(), p.places += 2ull * m.layout.count;
      }
      for (std::uint32_t step = 0; step < apart; ++step)
        p.entries.push_back({surface, &k, m.layout, m.offset, std::span(k.params).subspan(k.params.size() / apart * step, k.params.size() / apart), step, words, places, m.value});
    }
    std::ranges::stable_sort(p.entries, {}, [](const Entry& e) { return e.surface ? e.surface->kernel : 0; });
    for (const Entry& e : p.entries) {
      Record r;
      if (p.cut) {
        r.job = job_record(*e.kernel, e.layout, e.offset, e.step, e.number ? 0 : kPlacesShares | (e.step ? 0 : kPlacesValues));
        r.uv = std::uint32_t(e.places), r.patches = std::uint32_t(e.words);
      } else {
        r.job = job_record(*e.kernel, e.layout, e.offset);
      }
      r.main = std::uint32_t(main_groups(e.layout)), r.seam = e.layout.seam_words;
      for (int axis = 0; axis < 2; ++axis) {
        r.first[axis] = std::uint32_t(p.units[axis]);
        p.units[axis] += extent(axis ? Pass::Fixup : Pass::Evaluate, e.layout) / (p.cut ? e.layout.steps : 1);
      }
      p.leaves += e.leaves.size();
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
