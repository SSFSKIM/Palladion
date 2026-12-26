// strand.slang, a strand's light on the card, against the exact renderer's `Hair` in float64: at one place across the strand,
// over the ways it takes, and as the mean over its width.
#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#include "exact_hair.h"
#include "kernels.h"
#include "palladion/shaders/pld_light_strand_check_shaders.h"

namespace palladion::render::light {
namespace {

namespace exactly = ::palladion::reference::scene;
using exactly::Hair;
using exactly::Vec;
constexpr double kPi = exactly::kPi;

struct Case {
  float sine = 0, h = 0, to = 0, turned = 0;
  std::array<float, 3> colour{1, 1, 1};
  float roughness = .3f;
  float tilt = 0, specular = 1;
  U part = 0, seed = 0;
};
static_assert(sizeof(Case) == 48);
using Four = std::array<float, 4>;

double across(double sine) { return std::sqrt((1 - sine) * (1 + sine)); }
// The exact function takes directions where the strand runs along x and its place faces z. The eye is where its h is the case's:
// h = n . (e x t). A light that is `turned` from the eye lies so much further from y to z.
Vec eye(const Case& c) {
  const double h = c.h, cosine = across(c.sine);
  return {c.sine, -h * cosine, across(h) * cosine};
}
Vec light(const Case& c, double to, double turned) {
  const Vec v = eye(c);
  const double turn = std::atan2(v.z, v.y) + turned, cosine = across(to);
  return {to, cosine * std::cos(turn), cosine * std::sin(turn)};
}
Hair exact(const Case& c) { return Hair({{c.colour[0], c.colour[1], c.colour[2]}, c.roughness, c.tilt, c.specular}, eye(c)); }

// Where to look for the parts, and how high each can be: their widths by the page.
struct Widths {
  double along[4], about, lean[4];
  Widths(double b, double tilt) : lean{-2 * tilt, tilt, 4 * tilt, 0} {
    const double root = .726 * b + .812 * b * b + 3.7 * std::pow(b, 20), of[4] = {1, .5, 2, 2};
    for (int p = 0; p < 4; ++p) along[p] = root * of[p];
    about = std::sqrt(kPi / 8) * (.265 * b + 1.194 * b * b + 5.372 * std::pow(b, 22));
  }
  // The angle along the strand to which a part goes, nearly.
  double middle(int p, double sine) const { return -std::asin(std::sin(std::asin(sine) + lean[p])); }
  double highestAbout(int p) const { return p == 3 ? .5 / kPi : .25 / (about * std::tanh(kPi / (2 * about))); }
  double highestAlong(const Hair& hair, int p, double sine) const {
    double most = 0;
    for (int i = -60; i <= 60; ++i) {
      const double to = std::clamp(middle(p, sine) + i * along[p] / 15, -kPi / 2, kPi / 2);
      most = std::max(most, hair.along(p, {std::sin(to), 0, std::cos(to)}));
    }
    return most;
  }
};
double brightest(const Case& c, int p) {
  const double h = c.h, sine = c.sine, in = std::asin(h), under = std::asin(h * across(sine) / std::sqrt(1.55 * 1.55 - sine * sine));
  return p == 3 ? 0 : 2 * p * under - 2 * in + p * kPi;
}

struct Worst {
  double most = 0;
  Case at;
  void add(double e, const Case& c) {
    if (!(std::abs(e) <= most)) most = std::abs(e), at = c;
  }
  std::string where() const {
    char s[200];
    std::snprintf(s, sizeof s, "roughness %.3f, specular %.1f, tilt %.3f, eye's sine %.6f, h %.6f, light's sine %.6f, turned %.4f", at.roughness, at.specular, at.tilt, at.sine, at.h, at.to, at.turned);
    return s;
  }
};

struct StrandGpu : ::testing::Test {
  std::unique_ptr<gpu::Device> d;

