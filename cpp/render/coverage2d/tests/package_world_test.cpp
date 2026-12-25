// Layers in the world from a package's nodes to light: the package is built, opened and described as the engine does, and
// the reference draws the description. A content that is kept as a picture shows what the frame's own drawing of it shows,
// whatever its distance, its size, its strokes' scale and the camera's zoom.
#include <gtest/gtest.h>

#include <cmath>

#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/frame_program.h"
#include "scene_build.h"
#include "world_reference.h"

namespace palladion::render::coverage2d {
namespace {
using namespace eval::test;
using P = S::PropertyId;
constexpr int kWidth = 256, kHeight = 144;

struct World : Package {
  std::uint32_t view = 0, whole = 0;
  World() {
    whole = frames(40);
    t().root = par({whole});
    const auto eye = camera();
    base(eye, P::VerticalFov, constant({2 * std::atan(4.0 / 20)}));
    tween(eye, P::Translation, whole, constant({0, 0, 20}), constant({3, 0.5, 18}));
    base(eye, P::Aperture, constant({0.05}));
    base(eye, P::FocusDistance, constant({8}));
    view = group();
    pkg->composition->view_group = view;
    pkg->composition->background = std::make_unique<S::Vec3>(0.1, 0.15, 0.2);
    tween(view, P::Scale, whole, constant({1, 1, 1}), constant({1.2, 1.2, 1}));
    tween(view, P::StrokeScale, whole, constant({1}), constant({1.2}));
  }
  std::uint32_t layer(double distance, double x, double scale = 1) {
    const auto g = group(view);
    auto e = std::make_unique<S::WorldLayerT>();
    e->laid_out_at = std::make_unique<S::TimeAnchor>(scene_start());
    e->shutter = S::LayerShutter::Blurred;
    pkg->composition->nodes[g]->world.push_back(std::move(e));
    base(g, P::WorldChoice, constant({1}));
    base(g, P::Distance, constant({distance}));
    base(g, P::Translation, constant({x, 0, 0}));
    base(g, P::Scale, constant({scale, scale, 1}));
    return g;
  }
  std::uint32_t square(std::uint32_t parent, std::array<double, 3> color, double x, double stroke) {
    const auto n = path(parent, unit_square());
    base(n, P::Translation, constant({x, 0, 0}));
    base(n, P::FillColor, constant({color[0], color[1], color[2]}));
    base(n, P::FillOpacity, constant({0.8}));
    base(n, P::StrokeColor, constant({1, 1, 1}));
    base(n, P::StrokeWidth, constant({stroke}));
    return n;
  }
};

TEST(PackageWorld, AKeptLayerShowsWhatTheFrameWouldDraw) {
  World w;
  const auto far = w.layer(30, -3, 2), near = w.layer(8, 3, 0.7), lone = w.layer(12, 0);
  w.square(far, {0.9, 0.3, 0.1}, 0, 0.1), w.square(far, {0.2, 0.8, 0.3}, 1, 0.2);
  w.base(far, P::StrokeScale, constant({1.5}));
  w.square(near, {0.1, 0.3, 0.9}, 0, 0.15), w.square(near, {0.7, 0.7, 0.1}, -0.5, 0);
  w.base(near, P::Opacity, constant({0.7}));
  // One picture inside it, which its own opacity fades once and the layer's with all the rest.
  const auto one = w.group(near);
  w.pkg->composition->nodes[one]->isolate = true;
  w.base(one, P::Opacity, constant({0.6}));
  w.square(one, {0.9, 0.2, 0.6}, 0.3, 0);
  w.pkg->composition->nodes[w.square(one, {0.5, 0.9, 0.4}, 0.6, 0)]->blend = S::BlendMode::Multiply;
  w.base(near, P::Brightness, constant({3}));
  w.square(lone, {1, 1, 1}, 0, 0.1);  // of one colour
  const auto built = build(w);
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  const auto opened = scene::OpenedScene::open(built->file, d);
  ASSERT_TRUE(opened) << messages(d);
  const CpuResources resources = [&](const ir::Hash& h) { return opened->evaluator().resource(h).value(); };
  scene::Worker worker(opened);
  for (const std::int64_t f : {0, 20, 39}) {
    const auto plain = worker.describe(f, {8, 180}, d), kept = worker.describe(f, {8, 180}, d, true);
    ASSERT_TRUE(plain && kept) << messages(d);
    ASSERT_EQ(kept->world.size(), 3u);
    for (const scene::SeenLayer& l : kept->world) {
      ASSERT_EQ(l.content->draws.size(), 1u);
      ASSERT_TRUE(l.content->draws[0]->picture);
      EXPECT_GT(l.content->draws[0]->picture->kept, 0);
    }
    const WorldPicture a = draw_world(*plain, kWidth, kHeight, resources, {.instants = 16}), b = draw_world(*kept, kWidth, kHeight, resources, {.instants = 16});
    double most = 0, lit = 0;
    for (std::size_t p = 0; p < a.light.size(); ++p)
      for (std::size_t k = 0; k < 3; ++k) {
        most = std::max(most, std::fabs(double(encode(float(a.light[p][k]))) - double(encode(float(b.light[p][k])))));
        lit = std::max(lit, a.light[p][k]);
      }
    EXPECT_LT(most * 255, 1) << f;
    EXPECT_GT(lit, 0.9) << f;
  }
}

TEST(PackageWorld, AGlowAddedInsideALayerPassesWhite) {
  World w;
  const auto plain = w.layer(12, -4), glow = w.layer(12, 0), group_glow = w.layer(12, 4);
  for (const std::uint32_t l : {plain, glow, group_glow}) w.square(l, {0.9, 0.9, 0.9}, 0, 0.1);
  w.square(plain, {0.8, 0.8, 0.8}, 0, 0);
  w.pkg->composition->nodes[w.square(glow, {0.8, 0.8, 0.8}, 0, 0)]->blend = S::BlendMode::Plus;
  const auto g = w.group(group_glow);
  w.pkg->composition->nodes[g]->blend = S::BlendMode::Plus;
  w.square(g, {0.8, 0.8, 0.8}, 0, 0);
  const auto built = build(w);
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  const auto opened = scene::OpenedScene::open(built->file, d);
  ASSERT_TRUE(opened) << messages(d);
  const CpuResources resources = [&](const ir::Hash& h) { return opened->evaluator().resource(h).value(); };
  scene::Worker worker(opened);
  const auto shown = worker.describe(0, {8, 180}, d, true);
  ASSERT_TRUE(shown) << messages(d);
  ASSERT_EQ(shown->world.size(), 3u);
  // Kept parts stop at white, so what may pass it is drawn by the frame.
  std::vector<bool> kept;
  for (const scene::SeenLayer& l : shown->world) kept.push_back(l.content->draws[0]->picture != nullptr);
  EXPECT_EQ(kept, (std::vector<bool>{true, false, false}));
  const WorldPicture out = draw_world(*shown, kWidth, kHeight, resources, {.instants = 16});
  const auto lit = [&](int from, int to) {
    double most = 0;
    for (int y = 0; y < kHeight; ++y)
      for (int x = from; x < to; ++x) most = std::max(most, out.at(x, y)[1]);
    return most;
  };
  EXPECT_LE(lit(0, kWidth * 3 / 8), 1);
  EXPECT_GT(lit(kWidth * 3 / 8, kWidth * 5 / 8), 1.5);
  EXPECT_GT(lit(kWidth * 5 / 8, kWidth), 1.5);
}

}  // namespace
}  // namespace palladion::render::coverage2d
