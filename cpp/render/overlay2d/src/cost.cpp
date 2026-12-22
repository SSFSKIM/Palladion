#include "palladion/render/overlay2d/cost.h"

#include <algorithm>
#include <bit>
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
  std::uint64_t bound_blends = 0, bound_cuts = 0;  // its 4x4-complex sub-tiles' (kComplexBoundBlends, kComplexBoundCuts)
  std::uint64_t thread_bound_cuts = 0;             // the most at one of their pixels (kComplexDepthThreadBoundCuts)
};

constexpr std::uint64_t kFragments = 6;  // KF, tier0_resolve_common.slang (tier0::kFragments, resolve.h)

/// The columns c0..c1 (at most 63) of a wide tile, a bit each.
std::uint64_t columns(std::uint32_t c0, std::uint32_t c1) {
  return (c1 >= 63 ? ~0ull : (1ull << (c1 + 1)) - 1) & ~((1ull << c0) - 1);
}

/// cost.h's fragment bounds over one wide tile's 4x4-complex sub-tiles, command by command over each command's own
/// columns of them, every pixel's masks read once.
void fragment_bounds(const tier0::StripBuffer& s, std::uint32_t tile, TileWork& w) {
  const std::uint32_t* tw = &s.tiles[std::size_t(tile) * tier0::kTileWords];
  const std::uint32_t start = tw[0], count = tw[1], dbase = tw[2], complex4 = tw[3];
  if (!complex4) return;
  const int ww = std::clamp(s.wide_w, 1, 64);
  std::uint64_t frag = 0;  // the complex sub-tiles' columns
  for (int c = 0; c < ww; c += 4)
    if ((complex4 >> (c / 4)) & 1u) frag |= columns(std::uint32_t(c), std::uint32_t(std::min(c + 3, ww - 1)));
  struct Seen {
    std::uint64_t d[2];
    std::uint32_t cuts;
    std::uint8_t n;
    bool many;  // a third distinct partial mask, or an opaque partial one: any application may cut, KF may blend
  };
  Seen seen[64 * tier0::kTileRows];
  for (Seen& p : seen) p.cuts = 0, p.n = 0, p.many = false;
  for (std::uint32_t k = 0; k < count; ++k) {
    const std::uint32_t w0 = s.commands[2 * (std::size_t(start) + k)], off = s.commands[2 * (std::size_t(start) + k) + 1];
    const std::uint32_t op = w0 & 15u, x0 = (w0 >> 4) & 63u, x1 = std::min((w0 >> 10) & 63u, std::uint32_t(ww - 1));
    if (x1 < x0) continue;
    const std::uint64_t cols = frag & columns(x0, x1);
    if (!cols) continue;
    const bool opaque = (s.paints[w0 >> 16].flags & tier0::kPaintOpaque) != 0;
    if (op != tier0::kOpMask) {  // applyAll: every fragment
      w.bound_blends = sat_add(w.bound_blends,
                               sat_mul(std::uint64_t(std::popcount(cols)) * tier0::kTileRows, kFragments));
      if (!opaque) continue;
      // An opaque full paint (a FILL, or an ALPHA at coverage 255) leaves the pixel one fragment (applyAll's opaque
      // path), as it started: what the masks before it cut no longer bounds what the masks after it cut.
      for (std::uint64_t c = cols; c; c &= c - 1) {
        const std::uint32_t lx = std::uint32_t(std::countr_zero(c));
        const std::uint32_t aw = op == tier0::kOpAlpha ? s.data[std::size_t(dbase) + off + (lx - x0) * 2] : ~0u;
        for (std::uint32_t ly = 0; ly < std::uint32_t(tier0::kTileRows); ++ly) {
          Seen& p = seen[lx * tier0::kTileRows + ly];
          if (((aw >> (8 * ly)) & 255u) == 255u) p.n = 0, p.many = false;
        }
      }
      continue;
    }
    for (std::uint64_t c = cols; c; c &= c - 1) {
      const std::uint32_t lx = std::uint32_t(std::countr_zero(c));
      const std::uint32_t* m = &s.data[std::size_t(dbase) + off + (lx - x0) * tier0::kTileRows * 2];
      for (std::uint32_t ly = 0; ly < std::uint32_t(tier0::kTileRows); ++ly) {
        const std::uint64_t M = std::uint64_t(m[2 * ly]) | (std::uint64_t(m[2 * ly + 1]) << 32);
        if (!M) continue;  // applyMask returns at once
        Seen& p = seen[lx * tier0::kTileRows + ly];
        const bool partial = M != ~0ull, known = (p.n > 0 && p.d[0] == M) || (p.n > 1 && p.d[1] == M);
        w.bound_blends = sat_add(w.bound_blends, (opaque || p.many)  ? kFragments
                                                 : partial && known ? std::uint64_t(1) << (p.n - 1)
                                                                    : std::uint64_t(1) << p.n);
        if (!partial) {
          // An opaque full mask takes every sample from every fragment into one (applyMask's opaque path): one
          // fragment again, as at the start.
          if (opaque) p.n = 0, p.many = false;
          continue;
        }
        if (opaque || p.many || !known) {
          w.bound_cuts = sat_add(w.bound_cuts, 1);
          w.thread_bound_cuts = std::max<std::uint64_t>(w.thread_bound_cuts, ++p.cuts);
        }
        if (opaque) p.many = true;
        else if (!known) {
          if (p.n < 2) p.d[p.n++] = M;
          else p.many = true;
        }
      }
    }
  }
}

