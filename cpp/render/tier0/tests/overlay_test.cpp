// A FrameSnapshot's overlay section to Tier 0's display lists (overlay.h): placement, colour,
// strokes, resources, one list per step given, and refusals.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/overlay.h"
#include "scene.h"
#include "snapshot_scene.h"

using namespace tier0_test;

namespace {

OverlayLists lists_of(const SnapshotScene& s, int w, int h, std::vector<uint8_t>* keep = nullptr) {
  std::vector<uint8_t> buf = s.pack();
  OverlayLists out;
  overlay_lists(*flatbuffers::GetRoot<S::FrameSnapshot>(buf.data()), w, h,
                [&](const S::Hash256& hh) { return s.resource(hh); }, kFlattenTolerance, out);
  if (keep) *keep = std::move(buf);
  return out;
}

Overlay resolved(const DisplayList& list, int wide_w = 16) { return render(list, Mode::Hybrid64, wide_w, 4); }

const float* px(const Overlay& o, int x, int y) { return &o.rgba[4 * (size_t(y) * size_t(o.width) + size_t(x))]; }

}  // namespace

TEST(Overlay, FrameUnitsMapToPixelsFromTheCentreWithYUp) {
  SnapshotScene s(16, 9);  // 320 x 180: 20 px per unit
  s.step().draws.push_back(
      inline_draw(Outline().move(-4, -2).line(4, -2).line(4, 1).line(-4, 1).close(), {1, 0.5f, 0, 1}, 0.5f, 7));
  ASSERT_TRUE(palladion::ir::validate_snapshot(s.pack(), 1).items().empty());
  OverlayLists l = lists_of(s, 320, 180);
  ASSERT_EQ(l.steps.size(), 1u);
  Overlay o = resolved(l.steps[0]);
  // x in [-4, 4] -> [80, 240); y in [-2, 1] -> rows [70, 130) (row 0 at the top)
  const float* in = px(o, 80, 70);
  EXPECT_FLOAT_EQ(in[3], 0.5f);  // straight alpha 1 at opacity 0.5
  EXPECT_FLOAT_EQ(in[0], 0.5f);  // premultiplied
  EXPECT_FLOAT_EQ(in[1], 0.25f);
  EXPECT_FLOAT_EQ(in[2], 0.f);
  EXPECT_FLOAT_EQ(px(o, 239, 129)[3], 0.5f);
  for (auto [x, y] : {std::pair{79, 100}, {240, 100}, {100, 69}, {100, 130}}) EXPECT_EQ(px(o, x, y)[3], 0.f) << x << "," << y;
  EXPECT_EQ(o.entity[size_t(100) * 320 + 100], 7u);
}

TEST(Overlay, AStrokeIsTheNonZeroFillOfItsOutline) {
  // The width is in frame units after the draw's transform: a transform that scales by 3 does not
  // widen the line. A horizontal line at y = 0 of width 0.5 covers rows 85..94 at 20 px per unit.
  // A stroked draw holds NonZero: the schema owner's ruling (ledger ec99576), which K1's validator
  // is to enforce (pending there); Tier 0 ignores fill_rule on a stroke either way.
  SnapshotScene line(16, 9);
  auto d = inline_draw(Outline().move(-1, 0).line(1, 0).line(-0.5f, 0), {1, 1, 1, 1}, 1, 2);  // doubles back
  d->transform = affine2f(3, 0, 0, 3, 0, 0);
  d->stroke = std::make_unique<S::StrokeT>();
  d->stroke->width = 0.5f;
  d->fill_rule = S::FillRule::NonZero;
  line.step().draws.push_back(std::move(d));
  ASSERT_TRUE(palladion::ir::validate_snapshot(line.pack(), 1).items().empty());
  OverlayLists a = lists_of(line, 320, 180);
  ASSERT_EQ(a.steps[0].draws.size(), 1u);
  EXPECT_EQ(a.steps[0].draws[0].rule, FillRule::NonZero);
  Overlay o = resolved(a.steps[0]);
  for (int y = 80; y < 100; ++y) EXPECT_EQ(px(o, 160, y)[3], y >= 85 && y < 95 ? 1.f : 0.f) << y;
  // the doubled-back stretch is covered once, not cancelled
  EXPECT_EQ(px(o, 150, 90)[3], 1.f);
  // x in [-3, 3] units -> [100, 220) px: nothing past the butt cap or the turn's bevel
  EXPECT_EQ(px(o, 219, 90)[3], 1.f);
  EXPECT_EQ(px(o, 98, 90)[3], 0.f);
  EXPECT_EQ(px(o, 222, 90)[3], 0.f);
}

