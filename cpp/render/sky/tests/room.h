// A room for the tests of what comes to its surfaces by rays, and its pictures through the frame loop.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "frames.h"
#include "palladion/gpu/testkit.h"
#include "surfaces_here.h"
#include "table_build.h"

#define PLD_MIRROR_OPEN(dev)                        \
  gpu::DeviceOptions dev##Options = tk::options();  \
  dev##Options.rays = true;                         \
  PLD_GPU_OPEN(dev, dev##Options);                  \
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts()); \
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone"; \
  if (const auto why = view3d::test::surfaces_refusal(*dev); !why.empty()) GTEST_SKIP() << why;


namespace palladion::render::sky::test {
namespace tk = gpu::testkit;
using eval::test::constant;
using P = schema::PropertyId;
namespace S = schema;
using V = std::array<double, 3>;

/// A floor, which the camera, along -z, sees from above; and what stands about it.
struct Room : eval::test::Rows {
  static constexpr double kFloor = -.6;
  std::uint32_t block(V at, V half, V color, double metal, double rough, V glow = {}, std::uint32_t parent = 0) {
    std::vector<double> p;
    for (int k = 0; k < 8; ++k)
      for (int a = 0; a < 3; ++a) p.push_back((k >> a & 1) ? 1 : -1);
    const std::vector<std::uint32_t> t{0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
    return thing(eval::test::mesh_data(p, t), at, half, color, metal, rough, glow, parent);
  }
  /// A rod about y, `thick` from its middle, of `sides` flat sides that are shaded as if it were round.
  std::uint32_t rod(V at, double thick, double half, V color, double metal, double rough, std::uint32_t sides) {
    std::vector<double> p, n;
    std::vector<std::uint32_t> t;
    for (std::uint32_t k = 0; k < sides; ++k)
      for (const double y : {-1., 1.}) {
        const double turn = 2 * M_PI * k / sides;
        p.insert(p.end(), {std::cos(turn), y, std::sin(turn)}), n.insert(n.end(), {std::cos(turn), 0, std::sin(turn)});
        const std::uint32_t here = 2 * k, next = 2 * ((k + 1) % sides);
        if (y > 0) t.insert(t.end(), {here, here + 1, next, next, here + 1, next + 1});
      }
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    return thing(eval::test::finish(fbb, S::CreateMeshDataDirect(fbb, &p, &n, nullptr, &t)), at, {thick, half, thick}, color, metal, rough, {}, 0);
  }
  std::uint32_t thing(std::vector<std::uint8_t> mesh, V at, V half, V color, double metal, double rough, V glow, std::uint32_t parent) {
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(std::move(mesh)));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const auto n = add(std::move(k), parent, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(n, P::Translation, constant({at[0], at[1], at[2]})), base(n, P::Scale, constant({half[0], half[1], half[2]}));
    base(n, P::BaseColor, constant({color[0], color[1], color[2]})), base(n, P::Metalness, constant({metal})), base(n, P::Roughness, constant({rough}));
    if (glow != V{}) base(n, P::Emission, constant({glow[0], glow[1], glow[2]}));
    return n;
  }
  std::uint32_t floor(double rough, double wide = 6) { return block({0, kFloor - .5, 0}, {wide, .5, 6}, {1, 1, 1}, 1, rough); }
  /// Three blocks, each of its own colour and glow: things of their own, or copies of one.
  void three(bool copies) {
    const V half{.35, .3, .3};
    const std::vector<double> at{-1.4, -.1, 0, 0, -.1, -.3, 1.4, -.1, .2};
    const std::vector<float> colour{.8f, .1f, .1f, .1f, .6f, .2f, .2f, .3f, .9f}, glow{.6f, .12f, .06f, 0, 0, 0, .05f, .1f, .6f};
    const auto of = [](const auto& v, std::size_t k) { return V{double(v[3 * k]), double(v[3 * k + 1]), double(v[3 * k + 2])}; };
    if (!copies) {
      for (std::size_t k = 0; k < 3; ++k) block(of(at, k), half, of(colour, k), 0, 1, of(glow, k));
      return;
    }
    const auto rows = table(3);
    column(rows, "at", eval::test::Kind::Place, 3, S::ColumnSource::Sampled);
    constants(rows, "colour", eval::test::Kind::Color, 3, colour), constants(rows, "glow", eval::test::Kind::Color, 3, glow);
    for (int k = 0; k < 4; ++k) samples(rows, {at});
    S::CopiesT c;
    c.table = rows, c.place = 0;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    const auto n = block({}, half, {1, 1, 1}, 0, 1, {}, add(std::move(k), 0, "Copies"));
    auto& has = pkg->composition->nodes[n]->properties;
    std::erase_if(has, [](const auto& p) { return p->id == P::BaseColor; });
    const auto read = [&](std::uint32_t of_, std::uint32_t part) { return b.column(reads(rows, of_, part)).id; };
    base(n, P::BaseColor, eval::test::expr({read(1, 0), read(1, 1), read(1, 2)})), base(n, P::Emission, eval::test::expr({read(2, 0), read(2, 1), read(2, 2)}));
  }
  /// `even`: with a clear sky and a fill.
  explicit Room(bool even, double ev = 0, double angle = std::atan(1)) {
    const auto eye = camera();
    base(eye, P::Translation, constant({0, .4, 6})), base(eye, P::ExposureEv100, constant({ev})), base(eye, P::VerticalFov, constant({angle}));
    if (!even) return;
    const auto sky = light(0, S::LightKind::Sky), fill = light(0, S::LightKind::Fill);
    base(sky, P::LightColor, constant({.4, .6, 1})), base(sky, P::HorizonColor, constant({.4, .5, .6})), base(sky, P::GroundColor, constant({.3, .3, .3}));
    base(sky, P::Illuminance, constant({.6})), base(fill, P::Illuminance, constant({.2}));
  }
  explicit Room(double ev = 0, double angle = std::atan(1)) : Room(true, ev, angle) {}
  /// The same light from every side.
  void grey() {
    const auto sky = light(0, S::LightKind::Sky);
    for (const P of : {P::LightColor, P::HorizonColor, P::GroundColor}) base(sky, of, constant({.3, .3, .3}));
    base(sky, P::Illuminance, constant({.6}));
  }
  /// That sky seen straight, where nothing else stands: a view of itself draws none.
  void behind_all() { block({0, 0, -30}, {40, 40, .1}, {0, 0, 0}, 0, 1, {.18, .18, .18}); }
  /// A sky that is a picture, with the light that comes along each way.
  template <typename Of>
  void sky(Of of, std::uint32_t high = 128) {
    std::vector<std::uint16_t> texels;
    const auto half = [](double v) {
      int e = 0;
      const double m = std::frexp(v, &e);
      return std::uint16_t((e + 14) << 10 | int((2 * m - 1) * 1024));
    };
    for (std::uint32_t y = 0; y < high; ++y)
      for (std::uint32_t x = 0; x < 2 * high; ++x) {
        const double az = std::numbers::pi * ((x + .5) / high - 1), down = std::numbers::pi * (y + .5) / high;
        for (const double v : of(V{std::sin(az) * std::sin(down), std::cos(az) * std::sin(down), std::cos(down)})) texels.push_back(half(v));
      }
    const auto n = light(0, S::LightKind::Environment);
    pkg->composition->nodes[n]->kind.AsLight()->picture = std::make_unique<S::ResourceRef>(ref(eval::test::half_data(2 * high, high, texels)));
    base(n, P::LightColor, constant({1, 1, 1})), base(n, P::Illuminance, constant({1}));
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
inline constexpr V kGlow{.6, .12, .06};
using Picture = std::vector<std::uint8_t>;
inline constexpr std::uint32_t kWide = 320, kHigh = 180;
inline Picture picture(gpu::Device& d, const std::shared_ptr<const scene::OpenedScene>& scene, const std::string& mirror = {}, std::uint32_t wide = kWide, std::uint32_t high = kHigh, const std::string& gather = {}) {
  Picture out;
  FramesAsk ask{.width = wide, .height = high, .deliver = [&](std::uint32_t, std::span<const std::uint8_t> b) { out.assign(b.begin(), b.end()); }};
  ask.mirror = mirror, ask.gather = gather;
  const FramesMade made = make_frames(d, std::make_shared<source::SceneWorkers>(scene), {0}, ask);
  EXPECT_EQ(made.failure, "");
  const auto errors = d.errors(0).incidents;
  for (std::size_t k = 0; k < std::min<std::size_t>(errors.size(), 3); ++k) std::printf("[mirror] %s\n", errors[k].text.c_str());
  return out;
}

/// Ground to the horizon, whose corners stand by floats that are worth millimetres, against a yard of the same: `ask` makes the picture of
/// a scene. Slabs of 10, 3 and 1 cm that glow stand on it, before a grey sky. Of the picture below the yard's end: how many pixels show
/// a slab's light on the yard's own ground, and how many are another colour on the wide one.
struct OnWideLand {
  std::uint32_t red = 0, other = 0, all = 0;
};
template <typename Ask>
OnWideLand on_wide_land(double metal, double rough, V color, Ask ask, int by = 16) {
  std::array<Picture, 2> shown;
  for (const bool wide : {false, true}) {
    Room room(false);
    room.grey();
    const double half = wide ? 6e4 : 30;
    room.block({0, Room::kFloor - .5, -.8 * half}, {half, .5, half}, color, metal, rough);
    for (int k = 0; k < 3; ++k) {
      const double high = std::array{.1, .03, .01}[std::size_t(k)];
      room.block({.7 * (k - 1), Room::kFloor + high / 2, 2.4}, {.25, high / 2, .25}, {.1, .1, .1}, 0, 1, {2, .3, .1});
    }
    const auto scene = room.open();
    if (!scene) return {};
    shown[wide] = ask(scene);
  }
  OnWideLand o;
  if (shown[0].size() != std::size_t(kWide) * kHigh * 4 || shown[1].size() != shown[0].size()) return o;
  for (std::size_t k = std::size_t(kHigh * 2 / 3) * kWide; k < std::size_t(kHigh) * kWide; ++k) {
    int most = 0;
    for (std::size_t c = 0; c < 3; ++c) most = std::max(most, std::abs(int(shown[0][4 * k + c]) - shown[1][4 * k + c]));
    ++o.all, o.other += most > by, o.red += shown[0][4 * k] > shown[0][4 * k + 2] + 12;
  }
  return o;
}

}  // namespace palladion::render::sky::test
