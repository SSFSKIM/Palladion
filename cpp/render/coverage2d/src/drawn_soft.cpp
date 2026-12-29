#include "palladion/render/coverage2d/drawn_soft.h"

#include <algorithm>
#include <array>
#include <exception>
#include <unordered_map>
#include <unordered_set>

#include "node_parts.h"
#include "palladion/ir/soft_reach.h"
#include "palladion/render/tier0/strips.h"

namespace palladion::render::coverage2d {

const DrawnSoft::Maker* DrawnSoft::find(const ir::Hash& hash) const {
  const auto it = std::ranges::find(makers_, hash, &Maker::hash);
  return it == makers_.end() ? nullptr : &*it;
}
void DrawnSoft::places(uint32_t ranges, ResidentPlaces& to) const {
  for (uint32_t m = 0; m < makers_.size(); ++m)
    for (const uint32_t i : makers_[m].pictures)
      for (const Picture::Made& made : pictures_[i].made) to[made.of->name] = {ranges + m, made.first};
}

struct DrawnSoft::One {
  ir::Hash name;     // the content's, on these cells; of a softened one its own
  CellsJob content;  // the same
  std::vector<std::shared_ptr<const LaterCells>> of;
  std::shared_ptr<const scene::FrameDescription> frame;  // null: it is softened from another
  uint32_t level;  // 0: its content reads none of these; else one more than the last of those that it does
  bool asked = false;            // the frame reads one of it, and not another of these alone
  std::vector<ir::Hash> inside;  // what its content is painted by, or the sharper one
};
// What is to be drawn, each picture once, those that a content is painted by before it.
struct DrawnSoft::Wanted {
  const CpuResources& resources;
  SoftStore& soft;
  std::vector<One> all;
  std::unordered_map<ir::Hash, uint32_t, NameHash> known;  // of a picture 1 + its level; 0: not one of these
  struct Of {
    uint32_t at = UINT32_MAX;  // in `all`; none: not one of these
    uint32_t level = 0;
  };
  std::unordered_map<ir::Hash, Of, NameHash> contents;

