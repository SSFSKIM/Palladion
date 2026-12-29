#include "front_cost.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

#include "palladion/graph/registry.h"
#include "palladion/render/coverage2d/streams.h"

namespace palladion::render::coverage2d::parts {
namespace {

using graph::Cost;
using graph::Count;
using U = uint32_t;

constexpr char kFrontDraws[] = "draws", kPathTiles[] = "path_tiles", kSegments[] = "segments", kFrontTiles[] = "frame_tiles", kDeepTiles[] = "deep_tiles";
// By kernel, the nanoseconds of its longest dispatch on apple_tile.
struct Name {
  Kernel kernel;
  const char* name;
};
constexpr Name kTimes[] = {{BinDraws, "draws_ns"}, {BinPrep, "bases_ns"}, {BinCurves, "chords_ns"}, {BinCount, "count_ns"}, {BinRows, "rows_ns"}, {BinScan, "offsets_ns"},
                           {BinPlace, "place_ns"}, {Records, "records_ns"}, {FineOne, "tiles_ns"}, {FineBatch, "batches_ns"}, {FineAny, "any_ns"}, {FlatIds, "flat_ids_ns"},
                           {FoldTiles, "fold_ns"}, {FoldDeep, "fold_deep_ns"}, {FoldAny, "fold_any_ns"}, {CoverDraws, "cover_ns"}, {CoverPixels, "pixels_ns"}, {CoverDeep, "cover_deep_ns"},
                           {LayTiles, "lay_ns"}, {Edged, "levels_ns"}, {PackLayer, kPackTime}};
constexpr uint64_t kFixedNs = 200'000;  // a dispatch of little, by a GPU that was idle

constexpr uint32_t kFoldedAtOnce = 64;  // the entries of a tile that coverage2d_fold.slang takes, MOST_ENT

uint64_t tiles_of(const bin::Upload& u) { return uint64_t(u.constants[C_TX]) * u.constants[C_TY]; }
uint64_t drawn_tiles(const bin::Upload& u) {
  const U* w = &u.constants[C_WINDOW];
  return w[2] ? uint64_t(w[2] - w[0]) * (w[3] - w[1]) : tiles_of(u);
}

// Whether a pass is recorded in parts: those that go through tiles, or lists of them.
constexpr bool listed(Kernel k) { return (k >= Records && k < PicturePlaces) || k == FoldAny; }
// What a kernel's groups take together, and the longest of them alone.
struct Work {
  uint64_t all = 0, one = 0;
};
Work work(Kernel k, const bin::Upload& u) {
  const auto& b = u.bounds;
  const uint64_t tiles = tiles_of(u), drawn = drawn_tiles(u), met = b.incidences, edged = b.edged, deep = b.max_entries, segments = b.max_tile_segments;
  switch (k) {
    case BinDraws: return {2 * (b.path_tiles + tiles) / 5 + 4 * u.draws.size()};
    case BinPrep: return {10 * u.draws.size()};
    case BinCurves: return {b.verbs + b.chords / 4};
    case BinCount: return {7 * uint64_t(b.chords) / 5 + 2 * met / 5 + 1'000 * (b.max_incidences + b.max_row_visits)};
    case BinRows: return {b.path_tiles / 2 + 500 * b.max_width};
    case BinScan: return {6 * tiles};
    case BinPlace: return {11 * uint64_t(b.chords) / 5 + 2 * met / 5 + b.path_tiles / 3 + 3'000 * (b.max_incidences + b.max_row_visits)};
    // A tile of solids alone finds each in turn among the rest, 64 tiles a group.
    case Records: return {10 * tiles + b.rank_pairs / 10, 130 * deep * std::min(deep, b.path_tiles - std::min<uint64_t>(edged, b.path_tiles))};
    case FlatIds: return {60 * tiles + 8 * b.path_tiles};
    case FineOne: return {std::min(190 * drawn + 5 * b.path_tiles + 190 * edged + 2 * b.edge_pixels + 10 * met, 5'000 * drawn), 30'000};
    case FineBatch: return {350 * edged + 3 * b.edge_pixels + 8 * met + (deep > G2_MAX_FLAT ? 70 * b.path_tiles : 0), 1'000'000 + 12'000 * deep};
    case FineAny: return {1'100 * edged + 80 * met, 1'200'000 + 25'000 * deep + 2'300 * segments};
    case FoldTiles: return {45 * tiles + 14 * b.path_tiles};
    case FoldDeep: return deep > kFoldedAtOnce ? Work{16 * tiles + 70 * b.path_tiles + b.rank_pairs / 4, 20'000 * deep} : Work{16 * tiles};
    // One lane folds the ordered entries, a group a tile. On an M2 Pro, heaps of 520 to 900 entries (four corners,
    // held, radius .5 px), the least of 5 to 11 trials: 2.1 to 4.0 ms for one tile, 1.8 to 2.3 ms for 8 to 32.
    // Count the deepest separately; allow only ten groups in parallel for the rest (at least eight words an entry).
    case FoldAny: return {40'000 * uint64_t(b.deep_tiles) + 150 * uint64_t(b.room_words), b.deep_tiles ? 40'000 + 12'000 * deep : 0};
    case CoverDraws: return {75 * b.covers + 6 * met};
    case CoverPixels: return {2 * uint64_t(b.pixels) / 3, 100'000};
    case CoverDeep: return {25 * met + 5 * b.covers, 4'800 * segments};
    case LayTiles: return {35 * b.held + 9 * uint64_t(b.step_words) / 5 + b.pixels / 16, 1'500 * deep};
    case Edged: return {250 * b.held + 180 * b.steps_weight + 2 * b.pixels, 1'500'000 + 50'000 * b.max_steps_weight};
    case PackLayer: return {220 * drawn};
    default: return {};
  }
}

}  // namespace

Timed timed(Kernel kernel, const bin::Upload& upload) {
  const Work w = work(kernel, upload);
  Timed t;
  // The list is dealt out in turns, so the parts are alike but for their dearest tiles. Where one of those takes long by
  // itself, less is left for a part's others, down to half; not before, since each part passes over the others' groups,
  // about 13 ns for one.
  constexpr uint64_t want = graph::kAppleTileDispatchNs;
  const uint64_t part = std::clamp(2 * want - std::min(w.one, 2 * want), want / 2, want);
  if (listed(kernel)) t.parts = U(std::clamp<uint64_t>((w.all + part - 1) / part, 1, kMostParts));
  if (kernel == FoldAny) t.parts = std::min(t.parts, std::max(1u, upload.bounds.deep_tiles));
  t.ns = kFixedNs + w.all / t.parts + w.one;
  return t;
}
const char* too_long(const bin::Upload& u) {
  for (const auto& [kernel, name] : kTimes)
    if ((u.folds || kernel < FoldTiles || kernel == PackLayer) && timed(kernel, u).ns > graph::kAppleTileHardDispatchNs) return name;
  return nullptr;
}

// On vulkan_core guesses: about twice the least times of the densest illustration frame on the L4 at held clocks (2026-12-22,
// g-dispatch.md).
//
// On apple_tile what `work` says for the upload, a count of nanoseconds a kernel. It was measured on an M2 Pro (macOS 27.0,
// Metal 4, without the validation layers) on 2026-12-26 by pld-n5-compose-times and pld-n5-layer-make: each kernel's least
// time, over whole frames at 1080p and 4K (the illustration of 10,000 draws, one of 60,000, a page of mathematics, a
// landscape of 970 draws, gradients, clips, masks and groups, 24 draws in each kind of paint), over the landscape's layers as
// cards, lying in the frame, on a plane and on a floor, and over what makes one kernel slow alone (lines of up to 15,000
// points inside 40 pixels, up to 500 shapes over one another in a tile). The figures lie above all of those by a fifth or
// more, and far above most: what a tile holds is known only by bounds. A kernel's second figure is for one tile, which no
// parts make shorter: a frame of a few deep tiles takes as long as the deepest. BinCount and BinPlace lie at twice their
// median or more, by a run of 2026-12-30 with the chords of strokes' sides among theirs: 256 moving curves, their hidden
// parts left out, took them up to 1.34 and 1.84 ns a chord, all told.
Cost price(Kernel k, gpu::DeviceClass device_class, std::optional<U> parts) {
  const bool apple = device_class == gpu::DeviceClass::AppleTile;
  const auto cost = [&](uint64_t fixed_ns, uint64_t unit_ps, std::vector<std::pair<const char*, uint64_t>> counts) {
    Cost c;
    c.fixed = Cost::Fs::fs(fixed_ns * 1'000'000);
    c.unit = Cost::Fs::fs(unit_ps * 1'000);
    for (const auto& [name, ps] : counts) c.counts.push_back({name, Cost::Fs::fs(ps * 1'000)});
    if (listed(k)) c.dispatches = parts.value_or(apple ? kMostParts : 1);
    if (k == Edged) c.dispatches *= V_ARGS + 10;
    if (k == MakeForm) c.dispatches = c.dispatches * MADE_CLASSES + 1;
    if (k == JoinTiles) c.dispatches *= 2;
    return c;
  };
  if (apple) {
    if (k == GatherReport) return cost(kFixedNs, 0, {});
    return cost(0, 0, {{std::ranges::find(kTimes, k, &Name::kernel)->name, 1'000}});
  }
  switch (k) {
    case BinDraws: return cost(4'000, 6'000, {});
    case BinPrep: return cost(4'000, 0, {{kFrontDraws, 1'000}});
    case BinCurves: return cost(4'000, 20'000, {});
    case BinCount: return cost(4'000, 40'000, {});
    case BinRows: return cost(4'000, 20'000, {{kPathTiles, 300}});
    case BinScan: return cost(4'000, 0, {{kFrontTiles, 4'000}});
    case BinPlace: return cost(4'000, 40'000, {{kPathTiles, 300}});
    case Records: return cost(4'000, 0, {{kFrontTiles, 1'000}});
    case FineOne: return cost(8'000, 0, {{kFrontTiles, 5'000}, {kSegments, 3'000}});
    case FineBatch: return cost(16'000, 0, {});
    case FineAny: return cost(16'000, 0, {});
    case FlatIds: return cost(4'000, 0, {{kFrontTiles, 28'000}});
    case FoldTiles: return cost(4'000, 0, {{kFrontTiles, 10'000}});
    case FoldDeep: return cost(4'000, 0, {{kFrontTiles, 1'000}});
    case FoldAny: return cost(4'000, 0, {{kDeepTiles, 1'000'000}});
    case CoverDraws:
    case CoverPixels:
    case CoverDeep: return cost(8'000, 0, {{kFrontTiles, 5'000}, {kSegments, 3'000}});
    case GatherReport: return cost(4'000, 0, {});
    case PackLayer: return cost(8'000, 0, {{kFrontTiles, 10'000}});
    case LayTiles: return cost(8'000, 0, {{kFrontTiles, 10'000}});
    case MakeForm:
    case JoinTiles:
    case Edged: return cost(16'000, 0, {{kFrontTiles, 60'000}});
    default: break;
  }
  throw std::logic_error("coverage2d: no such kernel");
}

std::vector<Count> front_counts(const bin::Upload& u) {
  const auto& b = u.bounds;
  const auto axis = [](const char* name, U n) { return Count{name, n, 1}; };
  std::vector<Count> out{axis(kDrawGroups, b.groups[0]), axis(kVerbGroups, b.groups[2]), axis(kChordGroups, b.groups[3]),
                         axis(kRowGroups, b.groups[4]), axis(kPlaceGroups, b.groups[6]),
                         {kFrontDraws, u.draws.size(), std::nullopt},
                         {kPathTiles, b.path_tiles, std::min<uint64_t>(b.path_tiles, 64ull * b.max_width)},
                         {kSegments, b.incidences, std::nullopt},
                         {kFrontTiles, tiles_of(u), std::nullopt},
                         {kDeepTiles, b.deep_tiles, std::nullopt}};
  for (const auto& [kernel, name] : kTimes) out.push_back({name, timed(kernel, u).ns, std::nullopt, true});
  gather_counts(out, u.paints);
  return out;
}
void join_counts(std::vector<Count>& all, const std::vector<Count>& of) {
  if (all.empty()) all = of;
  else
    for (size_t k = 0; k < of.size(); ++k) {
      all[k].total = all[k].per_dispatch ? std::max(all[k].total, of[k].total) : all[k].total + of[k].total;
      all[k].worst = std::max(all[k].worst, of[k].worst);
    }
}

}  // namespace palladion::render::coverage2d::parts
