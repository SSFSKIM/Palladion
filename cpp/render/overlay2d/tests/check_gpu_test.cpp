// pld-overlay2d-check: engine.overlay2d's identity harness (D13a, D8, D21's forced cut, the poison test and the
// negative controls). On a GPU it compares, per logical step, the node's Y5 records and the opening ids, byte for
// byte, with today's GpuResolve on the same physical device for the same frame; on the trace device
// (PALLADION_GPU_EXECUTOR=trace-apple / trace-vulkan) it runs the node's whole flow and compares nothing (no kernel
// runs there).
//
// Corpus: the fixtures (fixtures.h) and the frames of each package in PLD_OVERLAY2D_PACKAGES ("<package>@<W>x<H>[,...]",
// built by strips_corpus.py), under each shutter-step count of PLD_OVERLAY2D_STEPS ("1,8"), and D20's descriptions of
// the PDL capture in PLD_OVERLAY2D_PDL (W-math, one step, at each scale of PLD_OVERLAY2D_PDL_SCALES, "1,2" by default).
// PLD_OVERLAY2D_FRAMES picks the frames of each package and capture entry:
// - "all" (the default): every frame (the identity arms, run without validation once the covering battery passed);
// - "cover": the covering subset (the validated battery). Each frame's shape signature is read on a trace device of
//   the GPU's class: the passes its unit records, its section count and absent steps, and per section whether it has
//   a command, whether it writes the ids, its dispatches' grid shapes (one- or two-dimensional, per list) and its
//   chunk counts under the forced cut (in powers of two, per list), from `dispatches`, which is what `record` records.
//   The subset is the first frame, the middle frame and the first frame of each distinct signature; its line gives
//   both signature counts, and a subset that misses a signature fails.
// Lines on stdout, each flushed: per entry, what it compared against what its descriptions say it should and what
// differed (colour words, b_s words, ids), with the seconds spent in the node's runs, the oracle's and the comparison;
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

