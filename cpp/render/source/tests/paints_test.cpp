// A flat shape's fill and stroke by an author's shader (package.fbs ShaderPoint.Paint), drawn through the loop as a film is:
// one that computes a gradient is the engine's gradient, wherever a paint may stand.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "drawn_frames.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/gpu/testkit.h"
#include "palladion/scene/frame_program.h"
#include "scene_build.h"

namespace palladion::render::source::test {
namespace {

using P = schema::PropertyId;
using At = schema::ShaderPoint;
using U = std::uint32_t;
using eval::test::constant;
using eval::test::Package;

// Slide by two colours, by the ends of more numbers than are pushed, by a texture that a shader makes, and by a grid's.
const std::string kLook = R"(import palladion.shader;
struct Slide : IPaint {
    struct Params { [Color] float3 a, b; float solid; };
    static const uint reads = 0;
    static float4 eval(Params p, PaintPoint at, uint seed) {
        const float k = saturate(at.box.x);
        const float alpha = lerp(1.0, p.solid, k);
        return float4(lerp(p.a, p.b, k) * alpha, alpha);
    }
};
struct Many : IPaint {
    struct Params { [Color] float3 colours[40]; };
    static const uint reads = 0;
    static float4 eval(Params p, PaintPoint at, uint seed) { return float4(lerp(p.colours[0], p.colours[39], saturate(at.box.x)), 1.0); }
};
struct Ramp : IDataTexel {
    struct Params { float none; };
    typealias Texel = float;
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) { return float(xy.x) / float(extent.x - 1); }
};
struct Texture : IPaint {
    struct Params { [Color] float3 a, b; Tex2D ramp; Sampler s; };
    static const uint reads = 0;
    static float4 eval(Params p, PaintPoint at, uint seed) {
        const float k = p.ramp.SampleLevel(p.s, float2((saturate(at.box.x) * 63.0 + 0.5) / 64.0, 0.5), 0.0).x;
        return float4(lerp(p.a, p.b, k), 1.0);
    }
};
struct Grid : IPaint {
    struct Params { [Color] float3 a, b; Field2<float> share; };
    static const uint reads = 0;
    static float4 eval(Params p, PaintPoint at, uint seed) { return float4(lerp(p.a, p.b, p.share.at(at.position)), 1.0); }
};
)";
using Color3 = std::array<double, 3>;
constexpr Color3 kWarm{0.9, 0.3, 0.1}, kCold{0.05, 0.2, 0.7}, kGreen{0.1, 0.6, 0.2}, kSand{0.8, 0.7, 0.4};

enum class By { Gradient, Slide, Many, Texture, Grid };

struct Scene {
  Package s;
  By by;
  U camera, view, span;
  std::vector<U> roots;

