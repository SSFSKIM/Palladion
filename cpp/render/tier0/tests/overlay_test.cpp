// A FrameSnapshot's overlay section to Tier 0's display lists (overlay.h): placement, colour,
// strokes, resources, one list per step given, and refusals.
#include <gtest/gtest.h>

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

TEST(Overlay, AStrokeIsTheNonZeroFillOfItsOutlineWhateverItsFillRule) {
  // The width is in frame units after the draw's transform: a transform that scales by 3 does not
  // widen the line. A horizontal line at y = 0 of width 0.5 covers rows 85..94 at 20 px per unit.
  auto line = [](S::FillRule rule) {
    SnapshotScene s(16, 9);
    auto d = inline_draw(Outline().move(-1, 0).line(1, 0).line(-0.5f, 0), {1, 1, 1, 1}, 1, 2);  // doubles back
    d->transform = affine2f(3, 0, 0, 3, 0, 0);
    d->stroke = std::make_unique<S::StrokeT>();
    d->stroke->width = 0.5f;
    d->fill_rule = rule;
    s.step().draws.push_back(std::move(d));
    return s;
  };
  SnapshotScene nz = line(S::FillRule::NonZero), eo = line(S::FillRule::EvenOdd);
  ASSERT_TRUE(palladion::ir::validate_snapshot(eo.pack(), 1).items().empty());
  OverlayLists a = lists_of(nz, 320, 180), b = lists_of(eo, 320, 180);
  ThreadPool pool(2);
  StripBuilder builder(pool);
  StripBuffer sa, sb;
  builder.build(a.steps[0], {}, sa);
  builder.build(b.steps[0], {}, sb);
  EXPECT_TRUE(sa.same_content(sb));
  Overlay o = resolved(a.steps[0]);
  for (int y = 80; y < 100; ++y) EXPECT_EQ(px(o, 160, y)[3], y >= 85 && y < 95 ? 1.f : 0.f) << y;
  // the doubled-back stretch is covered once, not cancelled
  EXPECT_EQ(px(o, 150, 90)[3], 1.f);
  // x in [-3, 3] units -> [100, 220) px: nothing past the butt cap or the turn's bevel
  EXPECT_EQ(px(o, 219, 90)[3], 1.f);
  EXPECT_EQ(px(o, 98, 90)[3], 0.f);
  EXPECT_EQ(px(o, 222, 90)[3], 0.f);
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
}
