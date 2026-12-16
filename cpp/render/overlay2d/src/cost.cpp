#include "palladion/render/overlay2d/cost.h"

#include <algorithm>

namespace palladion::render::overlay2d {

namespace {

struct TileWork {
  std::uint64_t commands = 0, data_words = 0;
};

TileWork tile_work(const tier0::StripBuffer& s, std::uint32_t tile) {
  TileWork w;
  const std::uint32_t start = s.tiles[std::size_t(tile) * tier0::kTileWords];
  const std::uint32_t count = s.tiles[std::size_t(tile) * tier0::kTileWords + 1];
  w.commands = count;
  for (std::uint32_t k = 0; k < count; ++k) {
    const std::uint32_t w0 = s.commands[2 * std::size_t(start + k)];
    const std::uint32_t op = w0 & 15u, x0 = (w0 >> 4) & 63u, x1 = (w0 >> 10) & 63u;
    const std::uint64_t cols = x1 >= x0 ? x1 - x0 + 1 : 0;
    if (op == tier0::kOpMask) w.data_words += cols * tier0::kTileRows * 2;
    else if (op == tier0::kOpAlpha) w.data_words += cols * 2;
  }
  return w;
}

/// The list's counts; a group is `tpg` consecutive entries of the list, as the kernel's workgroup takes them.
ListWork list_work(const tier0::StripBuffer& s, const std::vector<std::uint32_t>& list, std::uint32_t tpg) {
  ListWork l;
  l.tiles = std::uint32_t(list.size());
  l.groups = (l.tiles + tpg - 1) / tpg;
  for (std::uint32_t g = 0; g < l.groups; ++g) {
    TileWork group;
    for (std::uint32_t k = g * tpg; k < std::min<std::uint32_t>(l.tiles, (g + 1) * tpg); ++k) {
      const TileWork w = tile_work(s, list[k]);
      group.commands += w.commands;
      group.data_words += w.data_words;
    }
    l.commands += group.commands;
    l.data_words += group.data_words;
    l.worst_commands = std::max(l.worst_commands, group.commands);
    l.worst_data_words = std::max(l.worst_data_words, group.data_words);
  }
  return l;
}

}  // namespace

Work work_of(const tier0::StripBuffer& s) {
  Work w;
  w.tiles_per_group = std::uint32_t(std::max(1, 64 / std::max(1, s.wide_w)));
  w.simple = list_work(s, s.simple, w.tiles_per_group);
  w.complex = list_work(s, s.complex, w.tiles_per_group);
  return w;
}

std::vector<graph::Count> counts(const Work& w) {
  const auto worst_one = [](std::uint32_t groups) { return std::optional<std::uint64_t>(groups ? 1 : 0); };
  return {
      {kGroups, std::uint64_t(w.simple.groups) + w.complex.groups, std::nullopt},
      {kSimpleGroups, w.simple.groups, worst_one(w.simple.groups)},
      {kComplexGroups, w.complex.groups, worst_one(w.complex.groups)},
      {kSimpleCommands, w.simple.commands, w.simple.worst_commands},
      {kComplexCommands, w.complex.commands, w.complex.worst_commands},
      {kSimpleDataWords, w.simple.data_words, w.simple.worst_data_words},
      {kComplexDataWords, w.complex.data_words, w.complex.worst_data_words},
  };
}

std::vector<ListRange> chunk_ranges(const Work& w, std::uint64_t begin, std::uint64_t end) {
  std::vector<ListRange> out;
  const std::uint64_t tpg = w.tiles_per_group, simple = w.simple.groups;
  const auto add = [&](bool complex, std::uint64_t g0, std::uint64_t g1, std::uint32_t tiles) {
    if (g0 >= g1) return;
    const std::uint64_t first = g0 * tpg, last = std::min<std::uint64_t>(g1 * tpg, tiles);
    if (first < last) out.push_back({complex, std::uint32_t(first), std::uint32_t(last - first)});
  };
  add(false, begin, std::min(end, simple), w.simple.tiles);
  add(true, std::max(begin, simple) - simple, end > simple ? end - simple : 0, w.complex.tiles);
  return out;
}

Grid grid(std::uint32_t tiles, std::uint32_t tpg) {
  const std::uint32_t groups = (tiles + tpg - 1) / tpg;
  return {std::min(groups, 65535u), (groups + 65534u) / 65535u};
}

std::span<const CostRow> cost_rows() {
  // apple_tile, PROVISIONAL (not swept). The per-group term, from the mini's unvalidated every-frame Metal run at
  // 8b672ae23: W-math took 27 s over 250 frames; all of it put on the 120 4K frames (which only overstates) is 225 ms
  // a 4K frame; each frame's time holds at least three renders of the new chain (control, production, repeat), so
  // 75 ms; over a 4K frame's 32,400 groups (60 x 540 wide tiles at width 64) that is 2.3 us a group. The performance
  // record's mini takes (perf/baselines/c1-recomposition/takes/mini) give today's whole-frame GPU time at 1080p as
  // 0.525 to 0.663 ms, under 0.08 us a group; it has no 4K figure for the 2D resolve. The larger, doubled and rounded
  // up: 5 us a group. The fixed term is 100 us a dispatch, generous (the 1080p figure would bound it lower), doubled to
  // 200 us here: until N3's Cost::dispatches lands the lowering counts one fixed term a chunk, and a chunk that
  // crosses from the simple list into the complex one records two dispatches (each on today's grid, a list past
  // 65,535 groups being one dispatch's second grid row). No count terms: the commands and data words are inside the
  // per-frame time and the margin (counts() still gives them, for the calibrated row). Provisional until the timed
  // sweep's upper envelope, judged in an unvalidated timed run, calibrates it. A chunk holds up to (8 ms - 200 us) /
  // 5 us = 1,560 groups under the class default, 8 ms.
  // Cost::provenance (Provisional) goes here once N3's field lands.
  // Cost::dispatches = 2 goes here once N3's field lands, and the fixed term goes back to 100 us a dispatch.
  static const graph::Cost apple{graph::Cost::Fs::fs(200'000'000'000), graph::Cost::Fs::fs(5'000'000'000), {}};  // femtoseconds
  // vulkan_core holds no bound by default; a preset that sets dispatch_ns there takes a fixture's row in tests.
  static const CostRow rows[] = {{gpu::DeviceClass::AppleTile, apple}, {gpu::DeviceClass::VulkanCore, std::nullopt}};
  return rows;
}

std::optional<graph::Cost> declared_cost(std::span<const CostRow> rows, gpu::DeviceClass device_class) {
  for (const CostRow& r : rows)
    if (r.device_class == device_class) return r.cost;
  return std::nullopt;
}

}  // namespace palladion::render::overlay2d