/// Runs the corpus on `dev` with `reg`, against the oracle when there is one; returns the totals and prints a line per
/// entry, then its first mismatches.
Differences run_corpus(gpu::Device& dev, std::shared_ptr<const RegistrySnapshot> reg, const Reference& ref,
                       const char* arm, int wide_w = 64, std::vector<std::pair<std::string, std::uint64_t>> tuning = {}) {
  Oracle* oracle = ref.oracle.get();
  const bool compared = bool(ref);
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
  if (ref.determinism) {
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
    double node_s = 0, oracle_s = 0, compare_s = 0;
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
      Planes want;
      if (oracle) {
        want = oracle->run(*d, e.steps, e.width, e.height, e.resources, tier0::Mode::Hybrid64);
      } else {
        // Test-only: PLD_OVERLAY2D_FAIL_REFERENCE=1 fails each reference run's submission (where the backend has the
        // hook), to show a failed reference leaves the frame out.
        if (const char* v = std::getenv("PLD_OVERLAY2D_FAIL_REFERENCE"); v && std::string(v) == "1")
          tk::armNext(dev, tk::Hook::FailSubmission);
        want = run_node(dev, production, d, e.resources, e.steps, e.width, e.height, why, production_warmed);
        if (!why.empty()) {  // the frame failed: reported, and left out of the comparison and its totals
          ADD_FAILURE() << e.name << " frame " << i << ": the reference run: " << why;
          oracle_s += since(t);
          continue;
        }
      }
      oracle_s += since(t);
      t = Clock::now();
      compare(node, want, i, r);
      compare_s += since(t);
    }
    run_total += frames_run;
    std::printf("{\"arm\": \"%s\", \"entry\": \"%s\", \"frames_run\": %llu, \"frames\": %llu, \"frames_expected\": %zu, "
                "\"frames_in_entry\": %zu, \"steps\": %llu, \"steps_expected\": %llu, \"pixels\": %llu, "
                "\"pixels_expected\": %llu, \"id_planes\": %llu, \"colour_words_differing\": %llu, "
                "\"bs_words_differing\": %llu, \"ids_differing\": %llu, \"node_s\": %.2f, \"oracle_s\": %.2f, "
                "\"compare_s\": %.2f}\n",
                arm, e.name.c_str(), (unsigned long long)frames_run, (unsigned long long)r.frames, e.pick.size(),
                e.frames.size(), (unsigned long long)r.steps, (unsigned long long)(compared ? expected_steps : 0),
                (unsigned long long)r.pixels,
                (unsigned long long)(compared ? expected_steps * std::uint64_t(e.width) * e.height : 0),
                (unsigned long long)r.id_planes, (unsigned long long)r.colour, (unsigned long long)r.bs,
                (unsigned long long)r.ids, node_s, oracle_s, compare_s);
    for (const Miss& m : r.first)
      std::printf("{\"arm\": \"%s\", \"entry\": \"%s\", \"mismatch\": \"%s\", \"frame\": %llu, \"step\": %u, \"x\": %u, "
                  "\"y\": %u, \"word\": %u, \"node\": \"0x%08x\", \"oracle\": \"0x%08x\"}\n",
                  arm, e.name.c_str(), m.what, (unsigned long long)m.frame, m.step, m.x, m.y, m.word, m.node, m.oracle);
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

TEST(Overlay2dCheck, NodeLevelIdentityWithTodaysResolve) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  if (tk::runsKernels(*d)) {
    ASSERT_EQ(d->validationState().api, tk::options().validation) << "the layer is as the run asked";
  }
  const Reference ref = reference_for(*d);
  const Differences r = run_corpus(*d, harness_registry(), ref, "node");
  EXPECT_EQ(r.colour, 0u);
  EXPECT_EQ(r.bs, 0u);
  EXPECT_EQ(r.ids, 0u);
  if (ref) EXPECT_GT(r.frames, 0u);
  EXPECT_TRUE(tk::noErrors(*d));
  if (ref.oracle) EXPECT_EQ(ref.oracle->errors(), 0u) << "the oracle's device reported errors";
}

TEST(Overlay2dCheck, AForcedCutToTheFinestChunkGivesEqualBytes) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  const Reference ref = reference_for(*d);
  // Forced to the finest chunk through N3's lowering: the stand-in row (a test input) and its bound in the preset.
  const Differences r = run_corpus(*d, harness_registry(finest_stand_in()), ref, "finest-cut", 64, {stand_in_bound()});
  EXPECT_EQ(r.ok(), 0u);
  EXPECT_TRUE(tk::noErrors(*d));
  if (ref.oracle) EXPECT_EQ(ref.oracle->errors(), 0u) << "the oracle's device reported errors";
}

/// One synthetic frame (sweep_patterns.h, one step) through the node's registry `reg` and the reference, compared, with
/// the arm's line; `seen` collects the node's dispatch calls (Options::observe, set on `o` before the registry is built).
Differences run_one(gpu::Device& dev, const Options& o, const Reference& ref, const char* arm,
                    std::shared_ptr<const scene::FrameDescription> desc, std::uint32_t width, std::uint32_t height,
                    int wide_w, std::vector<std::pair<std::string, std::uint64_t>> tuning = {}) {
  Differences r;
  const Resources none = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };
  std::string why;
  const Planes node = run_node(dev, harness_registry(o), desc, none, 1, width, height, why, {}, wide_w, std::move(tuning));
  EXPECT_TRUE(why.empty()) << arm << ": " << why;
  if (!why.empty() || !ref) return r;
  Planes want;
  if (ref.oracle) {
    want = ref.oracle->run(*desc, 1, width, height, none, tier0::Mode::Hybrid64);
  } else {
    want = run_node(dev, harness_registry(), desc, none, 1, width, height, why);
    EXPECT_TRUE(why.empty()) << arm << ": the reference run: " << why;
    if (!why.empty()) return r;
  }
  compare(node, want, 0, r);
  std::printf("{\"arm\": \"%s\", \"size\": [%u, %u], \"wide_w\": %d, \"pixels\": %llu, "
              "\"colour_words_differing\": %llu, \"bs_words_differing\": %llu, \"ids_differing\": %llu}\n",
              arm, width, height, wide_w, (unsigned long long)r.pixels, (unsigned long long)r.colour,
              (unsigned long long)r.bs, (unsigned long long)r.ids);
  for (const Miss& m : r.first)
    std::printf("{\"arm\": \"%s\", \"mismatch\": \"%s\", \"x\": %u, \"y\": %u, \"word\": %u, \"node\": \"0x%08x\", "
                "\"oracle\": \"0x%08x\"}\n",
                arm, m.what, m.x, m.y, m.word, m.node, m.oracle);
  std::fflush(stdout);
  return r;
}

