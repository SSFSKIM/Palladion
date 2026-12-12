// The sparse fixture (the plan's D9, for D6 and D17): glyph tiling with one glyph moving through
// the run and nothing else varying. A frame writes the moving glyph's records and no other; the
// description is the oracle's bytes at 1 and 8 shutter steps. A worker's bytes at 715 and 7,143
// copies are reported (the same bytes at both sizes is D6's property, which waits on the plan's
// entry 15: until then a worker copies the whole scene per shutter step). The packages for
// `pld-scene` are written by DISABLED_WriteSparsePackages, with a pan and a zoom of the whole tiling
// beside them.
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "corpus.h"
#include "glyph_tiling.h"
#include "palladion/scene/bridge.h"

namespace palladion::scene::test {
namespace {

constexpr std::int64_t kFrames = 24;

/// What moves over the run: the first glyph of the first copy (the sparse fixture); a group holding
/// every copy, translated (a pan); or that group marked as the view group, scaled (a zoom). The
/// last two are measurements of what byte parity with the snapshot costs (every record carries its
/// world, so a moving ancestor rewrites every record under it), not D9 fixtures. `Rank`: the sparse
/// fixture with that glyph's ZIndex animated too, a measurement of the dynamic paint walk (the
/// review's finding 7: a worker keeps one piece per visible resident draw per step).
enum class Motion { Glyph, Pan, Zoom, Rank };

/// `count` copies of the tiling's equation in glyph form, `motion` moving over every frame; the
/// first copy's first glyph in `moving`.
std::unique_ptr<Built> sparse(int count, const Typeset& ts, std::uint32_t& moving, Motion motion = Motion::Glyph) {
  Package s;
  const std::uint32_t all = motion == Motion::Glyph || motion == Motion::Rank ? 0 : s.group();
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
  if (motion == Motion::Glyph || motion == Motion::Rank) {
    s.tween(moving, P::Translation, run, constant({0, 0, 0}), constant({0.4, 0.25, 0}));
    if (motion == Motion::Rank) s.tween(moving, P::ZIndex, run, constant({0}), constant({1}));
  } else if (motion == Motion::Pan) {
    s.tween(all, P::Translation, run, constant({0, 0, 0}), constant({0.4, 0.25, 0}));
  } else {
    s.pkg->composition->view_group = all;
    s.tween(all, P::Scale, run, constant({1, 1, 1}), constant({1.5, 1.5, 1}));
  }
  ir::Diagnostics d;
  auto b = build_typeset(s, eqs, ts, d);
  EXPECT_TRUE(b) << messages(d);
  return b;
}

TEST(SceneSparse, AFrameWritesTheMovingGlyphsRecordsAndNoOther) {
  const Typeset ts(kTilingTex);
  std::uint32_t moving = 0;
  const auto b = sparse(715, ts, moving);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  EXPECT_EQ(o->counts().varying_nodes, 1u);
  EXPECT_GT(o->counts().resident_nodes, 10000u);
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
      frames_with_draws += desc->overlay[0]->draws.size() > 10000;
    }
    EXPECT_EQ(frames_with_draws, std::uint64_t(kFrames));
    RecordProperty("worker_state_bytes_715_s" + std::to_string(steps), std::to_string(w.state_bytes()));
    std::printf("sparse 715 at %u steps: records made %llu over %lld frames; worker state %zu bytes\n", steps,
                static_cast<unsigned long long>(made), static_cast<long long>(kFrames), w.state_bytes());
    VerifyMode m{"sparse-715", steps, VerifyMode::Order::InOrder};
    const auto r = verify(b->file, m, 0, kFrames, d);
    ASSERT_TRUE(r) << messages(d);
    EXPECT_TRUE(r->ok()) << summary(*r);
  }
}

/// At 7,143 copies and 8 distinct shutter steps a frame holds 800,016 draws, past the FlatBuffers
/// verifier's default table limit; since cpp/ir set its own limit (ir/verifier.h), production
/// writes the frame, and N1's bytes equal its own: an ordinary comparison.
TEST(SceneSparse, AFrameOfEightHundredThousandDrawsIsAnOrdinaryComparison) {
  const Typeset ts(kTilingTex);
  std::uint32_t moving = 0;
  const auto b = sparse(7143, ts, moving);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  VerifyMode eight{"sparse-7143-s8", 8, VerifyMode::Order::InOrder};
  const auto r = verify(b->file, eight, 0, 2, d);
  ASSERT_TRUE(r) << messages(d);
  EXPECT_TRUE(r->ok()) << summary(*r);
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

TEST(SceneSparse, DISABLED_WriteSparsePackages) {
  const char* dir = std::getenv("PLD_SPARSE_WRITE");
  ASSERT_TRUE(dir) << "PLD_SPARSE_WRITE names the directory the packages are written to";
  const Typeset ts(kTilingTex);
  const std::pair<Motion, const char*> motions[] = {
      {Motion::Glyph, "sparse"}, {Motion::Pan, "pan"}, {Motion::Zoom, "zoom"}, {Motion::Rank, "rank"}};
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
