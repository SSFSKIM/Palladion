// The air of a frame whose shutter is open (air_over.h, shutter_lookup.cpp) on a GPU: two views with the air laid over what they show at each moment, beside a long
// exposure of 64 sharp frames, each with its own air. What counts is that the same scene without its air is no nearer to its own exposure.
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>

#include "palladion/gpu/testkit.h"
#include "palladion/scene/clouds.h"
#include "palladion/scene/hashes.h"
#include "raster_frames.h"
#include "table_build.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
using D3 = std::array<double, 3>;
using Kind = scene::Density::Kind;
constexpr auto kShown = schema::RadiometricDomain::DisplayReferred, kScene = schema::RadiometricDomain::SceneReferred;
constexpr U kWidth = 640, kHeight = 360, kLong = 64;
constexpr double kEye = 9, kFov = .9;  // a unit at z = 0 is 41 px

using Way = std::function<D3(double)>;  // by the time, of which the shutter has -.5 to .5
Way still(D3 at) { return [at](double) { return at; }; }
Way goes(D3 at, D3 by) { return [at, by](double t) { return D3{at[0] + t * by[0], at[1] + t * by[1], at[2] + t * by[2]}; }; }
struct Box {
  Way at;
  D3 half;
  scene::Vec3 colour;
  bool sends = true;  // that as light; or it is shown as it is
  float alpha = 1;
  double turn = 0, turns = 0;
};
struct Mist {
  scene::Density what;
  std::function<scene::Pose(double)> pose;
};
enum class Rods { None, Row, Cross, Plunge };
struct Shot {
  const char* name;
  std::vector<Box> boxes;
  std::vector<Mist> air;
  double pan = 0;
  D3 dolly{};
  bool overlay = false;  // another one in each eighth of the shutter
  std::vector<Box> bare{};  // what stands there without the air, where that is something else
  // A known limit: what is seen through glass has the air of its view's own instant, so what shines behind a pane is there twice instead of along its way.
  bool twice = false;
  // Light that is shown as it is goes over what sends light, which many steps take for a thing that has gone meanwhile and so make brighter: then the exact
  // picture is the mean of as many finished ones, if nothing of another colour than what it goes by moves.
  bool finished = false;
  Rods rods = Rods::None;
  bool covered = false;  // by an overlay, for the first half of the time
  double cut = 0;        // how far a plane goes to the right that takes away what of the last box lies left of it
};

scene::Pose placed(D3 at, D3 s, double turn = 0) {
  const float c = float(std::cos(turn)), q = float(std::sin(turn));
  scene::Pose p;
  p.turn = {float(s[0]) * c, 0, -float(s[0]) * q, 0, 0, float(s[1]), 0, 0, float(s[2]) * q, 0, float(s[2]) * c, 0, 0, 0, 0, 1};
  p.at = {at[0], at[1], at[2]};
  return p;
}
// What shines one way, its third axis: from `at` down, `swing` of a quarter turn to the right.
scene::Pose down(D3 at, D3 s, double swing) {
  const double c = std::cos(swing), q = std::sin(swing);
  scene::Pose p;
  p.turn = {float(s[0] * c), float(s[0] * q), 0, 0, 0, 0, float(s[1]), 0, float(s[2] * q), float(-s[2] * c), 0, 0, 0, 0, 0, 1};
  p.at = {at[0], at[1], at[2]};
  return p;
}
scene::Density density(Kind kind, bool covers, schema::RadiometricDomain domain, scene::Vec3 colour, float amount, std::array<float, 2> shape = {}) {
  scene::Density d;
  d.kind = kind, d.covers = covers, d.domain = domain, d.color = colour, d.amount = amount, d.shape = shape;
  return d;
}
Mist haze(scene::Vec3 colour, float amount) { return {density(Kind::Haze, true, kScene, colour, amount), [](double) { return scene::Pose{}; }}; }
Mist halo(scene::Vec3 colour, float amount, float core, double size, Way at) { return {density(Kind::Halo, false, kScene, colour, amount, {core, 0}), [=](double t) { return placed(at(t), {size, size, size}); }}; }
Mist ball(bool covers, schema::RadiometricDomain domain, scene::Vec3 colour, float amount, double size, Way at) { return {density(Kind::Ball, covers, domain, colour, amount), [=](double t) { return placed(at(t), {size, size, size}); }}; }
Mist cloud(scene::Vec3 colour, float amount, std::vector<scene::Cloud::Ball> balls, Way at) {
  auto c = std::make_shared<scene::Cloud>();
  c->balls = std::move(balls), c->floor = -INFINITY, c->hash = scene::cloud_hash(*c);
  auto d = density(Kind::Cloud, true, kShown, colour, amount, {1, 1});
  d.cloud = std::move(c);
  return {d, [=](double t) { return placed(at(t), {1, 1, 1}); }};
}

