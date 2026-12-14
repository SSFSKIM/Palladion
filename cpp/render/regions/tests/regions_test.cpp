#include <gtest/gtest.h>

#include <cmath>
#include <algorithm>
#include "palladion/render/regions/regions.h"

namespace palladion::render::regions {
namespace {

struct Motion : testing::Test {
  scene::FrameDescription frame;
  schema::PresetSettingsT preset;
  std::shared_ptr<scene::View> view = std::make_shared<scene::View>();
  std::shared_ptr<scene::Scene3> scene3 = std::make_shared<scene::Scene3>();
  Region full{{0, 0, 200, 100}};
  Motion() {
    preset.output_width = 200;
    preset.output_height = 100;
    preset.shutter_steps = 3;
    view->steps.resize(1);
    scene3->draws.resize(2);
    for (auto& draw : scene3->draws) draw.model.resize(1);
    frame.view = view;
    frame.scene3 = scene3;
    frame.overlay.resize(1);
  }
};

TEST_F(Motion, VisitsOnlyMoversAndIncludesOldAndIntermediateFootprints) {
  scene3->draws[1].model.resize(3);
  Region poses{{3, 1, 5, 6}, {94, 2, 100, 7}, {8, 2, 15, 5}};
  U calls = 0;
  auto c = changes(frame, preset, [&](size_t i, U k) {
    EXPECT_EQ(i, 1u);
    ++calls;
    return poses.at(k);
  });
  EXPECT_EQ(calls, 3u);
  EXPECT_EQ(c.backdrop, poses);
  EXPECT_EQ(c.composite, poses);
}

TEST_F(Motion, VaryingOverlayDoesNotInvalidateHeldGeometry) {
  frame.overlay.resize(3);
  auto c = changes(frame, preset, {});
  EXPECT_TRUE(c.backdrop.empty());
  EXPECT_EQ(c.composite, full);
  Region overlay{{15, 20, 30, 45}};
  c = changes(frame, preset, {}, std::span<const Rect>(overlay));
  EXPECT_TRUE(c.backdrop.empty());
  EXPECT_EQ(c.composite, overlay);
}

TEST_F(Motion, CameraMotionIsIndependentOfResidentDraws) {
  view->steps.resize(3);
  auto changes3d = changes(frame, preset, {});
  EXPECT_EQ(changes3d.backdrop, full);
  EXPECT_EQ(changes3d.composite, full);
}

TEST_F(Motion, NoBoundsOrMovingCameraCardOrDeformationForcesWhole) {
  auto offscreen = [](size_t, U) { return Rect{}; };
  auto& d = scene3->draws[0];
  d.model.resize(3);
  EXPECT_TRUE(changes(frame, preset, offscreen).backdrop.empty());
  EXPECT_EQ(changes(frame, preset, {}).backdrop, full);
  EXPECT_EQ(changes(frame, preset, [](size_t, U k) -> std::optional<Rect> {
    if (k == 1) return std::nullopt;
    return Rect{};
  }).composite, full);
  view->steps.resize(3);
  EXPECT_EQ(changes(frame, preset, offscreen).backdrop, full);
  view->steps.resize(1);
  scene3->cards.resize(1);
  scene3->cards[0].plane.resize(3);
  EXPECT_EQ(changes(frame, preset, offscreen).backdrop, full);
  scene3->cards.clear();
  d.model.resize(1);
  d.kind = scene::Draw3::Kind::Kernel;
  d.kernel.leaf_count = 2;
  d.kernel.params.resize(6);
  EXPECT_EQ(changes(frame, preset, offscreen).backdrop, full);
}

TEST(Regions, BandsPartitionTheUnionEvenWithOverlappingHalosAndRaggedEdges) {
  const Region influence{{1, 2, 12, 9}, {5, 3, 16, 11}, {25, 16, 28, 17}, {90, 3, 120, 4}};
  constexpr U w = 27, h = 17;
  for (U alignment : {1, 4, 16}) for (U reach : {0u, 2u, UINT32_MAX}) {
    U hits[h][w]{};
    for (U y0 = 0; y0 < h; y0 += 5) {
      U y1 = std::min(h, y0 + 5);
      for (Rect r : lower(influence, w, h, y0, y1, alignment, 4, reach)) {
        ASSERT_TRUE(!r.empty() && r.y0 >= y0 && r.y1 <= y1 && r.x1 <= w);
        for (U y = r.y0; y < r.y1; ++y) for (U x = r.x0; x < r.x1; ++x) ++hits[y][x];
      }
    }
    for (U y = 0; y < h; ++y) for (U x = 0; x < w; ++x) {
      bool touched = false;
      for (auto r : influence) {
        if (r.x0 >= w || r.y0 >= h) continue;
        auto dx = int64_t(x / alignment * alignment), dy = int64_t(y / 4 * 4);
        touched |= dx < int64_t(r.x1) + reach && dx + alignment > int64_t(r.x0) - reach &&
                   dy < int64_t(r.y1) + reach && dy + 4 > int64_t(r.y0) - reach;
      }
      EXPECT_EQ(hits[y][x], U(touched)) << x << "," << y;
    }
  }
}

TEST(Regions, ProjectionRejectsNonfiniteEndpointsEvenOnAnUnusedAxis) {
  scene::Mat4 m{};
  m[0] = m[5] = m[15] = 1;  // Zero times an infinite upper z produces a NaN that min/max can hide.
  Box box{{-1, -1, -1}, {1, 1, 1}};
  const std::span<const Box> boxes(&box, 1);
  ASSERT_TRUE(project(boxes, m, 200, 100));
  for (float bad : {INFINITY, NAN}) {
    box.hi[2] = bad;
    EXPECT_FALSE(project(boxes, m, 200, 100));
    box.hi[2] = 1;
    box.lo[2] = -bad;
    EXPECT_FALSE(project(boxes, m, 200, 100));
    box.lo[2] = -1;
  }
}

TEST(Regions, ProjectionContainsFloatVerticesWithPerspectiveAndRejectsUnboundedInput) {
  Box box{{-1, -1, -1}, {1, 1, 1}};
  const std::span<const Box> boxes(&box, 1);
  scene::Mat4 m{};
  m[0] = m[5] = 1;
  m[11] = .5f;
  m[15] = 4;
  auto r = project(boxes, m, 3840, 2160);
  ASSERT_TRUE(r);
  EXPECT_LT(r->x1 - r->x0, 1200u);
  EXPECT_TRUE(r->x0 <= 1371 && r->x1 >= 2469 && r->y0 <= 771 && r->y1 >= 1389);
  m[15] = .25f;
  EXPECT_FALSE(project(boxes, m, 3840, 2160));
  m[15] = 4;
  m[3] = NAN;
  EXPECT_FALSE(project(boxes, m, 3840, 2160));
  EXPECT_FALSE(project({}, m, 3840, 2160));
}

}  // namespace
}  // namespace palladion::render::regions