/// One white stroke of `o`, `width` frame units wide, in the join, cap and limit given, at 20 px
/// per unit, resolved.
static Overlay stroked(const Outline& o, float width, S::LineJoin join, S::LineCap cap, float miter_limit = 4) {
  SnapshotScene s(16, 9);
  auto d = inline_draw(o, {1, 1, 1, 1}, 1, 1);
  d->stroke = std::make_unique<S::StrokeT>();
  d->stroke->width = width;
  d->stroke->join = join;
  d->stroke->cap = cap;
  d->stroke->miter_limit = miter_limit;
  s.step().draws.push_back(std::move(d));
  EXPECT_TRUE(palladion::ir::validate_snapshot(s.pack(), 1).items().empty());
  OverlayLists l = lists_of(s, 320, 180);
  return resolved(l.steps.at(0));
}

TEST(Overlay, AStrokesJoinAndCapComeFromTheSnapshot) {
  // An L, 1 unit wide: (-3, 0) to (1, 0) to (1, 3). Pixel (x, y) covers x in [x/20 - 8, +0.05)
  // units and y in (4.5 - (y+1)/20, 4.5 - y/20].
  const Outline ell = Outline().move(-3, 0).line(1, 0).line(1, 3);
  using J = S::LineJoin;
  using C = S::LineCap;
  const Overlay miter = stroked(ell, 1, J::Miter, C::Butt), round = stroked(ell, 1, J::Round, C::Round),
                bevel = stroked(ell, 1, J::Bevel, C::Square);
  auto alpha = [](const Overlay& o, int x, int y) { return px(o, x, y)[3]; };
  // The outer corner at (1, 0): the miter's square [1, 1.5] x [-0.5, 0]; the round join's
  // quarter disc of radius 0.5; the bevel's triangle under x - y = 1.5.
  EXPECT_EQ(alpha(miter, 185, 95), 1.f);  // x 1.25..1.3, y -0.3..-0.25: within 0.43 of the vertex
  EXPECT_EQ(alpha(round, 185, 95), 1.f);
  EXPECT_EQ(alpha(bevel, 182, 91), 1.f);  // x 1.1..1.15, y -0.1..-0.05: short of the bevel
  EXPECT_EQ(alpha(bevel, 186, 96), 0.f);  // x 1.3..1.35, y -0.35..-0.3: past it
  EXPECT_EQ(alpha(miter, 189, 99), 1.f);  // x 1.45..1.5, y -0.5..-0.45: the miter's corner
  EXPECT_EQ(alpha(round, 189, 99), 0.f);
  // The open end at (-3, 0): a butt cap stops there; round and square caps reach 0.5 past it,
  // the square one into its corners.
  EXPECT_EQ(alpha(miter, 94, 90), 0.f);  // x -3.3..-3.25, y -0.05..0
  EXPECT_EQ(alpha(round, 94, 90), 1.f);
  EXPECT_EQ(alpha(bevel, 94, 90), 1.f);
  EXPECT_EQ(alpha(round, 90, 80), 0.f);  // x -3.5..-3.45, y 0.45..0.5
  EXPECT_EQ(alpha(bevel, 90, 80), 1.f);
}

TEST(Overlay, ATwentyDegreeCornerIsMitredAtLimitTenAndBevelledAtFour) {
  // Arms 3 units long meeting at (2, 0) at 20 degrees, 0.2 units wide: the miter is
  // 1 / sin(10 deg) = 5.76 widths long, within 10 and past 4. Mitred, the tip reaches
  // x = 2 + 0.1 / sin(10 deg) = 2.58; bevelled, the stroke stops by x = 2.02.
  const float c = std::cos(10 * std::numbers::pi_v<float> / 180), s = std::sin(10 * std::numbers::pi_v<float> / 180);
  const Outline corner = Outline().move(2 - 3 * c, 3 * s).line(2, 0).line(2 - 3 * c, -3 * s);
  const Overlay ten = stroked(corner, 0.2f, S::LineJoin::Miter, S::LineCap::Butt, 10),
                four = stroked(corner, 0.2f, S::LineJoin::Miter, S::LineCap::Butt, 4);
  for (int y : {89, 90}) {  // y in [-0.05, 0.05]
    EXPECT_EQ(px(ten, 195, y)[3], 1.f) << y;  // x 1.75..1.8: the arms overlap
    EXPECT_EQ(px(four, 195, y)[3], 1.f) << y;
    EXPECT_GT(px(ten, 204, y)[3], 0.99f) << y;  // x 2.2..2.25: the tip is 0.115 wide there
    EXPECT_EQ(px(four, 204, y)[3], 0.f) << y;
  }
  EXPECT_EQ(px(ten, 212, 90)[3], 0.f);  // x 2.6..2.65: past the tip
}

