// Light and mist in the air (air.slang) on a GPU: solids, glass and cards seen through them, against the same scenes on the
// processor, where each of a pixel's four lines of sight goes through what lies in the air in many small steps.
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <numbers>
#include <set>
#include <thread>

#include "palladion/gpu/testkit.h"
#include "palladion/render/loop/finish.h"
#include "palladion/render/view3d/air.h"
#include "palladion/render/view3d/glow.h"
#include "palladion/scene/hashes.h"
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
using D3 = std::array<double, 3>;
using Kind = scene::Density::Kind;
constexpr auto kShown = schema::RadiometricDomain::DisplayReferred, kScene = schema::RadiometricDomain::SceneReferred;

D3 operator+(D3 a, D3 b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
D3 operator*(double s, D3 a) { return {s * a[0], s * a[1], s * a[2]}; }
double dot(D3 a, D3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
double luminance(D3 c) { return dot(c, {.2627, .6780, .0593}); }  // of light

struct Cube {
  D3 at;
  double size, turn;
  scene::Vec4 colour;  // display-linear; shown as it is
  bool lit = false;    // or, where no lamp is, black but for what it
  scene::Vec3 sends{};  // sends out itself
  bool card = false;    // its near side alone, as a drawing in space: where that is all of it that shows
};
const scene::Vec3 kBackground{.13f, .27f, .41f};
struct AirShot {
  std::vector<Cube> cubes;  // one with alpha under 1 is glass, whose far sides are not drawn
  std::vector<scene::Density> air;
  bool ortho = false;
  U width = 160, height = 90;
  scene::Vec3 ground = kBackground;
  // Of a blurred frame: how far within the shutter the camera turns and goes, and the first thing in the air goes and turns.
  U steps = 1;
  double pan = 0;
  D3 dolly{}, drift{};
  double spin = 0;
  int instant = -1;  // of the steps, this alone
  std::array<float, 2> shift{};  // of the lens, in heights of the picture,
  std::array<double, 2> slide{};  // and how far that goes within the shutter
};
constexpr double kEye = 9, kFov = .9, kFar = 100, kOrtho = 8.1;  // so that no cube ends right at a sample

// The unit shape to the world: scaled by `s` along its axes, turned about y, at `at`.
scene::Pose placed(D3 at, D3 s, double turn = 0) {
  const float c = float(std::cos(turn)), q = float(std::sin(turn));
  scene::Pose p;
  p.turn = {float(s[0]) * c, 0, -float(s[0]) * q, 0, 0, float(s[1]), 0, 0, float(s[2]) * q, 0, float(s[2]) * c, 0, 0, 0, 0, 1};
  p.at = {at[0], at[1], at[2]};
  return p;
}
scene::Density density(Kind kind, bool covers, schema::RadiometricDomain domain, scene::Vec3 colour, float amount, scene::Pose pose, float a = 0) {
  scene::Density d;
  d.kind = kind, d.covers = covers, d.domain = domain, d.color = colour, d.amount = amount, d.shape = {a, 0}, d.pose = {pose};
  return d;
}
// Balls that add up to no more than one, for a kernel to walk through; `divide`: how many pixels a line of sight has, a side.
scene::Density cloud(schema::RadiometricDomain domain, scene::Vec3 colour, float amount, std::vector<scene::Cloud::Ball> balls, float divide = 1, scene::Pose pose = placed({}, {1, 1, 1})) {
  auto c = std::make_shared<scene::Cloud>();
  c->balls = std::move(balls), c->hash = scene::cloud_hash(*c);
  auto d = density(Kind::Cloud, true, domain, colour, amount, pose, divide);
  d.cloud = std::move(c);
  return d;
}
scene::Pose upward(double y) {  // the third axis up, as a haze's height wants it
  scene::Pose p;
  p.turn = {1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 1};
  p.at = {0, y, 0};
  return p;
}

std::shared_ptr<const scene::FrameDescription> describe(const Meshes& meshes, const AirShot& s) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.background = s.ground;
  v.frame_size = {8.f * float(s.width) / float(s.height), 8.f};
  if (std::ranges::any_of(s.air, [](const auto& a) { return a.domain == kScene; })) v.look = schema::Look::Vivid;
  v.exposure_ev100 = float(-std::log2(1.2));  // a radiance of one is one
  const U first = s.instant < 0 ? 0 : U(s.instant), end = s.instant < 0 ? s.steps : first + 1;
  const auto when = [&](U k) { return s.steps == 1 ? 0 : (k + .5) / s.steps - .5; };
  for (U k = first; k < end; ++k) {
    const double t = when(k), c = std::cos(t * s.pan), q = std::sin(t * s.pan);
    const D3 eye = t * s.dolly + D3{0, 0, kEye};
    v.steps.push_back({{float(c), 0, float(-q), 0, 0, 1, 0, 0, float(q), 0, float(c), 0, float(-(c * eye[0] + q * eye[2])), float(-eye[1]), float(q * eye[0] - c * eye[2]), 1},
                       s.ortho ? schema::Projection::Orthographic : schema::Projection::Perspective, s.ortho ? 0 : float(kFov), s.ortho ? float(kOrtho) : 0, .1f, float(kFar),
                       {float(s.shift[0] + t * s.slide[0]), float(s.shift[1] + t * s.slide[1])}});
  }
  b.view(v);
  for (const Cube& c : s.cubes) {
    if (c.card) {
      const float e = float(c.size);
      scene::Draw2 side;
      side.geometry = scene::GeometryRef::generated(scene::make_path32(std::vector<std::uint8_t>{0, 1, 1, 1, 4}, std::vector<scene::Vec2>{{-e, -e}, {e, -e}, {e, e}, {-e, e}}));
      side.transform = {1, 0, 0, 1, 0, 0}, side.color = c.colour, side.opacity = 1;
      for (std::size_t k = 0; k < 3; ++k) side.color[k] = 1.055f * std::pow(c.colour[k], 1 / 2.4f) - .055f;  // a drawing's are encoded
      b.card({scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, float(c.at[0]), float(c.at[1]), float(c.at[2] + c.size), 1}}, kShown, {side}, 700, true);
      continue;
    }
    scene::Draw3 d;
    d.mesh = meshes.cube;
    const auto p = placed(c.at, {c.size, c.size, c.size}, c.turn);
    auto m = p.turn;
    for (std::size_t k = 0; k < 3; ++k) m[12 + k] = float(c.at[k]);
    d.model = {m};
    d.domain = c.lit ? kScene : kShown;
    d.material = {c.colour, 0, 0, c.sends};
    d.translucent = c.colour[3] < 1;
    b.draw3(d);
  }
  for (auto a : s.air) {
    if (s.steps > 1) {
      const auto at = a.pose[0].at;
      const auto turn = a.pose[0].turn;
      a.pose.clear();
      for (U k = first; k < end; ++k) {
        const double t = a.kind == s.air[0].kind ? when(k) : 0, c = std::cos(t * s.spin), q = std::sin(t * s.spin);
        scene::Pose p;
        for (std::size_t j = 0; j < 3; ++j) {
          const double x = turn[4 * j], z = turn[4 * j + 2];
          p.turn[4 * j] = float(c * x + q * z), p.turn[4 * j + 1] = turn[4 * j + 1], p.turn[4 * j + 2] = float(c * z - q * x), p.turn[4 * j + 3] = 0;
          p.at[j] = at[j] + t * s.drift[j];
        }
        p.turn[15] = 1;
        a.pose.push_back(p);
      }
    }
    b.density(a);
  }
  for (U k = first; k < end; ++k) b.overlay_step({});
  return b.finish();
}

