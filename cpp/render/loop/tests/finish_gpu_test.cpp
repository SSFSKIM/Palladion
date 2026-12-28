// The finish on a GPU (finish.h): against its reference; its fused forms' bytes against the stored finish coded after it; and
// what is asked of the picture: a glow that stays steady under a light that moves by parts of a pixel, no bands in it, no jump
// from a finish of nothing, white text that stays white over a flame.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>

#include "finish_world.h"

namespace palladion::render::loop {
namespace {

using namespace graph;
using namespace test;
namespace tk = gpu::testkit;
using reference::Light;
using reference::Rgb3;
using U = std::uint32_t;

U hash(U x) {
  x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu;
  return x ^ x >> 16;
}
double unit(U x) { return hash(x) / 4294967296.0; }

// Darks, a ramp to white, colours, noise, small and large lights far above white, and colours outside sRGB.
Light picture(U width, U height) {
  Light l(width, height);
  for (U y = 0; y < height; ++y)
    for (U x = 0; x < width; ++x) {
      const double u = (x + 0.5) / width, v = (y + 0.5) / height, n = unit(y * 7919 + x);
      Rgb3 p{u * u * (0.7 + 0.3 * n), u * v, 0.02 + 0.5 * v * v};
      if (hash(y * 131071 + x + 9) % 97 == 0) p = {40 * n, 30 * n * u, 9 * n};
      if (std::hypot(u - 0.7, (v - 0.3) * height / width) < 0.12) p = {14, 8 + 4 * n, 3};
      if (x < 3) p = {1.3, -0.08, 0.2};
      if (x >= 3 && x < 9) p = {0.9, -0.1, 0.15};
      if (y < 2) p = {0, 0, 0};
      l.at(x, y) = p;
    }
  reference::round_to_halves(l);
  return l;
}
// Premultiplied codes: nothing, a caption's white, half of it, light that is added.
std::vector<U> overlay(U width, U height) {
  std::vector<U> w;
  for (U y = 0; y < height; ++y)
    for (U x = 0; x < width; ++x) {
      std::array<double, 4> o{};
      switch ((x / 5 + y / 7) % 6) {
        case 1: o = {1, 1, 1, 1}; break;
        case 2: o = {0.4, 0.1, 0.3, 0.5}; break;
        case 3: o = {0.5, 0.3, 0.1, 0}; break;
        default: break;
      }
      w.push_back(reference::half_bits(o[0]) | reference::half_bits(o[1]) << 16);
      w.push_back(reference::half_bits(o[2]) | reference::half_bits(o[3]) << 16);
      w.push_back(0), w.push_back(0);
    }
  return w;
}
Finish everything() {
  Finish f;
  f.bloom = 0.28f, f.bloom_from = 1.35f, f.halation = 0.16f;
  f.vignette = 0.724f, f.contrast = 1.22f, f.pivot = 0.92f, f.saturation = 1.05f;
  f.shadows = {0.01f, -0.004f, 0.02f}, f.lights = {0.02f, 0.01f, -0.02f};
  f.grain = 0.007f;
  return f;
}

Light light_of(const std::vector<std::uint8_t>& bytes, U width, U height) {
  Light l(width, height);
  std::vector<float> v(bytes.size() / 4);
  std::memcpy(v.data(), bytes.data(), bytes.size());
  for (std::size_t i = 0; i < l.px.size() && 4 * i + 3 < v.size(); ++i) l.px[i] = {v[4 * i], v[4 * i + 1], v[4 * i + 2]};
  return l;
}
struct Most {
  double codes = 0;
  std::size_t at = 0;
};
// The largest difference in what is shown, in codes of 8 bits, light above white by the same curve.
// `held`: a channel below 0 counts as 0, as an output of sRGB's primaries shows it.
Most most(const Light& a, const Light& b, bool held = false) {
  Most m;
  for (std::size_t i = 0; i < a.px.size(); ++i)
    for (std::size_t c = 0; c < 3; ++c) {
      const auto code = [&](double x) { return reference::encode(held ? std::max(x, 0.) : x); };
      const double d = std::abs(code(a.px[i][c]) - code(b.px[i][c])) * 255;
      if (std::isnan(d)) return {d, i};
      if (d > m.codes) m = {d, i};
    }
  return m;
}
constexpr FinishOutputs kLightOut{.light = true};

struct World {
  gpu::Device& dev;
  std::map<int, std::unique_ptr<FinishRun>> runs;
  FinishRun& of(const FinishOutputs& o, bool joined = false) {
    auto& r = runs[o.light | o.one_plane << 1 | o.wide << 2 | joined << 3 | int(o.fixed) << 4];
    if (!r) r = std::make_unique<FinishRun>(dev, o, joined);
    return *r;
  }
  Light light(const FinishShot& s, const FinishRun::Options& how) {
    return light_of(of(kLightOut, !s.records.empty())(s, OutputKind::Rgba8, how), s.light->width, s.light->height);
  }
  Light light(const FinishShot& s) { return light(s, {}); }
};

TEST(FinishGpu, EqualsItsReference) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  struct Case {
    U width, height;
    ir::OutputTransform output;
    bool given, fixed;
  };
  const ir::OutputTransform kAll[] = {ir::OutputTransform::Srgb, ir::OutputTransform::Rec709, ir::OutputTransform::DisplayP3, ir::OutputTransform::Pq};
  for (const Case& c : {Case{161, 97, kAll[0], false, true}, Case{200, 300, kAll[2], true, false}, Case{131, 1080, kAll[3], true, true}, Case{90, 2161, kAll[1], false, true}}) {
    const Light l = picture(c.width, c.height);
    FinishShot s;
    s.light = &l;
    s.finish = everything();
    s.finish.contrast_color = c.width == 161 ? 0.f : c.width == 131 ? 0.35f : 1.f;
    s.frame = {.grain_seed = finish_seed(12345), .output = c.output, .bits = c.output == ir::OutputTransform::Srgb ? 8u : 10u};
    s.prepare();
    const auto records = reference::records_of(c.width, c.height, reference::glowing(l, s.finish.bloom_from));
    if (c.given) s.records = records;
    if (c.fixed) s.fixed = overlay(c.width, c.height);
    const Light glow = reference::glow_gridded(c.width, c.height, records, s.finish.bloom, s.finish.halation);
    const Light want = reference::finished(l, glow, s.fixed, s.finish, s.frame), got = w.light(s);
    const Most m = most(want, got);
    std::printf("[finish] %ux%u %s: %.3f of 255 at most, at (%zu, %zu)\n", c.width, c.height, std::string(ir::name(c.output)).c_str(), m.codes, m.at % c.width, m.at / c.width);
    EXPECT_LE(m.codes, 0.6) << want.px[m.at][0] << " " << want.px[m.at][1] << " " << want.px[m.at][2] << " | " << got.px[m.at][0] << " " << got.px[m.at][1] << " " << got.px[m.at][2];
    // An author's effects between its halves: the picture stored once more, and nothing else.
    s.halves = true;
    const Light twice = w.light(s);
    const Most h = most(got, twice, c.output == ir::OutputTransform::Rec709);
    std::printf("[finish]   in two halves: %.3f, at (%zu, %zu): %g %g %g | %g %g %g\n", h.codes, h.at % c.width, h.at / c.width, got.px[h.at][0], got.px[h.at][1], got.px[h.at][2], twice.px[h.at][0], twice.px[h.at][1], twice.px[h.at][2]);
    // A channel below 0 is 0 as soon as another passes white, by a hair here: grain then shows on it.
    EXPECT_LE(h.codes, c.output == ir::OutputTransform::Rec709 ? 2.0 : 1.0);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Every half from 0 to 1 as a grey: whatever share of the contrast goes to colours, it has none to give to.
TEST(FinishGpu, AGreyIsAGreyAtEveryShare) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  Light l(160, 96);
  for (U i = 0; i < l.px.size(); ++i) l.px[i].fill(reference::half_value(i));
  FinishShot s;
  s.light = &l;
  s.finish.contrast = 1.175f, s.finish.pivot = 0.214f, s.finish.saturation = 1.075f;
  s.frame.bits = 24;
  s.prepare();
  const Light by_channels = w.light(s);
  for (const float share : {0.f, 0.35f}) {
    s.finish.contrast_color = share;
    s.prepare();
    const Most m = most(by_channels, w.light(s));
    EXPECT_LE(m.codes, 0.01) << share << " at the half " << m.at;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The light twice as bright, to the bit, or half: what glows, the grade and the bend all see it so.
TEST(FinishGpu, AnExposureIsAnotherLight) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  for (const double by : {2.0, 0.5}) {
    Light l = picture(161, 97), lit = l;
    for (Rgb3& p : lit.px)
      for (double& c : p) c *= by;
    FinishShot s;
    s.light = &lit;
    s.finish = everything();
    s.prepare();
    const Light want = w.light(s);
    s.light = &l;
    s.finish.exposure = float(by);
    s.prepare();
    EXPECT_LE(most(want, w.light(s)).codes, 0.1) << by;  // the least halves have no half
    s.halves = true;
    // As it is shown: a channel below 0 is 0 as soon as another passes white, which the halves may do by a hair.
    EXPECT_LE(most(want, w.light(s), true).codes, 1) << by;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(FinishGpu, TheGlowIsThatOfItsDefinition) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  const U width = 480, height = 1080;
  Light l(width, height, {0.02, 0.03, 0.05});
  const auto lamp = [&](double x, double y, double r, Rgb3 v) {
    for (U j = 0; j < height; ++j)
      for (U i = 0; i < width; ++i)
        if (std::hypot(i + 0.5 - x, j + 0.5 - y) < r) l.at(i, j) = v;
  };
  lamp(200, 300, 12, {20, 12, 6}), lamp(3, 700, 9, {8, 9, 12}), lamp(400.5, 900.5, 1, {70, 70, 60});
  reference::round_to_halves(l);
  FinishShot s;
  s.light = &l;
  s.finish.bloom = 0.2f, s.finish.halation = 0.1f;
  s.frame.bits = 24;
  s.prepare();
  const Light glow = reference::glow_defined(width, height, reference::glowing(l, 0), 0.2f, 0.1f);
  const Most m = most(reference::finished(l, glow, {}, s.finish, s.frame), w.light(s));
  std::printf("[finish] against true Gaussians: %.2f of 255 at most, at (%zu, %zu)\n", m.codes, m.at % width, m.at / width);
  EXPECT_LE(m.codes, 4.0);
}

// Lights from a thousandth of a frame to a fifth of it, one of them on the frame's edge, through the lens that is meant where
// none is said, a wide one and a long one.
TEST(FinishGpu, AVeilFallsByTheAngle) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  struct Case {
    U width, height;
    float half_height;
  };
  for (const Case& c : {Case{960, 540, .2f}, Case{960, 540, .7f}, Case{960, 540, .05f}, Case{640, 1080, .2f}})
    for (int which = 0; which < 3; ++which) {
      Light l(c.width, c.height);
      const auto lamp = [&](double x, double y, double r, Rgb3 v) {
        for (U j = 0; j < c.height; ++j)
          for (U i = 0; i < c.width; ++i)
            if (std::hypot(i + 0.5 - x, j + 0.5 - y) < r) l.at(i, j) = v;
      };
      if (which == 0) lamp(301.5, 200.5, 1, {60'000, 50'000, 40'000});
      if (which == 1) lamp(301, 300, 9, {420, 400, 470}), lamp(2, 100, 6, {900, 200, 100});
      if (which == 2) lamp(310, 280, 0.05 * c.height, {9, 8, 7});
      reference::round_to_halves(l);
      FinishShot s;
      s.light = &l;
      s.finish.glare = 0.02f;  // so that nearly nothing of it ends at white
      s.frame.bits = 24, s.frame.half_height = c.half_height;
      s.prepare();
      const Light veil = reference::veil_defined(l, 0.02, double(c.half_height), 5), got = w.light(s);
      // Not within a width of the veil's grid of a light, nor, in the wide lens, where the narrow widths still count: they are
      // round in the picture, and by the angle they would be drawn out towards its corners.
      const int near = c.half_height > .5f ? 60 : 12;
      double least = 9, most = 0, brightest = 0;
      U at[2]{}, low[2]{};
      for (U y = 0; y < c.height; y += 5)
        for (U x = 0; x < c.width; x += 5) {
          bool beside = true;
          for (int py = std::max(int(y) - near, 0); py <= std::min(int(y) + near, int(c.height) - 1) && beside; ++py)
            for (int px = std::max(int(x) - near, 0); px <= std::min(int(x) + near, int(c.width) - 1); ++px) beside = beside && !(l.at(U(px), U(py))[0] > 1);
          const double want = veil.at(x, y)[0];
          if (!beside || want > .9 || want < 1e-5) continue;
          const double by = (got.at(x, y)[0] - l.at(x, y)[0]) / want;
          if (by < least) least = by, low[0] = x, low[1] = y;
          if (by > most) most = by, at[0] = x, at[1] = y;
          brightest = std::max(brightest, want);
        }
      std::printf("[finish] a veil at %ux%u, half height %.2f, lights %d: %.3f (%u, %u) to %.3f (%u, %u) of the rule's, which goes up to %.4f\n", c.width, c.height, double(c.half_height), which, least, low[0], low[1], most,
                  at[0], at[1], brightest);
      EXPECT_GT(least, c.half_height > .5f ? .8 : .9);
      EXPECT_LT(most, 1.05);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(FinishGpu, EveryOutputCodesThePictureThatIsStored) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  int forms = 0;
  struct Extent2 {
    U width, height;
  };
  // Beside sRGB, a picture that holds none has the same samples too.
  for (const auto t : {ir::OutputTransform::Rec709, ir::OutputTransform::DisplayP3, ir::OutputTransform::Pq}) {
    Light dim = picture(161, 97);
    for (Rgb3& p : dim.px)
      for (double& c : p) c = std::min(c, 1.0);
    FinishShot s;
    s.light = &dim;
    s.frame.output = t;
    s.prepare();
    FinishRun& run = w.of({.wide = true});
    const auto plain = run(s, OutputKind::Surface10);
    s.frame.above_white = true;
    EXPECT_TRUE(run(s, OutputKind::Surface10) == plain) << ir::name(t);
  }
  for (const Extent2 e : {Extent2{161, 97}, Extent2{66, 302}, Extent2{1366, 48}}) {
    const Light l = picture(e.width, e.height);
    for (int variant = 0; variant < 7; ++variant) {
      FinishShot s;
      s.light = &l;
      s.finish = everything();
      if (variant == 1) s.finish.bloom = s.finish.halation = 0;             // the picture's own place alone
      if (variant == 2) s.finish = {}, s.finish.bloom = 0.1f;               // no grain, no grade
      if (variant == 3) s.finish = {}, s.finish.grain = 0.02f;
      if (variant == 4) s.finish = {}, s.frame.above_white = true;             // the bend alone
      if (variant == 5) s.finish = {}, s.finish.glare = 1;
      if (variant == 6) s.finish.glare = 1;
      s.frame.grain_seed = finish_seed(variant);
      if (variant % 2 == 0 && variant != 4) s.fixed = overlay(e.width, e.height);
      s.prepare();
      if (variant == 2) s.records = reference::records_of(e.width, e.height, reference::glowing(l, 0));
      const auto both = [&](const FinishOutputs& o, OutputKind k) {
        FinishRun& run = w.of(o, !s.records.empty());
        const auto whole = run(s, k);
        bool one = false;
        for (const std::string& id : run.ran) one = one || id.starts_with("loop.finished.");
        EXPECT_TRUE(one) << "no fused form for kind " << int(k);
        const auto apart = run(s, k, {.fused = false});
        EXPECT_FALSE(whole.empty());
        std::size_t differ = 0;
        for (std::size_t i = 0; i < whole.size(); ++i) differ += whole[i] != apart[i];
        EXPECT_EQ(whole.size(), apart.size());
        EXPECT_EQ(differ, 0u) << "kind " << int(k) << " one plane " << o.one_plane << " wide " << o.wide << " output " << int(s.frame.output) << " variant " << variant << " " << e.width << "x" << e.height;
        const auto cut = run(s, k, {.dispatch_ns = 20'000});
        EXPECT_TRUE(cut == whole) << "cut into chunks: kind " << int(k);
        ++forms;
      };
      for (const bool one_plane : {false, true}) {
        s.frame.output = ir::OutputTransform::Srgb;
        FinishOutputs o{.one_plane = one_plane};
        s.frame.bits = 8;
        if (!one_plane) both(o, OutputKind::Rgba8), both(o, OutputKind::Nv12);
        both(o, OutputKind::Surface);
        s.frame.bits = 10;
        both(o, OutputKind::Surface10);
        o.wide = true;
        for (const auto t : {ir::OutputTransform::Rec709, ir::OutputTransform::DisplayP3, ir::OutputTransform::Pq}) {
          if (variant && t != ir::OutputTransform::Pq) continue;
          s.frame.output = t;
          both(o, OutputKind::Surface10);
        }
      }
    }
  }
  std::printf("[finish] %d fused outputs equal their chains, whole and cut\n", forms);
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(FinishGpu, StartsFromNothingWithoutAJump) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  const Light l = picture(320, 200);
  FinishShot s;
  s.light = &l;
  s.prepare();
  FinishRun& run = w.of({});
  // A picture that can't hold light above white has nothing of it, and one that can but doesn't has the same bytes.
  Light dim = l;
  for (Rgb3& p : dim.px)
    for (double& c : p) c = std::min(c, 1.0);
  FinishShot plain;
  plain.light = &dim;
  plain.prepare();
  const auto bytes = run(plain, OutputKind::Rgba8);
  for (const std::string& id : run.ran) EXPECT_TRUE(id.find("finish") == std::string::npos) << id;
  plain.frame.above_white = true;
  EXPECT_TRUE(run(plain, OutputKind::Rgba8) == bytes);
  // One that does shows the bend alone.
  s.frame.above_white = true;
  const auto none = run(s, OutputKind::Rgba8);
  const Light want = reference::finished(l, {}, {}, {}, s.frame), got = w.light(s);
  EXPECT_LE(most(want, got).codes, 0.1);
  EXPECT_FALSE(none == bytes);
  int far = 0;
  const auto near = [&](const char* what, const Finish& f) {
    s.finish = f;
    const auto got = run(s, OutputKind::Rgba8);
    int worst = 0;
    for (std::size_t i = 0; i < got.size(); ++i) worst = std::max(worst, std::abs(int(got[i]) - int(none[i])));
    std::printf("[finish] a little %s: %d of 255\n", what, worst);
    far = std::max(far, worst);
  };
  Finish f;
  f.bloom = 1e-5f;
  near("bloom", f);
  f.bloom_from = 1.35f;
  near("bloom from a level", f);
  f = {}, f.halation = 1e-5f;
  near("halation", f);
  f = {}, f.glare = 1e-5f;
  near("glare", f);
  f = {}, f.vignette = 1e-5f;
  near("vignette", f);
  f = {}, f.contrast = 1.0001f;
  near("contrast", f);
  f = {}, f.saturation = 1.0001f;
  near("saturation", f);
  f = {}, f.contrast = 1.0001f, f.contrast_color = 0;
  near("contrast that leaves colours", f);
  f = {}, f.lights = {1e-5f, 0, 0};
  near("colour", f);
  f = {}, f.grain = 1e-5f;
  near("grain", f);
  EXPECT_LE(far, 1);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A disc of light at (x, y), its coverage exact enough, added to what is there.
void disc(std::vector<double>& cover, U width, double x, double y, double d) {
  constexpr int ss = 16;
  const int x0 = int(x - d / 2) - 1, y0 = int(y - d / 2) - 1, n = int(d) + 4;
  double sum = 0;
  std::vector<double> m(std::size_t(n) * n);
  for (int j = 0; j < n * ss; ++j)
    for (int i = 0; i < n * ss; ++i)
      if (std::hypot(x0 + (i + 0.5) / ss - x, y0 + (j + 0.5) / ss - y) <= d / 2) m[std::size_t(j / ss) * n + std::size_t(i / ss)] += 1, sum += 1;
  for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i) cover[std::size_t(y0 + j) * width + std::size_t(x0 + i)] += m[std::size_t(j) * n + std::size_t(i)] * 3.14159265358979 * d * d / 4 / sum;
}
double sampled(const Light& l, double x, double y, std::size_t c) {  // the smooth picture between its pixels
  const double ax = x - 0.5, ay = y - 0.5;
  const int ix = int(std::floor(ax)), iy = int(std::floor(ay));
  const auto weights = [](double t) {  // Lagrange's, through six
    std::array<double, 6> w;
    for (int i = 0; i < 6; ++i) {
      w[std::size_t(i)] = 1;
      for (int j = 0; j < 6; ++j)
        if (i != j) w[std::size_t(i)] *= (t + 2 - j) / (i - j);
    }
    return w;
  };
  const auto wx = weights(ax - ix), wy = weights(ay - iy);
  double v = 0;
  for (int j = 0; j < 6; ++j)
    for (int i = 0; i < 6; ++i) v += wx[std::size_t(i)] * wy[std::size_t(j)] * l.at(U(ix - 2 + i), U(iy - 2 + j))[c];
  return v;
}

struct Lamp {
  double size, light;
};
struct Glow {
  float bloom, from, halation;
};
constexpr Glow kGlows[] = {{0.07f, 0, 0.10f}, {0.28f, 1.35f, 0.16f}};

TEST(FinishGpu, ALightThatMovesByPartsOfAPixelTakesItsGlowWithIt) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  // `places` of the light; the glow about it, in codes, and how much it changes: over all of them, and from each to the next.
  struct Change {
    double all = 0, next = 0, far = 0;  // the most, from one to the next, and how far from the light the most is, px
  };
  const auto change = [&](U height, const Lamp& lamp, const Glow& g, const std::vector<std::array<double, 2>>& places, bool own_source) {
    const U width = 400;
    Light black(width, height);
    std::vector<double> low, high, last;
    Change out;
    for (const auto& [x, y] : places) {
      std::vector<double> cover(std::size_t(width) * height);
      disc(cover, width, x, y, lamp.size);
      FinishShot s;
      Light l(width, height);
      s.finish.bloom = g.bloom, s.finish.bloom_from = g.from, s.finish.halation = g.halation;
      s.frame.bits = 24;
      const auto full = reference::glowing(Rgb3{lamp.light, lamp.light, lamp.light}, g.from);
      std::vector<reference::Glowing> px(cover.size());
      for (std::size_t i = 0; i < cover.size(); ++i) {
        for (std::size_t c = 0; c < 4; ++c) px[i][c] = cover[i] * full[c];
        if (own_source) l.px[i] = {cover[i] * lamp.light, cover[i] * lamp.light, cover[i] * lamp.light};
      }
      reference::round_to_halves(l);
      s.light = own_source ? &l : &black;
      if (!own_source) s.records = reference::records_of(width, height, px);
      s.prepare();
      const Light glow = w.light(s);
      std::vector<double> codes, away;
      for (int j = -40; j <= 40; ++j)
        for (int i = -40; i <= 40; ++i) {
          // Its own light is not its glow.
          if (own_source && std::hypot(i, j) < lamp.size / 2 + 6) continue;
          for (std::size_t c = 0; c < 2; ++c) codes.push_back(255 * reference::encode(sampled(glow, x + i, y + j, c))), away.push_back(std::hypot(i, j));
        }
      if (low.empty()) low = high = codes;
      else
        for (std::size_t i = 0; i < codes.size(); ++i) out.next = std::max(out.next, std::abs(codes[i] - last[i]));
      for (std::size_t i = 0; i < codes.size(); ++i) {
        low[i] = std::min(low[i], codes[i]), high[i] = std::max(high[i], codes[i]);
        if (high[i] - low[i] > out.all) out.all = high[i] - low[i], out.far = away[i];
      }
      last = codes;
    }
    return out;
  };
  const auto walk = [](U height, int n, double step) {
    std::vector<std::array<double, 2>> p;
    for (int i = 0; i < n; ++i) p.push_back({200 + i * step, height / 2 + i * step * 0.618});
    return p;
  };
  const char* only = std::getenv("PLD_FINISH_STEADY_ALL");  // every size of the picture: by hand, it takes a while
  for (const U height : only ? std::vector<U>{540, 720, 972, 1080, 1440, 2160} : std::vector<U>{1080})
    for (const Lamp lamp : {Lamp{1, 12}, Lamp{1, 70}, Lamp{3, 12}, Lamp{3, 70}})
      for (const Glow& g : kGlows) {
        const Change a = change(height, lamp, g, walk(height, 14, 0.59), false);
        std::printf("[finish] %4u lines, a light of %.0f px at %.0f, bloom %.2f from %.2f: its glow changes by %.2f of 255, %.0f px from it\n", height, lamp.size, lamp.light, g.bloom, g.from, a.all, a.far);
        if (height >= 1080) EXPECT_LE(a.all, 1.0);
      }
  for (const Glow& g : kGlows) {
    const Change a = change(1080, {3, 70}, g, walk(1080, 14, 0.59), true);
    std::printf("[finish]   from the small picture made of whole pixels, bloom %.2f from %.2f: %.2f of 255\n", g.bloom, g.from, a.all);
  }
  // Over the border of two cells by a sixteenth of a pixel at a time: one gains the light as the other loses it.
  std::vector<std::array<double, 2>> border;
  for (int i = -8; i <= 8; ++i) border.push_back({200 + i / 16.0, 540 + i / 16.0});
  const Change b = change(1080, {1, 70}, kGlows[1], border, false);
  std::printf("[finish] over a cell's corner by 1/16 px a step: %.2f of 255 in a step, %.2f in all\n", b.next, b.all);
  EXPECT_LE(b.next, 0.5);
  EXPECT_LE(b.all, 1.0);
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(FinishGpu, TwoLightsInOneCellEachKeepTheirOwnGlow) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  const U width = 400, height = 1080;
  const Light black(width, height);
  const auto glow = [&](const std::vector<reference::Glowing>& px, const Glow& g) {
    FinishShot s;
    s.light = &black;
    s.finish.bloom = g.bloom, s.finish.bloom_from = g.from, s.finish.halation = g.halation;
    s.frame.bits = 24;
    s.records = reference::records_of(width, height, px);
    s.prepare();
    return w.light(s);
  };
  for (const Glow& g : kGlows) {
    double worst = 0;
    for (int step = 0; step <= 8; ++step) {
      // Red goes one way over the cell from (200, 540), blue the other.
      std::vector<reference::Glowing> both(std::size_t(width) * height), one[2] = {both, both};
      for (int k = 0; k < 2; ++k) {
        std::vector<double> cover(both.size());
        const double at = (k ? 8 - step : step) * 0.35;
        disc(cover, width, 200.6 + at, 540.6 + (k ? 0.4 : 2.4), 1);
        const auto full = reference::glowing(k ? Rgb3{1, 4, 40} : Rgb3{40, 4, 1}, g.from);
        for (std::size_t i = 0; i < cover.size(); ++i)
          for (std::size_t c = 0; c < 4; ++c) one[k][i][c] = cover[i] * full[c], both[i][c] += one[k][i][c];
      }
      const Light together = glow(both, g), red = glow(one[0], g), blue = glow(one[1], g);
      for (std::size_t i = 0; i < together.px.size(); ++i)
        for (std::size_t c = 0; c < 3; ++c)
          worst = std::max(worst, 255 * std::abs(reference::encode(together.px[i][c]) - reference::encode(red.px[i][c] + blue.px[i][c])));
    }
    std::printf("[finish] a red and a blue light of 40 passing in one cell, bloom %.2f from %.2f: %.2f of 255 from their glows alone\n", g.bloom, g.from, worst);
    EXPECT_LE(worst, 8.0);  // the cell has one place for both: each's glow lies up to a pixel and a half towards the other
  }
}

TEST(FinishGpu, AWideGlowOverTheDarkHasNoBands) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  const U width = 640, height = 1080;
  Light l(width, height, {0.0005, 0.0006, 0.0008});
  for (U y = 0; y < height; ++y)
    for (U x = 0; x < width; ++x)
      if (std::hypot(x - 320.0, y - 540.0) < 20) l.at(x, y) = {6, 4, 2.5};
  reference::round_to_halves(l);
  FinishShot s;
  s.light = &l;
  s.finish.bloom = 0.2f;
  s.prepare();
  FinishRun& run = w.of({});
  const auto dithered = run(s, OutputKind::Rgba8);
  s.frame.bits = 24;
  const auto plain = run(s, OutputKind::Rgba8);
  const Light exact = w.light(s);
  // What an eye sees over a few pixels: the mean of 8x8 against the light itself.
  const auto off = [&](const std::vector<std::uint8_t>& bytes) {
    double sum = 0, worst = 0;
    int n = 0;
    for (U y = 0; y + 8 <= height; y += 8)
      for (U x = 0; x + 8 <= width; x += 8)
        for (std::size_t c = 0; c < 3; ++c) {
          double d = 0;
          for (U j = 0; j < 8; ++j)
            for (U i = 0; i < 8; ++i) d += bytes[4 * (std::size_t(y + j) * width + x + i) + c] - 255 * std::min(reference::encode(exact.at(x + i, y + j)[c]), 1.0);
          if (std::hypot(x + 4 - 320.0, y + 4 - 540.0) < 40) continue;
          d /= 64, sum += d * d, worst = std::max(worst, std::abs(d)), ++n;
        }
    return std::array{std::sqrt(sum / n), worst};
  };
  const auto a = off(dithered), b = off(plain);
  std::printf("[finish] a wide glow over the dark, 8 bits, means of 8x8 px: %.3f of a code off (%.3f at most); without dither %.3f (%.3f)\n", a[0], a[1], b[0], b[1]);
  EXPECT_LE(a[0], 0.06);
  EXPECT_LE(a[1], 0.25);
}

TEST(FinishGpu, OnePixelThatIsNoNumberStaysOne) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  const Light l(200, 120, {0.1, 0.1, 0.1});
  FinishShot s;
  s.light = &l;
  s.finish.bloom = 0.3f, s.finish.halation = 0.2f;
  for (const auto output : {ir::OutputTransform::Srgb, ir::OutputTransform::Pq}) {
    s.frame = {.output = output, .bits = 24};
    s.prepare();
    const Light even = w.light(s);
    const std::size_t at = 60 * 200 + 100;
    s.pixels[2 * at] = 0x7e00 | 0x3c00u << 16;  // a red that is none, green 1
    const Light one = w.light(s);
    double most_ = 0;
    for (std::size_t i = 0; i < l.px.size(); ++i)
      for (std::size_t c = 0; c < 3; ++c) {
        EXPECT_TRUE(std::isfinite(one.px[i][c]));
        if (i != at) most_ = std::max(most_, 255 * std::abs(reference::encode(one.px[i][c]) - reference::encode(even.px[i][c])));
      }
    std::printf("[finish] about a pixel that is no number: %.2f of 255\n", most_);
    EXPECT_LE(most_, 2);  // what its green gives
    // One that is infinite is as bright as light gets.
    s.pixels[2 * at] = 0x7c00 | 0x7c00u << 16, s.pixels[2 * at + 1] = 0x7c00 | 0x3c00u << 16;
    s.finish.bloom = 0, s.finish.halation = 0, s.finish.grain = 1e-6f;
    s.records.clear();
    const Light bright = w.light(s);
    for (std::size_t c = 0; c < 3; ++c) EXPECT_NEAR(bright.px[at][c], output == ir::OutputTransform::Srgb ? 1 : 1000.0 / 203, 0.02);
    s.finish = {}, s.finish.bloom = 0.3f, s.finish.halation = 0.2f;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(FinishGpu, WhatIsFixedToTheFrameLiesTheSameInTiles) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  const Light l = picture(161, 97);
  FinishShot s;
  s.light = &l;
  s.finish = everything();
  s.fixed = {0};
  s.prepare();
  const auto bytes = [&](FinishOutputs::Fixed fixed, bool fused) { return w.of({.fixed = fixed})(s, OutputKind::Rgba8, {.fused = fused}); };
  const auto one = bytes(FinishOutputs::Fixed::Pattern, true);
  EXPECT_TRUE(bytes(FinishOutputs::Fixed::Tiled, true) == one);
  EXPECT_TRUE(bytes(FinishOutputs::Fixed::Tiled, false) == one);
  s.fixed.clear();
  EXPECT_FALSE(w.of({})(s, OutputKind::Rgba8) == one);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A cream lamp raised a little is a brighter cream and not a lemon, whose green has caught up with its red; far above white it is
// white.
TEST(FinishGpu, ALampJustAboveWhiteKeepsItsHue) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  const auto shown = [&](double bright, ir::OutputTransform output) {
    const Light l(16, 16, {float(bright), float(.694 * bright), float(.352 * bright)});
    FinishShot s;
    s.light = &l;
    s.frame = {.output = output, .above_white = true, .bits = 10};
    s.prepare();
    return w.light(s).at(8, 8);
  };
  const auto cream = shown(1.5, ir::OutputTransform::Srgb), white = shown(12, ir::OutputTransform::Srgb), wide = shown(1.5, ir::OutputTransform::Pq);
  std::printf("[finish] a cream lamp at 1.5: %.3f %.3f %.3f, on a PQ screen %.3f %.3f %.3f; at 12: %.3f %.3f %.3f\n", cream[0], cream[1], cream[2], wide[0], wide[1], wide[2], white[0], white[1], white[2]);
  EXPECT_NEAR(cream[0], 1, .002);
  EXPECT_LT(cream[1], .92);  // 1 where each channel goes to white by itself
  EXPECT_GT(cream[1], .694);
  EXPECT_GT(white[2], .9);
  EXPECT_NEAR(wide[1] / wide[0], .694, .06);
  // On PQ the bend is late: white is white, light just above it as bright as it is, and four times white most of that.
  const auto grey = [&](float bright) {
    const Light l(16, 16, {bright, bright, bright});
    FinishShot s;
    s.light = &l;
    s.frame = {.output = ir::OutputTransform::Pq, .above_white = true, .bits = 10};
    s.prepare();
    return w.light(s).at(8, 8)[1];
  };
  EXPECT_EQ(grey(1), 1);
  EXPECT_NEAR(grey(1.01f), 1.01, .001);
  EXPECT_NEAR(grey(4), 3.84, .01);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A spark of a drawing, narrower than two pixels: its cover is averaged with the encoded colours, so the light that the picture
// shows of it changes with its place on the pixels, up to five times. Its glow doesn't.
TEST(FinishGpu, ASparkOfADrawingGlowsTheSameWhereverItStands) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  const U size = 64;
  const double code = reference::encode(900);
  // The light around a round lamp there, of what its picture shows alone and with its cover; `fades`: over how many pixels.
  const auto around = [&](double x, double y, double r, double fades, bool covers) {
    Light l(size, size);
    FinishShot s;
    s.light = &l;
    s.finish.bloom = 0.1f;
    for (U j = 0; j < size; ++j)
      for (U i = 0; i < size; ++i) {
        double cover = 0;
        for (int k = 0; k < 256; ++k) {
          const double d = std::hypot(i + (k % 16 + .5) / 16 - x, j + (k / 16 + .5) / 16 - y);
          cover += (fades ? std::clamp((r + fades - d) / fades, 0., 1.) : d < r) / 256;
        }
        const float v = float(reference::decode(cover * code));
        l.at(i, j) = {v, v, v};
        const U o = reference::half_bits(float(cover * code)), a = reference::half_bits(float(cover));
        if (covers) s.over.insert(s.over.end(), {o | o << 16, o | a << 16, a | a << 16, a | a << 16});
      }
    s.prepare();
    const Light got = w.light(s);
    double sum = 0, ring = 0;  // a ring of pixels holds a little more or less of a glow by where its middle is
    for (U j = 0; j < size; ++j)
      for (U i = 0; i < size; ++i)
        if (const double d = std::hypot(i + .5 - x, j + .5 - y); d > r + fades + 11 && d < 30) sum += got.at(i, j)[0], ring += 1 / (d * d);
    return sum / ring;
  };
  double least[2]{1e9, 1e9}, most[2]{};
  for (const auto [x, y] : std::vector<std::pair<double, double>>{{32.5, 32.5}, {32, 32.5}, {32, 32}, {32.25, 32.4}, {32.1, 32.9}})
    for (int covers = 0; covers < 2; ++covers) {
      const double v = around(x, y, .6, 0, covers);
      least[covers] = std::min(least[covers], v), most[covers] = std::max(most[covers], v);
    }
  std::printf("[finish] a spark's glow over five places: %.3f to %.3f by its picture, %.3f to %.3f by its cover\n", least[0], most[0], least[1], most[1]);
  EXPECT_LT(most[1] / least[1], 1.04);
  EXPECT_GT(least[1], most[0]);
  // One that is drawn to fade away glows as it is shown.
  const double soft = around(32, 32, 3, 9, true) / around(32, 32, 3, 9, false);
  std::printf("[finish] of one that fades away: %.3f of the glow of what is shown\n", soft);
  EXPECT_NEAR(soft, 1, .1);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// 3D spreads its light on a screen 100 times as bright, of which an ordinary one shows less. A lit wall keeps its brightness all the
// same, however bright it is; a lamp is never darker than the glow about it; and the glow burns nothing out.
TEST(FinishGpu, AWallInTheLightKeepsItsBrightnessUnderBloom) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  const U width = 320, height = 216;
  struct Grey {
    double shown, bright;  // what the look film shows of it, and on the bright screen
  };
  const Grey wall{.437102, .507495};
  for (const auto& [name, lamp, half] : {std::tuple{"a wall at the key light", Grey{.607044, .907436}, 0.}, {"at twice that", Grey{.759381, 1.617436}, 0.}, {"at four times", Grey{.871010, 2.866883}, 0.},
                                         {"a lamp of 4 px", Grey{.953325, 8.686505}, 2.}, {"a very bright one of 4 px", Grey{.953325, 75.7393}, 2.}, {"a very bright one of 2 px", Grey{.953325, 75.7393}, 1.}, {"a lamp of 40 px", Grey{.953325, 8.686505}, 20.}, {"a panel of 40 px", Grey{.759381, 1.617436}, 20.}}) {
    Light shown(width, height), bright(width, height);
    for (U y = 0; y < height; ++y)
      for (U x = 0; x < width; ++x) {
        const bool on = half == 0 || (std::abs(x + .5 - width / 2.) < half && std::abs(y + .5 - height / 2.) < half);
        const Grey g = on ? lamp : wall;
        shown.at(x, y) = {g.shown, g.shown, g.shown}, bright.at(x, y) = {g.bright, g.bright, g.bright};
      }
    FinishShot s;
    s.light = &shown;
    s.finish.bloom = .28f, s.finish.bloom_from = .6f;
    s.frame.look = 1, s.frame.bits = 16;  // no dither that one could count
    s.prepare();
    s.records = reference::records_of(width, height, reference::glowing(bright, .6, true));
    const Light got = w.light(s);
    const auto code = [&](U x) { return 255 * reference::encode(got.at(x, height / 2)[1]); };
    if (half == 0) {
      double off = 0;
      for (const auto& px : got.px) off = std::max(off, std::abs(255 * (reference::encode(px[1]) - reference::encode(lamp.shown))));
      std::printf("[finish] %s: %.2f of 255 off at most\n", name, off);
      EXPECT_LT(off, 1.5) << name;  // at the frame's rim, where half of what is near is missing
      continue;
    }
    double rises = 0, least = code(width / 2);
    for (U x = width / 2; x < width; ++x) rises = std::max(rises, code(x) - least), least = std::min(least, code(x));
    const U beside = U(width / 2 + half + 2);
    std::printf("[finish] %s: %.1f in the middle, %.1f beside it, %.1f far away (%.1f); outwards it gets brighter by %.2f\n", name, code(width / 2), code(beside), code(width - 1), 255 * reference::encode(wall.shown), rises);
    EXPECT_LT(rises, 1) << name;
    EXPECT_GT(code(beside), code(width - 1) + (lamp.bright > 5 ? 3 : 1)) << name;  // what is only lit hardly glows
    EXPECT_GT(code(width / 2), 255 * reference::encode(lamp.shown) - 6) << name;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(FinishGpu, ACaptionOverAFlameStaysTextWhite) {
  PLD_GPU_OPEN(dev, tk::options());
  World w{*dev, {}};
  const U width = 64, height = 48;
  const Light l(width, height, {40, 22, 6});
  FinishShot s;
  s.light = &l;
  s.finish.bloom = 0.1f, s.finish.grain = 0.007f;
  s.frame = {.grain_seed = finish_seed(3), .output = ir::OutputTransform::Pq, .bits = 10};
  for (U i = 0; i < width * height; ++i) {
    const U one = reference::half_bits(1);
    const bool in = i % width >= 32;
    s.fixed.insert(s.fixed.end(), {in ? one | one << 16 : 0, in ? one | one << 16 : 0, 0, 0});
  }
  s.prepare();
  const Light got = w.light(s);
  double off = 0, flame = 0;
  for (U y = 0; y < height; ++y)
    for (U x = 0; x < width; ++x)
      for (std::size_t c = 0; c < 3; ++c) {
        if (x >= 32) off = std::max(off, std::abs(got.at(x, y)[c] - 1));
        else flame = std::max(flame, got.at(x, y)[c]);
      }
  std::printf("[finish] PQ: a white caption is %.4f from white (203 nits); the flame beside it reaches %.0f nits\n", off, flame * 203);
  EXPECT_LE(off, 0.001);
  EXPECT_GT(flame * 203, 600);
  EXPECT_LE(flame * 203, 1050);
}

}  // namespace
}  // namespace palladion::render::loop
