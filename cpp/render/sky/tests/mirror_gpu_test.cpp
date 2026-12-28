// What polished things mirror of those about them, through the frame loop: where a mirror shows a thing stands the picture of
// that thing drawn there; with nothing in the way nothing changes; few rays come out as many do; and a frame is the same
// bytes whoever draws it.
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>

#include "frames.h"
#include "palladion/gpu/testkit.h"
#include "surfaces_here.h"
#include "table_build.h"

namespace palladion::render::sky::test {
namespace {
namespace tk = gpu::testkit;
using eval::test::constant;
using P = schema::PropertyId;
namespace S = schema;
using V = std::array<double, 3>;

#define PLD_MIRROR_OPEN(dev)                        \
  gpu::DeviceOptions dev##Options = tk::options();  \
  dev##Options.rays = true;                         \
  PLD_GPU_OPEN(dev, dev##Options);                  \
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts()); \
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone"; \
  if (const auto why = view3d::test::surfaces_refusal(*dev); !why.empty()) GTEST_SKIP() << why;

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
  /// A rod about y, or one that `lies` along x, `thick` from its middle, of `sides` flat sides that are shaded as if it were round.
  std::uint32_t rod(V at, double thick, double half, V color, double metal, double rough, std::uint32_t sides, bool lies = false) {
    std::vector<double> p, n;
    std::vector<std::uint32_t> t;
    for (std::uint32_t k = 0; k < sides; ++k)
      for (const double y : {-1., 1.}) {
        const double turn = 2 * M_PI * k / sides;
        if (lies) p.insert(p.end(), {y, std::sin(turn), std::cos(turn)}), n.insert(n.end(), {0, std::sin(turn), std::cos(turn)});
        else p.insert(p.end(), {std::cos(turn), y, std::sin(turn)}), n.insert(n.end(), {std::cos(turn), 0, std::sin(turn)});
        const std::uint32_t here = 2 * k, next = 2 * ((k + 1) % sides);
        if (y > 0) t.insert(t.end(), {here, here + 1, next, next, here + 1, next + 1});
      }
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    return thing(eval::test::finish(fbb, S::CreateMeshDataDirect(fbb, &p, &n, nullptr, &t)), at, lies ? V{half, thick, thick} : V{thick, half, thick}, color, metal, rough, {}, 0);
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
constexpr V kGlow{.6, .12, .06};
using Picture = std::vector<std::uint8_t>;
constexpr std::uint32_t kWide = 320, kHigh = 180;
Picture picture(gpu::Device& d, const std::shared_ptr<const scene::OpenedScene>& scene, const std::string& mirror = {}, std::uint32_t wide = kWide, std::uint32_t high = kHigh) {
  Picture out;
  FramesAsk ask{.width = wide, .height = high, .deliver = [&](std::uint32_t, std::span<const std::uint8_t> b) { out.assign(b.begin(), b.end()); }};
  ask.mirror = mirror;
  const FramesMade made = make_frames(d, std::make_shared<source::SceneWorkers>(scene), {0}, ask);
  EXPECT_EQ(made.failure, "");
  const auto errors = d.errors(0).incidents;
  for (std::size_t k = 0; k < std::min<std::size_t>(errors.size(), 3); ++k) std::printf("[mirror] %s\n", errors[k].text.c_str());
  return out;
}
const std::string kMany = mirror_group(kMirrorQualities[3]);

TEST(MirrorGpu, AMirrorShowsAThingAsItStandsBehindIt) {
  PLD_MIRROR_OPEN(dev);
  Room room, behind;
  room.floor(.02), room.block({-.8, -.1, 0}, {.6, .3, .3}, {0, 0, 0}, 0, 1, kGlow);
  behind.block({-.8, 2 * Room::kFloor + .1, 0}, {.6, .3, .3}, {0, 0, 0}, 0, 1, kGlow);
  const auto shown = room.open(), there = behind.open();
  ASSERT_TRUE(shown && there);
  const Picture got = picture(*dev, shown), want = picture(*dev, there);
  ASSERT_EQ(got.size(), std::size_t(kWide) * kHigh * 4);
  ASSERT_EQ(want.size(), got.size());
  const auto red = [&](std::size_t x, std::size_t y) { const auto* p = &want[4 * (y * kWide + x)]; return p[0] > p[2] + 60; };
  std::uint32_t pixels = 0;
  int worst = 0;
  double all = 0;
  for (std::size_t y = 2; y + 2 < kHigh; ++y)
    for (std::size_t x = 2; x + 2 < kWide; ++x) {
      bool inside = true;
      for (int j = -2; j <= 2; ++j)
        for (int i = -2; i <= 2; ++i) inside = inside && red(x + std::size_t(i), y + std::size_t(j));
      if (!inside) continue;
      ++pixels;
      for (std::size_t c = 0; c < 3; ++c) {
        const int off = std::abs(int(got[4 * (y * kWide + x) + c]) - int(want[4 * (y * kWide + x) + c]));
        worst = std::max(worst, off), all += off / 3.;
      }
    }
  std::printf("[mirror] %u pixels of the thing, %.2f codes apart, %d at worst\n", pixels, all / pixels, worst);
  EXPECT_GT(pixels, 300u);
  EXPECT_LE(all / pixels, 1.5);
  EXPECT_LE(worst, 25) << "a ray far out on the lobe passes the thing now and then";
  EXPECT_TRUE(tk::noErrors(*dev));
}

// How far `got` is from `want` where `want` has an edge: a pixel that differs from one of the four about it.
struct Apart {
  double codes = 0;
  int worst = 0;
  std::uint32_t pixels = 0;
};
Apart at_edges(const Picture& got, const Picture& want) {
  Apart o;
  const auto of = [](const Picture& p, std::size_t x, std::size_t y, std::size_t c) { return int(p[4 * (y * kWide + x) + c]); };
  for (std::size_t y = 1; y + 1 < kHigh; ++y)
    for (std::size_t x = 1; x + 1 < kWide; ++x) {
      int step = 0, off = 0;
      for (std::size_t c = 0; c < 3; ++c) {
        const int w = of(want, x, y, c);
        for (const int other : {of(want, x - 1, y, c), of(want, x + 1, y, c), of(want, x, y - 1, c), of(want, x, y + 1, c)}) step = std::max(step, std::abs(other - w));
        off = std::max(off, std::abs(of(got, x, y, c) - w));
      }
      if (step < 30) continue;
      ++o.pixels, o.codes += double(off) * off, o.worst = std::max(o.worst, off);
    }
  o.codes = std::sqrt(o.codes / std::max(o.pixels, 1u));
  return o;
}

constexpr std::size_t kAbove = std::size_t(kWide) * (kHigh * 3 / 5) * 4;  // what of the picture isn't floor

// Rays thrown one by one would draw it in dots.
TEST(MirrorGpu, AnEdgeInAFlatMirrorIsAsCleanAsOneSeenStraight) {
  PLD_MIRROR_OPEN(dev);
  Room room(false), behind(false);
  room.grey(), behind.grey(), behind.behind_all();
  room.floor(.02, 30), room.block({-.8, -.1, 0}, {.6, .3, .3}, {0, 0, 0}, 0, 1, kGlow);
  behind.block({-.8, 2 * Room::kFloor + .1, 0}, {.6, .3, .3}, {0, 0, 0}, 0, 1, kGlow);
  const auto shown = room.open(), there = behind.open();
  ASSERT_TRUE(shown && there);
  Picture got = picture(*dev, shown), want = picture(*dev, there);
  ASSERT_EQ(got.size(), std::size_t(kWide) * kHigh * 4);
  ASSERT_EQ(want.size(), got.size());
  for (Picture* p : {&got, &want}) std::fill_n(p->begin(), kAbove, 0);
  const Apart is = at_edges(got, want);
  std::printf("[mirror] at the edges of a thing: %u pixels, %.2f codes apart, %d at worst\n", is.pixels, is.codes, is.worst);
  EXPECT_GT(is.pixels, 60u);
  // The block's left side covers .36 of a pixel. The mirror shows .34 of it, by its eight places; the view itself, which clears its edges
  // by area, .22. That is 14 of these codes, and the 54th without the light that is kept is 17.6 apart.
  EXPECT_LE(is.codes, 18.);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A mirror shows a pane, by its own light and by what is seen through it, as the pane is seen.
TEST(MirrorGpu, AMirrorShowsAPaneAndWhatIsBehindIt) {
  PLD_MIRROR_OPEN(dev);
  Room room(false), behind(false);
  room.grey(), behind.grey(), behind.behind_all();
  room.floor(.02, 30);
  for (const auto& [to, up] : {std::pair{&room, -.1}, std::pair{&behind, 2 * Room::kFloor + .1}}) {
    const auto pane = to->block({-.6, up, .4}, {.5, .3, .02}, {0, 0, 0}, 0, 1, {.05, .3, .5});
    to->base(pane, P::Opacity, constant({.5}));
    to->block({-.3, up, -.6}, {.5, .2, .1}, {0, 0, 0}, 0, 1, kGlow);
  }
  const auto shown = room.open(), there = behind.open();
  ASSERT_TRUE(shown && there);
  constexpr std::uint32_t wide = kWide / 2, high = kHigh / 2;  // on a processor's driver what goes through a pane takes long
  const Picture got = picture(*dev, shown, {}, wide, high), want = picture(*dev, there, {}, wide, high);
  ASSERT_EQ(got.size(), std::size_t(wide) * high * 4);
  ASSERT_EQ(want.size(), got.size());
  // By what shows there: the pane alone, the pane before the block, the block alone.
  struct Kind {
    std::uint32_t pixels = 0;
    std::array<double, 3> off{};
  };
  std::map<std::array<int, 3>, Kind> kinds;
  for (std::size_t k = kAbove / 4; k < want.size(); k += 4) {
    const std::array<int, 3> w{want[k], want[k + 1], want[k + 2]};
    auto& kind = kinds[w];
    ++kind.pixels;
    for (std::size_t c = 0; c < 3; ++c) kind.off[c] += int(got[k + c]) - w[c];
  }
  std::uint32_t seen = 0;
  for (const auto& [w, kind] : kinds) {
    if (kind.pixels < 30 || w[0] == w[2]) continue;
    ++seen;
    std::printf("[mirror] %3d %3d %3d on %u pixels: off by", w[0], w[1], w[2], kind.pixels);
    for (const double off : kind.off) {
      std::printf(" %.2f", off / kind.pixels);
      EXPECT_LE(std::abs(off / kind.pixels), 2.);
    }
    std::printf("\n");
  }
  EXPECT_GE(seen, 3u);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A lamp seen three pixels wide comes to the eye by a soft ball in the air where the finish spreads its light (scene/description.h,
// Material::in_air): as bright as the thing itself, a box or a plate that faces the camera, and the floor mirrors that as before.
TEST(MirrorGpu, ASmallLampIsMirroredAsItIs) {
  PLD_MIRROR_OPEN(dev);
  struct Form {
    const char* name;
    double deep, turned;  // half way through, and about the vertical, radians
  };
  for (const Form& form : {Form{"a box", .0035, 0}, Form{"a box, one edge ahead", .0035, .785398}, Form{"a plate", 0, 0}}) {
    SCOPED_TRACE(form.name);
    Picture of[2];
    for (const bool spreads : {false, true}) {
      Room room(4., 2 * std::atan(.2));
      room.floor(.02);
      room.base(room.block({0, -.5, 0}, {.0035, .0035, form.deep}, {0, 0, 0}, 0, 1, {9, 6, 4}), P::Rotation, constant({0, std::sin(form.turned / 2), 0, std::cos(form.turned / 2)}));
      room.base(room.picture_finish(), spreads ? P::Bloom : P::Contrast, constant({spreads ? .06 : 1.}));
      const auto scene = room.open();
      ASSERT_TRUE(scene);
      ir::Diagnostics d;
      scene::Worker w(scene);
      const auto told = w.describe(0, {1}, d);
      ASSERT_TRUE(told);
      ASSERT_EQ(told->scene3->densities.size(), spreads ? 1u : 0u);
      of[spreads] = picture(*dev, scene, kMany, 320, 1080);
      ASSERT_EQ(of[spreads].size(), 320u * 1080 * 4);
    }
    // The lamp's own place, and its image's, which is as far under the floor as the lamp is above. What lies beside is the wide glow's.
    const auto light = [&](const Picture& p, std::size_t row) {
      double all = 0;
      const auto shown = [&](std::size_t x, std::size_t y) { return std::pow(p[4 * (y * 320 + x)] / 255., 2.2); };
      for (std::size_t y = row - 10; y < row + 10; ++y)
        for (std::size_t x = 150; x < 170; ++x) all += shown(x, y) - .5 * (shown(148, y) + shown(171, y));
      return all;
    };
    const double seen[2] = {light(of[0], 945), light(of[1], 945)}, mirrored[2] = {light(of[0], 1035), light(of[1], 1035)};
    std::printf("[mirror] %s, a small lamp as itself and by a ball: %.2f and %.2f pixels of white, in the mirror %.2f and %.2f\n", form.name, seen[0], seen[1], mirrored[0], mirrored[1]);
    EXPECT_GT(seen[0], 1);
    EXPECT_NEAR(seen[1] / seen[0], 1, .35);
    EXPECT_GT(mirrored[0], .4);
    EXPECT_NEAR(mirrored[1] / mirrored[0], 1, .15);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A panel behind a box, over a polished floor: the floor shows the box, and all of the panel beside it, wherever the panel's light
// comes past the box to that place of the floor or not.
TEST(MirrorGpu, AThingHidesALampWhereTheMirrorShowsThatThing) {
  PLD_MIRROR_OPEN(dev);
  constexpr double kBox = -1, kPanel = -5;
  Picture of[2];
  for (const bool hides : {false, true}) {
    Room room;
    room.floor(.02);
    if (hides) room.block({0, -.1, kBox}, {.4, .5, .05}, {0, 0, 0}, 0, 1);
    const auto lamp = room.light(0, S::LightKind::Rectangle);
    auto& l = *room.pkg->composition->nodes[lamp]->kind.AsLight();
    l.width = 3, l.height = 1, l.two_sided = true, l.casts_shadows = true;
    room.base(lamp, P::Power, constant({9})), room.base(lamp, P::Translation, constant({0, .6, kPanel})), room.base(lamp, P::LightColor, constant({1, 1, 1}));
    const auto scene = room.open();
    ASSERT_TRUE(scene);
    of[hides] = picture(*dev, scene);
    ASSERT_EQ(of[hides].size(), std::size_t(kWide) * kHigh * 4);
  }
  double open = 0, off = 0, dark = 0;
  std::uint32_t beside = 0, behind = 0;
  for (std::size_t y = 0; y < kHigh; ++y)
    for (std::size_t x = 0; x < kWide; ++x) {
      const double half = std::tan(std::atan(1) / 2) / (kHigh / 2.), to[2] = {(x + .5 - kWide / 2.) * half, (kHigh / 2. - y - .5) * half};
      if (to[1] >= 0) continue;
      const double far = (.4 - Room::kFloor) / -to[1], z = 6 - far, up = -to[1];
      if (z < kBox + .3) continue;
      const auto across = [&](double at) { return to[0] * (6 - at); };
      const auto high = [&](double at) { return Room::kFloor + (z - at) * up; };
      if (std::abs(across(kPanel)) > 1.4 || std::abs(high(kPanel) - .6) > .42) continue;
      const int lit = of[0][4 * (y * kWide + x) + 1], now = of[1][4 * (y * kWide + x) + 1];
      if (std::abs(across(kBox)) < .33 && high(kBox) < .33) ++behind, dark += now;
      if (std::abs(across(kBox)) > .48) ++beside, open += lit, off += std::abs(lit - now);
    }
  std::printf("[mirror] a panel in a floor: %.1f codes; beside the box before it %.2f off (%u pixels); where the floor shows the box %.2f (%u)\n", open / beside, off / beside, beside, dark / behind, behind);
  ASSERT_GT(beside, 300u);
  ASSERT_GT(behind, 300u);
  EXPECT_GT(open / beside, 100);
  EXPECT_LE(off / beside, 2);
  EXPECT_LE(dark / behind, 12) << "the box sends the sky's light on";
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Metal rods about two pixels wide that lie between a floor and a ceiling of wood, with a blue sky all about: the sky that such a rod mirrors
// is another at each of its places in a pixel, and the wood shuts out the most of it. It sends light of the same colour as in a picture
// four times as large, but for some hundredths more of the sky's blue, and about as much.
TEST(MirrorGpu, ARodOfTwoPixelsHasTheColourOfALargeOne) {
  PLD_MIRROR_OPEN(dev);
  constexpr V kWood{.8, .45, .15};
  constexpr double kAt[] = {-.44, -.22, 0, .22, .44}, kThick[] = {.02, .025, .03, .04, .05};
  Room room;
  room.block({0, Room::kFloor - .1, 0}, {6, .1, 3}, kWood, 0, 1), room.block({0, 1.5, 0}, {6, .1, 3}, kWood, 0, 1);
  for (int k = 0; k < 5; ++k) room.rod({0, .4 + kAt[k], 0}, kThick[k], 2, {.9, .9, .9}, 1, .3, 24, true);
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  constexpr std::uint32_t kMore = 4;
  const Picture small = picture(*dev, scene), large = picture(*dev, scene, {}, kMore * kWide, kMore * kHigh);
  ASSERT_EQ(small.size(), std::size_t(kWide) * kHigh * 4);
  ASSERT_EQ(large.size(), std::size_t(kWide) * kHigh * 4 * kMore * kMore);
  const double pixel = 6 * std::tan(std::atan(1) / 2) / (kHigh / 2.);
  const auto sent = [](std::uint8_t code) { return std::pow(code / 255., 2.2); };  // about: nothing else is behind them
  for (int k = 0; k < 5; ++k) {
    const int middle = int(std::floor(kHigh / 2. - kAt[k] / pixel)), half = int(kThick[k] / pixel) + 2;
    double is[3] = {}, want[3] = {};
    for (int y = middle - half; y <= middle + half; ++y)
      for (std::uint32_t x = kWide / 2 - 40; x < kWide / 2 + 40; ++x)
        for (std::size_t c = 0; c < 3; ++c) {
          is[c] += sent(small[4 * (std::size_t(y) * kWide + x) + c]);
          for (std::uint32_t j = 0; j < kMore; ++j)
            for (std::uint32_t i = 0; i < kMore; ++i) want[c] += sent(large[4 * ((std::size_t(y) * kMore + j) * kMore * kWide + std::size_t(x) * kMore + i) + c]) / double(kMore * kMore);
        }
    const double all = is[0] + is[1] + is[2], wanted = want[0] + want[1] + want[2];
    std::printf("[mirror] a rod %.1f pixels wide: %.2f of the light; red %.3f for %.3f, green %.3f for %.3f, blue %.3f for %.3f\n", 2 * kThick[k] / pixel, all / wanted, is[0] / all, want[0] / wanted,
                is[1] / all, want[1] / wanted, is[2] / all, want[2] / wanted);
    EXPECT_NEAR(all / wanted, 1, .3) << k;
    for (std::size_t c = 0; c < 3; ++c) EXPECT_NEAR(is[c] / all, want[c] / wanted, .07) << k << " " << c;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(MirrorGpu, EachCopyIsMirroredWithItsOwnLook) {
  PLD_MIRROR_OPEN(dev);
  Room things, copies;
  things.floor(.05), things.three(false), copies.floor(.05), copies.three(true);
  const auto as_things = things.open(), as_copies = copies.open();
  ASSERT_TRUE(as_things && as_copies);
  const Picture want = picture(*dev, as_things), got = picture(*dev, as_copies);
  ASSERT_EQ(got.size(), std::size_t(kWide) * kHigh * 4);
  ASSERT_EQ(want.size(), got.size());
  double all = 0;
  int worst = 0;
  for (std::size_t k = 0; k < got.size(); ++k) {
    const int off = std::abs(int(got[k]) - int(want[k]));
    worst = std::max(worst, off), all += off;
  }
  std::printf("[mirror] copies beside things: %.4f codes apart, %d at worst\n", all / double(got.size()), worst);
  EXPECT_LT(all / double(got.size()), .05);
  EXPECT_LE(worst, 24) << "a ray at the edge of a thing goes past it in one of the two";
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(MirrorGpu, WithNothingInTheWayTheRaysChangeNothing) {
  PLD_MIRROR_OPEN(dev);
  Room room;
  room.floor(.2);
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  const Picture few = picture(*dev, scene);
  EXPECT_FALSE(few.empty());
  EXPECT_EQ(few, picture(*dev, scene, kMany));
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Where nothing stands in the way, a polished floor shows the sky's picture as it stands beneath it, turned upside down.
TEST(MirrorGpu, AMirrorShowsTheSkysPicture) {
  PLD_MIRROR_OPEN(dev);
  const auto of = [](V d) { return V{.35 + .25 * d[0], .35 + .2 * std::sin(6 * d[1] + 2 * d[0]), .35 + .25 * d[2]}; };
  Room room(false), behind(false);
  room.floor(.02), room.sky(of);
  behind.block({0, 0, 20}, {.1, .1, .1}, {1, 1, 1}, 0, 1), behind.sky([&](V d) { return of({d[0], -d[1], d[2]}); });
  const auto shown = room.open(), there = behind.open();
  ASSERT_TRUE(shown && there);
  const Picture got = picture(*dev, shown), want = picture(*dev, there);
  ASSERT_EQ(got.size(), std::size_t(kWide) * kHigh * 4);
  ASSERT_EQ(want.size(), got.size());
  double all = 0;
  int worst = 0;
  std::uint32_t pixels = 0;
  std::array<int, 2> range{255, 0};
  for (std::size_t y = kHigh * 3 / 4; y < kHigh; ++y)
    for (std::size_t x = kWide / 4; x < kWide * 3 / 4; ++x, ++pixels)
      for (std::size_t c = 0; c < 3; ++c) {
        const int g = got[4 * (y * kWide + x) + c], w = want[4 * (y * kWide + x) + c];
        worst = std::max(worst, std::abs(g - w)), all += std::abs(g - w) / 3., range = {std::min(range[0], w), std::max(range[1], w)};
      }
  std::printf("[mirror] the sky's picture: %.2f codes apart, %d at worst, of codes %d to %d\n", all / pixels, worst, range[0], range[1]);
  EXPECT_GT(range[1] - range[0], 40);
  EXPECT_LE(all / pixels, 1.);
  EXPECT_LE(worst, 4);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// And a dull one shows it blurred, by few rays as by many, though a window in it is much brighter than what is about it.
TEST(MirrorGpu, FewRaysShowASkysPictureAsManyDo) {
  PLD_MIRROR_OPEN(dev);
  for (const double rough : {.1, .3, .6}) {
    Room room(false);
    room.floor(rough), room.block({1, .1, .5}, {.4, .6, .4}, {.1, .3, .6}, 0, .3);
    room.sky([](V d) { return d[1] > .2 && std::abs(d[0]) < .3 && std::abs(d[2]) < .3 ? V{6, 5.5, 5} : V{.2, .25, .3}; });
    const auto scene = room.open();
    ASSERT_TRUE(scene);
    const Picture many = picture(*dev, scene, kMany), few = picture(*dev, scene);
    ASSERT_EQ(few.size(), std::size_t(kWide) * kHigh * 4);
    double all = 0;
    int worst = 0;
    for (std::size_t k = 0; k < few.size(); ++k) all += std::pow(double(few[k]) - many[k], 2), worst = std::max(worst, std::abs(int(few[k]) - many[k]));
    std::printf("[mirror] a sky's picture, roughness %.1f: %.2f codes, %d at worst\n", rough, std::sqrt(all / double(few.size())), worst);
    EXPECT_LE(std::sqrt(all / double(few.size())), 1.5);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A dull mirror of a bright thing and a dark one, on which a lamp's shadow lies.
TEST(MirrorGpu, FewRaysShowWhatManyDo) {
  PLD_MIRROR_OPEN(dev);
  Room room;
  room.floor(.3), room.block({-1, .1, 0}, {.5, .4, .4}, {0, 0, 0}, 0, 1, kGlow), room.block({1, .1, .5}, {.4, .6, .4}, {.1, .3, .6}, 0, .3), room.block({0, .4, -2}, {.3, .9, .3}, {.9, .7, .3}, 1, .2);
  room.base(room.light(), P::Illuminance, constant({1}));
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  const Picture many = picture(*dev, scene, kMany);
  ASSERT_FALSE(many.empty());
  // Grain that is as fine as a pixel, and what is left of it over 8 x 8, where it would be a patch.
  const auto off = [&](const Picture& p) {
    double fine = 0, patch = 0, worst = 0;
    std::size_t at_x = 0, at_y = 0;
    std::uint32_t blocks = 0;
    for (std::size_t y = 0; y + 8 <= kHigh; y += 8)
      for (std::size_t x = 0; x + 8 <= kWide; x += 8) {
        double sum[3]{};
        for (std::size_t j = 0; j < 8; ++j)
          for (std::size_t i = 0; i < 8; ++i)
            for (std::size_t c = 0; c < 3; ++c) {
              const std::size_t at = 4 * ((y + j) * kWide + x + i) + c;
              const double e = double(p[at]) - many[at];
              sum[c] += e, fine += e * e;
            }
        for (const double s : sum) {
          patch += s * s / 4096;
          if (std::abs(s) / 64 > worst) worst = std::abs(s) / 64, at_x = x, at_y = y;
        }
        ++blocks;
      }
    return std::array{std::sqrt(fine / (192. * blocks)), std::sqrt(patch / (3. * blocks)), worst, double(at_x), double(at_y)};
  };
  for (const auto& [how, quality, fine, patch, worst] : {std::tuple{"a film's", 0, 1.3, .8, 10.}, {"a still picture's", 1, 1.3, .8, 10.}, {"a quick look's", 2, 1.5, 1., 12.}}) {
    const auto [f, p, w, x, y] = off(picture(*dev, scene, mirror_group(kMirrorQualities[quality])));
    std::printf("[mirror] %-18s %.2f codes by the pixel, %.2f by 8 x 8, %.2f at worst at %.0f, %.0f\n", how, f, p, w, x, y);
    EXPECT_LE(f, fine) << how;
    EXPECT_LE(p, patch) << how;
    EXPECT_LE(w, worst) << how;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Of a larger picture one place in several pixels sends rays, and those between take theirs of the places about them. Where a thing
// stands on what mirrors it, some of those have met it close by and some have met nothing: no place's own pixel stands out for that.
TEST(MirrorGpu, NoPixelStandsOutFromAllAboutIt) {
  PLD_MIRROR_OPEN(dev);
  Room room;
  room.floor(.22);
  for (int k = 0; k < 5; ++k) room.block({-2. + k, Room::kFloor + .15, .6 * (k % 2)}, {.12, .15, .12}, {.02, .02, .02}, 0, .9);
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  constexpr std::uint32_t kWider = 1440, kHigher = 810;
  const Picture p = picture(*dev, scene, {}, kWider, kHigher);
  ASSERT_EQ(p.size(), std::size_t(kWider) * kHigher * 4);
  const auto grey = [&](std::size_t x, std::size_t y) { const auto* q = &p[4 * (y * kWider + x)]; return int(q[0]) + q[1] + q[2]; };
  std::uint32_t dots = 0;
  for (std::size_t y = 1; y + 1 < kHigher; ++y)
    for (std::size_t x = 1; x + 1 < kWider; ++x) {
      int least = 999, most = -999;
      for (int k = 0; k < 9; ++k)
        if (k != 4) {
          const int by = grey(x + std::size_t(k % 3) - 1, y + std::size_t(k / 3) - 1) - grey(x, y);
          least = std::min(least, by), most = std::max(most, by);
        }
      dots += least > 24 || most < -24;  // eight codes a channel
    }
  std::printf("[mirror] %u pixels stand out from all eight about them\n", dots);
  EXPECT_LE(dots, 3u);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Every pixel shows something polished, and those at an edge two or more of them, each with rays of its own: more than one surface a
// pixel. A metal; and what has nothing matte, as water has not.
TEST(MirrorGpu, AFrameFullOfPolishedThingsIsDrawn) {
  PLD_MIRROR_OPEN(dev);
  for (const bool metal : {true, false}) {
    const V colour = metal ? V{.9, .8, .6} : V{0, 0, 0};
    Room room;
    room.block({0, 0, 0}, {40, 40, .1}, colour, metal, .03);
    for (int k = 0; k < 15; ++k) room.block({-2. + k % 5, -1. + k / 5, .5 + .1 * (k % 3)}, {.3, .3, .3}, colour, metal, .03);
    const auto scene = room.open();
    ASSERT_TRUE(scene);
    EXPECT_EQ(picture(*dev, scene).size(), std::size_t(kWide) * kHigh * 4) << (metal ? "metal" : "nothing matte");
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Narrow rods of few sides, shaded as if they were round, that go along while the shutter is open. Where a rod turns from the eye a
// round one's normal stands far from the side's own: a ray that way would go into the rod, is sent along the side instead, and has
// next to no share of so narrow a lobe. Of some pixels none of the rays counts, and each of those has to say so. Nothing shows
// what lay in memory that nobody wrote.
TEST(MirrorGpu, NothingShowsThatNobodyWrote) {
  const gpu::Fills fills;
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, fills.on(options));
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  if (const auto why = view3d::test::surfaces_refusal(*dev); !why.empty()) GTEST_SKIP() << why;
  Room room;
  room.floor(.22);
  const auto slide = room.frames(16);
  room.t().root = slide;
  for (int k = 0; k < 16; ++k) {
    const V at{-2.6 + .33 * k, .1 + .05 * (k % 3), .4 * (k % 4)};
    const auto rod = room.rod(at, std::array{.03, .08, .2}[k % 3], .7, {.9, .85, .8}, 1, k % 8 == 7 ? .03 : .12, k % 2 ? 8 : 5);
    room.base(rod, P::Rotation, constant({std::cos(.3), std::sin(.3), 0, 0}));
    room.tween(rod, P::Translation, slide, constant({at[0], at[1], at[2]}), constant({at[0] + .8, at[1], at[2]}));
  }
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  const auto workers = std::make_shared<source::SceneWorkers>(scene);
  for (const bool film : {true, false}) {
    const gpu::FillsJudged j = judge_frames(fills, *dev, workers, {6, 7}, {.width = kWide, .height = kHigh, .steps = film ? 8u : 1u, .film = film});
    EXPECT_EQ(j.text(), "") << (film ? "blurred" : "sharp");
    std::printf("[mirror] %s, %zu slots filled three ways\n", film ? "blurred" : "sharp", j.slots);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(MirrorGpu, TheSameBytesWhoeverDraws) {
  PLD_MIRROR_OPEN(dev);
  Room room;
  room.floor(.25);
  const auto mover = room.block({-1.2, .1, 0}, {.6, .5, .5}, {.7, .2, .1}, 0, .4), pane = room.block({1, .2, 1}, {.5, .6, .1}, {.3, .5, .8}, 0, .3);
  room.base(pane, P::Opacity, constant({.5}));
  const auto slide = room.frames(16);
  room.t().root = slide;
  room.tween(mover, P::Translation, slide, constant({-1.2, .1, 0}), constant({.4, .3, 1}));
  const auto scene = room.open();
  ASSERT_TRUE(scene);
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  for (const bool film : {false, true}) {
    FramesAsk ask{.width = 320, .height = 180, .steps = film ? 8u : 1u, .film = film};
    const std::vector<std::int64_t> frames{0, 1, 2, 3, 4, 5, 6, 7}, back(frames.rbegin(), frames.rend());
    const FramesMade all = make_frames(*dev, workers, frames, ask);
    ASSERT_EQ(all.failure, "");
    EXPECT_NE(all.bytes[0], all.bytes[7]);
    ask.workers = 1, ask.window = 1;
    const FramesMade turned = make_frames(*dev, workers, back, ask), one = make_frames(*dev, workers, {5}, ask);
    ASSERT_EQ(turned.failure + one.failure, "");
    for (std::size_t k = 0; k < frames.size(); ++k) EXPECT_EQ(turned.bytes[7 - k], all.bytes[k]) << k << (film ? " of a film" : "");
    EXPECT_EQ(one.bytes[0], all.bytes[5]);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::sky::test
