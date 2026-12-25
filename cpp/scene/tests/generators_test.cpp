// Generators and their memos (the plan's D7, M3's "Generators"): for each memoized source and each
// input on its list, a fixture in which only that input changes between instants, so the output
// must change (the input is used) and a key that lacked it would hand a later instant an earlier
// output, which the self-check (D4) and the comparison with the oracle both catch; the same bytes
// from any number of workers in any order, the memos capped at one entry, off, or emptied between
// frames; and the same Path32 bytes for one input from two workers.
#include <algorithm>
#include <atomic>
#include <cstring>
#include <set>
#include <thread>

#include "corpus.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/leaf4.h"
#include "palladion/scene/moments.h"
#include "palladion/scene/compose.h"
#include "palladion/curve/stroke.h"
#include "hand_glyphs.h"
#include "scene_impl.h"  // eval::curves_cut
#include "view_group_scene.h"

namespace palladion::scene::test {
namespace {

using V = S::PathVerb;

/// The generated geometry hashes of a frame's overlay (empty when it is refused).
std::set<ir::Hash> generated(const std::shared_ptr<const OpenedScene>& o, std::int64_t frame, std::uint32_t steps = 1) {
  Worker w(o);
  ir::Diagnostics d;
  std::set<ir::Hash> out;
  if (const auto desc = w.describe(frame, {steps}, d))
    for (const auto& step : desc->overlay)
      for (const Draw2* x : step->draws)
        if (x->geometry.kind == GeometryRef::Kind::Generated) out.insert(x->geometry.hash);
  return out;
}

/// The input is used: some two frames of the run draw different generated outputs; the run is the
/// oracle's bytes in every mode; and in order with every memo capped at one entry (each frame's
/// lookup meets the previous instant's entry) and at its default, the memo the source goes
/// through is consulted.
void one_input(const std::string& name, const Built& b, const char* memo) {
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b.file, d);
  ASSERT_TRUE(o) << messages(d);
  std::set<std::set<ir::Hash>> outputs;
  for (std::int64_t f = 0; f < o->duration(); ++f) outputs.insert(generated(o, f));
  EXPECT_GT(outputs.size(), 1u) << name << ": the input never changes the output";
  expect_same(name, b);
  for (std::uint32_t cap : {1u, 0u})
    for (std::uint32_t steps : {1u, 8u}) {
      VerifyMode m{name + "-cap" + std::to_string(cap), {steps}, VerifyMode::Order::InOrder};
      m.memo_cap = cap;
      m.formulas = false;  // an ExprPath's points come from the formulas' table and ask no memo
      const auto r = verify(b.file, m, 0, o->duration(), d);
      ASSERT_TRUE(r) << messages(d);
      EXPECT_TRUE(clean(*r));
      const MemoCounts& c = std::string(memo) == "geometry" ? r->geometry : std::string(memo) == "narrow" ? r->narrow
                                                                                                         : r->lattice;
      EXPECT_GT(c.misses, 0u) << name << ": the " << memo << " memo is never consulted";
    }
}

E time(Package& s) { return s.b.time(); }

TEST(SceneGenerators, ACurveReadingTime) {
  Package s;
  const E x = s.b.param(0);
  styled(s, s.curve(0, x, sin(x * 3.0 + time(s) * 2.0), -2, 2), 0.03, 1);  // filled: not cut to the view
  s.t().root = s.frames(24);
  auto b = build(s);
  ASSERT_TRUE(b);
  one_input("curve-time", *b, "geometry");
}

TEST(SceneGenerators, ACurveThatAChoiceByTheTimeHolds) {
  // It stands until a third of a second, though the way it isn't on yet changes in every frame; where the curve has
  // corners, one cut for a run of frames is not the one that an instant cuts.
  Package s;
  const E x = s.b.param(0), now = time(s);
  const E later = s.b.op(eval::ExprOp::Lt, now, s.b.constant(1.0 / 3));
  styled(s, s.curve(0, x, s.b.op(eval::ExprOp::Select, later, abs(sin(x * 5.0)), abs(sin(x * 5.0 + now))), -2, 2), 0.03, 1);
  s.t().root = s.frames(40);
  auto b = build(s);
  ASSERT_TRUE(b);
  one_input("curve-choice", *b, "geometry");
}

TEST(SceneGenerators, ACurveReadingATracker) {
  Package s;
  Spans span{s, {}};
  const auto t = tracker(s);
  s.base(t, P::Value, constant({1, 0}));
  s.tween(t, P::Value, span(4, 12), from_current(), constant({2, 0}));
  const E x = s.b.param(0);
  styled(s, s.curve(0, x, read(s, t, C::Property, 0, P::Value) * x * x, 0, 2), 0.03, 1);
  span.finish(24);
  auto b = build(s);
  ASSERT_TRUE(b);
  one_input("curve-read", *b, "geometry");
}

TEST(SceneGenerators, ACurveWhoseToleranceExponentChanges) {
  // A constant curve under a parent that scales by 16: its world changes at every frame, its
  // sampling only where the tolerance's power of two does.
  Package s;
  Spans span{s, {}};
  const auto g = s.group();
  s.tween(g, P::Scale, span(2, 18), constant({0.25, 0.25, 1}), constant({4, 4, 1}));
  const E x = s.b.param(0);
  styled(s, s.curve(g, x, sin(x * 4.0) * 0.5, -1, 1), 0.01, 1);
  span.finish(24);
  auto b = build(s);
  ASSERT_TRUE(b);
  one_input("curve-exponent", *b, "geometry");
}

TEST(SceneGenerators, TwoCurvesReadingOneTrackerAreTwoSources) {
  // The same reads, the same instant, the same exponent: only the node tells them apart.
  Package s;
  Spans span{s, {}};
  const auto t = tracker(s);
  s.base(t, P::Value, constant({1, 0}));
  s.tween(t, P::Value, span(2, 12), from_current(), constant({2, 0}));
  const E x = s.b.param(0), r = read(s, t, C::Property, 0, P::Value);
  styled(s, s.curve(0, x, r * x * x, 0, 1), 0.03, 1);
  styled(s, s.curve(0, x, r * x, 0, 1), 0.03, 1);
  span.finish(24);
  auto b = build(s);
  ASSERT_TRUE(b);
  one_input("two-curves-one-read", *b, "geometry");
}

TEST(SceneGenerators, ProportionalTrimAcrossADeclaredGap) {
  // Same program, range and trim. Only the second curve lifts its pen.
  Package s;
  Spans span{s, {}};
  const E x = s.b.param(0), y = x * x;
  const auto solid = s.curve(0, x, y, 0, 1);
  const auto split = s.curve(0, x, y, 0, 1, {0.25, 0.75});
  const auto iv = span(0, 16);
  for (auto n : {solid, split}) {
    styled(s, n);
    s.tween(n, P::TrimEnd, iv, constant({0}), constant({1}));
  }
  span.finish(20);
  auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  EXPECT_EQ(generated(o, 8).size(), 2u);   // one tip in the gap, the other held at its near end
  EXPECT_EQ(generated(o, 16).size(), 2u);  // both tips at 1, but different paths
  one_input("curve-gap-trim", *b, "geometry");
}

TEST(SceneGenerators, AnExprPathReadingTimeAndOneReadingATracker) {
  for (bool reads : {false, true}) {
    Package s;
    Spans span{s, {}};
    const auto t = tracker(s);
    s.base(t, P::Value, constant({0, 0}));
    s.tween(t, P::Value, span(3, 10), from_current(), constant({1, 0}));
    const E v = reads ? read(s, t, C::Property, 0, P::Value) : time(s);
    const E zero = s.b.constant(0), one = s.b.constant(1);
    styled(s, s.expr_path(0, eval::test::path_verbs({V::MoveTo, V::LineTo, V::LineTo, V::Close}),
                          {zero, zero, cos(v), zero, one, sin(v)}));
    span.finish(24);
    auto b = build(s);
    ASSERT_TRUE(b);
    one_input(reads ? "expr-path-read" : "expr-path-time", *b, "geometry");
  }
}

TEST(SceneGenerators, AMorphsProgress) {
  Package s;
  const auto i = s.frames(20);
  s.t().root = s.seq({i, s.frames(4)});
  const auto from = s.path(0, eval::test::path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                                                    {1, 1, 2, 1, 2, 2, 1, 2}));
  const auto to = s.path(0, eval::test::path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close}, {2.5, 1.5, 3.5, 1.2, 3, 2.4}));
  s.base(from, P::Visible, constant({0}));
  s.base(to, P::Visible, constant({0}));
  S::MorphT m;
  m.source = from;
  m.target = to;
  m.interval = i;
  S::Path2DT p;
  p.source.Set(std::move(m));
  S::NodeKindUnion k;
  k.Set(std::move(p));
  const auto morph = s.add(std::move(k), 0, "Morph");
  styled(s, morph);
  s.tween(morph, P::MorphProgress, i, constant({0}), constant({1}));
  auto b = build(s);
  ASSERT_TRUE(b);
  one_input("morph-progress", *b, "geometry");
}