/// A tile's work, in one pass over its commands: a covered thread reads 2 words for each MASK or ALPHA command over
/// its column (cover(): the pixel's mask, or the column's coverage and point bits), so its busiest column's reads are
/// twice the most non-FILL commands over any one column, from a difference array over the tile's 64 columns.
TileWork tile_work(const tier0::StripBuffer& s, std::uint32_t tile, bool fragments) {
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
  if (fragments) fragment_bounds(s, tile, w);
  return w;
}

/// The list's counts; a group is `tpg` consecutive entries of the list, as the kernel's workgroup takes them.
ListWork list_work(const tier0::StripBuffer& s, std::span<const std::uint32_t> list, std::uint32_t tpg,
                   bool fragments) {
  ListWork l;
  l.tiles = std::uint32_t(list.size());
  l.groups = std::uint32_t((std::uint64_t(l.tiles) + tpg - 1) / tpg);
  for (std::uint32_t g = 0; g < l.groups; ++g) {
    TileWork group;
    const std::uint64_t first = std::uint64_t(g) * tpg, end = std::min<std::uint64_t>(l.tiles, first + tpg);
    for (std::uint64_t k = first; k < end; ++k) {
      const TileWork w = tile_work(s, list[k], fragments);
      group.commands = sat_add(group.commands, w.commands);
      group.data_words = sat_add(group.data_words, w.data_words);
      group.bound_blends = sat_add(group.bound_blends, w.bound_blends);
      group.bound_cuts = sat_add(group.bound_cuts, w.bound_cuts);
      l.worst_tile_commands = std::max(l.worst_tile_commands, w.commands);
      l.worst_tile_data_words = std::max(l.worst_tile_data_words, w.data_words);
      l.worst_thread_data_words = std::max(l.worst_thread_data_words, w.thread_words);
      l.worst_thread_bound_cuts = std::max(l.worst_thread_bound_cuts, w.thread_bound_cuts);
    }
    l.commands = sat_add(l.commands, group.commands);
    l.data_words = sat_add(l.data_words, group.data_words);
    l.worst_commands = std::max(l.worst_commands, group.commands);
    l.worst_data_words = std::max(l.worst_data_words, group.data_words);
    l.bound_blends = sat_add(l.bound_blends, group.bound_blends);
    l.bound_cuts = sat_add(l.bound_cuts, group.bound_cuts);
    l.worst_bound_blends = std::max(l.worst_bound_blends, group.bound_blends);
    l.worst_bound_cuts = std::max(l.worst_bound_cuts, group.bound_cuts);
  }
  return l;
}

}  // namespace