// ---- the same on the processor ----
struct Line {
  D3 from, along;  // for a unit of distance along the view
  D3 at(double s) const { return from + s * along; }
};
// Where a line enters a cube, or infinity.
double enters(const Cube& c, const Line& l) {
  const double q = std::cos(c.turn), w = std::sin(c.turn);
  const auto into = [&](D3 v) { return D3{(q * v[0] - w * v[2]) / c.size, v[1] / c.size, (w * v[0] + q * v[2]) / c.size}; };
  const D3 p = into(l.from + -1. * c.at), d = into(l.along);
  double lo = 0, hi = INFINITY;
  for (std::size_t k = 0; k < 3; ++k) {
    double a = (-1 - p[k]) / d[k], b = (1 - p[k]) / d[k];
    if (a > b) std::swap(a, b);
    lo = std::max(lo, a), hi = std::min(hi, b);
  }
  return lo < hi ? lo : INFINITY;
}
// Of a cone and a shaft, in their own space.
double along(const scene::Density& d, D3 u) {
  if (u[2] < 0 || u[2] > 1) return 0;
  const double a = d.shape[0], end = 1 - u[2] * u[2], r = a + (1 - a) * u[2];
  const auto side = [&](double x) { const double t = std::clamp((1 - std::fabs(x)) / a, 0., 1.); return t * t * (3 - 2 * t); };
  const double v = d.kind == Kind::Cone ? std::max(1 - (u[0] * u[0] + u[1] * u[1]) / (r * r), 0.) / r : std::sqrt(side(u[0]) * side(u[1]));
  return v * v * end * end * end;
}
// A Halo's, r2 the square of the way from its middle to its rim.
double halo(double r2, double a) { return std::pow((1 - r2) / (1 + a * a), 3) / (r2 + a * a); }
double thickness(const scene::Density& d, D3 x) {
  const auto& p = d.pose[0];
  const D3 v = x + D3{-p.at[0], -p.at[1], -p.at[2]};
  D3 u;  // its axes are at right angles
  for (std::size_t k = 0; k < 3; ++k) {
    const D3 axis{p.turn[4 * k], p.turn[4 * k + 1], p.turn[4 * k + 2]};
    u[k] = dot(axis, v) / dot(axis, axis);
  }
  if (d.kind == Kind::Haze) return d.shape[0] > 0 ? std::exp(-std::max(u[2] / d.shape[0], 0.)) : 1;
  if (d.kind == Kind::Cloud) {
    double sum = 0;
    for (const auto& b : d.cloud->balls) {
      const D3 v = u + D3{-b.at[0], -b.at[1], -b.at[2]};
      const double left = std::max(1 - dot(v, v) / (double(b.radius) * b.radius), 0.);
      sum += left * left;
    }
    return std::min(sum, 1.);
  }
  if (d.kind >= Kind::Cone) return along(d, u);
  const double r2 = dot(u, u);
  if (r2 >= 1) return 0;
  return d.kind == Kind::Ball ? (1 - r2) * (1 - r2) : halo(r2, d.shape[0]);
}
double srgb(double l) { return l <= .0031308 ? 12.92 * l : 1.055 * std::pow(l, 1 / 2.4) - .055; }
double linear(double e) { return e <= .04045 ? e / 12.92 : std::pow((e + .055) / 1.055, 2.4); }
D3 neutral(D3 c) {  // Khronos PBR Neutral, by its specification
  const double x = std::min({c[0], c[1], c[2]}), off = x < .08 ? x - 6.25 * x * x : .04;
  for (double& v : c) v -= off;
  const double start = .8 - .04, peak = std::max({c[0], c[1], c[2]});
  if (peak < start) return c;
  const double d = 1 - start, now = 1 - d * d / (peak + d - start), g = 1 - 1 / (.15 * (peak - now) + 1);
  for (double& v : c) v = v * now / peak * (1 - g) + now * g;
  return c;
}
D3 seen(const AirShot& s, double px, double py) {
  const double wide = double(s.width) / s.height, qx = 2 * px / s.width - 1 - 2 * s.shift[0] / wide, qy = 1 - 2 * py / s.height - 2 * s.shift[1];
  const double half = s.ortho ? kOrtho / 2 : std::tan(kFov / 2);
  const Line l = s.ortho ? Line{{qx * half * wide, qy * half, kEye}, {0, 0, -1}} : Line{{0, 0, kEye}, {qx * half * wide, qy * half, -1}};
  struct Hit {
    double at;
    const Cube* cube;
  };
  std::vector<Hit> hits;
  double end = kFar;
  const Cube* solid = nullptr;
  for (const Cube& c : s.cubes)
    if (const double at = enters(c, l); c.colour[3] == 1 && at < end) end = at, solid = &c;
  for (const Cube& c : s.cubes)
    if (const double at = enters(c, l); c.colour[3] < 1 && at < end) hits.push_back({at, &c});
  std::ranges::sort(hits, {}, &Hit::at);
  hits.push_back({end, solid});
  const double longer = std::sqrt(dot(l.along, l.along));
  // Mist by small steps up to each surface; and of each light what has come through the mist by then.
  std::vector<double> gain(s.air.size());
  for (std::size_t k = 0; k < s.air.size(); ++k) {
    const auto& a = s.air[k];
    // As much a unit of its own length as makes `amount` through its middle; a haze's is for a metre.
    double middle = 0;
    const bool metres = a.kind == Kind::Haze || a.kind == Kind::Cloud;  // it is stated for a metre
    for (int i = 0; i < 4000 && !metres; ++i) {
      const double u = (i + .5) / 2000 - 1;
      middle += (a.kind >= Kind::Cone ? along(a, {u, 0, .5}) : a.kind == Kind::Ball ? (1 - u * u) * (1 - u * u) : halo(u * u, a.shape[0])) / 2000;
    }
    double own = longer;
    if (!metres) {
      D3 u;
      for (std::size_t j = 0; j < 3; ++j) {
        const D3 axis{a.pose[0].turn[4 * j], a.pose[0].turn[4 * j + 1], a.pose[0].turn[4 * j + 2]};
        u[j] = dot(axis, l.along) / dot(axis, axis);
      }
      own = std::sqrt(dot(u, u));
    }
    gain[k] = a.amount * own / (metres ? 1 : middle);
  }
  double left = 1, lit = 0;  // of the mist: what it lets through, and how much of what it covers with is scene light
  D3 mist_scene{}, mist_shown{};
  double plain = 1, mist_open = 0;  // what the shown mist alone lets through; and the luminance of scene light, each part times that
  std::vector<double> light_open(s.air.size());
  std::vector<double> light(s.air.size());
  D3 out{};
  double clear = 1, from = 0;  // clear: what the glass so far lets through
  for (const Hit& h : hits) {
    const int n = std::max(1, int(std::ceil((h.at - from) / (from < 18 ? .03 : .2))));
    const double step = (h.at - from) / n;
    for (int i = 0; i < n; ++i) {
      const D3 x = l.at(from + (i + .5) * step);
      double all = 0, shown = 0;
      std::array<double, 16> t{};
      for (std::size_t k = 0; k < s.air.size(); ++k) {
        t[k] = gain[k] * step * thickness(s.air[k], x);
        if (s.air[k].covers) all += t[k], shown += s.air[k].domain == kShown ? t[k] : 0;
      }
      const double gone = all > 0 ? left * (1 - std::exp(-all)) / all : 0, open = plain * std::exp(-shown / 2);
      for (std::size_t k = 0; k < s.air.size(); ++k) {
        const auto& a = s.air[k];
        const D3 c{a.color[0], a.color[1], a.color[2]};
        if (!a.covers) light[k] += left * std::exp(-all / 2) * t[k], light_open[k] += left * std::exp(-all / 2) * t[k] * open * luminance(c);
        else if (a.domain == kScene) mist_scene = mist_scene + (gone * t[k]) * c, lit += gone * t[k], mist_open += gone * t[k] * open * luminance(c);
        else mist_shown = mist_shown + (gone * t[k]) * c;
      }
      left *= std::exp(-all), plain *= std::exp(-shown);
    }
    from = h.at;
    // Lights add up, shown ones as `screen` does. The scene's light is developed as root I4 has it: by how bright what is shown
    // there is, as before black and as before white.
    D3 S = mist_scene, open{1, 1, 1};
    for (std::size_t k = 0; k < s.air.size(); ++k)
      for (std::size_t c = 0; c < 3; ++c)
        if (s.air[k].covers) continue;
        else if (s.air[k].domain == kScene) S[c] += light[k] * s.air[k].color[c];
        else open[c] *= 1 - std::min(light[k] * s.air[k].color[c], 1.);
    const double alpha = h.cube ? h.cube->colour[3] : 1;
    const bool dark = h.cube && h.cube->lit;  // what is in light covers its part of the pixel as light
    const double W = dark ? lit + left : lit;
    double sent = mist_open;
    for (std::size_t k = 0; k < s.air.size(); ++k)
      if (!s.air[k].covers && s.air[k].domain == kScene) sent += light_open[k];
    if (dark) {
      const D3 own = left * D3{h.cube->sends[0], h.cube->sends[1], h.cube->sends[2]};
      S = S + own, sent += W * luminance(own);
    }
    const double o = luminance(S) > 0 ? sent / luminance(S) : 1;  // the cover that the light is sent at
    const D3 black = o > 1e-9 ? o * neutral(1 / o * S) : D3{}, white = W > 1e-9 ? W * neutral(1 / W * S) : D3{};
    for (std::size_t c = 0; c < 3; ++c) {
      const double O = (dark ? 0 : left * (h.cube ? h.cube->colour[c] : linear(s.ground[c]))) + mist_shown[c], k = std::clamp(O / std::max(1 - W, 1e-9), 0., 1.);
      out[c] += clear * alpha * (1 - (1 - (O + (1 - k) * black[c] + k * white[c])) * open[c]);
    }
    clear *= 1 - alpha;
  }
  return out;
}