/// A resource under a trim or a dash, only `moving` of TrimStart, TrimEnd and DashOffset moving.
std::unique_ptr<Built> cut(P moving) {
  Package s;
  Spans span{s, {}};
  S::PathResourceT res;
  res.data = std::make_unique<S::ResourceRef>(
      s.ref(eval::test::path_data({V::MoveTo, V::LineTo, V::QuadTo}, {-2, -1, 0, -1.5, 1, -1.6, 2, 0.5})));
  S::Path2DT p;
  p.source.Set(std::move(res));
  if (moving == P::DashOffset) {
    p.dash = std::make_unique<S::DashT>();
    p.dash->count = 7;
    p.dash->ratio = 0.4;
  }
  S::NodeKindUnion k;
  k.Set(std::move(p));
  const auto n = s.add(std::move(k), 0, "Cut");
  styled(s, n, 0.03, 0);
  s.base(n, P::TrimStart, constant({0.1}));
  s.base(n, P::TrimEnd, constant({0.8}));
  if (moving == P::TrimStart) s.tween(n, P::TrimStart, span(2, 12), constant({0.1}), constant({0.5}));
  if (moving == P::TrimEnd) s.tween(n, P::TrimEnd, span(2, 12), constant({0.8}), constant({0.55}));
  if (moving == P::DashOffset) s.tween(n, P::DashOffset, span(2, 12), constant({0}), constant({0.5}));
  span.finish(24);
  return build(s);
}

TEST(SceneGenerators, ATrimsStartAndEndAndADashsOffset) {
  for (P moving : {P::TrimStart, P::TrimEnd, P::DashOffset}) {
    auto b = cut(moving);
    ASSERT_TRUE(b);
    one_input("cut-" + std::to_string(int(moving)), *b, "geometry");
  }
}

TEST(SceneGenerators, AGlyphThatChoosesUnderATrim) {
  Package s;
  auto outlines = std::vector<std::vector<std::uint8_t>>{
      unit_square(), eval::test::path_data({V::MoveTo, V::LineTo, V::CubicTo}, {-1, -1, 0, 1, 0.5, 1.5, 1, 0.5, 1, -1}),
      eval::test::path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close}, {-1, -1, 1, -1, 0, 1})};
  std::vector<std::array<double, 6>> placements = {{0.5, 0, 0, 0.5, -2, 0}, {0.5, 0, 0, 0.5, 0, 0}, {0.5, 0, 0, 0.5, 2, 0}};
  HandEquation h = hand_equation(s, outlines, placements, false);
  S::GlyphT g;
  g.source_start = 0;
  g.source_end = 1;
  g.alternates = {S::GlyphAlt(1, 2, 0, 0xFFFFFFFFu), S::GlyphAlt(2, 3, 0, 0xFFFFFFFFu)};
  S::NodeKindUnion gu;
  gu.Set(std::move(g));
  const auto glyph = s.add(std::move(gu), h.node, "Glyph");
  s.pkg->composition->nodes[glyph]->key = "g0";
  styled(s, glyph);
  h.glyphs = {glyph};
  s.base(glyph, P::Choice, expr({floor(time(s) * 6.0).id}));  // its own choices only: a cut at each
  s.base(glyph, P::TrimEnd, constant({0.6}));
  s.t().root = s.frames(20);
  auto b = build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(b);
  one_input("glyph-choice-trim", *b, "geometry");
}

TEST(SceneGenerators, ACurveCutToTheViewAsItsWorldMoves) {
  // A constant long curve, stroked only (cut to a box about the view), under a parent that moves:
  // its sampling holds, its cut follows the world (the narrowing memo's input).
  Package s;
  Spans span{s, {}};
  const auto g = s.group();
  s.tween(g, P::Translation, span(0, 20), constant({0, 0, 0}), constant({-3000, 1, 0}));
  const E x = s.b.param(0);
  styled(s, s.curve(g, x * 5000.0, sin(x * 9.0), -1, 1), 0.04, 0);  // beyond the box of 2^7 frames each way
  span.finish(24);
  auto b = build(s);
  ASSERT_TRUE(b);
  one_input("cut-world", *b, "narrow");
}

TEST(SceneGenerators, ACurveCutToTheViewAsItsStrokeWidens) {
  // A constant long curve cut to the view whose stroke widens: only the cut's box grows.
  Package s;
  Spans span{s, {}};
  const E x = s.b.param(0);
  const auto c = s.curve(0, x * 5000.0, sin(x * 9.0) * 6.0, -1, 1);
  styled(s, c, 0.04, 0);
  // Its reach passes the box of 2^7 frames each way (about 1,820 units across x) past frame 9.
  s.tween(c, P::StrokeWidth, span(2, 16), constant({0.04}), constant({8000}));
  span.finish(24);
  auto b = build(s);
  ASSERT_TRUE(b);
  one_input("cut-half-extents", *b, "narrow");
}

/// A lattice that moves under a still view group (`zoom` false), or holds under a view group that
/// zooms (true). A lattice lies under the view group, so its world carries the zoom it measures:
/// the zoom alone cannot change, and the second fixture moves both inputs of its key.
std::unique_ptr<Built> lattice(bool zoom) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  if (zoom) s.tween(view, P::Scale, span(2, 16), constant({1, 1, 1}), constant({6, 6, 1}));
  S::LatticeLinesT l;
  l.origin = std::make_unique<S::Vec2>(0, 0);
  l.step = std::make_unique<S::Vec2>(1, 1);
  l.x_first = -7;
  l.x_last = 7;
  l.y_first = -3;
  l.y_last = 3;
  l.domain_min = std::make_unique<S::Vec2>(-64.0 / 9, -4);
  l.domain_max = std::make_unique<S::Vec2>(64.0 / 9, 4);
  l.follows_view = true;
  l.ratios = {2, 5};
  S::Path2DT p;
  p.source.Set(std::move(l));
  S::NodeKindUnion k;
  k.Set(std::move(p));
  const auto n = s.add(std::move(k), view, "LatticeLines");
  s.base(n, P::StrokeWidth, constant({0.02}));
  s.base(n, P::StrokeOpacity, constant({0.8}));
  if (!zoom) s.tween(n, P::Translation, span(2, 16), constant({0, 0, 0}), constant({0.75, 0.5, 0}));
  span.finish(24);
  return build(s);
}

TEST(SceneGenerators, ALatticeThatMovesAndOneUnderAZoom) {
  for (bool zoom : {false, true}) {
    auto b = lattice(zoom);
    ASSERT_TRUE(b);
    one_input(zoom ? "lattice-zoom" : "lattice-world", *b, "lattice");
  }
}