TEST(Overlay, AStrokeWhoseEndsCoincideInFrameUnitsIsJoinedAtEveryOutputSize) {
  // C1 K5.c: Manim's camera closes a subpath whose ends are one by consider_points_equals_2d on
  // the points in the scene; Tier 0 decides the same in frame units (curve::stroke_draw), so the
  // corner is joined, not capped, whatever the output size. Squares of side 2, 0.4 units wide,
  // butt caps and miter joins.
  auto open = [](float gap) { return Outline().move(-1, -1).line(1, -1).line(1, 1).line(-1, 1).line(-1, -1 + gap); };
  auto small = [](float gap) {
    return Outline().move(-1e-5f, -1e-5f).line(1e-5f, -1e-5f).line(1e-5f, 1e-5f).line(-1e-5f, 1e-5f).line(-1e-5f,
                                                                                                    -1e-5f + gap);
  };
  for (auto [w, h] : {std::pair{320, 180}, {3840, 2160}}) {
    SnapshotScene s(16, 9);
    S::OverlayStepT& step = s.step();
    auto add = [&](std::unique_ptr<S::Draw2DT> d, float scale = 1) {
      d->transform = affine2f(scale, 0, 0, scale, 0, 0);
      d->stroke = std::make_unique<S::StrokeT>();
      d->stroke->width = 0.4f;
      d->stroke->cap = S::LineCap::Butt;
      step.draws.push_back(std::move(d));
    };
    add(inline_draw(Outline().move(-1, -1).line(1, -1).line(1, 1).line(-1, 1).close(), {1, 1, 1, 1}, 1, 1));
    add(inline_draw(open(5e-6f), {1, 1, 1, 1}, 1, 1));  // within 1e-6 + 1e-5 at |y| = 1
    add(inline_draw(open(2e-5f), {1, 1, 1, 1}, 1, 1));  // outside
    add(s.resource_draw(7, open(5e-6f), {1, 1, 1, 1}, 1));
    add(inline_draw(small(5e-11f), {1, 1, 1, 1}, 1, 1), 1e5f);  // 5e-6 in frame units: joined
    add(inline_draw(small(2e-10f), {1, 1, 1, 1}, 1, 1), 1e5f);  // 2e-5 in frame units, though
                                                                 // 2e-10 where it lies: capped
    OverlayLists l = lists_of(s, w, h);
    const std::vector<Draw>& d = l.steps.at(0).draws;
    ASSERT_EQ(d.size(), 6u);
    auto same = [&](int i, int j) {
      return d[i].path->verbs() == d[j].path->verbs() && d[i].path->points() == d[j].path->points();
    };
    auto contours = [&](int i) {
      return std::count(d[i].path->verbs().begin(), d[i].path->verbs().end(), palladion::curve::Verb::Move);
    };
    EXPECT_EQ(contours(0), 2) << w;  // a closed outline: its outer and inner sides
    EXPECT_TRUE(same(1, 0)) << w;
    EXPECT_TRUE(same(3, 0)) << w;
    EXPECT_EQ(contours(2), 1) << w;  // open: one contour round both caps
    EXPECT_EQ(contours(4), 2) << w;
    EXPECT_EQ(contours(5), 1) << w;
  }
  // Resolved at 20 px per unit: the seam corner's outer square, x and y in [-1.2, -1], is the
  // miter's when joined and empty when capped. Pixel (138, 112) covers x in [-1.1, -1.05] and y in
  // [-1.15, -1.1].
  for (float gap : {5e-6f, 2e-5f}) {
    const Overlay o = stroked(open(gap), 0.4f, S::LineJoin::Miter, S::LineCap::Butt);
    EXPECT_EQ(px(o, 138, 112)[3], gap < 1e-5f ? 1.f : 0.f) << gap;
    EXPECT_EQ(px(o, 138, 100)[3], 1.f) << gap;  // the left side, x in [-1.1, -1.05], y near -0.5
  }
}

