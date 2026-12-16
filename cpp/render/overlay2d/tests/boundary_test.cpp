// The boundary cut (node.h's ResolveForm::Boundary; the 2D plan's ruling of 2026-12-16) on the trace devices, where no
// kernel runs: its two passes, a list each, their axes, uses and rows; who writes each pixel (every wide tile is in
// exactly one list, so the simple pass writes the simple list's tiles, the complex pass the complex list's, together
// every tile once) on a frame of the simple list alone, of the complex list alone, and of both; chunks that never cross
// the lists, each one dispatch; and the coordinator's rule 17 (a Calibrated row's chunk records exactly its declared
// dispatches) on every lowering the suite makes. The bytes against the fused form and today's resolve are the
// identity harness's (check_gpu_test.cpp).
//
// An empty list's pass: under today's lowering it still has one chunk, [0, 0), which records nothing; N3's zero-cut
// commit (a zero-extent cut lowering to no chunk) removes it. Until it lands, that chunk is the expected failure named
// for that commit, here by name (each case says which world it ran in), and every case holds in both.
#include <gtest/gtest.h>

#include <map>
#include <set>

#include "frame_fixture.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "sweep_patterns.h"

namespace palladion::render::overlay2d::test {
namespace {

using namespace graph;
using gpu::DeviceClass;

constexpr DeviceClass kBoth[] = {DeviceClass::AppleTile, DeviceClass::VulkanCore};
const Resources kNone = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };

Options boundary(Options o = {}) {
  o.form = ResolveForm::Boundary;
  return o;
}

/// A STAND-IN row (a test input): `k` groups a chunk under the stand-in bound, the same row for both lists.
Cost k_row(std::uint64_t k) {
  Cost c;
  c.unit = Cost::Fs::fs(kStandInBoundNs * 1'000'000 / k);
  return c;
}
/// The same row Calibrated, as a production row would carry it: a swept range for every term it charges and the run's,
/// and its provisional terms (itself).
Cost calibrated(Cost c) {
  c.provenance = Cost::Provenance::Calibrated;
  c.swept = {{"fixed", 0, ~0ull}, {"unit", 0, ~0ull}};
  for (const Cost::CountPrice& p : c.counts) c.swept.push_back({p.name, 0, ~0ull});
  c.swept_run = Cost::RunRange{0, ~0ull};
  c.provisional = Cost::Terms{c.fixed, c.unit, c.counts};
  return c;
}
Options rows(Options o, const Cost& c) {
  o.costs = {{DeviceClass::AppleTile, c, c, c}, {DeviceClass::VulkanCore, c, c, c}};
  return o;
}

/// The three frames of the partition: the simple list alone (translucent fills over every tile), the complex list
/// alone (crossing over every tile), and both (stripes over the top two fifths, fills below).
struct Frame {
  const char* name;
  std::shared_ptr<const scene::FrameDescription> d;
  bool simple, complex;  // which lists hold tiles
};
std::vector<Frame> frames() {
  return {{"simple-only", pattern("solid", 2, 640, 360), true, false},
          {"complex-only", pattern("crossing_full", 4, 640, 360), false, true},
          {"both", pattern("mixed", 8, 640, 360), true, true}};
}

/// One frame's run on a trace device: its section's work, the plan's resolve passes by template, the dispatch calls the
/// node made, and N3's counts.
struct FrameRun {
  std::string error;
  Work work;
  StepUniforms uniforms;  // the step's lists' bases, as the node pushes them
  int tiles_x = 0, tiles_y = 0;
  std::vector<std::uint32_t> simple_passes, complex_passes;  // graph passes of each template, in unit order
  std::vector<Options::Dispatched> calls;
  std::map<std::uint32_t, std::uint64_t> counted;  // graph pass -> N3's count
  std::vector<std::string> awaiting;               // recorded_against_declared's let-through (an empty list's chunk)
  std::vector<gpu::Access> simple_out, complex_out;  // the main (and ids) uses' access of each template's first pass
};

FrameRun run_frame(DeviceClass cls, Options o, const Frame& fr, bool ids, bool record = true) {
  FrameRun r;
  o.observe = [&r](const Options::Dispatched& x) { r.calls.push_back(x); };
  auto dev = gpu::trace::TraceDevice::running(cls);
  FrameSetup f(*dev, registry(o), fr.d, kNone, ids, Answer::Keep, 1, 640, 360, {stand_in_bound()});
  if (!f.error.empty()) return r.error = f.error, r;
  const Instantiated in = instantiate(f.ic);
  if (!in.instance) return r.error = in.error, r;
  const Section* sec = f.data->find(fr.d->overlay[0]->hash);
  if (!sec) return r.error = "no section", r;
  r.work = sec->work;
  r.uniforms = sec->uniforms;
  r.tiles_x = sec->strips.tiles_x;
  r.tiles_y = sec->strips.tiles_y;
  const Unit& u = in.instance->units[0];
  for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
    const PassSite& s = u.passes[p];
    if (s.kind != PassSite::Kind::Work || !in.instance->works[s.work].fragment) continue;
    const std::string& name = in.instance->works[s.work].fragment->passes[s.tmpl].name;
    if (name != kResolveSimplePass && name != kResolveComplexPass) continue;
    const bool complex = name == kResolveComplexPass;
    (complex ? r.complex_passes : r.simple_passes).push_back(p);
    std::vector<gpu::Access>& out = complex ? r.complex_out : r.simple_out;
    if (out.empty()) {
      const gpu::PassDecl& pd = u.graph.passes[p];
      for (std::uint32_t q = 2; q < pd.useCount; ++q) out.push_back(u.graph.uses[pd.firstUse + q].access);
    }
  }
  if (!record) return r;
  Recorded rec = record_unit(f, *in.instance, 0, true, &r.awaiting);
  if (!rec.error.empty()) return r.error = rec.error, r;
  dev->wait(dev->mark());
  rec.frame->release();
  for (const auto& [unit, p, n] : f.recorded->calls) r.counted[p] = n;
  return r;
}