// A cut straddling the simple/complex boundary (the coordinator's proof of the fused form, 2026-12-16): chunks of 7
// groups through N3's lowering (straddle_stand_in, a test input, and the same bound), so on every frame whose simple
// groups are not a multiple of 7 one chunk's one dispatch runs both bodies. Equal bytes and ids to today's, over the
// corpus and over a witness: a mixed frame at width 16 (4 tiles a group) whose recorded dispatches include one that
// holds both lists and a simple list ending part-way through a group, so the fused entry's partial simple group and
// its first complex group run in one dispatch.
TEST(Overlay2dCheck, ACutStraddlingTheListBoundaryGivesEqualBytes) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  const Reference ref = reference_for(*d);
  const Differences r = run_corpus(*d, harness_registry(straddle_stand_in()), ref, "straddle-cut", 64, {stand_in_bound()});
  EXPECT_EQ(r.ok(), 0u);
  {
    constexpr int kWide = 16;
    constexpr std::uint32_t kTpw = 64 / kWide, kW = 170, kH = 90;
    std::vector<Options::Dispatched> seen;
    Options o = straddle_stand_in();
    o.observe = [&](const Options::Dispatched& x) { seen.push_back(x); };
    const Differences w = run_one(*d, o, ref, "straddle-witness", pattern("mixed", 8, kW, kH), kW, kH, kWide,
                                  {stand_in_bound()});
    EXPECT_EQ(w.ok(), 0u);
    std::size_t witnessed = 0;
    for (const Options::Dispatched& x : seen)
      witnessed += x.form == ResolveForm::Fused && x.push.u.simple_n % kTpw != 0 && x.push.u.complex_n > 0;
    EXPECT_GT(seen.size(), 1u) << "the witness is cut";
    EXPECT_EQ(witnessed, 1u) << "one dispatch holds a partial simple group and the complex list's head";
    if (ref) EXPECT_EQ(w.pixels, std::uint64_t(kW) * kH);
  }
  EXPECT_TRUE(tk::noErrors(*d));
  if (ref.oracle) EXPECT_EQ(ref.oracle->errors(), 0u) << "the oracle's device reported errors";
}

