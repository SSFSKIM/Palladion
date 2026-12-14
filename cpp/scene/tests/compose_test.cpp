// The composing functions of a draw in view (compose.h; D18, the composite's 4.3).
#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include <flatbuffers/flatbuffers.h>

#include "compare.h"
#include "palladion/ir/schema.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/compose.h"

namespace palladion::scene {
namespace {

Draw2 in_view(bool stroke) {
  Draw2 d;
  d.place = Place::InView;
  d.placement = {2, 0.5, -0.25, 3, 10, -4};
  if (stroke) {
    d.stroke = Stroke{0, schema::LineJoin::Miter, schema::LineCap::Butt, 4};
    d.width_in_view = 0.125;
  }
  d.color = {1, 1, 1, 1};
  d.opacity = 1;
  return d;
}

const OverlayHeader kHeader{{1.5, 0.25, -0.5, 1.25, 7, -3}, 0.4};

TEST(SceneCompose, TheComposedAffineIsTheHeaderTimesThePlacement) {
  const Affine2d h = kHeader.transform, p = in_view(false).placement;
  const Affine2d m = composed_affine(h, p);
  // x' = a x + c y + tx, y' = b x + d y + ty, applied to the placement's image of a point.
  for (const auto& [x, y] : {std::pair{0.0, 0.0}, {1.0, 0.0}, {0.0, 1.0}, {-3.5, 2.25}}) {
    const double px = p[0] * x + p[2] * y + p[4], py = p[1] * x + p[3] * y + p[5];
    const double wx = h[0] * px + h[2] * py + h[4], wy = h[1] * px + h[3] * py + h[5];
    EXPECT_NEAR(m[0] * x + m[2] * y + m[4], wx, 1e-12);
    EXPECT_NEAR(m[1] * x + m[3] * y + m[5], wy, 1e-12);
  }
  // Narrowed once.
  const Affine2 t = composed_transform(in_view(false), kHeader);
  for (std::size_t k = 0; k < 6; ++k) EXPECT_EQ(t[k], static_cast<float>(m[k]));
  // A draw not in view keeps its transform; the header is not read.
  Draw2 direct;
  direct.transform = {1, 2, 3, 4, 5, 6};
  EXPECT_EQ(composed_transform(direct, kHeader), direct.transform);
}

TEST(SceneCompose, AStrokesWidthAndPresenceAreTheComposedWidths) {
  const Draw2 s = in_view(true);
  EXPECT_EQ(composed_width_d(s, kHeader), 0.4 * 0.125);
  EXPECT_EQ(composed_width(s, kHeader), static_cast<float>(0.4 * 0.125));
  EXPECT_TRUE(composed_shows(s, kHeader));
  // The group's stroke scale at 0 hides it, after composing; so does a NaN, an infinity times 0,
  // and a negative or a float32-underflowing width (trunk's stroke_shows on the composed width).
  OverlayHeader zero = kHeader;
  zero.stroke_scale = 0;
  EXPECT_FALSE(composed_shows(s, zero));
  Draw2 nan = s;
  nan.width_in_view = std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(composed_shows(nan, kHeader));
  Draw2 inf = s;
  inf.width_in_view = std::numeric_limits<double>::infinity();
  EXPECT_TRUE(composed_shows(inf, kHeader));
  EXPECT_FALSE(composed_shows(inf, zero));
  Draw2 tiny = s;
  tiny.width_in_view = 1e-46;
  EXPECT_FALSE(composed_shows(tiny, kHeader));
  OverlayHeader flipped = kHeader;
  flipped.stroke_scale = -1;
  EXPECT_FALSE(composed_shows(s, flipped));
  // A fill always shows; composed_draw drops only a stroke that does not show.
  EXPECT_TRUE(composed_shows(in_view(false), zero));
  EXPECT_FALSE(composed_draw(s, zero));
  const std::optional<Draw2> c = composed_draw(s, kHeader);
  ASSERT_TRUE(c);
  EXPECT_EQ(c->place, Place::Own);
  EXPECT_EQ(c->transform, composed_transform(s, kHeader));
  EXPECT_EQ(c->scene_map, scene_units_map(s));
  EXPECT_EQ(c->stroke->width, composed_width(s, kHeader));
  EXPECT_EQ(c->placement, Affine2d{});
  EXPECT_EQ(c->width_in_view, 0);
}

TEST(SceneCompose, TheSceneUnitMapIsThePlacementAndNeverTheHeader) {
  const Draw2 v = in_view(false);
  const Affine2 m = scene_units_map(v);
  for (std::size_t k = 0; k < 6; ++k) EXPECT_EQ(m[k], static_cast<float>(v.placement[k]));
  Draw2 own;
  own.place = Place::Own;
  own.transform = {1, 0, 0, 1, 5, 5};
  own.scene_map = Affine2{2, 0, 0, 2, 1, 1};
  EXPECT_EQ(scene_units_map(own), *own.scene_map);
  Draw2 direct;
  direct.transform = {3, 0, 0, 3, 0, 0};
  EXPECT_EQ(scene_units_map(direct), direct.transform);
}

TEST(SceneCompose, TheAnchorFormIsTheComposedProductAboutTheAnchor) {
  const Affine2d m = composed_affine(kHeader.transform, in_view(false).placement);
  const Vec2 a{3.5f, -1.25f};
  const Anchored f = anchored(m, a);
  for (std::size_t k = 0; k < 4; ++k) EXPECT_EQ(f.linear[k], static_cast<float>(m[k]));
  EXPECT_EQ(f.b[0], m[0] * double(a[0]) + m[2] * double(a[1]) + m[4]);
  EXPECT_EQ(f.b[1], m[1] * double(a[0]) + m[3] * double(a[1]) + m[5]);
}

/// The comparison after composing repacks the view and 3D sections, and a step, to compare them:
/// with defaults forced, so a signed zero outside the composed fields still differs (review #6).
TEST(SceneCompose, TheComparisonKeepsASignedZeroOutsideTheComposedFields) {
  DescriptionBuilder b;
  View v;
  v.frame_size = {16, 9};
  CameraStep c;
  c.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  v.steps.push_back(c);
  b.view(v);
  Draw2 d = in_view(false);
  d.geometry = GeometryRef::generated(make_path32({0, 1, 1, 4}, {{0, 0}, {1, 0}, {1, 1}, {0, 0}}));
  b.overlay_step({d}, kHeader);
  const auto desc = b.finish();
  const std::vector<std::uint8_t> mine = to_snapshot(*desc);
  const std::uint32_t depth[] = {1};
  ASSERT_TRUE(detail::compare_with_production(*desc, mine, 1, depth).difference.empty());
  std::unique_ptr<schema::FrameSnapshotT> t(flatbuffers::GetRoot<schema::FrameSnapshot>(mine.data())->UnPack());
  ASSERT_TRUE(t->view);
  t->view->exposure_ev100 = -0.0f;  // +0.0 in the description
  flatbuffers::FlatBufferBuilder fb;
  fb.ForceDefaults(true);
  fb.Finish(schema::FrameSnapshot::Pack(fb, t.get()));
  const std::vector<std::uint8_t> want(fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize());
  EXPECT_FALSE(detail::compare_with_production(*desc, want, 1, depth).difference.empty());
}

/// Composed steps that production's encoding stores once: two identical paths that swap paint
/// order within the shutter under a camera that moves by less than a float32 step differ only by
/// their entities, which the canonical encoding leaves out (production's same_draw), so the
/// snapshot holds one step (review #4).
TEST(SceneCompose, StepsThatDifferOnlyByEntitiesAreStoredOnce) {
  DescriptionBuilder b;
  View v;
  v.frame_size = {16, 9};
  CameraStep c;
  c.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  v.steps.push_back(c);
  b.view(v);
  Draw2 x = in_view(false);
  x.geometry = GeometryRef::generated(make_path32({0, 1, 1, 4}, {{0, 0}, {1, 0}, {1, 1}, {0, 0}}));
  Draw2 y = x;
  x.entity = 1;
  y.entity = 2;
  OverlayHeader moved = kHeader;
  moved.transform[4] += 1e-13;  // well under a float32 step of the composed translation
  b.overlay_step({x, y}, kHeader);
  b.overlay_step({y, x}, moved);
  const auto desc = b.finish();
  const std::vector<std::uint8_t> bytes = to_snapshot(*desc);
  const auto* snap = flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data());
  ASSERT_TRUE(snap->overlay() && snap->overlay()->steps());
  EXPECT_EQ(snap->overlay()->steps()->size(), 1u);
}

}  // namespace
}  // namespace palladion::scene