// The picture in codes of 255, each pixel the mean of its four lines of sight.
std::vector<D3> exact(const AirShot& s) {
  std::vector<D3> out(std::size_t(s.width) * s.height);
  std::atomic<U> next = 0;
  std::vector<std::jthread> hands;
  for (U i = 0; i < std::clamp(std::thread::hardware_concurrency(), 1u, 16u); ++i)
    hands.emplace_back([&] {
      for (U y; (y = next++) < s.height;)
        for (U x = 0; x < s.width; ++x) {
          D3 c{};
          for (const auto& [dx, dy] : {std::pair{.375, .125}, {.875, .375}, {.125, .625}, {.625, .875}}) c = c + .25 * seen(s, x + dx, y + dy);
          for (double& v : c) v = 255 * srgb(std::clamp(v, 0., 1.));
          out[std::size_t(y) * s.width + x] = c;
        }
    });
  return hands.clear(), out;
}

struct Drawer {
  gpu::Device& d;
  const Meshes& meshes;
  TestStore store;
  std::shared_ptr<const RegistrySnapshot> reg = registry(false);
  std::shared_ptr<const Pipelines> pl;
  Drawer(gpu::Device& device, const Meshes& m) : d(device), meshes(m), store(device) {
    std::string why;
    pl = Pipelines::warm(*reg, d, nullptr, &why);
    EXPECT_TRUE(pl) << why;
  }
  void operator()(const std::shared_ptr<const scene::FrameDescription>& desc, const Ask& ask, std::vector<std::uint8_t>& out) {
    Frame known;
    for (U attempts = 1;; ++attempts) {
      ASSERT_LE(attempts, 4u);
      Frame f;
      f.capacities = known.capacities;
      ASSERT_NO_FATAL_FAILURE(instantiate_frame(d, reg, pl, desc, meshes, store, ask, f));
      std::vector<std::pair<std::string, A>> demands;
      out.clear();
      ASSERT_NO_FATAL_FAILURE(run(d, nullptr, f, out, nullptr, &demands));
      if (demands.empty()) {
        ASSERT_EQ(out.size(), std::size_t(ask.width) * ask.height * 4);
        return;
      }
      known.capacities = f.capacities;
    }
  }
};

const std::vector<Cube> kSolids{{{-2.2, .6, 0}, .9, .4, {.8f, .3f, .1f, 1}}, {{2.4, -.6, .8}, 1, 1.1, {.05f, .4f, .2f, 1}}, {{.1, -2.6, -1}, 1.4, .2, {.02f, .02f, .03f, 1}}};
std::vector<Cube> with_glass() {
  auto out = kSolids;
  out.push_back({{.5, .3, 2}, .8, .3, {.3f, .5f, .9f, .4f}});
  out.push_back({{-1.6, -.2, 3}, .5, .8, {.9f, .8f, .2f, .6f}});
  return out;
}

std::vector<Cube> with_dark() {
  auto out = kSolids;
  out.push_back({{-1, .4, -3}, 1.6, .5, {0, 0, 0, 1}, true});
  return out;
}
std::vector<Cube> with_shining() {
  auto out = kSolids;
  out.push_back({{-1, .4, -3}, 1.6, .5, {0, 0, 0, 1}, true, {.7f, .72f, .75f}});
  out.push_back({{2.2, 1.4, -1}, .8, .9, {0, 0, 0, 1}, true, {6, 3, 1}});
  return out;
}