TEST(Overlay2dBoundary, TwoPassesAListEachSimpleFirstWithItsOwnAxisUsesAndRow) {
  const auto d = pattern("mixed", 8, 640, 360);
  for (DeviceClass cls : kBoth)
    for (bool ids : {false, true}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + (ids ? " ids" : ""));
      auto dev = gpu::trace::TraceDevice::running(cls);
      FrameSetup f(*dev, registry(boundary()), d, kNone, ids, Answer::Keep, 1, 640, 360);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Instantiated in = instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      const graph::Work* resolve = nullptr;
      for (const graph::Work& w : in.instance->works)
        if (w.fragment && !w.fragment->passes.empty() && is_resolve_pass(w.fragment->passes.back().name)) resolve = &w;
      ASSERT_NE(resolve, nullptr);
      const auto& ps = resolve->fragment->passes;
      ASSERT_EQ(ps.size(), 2u);
      EXPECT_EQ(ps[0].name, kResolveSimplePass);
      EXPECT_EQ(ps[1].name, kResolveComplexPass);
      ASSERT_TRUE(ps[0].cut && ps[1].cut);
      EXPECT_EQ(ps[0].cut->extent, kSimpleGroups);
      EXPECT_EQ(ps[1].cut->extent, kComplexGroups);
      for (std::size_t t = 0; t < 2; ++t) {
        ASSERT_EQ(ps[t].uses.size(), ids ? 4u : 3u);
        EXPECT_EQ(ps[t].uses[0].access, gpu::Access::Read);
        EXPECT_EQ(ps[t].uses[1].access, gpu::Access::Read);
        for (std::size_t q = 2; q < ps[t].uses.size(); ++q)
          EXPECT_EQ(ps[t].uses[q].access, t == 0 ? gpu::Access::Write : gpu::Access::ReadWrite)
              << "the simple pass writes the outputs first; the complex pass keeps them (the graph's later writer)";
        // Production's rows: apple_tile's two Provisional list rows, each on its own list's counts and no commands term;
        // vulkan_core declares none.
        if (cls == DeviceClass::VulkanCore) {
          EXPECT_FALSE(ps[t].cost);
          continue;
        }
        ASSERT_TRUE(ps[t].cost);
        EXPECT_EQ(ps[t].cost->provenance, Cost::Provenance::Provisional);
        EXPECT_EQ(ps[t].cost->dispatches, 1u);
        std::set<std::string> names;
        for (const Cost::CountPrice& c : ps[t].cost->counts) names.insert(c.name);
        EXPECT_EQ(names, t == 0 ? (std::set<std::string>{kSimpleDataWords, kSimpleDepthThreadCommands,
                                                         kSimpleDepthThreadDataWords})
                                : (std::set<std::string>{kComplexDataWords, kComplexDepthThreadCommands,
                                                         kComplexDepthThreadDataWords}));
      }
    }
}