// The fused grid past one row (bind.py's FUSED, cost.h's fused_grid): a mixed frame of just over 65,535 groups, uncut,
// in one dispatch of two rows whose last group is past both lists, at width 64 and at width 16 (4 tiles a group, both
// lists ending part-way through a group); and each list alone past 65,535 groups at width 16. Equal bytes and ids to
// today's, whose lists each take their own grid.
TEST(Overlay2dCheck, AFusedGridPastOneRowGivesEqualBytes) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  const Reference ref = reference_for(*d);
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
    const Differences r = run_one(*d, o, ref, arm.c_str(), pattern("mixed", 8, kW, kH), kW, kH, wide);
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
    if (ref) EXPECT_EQ(r.pixels, std::uint64_t(kW) * kH) << arm;
  }
  EXPECT_GE(past, 1u) << "width 64's odd count launches a group past both lists";
  // One list alone past one row (the coordinator's witness of the compact grid's rebuilt row coordinate): every group
  // simple, then every group complex, at width 16 (4 tiles a group) over 513 x 513 wide tiles, 65,793 groups with a
  // partial last one, so the body's list-local group index reaches 65,535 and more (row 1 of today's grid).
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
    const Differences r = run_one(*d, o, ref, arm.c_str(), pattern(kind, n, kOneW, kOneH), kOneW, kOneH, 16);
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
    EXPECT_GT(groups, 65535u) << arm << ": a list-local group index of 65,535 or more (a non-zero row on today's grid)";
    EXPECT_NE(list_n % tpw, 0u) << arm << ": the list ends part-way through a group";
    EXPECT_EQ(x.y, 2u) << arm;
    EXPECT_EQ(fused_grid(groups).x, x.x) << arm;
    if (ref) EXPECT_EQ(r.pixels, std::uint64_t(kOneW) * kOneH) << arm;
  }
  EXPECT_TRUE(tk::noErrors(*d));
  if (ref.oracle) EXPECT_EQ(ref.oracle->errors(), 0u) << "the oracle's device reported errors";
}

// The boundary cut (node.h's ResolveForm::Boundary: a pass a list, each chunk one dispatch of today's entry for its
// list) gives today's bytes and ids: over the corpus as production's rows lower it, forced to the finest chunk, and at
// the straddle-sized cut (each list cut on its own axis, so no chunk crosses); on a frame of the simple list alone, of
// the complex list alone, and of both, each compared byte for byte with the fused form's own run on this device as
// well as with the reference, its calls on exactly the lists the frame holds; and each list alone past one grid row of
// today's grid (8208 x 2052 at width 16: 65,793 groups), one dispatch of two rows.
TEST(Overlay2dCheck, TheBoundaryCutGivesEqualBytes) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  const Reference ref = reference_for(*d);
  Options b;
  b.form = ResolveForm::Boundary;
  for (const auto& [arm, o, tuning] :
       {std::tuple<const char*, Options, std::vector<std::pair<std::string, std::uint64_t>>>{"boundary", b, {}},
        {"boundary-finest-cut", finest_stand_in(b), {stand_in_bound()}},
        {"boundary-straddle-cut", straddle_stand_in(b), {stand_in_bound()}}}) {
    const Differences r = run_corpus(*d, harness_registry(o), ref, arm, 64, tuning);
    EXPECT_EQ(r.ok(), 0u) << arm;
  }
  const Resources none = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };
  Options fused;
  fused.form = ResolveForm::Fused;
  const auto fused_reg = harness_registry(fused);
  for (const auto& [name, kind, n, simple, complex] :
       {std::tuple<const char*, const char*, std::uint32_t, bool, bool>{"simple-only", "solid", 2, true, false},
        {"complex-only", "crossing_full", 4, false, true},
        {"both", "mixed", 8, true, true}}) {
    const std::string arm = std::string("boundary-") + name;
    constexpr std::uint32_t kW = 640, kH = 360;
    std::vector<Options::Dispatched> seen;
    Options o = b;
    o.observe = [&](const Options::Dispatched& x) { seen.push_back(x); };
    const auto desc = pattern(kind, n, kW, kH);
    const Differences r = run_one(*d, o, ref, arm.c_str(), desc, kW, kH, 64);
    EXPECT_EQ(r.ok(), 0u) << arm;
    std::size_t on[2] = {0, 0};
    for (const Options::Dispatched& x : seen) ++on[x.complex];
    EXPECT_EQ(on[0] > 0, simple) << arm << ": the simple pass dispatches exactly where the frame holds simple tiles";
    EXPECT_EQ(on[1] > 0, complex) << arm << ": the complex pass likewise";
    // Against the fused form's own run on this device, byte for byte.
    std::string why;
    const Planes cut = run_node(*d, harness_registry(b), desc, none, 1, kW, kH, why);
    ASSERT_TRUE(why.empty()) << arm << ": " << why;
    const Planes one = run_node(*d, fused_reg, desc, none, 1, kW, kH, why);
    ASSERT_TRUE(why.empty()) << arm << " (fused): " << why;
    if (tk::runsKernels(*d)) {
      Differences f;
      compare(cut, one, 0, f);
      std::printf("{\"arm\": \"%s-vs-fused\", \"pixels\": %llu, \"colour_words_differing\": %llu, "
                  "\"bs_words_differing\": %llu, \"ids_differing\": %llu}\n",
                  arm.c_str(), (unsigned long long)f.pixels, (unsigned long long)f.colour, (unsigned long long)f.bs,
                  (unsigned long long)f.ids);
      std::fflush(stdout);
      EXPECT_EQ(f.ok(), 0u) << arm << ": against the fused form";
      EXPECT_EQ(f.pixels, std::uint64_t(kW) * kH) << arm;
    }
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
    const Differences r = run_one(*d, o, ref, arm.c_str(), pattern(kind, n, kOneW, kOneH), kOneW, kOneH, 16);
    EXPECT_EQ(r.ok(), 0u) << arm;
    ASSERT_EQ(seen.size(), 1u) << arm << ": uncut, one dispatch of the one list";
    const Options::Dispatched& x = seen.front();
    EXPECT_EQ(x.complex, complex) << arm;
    constexpr std::uint32_t tpw = 64 / 16;
    const std::uint32_t list_n = complex ? x.push.u.complex_n : x.push.u.simple_n;
    const std::uint64_t groups = (std::uint64_t(list_n) + tpw - 1) / tpw;
    EXPECT_GT(groups, 65535u) << arm;
    EXPECT_EQ(x.y, 2u) << arm << ": today's grid, a second row";
    EXPECT_EQ(x.x, 65535u) << arm;
    if (ref) EXPECT_EQ(r.pixels, std::uint64_t(kOneW) * kOneH) << arm;
  }
  EXPECT_TRUE(tk::noErrors(*d));
  if (ref.oracle) EXPECT_EQ(ref.oracle->errors(), 0u) << "the oracle's device reported errors";
}

