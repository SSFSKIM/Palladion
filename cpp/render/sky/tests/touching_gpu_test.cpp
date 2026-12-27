// Surfaces that touch (shaders/tier1/tier1_depth.slang): of two in one place the later draw is seen, in each frame and each
// step of a shutter alike, whatever makes them; and nothing that stands clear of another is taken to touch it.
#include <cmath>
#include <fstream>
#include <numbers>
#include <tuple>

#include "frames.h"
#include "palladion/gpu/testkit.h"
#include "table_build.h"

namespace palladion::render::sky::test {
namespace {
namespace tk = gpu::testkit;
namespace S = schema;
using eval::E;
using eval::test::constant;
using eval::test::Kind;
using P = schema::PropertyId;
using Vec = std::array<double, 3>;
using Pictures = std::vector<std::vector<std::uint8_t>>;

constexpr std::uint32_t kWide = 640, kHigh = 360;
constexpr std::int64_t kFrames = 60;
#ifdef __APPLE__
constexpr bool kFilms = false;  // a blurred frame from two views is Vulkan's alone (source::Parts)
#else
constexpr bool kFilms = true;
#endif

/// What lies on the floor, or in one plane with another.
enum class Thing : std::uint8_t { Glass, Poster, Sheet, Copies, Boxes, Plate, Drawing, OnWall };
constexpr const char* kNames[] = {"a glass box", "a poster", "a formula's sheet", "copies", "two boxes with level tops", "a plate", "a drawing on the floor", "a drawing on a wall"};

struct Ask {
  Thing thing = Thing::Glass;
  double lift = 0;       // m above where it touches
  bool after = true;     // added after the floor
  bool falls = false;    // comes down from half a metre on frames 10 to 30, and is `lift` above the floor from then on
  bool goes = true;      // the camera goes along
  Vec eye{0, -6, 3.2};   // over the floor, that it looks down on by
  double down = 26;      // degrees
  double thick = .4;     // half a plate's
  double size = 1;       // of the thing
};

struct Scene : eval::test::Rows {
  std::uint32_t body(std::uint32_t parent, const std::vector<double>& places, const std::vector<std::uint32_t>& triangles, bool both, Vec at, Vec scale, Vec color) {
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::mesh_data(places, triangles)));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = both, s.body = !both;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const auto n = add(std::move(k), parent, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(n, P::Translation, constant({at[0], at[1], at[2]})), base(n, P::Scale, constant({scale[0], scale[1], scale[2]}));
    base(n, P::BaseColor, constant({color[0], color[1], color[2]}));
    return n;
  }
  std::uint32_t block(Vec at, Vec half, Vec color) {
    std::vector<double> p;
    for (int k = 0; k < 8; ++k)
      for (int a = 0; a < 3; ++a) p.push_back((k >> a & 1) ? 1 : -1);
    return body(0, p, {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5}, false, at, half, color);
  }
  std::uint32_t quad(std::uint32_t parent, Vec at, Vec half, Vec color) { return body(parent, {-1, -1, 0, 1, -1, 0, -1, 1, 0, 1, 1, 0}, {0, 1, 2, 1, 3, 2}, true, at, half, color); }
  /// `n` turned about the vertical, so that its corners are rounded otherwise than the floor's.
  void turn(std::uint32_t n, double by) { base(n, P::Rotation, constant({0, 0, std::sin(by / 2), std::cos(by / 2)})); }

  /// A sheet with a square on it, drawn in one plane, that lies in the world's or stands: two layers, each a card's.
  std::uint32_t drawing(Vec at, double turn, bool stands) {
    const auto n = group(0, S::Embedding::PlanarInWorld);
    base(n, P::Translation, constant({at[0], at[1], at[2]}));
    if (stands) base(n, P::Rotation, constant({std::numbers::sqrt2 / 2, 0, 0, std::numbers::sqrt2 / 2}));
    else base(n, P::Rotation, constant({0, 0, std::sin(turn / 2), std::cos(turn / 2)}));
    const auto sheet = path(n, eval::test::unit_square()), on = path(n, eval::test::unit_square());
    for (const auto p : {sheet, on}) base(p, P::FillOpacity, constant({1})), base(p, P::StrokeOpacity, constant({0}));
    base(sheet, P::FillColor, constant({.8, .35, .2})), base(sheet, P::Scale, constant({1.1, .8, 1}));
    base(on, P::FillColor, constant({.15, .3, .8})), base(on, P::Scale, constant({.5, .4, 1}));
    return n;
  }

