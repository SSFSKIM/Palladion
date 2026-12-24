// pld-overlay2d-check: that engine.overlay2d gives one frame however it is made. On a GPU it compares, per logical step,
// the node's Y5 records and the opening ids, byte for byte, with the production node's own run of the same frame on the
// same device: under forced cuts (D21), the boundary cut, the other wide-tile widths and a held overlay read from the
// store. Beside them D8's zeros, two poison patterns, and negative controls that the comparison must see. What the
// picture must be is not asked here. On the trace device (PALLADION_GPU_EXECUTOR=trace-apple / trace-vulkan) it runs the
// node's whole flow and compares nothing (no kernel runs there).
//
// Corpus: the fixtures (fixtures.h) and the frames of each package in PLD_OVERLAY2D_PACKAGES ("<package>@<W>x<H>[,...]",
// built by packages.py), under each shutter-step count of PLD_OVERLAY2D_STEPS ("1,8"), and D20's descriptions of
// the PDL capture in PLD_OVERLAY2D_PDL (W-math, one step, at each scale of PLD_OVERLAY2D_PDL_SCALES, "1,2" by default).
// PLD_OVERLAY2D_FRAMES picks the frames of each package and capture entry:
// - "all" (the default): every frame (the cuts, run without validation once the covering battery passed);
// - "cover": the covering subset (the validated battery). Each frame's shape signature is read on a trace device of
//   the GPU's class: the passes its unit records, its section count and absent steps, and per section whether it has
//   a command, whether it writes the ids, its dispatches' grid shapes (one- or two-dimensional, per list) and its
//   chunk counts under the forced cut (in powers of two, per list), from `dispatches`, which is what `record` records.
//   The subset is the first frame, the middle frame and the first frame of each distinct signature; its line gives
//   both signature counts, and a subset that misses a signature fails.
// Lines on stdout, each flushed: per entry, what it compared against what its descriptions say it should and what
// differed (colour words, b_s words, ids), with the seconds spent in the arm's runs, production's and the comparison;
// the first mismatches of each entry with their frame, step, pixel, word and both values; the validation as the
// device reads it.
// Run through cpp/gpu/testkit/run_battery.sh (one process per executor), as n4-motion's check is.
#include <tuple>

#include "check_corpus.h"
#include "sweep_patterns.h"

