#include <gtest/gtest.h>

#include <cmath>
#include <random>
#include <type_traits>
#include <algorithm>
#include "palladion/eval/tables.h"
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
    hold(draws);
    frame.view = view;
    frame.scene3 = scene3;
    frame.overlay.resize(1);
  }
  /// The frame's draws, a run of the first and one of the second.
  scene::BlockArray<scene::Draw3> draws{still(), still()};
  static scene::Draw3 still() {
    scene::Draw3 d;
    d.model.resize(1);
    return d;
  }
  void hold(const scene::BlockArray<scene::Draw3>& of) {
    scene3->runs.clear();
    scene3->draw_count = 0;
    for (const auto& d : of) scene3->add(scene::make_run3({d}));
  }
};

TEST_F(Motion, VisitsOnlyMoversAndIncludesOldAndIntermediateFootprints) {
  draws[1].model.resize(3);
  hold(draws);
  Region poses{{3, 1, 5, 6}, {94, 2, 100, 7}, {8, 2, 15, 5}};
  U calls = 0;
  auto c = changes(frame, preset, [&](size_t i, Region& out) {
    EXPECT_EQ(i, 1u);
    ++calls;
    out.insert(out.end(), poses.begin(), poses.end());
    return true;
  });
  EXPECT_EQ(calls, 1u);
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

TEST_F(Motion, WhatAStillSurfaceShowsMayChange) {
  // Its shader's numbers are others at each step: as wide as it is.
  auto call = std::make_shared<scene::ShaderCall>();
  call->values = {0}, call->later = {{1}, {2}};
  draws[1].shader = call;
  hold(draws);
  EXPECT_EQ(changes(frame, preset, {}).backdrop, full);
  const Region own{{3, 1, 5, 6}};
  const auto of_it = [&](size_t i, Region& out) {
    EXPECT_EQ(i, 1u);
    out = own;
    return true;
  };
  EXPECT_EQ(changes(frame, preset, of_it).backdrop, own);
  // So is what a cut that goes through it leaves.
  draws[1].shader = nullptr, draws[1].cut_by = {0};
  hold(draws);
  scene3->cutters.resize(1), scene3->cutters[0].place.resize(1);
  EXPECT_TRUE(changes(frame, preset, {}).backdrop.empty());
  scene3->cutters[0].place.resize(3);
  EXPECT_EQ(changes(frame, preset, {}).backdrop, full);
  EXPECT_EQ(changes(frame, preset, of_it).backdrop, own);
}

TEST_F(Motion, WhatAStillCopysRowTellsItsShaderMayChange) {
  // The call that all copies share holds, and so do their places; what each reads of its row is another number at each step.
  auto call = std::make_shared<scene::ShaderCall>();
  call->values = {0};
  auto places = std::make_shared<eval::RowWork>(), numbers = std::make_shared<eval::RowWork>();
  auto copied = std::make_shared<scene::Copied>();
  copied->places = places, copied->numbers = numbers;
  draws[1].shader = call, draws[1].copied = copied;
  hold(draws);
  EXPECT_TRUE(changes(frame, preset, {}).backdrop.empty());
  numbers->steps = 3;
  hold(draws);
  EXPECT_EQ(changes(frame, preset, [](size_t, Region&) { return true; }).backdrop, full);  // where they stand is known on the GPU alone
}

TEST_F(Motion, CameraMotionIsIndependentOfResidentDraws) {
  view->steps.resize(3);
  auto changes3d = changes(frame, preset, {});
  EXPECT_EQ(changes3d.backdrop, full);
  EXPECT_EQ(changes3d.composite, full);
}

TEST_F(Motion, NoBoundsOrDeformationForcesWhole) {
  auto offscreen = [](size_t, Region&) { return true; };
  auto& d = draws[0];
  d.model.resize(3);
  hold(draws);
  EXPECT_TRUE(changes(frame, preset, offscreen).backdrop.empty());
  EXPECT_EQ(changes(frame, preset, {}).backdrop, full);
  EXPECT_EQ(changes(frame, preset, [](size_t, Region&) { return false; }).composite, full);
  d.model.resize(1);
  d.kind = scene::Draw3::Kind::Kernel;
  d.kernel.leaf_count = 2;
  d.kernel.params = {0, 0, 1, 0, 2, 0};
  hold(draws);
  EXPECT_EQ(changes(frame, preset, offscreen).backdrop, full);
}

// A pixel no draw or card reaches at any pose is the background at every pose. View and Scene3
// have one background for the whole shutter, and light that varies within it is a change of the
// whole frame; a background per step would break this, and needs the full path.
TEST_F(Motion, MovingCameraChangesOnlyWhatSomeDrawOrCardReaches) {
  static_assert(std::is_same_v<decltype(scene::View::background), scene::Vec3>);
  view->steps.resize(3);
  scene3->cards.resize(1);
  scene3->cards[0].plane.resize(3);
  std::vector<size_t> asked;
  auto at = [&](size_t i, Region& out) {
    asked.push_back(i);
    out.push_back({U(10 * i), 1, U(10 * i + 5), 2});
    return true;
  };
  const auto c = changes(frame, preset, at);
  // Static models move on screen too, and the card follows the draws' ordinals.
  EXPECT_EQ(asked, (std::vector<size_t>{0, 1, 2}));
  EXPECT_EQ(c.backdrop, (Region{{0, 1, 5, 2}, {10, 1, 15, 2}, {20, 1, 25, 2}}));
  EXPECT_EQ(c.composite, c.backdrop);
  for (size_t bad : {0u, 1u, 2u})
    EXPECT_EQ(changes(frame, preset, [&](size_t i, Region&) { return i != bad; }).backdrop, full);
  // A lone moving card under a fixed camera leaves the draws held.
  view->steps.resize(1);
  asked.clear();
  EXPECT_EQ(changes(frame, preset, at).backdrop.size(), 1u);
  EXPECT_EQ(asked, std::vector<size_t>{2});
  // Pose counts that are neither held nor one per step are not ours to interpret.
  scene3->cards[0].plane.resize(2);
  EXPECT_EQ(changes(frame, preset, at).backdrop, full);
  scene3->cards.clear();
  view->steps.resize(2);
  EXPECT_EQ(changes(frame, preset, at).backdrop, full);
}

// What a lamp, the sky or the fill gives may fall anywhere.
TEST_F(Motion, LightThatVariesWithinTheShutterChangesTheWholeFrame) {
  const auto nowhere = [](size_t, Region&) { return true; };
  scene::Lamp sun;
  sun.value.values = {{{0, 0, 1}, {}, {1, 1, 1}, 3}, {{0, 1, 0}, {}, {1, 1, 1}, 3}};
  scene3->lamps = {sun};
  scene3->lamps[0].value.values.resize(1);
  EXPECT_TRUE(changes(frame, preset, nowhere).composite.empty());
  sun.value.steps = {0, 1, 1};
  scene3->lamps = {sun};
  EXPECT_EQ(changes(frame, preset, nowhere).backdrop, full);
  scene3->lamps.clear();
  scene3->sky.values = {{{1, 1, 1}, {}, {}}, {{2, 1, 1}, {}, {}}};
  scene3->sky.steps = {0, 1, 0};
  EXPECT_EQ(changes(frame, preset, nowhere).backdrop, full);
  scene3->sky = {};
  scene3->fill.values = {{0, 0, 0}, {1, 1, 1}};
  scene3->fill.steps = {0, 0, 1};
  EXPECT_EQ(changes(frame, preset, nowhere).backdrop, full);
}

// Random boxes under perspective, at one to four poses from a slow drift to a jump: every vertex a
// float shader can compute at any pose, with its pixel's four sample positions, lies in the spans.
// The spans stay near project()'s rectangles, and refuse exactly when one of those does.
TEST(Regions, SpansContainFloatVerticesOfEveryPoseAndRefuseTheNearPlane) {
  constexpr U w = 640, h = 360;
  std::mt19937 rng(7);
  std::uniform_real_distribution<float> unit(0, 1);
  U refused = 0, tested = 0;
  double spans_area = 0, rect_area = 0;
  for (U n = 0; n < 6000; ++n) {
    Box b;
    for (int j = 0; j < 3; ++j) {
      const float c = 6 * unit(rng) - 3, r = (n % 3 == U(j) ? 0 : 2 * unit(rng));
      b.lo[j] = c - r;
      b.hi[j] = c + r;
    }
    // A rotated view, w = distance along the third row. A near distance puts some boxes behind it.
    const float turn = 6.28f * unit(rng), t = unit(rng) - .5f, near = n % 2 ? 7 : 2 + 2 * unit(rng);
    const float drift = std::array{0.f, .0005f, .004f, .3f}[n / 3 % 4];
    std::vector<scene::Mat4> clips(1 + n % 4);
    for (U k = 0; k < clips.size(); ++k) {
      const float a = turn + k * drift, ca = std::cos(a), sa = std::sin(a), ct = std::cos(t), st = std::sin(t);
      const float row[3][3] = {{ca, sa, 0}, {-sa * st, ca * st, ct}, {-sa * ct, ca * ct, -st}};
      auto& m = clips[k];
      for (int j = 0; j < 3; ++j) {
        m[4 * j] = 1.5f * row[0][j];
        m[4 * j + 1] = 2.7f * row[1][j];
        m[4 * j + 3] = row[2][j];
      }
      m[14] = .1f;
      m[15] = near - k * drift;
    }
    Region out{{1, 2, 3, 4}};  // appended to, never replaced
    const bool ok = project_spans(b, clips, w, h, 8, out);
    ASSERT_EQ(ok, std::ranges::all_of(clips, [&](const auto& m) { return bool(project({&b, 1}, m, w, h)); })) << n;
    ASSERT_EQ(out.front(), (Rect{1, 2, 3, 4}));
    out.erase(out.begin());
    if (!ok) {
      ++refused;
      ASSERT_TRUE(out.empty());
      continue;
    }
    for (Rect s : out) ASSERT_TRUE(!s.empty() && s.x1 <= w && s.y1 <= h && s.y0 % 8 == 0);
    if (clips.size() == 1) {
      const auto r = *project({&b, 1}, clips[0], w, h);
      for (Rect s : out) spans_area += double(s.x1 - s.x0) * (s.y1 - s.y0);
      rect_area += double(r.x1 - r.x0) * (r.y1 - r.y0);
    }
    for (const auto& m : clips) for (U q = 0; q < 48; ++q) {
      float p[3], c[4];
      for (int j = 0; j < 3; ++j) p[j] = q < 8 ? (q >> j & 1 ? b.hi[j] : b.lo[j]) : b.lo[j] + unit(rng) * (b.hi[j] - b.lo[j]);
      for (int i = 0; i < 4; ++i) c[i] = m[i] * p[0] + m[4 + i] * p[1] + m[8 + i] * p[2] + m[12 + i];
      const float px = (.5f + .5f * c[0] / c[3]) * w, py = (.5f - .5f * c[1] / c[3]) * h;
      if (!(px >= 0 && py >= 0 && px < w && py < h)) continue;
      // One pixel each way: a covered pixel's samples, and the snap, lie nearer than that.
      for (float dx : {-1.f, 1.f}) for (float dy : {-1.f, 1.f}) {
        const float x = px + dx, y = py + dy;
        if (!(x >= 0 && y >= 0 && x < w && y < h)) continue;
        ++tested;
        ASSERT_TRUE(std::ranges::any_of(out, [&](Rect s) { return x >= s.x0 && x < s.x1 && y >= s.y0 && y < s.y1; }))
            << "box " << n << " at " << x << "," << y;
      }
    }
  }
  EXPECT_GT(refused, 100u);
  EXPECT_GT(tested, 100000u);
  EXPECT_LT(spans_area, .85 * rect_area);  // not the rectangle again
}

// Refusal agrees with project() where the random boxes do not reach.
TEST(Regions, SpansRefuseAnUnsafeDepthButNotAFarOffscreenTranslation) {
  scene::Mat4 m{};
  m[0] = m[5] = m[10] = m[15] = 1;
  const Box box{{-.1f, -.1f, 0}, {.1f, .1f, 2}};
  Region out;
  m[10] = 0x1p127f;  // the shader's z overflows, though x, y and w are safe
  EXPECT_FALSE(project({&box, 1}, m, 800, 800));
  EXPECT_FALSE(project_spans(box, {&m, 1}, 800, 800, 8, out));
  m[10] = 1;
  m[12] = 0x1p20f;  // x's error exceeds w = 1, whose own error is tiny
  ASSERT_TRUE(project({&box, 1}, m, 800, 800));
  EXPECT_TRUE(project_spans(box, {&m, 1}, 800, 800, 8, out));
  EXPECT_TRUE(out.empty());
}

// The case the rectangle cannot express: a flat square seen edge to edge along its diagonal.
TEST(Regions, SpansFollowADiagonalThatFillsItsRectangleCornerToCorner) {
  const Box box{{-1, -.02f, 0}, {1, .02f, 0}};
  const float s = std::sqrt(.5f);
  scene::Mat4 m{};
  m[0] = m[1] = m[5] = s;
  m[4] = -s;
  m[10] = m[15] = 1;
  Region out;
  ASSERT_TRUE(project_spans(box, {&m, 1}, 800, 800, 8, out));
  U area = 0;
  for (Rect r : out) area += (r.x1 - r.x0) * (r.y1 - r.y0);
  EXPECT_LT(area, 800u * 800 / 10);
  EXPECT_FALSE(std::ranges::any_of(out, [](Rect r) { return r.y0 <= 200 && r.y1 > 200 && r.x0 < 300; }));
  // Two poses a frame apart keep the gap between them; two within a band merge into one set.
  const Box dot{{-.1f, -.1f, 0}, {.1f, .1f, 0}};
  std::array<scene::Mat4, 2> poses{};
  for (auto& p : poses) p[0] = p[5] = p[10] = p[15] = 1;
  poses[0][12] = -.8f;
  poses[1][12] = .8f;
  out.clear();
  ASSERT_TRUE(project_spans(dot, poses, 800, 800, 8, out));
  EXPECT_FALSE(std::ranges::any_of(out, [](Rect r) { return r.x0 <= 400 && r.x1 > 400; }));
  EXPECT_TRUE(std::ranges::any_of(out, [](Rect r) { return r.x1 > 700; }));
  poses[1][12] = -.79f;
  out.clear();
  ASSERT_TRUE(project_spans(dot, poses, 800, 800, 8, out));
  EXPECT_EQ(out.size(), 1u);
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