  explicit Scene(By by) : by(by) {
    camera = s.camera();
    s.base(camera, P::VerticalFov, constant({2 * std::atan(4.0 / 20)}));
    s.base(camera, P::Translation, constant({0, 0, 20}));
    view = s.group();
    s.pkg->composition->view_group = view;
    span = s.frames(3);
    s.t().root = span;
  }
  std::vector<double> of(const Color3& c) { return {c[0], c[1], c[2]}; }
  /// `path`'s fill, or its stroke, from `a` at the left of its box to `b` at the right, where it is as solid as `solid`.
  void paint(U path, bool fill, const Color3& a, const Color3& b, double solid = 1) {
    if (by == By::Gradient) {
      const U g = s.gradient<schema::LinearGradientT>(s.stop_list({{0, a}, {1, b, solid}}), {0, 0, 0}, {1, 0, 0});
      s.pkg->composition->nodes[g]->kind.AsLinearGradient()->premultiplied = false;
      return s.paint_with(path, fill, g, schema::PaintUnit::Box);
    }
    const char* type = by == By::Slide || solid != 1 ? "Slide" : by == By::Many ? "Many" : by == By::Texture ? "Texture" : "Grid";
    const U shader = s.shader(At::Paint, type, kLook);
    if (type == std::string("Many")) {
      for (U k = 0; k < 40; ++k) s.shader_value(shader, "colours", of(k ? b : a), k);
    } else {
      s.shader_value(shader, "a", of(a)), s.shader_value(shader, "b", of(b));
    }
    if (type == std::string("Slide")) s.shader_value(shader, "solid", {solid});
    if (type == std::string("Texture")) {
      const U ramp = s.shader(At::DataTexel, "Ramp", kLook);
      s.shader_value(ramp, "none", {0});
      s.shader_texture(shader, "ramp", {}, ramp);
      auto smooth = std::make_unique<schema::ShaderSamplerT>();
      smooth->field = "s", smooth->smooth = true;
      s.shader_of(shader).samplers.push_back(std::move(smooth));
    }
    if (type == std::string("Grid")) {  // over the unit square, from 0 to 1 along x
      const U grid = s.grid({eval::test::axis(3, -1, 1), eval::test::axis(2, -1, 2)});
      s.grid_column(grid, "share", 1, eval::test::column_data(std::vector<float>{0, 0.5, 1, 0, 0.5, 1}));
      s.shader_grid(shader, "share", grid, 0);
    }
    s.paint_with(path, fill, shader);
  }
  U square(U parent, std::array<double, 2> at, double size, double opacity = 1) {
    const U n = s.path(parent, eval::test::unit_square());
    s.base(n, P::Translation, constant({at[0], at[1], 0}));
    s.base(n, P::Scale, constant({size, size, size}));
    s.base(n, P::FillOpacity, constant({opacity}));
    return n;
  }
  void turns(U n, double by) { s.tween(n, P::Angle, span, constant({0}), constant({by})); }
  void moves(U n, std::array<double, 2> from, std::array<double, 2> to) { s.tween(n, P::Translation, span, constant({from[0], from[1], 0}), constant({to[0], to[1], 0})); }

  std::shared_ptr<const scene::OpenedScene> built(std::string* why = nullptr) {
    ir::Diagnostics d;
    std::shared_ptr<const scene::OpenedScene> out;
    if (auto package = daemon::jobs::build_package(s.wire(), d)) out = scene::OpenedScene::open(std::move(package->file), d);
    if (why) *why = eval::test::messages(d);
    else EXPECT_TRUE(out) << eval::test::messages(d);
    return out;
  }
};

/// Shapes over a ground: one that turns, one that comes in from the frame's edge, a stroke, a clip, a group that fades whole,
/// a blend, a soft edge, and one clearer to one side.
void flat(Scene& x) {
  const U ground = x.square(x.view, {0, 0}, 8);
  x.s.base(ground, P::FillColor, constant({0.6, 0.65, 0.7}));
  const U turning = x.square(x.view, {-5, 2}, 1.2);
  x.paint(turning, true, kWarm, kCold), x.turns(turning, 1.1);
  const U coming = x.square(x.view, {-7.4, -1}, 1.1, 0.7);
  x.paint(coming, true, kGreen, kSand), x.moves(coming, {-7.6, -1}, {-6.2, -1});
  const U line = x.square(x.view, {-2, 2}, 1, 0);
  x.s.base(line, P::StrokeWidth, constant({0.4})), x.s.base(line, P::StrokeOpacity, constant({1}));
  x.paint(line, false, kSand, kCold), x.turns(line, -0.6);
  const U cut = x.s.group(x.view);
  x.paint(x.square(cut, {1, 2}, 1.3), true, kWarm, kGreen);
  const U clip = x.square(cut, {1.4, 2.2}, 0.9);
  x.s.pkg->composition->nodes[clip]->part = schema::Part::Clip;
  x.turns(clip, 0.7);
  const U fades = x.s.group(x.view);
  x.paint(x.square(fades, {4, 2}, 1), true, kCold, kSand);
  x.paint(x.square(fades, {4.8, 1.5}, 0.8), true, kWarm, kGreen);
  x.s.pkg->composition->nodes[fades]->isolate = true;
  x.s.tween(fades, P::LayerOpacity, x.span, constant({1}), constant({0.3}));
  const U darkens = x.square(x.view, {-2.5, -1.8}, 1.2);
  x.paint(darkens, true, kSand, kGreen);
  x.s.pkg->composition->nodes[darkens]->blend = schema::BlendMode::Multiply;
  const U soft = x.square(x.view, {1, -1.8}, 1);
  x.paint(soft, true, kCold, kWarm), x.s.edge_with(soft, x.s.edge(0.5));
  const U clears = x.square(x.view, {4.5, -1.8}, 1.3);
  x.paint(clears, true, kWarm, kCold, 0.1);
}

