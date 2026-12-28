// lamps.slang against closed forms and brute force in float64.
#include <gtest/gtest.h>

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <limits>
#include <random>
#include <string>
#include <utility>

#include "palladion/gpu/testkit.h"
#include "palladion/render/light/lamps.h"
#include "palladion/ir/light_colour.h"
#include "palladion/shaders/pld_light_check_exact_shaders.h"
#include "palladion/shaders/pld_light_check_shaders.h"
#include "kernels.h"
#include "reference.h"

namespace palladion::render::light {
namespace {

struct Case {
  Vec3 position{};
  float metal = 0;
  Vec3 normal{0, 0, 1};
  float roughness = .5f;
  Vec3 eye{0, 0, 1};
  float more = 0;  // what its Specular is over 1
  Vec3 base{1, 1, 1};
  U pad1 = 0;
  LampRecord lamp;
};
static_assert(sizeof(Case) == 128);
using Four = std::array<float, 4>;
struct Result {
  Four diffuse, mirrored, total, bounces;
};

Vec3 single(V a) { return {float(a.x), float(a.y), float(a.z)}; }
V twice(Vec3 a) { return {a[0], a[1], a[2]}; }

std::shared_ptr<gpu::Pipeline> pipeline(gpu::Device& d, const char* entry, bool exact = false) {
  auto p = d.computePipeline(gpu::ComputePipelineDesc{exact ? check_exact::lamps_check() : check::lamps_check(), entry, entry});
  EXPECT_TRUE(p) << entry;
  return p;
}

struct LampsGpu : ::testing::Test {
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
    pipe = pipeline(*d, "csLamps");
  }
  void TearDown() override {
    if (!d) return;
    EXPECT_TRUE(tk::noErrors(*d));
    pipe.reset();
    tk::drain(d);
  }