// Who writes each pixel. On each frame of the partition, both classes, with and without ids, uncut and at the finest
// chunk: the simple pass's calls cover exactly the simple list's tiles, each once, and dispatch nothing of the complex
// list; the complex pass's likewise; the two lists hold every tile of the raster, so together the passes write every
// pixel once (the kernel stores every pixel of a tile it holds, and reads neither output). Where a list is empty its pass
// makes no call: under today's lowering its one chunk records nothing (the let-through named for N3's zero-cut commit,
// exactly one); once that commit lands it has no chunk.
TEST(Overlay2dBoundary, EachListsPassWritesItsListsTilesAndTogetherEveryTileOnce) {
  for (const Frame& fr : frames())
    for (DeviceClass cls : kBoth)
      for (bool ids : {false, true})
        for (std::uint64_t k : {std::uint64_t(1) << 40, std::uint64_t(1)}) {
          SCOPED_TRACE(std::string(fr.name) + " " + gpu::className(cls) + (ids ? " ids" : "") +
                       (k == 1 ? " finest" : " uncut"));
          const FrameRun r = run_frame(cls, rows(boundary(), k_row(k)), fr, ids);
          ASSERT_EQ(r.error, "");
          EXPECT_EQ(r.work.simple.tiles > 0, fr.simple) << "the frame's simple list";
          EXPECT_EQ(r.work.complex.tiles > 0, fr.complex) << "the frame's complex list";
          EXPECT_EQ(std::uint64_t(r.work.simple.tiles) + r.work.complex.tiles, std::uint64_t(r.tiles_x) * r.tiles_y)
              << "every wide tile in exactly one list";
          const std::set<std::uint32_t> simple_set(r.simple_passes.begin(), r.simple_passes.end());
          const std::set<std::uint32_t> complex_set(r.complex_passes.begin(), r.complex_passes.end());
          ASSERT_FALSE(r.simple_passes.empty());
          ASSERT_FALSE(r.complex_passes.empty());
          EXPECT_LT(r.simple_passes.back(), r.complex_passes.front()) << "the simple pass's chunks first";
          for (const gpu::Access a : r.simple_out) EXPECT_EQ(a, gpu::Access::Write);
          for (const gpu::Access a : r.complex_out) EXPECT_EQ(a, gpu::Access::ReadWrite);
          const std::uint32_t tpg = r.work.tiles_per_group;
          for (const bool complex : {false, true}) {
            const ListWork& l = complex ? r.work.complex : r.work.simple;
            std::vector<std::uint32_t> seen(l.tiles, 0);
            std::uint32_t calls = 0;
            for (const Options::Dispatched& c : r.calls) {
              const bool in_simple = simple_set.count(c.pass) > 0, in_complex = complex_set.count(c.pass) > 0;
              ASSERT_TRUE(in_simple || in_complex) << "a call outside the resolve's passes";
              EXPECT_EQ(c.form, ResolveForm::Boundary);
              EXPECT_EQ(c.complex, in_complex) << "a pass dispatches its own list alone";
              if (c.complex != complex) continue;
              ++calls;
              const std::uint32_t base = complex ? c.push.u.complex_base : c.push.u.simple_base;
              const std::uint32_t n = complex ? c.push.u.complex_n : c.push.u.simple_n;
              const std::uint32_t first = base - (complex ? r.uniforms.complex_base : r.uniforms.simple_base);
              EXPECT_EQ(first, c.chunk.begin * tpg) << "the chunk's first tile of its list";
              EXPECT_GT(n, 0u);
              const Grid g = grid(n, tpg);
              EXPECT_EQ(c.x, g.x);
              EXPECT_EQ(c.y, g.y);
              for (std::uint32_t t = first; t < first + n; ++t)
                if (t < seen.size()) ++seen[t];
                else ADD_FAILURE() << "tile " << t << " past the list";
            }
            for (std::uint32_t t = 0; t < seen.size(); ++t) EXPECT_EQ(seen[t], 1u) << (complex ? "complex" : "simple") << " tile " << t;
            const std::uint64_t groups = complex ? r.work.complex.groups : r.work.simple.groups;
            EXPECT_EQ(calls, k == 1 ? groups : (groups ? 1u : 0u)) << "one call a chunk of a non-empty list";
          }
          // An empty list: none but the let-through of today's lowering, named for N3's commit.
          const bool empty_list = !fr.simple || !fr.complex;
          const std::vector<std::uint32_t>& empty_passes = !fr.simple ? r.simple_passes : r.complex_passes;
          if (empty_list && empty_passes.size() == 1) {
            EXPECT_EQ(r.awaiting.size(), 1u) << "today's lowering: the empty list's one chunk, recording nothing";
            EXPECT_EQ(r.counted.at(empty_passes.front()), 0u);
          } else {
            EXPECT_TRUE(r.awaiting.empty());
          }
        }
}