/// The same shapes' paints under a lamp that goes past them, the lights taking their colours from what the paint gives.
void lit(Scene& x) {
  flat(x);
  auto& nodes = x.s.pkg->composition->nodes;
  const U lamp = x.s.form_lamp({-3, 3, 2});
  x.s.tween(lamp, P::Translation, x.span, constant({-3, 3, 2}), constant({3, -1, 2}));
  const U zero = x.s.b.constant(0).id, one = x.s.b.constant(1).id;
  const U ball = x.s.form({zero, zero, zero, one}, {schema::FormPieceT{}});
  const U stops = x.s.stop_list({{0, {1, 1, 1}}, {1, {1, 1, 1}, 0}});
  for (U n = 0, count = U(nodes.size()); n < count; ++n) {
    auto* path = nodes[n]->kind.AsPath2D();
    if (!path || !path->fill_paint) continue;
    const U paint = x.s.form_paint(ball, {0, 0, 0});
    x.s.base(paint, P::Shade, constant({0.35, 0.3, 0.5}));
    const U light = x.s.form_light(paint, lamp, stops, 0.4, 0.3);
    nodes[light]->kind.AsFormLight()->on_base = true, nodes[light]->kind.AsFormLight()->strength = 1.2;
    nodes[paint]->kind.AsFormPaint()->base = std::move(nodes[n]->kind.AsPath2D()->fill_paint);
    x.s.paint_with(n, true, paint);
  }
}

/// Shapes whose own coordinates are far from 0, which are drawn from a corner of theirs, a fill and a stroke.
void distant(Scene& x) {
  using V = schema::PathVerb;
  for (const bool fill : {true, false}) {
    const double at = fill ? 3000 : 5000;
    const U n = x.s.path(x.view, eval::test::path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close}, {at, at, at + 3, at, at + 3, at + 2, at, at + 2}));
    x.s.base(n, P::FillOpacity, constant({fill ? 1. : 0.}));
    if (!fill) x.s.base(n, P::StrokeWidth, constant({0.4})), x.s.base(n, P::StrokeOpacity, constant({1}));
    x.paint(n, fill, kWarm, kCold);
    x.moves(n, {(fill ? -4 : 1) - at, -at - 1}, {(fill ? -3.5 : 1.5) - at, -at - 1});
  }
}

/// Layers at distances of their own, that the camera goes past.
void deep(Scene& x) {
  const auto layer = [&](double distance) {
    const U g = x.s.group(x.view);
    auto e = std::make_unique<schema::WorldLayerT>();
    e->stands = schema::Stands::World;
    e->laid_out_at = std::make_unique<schema::TimeAnchor>(schema::TimeAnchorKind::SceneStart, 0);
    x.s.pkg->composition->nodes[g]->world.push_back(std::move(e));
    x.s.base(g, P::WorldChoice, constant({1})), x.s.base(g, P::Distance, constant({distance}));
    return g;
  };
  x.paint(x.square(layer(40), {0, 0}, 16), true, kCold, kSand);
  const U pane = x.square(layer(14), {-2, 0}, 2, 0.6), near = x.square(layer(9), {1.5, 0.5}, 0.8);
  x.paint(pane, true, kWarm, kGreen), x.paint(near, true, kSand, kCold), x.turns(near, 0.9);
  x.paint(x.square(x.view, {4.5, 3}, 0.8), true, kGreen, kWarm);  // on the frame itself
  x.s.tween(x.camera, P::Translation, x.span, constant({0, 0, 20}), constant({0.6, 0, 17}));
}