  std::vector<Result> run(const std::vector<Case>& cases, gpu::Pipeline* with = nullptr) {
    std::vector<Result> out(cases.size());
    compute(*d,
            {scratch(cases.size() * sizeof(Result)), stream(std::span(cases)), stream(lobe_table())}, out.data(),
            [&](gpu::PassEncoder& e) {
              const struct {
                std::uint64_t cases, results, lobes;
                U count, pad;
              } push{e.address(1), e.address(0), e.address(2), U(cases.size()), 0};
              e.dispatch(with ? with : pipe.get(), &push, sizeof push, U(cases.size() + 63) / 64);
            });
    return out;
  }
};

// A surface at `nv` from its view, the normal anywhere; the camera three metres off.
struct Setup {
  Case c;
  ref::Surface s;
};
Setup setup(Random& r, double nv, double roughness, double metal, double base = 1) {
  Setup out;
  const V n = r.way();
  const V t = ref::unit(ref::cross(n, r.way()));
  const V v = n * nv + t * std::sqrt(1 - nv * nv);
  const V p{r.in(-2, 2), r.in(-2, 2), r.in(-2, 2)};
  out.c.position = single(p);
  out.c.normal = single(n);
  out.c.eye = single(p + v * 3);
  out.c.roughness = float(roughness);
  out.c.metal = float(metal);
  out.c.base = {float(base), float(base), float(base)};
  // What the shader makes of the rounded numbers.
  out.s.n = ref::unit(twice(out.c.normal));
  out.s.v = ref::unit(twice(out.c.eye) - twice(out.c.position));
  const double rough = out.c.roughness;
  out.s.a = std::max(rough * rough, .002);
  out.s.f0 = .04 + (base - .04) * metal;
  out.s.diffuse = base * (1 - metal);
  return out;
}
LampRecord record(const Case& c, const ref::Rectangle& r) {
  LampRecord l;
  l.kind = kRectangle;
  l.at = single(r.c + twice(c.position));
  l.x = single(r.x);
  l.y = single(r.y);
  l.flags = r.two_sided ? kTwoSided : 0;
  l.light = {1, 1, 1};
  return l;
}
ref::Rectangle rounded(const Case& c) {
  return {twice(c.lamp.at) - twice(c.position), twice(c.lamp.x), twice(c.lamp.y), (c.lamp.flags & kTwoSided) != 0};
}

// Shaders and C++ turn colours into light alike, and no grey changes a bit.
TEST_F(LampsGpu, AColourBecomesTheSameLightAsInCpp) {
  Random r;
  std::vector<Case> cases(2000);
  for (std::size_t i = 0; i < cases.size(); ++i) {
    const float grey = float(std::exp(r.in(-9, 9)));
    cases[i].base = i % 2 ? single({r.in(-.2, 4), r.in(-.2, 4), r.in(-.2, 4)}) : decltype(cases[i].base){grey, grey, grey};
  }
  for (const bool exact : {false, true}) {
    const auto with = pipeline(*d, "csColours", exact);
    const auto got = run(cases, with.get());
    for (std::size_t i = 0; i < cases.size(); ++i) {
      const std::array c{cases[i].base[0], cases[i].base[1], cases[i].base[2]};
      const auto light = ir::to_light(c), back = ir::from_light(c);
      for (int k = 0; k < 3; ++k) {
        ASSERT_NEAR(got[i].total[k], light[k], 2e-6) << i;
        ASSERT_NEAR(got[i].bounces[k], back[k], 4e-6) << i;
        if (i % 2 == 0) ASSERT_TRUE(got[i].total[k] == c[k] && got[i].bounces[k] == c[k]) << i;
      }
      ASSERT_NEAR(got[i].total[3], ir::light_luminance({c[0], c[1], c[2]}), 1e-5 * (1 + c[0])) << i;
    }
  }
}

// A whole pixel under one: emission, an even environment and the lamp, each channel by the model in float64, whose shares
// of the first bounce are summed over directions where the shader has a fit of them.
TEST_F(LampsGpu, ADirectionalLampIsTheModelInFloat64) {
  constexpr double emitted[] = {.0625, .03, .2}, around[] = {.3, .4, .55};  // csTotal's
  Random r;
  std::vector<Case> cases;
  std::vector<std::array<double, 3>> want;
  int below = 0, lit = 0, polished = 0;
  for (int i = 0; i < 3000; ++i) {
    Case c;
    c.position = single({r.in(-9, 9), r.in(-9, 9), r.in(-9, 9)});
    c.normal = single(r.way() * r.in(.5, 2));
    c.eye = single(r.way() * r.in(10, 30));
    c.metal = i % 3 == 0 ? 0.f : i % 3 == 1 ? 1.f : float(r.in(0, 1));
    c.roughness = i % 7 == 0 ? 0.f : float(r.in(0, 1));
    c.base = single({r.in(0, 1), r.in(0, 1), r.in(0, 1)});
    // Seen from in front, as a pixel's surface is.
    if (ref::dot(twice(c.normal), twice(c.eye) - twice(c.position)) < 0) c.normal = single(twice(c.normal) * -1);
    const V l = i % 5 == 0 ? ref::unit(twice(c.normal) + r.way() * .1) : r.way();
    const V colour{r.in(0, 1), r.in(0, 1), r.in(0, 1)};
    const double lux = r.in(0, 9), exposed = exposure(r.in(-2, 2));
    c.lamp = directional(single(l), single(colour), lux, 0, exposed);
    const double gloss = i % 4 ? 1 : i % 8 ? r.in(0, 1) : r.in(1, 30);  // the usual one, less and more
    c.more = float(gloss - 1);
    const double edge90 = std::min(1. + c.more, 1.) * (1 - c.metal) + c.metal;

    ref::Surface s;
    s.n = ref::unit(twice(c.normal));
    s.v = ref::unit(twice(c.eye) - twice(c.position));
    s.a = std::max(double(c.roughness) * c.roughness, .002);
    const V toward = twice(c.lamp.at);
    below += ref::dot(toward, s.n) <= 0;
    std::array<double, 3> sum{};
    // What one bounce mirrors of an even light is linear in f0, and the bounces after it follow from f0 = 1 (ref::bounces).
    const auto even = [](V) { return 1.; };
    s.f0 = 0;
    const double edge = ref::mirrored(s, 160, even);
    s.f0 = 1;
    const double whole = ref::mirrored(s, 160, even), leaves = std::sqrt(whole);
    s.f90 = edge90;
    for (int k = 0; k < 3; ++k) {
      s.f0 = std::min(.04 * (1. + c.more), 1.) * (1 - c.metal) + c.base[k] * c.metal;
      const double once = edge * s.f90 + s.f0 * (whole - edge), more = 1 + s.f0 * (1 / whole - 1) * leaves / (1 - s.f0 * (1 - leaves));
      const double matte = c.base[k] * (1. - c.metal) * (1 - once);
      const double lamp = (matte / ref::pi * std::max(ref::dot(s.n, toward), 0.) + ref::answer(s, toward) * more) *
                          twice(single(colour)).*(k == 0 ? &V::x : k == 1 ? &V::y : &V::z) * lux * exposed;
      sum[k] = emitted[k] + around[k] * (matte + once * more) + lamp;
      if (k == 0) lit += lamp > .1 * sum[k];
    }
    polished += c.roughness < .2f;
    cases.push_back(c), want.push_back(sum);
  }
  ASSERT_GT(below, 750);
  ASSERT_GT(lit, 450) << "too few pixels that the lamp lights";
  ASSERT_GT(polished, 450);
  for (bool exact : {false, true}) {
    auto kernel = pipeline(*d, "csTotal", exact);
    const auto got = run(cases, kernel.get());
    Errors rough, all;
    for (std::size_t i = 0; i < got.size(); ++i)
      for (int k = 0; k < 3; ++k) {
        const double off = got[i].total[k] / want[i][k] - 1;
        all.add(off);
        if (cases[i].roughness >= .2f) rough.add(off);
      }
    std::printf("[lamps] a directional lamp, %s contraction: rms %.2g, most %.2g of the pixel; polished ones too: rms %.2g, most %.2g\n",
                exact ? "without" : "with", rough.rms(), rough.most, all.rms(), all.most);
    // Most of it is the fit of the shares (mirrored.slang: 0.5% of the whole, 0.013 where the surface is seen from its edge).
    EXPECT_LT(rough.rms(), .004);
    EXPECT_LT(all.rms(), .004);
    EXPECT_LT(all.most, .04);
  }
}

TEST_F(LampsGpu, ARectangleLightsAMatteSurfaceExactly) {
  Random r;
  std::vector<Case> cases;
  std::vector<double> want;
  // A surface that faces a rectangle parallel to it, by the closed form of a rectangle over its corner, four signed ones.
  auto corner = [](double a, double b) {
    const double p = std::sqrt(1 + a * a), q = std::sqrt(1 + b * b);
    return (a / p * std::atan(b / p) + b / q * std::atan(a / q)) / (2 * ref::pi);
  };
  for (int i = 0; i < 500; ++i) {
    auto s = setup(r, .7, .5, 0);
    const V t = ref::unit(ref::cross(s.s.n, r.way())), b = ref::cross(s.s.n, t);
    const double w = r.in(.05, 3), h = r.in(.05, 3), up = r.in(.2, 4), dx = r.in(-3, 3), dy = r.in(-3, 3);
    s.c.lamp = record(s.c, {s.s.n * up + t * dx + b * dy, t * w, b * h});
    cases.push_back(s.c);
    want.push_back(corner((dx + w) / up, (dy + h) / up) - corner((dx - w) / up, (dy + h) / up) -
                   corner((dx + w) / up, (dy - h) / up) + corner((dx - w) / up, (dy - h) / up));
  }
  const std::size_t parallel = cases.size();
  // Any rectangle, the horizon through most of them.
  int cut = 0;
  for (int i = 0; i < 4000; ++i) {
    auto s = setup(r, .7, .5, 0);
    const V t = r.way(), b = ref::unit(ref::cross(t, r.way()));
    ref::Rectangle q{r.way() * r.in(.3, 4), t * r.in(.05, 3), b * r.in(.05, 3)};
    if (!q.lights()) q.x = q.x * -1;
    s.c.lamp = record(s.c, q);
    q = rounded(s.c);
    const double mid = ref::dot(q.c, s.s.n), reach = std::abs(ref::dot(q.x, s.s.n)) + std::abs(ref::dot(q.y, s.s.n));
    cut += std::abs(mid) < reach;
    cases.push_back(s.c);
    want.push_back(ref::share(s.s.n, q));
  }
  ASSERT_GT(cut, 1500);
  const auto got = run(cases);
  Errors closed, any;
  for (std::size_t i = 0; i < got.size(); ++i) (i < parallel ? closed : any).add(got[i].diffuse[3] - want[i]);
  std::printf("[lamps] share of the half-sphere: parallel, closed form: rms %.2g, most %.2g; any, %d cut by the horizon: rms %.2g, most %.2g\n",
              closed.rms(), closed.most, cut, any.rms(), any.most);
  EXPECT_LT(closed.most, 1e-5);
  EXPECT_LT(any.most, 3e-5);
}

TEST_F(LampsGpu, ARoomOfLightFillsEveryHalfSphereAndEveryLobe) {
  Random r;
  std::vector<Case> cases;
  for (int i = 0; i < 1000; ++i) {
    const auto s = setup(r, std::pow(r.in(0.02, 1), 2), r.in(0, 1), 1);
    const V in{r.in(-.9, .9), r.in(-.9, .9), r.in(-.9, .9)};  // where in the room
    for (int axis = 0; axis < 3; ++axis)
      for (double side : {-1., 1.}) {
        V k[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        ref::Rectangle q{k[axis] * side - in, k[(axis + 1) % 3], k[(axis + 2) % 3]};
        if (!q.lights()) q.x = q.x * -1;
        cases.push_back(s.c);
        cases.back().lamp = record(s.c, q);
      }
  }
  const auto got = run(cases);
  Errors sphere, lobe;
  for (std::size_t i = 0; i < got.size(); i += 6) {
    double a = 0, b = 0;
    for (int k = 0; k < 6; ++k) a += got[i + k].diffuse[3], b += got[i + k].mirrored[3];
    sphere.add(a - 1), lobe.add(b - 1);
  }
  std::printf("[lamps] six walls of light: half-sphere most %.2g off one, lobe rms %.2g, most %.2g\n", sphere.most,
              lobe.rms(), lobe.most);
  EXPECT_LT(sphere.most, 2e-5);
  EXPECT_LT(lobe.most, 2e-4);
}

TEST_F(LampsGpu, ASmallLampFarAwayIsADirection) {
  Random r;
  std::vector<Case> cases;
  std::vector<double> want;
  for (double ratio : {30., 100., 300., 1000.})
    for (int i = 0; i < 200; ++i) {
      auto s = setup(r, .6, .5, 0);
      const V l = ref::unit(s.s.n + r.way() * .7);
      const V t = ref::unit(ref::cross(l, r.way())), b = ref::cross(l, t);
      const double size = .05;
      s.c.lamp = record(s.c, {l * (size * ratio), t * (size / 2), b * (size / 2)});
      cases.push_back(s.c);
      want.push_back(ref::share(s.s.n, rounded(s.c)));
    }
  const auto got = run(cases);
  for (int k = 0; k < 4; ++k) {
    Errors e;
    for (int i = 0; i < 200; ++i) e.add(got[200 * k + i].diffuse[3] / want[200 * k + i] - 1);
    std::printf("[lamps] a lamp %d sizes away: light within %.2g of itself\n", k == 0 ? 30 : k == 1 ? 100 : k == 2 ? 300 : 1000, e.most);
    EXPECT_LT(e.most, k < 3 ? 1e-2 : 5e-2);
  }
}

// GGX and the matte part under rectangles, the first against a sum of 400 x 400 slopes. Errors are of the lamp's luminance.
TEST_F(LampsGpu, ARectangleInGgxAgainstBruteForce) {
  Random r;
  struct Row {
    double rough, nv;
  };
  std::vector<Row> rows;
  for (double rough : {.0, .07, .1, .15, .2, .3, .4, .6, .8, 1.})
    for (double nv : {.95, .6, .3, .1, .03}) rows.push_back({rough, nv});
  constexpr int each = 16;
  std::vector<Case> cases;
  std::vector<double> mirrored, matte, whole;
  for (const Row& row : rows)
    for (int i = 0; i < each; ++i) {
      const double metal = i % 2;
      auto s = setup(r, row.nv, row.rough, metal, metal ? .9 : .8);
      // Lamps where the mirror direction ends, some of them cut by the horizon.
      const V m = s.s.n * (2 * ref::dot(s.s.n, s.s.v)) - s.s.v;
      const V l = ref::unit(m + r.way() * (i % 3 == 0 ? .1 : i % 3 == 1 ? .3 : .8));
      const V facing = ref::unit(l + r.way() * .4);
      const V t = ref::unit(ref::cross(facing, r.way())), b = ref::cross(facing, t);
      ref::Rectangle q{l * r.in(1, 4), t * r.in(.15, 1.5), b * r.in(.15, 1.5)};
      if (!q.lights()) q.x = q.x * -1;
      s.c.lamp = record(s.c, q);
      q = rounded(s.c);
      cases.push_back(s.c);
      mirrored.push_back(ref::mirrored(s.s, 400, [&](V w) { return q.holds(w) ? 1. : 0.; }) * ref::bounces(s.s));
      matte.push_back(s.s.diffuse > 0 ? ref::diffuse(s.s, q, 200) : 0);
    }
  const auto got = run(cases);
  std::printf("[lamps] roughness nv | mirrored: rms, most, mean of lamp's luminance | diffuse: rms, most\n");
  for (std::size_t k = 0; k < rows.size(); ++k) {
    Errors e, f;
    for (int i = 0; i < each; ++i) {
      const std::size_t j = k * each + i;
      e.add(got[j].mirrored[0] - mirrored[j]);
      if (i % 2 == 0) f.add(got[j].diffuse[0] - matte[j]);
    }
    std::printf("[lamps] %.2f %.2f | %.4f %.4f %+.4f | %.4f %.4f\n", rows[k].rough, rows[k].nv, e.rms(), e.most, e.sum / e.n,
                f.rms(), f.most);
    // One cosine lobe follows GGX closely where one looks at a surface, and less so along it.
    const double bound = rows[k].nv >= .9 ? .012 : rows[k].nv >= .6 ? .03 : rows[k].nv >= .3 ? .04 : .12;
    EXPECT_LT(e.most, rows[k].rough < .1 && rows[k].nv >= .3 ? .003 : bound) << rows[k].rough << " " << rows[k].nv;
    EXPECT_LT(f.most, .005) << rows[k].rough << " " << rows[k].nv;
  }
}

// What a surface seen flat mirrors of a strip lamp of a studio, 1 by 5 m and up to 4 m off: by how much of that it is off.
TEST_F(LampsGpu, AStripIsMirroredAsItIsAtFlatAngles) {
  constexpr double angles[] = {60, 70, 75, 80, 85, 88}, roughs[] = {.1, .2, .4, .6, .8};
  constexpr const char* places[] = {"opposite", "beside", "behind", "opposite, half set", "beside, half set"};
  constexpr int each = 12;
  constexpr float kBright = 100;
  Random r;
  std::vector<Case> cases;
  std::vector<double> want;
  for (int metal = 0; metal < 2; ++metal)
    for (int place = 0; place < 5; ++place)
      for (const double rough : roughs)
        for (const double angle : angles)
          for (int i = 0; i < each; ++i) {
            auto s = setup(r, std::cos(angle * ref::pi / 180), rough, metal, .8);
            const V n = s.s.n, ahead = ref::unit(n * ref::dot(n, s.s.v) - s.s.v), aside = ref::cross(n, ahead);
            // Round the normal from where a mirror sends the sight; how high its middle stands; and it faces the surface.
            const double turn = (place % 3 == 0 ? r.in(-.25, .25) : place % 3 == 1 ? r.in(1.2, 1.9) : r.in(2.4, 3.1)) * (i % 2 ? 1 : -1);
            const V out = ahead * std::cos(turn) + aside * std::sin(turn), along = ref::cross(n, out);
            const bool upright = i % 4 < 2;
            const double half = upright ? 2.5 : .5, high = place < 3 ? half * r.in(1.02, 1.3) : half * r.in(-.5, .5);
            ref::Rectangle q{out * r.in(1.5, 4) + n * high, along * (upright ? .5 : 2.5), n * half};
            if (!q.lights()) q.x = q.x * -1;
            s.c.lamp = record(s.c, q);
            q = rounded(s.c);
            s.c.lamp.light = {kBright, kBright, kBright};  // what is dark is not walked
            cases.push_back(s.c);
            want.push_back(ref::mirrored(s.s, 400, [&](V w) { return q.holds(w) ? 1. : 0.; }) * ref::bounces(s.s));
          }
  const auto got = run(cases);
  std::size_t j = 0;
  for (int metal = 0; metal < 2; ++metal)
    for (const char* place : places) {
      std::printf("[lamps] %s, %s: what it mirrors in thousandths, off in percent of that, at most by case\n[lamps]   rough", metal ? "metal" : "plastic", place);
      for (const double a : angles) std::printf(" | %14.0f", a);
      for (const double rough : roughs) {
        std::printf("\n[lamps]   %5.1f", rough);
        for (const double angle : angles) {
          double is = 0, off = 0, most = 0;
          for (int i = 0; i < each; ++i, ++j) {
            const double e = got[j].mirrored[0] / kBright - want[j];
            is += want[j], off += e, most = std::abs(e) > std::abs(most) ? e : most;
          }
          std::printf(" | %4.0f %+4.0f %+4.0f", 1e3 * is / each, 100 * off / is, 100 * most / (is / each));
          // What is less than this of a lamp isn't seen beside the matte part, which plastic has; and the integral by ways that the
          // highlight sends has few for what lies far beside a narrow one.
          const double by = std::max(is / each, metal && rough > .3 ? .0004 : .006);
          if (rough < .2 || angle > 85) continue;
          EXPECT_LT(std::abs(off / each), .06 * by) << place << " " << rough << " " << angle;
          EXPECT_LT(std::abs(most), .2 * by) << place << " " << rough << " " << angle;
        }
      }
      std::printf("\n");
    }
}

// A lamp that stands on the plane of the surface, or on a corner in it: an edge lies on the horizon but for rounding.
TEST_F(LampsGpu, ALampThatStandsOnTheFloor) {
  Random r;
  std::vector<Case> cases;
  std::vector<double> want;
  Case known;
  known.base = {1, 1, 1};
  known.lamp.kind = kRectangle, known.lamp.flags = kTwoSided, known.lamp.light = {1, 1, 1};
  known.lamp.at = {1.2048056f, .62908673f, 1.4999999f}, known.lamp.x = {-1, 0, 0}, known.lamp.y = {0, 0, 1.5f};
  cases.push_back(known);
  for (int i = 0; i < 12000; ++i) {
    auto s = setup(r, .7, r.in(0, 1), 0);
    V n = s.s.n, t = ref::unit(ref::cross(n, r.way()));
    if (i % 3 == 0) {  // square to the world: heights that are exact, or one rounding off
      s.c.position = {}, s.c.normal = {0, 0, 1}, s.c.eye = {.6f, 0, .8f};
      n = {0, 0, 1}, t = {1, 0, 0};
    }
    const V b = ref::cross(n, t);
    const double w = r.in(.1, 3), h = r.in(.05, 3);
    ref::Rectangle q{t * r.in(-4, 4) + b * r.in(-4, 4) + n * h, t * w, n * h, true};
    if (i % 3 == 1) {  // on a corner
      const double turn = r.in(.1, 1.4), c = std::cos(turn), k = std::sin(turn);
      q.x = (t * c + n * k) * w, q.y = (n * c - t * k) * h;
      q.c = t * r.in(-4, 4) + b * r.in(-4, 4) + n * (w * k + h * c);
    }
    s.c.lamp = record(s.c, q);
    cases.push_back(s.c);
  }
  for (const Case& c : cases) {
    const auto q = rounded(c);
    want.push_back(std::abs(ref::share(ref::unit(twice(c.normal)), q)));
  }
  EXPECT_NEAR(want[0], .137, .001);
  const auto got = run(cases);
  Errors e;
  for (std::size_t i = 0; i < got.size(); ++i) {
    // The share itself is signed by the lamp's side; the light is not.
    e.add(std::abs(got[i].diffuse[3]) - want[i]);
    EXPECT_GE(got[i].mirrored[0], 0);
  }
  std::printf("[lamps] %zu lamps standing on the floor: share rms %.2g, most %.2g\n", got.size(), e.rms(), e.most);
  EXPECT_LT(e.most, 3e-5);
}

// A lamp of which a little shows above the surface's plane, seen in it.
TEST_F(LampsGpu, ALampThatSetsKeepsItsEdge) {
  std::vector<Case> cases;
  std::vector<double> want;
  const std::vector<double> roughs{0, .1, .2, .4, .8}, shows{.4, .1, .05, .02, .001};
  for (double rough : roughs)
    for (double show : shows) {
      Case c;
      c.metal = 1, c.roughness = float(rough);
      const V to = ref::unit({4, 0, show / 2});
      c.eye = single(V{-to.x, 0, to.z} * 3);
      c.lamp = record(c, {{4, 0, show - 1}, {0, -1, 0}, {0, 0, 1}, true});
      ref::Surface s{{0, 0, 1}, ref::unit(twice(c.eye)), std::max(double(c.roughness) * c.roughness, .002), 1, 0};
      const auto q = rounded(c);
      cases.push_back(c);
      want.push_back(ref::mirrored(s, 1000, [&](V w) { return q.holds(w) ? 1. : 0.; }) * ref::bounces(s));
    }
  const auto got = run(cases);
  for (std::size_t k = 0; k < cases.size(); ++k) {
    std::printf("[lamps] %.3f m of a lamp shows, roughness %.1f: %.4f, by brute force %.4f\n", shows[k % shows.size()],
                roughs[k / shows.size()], got[k].mirrored[0], want[k]);
    if (roughs[k / shows.size()] == 0 && shows[k % shows.size()] >= .05) EXPECT_NEAR(got[k].mirrored[0], want[k], .03);
    if (shows[k % shows.size()] == .001) EXPECT_LT(got[k].mirrored[0], .02);
  }
}

TEST_F(LampsGpu, ASunHasItsWidth) {
  Random r;
  std::vector<Case> cases;
  std::vector<double> want;
  std::vector<double> peak;
  constexpr int each = 24;
  const std::vector<double> angles{.0093, .05, .2}, roughs{0, .1, .2, .4, .8}, views{0, .1, .05, .02};
  for (double angle : angles)
    for (double view : views)
      for (double rough : roughs)
        for (int i = 0; i < each; ++i) {
          const double nv = view > 0 ? view : r.in(.25, 1);
          auto s = setup(r, nv, rough, 1);
          const V m = s.s.n * (2 * ref::dot(s.s.n, s.s.v)) - s.s.v;
          // In the highlight and round it; a third within the disc's width of the horizon.
          V l = ref::unit(m + r.way() * (1.5 * r.in(0, 1) * (s.s.a + angle / 2)));
          if (i % 3 == 2 && view > 0) {
            const V away = ref::unit(m - s.s.n * ref::dot(m, s.s.n) + ref::cross(s.s.n, m) * (r.in(-1, 1) * angle));
            const double up = r.in(-.95, 1) * angle / 2;
            l = away * std::cos(up) + s.s.n * std::sin(up);
          }
          s.c.lamp = directional(single(l), {1, 1, 1}, 1, angle, 1);
          cases.push_back(s.c);
          const double more = ref::bounces(s.s);
          want.push_back(ref::under_disc(s.s, ref::unit(twice(s.c.lamp.at)), angle, 250) * more);
          peak.push_back(std::max(ref::under_disc(s.s, m, angle, 100) * more, want.back()));
        }
  const auto got = run(cases);
  std::size_t j = 0;
  for (double angle : angles)
    for (double view : views)
      for (double rough : roughs) {
        Errors e;
        for (int i = 0; i < each; ++i, ++j) e.add((got[j].mirrored[0] - want[j]) / peak[j]);
        std::printf("[lamps] a sun %.4f wide, nv %s, roughness %.1f: highlight rms %.4f, most %.4f of its middle\n", angle,
                    view > 0 ? std::to_string(view).substr(0, 4).c_str() : "0.25 to 1", rough, e.rms(), e.most);
        // The real sun is right everywhere. A disc many times wider that the horizon cuts is not (lamps.slang says where).
        const double bound = angle < .01 ? .03 : angle < .1 ? (view == .02 ? .3 : .06) : view == 0 ? .06 : view == .1 ? .25 : 1.05;
        EXPECT_LT(e.most, bound);
      }
  // Rough enough, it is the direction's highlight.
  cases.clear();
  for (int i = 0; i < 400; ++i) {
    auto s = setup(r, r.in(.1, 1), r.in(.5, 1), 0);
    const V l = ref::unit(s.s.n + r.way() * .8);
    for (double angle : {0., .0093}) {
      s.c.lamp = directional(single(l), {1, 1, 1}, 1, angle, 1);
      cases.push_back(s.c);
    }
  }
  const auto both = run(cases);
  Errors same;
  for (std::size_t i = 0; i < both.size(); i += 2) {
    const double a = both[i].diffuse[0] + both[i].mirrored[0], b = both[i + 1].diffuse[0] + both[i + 1].mirrored[0];
    same.add(b / a - 1);
  }
  EXPECT_LT(same.most, 2e-3);
}

// What a perfect mirror, polished or rough, sends to one eye of suns summed over the whole sky: all, and never more.
TEST_F(LampsGpu, NoSunMakesLight) {
  constexpr int up = 90, round = 45;
  for (double angle : {.0093, .05, .2})
    for (double rough : {0., .1, .3})
      for (double nv : {.5, .1, .05, .02, .005}) {
        Case c;
        c.metal = 1, c.roughness = float(rough);
        c.eye = single({std::sqrt(1 - nv * nv), 0, nv});
        const double a = std::max(rough * rough, .002);
        // Steps that grow away from the mirror direction.
        auto place = [](double t, double fine, double most, int n) {
          const double k = std::asinh(most / fine);
          return std::pair{fine * std::sinh(t * k), fine * std::cosh(t * k) * k * 2 / n};
        };
        std::vector<Case> cases;
        std::vector<double> weight;
        for (int i = 0; i < up; ++i)
          for (int j = 0; j < round; ++j) {
            const auto [rise, dr] = place((i + .5) / up * 2 - 1, a + angle / 2, ref::pi / 2, up);
            const auto [turn, dt] = place((j + .5) / round, std::max(2 * a * std::max(nv, a), 1e-4) + angle / 2, ref::pi, 2 * round);
            const double e = std::asin(nv) + rise;
            if (e < -angle / 2 || e > ref::pi / 2) continue;
            c.lamp = directional(single({-std::cos(e) * std::cos(turn), std::cos(e) * std::sin(turn), std::sin(e)}), {1, 1, 1}, 1, angle, 1);
            cases.push_back(c);
            weight.push_back(2 * dr * dt * std::cos(e));
          }
        const auto got = run(cases);
        double sum = 0;
        for (std::size_t i = 0; i < got.size(); ++i) sum += got[i].mirrored[0] * weight[i];
        std::printf("[lamps] suns %.4f wide all over the sky, roughness %.1f, nv %.3f: %.4f comes back\n", angle, rough, nv, sum);
        // A disc much wider than the real sun is a little off at views along the surface (lamps.slang says where).
        EXPECT_LT(sum, angle < .01 ? 1.015 : 1.06);
        if (angle < .01) EXPECT_GT(sum, .96);
      }
}

TEST_F(LampsGpu, AWidthTakesInTheNormalsOfItsPixel) {
  const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
  const std::vector<std::pair<Vec3, Vec3>> bends{{{}, {}}, {{nan, 0, 0}, {}}, {{}, {0, nan, nan}}, {{.02f, .01f, 0}, {0, .03f, 0}},
                                                 {{2, 0, 0}, {0, 2, 0}}, {{inf, 0, 0}, {}}};
  std::vector<Case> cases;
  for (float rough : {0.f, .1f, .37f, .9f, 1.f})
    for (const auto& [x, y] : bends) {
      Case c;
      c.roughness = rough;
      c.lamp = even({1, 1, 1}, 1);
      c.lamp.x = x, c.lamp.y = y;
      c.lamp.at = {.1f, .05f, 0};  // what a normal image's smaller copy averaged, and an author's spread
      cases.push_back(c);
    }
  const auto got = run(cases);
  for (std::size_t i = 0; i < cases.size(); ++i) {
    const float wide = got[i].total[0], was = got[i].total[1];
    const std::size_t k = i % bends.size();
    if (k < 3) EXPECT_EQ(std::bit_cast<U>(wide), std::bit_cast<U>(was)) << i;  // flat, or not a number: as it was
    const double spread = k == 3 ? (.02 * .02 + .01 * .01 + .03 * .03) / ref::pi : .18;
    if (k >= 3) EXPECT_NEAR(wide, std::sqrt(std::min(double(was) * was + spread, 1.)), 1e-6) << i;
    // The image shares the one limit with the bend; the author's comes on top.
    const double both = (k == 0 ? .1 : k == 3 ? spread + .1 : .18) + .05;
    if (k == 0 || k >= 3) EXPECT_NEAR(got[i].total[2], std::sqrt(std::min(double(was) * was + both, 1.)), 1e-6) << i;
  }
  // A normal that looks away from the viewer comes back to where it is just seen; one that looks at it stays.
  Random r;
  cases.clear();
  for (int i = 0; i < 500; ++i) {
    cases.push_back(setup(r, .5, .5, 0).c);
    cases.back().lamp = even({1, 1, 1}, 1);
    const V v = ref::unit(twice(cases.back().eye) - twice(cases.back().position));
    cases.back().lamp.at = single(i % 50 == 0 ? v * -1 : r.way());
  }
  const auto bent = run(cases);
  for (std::size_t i = 0; i < bent.size(); ++i) {
    const double c = ref::dot(twice(cases[i].lamp.at), ref::unit(twice(cases[i].eye) - twice(cases[i].position)));
    EXPECT_NEAR(bent[i].total[3], i % 50 == 0 ? 1 : std::max(c, .01), 1e-4) << i;
  }
}

TEST_F(LampsGpu, ASkyByHeight) {
  Random r;
  const ref::Sky sky{.9, 1.6, .25};
  std::vector<Case> cases;
  std::vector<double> even, mirror;
  std::vector<double> roughs;
  for (double rough : {0., .1, .3, .6, 1.})
    for (int i = 0; i < 60; ++i) {
      auto s = setup(r, r.in(.1, 1), rough, i % 2);
      s.c.lamp = light::sky({.9f, .9f, .9f}, {1.6f, 1.6f, 1.6f}, {.25f, .25f, .25f}, 1);
      cases.push_back(s.c);
      even.push_back(ref::matte(s.s) * sky.even(s.s.n.z));
      mirror.push_back(ref::mirrored(s.s, 200, sky) * ref::bounces(s.s));
      roughs.push_back(rough);
    }
  const auto got = run(cases);
  for (std::size_t k = 0; k < cases.size(); k += 60) {
    Errors e, f;
    for (int i = 0; i < 60; ++i) {
      e.add(got[k + i].mirrored[0] - mirror[k + i]);
      if (i % 2 == 0) f.add(got[k + i].diffuse[0] - even[k + i]);
    }
    std::printf("[lamps] sky, roughness %.1f: mirrored rms %.4f, most %.4f; diffuse most %.4f\n", roughs[k], e.rms(), e.most, f.most);
    // Most of it at views along the surface, across a step from 0.25 to 1.6 at the horizon.
    EXPECT_LT(e.most, .12);
    EXPECT_LT(f.most, .005);
  }
}

// In light of one from every side a white surface is white, at every angle and roughness: under a sky and in an even light.
// A matte one is given what the first bounce leaves, and mirrors a little of the later ones besides.
TEST_F(LampsGpu, AWhiteRoomStaysWhite) {
  Random r;
  std::vector<Case> cases;
  const auto sky = light::sky({1, 1, 1}, {1, 1, 1}, {1, 1, 1}, 1), all = even({1, 1, 1}, 1);
  for (int i = 0; i < 8000; ++i) {
    auto s = setup(r, std::pow(r.in(.01, 1), 2), i % 9 == 0 ? 1 : r.in(0, 1), i % 2);
    s.c.lamp = i % 4 < 2 ? sky : all;
    cases.push_back(s.c);
  }
  const auto got = run(cases);
  Errors by[4];
  for (std::size_t i = 0; i < got.size(); ++i) by[i % 4].add(got[i].diffuse[0] + got[i].mirrored[0] - 1);
  std::printf("[lamps] white room, off one at most: under a sky matte %.4f, metal %.4f; in an even light matte %.4f, metal %.5f\n",
              by[0].most, by[1].most, by[2].most, by[3].most);
  for (int k = 0; k < 4; ++k) EXPECT_LT(by[k].most, k % 2 ? 1e-5 : 5e-3) << k;
}

// How much a surface mirrors, by its closed form, against the integral of the same model.
TEST_F(LampsGpu, WhatIsMirroredIsTheLobesAlbedo) {
  Random r;
  std::vector<Case> cases;
  std::vector<std::pair<double, double>> want;
  constexpr int angles = 40, widths = 20;
  for (double base : {0., .5, 1.})  // of a metal, so f0 itself
    for (int j = 0; j <= widths; ++j)
      for (int i = 0; i <= angles; ++i) {
        auto s = setup(r, std::max(std::pow(double(i) / angles, 2), .002), double(j) / widths, 1, base);
        s.c.lamp = even({1, 1, 1}, 1);
        cases.push_back(s.c);
        ref::Surface whole = s.s;
        whole.f0 = 1;
        const auto all = [](V) { return 1.; };
        want.push_back({ref::mirrored(s.s, 300, all), 1 / ref::mirrored(whole, 300, all)});
      }
  const auto got = run(cases);
  Errors once, more;
  for (std::size_t i = 0; i < got.size(); ++i) {
    once.add(got[i].bounces[1] - want[i].first), more.add(got[i].bounces[2] / want[i].second - 1);
    EXPECT_FLOAT_EQ(got[i].mirrored[0], got[i].bounces[0] * got[i].bounces[1]);
  }
  std::printf("[lamps] in an even light, against the integral: one bounce rms %.4f, most %.4f; what the others multiply it by rms %.4f, most %.4f of itself\n",
              once.rms(), once.most, more.rms(), more.most);
  EXPECT_LT(once.most, .005);
  EXPECT_LT(more.most, .006);
}

TEST_F(LampsGpu, UnitsAreTrue) {
  // 1000 lux on a grey card at ev100 = 8, seen at 45 degrees, by each lamp that can give them.
  constexpr double lux = 1000, grey = .18;
  const double e = exposure(8);
  Case c;
  c.base = {float(grey), float(grey), float(grey)};
  c.roughness = 1;
  c.eye = {1, 0, 1};
  std::vector<Case> cases(5, c);
  const Vec3 up{0, 0, 1}, white{1, 1, 1};
  cases[0].lamp = directional(up, white, lux, 0, e);
  cases[1].lamp = directional(up, white, lux, .0093, e);
  // Over the card at 5 m: a small rectangle gives lumens / (pi d^2), a ball lumens / (4 pi d^2).
  const Matrix place{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 5, 1};
  cases[2].lamp = rectangle(place, .1, .05, false, white, lux * ref::pi * 25, e);
  cases[3].lamp = light::sphere({0, 0, 5}, .02, white, lux * 4 * ref::pi * 25, e);
  cases[4].lamp = window(up, .02, .03, white, lux, e);
  ref::Surface s{{0, 0, 1}, ref::unit({1, 0, 1}), 1, .04, grey};
  const double once = ref::answer(s, {0, 0, 1}), matte = ref::matte(s) / ref::pi;
  const double more = ref::bounces(s);
  const auto got = run(cases);
  for (std::size_t i = 0; i < cases.size(); ++i) {
    EXPECT_NEAR(got[i].diffuse[0] / (matte * lux * e), 1, 2e-3) << i;
    // The card as a photographer's light meter has it: grey lux / pi, but for what the first bounce mirrors.
    EXPECT_NEAR(got[i].diffuse[0] / (grey * lux / ref::pi * e), .984, .002) << i;
    EXPECT_NEAR(got[i].mirrored[0] / (once * more * lux * e), 1, i == 2 || i == 4 ? .15 : 2e-3) << i;
  }

  // A large window far away gives a surface that faces it the lux that it states, and stands upright, whatever its way.
  for (const auto& [wide, high] : {std::pair{.3, .44}, {.12, .59}, {2.8, 1.}}) {
    const Vec3 to = single(ref::unit({.4, -.6, .5}));
    Case f = c;
    f.normal = to, f.eye = {to[0] * 3, to[1] * 3, to[2] * 3}, f.lamp = window(to, wide, high, white, lux, e);
    EXPECT_NEAR(run({f})[0].diffuse[0] / (run({[&] { auto g = f; g.lamp = directional(to, white, lux, 0, e); return g; }()})[0].diffuse[0]), 1, .02) << wide;
    EXPECT_NEAR(f.lamp.x[2], 0, 1e-3 * kFarOff) << wide;
    EXPECT_GT(f.lamp.y[2], 0) << wide;
  }

  // A ball without a radius is a point: the same light, and none, not a fault, from behind, level or on the spot.
  cases.assign(5, c);
  cases[0].lamp = light::sphere({0, 0, 5}, 0, white, lux * 4 * ref::pi * 25, e);
  cases[1].lamp = light::sphere({0, 0, -5}, 0, white, lux, e);
  cases[2].lamp = light::sphere({5, 0, 0}, 0, white, lux, e);
  cases[3].lamp = light::sphere({0, 0, 0}, 0, white, 0, e);
  cases[4].lamp = light::sphere({0, 0, -5}, .02, white, lux, e);
  const auto points = run(cases);
  EXPECT_NEAR(points[0].diffuse[0] / (matte * lux * e), 1, 2e-3);
  EXPECT_NEAR(points[0].mirrored[0] / (once * more * lux * e), 1, 2e-3);
  for (int i : {1, 2, 4}) EXPECT_LT(points[i].diffuse[0] + points[i].mirrored[0], 1e-5) << i;
  for (const auto& p : points) EXPECT_TRUE(std::isfinite(p.diffuse[0]) && std::isfinite(p.mirrored[0]));

  // Records: a place that scales makes a larger lamp of the same power, one that mirrors shines the same way, and two
  // sides share the lumens.
  Matrix twice_as_wide = place, mirrored = place;
  twice_as_wide[0] = 2;
  mirrored[0] = -1;
  const auto one = rectangle(place, 2, 1, false, white, 100, 1), wide = rectangle(twice_as_wide, 2, 1, false, white, 100, 1);
  const auto both = rectangle(place, 2, 1, true, white, 100, 1), turned = rectangle(mirrored, 2, 1, false, white, 100, 1);
  EXPECT_NEAR(one.light[0], 100 / (ref::pi * 2), 1e-5);
  EXPECT_NEAR(wide.light[0], one.light[0] / 2, 1e-5);
  EXPECT_NEAR(both.light[0], one.light[0] / 2, 1e-5);
  EXPECT_GT(ref::cross(twice(turned.x), twice(turned.y)).z, 0);
  EXPECT_EQ(rectangle(place, 0, 1, false, white, 100, 1).light, (Vec3{}));
  cases.assign(4, c);
  Matrix away = place;  // turned about: its back to the card
  away[5] = away[10] = -1;
  cases[0].lamp = one, cases[1].lamp = rectangle(away, 2, 1, false, white, 100, 1);
  cases[2].lamp = both, cases[3].lamp = rectangle(away, 2, 1, true, white, 100, 1);
  const auto sides = run(cases);
  EXPECT_GT(sides[0].diffuse[0], 0);
  EXPECT_EQ(sides[1].diffuse[0], 0);
  EXPECT_EQ(sides[1].mirrored[0], 0);
  EXPECT_FLOAT_EQ(sides[2].diffuse[0], sides[0].diffuse[0] / 2);
  EXPECT_NEAR(sides[3].diffuse[0], sides[2].diffuse[0], 1e-7);
}

// A ball of any size, from any side, against sums over the ways to it: the matte part to a float's digits, the mirrored one
// as near as the lobe is that stands for it; and where the surface cuts it.
TEST_F(LampsGpu, ABallIsTheSumOverWhatIsSeenOfIt) {
  std::vector<Case> cases;
  std::vector<std::array<double, 3>> want;  // matte, mirrored, and what that would be in all
  for (const double sine : {.02, .1, .3, .5, .8, .98})
    for (const double up : {-.5, -.05, .05, .4, .9})
      for (const double nv : {.95, .5, .2})
        for (const double rough : {.2, .5, .8}) {
          if (up < -sine) continue;
          const ref::V l = ref::unit({-std::sqrt(1 - up * up), .2 * std::sqrt(1 - up * up), up});
          const ref::V v{std::sqrt(1 - nv * nv), 0, nv};
          Case c;
          c.base = {.5f, .5f, .5f}, c.roughness = float(rough), c.metal = .5f;
          c.eye = {float(v.x), float(v.y), float(v.z)};
          c.lamp = light::ball({float(2 * l.x), float(2 * l.y), float(2 * l.z)}, 2 * sine, {}, 2 * ref::pi, 0, {1, 1, 1}, 4 * ref::pi * 4 * sine * sine / ref::pi * 1, 1);  // a luminance of 1 / pi... seen as sine^2 / pi lux
          cases.push_back(c);
          const ref::Surface s{{0, 0, 1}, v, std::max(rough * rough, .002), .04 * .5 + .25, .25};
          const double cosine = std::sqrt(1 - sine * sine);
          const ref::V a = ref::across(l), b = ref::cross(l, a);
          double diffuse = 0;
          constexpr int n = 256;
          for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) {
              const double k = 1 - (i + .5) / n * (1 - cosine), side = std::sqrt(1 - k * k), turn = 2 * ref::pi * (j + .5) / n;
              diffuse += std::max((l * k + a * (side * std::cos(turn)) + b * (side * std::sin(turn))).z, 0.);
            }
          diffuse *= 2 * ref::pi * (1 - cosine) / n / n;  // of a radiance of one
          const double back = ref::mirrored(s, 400, [&](ref::V w) { return ref::dot(w, l) >= cosine ? 1. : 0.; });
          want.push_back({diffuse / ref::pi * ref::matte(s), back * ref::bounces(s), ref::mirrored(s, 100, [](ref::V) { return 1.; }) * ref::bounces(s)});
        }
  const auto got = run(cases);
  Errors matte, mirrored;
  for (std::size_t i = 0; i < cases.size(); ++i) {
    const double radiance = 1 / ref::pi / ref::pi;  // of the lumens above
    ASSERT_TRUE(std::isfinite(got[i].diffuse[0]) && std::isfinite(got[i].mirrored[0])) << i;
    matte.add(got[i].diffuse[0] / radiance - want[i][0]);
    mirrored.add((got[i].mirrored[0] / radiance - want[i][1]) / want[i][2]);
  }
  std::printf("[lamps] %zu balls of any size: matte rms %.5f, most %.5f; mirrored rms %.4f, most %.4f of what the lobe mirrors of light from all sides\n", cases.size(), matte.rms(), matte.most, mirrored.rms(), mirrored.most);
  EXPECT_LT(matte.most, 6e-4);
  EXPECT_LT(mirrored.rms(), .01);
  EXPECT_LT(mirrored.most, .04);
}

// Its cone: whole inside, nothing past the rim, half way there by the cosine; every way without one, straight behind it too.
TEST_F(LampsGpu, AConeLetsOutWhatIsInIt) {
  Case c;
  c.base = {1, 1, 1}, c.roughness = 1, c.eye = {0, 0, 9};
  const auto lit = [&](double angle, double softness, double at) {  // seen `at` radians off its axis, which goes along -z
    Case k = c;
    const float s = float(std::sin(at)), z = float(std::cos(at));
    k.lamp = light::ball({s, 0, z}, 0, {0, 0, -1}, angle, softness, {1, 1, 1}, 4 * ref::pi, 1);
    k.normal = {s, 0, z};
    k.eye = {2 * s + .01f, 0, 2 * z};
    return k;
  };
  const double wide = 1.2;
  std::vector<Case> cases{lit(2 * ref::pi, 0, 0), lit(2 * ref::pi, 0, 2.9), lit(2 * ref::pi, 0, ref::pi), lit(wide, 0, .59), lit(wide, 0, .61),
                          lit(wide, .5, .29), lit(wide, .5, .61), lit(wide, .5, std::acos((std::cos(.3) + std::cos(.6)) / 2)), lit(2 * ref::pi, 1, 0), lit(2 * ref::pi, 1, ref::pi / 2), lit(1e-3, .5, 2.4e-4), lit(1e-3, .5, 6e-4)};
  const double want[]{1, 1, 1, 1, 0, 1, 0, .5, 1, .5, 1, 0};
  const auto got = run(cases);
  for (std::size_t i = 0; i < cases.size(); ++i) EXPECT_NEAR(got[i].diffuse[0] / got[0].diffuse[0], want[i], 2e-3) << i;
}

// ---- on request ----------------------------------------------------------------------------------------------------

struct Ball {
  Vec3 middle;
  float radius;
  Vec3 base;
  float roughness, metal, corner, pad0 = 0, pad1 = 0;
};
static_assert(sizeof(Ball) == 48);

LampRecord facing(V at, V to, double w, double h, Vec3 colour, double lumens) {
const V z = ref::unit(at - to), x = ref::unit(ref::cross({0, 0, 1}, z)), y = ref::cross(z, x);
  const Matrix m{float(x.x), float(x.y), float(x.z), 0, float(y.x), float(y.y), float(y.z), 0,
                 float(z.x), float(z.y), float(z.z), 0, float(at.x), float(at.y), float(at.z), 1};
    return rectangle(m, w, h, false, colour, lumens, 1);
}

std::array<LampRecord, 3> softboxes() {
  // A large one overhead behind, a tall one left, a low strip right that the floor's horizon cuts from below.
  return {facing({1, 3.5, 5}, {0, 0, .5}, 4, 1.6, {1, .97, .92}, 90), facing({-5, -1.5, 2.2}, {0, 0, .8}, 1.2, 3, {.75, .87, 1}, 60),
          facing({4.6, .5, .2}, {0, 0, .3}, 3, 1.4, {1, .8, .6}, 25)};
}

// PALLADION_LAMP_PICTURE=<directory>: lamps.rgba32f and by-rays.rgba32f (and of the other scenes), 1280 x 720 floats in display order.
TEST(LampsPicture, BesideBruteForce) {
  const char* to = std::getenv("PALLADION_LAMP_PICTURE");
  if (!to) GTEST_SKIP() << "PALLADION_LAMP_PICTURE is not set";
  const char* rays = std::getenv("PALLADION_LAMP_RAYS");
  PLD_GPU_OPEN(d, tk::options());
  auto pipe = pipeline(*d, "csPicture");
  constexpr U w = 1280, h = 720, band = 24;
  std::vector<Ball> balls;
  const Vec3 steel{.8f, .8f, .82f}, gold{1, .72f, .32f}, clay{.75f, .25f, .18f}, white{.85f, .85f, .85f};
  const float rough[] = {.05f, .15f, .3f, .5f, .8f};
  for (int i = 0; i < 5; ++i) {
    const float x = -3.1f + 1.55f * float(i);
    balls.push_back({{x, 1.2f, .7f}, .7f, i % 2 ? gold : steel, rough[i], 1, 0});
    balls.push_back({{x + .1f, -.9f, .5f}, .5f, i % 2 ? white : clay, rough[i], 0, 0});
  }
  balls.push_back({{.0f, -2.6f, .42f}, .42f, steel, .2f, 1, .12f});
  balls.push_back({{1.6f, -2.5f, .42f}, .42f, clay, .35f, 0, .12f});
  const auto boxes = softboxes();
  struct Scene {
    std::string name;
    U floor;
    std::vector<LampRecord> lamps;
  };
  const std::vector<Scene> scenes{
      {"", 0, {boxes.begin(), boxes.end()}},
      {"-metal-floor", 1, {boxes.begin(), boxes.end()}},
      // Behind the balls, its lower edge on the floor.
      {"-standing", 0, {facing({-.6, 3.4, 1}, {-.6, 0, 1}, 4.4, 2, {1, .95, .88}, 60)}},
      // Nine degrees up, ahead: seen in the floor at a sine of 0.16 and less.
      {"-low-sun", 2, {directional(single(ref::unit({0, std::cos(.16), std::sin(.16)})), {1, .85, .65}, .6, .0093, 1)}}};
  for (const auto& [name, floor, lamps] : scenes)
    for (U samples : {0u, U(rays ? std::atoi(rays) : 512)}) {
      std::vector<Four> picture(w * h);
      const U lamp_count = U(lamps.size()), kind = floor;
      const std::span<const LampRecord> lit(lamps);
      for (U y = 0; y < h; y += band) {
        std::vector<Four> part(w * h);
        compute(*d,
                {scratch(part.size() * 16), stream(std::span<const Ball>(balls)), stream(lit), stream(lobe_table())},
                part.data(), [&](gpu::PassEncoder& e) {
                  const struct {
                    std::uint64_t pixels, balls, lamps, lobes;
                    U w, h, from, to, ball_count, lamp_count, samples, floor;
                  } push{e.address(0), e.address(1), e.address(2), e.address(3), w, h, y, y + band, U(balls.size()), lamp_count, samples, kind};
                  e.dispatch(pipe.get(), &push, sizeof push, w / 8, band / 8);
                });
        ASSERT_FALSE(HasFatalFailure());
        std::copy_n(part.begin() + y * w, band * w, picture.begin() + y * w);
      }
      const auto file = std::string(to) + (samples ? "/by-rays" : "/lamps") + name + ".rgba32f";
      std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(picture.data()), std::streamsize(picture.size() * 16));
    }
  pipe.reset();
}