TEST(AirGpu, EverySurfaceIsSeenThroughWhatLiesBeforeIt) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on VulkanCore alone so far";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  const auto glow = [](auto domain, double x, double z) { return density(Kind::Ball, false, domain, {1, .6f, .2f}, .9f, placed({x, .4, z}, {2.2, 1.6, 2.2}, .3)); };
  const auto halo = [](auto domain) { return density(Kind::Halo, false, domain, {.5f, .7f, 1}, 1, placed({-1.2, -.6, 1}, {2.5, 2.5, 2.5}), .1f); };
  const auto even = [](auto domain) { return density(Kind::Haze, true, domain, {.6f, .62f, .7f}, .05f, {}); };
  const auto low = [](auto domain) { return density(Kind::Haze, true, domain, {.7f, .5f, .4f}, .25f, upward(-1.5), .8f); };
  const auto puff = [](auto domain, double x, double z, scene::Vec3 colour = {.8f, .85f, .9f}) { return density(Kind::Ball, true, domain, colour, 1.6f, placed({x, 0, z}, {1.8, 1.2, 1.4}, -.5)); };
  // A lamp up at the left that shines down to the right, and a window's light from above.
  const auto cone = [](auto domain, float lamp) {
    auto d = density(Kind::Cone, false, domain, {1, .8f, .5f}, .5f, {}, lamp);
    d.pose[0].turn = {.8f, .6f, 0, 0, 0, 0, 1.2f, 0, 3, -4, 0, 0, 0, 0, 0, 1}, d.pose[0].at = {-2.2, 2.6, .6};
    return d;
  };
  const auto shaft = [](auto domain, float soft) {
    auto d = density(Kind::Shaft, false, domain, {.7f, .8f, 1}, .4f, {}, soft);
    d.pose[0].turn = {0, .3f, .4f, 0, .9f, 0, 0, 0, 0, -4, 3, 0, 0, 0, 0, 1}, d.pose[0].at = {1.6, 3, -2};
    return d;
  };
  // What stands where the light begins hides that it does so all at once: a pixel or two is what the air takes for it.
  const auto lamp = [](std::vector<Cube> all) { return all.push_back({{-2.2, 2.6, .6}, .4, .2, {.1f, .1f, .12f, 1}}), all; };
  const std::vector<scene::Cloud::Ball> kHeap{{{-1.6f, -.3f, .2f}, 1.5f}, {{0, .2f, -.4f}, 1.9f}, {{1.4f, -.2f, .5f}, 1.4f}, {{.6f, 1.3f, 0}, 1.1f}, {{-.7f, .9f, .8f}, .9f}, {{2.6f, -.5f, -1}, .8f}};
  const std::vector<std::pair<const char*, AirShot>> shots{
      {"solids and glass alone", {with_glass(), {}}},
      {"a glow among solids", {kSolids, {glow(kShown, 1.2, .6)}}},
      {"over nothing", {{}, {glow(kShown, 1.2, .6), halo(kShown)}}},
      {"mist", {kSolids, {even(kShown), low(kShown), puff(kShown, -.8, 1), puff(kShown, .4, .3)}}},
      {"mist and glass", {with_glass(), {even(kShown), low(kShown), puff(kShown, -.8, 1), puff(kShown, .4, 1.5)}}},
      {"lights in mist, and glass", {with_glass(), {glow(kShown, 1.2, .6), even(kShown), halo(kShown), puff(kShown, -.8, 1)}}},
      {"parallel lines of sight", {with_glass(), {low(kShown), halo(kShown), puff(kShown, 1.6, 1)}, true}},
      {"the eye in a cloud", {with_glass(), {density(Kind::Ball, true, kShown, {.7f, .7f, .7f}, 1.5f, placed({.5, 0, kEye - 1}, {4, 4, 4})), glow(kShown, 0, kEye - .5)}}},
      {"scene light", {with_glass(), {glow(kScene, 1.2, .6), even(kScene), halo(kScene), puff(kScene, -.8, 1)}}},
      {"a lamp's cone and a beam", {lamp(kSolids), {cone(kShown, .25f), density(Kind::Cone, false, kShown, {.2f, 1, .4f}, .6f, placed({2.5, .5, -4}, {.3, .3, 9}, -.3), 1)}}},
      {"a window's light", {kSolids, {shaft(kShown, .4f), low(kShown)}}},
      {"cones and shafts of scene light in mist, and glass", {lamp(with_glass()), {cone(kScene, .3f), shaft(kScene, .5f), even(kScene), puff(kScene, -.8, 1)}}},
      {"scene light over nothing", {{}, {glow(kScene, 1.2, .6), cone(kScene, .3f), halo(kScene), puff(kScene, -.8, 1)}}},
      {"smoke and a glow over paper", {with_glass(), {puff(kScene, -.8, 1, {.03f, .03f, .035f}), glow(kScene, 1.2, .6)}, false, 160, 90, {.96f, .94f, .9f}}},
      {"both kinds before what is in light", {with_dark(), {glow(kScene, 1.2, .6), even(kShown), puff(kShown, -.8, 1), halo(kScene)}}},
      {"shown lights of a colour before what shines", {with_shining(), {glow(kShown, 1.2, .6), density(Kind::Halo, false, kShown, {.1f, .55f, 1}, 1.5f, placed({-1.2, .2, 1}, {2.5, 2.5, 2.5}), .2f)}}},
      {"what shines behind mist and lights of both kinds", {with_shining(), {glow(kScene, 1.2, .6), density(Kind::Halo, false, kShown, {1, .3f, .1f}, 1, placed({-1.2, .2, 1}, {2.5, 2.5, 2.5}), .2f), puff(kShown, -.8, 1), low(kScene)}}},
      {"a bright lamp in a shown mist", {with_glass(), {density(Kind::Halo, false, kScene, {1, .8f, .5f}, 30, placed({.4, .2, -1}, {3, 3, 3}), .1f), density(Kind::Haze, true, kShown, {.05f, .06f, .08f}, .22f, {})}}},
      {"a moved lens", {with_glass(), {low(kShown), halo(kShown), puff(kShown, 1.6, 1), cone(kShown, .25f)}, false, 160, 90, kBackground, {.2f, -.15f}}},
      {"a moved lens, parallel lines of sight", {with_glass(), {low(kShown), halo(kShown), puff(kShown, 1.6, 1)}, true, 160, 90, kBackground, {-.2f, .1f}}},
      {"a moved lens, a cloud and glass", {with_glass(), {cloud(kShown, {.9f, .92f, .95f}, .8f, kHeap)}, false, 160, 90, kBackground, {.2f, -.15f}}},
      {"a moved lens, clouds, parallel lines of sight", {with_glass(), {cloud(kShown, {.9f, .92f, .95f}, .8f, kHeap, 2), puff(kShown, 1.6, 1)}, true, 160, 90, kBackground, {-.2f, .1f}}},
      {"both kinds", {with_glass(), {glow(kScene, 1.2, .6), even(kShown), low(kScene), halo(kShown)}}},
      {"a cloud over nothing", {{}, {cloud(kShown, {.9f, .92f, .95f}, .8f, kHeap)}}},
      {"a cloud and glass", {with_glass(), {cloud(kShown, {.9f, .92f, .95f}, .8f, kHeap)}}},
      {"drawings in a cloud, and no other thing that lets light through", {{{{0, 0, -2.5}, 1.5, 0, {.9f, .4f, .3f, 1}, false, {}, true}, {{.2, .1, .5}, .6, 0, {.3f, .7f, .9f, 1}, false, {}, true}}, {cloud(kShown, {.9f, .92f, .95f}, .8f, kHeap)}}},
      {"a cloud at half the size, and glass", {with_glass(), {cloud(kShown, {.9f, .92f, .95f}, .8f, kHeap, 2)}}},
      {"a cloud of scene light, a haze and a glow", {with_glass(), {cloud(kScene, {.8f, .7f, .6f}, 1.5f, kHeap), even(kScene), glow(kScene, 1.2, .6)}}},
      {"clouds in each other, parallel lines of sight", {with_glass(), {cloud(kShown, {.9f, .4f, .2f}, 1, kHeap), cloud(kShown, {.2f, .5f, .9f}, 2, kHeap, 1, placed({.6, .3, -.8}, {.8, .5, 1.2}, .7))}, true}},
      {"the eye in a cloud that is walked through", {with_glass(), {cloud(kShown, {.7f, .7f, .7f}, .3f, {{{0, 0, float(kEye) - 1}, 5}, {{1, 0, 2}, 3}})}}},
      {"a thin sheet of cloud", {with_glass(), {cloud(kScene, {.9f, .9f, .9f}, 12, kHeap, 1, placed({0, -.4, 0}, {1.4, 1.2, .05}, .5))}}},
  };
  const char* only = std::getenv("PLD_AIR_ONLY");
  for (const auto& [name, s] : shots) {
    if (only && !std::strstr(name, only)) continue;
    SCOPED_TRACE(name);
    const auto desc = describe(meshes, s);
    for (const auto& item : scene::validate_description(*desc, 1).items()) ADD_FAILURE() << item.message;
    std::vector<std::uint8_t> got;
    const auto from = std::chrono::steady_clock::now();
    ASSERT_NO_FATAL_FAILURE(draw(desc, {.width = s.width, .height = s.height, .transform = "Khronos PBR Neutral"}, got));
    const auto drawn = std::chrono::steady_clock::now();
    const auto codes = exact(s);
    double sum = 0, most = 0;
    std::size_t far = 0, wrong = 0;
    U mx = 0, my = 0;
    std::vector<std::uint8_t> want(got.size(), 255);
    for (U y = 0; y < s.height; ++y)
      for (U x = 0; x < s.width; ++x)
        for (std::size_t k = 0; k < 3; ++k) {
          const std::size_t i = (std::size_t(y) * s.width + x) * 4 + k;
          const double code = codes[std::size_t(y) * s.width + x][k], by = std::max(std::fabs(got[i] - code) - .5, 0.);
          want[i] = std::uint8_t(std::lround(code));
          sum += by * by, far += by > 2, wrong += by > 5;
          if (by > most) most = by, mx = x, my = y;
        }
    const double rms = std::sqrt(sum / (.75 * double(got.size())));
    std::printf("[air] %-28s of 255, beyond rounding: rms %.3f, most %.1f at %u,%u, %zu over 2; drawn in %.1f s, counted in %.1f\n", name, rms, most, mx, my, far,
                std::chrono::duration<double>(drawn - from).count(), std::chrono::duration<double>(std::chrono::steady_clock::now() - drawn).count());
    if (const char* to = std::getenv("PLD_AIR_OUT"))
      for (const auto& [what, bytes] : {std::pair{"drawn", &got}, {"wanted", &want}}) {
        std::string file = std::string(name) + "." + what + ".ppm";
        std::ranges::replace(file, ' ', '-');
        if (FILE* f = std::fopen((std::string(to) + "/" + file).c_str(), "wb")) {
          std::fprintf(f, "P6 %u %u 255\n", s.width, s.height);
          for (std::size_t i = 0; i < bytes->size(); i += 4) std::fwrite(bytes->data() + i, 1, 3, f);
          std::fclose(f);
        }
      }
    // Mists of two colours, both thick, are off by up to 5 codes, smoothly: each asks at two places what lies before it. A
    // sample or two of the raster's falls beside a cube's edge that the exact line hits, a quarter of what the two sides differ by. A pixel asks the air along one line,
    // so where a cone is but a few pixels wide its sides are as sharp as that, and the four samples a little softer.
    const bool narrow = std::ranges::any_of(s.air, [](const auto& a) { return a.kind == Kind::Cone; });
    // One line of sight for two by two pixels, where a ball is thirty pixels wide.
    const bool half = std::ranges::any_of(s.air, [](const auto& a) { return a.kind == Kind::Cloud && a.shape[0] > 1; });
    // Samples within 2% of each other's distance have one answer, and a sheet may be thinner than that where a cube cuts it.
    const bool sheet = std::strstr(name, "sheet");
    EXPECT_LE(rms, half || sheet ? .6 : .5);
    const bool drawn_edge = std::strstr(name, "drawings");  // four lines of sight against how much of a pixel it covers
    EXPECT_LE(wrong, half ? 150u : narrow || sheet || drawn_edge ? 40u : 4u);
    EXPECT_LE(most, 64);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// One walk through a cloud serves as many steps of the shutter as it may: against the mean of frames that each have their own.
TEST(AirGpu, ABlurredCloudIsTheMeanOfItsInstants) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on VulkanCore alone so far";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  const std::vector<scene::Cloud::Ball> kHeap{{{-1.6f, -.3f, .2f}, 1.5f}, {{0, .2f, -.4f}, 1.9f}, {{1.4f, -.2f, .5f}, 1.4f}, {{.6f, 1.3f, 0}, 1.1f}, {{-.7f, .9f, .8f}, .9f}, {{2.6f, -.5f, -1}, .8f}};
  const auto heap = [&](float amount = .8f, scene::Vec3 colour = {.9f, .92f, .95f}) { return cloud(kShown, colour, amount, kHeap); };
  constexpr U kSteps = 8;
  struct Case {
    const char* name;
    AirShot s;
    U walks;  // at the most
  };
  const auto even = density(Kind::Haze, true, kShown, {.6f, .62f, .7f}, .05f, {});
  const auto mist = density(Kind::Ball, true, kShown, {.8f, .6f, .5f}, 2, placed({-2.6, -1.2, 1}, {1.3, 1.3, 1.3}));
  for (auto [name, s, walks] : std::vector<Case>{{"at rest", {.cubes = kSolids, .air = {heap()}}, 1},
                                                 {"it goes by", {.cubes = kSolids, .air = {heap()}, .drift = {1.2, .3, 0}}, 1},
                                                 {"dense, and turning", {.cubes = with_glass(), .air = {heap(4)}, .spin = .15}, 2},
                                                 {"turning, a little", {.cubes = with_glass(), .air = {heap(4)}, .spin = .03}, 1},
                                                 {"dense, one part before another", {.cubes = kSolids, .air = {cloud(kShown, {.9f, .92f, .95f}, 9, {{{-.6f, 0, 2.5f}, 1}, {{.7f, .1f, -3}, 1.4f}})}, .dolly = {1.5, 0, 0}}, 4},
                                                 {"wider than the picture", {.cubes = kSolids, .air = {cloud(kShown, {.9f, .92f, .95f}, .3f, {{{-9, 0, 0}, 4}, {{-3, .5f, 1}, 4}, {{4, -.5f, -1}, 4}, {{10, 0, 1}, 4}})}, .dolly = {1.2, 0, 0}}, 4},
                                                 {"round and round", {.cubes = kSolids, .air = {heap(2)}, .spin = 3}, 8},
                                                 {"the camera turns, glass and haze", {.cubes = with_glass(), .air = {heap(), even}, .pan = .12}, 1},
                                                 {"the camera goes past it", {.cubes = kSolids, .air = {heap()}, .dolly = {.8, 0, 0}}, 1},
                                                 {"the camera goes into it", {.cubes = kSolids, .air = {heap(.3f)}, .dolly = {0, 0, -14}}, 5},
                                                 {"a moved lens, it goes by", {.cubes = kSolids, .air = {heap(), even, mist}, .drift = {1.2, .3, 0}, .shift = {.2f, -.15f}}, 1},
                                                 {"a moved lens, the camera goes past", {.cubes = kSolids, .air = {heap(), mist}, .dolly = {.8, 0, 0}, .shift = {.2f, -.15f}}, 1},
                                                 {"a moved lens, one before another", {.cubes = kSolids, .air = {cloud(kShown, {.9f, .92f, .95f}, 9, {{{-.6f, 0, 2.5f}, 1}, {{.7f, .1f, -3}, 1.4f}}), mist}, .dolly = {1.5, 0, 0}, .shift = {.2f, -.15f}}, 4},
                                                 {"a lens that moves", {.cubes = kSolids, .air = {heap(), mist}, .shift = {.1f, -.1f}, .slide = {.12, .08}}, 1},
                                                 {"a lens that moves, the camera turns", {.cubes = kSolids, .air = {heap(), mist}, .pan = .12, .shift = {.1f, -.1f}, .slide = {.1, .08}}, 2},
                                                 {"parallel, a lens that moves", {.cubes = kSolids, .air = {heap(), mist}, .ortho = true, .drift = {.4, .1, 0}, .shift = {-.15f, .1f}, .slide = {.12, .08}}, 1},
                                                 {"parallel, a moved lens, turning", {.cubes = kSolids, .air = {heap(2), mist}, .ortho = true, .spin = .15, .shift = {-.15f, .1f}}, 4},
                                                 {"it leaves the picture", {.cubes = kSolids, .air = {cloud(kShown, {.9f, .92f, .95f}, .8f, {{{0, 0, 0}, 1.5f}}, 4, placed({9.72, 0, 0}, {1, 1, 1}))}, .drift = {.1, 0, 0}}, 1}}) {
    SCOPED_TRACE(name);
    s.width = 320, s.height = 180, s.steps = kSteps;
    const auto desc = describe(meshes, s);
    std::set<U> read;
    for (U k = 0; k < kSteps; ++k) read.insert(walk_of(*desc, 0, k));
    EXPECT_LE(read.size(), walks);
    std::vector<std::uint8_t> blurred, one;
    ASSERT_NO_FATAL_FAILURE(draw(desc, {.width = s.width, .height = s.height, .steps = kSteps}, blurred));
    std::vector<double> light(blurred.size());
    for (U k = 0; k < kSteps; ++k) {
      s.instant = int(k);
      ASSERT_NO_FATAL_FAILURE(draw(describe(meshes, s), {.width = s.width, .height = s.height}, one));
      for (std::size_t i = 0; i < one.size(); ++i) light[i] += linear(one[i] / 255.) / kSteps;
    }
    double sum = 0, most = 0;
    std::size_t far = 0, at = 0;
    for (std::size_t i = 0; i < light.size(); ++i) {
      const double by = std::fabs(blurred[i] - 255 * srgb(light[i]));
      sum += by * by, far += by > 3;
      if (by > most) most = by, at = i / 4;
    }
    const double rms = std::sqrt(sum / (.75 * double(light.size())));
    std::printf("[air] blurred, %-32s %zu walks; of 255: rms %.3f, most %.1f at %zu,%zu, %zu over 3\n", name, read.size(), rms, most, at % s.width, at / s.width, far);
    if (const char* to = std::getenv("PLD_AIR_OUT"))
      if (std::FILE* f = std::fopen((std::string(to) + "/blur-" + std::to_string(read.size()) + "-" + std::string(name) + ".ppm").c_str(), "wb")) {
        std::fprintf(f, "P6 %u %u 255\n", s.width, 2 * s.height);
        for (std::size_t i = 0; i < light.size(); i += 4) std::fwrite(&blurred[i], 1, 3, f);
        for (std::size_t i = 0; i < light.size(); ++i)
          if (i % 4 != 3) std::fputc(int(std::lround(255 * srgb(light[i]))), f);
        std::fclose(f);
      }
    EXPECT_LE(rms, .42);
    EXPECT_LE(far, s.width * s.height / 100);
    EXPECT_LE(most, 13);  // beside the edge of what stands in a dense one that turns, or of a dense part before another
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What a step reads of a body is written: by a walk that has a line of sight in it, and in every tile where another step's lines
// may fall. A body that slips out of the picture, or behind the eye, within the shutter is there for one step and not for another.
TEST(AirBodies, AStepReadsNoWalkThatSeesNothing) {
  const Meshes meshes;
  const std::vector<scene::Cloud::Ball> ball{{{0, 0, 0}, 1}};
  auto box = density(Kind::Shader, true, kShown, {1, 1, 1}, 1, placed({}, {1, 1, 1}), 1);
  box.shader = std::make_shared<scene::ShaderCall>();
  box.boxed = true, box.low = {-1, -1, -1}, box.high = {1, 1, 1};
  const double side = kEye * std::tan(kFov / 2) * 16 / 9;  // the picture's, in the plane through the middle
  U unseen = 0, one = 0, all = 0;
  const auto look_at = [&](AirShot s) {
    s.width = 320, s.height = 180, s.steps = 8;
    const auto desc = describe(meshes, s);
    std::array<BodyArea, 8> of;
    for (U k = 0; k < 8; ++k) of[k] = body_areas(*desc, {s.width, s.height}, k).at(0);
    for (U k = 0; k < 8; ++k) {
      const BodyArea& walk = of[of[k].step];
      ASSERT_EQ(walk.step, of[k].step);
      ASSERT_EQ(walk.list, of[k].list) << k;
      const bool shows = std::ranges::count(of[k].shows, true);
      if (shows) ASSERT_GT(walk.walked, 0u) << k;
      if (shows && of[k].step != k) ASSERT_EQ(walk.list.size(), walk.tiles) << k;
      unseen += !walk.walked && of[k].step != k, one += shows && of[k].step != k, ++all;
    }
  };
  for (const auto& d : {cloud(kShown, {1, 1, 1}, 1, ball), box})
    for (double by = -1; by < .5; by += .02)
      for (const double drift : {.05, .3, -.3}) {
        AirShot s{.air = {d}, .drift = {drift, 0, 0}};
        s.air[0].pose[0].at = {side + 1 + by, 0, 0};
        ASSERT_NO_FATAL_FAILURE(look_at(s)) << by << " " << drift;
      }
  for (double by = -.1; by < .1; by += .005) {  // out of the box forwards, by less than a fiftieth of its size
    AirShot s{.air = {box}, .dolly = {0, 0, -.06}};
    s.air[0].pose[0].at = {0, 0, kEye + 1 + by};
    ASSERT_NO_FATAL_FAILURE(look_at(s)) << by;
  }
  EXPECT_GT(unseen, 20u);
  EXPECT_GT(one, 200u);
  std::printf("[air] of %u steps %u read another's walk, and %u none where that sees nothing\n", all, one, unseen);
}

// Scene light in the air goes to the composite as light, whatever is behind it: before a black background it is what it is before a black wall, by every look.
TEST(AirGpu, LightIsOneBeforeNothingAndBeforeABlackWall) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on VulkanCore alone so far";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  const std::vector<scene::Density> air{density(Kind::Halo, false, kScene, {1, .55f, .2f}, 6, placed({-1.6, .3, 1}, {4, 4, 4}), .1f),
                                        density(Kind::Ball, false, kScene, {.1f, .3f, 1}, 1.5f, placed({2.6, -.4, 1}, {2.4, 2.4, 2.4})),
                                        density(Kind::Ball, true, kScene, {.3f, .05f, .04f}, 2, placed({1, 1.4, 1}, {2, 1, 1}))};
  for (const char* look : {"Khronos PBR Neutral", "AgX", "film 2"}) {
    std::vector<std::uint8_t> bare, wall;
    AirShot s{{}, air, false, 160, 90, {0, 0, 0}};
    ASSERT_NO_FATAL_FAILURE(draw(describe(meshes, s), {.width = s.width, .height = s.height, .transform = look}, bare));
    s.cubes = {{{0, 0, -60}, 50, 0, {0, 0, 0, 1}, true}};
    ASSERT_NO_FATAL_FAILURE(draw(describe(meshes, s), {.width = s.width, .height = s.height, .transform = look}, wall));
    int most = 0;
    std::set<std::uint8_t> values;
    for (std::size_t i = 0; i < bare.size(); ++i) most = std::max(most, std::abs(int(bare[i]) - int(wall[i]))), values.insert(bare[i]);
    std::printf("[air] by %-20s before nothing and before a black wall: %d codes apart at most, %zu values\n", look, most, values.size());
    EXPECT_LE(most, 2);
    EXPECT_GT(values.size(), 100u);
  }
}