class Paints : public ::testing::Test {
 protected:
  static void SetUpTestSuite() { device = gpu::testkit::open().release(); }
  static void TearDownTestSuite() { delete std::exchange(device, nullptr); }
  void SetUp() override {
    if (!device) GTEST_SKIP() << "no device";
  }
  static void draw(By by, void (*fill)(Scene&), Drawing ask, Pictures& out) {
    Scene x(by);
    fill(x);
    const auto scene = x.built();
    ASSERT_TRUE(scene);
    draw_frames(*device, scene, ask, out);
    ASSERT_EQ(out.size(), ask.frames);
    EXPECT_GT(*std::ranges::max_element(out[0]) - *std::ranges::min_element(out[0]), 100);
  }
  /// By each of the two ways that the overlay is drawn, and with what stands still kept as a picture.
  static void expect_the_gradient(By by, void (*fill)(Scene&), Drawing ask) {
    for (const char* overlay : {"coverage2d.front", "coverage2d.records", "coverage2d"}) {
      SCOPED_TRACE(overlay);
      ask.overlay = overlay, ask.layers = overlay == std::string("coverage2d") && device->deviceClass() == gpu::DeviceClass::VulkanCore;
      Pictures own, shaded;
      ASSERT_NO_FATAL_FAILURE(draw(By::Gradient, fill, ask, own));
      ASSERT_NO_FATAL_FAILURE(draw(by, fill, ask, shaded));
      expect_alike(own, shaded);
    }
  }
  static inline gpu::Device* device = nullptr;
};
constexpr U kWide = 320, kHigh = 180;