TEST(Overlay, EveryStepGivenIsOneListAndResourcesAreRead) {
  SnapshotScene one(16, 9);
  populate(one, one.step(), 0);
  ASSERT_TRUE(palladion::ir::validate_snapshot(one.pack(), 3).items().empty());  // one step stands for all
  OverlayLists l1 = lists_of(one, 320, 180);
  ASSERT_EQ(l1.steps.size(), 1u);
  ASSERT_EQ(l1.steps[0].draws.size(), 4u);
  EXPECT_EQ(l1.steps[0].draws[1].rule, FillRule::EvenOdd);
  EXPECT_EQ(l1.steps[0].draws[2].rule, FillRule::NonZero);  // the stroke

  SnapshotScene three(16, 9);
  for (float t : {0.f, 1.f, 2.f}) populate(three, three.step(), t);
  ASSERT_TRUE(palladion::ir::validate_snapshot(three.pack(), 3).items().empty());
  OverlayLists l3 = lists_of(three, 320, 180);
  ASSERT_EQ(l3.steps.size(), 3u);
  // Step 0 of the three is the single step's frame.
  Overlay a = resolved(l1.steps[0]), b = resolved(l3.steps[0]), c = resolved(l3.steps[2]);
  EXPECT_EQ(a.rgba, b.rgba);
  EXPECT_NE(b.rgba, c.rgba);
}

TEST(Overlay, RefusesWhatTier0CannotDrawNamingTheDraw) {
  auto refused = [](SnapshotScene& s, const std::string& what) {
    try {
      lists_of(s, 320, 180);
      ADD_FAILURE() << "accepted; expected " << what;
    } catch (const std::invalid_argument& e) {
      EXPECT_NE(std::string(e.what()).find(what), std::string::npos) << e.what();
    }
  };
  {
    SnapshotScene s(16, 9);
    s.step().draws.push_back(inline_draw(Outline().move(0, 0).line(1, 0).line(0, 1).close(), {1, 1, 1, 1.5f}, 1, 1));
    refused(s, "overlay.steps[0].draws[0]: has a colour or opacity outside [0, 1]");
  }
  {
    SnapshotScene s(16, 9);
    auto& st = s.step();
    st.draws.push_back(inline_draw(Outline().move(0, 0).line(1, 0).line(0, 1).close(), {1, 1, 1, 1}, 1, 1));
    st.draws.push_back(inline_draw(Outline().line(1, 0), {1, 1, 1, 1}, 1, 2));
    refused(s, "overlay.steps[0].draws[1]:");
  }
  {
    SnapshotScene s(16, 9);
    auto d = inline_draw(Outline().move(0, 0).line(1, 0), {1, 1, 1, 1}, 1, 1);
    d->stroke = std::make_unique<S::StrokeT>();
    d->stroke->width = -1;
    s.step().draws.push_back(std::move(d));
    refused(s, "overlay.steps[0].draws[0]: stroke:");
  }
  {
    SnapshotScene s(16, 9);
    auto d = inline_draw(Outline().move(0, 0).line(1, 0).line(0, 1).close(), {1, 1, 1, 1}, 1, 1);
    d->paint.Reset();
    s.step().draws.push_back(std::move(d));
    refused(s, "has no solid paint");
  }
  // C2's gradients and blend modes: this renderer draws neither, and never draws them as something else.
  {
    SnapshotScene s(16, 9);
    auto d = inline_draw(Outline().move(0, 0).line(1, 0).line(0, 1).close(), {1, 1, 1, 1}, 1, 1);
    d->paint.Set(S::LinearPaintT{});
    s.step().draws.push_back(std::move(d));
    refused(s, "overlay.steps[0].draws[0]: is painted by a gradient");
  }
  {
    SnapshotScene s(16, 9);
    auto d = inline_draw(Outline().move(0, 0).line(1, 0).line(0, 1).close(), {1, 1, 1, 1}, 1, 1);
    d->blend = S::BlendMode::Plus;
    s.step().draws.push_back(std::move(d));
    refused(s, "overlay.steps[0].draws[0]: blends by Plus");
  }
  {
    SnapshotScene s(16, 9);
    s.step().base = std::make_unique<S::Vec3f>(0.5f, 0.5f, 0.5f);
    refused(s, "overlay.steps[0]: lies on a base");
  }
  {
    SnapshotScene s(16, 9);
    s.step();
    s.f.world = std::make_unique<S::WorldSectionT>();
    s.f.world->layers.push_back(std::make_unique<S::SeenLayerT>());
    refused(s, "world: holds layers in the world, which only the frame loop draws");
  }
}
