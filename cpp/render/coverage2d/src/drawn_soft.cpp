#include "palladion/render/coverage2d/drawn_soft.h"

#include <algorithm>
#include <array>
#include <exception>
#include <unordered_map>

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
    for (const uint32_t i : makers_[m].pictures) to[pictures_[i].of->name] = {ranges + m, pictures_[i].first};
}

namespace {
// What is to be drawn, each picture once, those that a content is painted by before it.
struct Wanted {
  struct One {
    std::shared_ptr<const LaterCells> of;
    std::shared_ptr<const scene::FrameDescription> frame;  // its content, on its cells
    uint32_t level;  // 0: its content reads none of these; else one more than the last of those that it does
  };
  const CpuResources& resources;
  SoftStore& soft;
  std::vector<One> all;
  std::unordered_map<ir::Hash, uint32_t, NameHash> known;  // 1 + its level; 0: not one of these

  uint32_t add(const std::shared_ptr<const PictureWords>& p) {
    if (const auto it = known.find(p->name); it != known.end()) return it->second;
    uint32_t& out = known[p->name] = 0;  // (a reference stays where it is when others come)
    auto of = std::dynamic_pointer_cast<const LaterCells>(p);
    if (!of) return out;
    const CellsJob& job = of->job;
    const auto by_kernel = [](const std::vector<Tap>& taps) { return taps.size() == 2 * ir::kSoftTaps + 1; };
    if (!job.kept || job.points || (job.mean.colour && job.mean.linear) || !by_kernel(job.along) || !by_kernel(job.across)) return out;
    try {
      auto frame = cells_frame(job, resources);
      uint32_t level = 0;
      if (std::ranges::any_of(job.content->draws, [](const scene::Draw2& d) { return scene::needs_pictures(d); }))
        for (const DrawnPicture& d : pictures_of(*frame, 0, int(job.width), int(job.height), resources, soft))
          for (const auto& w : d.picture.sources())
            if (w) level = std::max(level, add(w));
      all.push_back({std::move(of), std::move(frame), level});
      return out = level + 1;
    } catch (const std::exception&) {  // who makes it says why
      return out;
    }
  }
};
}  // namespace

std::shared_ptr<const DrawnSoft> DrawnSoft::make(const std::vector<std::shared_ptr<const PictureWords>>& all, const CpuResources& resources,
                                                 SoftStore& soft, bin::PathStore* paths) {
  Wanted wanted{resources, soft, {}, {}};
  for (const auto& p : all) wanted.add(p);
  std::ranges::stable_sort(wanted.all, {}, &Wanted::One::level);
  auto out = std::make_shared<DrawnSoft>();
  std::vector<std::vector<uint8_t>> named;  // by maker what its hash is of
  ResidentPlaces below, now;                // those of the levels before this one, and of this one too
  uint32_t level = 0, reads = 0;
  bool fresh = true;  // a level begins with a maker of its own
  uint64_t tiles = 0;
  size_t places = 0;
  std::array<uint64_t, 5> bytes{};
  for (const Wanted::One& one : wanted.all) {
    const CellsJob& job = one.of->job;
    if (one.level != level) level = one.level, below = now, reads = uint32_t(out->makers_.size()), fresh = true;
    Picture picture{one.of, {}, 0};
    bin::Upload& u = picture.upload;
    try {
      u = bin::build(*one.frame, 0, int(job.width), int(job.height), resources, tier0::kFlattenTolerance, paths, true, &soft, &below, nullptr, true, {}, false,
                     bin::See::Never);
    } catch (const std::exception&) {
      continue;
    }
    if (!u || u.paints.places.size() > parts::kMostPlaces) continue;
    u.constants[C_CELLS] = 1;
    const uint64_t own = regions::overlay_tiles(job.width, job.height);
    const std::array<uint64_t, 5> lists{u.draws.size() * sizeof(bin::Draw) + 4 * u.table_words(), 4ull * u.path_words, 4ull * u.bounds.work_words,
                                        4ull * u.bounds.report_words, 4ull * u.bounds.cover_words};
    bool room = !fresh && tiles + own <= kMostSoftTiles && places + u.paints.places.size() <= parts::kMostPlaces;
    for (size_t k = 0; room && k < lists.size(); ++k) room = bytes[k] + lists[k] <= kMostSoftSlot;
    if (!room) out->makers_.push_back({{}, reads, 0, {}}), named.emplace_back(), tiles = places = 0, bytes = {}, fresh = false;
    tiles += own, places += u.paints.places.size();
    for (size_t k = 0; k < lists.size(); ++k) bytes[k] += lists[k];
    Maker& by = out->makers_.back();
    picture.first = by.bytes;
    now[one.of->name] = {uint32_t(out->makers_.size() - 1), picture.first};
    by.bytes = (by.bytes + 4 * uint64_t(one.of->words) + 255) & ~uint64_t(255);
    named.back().insert(named.back().end(), one.of->name.bytes.begin(), one.of->name.bytes.end());
    by.pictures.push_back(uint32_t(out->pictures_.size()));
    out->pictures_.push_back(std::move(picture));
  }
  for (size_t m = 0; m < named.size(); ++m) out->makers_[m].hash = ir::blake3({named[m].data(), named[m].size()});
  return out->makers_.empty() ? nullptr : out;
}

}  // namespace palladion::render::coverage2d
