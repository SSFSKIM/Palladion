// A whole shutter by engine.overlay2d.moving, held against the mean light of hundreds of the CPU's pictures, each of one moment. What the
// two may differ by is a few codes of 255 at an edge; the eight even steps that it takes the place of are shown beside it.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <cstdio>
#include <functional>

#include "node_fixture.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/pictures.h"

namespace palladion::render::coverage2d::test {
namespace {

namespace tk = gpu::testkit;
using V = std::array<double, 2>;
constexpr Size kSize{320, 180};

// One moment of a shot, 0 to 1 through the shutter: a unit is a pixel, from the picture's middle, y up.
struct Moment {
  std::vector<scene::Draw2> draws;
  std::vector<scene::DrawGroup> groups;
};
struct Shot {
  std::string name;
  std::function<Moment(double)> at;
  double rms = .3, most = 6;  // codes: of the picture, and of one pixel; 0: no worse than the even steps
};

scene::Vec4 colour(float r, float g, float b, float a = 1) { return {r, g, b, a}; }
std::shared_ptr<const scene::Path32> path(const std::vector<std::vector<V>>& contours) {
  std::vector<uint8_t> verbs;
  std::vector<scene::Vec2> points;
  for (const auto& c : contours) {
    for (size_t k = 0; k < c.size(); ++k) verbs.push_back(k ? 1 : 0), points.push_back({float(c[k][0]), float(c[k][1])});
    verbs.push_back(4);
  }
  return scene::make_path32(std::move(verbs), std::move(points));
}
scene::Draw2 shape(const std::vector<std::vector<V>>& contours, scene::Vec4 c, uint32_t entity, scene::Affine2 place = {1, 0, 0, 1, 0, 0}) {
  return overlay2d::test::fill(path(contours), place, c, 1, entity);
}
std::vector<V> box(double x, double y, double w, double h) { return {{x - w / 2, y - h / 2}, {x + w / 2, y - h / 2}, {x + w / 2, y + h / 2}, {x - w / 2, y + h / 2}}; }
std::shared_ptr<const scene::Path32> circle(float r) {
  const float k = .5522847f * r;
  return scene::make_path32({0, 3, 3, 3, 3, 4}, {{r, 0}, {r, k}, {k, r}, {0, r}, {-k, r}, {-r, k}, {-r, 0}, {-r, -k}, {-k, -r}, {0, -r}, {k, -r}, {r, -k}, {r, 0}});
}
scene::Affine2 turned(double scale, double turn, double x, double y) {
  return {float(scale * std::cos(turn)), float(scale * std::sin(turn)), float(-scale * std::sin(turn)), float(scale * std::cos(turn)), float(x), float(y)};
}

constexpr scene::Vec3 kGround{.08f, .09f, .12f};
Frame described(const Shot& shot, const std::vector<double>& times, bool on_ground) {
  scene::DescriptionBuilder b;
  scene::View v = overlay2d::test::view(float(kSize.width), float(kSize.height));
  v.background = kGround;
  b.view(std::move(v));
  for (const double t : times) {
    Moment m = shot.at(t);
    b.overlay_step(std::move(m.draws), std::nullopt, on_ground ? std::optional(kGround) : std::nullopt, std::move(m.groups));
  }
  return b.finish();
}
std::vector<double> evenly(size_t n) {
  std::vector<double> out;
  for (size_t k = 0; k < n; ++k) out.push_back((double(k) + .5) / double(n));
  return out;
}
// The mean light of `n` moments, as codes.
std::vector<double> mean_of(const Shot& shot, size_t n) {
  std::vector<double> sum(size_t(kSize.width) * kSize.height * 3);
  CpuExecutor worker(4);
  const auto all = evenly(n);
  for (size_t from = 0; from < n; from += 16) {
    const Frame d = described(shot, {all.begin() + ptrdiff_t(from), all.begin() + ptrdiff_t(std::min(n, from + 16))}, true);
    const CpuFrame frame(d, int(kSize.width), int(kSize.height), {}, kCurveTolerance, Keys::Skip);
    for (size_t k = 0; k < d->overlay.size(); ++k) {
      const Overlay o = frame.sizes(k, worker).finish();
      for (size_t i = 0; i < o.pixels.size(); ++i)
        for (size_t c = 0; c < 3; ++c) sum[3 * i + c] += double(decode(from_half(uint16_t(o.pixels[i][c / 2] >> (16 * (c % 2))))));
    }
  }
  for (double& v : sum) v = 255 * double(encode(float(v / double(n))));
  return sum;
}
struct Off {
  double rms = 0, most = 0;
  size_t x = 0, y = 0;
};
Off off(const std::vector<double>& a, const std::vector<double>& b) {
  Off o;
  for (size_t i = 0; i < a.size(); ++i) {
    const double d = std::abs(a[i] - b[i]);
    o.rms += d * d;
    if (d > o.most) o.most = d, o.x = i / 3 % kSize.width, o.y = i / 3 / kSize.width;
  }
  o.rms = std::sqrt(o.rms / double(a.size()));
  return o;
}

struct Stage {
  gpu::Device& device;
  std::shared_ptr<const graph::RegistrySnapshot> reg = registry(fronted());
  std::shared_ptr<const graph::Pipelines> pipelines;
  std::string error;
  int again = 0;  // how often a frame was drawn anew for more room
  explicit Stage(gpu::Device& d) : device(d), pipelines(graph::Pipelines::warm(*reg, d, nullptr, &error)) {}