// The chunks never cross the lists. A fixture row of k groups a chunk, k not dividing the simple list's groups (as the
// fused form's straddling case), at 1920x1080 on the fixture frame: each template is cut on its own list's groups, so the
// simple pass has ceil(simple / k) chunks and the complex pass ceil(complex / k), chunk i of a list is [i k, min(groups,
// (i + 1) k)) of it, and each chunk's record call is counted by N3's check at exactly 1 and hands the encoder one
// dispatch whose pushed range is that chunk's tiles of its list.
TEST(Overlay2dBoundary, ChunksNeverCrossTheListsAndEachRecordsOneDispatchUnderTheCheck) {
  PathStore res;
  scene::DescriptionBuilder b;
  b.view(view());
  b.overlay_step(scene_draws(res, 10));
  const auto d = b.finish();
  for (DeviceClass cls : kBoth) {
    SCOPED_TRACE(gpu::className(cls));
    std::uint32_t simple = 0, complex = 0, tpg = 0;
    {
      auto dev = gpu::trace::TraceDevice::running(cls);
      FrameSetup f(*dev, registry(boundary()), d, std::cref(res), true, Answer::Keep, 1, 1920, 1080);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Instantiated in = instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      const Section* sec = f.data->find(d->overlay[0]->hash);
      ASSERT_NE(sec, nullptr);
      simple = sec->work.simple.groups;
      complex = sec->work.complex.groups;
      tpg = sec->work.tiles_per_group;
    }
    ASSERT_GT(simple, 2u);
    ASSERT_GT(complex, 2u);
    std::uint32_t k = 2;
    while (simple % k == 0 || complex % k == 0) ++k;
    ASSERT_LT(k, std::min(simple, complex));
    Options o = rows(boundary(), k_row(k));
    std::vector<Options::Dispatched> calls;
    o.observe = [&](const Options::Dispatched& x) { calls.push_back(x); };
    auto dev = gpu::trace::TraceDevice::running(cls);
    FrameSetup f(*dev, registry(o), d, std::cref(res), true, Answer::Keep, 1, 1920, 1080, {stand_in_bound()});
    ASSERT_TRUE(f.error.empty()) << f.error;
    ASSERT_TRUE(f.ic.count_dispatches);
    const Instantiated in = instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    const Unit& u = in.instance->units[0];
    std::map<bool, std::vector<std::uint32_t>> passes;
    for (std::uint32_t p : overlay_passes(u)) {
      const PassSite& s = u.passes[p];
      passes[in.instance->works[s.work].fragment->passes[s.tmpl].name == kResolveComplexPass].push_back(p);
    }
    Recorded r = record_unit(f, *in.instance, 0);
    ASSERT_TRUE(r.error.empty()) << r.error;
    dev->wait(dev->mark());
    r.frame->release();
    std::map<std::uint32_t, std::uint64_t> counted;
    for (const auto& [unit, p, m] : f.recorded->calls) counted[p] = m;
    std::map<std::uint32_t, std::vector<const Options::Dispatched*>> at;
    for (const Options::Dispatched& c : calls) at[c.pass].push_back(&c);
    for (const bool list : {false, true}) {
      const std::uint64_t groups = list ? complex : simple, n = (groups + k - 1) / k;
      ASSERT_EQ(passes[list].size(), n) << (list ? "complex" : "simple");
      for (std::uint64_t i = 0; i < n; ++i) {
        const std::uint32_t p = passes[list][i];
        const Chunk& chunk = u.passes[p].chunk;
        const std::string where = std::string(list ? "complex" : "simple") + " chunk " + std::to_string(i);
        EXPECT_EQ(chunk, (Chunk{i * k, std::min<std::uint64_t>(groups, (i + 1) * k), std::uint32_t(i), std::uint32_t(n)}))
            << where;
        EXPECT_EQ(in.instance->works[u.passes[p].work].cuts[u.passes[p].tmpl].dispatches, 1u) << where;
        ASSERT_EQ(counted.count(p), 1u) << where << ": not counted by N3's check";
        EXPECT_EQ(counted[p], 1u) << where << ": N3's count";
        ASSERT_EQ(at[p].size(), 1u) << where << ": the encoder's calls";
        const Options::Dispatched& c = *at[p][0];
        EXPECT_EQ(c.complex, list) << where;
        const std::optional<ListRange> want = list_chunk(f.data->find(d->overlay[0]->hash)->work, list, chunk.begin, chunk.end);
        ASSERT_TRUE(want) << where;
        EXPECT_EQ(list ? c.push.u.complex_n : c.push.u.simple_n, want->count) << where;
        EXPECT_EQ(want->first, chunk.begin * tpg) << where;
      }
    }
    EXPECT_LT(passes[false].back(), passes[true].front()) << "every simple chunk before the first complex one";
  }
}