  std::uint32_t thing(const Ask& ask) {
    const double z = ask.lift;
    switch (ask.thing) {
      case Thing::Glass: {
        const auto n = block({.1, .2, .4 + z}, {.7, .5, .4}, {.8, .35, .2});
        turn(n, .4), base(n, P::Opacity, constant({.45}));
        return n;
      }
      case Thing::Poster: {
        const auto n = quad(0, {.1 * ask.size, .2 * ask.size, z}, {1.1 * ask.size, .8 * ask.size, 1}, {.8, .35, .2});
        turn(n, .4);
        return n;
      }
      case Thing::Sheet: {
        const E u = b.param(0), v = b.param(1);
        const auto n = surface(0, 2.2 * u - 1.0 + 0.3 * sin(3.0 * v), 0.8 * v - 0.6, b.constant(z), 24);
        base(n, P::BaseColor, constant({.8, .35, .2}));
        return n;
      }
      case Thing::Copies: {
        const auto rows = table(6);
        const E k = b.param(0);
        formula(rows, "place", {0.7 * k - 1.7, 0.4 * sin(1.7 * k), b.constant(z)}, Kind::Place);
        S::CopiesT c;
        c.table = rows, c.place = 0;
        S::NodeKindUnion of;
        of.Set(std::move(c));
        const auto n = add(std::move(of), 0, "Copies");
        turn(quad(n, {0, 0, 0}, {.3, .25, 1}, {.8, .35, .2}), .4);
        return n;
      }
      case Thing::Boxes: {
        turn(block({-.4, .2, .35}, {.8, .5, .35}, {.3, .5, .8}), .2);
        const auto n = block({.4, .3, .35 + z}, {.7, .6, .35}, {.8, .35, .2});
        turn(n, .5);
        return n;
      }
      case Thing::Drawing: return drawing({.1, .2, z}, .4, false);
      case Thing::OnWall: return drawing({.1, .8 - z, .9}, 0, true);  // before the wall's side that faces the camera
      case Thing::Plate: return block({0, 0, ask.thick + z}, {.8, .5, ask.thick}, {.8, .35, .2});
    }
    return 0;
  }
  std::shared_ptr<source::SceneWorkers> open(const Ask& ask) {
    const auto eye = camera();
    const double half = (90 - ask.down) * std::numbers::pi / 360;
    base(eye, P::Rotation, constant({std::sin(half), 0, 0, std::cos(half)})), base(eye, P::Translation, constant({ask.eye[0], ask.eye[1], ask.eye[2]}));
    base(eye, P::ExposureEv100, constant({0}));
    const auto sun = light();
    base(sun, P::Illuminance, constant({2})), base(sun, P::Rotation, constant({.25, .15, 0, .9565}));
    const auto sky = light(0, S::LightKind::Sky), fill = light(0, S::LightKind::Fill);
    base(sky, P::LightColor, constant({.4, .6, 1})), base(sky, P::HorizonColor, constant({.7, .8, 1})), base(sky, P::GroundColor, constant({.3, .3, .3}));
    base(sky, P::Illuminance, constant({1})), base(fill, P::Illuminance, constant({.3}));
    std::uint32_t it = 0;
    if (!ask.after) it = thing(ask);
    block({0, 6, -.5}, {30, 60, .5}, {.7, .7, .7});
    if (ask.thing == Thing::OnWall) block({0, 1.1, 1}, {3, .3, 1}, {.5, .55, .6});
    if (ask.after) it = thing(ask);
    const auto end = frames(kFrames), along = frames(48), fall = frames(20);
    t().root = par({end, seq({frames(4), along}), seq({frames(10), fall})});
    if (ask.goes) tween(eye, P::Translation, along, constant({ask.eye[0] - .5, ask.eye[1], ask.eye[2]}), constant({ask.eye[0] + .6, ask.eye[1] + .4, ask.eye[2] + .1}));
    if (ask.falls) tween(it, P::Translation, fall, constant({.1, .2, .9 + ask.lift}), constant({.1, .2, .4 + ask.lift}));
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o ? std::make_shared<source::SceneWorkers>(o) : nullptr;
  }
};

struct Apart {
  double mean = 0;       // of 255
  std::size_t far = 0;   // pixels by over 12
};
Apart apart(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
  Apart out;
  if (a.size() != b.size() || a.empty()) return {255, a.size() + b.size()};
  for (std::size_t i = 0; i < a.size(); i += 4) {
    int most = 0;
    for (std::size_t c = 0; c < 3; ++c) {
      const int d = std::abs(int(a[i + c]) - int(b[i + c]));
      most = std::max(most, d), out.mean += d;
    }
    out.far += most > 12;
  }
  out.mean /= 3 * double(a.size() / 4);
  return out;
}

struct TouchingSurfaces : testing::Test {
  /// Frames of the scene; none where the device cannot draw them, and the test is skipped.
  Pictures draw(const Ask& ask, std::int64_t first, std::int64_t end, bool film) {
    Pictures out;
    [&] {
      const auto workers = Scene().open(ask);
      ASSERT_TRUE(workers);
      gpu::DeviceOptions options = tk::options();
      options.rays = true;
      PLD_GPU_OPEN(dev, options);
      if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
      std::vector<std::int64_t> frames;
      for (; first < end; ++first) frames.push_back(first);
      out.resize(frames.size());
      FramesAsk want{kWide, kHigh, film ? 8u : 1u, "", 0, 0, film, {}};
      want.deliver = [&](std::uint32_t at, std::span<const std::uint8_t> b) { if (at < out.size()) out[at].assign(b.begin(), b.end()); };
      const auto made = make_frames(*dev, workers, frames, want);
      ASSERT_EQ(made.failure, "");
      EXPECT_TRUE(tk::noErrors(*dev));
    }();
    if (const char* to = std::getenv("PLD_TOUCHING_PICTURES")) {
      static int drawn = 0;
      ++drawn;
      for (std::size_t k = 0; k < out.size(); k += 9) {
        std::ofstream f(std::string(to) + "/" + std::to_string(drawn) + "-" + kNames[std::size_t(ask.thing)] + (film ? "-blurred-" : "-sharp-") + std::to_string(k) + ".ppm", std::ios::binary);
        f << "P6\n" << kWide << " " << kHigh << "\n255\n";
        for (std::size_t i = 0; i < out[k].size(); i += 4) f.write(reinterpret_cast<const char*>(&out[k][i]), 3);
      }
    }
    return out;
  }
};

/// The most that two frames beside each other differ by.
Apart most(const Pictures& p) {
  Apart out;
  for (std::size_t k = 1; k < p.size(); ++k) {
    const Apart a = apart(p[k - 1], p[k]);
    out.mean = std::max(out.mean, a.mean), out.far = std::max(out.far, a.far);
  }
  return out;
}

// A camera goes along past a thing that lies on the floor: the film of the thing a millimetre higher, that is a tenth of a
// pixel, where depth alone tells what is seen.
struct ThingThatLies : TouchingSurfaces, testing::WithParamInterface<std::tuple<Thing, bool>> {};
TEST_P(ThingThatLies, IsSeenInEachFrame) {
  const auto [thing, film] = GetParam();
  if (film && !kFilms) GTEST_SKIP() << "a film from two views is Vulkan's";
  const Pictures lies = draw({.thing = thing}, 0, kFrames, film);
  if (IsSkipped() || HasFatalFailure()) return;
  const Pictures over = draw({.thing = thing, .lift = 1e-3}, 0, kFrames, film);
  double mean = 0;
  std::size_t far = 0;
  for (std::size_t k = 0; k < lies.size(); ++k) {
    const Apart a = apart(lies[k], over[k]);
    mean = std::max(mean, a.mean), far = std::max(far, a.far);
  }
  const Apart moves = most(lies), would = most(over);
  std::printf("[touching] %s, %s: at most %.3f codes and %zu pixels from the one that stands clear; from frame to frame %.3f and %zu, the other %.3f and %zu\n", kNames[std::size_t(thing)],
              film ? "blurred" : "sharp", mean, far, moves.mean, moves.far, would.mean, would.far);
  EXPECT_LT(mean, .25);
  EXPECT_LT(far, kWide * kHigh / 500);  // along its outline: a level edge goes over a row of samples at once
  EXPECT_LT(moves.mean, 1.1 * would.mean + .02);
}
INSTANTIATE_TEST_SUITE_P(All, ThingThatLies, testing::Combine(testing::Values(Thing::Glass, Thing::Poster, Thing::Sheet, Thing::Copies, Thing::Boxes, Thing::Drawing, Thing::OnWall), testing::Bool()),
                         [](const auto& info) {
                           std::string name = std::string(kNames[std::size_t(std::get<0>(info.param))]) + (std::get<1>(info.param) ? " blurred" : " sharp");
                           std::erase(name, '\'');
                           std::ranges::replace(name, ' ', '_');
                           return name;
                         });

// Close to the camera, that looks at it straight down, a pixel is finer than the numbers that places are kept in.
TEST_F(TouchingSurfaces, CloseBefore) {
  for (const double far : {.12, .3, 1.}) {
    const Ask lies{.thing = Thing::Poster, .goes = false, .eye = {.013, .027, far}, .down = 89.9, .size = .3 * far};
    Ask over = lies;
    over.lift = far / 2000;
    const Pictures a = draw(lies, 0, 2, false);
    if (IsSkipped() || HasFatalFailure()) return;
    const Pictures b = draw(over, 0, 2, false);
    const Apart to = apart(a[0], b[0]);
    std::printf("[touching] %.2f m before the camera: %.3f codes and %zu pixels from the one that stands clear\n", far, to.mean, to.far);
    EXPECT_LT(to.far, kWide * kHigh / 200) << far;  // its outline, which the lift makes larger
  }
}

// Added before the floor, what lies on it is behind it, whether the shutter is open for a moment or for longer. A drawing is
// on what it lies on, whichever came first: the cards' numbers follow all others.
TEST_F(TouchingSurfaces, TheOrderOfAddingSays) {
  for (const auto& [thing, film] : {std::pair{Thing::Poster, false}, {Thing::Sheet, false}, {Thing::Drawing, false}, {Thing::OnWall, false}, {Thing::Poster, true}, {Thing::Sheet, true}, {Thing::Drawing, true}, {Thing::OnWall, true}}) {
    if (film && !kFilms) continue;
    const bool shows = thing == Thing::Drawing || thing == Thing::OnWall;
    const Pictures before = draw({.thing = thing, .after = false}, 0, 12, film);
    if (IsSkipped() || HasFatalFailure()) return;
    const Pictures as = draw({.thing = thing, .lift = shows ? 1e-3 : -.3, .after = shows}, 0, 12, film);
    for (std::size_t k = 0; k < before.size(); ++k) {
      const Apart a = apart(before[k], as[k]);
      EXPECT_LT(a.mean, .2) << kNames[std::size_t(thing)] << (film ? ", blurred" : ", sharp") << ", frame " << k;
      EXPECT_LT(a.far, kWide * kHigh / 1000) << kNames[std::size_t(thing)] << (film ? ", blurred" : ", sharp") << ", frame " << k;
    }
  }
}

// A glass box comes down and stands: no frame shows it touch.
TEST_F(TouchingSurfaces, ComingToRestShowsNoJump) {
  for (const bool film : {false, true}) {
    if (film && !kFilms) continue;
    const Pictures lands = draw({.falls = true, .goes = false}, 0, kFrames, film);
    if (IsSkipped() || HasFatalFailure()) return;
    const Pictures stays = draw({.lift = 1e-3, .falls = true, .goes = false}, 0, kFrames, film);
    double mean = 0;
    for (std::size_t k = 0; k < lands.size(); ++k) mean = std::max(mean, apart(lands[k], stays[k]).mean);
    // The last frames of its way, and the first where it lies.
    const Apart moves = most({lands.begin() + 24, lands.begin() + 40}), would = most({stays.begin() + 24, stays.begin() + 40});
    std::printf("[touching] coming down, %s: at most %.3f codes from the one that stops a millimetre higher; from frame to frame %.3f, the other %.3f\n", film ? "blurred" : "sharp", mean,
                moves.mean, would.mean);
    EXPECT_LT(mean, .25);
    EXPECT_LT(moves.mean, 1.1 * would.mean + .02);
    EXPECT_LT(most({lands.begin() + 32, lands.end()}).mean, .02) << "it lies still";
  }
}

// Along the floor at two degrees: what is clear of it by a fiftieth of a pixel is in front, though the floor was added after.
TEST_F(TouchingSurfaces, ClearOfTheFloorAtAGrazingLook) {
  const Vec eye{0, -8, .28};
  const double clear = 2.5e-4;  // of 14 mm that a pixel is there
  for (const Thing thing : {Thing::Poster, Thing::Glass}) {
    const Pictures before = draw({.thing = thing, .lift = clear, .after = false, .eye = eye, .down = 2}, 0, 20, false);
    if (IsSkipped() || HasFatalFailure()) return;
    const Pictures after = draw({.thing = thing, .lift = clear, .after = true, .eye = eye, .down = 2}, 0, 20, false);
    for (std::size_t k = 0; k < before.size(); ++k) {
      const Apart a = apart(before[k], after[k]);
      EXPECT_LT(a.mean, .1) << kNames[std::size_t(thing)] << ", frame " << k;
      EXPECT_LT(a.far, kWide * kHigh / 4000) << kNames[std::size_t(thing)] << ", frame " << k;
    }
  }
}

// Within one body depth alone tells: a plate far away that is thinner than what counts as touching shows its lit side, as
// one that is not thin does: of its 480 pixels no more differ than along an edge.
TEST_F(TouchingSurfaces, AThinBodyShowsItsNearSide) {
  const Vec eye{0, -40, 25};
  Ask thin{.thing = Thing::Plate, .lift = 1, .eye = eye, .down = 32, .thick = 2e-5};
  Ask thick = thin;
  thick.thick = 1e-3, thick.lift = 1 - 2e-3;  // its upper side in the same place
  const Pictures a = draw(thin, 0, 12, false);
  if (IsSkipped() || HasFatalFailure()) return;
  const Pictures b = draw(thick, 0, 12, false);
  for (std::size_t k = 0; k < a.size(); ++k) EXPECT_LT(apart(a[k], b[k]).far, 40u) << "frame " << k;
}

}  // namespace
}  // namespace palladion::render::sky::test