// The width sweep (D11's tuning, the plan's purity sweep): the node at each wide-tile width it can choose gives today's
// Y5 and ids, which today's resolve makes at 64. The width changes the strips and the work, never the bytes.
TEST(Overlay2dCheck, EveryWideTileWidthGivesEqualBytes) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  const Reference ref = reference_for(*d);
  for (int w : {8, 16, 32}) {
    const std::string arm = "width-" + std::to_string(w);
    const Differences r = run_corpus(*d, harness_registry(), ref, arm.c_str(), w);
    EXPECT_EQ(r.ok(), 0u) << arm;
  }
  EXPECT_TRUE(tk::noErrors(*d));
  if (ref.oracle) EXPECT_EQ(ref.oracle->errors(), 0u) << "the oracle's device reported errors";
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

// Each control moves one observable by one bounded step and must fail its own comparison only.
TEST(Overlay2dCheck, EachNegativeControlFailsItsOwnComparisonOnly) {
  PLD_GPU_OPEN(d, tk::options());
  say_validation(*d);
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);  // a control moves bytes only a kernel writes
  const Reference ref = reference_for(*d);
  ASSERT_TRUE(ref) << "no reference to compare the controls with";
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
    const Differences r = run_corpus(*d, harness_registry(o), ref, c.name);
    EXPECT_EQ(r.colour > 0, c.observable == 0) << c.name;
    EXPECT_EQ(r.bs > 0, c.observable == 1) << c.name;
    EXPECT_EQ(r.ids > 0, c.observable == 2) << c.name;
    if (ref.oracle) EXPECT_EQ(ref.oracle->errors(), 0u) << c.name << ": the oracle's device reported errors";
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