TEST(SceneGenerators, AConstantPathThatMovesIsNarrowedOnce) {
  // An ExprPath of constant points under a moving parent: its geometry never varies, so it is a
  // resident realization, made by one worker for all.
  Package s;
  Spans span{s, {}};
  const auto g = s.group();
  s.tween(g, P::Translation, span(0, 20), constant({0, 0, 0}), constant({2, 1, 0}));
  const E zero = s.b.constant(0), one = s.b.constant(1), half = s.b.constant(0.5);
  styled(s, s.expr_path(g, eval::test::path_verbs({V::MoveTo, V::LineTo, V::LineTo, V::Close}),
                        {zero, zero, one, zero, half, one}));
  span.finish(24);
  auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("constant-path", *b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  VerifyMode m{"constant-path-threads", {1}, VerifyMode::Order::InOrder};
  m.threads = 4;
  const auto r = verify(b->file, m, 0, o->duration(), d);
  ASSERT_TRUE(r) << messages(d);
  EXPECT_TRUE(clean(*r));
  // One realization for the four workers (each frame of each worker reads it).
  const SlotCounts c = o->slot_counts();
  Worker w1(o), w2(o);
  ASSERT_TRUE(w1.describe(3, {1}, d));
  ASSERT_TRUE(w2.describe(5, {1}, d));
  EXPECT_EQ(o->slot_counts().paths, c.paths + 1);
  EXPECT_GT(w2.counts().resident_reads, 0u);
}

// -- any number of workers, in any order ------------------------------------------------------------

/// The richest fixtures: the view group's content (a moving path, a trimmed and dashed path, a curve
/// cut to the view, a moving warp, a morph, glyphs, a box read) under a zooming view group with a
/// lattice; curves of every kind; a glyph that chooses.
std::vector<std::pair<std::string, std::unique_ptr<Built>>> rich() {
  std::vector<std::pair<std::string, std::unique_ptr<Built>>> out;
  {
    Package s;
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    ViewContent c = view_content(s, view, view);
    s.tween(view, P::Scale, c.a, constant({1, 1, 1}), constant({2.5, 2.5, 1}));
    s.tween(view, P::Translation, c.b, constant({0, 0, 0}), constant({-1.5, 0.75, 0}));
    out.emplace_back("view-group", build_typeset(s, [&](ir::PackageBuild& pb) { c.glyphs.typeset(pb); }));
  }
  {
    Package s;
    Spans span{s, {}};
    const auto t = tracker(s);
    s.base(t, P::Value, constant({1, 0}));
    s.tween(t, P::Value, span(14, 6), from_current(), constant({1.5, 0}));
    const E x = s.b.param(0);
    styled(s, s.curve(0, x, x * x * 0.5, -1, 1), 0.03, 0);
    styled(s, s.curve(0, x, sin(x * 3.0 + time(s) * 2.0), -2, 2), 0.03, 0);
    styled(s, s.curve(0, x, read(s, t, C::Property, 0, P::Value) * x * x, 0, 2), 0.03, 1);
    const auto mover = s.group();
    s.tween(mover, P::Translation, span(0, 10), constant({0, 0, 0}), constant({3, 1, 0}));
    styled(s, s.curve(mover, x * 40.0, sin(x * 9.0), -1, 1), 0.04, 0);
    span.finish(24);
    out.emplace_back("curves", build(s));
  }
  out.emplace_back("lattice-zoom", lattice(true));
  out.emplace_back("trim", cut(P::TrimEnd));
  out.emplace_back("step-trail", trailed());  // C3 V7's trail, once in the thread-deal grid
  return out;
}

/// Under the sanitizer the whole grid runs (every worker count, deal, memo setting and step count)
/// with the self-check off: the sanitizer's value is in those paths, and each run still compares
/// every frame with production's bytes. The self-check's walk over these fixtures, under the
/// sanitizer, is TwoWorkersMakeTheSamePath32BytesForOneInput's (every frame at 8 steps on two
/// threads); release runs the grid with it on. The reduced corpus (corpus.h, reduced_corpus) runs
/// each cell of deal, memo setting and step count at one of the three worker counts, in rotation
/// over the cells and the fixtures, so every worker count meets every deal, memo setting and step
/// count on some fixture: a third of the grid.
TEST(SceneGenerators, AnyNumberOfWorkersInAnyOrderGiveTheSameBytes) {
  const SelfCheckAs check(modes_self_check());
  const std::uint32_t cores = std::max(2u, std::thread::hardware_concurrency());
  using O = VerifyMode::Order;
  using D = VerifyMode::Deal;
  const std::pair<O, D> dealt[] = {{O::InOrder, D::Blocks}, {O::Shuffled, D::Interleaved}, {O::Random, D::Claimed}};
  std::uint32_t fixture = 0, ran = 0, left = 0;
  for (auto& [name, b] : rich()) {
    ASSERT_TRUE(b) << name;
    ir::Diagnostics d;
    const auto e = eval::SceneEvaluator::create(*b->container, d);
    ASSERT_TRUE(e) << messages(d);
    std::uint32_t worker_count = 0;
    for (std::uint32_t threads : {1u, 4u, cores}) {
      std::uint32_t cell = 0;
      for (const auto& [order, deal] : dealt)
        for (int memo = 0; memo < 4; ++memo)  // default, one entry, off, emptied between frames
          for (std::uint32_t steps : {1u, 8u}) {
            if (reduced_corpus() && (cell++ + fixture) % kReducedShare != worker_count) {
              ++left;
              continue;
            }
            ++ran;
            VerifyMode m{name, {steps}, order};
            m.threads = threads;
            m.deal = deal;
            m.memo_cap = memo == 1 ? 1 : 0;
            m.memos = memo != 2;
            m.empty_memos = memo == 3;
            const auto r = verify(b->file, m, 0, e->duration() + 1, d);
            ASSERT_TRUE(r) << messages(d);
            std::string why;
            for (const std::string& x : r->examples) why += "\n  " + x;
            EXPECT_TRUE(clean(*r)) << name << " threads " << threads << " memo " << memo << why;
          }
      ++worker_count;
    }
    ++fixture;
  }
  if (reduced_corpus())
    note_reduced("the worker grid: " + std::to_string(ran) + " runs over " + std::to_string(fixture) +
                 " fixtures, each cell at one worker count of 1, 4 and the cores in turn; left out " +
                 std::to_string(left));
}

TEST(SceneGenerators, TwoWorkersMakeTheSamePath32BytesForOneInput) {
  auto all = rich();
  for (auto& [name, b] : all) {
    ASSERT_TRUE(b) << name;
    ir::Diagnostics d;
    const auto o = OpenedScene::open(b->file, d);
    ASSERT_TRUE(o) << messages(d);
    // Two workers on two threads, the frames in opposite orders, so each makes its own outputs.
    std::vector<std::shared_ptr<const FrameDescription>> got[2];
    std::thread t[2];
    for (int w = 0; w < 2; ++w)
      t[w] = std::thread([&, w] {
        Worker worker(o);
        got[w].resize(std::size_t(o->duration()));
        for (std::int64_t k = 0; k < o->duration(); ++k) {
          const std::int64_t f = w == 0 ? k : o->duration() - 1 - k;
          ir::Diagnostics x;
          got[w][std::size_t(f)] = worker.describe(f, {8}, x);
        }
      });
    for (auto& x : t) x.join();
    std::size_t generated = 0;
    for (std::size_t f = 0; f < got[0].size(); ++f) {
      ASSERT_EQ(!got[0][f], !got[1][f]) << name << " frame " << f;
      if (!got[0][f]) continue;
      const auto &a = *got[0][f], &c = *got[1][f];
      ASSERT_EQ(a.overlay.size(), c.overlay.size());
      for (std::size_t s = 0; s < a.overlay.size(); ++s) {
        ASSERT_EQ(a.overlay[s]->draws.size(), c.overlay[s]->draws.size());
        for (std::size_t k = 0; k < a.overlay[s]->draws.size(); ++k) {
          const GeometryRef &x = a.overlay[s]->draws[k]->geometry, &y = c.overlay[s]->draws[k]->geometry;
          ASSERT_EQ(x.hash, y.hash) << name << " frame " << f;
          if (!x.path) continue;
          ++generated;
          EXPECT_EQ(x.path->verbs, y.path->verbs);
          EXPECT_TRUE(x.path->points.size() == y.path->points.size() &&
                      std::memcmp(x.path->points.data(), y.path->points.data(), x.path->points.size() * sizeof(Vec2)) == 0)
              << name << " frame " << f;
        }
      }
    }
    if (name != "trim") EXPECT_GT(generated, 0u) << name;
  }
}

TEST(SceneGenerators, ManyWorkersEachInAStretchOfItsOwnCutACurveOnceThere) {
  Package s;
  styled(s, s.curve(0, s.b.param(0), sin(s.b.param(0) * 3.0 + time(s) * 2.0), -2, 2), 0.03, 0);
  constexpr int kWorkers = 20;
  s.t().root = s.frames(kWorkers * 8);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const SelfCheckAs check(false);
  const std::uint64_t before = eval::curves_cut();
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);  // which looks at frame 0
  ASSERT_TRUE(o) << messages(d);
  std::vector<Worker> workers;
  for (int w = 0; w < kWorkers; ++w) workers.emplace_back(o);
  for (int f = 0; f < 8; ++f)
    for (int w = 0; w < kWorkers; ++w) ASSERT_TRUE(workers[std::size_t(w)].describe(8 * w + f, {1}, d)) << messages(d);
  EXPECT_EQ(eval::curves_cut() - before, std::uint64_t(kWorkers));
}