// A pair of rows shared by all the rods. Keep the package alive for the constants that the device reads.
std::shared_ptr<const eval::RowWork> rod() {
  static const auto points = [] {
    eval::test::Rows r;
    const U table = r.table(2);
    r.constants(table, "place", schema::ColumnKind::Place, 3, {0, -2, 0, 0, 2, 0});
    r.lines(table, 0), r.camera();
    static const auto built = eval::test::build(r);
    if (!built) throw std::runtime_error("the rod's table");
    const auto& c = *built->container;
    const eval::PackageResources from{[&](U i) { return c.resource(i); }, U(c.resources.size())};
    std::string why;
    auto opened = eval::RowTables::open(*c.package(), eval::package_graph(*c.package(), from), from, why);
    if (!opened) throw std::runtime_error(why);
    const auto tables = std::make_shared<const eval::RowTables>(std::move(*opened));
    auto ask = std::make_shared<const eval::RowAsk>(tables->keeping(table, std::array{0u}));
    return std::make_shared<const eval::RowWork>(eval::RowTables::work(tables, ask, std::array{eval::RowTables::Instant{0, {}}}));
  }();
  return points;
}

// The frame `nth` of the film, whose shutter is open for the half of a frame's time.
std::shared_ptr<const scene::FrameDescription> describe(const Meshes& meshes, const Shot& s, U steps, double nth, bool air, int only = -1) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.background = {.13f, .27f, .41f};
  v.frame_size = {8.f * float(kWidth) / float(kHeight), 8.f};
  v.exposure_ev100 = float(-std::log2(1.2));  // a radiance of one is one
  std::vector<double> times;
  for (U k = 0; k < steps; ++k)
    if (only < 0 || int(k) == only) times.push_back((k + .5) / steps - .5 + 2 * nth);
  const bool goes = s.pan != 0 || s.dolly != D3{};
  for (double t : goes ? times : std::vector{times[0]}) {
    const double c = std::cos(t * s.pan), q = std::sin(t * s.pan);
    const D3 eye{t * s.dolly[0], t * s.dolly[1], t * s.dolly[2] + kEye};
    v.steps.push_back({{float(c), 0, float(-q), 0, 0, 1, 0, 0, float(q), 0, float(c), 0, float(-(c * eye[0] + q * eye[2])), float(-eye[1]), float(q * eye[0] - c * eye[2]), 1},
                       schema::Projection::Perspective, float(kFov), 0, .1f, 100});
  }
  b.view(v);
  for (const Box& c : air || s.bare.empty() ? s.boxes : s.bare) {
    scene::Draw3 d;
    d.mesh = meshes.cube;
    for (double t : times) {
      const auto p = placed(c.at(t), c.half, c.turn + t * c.turns);
      auto m = p.turn;
      for (std::size_t k = 0; k < 3; ++k) m[12 + k] = float(p.at[k]);
      d.model.push_back(m);
    }
    if (std::ranges::all_of(d.model, [&](const auto& m) { return m == d.model[0]; })) d.model.resize(1);
    d.domain = c.sends ? kScene : kShown;
    d.material = c.sends ? scene::Material{{0, 0, 0, c.alpha}, 0, 1, c.colour} : scene::Material{{c.colour[0], c.colour[1], c.colour[2], c.alpha}, 0, 0, {}};
    d.translucent = c.alpha < 1;
    if (s.cut != 0 && &c == &s.boxes.back()) d.cut_by = {0};
    b.draw3(d);
  }
  if (s.cut != 0) {
    scene::Cutter plane;  // its third axis is the way that it keeps
    for (double t : times) plane.place.emplace_back(scene::Mat4{0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, float(t * s.cut), 0, 0, 1});
    b.cutters({std::move(plane)});
  }
  if (s.rods != Rods::None)
    for (U k = 0, count = s.rods == Rods::Row ? 8 : s.rods == Rods::Cross ? 2 : 1; k < count; ++k) {
      scene::Lines l;
      l.places = rod(), l.rows = 2, l.values[scene::Lines::Place] = 0;
      l.domain = k % 2 ? kShown : kScene;
      l.color = k % 2 ? scene::Vec3{.03f, .01f, .01f} : scene::Vec3{2, .04f, .01f};
      l.part = {{0, 1}}, l.width = .09f;
      if (s.rods != Rods::Row) {
        l.domain = kShown, l.color = {.02f, .01f, .01f};
        l.width = .16f;
      }
      for (double t : times) {
        D3 at{-.35 + (k - 3.5) * .84 + t * .32, 0, k % 4 < 2 ? -2. : 2.};
        if (s.rods == Rods::Cross) at = {k ? -2.4 * t : 1.6 * t, 0, k ? -2. : 2.};
        if (s.rods == Rods::Plunge) at = {.9 * t, 0, -5. * t};
        l.pose.push_back(placed(at, {1, 1, 1}));
      }
      b.lines(std::move(l));
    }
  if (air)
    for (const Mist& m : s.air) {
      auto d = m.what;
      for (double t : times) d.pose.push_back(m.pose(t));
      if (std::ranges::all_of(d.pose, [&](const auto& p) { return p.turn == d.pose[0].turn && p.at == d.pose[0].at; })) d.pose.resize(1);
      b.density(d);
    }
  for (U k = 0, n = s.covered ? std::max(steps, 8u) : 0; k < n; ++k) {
    scene::Draw2 d;
    if (2 * k < n) {
      d.geometry = scene::GeometryRef::generated(scene::make_path32(std::vector<std::uint8_t>{0, 1, 1, 1, 4}, std::vector<scene::Vec2>{{-9, -5}, {9, -5}, {9, 5}, {-9, 5}}));
      d.transform = {1, 0, 0, 1, 0, 0}, d.color = {.2f, .2f, .25f}, d.opacity = 1;
    }
    b.overlay_step({d});
  }
  for (U k = 0, n = s.overlay ? std::max(steps, 8u) : 0; k < n; ++k) {
    scene::Draw2 d;
    d.opacity = 1 - .01f * float(8 * k / n);
    b.overlay_step({d});
  }
  return b.finish();
}