Work work_of(const tier0::StripBuffer& s, bool fragment_bounds) {
  Work w;
  w.tiles_per_group = std::uint32_t(std::max(1, 64 / std::max(1, s.wide_w)));
  w.simple = list_work(s, s.simple, w.tiles_per_group, false);  // a simple tile has no complex sub-tile
  w.complex = list_work(s, s.complex, w.tiles_per_group, fragment_bounds);
  w.thread_commands = std::max(w.simple.worst_tile_commands, w.complex.worst_tile_commands);
  w.thread_data_words = std::max(w.simple.worst_thread_data_words, w.complex.worst_thread_data_words);
  return w;
}

void add_fragment_bounds(const tier0::StripBuffer& s, Work& w) {
  w.complex = list_work(s, s.complex, w.tiles_per_group, true);
}

bool prices_fragment_bounds(const graph::Cost& cost) {
  const auto prices = [](const std::vector<graph::Cost::CountPrice>& counts) {
    return std::any_of(counts.begin(), counts.end(), [](const graph::Cost::CountPrice& c) {
      return c.name == kComplexBoundBlends || c.name == kComplexBoundCuts || c.name == kComplexDepthThreadBoundCuts;
    });
  };
  return prices(cost.counts) || (cost.provisional && prices(cost.provisional->counts));
}