TEST(SceneGenerators, ACurveThatMovesIsToldByTheTwoMomentsOfItsFrame) {
  // Both moments cut it alike, so its points go from the one to the other as the curve itself does.
  Package s;
  const E x = s.b.param(0);
  styled(s, s.curve(0, x, sin(x * 3.0 + time(s) * 2.0) * cos(time(s) * 5.0), -2, 2), 0.03, 0);
  styled(s, s.curve(0, x, exp(x * 0.5) * sin(time(s) * 3.0 + x), -2, 2), 0.03, 0);
  s.t().root = s.frames(48);
  const auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker worker(o);
  const double px = 1080;
  double farthest = 0, goes = 0;
  for (std::int64_t f = 0; f < 48; ++f) {
    const auto two = worker.describe(f, {2, 180}, d), every = worker.describe(f, {8, 180}, d);
    ASSERT_TRUE(two && every) << messages(d);
    const auto steps = overlay_moments(*two, px / two->view->frame_size[1], [](const ir::Hash&) { return std::nullopt; });
    ASSERT_EQ(steps.size(), 8u) << f;
    ASSERT_EQ(every->overlay.size(), 8u) << f;
    for (std::size_t k = 0; k < 8; ++k)
      for (std::size_t n = 0; n < 2; ++n) {
        const Path32 &told = *steps[k]->draws[n]->geometry.path, &own = *every->overlay[k]->draws[n]->geometry.path;
        ASSERT_EQ(told.points.size(), own.points.size()) << f;
        for (std::size_t i = 0; i < own.points.size(); ++i) {
          const Vec2 a = told.points[i], c = own.points[i], first = every->overlay[0]->draws[n]->geometry.path->points[i];
          farthest = std::max(farthest, std::hypot(double(a[0]) - c[0], double(a[1]) - c[1]) * px / two->view->frame_size[1]);
          goes = std::max(goes, std::hypot(double(first[0]) - c[0], double(first[1]) - c[1]) * px / two->view->frame_size[1]);
        }
      }
  }
  EXPECT_GT(goes, 8);  // px in a shutter
  EXPECT_LT(farthest, 0.1);
}

// -- the resident slots under their control -----------------------------------------------------------

/// L2's incremental path (the plan's Contracts, Hashes): 2,101 still paths (4,202 records, three
/// groups of 512 leaves of four), one in the middle blinking, so that a draw enters and leaves the
/// middle of the list and every later group shifts, and one near the end whose colour moves in
/// every frame, so that its group is hashed again in place. Each frame's overlay hash is the one
/// made from scratch; a frame whose list keeps its pieces hashes again only the groups holding
/// records written again, a frame where the blinker enters or leaves hashes every group from the
/// blinker's on and not the first, which the common prefix holds (form A: D6); and every mode is
/// the oracle's bytes, with the self-check comparing each incremental hash with one made from
/// scratch.
TEST(SceneGenerators, ADrawEnteringAndLeavingTheMiddleOfTheListShiftsEveryLaterGroup) {
  Package s;
  Spans span{s, {}};
  std::uint32_t late = 0;
  for (int k = 0; k < 2101; ++k) {
    const auto n = s.path(0, unit_square());
    styled(s, n);
    s.base(n, P::Translation, constant({(k % 40) * 0.2 - 4, (k / 40) * 0.2 - 2, 0}));
    if (k == 1100) s.base(n, P::Visible, expr({lt(sin(s.b.time() * 20.0), s.b.constant(0.0)).id}));
    if (k == 2090) late = n;
  }
  s.tween(late, P::FillColor, span(0, 24), constant({0.2, 0.4, 0.8}), constant({0.9, 0.1, 0.1}));
  span.finish(24);
  auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  std::size_t previous = 0, in_place = 0, shifted = 0;
  for (std::int64_t f = 0; f < 24; ++f) {
    const WorkerCounts before = w.counts();
    const auto desc = w.describe(f, {1}, d);
    ASSERT_TRUE(desc) << messages(d);
    const OverlayStep& step = *desc->overlay[0];
    EXPECT_EQ(step.list, overlay_list_hash(step.draws)) << "frame " << f;
    EXPECT_EQ(step.hash, overlay_step_hash(step.header, step.list)) << "frame " << f;
    const std::uint64_t hashed = w.counts().overlay_groups_hashed - before.overlay_groups_hashed;
    const std::uint64_t leaves = w.counts().overlay_leaves_hashed - before.overlay_leaves_hashed;
    const std::size_t size = step.draws.size();
    ASSERT_GT(size, 4096u);
    if (f > 0 && size == previous) {
      // The coloured path's group, and the blinker's while it shows (its paint step reads time, so
      // its records are written again in every frame).
      EXPECT_EQ(hashed, size == 4202 ? 2u : 1u) << "frame " << f << ": the same pieces";
      // Each of those groups keeps its leaves (Kept::leaves): only the leaf of each record
      // written again is made, not its group's 512.
      EXPECT_EQ(leaves, size == 4202 ? 2u : 1u) << "frame " << f << ": the same pieces";
      ++in_place;
    } else {
      // The blinker's records are draws 2200 and 2201, in the second group (of 2,048 records).
      const std::size_t groups = leaf_groups(leaf4_count(size));
      EXPECT_EQ(hashed, f == 0 ? groups : groups - 1) << "frame " << f;
      shifted += f > 0;
    }
    previous = size;
  }
  EXPECT_GT(in_place, 0u);
  EXPECT_GT(shifted, 0u) << "the blinker never entered or left";
  expect_same("draw-enters-the-middle", *b);
}

