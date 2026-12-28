// The light that keeps its way through thin sheets, through the frame loop: against what is known of it, against many more rays, and
// against all the light by paths (cpp/render/traced).
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <functional>

#include "../../clear/tests/also.h"
#include "../../sky/tests/frames.h"
#include "../../traced/tests/frames.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/sheets/sheets.h"
#include "surfaces_here.h"
#include "table_build.h"

namespace palladion::render::sheets::test {
namespace {
namespace tk = gpu::testkit;
using eval::test::constant;
using P = schema::PropertyId;
namespace S = schema;
using V = std::array<double, 3>;
using U = std::uint32_t;

#define PLD_SHEETS_OPEN(dev)                         \
  gpu::DeviceOptions dev##Options = tk::options();  \
  dev##Options.rays = true;                         \
  PLD_GPU_OPEN(dev, dev##Options);                  \
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts()); \
  if (const auto why = view3d::test::surfaces_refusal(*dev); !why.empty()) GTEST_SKIP() << why;

struct Through { double share = 1, straight = 1, rough = 0; };
/// Matte things without any gloss, on and over the plane z = 0, and lamps; nothing else gives light.
struct Still : eval::test::Rows {
  /// The camera looks along +y and `down` radians under that.
  Still(V from, double down, double open = 40) {
    const auto eye = camera();
    const double turn = 1.57079632679 - down;
    base(eye, P::Translation, constant({from[0], from[1], from[2]})), base(eye, P::Rotation, constant({std::sin(turn / 2), 0, 0, std::cos(turn / 2)})), base(eye, P::ExposureEv100, constant({0}));
    (void)open;
  }
  U block(V to, V half, V color, const Through* through = nullptr) {
    std::vector<double> p;
    for (int k = 0; k < 8; ++k)
      for (int a = 0; a < 3; ++a) p.push_back((k >> a & 1) ? 1 : -1);
    return mesh(p, {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5}, to, half, color, through);
  }
  U sheet(V to, V half, V color, Through through) { return mesh({-1, -1, 0, 1, -1, 0, -1, 1, 0, 1, 1, 0}, {0, 1, 2, 2, 1, 3}, to, half, color, &through); }
  U mesh(const std::vector<double>& at, const std::vector<U>& triangles, V to, V size, V color, const Through* through) {
    flatbuffers::FlatBufferBuilder b;
    b.ForceDefaults(true);
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::finish(b, S::CreateMeshDataDirect(b, &at, nullptr, nullptr, &triangles))));
    S::SurfaceT s;
    s.source.Set(std::move(m)), s.double_sided = true, s.casts_shadows = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const auto n = add(std::move(k), 0, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(n, P::Translation, constant({to[0], to[1], to[2]})), base(n, P::Scale, constant({size[0], size[1], size[2]}));
    base(n, P::BaseColor, constant({color[0], color[1], color[2]})), base(n, P::Roughness, constant({1})), base(n, P::Specular, constant({0}));
    if (through) base(n, P::Translucency, constant({through->share})), base(n, P::TranslucentStraight, constant({through->straight})), base(n, P::TranslucentRoughness, constant({through->rough}));
    return n;
  }
  /// A sun that leans by `lean` radians to +x.
  void sun(double lux, double lean, double wide = .0093) {
    const auto s = light();
    pkg->composition->nodes[s]->kind.AsLight()->angular_size = float(wide);
    base(s, P::Illuminance, constant({lux})), base(s, P::Rotation, constant({0, std::sin(-lean / 2), 0, std::cos(-lean / 2)}));
  }
  void ball(V at, double lumens, double radius) {
    const auto s = light(0, S::LightKind::Ball);
    base(s, P::Translation, constant({at[0], at[1], at[2]})), base(s, P::Power, constant({lumens})), base(s, P::LampRadius, constant({radius}));
  }
  void panel(V at, double lumens, double side) {  // it shines down
    const auto s = light(0, S::LightKind::Rectangle);
    auto& of = *pkg->composition->nodes[s]->kind.AsLight();
    of.width = of.height = float(side);
    base(s, P::Translation, constant({at[0], at[1], at[2]})), base(s, P::Power, constant({lumens}));
  }
  std::shared_ptr<const scene::OpenedScene> open() {
    if (!t().root) t().root = frames(16);
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
};

using Picture = std::vector<std::uint8_t>;
constexpr U kWide = 320, kHigh = 180;
void keep(const Picture& p) {
  if (const char* to = std::getenv("PLD_SHEETS_PICTURES")) {  // a folder for all of them, as they are made, 320 x 180 RGBA
    static int count = 0;
    std::ofstream(std::string(to) + "/" + std::to_string(count++) + ".rgba", std::ios::binary).write(reinterpret_cast<const char*>(p.data()), std::streamsize(p.size()));
  }
}
Picture picture(gpu::Device& d, Still&& s, const std::string& passed = {}) {
  const auto scene = s.open();
  Picture out;
  if (!scene) return out;
  clear::test::ask({}, {}, {}, passed);
  sky::test::FramesAsk how{.width = kWide, .height = kHigh, .deliver = [&](U, std::span<const std::uint8_t> b) { out.assign(b.begin(), b.end()); }};
  const auto made = sky::test::make_frames(d, std::make_shared<source::SceneWorkers>(scene), {0}, how);
  clear::test::ask({});
  EXPECT_EQ(made.failure, "");
  const auto errors = d.errors(0).incidents;
  for (std::size_t k = 0; k < std::min<std::size_t>(errors.size(), 3); ++k) std::printf("[sheets] %s\n", errors[k].text.c_str());
  keep(out);
  return out;
}
Picture by_paths(gpu::Device& d, Still&& s, U samples) {
  const auto scene = s.open();
  Picture out;
  if (!scene) return out;
  traced::test::FramesAsk how{.width = kWide, .height = kHigh, .samples = samples, .deliver = [&](U, std::span<const std::uint8_t> b) { out.assign(b.begin(), b.end()); }};
  const auto made = traced::test::make_frames(d, std::make_shared<source::SceneWorkers>(scene), {0}, how);
  EXPECT_EQ(made.failure, "");
  keep(out);
  return out;
}
struct Off { double mean = 0, fine = 0, patch = 0, worst = 0; U pixels = 0; };
/// How far a picture is from another where `counts` says so, in codes: on the mean; by the pixel and over 4 x 4, root mean square; and the worst 8 x 8.
Off off(const Picture& got, const Picture& want, const std::function<bool(U, U)>& counts = [](U, U) { return true; }) {
  Off o;
  if (got.size() != std::size_t(kWide) * kHigh * 4 || want.size() != got.size()) { ADD_FAILURE() << "no picture"; return o; }
  for (const U side : {1u, 4u, 8u}) {
    double sum = 0, mean = 0;
    U n = 0;
    for (U y = 0; y + side <= kHigh; y += side)
      for (U x = 0; x + side <= kWide; x += side) {
        if (!counts(x, y) || !counts(x + side - 1, y + side - 1) || !counts(x, y + side - 1) || !counts(x + side - 1, y)) continue;
        for (U c = 0; c < 3; ++c) {
          double e = 0;
          for (U j = 0; j < side; ++j)
            for (U i = 0; i < side; ++i) { const std::size_t at = 4 * ((y + j) * kWide + x + i) + c; e += double(got[at]) - want[at]; }
          e /= side * side, sum += e * e, mean += e, ++n;
          if (side == 8) o.worst = std::max(o.worst, std::abs(e));
        }
      }
    if (!n) continue;
    if (side == 1) o.mean = mean / n, o.fine = std::sqrt(sum / n), o.pixels = n / 3;
    if (side == 4) o.patch = std::sqrt(sum / n);
  }
  return o;
}
void say(const std::string& what, const Off& o) { std::printf("[sheets] %-52s %+.2f codes on the mean, %.2f by the pixel, %.2f by 4 x 4, %.2f at worst, %u pixels\n", what.c_str(), o.mean, o.fine, o.patch, o.worst, o.pixels); }

// Under a sheet without an end the ground has the sheet's colour times the sun's light, however wide the sheet scatters it: what one place loses
// another sends.
TEST(SheetsGpu, UnderAWideSheetTheGroundHasItsColour) {
  PLD_SHEETS_OPEN(dev);
  const V color{.7, .3, .9};
  const auto ground = [](U, U y) { return y >= kHigh * 5 / 8; };
  const auto scene = [&](std::optional<Through> through, V light) {
    Still s({0, -4, 1.1}, .35);
    s.block({0, 0, -.5}, {200, 200, .5}, light), s.sun(3, .5);
    if (through) s.sheet({0, 0, 2.2}, {200, 200, 1}, color, *through);
    return s;
  };
  for (const double rough : {0., .15, .4, .7}) {
    const Off o = off(picture(*dev, scene(Through{1, 1, rough}, {.5, .5, .5})), picture(*dev, scene({}, {.35, .15, .45})), ground);
    say("a wide sheet, roughness " + std::to_string(rough).substr(0, 4), o);
    EXPECT_LE(std::abs(o.mean), 1) << rough;
    EXPECT_LE(o.patch, 1.5) << rough;
    EXPECT_LE(o.worst, 3) << rough;
  }
  // Half of it goes evenly to all sides instead, and is no lamp's light on the ground.
  const Off half = off(picture(*dev, scene(Through{.8, .5, 0}, {.5, .5, .5})), picture(*dev, scene({}, {.14, .06, .18})), ground);
  say("one that keeps the way of two fifths", half);
  EXPECT_LE(std::abs(half.mean), 1);
  EXPECT_TRUE(tk::noErrors(*dev));
}

/// Coloured panes over a pale floor with a post that stands in the light behind them.
Still panes(const std::string& lamp, double rough, double straight = 1) {
  Still s({0, -5.2, 2.6}, .5);
  s.block({0, 0, -.5}, {9, 9, .5}, {.8, .8, .8});
  const V colors[] = {{.9, .12, .1}, {.1, .3, .9}, {.95, .75, .1}, {.1, .7, .25}};
  for (int k = 0; k < 4; ++k) s.sheet({-1.95 + .62 * k, .3, 1.3}, {.29, .55, 1}, colors[k], {1, straight, rough});
  s.block({-1.6, .3, 1.75}, {.9, .05, .05}, {.2, .2, .2}), s.block({1.5, 1, .35}, {.3, .3, .35}, {.7, .7, .7});
  if (lamp == "sun") s.sun(3, .6);
  if (lamp == "ball") s.ball({-2, .3, 3.4}, 420, .06);
  if (lamp == "panel") s.panel({-1.8, .3, 3.2}, 320, .5);
  return s;
}

// A few rays and their neighbours' beside very many.
TEST(SheetsGpu, AFewRaysAreAsManyMore) {
  PLD_SHEETS_OPEN(dev);
  for (const char* lamp : {"sun", "ball", "panel"})
    for (const double rough : {0., .2, .5}) {
      const Off o = off(picture(*dev, panes(lamp, rough)), picture(*dev, panes(lamp, rough), "1024.0"));
      say(std::string(lamp) + ", roughness " + std::to_string(rough).substr(0, 4) + ", few beside many", o);
      EXPECT_LE(std::abs(o.mean), .5) << lamp << rough;
      EXPECT_LE(o.patch, 1.5) << lamp << rough;
      EXPECT_LE(o.worst, 6) << lamp << rough;
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// And those very many beside all the light there is, where hardly any goes further than once: the panes let the ground's own light out.
TEST(SheetsGpu, ItIsTheLightThatPathsFind) {
  PLD_SHEETS_OPEN(dev);
  for (const char* lamp : {"sun", "ball", "panel"})
    for (const double rough : {0., .2, .5}) {
      const Off o = off(picture(*dev, panes(lamp, rough), "1024.0"), by_paths(*dev, panes(lamp, rough), 4096));
      say(std::string(lamp) + ", roughness " + std::to_string(rough).substr(0, 4) + ", beside all the light", o);
      EXPECT_LE(std::abs(o.mean), 1.5) << lamp << rough;
      EXPECT_LE(o.patch, 3) << lamp << rough;
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A plate of polished metal that shows the floor with the light on it, and the panes from their other side.
TEST(SheetsGpu, AMirrorShowsItToo) {
  PLD_SHEETS_OPEN(dev);
  const auto scene = [](const char* lamp, double rough) {
    Still s = panes(lamp, rough);
    const U plate = s.block({0, 3.4, 1.7}, {3.2, .05, 1.7}, {.95, .95, .95});
    s.base(plate, P::Metalness, constant({1})), s.base(plate, P::Roughness, constant({.05}));
    return s;
  };
  // The plate stands in the picture's upper middle; under it lies the floor itself.
  const auto plate = [](U x, U y) { return x >= 60 && x < 260 && y >= 20 && y < 70; };
  for (const char* lamp : {"sun", "ball"})
    for (const double rough : {0., .5}) {
      const Off o = off(picture(*dev, scene(lamp, rough)), by_paths(*dev, scene(lamp, rough), 4096), plate);
      say(std::string(lamp) + ", roughness " + std::to_string(rough).substr(0, 4) + ", in a mirror beside all the light", o);
      EXPECT_LE(std::abs(o.mean), 2.5) << lamp << rough;
      EXPECT_LE(o.patch, 6) << lamp << rough;
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::sheets::test
