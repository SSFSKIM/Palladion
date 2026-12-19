#include "palladion/render/overlay2d/cost.h"

#include <algorithm>
#include <limits>
#include <string>

namespace palladion::render::overlay2d {

namespace {

// Work counts saturate rather than wrap: a sum or product past 2^64 reads as the largest count, which only raises an
// estimate (and refuses where it is over the bound), never lowers one.
constexpr std::uint64_t kMost = std::numeric_limits<std::uint64_t>::max();
std::uint64_t sat_add(std::uint64_t a, std::uint64_t b) { return a > kMost - b ? kMost : a + b; }
std::uint64_t sat_mul(std::uint64_t a, std::uint64_t b) { return b && a > kMost / b ? kMost : a * b; }

struct TileWork {
  std::uint64_t commands = 0, data_words = 0;
  std::uint64_t thread_words = 0;  // the most words one of its threads reads (its busiest column's)
};

/// A tile's work, in one pass over its commands: a covered thread reads 2 words for each MASK or ALPHA command over
/// its column (cover(): the pixel's mask, or the column's coverage and point bits), so its busiest column's reads are
/// twice the most non-FILL commands over any one column, from a difference array over the tile's 64 columns.
TileWork tile_work(const tier0::StripBuffer& s, std::uint32_t tile) {
  TileWork w;
  const std::uint32_t start = s.tiles[std::size_t(tile) * tier0::kTileWords];
  const std::uint32_t count = s.tiles[std::size_t(tile) * tier0::kTileWords + 1];
  w.commands = count;
  std::int32_t edge[65] = {};
  bool read = false;
  for (std::uint32_t k = 0; k < count; ++k) {
    const std::uint32_t w0 = s.commands[2 * (std::size_t(start) + k)];
    const std::uint32_t op = w0 & 15u, x0 = (w0 >> 4) & 63u, x1 = (w0 >> 10) & 63u;
    if (x1 < x0 || (op != tier0::kOpMask && op != tier0::kOpAlpha)) continue;
    const std::uint64_t cols = x1 - x0 + 1;
    w.data_words = sat_add(w.data_words, sat_mul(cols, op == tier0::kOpMask ? tier0::kTileRows * 2 : 2));
    ++edge[x0];
    --edge[x1 + 1];
    read = true;
  }
  if (read) {
    std::int64_t over = 0, most = 0;
    for (int c = 0; c < 64; ++c) most = std::max(most, over += edge[c]);
    w.thread_words = std::uint64_t(most) * 2;
  }
  return w;
}

/// The list's counts; a group is `tpg` consecutive entries of the list, as the kernel's workgroup takes them.
ListWork list_work(const tier0::StripBuffer& s, std::span<const std::uint32_t> list, std::uint32_t tpg) {
  ListWork l;
  l.tiles = std::uint32_t(list.size());
  l.groups = std::uint32_t((std::uint64_t(l.tiles) + tpg - 1) / tpg);
  for (std::uint32_t g = 0; g < l.groups; ++g) {
    TileWork group;
    const std::uint64_t first = std::uint64_t(g) * tpg, end = std::min<std::uint64_t>(l.tiles, first + tpg);
    for (std::uint64_t k = first; k < end; ++k) {
      const TileWork w = tile_work(s, list[k]);
      group.commands = sat_add(group.commands, w.commands);
      group.data_words = sat_add(group.data_words, w.data_words);
      l.worst_tile_commands = std::max(l.worst_tile_commands, w.commands);
      l.worst_tile_data_words = std::max(l.worst_tile_data_words, w.data_words);
      l.worst_thread_data_words = std::max(l.worst_thread_data_words, w.thread_words);
    }
    l.commands = sat_add(l.commands, group.commands);
    l.data_words = sat_add(l.data_words, group.data_words);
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
  w.thread_commands = std::max(w.simple.worst_tile_commands, w.complex.worst_tile_commands);
  w.thread_data_words = std::max(w.simple.worst_thread_data_words, w.complex.worst_thread_data_words);
  return w;
}

ListWork range_work(const tier0::StripBuffer& s, const ListRange& r, std::uint32_t tpg) {
  const std::vector<std::uint32_t>& list = r.complex ? s.complex : s.simple;
  if (std::size_t(r.first) + r.count > list.size()) return {};
  return list_work(s, std::span<const std::uint32_t>(list).subspan(r.first, r.count), tpg);
}

std::string partition_error(const tier0::StripBuffer& s) {
  const std::uint64_t tiles = std::uint64_t(std::max(s.tiles_x, 0)) * std::uint64_t(std::max(s.tiles_y, 0));
  const std::uint64_t listed = std::uint64_t(s.simple.size()) + s.complex.size();
  const auto refuse = [&](const std::string& why) {
    return "overlay2d: the strips' simple and complex lists (" + std::to_string(s.simple.size()) + " + " +
           std::to_string(s.complex.size()) + " wide tiles) do not partition the raster's " + std::to_string(s.tiles_x) +
           " x " + std::to_string(s.tiles_y) + " = " + std::to_string(tiles) + ": " + why;
  };
  if (listed != tiles) return refuse("their sizes differ");
  std::vector<std::uint8_t> seen(tiles, 0);
  for (const std::vector<std::uint32_t>* list : {&s.simple, &s.complex})
    for (const std::uint32_t t : *list) {
      if (t >= tiles) return refuse("tile " + std::to_string(t) + " is outside the raster");
      if (seen[t]++) return refuse("tile " + std::to_string(t) + " is listed twice");
    }
  return {};
}

std::vector<graph::Count> counts(const Work& w) {
  const auto worst_one = [](std::uint32_t groups) { return std::optional<std::uint64_t>(groups ? 1 : 0); };
  return {
      {kGroups, sat_add(w.simple.groups, w.complex.groups), std::nullopt},
      {kSimpleGroups, w.simple.groups, worst_one(w.simple.groups)},
      {kComplexGroups, w.complex.groups, worst_one(w.complex.groups)},
      {kSimpleCommands, w.simple.commands, w.simple.worst_commands},
      {kComplexCommands, w.complex.commands, w.complex.worst_commands},
      {kSimpleDataWords, w.simple.data_words, w.simple.worst_data_words},
      {kComplexDataWords, w.complex.data_words, w.complex.worst_data_words},
      {kCommands, sat_add(w.simple.commands, w.complex.commands),
       std::max(w.simple.worst_commands, w.complex.worst_commands)},
      {kDataWords, sat_add(w.simple.data_words, w.complex.data_words),
       std::max(w.simple.worst_data_words, w.complex.worst_data_words)},
      {kDepthThreadCommands, w.thread_commands, w.thread_commands, true},
      {kDepthThreadDataWords, w.thread_data_words, w.thread_data_words, true},
      {kSimpleDepthThreadCommands, w.simple.worst_tile_commands, w.simple.worst_tile_commands, true},
      {kSimpleDepthThreadDataWords, w.simple.worst_thread_data_words, w.simple.worst_thread_data_words, true},
      {kComplexDepthThreadCommands, w.complex.worst_tile_commands, w.complex.worst_tile_commands, true},
      {kComplexDepthThreadDataWords, w.complex.worst_thread_data_words, w.complex.worst_thread_data_words, true},
  };
}

std::vector<ListRange> chunk_ranges(const Work& w, std::uint64_t begin, std::uint64_t end) {
  std::vector<ListRange> out;
  const std::uint64_t tpg = w.tiles_per_group, simple = w.simple.groups;
  const auto add = [&](bool complex, std::uint64_t g0, std::uint64_t g1, std::uint32_t tiles) {
    if (g0 >= g1) return;
    const std::uint64_t first = sat_mul(g0, tpg), last = std::min<std::uint64_t>(sat_mul(g1, tpg), tiles);
    if (first < last) out.push_back({complex, std::uint32_t(first), std::uint32_t(last - first)});
  };
  add(false, begin, std::min(end, simple), w.simple.tiles);
  add(true, std::max(begin, simple) - simple, end > simple ? end - simple : 0, w.complex.tiles);
  return out;
}

std::optional<ListRange> list_chunk(const Work& w, bool complex, std::uint64_t begin, std::uint64_t end) {
  const std::uint64_t tpg = std::max<std::uint32_t>(w.tiles_per_group, 1);
  const std::uint32_t tiles = (complex ? w.complex : w.simple).tiles;
  const std::uint64_t first = sat_mul(begin, tpg), last = std::min<std::uint64_t>(sat_mul(end, tpg), tiles);
  if (first >= last) return std::nullopt;
  return ListRange{complex, std::uint32_t(first), std::uint32_t(last - first)};
}

Grid grid(std::uint32_t tiles, std::uint32_t tpg) {
  const std::uint32_t groups = std::uint32_t((std::uint64_t(tiles) + tpg - 1) / std::max(tpg, 1u));
  return {std::min(groups, 65535u), (groups + 65534u) / 65535u};
}

Grid fused_grid(std::uint64_t groups) {
  if (groups == 0) return {};
  const std::uint64_t rows = (groups + 65534) / 65535;
  return {std::uint32_t((groups + rows - 1) / rows), std::uint32_t(rows)};
}

std::span<const CostRow> cost_rows() {
  // apple_tile, PROVISIONAL (not swept). The per-group term, from the mini's unvalidated every-frame Metal run at
  // 8b672ae23: W-math took 27 s over 250 frames; all of it put on the 120 4K frames (which only overstates) is 225 ms
  // a 4K frame; each frame's time holds at least three renders of the new chain (control, production, repeat), so
  // 75 ms; over a 4K frame's 32,400 groups (60 x 540 wide tiles at width 64) that is 2.3 us a group. The performance
  // record's mini takes (perf/baselines/c1-recomposition/takes/mini) give today's whole-frame GPU time at 1080p as
  // 0.525 to 0.663 ms, under 0.08 us a group; it has no 4K figure for the 2D resolve. The larger, doubled and rounded
  // up: 5 us a group. The fixed term, 100 us a dispatch, is generous (the 1080p figure would bound it lower). A chunk is
  // one dispatch (the fused form, node.h's ResolveForm: its simple groups then its complex groups on one grid, a chunk past
  // 65,535 groups being the dispatch's second grid row), so the row declares one (Cost::dispatches; the coordinator's
  // ruling of 2026-12-16 that fused the two lists' dispatches, so a chunk records exactly what it declares). The
  // comparison arm, ResolveForm::Separate, declares two over the same figures.
  // The count terms, because the resolve runs every command of a tile for every pixel of it (tier0_resolve_common's
  // loop), so a group's time grows with its commands and the data words they read, whatever its size: derived the same
  // way, erring high, by putting the whole 75 ms on each term in turn over the lightest 4K W-math frame at width 64
  // (pld-overlay2d-strips --estimate: 3,207 commands and 88,840 data words), doubled and rounded up: 2 x 75 ms / 3,207
  // = 46.8 us, so 47 us a command, and 2 x 75 ms / 88,840 = 1.69 us, so 1.7 us a data word. They are on both lists'
  // counts (kCommands, kDataWords), whose worst unit is the heaviest group of either list, so a chunk of e groups is
  // charged min(total, e x that group's): a one-group chunk once, not the heaviest group of each list. Every term
  // double-counts the same 75 ms. Provisional until the timed sweep's upper envelope, judged in an unvalidated timed
  // run, calibrates it.
  // These terms are about 100 times the real figures: the 75 ms a frame they start from is the wall time of a whole
  // render, readback and comparison included, not GPU time (the perf record's whole 1080p frame is 0.66 ms of GPU
  // time). No timed figure and no mixed-frame run reads them; they are a safe ceiling, and they cut a 4K W-math frame
  // into about 10,800 chunks until the sweep (n4-2d-sweep) replaces them.
  // The depth terms (kDepthThreadCommands, kDepthThreadDataWords: the heaviest tile's commands, which a thread's loop
  // runs, and the most words one thread reads, 2 a MASK or ALPHA command over its column), because a dispatch costs at
  // least its deepest thread whatever its group count. PROVISIONAL, from the single-group chunks (k = 1, 160x90) of
  // the mini's unvalidated Metal sweep, run 20261215-035603-c12-n4-2d-mini-74e708e-64775 at 74e708ec8, their exact
  // depths recounted by pld-overlay2d-strips --sweep-depth (none of the 17,798 lines refused; the log holds totals,
  // so they agree in totals, not checked tile by tile), each depth class at the median of its chunks' medians. The
  // base is width 8's empty group, dot at 21.7 us (width 64's reads 9.1). Solid n32 reads 20.5 / 25.0 us at width
  // 64 / 8 (32 commands deep, no word), stripes n32 74.9 / 71.6 us (32 commands, 64 words a thread); the classes that
  // bind are crossing n8 at width 8, 101.2 us at 8 commands and 16 words a thread (the fragment split and merge path
  // reads its words dearer than stripes do), and mixed n8 at width 8, 26.8 us at 8 commands and none. The least rates
  // on the 21.7 us base that bound every class are 0.642 us a command and 4.65 us a thread's word, rounded up to
  // 0.7 us and 5 us. That run's brackets each carry about 6 us of stamping, and single chunks read above these
  // figures where the stamps fall: 520 of its 2,794 single-group chunk medians, 202 of them in the 100-200 us band at
  // fixed stamp positions (dispatch indices 6 and 13 mod 20; N3's to explain) and the rest 1.0-2.9 times over, at
  // chunk positions 5 and 9 mod 20 most. They are bracket artefacts for N3's stamp-free sitting to settle; the row
  // is provisional until it. The depth counts are per dispatch (Count::per_dispatch): the bound holds one dispatch
  // with one depth, and totals charge it once a declared dispatch, as the fixed term.
  // In femtoseconds (graph::Cost::Fs): the picosecond figures above, x 1000 exactly.
  static const graph::Cost apple{graph::Cost::Fs::fs(100'000'000'000),
                                 graph::Cost::Fs::fs(5'000'000'000),
                                 {{kCommands, graph::Cost::Fs::fs(47'000'000'000)},
                                  {kDataWords, graph::Cost::Fs::fs(1'700'000'000)},
                                  {kDepthThreadCommands, graph::Cost::Fs::fs(700'000'000)},
                                  {kDepthThreadDataWords, graph::Cost::Fs::fs(5'000'000'000)}},
                                 1,
                                 graph::Cost::Provenance::Provisional};
  // The boundary cut's two rows (ResolveForm::Boundary), PROVISIONAL: the figures above on each list's own counts, a
  // dispatch of one list charged its own list's depth. No commands term (the coordinator's ruling of 2026-12-16: with
  // the depth terms present the rehearsal's sweep priced total commands at zero, and time follows per-thread depth; the
  // 2D plan holds the w8/w64 pairs). They stay a ceiling without it: each term above was derived alone from the whole
  // 75 ms, so the group term alone charges a 4K W-math frame (32,400 groups) 162 ms, twice that.
  const auto list_row = [](const char* data_words, const char* depth_commands, const char* depth_words) {
    return graph::Cost{graph::Cost::Fs::fs(100'000'000'000),
                       graph::Cost::Fs::fs(5'000'000'000),
                       {{data_words, graph::Cost::Fs::fs(1'700'000'000)},
                        {depth_commands, graph::Cost::Fs::fs(700'000'000)},
                        {depth_words, graph::Cost::Fs::fs(5'000'000'000)}},
                       1,
                       graph::Cost::Provenance::Provisional};
  };
  static const graph::Cost apple_simple = list_row(kSimpleDataWords, kSimpleDepthThreadCommands, kSimpleDepthThreadDataWords);
  static const graph::Cost apple_complex =
      list_row(kComplexDataWords, kComplexDepthThreadCommands, kComplexDepthThreadDataWords);
  // vulkan_core holds no bound by default; a preset that sets dispatch_ns there takes a fixture's row in tests.
  static const CostRow rows[] = {{gpu::DeviceClass::AppleTile, apple, apple_simple, apple_complex},
                                 {gpu::DeviceClass::VulkanCore, std::nullopt, std::nullopt, std::nullopt}};
  return rows;
}

std::optional<graph::Cost> declared_cost(std::span<const CostRow> rows, gpu::DeviceClass device_class) {
  for (const CostRow& r : rows)
    if (r.device_class == device_class) return r.cost;
  return std::nullopt;
}

std::optional<graph::Cost> declared_list_cost(std::span<const CostRow> rows, gpu::DeviceClass device_class, bool complex) {
  for (const CostRow& r : rows)
    if (r.device_class == device_class) return complex ? r.complex : r.simple;
  return std::nullopt;
}

}  // namespace palladion::render::overlay2d
