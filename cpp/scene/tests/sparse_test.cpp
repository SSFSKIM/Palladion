// The sparse fixture (the plan's D9, for D6 and D17): glyph tiling with one glyph moving through
// the run and nothing else varying. A frame writes the moving glyph's records and no other; the
// description is the oracle's bytes at 1 and 8 shutter steps. A worker's bytes at 715 and 7,143
// copies are reported (the same bytes at both sizes is D6's property, which waits on the plan's
// entry 15: until then a worker copies the whole scene per shutter step). The packages for
// `pld-scene` are written by DISABLED_WriteSparsePackages, with a pan and a zoom of the whole tiling
// beside them, a camera pan (the view group's translation, `vpan`) and a camera zoom as the SDK
// emits it (`vzoom`).
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "corpus.h"
#include "glyph_tiling.h"
#include "palladion/ir/self_check.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/leaf4.h"

namespace palladion::scene::test {
namespace {

constexpr std::int64_t kFrames = 24;

/// The tiling's equation draws 14 glyphs. Under the sanitizer (corpus.h, kSanitized) the fixtures
/// run at 150 and 1,500 copies in place of 715 and 7,143: 2,100 and 21,000 draws, each past one L2
/// group (2,048 records, kLeafGroup leaves of kLeafRecords), so a frame's overlay list spans more
/// than one group at both sizes and a moving glyph's group is hashed again apart from the others,
/// as at full size; the larger is ten times the smaller, as 7,143 is of 715.
constexpr std::uint32_t kGlyphsPerCopy = 14;
constexpr int kSmall = kSanitized ? 150 : 715, kLarge = kSanitized ? 1500 : 7143;

/// The larger count the two-size cases run at. The reduced corpus (corpus.h, reduced_corpus) runs
/// them at 450 copies in place of 1,500: 6,300 draws, three L2 groups past the first where kSmall
/// has one, so the walk's visits and a rank's bytes are still compared across a list that grows by
/// whole groups. Each such case names the cut in its output.
int large(const char* test) {
  if (!reduced_corpus()) return kLarge;
  note_reduced(std::string(test) + ": " + std::to_string(kSmall) + " and 450 copies; left out " +
               std::to_string(kLarge) + " copies");
  return 450;
}

/// What moves over the run: the first glyph of the first copy (the sparse fixture); a group holding
/// every copy, translated (a pan); or that group marked as the view group, scaled (a zoom). The
/// last two are measurements of what byte parity with the snapshot costs (every record carries its
/// world, so a moving ancestor rewrites every record under it), not D9 fixtures. `Rank`: the sparse
/// fixture with that glyph's ZIndex animated too over the whole run (D6's dated gap: the review's
/// finding 7, a worker once kept one piece per visible resident draw per step); `RankWindow`, the
/// same with the ZIndex tweened only over frames [kWindow0, kWindow0 + kWindowLength), so frames
/// outside it take the paint order's fast path with the settled rank (D6's second target).
/// `Ranks`: every copy's first glyph's ZIndex tweened over the run, 715 movers under 715 parents
/// (the cost of many movers at once). `RootRank`: the sparse fixture with a square at the roots
/// whose ZIndex tweens from -1 to 1 over the run, so that once, at the run's middle, it crosses every
/// equation (the worst case of form A: every leaf after its old place remade on that frame).
enum class Motion { Glyph, Pan, Zoom, Rank, RankWindow, Ranks, RootRank, VPan, VZoom, VZoomCross, VZoomDeep };
constexpr std::int64_t kWindow0 = 8, kWindowLength = 4;

/// `count` copies of the tiling's equation in glyph form, `motion` moving over every frame; the
/// first copy's first glyph in `moving`.
std::unique_ptr<Built> sparse(int count, const Typeset& ts, std::uint32_t& moving, Motion motion = Motion::Glyph) {
  Package s;
  const bool glyph = motion == Motion::Glyph || motion == Motion::Rank || motion == Motion::RankWindow ||
                     motion == Motion::Ranks || motion == Motion::RootRank;
  const std::uint32_t all = glyph ? 0 : s.group();
  const auto eqs = tile(s, ts, count, true);
  if (all)
    for (std::uint32_t e : eqs) s.pkg->composition->nodes[e]->parent = std::int32_t(all);
  moving = 0;
  const auto& nodes = s.pkg->composition->nodes;
  for (std::uint32_t i = 0; i < nodes.size() && !moving; ++i)
    if (nodes[i]->parent == std::int32_t(eqs[0]) && nodes[i]->kind.type == S::NodeKind::Glyph) moving = i;
  EXPECT_NE(moving, 0u);
  const auto run = s.frames(kFrames);
  s.t().root = run;
  if (glyph) {
    s.tween(moving, P::Translation, run, constant({0, 0, 0}), constant({0.4, 0.25, 0}));
    if (motion == Motion::Rank) s.tween(moving, P::ZIndex, run, constant({0}), constant({1}));
    if (motion == Motion::Ranks)
      for (std::uint32_t e : eqs)
        for (std::uint32_t i = 0; i < nodes.size(); ++i)
          if (nodes[i]->parent == std::int32_t(e) && nodes[i]->kind.type == S::NodeKind::Glyph) {
            s.tween(i, P::ZIndex, run, constant({0}), constant({1}));
            break;
          }
    if (motion == Motion::RootRank) {
      const std::uint32_t square = s.path(0, unit_square());
      s.base(square, P::FillColor, constant({0.9, 0.3, 0.2}));
      s.base(square, P::FillOpacity, constant({1}));
      s.tween(square, P::ZIndex, run, constant({-1}), constant({1}));
    }
    if (motion == Motion::RankWindow) {
      const auto window = s.frames(kWindowLength);
      s.t().root = s.par({run, s.seq({s.frames(kWindow0), window})});
      s.tween(moving, P::ZIndex, window, constant({0}), constant({1}));
    }
  } else if (motion == Motion::Pan) {
    s.tween(all, P::Translation, run, constant({0, 0, 0}), constant({0.4, 0.25, 0}));
  } else if (motion == Motion::VPan) {
    // A camera pan as the SDK emits it (the camera fixture's shape): the view group's Translation
    // tweened, its stroke scale read live from its scale.
    s.pkg->composition->view_group = all;
    s.tween(all, P::Translation, run, constant({0, 0, 0}), constant({-0.4, -0.25, 0}));
    s.base(all, P::StrokeScale, expr({s.b.op(eval::ExprOp::Abs, read(s, all, C::Property, 0, P::Scale)).id}));
  } else {
    // `Zoom`: the view group scaled under a constant stroke scale (not the SDK's zoom: its paint
    // steps never run). `VZoom`: the SDK's zoom (`stroke_scale_of` in python/palladion/timeline/
    // view.py), the group's stroke scale read live from |Scale.x|, so every node under the group
    // runs its paint step on every frame as well as its transform step.
    // `VZoomCross` and `VZoomDeep` are the SDK's zoom at K5.d's switch (D19's regimes): from 1 to 300,
    // so the draws farther than about 3.4 units from the origin cross 2^10 during the run (most of
    // them culled once past it); and from 2,000 to 4,000, every draw but those within about half a
    // unit of the origin past it throughout.
    s.pkg->composition->view_group = all;
    const double from = motion == Motion::VZoomDeep ? 2000 : 1;
    const double to = motion == Motion::VZoomCross ? 300 : motion == Motion::VZoomDeep ? 4000 : 1.5;
    s.tween(all, P::Scale, run, constant({from, from, 1}), constant({to, to, 1}));
    if (motion != Motion::Zoom)
      s.base(all, P::StrokeScale, expr({s.b.op(eval::ExprOp::Abs, read(s, all, C::Property, 0, P::Scale)).id}));
  }
  ir::Diagnostics d;
  auto b = build_typeset(s, eqs, ts, d);
  EXPECT_TRUE(b) << messages(d);
  return b;
}

/// Under the sanitizer at 150 copies (kSmall): the same walk over 2,100 draws, the counting loop with
/// the self-check on at every frame and verify with it off.
TEST(SceneSparse, AFrameWritesTheMovingGlyphsRecordsAndNoOther) {
  const Typeset ts(kTilingTex);
  std::uint32_t moving = 0;
  const auto b = sparse(kSmall, ts, moving);
  ASSERT_TRUE(b);
  const std::uint64_t draws = std::uint64_t(kSmall) * kGlyphsPerCopy;
  const std::string n = std::to_string(kSmall);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  EXPECT_EQ(o->counts().varying_nodes, 1u);
  EXPECT_GE(o->counts().resident_nodes, draws);
  for (std::uint32_t steps : {1u, 8u}) {
    Worker w(o);
    std::uint64_t made = 0, frames_with_draws = 0;
    for (std::int64_t f = 0; f < kFrames; ++f) {
      const std::uint64_t before = w.counts().records_made, hashed = w.counts().overlay_groups_hashed;
      ir::Diagnostics x;
      const auto desc = w.describe(f, steps, x);
      ASSERT_TRUE(desc) << messages(x);
      const std::uint64_t now = w.counts().records_made - before;
      // The glyph is filled (one record) in each overlay step evaluated: the frame moves at every
      // step, so the overlay keeps the preset's count.
      EXPECT_EQ(now, desc->overlay.size()) << "frame " << f << " at " << steps << " steps";
      // L2: after a scene's first instant, one group of its overlay step is hashed again.
      if (f > 0)
        EXPECT_EQ(w.counts().overlay_groups_hashed - hashed, desc->overlay.size()) << "frame " << f;
      made += now;
      frames_with_draws += desc->overlay[0]->draws.size() >= draws;
    }
    EXPECT_EQ(frames_with_draws, std::uint64_t(kFrames));
    RecordProperty("worker_state_bytes_" + n + "_s" + std::to_string(steps), std::to_string(w.state_bytes()));
    std::printf("sparse %d at %u steps: records made %llu over %lld frames; worker state %zu bytes\n", kSmall, steps,
                static_cast<unsigned long long>(made), static_cast<long long>(kFrames), w.state_bytes());
    VerifyMode m{"sparse-" + n, steps, VerifyMode::Order::InOrder};
    const SelfCheckAs check(modes_self_check());
    const auto r = verify(b->file, m, 0, kFrames, d);
    ASSERT_TRUE(r) << messages(d);
    EXPECT_TRUE(clean(*r));
  }
}

/// What one worker did over frames [0, frames) in order: per frame, the overlay steps described,
/// the paint walk's visits, the movers placed from their scene's rank, the overlay steps whose
/// paint order took no rank from their scene, and the groups hashed again; then its bytes.
struct InOrder {
  std::vector<std::uint64_t> overlay, visits, placed, settled, hashed, comparisons, draws;
  std::size_t bytes = 0;
};

/// The counts, with the self-check off (they are what is asserted; the equality of these fixtures'
/// bytes with the oracle, and of the walk with the sort-everything walk, is asserted with the
/// self-check on by TheRankFixturesEqualTheOracleInEveryMode).
InOrder in_order(const Built& b, std::uint32_t steps, std::int64_t frames) {
  const SelfCheckAs off(false);
  InOrder out;
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b.file, d);
  EXPECT_TRUE(o) << messages(d);
  if (!o) return out;
  Worker w(o);
  for (std::int64_t f = 0; f < frames; ++f) {
    const WorkerCounts before = w.counts();
    ir::Diagnostics x;
    const auto desc = w.describe(f, steps, x);
    EXPECT_TRUE(desc) << messages(x);
    if (!desc) return out;
    const WorkerCounts now = w.counts();
    out.overlay.push_back(desc->overlay.size());
    out.visits.push_back(now.paint_visits - before.paint_visits);
    out.placed.push_back(now.movers_placed - before.movers_placed);
    out.settled.push_back(now.overlay_steps_settled - before.overlay_steps_settled);
    out.hashed.push_back(now.overlay_groups_hashed - before.overlay_groups_hashed);
    out.comparisons.push_back(now.mover_comparisons - before.mover_comparisons);
    out.draws.push_back(desc->overlay[0]->draws.size());
  }
  out.bytes = w.state_bytes();
  return out;
}

/// D6's first target, on the sparse fixture with the moving glyph's ZIndex tweened over the run
/// (785bcc0a6): the paint walk's work and a worker's state follow the draws whose rank can vary
/// and the draws they pass, not every visible draw. Counted, not timed: the walk visits as many
/// items at 715 copies as at 7,143, the rank adds the same bytes to a worker at both sizes, and
/// after the first frame each overlay step hashes one group again (the glyph passes the other 13
/// draws of its equation once, at frame 1, all in the first group). Under the sanitizer at 150 and
/// 1,500 copies (kSmall, kLarge: 1 and 10 L2 groups past the first at one step).
TEST(SceneSparse, ARankThatCanVaryCostsTheMoverAndTheDrawsItPasses) {
  const Typeset ts(kTilingTex);
  constexpr std::int64_t frames = 6;
  const int counts[2] = {kSmall, large("ARankThatCanVaryCostsTheMoverAndTheDrawsItPasses")};
  std::unique_ptr<Built> ranked[2], glyph[2];
  for (int c = 0; c < 2; ++c) {
    std::uint32_t moving = 0;
    ranked[c] = sparse(counts[c], ts, moving, Motion::Rank);
    glyph[c] = sparse(counts[c], ts, moving, Motion::Glyph);
    ASSERT_TRUE(ranked[c] && glyph[c]);
  }
  for (std::uint32_t steps : {1u, 8u}) {
    InOrder rank[2], plain[2];
    for (int c = 0; c < 2; ++c) {
      rank[c] = in_order(*ranked[c], steps, frames);
      plain[c] = in_order(*glyph[c], steps, frames);
      ASSERT_EQ(rank[c].overlay.size(), std::size_t(frames));
      for (std::int64_t f = 1; f < frames; ++f)
        EXPECT_EQ(rank[c].hashed[std::size_t(f)], rank[c].overlay[std::size_t(f)])
            << counts[c] << " copies, frame " << f << " at " << steps << " steps";
      std::printf("rank %d at %u steps: worker state %zu bytes (%zu without the rank); paint visits a frame", counts[c],
                  steps, rank[c].bytes, plain[c].bytes);
      for (std::uint64_t v : rank[c].visits) std::printf(" %llu", static_cast<unsigned long long>(v));
      std::printf("; groups hashed a frame");
      for (std::uint64_t v : rank[c].hashed) std::printf(" %llu", static_cast<unsigned long long>(v));
      std::printf("\n");
    }
    EXPECT_EQ(rank[0].visits, rank[1].visits) << "at " << steps << " steps";
    EXPECT_EQ(rank[0].bytes - plain[0].bytes, rank[1].bytes - plain[1].bytes) << "at " << steps << " steps";
  }
}

/// D6's second target: with the ZIndex tweened over frames [8, 12) only, a frame outside that
/// interval takes the fast path with the settled rank: no mover is placed from its scene, every
/// overlay step's order is settled, one group is hashed again a step, and the walk visits as many
/// items at 715 copies as at 7,143 (under the sanitizer, at 150 as at 1,500: kSmall, kLarge).
TEST(SceneSparse, OutsideTheRanksIntervalTheOrderIsSettled) {
  const Typeset ts(kTilingTex);
  const int counts[2] = {kSmall, large("OutsideTheRanksIntervalTheOrderIsSettled")};
  std::unique_ptr<Built> built[2];
  for (int c = 0; c < 2; ++c) {
    std::uint32_t moving = 0;
    built[c] = sparse(counts[c], ts, moving, Motion::RankWindow);
    ASSERT_TRUE(built[c]);
  }
  for (std::uint32_t steps : {1u, 8u}) {
    InOrder window[2];
    for (int c = 0; c < 2; ++c) {
      window[c] = in_order(*built[c], steps, kFrames);
      ASSERT_EQ(window[c].overlay.size(), std::size_t(kFrames));
      std::uint64_t inside = 0;
      for (std::int64_t f = 1; f < kFrames; ++f) {
        const std::size_t x = std::size_t(f);
        const bool outside = f < kWindow0 - 1 || f > kWindow0 + kWindowLength + 1;
        if (!outside) {
          inside += window[c].placed[x];
          continue;
        }
        EXPECT_EQ(window[c].placed[x], 0u) << counts[c] << " copies, frame " << f << " at " << steps << " steps";
        EXPECT_EQ(window[c].settled[x], window[c].overlay[x]) << counts[c] << " copies, frame " << f;
        EXPECT_EQ(window[c].hashed[x], window[c].overlay[x]) << counts[c] << " copies, frame " << f;
      }
      EXPECT_GT(inside, 0u) << counts[c] << " copies at " << steps << " steps: the rank moves inside its interval";
      std::printf("rank window %d at %u steps, worker state %zu bytes; per frame placed/visits/groups hashed:",
                  counts[c], steps, window[c].bytes);
      for (std::size_t f = 0; f < window[c].overlay.size(); ++f)
        std::printf(" %llu/%llu/%llu", static_cast<unsigned long long>(window[c].placed[f]),
                    static_cast<unsigned long long>(window[c].visits[f]),
                    static_cast<unsigned long long>(window[c].hashed[f]));
      std::printf("\n");
    }
    for (std::int64_t f = 1; f < kFrames; ++f)
      if (f < kWindow0 - 1 || f > kWindow0 + kWindowLength + 1)
        EXPECT_EQ(window[0].visits[std::size_t(f)], window[1].visits[std::size_t(f)]) << "frame " << f;
  }
}

/// Many movers at once: every copy's first glyph ranked over the run (715 movers, each under its
/// own equation). The walk's visits are its items and the movers, never a visit per draw: one run
/// split at each mover, so at most three visits a mover and a few more; a mover's place is a search
/// among its 13 constant siblings, and ordering the movers a sort of them (the comparisons are
/// counted and printed for the report).
TEST(SceneSparse, ManyMoversCostTheirOwnCount) {
  const Typeset ts(kTilingTex);
  std::uint32_t moving = 0;
  const auto b = sparse(715, ts, moving, Motion::Ranks);
  ASSERT_TRUE(b);
  for (std::uint32_t steps : {1u, 8u}) {
    const InOrder r = in_order(*b, steps, 6);
    ASSERT_EQ(r.overlay.size(), 6u);
    std::printf("715 movers at %u steps: per frame visits/comparisons/placed/groups hashed", steps);
    for (std::size_t f = 0; f < r.overlay.size(); ++f) {
      const std::uint64_t per_step = r.visits[f] / r.overlay[f];
      EXPECT_LE(per_step, 3u * 715 + 8) << "frame " << f << " at " << steps << " steps";
      // A search of 13 siblings is at most 4 comparisons; a sort of 715 at most about 715 * 10 * 2.
      EXPECT_LE(r.comparisons[f] / r.overlay[f], 715u * 4 + 715u * 20) << "frame " << f;
      // From frame 2 the order holds, and a rank's step rewrites no record: one group a step.
      if (f >= 2) EXPECT_EQ(r.hashed[f], r.overlay[f]) << "frame " << f << " at " << steps << " steps";
      std::printf(" | %llu %llu %llu %llu", static_cast<unsigned long long>(r.visits[f]),
                  static_cast<unsigned long long>(r.comparisons[f]), static_cast<unsigned long long>(r.placed[f]),
                  static_cast<unsigned long long>(r.hashed[f]));
    }
    std::printf("\n");
  }
}

/// Form A's worst case, counted: a root-level mover crossing the whole list once remakes, on that
/// frame, the groups from its old place to the end (here every group, from the list's front), and on
/// every other frame only the moving glyph's group.
TEST(SceneSparse, ARootMoverCrossingTheListRehashesOnceWhenItCrosses) {
  const Typeset ts(kTilingTex);
  std::uint32_t moving = 0;
  const auto b = sparse(715, ts, moving, Motion::RootRank);
  ASSERT_TRUE(b);
  const InOrder r = in_order(*b, 1, kFrames);
  ASSERT_EQ(r.overlay.size(), std::size_t(kFrames));
  const std::uint64_t groups = leaf_groups(leaf4_count(r.draws[0]));  // 2,048 records a group
  std::size_t crossings = 0;
  for (std::size_t f = 1; f < r.hashed.size(); ++f) {
    if (r.hashed[f] == groups) ++crossings;
    else EXPECT_EQ(r.hashed[f], 1u) << "frame " << f;
  }
  EXPECT_EQ(crossings, 1u);
}

/// The rank fixtures equal the oracle on every frame of every mode, with the self-check on (it
/// compares every description with the oracle's bytes, every overlay step's hash with one made from
/// scratch, and the walk's order with the sort-everything walk's at every step). Under the
/// sanitizer (corpus.h expect_same) the self-check walks every frame at 1 and 8 steps and all ten
/// modes run with it off, the threaded and memo-capped ones included: the sanitizer's value is in
/// those paths, and each mode still compares every frame with production's bytes. Release runs the
/// ten modes with the self-check on. The reduced corpus (corpus.h, reduced_corpus) runs them in
/// expect_same's turns: the self-check's walk at 1 step on two fixtures and at 8 on the other two,
/// the first mode on all four, and each of the other nine on one or two.
TEST(SceneSparse, TheRankFixturesEqualTheOracleInEveryMode) {
  const Typeset ts(kTilingTex);
  const std::pair<Motion, const char*> fixtures[] = {
      {Motion::Rank, "rank-150"}, {Motion::RankWindow, "rank-window-150"}, {Motion::Ranks, "ranks-150"},
      {Motion::RootRank, "root-rank-150"}};
  for (const auto& [m, name] : fixtures) {
    std::uint32_t moving = 0;
    const auto b = sparse(150, ts, moving, m);  // 2,100 draws: past one L2 group (2,048 records)
    ASSERT_TRUE(b);
    expect_same(name, *b);
  }
}

/// At 7,143 copies and 8 distinct shutter steps a frame holds 800,016 draws, past the FlatBuffers
/// verifier's default table limit; since cpp/ir set its own limit (ir/verifier.h), production
/// writes the frame, and N1's bytes equal its own: an ordinary comparison. Release only: the case
/// exists for the size, which is the limit's, and its paths are the other cases' at smaller sizes.
TEST(SceneSparse, AFrameOfEightHundredThousandDrawsIsAnOrdinaryComparison) {
  if (kSanitized) GTEST_SKIP() << "release only: the size is the case (the FlatBuffers table limit)";
  const Typeset ts(kTilingTex);
  std::uint32_t moving = 0;
  const auto b = sparse(7143, ts, moving);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  VerifyMode eight{"sparse-7143-s8", 8, VerifyMode::Order::InOrder};
  const auto r = verify(b->file, eight, 0, 2, d);
  ASSERT_TRUE(r) << messages(d);
  EXPECT_TRUE(clean(*r));
  EXPECT_EQ(r->frames, 2u) << summary(*r);
  EXPECT_EQ(r->refused_both, 0u) << summary(*r);
  // The public bridge reads production's own bytes of such a frame (past the FlatBuffers default
  // table limit) as the description N1 makes of it.
  auto e = eval::SceneEvaluator::create(*b->container, d);
  ASSERT_TRUE(e) << messages(d);
  const auto bytes = e->snapshot(1, 8, d);
  ASSERT_TRUE(bytes) << messages(d);
  ir::Diagnostics bridge_d;
  const auto bridged = describe_snapshot(*bytes, bridge_d);
  ASSERT_TRUE(bridged) << messages(bridge_d);
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  const auto described = w.describe(1, 8, d);
  ASSERT_TRUE(described) << messages(d);
  EXPECT_EQ(bridged->digest, described->digest);
}

/// D19's first property, by counts: on the camera pan and the SDK's zoom (`vpan`, `vzoom`) at 715
/// copies, at 1 and 8 shutter steps, after the first frame no step runs under the view group, no node
/// under it is owned, and no record is written; every kept stretch is certified by its bound, so no
/// node is tested alone. With D19 off (OpenOptions::carry_off, M3b's analysis) the same frames run
/// every transform step under the group: the fixture's fail-first. The bytes equal production's and
/// the oracle's with the self-check on (verify, in order).
/// One case per motion (VPan, VZoom): each its own package, setup and checks, so ctest's shards
/// can run the two apart (CMakeLists.txt).
class SceneSparseCamera : public ::testing::TestWithParam<Motion> {};

TEST_P(SceneSparseCamera, ACameraMoveLeavesTheNodesUnderTheViewGroupResident) {
  const Typeset ts(kTilingTex);
  const Motion motion = GetParam();
  std::uint32_t moving = 0;
  const auto b = sparse(715, ts, moving, motion);
  ASSERT_TRUE(b);
  for (const bool off : {false, true}) {
    struct Quiet {
      bool was = ir::self_check();
      Quiet() { ir::set_self_check(false); }
      ~Quiet() { ir::set_self_check(was); }
    } quiet;
    ir::Diagnostics d;
    OpenOptions options;
    options.carry_off = off;
    const auto o = OpenedScene::open(b->file, d, options);
    ASSERT_TRUE(o) << messages(d);
    const OpenCounts& c = o->counts();
    EXPECT_EQ(c.carry, off ? OpenCounts::Carry::Switched : OpenCounts::Carry::On) << c.carry_why;
    EXPECT_TRUE(c.camera_moves);
    EXPECT_GT(c.under_group, 10000u);
    EXPECT_EQ(c.read_nodes, 0u);
    if (!off) {
      EXPECT_EQ(c.owned_under_group, 0u);
      EXPECT_EQ(c.inexact_nodes, c.under_group);
    } else {
      EXPECT_EQ(c.owned_under_group, c.under_group);
    }
    for (std::uint32_t steps : {1u, 8u}) {
      Worker w(o);
      ir::Diagnostics x;
      ASSERT_TRUE(w.describe(0, steps, x)) << messages(x);
      const WorkerCounts first = w.counts();
      for (std::int64_t f = 1; f < kFrames; ++f) ASSERT_TRUE(w.describe(f, steps, x)) << messages(x);
      const WorkerCounts now = w.counts();
      const std::uint64_t under = now.steps_by_class[0] + now.steps_by_class[1] - first.steps_by_class[0] -
                                  first.steps_by_class[1];
      const std::string at = std::string(motion == Motion::VPan ? "vpan" : "vzoom") + (off ? " off" : "") +
                             " at " + std::to_string(steps) + " steps";
      if (off) {
        EXPECT_GE(under, std::uint64_t(kFrames - 1) * c.under_group) << at;
        continue;
      }
      EXPECT_EQ(under, 0u) << at;
      EXPECT_EQ(now.records_made - first.records_made, 0u) << at;
      EXPECT_GT(now.stretches_certified - first.stretches_certified, 0u) << at;
      EXPECT_EQ(now.stretches_tested, 0u) << at;
      EXPECT_EQ(now.node_bound_tests + now.exact_tests + now.exact_written, 0u) << at;
      std::printf("%s: %llu steps a frame after the first, worker state %zu bytes\n", at.c_str(),
                  static_cast<unsigned long long>((now.steps_run - first.steps_run) / std::uint64_t(kFrames - 1)),
                  w.state_bytes());
    }
  }
  for (std::uint32_t steps : {1u, 8u}) {
    ir::Diagnostics d;
    VerifyMode m{"camera-715", steps, VerifyMode::Order::InOrder};
    const auto r = verify(b->file, m, 0, kFrames, d);
    ASSERT_TRUE(r) << messages(d);
    EXPECT_TRUE(clean(*r));
  }
}

INSTANTIATE_TEST_SUITE_P(Motions, SceneSparseCamera, ::testing::Values(Motion::VPan, Motion::VZoom),
                         [](const ::testing::TestParamInfo<Motion>& m) {
                           return std::string(m.param == Motion::VPan ? "VPan" : "VZoom");
                         });

TEST(SceneSparse, DISABLED_WriteSparsePackages) {
  const char* dir = std::getenv("PLD_SPARSE_WRITE");
  ASSERT_TRUE(dir) << "PLD_SPARSE_WRITE names the directory the packages are written to";
  const Typeset ts(kTilingTex);
  const std::pair<Motion, const char*> motions[] = {
      {Motion::Glyph, "sparse"}, {Motion::Pan, "pan"},   {Motion::Zoom, "zoom"},
      {Motion::Rank, "rank"},    {Motion::RankWindow, "rank_window"}, {Motion::Ranks, "ranks"},
      {Motion::RootRank, "root_rank"}, {Motion::VPan, "vpan"}, {Motion::VZoom, "vzoom"},
      {Motion::VZoomCross, "vzoom_cross"}, {Motion::VZoomDeep, "vzoom_deep"}};
  for (const auto& [motion, name] : motions) {
    for (int count : {715, 7143}) {
      std::uint32_t moving = 0;
      const auto b = sparse(count, ts, moving, motion);
      ASSERT_TRUE(b);
      const std::string path = std::string(dir) + "/glyph_tiling_" + name + "_" + std::to_string(count) + ".pldn";
      std::FILE* f = std::fopen(path.c_str(), "wb");
      ASSERT_TRUE(f) << path;
      ASSERT_EQ(std::fwrite(b->file.data(), 1, b->file.size(), f), b->file.size());
      std::fclose(f);
      std::printf("%s: %zu bytes, the moving glyph node %u\n", path.c_str(), b->file.size(), moving);
    }
  }
}

}  // namespace
}  // namespace palladion::scene::test