  void SetUp() override {
    std::string why;
    d = tk::open(tk::options(), &why);
    if (!d) {
      if (tk::required()) FAIL() << "no device: " << why;
      GTEST_SKIP() << "no device: " << why;
    }
    if (!tk::runsKernels(*d)) GTEST_SKIP() << tk::kRunsNoKernels;
  }
  void TearDown() override {
    if (!d) return;
    EXPECT_TRUE(tk::noErrors(*d));
    tk::drain(d);
  }
  // `each` threads to a case, and `results` fours of every thread.
  std::vector<Four> run(const char* kernel, const std::vector<Case>& cases, U each, U results) {
    std::vector<Four> out(cases.size() * each * results);
    const auto pipe = d->computePipeline(gpu::ComputePipelineDesc{strand_check::strand_check(), kernel, kernel});
    EXPECT_TRUE(pipe);
    if (!pipe) return out;
    compute(*d, {scratch(out.size() * sizeof(Four)), stream(std::span(cases))}, out.data(), [&](gpu::PassEncoder& e) {
      const struct {
        std::uint64_t cases, results;
        U count, each;
      } push{e.address(1), e.address(0), U(cases.size()), each};
      e.dispatch(pipe.get(), &push, sizeof push, U(cases.size() * each + 63) / 64);
    });
    tk::drain(d);
    return out;
  }
};

TEST_F(StrandGpu, AtOnePlaceAcrossItIsTheExactFunction) {
  constexpr int kSetups = 6000, kLights = 48;
  Random r;
  const auto one = [&](auto... of) { const double all[] = {double(of)...}; return all[std::size_t(r.in(0, sizeof...(of)))]; };
  std::vector<Case> cases;
  for (int i = 0; i < kSetups; ++i) {
    Case c;
    // A quarter are narrower than the page's hair is asked for: down to where the width is held.
    c.roughness = float(i % 4 ? std::exp(r.in(std::log(.1), 0)) : r.in(.0448, .1));
    c.tilt = float(one(-.1, -.035, 0, .035, .1, r.in(-.1, .1))), c.specular = float(one(0, .5, 1, 3));
    c.sine = float(r.in(-1, 1));
    if (i % 3 == 0) c.sine = float(std::copysign(across(std::pow(10, -r.in(.5, 3.5))), c.sine));
    c.h = float(r.in(-1, 1));
    if (i % 5 == 0) c.h = std::copysign(float(1 - std::pow(10, -r.in(1, 8))), c.h);
    for (float& k : c.colour) k = float(one(0, 1, r.in(0, 1), r.in(0, 1)));
    const Widths w(c.roughness, c.tilt);
    for (int k = 0; k < kLights; ++k) {
      const int p = k % 4;
      const double u = r.in(.01, .99), v = r.in(-2.5, 2.5);
      c.turned = float(p == 3 ? r.in(-7, 7) : brightest(c, p) + w.about * std::log(u / (1 - u)));
      // Not along the strand itself, where a direction has no turn about it.
      c.to = std::clamp(float(k % 5 == 4 ? r.in(-1, 1) : std::sin(std::clamp(w.middle(p, c.sine) + v * w.along[p], -kPi / 2, kPi / 2))), -0x1.fffffep-1f, 0x1.fffffep-1f);
      cases.push_back(c);
    }
  }
  const auto got = run("csSends", cases, 1, 2);
  // [narrower than .1, .1 to .2, .2 to .5, wider][outside, inside][eyes from the side, nearly along it, where less than a
  // hundredth of the light goes in]
  Worst worst[4][2][3];
  for (int i = 0; i < kSetups; ++i) {
    const Case& c = cases[std::size_t(i) * kLights];
    const Hair hair = exact(c);
    const Widths w(c.roughness, c.tilt);
    double peak[4];
    for (int p = 0; p < 4; ++p) peak[p] = w.highestAlong(hair, p, c.sine) * w.highestAbout(p);
    const int width = c.roughness < .1f ? 0 : c.roughness < .2f ? 1 : c.roughness < .5f ? 2 : 3;
    const int side = 1 - hair.share(0).x < .01 ? 2 : across(c.sine) < .1 ? 1 : 0;
    for (int k = 0; k < kLights; ++k) {
      const std::size_t at = std::size_t(i) * kLights + std::size_t(k);
      const Vec l = light(cases[at], cases[at].to, cases[at].turned), outside = hair.outside(l), inside = hair.inside(l);
      for (int channel = 0; channel < 3; ++channel) {
        const std::size_t ch = std::size_t(channel);
        ASSERT_TRUE(std::isfinite(got[2 * at][ch]) && std::isfinite(got[2 * at + 1][ch])) << at;
        double in = 0;
        for (int p = 1; p < 4; ++p) in = std::max(in, hair.share(p)[channel] * peak[p]);
        const double out = hair.share(0)[channel] * peak[0];
        if (out > 0) worst[width][0][side].add((got[2 * at][ch] - outside[channel]) / out, cases[at]);
        else EXPECT_EQ(got[2 * at][ch], 0);
        if (in > 0) worst[width][1][side].add((got[2 * at + 1][ch] - inside[channel]) / in, cases[at]);
        else EXPECT_EQ(got[2 * at + 1][ch], 0);
      }
    }
  }
  const char *widths[] = {"narrower than .1", ".1 to .2", ".2 to .5", ".5 to 1"}, *parts[] = {"outside", "inside"}, *eyes[] = {"from the side", "nearly along it", "where nearly nothing goes in"};
  for (int i = 0; i < 4; ++i)
    for (int k = 0; k < 2; ++k)
      for (int j = 0; j < 3; ++j) {
        std::printf("[strand] at one place, roughness %s, %s, seen %s: most %.2e of the lobe's peak (%s)\n", widths[i], parts[k], eyes[j], worst[i][k][j].most, worst[i][k][j].where().c_str());
        // What is left of 1 - s F and of 1 - T B there has lost digits: of parts that share less than a hundredth of the light.
        EXPECT_LT(worst[i][k][j].most, k && j == 2 ? .02 : 1e-4);
      }
}

TEST_F(StrandGpu, TheWaysItTakesAreAsThickAsWhatItSends) {
  constexpr U kThreads = 256;
  constexpr int kAlong = 480, kAbout = 400;
  std::vector<Case> cases;
  for (const double rough : {.1, .3, .6, 1.})
    for (const double tilt : {-.1, .05})
      for (const double cosine : {.999, .5, .05})
        for (const double h : {-.95, -.2, .6})
          for (U p = 0; p < 4; ++p) {
            Case c;
            c.roughness = float(rough), c.tilt = float(tilt), c.sine = float(std::copysign(std::sqrt(1 - cosine * cosine), h * tilt)), c.h = float(h);
            c.part = p, c.seed = U(cases.size());
            cases.push_back(c);
          }
  const auto got = run("csTaken", cases, kThreads, 1);
  const char* what[] = {"x", "e^(.7 x + 1.1 y - .6 z)", "y^2", "cos(3 turned + 1)"};
  Worst off[4], sigmas[4];
  for (std::size_t i = 0; i < cases.size(); ++i) {
    const Case& c = cases[i];
    const Hair hair = exact(c);
    const int p = int(c.part);
    std::array<double, 4> want{};
    std::vector<double> about(kAbout);
    for (int k = 0; k < kAbout; ++k) about[std::size_t(k)] = hair.about(p, light(c, 0, 2 * kPi * (k + .5) / kAbout));
    for (int j = 0; j < kAlong; ++j) {
      // Closer towards the strand's ends, about which a lobe seen from there is round.
      const double t = (j + .5) / kAlong, angle = kPi * (t * t * (3 - 2 * t) - .5), x = std::sin(angle), cosine = std::cos(angle);
      const double m = hair.along(p, {x, cosine, 0}) * cosine * 6 * kPi * t * (1 - t) / kAlong * 2 * kPi / kAbout;
      if (m < 1e-14) continue;
      for (int k = 0; k < kAbout; ++k) {
        const double f = m * about[std::size_t(k)];
        if (f < 1e-14) continue;
        const double turned = 2 * kPi * (k + .5) / kAbout, y = cosine * std::cos(turned), z = cosine * std::sin(turned);
        want[0] += f * x, want[1] += f * std::exp(.7 * x + 1.1 * y - .6 * z), want[2] += f * y * y, want[3] += f * std::cos(3 * turned + 1);
      }
    }
    for (std::size_t g = 0; g < 4; ++g) {
      double sum = 0, square = 0;
      for (U k = 0; k < kThreads; ++k) {
        const double v = got[i * kThreads + k][g];
        ASSERT_TRUE(std::isfinite(v));
        sum += v, square += v * v;
      }
      const double mean = sum / kThreads, spread = std::sqrt(std::max(square / kThreads - mean * mean, 0.) / (kThreads - 1));
      off[g].add(mean - want[g], c);
      sigmas[g].add((mean - want[g]) / std::max(spread, 1e-6), c);  // a thread's mean is in float: no finer than this
    }
  }
  for (std::size_t g = 0; g < 4; ++g) {
    std::printf("[strand] the mean of %s over the ways it takes: most %.2e from the integral; most %.2f of the noise's sigma (part %u, %s)\n", what[g], off[g].most, sigmas[g].most, sigmas[g].at.part, sigmas[g].where().c_str());
    EXPECT_LT(off[g].most, 1e-3);
    EXPECT_LT(sigmas[g].most, 5);
  }
}

TEST_F(StrandGpu, TheMeanOverItsWidthIsTheSumOverIt) {
  constexpr int kTurns = 96, kPlaces = 1000;
  const double roughness[] = {.045, .06, .1, .15, .2, .3, .45, .6, .8, 1}, cosines[] = {.1, .25, .5, .75, .9, 1}, speculars[] = {.5, 1, 3};
  const float colours[2][3] = {{1, .9f, .6f}, {.3f, .1f, 0}};
  Random r;
  std::vector<Case> cases;
  for (const double rough : roughness)
    for (const double cosine : cosines)
      for (const double specular : speculars)
        for (const auto& colour : colours) {
          Random same = r;  // the same turns for both threes of colours
          for (int k = 0; k < kTurns; ++k) {
            Case c;
            c.roughness = float(rough), c.sine = float(std::sqrt(1 - cosine * cosine)), c.specular = float(specular), c.colour = {colour[0], colour[1], colour[2]};
            c.turned = float(2 * kPi * (k + same.in(0, 1)) / kTurns - kPi);
            cases.push_back(c);
          }
        }
  const auto got = run("csCell", cases, 1, 4);
  // [part][colour], from a roughness of .1: of the part's peak in that colour, and of its peak in white. And by roughness: in
  // white, and over all colours, of the peak in white.
  double own[4][6]{}, white[4][6]{}, plain[4][std::size(roughness)]{}, coloured[4][std::size(roughness)]{}, light3 = 0;
  for (std::size_t s = 0; s < cases.size(); s += 2 * kTurns) {
    std::vector<std::array<std::array<double, 6>, 4>> want(kTurns);
    for (int i = 0; i < kPlaces; ++i) {
      // Closer towards the rim, where what the outside throws back rises to all of it.
      const double x = kPi * ((i + .5) / kPlaces - .5), angle = kPi / 2 * std::sin(x), weight = .5 * std::cos(angle) * kPi / 2 * std::cos(x) * kPi / kPlaces;
      Case c = cases[s];
      c.h = float(std::sin(angle));
      const Hair light0 = exact(c);
      c.colour = cases[s + kTurns].colour;
      const Hair dark = exact(c);
      for (int k = 0; k < kTurns; ++k) {
        const Vec l = light(c, 0, cases[s + std::size_t(k)].turned);
        for (int p = 0; p < 4; ++p) {
          const double about = light0.about(p, l) * weight;
          for (int channel = 0; channel < 3; ++channel) {
            want[std::size_t(k)][std::size_t(p)][std::size_t(channel)] += about * light0.share(p)[channel];
            want[std::size_t(k)][std::size_t(p)][std::size_t(channel) + 3] += about * dark.share(p)[channel];
          }
        }
      }
    }
    const std::size_t width = s / (cases.size() / std::size(roughness));
    for (std::size_t p = 0; p < 4; ++p) {
      std::array<double, 6> peak{};
      for (const auto& w : want)
        for (std::size_t n = 0; n < 6; ++n) peak[n] = std::max(peak[n], w[p][n]);
      for (std::size_t k = 0; k < kTurns; ++k)
        for (std::size_t n = 0; n < 6; ++n) {
          const double e = std::abs(got[4 * (s + k + (n < 3 ? 0 : kTurns)) + p][n % 3] - want[k][p][n]);
          ASSERT_TRUE(std::isfinite(e));
          if (roughness[width] >= .1) own[p][n] = std::max(own[p][n], e / peak[n]), white[p][n] = std::max(white[p][n], e / peak[0]);
          if (n == 0) plain[p][width] = std::max(plain[p][width], e / peak[0]);
          coloured[p][width] = std::max(coloured[p][width], e / peak[0]);
          if (p == 3) light3 = std::max(light3, e * 2 * kPi);
        }
    }
  }
  const auto line = [](const char* what, const auto& of) {
    std::printf(" %s", what);
    for (const double v : of) std::printf(" %.1e", v);
  };
  // What each part may be off by, of its peak in white: over every colour, and in white.
  const double most[4][2] = {{6e-4, 6e-4}, {1e-3, 2e-4}, {3e-3, 2e-4}, {.02, 2e-3}};
  for (std::size_t p = 0; p < 4; ++p) {
    std::printf("[strand] the mean over its width, part %zu, most by colour 1, .9, .6, .3, .1, 0:", p);
    line("of its peak in white", white[p]), line("; of its peak in that colour", own[p]);
    std::printf("\n[strand]   by roughness .045, .06, .1, .15, .2, .3, .45, .6, .8, 1:");
    line("in white", plain[p]), line("; over all colours", coloured[p]);
    std::printf(", of its peak in white\n");
    for (std::size_t k = 0; k < std::size(roughness); ++k) {
      EXPECT_LT(coloured[p][k], most[p][0]) << "part " << p << ", roughness " << roughness[k];
      EXPECT_LT(plain[p][k], most[p][1]) << "part " << p << ", roughness " << roughness[k];
    }
  }
  std::printf("[strand]   part 3 goes evenly about it: most %.1e of the light\n", light3);
}

TEST_F(StrandGpu, AWhiteStrandSendsAllBack) {
  constexpr U kEach = 512;
  std::vector<Case> places, cells;
  for (const double rough : {.1, .3, .6, 1.})
    for (const double specular : {0., .5, 1., 3.})
      for (const double tilt : {-.1, .035})
        for (const double cosine : {1., .6, .1, .01}) {
          Case c;
          c.roughness = float(rough), c.specular = float(specular), c.tilt = float(tilt), c.sine = float(std::sqrt(1 - cosine * cosine));
          cells.push_back(c);
          for (const double h : {0., .7, -.98}) c.h = float(h), places.push_back(c);
        }
  const auto worst = [&](const char* kernel, const std::vector<Case>& cases) {
    const auto got = run(kernel, cases, kEach, 1);
    Worst o;
    for (std::size_t i = 0; i < cases.size(); ++i) {
      double sum = 0;
      for (std::size_t k = 0; k < kEach; ++k) sum += got[i * kEach + k][0];
      o.add(sum - 1, cases[i]);
    }
    return o;
  };
  const Worst place = worst("csWhole", places), cell = worst("csWholeCell", cells);
  std::printf("[strand] a white strand sends back 1 at one place: most %.2e off (%s)\n", place.most, place.where().c_str());
  std::printf("[strand] and as the mean over its width: most %.2e off (%s)\n", cell.most, cell.where().c_str());
  EXPECT_LT(place.most, 1e-4);
  EXPECT_LT(cell.most, 1e-4);
}

}  // namespace
}  // namespace palladion::render::light
