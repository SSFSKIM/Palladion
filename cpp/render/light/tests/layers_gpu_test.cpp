// layers.slang, a coat, a sheen and a gloss drawn out, against the 3D light page's functions summed in float64.
#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

#include "kernels.h"
#include "palladion/render/light/lamps.h"
#include "palladion/shaders/pld_light_layers_check_shaders.h"

namespace palladion::render::light {
namespace {

struct Case {
  Vec3 position{};
  float metal = 1;
  Vec3 normal{0, 0, 1};
  float roughness = .5f;
  Vec3 eye{0, 0, 1};
  float anisotropy = 0;
  Vec3 base{1, 1, 1};
  float coat = 0;
  Vec3 along{1, 0, 0};
  float coat_roughness = 0;
  Vec3 coat_normal{0, 0, 1};
  float sheen_roughness = .3f;
  Vec3 sheen{};
  U pad = 0;
  LampRecord lamp;
};
static_assert(sizeof(Case) == 176);
using Four = std::array<float, 4>;
struct Result {
  Four own, above, back, even;
};
Vec3 single(V a) { return {float(a.x), float(a.y), float(a.z)}; }

// A surface at the origin, its normal along z, seen at the cosine `nv` from the side of the angle `from`.
V eye(double nv, double from) {
  const double s = std::sqrt(1 - nv * nv);
  return {s * std::cos(from), s * std::sin(from), nv};
}

// The gloss drawn out by the angle `turn` from x.
struct Drawn {
  V v;
  double along, across, turn, f0 = 1, f90 = 1;
  static Drawn of(V v, double roughness, double anisotropy, double turn) {
    const double a = std::max(roughness * roughness, .002);
    return {v, a + (1 - a) * anisotropy * anisotropy, a, turn};
  }
  V t() const { return {std::cos(turn), std::sin(turn), 0}; }
  V b() const { return {-std::sin(turn), std::cos(turn), 0}; }
  double root(V w) const { return std::hypot(along * ref::dot(w, t()), across * ref::dot(w, b()), w.z); }
  double visible(V l) const { return .5 / (l.z * root(v) + v.z * root(l)); }
  double fresnel(V h) const { return f0 + (f90 - f0) * ref::fresnel5(ref::dot(v, h)); }
  // The cosine in it.
  double answer(V l) const {
    if (l.z <= 0) return 0;
    const V h = ref::unit(v + l);
    const double x = ref::dot(h, t()) / along, y = ref::dot(h, b()) / across, d = x * x + y * y + h.z * h.z;
    return fresnel(h) / (ref::pi * along * across * d * d) * visible(l) * l.z;
  }
  // Of light of one from all sides: slopes drawn from the highlight.
  double whole() const {
    constexpr int n = 256;
    double sum = 0;
    for (int i = 0; i < n; ++i) {
      const double k = (i + .5) / n, u = 1 - k * k, m = std::sqrt(u / (1 - u));
      for (int j = 0; j < n; ++j) {
        const double p = 2 * ref::pi * (j + .5 * (i & 1) + .25) / n;
        const V h = ref::unit(t() * (m * along * std::cos(p)) + b() * (m * across * std::sin(p)) + V{0, 0, 1});
        const double vh = ref::dot(v, h);
        const V l = h * (2 * vh) - v;
        if (l.z > 0 && vh > 0) sum += 2 * k * fresnel(h) * visible(l) * l.z * 4 * vh / h.z;
      }
    }
    return sum / n / n;
  }
  double bounces() const {
    Drawn one = *this;
    one.f0 = one.f90 = 1;
    const double all = one.whole(), leaves = std::sqrt(all);
    return 1 + f0 * (1 / all - 1) * leaves / (1 - f0 * (1 - leaves));
  }
};

// The page's sheen.
struct Sheen {
  double x, r;
  V to, side;
  Sheen(V v, double r_) : x(v.z), r(r_) {
    to = ref::unit({v.x, v.y, 0});
    side = ref::cross({0, 0, 1}, to);
  }
  double back() const {
    const double s = r * (.0206607 + 1.58491 * r) / (.0379424 + r * (1.32227 + r));
    const double m = r * (-.193854 + r * (-1.14885 + r * (1.7932 - .95943 * r * r))) / (.046391 + r);
    const double o = r * (.000654023 + r * (-.0207818 + .119681 * r)) / (1.26264 + r * (-1.92021 + r));
    return std::clamp(std::exp(-.5 * (x - m) * (x - m) / s / s) / (s * std::sqrt(2 * ref::pi)) + o, 0., 1.);
  }
  double answer(V l) const {
    const double a = r * (2.58126 * x + .813703 * r) / (1 + .310327 * x * x + 2.60994 * x * r);
    const double b = std::sqrt(1 - x) * (r - 1) * r * r * r / (.0000254053 + 1.71228 * x - 1.71506 * x * r + 1.34174 * r * r);
    const V u{a * ref::dot(l, to) + b * l.z, a * ref::dot(l, side), l.z};
    const double k = a / ref::dot(u, u);
    return std::max(l.z, 0.) / ref::pi * k * k;
  }
};

// Lamps of a luminance of one, and answer(l) over what is seen of each.
struct Lamp {
  LampRecord record;
  ref::Rectangle panel;
  V l;
  double sine = 0;
  template <class F>
  double sum(F&& answer, int n = 480) const {
    double total = 0;
    if (record.kind == kDirectional) return answer(l);
    for (int i = 0; i < n; ++i)
      for (int j = 0; j < n; ++j) {
        if (record.kind == kRectangle) {
          const V p = panel.c + panel.x * (2 * (i + .5) / n - 1) + panel.y * (2 * (j + .5) / n - 1), k = ref::cross(panel.x, panel.y);
          const double d = ref::length(p);
          total += answer(p * (1 / d)) * std::abs(ref::dot(p, k)) / (d * d * d) * 4;
        } else {
          const V a = ref::across(l), b = ref::cross(l, a);
          const double low = std::sqrt(1 - sine * sine), c = 1 - (1 - low) * (i + .5) / n, s = std::sqrt(1 - c * c), turn = 2 * ref::pi * (j + .5 * (i & 1)) / n;
          total += answer(l * c + a * (s * std::cos(turn)) + b * (s * std::sin(turn))) * 2 * ref::pi * (1 - low);
        }
      }
    return total / n / n;
  }
};
Lamp panel(V middle, V to, double wide, double high) {
  Lamp o;
  const V z = ref::unit(to - middle), x = ref::unit(ref::cross(z, {.3, .5, .8})), y = ref::cross(z, x);
  o.panel = {middle, x * wide, y * high, true};
  o.record.kind = kRectangle, o.record.at = single(middle), o.record.x = single(x * wide), o.record.y = single(y * high), o.record.flags = kTwoSided;
  o.record.light = {1, 1, 1};
  return o;
}
Lamp ball(V middle, double radius) {
  Lamp o;
  o.l = ref::unit(middle), o.sine = radius / ref::length(middle);
  const float much = float(ref::pi * radius * radius);
  o.record.kind = kSphere, o.record.at = single(middle), o.record.size = float(radius), o.record.light = {much, much, much};
  return o;
}
Lamp far(V l) {
  Lamp o;
  o.l = ref::unit(l);
  o.record.kind = kDirectional, o.record.at = single(o.l), o.record.light = {1, 1, 1};
  return o;
}

struct LayersGpu : ::testing::Test {
  std::unique_ptr<gpu::Device> d;
  std::shared_ptr<gpu::Pipeline> pipe;

