// What of a sky and of a fill arrives, against closed forms: summed in double over the half sphere of a point of the floor,
// past flat things whose outlines say what they keep out.
#include <random>

#include "surfaces_here.h"
#include "palladion/render/view3d/sent_grid.h"
#include "world.h"

namespace palladion::render::sky::test {
namespace {
namespace tk = gpu::testkit;
using V = std::array<double, 3>;

#define PLD_SKY_OPEN(dev)                           \
  gpu::DeviceOptions dev##Options = tk::options();  \
  dev##Options.rays = true;                         \
  PLD_GPU_OPEN(dev, dev##Options);                  \
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts()); \
  if (const auto why = view3d::test::surfaces_refusal(*dev); !why.empty()) GTEST_SKIP() << why;

struct Meshes : view3d::raster_test::Meshes {
  ir::Hash ball;  // of radius 1, of flat facets 7.5 degrees wide with a ball's own normals
  Meshes() {
    std::vector<double> p;
    std::vector<U> at;
    for (U row = 0; row <= 24; ++row)
      for (U k = 0; k < 48; ++k)
        for (const double v : {std::sin(row * M_PI / 24) * std::cos(k * M_PI / 24), std::sin(row * M_PI / 24) * std::sin(k * M_PI / 24), std::cos(row * M_PI / 24)}) p.push_back(v);
    for (U row = 0; row < 24; ++row)
      for (U k = 0; k < 48; ++k)
        for (const U i : {0u, 48u, 49u, 0u, 49u, 1u}) at.push_back(48 * (row + (i >= 48)) + (k + i % 48) % 48);
    ball = add(p, p, at);
  }
};
const Meshes& meshes() {
  static const Meshes m;
  return m;
}
regions::ResourceFn resources() {
  return [](const ir::Hash& h) { return meshes()(h); };
}
struct Box {
  std::array<float, 3> at, half;
  bool moves = false;
  float opacity = 1;
  bool lit = true;       // else it is a picture's, which no light falls on
  bool endless = false;  // the frame knows no box about it
  bool casts = true;
  std::array<float, 3> goes{};  // by so much from a quarter to three quarters of the shutter, about `at`
  float turns = 0;              // and about y, from flat at the first of them
};
const Box kFloor{{0, 0, -.5f}, {60, 60, .5f}};
scene::Draw3 draw_of(const Box& b) {
  scene::Draw3 w;
  w.mesh = meshes().cube;
  const auto place = [&](float by) {
    const float c = std::cos((by + .5f) * b.turns), s = std::sin((by + .5f) * b.turns);
    return scene::Mat4{b.half[0] * c, 0, -b.half[0] * s, 0, 0, b.half[1], 0, 0, b.half[2] * s, 0, b.half[2] * c, 0, b.at[0] + by * b.goes[0], b.at[1] + by * b.goes[1], b.at[2] + by * b.goes[2], 1};
  };
  if (b.goes == std::array<float, 3>{} && b.turns == 0) w.model = {place(0)};
  else w.model = {place(-.5f), place(.5f)};
  w.domain = b.lit ? schema::RadiometricDomain::SceneReferred : schema::RadiometricDomain::DisplayReferred;
  w.material.base_color = {.5f, .5f, .5f, b.opacity};
  w.translucent = b.opacity < 1, w.casts_shadows = b.casts;
  return w;
}
/// Seen from straight above, from `high` over the floor, `tall` metres of it.
scene::View from(float high, float tall, float x = 0) {
  scene::View v;
  v.frame_size = {16, 9};
  scene::CameraStep c;
  c.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -x, 0, -high, 1};
  c.projection = schema::Projection::Orthographic;
  c.ortho_height = tall, c.near = .01f, c.far = 100;
  v.steps = {c};
  return v;
}
/// From `high` over the floor, a little down along it: up to the horizon and over.
scene::View along(float high) {
  scene::View v;
  v.frame_size = {16, 9};
  scene::CameraStep c;
  const float s = std::sin(.035f), o = std::cos(.035f);
  c.view_from_world = {1, 0, 0, 0, 0, s, -o, 0, 0, o, s, 0, 0, -o * high, -s * high, 1};
  c.projection = schema::Projection::Perspective;
  c.vertical_fov = .6f, c.near = .05f, c.far = 1e5f;
  v.steps = {c};
  return v;
}
/// `keys`: where from the key views see it.
std::shared_ptr<const scene::FrameDescription> frame(const std::vector<Box>& boxes, const scene::View& view, const std::vector<scene::View>& keys, float weight = 0,
                                                     float loose = 1) {
  const auto seen = [&](const scene::View& v, bool all) {
    scene::DescriptionBuilder b;
    b.view(v);
    for (const Box& x : boxes)
      if (all || !x.moves) b.draw3(draw_of(x));
    return b.finish();
  };
  auto d = std::make_shared<scene::FrameDescription>(*seen(view, true));
  auto a = std::make_shared<scene::Around>();
  a->reach = 1.2f, a->weight = weight;
  for (std::uint32_t i = 0; i < boxes.size(); ++i) {
    a->still.push_back(!boxes[i].moves && boxes[i].lit);
    const float end = boxes[i].endless ? INFINITY : 1;
    if (boxes[i].moves) a->moving.push_back({i, {-end, -end, -end}, {end, end, end}, loose});
  }
  if (std::ranges::any_of(a->still, [](auto s) { return s != 0; }))
    for (const scene::View& v : keys) a->keys.push_back({seen(v, false), {}});
  d->around = a;
  return d;
}

/// What a thing leaves of a fill where it stands so many times the reach off.
double leaves(double x) { return std::min(x < .7 ? x / 2 : .35 + .65 * (x - .7) / (16 / 13. - .7), 1.); }
/// What arrives at a point of the floor: `way` meets something at a distance, or nothing (infinity).
Arrives summed(V at, const std::function<double(V at, V way)>& met, int kSide = 400) {
  double got[4]{};
  for (int j = 0; j < kSide; ++j)
    for (int i = 0; i < kSide; ++i) {
      const double u = (i + .5) / kSide, t = 2 * M_PI * (j + .5) / kSide, r = std::sqrt(u);
      const V way{r * std::cos(t), r * std::sin(t), std::sqrt(1 - u)};
      const double d = met(at, way);
      if (std::isinf(d)) got[0] += way[2], got[1] += 1 - way[2];
      got[3] += leaves(d / 1.2);
    }
  Arrives out;
  for (int k = 0; k < 4; ++k) out[k] = float(got[k] / (kSide * kSide));
  return out;
}
/// parts.slang's openFrame of a floor's normal, and opensAlong.
Opens opens_at(V at, const std::function<double(V at, V way)>& met) {
  constexpr V kFrom{.31021723, -.57039942, .76053256}, kAcross{.8784839, .47777195, 0}, kDown{-.36336112, .66811561, .6492998};
  const auto turned = [&](const V& v) {
    const double by = v[2] / (1 + kFrom[2]);
    return V{v[0] - by * kFrom[0], v[1] - by * kFrom[1], v[2] - by * (kFrom[2] + 1)};
  };
  const V across = turned(kAcross), down = turned(kDown);
  constexpr int kSide = 300;
  double got[8]{};
  for (int j = 0; j < kSide; ++j)
    for (int i = 0; i < kSide; ++i) {
      const double z = (i + .5) / kSide, t = 2 * M_PI * (j + .5) / kSide, r = std::sqrt(1 - z * z);
      const V way{r * std::cos(t), r * std::sin(t), z};
      if (!std::isinf(met(at, way))) continue;
      const double x = way[0] * across[0] + way[1] * across[1], y = way[0] * down[0] + way[1] * down[1], k = std::sqrt(2 / M_PI), third = 5 * z * z - 1;
      const double says[]{k / 2, k * std::sqrt(3) / 2 * x, k * std::sqrt(3) / 2 * y, k * std::sqrt(5) / 4 * (3 * z * z - 1), k * std::sqrt(15) / 4 * (x * x - y * y),
                          k * std::sqrt(15) / 2 * x * y, k * std::sqrt(21. / 32) * x * third, k * std::sqrt(21. / 32) * y * third};
      for (int c = 0; c < 8; ++c) got[c] += says[c];
    }
  Opens out;
  for (int c = 0; c < 8; ++c) out[c] = float(got[c] * 2 * M_PI / (kSide * kSide));
  return out;
}
/// The way to the first of the boxes.
double nearest(const std::vector<Box>& boxes, V at, V way) {
  double best = INFINITY;
  for (const Box& b : boxes) {
    double in = 0, out = INFINITY;
    for (int k = 0; k < 3; ++k) {
      const double lo = (b.at[k] - b.half[k] - at[k]) / way[k], hi = (b.at[k] + b.half[k] - at[k]) / way[k];
      in = std::max(in, std::min(lo, hi)), out = std::min(out, std::max(lo, hi));
    }
    if (in < out) best = std::min(best, in);
  }
  return best;
}

struct Off {
  double mean[4]{}, worst[4]{}, bias[4]{};
  U pixels = 0, dimmed = 0;
};
/// Every seventh pixel of the floor, of a picture of 180 lines, that `boxes` leave in view of one `tall` metres high.
Off off(const World& w, const std::vector<Arrives>& got, const std::vector<Box>& boxes, double tall, double high) {
  Off o;
  const U by = 7 * w.height / 180;
  for (U y = 3; y < w.height; y += by)
    for (U x = 3; x < w.width; x += by) {
      const double pixel = tall / w.height;
      const V at{(x + .5 - w.width / 2.) * pixel, (w.height / 2. - y - .5) * pixel, 0};
      bool under = false;  // something is between the camera and here, or stands within a pixel
      for (const Box& b : boxes)
        under |= b.at[2] - b.half[2] < high && std::abs(at[0] - b.at[0]) < b.half[0] + 2 * pixel && std::abs(at[1] - b.at[1]) < b.half[1] + 2 * pixel;
      if (under) continue;
      const Arrives e = summed(at, [&](V p, V way) { return nearest(boxes, p, way); });
      for (int k = 0; k < 4; ++k) {
        const double a = got[std::size_t(y) * w.width + x][k] - e[k];
        o.mean[k] += std::abs(a), o.bias[k] += a, o.worst[k] = std::max(o.worst[k], std::abs(a));
      }
      ++o.pixels, o.dimmed += e[0] + e[1] < .9;
    }
  for (int k = 0; k < 4; ++k) o.mean[k] /= o.pixels, o.bias[k] /= o.pixels;
  return o;
}

// An open floor under a sky gets all of it, whatever few rays were asked and in whichever way it was found.
TEST(SkyGpu, AnOpenFloorGetsAllOfTheSky) {
  PLD_SKY_OPEN(dev);
  std::printf("[sky] device %s\n", tk::validationTag(*dev).c_str());
  World w(*dev);
  for (const int what : {0, 1, 2}) {  // it alone; it moves; or it lies in a box that casts no shadow, and so keeps no light out
    Box floor = kFloor, about{{0, 0, 0}, {80, 80, 20}};
    floor.moves = what == 1;
    about.casts = false;
    std::vector<Arrives> got;
    std::vector<Opens> opens;
    ASSERT_NO_FATAL_FAILURE(w(frame(what == 2 ? std::vector{floor, about} : std::vector{floor}, from(10, 4), {from(10, 4)}), resources(), got, &opens));
    for (const Opens& a : opens)
      for (int c = 0; c < 8; ++c) ASSERT_NEAR(a[c], c ? 0 : 2.5066283, 4e-3) << what << ", sum " << c;
    for (const Arrives& a : got) {
      ASSERT_NEAR(a[0], 2. / 3, 1e-3) << what;
      ASSERT_NEAR(a[1], 1. / 3, 1e-3);
      ASSERT_NEAR(a[2], 0, 1e-3);
      ASSERT_EQ(a[3], 1);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// And so it does up to the horizon, where a pixel is many metres long: nothing that starts on it meets it.
TEST(SkyGpu, AnOpenFloorGetsAllOfItAsFarAsItIsSeen) {
  PLD_SKY_OPEN(dev);
  World w(*dev);
  for (const float side : {20.f, 200.f, 2000.f})
    for (const float high : {.3f, 4.6f})
      for (const bool moves : {false, true}) {
        const Box floor{{0, 0, -.5f}, {side, side, .5f}, moves};
        std::vector<Arrives> got;
        ASSERT_NO_FATAL_FAILURE(w(frame({floor}, along(high), {along(high)}), resources(), got));
        U seen = 0, dark = 0;
        float most = 0;
        const auto over = [&](U y) {  // whether the line of sight there passes over the floor's end
          const double up = (1 - 2. * y / w.height) * std::tan(.3), falls = std::sin(.035) - up * std::cos(.035);
          return falls <= 0 || high * (std::cos(.035) + up * std::sin(.035)) / falls >= side;
        };
        for (std::size_t i = 0; i < got.size(); ++i) {
          if (over(U(i / w.width))) continue;
          const Arrives& a = got[i];
          const float off = std::max({std::abs(a[0] - 2.f / 3), std::abs(a[1] - 1.f / 3), std::abs(a[2]), std::abs(a[3] - 1)});
          ++seen, dark += off > 1e-3f, most = std::max(most, off);
        }
        std::printf("[sky] a floor of %.0f m from %.1f m up%s: %u pixels see it, %u of them have less, by %.4f at most\n", 2 * side, high, moves ? ", moving" : "", seen, dark, most);
        EXPECT_GT(seen, w.width * w.height / 6);
        EXPECT_EQ(dark, 0u);
      }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The foot of a long wall, the gap under a wide roof and the ground about a low block: found in one key view, between two
// that see it from elsewhere, where none sees half of it, and by each frame for itself.
TEST(SkyGpu, WhatStandsInTheWayDarkensAsMuchAsItCovers) {
  PLD_SKY_OPEN(dev);
  World w(*dev);
  struct Case {
    const char* name;
    std::vector<Box> things;
    float high, tall;
  };
  const Case cases[]{{"a wall 2 m high", {{{-1.5f, 0, 1}, {.5f, 50, 1}}}, 10, 3},
                     {"a corner", {{{-1.5f, 0, 3}, {.5f, 50, 3}}, {{0, 1.6f, 3}, {50, .5f, 3}}}, 10, 3},
                     {"a roof 1 m up", {{{-10, 0, 1.05f}, {10, 50, .05f}}}, .9f, 1.8f},
                     {"a block", {{{0, 0, .2f}, {.4f, .4f, .2f}}}, 10, 2.5f}};
  for (const Case& c : cases) {
    const auto eye = from(c.high, c.tall);
    const float aside = .4f * c.tall * 16 / 9;
    struct How {
      const char* name;
      std::vector<scene::View> keys;
      float weight;
      int moves;  // 0 nothing, 1 the things and not the floor, 2 all
      float loose = 1;
      bool endless = false;
    };
    for (const How& h : {How{"one key view", {eye}, 0, 0}, How{"two from elsewhere", {from(c.high, c.tall, -.1f * aside), from(c.high, c.tall, .15f * aside)}, .3f, 0},
                         How{"half unseen", {from(c.high, c.tall, 3 * aside)}, 0, 0}, How{"moving", {eye}, 0, 1}, How{"about to rest", {eye}, 0, 1, 1 / 30.f}, How{"without an end", {eye}, 0, 1, 1, true},
                         How{"all moving", {}, 0, 2}}) {
      std::vector<Box> boxes{kFloor};
      boxes[0].moves = h.moves == 2;
      for (Box b : c.things) b.moves = h.moves > 0, b.endless = h.endless, boxes.push_back(b);
      std::vector<Arrives> got;
      ASSERT_NO_FATAL_FAILURE(w(frame(boxes, eye, h.keys, h.weight, h.loose), resources(), got));
      const Off o = off(w, got, c.things, c.tall, c.high);
      std::printf("[sky] %-16s %-18s overhead %.4f (%+.4f) horizon %.4f (%+.4f) fill %.4f (%+.4f), at most %.3f %.3f %.3f, of %u, %u dimmed\n", c.name, h.name, o.mean[0],
                  o.bias[0], o.mean[1], o.bias[1], o.mean[3], o.bias[3], o.worst[0], o.worst[1], o.worst[3], o.pixels, o.dimmed);
      EXPECT_GT(o.pixels, 300u);
      for (const int k : {0, 1, 3}) {
        EXPECT_LT(o.mean[k], .01) << c.name << ", " << h.name << ", part " << k;
        // A still surface asks nothing about a moving thing that covers little of its half sphere.
        EXPECT_LT(std::abs(o.bias[k]), h.moves == 1 && h.loose == 1 ? .01 : .005) << c.name << ", " << h.name << ", part " << k;
        EXPECT_LT(o.worst[k], .1) << c.name << ", " << h.name << ", part " << k;
      }
      EXPECT_LT(o.worst[2], 1e-6) << "the ground's light comes from below";
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A picture of twice the key views' lines finds light on a coarser grid, and what moves in it, and what of it is see-through,
// asks at every fourth pixel: no less right for it.
TEST(SkyGpu, ALargePictureSharesOverMorePixels) {
  PLD_SKY_OPEN(dev);
  World w(*dev);
  w.width = 1920, w.height = 1080, w.group = group_of({540, 4, 16});
  const std::vector<Box> wall{{{-1.5f, 0, 1}, {.5f, 50, 1}}}, block{{{0, 0, .2f}, {.4f, .4f, .2f}}};
  for (const auto* things : {&wall, &block})
    for (const int moves : {0, 1, 2, 3}) {  // nothing, the things, all, the things and a floor that is glass
      std::vector<Box> boxes{kFloor};
      boxes[0].moves = moves == 2;
      if (moves == 3) boxes[0].opacity = .9999f;
      for (Box b : *things) b.moves = moves == 1 || moves == 2, boxes.push_back(b);
      const auto eye = from(10, 2.5f);
      std::vector<Arrives> got;
      w.front = moves == 3;
      ASSERT_NO_FATAL_FAILURE(w(frame(boxes, eye, moves == 2 ? std::vector<scene::View>{} : std::vector<scene::View>{eye}), resources(), got));
      const Off o = off(w, got, *things, 2.5, 10);
      std::printf("[sky] large, %zu, %d: overhead %.4f (%+.4f) horizon %.4f (%+.4f) fill %.4f (%+.4f), at most %.3f %.3f %.3f\n", things->size(), moves, o.mean[0], o.bias[0], o.mean[1],
                  o.bias[1], o.mean[3], o.bias[3], o.worst[0], o.worst[1], o.worst[3]);
      for (const int k : {0, 1, 3}) {
        EXPECT_LT(o.mean[k], .012) << moves << ", part " << k;
        EXPECT_LT(std::abs(o.bias[k]), moves == 1 ? .01 : .005) << moves << ", part " << k;
        EXPECT_LT(o.worst[k], .12) << moves << ", part " << k;
      }
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Where a floor is open beside a wall and under a roof, by the sums that key views hold; and in a room with no way out not at all.
TEST(SkyGpu, WhereASurfaceIsOpen) {
  PLD_SKY_OPEN(dev);
  World w(*dev);
  struct Case {
    const char* name;
    std::vector<Box> things;
    float high, tall;
  };
  for (const Case& c : {Case{"a wall 2 m high", {{{-1.5f, 0, 1}, {.5f, 50, 1}}}, 10, 3}, Case{"a corner", {{{-1.5f, 0, 3}, {.5f, 50, 3}}, {{0, 1.6f, 3}, {50, .5f, 3}}}, 10, 3},
                        Case{"a roof 1 m up", {{{-10, 0, 1.05f}, {10, 50, .05f}}}, .9f, 1.8f}, Case{"a lid", {{{0, 0, 1.05f}, {7000, 7000, .05f}}}, .9f, 1.8f}})
    for (const int moves : {0, 1, 2}) {  // nothing, the things, all
      std::vector<Box> boxes{kFloor};
      boxes[0].moves = moves == 2;
      for (Box b : c.things) b.moves = moves > 0, boxes.push_back(b);
      const auto eye = from(c.high, c.tall);
      std::vector<Arrives> got;
      std::vector<Opens> opens;
      ASSERT_NO_FATAL_FAILURE(w(frame(boxes, eye, moves == 2 ? std::vector<scene::View>{} : std::vector<scene::View>{eye}), resources(), got, &opens));
      double mean[8]{}, bias[8]{}, worst = 0;
      U pixels = 0;
      for (U y = 3; y < w.height; y += 7)
        for (U x = 3; x < w.width; x += 7) {
          const double pixel = c.tall / w.height;
          const V at{(x + .5 - w.width / 2.) * pixel, (w.height / 2. - y - .5) * pixel, 0};
          if (std::ranges::any_of(c.things, [&](const Box& b) {
                return b.at[2] - b.half[2] < c.high && std::abs(at[0] - b.at[0]) < b.half[0] + 2 * pixel && std::abs(at[1] - b.at[1]) < b.half[1] + 2 * pixel;
              }))
            continue;
          const Opens e = opens_at(at, [&](V p, V way) { return nearest(c.things, p, way); });
          for (int k = 0; k < 8; ++k) {
            const double a = opens[std::size_t(y) * w.width + x][k] - e[k];
            mean[k] += std::abs(a), bias[k] += a, worst = std::max(worst, std::abs(a));
          }
          ++pixels;
        }
      EXPECT_GT(pixels, 300u);
      std::printf("[sky] open: %-16s %d moving, off by", c.name, moves);
      for (int k = 0; k < 8; ++k) {
        mean[k] /= pixels, bias[k] /= pixels;
        std::printf(" %.3f (%+.3f)", mean[k], bias[k]);
        EXPECT_LT(mean[k], .15) << c.name << ", " << moves << ", sum " << k;
        EXPECT_LT(std::abs(bias[k]), .08) << c.name << ", " << moves << ", sum " << k;
      }
      std::printf(", at most %.2f\n", worst);
      if (std::string(c.name) == "a lid") EXPECT_LT(worst, 1e-5);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

/// Boxes in a heap, some of which move.
std::shared_ptr<const scene::FrameDescription> heap(U seed) {
  std::mt19937 random(seed);
  const auto u = [&](float a, float b) { return a + (b - a) * float(random() >> 8) / float(1 << 24); };
  std::vector<Box> boxes{kFloor};
  for (U k = 0; k < 60; ++k) boxes.push_back({{u(-1.6f, 1.6f), u(-.9f, .9f), u(0, 1)}, {u(.004f, .2f), u(.004f, .2f), u(.004f, .3f)}, seed % 2 && k % 7 == 3});
  return frame(boxes, from(10, 2, .1f * float(seed)), {from(10, 2, .3f), from(10, 2, .9f)}, .25f * float(seed));
}

// Pillars a pixel wide and of all heights, as grass is seen from above: none shares a plane with another. Each asks for itself, and
// what it finds is right on the whole and no further off than so few rays are. A blurred frame's second view asks nobody about
// what the first has shown.
TEST(SkyGpu, WhatSharesWithNobodyAsksForItself) {
  PLD_SKY_OPEN(dev);
  constexpr int kWide = 64, kTall = 36;
  constexpr float kPixel = .05f;
  std::mt19937 random(5);
  std::vector<float> top(kWide * kTall);
  std::vector<Box> boxes{kFloor};
  const auto place = [&](int x, int y) { return std::array<float, 2>{(float(x) + .5f - kWide / 2) * kPixel, (kTall / 2 - float(y) - .5f) * kPixel}; };
  for (int y = 0; y < kTall; ++y)
    for (int x = 0; x < kWide; ++x) {
      const float high = top[y * kWide + x] = .1f + .7f * float(random() >> 8) / float(1 << 24);
      boxes.push_back({{place(x, y)[0], place(x, y)[1], high / 2}, {kPixel / 2, kPixel / 2, high / 2}, true});
    }
  const auto scene = frame(boxes, from(10, kTall * kPixel), {});
  std::vector<Arrives> got[2];
  for (const bool second : {false, true}) {
    World w(*dev);
    w.width = kWide, w.height = kTall, w.second = w.whole = second;
    ASSERT_NO_FATAL_FAILURE(w(scene, resources(), got[second]));
  }
  double first = 0, second = 0, apart = 0, bias = 0;
  int count = 0;
  for (int y = 2; y < kTall; y += 4)
    for (int x = 2; x < kWide; x += 4, ++count) {
      const V at{place(x, y)[0], place(x, y)[1], top[y * kWide + x]};
      const Arrives e = summed(at, [&](V p, V way) { return nearest(boxes, p, way); }, 40);
      const auto sky = [&](const Arrives& a) { return a[0] + a[1] - e[0] - e[1]; };
      const double a = sky(got[0][y * kWide + x]), b = sky(got[1][y * kWide + x]);
      first += a * a, second += b * b, apart = std::max(apart, std::abs(a - b)), bias += a;
    }
  const auto rms = [&](double v) { return std::sqrt(v / count); };
  std::printf("[sky] %d pillars: off by %.3f, the second view by %.3f, %.4f apart at most; by %.3f on the whole\n", count, rms(first), rms(second), apart, bias / count);
  EXPECT_LT(rms(first), .11);
  EXPECT_LT(rms(second), .11);
  EXPECT_LT(apart, .004);
  EXPECT_LT(std::abs(bias / count), .03);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A tile that goes past low over a floor, and by a wall, while the shutter is open: over the whole of it the floor is told of a shade that lies along
// all of the tile's way, the same in both of a blurred frame's views; and the tile's own top has what of the wall is by it at each moment.
TEST(SkyGpu, WhatPassesShadesAllOfItsWay) {
  PLD_SKY_OPEN(dev);
  constexpr float kFar = 1.2f, kTall = 3;
  const Box tile{{0, 0, .2f}, {.25f, .25f, .05f}, true, 1, true, false, true, {kFar, 0, 0}}, wall{{.8f, .6f, .75f}, {.1f, .1f, .75f}};
  const std::vector<Box> boxes{kFloor, tile, wall};
  const auto scene = frame(boxes, from(10, kTall), {from(10, kTall)});
  const auto at_moment = [&](int m) {
    std::vector<Box> then = boxes;
    then[1].at[0] += kFar * float((2 * m + 1) / 8. - 1), then[1].goes = {};
    return then;
  };
  std::vector<Arrives> got[2];
  for (const U step : {0u, 1u}) {
    World w(*dev);
    w.steps = 2, w.step = step, w.whole = true, w.second = step != 0;
    ASSERT_NO_FATAL_FAILURE(w(scene, resources(), got[step]));
  }
  const U width = 320, height = 180;
  const double pixel = double(kTall) / height;
  double off[2]{}, worst[2]{}, apart = 0, top = 0, once_top = 0, most = 0, still[2]{};
  std::array<U, 3> where{};
  int floor = 0, tops = 0;
  for (U y = 3; y < height; y += 5)
    for (U x = 3; x < width; x += 5) {
      const V at{(x + .5 - width / 2.) * pixel, (height / 2. - y - .5) * pixel, 0};
      const auto in = [&](double middle, double half, double more) { return std::abs(at[0] - middle) < half + more && std::abs(at[1]) < .25 + more; };
      if (std::abs(at[0] - .8) < .1 + 3 * pixel && std::abs(at[1] - .6) < .1 + 3 * pixel) continue;
      const bool under[2]{in(-kFar / 2, .25, 3 * pixel), in(kFar / 2, .25, 3 * pixel)};
      const auto sky = [](const Arrives& a) { return double(a[0] + a[1]); };
      if (under[0] || under[1]) {  // the tile's top, as it stands in that view
        for (const U step : {0u, 1u}) {
          const double middle = step ? kFar / 2 : -kFar / 2;
          if (!in(middle, .25, -6 * pixel)) continue;
          double e = 0;
          for (int m = 0; m < 8; ++m) {
            const auto then = at_moment(m);
            e += sky(summed({at[0] - middle + then[1].at[0], at[1], .25}, [&](V p, V way) { return nearest(then, p, way); }, 60)) / 8;
          }
          const auto then = at_moment(step ? 5 : 1);  // next to that of the view
          const double a = std::abs(sky(got[step][y * width + x]) - e);
          once_top += std::abs(sky(summed({at[0] - middle + then[1].at[0], at[1], .25}, [&](V p, V way) { return nearest(then, p, way); }, 60)) - e);
          if (a > most) most = a, where = {x, y, step};
          top += a, ++tops;
        }
        continue;
      }
      double e = 0;
      for (int m = 0; m < 8; ++m) {
        const auto then = at_moment(m);
        e += sky(summed(at, [&](V p, V way) { return nearest(then, p, way); }, 60)) / 8;
      }
      ++floor;
      for (const U step : {0u, 1u}) {
        const double a = std::abs(sky(got[step][y * width + x]) - e);
        off[step] += a, worst[step] = std::max(worst[step], a);
        auto once = boxes;
        once[1].at[0] += step ? kFar / 2 : -kFar / 2;
        still[step] = std::max(still[step], std::abs(sky(summed(at, [&](V p, V way) { return nearest(once, p, way); }, 60)) - e));
      }
      apart = std::max(apart, std::abs(sky(got[0][y * width + x]) - sky(got[1][y * width + x])));
    }
  std::printf("[sky] a tile goes past: %d places of the floor off by %.4f and %.4f, %.4f and %.4f at most (a shade at one moment: %.3f), the views %.4f apart; %d of its top by %.4f, %.4f at most, at %u %u of view %u (one moment's: %.4f)\n", floor, off[0] / floor,
              off[1] / floor, worst[0], worst[1], std::max(still[0], still[1]), apart, tops, top / tops, most, where[0], where[1], where[2], once_top / tops);
  for (const U step : {0u, 1u}) {
    EXPECT_LT(off[step] / floor, .012);
    EXPECT_LT(worst[step], .09);
  }
  EXPECT_LT(apart, .05);
  EXPECT_LT(top, .6 * once_top);
  EXPECT_LT(most, .08);
  EXPECT_GT(std::max(still[0], still[1]), .2);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A plate that tilts while the shutter is open: what the second view takes from the first is what arrives at it as it faces then.
TEST(SkyGpu, WhatTurnsIsLitAsItFaces) {
  PLD_SKY_OPEN(dev);
  Box plate{{0, 0, 1}, {.8f, .8f, .02f}, true};
  plate.turns = .9f;
  const auto scene = frame({kFloor, plate}, from(10, 3), {});
  std::vector<Arrives> got[3];  // the first view; the second one by itself; and from the first
  for (const int k : {0, 1, 2}) {
    World w(*dev);
    w.steps = 2, w.step = k != 0, w.whole = true, w.second = k == 2;
    ASSERT_NO_FATAL_FAILURE(w(scene, resources(), got[k]));
  }
  double apart = 0, turned = 0;
  int pixels = 0;
  for (U y = 90 - 36; y <= 90 + 36; y += 3)
    for (U x = 160 - 20; x <= 160 + 20; x += 3, ++pixels)
      for (int c = 0; c < 3; ++c) {
        const std::size_t at = y * 320 + x;
        apart += std::abs(got[2][at][c] - got[1][at][c]), turned = std::max(turned, double(std::abs(got[1][at][c] - got[0][at][c])));
      }
  std::printf("[sky] a plate that tilts: from the first view %.4f from what it finds by itself, which is %.3f from the first's\n", apart / (3 * pixels), turned);
  EXPECT_LT(apart / (3 * pixels), .01);
  EXPECT_GT(turned, .08);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The same light from a renderer of its own, after other frames, with key views kept or made again, and after rooms that
// were too small.
TEST(SkyGpu, TheSameBytesWhateverCameBefore) {
  PLD_SKY_OPEN(dev);
  std::vector<std::vector<Arrives>> alone(4);
  U tried = 0;
  for (U k = 0; k < 4; ++k) {
    World w(*dev);
    w.width = 640, w.height = 360, w.room = 64;
    ASSERT_NO_FATAL_FAILURE(w(heap(k), resources(), alone[k]));
    tried += w.attempts > 1;
  }
  EXPECT_EQ(tried, 4u) << "none had more to say than fits in the room it was given";
  World w(*dev);
  w.width = 640, w.height = 360;
  for (const U k : {3, 1, 0, 2, 2, 0, 3, 1}) {
    std::vector<Arrives> got;
    ASSERT_NO_FATAL_FAILURE(w(heap(k), resources(), got));
    U other = 0;
    float most = 0;
    for (std::size_t i = 0; i < got.size(); ++i) {
      other += got[i] != alone[k][i];
      for (int c = 0; c < 4; ++c) most = std::max(most, std::abs(got[i][c] - alone[k][i][c]));
    }
    EXPECT_EQ(other, 0u) << "pixels of frame " << k << ", by " << most << " at most";
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Panes in a room that no sky gets into: each side of one takes its part, whatever their order in the scene, and one past
// the ceiling takes none. More of them than a ray keeps by it.
TEST(SkyGpu, PanesTakeTheirPartInAnyOrderAndNoneBehindAWall) {
  PLD_SKY_OPEN(dev);
  World w(*dev);
  w.width = 320, w.height = 180;
  const auto pane = [](float z, float opacity, bool moves) { return Box{{0, 0, z}, {55, 55, .01f}, moves, opacity}; };
  for (const int moves : {0, 1, 2}) {  // none, the panes, the ceiling
    const auto shown = [&](const std::vector<int>& order, std::vector<Arrives>& got) {
      const Box things[]{{{0, 0, 1.05f}, {60, 60, .05f}, moves == 2}, pane(.2f, .1f, moves == 1), pane(.4f, .2f, moves == 1), pane(.6f, .3f, moves == 1),
                         pane(1.5f, .5f, moves == 1), pane(1.7f, .7f, moves == 1)};
      std::vector<Box> boxes{kFloor};
      for (const int k : order) boxes.push_back(things[k]);
      w(frame(boxes, from(.1f, 1), {from(.1f, 1)}), resources(), got);
    };
    std::vector<Arrives> bare, all, turned, without;
    ASSERT_NO_FATAL_FAILURE(shown({0}, bare));
    ASSERT_NO_FATAL_FAILURE(shown({0, 1, 2, 3, 4, 5}, all));
    ASSERT_NO_FATAL_FAILURE(shown({5, 3, 0, 4, 2, 1}, turned));
    ASSERT_NO_FATAL_FAILURE(shown({2, 3, 1, 0}, without));
    // What of a fill a thing leaves (leaves) comes as much as the thing is
    // seen past those before it. The sides of a pane are two.
    double want = 0;
    constexpr int kWays = 100000;
    for (int i = 0; i < kWays; ++i) {
      const double up = std::sqrt((i + .5) / kWays), ceiling = 1 / up;
      double free = 0, seen = 1;
      for (const auto& [z, opacity] : {std::pair{.2, .1}, {.4, .2}, {.6, .3}})
        for (const double side : {z - .01, z + .01})
          if (side < up * ceiling) free += seen * opacity * leaves(side / up / 1.2), seen *= 1 - opacity;
      want += (free + seen * leaves(ceiling / 1.2)) / kWays;
    }
    U other = 0, behind = 0;
    double most = 0;
    for (std::size_t i = 0; i < all.size(); ++i) {
      other += all[i] != turned[i];
      // Where the ceiling moves, a key view has the panes without it, and rays of the frame take back what they let by.
      // Between two pixels of a key view its light is told to a hundredth or so.
      for (int k = 0; k < 4; ++k) behind += std::abs(all[i][k] - without[i][k]) > (moves == 2 ? 1e-2 : 0);
      most = std::max(most, std::abs(all[i][3] - want));
      ASSERT_LT(all[i][0] + all[i][1], moves == 2 ? 1e-3 : 1e-9) << "pixel " << i << ", " << moves;
    }
    EXPECT_GT(bare[0][3], all[0][3] + .1) << moves;
    EXPECT_LT(most, .03) << moves << ", of " << want;
    EXPECT_EQ(other, 0u) << "pixels, by the panes' order, " << moves;
    EXPECT_EQ(behind, 0u) << "pixels, by what is past the ceiling, " << moves;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A thing that fades in takes as much when it is all but opaque as when it is.
TEST(SkyGpu, AFadeEndsWhereItIsOpaque) {
  PLD_SKY_OPEN(dev);
  World w(*dev);
  for (const bool moves : {false, true}) {
    const auto shown = [&](float opacity, std::vector<Arrives>& got) {
      w(frame({kFloor, {{0, 0, .4f}, {55, 55, .01f}, moves, opacity}}, from(.35f, .5f), {from(.35f, .5f)}), resources(), got);
    };
    std::vector<Arrives> almost, opaque;
    ASSERT_NO_FATAL_FAILURE(shown(.9999f, almost));
    ASSERT_NO_FATAL_FAILURE(shown(1, opaque));
    double most = 0;
    for (std::size_t i = 0; i < opaque.size(); ++i)
      for (int k = 0; k < 4; ++k) most = std::max<double>(most, std::abs(almost[i][k] - opaque[i][k]));
    EXPECT_LT(most, 1e-2) << moves;
    EXPECT_GT(opaque[0][3], .1);
  }
}

// A moving tile, and a picture's, flush in a still floor by a wall: neither side of the seam takes from the other what does
// not hold for it.
TEST(SkyGpu, ATileFlushInAFloorLeavesNoSeam) {
  PLD_SKY_OPEN(dev);
  World w(*dev);
  for (const int wall : {0, 1})      // it stands, or moves
    for (const int tile : {0, 1, 2}) {  // as the floor, moving, a picture's
      const Box stands{{0, 1.6f, 1}, {50, .5f, 1}, wall == 1};
      std::vector<Box> boxes{{{-30, 0, -.5f}, {30, 60, .5f}}, {{30, 0, -.5f}, {30, 60, .5f}, tile == 1, 1, tile != 2}, stands};
      std::vector<Arrives> got;
      ASSERT_NO_FATAL_FAILURE(w(frame(boxes, from(10, 3), {from(10, 3)}), resources(), got));
      double most = 0;
      for (U y = 40; y < w.height; y += 5)  // clear of the wall itself
        for (U x = w.width / 2 - 12; x < w.width / 2 + (tile == 2 ? 0 : 12); ++x) {
          const double pixel = 3. / w.height;
          const Arrives e = summed({(x + .5 - w.width / 2.) * pixel, (w.height / 2. - y - .5) * pixel, 0}, [&](V p, V way) { return nearest({stands}, p, way); });
          for (const int k : {0, 1, 3}) most = std::max<double>(most, std::abs(got[std::size_t(y) * w.width + x][k] - e[k]));
        }
      EXPECT_LT(most, .06) << "wall " << wall << ", tile " << tile;
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A ball of facets on a table: its underside is told the fill of a round thing, and not one number a facet.
TEST(SkyGpu, ABallOfFacetsIsShadedAsARoundOne) {
  PLD_SKY_OPEN(dev);
  World w(*dev);
  constexpr double kRadius = .15, kReach = .25, kTall = .22, kMiddle = .1;
  scene::View eye;
  eye.frame_size = {16, 9};
  scene::CameraStep c;
  c.view_from_world = {1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0, 0, -float(kMiddle), -5, 1};
  c.projection = schema::Projection::Orthographic;
  c.ortho_height = float(kTall), c.near = .01f, c.far = 100;
  eye.steps = {c};
  for (const bool moves : {false, true}) {
    const auto seen = [&] {
      scene::DescriptionBuilder b;
      b.view(eye), b.draw3(draw_of(kFloor));
      scene::Draw3 ball = draw_of({{0, 0, float(kRadius)}, {float(kRadius), float(kRadius), float(kRadius)}});
      ball.mesh = meshes().ball;
      b.draw3(ball);
      return b.finish();
    };
    auto d = std::make_shared<scene::FrameDescription>(*seen());
    auto a = std::make_shared<scene::Around>();
    a->reach = float(kReach), a->still = {!moves, !moves};
    if (moves) a->moving = {{0, {-1, -1, -1}, {1, 1, 1}, 1}, {1, {-1, -1, -1}, {1, 1, 1}, 1}};
    else a->keys.push_back({seen(), {}});
    d->around = a;
    std::vector<Arrives> got;
    ASSERT_NO_FATAL_FAILURE(w(d, resources(), got));
    double mean = 0, worst = 0, step = 0;
    U rows = 0;
    for (const U x : {w.width / 2, w.width / 2 + 30, w.width / 2 - 45}) {
      double last = 0;
      const double across = (x + .5 - w.width / 2.) * kTall / w.height;
      for (U y = 0, first = 1; y < w.height; ++y) {
        const double z = kMiddle + (w.height / 2. - y - .5) * kTall / w.height, up = (z - kRadius) / kRadius;
        if (z < .02 || up > .2 || across * across + (z - kRadius) * (z - kRadius) > .8 * kRadius * kRadius) continue;
        constexpr int kSide = 200;
        double open = 0;  // about a normal so far up, past a floor `z` below
        for (int j = 0; j < kSide; ++j)
          for (int i = 0; i < kSide; ++i) {
            const double u = (i + .5) / kSide, r = std::sqrt(u), down = -(std::sqrt(1 - u) * up + r * std::cos(2 * M_PI * (j + .5) / kSide) * std::sqrt(1 - up * up));
            open += down > 0 ? leaves(z / down / kReach) : 1;
          }
        const double by = got[std::size_t(y) * w.width + x][3] - open / (kSide * kSide);
        mean += std::abs(by), worst = std::max(worst, std::abs(by)), ++rows;
        if (!first) step = std::max(step, std::abs(by - last));
        last = by, first = 0;
      }
    }
    std::printf("[sky] a ball of facets%s: the fill off by %.4f, at most %.4f, and from a row to the next %.4f, of %u\n", moves ? " that moves" : "", mean / rows, worst, step, rows);
    EXPECT_GT(rows, 200u);
    EXPECT_LT(mean / rows, .006);
    EXPECT_LT(worst, moves ? .06 : .03);
    EXPECT_LT(step, .02);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A pane that lies a pixel over the floor has the light of its own place, not of the floor under it.
TEST(SkyGpu, APaneOnAFloorIsNotTheFloor) {
  PLD_SKY_OPEN(dev);
  World w(*dev);
  w.front = true;
  const float pixel = 3.f / float(w.height);
  std::vector<Arrives> got;
  ASSERT_NO_FATAL_FAILURE(w(frame({kFloor, {{0, 0, pixel / 2}, {1, 1, pixel / 4}, false, .9f}}, from(10, 3), {from(10, 3)}), resources(), got));
  const Arrives& middle = got[std::size_t(w.height / 2) * w.width + w.width / 2];
  EXPECT_NEAR(middle[0], 2. / 3, .02);
  EXPECT_NEAR(middle[3], 1, .01);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A block of 8 mm on a table of 5 cm is as dark at its foot as one of 40 cm in a room.
TEST(SkyGpu, ASmallSceneIsShadedAsALargeOne) {
  PLD_SKY_OPEN(dev);
  World w(*dev);
  const auto shown = [&](float scale, std::vector<Arrives>& got) {
    std::vector<Box> boxes{kFloor, {{0, 0, .2f}, {.4f, .4f, .2f}}};
    for (Box& b : boxes)
      for (int k = 0; k < 3; ++k) b.at[k] *= scale, b.half[k] *= scale;
    auto view = from(10 * scale, 2.5f * scale);
    view.steps[0].near *= scale;
    w(frame(boxes, view, {view}), resources(), got);
  };
  std::vector<Arrives> large, small;
  ASSERT_NO_FATAL_FAILURE(shown(1, large));
  ASSERT_NO_FATAL_FAILURE(shown(.02f, small));
  double mean = 0, most = 0;
  for (std::size_t i = 0; i < large.size(); ++i) {
    const double by = std::abs(double(large[i][0]) - small[i][0]) + std::abs(double(large[i][1]) - small[i][1]);
    mean += by / double(large.size()), most = std::max(most, by);
  }
  std::printf("[sky] a scene of 5 cm beside one of 2.5 m: %.5f apart, at most %.3f\n", mean, most);
  EXPECT_LT(mean, 3e-4);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// ---- what surfaces send on (view3d/sent_grid.h) ----

constexpr U kSentPoints = 4096;
/// As many places as a scene may have about a room of 8 x 6 x 3 m, the last three far outside of it, each with light of its own; seen from `origin`. They
/// reach as far as a build's do, a few places apart, and lie on whole steps as a frame's do.
scene::Scene3 sending(const std::array<double, 3>& origin) {
  std::mt19937 dice(7);
  std::uniform_real_distribution<float> one(0, 1);
  scene::Scene3 s;
  std::ranges::copy(origin, s.origin.begin());
  ir::SentValue v{std::vector<ir::SentValue::Place>(ir::kMostSentPlaces)};
  const float near = 2 * std::sqrt(64.f / ir::kMostSentPlaces);
  for (U k = 0; k < ir::kMostSentPlaces; ++k) s.sent.reaches.push_back(k + 3 >= ir::kMostSentPlaces ? 4 : near * (.8f + .4f * one(dice)));
  const double step = ir::sent_step(s.sent.reaches);
  for (U k = 0; k < ir::kMostSentPlaces; ++k) {
    std::array<double, 3> at{8. * one(dice) - 4, 6. * one(dice) - 3, 3. * one(dice)};
    at[k % 3] = k % 2 ? (k % 3 == 2 ? 3 : 4 - k % 3) : k % 3 == 2 ? 0 : -(4. - k % 3);  // on its walls
    const bool far = k + 3 >= ir::kMostSentPlaces;
    if (far) at[k + 3 - ir::kMostSentPlaces] += 60;
    for (double& x : at) x = std::nearbyint(x / step) * step;
    s.sent.places.push_back({float(at[0] - origin[0]), float(at[1] - origin[1]), float(at[2] - origin[2])});
    for (U c = 0; c < 3; ++c) {
      const float level = 30 * one(dice) * one(dice);
      v.at[k][c] = {level, level * (one(dice) - .5f), level * (one(dice) - .5f), level * (one(dice) - .5f), .2f * level * one(dice)};
    }
  }
  s.sent.light.values = {v};
  return s;
}
std::vector<std::array<float, 4>> sent_points() {  // in the world: most in the room, some about it
  std::mt19937 dice(11);
  std::uniform_real_distribution<float> one(0, 1);
  std::vector<std::array<float, 4>> out(kSentPoints);
  for (U k = 0; k < kSentPoints; ++k) {
    const float wide = k % 8 ? 1 : 8;
    out[k] = {wide * (8 * one(dice) - 4), wide * (6 * one(dice) - 3), wide * 3 * one(dice), 0};
  }
  return out;
}
/// The places' mean at a point, as the build that measured them takes it: sixteen numbers, the last of them 0.
std::array<double, 16> sent_mean(const ir::SentAround& s, const std::array<double, 3>& at) {
  std::array<double, 16> out{};
  double all = 0;
  for (const bool beyond : {false, true}) {
    if (beyond && all > 0) break;
    for (std::size_t k = 0; k < s.places.size(); ++k) {
      double d2 = 0;
      for (int x = 0; x < 3; ++x) d2 += (s.places[k][x] - at[x]) * (s.places[k][x] - at[x]);
      const double by = 1 / std::pow(double(ir::kSentFar) * s.reaches[k], 2), t = beyond ? 1 / (1 + d2 * by) : 1 - d2 * by;
      if (t <= 0) continue;
      const double w = by * (beyond ? t * t * t * t : t * t * t);
      all += w;
      for (int c = 0; c < 3; ++c) {
        for (int x = 0; x < 4; ++x) out[4 * c + x] += w * s.light.at(0).at[k][c][x];
        out[12 + c] += w * s.light.at(0).at[k][c][4];
      }
    }
  }
  for (double& v : out) v /= all;
  return out;
}

struct ReadSentPush {  // shaders/sky/read_sent.slang
  A light, out;
  U points, pad;
  A sums, linear;
};
static_assert(sizeof(ReadSentPush) == check::push::read_sent::g::size);
void register_sent_reader(Registry& r) {
  std::string why;
  NodeKind k;
  k.id = "check.read_sent";
  k.stage = Stage::Frame, k.conversion = Conversion::Ingest;
  PortDecl in;
  in.name = "grid";
  k.inputs = {in};
  Raster raster;
  raster.grid = Grid::frame();
  k.output = fixed({Domain::DisplayLinear, Structure::PerPixel, Coverage::None, raster});
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component words;
  words.name = "sums", words.kind = gpu::SlotKind::Bytes, words.record_bytes = 4, words.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({"check.sent", {words}, ""}, &why)) << why;
  Implementation i;
  i.kind = "check.read_sent", i.id = "read";
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {"check.sent", "", {{view3d::kSentGridForm}}};
  i.exec.modules = {check::read_sent()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{i.exec.modules[0], "csReadSent", "check.read_sent"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext& pc) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"points", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate p;
    p.name = "read sent", p.cost = loop::test::fixture_cost(pc);
    p.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::input(0, 0, 0), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::output(Port::Main, 0), gpu::Access::Write, gpu::kStageCompute}};
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.outputs = [](const SizeContext&) { return std::vector<std::vector<A>>{{A(kSentPoints) * 64}}; };
  i.exec.sizes = [](const SizeContext&) {
    Sizes s;
    s.slots = {sizeof(view3d::AroundLight) + kSentPoints * 16};
    return s;
  };
  i.exec.cpu = [](const CpuContext& c) {
    const auto& view = *regions::FrameContext::from(c.frame).producers.view;
    const view3d::SentPlaces& s = view.view3d.sent.at(0);
    view3d::AroundLight a{};
    std::ranges::copy(s.middle, a.middle), std::ranges::copy(s.finer, a.finer), std::ranges::copy(s.first, a.first), std::ranges::copy(s.knots, a.knots);
    a.middle[3] = s.most;
    auto points = sent_points();
    for (auto& p : points)
      for (int x = 0; x < 3; ++x) p[x] = float(double(p[x]) - view.source->scene3->origin[x]);
    std::memcpy(c.stream[0].data(), &a, sizeof a), std::memcpy(c.stream[0].data() + sizeof a, points.data(), points.size() * 16);
  };
  i.exec.record = [](RecordContext& c) {
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    const ReadSentPush p{e->address(c.uses[0].at(0)), e->address(c.uses[2].at(0)), kSentPoints, 0, e->handle(c.uses[1].at(0)), regions::FrameContext::from(c.frame).producers.view->smooth()};
    e->dispatch(c.pipelines[0], &p, sizeof p, (kSentPoints + 63) / 64);
    e->end();
  };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) ASSERT_TRUE(r.prefer("check.read_sent", cls, {"read"}, &why)) << why;
}

// Between the grid's knots a point is told what the places' own mean there is, and from wherever the camera counts the same grid.
TEST(SkyGpu, WhatSurfacesSendOnIsReadBetweenTheKnotsOfOneGrid) {
  PLD_SKY_OPEN(dev);
  view3d::TestStore store(*dev);
  Registry r;
  register_today_kinds(r), exprnodes::register_kind(r), exprnodes::register_tape(r), register_engine_forms(r), register_graph_tuning(r);
  view3d::register_surfaces_kind(r), view3d::register_surfaces(r), view3d::register_lit_kind(r);
  ASSERT_NO_FATAL_FAILURE(register_sent_reader(r));
  std::string why;
  const auto registry = r.freeze(&why);
  ASSERT_TRUE(registry) << why;
  const auto pipelines = Pipelines::begin(*registry, *dev, nullptr, &why, 0);
  ASSERT_TRUE(pipelines) << why;
  auto p = builtin_preset("preview", *registry);
  ASSERT_TRUE(p);
  p->settings->output_width = 320, p->settings->output_height = 180, p->settings->shutter_steps = 1, p->settings->samples_3d = 4;
  const auto preset = resolve_preset(*p, *registry, dev->deviceClass(), dev->facts(), &why);
  ASSERT_TRUE(preset) << why;
  std::vector<ir::Hash> hashes;
  for (const std::array<double, 3>& origin : {std::array{0., 0., 0.}, std::array{1.37, -20.44, 5.123}}) {
    scene::DescriptionBuilder b;
    b.view(from(10, 2.5f)), b.draw3(draw_of(kFloor));
    auto desc = std::make_shared<scene::FrameDescription>(*b.finish());
    auto s = std::make_shared<scene::Scene3>(*desc->scene3);
    const scene::Scene3 of = sending(origin);
    s->sent = of.sent, s->origin = of.origin;
    desc->scene3 = s;
    GraphBuilder g(*registry);
    const NodeRef grid = view3d::add_sent_grid(g, *s, 0);
    g.picture(g.add("check.read_sent", {}, {{Input::of(grid)}}));
    const auto built = g.build();
    ASSERT_TRUE(built.graph) << built.errors.at(0).message;
    hashes.push_back(view3d::SentPlaces::of(*s, 0).hash);
    const Canonical canon = canonical(*built.graph);
    const Lowered lowered = lower(canon.shape, *preset, *registry);
    ASSERT_TRUE(lowered.plan) << lowered.error;
    regions::Producers producers;
    producers.view = std::make_shared<const view3d::FrameData>(desc, *p->settings, resources(), store);
    const regions::FrameContext data(desc, *p->settings, resources(), producers);
    LocalCapacityTable capacities;
    InstanceContext ctx;
    ctx.graph = &*built.graph, ctx.canonical = &canon, ctx.plan = lowered.plan.get(), ctx.registry = registry, ctx.preset = &*preset, ctx.capacities = &capacities;
    ctx.pipelines = pipelines, ctx.device = dev.get(), ctx.frame = data.context();
    ctx.time_each_pass = true;
    LocalResolver resolver(*dev, dev->derivedBudget());
    ctx.resolver = &resolver;
    const Instantiated made = instantiate(ctx);
    ASSERT_TRUE(made.instance) << made.error;
    std::vector<std::uint8_t> bytes;
    std::vector<std::pair<std::string, A>> times;
    bool again = false;
    ASSERT_NO_FATAL_FAILURE(run(*dev, *made.instance, ctx, capacities, bytes, again, &times));
    ASSERT_FALSE(again);
    ASSERT_EQ(bytes.size(), kSentPoints * 64u);
    for (const auto& [name, ns] : times) std::printf("[sent] %u places: %s %.3f ms\n", ir::kMostSentPlaces, name.c_str(), double(ns) / 1e6);
    const auto* got = reinterpret_cast<const float*>(bytes.data());
    const auto points = sent_points();
    double off[2]{}, all[2]{}, worst = 0;
    for (U k = 0; k < kSentPoints; ++k) {
      const auto want = sent_mean(s->sent, {points[k][0] - origin[0], points[k][1] - origin[1], points[k][2] - origin[2]});
      double by = 0, is = 0;
      for (U x = 0; x < 15; ++x) by += std::pow(got[16 * k + x] - want[x], 2), is += want[x] * want[x];
      off[k % 8 == 0] += by, all[k % 8 == 0] += is;
      if (k % 8) worst = std::max(worst, std::sqrt(by / is));
    }
    std::printf("[sent] off by %.4f of it in the room, at most %.3f; %.4f about it\n", std::sqrt(off[0] / all[0]), worst, std::sqrt(off[1] / all[1]));
    EXPECT_LT(std::sqrt(off[0] / all[0]), .01);
    EXPECT_LT(worst, .1);
    EXPECT_LT(std::sqrt(off[1] / all[1]), .15);  // where few places reach or none, and each says something else
  }
  EXPECT_EQ(hashes[0], hashes[1]);
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::sky::test