TEST_F(Paints, OneThatIsAGradientIsTheEnginesWhereverItStands) { expect_the_gradient(By::Slide, flat, {kWide, kHigh, 1, 3}); }
TEST_F(Paints, AShapeFarFromItsOwnOriginKeepsItsBox) { expect_the_gradient(By::Slide, distant, {kWide, kHigh, 1, 3}); }
TEST_F(Paints, AMovingFrameIsBlurredAsAGradients) { expect_the_gradient(By::Slide, flat, {kWide, kHigh, 4, 2}); }
TEST_F(Paints, LampsShineOnItAsOnAGradient) {
  expect_the_gradient(By::Slide, lit, {kWide, kHigh, 1, 3});
  expect_the_gradient(By::Slide, lit, {kWide, kHigh, 4, 2});
}
TEST_F(Paints, LayersAtADistanceArePaintedToo) {
  if (device->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on Vulkan alone so far";
  expect_the_gradient(By::Slide, deep, {kWide, kHigh, 1, 3});
  expect_the_gradient(By::Slide, deep, {kWide, kHigh, 4, 2});
}
TEST_F(Paints, ItsNumbersTexturesAndGridsAreItsOwn) {
  for (const By by : {By::Many, By::Texture, By::Grid}) {
    SCOPED_TRACE(int(by));
    expect_the_gradient(by, flat, {kWide, kHigh});
  }
}
TEST_F(Paints, APictureIsTheSameDrawnInParts) {
  Pictures whole, parts;
  ASSERT_NO_FATAL_FAILURE(draw(By::Slide, flat, {.width = kWide, .height = kHigh, .overlay = "coverage2d"}, whole));
  ASSERT_NO_FATAL_FAILURE(draw(By::Slide, flat, {.width = kWide, .height = kHigh, .dispatch_ns = 300'000, .overlay = "coverage2d"}, parts));
  EXPECT_EQ(whole, parts);
}
/// Rings, a board and lines of a third of a pixel on one sheet, all by `<`: asked as the engine does, once a pixel, and at 1024 places.
const std::string kHard = R"(import palladion.shader;
float4 hard(float2 q, float unused) {
    const float2 r = q + float2(0.31, 0.17);
    float v = frac(length(r) * 3.0) < 0.5 ? 1.0 : 0.0;
    if (r.x > 0.5) v = (frac(dot(r, float2(0.96, 0.28)) * 2.5) < 0.5) != (frac(dot(r, float2(-0.28, 0.96)) * 2.5) < 0.5) ? 0.9 : 0.1;
    if (r.y < -0.4) v = frac(dot(r, float2(0.35, 0.94)) * 4.0) < 0.06 ? 1.0 : 0.0;
    return float4(float3(v, 0.5 * v, 0.2), 1.0) * (q.y > 0.6 && v < 0.5 ? 0.0 : 1.0);
}
struct Hard : IPaint {
    struct Params { float x; };
    static const uint reads = 0;
    static float4 eval(Params p, PaintPoint at, uint seed) { return hard(at.position, p.x); }
};
struct HardOnce : IPaint {
    struct Params { float x; };
    static const uint reads = kAskedOnce;
    static float4 eval(Params p, PaintPoint at, uint seed) { return hard(at.position, p.x); }
};
struct HardExactly : IPaint {
    struct Params { float x; };
    static const uint reads = kAskedOnce;
    static float4 eval(Params p, PaintPoint at, uint seed) {
        float4 sum = 0.0;
        for (int k = 0; k < 1024; ++k) {
            const float2 o = (float2(k & 31, k >> 5) + 0.5) / 32.0 - 0.5;
            sum += hard(at.position + at.positionX * o.x + at.positionY * o.y, p.x);
        }
        return sum / 1024.0;
    }
};
)";
TEST_F(Paints, AHardEdgeIsSmooth) {
  const auto drawn = [](const char* type, std::uint32_t steps, std::uint64_t dispatch_ns, Pictures& out) {
    Scene x(By::Slide);
    const U sheet = x.square(x.view, {0, 0}, 3);
    x.turns(sheet, 0.4);
    const U shader = x.s.shader(At::Paint, type, kHard);
    x.s.shader_value(shader, "x", {0});
    x.s.paint_with(sheet, true, shader);
    const auto scene = x.built();
    ASSERT_TRUE(scene);
    Drawing ask{.width = kWide, .height = kHigh, .steps = steps, .frames = 2, .overlay = "coverage2d"};
    if (dispatch_ns) ask.dispatch_ns = dispatch_ns;
    draw_frames(*device, scene, ask, out);
    ASSERT_EQ(out.size(), 2u);
  };
  for (const std::uint32_t steps : {1u, 4u}) {
    Pictures now, once, exact, parts;
    ASSERT_NO_FATAL_FAILURE(drawn("Hard", steps, 0, now));
    ASSERT_NO_FATAL_FAILURE(drawn("HardOnce", steps, 0, once));
    ASSERT_NO_FATAL_FAILURE(drawn("HardExactly", steps, 0, exact));
    ASSERT_NO_FATAL_FAILURE(drawn("Hard", steps, 300'000, parts));
    EXPECT_EQ(now, parts);
    const auto off = [&](const Pictures& p) {
      double sum = 0;
      std::size_t n = 0, far = 0;
      for (std::size_t f = 0; f < p.size(); ++f)
        for (std::size_t k = 0; k < p[f].size(); ++k, ++n) {
          const double d = double(p[f][k]) - double(exact[f][k]);
          sum += d * d, far += std::abs(d) > 40;
        }
      return std::pair{std::sqrt(sum / double(n)), double(far) / double(n)};
    };
    const auto [rms, far] = off(now);
    const auto [rms_once, far_once] = off(once);
    std::printf("edges: steps %u: rms %.2f, off by over 40 %.4f; asked once %.2f, %.4f\n", steps, rms, far, rms_once, far_once);
    EXPECT_LT(rms, 0.25 * rms_once);
    EXPECT_LT(far, 0.002);
  }
}
TEST_F(Paints, APresetThatDrawsNoneSaysSo) {
  Scene x(By::Slide);
  x.paint(x.square(x.view, {0, 0}, 1), true, kWarm, kCold);
  const auto scene = x.built();
  ASSERT_TRUE(scene);
  Pictures out;
  std::string why;
  draw_frames(*device, scene, {.width = kWide, .height = kHigh}, out, &why);
  EXPECT_NE(why.find("a shape is painted by a shader of the package (ShaderPaint), which this preset does not draw"), why.npos) << why;
}

}  // namespace
}  // namespace palladion::render::source::test