/// D18: an overlay step carries a header exactly when the composition has a view group: the
/// group's world transform as a 2D affine and its inherited stroke scale, binary64, per shutter
/// step. A still camera over a list that holds still (the resident overlay) and a panned one (a
/// varying list) both carry it, and the panned header follows the tween's ends.
TEST(SceneGenerators, AnOverlayStepCarriesTheViewGroupsTransformAndStrokeScale) {
  for (bool pan : {false, true}) {
    Package s;
    Spans span{s, {}};
    const auto outer = s.group();
    s.base(outer, P::StrokeScale, constant({0.75}));
    const auto view = s.group(outer);
    s.pkg->composition->view_group = view;
    s.base(view, P::Scale, constant({1.5, 1.5, 1}));
    s.base(view, P::StrokeScale, constant({0.5}));
    if (pan)
      s.tween(view, P::Translation, span(0, 12), constant({2, -1, 0}), constant({-3, 0.25, 0}));
    else
      s.base(view, P::Translation, constant({2, -1, 0}));
    for (int k = 0; k < 3; ++k) {
      const auto n = s.path(view, unit_square());
      styled(s, n);
      s.base(n, P::Translation, constant({k - 1.0, 0, 0}));
    }
    span.finish(12);
    auto b = build(s);
    ASSERT_TRUE(b);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(b->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    for (std::int64_t f : {0, 11}) {
      const auto desc = w.describe(f, {1}, d);
      ASSERT_TRUE(desc) << messages(d);
      ASSERT_EQ(desc->overlay.size(), 1u);
      const OverlayStep& step = *desc->overlay[0];
      ASSERT_TRUE(step.header) << "frame " << f << (pan ? ", panned" : ", still");
      const double tx = pan && f == 11 ? -3 : 2, ty = pan && f == 11 ? 0.25 : -1;
      if (!pan || f == 0) {
        EXPECT_EQ(step.header->transform, (Affine2d{1.5, 0, 0, 1.5, tx, ty})) << "frame " << f;
      } else {  // the tween's last frame is at most one frame short of its end
        EXPECT_NE(step.header->transform[4], 2.0);
      }
      EXPECT_EQ(step.header->stroke_scale, 0.75 * 0.5) << "frame " << f;
      EXPECT_EQ(step.hash, overlay_step_hash(step.header, step.list));
    }
    expect_same(pan ? "header-panned" : "header-still", *b);
  }
  // No view group: no header.
  Package s;
  const auto n = s.path(0, unit_square());
  styled(s, n);
  s.t().root = s.frames(4);
  auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  const auto desc = w.describe(0, {1}, d);
  ASSERT_TRUE(desc) << messages(d);
  EXPECT_FALSE(desc->overlay[0]->header);
}

/// A 2D camera as the SDK emits one (D18): the view group zooms (frames 2 to 10) and then pans
/// (10 to 18), its stroke scale read live from its scale (python/palladion/timeline/view.py,
/// stroke_scale_of), over fills and strokes directly under it and under a group of their own;
/// optionally one node in view tweens its own transform throughout. A frame where only the camera
/// moves writes no record, and its list hash is the previous frame's: the camera is the header's.
/// What a record in view reads rewrites it: a node tweening its own transform is written again in
/// every frame and nothing else is; a group below the view group moving rewrites its 12 children's
/// records (24 draws); the view group's opacity moving rewrites every record (48 draws); a path in
/// view whose points follow time is written again by its geometry step in every frame (2 draws).
enum class Also { Nothing, OwnMove, InnerMove, GroupOpacity, TimePath };
std::unique_ptr<Built> camera(Also also, std::uint32_t& mover) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::Scale, span(2, 8), constant({1, 1, 1}), constant({3, 3, 1}));
  s.tween(view, P::Translation, span(10, 8), constant({0, 0, 0}), constant({-2, 1, 0}));
  s.base(view, P::StrokeScale, expr({s.b.op(eval::ExprOp::Abs, read(s, view, C::Property, 0, P::Scale)).id}));
  const auto inner = s.group(view);
  s.base(inner, P::Translation, constant({0.5, -0.25, 0}));
  s.base(inner, P::StrokeScale, constant({0.5}));
  for (int k = 0; k < 24; ++k) {
    const auto n = s.path(k % 2 ? inner : view, unit_square());
    styled(s, n);
    s.base(n, P::Translation, constant({(k % 6) * 0.7 - 2, (k / 6) * 0.6 - 1, 0}));
    if (k == 5) mover = n;
  }
  if (also == Also::OwnMove) s.tween(mover, P::Translation, span(0, 24), constant({-1, 1, 0}), constant({1, -1, 0}));
  if (also == Also::InnerMove) s.tween(inner, P::Translation, span(0, 24), constant({0, 0, 0}), constant({1, 1, 0}));
  if (also == Also::GroupOpacity) s.tween(view, P::Opacity, span(0, 24), constant({1}), constant({0.5}));
  if (also == Also::TimePath) {  // a path in view whose points follow time: its geometry step runs every frame
    const E v = time(s);
    const E zero = s.b.constant(0), one = s.b.constant(1);
    styled(s, s.expr_path(view, eval::test::path_verbs({V::MoveTo, V::LineTo, V::LineTo, V::Close}),
                          {zero, zero, cos(v), zero, one, sin(v)}));
  }
  span.finish(24);
  return build(s);
}