namespace palladion::render::overlay2d::test {
namespace {

using namespace graph;
namespace tk = gpu::testkit;

/// Runs the corpus on `dev` with `reg`, against the production node's run at width 64 where the device runs kernels;
/// returns the totals and prints a line per entry, then its first mismatches.
Differences run_corpus(gpu::Device& dev, std::shared_ptr<const RegistrySnapshot> reg, const char* arm, int wide_w = 64,
                       std::vector<std::pair<std::string, std::uint64_t>> tuning = {}) {
  const bool compared = tk::runsKernels(dev);
  say_validation(dev);
  PathStore store;
  Differences total;
  std::string error;
  const auto warmed = graph::Pipelines::warm(*reg, dev, nullptr, &error);
  if (!warmed) {
    ADD_FAILURE() << "pipelines: " << error;
    return total;
  }
  std::shared_ptr<const RegistrySnapshot> production;
  std::shared_ptr<const graph::Pipelines> production_warmed;
  if (compared) {
    production = harness_registry();
    production_warmed = graph::Pipelines::warm(*production, dev, nullptr, &error);
    if (!production_warmed) {
      ADD_FAILURE() << "the production node's pipelines: " << error;
      return total;
    }
  }
  const auto start = Clock::now();
  const std::uint64_t warms = setup_warms();
  std::uint64_t run_total = 0;
  for (const Entry& e : corpus(store, dev.deviceClass())) {
    Differences r;
    std::uint64_t expected_steps = 0, frames_run = 0;
    double node_s = 0, production_s = 0, compare_s = 0;
    for (std::uint32_t i : e.pick) {
      const auto& d = e.frames[i];
      std::string why;
      auto t = Clock::now();
      const Planes node = run_node(dev, reg, d, e.resources, e.steps, e.width, e.height, why, warmed, wide_w, tuning);
      node_s += since(t);
      EXPECT_TRUE(why.empty()) << e.name << " frame " << i << ": " << why;
      if (!why.empty()) continue;
      ++frames_run;  // recorded, submitted, completed and captured, compared or not
      expected_steps += e.steps;
      if (!compared) continue;
      t = Clock::now();
      const Planes want = run_node(dev, production, d, e.resources, e.steps, e.width, e.height, why, production_warmed);
      production_s += since(t);
      if (!why.empty()) {  // reported, and left out of the comparison and its totals
        ADD_FAILURE() << e.name << " frame " << i << ": production's run: " << why;
        continue;
      }
      t = Clock::now();
      compare(node, want, i, r);
      compare_s += since(t);
    }
    run_total += frames_run;
    std::printf("{\"arm\": \"%s\", \"entry\": \"%s\", \"frames_run\": %llu, \"frames\": %llu, \"frames_expected\": %zu, "
                "\"frames_in_entry\": %zu, \"steps\": %llu, \"steps_expected\": %llu, \"pixels\": %llu, "
                "\"pixels_expected\": %llu, \"id_planes\": %llu, \"colour_words_differing\": %llu, "
                "\"bs_words_differing\": %llu, \"ids_differing\": %llu, \"node_s\": %.2f, \"production_s\": %.2f, "
                "\"compare_s\": %.2f}\n",
                arm, e.name.c_str(), (unsigned long long)frames_run, (unsigned long long)r.frames, e.pick.size(),
                e.frames.size(), (unsigned long long)r.steps, (unsigned long long)(compared ? expected_steps : 0),
                (unsigned long long)r.pixels,
                (unsigned long long)(compared ? expected_steps * std::uint64_t(e.width) * e.height : 0),
                (unsigned long long)r.id_planes, (unsigned long long)r.colour, (unsigned long long)r.bs,
                (unsigned long long)r.ids, node_s, production_s, compare_s);
    for (const Miss& m : r.first)
      std::printf("{\"arm\": \"%s\", \"entry\": \"%s\", \"mismatch\": \"%s\", \"frame\": %llu, \"step\": %u, \"x\": %u, "
                  "\"y\": %u, \"word\": %u, \"node\": \"0x%08x\", \"want\": \"0x%08x\"}\n",
                  arm, e.name.c_str(), m.what, (unsigned long long)m.frame, m.step, m.x, m.y, m.word, m.node, m.want);
    std::fflush(stdout);
    if (compared) {
      EXPECT_EQ(r.frames, e.pick.size()) << e.name << ": coverage";
      EXPECT_EQ(r.steps, expected_steps) << e.name << ": coverage";
    }
    total.frames += r.frames;
    total.steps += r.steps;
    total.pixels += r.pixels;
    total.id_planes += r.id_planes;
    total.colour += r.colour;
    total.bs += r.bs;
    total.ids += r.ids;
  }
  std::printf("{\"arm\": \"%s\", \"frames_run\": %llu, \"frame_pipeline_warms\": %llu, \"seconds\": %.1f}\n",
              arm, (unsigned long long)run_total, (unsigned long long)(setup_warms() - warms), since(start));
  std::fflush(stdout);
  EXPECT_EQ(setup_warms(), warms) << arm << ": the arm's frames warmed pipelines of their own";
  return total;
}

TEST(Overlay2dCheck, AForcedCutToTheFinestChunkGivesEqualBytes) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  const bool compared = tk::runsKernels(*d);
  if (compared) ASSERT_EQ(d->validationState().api, tk::options().validation) << "the layer is as the run asked";
  // Forced to the finest chunk through N3's lowering: the stand-in row (a test input) and its bound in the preset.
  const Differences r = run_corpus(*d, harness_registry(finest_stand_in()), "finest-cut", 64, {stand_in_bound()});
  EXPECT_EQ(r.ok(), 0u);
  if (compared) EXPECT_GT(r.frames, 0u);
  EXPECT_TRUE(tk::noErrors(*d));
}

/// One synthetic frame (sweep_patterns.h, one step) through the node under `o` and `tuning` at `wide_w`, compared with its
/// run under `against` at width 64, with the arm's line. Options::observe, set on `o`, collects the node's dispatch calls.
struct Against {
  Options o = {};
  std::vector<std::pair<std::string, std::uint64_t>> tuning = {};
};
Differences run_one(gpu::Device& dev, const Options& o, const char* arm,
                    std::shared_ptr<const scene::FrameDescription> desc, std::uint32_t width, std::uint32_t height,
                    int wide_w, std::vector<std::pair<std::string, std::uint64_t>> tuning = {}, const Against& against = {}) {
  Differences r;
  const Resources none = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };
  std::string why;
  const Planes node = run_node(dev, harness_registry(o), desc, none, 1, width, height, why, {}, wide_w, std::move(tuning));
  EXPECT_TRUE(why.empty()) << arm << ": " << why;
  if (!why.empty() || !tk::runsKernels(dev)) return r;
  const Planes want = run_node(dev, harness_registry(against.o), desc, none, 1, width, height, why, {}, 64, against.tuning);
  EXPECT_TRUE(why.empty()) << arm << ": the run it is compared with: " << why;
  if (!why.empty()) return r;
  compare(node, want, 0, r);
  std::printf("{\"arm\": \"%s\", \"size\": [%u, %u], \"wide_w\": %d, \"pixels\": %llu, "
              "\"colour_words_differing\": %llu, \"bs_words_differing\": %llu, \"ids_differing\": %llu}\n",
              arm, width, height, wide_w, (unsigned long long)r.pixels, (unsigned long long)r.colour,
              (unsigned long long)r.bs, (unsigned long long)r.ids);
  for (const Miss& m : r.first)
    std::printf("{\"arm\": \"%s\", \"mismatch\": \"%s\", \"x\": %u, \"y\": %u, \"word\": %u, \"node\": \"0x%08x\", "
                "\"want\": \"0x%08x\"}\n",
                arm, m.what, m.x, m.y, m.word, m.node, m.want);
  std::fflush(stdout);
  return r;
}