  uint32_t add(const std::shared_ptr<const PictureWords>& p) {
    if (const auto it = known.find(p->name); it != known.end()) return it->second;
    uint32_t& out = known[p->name] = 0;  // (a reference stays where it is when others come)
    auto of = std::dynamic_pointer_cast<const LaterCells>(p);
    if (!of) return out;
    const CellsJob& job = of->job;
    if (job.sharper) {
      if (!job.kept || job.along.size() > 2 * CellsJob::kMostPairs || job.across.size() > 2 * CellsJob::kMostPairs) return out;
      const auto from = soft.later(CellsJob(*job.sharper), resources);
      const uint32_t level = add(from);
      if (!level) return out;
      all.push_back({p->name, job, {std::move(of)}, nullptr, level, false, {from->name}});
      return out = level + 1;
    }
    if (!passes_blur(job)) return out;
    CellsJob content = job.content_alone();
    const ir::Hash name = content.name();
    auto found = contents.find(name);
    if (found == contents.end()) {
      const Of made = lay(name, std::move(content));
      found = contents.insert_or_assign(name, made).first;
    }
    if (found->second.at == UINT32_MAX) return out;
    all[found->second.at].of.push_back(std::move(of));
    return out = found->second.level + 1;
  }
  Of lay(const ir::Hash& name, CellsJob job) {
    // What the frame loop alone draws, in textures of its own: who makes the cells refuses it by name. And what lies on a plane, which only a
    // card's kernels know: the CPU draws it.
    if (std::ranges::any_of(job.content->draws, [](const scene::Draw2& d) { return scene::shader_of(d) || (d.picture && d.picture->view) || (d.rest && d.rest->plane); })) return {};
    try {
      auto frame = cells_frame(job, resources);
      uint32_t level = 0;
      std::vector<ir::Hash> inside;
      if (std::ranges::any_of(job.content->draws, [](const scene::Draw2& d) { return scene::needs_pictures(d); }))
        for (const DrawnPicture& d : pictures_of(*frame, 0, int(job.width), int(job.height), resources, soft))
          for (const auto& w : d.picture.sources())
            if (w) level = std::max(level, add(w)), inside.push_back(w->name);
      all.push_back({name, std::move(job), {}, std::move(frame), level, false, std::move(inside)});
      return {uint32_t(all.size() - 1), level};
    } catch (const std::exception&) {  // who makes it says why
      return {};
    }
  }
};

std::shared_ptr<const DrawnSoft> DrawnSoft::make(const std::vector<std::shared_ptr<const PictureWords>>& all, const CpuResources& resources,
                                                 SoftStore& soft, bin::PathStore* paths, uint64_t most) {
  Wanted wanted{resources, soft, {}, {}, {}};
  std::unordered_set<ir::Hash, NameHash> names;
  for (const auto& p : all) wanted.add(p), names.insert(p->name);
  const auto any = [](const One& one, const auto& names) { return std::ranges::any_of(one.of, [&](const auto& p) { return names.contains(p->name); }); };
  for (One& one : wanted.all) one.asked = any(one, names);
  std::ranges::stable_sort(wanted.all, {}, [](const One& one) { return 2 * one.level + !one.frame; });
  for (;;) {
    auto out = lay_out(wanted.all, resources, soft, paths, std::min(most, kMostSoftSlot));
    // One that the passes refuse is the CPU's, with all that is in it: what only it reads is then not drawn here.
    std::unordered_set<ir::Hash, NameHash> drawn, read;
    for (const Picture& p : out->pictures_)
      for (const Picture::Made& made : p.made) drawn.insert(made.of->name);
    const size_t before = wanted.all.size();
    for (size_t i = before; i-- > 0;) {  // the outer ones first
      const One& one = wanted.all[i];
      if (any(one, drawn) && (one.asked || any(one, read))) read.insert(one.inside.begin(), one.inside.end());
      else wanted.all.erase(wanted.all.begin() + ptrdiff_t(i));
    }
    if (out->pictures_.size() == wanted.all.size()) return out->makers_.empty() ? nullptr : out;
  }
}

std::shared_ptr<DrawnSoft> DrawnSoft::lay_out(std::span<const One> all, const CpuResources& resources, SoftStore& soft, bin::PathStore* paths, uint64_t most) {
  auto out = std::make_shared<DrawnSoft>();
  std::vector<std::vector<uint8_t>> named;  // by maker what its hash is of
  ResidentPlaces below, now;                // those of the levels before this one, and of this one too
  uint32_t level = 0, reads = 0;
  bool fresh = true;  // a level begins with a maker of its own
  uint64_t tiles = 0;
  size_t places = 0;
  constexpr size_t kSlots = 10;
  std::array<uint64_t, kSlots> bytes{};
  const auto take = [&](Picture picture, const std::vector<std::shared_ptr<const LaterCells>>& of) {
    Maker& by = out->makers_.back();
    for (const auto& p : of) {
      picture.made.push_back({p, by.bytes});
      now[p->name] = {uint32_t(out->makers_.size() - 1), by.bytes};
      by.bytes = (by.bytes + 4 * uint64_t(p->words) + 255) & ~uint64_t(255), ++by.made;
      named.back().insert(named.back().end(), p->name.bytes.begin(), p->name.bytes.end());
    }
    by.pictures.push_back(uint32_t(out->pictures_.size()));
    out->pictures_.push_back(std::move(picture));
  };
  for (const One& one : all) {
    const CellsJob& job = one.content;
    if (one.level != level) level = one.level, below = now, reads = uint32_t(out->makers_.size()), fresh = true;
    Picture picture{job.width, job.height, {}, {}, 0, 0};
    if (!one.frame) {
      const auto from = below.find(one.inside.at(0));
      if (from == below.end()) continue;
      picture.maker = from->second.range, picture.from = from->second.offset;
      const uint64_t mid = uint64_t(job.width) * job.sharper->height * (job.mean.colour ? 8 : 4), cells = 4 * uint64_t(one.of[0]->words) + 256;
      if (std::max(mid, cells) > most) continue;
      const bool room = !fresh && out->makers_.back().softens && bytes[0] + mid + 256 <= most && bytes[1] + cells <= most;
      if (!room) out->makers_.push_back({{}, 0, reads, 0, {}, true}), named.emplace_back(), bytes = {}, fresh = false;
      bytes[0] += mid + 256, bytes[1] += cells;
      take(std::move(picture), one.of);
      continue;
    }
    bin::Upload& u = picture.upload;
    try {
      u = bin::build(*one.frame, 0, int(job.width), int(job.height), resources, tier0::kFlattenTolerance, paths, true, &soft, &below, nullptr, true, {}, false,
                     bin::See::Never);
    } catch (const std::exception&) {
      continue;
    }
    if (!u || u.paints.place_count() > parts::kMostPlaces) continue;
    u.constants[C_CELLS] = 1;
    const uint64_t own = regions::overlay_tiles(job.width, job.height);
    // The node's slots and its product (soft_places in front.cpp), each picture's bytes a multiple of 256.
    std::array<uint64_t, kSlots> lists{u.draws.size() * sizeof(bin::Draw) + 4 * u.table_words(), 4ull * u.path_words, 4ull * u.bounds.work_words,
                                       4ull * u.bounds.report_words, 4ull * u.bounds.cover_words, parts::places_bytes(u.paints), own * parts::kTilePixels,
                                       own * parts::kTileRecord, 0, 0};
    for (uint64_t& n : lists) n = (n + 255) & ~uint64_t(255);
    for (const auto& p : one.of) lists[8] += parts::half_blurred_bytes(p->job), lists[9] += (4 * uint64_t(p->words) + 255) & ~uint64_t(255);
    if (std::ranges::max(lists) > most) continue;  // by itself, too large for the device's buffers
    bool room = !fresh && !out->makers_.back().softens && tiles + own <= kMostSoftTiles && places + u.paints.place_count() <= parts::kMostPlaces;
    for (size_t k = 0; room && k < lists.size(); ++k) room = bytes[k] + lists[k] <= most;
    if (!room) out->makers_.push_back({{}, 0, reads, 0, {}, false}), named.emplace_back(), tiles = places = 0, bytes = {}, fresh = false;
    tiles += own, places += u.paints.place_count();
    for (size_t k = 0; k < lists.size(); ++k) bytes[k] += lists[k];
    take(std::move(picture), one.of);
  }
  for (size_t m = 0; m < named.size(); ++m) out->makers_[m].hash = ir::blake3({named[m].data(), named[m].size()});
  return out;
}

}  // namespace palladion::render::coverage2d