// Rule 17 (the coordinator's, binding): a Calibrated row's chunk records exactly its declared dispatches, on both trace
// devices, for every chunk of every lowering the suite makes, which N3's check enforces at record time
// (InstanceContext::count_dispatches, on in every FrameSetup). Calibrated stand-in rows on both lists, each frame of the
// partition, uncut, at a straddle-sized cut and at the finest chunk: every chunk of a non-empty list is counted at
// exactly 1. An empty list's chunk of today's lowering is the expected failure named for N3's zero-cut commit: N3's check
// refuses the record by name (0 made, 1 declared); once the commit lands the list has no chunk and the record holds.
TEST(Overlay2dBoundary, Rule17ACalibratedRowsChunkRecordsExactlyItsDeclaredDispatchOnEveryLowering) {
  std::uint32_t awaiting = 0, held = 0;
  for (const Frame& fr : frames())
    for (DeviceClass cls : kBoth)
      for (std::uint64_t k : {std::uint64_t(1) << 40, std::uint64_t(kStraddleGroups), std::uint64_t(1)}) {
        SCOPED_TRACE(std::string(fr.name) + " " + gpu::className(cls) + " k " + std::to_string(k));
        const FrameRun r = run_frame(cls, rows(boundary(), calibrated(k_row(k))), fr, true);
        const bool empty_list = !fr.simple || !fr.complex;
        if (empty_list && !r.error.empty()) {
          // Today's lowering: the empty list's one chunk, refused by N3's exact count (the expected failure).
          EXPECT_NE(r.error.find(fr.simple ? kResolveComplexPass : kResolveSimplePass), std::string::npos) << r.error;
          EXPECT_NE(r.error.find("Calibrated Cost declares exactly 1"), std::string::npos) << r.error;
          ++awaiting;
          continue;
        }
        ASSERT_EQ(r.error, "");
        for (const std::vector<std::uint32_t>* ps : {&r.simple_passes, &r.complex_passes})
          for (const std::uint32_t p : *ps) {
            ASSERT_EQ(r.counted.count(p), 1u) << "pass " << p << ": not counted by N3's check";
            EXPECT_EQ(r.counted.at(p), 1u) << "pass " << p;
          }
        ++held;
      }
  std::printf("{\"rule17\": \"boundary\", \"lowerings_held\": %u, \"awaiting_n3_zero_cut\": %u}\n", held, awaiting);
  EXPECT_EQ(held + awaiting, 3u * 2u * 3u);
  EXPECT_TRUE(awaiting == 0 || awaiting == 2u * 2u * 3u) << "every single-list lowering awaits N3, or none does";
}

// N3's zero-cut commit, named: an empty list's pass has no chunk. Skipped, by name, while the lowering still gives it one.
TEST(Overlay2dBoundary, AnEmptyListsPassHasNoChunk) {
  for (const Frame& fr : frames()) {
    if (fr.simple && fr.complex) continue;
    for (DeviceClass cls : kBoth) {
      SCOPED_TRACE(std::string(fr.name) + " " + gpu::className(cls));
      const FrameRun r = run_frame(cls, rows(boundary(), k_row(1)), fr, true, false);
      ASSERT_EQ(r.error, "");
      const std::vector<std::uint32_t>& empty = fr.simple ? r.complex_passes : r.simple_passes;
      if (empty.size() == 1) GTEST_SKIP() << "awaiting N3's zero-cut commit: today's lowering gives an empty list's pass "
                                             "one chunk [0, 0), which records nothing";
      EXPECT_TRUE(empty.empty());
    }
  }
}

