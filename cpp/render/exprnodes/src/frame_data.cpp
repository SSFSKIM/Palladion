#include "palladion/render/exprnodes/frame_data.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "palladion/render/shapes/groups.h"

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

std::array<std::uint32_t, expr::abi::kJobWords> patches_record(const scene::Kernel& k, const StreamsLayout& l, std::uint64_t offset, std::uint32_t step, std::uint32_t places) {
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

/// What engine.bend works out of a group of meshes, or engine.forms of one.
static FrameData::Prepared bends_of(const scene::Scene3& s, const shapes::Group& g, const Package* package) {
  namespace abi = expr::abi;
  FrameData::Prepared p;
  p.hash = shapes::group_hash(s, g), p.bytes = g.bytes;
  std::vector<Record> records;  // beside `p.entries`, until those are in order
  for (const shapes::Member& m : g.members) {
    if (m.again) continue;
    const scene::Draw3& draw = s.draw(m.draw);
    const scene::Kernel& k = draw.shape->bend;
    const shapes::Member& rest = g.rest[m.rest];
    const std::uint32_t value = shapes::value_of(draw), leaves = leaf_steps(k);
    for (std::uint32_t step = 0; step < m.layout.steps; ++step) {
      auto made = std::make_unique<scene::Kernel>();
      scene::Kernel& one = *made;
      p.steps.push_back(std::move(made));
      one.kernel = k.kernel, one.outputs = k.outputs, one.leaf_count = k.leaf_count;
      // Of leaves of another count than that the evaluator is given none, and says so.
      if (const std::size_t from = leaves > 1 ? std::size_t(step) * k.leaf_count : 0; from + k.leaf_count <= k.params.size()) one.params.assign(k.params.begin() + std::ptrdiff_t(from), k.params.begin() + std::ptrdiff_t(from + k.leaf_count));
      StreamsLayout l;
      l.steps = 1, l.count = m.forms * m.layout.vertices;
      p.entries.push_back({.surface = package ? package->find(k.kernel, k.outputs, 3) : nullptr, .kernel = &one, .layout = l, .offset = m.offset, .leaves = std::span(one.params), .step = step, .formed = g.formed ? draw.shape.get() : nullptr});
      Record& r = records.emplace_back();
      const std::uint32_t to = std::uint32_t((m.offset + m.layout.vertices_at(step)) / 4);
      r.job[abi::kJobCount] = l.count, r.job[abi::kJobMode] = abi::kModePlaces, r.job[abi::kJobOutA] = to, r.job[abi::kJobOutF] = r.job[abi::kJobOutS] = abi::kNoRegion;
      r.job[abi::kJobPlacesValues] = shapes::sampled_value(value) ? rest.layout.values_at() : value == shapes::kNoValue ? 0 : value - scene::kRestPlace;
      r.job[abi::kJobPlacesStride] = shapes::sampled_value(value) ? 1 : abi::kStreamFloats;
      r.job[abi::kJobPlacesValuesTo] = m.layout.valued ? to + m.layout.values_at() : abi::kNoRegion;
      r.job[abi::kJobPlacesRestTo] = m.layout.rested ? to + m.layout.rest_at() : abi::kNoRegion;
      if (g.formed) r.job[abi::kJobPlacesPoints] = m.layout.vertices, r.job[abi::kJobPlacesForm] = std::uint32_t(m.layout.bytes() / 4);
      r.uv = std::uint32_t((rest.offset + rest.layout.vertices_at(std::min(step, rest.layout.steps - 1))) / 4);
    }
  }
  std::vector<std::uint32_t> order(p.entries.size());
  for (std::uint32_t i = 0; i < order.size(); ++i) order[i] = i;
  std::ranges::stable_sort(order, {}, [&](std::uint32_t i) { return p.entries[i].surface ? p.entries[i].surface->kernel : 0; });
  std::vector<FrameData::Entry> entries;
  for (const std::uint32_t i : order) {
    Record r = records[i];
    r.main = std::uint32_t(main_groups(p.entries[i].layout)), r.first[0] = std::uint32_t(p.units[0]);
    p.units[0] += r.main, p.leaves += g.formed ? 0 : p.entries[i].kernel->params.size();
    entries.push_back(p.entries[i]), p.records.push_back(r);
  }
  p.entries = std::move(entries);
  return p;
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
    p.cut = g.patches;
    std::uint64_t words = 0, places = 0;  // of the surface at hand
    for (const Member& m : g.members) {
      if (m.again) continue;
      const scene::Draw3& draw = d.scene3->draw(m.draw);
      const scene::Kernel& k = draw.kernel;
      const Surface* const surface = f->package_ ? f->package_->find(k.kernel, outputs_of(draw, m)) : nullptr;
      if (m.layout.patches && m.of == Member::Of::Itself) {
        words = p.patch_words, places = p.places;
        p.patches.push_back(k.patches);
        p.patch_words += k.patches->words.size(), p.places += 2ull * m.layout.count;
      }
      const Entry own{surface, &k, m.layout, m.offset, std::span(k.params)};
      for (std::uint32_t side = 0; side <= m.layout.sides() && !m.layout.patches; ++side) p.entries.push_back(own), p.entries.back().side = side;
      for (std::uint32_t step = 0, steps = m.layout.steps; step < steps && m.layout.patches; ++step)
        p.entries.push_back({surface, &k, m.layout, m.offset, std::span(k.params).subspan(k.params.size() / steps * step, k.params.size() / steps), step, words, places, m.of != Member::Of::Itself});
    }
    std::ranges::stable_sort(p.entries, {}, [](const Entry& e) { return e.surface ? e.surface->kernel : 0; });
    for (Entry& e : p.entries) {
      Record r;
      if (p.cut) {
        r.job = patches_record(*e.kernel, e.layout, e.offset, e.step, e.beside ? 0 : kPlacesShares | (e.step ? 0 : kPlacesValues));
        r.uv = std::uint32_t(e.places), r.patches = std::uint32_t(e.words);
      } else {
        r.job = job_record(*e.kernel, e.layout, e.offset, e.side);
      }
      r.main = std::uint32_t(main_groups(e.layout)), r.seam = e.layout.seam_words;
      r.first_folds = std::uint32_t(p.fold_units);
      if (const std::uint64_t units = fold_extent(e.layout, e.side)) {
        p.fold_units += units, e.folds_at = std::uint32_t(p.folds.size());
        put_folds(p.folds, e.surface, *e.kernel, e.layout);
      }
      for (int axis = 0; axis < 2; ++axis) {
        r.first[axis] = std::uint32_t(p.units[axis]);
        p.units[axis] += extent(axis ? Pass::Fixup : Pass::Evaluate, e.layout, e.side) / (p.cut ? e.layout.steps : 1);
      }
      p.leaves += e.leaves.size();
      if (!p.cut) {
        r.textures = std::uint32_t(p.textures.size());
        p.textures.insert(p.textures.end(), e.kernel->textures.begin(), e.kernel->textures.end());
      }
      p.records.push_back(r);
    }
    f->groups_.push_back(std::move(p));
  }
  for (const shapes::Group& g : shapes::groups_of(*d.scene3))
    if (g.bent()) f->groups_.push_back(bends_of(*d.scene3, g, f->package_.get()));
  return f;
}

const FrameData::Prepared* FrameData::find(const ir::Hash& surfaces) const {
  const auto it = std::ranges::find(groups_, surfaces, &Prepared::hash);
  return it == groups_.end() ? nullptr : &*it;
}

}  // namespace palladion::render::exprnodes