TEST(SceneGenerators, AFrameWhereOnlyTheCameraMovesWritesNoRecord) {
  for (Also also : {Also::Nothing, Also::OwnMove, Also::InnerMove, Also::GroupOpacity, Also::TimePath}) {
    std::uint32_t mover = 0;
    const auto b = camera(also, mover);
    ASSERT_TRUE(b);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(b->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    ir::Hash list;
    for (std::int64_t f = 0; f < 24; ++f) {
      const WorkerCounts before = w.counts();
      const auto desc = w.describe(f, {1}, d);
      ASSERT_TRUE(desc) << messages(d);
      const OverlayStep& step = *desc->overlay[0];
      ASSERT_TRUE(step.header);
      for (const Draw2* x : step.draws) EXPECT_EQ(x->place, Place::InView) << "frame " << f;
      const std::uint64_t made = w.counts().records_made - before.records_made;
      if (f > 0) {
        const std::uint64_t want = also == Also::OwnMove || also == Also::TimePath ? 2
                                   : also == Also::InnerMove                      ? 24
                                   : also == Also::Nothing                        ? 0
                                                                                  : 48;
        EXPECT_EQ(made, want) << "frame " << f << ", case " << int(also);
        if (also == Also::Nothing) EXPECT_EQ(step.list, list) << "frame " << f;
      }
      list = step.list;
    }
    expect_same("camera-" + std::to_string(int(also)), *b);
  }
}

/// D18's second figure (view_form_counts) on the camera fixture: every square drawn in view is
/// counted at each instant, a fill's six values and a stroke's six and its width; near the origin
/// none takes another form of K5.d's decision under header times placement.
TEST(SceneGenerators, TheSecondFigureCountsEachDrawInViewBothWays) {
  for (Also also : {Also::Nothing, Also::InnerMove}) {
    std::uint32_t mover = 0;
    const auto b = camera(also, mover);
    ASSERT_TRUE(b);
    for (std::uint32_t steps : {1u, 8u}) {
      ir::Diagnostics d;
      const auto c = view_form_counts(b->file, {steps}, 0, -1, d);
      ASSERT_TRUE(c) << messages(d);
      EXPECT_EQ(c->frames, 24u);
      EXPECT_EQ(c->instants, 24u * steps);
      EXPECT_EQ(c->draws, 24u * c->instants);
      EXPECT_EQ(c->values + c->not_finite, 13u * c->draws);
      EXPECT_EQ(c->not_finite, 0u);
      EXPECT_EQ(c->past_switch_world, 0u);
      EXPECT_EQ(c->other_form, 0u);
      // One node deep, the group's world times one placement is the world bit for bit; two deep, a
      // translation's cancellation can leave a few ulps of its terms near zero.
      if (also == Also::Nothing) EXPECT_EQ(c->values_differ, 0u);
      EXPECT_LE(c->largest_ulps, 1u);
      ::testing::Test::RecordProperty("view_forms_camera_" + std::to_string(int(also)) + "_s" + std::to_string(steps),
                                      std::to_string(c->values_differ) + " of " + std::to_string(c->values) +
                                          " values differ, " + std::to_string(c->values_at_zero) + " at zero");
    }
  }
  ir::Diagnostics d;
  Package none;  // no view group: nothing counted
  styled(none, none.path(0, unit_square()));
  none.t().root = none.frames(2);
  const auto plain = build(none);
  ASSERT_TRUE(plain);
  const auto c = view_form_counts(plain->file, {1}, 0, -1, d);
  ASSERT_TRUE(c) << messages(d);
  EXPECT_EQ(c->draws, 0u);
}

/// The second figure counts only what the writer writes: a trail before its first held segment and
/// a plot past K5.d's switch whose parts are all culled are no draws, so per frame its count of
/// draws in view equals the nodes the description writes in view or own.
TEST(SceneGenerators, TheSecondFigureCountsOnlyWhatTheWriterWrites) {
  auto emitted = [](const Built& b, std::int64_t frames) {
    ir::Diagnostics d;
    const auto o = OpenedScene::open(b.file, d);
    EXPECT_TRUE(o) << messages(d);
    if (!o) return std::uint64_t(0);
    Worker w(o);
    std::uint64_t n = 0;
    for (std::int64_t f = 0; f < frames; ++f) {
      const auto desc = w.describe(f, {1}, d);
      EXPECT_TRUE(desc) << messages(d);
      if (!desc) continue;
      std::set<std::uint32_t> nodes;
      for (const Draw2* r : desc->overlay[0]->draws)
        if (r->place != Place::Direct) nodes.insert(r->entity);
      n += nodes.size();
    }
    return n;
  };
  {  // the trails before their first clip (frame 0), under a panning view group
    auto b = trailed(3, nullptr, false, true);
    ASSERT_TRUE(b);
    ir::Diagnostics d;
    const auto c = view_form_counts(b->file, {1}, 0, 1, d);
    ASSERT_TRUE(c) << messages(d);
    EXPECT_EQ(c->draws, emitted(*b, 1));
  }
  {  // a stroke-only plot past the switch, culled (out of the view), beside a square
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    s.tween(view, P::Translation, span(0, 4), constant({0, 0, 0}), constant({0.25, 0, 0}));
    const E t = s.b.param(0);
    const auto plot = s.curve(view, t, sin(t * 3.0), -1, 1);
    styled(s, plot, 0.03, 0);
    s.base(plot, P::Translation, constant({3000, 0, 0}));
    styled(s, s.path(view, unit_square()));
    span.finish(4);
    auto b = build(s);
    ASSERT_TRUE(b);
    ir::Diagnostics d;
    const auto c = view_form_counts(b->file, {1}, 0, 4, d);
    ASSERT_TRUE(c) << messages(d);
    EXPECT_EQ(c->draws, emitted(*b, 4));
    EXPECT_EQ(c->draws, 4u);  // the square alone
  }
}

/// Presence (D18): the description decides a stroke in view on its width below the group, and a
/// stroke that does not show after composing is dropped by trunk's stroke_shows on the composed
/// width; the draws to_snapshot composes are production's, draw for draw. The group's stroke scale
/// reaches 0 at frame 8 and stays there (outside the header's scale budget, compare.h: every stroke
/// in view written own, and production's width of 0 shows none), and below the group an infinite
/// StrokeWidth and an infinite StrokeScale (outside the record's width budget: written own, its
/// infinite width shown), and a StrokeWidth that reads NaN on frames 4 to 7 (0/0 there): a NaN
/// width writes no stroke, as production's NaN width shows none.
TEST(SceneGenerators, TheStrokesThatShowAfterComposingAreProductionsDrawForDraw) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::StrokeScale, span(0, 8), constant({1}), constant({0}));
  const auto wide = s.group(view);
  s.base(wide, P::StrokeScale, constant({std::numeric_limits<double>::infinity()}));
  for (int k = 0; k < 6; ++k) {
    const auto n = s.path(k < 3 ? view : wide, unit_square());
    styled(s, n, k == 1 ? std::numeric_limits<double>::infinity() : 0.05);
    s.base(n, P::Translation, constant({k - 2.5, 0, 0}));
  }
  const auto nan_node = s.path(view, unit_square());
  s.base(nan_node, P::FillColor, constant({0.2, 0.4, 0.8}));
  s.base(nan_node, P::FillOpacity, constant({1}));
  s.base(nan_node, P::StrokeColor, constant({0.9, 0.9, 0.9}));
  s.base(nan_node, P::StrokeOpacity, constant({1}));
  s.base(nan_node, P::Translation, constant({0, 2, 0}));
  // NaN on frames 4 to 7: inf - inf there (exp(1000 + t) twice), 0.05 elsewhere.
  {
    const E t = time(s);
    const E big = s.b.op(eval::ExprOp::Exp, s.b.constant(1000.0) + t);
    const double period = double(s.frame) / double(eval::kFlicksPerSecond);  // time() is in seconds
    const E inside = s.b.op(eval::ExprOp::And, s.b.op(eval::ExprOp::Lt, s.b.constant(period * 3.5), t),
                            s.b.op(eval::ExprOp::Lt, t, s.b.constant(period * 7.5)));
    s.base(nan_node, P::StrokeWidth, expr({s.b.op(eval::ExprOp::Select, inside, big - big, s.b.constant(0.05)).id}));
  }
  span.finish(12);
  auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  auto e = eval::SceneEvaluator::create(*b->container, d);
  ASSERT_TRUE(e) << messages(d);
  Worker w(o);
  std::size_t frames = 0;
  for (std::int64_t f = 0; f < 12; ++f) {
    ir::Diagnostics x, y;
    const auto desc = w.describe(f, {1}, x);
    const auto want = e->snapshot(f, {1}, y);
    ASSERT_EQ(!desc, !want) << "frame " << f << "\n" << messages(x) << messages(y);
    if (!desc) continue;
    ++frames;
    const std::vector<std::uint8_t> mine = to_snapshot(*desc);
    const auto* a = flatbuffers::GetRoot<S::FrameSnapshot>(mine.data())->overlay()->steps()->Get(0)->draws();
    const auto* c = flatbuffers::GetRoot<S::FrameSnapshot>(want->data())->overlay()->steps()->Get(0)->draws();
    ASSERT_EQ(a->size(), c->size()) << "frame " << f;
    for (flatbuffers::uoffset_t j = 0; j < a->size(); ++j) {
      EXPECT_EQ(a->Get(j)->entity(), c->Get(j)->entity()) << "frame " << f << ", draw " << j;
      EXPECT_EQ(!a->Get(j)->stroke(), !c->Get(j)->stroke()) << "frame " << f << ", draw " << j;
    }
    // Every stroke in view is in the description while the group's scale is not 0 (in view, or own
    // where a factor is infinite), but the one whose width is NaN. A group stroke scale of exactly 0
    // writes every stroke in view own, so absent, as production draws none.
    std::size_t strokes = 0;
    for (const Draw2* r : desc->overlay[0]->draws) strokes += r->stroke.has_value();
    EXPECT_EQ(strokes, f >= 8 ? 0u : f >= 4 ? 6u : 7u) << "frame " << f;
  }
  EXPECT_GT(frames, 0u);
  expect_same("presence", *b);
}

/// The two directions in which the description's key is finer than production's with a view group
/// (D18), as the composite names them: a camera that moves by less than a float32 step of every
/// transform, where production's frames share one key and the description's differ (its header),
/// a split that verify counts apart and allows; and a group whose content moves opposite to it, so
/// that every world holds still. The second is not finer: production's draws carry their scene
/// maps, which move with the content, so its key changes with the description's. Nothing merges.
TEST(SceneGenerators, WithAViewGroupTheKeyIsFinerWhereTheCameraMovesUnseen) {
  for (bool opposite : {false, true}) {
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    const auto content = s.group(view);
    if (opposite) {
      s.tween(view, P::Translation, span(0, 8), constant({0, 0, 0}), constant({1, 0, 0}));
      s.tween(content, P::Translation, span(0, 8), constant({0, 0, 0}), constant({-1, 0, 0}));
    } else {
      s.tween(view, P::Translation, span(0, 8), constant({3, 0, 0}), constant({3 + 1e-9, 0, 0}));
    }
    for (int k = 0; k < 3; ++k) {
      const auto n = s.path(content, unit_square());
      styled(s, n);
      s.base(n, P::Translation, constant({k - 1.0, 0, 0}));
    }
    span.finish(8);
    auto b = build(s);
    ASSERT_TRUE(b);
    const std::vector<VerifyResult> r = expect_same(opposite ? "opposite" : "unseen-camera", *b);
    std::uint64_t split = 0;
    for (const VerifyResult& x : r) {
      EXPECT_TRUE(x.view_group);
      EXPECT_EQ(x.merged, 0u) << summary(x);
      split += x.split_view;
    }
    if (opposite)
      EXPECT_EQ(split, 0u) << "opposite: the scene maps move, so production's key moves";
    else
      EXPECT_GT(split, 0u) << "unseen-camera: no finer key shown";
  }
}