  // By the node, drawn again with more room where it asks for that; `rooms`: what it begins with.
  std::optional<Pixels> drawn(const Shot& shot, uint64_t rooms = 0) {
    if (!pipelines) return ADD_FAILURE() << error, std::nullopt;
    NodeFrame f(device, reg, described(shot, evenly(8), false), {}, kSize, 1, {}, nullptr, pipelines, false, LightSteps::Gpu, nullptr, {}, false, false, true);
    if (!f.error.empty()) return ADD_FAILURE() << shot.name << ": " << f.error, std::nullopt;
    if (rooms)
      for (const char* room : kMovingRooms) f.ic.demands[{kMovingKind, kMoving, room, f.preset->key}] = rooms;
    std::string asked;
    for (int k = 0; k < 8; ++k) {
      const auto made = graph::instantiate(f.ic);
      if (!made.instance) return ADD_FAILURE() << shot.name << ": " << made.error, std::nullopt;
      std::string why;
      Pixels got = run(f, *made.instance, why);
      if (got.wanted.empty()) {
        if (why.empty()) return got;
        return ADD_FAILURE() << shot.name << ": " << why, std::nullopt;
      }
      ++again;
      for (const auto& [room, takes] : got.wanted) asked += " " + room + " " + std::to_string(takes);
      asked += ";";
      for (const auto& [room, takes] : got.wanted) f.ic.demands[{kMovingKind, kMoving, room, f.preset->key}] = takes;
    }
    return ADD_FAILURE() << shot.name << ": it asks for room again and again:" << asked, std::nullopt;
  }
};
std::vector<double> codes(const Pixels& p) {
  std::vector<double> out(size_t(p.width) * p.height * 3);
  for (size_t i = 0; i < out.size(); ++i) out[i] = 255 * double(from_half(uint16_t(p.y5[4 * (i / 3) + i % 3 / 2] >> (16 * (i % 3 % 2)))));
  return out;
}

scene::Draw2 painted(scene::Draw2 d, std::shared_ptr<const scene::Gradient> g) {
  d.paint = scene::PaintKind::Linear, d.gradient = std::move(g), d.color = {0, 0, 0, 1};
  return d;
}
std::shared_ptr<const scene::Gradient> gradient(double from, double to) {
  static const auto stops = scene::make_stop_list({{0, colour(.9f, .2f, .1f)}, {.5f, colour(.2f, .8f, .3f)}, {1, colour(.1f, .3f, .9f)}}, schema::Interpolation::Encoded, true);
  auto g = std::make_shared<scene::Gradient>();
  g->stops = stops, g->from = {float(from), 0}, g->to = {float(to), 0}, g->place = {1, 0, 0, 1, 0, 0};
  return g;
}

std::vector<Shot> shots() {
  const scene::Vec4 white = colour(1, 1, 1), warm = colour(.95f, .6f, .15f), blue = colour(.2f, .45f, .95f), glass = colour(.2f, .45f, .95f, .6f);
  std::vector<Shot> out;
  out.push_back({"a box goes by", [=](double t) { return Moment{{shape({box(0, 0, 60, 40)}, white, 1, turned(1, 0, -60 + 47 * t, 7.3 * t))}, {}}; }});
  out.push_back({"thin lines go by", [=](double t) {
    std::vector<std::vector<V>> bars;
    for (int k = 0; k < 24; ++k) bars.push_back(box(-140 + 12 * k, 0, 1.3, 120));
    return Moment{{shape(bars, white, 1, turned(1, .1, 31 * t, 0))}, {}};
  }});
  out.push_back({"a disc turns and grows", [=](double t) {
    return Moment{{overlay2d::test::fill(circle(50), turned(1 + .4 * t * t, t, 10 * t, 0), warm, 1, 1), shape({box(30, 0, 80, 12), box(-40, 20, 30, 30)}, blue, 2, turned(1 + .3 * t, .5 * t, 0, 0))}, {}};
  }});
  out.push_back({"a zoom that goes faster", [=](double t) {
    std::vector<scene::Draw2> d;
    const double s = std::exp(.35 * t * t + .1 * t);
    for (int k = 0; k < 30; ++k) d.push_back(shape({box(13. * (k % 6) - 40, 14. * (k / 6) - 30, 7, 9), box(13. * (k % 6) - 40, 14. * (k / 6) - 30, 3, 4)}, k % 2 ? white : warm, uint32_t(k + 1), turned(s, 0, 0, 0)));
    for (auto& x : d) x.fill_rule = schema::FillRule::EvenOdd;
    return Moment{std::move(d), {}};
  }});
  // Its corners cross each other's lines on the way.
  out.push_back({"an outline that folds", [=](double t) { return Moment{{shape({{{-60, -40}, {60 - 120 * t, -40}, {60, 40}, {-60 + 120 * t, 40}}}, white, 1)}, {}}; }, .4, 8});
  out.push_back({"cut by its own outline", [=](double t) {
    const auto at = turned(1, .2 * t, 40 * t - 20, 0);
    return Moment{{shape({box(0, 0, 80, 60)}, white, 1, at), shape({box(0, 0, 80, 60)}, warm, 2, at)}, {{.first = 0, .last = 2, .clipped = true}}};
  }});
  out.push_back({"two that share an edge", [=](double t) {
    const auto at = turned(1, .3, 35 * t - 20, 10 * t);
    return Moment{{shape({box(-30, 0, 60, 70)}, warm, 1, at), shape({box(30, 0, 60, 70)}, warm, 2, at)}, {}};
  }});
  out.push_back({"glass over glass", [=](double t) {
    return Moment{{shape({box(0, 0, 300, 30)}, warm, 1), shape({box(0, 0, 50, 90)}, glass, 2, turned(1, 0, 44 * t - 40, 0)), shape({box(0, 0, 60, 60)}, colour(1, 1, 1, .4f), 3, turned(1, .4, -38 * t + 20, 0))}, {}};
  }, .4, 8});
  out.push_back({"cut by each side of the picture", [=](double t) {
    return Moment{{shape({box(-150, 0, 60, 60), box(150, 20, 60, 60), box(0, 88, 90, 30), box(20, -88, 90, 30)}, white, 1, turned(1 + .2 * t, .15 * t, 25 * t - 10, 14 * t - 5))}, {}};
  }});
  out.push_back({"another count of outlines", [=](double t) {  // a wave's crests come apart
    std::vector<std::vector<V>> c;
    std::vector<V> up, down;
    for (int k = 0; k <= 60; ++k) {
      const double x = -120 + 4. * k, h = 10 + 24 * std::cos(x / 12) - 22 * t;
      if (h > 0) up.push_back({x, h}), down.push_back({x, -h});
      else if (up.size() > 1) up.insert(up.end(), down.rbegin(), down.rend()), c.push_back(up), up.clear(), down.clear();
      else up.clear(), down.clear();
    }
    if (up.size() > 1) up.insert(up.end(), down.rbegin(), down.rend()), c.push_back(up);
    return Moment{{shape(c, white, 1)}, {}};
  }, 0, 0});
  out.push_back({"a plot that jumps", [=](double t) {
    std::vector<V> c;
    const double jump = t < .5 ? 0 : 60;
    for (int k = 0; k <= 80; ++k) c.push_back({-120 + 3. * k, 30 * std::sin(.1 * k + .3 * t) + jump - 30 + 2});
    for (int k = 80; k >= 0; --k) c.push_back({-120 + 3. * k, 30 * std::sin(.1 * k + .3 * t) + jump - 30 - 2});
    return Moment{{shape({c}, white, 1)}, {}};
  }, 0, 0});
  // y = tan x, stroked: cut anew at every moment, and thousands of pixels out near its poles.
  const auto tangent = [=](double t, int points) {
    const double k = 44 * std::exp(.3 * t);
    std::vector<std::vector<V>> branches;
    for (const int pole : {-1, 0, 1}) {
      std::vector<V> c;
      for (int i = 1; i < points; ++i) {
        const double x = M_PI * (pole + double(i) / points - .5);
        if (std::fabs(k * x) < 163) c.push_back({k * x, k * std::tan(x)});
      }
      if (c.size() > 1) branches.push_back(std::move(c));
    }
    std::vector<uint8_t> verbs;
    std::vector<scene::Vec2> at;
    for (const auto& c : branches)
      for (size_t i = 0; i < c.size(); ++i) verbs.push_back(i ? 1 : 0), at.push_back({float(c[i][0]), float(c[i][1])});
    scene::Draw2 d = shape({}, warm, 1);
    d.geometry = scene::GeometryRef::generated(scene::make_path32(std::move(verbs), std::move(at)));
    d.stroke = scene::Stroke{5};
    return d;
  };
  // Its stroke has other corners at every moment, and in a few pixels at the band's ends the three outlines of a part don't meet to the
  // tenth of a pixel.
  out.push_back({"a plot with poles", [=](double t) { return Moment{{tangent(t, 400 + int(60 * t))}, {}}; }, .3, 30});
  out.push_back({"a grid that brightens", [=](double t) {
    std::vector<std::vector<V>> bars;
    for (int k = 0; k < 14; ++k) bars.push_back(box(-130 + 20 * k, 0, 1.2, 150));
    scene::Draw2 d = shape(bars, white, 1);
    d.opacity = float(.1 + .8 * t);
    return Moment{{std::move(d)}, {}};
  }, 0, 0});
  out.push_back({"a gradient that goes along", [=](double t) { return Moment{{painted(shape({box(0, 0, 100, 60)}, white, 1, turned(1, 0, 36 * t - 20, 0)), gradient(-50, 50))}, {}}; }, 0, 0});
  out.push_back({"a group that fades", [=](double t) {
    return Moment{{shape({box(0, 0, 100, 60)}, warm, 1, turned(1, 0, 30 * t - 20, 0)), shape({box(0, 0, 40, 90)}, blue, 2, turned(1, 0, -20 * t, 0))}, {{.first = 0, .last = 2, .opacity = float(1 - .7 * t)}}};
  }, 0, 0});
  out.push_back({"a group half seen", [=](double t) {
    return Moment{{shape({box(0, 0, 100, 60)}, warm, 1, turned(1, 0, 30 * t - 20, 0)), shape({box(0, 0, 40, 90)}, blue, 2, turned(1, 0, -20 * t, 0))}, {{.first = 0, .last = 2, .opacity = .5f}}};
  }, .4, 8});
  out.push_back({"a mask goes over", [=](double t) {
    return Moment{{shape({box(0, 0, 200, 60)}, warm, 1), shape({box(0, 0, 70, 90)}, colour(1, 1, 1, .8f), 2, turned(1, .2, 45 * t - 30, 0))}, {{.first = 0, .last = 2, .mask_first = 1, .mask = scene::MaskKind::Alpha}}};
  }, .4, 8});
  out.push_back({"a multiply", [=](double t) {
    scene::Draw2 over = shape({box(0, 0, 80, 80)}, colour(.4f, .8f, .5f), 2, turned(1, .2, 40 * t - 20, 0));
    over.blend = schema::BlendMode::Multiply;
    return Moment{{shape({box(0, 0, 220, 50)}, warm, 1), std::move(over)}, {}};
  }, .4, 8});
  return out;
}

TEST(MovingOverlay, AShutterIsTheMeanOfItsMoments) {
  PLD_GPU_OPEN(d, tk::options());
  if (d->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "no such node on this class yet";
  Stage stage(*d);
  for (const Shot& shot : shots()) {
    const auto exact = mean_of(shot, 512), steps = mean_of(shot, 8);
    const auto got = stage.drawn(shot);
    if (!got) continue;
    const Off now = off(codes(*got), exact), before = off(steps, exact);
    if (const char* to = std::getenv("PLD_MOVING_OUT")) {
      const auto put = [&](const char* what, const std::vector<double>& v) {
        std::ofstream f(std::string(to) + "/" + shot.name + "-" + what + ".f64", std::ios::binary);
        f.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * sizeof(double)));
      };
      put("got", codes(*got)), put("exact", exact), put("steps", steps);
    }
    std::printf("%-32s rms %6.3f, most %6.2f at %3zu %3zu   by even steps %6.3f, %6.2f\n", shot.name.c_str(), now.rms, now.most, now.x, now.y, before.rms, before.most);
    std::fflush(stdout);
    EXPECT_LE(now.rms, shot.rms > 0 ? shot.rms : before.rms * 1.02 + .05) << shot.name;
    EXPECT_LE(now.most, shot.most > 0 ? shot.most : before.most * 1.02 + 1) << shot.name;
  }
  std::printf("drawn again for more room: %d\n", stage.again);
  EXPECT_TRUE(tk::noErrors(*d));
}

// Beside something that moves, in its tiles too, what rests keeps the bytes of a frame in which nothing moves.
TEST(MovingOverlay, WhatRestsKeepsItsBytes) {
  PLD_GPU_OPEN(d, tk::options());
  if (d->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "no such node on this class yet";
  Stage stage(*d);
  const Shot shot{"a box under resting lines", [](double t) {
    std::vector<scene::Draw2> draws{shape({box(0, -60, 50, 20)}, colour(.95f, .6f, .15f), 1, turned(1, 0, 40 * t, 0))};
    for (int k = 0; k < 9; ++k) draws.push_back(shape({box(-100 + 25 * k, 20, 3.3, 90)}, colour(1, 1, 1, k % 2 ? 1 : .5f), uint32_t(2 + k), turned(1, .07 * k, 0, 0)));
    draws.push_back(overlay2d::test::fill(circle(31), turned(1, 0, 60, 30), colour(.2f, .4f, .9f), 1, 20));
    return Moment{std::move(draws), {}};
  }};
  const auto got = stage.drawn(shot);
  ASSERT_TRUE(got);
  const Frame still = described(shot, {.5}, true);
  const CpuFrame frame(still, int(kSize.width), int(kSize.height), {}, kCurveTolerance, Keys::Skip);
  CpuExecutor worker(4);
  const Overlay o = frame.sizes(0, worker).finish();
  size_t differ = 0, seen = 0;
  for (size_t y = 0; y < 130; ++y)  // the box and what it passes lie below
    for (size_t x = 0; x < kSize.width; ++x) {
      const size_t i = y * kSize.width + x;
      const uint32_t* p = got->y5.data() + 4 * i;
      const uint32_t rgb[] = {p[0], p[1] & 65535}, want[] = {o.pixels[i][0], o.pixels[i][1] & 65535};
      seen += want[0] != o.pixels[0][0];
      differ += rgb[0] != want[0] || rgb[1] != want[1];
    }
  EXPECT_GT(seen, 3000u);
  EXPECT_EQ(differ, 0u);
}

// With next to no room at first it is drawn again until it has enough, and is the same picture.
TEST(MovingOverlay, AFrameDrawnAgainIsTheSame) {
  PLD_GPU_OPEN(d, tk::options());
  if (d->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "no such node on this class yet";
  Stage stage(*d);
  for (const Shot& shot : shots()) {
    const auto once = stage.drawn(shot);
    const int before = stage.again;
    const auto again = stage.drawn(shot, 64);
    ASSERT_TRUE(once && again) << shot.name;
    EXPECT_GT(stage.again, before) << shot.name;
    EXPECT_TRUE(*once == *again) << shot.name;
  }
}

}  // namespace
}  // namespace palladion::render::coverage2d::test