// PALLADION_LAMP_TIME=1, without validation and under the measuring lock: what lamps cost a frame, over that of none.
TEST(LampsTime, PerLamp) {
  if (!std::getenv("PALLADION_LAMP_TIME")) GTEST_SKIP() << "PALLADION_LAMP_TIME is not set";
  auto o = tk::options();
  o.submissionTiming = true;
  PLD_GPU_OPEN(d, o);
  ASSERT_TRUE(tk::unvalidated(*d));
  const auto boxes = softboxes();
  LampRecord sun = directional(single(ref::unit({.3, -.5, .8})), {1, 1, 1}, 3, .0093, 1), plain = sun;
  plain.kind = kDirectional;
  const auto dome = light::sky({.4f, .6f, 1}, {.9f, .9f, .9f}, {.2f, .18f, .15f}, 1);
  struct Row {
    const char *entry, *what;
    std::vector<LampRecord> lamps;
    U metal;
  };
  const std::vector<Row> rows{
      {"csCostDirectional", "nothing", {}, 2},         {"csCostDirectional", "1 directional", {plain}, 2},
      {"csCostDirectional", "4 directional", {plain, plain, plain, plain}, 2}, {"csCostSun", "1 sun", {sun}, 2},
      {"csCostSun", "4 suns", {sun, sun, sun, sun}, 2}, {"csCostRectangle", "the lobe alone", {}, 2},
      {"csCostRectangle", "1 rectangle", {boxes[0]}, 2}, {"csCostRectangle", "3 rectangles", {boxes[0], boxes[1], boxes[2]}, 2},
      {"csCostRectangle", "3 rectangles, matte", {boxes[0], boxes[1], boxes[2]}, 0},
      {"csCostRectangle", "3 rectangles, metal", {boxes[0], boxes[1], boxes[2]}, 1}, {"csCostSky", "a sky", {dome}, 2},
      {"csCostAll", "3 rectangles and a sky, any kind", {boxes[0], boxes[1], boxes[2], dome}, 2}};
  for (auto [w, h] : {std::pair{1920u, 1080u}, std::pair{3840u, 2160u}})
    for (const Row& row : rows) {
      auto pipe = pipeline(*d, row.entry);
      std::vector<LampRecord> lamps = row.lamps;
      if (lamps.empty()) lamps.emplace_back();
      std::vector<double> ms;
      for (int k = 0; k < 24; ++k) {
        std::uint64_t ns = 0;
        compute(*d, {scratch(std::uint64_t(w) * h * 8), stream(std::span<const LampRecord>(lamps)), stream(lobe_table())}, nullptr,
                [&](gpu::PassEncoder& e) {
                  const struct {
                    std::uint64_t pixels, lamps, lobes;
                    U w, h, count, metal;
                  } push{e.address(0), e.address(1), e.address(2), w, h, U(row.lamps.size()), row.metal};
                  e.dispatch(pipe.get(), &push, sizeof push, w / 8, h / 8);
                }, &ns);
        ms.push_back(double(ns) * 1e-6);
      }
      std::sort(ms.begin(), ms.end());
      std::printf("[lamps] %ux%u %s: %.3f ms (best), %.3f (middle), %s\n", w, h, row.what, ms.front(), ms[ms.size() / 2],
                  tk::validationTag(*d).c_str());
    }
}

}  // namespace
}  // namespace palladion::render::light