/// A view group the camera pans while every draw lies outside it (a HUD over an empty view): no
/// step holds a draw in view, so none carries a header, and the description's key is production's,
/// with no split of either kind; every frame has one digest.
TEST(SceneGenerators, AHudOnlyOverlayUnderAPanningCameraKeysAsProductionDoes) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::Translation, span(0, 8), constant({0, 0, 0}), constant({2, 1, 0}));
  for (int k = 0; k < 2; ++k) {
    const auto n = s.path(0, unit_square());
    styled(s, n);
    s.base(n, P::Translation, constant({k * 2.0 - 1, 0, 0}));
  }
  span.finish(8);
  auto b = build(s);
  ASSERT_TRUE(b);
  for (const VerifyResult& x : expect_same("hud-only", *b)) {
    EXPECT_FALSE(x.view_group) << summary(x);
    EXPECT_EQ(x.split, 0u) << summary(x);
    EXPECT_EQ(x.split_view, 0u) << summary(x);
    EXPECT_EQ(x.merged, 0u) << summary(x);
  }
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  std::set<Hash> digests;
  for (std::uint32_t steps : {1u, 8u})
    for (std::int64_t f = 0; f < 8; ++f) {
      const auto desc = w.describe(f, {steps}, d);
      ASSERT_TRUE(desc) << messages(d);
      for (const auto& st : desc->overlay) EXPECT_FALSE(st->header) << "frame " << f << " at " << steps;
      digests.insert(desc->digest);
    }
  EXPECT_EQ(digests.size(), 1u);
}

/// Whether a step carries a header is read from what the walk visits (D6): a resident node's or
/// run's presence of a draw in view is made with its records, so a HUD-only overlay under a panning
/// camera reads as many draws for it at 100 copies as at 1,000; whole (every copy resident) and
/// with one HUD node varying.
TEST(SceneGenerators, AStepsHeaderPresenceIsReadFromWhatTheWalkVisits) {
  for (const bool varying : {false, true}) {
    std::vector<std::uint64_t> reads;
    for (const int copies : {100, 1000}) {
      Package s;
      Spans span{s, {}};
      const auto view = s.group();
      s.pkg->composition->view_group = view;
      s.tween(view, P::Translation, span(0, 8), constant({0, 0, 0}), constant({2, 1, 0}));
      for (int k = 0; k < copies; ++k) {
        const auto n = s.path(0, unit_square());
        styled(s, n);
        s.base(n, P::Translation, constant({k * 0.01, 0, 0}));
      }
      if (varying) {
        const auto m = s.path(0, unit_square());
        styled(s, m);
        s.tween(m, P::Translation, span(0, 8), constant({0, 0, 0}), constant({1, 0, 0}));
      }
      span.finish(8);
      auto b = build(s);
      ASSERT_TRUE(b);
      ir::Diagnostics d;
      const auto o = OpenedScene::open(b->file, d);
      ASSERT_TRUE(o) << messages(d);
      Worker w(o);
      for (std::int64_t f = 0; f < 2; ++f) ASSERT_TRUE(w.describe(f, {8}, d)) << messages(d);
      const std::uint64_t before = w.counts().presence_reads;
      for (std::int64_t f = 2; f < 8; ++f) {
        const auto desc = w.describe(f, {8}, d);
        ASSERT_TRUE(desc) << messages(d);
        for (const auto& st : desc->overlay) EXPECT_FALSE(st->header);
      }
      reads.push_back(w.counts().presence_reads - before);
    }
    EXPECT_EQ(reads[0], reads[1]) << (varying ? "one node varying" : "every copy resident");
  }
}

/// The scene-unit map (D18, the composite's 4.3): the same bits at two zooms of one package, and
/// so the stroke's coincidence test (cpp/curve's manim_points_equal_2d on a subpath's ends in scene
/// units) joins the same subpaths. A path whose ends lie about 5e-7 apart is one closed subpath in
/// scene units at a zoom of 1 and of 100 with the camera centred on it; through the composed
/// transform (camera included) its ends would lie about 5e-5 apart near the origin at the second
/// zoom, which the test would not join.
TEST(SceneGenerators, TheSceneUnitMapAndTheJoinsAreTheSameAtTwoZooms) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::Scale, span(0, 8), constant({1, 1, 1}), constant({100, 100, 1}));
  s.tween(view, P::Translation, span(0, 8), constant({0, 0, 0}), constant({-125, -50, 0}));
  const std::vector<double> pts = {1, 0, 2, 0, 2, 1, 1 + 5e-7, 0};
  const auto n = s.path(view, path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo}, pts));
  styled(s, n);
  s.base(n, P::Translation, constant({0.25, 0.5, 0}));
  span.finish(9);
  auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  const auto near = w.describe(0, {1}, d), far = w.describe(8, {1}, d);
  ASSERT_TRUE(near && far) << messages(d);
  ASSERT_EQ(near->overlay[0]->draws.size(), far->overlay[0]->draws.size());
  const auto joins = [&](const Affine2& m) {
    const auto at = [&](std::size_t p) {
      const double x = pts[2 * p], y = pts[2 * p + 1];
      const float fx = static_cast<float>(x), fy = static_cast<float>(y);
      return std::pair{double(m[0]) * fx + double(m[2]) * fy + double(m[4]), double(m[1]) * fx + double(m[3]) * fy + double(m[5])};
    };
    const auto [x0, y0] = at(0);
    const auto [x1, y1] = at(3);
    return curve::manim_points_equal_2d(x0, y0, x1, y1);
  };
  for (std::size_t j = 0; j < near->overlay[0]->draws.size(); ++j) {
    const Draw2& a = *near->overlay[0]->draws[j];
    const Draw2& c = *far->overlay[0]->draws[j];
    ASSERT_EQ(a.place, Place::InView);
    EXPECT_EQ(scene_units_map(a), scene_units_map(c)) << "draw " << j;
    EXPECT_TRUE(joins(scene_units_map(a)));
    EXPECT_TRUE(joins(scene_units_map(c)));
    EXPECT_FALSE(joins(composed_transform(c, far->overlay[0]->header))) << "the camera would have reached the test";
  }
  expect_same("two-zooms", *b);
}