// An exposure acts on the light in the air as on every other: a finish's of one stop is what all lights doubled are, before a black background
// and beside what shines itself.
TEST(AirGpu, AStopMoreIsAllLightsDoubled) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on VulkanCore alone so far";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  Registry with(*registry(false));
  loop::register_finish(with, [](FusedForm&) { return false; });
  register_glow_light(with);
  std::string why;
  draw.reg = with.freeze(&why);
  ASSERT_TRUE(draw.reg) << why;
  draw.pl = Pipelines::warm(*draw.reg, *dev, nullptr, &why);
  ASSERT_TRUE(draw.pl) << why;
  AirShot s{{{{2.2, 1.4, -1}, .8, .9, {0, 0, 0, 1}, true, {.9f, .5f, .2f}}},
            {density(Kind::Haze, true, kScene, {.1f, .12f, .16f}, .05f, {}), density(Kind::Halo, false, kScene, {1, .7f, .3f}, 2, placed({-1.2, .2, 1}, {3, 3, 3}), .1f)},
            false, 160, 90, {0, 0, 0}};
  for (const char* look : {"Khronos PBR Neutral", "AgX", "film 2"}) {
    const Ask ask{.width = s.width, .height = s.height, .transform = look};
    Ask exposing = ask;
    exposing.finish = [](GraphBuilder& b, NodeRef light, const auto&, const std::optional<Seen>&, auto) {
      loop::Finish f;
      f.exposure = 2;
      return loop::add_finish(b, light, std::nullopt, {}, f, {});
    };
    auto stated = std::make_shared<scene::FrameDescription>(*describe(meshes, s));
    auto finish = std::make_shared<scene::Finish>();
    finish->exposure = 2;
    stated->finish = std::move(finish);
    AirShot twice = s;
    for (float& v : twice.cubes[0].sends) v *= 2;
    for (auto& a : twice.air)
      for (float& v : a.color) v *= 2;
    std::vector<std::uint8_t> exposed, doubled, dim;
    ASSERT_NO_FATAL_FAILURE(draw(stated, exposing, exposed));
    ASSERT_NO_FATAL_FAILURE(draw(describe(meshes, twice), ask, doubled));
    ASSERT_NO_FATAL_FAILURE(draw(describe(meshes, s), ask, dim));
    double most = 0, moved = 0;
    for (std::size_t i = 0; i < exposed.size(); ++i) {
      if (i % 4 == 3) continue;
      most = std::max(most, std::fabs(double(exposed[i]) - doubled[i]));
      moved = std::max(moved, std::fabs(double(dim[i]) - doubled[i]));
    }
    std::printf("[air] by %-20s a stop more and all lights doubled: %.0f codes apart at most; from the picture as it was %.0f\n", look, most, moved);
    EXPECT_LE(most, 1);
    EXPECT_GT(moved, 20);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A lamp far away, a beam and a window's light thinner than a pixel: wherever between the pixels they stand, the picture
// holds as much light as the thing sends, and its brightest pixel stays alike.
TEST(AirGpu, WhatIsThinnerThanAPixelHoldsStill) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on VulkanCore alone so far";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  const double px = 2 * std::tan(kFov / 2) * kEye / 90;  // in the plane through the scene's middle, which these stand in
  const auto lying = [&](Kind kind, double radius, double length, float share, float strength) {  // along x
    auto d = density(kind, false, kShown, {1, 1, 1}, strength, {}, share);
    const float r = float(radius);
    d.pose[0].turn = {0, r, 0, 0, 0, 0, r, 0, float(length), 0, 0, 0, 0, 0, 0, 1};
    return d;
  };
  struct Thin {
    const char* name;
    scene::Density d;
    double light;  // of one that is wide enough, in pixels as bright as white: its line of sight's sums over the plane
  };
  // The integral of (1 - r^2)^2.5 over a disc is 2 pi / 7; across a beam that of its half width, 15 pi / 48; and along either, of
  // (1 - z^2)^3, 16/35, where 27/64 of the strength is what is halfway.
  const Thin thin[] = {{"a far lamp", density(Kind::Ball, false, kShown, {1, 1, 1}, 200, placed({}, {.1 * px, .1 * px, .1 * px})), 200 * .01 * 2 * std::numbers::pi / 7},
                       {"a beam", lying(Kind::Cone, .2 * px, 40 * px, 1, 2), 2 * .2 * 15 * std::numbers::pi / 48 * 40 * 16 / 35 / (27. / 64)},
                       {"a window's light", lying(Kind::Shaft, .3 * px, 40 * px, .1f, 1.5f), 1.5 * .3 * 1.9 * 40 * 16 / 35 / (27. / 64)}};
  for (const auto& [name, d, light] : thin) {
    SCOPED_TRACE(name);
    std::vector<double> sums, tops;
    for (const auto& [x, y] : {std::pair{0., 0.}, {.25, .1}, {.5, .5}, {.8, .3}, {.1, .75}}) {
      AirShot s{{}, {d}};
      s.air[0].pose[0].at = {(x - 20) * px, (y + .3) * px, 0};
      std::vector<std::uint8_t> got;
      ASSERT_NO_FATAL_FAILURE(draw(describe(meshes, s), {.width = s.width, .height = s.height, .transform = "Khronos PBR Neutral"}, got));
      double sum = 0, top = 0;
      const double ground = linear(kBackground[0]);
      for (std::size_t i = 0; i < got.size(); i += 4) {
        const double v = (linear(got[i] / 255.) - ground) / (1 - ground);  // `screen`'s
        if (std::fabs(got[i] - 255 * kBackground[0]) > 1) sum += v, top = std::max(top, v);
      }
      sums.push_back(sum), tops.push_back(top);
    }
    const auto [lo, hi] = std::ranges::minmax(sums);
    const auto [dim, bright] = std::ranges::minmax(tops);
    std::printf("[air] %-28s light %.2f to %.2f of %.2f, brightest %.3f to %.3f\n", name, lo, hi, light, dim, bright);
    EXPECT_NEAR(lo, light, .07 * light);
    EXPECT_NEAR(hi, light, .07 * light);
    EXPECT_GT(dim, .7 * bright);
  }
}