// N3's zero-cut merge, named (its commit: a zero-extent cut emits no chunk; the fragment declares
// Complement{members{simple, complex}, slots{Main, Ids where demanded}, disjoint = true}; both passes declare Write and
// the lowering makes the set's first emitted chunk the Write, promoting every later one to ReadWrite). On each frame of
// the partition (simple-only, complex-only, mixed), uncut and at the finest chunk, both classes, with ids: the first
// emitted resolve chunk's outputs are Write and every later one's ReadWrite. Skipped, by name, while the lowering still
// gives an empty list's pass a chunk (today's world, where node.cpp's output_access declares the complex pass
// ReadWrite and every simple chunk keeps its template's Write). AT THE MERGE: add the fragment's declaration checks here
// (its members, slots and disjoint flag; both templates' uses Write), and flip node.cpp's output_access.
TEST(Overlay2dBoundary, AtN3sZeroCutMergeTheFirstEmittedChunkWritesAndEveryLaterOneKeeps) {
  {
    const FrameRun probe = run_frame(DeviceClass::AppleTile, rows(boundary(), k_row(1)), frames()[0], true, false);
    ASSERT_EQ(probe.error, "");
    if (probe.complex_passes.size() == 1)
      GTEST_SKIP() << "awaiting N3's zero-cut commit: an empty list's pass still lowers to one chunk, and the outputs' "
                      "access is node.cpp's output_access (simple Write, complex ReadWrite) until the merge";
  }
  for (const Frame& fr : frames())
    for (std::uint64_t k : {std::uint64_t(1), std::uint64_t(1) << 40})  // the finest chunk; uncut
      for (DeviceClass cls : kBoth) {
        SCOPED_TRACE(std::string(fr.name) + " k " + std::to_string(k) + " " + gpu::className(cls));
        auto dev = gpu::trace::TraceDevice::running(cls);
        FrameSetup f(*dev, registry(rows(boundary(), k_row(k))), fr.d, kNone, true, Answer::Keep, 1, 640, 360,
                     {stand_in_bound()});
        ASSERT_TRUE(f.error.empty()) << f.error;
        const Instantiated in = instantiate(f.ic);
        ASSERT_TRUE(in.instance) << in.error;
        const Unit& u = in.instance->units[0];
        std::uint32_t chunks = 0;
        for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
          const PassSite& s = u.passes[p];
          if (s.kind != PassSite::Kind::Work || !in.instance->works[s.work].fragment) continue;
          if (!is_resolve_pass(in.instance->works[s.work].fragment->passes[s.tmpl].name)) continue;
          const gpu::PassDecl& pd = u.graph.passes[p];
          for (std::uint32_t q = 2; q < pd.useCount; ++q)
            EXPECT_EQ(u.graph.uses[pd.firstUse + q].access, chunks == 0 ? gpu::Access::Write : gpu::Access::ReadWrite)
                << "chunk " << chunks << " (graph pass " << p << ")";
          ++chunks;
        }
        EXPECT_GT(chunks, 0u);
      }
}

}  // namespace
}  // namespace palladion::render::overlay2d::test

namespace palladion::render::overlay2d::test {
namespace {
// A raster of no tile (no pixel on an axis), where both lists would be empty, never reaches the resolve: the frame is
// refused before any node is sized (the motion composite's frame context requires a nonempty raster), so the node never
// dispatches, and sizes never sees a section of no tile.
TEST(Overlay2dBoundary, ARasterOfNoTileNeverReachesTheResolve) {
  for (const auto& [w, h] : {std::pair<std::uint32_t, std::uint32_t>{0, 0}, {0, 90}, {160, 0}}) {
    SCOPED_TRACE(std::to_string(w) + "x" + std::to_string(h));
    std::vector<Options::Dispatched> calls;
    Options o = boundary();
    o.observe = [&](const Options::Dispatched& x) { calls.push_back(x); };
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
    std::string refused;
    try {
      FrameSetup f(*dev, registry(o), pattern("solid", 1, 160, 90), kNone, true, Answer::Keep, 1, w, h);
      refused = f.error;
      if (refused.empty()) {
        const Instantiated in = instantiate(f.ic);
        refused = in.instance ? "" : in.error;
      }
    } catch (const std::exception& e) {
      refused = e.what();
    }
    std::printf("{\"no_tile\": \"%ux%u\", \"refused\": \"%s\"}\n", w, h, refused.c_str());
    EXPECT_NE(refused, "") << "a raster of no pixel is refused before the resolve";
    EXPECT_TRUE(calls.empty());
  }
}
}  // namespace
}  // namespace palladion::render::overlay2d::test