TEST(SceneGenerators, SlotsEmptiedWhileWorkersDescribeGiveTheSameBytesAndFreeNothingHeld) {
  // Resident records (the still content), a resident overlay (a package in which nothing varies),
  // and a constant path that moves: emptied again and again while four workers describe, every
  // description held to the end and then compared with the oracle (B13: under the sanitizers a
  // freed record read here is a failure).
  std::vector<std::pair<std::string, std::unique_ptr<Built>>> cases;
  {
    Package s;
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    s.base(view, P::Scale, constant({1.5, 1.5, 1}));
    ViewContent c = view_content(s, view, view, false);
    cases.emplace_back("still-view-group", build_typeset(s, [&](ir::PackageBuild& pb) { c.glyphs.typeset(pb); }));
  }
  {
    Package s;
    for (int k = 0; k < 6; ++k) {
      const auto n = s.path(0, unit_square());
      styled(s, n);
      s.base(n, P::Translation, constant({k - 3.0, 0, 0}));
    }
    s.t().root = s.frames(12);
    cases.emplace_back("still", build(s));
  }
  cases.emplace_back("lattice-world", lattice(false));
  for (auto& [name, b] : cases) {
    ASSERT_TRUE(b) << name;
    ir::Diagnostics d;
    const auto o = OpenedScene::open(b->file, d);
    ASSERT_TRUE(o) << messages(d);
    const auto oracle = eval::SceneEvaluator::create(*b->container, d);
    ASSERT_TRUE(oracle) << messages(d);
    const std::int64_t n = o->duration();
    std::vector<std::vector<std::pair<std::int64_t, std::shared_ptr<const FrameDescription>>>> held(4);
    std::atomic<bool> done{false};
    std::vector<std::thread> workers;
    for (int w = 0; w < 4; ++w)
      workers.emplace_back([&, w] {
        Worker worker(o);
        for (int round = 0; round < 6 || (round < 500 && o->slot_counts().emptied < 2); ++round)
          for (std::int64_t f = 0; f < n; ++f) {
            ir::Diagnostics x;
            held[std::size_t(w)].emplace_back(f, worker.describe((f * (w + 1)) % n, {round % 2 ? 8u : 1u}, x));
            held[std::size_t(w)].back().first = (f * (w + 1)) % n + (round % 2 ? 1000000 : 0);
            if (w == 0 && f == 0) o->empty_slots();  // whatever turn the thread below gets
          }
      });
    std::thread control([&] {
      while (!done.load()) {
        o->empty_slots();
        std::this_thread::yield();
      }
    });
    for (auto& t : workers) t.join();
    done = true;
    control.join();
    o->empty_slots();
    EXPECT_GT(o->slot_counts().emptied, 1u);
    for (const auto& lane : held)
      for (const auto& [tag, desc] : lane) {
        const std::int64_t f = tag % 1000000;
        const std::uint32_t steps = tag >= 1000000 ? 8 : 1;
        ASSERT_TRUE(desc) << name << " frame " << f;
        ir::Diagnostics x;
        const auto want = oracle->snapshot(f, {steps}, x);
        ASSERT_TRUE(want);
        EXPECT_EQ(to_snapshot(*desc), *want) << name << " frame " << f << " at " << steps << " steps";
      }
  }
}


TEST(SceneGenerators, ThePerNodeGateKeysNoPathThatNeverRepeatsAndKeepsOneThatDoes) {
  // A curve reading time draws a new path at every frame: past its first misses the geometry memo is
  // asked only at the gate's probes. Described back and forth between two frames, the same curve hits at
  // every lookup after the first two, so its gate never shuts. The bytes are those of the memo always
  // asked, and of the memo off.
  Package s;
  const E x = s.b.param(0);
  styled(s, s.curve(0, x, sin(x * 3.0 + time(s) * 2.0), -2, 2), 0.03, 1);  // filled: not cut to the view
  s.t().root = s.frames(300);
  auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  auto worker = [&](bool gate, std::size_t entries) {
    WorkerOptions w;
    w.memo_gate = gate;
    w.memo_entries = entries;
    return Worker(o, w);
  };
  auto digests = [&](Worker& w, const std::vector<std::int64_t>& frames) {
    std::vector<ir::Hash> out;
    for (const std::int64_t f : frames) {
      ir::Diagnostics x;
      const auto desc = w.describe(f, {1}, x);
      EXPECT_TRUE(desc) << messages(x);
      out.push_back(desc ? desc->digest : ir::Hash{});
    }
    return out;
  };
  std::vector<std::int64_t> in_order(300), back_and_forth;
  for (std::int64_t f = 0; f < 300; ++f) in_order[std::size_t(f)] = f;
  for (int k = 0; k < 150; ++k) back_and_forth.insert(back_and_forth.end(), {5, 6});
  for (const bool forward : {true, false}) {
    const std::vector<std::int64_t>& frames = forward ? in_order : back_and_forth;
    Worker gated = worker(true, std::size_t(1) << 14), asked = worker(false, std::size_t(1) << 14), off = worker(true, 0);
    const auto want = digests(off, frames);
    EXPECT_EQ(digests(gated, frames), want);
    EXPECT_EQ(digests(asked, frames), want);
    const WorkerCounts g = gated.counts(), a = asked.counts();
    EXPECT_EQ(a.geometry.hits + a.geometry.misses, g.geometry.hits + g.geometry.misses + g.memo_gated);
    if (forward) {
      EXPECT_EQ(g.geometry.hits, 0u);
      EXPECT_LT(g.geometry.misses, frames.size() / 10) << "the memo is still asked for a path that never repeats";
      EXPECT_GT(g.memo_gated, frames.size() / 2);
    } else {
      EXPECT_EQ(g.memo_gated, 0u) << "a node that hits was gated";
      EXPECT_EQ(g.geometry.misses, 2u);
    }
  }
}


TEST(SceneGenerators, APathThatStopsMovingKeepsItsNarrowingWhileItsPaintChanges) {
  // Drawn while a tracker it reads moves over 30 frames, then held while its stroke fades over 200: a path the memo's
  // gate ran past (a curve, filled and drawn whole or not and cut to the view) or the formula table gave (an ExprPath,
  // which the table holds and nothing cuts) while it moved, then rewritten at every frame of the fade for its paint
  // alone. Its held path is keyed where it is drawn, so its narrowing hits as it does with the memo always asked and
  // no table. One scene draws one of them: a curve beside the table's path would ask the geometry memo.
  for (const bool formulas : {false, true})
    for (const double fill : {1.0, 0.0}) {
      if (formulas && fill == 0.0) continue;  // an ExprPath is not cut: the same route as filled
      Package s;
      Spans span{s, {}};
      const auto t = tracker(s);
      s.base(t, P::Value, constant({1, 0}));
      s.tween(t, P::Value, span(0, 30), from_current(), constant({2, 0}));
      const E v = read(s, t, C::Property, 0, P::Value);
      std::uint32_t c = 0;
      if (formulas) {
        const E zero = s.b.constant(0), one = s.b.constant(1);
        c = s.expr_path(0, eval::test::path_verbs({V::MoveTo, V::LineTo, V::LineTo, V::Close}),
                        {zero, zero, cos(v) * 2.0, zero, one, sin(v) * 1.5});
      } else {
        const E x = s.b.param(0);
        c = s.curve(0, x, sin(x * 3.0) * v, -2, 2);
      }
      styled(s, c, 0.03, fill);
      s.tween(c, P::StrokeOpacity, span(30, 230), constant({1}), constant({0.2}));
      span.finish(230);
      auto b = build(s);
      ASSERT_TRUE(b);
      ir::Diagnostics d;
      const auto o = OpenedScene::open(b->file, d);
      ASSERT_TRUE(o) << messages(d);
      WorkerOptions off_options, gated_options, asked_options;
      off_options.memo_entries = 0;
      gated_options.formulas = off_options.formulas = formulas;
      asked_options.formulas = asked_options.memo_gate = false;
      Worker off(o, off_options), gated(o, gated_options), asked(o, asked_options);
      std::vector<ir::Hash> want, with, always;
      for (std::int64_t f = 0; f < o->duration(); ++f) {
        if (f % 8 == 0) {  // the frames ahead, as a film's describe names them: the table evaluates them at once
          std::vector<std::int64_t> ahead;
          for (std::int64_t a = f; a < std::min<std::int64_t>(f + 8, o->duration()); ++a) ahead.push_back(a);
          for (Worker* w : {&off, &gated, &asked}) w->expect(ahead, {1});
        }
        ir::Diagnostics x;
        const auto a = off.describe(f, {1}, x), g = gated.describe(f, {1}, x), w = asked.describe(f, {1}, x);
        ASSERT_TRUE(a && g && w) << messages(x);
        want.push_back(a->digest), with.push_back(g->digest), always.push_back(w->digest);
      }
      EXPECT_EQ(with, want);
      EXPECT_EQ(always, want);
      const WorkerCounts g = gated.counts(), w = asked.counts();
      if (formulas)
        EXPECT_EQ(g.geometry.hits + g.geometry.misses, 0u) << "the table did not hold the moving path";
      else
        EXPECT_GT(g.memo_gated, 0u) << "the tracker never shut the gate: the case does not test the hold";
      EXPECT_GT(w.narrow.hits, 150u);
      EXPECT_GE(g.narrow.hits + 1, w.narrow.hits)
          << "the held path lost its narrowing (formulas " << formulas << ", fill " << fill << ")";
    }
}

}  // namespace
}  // namespace palladion::scene::test