// A star is the same from near and from far, and in its middle as bright as it says.
TEST(AirGpu, APointOfLightIsTheSameAtEveryDistance) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on VulkanCore alone so far";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  const auto star = [&](double away, float size, float strength) {  // beside the middle of a pixel
    const double px = 2 * std::tan(kFov / 2) * away / 90;
    AirShot s{{}, {density(Kind::Point, false, kShown, {1, 1, 1}, strength, placed({-20 * px, 0, kEye - away}, {size, size, size}))}};
    std::vector<std::uint8_t> got;
    draw(describe(meshes, s), {.width = s.width, .height = s.height, .transform = "Khronos PBR Neutral"}, got);
    double sum = 0;
    const double ground = linear(kBackground[0]);
    for (std::size_t i = 0; i < got.size(); i += 4)
      if (std::fabs(got[i] - 255 * kBackground[0]) > 1) sum += (linear(got[i] / 255.) - ground) / (1 - ground);
    return sum;
  };
  const double light = star(kEye, 1, 4), far = star(8 * kEye, 1, 4), large = star(3 * kEye, 2, 4);
  // As `WhatIsThinnerThanAPixelHoldsStill` has a ball's, 5 of 1080 parts of the height across, by the lens.
  const double r = 2.5 / 1080 * 90, want = 4 * std::pow(.2 / std::tan(kFov / 2), 2) * r * r * 2 * std::numbers::pi / 7;
  std::printf("[air] a point of light: %.4f, from 8 times as far %.4f, twice as large %.4f, of %.4f\n", light, far, large, want);
  EXPECT_NEAR(light, want, .08 * want);
  EXPECT_NEAR(far, light, .01 * light);
  EXPECT_NEAR(large, 4 * light, .02 * 4 * light);
}