// A cut straddling the simple/complex boundary (the coordinator's proof of the fused form, 2026-12-16): chunks of 7
// groups through N3's lowering (straddle_stand_in, a test input, and the same bound), so on every frame whose simple
// groups are not a multiple of 7 one chunk's one dispatch runs both bodies. Equal bytes and ids to production's, over the
// corpus and over a witness: a mixed frame at width 16 (4 tiles a group) whose recorded dispatches include one that
// holds both lists and a simple list ending part-way through a group, so the fused entry's partial simple group and
// its first complex group run in one dispatch.
TEST(Overlay2dCheck, ACutStraddlingTheListBoundaryGivesEqualBytes) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  const Differences r = run_corpus(*d, harness_registry(straddle_stand_in()), "straddle-cut", 64, {stand_in_bound()});
  EXPECT_EQ(r.ok(), 0u);
  {
    constexpr int kWide = 16;
    constexpr std::uint32_t kTpw = 64 / kWide, kW = 170, kH = 90;
    std::vector<Options::Dispatched> seen;
    Options o = straddle_stand_in();
    o.observe = [&](const Options::Dispatched& x) { seen.push_back(x); };
    const Differences w = run_one(*d, o, "straddle-witness", pattern("mixed", 8, kW, kH), kW, kH, kWide,
                                  {stand_in_bound()});
    EXPECT_EQ(w.ok(), 0u);
    std::size_t witnessed = 0;
    for (const Options::Dispatched& x : seen)
      witnessed += x.form == ResolveForm::Fused && x.push.u.simple_n % kTpw != 0 && x.push.u.complex_n > 0;
    EXPECT_GT(seen.size(), 1u) << "the witness is cut";
    EXPECT_EQ(witnessed, 1u) << "one dispatch holds a partial simple group and the complex list's head";
    if (tk::runsKernels(*d)) EXPECT_EQ(w.pixels, std::uint64_t(kW) * kH);
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// The fused grid past one row (bind.py's FUSED, cost.h's fused_grid): a mixed frame of just over 65,535 groups, uncut,
// in one dispatch of two rows whose last group is past both lists, at width 64 and at width 16 (4 tiles a group, both
// lists ending part-way through a group); and each list alone past 65,535 groups at width 16. Equal bytes and ids to the
// same frame cut into chunks of 10,007 groups (a prime), each of whose grids is one row.
constexpr std::uint32_t kOneRowGroups = 10'007;
Against in_one_row_chunks() { return {cut_stand_in(kOneRowGroups), {stand_in_bound()}}; }
TEST(Overlay2dCheck, AFusedGridPastOneRowGivesEqualBytes) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  constexpr std::uint32_t kW = 5056, kH = 3324;  // 79 x 831 tiles at width 64: 65,649 groups, an odd count
  std::size_t past = 0;
  for (int wide : {64, 16}) {
    const std::string arm = "fused-two-rows-w" + std::to_string(wide);
    std::vector<Options::Dispatched> seen;
    Options o;
    o.observe = [&](const Options::Dispatched& x) { seen.push_back(x); };
    // A STAND-IN row (a test input) that keeps the frame uncut on every class: a femtosecond a group and no count, so
    // N3's lowering holds it in one chunk under the default bound (apple_tile's production row would cut it).
    graph::Cost uncut;
    uncut.unit = graph::Cost::Fs::fs(1);
    o.costs = {{gpu::DeviceClass::AppleTile, uncut}, {gpu::DeviceClass::VulkanCore, uncut}};
    const Differences r = run_one(*d, o, arm.c_str(), pattern("mixed", 8, kW, kH), kW, kH, wide, {}, in_one_row_chunks());
    EXPECT_EQ(r.ok(), 0u) << arm;
    ASSERT_EQ(seen.size(), 1u) << arm << ": uncut, one dispatch";
    const Options::Dispatched& x = seen.front();
    const std::uint32_t tpw = 64 / wide;
    const std::uint64_t units = (x.push.u.simple_n + tpw - 1) / tpw + (x.push.u.complex_n + tpw - 1) / tpw;
    EXPECT_GT(x.push.u.simple_n, 0u) << arm;
    EXPECT_GT(x.push.u.complex_n, 0u) << arm;
    EXPECT_GT(units, 65535u) << arm << ": past one row";
    EXPECT_EQ(x.y, 2u) << arm;
    EXPECT_GE(std::uint64_t(x.x) * x.y, units) << arm;
    EXPECT_LT(std::uint64_t(x.x) * x.y - units, x.y) << arm << ": compact";
    past += std::uint64_t(x.x) * x.y > units;
    if (tk::runsKernels(*d)) EXPECT_EQ(r.pixels, std::uint64_t(kW) * kH) << arm;
  }
  EXPECT_GE(past, 1u) << "width 64's odd count launches a group past both lists";
  // One list alone past one row (the coordinator's witness of the compact grid's rebuilt row coordinate): every group
  // simple, then every group complex, at width 16 (4 tiles a group) over 513 x 513 wide tiles, 65,793 groups with a
  // partial last one, so the body's list-local group index reaches 65,535 and more (row 1 of a list's own grid).
  constexpr std::uint32_t kOneW = 8208, kOneH = 2052;
  for (const auto& [kind, n, complex] : {std::tuple<const char*, std::uint32_t, bool>{"solid", 1, false},
                                         {"crossing_full", 2, true}}) {
    const std::string arm = std::string("fused-one-list-") + (complex ? "complex" : "simple") + "-w16";
    std::vector<Options::Dispatched> seen;
    Options o;
    o.observe = [&](const Options::Dispatched& x) { seen.push_back(x); };
    graph::Cost uncut;  // the same STAND-IN row: one chunk on every class
    uncut.unit = graph::Cost::Fs::fs(1);
    o.costs = {{gpu::DeviceClass::AppleTile, uncut}, {gpu::DeviceClass::VulkanCore, uncut}};
    const Differences r = run_one(*d, o, arm.c_str(), pattern(kind, n, kOneW, kOneH), kOneW, kOneH, 16, {}, in_one_row_chunks());
    EXPECT_EQ(r.ok(), 0u) << arm;
    ASSERT_EQ(seen.size(), 1u) << arm << ": uncut, one dispatch";
    const Options::Dispatched& x = seen.front();
    constexpr std::uint32_t tpw = 64 / 16;
    const std::uint32_t list_n = complex ? x.push.u.complex_n : x.push.u.simple_n;
    const std::uint32_t other_n = complex ? x.push.u.simple_n : x.push.u.complex_n;
    const std::uint64_t groups = (std::uint64_t(list_n) + tpw - 1) / tpw;
    std::printf("{\"arm\": \"%s\", \"list_tiles\": %u, \"other_list_tiles\": %u, \"groups\": %llu, \"grid\": [%u, %u]}\n",
                arm.c_str(), list_n, other_n, (unsigned long long)groups, x.x, x.y);
    EXPECT_EQ(other_n, 0u) << arm << ": one list alone";
    EXPECT_GT(groups, 65535u) << arm << ": a list-local group index of 65,535 or more (a non-zero row of the list's own grid)";
    EXPECT_NE(list_n % tpw, 0u) << arm << ": the list ends part-way through a group";
    EXPECT_EQ(x.y, 2u) << arm;
    EXPECT_EQ(fused_grid(groups).x, x.x) << arm;
    if (tk::runsKernels(*d)) EXPECT_EQ(r.pixels, std::uint64_t(kOneW) * kOneH) << arm;
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// The boundary cut (node.h's ResolveForm::Boundary: a pass a list, each chunk one dispatch of the list's own entry)
// gives the same bytes and ids: over the corpus as production's rows lower it, forced to the finest chunk, and at the
// straddle-sized cut (each list cut on its own axis, so no chunk crosses); on a frame of the simple list alone, of the
// complex list alone, and of both, each compared with the fused form, its calls on exactly the lists the frame holds;
// and each list alone past one row of its grid (8208 x 2052 at width 16: 65,793 groups), one dispatch of two rows.
TEST(Overlay2dCheck, TheBoundaryCutGivesEqualBytes) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  Options b;
  b.form = ResolveForm::Boundary;
  for (const auto& [arm, o, tuning] :
       {std::tuple<const char*, Options, std::vector<std::pair<std::string, std::uint64_t>>>{"boundary", b, {}},
        {"boundary-finest-cut", finest_stand_in(b), {stand_in_bound()}},
        {"boundary-straddle-cut", straddle_stand_in(b), {stand_in_bound()}}}) {
    const Differences r = run_corpus(*d, harness_registry(o), arm, 64, tuning);
    EXPECT_EQ(r.ok(), 0u) << arm;
  }
  Options fused;
  fused.form = ResolveForm::Fused;
  for (const auto& [name, kind, n, simple, complex] :
       {std::tuple<const char*, const char*, std::uint32_t, bool, bool>{"simple-only", "solid", 2, true, false},
        {"complex-only", "crossing_full", 4, false, true},
        {"both", "mixed", 8, true, true}}) {
    const std::string arm = std::string("boundary-") + name;
    constexpr std::uint32_t kW = 640, kH = 360;
    std::vector<Options::Dispatched> seen;
    Options o = b;
    o.observe = [&](const Options::Dispatched& x) { seen.push_back(x); };
    const Differences r = run_one(*d, o, arm.c_str(), pattern(kind, n, kW, kH), kW, kH, 64, {}, {fused});
    EXPECT_EQ(r.ok(), 0u) << arm << ": against the fused form";
    if (tk::runsKernels(*d)) EXPECT_EQ(r.pixels, std::uint64_t(kW) * kH) << arm;
    std::size_t on[2] = {0, 0};
    for (const Options::Dispatched& x : seen) ++on[x.complex];
    EXPECT_EQ(on[0] > 0, simple) << arm << ": the simple pass dispatches exactly where the frame holds simple tiles";
    EXPECT_EQ(on[1] > 0, complex) << arm << ": the complex pass likewise";
  }
  constexpr std::uint32_t kOneW = 8208, kOneH = 2052;
  for (const auto& [kind, n, complex] : {std::tuple<const char*, std::uint32_t, bool>{"solid", 1, false},
                                         {"crossing_full", 2, true}}) {
    const std::string arm = std::string("boundary-one-list-") + (complex ? "complex" : "simple") + "-w16";
    std::vector<Options::Dispatched> seen;
    Options o = b;
    o.observe = [&](const Options::Dispatched& x) { seen.push_back(x); };
    graph::Cost uncut;  // a STAND-IN row (a test input): one chunk on every class
    uncut.unit = graph::Cost::Fs::fs(1);
    o.costs = {{gpu::DeviceClass::AppleTile, uncut, uncut, uncut}, {gpu::DeviceClass::VulkanCore, uncut, uncut, uncut}};
    const Differences r = run_one(*d, o, arm.c_str(), pattern(kind, n, kOneW, kOneH), kOneW, kOneH, 16, {}, in_one_row_chunks());
    EXPECT_EQ(r.ok(), 0u) << arm;
    ASSERT_EQ(seen.size(), 1u) << arm << ": uncut, one dispatch of the one list";
    const Options::Dispatched& x = seen.front();
    EXPECT_EQ(x.complex, complex) << arm;
    constexpr std::uint32_t tpw = 64 / 16;
    const std::uint32_t list_n = complex ? x.push.u.complex_n : x.push.u.simple_n;
    const std::uint64_t groups = (std::uint64_t(list_n) + tpw - 1) / tpw;
    EXPECT_GT(groups, 65535u) << arm;
    EXPECT_EQ(x.y, 2u) << arm << ": the grid's second row";
    EXPECT_EQ(x.x, 65535u) << arm;
    if (tk::runsKernels(*d)) EXPECT_EQ(r.pixels, std::uint64_t(kOneW) * kOneH) << arm;
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// The width sweep (D11's tuning, the plan's purity sweep): the node at each other wide-tile width it can choose gives the
// Y5 and ids that it makes at 64. The width changes the strips and the work, never the bytes.
TEST(Overlay2dCheck, EveryWideTileWidthGivesEqualBytes) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  for (int w : {8, 16, 32}) {
    const std::string arm = "width-" + std::to_string(w);
    const Differences r = run_corpus(*d, harness_registry(), arm.c_str(), w);
    EXPECT_EQ(r.ok(), 0u) << arm;
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// D8: a section with no command writes zero records over every wide tile of its steps, and zero ids when it opens.
TEST(Overlay2dCheck, AnOverlayThatDrawsNothingWritesZeros) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  PathStore store;
  const auto reg = harness_registry();
  std::uint32_t checked = 0;
  for (const Fixture& f : fixtures(store)) {
    std::vector<std::uint32_t> nothing;
    if (f.name == "draws-nothing") nothing = {0};
    else if (f.name == "draws-nothing-opening-and-middle") nothing = {0, 4};
    else continue;
    std::string error;
    const Planes p = run_node(*d, reg, f.d, [&](const ir::Hash& h) { return store(h); }, f.steps, 160, 90, error);
    ASSERT_TRUE(error.empty()) << f.name << ": " << error;
    const std::uint64_t plane = std::uint64_t(p.width) * p.height;
    std::uint64_t words = 0, ids = 0;
    for (std::uint32_t k : nothing)
      for (std::uint64_t i = plane * 4 * k; i < plane * 4 * (k + 1); ++i) words += p.y5[i] != 0;
    for (std::uint32_t v : p.ids) ids += v != 0;
    std::printf("{\"arm\": \"d8\", \"entry\": \"fixture %s\", \"steps_checked\": %zu, \"nonzero_words\": %llu, "
                "\"nonzero_ids\": %llu}\n",
                f.name.c_str(), nothing.size(), (unsigned long long)words, (unsigned long long)ids);
    std::fflush(stdout);
    EXPECT_EQ(words, 0u) << f.name;
    EXPECT_EQ(ids, 0u) << f.name << ": the opening step draws nothing";
    ++checked;
  }
  EXPECT_EQ(checked, 2u);
  EXPECT_TRUE(tk::noErrors(*d));
}

namespace prefill_layout = controls::push::overlay2d_prefill_ids;
static_assert(prefill_layout::gP::size == sizeof(PrefillPush) &&
              prefill_layout::gP::offset::pattern == offsetof(PrefillPush, pattern) &&
              prefill_layout::gP::offset::ids == offsetof(PrefillPush, ids));

TEST(Overlay2dCheck, TwoPoisonPatternsGiveEqualProducts) {
  {
    // A probe of the executor, opened as every case opens its device (no device: the case fails or skips by name).
    PLD_GPU_OPEN(probe, tk::options());
    PLD_GPU_COMPARES_KERNEL_BYTES(*probe);
  }
  ASSERT_EQ(gpu::pushBytesOf(*controls::overlay2d_prefill_ids(), "prefill_ids"), sizeof(PrefillPush));
  PathStore store;
  const auto all = fixtures(store);
  // Each run's poison reaches the frame-local memory the layer fills; the ids texture, private on Metal, is written with
  // the run's own pattern by the ordered prefill pass, so a pixel the resolve does not store differs between the runs.
  // The ids0 control stores no zero id and must be caught.
  struct Arm {
    const char* name;
    std::shared_ptr<const gpu::ShaderModule> ids;
    bool equal;
    std::optional<ResolveForm> form;
  };
  // The boundary cut's arm: its two passes together write every byte of the product and every id (one complementary
  // set: its first emitted chunk declares the outputs Write and every later one ReadWrite, neither reading them), so its
  // two poisoned runs are equal too. Its ids0 control shows the prefill's pattern still reaches an unstored id under the
  // set's Write (a Write after the prefill's Write is ordered, never a discard), so the arm would catch a missed pixel.
  for (const Arm& arm : {Arm{"production", nullptr, true, std::nullopt},
                         Arm{"ids0 control", controls::overlay2d_ids0_resolve_ids(), false, std::nullopt},
                         Arm{"boundary", nullptr, true, ResolveForm::Boundary},
                         Arm{"boundary ids0 control", controls::overlay2d_ids0_resolve_ids(), false,
                             ResolveForm::Boundary}})
    for (const Fixture& f : all) {
      if (f.name != "absent-opening-and-middle" && f.name != "one-step" && f.name != "draws-nothing-opening-and-middle")
        continue;
      // The node resolves the ids only where the opening step draws (has a node); else the capture zero-fills them, no
      // prefill or resolve runs, and even the control's two runs are equal.
      const bool ids_resolved = !f.d->overlay.empty() && f.d->overlay[0] && !f.d->overlay[0]->draws.empty();
      const bool expect_equal = arm.equal || !ids_resolved;
      bool equal = false;
      int call = 0;
      const tk::Case run = [&](gpu::Device& dev) {
        say_validation(dev);
        Options o;
        o.ids = arm.ids;
        o.form = arm.form;
        o.prefill = controls::overlay2d_prefill_ids();
        o.prefill_pattern = call++ == 0 ? 0xA5A5A5A5u : 0x5A5A5A5Au;
        std::string error;
        const Planes p = run_node(dev, harness_registry(o), f.d, [&](const ir::Hash& h) { return store(h); }, f.steps, 160,
                                  90, error);
        EXPECT_TRUE(error.empty()) << error;
        tk::Captures c(2);
        c[0].resize(p.y5.size() * 4);
        std::memcpy(c[0].data(), p.y5.data(), c[0].size());
        c[1].resize(p.ids.size() * 4);
        std::memcpy(c[1].data(), p.ids.data(), c[1].size());
        return c;
      };
      EXPECT_TRUE(tk::poisonRuns(run, equal)) << arm.name << " " << f.name;
      EXPECT_EQ(call, 2) << "two runs, two patterns";
      EXPECT_EQ(equal, expect_equal) << arm.name << " " << f.name
                                     << (expect_equal ? ": a byte of the product or the ids was not written"
                                                      : ": the control's unstored zero ids were not caught");
      std::printf("{\"arm\": \"poison\", \"modules\": \"%s\", \"entry\": \"fixture %s\", \"equal\": %d}\n", arm.name,
                  f.name.c_str(), int(equal));
      std::fflush(stdout);
    }
}

// N3's reuse on this node: two frames whose overlay sections are equal (the hash leaves entities out) and whose entities
// differ. The second frame with its overlay read from the store (the first's published product) gives the bytes it gives
// when it makes its own, and its ids are its own, never the first frame's.
TEST(Overlay2dCheck, AHeldOverlayGivesTheSameFrameReadFromTheStore) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  PathStore store;
  const Resources res = [&store](const ir::Hash& h) { return store(h); };
  const auto reg = harness_registry();
  for (std::uint32_t steps : {1u, 8u}) {
    SCOPED_TRACE("steps " + std::to_string(steps));
    const auto make = [&](std::uint32_t entity_base) {
      scene::DescriptionBuilder b;
      b.view(view());
      b.overlay_step(scene_draws(store, entity_base));  // one described step: a held overlay, broadcast over the steps
      return b.finish();
    };
    const auto first = make(10), second = make(500);
    ASSERT_EQ(first->overlay[0]->hash, second->overlay[0]->hash);
    LocalResolver shared(*d, d->derivedBudget());
    std::set<ir::Hash> overlays;  // the capture's own products are never published, so every frame records it
    shared.policy = [&](const ProductRequest& r) {
      if (!r.label.starts_with(regions::kOverlay)) return Answer::Keep;  // by its form: "<form>@<node>"
      overlays.insert(r.key);
      return Answer::Publish;
    };
    const auto run = [&](const std::shared_ptr<const scene::FrameDescription>& f, LocalResolver* r) {
      std::string error;
      Planes p = run_node(*d, reg, f, res, steps, 160, 90, error, {}, 64, {}, r);
      EXPECT_TRUE(error.empty()) << error;
      return p;
    };
    const Planes own = run(second, nullptr);
    const Planes opener = run(first, &shared);
    const std::size_t published = overlays.size(), asked = shared.asked().size();
    EXPECT_GE(published, 1u);
    const Planes read = run(second, &shared);
    std::uint64_t reads = 0;  // the store answers a key it holds without asking its policy
    for (std::size_t i = asked; i < shared.asked().size(); ++i) reads += overlays.contains(shared.asked()[i]);
    EXPECT_GE(reads, 1u) << "the second frame's overlay was not read from the store";
    EXPECT_EQ(overlays.size(), published) << "the second frame made a colour of its own";
    if (!tk::runsKernels(*d)) continue;
    Differences r;
    compare(read, own, 0, r);
    EXPECT_EQ(r.ok(), 0u) << "steps " << steps << ": colour " << r.colour << ", b_s " << r.bs << ", ids " << r.ids;
    EXPECT_NE(read.ids, opener.ids) << "the fixture's entities differ, so the ids must";
    std::printf("{\"arm\": \"held\", \"steps\": %u, \"reads\": %llu, \"pixels\": %llu, \"differing\": %llu}\n", steps,
                (unsigned long long)reads, (unsigned long long)r.pixels, (unsigned long long)r.ok());
    std::fflush(stdout);
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// Each control moves one observable by one bounded step and must fail its own comparison only.
TEST(Overlay2dCheck, EachNegativeControlFailsItsOwnComparisonOnly) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);  // a control moves bytes only a kernel writes
  struct Control {
    const char* name;
    std::shared_ptr<const gpu::ShaderModule> plain, ids;
    int observable;  // 0 colour, 1 b_s, 2 ids
  };
  for (const Control& c : {Control{"colour", controls::overlay2d_colour_resolve(), controls::overlay2d_colour_resolve_ids(), 0},
                           Control{"bs", controls::overlay2d_bs_resolve(), controls::overlay2d_bs_resolve_ids(), 1},
                           Control{"ids", controls::overlay2d_ids_resolve(), controls::overlay2d_ids_resolve_ids(), 2}}) {
    Options o;
    o.plain = c.plain;
    o.ids = c.ids;
    const Differences r = run_corpus(*d, harness_registry(o), c.name);
    EXPECT_EQ(r.colour > 0, c.observable == 0) << c.name;
    EXPECT_EQ(r.bs > 0, c.observable == 1) << c.name;
    EXPECT_EQ(r.ids > 0, c.observable == 2) << c.name;
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
