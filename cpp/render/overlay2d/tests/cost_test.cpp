// D21's overlay half on the CPU, as N3's declaration reads it: the work counts the node's sizes give (each list's
// groups, commands and data words, with its heaviest group as the worst unit), a chunk of the axis as the dispatches it
// records (a range of each list it reaches, covering both lists exactly across their boundary), today's grid, and the
// node's cost table.
#include <gtest/gtest.h>

#include <map>
#include <numeric>
#include <string>

#include "finest.h"
#include "fixtures.h"
#include "palladion/graph/check/calibrate_io.h"
#include "palladion/graph/registry.h"
#include "palladion/render/overlay2d/adapter.h"
#include "palladion/render/overlay2d/cost.h"
#include "palladion/render/tier0/thread_pool.h"

namespace palladion::render::overlay2d::test {
namespace {

TEST(Overlay2dCost, AChunkIsARangeOfEachListItReachesCoveringBothListsExactly) {
  Work w;
  w.tiles_per_group = 4;
  w.simple.tiles = 37;  // 10 groups, the last partial
  w.simple.groups = 10;
  w.complex.tiles = 9;  // 3 groups
  w.complex.groups = 3;
  const std::uint64_t groups = 13;
  for (std::uint64_t most : {1u, 2u, 3u, 7u, 10u, 13u}) {
    SCOPED_TRACE("chunks of " + std::to_string(most) + " groups");
    std::uint32_t next[2] = {0, 0};
    std::size_t dispatches = 0;
    for (std::uint64_t b = 0; b < groups; b += most) {
      const auto rs = chunk_ranges(w, b, std::min(groups, b + most));
      EXPECT_GE(rs.size(), 1u);
      EXPECT_LE(rs.size(), 2u) << "a chunk records a dispatch per list it reaches, at most two";
      for (const ListRange& r : rs) {
        EXPECT_EQ(r.first, next[r.complex]) << "in order, with no gap or overlap";
        EXPECT_EQ(r.first % w.tiles_per_group, 0u) << "a range starts at a workgroup";
        next[r.complex] += r.count;
        ++dispatches;
      }
    }
    EXPECT_EQ(next[0], w.simple.tiles);
    EXPECT_EQ(next[1], w.complex.tiles);
    if (most >= groups) EXPECT_EQ(dispatches, 2u) << "uncut: today's two dispatches";
  }
  EXPECT_TRUE(chunk_ranges(Work{}, 0, 0).empty());
  const auto across = chunk_ranges(w, 9, 11);  // the simple list's last group and the complex list's first
  ASSERT_EQ(across.size(), 2u);
  EXPECT_EQ(across[0], (ListRange{false, 36, 1}));
  EXPECT_EQ(across[1], (ListRange{true, 0, 4}));
}

TEST(Overlay2dCost, TheCountsAreTheAxisExtentThenEachListsTotalsWithItsHeaviestGroup) {
  Work w;
  w.tiles_per_group = 2;
  w.simple = {5, 3, 40, 900, 20, 500};
  w.complex = {0, 0, 0, 0, 0, 0};
  w.simple.worst_tile_commands = 9;
  w.simple.worst_thread_data_words = 300;
  w.complex.worst_tile_commands = 12;
  w.complex.worst_thread_data_words = 600;
  w.thread_commands = 12;
  w.thread_data_words = 600;
  const std::vector<graph::Count> c = counts(w);
  ASSERT_EQ(c.size(), 18u);
  EXPECT_EQ(c[0], (graph::Count{kGroups, 3, std::nullopt}));
  EXPECT_EQ(c[1], (graph::Count{kSimpleGroups, 3, 1}));
  EXPECT_EQ(c[2], (graph::Count{kComplexGroups, 0, 0}));
  EXPECT_EQ(c[3], (graph::Count{kSimpleCommands, 40, 20}));
  EXPECT_EQ(c[4], (graph::Count{kComplexCommands, 0, 0}));
  EXPECT_EQ(c[5], (graph::Count{kSimpleDataWords, 900, 500}));
  EXPECT_EQ(c[6], (graph::Count{kComplexDataWords, 0, 0}));
  EXPECT_EQ(c[7], (graph::Count{kCommands, 40, 20})) << "both lists, with the heaviest group of either";
  EXPECT_EQ(c[8], (graph::Count{kDataWords, 900, 500}));
  EXPECT_EQ(c[9], (graph::Count{kDepthThreadCommands, 12, 12, true}))
      << "the frame's depth, total and worst, once a dispatch";
  EXPECT_EQ(c[10], (graph::Count{kDepthThreadDataWords, 600, 600, true}));
  // Each list's own depth (the boundary cut's rows): never the other list's.
  EXPECT_EQ(c[11], (graph::Count{kSimpleDepthThreadCommands, 9, 9, true}));
  EXPECT_EQ(c[12], (graph::Count{kSimpleDepthThreadDataWords, 300, 300, true}));
  EXPECT_EQ(c[13], (graph::Count{kComplexDepthThreadCommands, 12, 12, true}));
  EXPECT_EQ(c[14], (graph::Count{kComplexDepthThreadDataWords, 600, 600, true}));
  // The complex list's fragment bounds (fragment_bound_test.cpp holds them to the kernel's fragments), a volume count each.
  EXPECT_EQ(c[15], (graph::Count{kComplexBoundBlends, 0, 0}));
  EXPECT_EQ(c[16], (graph::Count{kComplexBoundCuts, 0, 0}));
  EXPECT_EQ(c[17], (graph::Count{kComplexDepthThreadBoundCuts, 0, 0, true})) << "a depth, once a dispatch";
}

// The boundary cut's chunk (node.h's ResolveForm::Boundary): groups of one list's own axis as that list's tiles, the
// last group partial, and nothing for a range past the list or an empty list.
// A row prices the fragment bounds where its counts or its provisional figure's name any of the three.
TEST(Overlay2dCost, ARowPricesTheFragmentBoundsByAnyOfTheirNames) {
  for (const char* name : {kComplexBoundBlends, kComplexBoundCuts, kComplexDepthThreadBoundCuts}) {
    graph::Cost row;
    row.counts = {{kComplexDataWords, graph::Cost::Fs::fs(1)}, {name, graph::Cost::Fs::fs(1)}};
    EXPECT_TRUE(prices_fragment_bounds(row)) << name;
    graph::Cost calibrated;
    calibrated.provisional = graph::Cost::Terms{graph::Cost::Fs::fs(1), graph::Cost::Fs::fs(1), row.counts};
    EXPECT_TRUE(prices_fragment_bounds(calibrated)) << name << " in the provisional figure";
  }
  graph::Cost none;
  none.counts = {{kComplexDataWords, graph::Cost::Fs::fs(1)}, {kComplexDepthThreadCommands, graph::Cost::Fs::fs(1)}};
  EXPECT_FALSE(prices_fragment_bounds(none));
}

TEST(Overlay2dCost, AListChunkIsItsListsTilesAlone) {
  Work w;
  w.tiles_per_group = 4;
  w.simple.tiles = 37;  // 10 groups, the last partial
  w.simple.groups = 10;
  w.complex.tiles = 9;  // 3 groups
  w.complex.groups = 3;
  for (const bool complex : {false, true}) {
    const ListWork& l = complex ? w.complex : w.simple;
    for (std::uint64_t most : {1u, 2u, 3u, 7u, 10u}) {
      std::uint32_t next = 0;
      for (std::uint64_t b = 0; b < l.groups; b += most) {
        const auto r = list_chunk(w, complex, b, std::min<std::uint64_t>(l.groups, b + most));
        ASSERT_TRUE(r);
        EXPECT_EQ(r->complex, complex);
        EXPECT_EQ(r->first, next);
        next += r->count;
      }
      EXPECT_EQ(next, l.tiles) << complex << " " << most;
    }
  }
  EXPECT_EQ(list_chunk(w, false, 9, 10), (ListRange{false, 36, 1}));
  EXPECT_EQ(list_chunk(w, true, 0, 1), (ListRange{true, 0, 4}));
  EXPECT_FALSE(list_chunk(w, true, 3, 5)) << "past the list";
  EXPECT_FALSE(list_chunk(Work{}, false, 0, 0)) << "an empty list's chunk [0, 0)";
}

// The node's partition check (sizes refuses a section whose lists fail it): every wide tile of the raster in exactly
// one list. Real strips pass at every width, an empty section included; a tile missing, listed twice or past the raster
// is refused by name; a raster of no tile partitions trivially.
TEST(Overlay2dCost, TheListsPartitionTheRastersTilesOrTheSectionIsRefused) {
  PathStore store;
  tier0::ThreadPool pool(1);
  tier0::StripBuilder builder(pool);
  for (const Fixture& f : fixtures(store))
    for (int wide_w : {8, 16, 32, 64}) {
      if (f.d->overlay.empty() || !f.d->overlay[0]) continue;
      StepList list;
      PathCache cache;
      display_list(*f.d->overlay[0], 0, f.d->view->frame_size, 160, 90, [&](const ir::Hash& h) { return store(h); },
                   cache, tier0::kFlattenTolerance, list);
      tier0::Config cfg;
      cfg.wide_w = wide_w;
      tier0::StripBuffer s;
      builder.build(list.list, cfg, s);
      EXPECT_EQ(partition_error(s), "") << f.name << " at " << wide_w;
    }
  tier0::StripBuffer s;
  s.tiles_x = 3;
  s.tiles_y = 2;
  s.simple = {0, 2, 3, 5};
  s.complex = {1, 4};
  EXPECT_EQ(partition_error(s), "");
  tier0::StripBuffer missing = s;
  missing.complex = {1};
  EXPECT_NE(partition_error(missing).find("their sizes differ"), std::string::npos);
  tier0::StripBuffer twice = s;
  twice.complex = {1, 3};
  EXPECT_NE(partition_error(twice).find("tile 3 is listed twice"), std::string::npos);
  tier0::StripBuffer past = s;
  past.complex = {1, 6};
  EXPECT_NE(partition_error(past).find("tile 6 is outside the raster"), std::string::npos);
  EXPECT_EQ(partition_error(tier0::StripBuffer{}), "") << "no tile: both lists empty";
}

TEST(Overlay2dCost, TheTableGivesAppleTileAProvisionalRowWhoseFinestChunkFitsTheClassDefault) {
  const auto apple = declared_cost(cost_rows(), gpu::DeviceClass::AppleTile);
  ASSERT_TRUE(apple) << "production declares apple_tile's estimate through the table";
  EXPECT_GT(apple->fixed.value(), 0u);
  EXPECT_GT(apple->unit.value(), 0u);
  // A chunk of one group records one dispatch (the fused form) with its fixed term; with no command, it fits the class
  // default (a dense group's commands may not: the lowering refuses that frame by name, node_test).
  EXPECT_EQ(apple->dispatches, 1u);
  EXPECT_LE(apple->dispatches * apple->fixed.value() + apple->unit.value(), graph::kAppleTileDispatchNs * 1'000'000);
  EXPECT_EQ(apple->provenance, graph::Cost::Provenance::Provisional);
  std::vector<std::string> named;
  for (const auto& [name, price] : apple->counts) {
    EXPECT_GT(price.value(), 0u) << name;
    named.push_back(name);
  }
  EXPECT_EQ(named, (std::vector<std::string>{kCommands, kDataWords, kDepthThreadCommands, kDepthThreadDataWords}))
      << "a group's commands and data words, and the deepest thread's";
  EXPECT_FALSE(declared_cost(cost_rows(), gpu::DeviceClass::VulkanCore)) << "vulkan_core holds no bound by default";
  // The boundary cut's two rows: Provisional, one dispatch, each on its own list's counts, no commands term (the
  // coordinator's ruling: dropped from the published row; the provisional figures keep the group term's ceiling).
  for (const bool complex : {false, true}) {
    const auto row = declared_list_cost(cost_rows(), gpu::DeviceClass::AppleTile, complex);
    ASSERT_TRUE(row) << complex;
    EXPECT_EQ(row->provenance, graph::Cost::Provenance::Provisional);
    EXPECT_EQ(row->dispatches, 1u);
    EXPECT_EQ(row->fixed, apple->fixed);
    EXPECT_GT(row->unit.value(), apple->unit.value()) << "with no commands term, the group term covers a deep group's commands";
    std::vector<std::string> list_named;
    for (const auto& [name, price] : row->counts) list_named.push_back(name);
    EXPECT_EQ(list_named, complex ? (std::vector<std::string>{kComplexDataWords, kComplexBoundBlends, kComplexBoundCuts,
                                                              kComplexDepthThreadCommands, kComplexDepthThreadDataWords,
                                                              kComplexDepthThreadBoundCuts})
                                  : (std::vector<std::string>{kSimpleDataWords, kSimpleDepthThreadCommands,
                                                              kSimpleDepthThreadDataWords}));
    EXPECT_FALSE(declared_list_cost(cost_rows(), gpu::DeviceClass::VulkanCore, complex));
  }
}

// The table's rows are a ceiling over the machine, not a guess: every point of the mini's sealed sitting (189 of them,
// both passes, ../calibration/) is charged at least nine times its measured time by its own list's row, and at least
// four times by the fused row, a simple list's time doubled first (the fused entry runs a large dispatch of simple tiles
// up to 1.9 times slower than the list's own). A lower price that lost that margin, or a term dropped, fails here.
TEST(Overlay2dCost, EveryPointTheMiniMeasuredIsChargedSeveralTimesItsTime) {
  const std::string stem = std::string(PLD_OVERLAY2D_CALIBRATION) + "/overlay2d.";
  const std::string run = ".20261222-012630-c12-n4-2d-mini2-9fb7881-53849.points.txt";
  const auto fused = declared_cost(cost_rows(), gpu::DeviceClass::AppleTile);
  ASSERT_TRUE(fused);
  // The fused row's name for a list's count (the count over both lists, which a frame of one list's groups equals).
  const auto fused_name = [](std::string name) {
    for (const char* list : {"overlay2d.simple_", "overlay2d.complex_"})
      if (name.starts_with(list)) return "overlay2d." + name.substr(std::string(list).size());
    return name;
  };
  const auto charge_ns = [](const graph::Cost& c, const std::map<std::string, std::uint64_t>& columns) {
    double fs = double(c.fixed.value()) * double(columns.at("fixed")) + double(c.unit.value()) * double(columns.at("unit"));
    for (const auto& [name, price] : c.counts) fs += double(price.value()) * double(columns.at(name));
    return fs / 1e6;
  };
  for (const bool complex : {false, true}) {
    std::string error;
    const auto a = graph::check::read_calibration_artifact(stem + (complex ? "complex" : "simple") + run, &error);
    ASSERT_TRUE(a) << error;
    ASSERT_GE(a->points.size(), 148u);
    const auto row = declared_list_cost(cost_rows(), gpu::DeviceClass::AppleTile, complex);
    ASSERT_TRUE(row);
    for (const graph::check::SweepPoint& p : a->points) {
      ASSERT_TRUE(p.median_ps && p.empty_median_ps) << p.shape;
      const double ns = (double(*p.median_ps) - double(*p.empty_median_ps)) / 1000;
      std::map<std::string, std::uint64_t> own, both;
      for (const auto& [name, n] : p.columns) own[name] = n, both[fused_name(name)] = n;
      EXPECT_GE(charge_ns(*row, own), 9 * ns) << p.shape << " K=" << p.chunks << ": the list's own row";
      EXPECT_GE(charge_ns(*fused, both), 4 * (complex ? 1 : 2) * ns) << p.shape << " K=" << p.chunks << ": the fused row";
    }
  }
}

// A ceiling must not refuse what the device can draw: hundreds of translucent draws whose edges fall in one 4-pixel
// column of one tile keep that one group under the hard ceiling, under the fused row and under the list's own, so the
// frame is lowered. An ALPHA command reads 2 words a column, a MASK 8, and a complex MASK may also cut a fragment.
TEST(Overlay2dCost, ADeepStackOfNarrowEdgesInOneTileIsNotRefused) {
  const auto fused = declared_cost(cost_rows(), gpu::DeviceClass::AppleTile);
  ASSERT_TRUE(fused);
  struct Stack {
    const char* name;
    bool complex;
    std::uint64_t words, cuts, layers;  // a layer's data words and cuts, and the depth the list's own row admits
  };
  for (const Stack& k : {Stack{"simple ALPHA", false, 8, 0, 1000}, Stack{"simple MASK", false, 32, 0, 1000},
                         Stack{"complex ALPHA", true, 8, 0, 1000}, Stack{"complex MASK", true, 32, 1, 500}}) {
    SCOPED_TRACE(k.name);
    const auto stack = [&](std::uint64_t layers) {
      Work w;
      ListWork& l = k.complex ? w.complex : w.simple;
      l.tiles = l.groups = 1;
      l.commands = l.worst_commands = l.worst_tile_commands = w.thread_commands = layers;
      l.data_words = l.worst_data_words = l.worst_tile_data_words = layers * k.words;
      l.worst_thread_data_words = w.thread_data_words = 2 * layers;
      l.bound_cuts = l.worst_bound_cuts = 16 * layers * k.cuts;
      l.worst_thread_bound_cuts = layers * k.cuts;
      return w;
    };
    const auto row = declared_list_cost(cost_rows(), gpu::DeviceClass::AppleTile, k.complex);
    ASSERT_TRUE(row);
    EXPECT_FALSE(cut_of(*fused, stack(500), graph::kAppleTileDispatchNs * 1000).refused) << "the fused row";
    EXPECT_FALSE(cut_of(*row, stack(k.layers), graph::kAppleTileDispatchNs * 1000).refused) << "the list's own row";
  }
}

TEST(Overlay2dCost, TodaysGridSplitsAbove65535Groups) {
  EXPECT_EQ(grid(256, 1).x, 256u);
  EXPECT_EQ(grid(256, 1).y, 1u);
  EXPECT_EQ(grid(65536, 1).x, 65535u);
  EXPECT_EQ(grid(65536, 1).y, 2u);
  EXPECT_EQ(grid(9, 8).x, 2u);
}

// The fused form's compact grid: one row to 65,535 units, then ceil(units / rows) a row, never a full row's worth of
// empty groups (a mixed frame of 32,768 + 32,768 groups launches 65,536, not 131,070), fewer than `rows` past the units.
TEST(Overlay2dCost, TheFusedGridIsCompact) {
  EXPECT_EQ(fused_grid(0).x, 0u);
  EXPECT_EQ(fused_grid(0).y, 0u);
  for (std::uint64_t units : {1ull, 7ull, 65535ull, 65536ull, 65537ull, 65649ull, 131070ull, 131071ull, 200000ull,
                              65535ull * 65535ull}) {
    const Grid g = fused_grid(units);
    const std::uint64_t launched = std::uint64_t(g.x) * g.y;
    EXPECT_LE(g.x, 65535u) << units;
    EXPECT_EQ(g.y, (units + 65534) / 65535) << units;
    EXPECT_GE(launched, units) << units;
    EXPECT_LT(launched - units, g.y) << units;
  }
  EXPECT_EQ(fused_grid(65536).x, 32768u);
  EXPECT_EQ(fused_grid(65536).y, 2u);
  EXPECT_EQ(fused_grid(65535).x, 65535u);
  EXPECT_EQ(fused_grid(65535).y, 1u);
}

TEST(Overlay2dCost, TheHeaviestGroupBoundsEveryGroup) {
  PathStore res;
  scene::DescriptionBuilder b;
  b.view(view());
  b.overlay_step(scene_draws(res, 1));
  const auto d = b.finish();
  StepList list;
  PathCache cache;
  display_list(*d->overlay[0], 0, d->view->frame_size, 320, 180, [&](const ir::Hash& h) { return res(h); }, cache,
               tier0::kFlattenTolerance, list);
  tier0::ThreadPool pool(1);
  tier0::StripBuilder builder(pool);
  for (int w : {8, 64}) {
    tier0::Config cfg;
    cfg.wide_w = w;
    tier0::StripBuffer s;
    builder.build(list.list, cfg, s);
    const Work work = work_of(s);
    const std::uint32_t tpg = std::uint32_t(64 / w);
    EXPECT_EQ(work.tiles_per_group, tpg);
    for (bool complex : {false, true}) {
      const std::vector<std::uint32_t>& l = complex ? s.complex : s.simple;
      const ListWork& lw = complex ? work.complex : work.simple;
      EXPECT_EQ(lw.tiles, l.size());
      EXPECT_EQ(lw.groups, (l.size() + tpg - 1) / tpg);
      std::uint64_t total = 0, worst = 0;
      for (std::size_t g = 0; g * tpg < l.size(); ++g) {
        std::uint64_t in_group = 0;
        for (std::size_t k = g * tpg; k < std::min<std::size_t>(l.size(), (g + 1) * tpg); ++k)
          in_group += s.tiles[std::size_t(l[k]) * tier0::kTileWords + 1];
        total += in_group;
        worst = std::max(worst, in_group);
      }
      EXPECT_EQ(lw.commands, total);
      EXPECT_EQ(lw.worst_commands, worst);
      EXPECT_LE(lw.worst_data_words, lw.data_words);
    }
    EXPECT_GT(work.complex.worst_data_words, 0u) << "masks in the complex tiles";
    // The deepest thread: the heaviest tile's commands, and the most words one thread reads, 2 a MASK or ALPHA
    // command over its column, so at most twice its tile's commands and at most its tile's words.
    std::uint64_t cmds = 0;
    for (const std::vector<std::uint32_t>* l : {&s.simple, &s.complex})
      for (std::uint32_t t : *l) cmds = std::max<std::uint64_t>(cmds, s.tiles[std::size_t(t) * tier0::kTileWords + 1]);
    EXPECT_EQ(work.thread_commands, cmds);
    EXPECT_GT(work.thread_data_words, 0u);
    EXPECT_LE(work.thread_data_words, 2 * work.thread_commands);
    EXPECT_LE(work.thread_data_words,
              std::max(work.simple.worst_tile_data_words, work.complex.worst_tile_data_words));
  }
}

/// n layers of half-pixel stripes on every pixel row of a 320 x 180 frame, over columns [x0, x1) only.
Work striped(std::uint32_t layers, int wide_w, float x0 = -4.f, float x1 = 4.f) {
  constexpr std::uint32_t kW = 320, kH = 180;
  const float fh = 4.5f, px = fh / float(kH);
  std::vector<std::uint8_t> verbs;
  std::vector<scene::Vec2> points;
  for (std::uint32_t r = 0; r < kH; ++r) {
    const float top = fh / 2 - float(r) * px, bottom = top - 0.5f * px;
    verbs.insert(verbs.end(), {M, L, L, L, Z});
    points.insert(points.end(), {{x0, bottom}, {x1, bottom}, {x1, top}, {x0, top}});
  }
  const auto stripes = scene::make_path32(verbs, points);
  std::vector<Draw2> draws;
  for (std::uint32_t i = 0; i < layers; ++i)
    draws.push_back(fill(stripes, {1, 0, 0, 1, 0, 0}, {0.8f, 0.4f, 0.2f, 0.3f}, 1, 10 + i));
  PathStore res;
  scene::DescriptionBuilder b;
  b.view(view());
  b.overlay_step(std::move(draws));
  const auto d = b.finish();
  StepList list;
  PathCache cache;
  display_list(*d->overlay[0], 0, d->view->frame_size, kW, kH, [&](const ir::Hash& h) { return res(h); }, cache,
               tier0::kFlattenTolerance, list);
  tier0::ThreadPool pool(1);
  tier0::StripBuilder builder(pool);
  tier0::Config cfg;
  cfg.wide_w = wide_w;
  tier0::StripBuffer s;
  builder.build(list.list, cfg, s);
  return work_of(s);
}

// The per-thread depth reads the same at every width on a uniform section: each pixel under n layers of half-pixel
// stripes reads 2 mask words a layer, whatever its tile's width; the commands, n a tile, likewise.
TEST(Overlay2dCost, TheDeepestThreadsCountsAreEqualAtEveryWidthOnAUniformSection) {
  constexpr std::uint32_t kLayers = 8;
  for (int w : {8, 16, 32, 64}) {
    SCOPED_TRACE("width " + std::to_string(w));
    const Work work = striped(kLayers, w);
    EXPECT_EQ(work.thread_commands, kLayers) << "a layer's command in every tile";
    EXPECT_EQ(work.thread_data_words, 2u * kLayers) << "2 mask words a pixel a layer";
  }
}

// A mask over 4 columns of a tile costs its covered threads what a mask over all of them does: the depth is the words
// one covered thread reads, not the tile's words spread over its threads (which would charge the narrow mask a
// sixteenth of the full one at width 64).
TEST(Overlay2dCost, ANarrowMaskIsAsDeepForItsCoveredThreadsAsAFullOne) {
  constexpr std::uint32_t kLayers = 8;
  const float px = 8.f / 320.f;  // view()'s 8 units over 320 columns
  const Work full = striped(kLayers, 64), narrow = striped(kLayers, 64, -4.f + 64 * px, -4.f + 68 * px);
  EXPECT_LT(std::max(narrow.simple.worst_tile_data_words, narrow.complex.worst_tile_data_words) * 8,
            std::max(full.simple.worst_tile_data_words, full.complex.worst_tile_data_words))
      << "the narrow mask's tile holds a small part of the full one's words";
  EXPECT_EQ(narrow.thread_data_words, full.thread_data_words);
  EXPECT_EQ(narrow.thread_data_words, 2u * kLayers);
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