// How long the GPU works at a frame, in ns; and at each kind of pass, of a frame that is timed by passes.
void interval(gpu::Device& d, Frame& f, A& whole, std::map<std::string, A>* passes) {
  std::string why;
  ASSERT_EQ(f.inst.instance->units.size(), 1u);
  const Unit& unit = f.inst.instance->units[0];
  auto a = testing::serial_admit(d, unit.reservation);
  ASSERT_TRUE(a.frame) << a.what;
  ASSERT_TRUE(prepare(*f.inst.instance, 0, *a.frame, f.ctx, &why)) << why;
  auto rec = d.record(a.frame, unit.graph, unit.bindings, unit.labels);
  ASSERT_TRUE(record(*f.inst.instance, 0, *rec, d, f.ctx, &why)) << why;
  std::vector<gpu::SegmentRef> segs;
  for (U s = 0; s < unit.graph.segments.size(); ++s) segs.push_back({rec, s});
  const auto done = d.wait(d.submit(segs));
  ASSERT_EQ(done.outcome, gpu::Outcome::Completed) << done.what;
  whole = done.gpuEndNs - done.gpuStartNs;
  A last = 0;
  bool open = false;
  std::string name;
  for (U p = 0; passes && p < unit.passes.size(); ++p) {
    const PassSite& s = unit.passes[p];
    if (s.kind == PassSite::Kind::Work) name = f.inst.instance->works[s.work].implementation + " " + f.inst.instance->works[s.work].fragment->passes.at(s.tmpl).name;
    if (s.kind != PassSite::Kind::Timestamp) continue;
    const auto t = rec->timestamp(p);
    ASSERT_TRUE(t && *t && *t != gpu::kTimestampNotYet);
    if (open) (*passes)[name] += *t - last;
    last = *t, open = !open;
  }
  a.frame->release();
  d.reclaim();
}