ListWork range_work(const tier0::StripBuffer& s, const ListRange& r, std::uint32_t tpg, bool fragment_bounds) {
  const std::vector<std::uint32_t>& list = r.complex ? s.complex : s.simple;
  if (std::size_t(r.first) + r.count > list.size()) return {};
  return list_work(s, std::span<const std::uint32_t>(list).subspan(r.first, r.count), tpg, r.complex && fragment_bounds);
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
      {kComplexBoundBlends, w.complex.bound_blends, w.complex.worst_bound_blends},
      {kComplexBoundCuts, w.complex.bound_cuts, w.complex.worst_bound_cuts},
      {kComplexDepthThreadBoundCuts, w.complex.worst_thread_bound_cuts, w.complex.worst_thread_bound_cuts, true},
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
  // apple_tile, PROVISIONAL: a ceiling over what the mini measured, and no fit of it. Together the terms charge every
  // point of two sittings at least nine times its measured time: 20261216-214946-c12-n4-2d-mini2-64b321c-18707 (the
  // fused form, 111 points) and 20261222-012630-c12-n4-2d-mini2-9fb7881-53849 (the boundary form, 189 points,
  // ../calibration/; cost_test.cpp holds the rows to it). Each figure starts from the largest rate a swept pattern
  // shows for that work, read off a dispatch large enough that its time grows with its size, because the fits of those
  // points hold only inside their swept ranges: they put a dense pattern's time on the per-dispatch depth terms and
  // would under-price it over a whole frame.
  //  - fixed, 100 us a dispatch: a one-group chunk takes 8 to 10 us.
  //  - unit, 1 us a group: 109 ns with one full command in each (tiled.solid.n1, 32,768 groups in one dispatch).
  //  - a command, 0.5 us: 20 ns in the simple list (tiled.solid.n32); 88 ns, its group and words included, in the
  //    complex list, where a fill blends six fragments (tiled.stripes.n4.f28, charged 12 times its time in all).
  //  - a data word, 8 ns: 0.8 ns where every mask cuts every pixel's fragments (crossing_full), whose time follows its
  //    words from 32 groups to 64 and from 4 layers to 48; other masks take 0.15 to 0.4 ns.
  //  - the deepest thread, once a dispatch: 4 us a command and 20 us a data word, for the deep chunks of few groups
  //    that the volume terms do not cover: 1.8 us a layer over 2 groups (stripes.n8.f24), 7.4 us over 4
  //    (crossing_full.n8).
  // Looser is not safer for free: a chunk is a pass with a barrier, and at 50 times the measured group and 2,000 times the
  // measured word a 1080p frame is cut into up to one chunk a group (8,100), against a few here.
  // A chunk is one dispatch (the fused form, node.h's ResolveForm: its simple groups then its complex groups on one grid,
  // a chunk past 65,535 groups being the dispatch's second grid row), so the row declares one (Cost::dispatches). The
  // comparison arm, ResolveForm::Separate, declares two over the same figures. The command and word terms are on both
  // lists' counts (kCommands, kDataWords), whose worst unit is the heaviest group of either list, so a chunk of e groups
  // is charged min(total, e x that group's). The depth counts are per dispatch (Count::per_dispatch): the bound holds one
  // dispatch with one depth, and totals charge it once a declared dispatch, as the fixed term.
  // pld-overlay2d-strips --estimate prints a corpus's chunks under this row and its largest chunk at the measured rates.
  // In femtoseconds (graph::Cost::Fs).
  static const graph::Cost apple{graph::Cost::Fs::fs(100'000'000'000),
                                 graph::Cost::Fs::fs(1'000'000'000),
                                 {{kCommands, graph::Cost::Fs::fs(500'000'000)},
                                  {kDataWords, graph::Cost::Fs::fs(8'000'000)},
                                  {kDepthThreadCommands, graph::Cost::Fs::fs(4'000'000'000)},
                                  {kDepthThreadDataWords, graph::Cost::Fs::fs(20'000'000'000)}},
                                 1,
                                 graph::Cost::Provenance::Provisional};
  // The boundary cut's two rows (ResolveForm::Boundary), PROVISIONAL, from the same points: the figures above on each
  // list's own counts, a dispatch of one list charged its own list's depth. No commands term (the coordinator's ruling
  // of 2026-12-16: with the depth terms present the sweep priced total commands at zero, and time follows per-thread
  // depth; the 2D plan has the w8/w64 pairs), so the group term is 5 us and covers a deep group's commands: 0.77 us a
  // group at 48 layers in the fused form, 0.51 us in the simple list's own. A thread's data word is 10 us, half the
  // fused row's, so that a stack of narrow edges as deep as 1,000 layers in one tile stays under the hard ceiling. The
  // sitting of 2026-12-22 fitted both rows (../calibration/); they are not adopted (node.h's default_form names the
  // ledger).
  const auto list_row = [](const char* data_words, const char* depth_commands, const char* depth_words) {
    return graph::Cost{graph::Cost::Fs::fs(100'000'000'000),
                       graph::Cost::Fs::fs(5'000'000'000),
                       {{data_words, graph::Cost::Fs::fs(8'000'000)},
                        {depth_commands, graph::Cost::Fs::fs(4'000'000'000)},
                        {depth_words, graph::Cost::Fs::fs(10'000'000'000)}},
                       1,
                       graph::Cost::Provenance::Provisional};
  };
  static const graph::Cost apple_simple = list_row(kSimpleDataWords, kSimpleDepthThreadCommands, kSimpleDepthThreadDataWords);
  // The complex row also prices its fragment bounds (cost.h's kComplexBoundBlends, kComplexBoundCuts), so a Calibrated
  // complex row that fits them has a provisional figure for each (a chunk outside its swept ranges is priced at the
  // larger): 1 ns a bound blend and 10 ns a bound cut, 22 and 13 times the sitting's fitted 44.5 ps and 766 ps. And its
  // deepest thread's bound cuts (kComplexDepthThreadBoundCuts), per dispatch, at 20 us a cut, about three times the
  // 6.89 us of the one fit that priced it (an offline refit of sitting 20261219-151105's points).
  static const graph::Cost apple_complex = [&] {
    graph::Cost c = list_row(kComplexDataWords, kComplexDepthThreadCommands, kComplexDepthThreadDataWords);
    c.counts.insert(c.counts.begin() + 1, {{kComplexBoundBlends, graph::Cost::Fs::fs(1'000'000)},
                                           {kComplexBoundCuts, graph::Cost::Fs::fs(10'000'000)}});
    c.counts.push_back({kComplexDepthThreadBoundCuts, graph::Cost::Fs::fs(20'000'000'000)});
    return c;
  }();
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