struct Drawer {
  gpu::Device& d;
  const Meshes& meshes;
  TestStore store;
  std::shared_ptr<const RegistrySnapshot> reg = registry(false, true, false, {}, false, {}, false, true);
  std::shared_ptr<const Pipelines> pl;
  std::vector<std::pair<std::string, A>> learned;
  Drawer(gpu::Device& device, const Meshes& m) : d(device), meshes(m), store(device) {
    std::string why;
    pl = Pipelines::begin(*reg, d, nullptr, &why, 0);
    EXPECT_TRUE(pl) << why;
  }
  void operator()(const Shot& s, U steps, double nth, bool air, bool two_views, std::vector<std::uint8_t>& out, int only = -1) {
    Ask ask{.width = kWidth, .height = kHeight, .steps = only < 0 ? steps : 1, .two_views = two_views, .wide = true, .lit = true};
    if (std::ranges::any_of(s.boxes, [](const Box& b) { return b.alpha < 1; }))
      ask.pools = {{"nodes", A(kWidth) * kHeight * 16}, {"tail32", 60'000}, {"tail128", 60'000}, {"tail512", 20'000}, {"lists", A(kWidth) * kHeight}};
    const auto desc = describe(meshes, s, steps, nth, air, only);
    Frame known;
    for (U attempts = 1;; ++attempts) {
      ASSERT_LE(attempts, 4u);
      Frame f;
      f.capacities = known.capacities;
      ASSERT_NO_FATAL_FAILURE(instantiate_frame(d, reg, pl, desc, meshes, store, ask, f));
      if (two_views) ASSERT_TRUE(f.ran().contains(air ? "shutter.given.rigid.aired" : "shutter.given.rigid"));
      std::vector<std::pair<std::string, A>> demands;
      out.clear();
      ASSERT_NO_FATAL_FAILURE(run(d, nullptr, f, out, nullptr, &demands));
      if (demands.empty()) break;
      known.capacities = f.capacities;
    }
    ASSERT_GE(out.size(), std::size_t(kWidth) * kHeight * 4);
    out.resize(std::size_t(kWidth) * kHeight * 4);
  }
  // The exact picture.
  void exposed(const Shot& s, double nth, bool air, std::vector<std::uint8_t>& out) {
    if (!air || !s.finished) return (*this)(s, kLong, nth, air, false, out);
    std::vector<double> sum(std::size_t(kWidth) * kHeight * 4);
    for (U k = 0; k < kLong; ++k) {
      ASSERT_NO_FATAL_FAILURE((*this)(s, kLong, nth, air, false, out, int(k)));
      for (std::size_t i = 0; i < sum.size(); ++i) {
        const double v = out[i] / 255.;
        sum[i] += (v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4)) / kLong;
      }
    }
    for (std::size_t i = 0; i < sum.size(); ++i) out[i] = std::uint8_t(std::lround(255 * (sum[i] <= .0031308 ? 12.92 * sum[i] : 1.055 * std::pow(sum[i], 1 / 2.4) - .055)));
  }
};

struct Off {
  double all = 0, tile = 0;  // rms of 255, over the picture and in the tile of 16 px that is farthest off
  U x = 0, y = 0;            // that one's
};
template <class By>
Off off(By&& by) {
  Off o;
  for (U y = 0; y < kHeight; y += 16)
    for (U x = 0; x < kWidth; x += 16) {
      double sum = 0;
      U n = 0;
      for (U j = y; j < std::min(y + 16, kHeight); ++j)
        for (U i = x; i < x + 16; ++i)
          for (U c = 0; c < 3; ++c, ++n) sum += std::pow(by((std::size_t(j) * kWidth + i) * 4 + c), 2);
      o.all += sum / (3. * kWidth * kHeight);
      if (const double its = std::sqrt(sum / n); its > o.tile) o.tile = its, o.x = x, o.y = y;
    }
  o.all = std::sqrt(o.all);
  return o;
}

const Box kFar{still({0, 0, -8}), {30, 20, .1}, {.45f, .4f, .3f}};
std::vector<Box> posts(double by, double z = 3, scene::Vec3 colour = {.45f, .4f, .3f}) {  // their edges at all places of a tile
  std::vector<Box> out;
  for (int k = 0; k < 6; ++k) out.push_back({goes({-3.1 + 1.173 * k, 0, z}, {by, 0, 0}), {.17, 9, .1}, colour});
  return out;
}
template <class... Of>
auto all(std::vector<Box> a, const Of&... b) {
  ((a.insert(a.end(), b.begin(), b.end())), ...);
  return a;
}
const std::vector<Box> kRoom{kFar, {still({-3.2, -.8, -2}), {.9, .9, .9}, {.5f, .1f, .05f}, true, 1, .4}, {still({3, .9, 1}), {.7, .7, .7}, {.05f, .2f, .4f}, true, 1, .9}, {still({.4, -2.6, 0}), {1.4, .6, .8}, {.9f, .85f, .7f}, false, 1, .2},
                             {still({1.2, 0, 2.5}), {.05, 9, .05}, {.02f, .02f, .02f}}, {still({-1.4, 0, -4}), {.12, 9, .1}, {1.6f, 1.2f, .6f}}};
const Box kPane{still({0, 0, 4}), {1.6, 1, .05}, {.1f, .2f, .5f}, false, .5f};

std::vector<Shot> shots() {
  const auto mist = [] { return haze({.35f, .4f, .5f}, .12f); };
  std::vector<Shot> out;
  // As bright as what it goes by, and a third as far away: all that can be seen of its edge is the air between. Beside them those that look so without air.
  const auto seen = [](double metres) {
    const float left = float(std::exp(-.12 * metres));
    return scene::Vec3{.45f * left + .35f * (1 - left), .4f, .3f * left + .5f * (1 - left)};
  };
  Box wall = kFar;
  wall.colour = seen(kEye + 7.9);
  for (const auto& [name, px] : {std::pair{"posts go 3 px before a wall like them", 3.}, {"posts go 20 px before a wall like them", 20.}, {"posts go 80 px before a wall like them", 80.}})
    out.push_back({name, all({kFar}, posts(px / 62)), {mist()}, 0, {}, false, all({wall}, posts(px / 62, 3, seen(kEye - 3.1)))});
  out.push_back({"a halo of 2 px goes 100 px", kRoom, {halo({2, 1.6f, .8f}, 1, .05f, 1, goes({0, .3, 1}, {2.2, .4, 0}))}});
  out.push_back({"the same behind glass, under an overlay", all(kRoom, std::vector{kPane}), {halo({2, 1.6f, .8f}, 1, .05f, 1, goes({0, .3, 1}, {2.2, .4, 0}))}, 0, {}, true, {}, true});
  out.push_back({"a lamp's cone swings", kRoom, {{density(Kind::Cone, false, kScene, {1, .8f, .5f}, .5f, {.05f, 0}), [](double t) { return down({.3, 4, 1.6}, {1.6, 1.6, 8}, .35 * t); }}}});
  out.push_back({"the camera turns, in all of it", kRoom,
                 {mist(), halo({1.5f, .5f, .1f}, 1, .1f, 1.4, still({-2, 1.4, 0})), {density(Kind::Cone, false, kScene, {1, .8f, .5f}, .5f, {.05f, 0}), [](double) { return down({2, 4, -1}, {1.6, 1.6, 8}, -.2); }},
                  {density(Kind::Shaft, false, kScene, {.7f, .8f, 1}, .3f, {.1f, .1f}), [](double) { return down({-1.4, 3, -3.8}, {1, .8, 7}, .5); }}}, .1});
  out.push_back({"the camera goes by it, slowly", kRoom, {mist(), halo({1.5f, .5f, .1f}, 1, .1f, 1.4, still({-2, 1.4, 0}))}, 0, {.3, 0, 0}});
  // It begins at the bars that cut it out, and has its edges where they have theirs.
  {
    std::vector<Box> window{kFar};
    std::vector<Mist> light;
    for (int k = 0; k < 5; ++k) window.push_back({still({-2.4 + 1.2 * k, 0, 0}), {.14, 3, .05}, {.03f, .03f, .04f}});
    for (int k = 0; k < 4; ++k) light.push_back({density(Kind::Shaft, false, kScene, {1, .85f, .6f}, .5f, {.04f, .04f}), [k](double) { return down({-1.8 + 1.2 * k, 1.5, .05}, {.46, .5, 5}, .3); }});
    out.push_back({"light through a window, the camera goes by", window, light, 0, {.6, 0, 0}});
  }
  out.push_back({"balls of mist between things", all(kRoom, posts(.5)), {ball(true, kScene, {.5f, .5f, .55f}, 1.5f, 1.8, goes({-1, .4, 0}, {1.4, 0, 0})), ball(false, kScene, {.1f, .5f, .9f}, 1, 1.2, goes({1.6, -.5, 2}, {-.9, .3, 0}))}});
  // Its posts of the wall's colour end above the black one, which they would else go over: that would be a thing of another colour (Shot::finished).
  std::vector<Box> above = posts(.5);
  for (Box& b : above) b.at = [at = b.at](double t) { D3 v = at(t); return v[1] += 9.2, v; };
  out.push_back({"shown mist, and light shown as it is", all({kFar, {still({1.2, -9.1, 2.5}), {.05, 9, .05}, {.02f, .02f, .02f}}}, above), {ball(true, kShown, {.8f, .8f, .85f}, 1.5f, 1.8, goes({-1, .4, 0}, {1.4, 0, 0})), ball(false, kShown, {.1f, .5f, .9f}, .6f, 1.2, goes({1.6, -.5, 2}, {-.9, .3, 0}))}, 0, {}, false, {}, false, true});
  out.push_back({"a cloud goes by posts", all(kRoom, posts(.3)), {cloud({.9f, .92f, .95f}, .9f, {{{-1.6f, -.3f, .2f}, 1.5f}, {{0, .2f, -.4f}, 1.9f}, {{1.4f, -.2f, .5f}, 1.4f}}, goes({0, .2, 0}, {1, .2, 0}))}});
  out.push_back({"posts turn and go in thick air", {kFar, {goes({-1, 0, 1}, {1.6, 0, 0}), {.3, 2.4, .3}, {1.2f, .3f, .1f}, true, 1, 0, 1}, {goes({1.5, 0, 3}, {-1, .5, 0}), {.4, .4, .4}, {.02f, .02f, .02f}, true, 1, .3, .6}}, {haze({.35f, .4f, .5f}, .3f)}});
  // What goes by while the overlay is before it isn't there later; and two walls of one colour are two for the light between them.
  Shot late{"a halo goes, first behind an overlay", kRoom, {halo({2, 1.6f, .8f}, 1, .1f, 1, goes({0, .3, 1}, {4, .4, 0}))}};
  late.covered = true;
  out.push_back(late);
  // Specks of half a pixel to two before thick mist: each has the mist before itself, however little of a pixel it fills.
  {
    std::vector<Box> flakes{{still({0, 0, -8}), {30, 20, .1}, {.05f, .05f, .06f}}};
    for (int k = 0; k < 160; ++k) {
      const auto lot = [k](int n) { return std::fmod((k + 1) * std::array{.7548777, .5698403, .6180340, .3247180}[n], 1.); };
      flakes.push_back({goes({7 * lot(0) - 3.5, 4.4 * lot(1) - 2.2, 7 * lot(2)}, {.12, -.3, .1}), {.004 + .012 * lot(3), .004 + .012 * lot(3), .004}, {1.4f, 1.1f, .7f}});
    }
    out.push_back({"specks go in thick mist", flakes, {haze({.12f, .16f, .25f}, .35f)}});
  }
  // Light in the air behind a pane that is lit itself, and a cloud behind one.
  Box lit = kPane;
  lit.sends = true, lit.colour = {.3f, .4f, .45f}, lit.alpha = .25f;
  const Mist beam{density(Kind::Cone, false, kScene, {8, 7, 5}, .5f, {.05f, 0}), [](double) { return down({.3, 4, 1.6}, {1.6, 1.6, 8}, .2); }};
  out.push_back({"a bright beam behind a lit pane, the camera goes by", all(kRoom, std::vector{lit}), {beam}, 0, {.4, 0, 0}});
  out.push_back({"a cloud behind a pane, the camera goes by", all(kRoom, std::vector{kPane}), {cloud({.9f, .92f, .95f}, .9f, {{{-1.6f, -.3f, .2f}, 1.5f}, {{0, .2f, -.4f}, 1.9f}, {{1.4f, -.2f, .5f}, 1.4f}}, still({0, .2, 0}))}, 0, {.3, 0, 0}});
  out.push_back({"light between two walls of one colour", all({kFar}, posts(0)), {ball(false, kScene, {.5f, .6f, .9f}, 1, 1.6, goes({-.5, .2, -3}, {.4, 0, 0}))}});
  Shot rods{"rods in haze, by a cone and a halo", {kFar},
            {mist(), halo({1.5f, .5f, .1f}, 1, .15f, 1.4, still({-1, .3, 0})),
             {density(Kind::Cone, false, kScene, {1, .8f, .5f}, .5f, {.05f, 0}), [](double) { return down({2, 4, 0}, {1.6, 1.6, 8}, -.2); }}}};
  rods.rods = Rods::Row;
  out.push_back(rods);
  rods.name = "rods through a cloud";
  rods.air = {cloud({.9f, .92f, .95f}, .9f, {{{0, 0, 0}, 2.4f}}, goes({0, 0, 0}, {.2, 0, 0}))};
  out.push_back(rods);
  rods.name = "rods cross on either side of a cloud";
  rods.rods = Rods::Cross;
  rods.air = {cloud({.9f, .92f, .95f}, 1.5f, {{{0, 0, 0}, 1.5f}}, still({0, 0, 0}))};
  out.push_back(rods);
  rods.name = "a rod goes through a cloud in depth";
  rods.rods = Rods::Plunge;
  out.push_back(rods);
  // What a cut opens has more air before it than what it took away.
  Shot opened{"a cut goes through a box in mist, by a halo", all(kRoom, std::vector{Box{still({0, .2, 1.5}), {1.5, 1.2, .4}, {.5f, .3f, .1f}}}), {mist(), halo({1.5f, .5f, .1f}, 1, .15f, 1.4, still({.3, .3, -.5}))}};
  opened.cut = .6;
  out.push_back(opened);
  // Mist that is shown as it is among that light: the light stays light, and the pane lies over light.
  const Mist shown{density(Kind::Haze, true, kShown, {.3f, .35f, .42f}, .03f), [](double) { return scene::Pose{}; }};
  out.push_back({"that beam behind that pane, in shown mist", all(kRoom, std::vector{lit}), {beam, shown}, 0, {.4, 0, 0}});
  // What stands in a halo's bright middle, where half a hand's breadth of the way holds a good part of the light before it.
  out.push_back({"posts in the middle of halos, the camera goes in", {kFar, {still({0, 0, 0}), {.05, 9, .05}, {.02f, .02f, .02f}}, {still({2, 0, 0}), {.2, 9, .2}, {.02f, .02f, .02f}}},
                 {halo({2, 1.6f, .8f}, 1, .05f, 1.3, still({0, .3, 0})), halo({2, 1.6f, .8f}, 1, .05f, 1.3, still({2, .3, 0}))}, 0, {0, 0, -.2}});
  return out;
}

TEST(AirShutterGpu, ItIsAsNearALongExposureAsWithoutItsAir) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  // Where nothing goes but the air, the scene without it stands still: then an ordinary thing that goes by is the measure.
  const Shot ordinary{"posts go 20 px before a wall", all({kFar}, posts(20 / 62., 3, {.3f, .3f, .35f})), {}};
  const char* only = std::getenv("PLD_AIR_SHOT");
  const char* to = std::getenv("PLD_AIR_OUT");
  const double from = std::getenv("PLD_AIR_FROM") ? std::atof(std::getenv("PLD_AIR_FROM")) : 0;  // frames
  U nth = 0;
  for (const Shot& shot : shots()) {
    const U number = nth++;
    if (only && std::to_string(number) != only) continue;
    SCOPED_TRACE(shot.name);
    const bool bodies = std::ranges::any_of(shot.air, [](const Mist& m) { return m.what.kind == Kind::Cloud; });
    const U moments = bodies || shot.cut != 0 ? 8 : 2;  // as Describer::at_two has them
    std::array<Off, 2> two, eight, change;
    // Whether there is something that moves in the frame without its air.
    const auto goes = [&](const Shot& of) { return scene::moving_steps(*describe(meshes, of, 8, 0, false)) > 1; };
    for (const bool air : {false, true}) {
      const Shot& s = !air && !goes(shot) ? ordinary : shot;
      std::vector<std::uint8_t> ours, long_, later, longer, steps;
      ASSERT_NO_FATAL_FAILURE(draw(s, moments, from, air, true, ours));
      ASSERT_NO_FATAL_FAILURE(draw.exposed(s, from, air, long_));
      ASSERT_NO_FATAL_FAILURE(draw(s, moments, from + 1, air, true, later));
      ASSERT_NO_FATAL_FAILURE(draw.exposed(s, from + 1, air, longer));
      ASSERT_NO_FATAL_FAILURE(draw(s, 8, from, air, false, steps));
      two[air] = off([&](std::size_t i) { return double(ours[i]) - long_[i]; });
      eight[air] = off([&](std::size_t i) { return double(steps[i]) - long_[i]; });
      change[air] = off([&](std::size_t i) { return (double(later[i]) - longer[i]) - (double(ours[i]) - long_[i]); });
      if (to)
        if (std::FILE* f = std::fopen((std::string(to) + "/air-" + std::to_string(number) + (air ? "" : "-bare") + ".ppm").c_str(), "wb")) {  // ours, the long exposure, eight steps; and how far they are off, eight times
          std::fprintf(f, "P6 %u %u 255\n", 3 * kWidth, 2 * kHeight);
          const std::array<const std::vector<std::uint8_t>*, 3> three{&ours, &long_, &steps};
          for (const bool less : {false, true})
            for (U y = 0; y < kHeight; ++y)
              for (const auto* of : three)
                for (U x = 0; x < kWidth; ++x)
                  for (U c = 0; c < 3; ++c) {
                    const std::size_t i = (std::size_t(y) * kWidth + x) * 4 + c;
                    std::fputc(less ? std::clamp(128 + 8 * (int((*of)[i]) - int(long_[i])), 0, 255) : (*of)[i], f);
                  }
          std::fclose(f);
        }
    }
    std::printf("[air] %-42s off by %.2f (%.1f at %u,%u); without air %.2f (%.1f); eight steps %.2f (%.1f). To the next frame %.2f (%.1f); without %.2f (%.1f)\n", shot.name, two[1].all, two[1].tile, two[1].x, two[1].y, two[0].all, two[0].tile,
                eight[1].all, eight[1].tile, change[1].all, change[1].tile, change[0].all, change[0].tile);
    // A shot in which nothing but the air moves is exact without it; any other picture of a motion is about this far off.
    two[0].all = std::max(two[0].all, .15), two[0].tile = std::max(two[0].tile, .5), change[0].all = std::max(change[0].all, .15);
    EXPECT_LE(two[1].all, 1.1 * two[0].all + (shot.twice ? .4 : .15));
    EXPECT_LE(two[1].tile, 1.2 * two[0].tile + (shot.twice ? 8 : 1));
    EXPECT_LE(change[1].all, 1.2 * change[0].all + .2);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