// What a frame takes at 1080p with this and that in the air. For a GPU that nobody else uses (tools/measure --hold-clocks), with
// PALLADION_VIEW_TIMING the number of rounds; a round draws every one of them, and the middle one of all rounds is told.
TEST(AirTiming, AFrameWithThisAndThatInTheAir) {
  const char* asked = std::getenv("PALLADION_VIEW_TIMING");
  if (!asked) GTEST_SKIP() << "timed where PALLADION_VIEW_TIMING says how often";
  auto options = tk::options();
  options.validation = false, options.submissionTiming = true, options.reclaimThread = false, options.reclaimIdleMs = 0;
  PLD_GPU_OPEN(dev, options);
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  const auto lamps = [](U n) {
    std::vector<scene::Density> out;
    for (U k = 0; k < n; ++k)
      out.push_back(density(Kind::Halo, false, kScene, {1, .7f, .3f}, 2, placed({-6. + 12. * k / n, std::sin(k * 2.4) * 2.5, std::cos(k * 1.7) * 3}, {1.2, 1.2, 1.2}), .1f));
    return out;
  };
  const auto wide = [](Kind kind, D3 s, float a, double x = 0) {
    auto d = density(kind, false, kScene, {.5f, .7f, 1}, .6f, placed({x, 0, 1}, s), a);
    if (kind >= Kind::Cone) d.pose[0].turn = {0, float(s[0]), 0, 0, 0, 0, float(s[1]), 0, float(s[2]), 0, 0, 0, 0, 0, 0, 1}, d.pose[0].at = {-s[2] / 2, x, 0};
    return d;
  };
  const auto haze = density(Kind::Haze, true, kScene, {.6f, .62f, .7f}, .05f, {}), low = density(Kind::Haze, true, kScene, {.7f, .5f, .4f}, .25f, upward(-1.5), .8f);
  const auto glow = wide(Kind::Halo, {14, 14, 14}, .1f), ball = wide(Kind::Ball, {14, 14, 14}, 0);
  const auto cone = wide(Kind::Cone, {6, 6, 16}, .1f), shaft = wide(Kind::Shaft, {5, 5, 16}, .2f);
  const auto with = [](std::vector<scene::Density> a, const std::vector<scene::Density>& b) { return a.insert(a.end(), b.begin(), b.end()), a; };
  const auto heap = [](float divide) {
    return cloud(kScene, {.8f, .82f, .85f}, .7f, {{{-5.5f, -.5f, 0}, 4}, {{-1, .6f, -1}, 4.5f}, {{4, -.2f, .6f}, 4.2f}, {{7, 1.5f, -.4f}, 3}, {{-3, 2.6f, .8f}, 2.5f}, {{1.5f, -2.8f, 0}, 2.8f}}, divide);
  };
  std::vector<scene::Density> glows, cones;
  for (int k = 0; k < 8; ++k) glows.push_back(wide(Kind::Halo, {14, 14, 14}, .1f, k * .4 - 1.4)), cones.push_back(wide(Kind::Cone, {6, 6, 16}, .1f, k * .2 - .7));
  struct Shot {
    const char* name;
    AirShot s;
    std::size_t none;  // which one has the same solids and nothing in its air
    std::unique_ptr<Frame> whole = {}, split = {};
    std::vector<A> ns = {};
    std::map<std::string, std::vector<A>> passes = {};
  };
  std::vector<Shot> shots;
  const auto lit = [] {  // things in light, one of them behind the whole picture
    auto out = kSolids;
    out.push_back({{0, 0, -60}, 50, 0, {.5f, .5f, .5f, 1}});
    for (Cube& c : out) c.lit = true, c.sends = {.2f, .2f, .2f};
    return out;
  }();
  std::size_t none = 0;
  const auto of = [&](const std::vector<Cube>& cubes, const char* name, std::vector<scene::Density> air) {
    if (air.empty()) none = shots.size();
    shots.push_back({name, {cubes, std::move(air), false, 1920, 1080}, none});
  };
  of(lit, "in light, nothing", {});
  of(lit, "in light, a glow everywhere", {glow});
  of(lit, "in light, a haze", {haze});
  of(lit, "in light, 24 lamps in a haze", with(lamps(24), {haze}));
  for (const bool glass : {false, true}) {
    const auto& cubes = glass ? with_glass() : kSolids;
    const auto add = [&](const char* name, std::vector<scene::Density> air) { of(cubes, name, std::move(air)); };
    add(glass ? "glass, nothing" : "nothing", {});
    add(glass ? "glass, a glow everywhere" : "a glow everywhere", {glow});
    add(glass ? "glass, a glow in a haze" : "a glow in a haze", {glow, haze});
    if (glass) continue;
    add("a soft ball everywhere", {ball});
    add("a haze", {haze});
    add("a haze on the ground", {low});
    add("a cone", {cone});
    add("a shaft", {shaft});
    add("a lamp", lamps(1));
    add("24 lamps", lamps(24));
    add("24 lamps in a haze", with(lamps(24), {haze}));
    add("8 glows everywhere", glows);
    add("8 cones", cones);
    add("a cloud everywhere", {heap(1)});
    add("a cloud everywhere, half", {heap(2)});
    add("that in a haze", {heap(2), haze});
    add("that, 24 lamps, a haze", with(lamps(24), {heap(2), haze}));
  }
  for (Shot& s : shots) {
    const auto desc = describe(meshes, s.s);
    const Ask ask{.width = s.s.width, .height = s.s.height, .transform = "Khronos PBR Neutral"};
    std::vector<std::uint8_t> got;
    ASSERT_NO_FATAL_FAILURE(draw(desc, ask, got)) << s.name;
    for (auto* f : {&s.whole, &s.split}) {
      *f = std::make_unique<Frame>();
      (*f)->ctx.time_each_pass = f == &s.split;
      ASSERT_NO_FATAL_FAILURE(instantiate_frame(*dev, draw.reg, draw.pl, desc, meshes, draw.store, ask, **f)) << s.name;
    }
  }
  for (int round = std::atoi(asked) + 1; round-- > 0;)
    for (Shot& s : shots) {
      A ns = 0;
      std::map<std::string, A> passes;
      ASSERT_NO_FATAL_FAILURE(interval(*dev, *s.whole, ns, nullptr)) << s.name;  // the one before may have left the caches cold
      ASSERT_NO_FATAL_FAILURE(interval(*dev, *s.whole, ns, nullptr)) << s.name;
      s.ns.push_back(ns);
      ASSERT_NO_FATAL_FAILURE(interval(*dev, *s.split, ns, &passes)) << s.name;
      for (const auto& [name, t] : passes) s.passes[name].push_back(t);
    }
  const auto middle = [](std::vector<A> v) { return std::ranges::nth_element(v, v.begin() + v.size() / 2), double(v[v.size() / 2]) * 1e-6; };
  for (const Shot& s : shots) {
    std::printf("[air] %-26s %7.3f ms (least %.3f), %+.3f;", s.name, middle(s.ns), double(std::ranges::min(s.ns)) * 1e-6,
                middle(s.ns) - middle(shots[s.none].ns));
    for (const auto& [name, t] : s.passes)
      if (middle(t) > .002) std::printf(" %s %.3f", name.c_str(), middle(t));
    std::printf("\n");
  }
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