  void SetUp() override {
    std::string why;
    d = tk::open(tk::options(), &why);
    if (!d) {
      if (tk::required()) FAIL() << "no device: " << why;
      GTEST_SKIP() << "no device: " << why;
    }
    if (!tk::runsKernels(*d)) GTEST_SKIP() << tk::kRunsNoKernels;
    pipe = d->computePipeline(gpu::ComputePipelineDesc{layers_check::layers_check(), "csLayers", "csLayers"});
    ASSERT_TRUE(pipe);
  }
  void TearDown() override {
    if (!d) return;
    EXPECT_TRUE(tk::noErrors(*d));
    pipe.reset();
    tk::drain(d);
  }
  std::vector<Result> run(const std::vector<Case>& cases) {
    std::vector<Result> out(cases.size());
    compute(*d, {scratch(cases.size() * sizeof(Result)), stream(std::span(cases)), stream(lobe_table()), stream(drawn_table())}, out.data(), [&](gpu::PassEncoder& e) {
      const struct {
        std::uint64_t cases, results, lobes, drawn;
        U count, pad;
      } push{e.address(1), e.address(0), e.address(2), e.address(3), U(cases.size()), 0};
      e.dispatch(pipe.get(), &push, sizeof push, U(cases.size() + 63) / 64);
    });
    return out;
  }
};

// What the table says of the whole of the lobe.
TEST_F(LayersGpu, AGlossDrawnOutSendsBackWhatItsModelDoes) {
  std::vector<Case> cases;
  std::vector<double> want;
  for (const double nv : {.98, .7, .4, .15})
    for (const double rough : {.1, .33, .62})
      for (const double much : {.25, .6, 1.})
        for (const double turn : {.2, 1., 2.2, 3.9}) {
          const V v = eye(nv, .4);
          Case c;
          c.eye = single(v), c.roughness = float(rough), c.anisotropy = float(much), c.along = {float(std::cos(turn)), float(std::sin(turn)), 0};
          c.lamp = far({0, 0, 1}).record;
          cases.push_back(c), want.push_back(Drawn::of(v, rough, much, turn).whole());
        }
  const auto got = run(cases);
  Errors e;
  for (std::size_t i = 0; i < got.size(); ++i) e.add(got[i].back[0] - want[i]);
  std::printf("[layers] what one bounce of a gloss drawn out sends back: rms %.4f, most %.4f\n", e.rms(), e.most);
  EXPECT_LT(e.rms(), .01);
  EXPECT_LT(e.most, .04);
}

// Under each kind of lamp, near and far, whole and cut by the horizon, and turned to every side.
TEST_F(LayersGpu, AGlossDrawnOutUnderALampIsTheSumOverIt) {
  const std::vector<std::pair<const char*, Lamp>> lamps = {
      {"far panel", panel({-3, -2, 5}, {}, .8, .8)}, {"long panel", panel({.5, 1.5, 1.2}, {}, 1.4, .3)}, {"near panel", panel({-.8, .2, .7}, {}, .7, .5)},
      {"cut panel", panel({1, -2, .2}, {}, .8, .6)},  {"ball", ball({-1, .5, 2}, .15)},                 {"wide ball", ball({1, .3, 1.2}, .6)},
      {"low ball", ball({2, 1, .25}, .15)},           {"direction", far({-.5, .3, .8})}};
  std::vector<Case> cases;
  std::vector<double> want;
  for (const auto& [name, lamp] : lamps)
    for (const double nv : {.9, .5, .25})
      for (const double rough : {.12, .3, .6})
        for (const double much : {.4, .9})
          for (const double turn : {0., .7, 1.6, 2.5}) {
            const V v = eye(nv, 2.6);
            const Drawn s = Drawn::of(v, rough, much, turn);
            Case c;
            c.eye = single(v), c.roughness = float(rough), c.anisotropy = float(much), c.along = {float(std::cos(turn)), float(std::sin(turn)), 0};
            c.lamp = lamp.record;
            cases.push_back(c), want.push_back(lamp.sum([&](V l) { return s.answer(l); }) * s.bounces());
          }
  const auto got = run(cases);
  const std::size_t each = cases.size() / lamps.size();
  for (std::size_t k = 0; k < lamps.size(); ++k) {
    Errors e;
    double most = 0;
    for (std::size_t i = k * each; i < (k + 1) * each; ++i) most = std::max(most, want[i]);
    for (std::size_t i = k * each; i < (k + 1) * each; ++i) {
      ASSERT_TRUE(std::isfinite(got[i].own[0])) << i;
      e.add((got[i].own[0] - want[i]) / most);
    }
    std::printf("[layers] a gloss drawn out under a %s: rms %.4f, most %.4f of the brightest, %.4f\n", lamps[k].first, e.rms(), e.most, most);
    // V and the cosine are those of the middle of the light, which is far from all of it where that touches the horizon.
    const bool cut = std::string(lamps[k].first) == "cut panel";
    EXPECT_LT(e.rms(), cut ? .035 : .02) << lamps[k].first;
    EXPECT_LT(e.most, cut ? .16 : .07) << lamps[k].first;
  }
}

// A plain gloss by the fitted lobe and by the outline of its half vectors, at panels whose highlight is near.
TEST_F(LayersGpu, StudyOfPlainGloss) {
  if (!std::getenv("PALLADION_STUDY")) GTEST_SKIP();
  std::mt19937 dice(7);
  std::uniform_real_distribution<double> one(0, 1);
  for (const double metal : {1., 0.})
    for (const double rough : {.1, .2, .35, .5, .7, .9})
      for (const auto& [low, high] : {std::pair{.7, 1.}, {.35, .7}, {.08, .35}}) {
        std::vector<Case> cases;
        std::vector<double> want;
        while (want.size() < 400) {
          const double nv = low + (high - low) * one(dice), a = std::max(rough * rough, .002), size = .05 + .6 * one(dice);
          const V v = eye(nv, 2.6), r = V{0, 0, 2 * nv} - v;
          const double reach = size + 1.5 * a;
          const V to = ref::unit(r + V{(2 * one(dice) - 1) * reach, (2 * one(dice) - 1) * reach, (2 * one(dice) - 1) * reach});
          if (to.z < -.1) continue;
          const Lamp lamp = panel(to * (1 + 2 * one(dice)), V{.3 * one(dice), .3 * one(dice), 0}, size * (.4 + one(dice)), size);
          Drawn s = Drawn::of(v, rough, 0, 0);
          if (metal == 0) s.f0 = .04;
          Case c;
          c.metal = float(metal), c.base = metal == 0 ? Vec3{} : Vec3{1, 1, 1}, c.eye = single(v), c.roughness = float(rough), c.lamp = lamp.record;
          cases.push_back(c), c.anisotropy = 1e-3f, cases.push_back(c);
          want.push_back(lamp.sum([&](V l) { return s.answer(l); }, rough < .3 ? 400 : 160) * s.bounces());
        }
        const auto got = run(cases);
        double most = 0;
        for (const double w : want) most = std::max(most, w);
        Errors by[2];
        for (std::size_t i = 0; i < got.size(); ++i) by[i & 1].add((got[i].own[0] - want[i / 2]) / most);
        std::printf("[study] metal %.0f, roughness %.2f, cosine %.2f to %.2f: fit rms %.4f most %.4f; outline rms %.4f most %.4f; of %.3f\n", metal, rough, low, high, by[0].rms(), by[0].most, by[1].rms(), by[1].most, most);
      }
}

TEST_F(LayersGpu, StudyOfDrawnGloss) {
  if (!std::getenv("PALLADION_STUDY")) GTEST_SKIP();
  std::mt19937 dice(11);
  std::uniform_real_distribution<double> one(0, 1);
  for (const double much : {.3, .6, .9})
    for (const double rough : {.1, .2, .35, .6}) {
      std::string line;
      for (const auto& [low, high] : {std::pair{.7, 1.}, {.35, .7}, {.08, .35}}) {
        std::vector<Case> cases;
        std::vector<double> want;
        double most = 0;
        while (want.size() < 300) {
          const double nv = low + (high - low) * one(dice), size = .05 + .6 * one(dice), turn = 6.28 * one(dice);
          const V v = eye(nv, 2.6), r = V{0, 0, 2 * nv} - v;
          const Drawn s = Drawn::of(v, rough, much, turn);
          const V h = ref::unit(V{0, 0, 1} + s.t() * (s.along * (3 * one(dice) - 1.5)) + s.b() * (s.across * (3 * one(dice) - 1.5)));
          const double reach = size;
          const V to = ref::unit(h * (2 * ref::dot(h, v)) - v + V{(2 * one(dice) - 1) * reach, (2 * one(dice) - 1) * reach, (2 * one(dice) - 1) * reach});
          if (to.z < -.1) continue;
          const Lamp lamp = panel(to * (1 + 2 * one(dice)), V{.3 * one(dice), .3 * one(dice), 0}, size * (.4 + one(dice)), size);
          Case c;
          c.eye = single(v), c.roughness = float(rough), c.anisotropy = float(much), c.along = single(s.t()), c.lamp = lamp.record;
          cases.push_back(c), want.push_back(lamp.sum([&](V l) { return s.answer(l); }, rough < .3 ? 400 : 160) * s.bounces());
          most = std::max(most, want.back());
        }
        const auto got = run(cases);
        Errors e;
        std::size_t worst = 0;
        for (std::size_t i = 0; i < got.size(); ++i) {
          const double off = (got[i].own[0] - want[i]) / most;
          if (std::abs(off) > e.most) worst = i;
          e.add(off);
        }
        char text[160];
        std::snprintf(text, sizeof text, "  rms %.4f most %.4f (%.3f for %.3f)", e.rms(), e.most, got[worst].own[0], want[worst]);
        line += text;
      }
      std::printf("[study] drawn %.1f, roughness %.2f:%s\n", much, rough, line.c_str());
    }
}

TEST_F(LayersGpu, ACoatIsOneMoreGlossAndTakesItsShareFromBelow) {
  std::vector<Case> cases;
  std::vector<std::array<double, 2>> want;  // what it sends, and what it leaves
  const Lamp lamp = panel({-1, .5, 1.6}, {}, .6, .4);
  for (const double nv : {.9, .5, .2})
    for (const double rough : {.02, .3, .6})
      for (const double lean : {0., .3})
        for (const double much : {.3, 1.}) {
          const V v = eye(nv, 2.6), n = ref::unit({lean, .5 * lean, 1});
          Case c;
          c.metal = 0, c.eye = single(v), c.coat = float(much), c.coat_roughness = float(rough), c.coat_normal = single(n), c.lamp = lamp.record;
          cases.push_back(c);
          ref::Surface s{n, v, std::max(rough * rough, .002), .04, 0};
          if (ref::dot(n, v) < 1e-4) s.v = ref::unit(v + n * (1e-4 - ref::dot(n, v)));
          want.push_back({much * lamp.sum([&](V l) { return ref::answer(s, l); }) * ref::bounces(s), 1 - much * ref::mirrored(s, 256, [](V) { return 1.; }) * ref::bounces(s)});
        }
  const auto got = run(cases);
  Errors sent, left;
  for (std::size_t i = 0; i < got.size(); ++i) sent.add(got[i].above[0] - want[i][0]), left.add(got[i].own[3] - want[i][1]);
  std::printf("[layers] a coat: sends rms %.5f, most %.5f; leaves rms %.5f, most %.5f\n", sent.rms(), sent.most, left.rms(), left.most);
  EXPECT_LT(sent.most, .012);  // of the lamp's luminance: the fitted lobe's, as of any gloss
  EXPECT_LT(left.most, .006);
}

TEST_F(LayersGpu, ASheenIsItsClosedFormUnderEveryLamp) {
  const std::vector<Lamp> lamps = {panel({-1, .5, 1.6}, {}, .6, .4), panel({1, -2, .2}, {}, .8, .6), panel({0, 0, .5}, {}, 3, 3), ball({-1, .5, 2}, .15), ball({1, .3, 1.2}, .6), ball({2, 1, .25}, .4), far({-.5, .3, .8}), far({2, -.5, .1})};
  std::vector<Case> cases;
  std::vector<std::array<double, 2>> want;
  std::vector<bool> direction;
  for (const Lamp& lamp : lamps)
    for (const double nv : {.95, .5, .15})
      for (const double r : {.1, .3, .7, 1.}) {
        const V v = eye(nv, 2.6);
        Case c;
        c.metal = 0, c.eye = single(v), c.sheen = {1, .5f, 0}, c.sheen_roughness = float(r), c.lamp = lamp.record;
        cases.push_back(c);
        const Sheen s(v, r);
        want.push_back({s.back() * lamp.sum([&](V l) { return s.answer(l); }), 1 - s.back()});
        direction.push_back(lamp.record.kind == kDirectional);
      }
  const auto got = run(cases);
  Errors area, points, left;
  for (std::size_t i = 0; i < got.size(); ++i) {
    (direction[i] ? points : area).add(got[i].above[0] - want[i][0]);
    EXPECT_NEAR(got[i].above[1], .5 * got[i].above[0], 1e-6);
    left.add(got[i].own[3] - want[i][1]);
  }
  std::printf("[layers] a sheen: under a panel or a ball rms %.5f, most %.5f; from one side most %.6f; leaves %.6f\n", area.rms(), area.most, points.most, left.most);
  EXPECT_LT(area.most, .003);
  EXPECT_LT(points.most, 2e-5);
  EXPECT_LT(left.most, 2e-6);
}

}  // namespace
}  // namespace palladion::render::light
