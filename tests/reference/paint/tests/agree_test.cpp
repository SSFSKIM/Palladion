// The renderer by area against points of the definition: two ways that share the picture and nothing else.
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <random>
#include <sstream>
#include <thread>

#include "palladion/reference/overlay.h"
#include "palladion/reference/point_picture.h"
#include "random_picture.h"
#include "soft.h"

namespace palladion::reference {
namespace {

using testing::random_picture;
using testing::Wants;

std::uint64_t mixed(std::uint64_t z) {
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}

struct Tally {
  std::mutex mutex;
  double z2 = 0;
  long n = 0;
  double worst = 0;
  std::ostringstream failures;
  int failed = 0;
  int again = 0;  // pixels taken again
};

// The mean over a pixel's square from kBatches sets of side x side points, one in each small square of a grid.
constexpr int kBatches = 16;
struct Points {
  double mean[4], error[4];  // in codes, the error
};
template <class Unit>
Points points(const Picture& f, int i, int j, int side, bool ground, Unit&& unit) {
  double sum[4] = {}, squares[4] = {};
  const std::function<double()> random = unit;
  for (int b = 0; b < kBatches; ++b) {
    double part[4] = {};
    for (int y = 0; y < side; ++y)
      for (int x = 0; x < side; ++x) {
        const Rgba v = at_point(f, {i + (x + unit()) / side, j + (y + unit()) / side}, ground, &random);
        part[0] += v.r;
        part[1] += v.g;
        part[2] += v.b;
        part[3] += v.a;
      }
    for (int q = 0; q < 4; ++q) {
      part[q] /= side * side;
      sum[q] += part[q];
      squares[q] += part[q] * part[q];
    }
  }
  Points out;
  for (int q = 0; q < 4; ++q) {
    out.mean[q] = sum[q] / kBatches;
    out.error[q] = 255 * std::sqrt(std::max(0.0, squares[q] / kBatches - out.mean[q] * out.mean[q]) / (kBatches - 1));
  }
  return out;
}

void judge(std::uint64_t seed, const Wants& wants, int pixels, Tally& tally) {
  const Picture f = random_picture(seed, wants);
  OverlayOptions options;
  options.threads = 1;
  const Overlay overlay(f, options);
  const bool ground = seed % 2 != 0;
  const auto start = std::chrono::steady_clock::now();
  const OverlayImage image = overlay.draw(ground ? Ground::Background : Ground::Nothing);
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  const long rough = std::count_if(image.error.begin(), image.error.end(), [](float e) { return e > 0.25f; });
  if (seconds > 2 || rough > 0) {
    std::string levels;
    for (int k = 1; k <= 6; ++k) levels += " " + std::to_string(std::count(image.level.begin(), image.level.end(), k));
    std::printf("seed %llu took %.1f s, %ld values over the tolerance; pixels by level%s\n", static_cast<unsigned long long>(seed), seconds,
                rough, levels.c_str());
  }
  std::uint64_t s = seed * 104729;
  const auto unit = [&] { return double(mixed(s += 0x9E3779B97F4A7C15ull) >> 11) * 0x1p-53; };
  for (int k = 0; k < pixels; ++k) {
    const int i = int(unit() * f.width), j = int(unit() * f.height);
    const double* area = &image.rgba[(std::size_t(j) * std::size_t(f.width) + std::size_t(i)) * 4];
    const float* stated = &image.error[(std::size_t(j) * std::size_t(f.width) + std::size_t(i)) * 4];
    // A sliver of the area of a few points can be missed by all of them: a pixel that is off is taken again with many
    // times the points before it counts.
    int few = wants.edges ? 8 : 16, many = wants.edges ? 32 : 128;  // a point of a soft edge takes long
    if (const char* more = std::getenv("PALLADION_EXACT_POINTS")) few = std::atoi(more), many = std::max(few, many);
    for (int side : {few, many}) {
      const Points p = points(f, i, j, side, ground, unit);
      double worst = 0;
      std::ostringstream said;
      for (int q = 0; q < 4; ++q) {
        const double off = 255 * (area[q] - p.mean[q]);
        const double bound = 6 * p.error[q] + double(stated[q]) + 255.0 / (kBatches * side * side);
        worst = std::max(worst, std::fabs(off) / bound);
        said << "seed " << seed << " pixel " << i << "," << j << " channel " << q << ": area " << area[q] << ", points "
             << p.mean[q] << ", off by " << off << " codes, points' error " << p.error[q] << ", stated " << stated[q] << "\n";
      }
      std::scoped_lock lock(tally.mutex);
      if (side == few)
        for (int q = 0; q < 4; ++q)
          if (p.error[q] > 0.02) {
            tally.z2 += std::pow(255 * (area[q] - p.mean[q]) / p.error[q], 2);
            ++tally.n;
            if (std::getenv("PLD_Z") && std::fabs(255 * (area[q] - p.mean[q])) > 2.5 * p.error[q]) std::printf("Z %llu %d,%d,%d off %.4f error %.4f stated %.4f level %d\n", (unsigned long long)seed, i, j, q, 255 * (area[q] - p.mean[q]), p.error[q], double(stated[q]), image.level[std::size_t(j) * std::size_t(f.width) + std::size_t(i)]);
          }
      if (worst <= 1) {
        tally.worst = std::max(tally.worst, worst);
        break;
      }
      ++tally.again;
      if (side == many && tally.failed++ < 5) tally.failures << said.str();
    }
  }
}

void agree(const Wants& wants, std::uint64_t first, int count, int pixels) {
  count = (count + testing::kShare - 1) / testing::kShare;
  if (const char* more = std::getenv("PALLADION_EXACT_CASES")) count = std::atoi(more);
  if (const char* one = std::getenv("PALLADION_EXACT_SEED")) first = std::uint64_t(std::atoll(one));
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  Tally tally;
  std::atomic<int> next{0};
  std::vector<std::thread> pool;
  for (unsigned t = 0; t < std::max(1u, std::thread::hardware_concurrency() / 4); ++t)
    pool.emplace_back([&] {
      for (int i; (i = next.fetch_add(1)) < count;) judge(first + std::uint64_t(i), wants, pixels, tally);
    });
  for (auto& t : pool) t.join();
  EXPECT_EQ(tally.failed, 0) << tally.failures.str();
  ASSERT_GT(tally.n, 0);
  const double spread = std::sqrt(tally.z2 / double(tally.n));
  std::printf("%d pictures, %ld values: spread %.3f of the points' own error (1.07 expected), worst %.2f of the bound, %d taken again\n",
              count, tally.n, spread, tally.worst, tally.again);
  EXPECT_LT(spread, testing::most_spread(tally.n));
}

void tell(const Picture& f, P2 p) {
  for (std::size_t g = 1; g < f.groups.size(); ++g)
    std::printf("  group %zu in %u: opacity %.3f blend %d mask %d luminance %d masked %d\n", g, f.groups[g].parent,
                f.groups[g].opacity, int(f.groups[g].blend), f.groups[g].is_mask, f.groups[g].luminance, f.groups[g].masked);
  for (std::size_t d = 0; d < f.draws.size(); ++d) {
    bool shows = covers(f, f.draws[d].region, p);
    for (std::uint32_t c : f.draws[d].clips) shows = shows && covers(f, c, p);
    if (const SoftEdge* e = f.draws[d].edge.get())
      std::printf("  its edge: softness %.4f places %zu stops %zu grain %.3f net %d in other coordinates %d\n", e->softness, e->places.size(), e->stops.size(), e->image ? e->grain : 0, e->net != nullptr, f.draws[d].to_edge[1] != 0);
    std::printf("  draw %zu in group %u: shows %d alpha %.3f paint %d space %d spread %d premultiplied %d color %.3f %.3f %.3f %.3f\n", d,
                f.draws[d].group, shows, f.draws[d].alpha, int(f.draws[d].paint.kind), int(f.draws[d].paint.space),
                int(f.draws[d].paint.spread), f.draws[d].paint.premultiplied, f.draws[d].paint.color[0],
                f.draws[d].paint.color[1], f.draws[d].paint.color[2], f.draws[d].paint.color[3]);
  }
}

// Few pictures of each family, as every landing draws them, under the sanitizers too: agree.sh draws as many as it is told.
TEST(Agree, Fills) { agree({.strokes = false, .gradients = false, .groups = false}, 1, 100, 12); }
TEST(Agree, Strokes) { agree({.strokes = true, .gradients = false, .groups = false}, 100001, 100, 12); }
TEST(Agree, Widths) { agree({.strokes = true, .gradients = false, .groups = false, .widths = true}, 2100001, 40, 12); }
TEST(Agree, Gradients) { agree({.strokes = false, .gradients = true, .groups = false}, 200001, 100, 12); }
TEST(Agree, Groups) { agree({.strokes = true, .gradients = true, .groups = true}, 300001, 20, 12); }

TEST(Planes, TheNormalIsThePlanesNotTheSlopeOfItsDepthInThePicture) {
  Picture f;
  f.width = f.height = 1;
  f.regions.push_back({{{{0, 0}, {{1, {P2{1, 0}}}, {1, {P2{1, 1}}}, {1, {P2{0, 1}}}}, true}}});
  Paint& p = f.draws.emplace_back().paint;
  p.kind = Paint::Kind::Form;
  p.color = {0, 0, 0, 1};
  p.to_gradient = {1, 0, 0, 1, -0.25, -0.5};  // the pixel's centre is (0.25, 0)
  auto form = std::make_shared<Paint::Form>();
  p.form = form;
  auto& plane = form->pieces.emplace_back();
  plane.shape = Paint::Form::Piece::Shape::Plane;
  auto& light = form->lights.emplace_back();
  light.stops = {{0, {0, 0, 0, 1}}, {1, {1, 1, 1, 1}}};
  light.at = 0.6, light.softness = 1;
  // Both lamps are one reach away with a cosine of 0.6: half the light, midway along the ramp.
  const auto check = [&] {
    EXPECT_NEAR(at_point(f, {0.5, 0.5}, false).r, 0.25, 1e-12);
    EXPECT_NEAR(Overlay(f).at(0.5, 0.5).r, 0.25, 1e-12);
  };
  plane.from = {0, 1, 0, 2}, plane.to = {0, 1, 0.5, 0};  // P = (0.75, -2, -4)
  light.lamp = {0.75, 1, 0}, light.reach = 5;
  check();
  plane.from = {0, 0.6, 0.8, 0.8}, plane.to = {};  // an eye infinitely far away: P = (0.25, 0, -1)
  light.lamp = {0.25, 1, -1}, light.reach = 1;
  check();
}

// A smoothed image drawn a little smaller than it is, much smaller, and out of all proportion.
TEST(Images, DrawnSmaller) {
  Picture f;
  f.width = 24;
  f.height = 3;
  f.regions.push_back({{{{0, 0}, {{1, {P2{24, 0}}}, {1, {P2{24, 3}}}, {1, {P2{0, 3}}}}, true}}});
  auto image = std::make_shared<Pixels>();
  image->width = 40;
  image->height = 1;
  for (int k = 0; k < 40; ++k) {
    const std::uint8_t v = k * k % 7 < 3 ? 255 : 0;  // black and white, so that the cubic overshoots
    image->rgba.insert(image->rgba.end(), {v, v, v, 255});
  }
  Draw d;
  d.paint.kind = Paint::Kind::Image;
  d.paint.image = image;
  f.draws.push_back(d);
  for (const double times : {1.02, 1.06, 1.118, 1.3, 3.7, 4000.0}) {
    f.draws[0].paint.to_gradient = {times, 0, 0, 1, 0.144, 0};
    const OverlayImage drawn = Overlay(f).draw(Ground::Nothing);
    const double side = std::sqrt(times * times - 1);
    const auto pixel = [&](double u) { return double(image->rgba[std::size_t(std::clamp(int(std::floor(u)), 0, 39)) * 4]) / 255; };
    const auto weight = [](double t) {
      t = std::fabs(t);
      return t < 1 ? 1.5 * t * t * t - 2.5 * t * t + 1 : t < 2 ? -0.5 * t * t * t + 2.5 * t * t - 4 * t + 2 : 0;
    };
    for (int i = 0; i < 24; ++i) {
      double want = 0;
      constexpr int n = 40000;
      for (int k = 0; k < n && times < 100; ++k) {
        const double u = (i + 0.5) * times + 0.144 + side * ((k + 0.5) / n - 0.5), first = std::floor(u - 0.5) + 0.5;
        double v = 0;
        for (int q = -1; q < 3; ++q) v += weight(u - first - q) * pixel(first + q);
        want += std::clamp(v, 0.0, 1.0) / n;
      }
      const std::size_t at = std::size_t(24 + i) * 4;
      if (times < 100)
        EXPECT_LE(255 * std::fabs(drawn.rgba[at] - want), double(drawn.error[at]) + 0.05) << times << " " << i;
      else
        EXPECT_EQ(drawn.error[at], 255.0F);
    }
  }
}

TEST(Agree, Images) { agree({.strokes = true, .gradients = false, .groups = false, .images = true}, 700001, 50, 12); }
// A strip with a narrow soft edge on a floor that is seen as far as past its horizon: the edge's lines have an end back there.
TEST(Tilts, ASoftEdgePastTheHorizon) {
  std::mt19937_64 r(5);
  std::uniform_real_distribution<double> unit(0, 1);
  const std::function<double()> random = [&] { return unit(r); };
  for (int k = 0; k < 16; k += testing::kShare) {
    Picture f;
    f.width = f.height = 12;
    f.tilts.push_back({1, 0, 6, 0, 0, 1.5, 0, -0.1, 1});  // (x, y) to (6 + x / w, 1.5 / w), w = 1 - y / 10
    const double x0 = -0.4 - k / 64.0, x1 = 0.7;
    f.regions.push_back({{{{-30, -30}, {{1, {P2{30, -30}}}, {1, {P2{30, 40}}}, {1, {P2{-30, 40}}}}, true}}});
    f.regions.back().tilt = 0;
    Draw d;
    d.tilt = 0;
    d.paint.color = {1, 1, 1, 1};
    auto e = std::make_shared<SoftEdge>();
    e->outline = {{{{x0, -20}, {{1, {P2{x1, -20}}}, {1, {P2{x1, 35}}}, {1, {P2{x0, 35}}}}, true}}};
    e->softness = 0.01;
    d.edge = e;
    f.draws.push_back(d);
    const OverlayImage image = Overlay(f).draw(Ground::Nothing);
    for (const auto& [x, j] : {std::pair(x0, 2), std::pair(x0, 4), std::pair(x1, 3), std::pair(x1, 5)}) {
      const int i = int(std::floor(6 + x * (j + 0.5) / 1.5));
      double sum = 0, squares = 0;
      constexpr int sets = 16, side = 60;
      for (int s = 0; s < sets; ++s) {
        double part = 0;
        for (int y = 0; y < side; ++y)
          for (int u = 0; u < side; ++u) part += at_point(f, {i + (u + unit(r)) / side, j + (y + unit(r)) / side}, false, &random).a / (side * side);
        sum += part, squares += part * part;
      }
      const double mean = sum / sets, error = std::sqrt(std::max(0.0, squares / sets - mean * mean) / (sets - 1));
      const std::size_t v = std::size_t(j * 12 + i) * 4 + 3;
      EXPECT_NEAR(255 * image.rgba[v], 255 * mean, 255 * 6 * error + double(image.error[v]) + 0.02) << k << " pixel " << i << "," << j << " stated " << image.error[v];
    }
  }
}
// Laid down as they were seen on a plane.
TEST(Agree, Tilted) { agree({.strokes = true, .gradients = true, .groups = true, .tilts = true}, 2200042, 8, 12); }
TEST(Agree, TiltedPaints) { agree({.strokes = true, .gradients = false, .groups = false, .images = true, .nets = true, .lit = true, .edges = true, .tilts = true}, 2300001, 6, 12); }
TEST(Agree, TiltedBlurs) { agree({.strokes = true, .gradients = false, .groups = false, .blurs = true, .tilts = true}, 2400001, 10, 12); }
// A box blurred along one axis alone: spread there, and across it as sharp as it is, wherever its sides lie in a pixel.
TEST(Blur, ABoxAlongOneAxis) {
  const auto encoded = [](double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; };
  const auto cdf = [](double z) { return 0.5 * std::erfc(-z / std::sqrt(2.0)); };
  const auto mean = [&](double edge, double sigma, double at) {  // of what lies right of an edge, over [at, at + 1]
    const auto to = [&](double x) {
      const double z = (x - edge) / sigma;
      return sigma * (z * cdf(z) + std::exp(-0.5 * z * z) / std::sqrt(2 * M_PI));
    };
    return to(at + 1) - to(at);
  };
  for (const bool light : {false, true})
    for (const int axis : {0, 1})
      for (const double side : {4.0, 4.003, 4.97, 4.5})
        for (const double sigma : {0.3, 2.5}) {
          // Its lower half is half as dark: of two draws that meet at 6.25 along the blur.
          auto source = std::make_shared<Picture>();
          const auto at = [&](double u, double v) { return axis ? P2{v, u} : P2{u, v}; };
          for (const auto& [a, b, c] : {std::tuple(5.5, 6.25, 1.0), std::tuple(6.25, 9.0, 0.5)}) {
            source->regions.push_back({{{at(a, side), {{1, {at(b, side)}}, {1, {at(b, 7)}}, {1, {at(a, 7)}}}, true}}});
            Draw d;
            d.region = std::uint32_t(source->regions.size() - 1);
            d.paint.color = {c, c, c, 1};
            source->draws.push_back(d);
          }
          Picture f;
          f.width = f.height = 14;
          f.regions.push_back({{{{0, 0}, {{1, {P2{14, 0}}}, {1, {P2{14, 14}}}, {1, {P2{0, 14}}}}, true}}});
          Draw d;
          d.paint.kind = Paint::Kind::Soft;
          d.paint.space = light ? Paint::Space::Linear : Paint::Space::Encoded;
          d.paint.source = source;
          d.paint.sigma[std::size_t(axis)] = sigma;
          f.draws.push_back(d);
          const OverlayImage image = Overlay(f).draw(Ground::Nothing);
          for (int v = 2; v < 9; ++v)
            for (int u = 0; u < 14; ++u) {
              const double* c = &image.rgba[std::size_t((axis ? u : v) * 14 + (axis ? v : u)) * 4];
              const double tall = std::clamp(v + 1 - side, 0.0, 1.0) * (v < 7);
              const double first = mean(5.5, sigma, u) - mean(6.25, sigma, u), second = mean(6.25, sigma, u) - mean(9, sigma, u);
              EXPECT_NEAR(c[3], tall * (first + second), 2e-5) << light << axis << " " << side << " " << sigma << " at " << u << " " << v;
              if (!light) EXPECT_NEAR(c[0], tall * (first + 0.5 * second), 2e-5) << axis << " " << side << " " << sigma << " at " << u << " " << v;
              if (light && first + second > 0.9999) {  // where all of it is covered, the light by itself
                double want = 0;
                for (int k = 0; k < 2000; ++k) {
                  const double x = u + (k + 0.5) / 2000, a = cdf((x - 5.5) / sigma) - cdf((x - 6.25) / sigma), b = cdf((x - 6.25) / sigma) - cdf((x - 9) / sigma);
                  want += encoded(a + b * std::pow((0.5 + 0.055) / 1.055, 2.4)) / 2000;
                }
                EXPECT_NEAR(c[0], tall * want, 1e-4) << axis << " " << side << " at " << u << " " << v;
              }
            }
        }
}
// What is thinner than a pixel across the one axis that a picture is blurred along: a stripe between two hard stops, a row
// of an image, a needle on a shape's side, a soft edge's end, and the streaks of a source that is one itself, the other way.
TEST(Blur, WhatIsThinAcrossAStreak) {
  std::mt19937_64 r(3);
  std::uniform_real_distribution<double> unit(0, 1);
  const std::function<double()> random = [&] { return unit(r); };
  const auto box = [](Picture& f, double x0, double y0, double x1, double y1) {
    f.regions.push_back({{{{x0, y0}, {{1, {P2{x1, y0}}}, {1, {P2{x1, y1}}}, {1, {P2{x0, y1}}}}, true}}});
    Draw d;
    d.region = std::uint32_t(f.regions.size() - 1);
    d.paint.color = {1, 1, 1, 1};
    f.draws.push_back(d);
    return &f.draws.back();
  };
  for (int kind = 0; kind < 6; ++kind)
    for (int k = 0; k < 16; k += 2 * testing::kShare + 1) {
      const double at = 3 + (k + 0.3) / 16;
      auto source = std::make_shared<Picture>();
      if (kind < 2) {
        Paint& p = box(*source, 1, 1, 9, 9)->paint;
        p.kind = kind ? Paint::Kind::Radial : Paint::Kind::Linear;
        const auto stop = [](double place, double c) { return Paint::Stop{place, {c, c, c, 1}}; };
        const double tall = 0.04;
        if (kind == 0) p.from = {5, 1, 0}, p.to = {5, 9, 0}, p.stops = {stop(0, 0), stop((at - 1) / 8, 0), stop((at - 1) / 8, 1), stop((at + tall - 1) / 8, 1), stop((at + tall - 1) / 8, 0), stop(1, 0)};
        else p.from = {5, at + 30, 0}, p.to = {5, at + 30, 60}, p.stops = {stop(0, 0), stop(0.5 - tall / 60, 0), stop(0.5 - tall / 60, 1), stop(0.5, 1), stop(0.5, 0), stop(1, 0)};
      } else if (kind == 2) {  // forty rows in two pixels, one of them white
        auto image = std::make_shared<Pixels>();
        image->width = 1, image->height = 40;
        for (int n = 0; n < 40; ++n) image->rgba.insert(image->rgba.end(), {std::uint8_t(n == 17 ? 255 : 0), 0, 0, 255});
        Paint& p = box(*source, 1, 1, 9, 9)->paint;
        p.kind = Paint::Kind::Image, p.image = image, p.pixelated = true;
        p.to_gradient = {0.1, 0, 0, 20, 0, 17 - 20 * at};
      } else if (kind == 3) {
        box(*source, -9, 1, 1, 9);
        source->regions.back().contours[0].segments.insert(source->regions.back().contours[0].segments.begin() + 1, {{1, {P2{1, at}}}, {1, {P2{3, at + 0.02}}}, {1, {P2{1, at + 0.05}}}});
      } else if (kind == 4) {
        Draw& d = *box(*source, 0, 0, 10, 10);
        auto e = std::make_shared<SoftEdge>();
        e->outline = {{{{1, at}, {{1, {P2{9, at}}}, {1, {P2{9, 9}}}, {1, {P2{1, 9}}}}, true}}};
        e->softness = 0.05;
        d.edge = e;
      } else {
        auto inner = std::make_shared<Picture>();
        box(*inner, 2, at, 4, at + 0.05);
        Paint& p = box(*source, 0, 0, 10, 10)->paint;
        p.kind = Paint::Kind::Soft, p.source = inner;
        const double turn = 0.02;  // so that it isn't the outer one's axis
        p.to_gradient = {std::cos(turn), std::sin(turn), -std::sin(turn), std::cos(turn), 0, 0};
        if (k % 2) p.sigma = {1.5, 0};
        else p.sigma = {0, 1.5};
      }
      Picture f;
      f.width = f.height = 10;
      Paint& p = box(f, 0, 0, 10, 10)->paint;
      p.kind = Paint::Kind::Soft;
      p.source = source;
      p.sigma = {kind == 3 ? 5.0 : 1.0, 0};
      const OverlayImage image = Overlay(f).draw(Ground::Nothing);
      for (const auto& [i, j] : {std::pair(2, 3), std::pair(5, 3), std::pair(6, 3)}) {
        double sum = 0, squares = 0;
        constexpr int sets = 16, side = 40;
        for (int s = 0; s < sets; ++s) {
          double part = 0;
          for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) part += at_point(f, {i + (x + unit(r)) / side, j + (y + unit(r)) / side}, false, &random).r / (side * side);
          sum += part, squares += part * part;
        }
        const double mean = sum / sets, error = std::sqrt(std::max(0.0, squares / sets - mean * mean) / (sets - 1));
        const std::size_t v = std::size_t(j * 10 + i) * 4;
        EXPECT_NEAR(255 * image.rgba[v], 255 * mean, 255 * 6 * error + double(image.error[v]) + 0.02) << "kind " << kind << " at " << at << " pixel " << i << "," << j << " stated " << image.error[v];
        EXPECT_LT(image.error[v], 0.25F) << "kind " << kind << " at " << at << " pixel " << i << "," << j;
      }
    }
}
// Blurred along one axis alone.
TEST(Agree, Streaks) { agree({.strokes = true, .gradients = false, .groups = false, .blurs = true, .streaks = true}, 2500014, 12, 12); }
// With soft edges in the source too it agrees as well, and takes minutes a picture.
TEST(Agree, StreaksOfPaints) { agree({.strokes = true, .gradients = false, .groups = false, .blurs = true, .images = true, .lit = true, .streaks = true}, 2700001, 7, 12); }
// On nets that lie bent and over themselves, and light as a paint.
TEST(Agree, OnNets) { agree({.strokes = true, .gradients = true, .groups = false, .images = true, .nets = true}, 900001, 30, 12); }
TEST(Agree, Lit) { agree({.strokes = true, .gradients = false, .groups = false, .lit = true}, 1000001, 30, 12); }
TEST(Agree, LitOnNets) { agree({.strokes = false, .gradients = false, .groups = false, .nets = true, .lit = true}, 1100001, 20, 12); }
// Lights on a gradient, an image or a field.
TEST(Agree, LitPaints) { agree({.strokes = true, .gradients = false, .groups = false, .lit = true, .based = true}, 1700001, 30, 12); }
TEST(Agree, LitPaintsOnNets) { agree({.strokes = false, .gradients = false, .groups = false, .nets = true, .lit = true, .edges = true, .based = true}, 1800001, 20, 12); }
// What takes the lamps from a form.
TEST(Agree, Shadows) { agree({.strokes = true, .gradients = false, .groups = false, .lit = true, .cast = true}, 1900001, 30, 12); }
TEST(Agree, ShadowsOnNets) { agree({.strokes = false, .gradients = false, .groups = false, .nets = true, .lit = true, .based = true, .cast = true}, 2000001, 20, 12); }
TEST(Agree, Torn) { agree({.strokes = false, .gradients = false, .groups = false, .lit = true, .cast = true, .torn = true}, 2800001, 16, 12); }
TEST(Agree, TornOnNets) { agree({.strokes = false, .gradients = false, .groups = false, .nets = true, .lit = true, .based = true, .cast = true, .torn = true}, 2900061, 12, 12); }
// Each place reads the strokes' own pixel that it lies in, so one of the frame's is the mean of two by their parts of it.
TEST(Torn, StrokesAreReadUnsmoothed) {
  Picture f;
  f.width = f.height = 8;
  f.regions.push_back({{{{0, 0}, {{1, {P2{8, 0}}}, {1, {P2{8, 8}}}, {1, {P2{0, 8}}}}, true}}});
  auto form = std::make_shared<Paint::Form>();
  Paint::Form::Light light;
  light.stops = {{0, {0, 0, 0, 1}}, {1, {1, 1, 1, 1}}};
  light.far = true, light.lamp = {0, 0, 1}, light.at = 1, light.softness = 1, light.grain = 0.05;  // t is 0.05 h
  form->lights.push_back(light);
  form->torn = 0.5, form->stroke_reach = 1;
  auto strokes = std::make_shared<Pixels>();
  strokes->width = 2, strokes->height = 1;
  strokes->rgba = {128, 128, 0, 255, 128, 128, 255, 255};
  Draw d;
  d.paint.kind = Paint::Kind::Form;
  d.paint.color = {0, 0, 0, 1};
  d.paint.form = form, d.paint.image = strokes;
  d.paint.to_image = {0.1, 0, 0, 0.1, 1 - 0.43, 0};  // the two meet at x = 4.3
  f.draws.push_back(d);
  const OverlayImage drawn = Overlay(f).draw(Ground::Nothing);
  const double low = 0.5 - 0.025 / 0.55, high = 0.5 + 0.025 / 0.55;
  for (int i = 0; i < 8; ++i) {
    const double share = std::clamp(4.3 - i, 0.0, 1.0);
    EXPECT_NEAR(drawn.rgba[std::size_t(24 + i) * 4], share * low + (1 - share) * high, 5e-5) << i;
  }
}

TEST(Agree, TornStreaks) { agree({.strokes = false, .gradients = false, .groups = false, .blurs = true, .lit = true, .cast = true, .streaks = true, .torn = true}, 3000018, 12, 12); }
// A stroke of 256 of its image's pixels to one of the frame's, each of which shows the same small part of the form: a hard border
// at a tenth of that from its side is in none of a few points, in all of them alike.
TEST(Torn, WhatEveryCellShowsAlike) {
  constexpr double cell = 1.0 / 16;
  Picture f;
  f.width = f.height = 2;
  f.regions.push_back({{{{0, 0}, {{1, {P2{2, 0}}}, {1, {P2{2, 2}}}, {1, {P2{0, 2}}}}, true}}});
  auto form = std::make_shared<Paint::Form>();
  Paint::Form::Piece ball;
  const P2 middle{15.5 * cell, 15.5 * cell};
  ball.from = ball.to = {middle.x, middle.y, 0, 5};
  form->pieces.push_back(ball);
  Paint::Form::Light light;
  light.stops = {{0, {1, 1, 1, 1}}, {1, {0, 0, 0, 1}}};
  light.far = true, light.lamp = {1, 0, 0}, light.at = 0.4 * cell / 5;
  form->lights.push_back(light);
  form->torn = 1, form->stroke_reach = 127 * cell;
  auto strokes = std::make_shared<Pixels>();
  strokes->width = strokes->height = 32;
  for (int y = 0; y < 32; ++y)
    for (int x = 0; x < 32; ++x)
      for (const int c : {128 + 15 - x, 128 + 15 - y, 128, 255}) strokes->rgba.push_back(std::uint8_t(c));
  Draw d;
  d.paint.kind = Paint::Kind::Form;
  d.paint.color = {0, 0, 0, 1};
  d.paint.form = form, d.paint.image = strokes;
  d.paint.to_image = {16, 0, 0, 16, 0, 0};
  f.draws.push_back(d);
  const OverlayImage drawn = Overlay(f).draw(Ground::Nothing);
  for (std::size_t k = 0; k < 4; ++k) {
    EXPECT_NEAR(255 * drawn.rgba[4 * k], 25.5, 0.25) << k;
    EXPECT_LE(drawn.error[4 * k], 0.25F) << k;
  }
}

// The edge of a shadow that widens with the way begins narrow, and a small ball far beside it is no nearer for that.
TEST(Shadows, NoneBesideASmallBallWhoseEdgeWidens) {
  Picture f;
  f.width = f.height = 10;
  f.regions.push_back({{{{0, 0}, {{1, {P2{10, 0}}}, {1, {P2{10, 10}}}, {1, {P2{0, 10}}}}, true}}});
  auto form = std::make_shared<Paint::Form>();
  Paint::Form::Light light;
  light.stops = {{0, {1, 1, 1, 1}}, {1, {1, 1, 1, 1}}};
  light.far = true, light.lamp = {1, 0, 0}, light.shadowed = 1;
  form->lights.push_back(light);
  Paint::Form::Caster by;
  Paint::Form::Piece ball;
  ball.from = ball.to = {5.3, 25, 0, 0.1};
  by.capsules.push_back(ball);
  form->casters.push_back(by);
  form->shadow_softness = 0.05, form->shadow_spread = 0.5;
  Draw d;
  d.paint.kind = Paint::Kind::Form;
  d.paint.color = {0, 0, 0, 1};
  d.paint.form = form;
  f.draws.push_back(d);
  const OverlayImage drawn = Overlay(f).draw(Ground::Nothing);
  for (std::size_t k = 0; k < drawn.rgba.size(); ++k) {
    EXPECT_NEAR(drawn.rgba[k], 1, 1e-9) << k;
    EXPECT_LE(drawn.error[k], 0.25F) << k;
  }
}
// Shadows that all of a pixel's first points miss: a limb whose edge shows by a sliver beside the shape's, and a ball pressed
// flat that the light leaves within the reach though its middle lies past it.
TEST(Shadows, ThatNoFirstPointSees) {
  for (const bool pressed : {false, true}) {
    Picture f;
    f.width = f.height = 10;
    const double from = pressed ? 1 : 3.4;
    f.regions.push_back({{{{from, 1}, {{1, {P2{9, 1}}}, {1, {P2{9, 9}}}, {1, {P2{from, 9}}}}, true}}});
    auto form = std::make_shared<Paint::Form>();
    Paint::Form::Light light;
    light.stops = {{0, {1, 1, 1, 1}}, {1, {1, 1, 1, 1}}};
    light.far = true, light.lamp = {pressed ? 1.0 : 0.0, 0, 1}, light.shadowed = 1;
    form->lights.push_back(light);
    Paint::Form::Caster by;
    Paint::Form::Piece limb;
    if (pressed) {  // 5 by 0.08 by 5, 8 high
      by.place = {8, 0, 0, 0.128, 12, 4.415}, by.rise = 8;
      const double r = 0.625;
      limb.from = limb.to = {0, 0, 0, r}, limb.flat = 5 / (r * std::sqrt(8 * 0.128));
      form->shadow_reach = 6;
    } else {
      limb.from = {3.25, 0, 5, 0.19}, limb.to = {3.25, 10, 5, 0.19};
    }
    by.capsules.push_back(limb);
    form->casters.push_back(by);
    Draw d;
    d.paint.kind = Paint::Kind::Form;
    d.paint.color = {0, 0, 0, 1};
    d.paint.form = form;
    f.draws.push_back(d);
    const OverlayImage drawn = Overlay(f).draw(Ground::Nothing);
    double shaded = 0;
    for (int i = 0; i < 9; ++i) {
      constexpr int n = 500;
      double mean = 0, cover = 0;
      for (int b = 0; b < n; ++b)
        for (int a = 0; a < n; ++a) {
          const Rgba v = at_point(f, {i + (a + 0.5) / n, 4 + (b + 0.5) / n}, false);
          mean += v.r / (n * n), cover += v.a / (n * n);
        }
      const std::size_t at = std::size_t(40 + i) * 4;
      EXPECT_LE(255 * std::fabs(drawn.rgba[at] - mean), double(drawn.error[at]) + 0.6) << pressed << " " << i;
      EXPECT_LE(drawn.error[at], 0.25F) << pressed << " " << i;
      shaded = std::max(shaded, 255 * (cover - mean));
    }
    EXPECT_GT(shaded, 5) << pressed;
  }
}
// Fills that end softly, and grain in their edges and between their gradients' colours.
TEST(Agree, Edges) { agree({.strokes = false, .gradients = false, .groups = false, .edges = true}, 1300001, 24, 12); }
TEST(Agree, Grain) { agree({.strokes = false, .gradients = true, .groups = false, .images = true, .edges = true}, 1400001, 24, 12); }
TEST(Agree, GrainOnNets) { agree({.strokes = false, .gradients = true, .groups = true, .nets = true, .lit = true, .edges = true}, 1500001, 8, 10); }
TEST(Agree, BlurredEdges) { agree({.strokes = false, .gradients = false, .groups = false, .blurs = true, .edges = true}, 1600001, 4, 12); }
TEST(Agree, LitAndBlurred) { agree({.strokes = false, .gradients = false, .groups = false, .blurs = true, .lit = true}, 1200001, 8, 12); }
TEST(Agree, BlurredImages) { agree({.strokes = false, .gradients = false, .groups = false, .blurs = true, .images = true}, 800001, 8, 12); }
TEST(Agree, Blurs) { agree({.strokes = true, .gradients = false, .groups = false, .blurs = true}, 500001, 20, 12); }

// Blurred half planes have a closed form, whatever part of a cell the edge cuts.
TEST(Blur, AnEdge) {
  auto f = std::make_shared<Picture>();
  const double edge = 0.3137;
  f->regions.push_back({{{{edge, -1e4}, {{1, {P2{1e4, -1e4}}}, {1, {P2{1e4, 1e4}}}, {1, {P2{edge, 1e4}}}}}}});
  Draw d;
  d.paint.color = {1, 0.5, 0, 1};
  d.alpha = 0.8;
  f->draws.push_back(d);
  for (const std::array<double, 2> sigma : {std::array{1.0, 1.0}, std::array{0.07, 3.0}, std::array{40.0, 0.5}})
    for (int level = 0; level < 3; ++level) {
      const soft::Field field(f, sigma, false);
      double worst = 0;
      for (int k = 0; k < 400; ++k) {
        const double z = -4 + 8 * (k + 0.37) / 400;
        const double want = 0.8 * 0.5 * std::erfc(-z / std::sqrt(2.0));
        const Rgba v = field.at({edge + z * sigma[0], 0.1 * k}, level);
        worst = std::max({worst, std::fabs(v.a - want), std::fabs(v.r - want), std::fabs(v.g - 0.5 * want)});
      }
      std::printf("sigma %.2f %.2f level %d: at most %.5f codes\n", sigma[0], sigma[1], level, 255 * worst);
      EXPECT_LT(255 * worst, 0.15 / (1 << (2 * level)));
    }
}

// A bar of the source between two places, blurred by far less than a pixel, in the pixel at (2, 2): right, or known not to be.
TEST(Blur, FarFinerThanAPixel) {
  const auto cdf = [](double z) { return 0.5 * std::erfc(-z / std::sqrt(2.0)); };
  const auto mean = [&](double edge, double sigma) {  // of what lies right of an edge, over [2, 3]
    const auto integral = [&](double x) {
      const double z = (x - edge) / sigma;
      return sigma * (z * cdf(z) + std::exp(-0.5 * z * z) / std::sqrt(2 * 3.14159265358979323846));
    };
    return integral(3) - integral(2);
  };
  for (int k = 0; k < 32; ++k) {
      const double sigma = std::array{0.2, 0.05, 0.01, 0.003}[std::size_t(k % 4)];
      const auto [a, b] = std::array<std::pair<double, double>, 4>{{{2.05, 50.0}, {2.16, 2.21}, {2.95, 50.0}, {-50.0, 2.5}}}[std::size_t(k / 4 % 4)];
      const bool level = k >= 16;
      auto source = std::make_shared<Picture>();
      if (level)
        source->regions.push_back({{{{-50, a}, {{1, {P2{-50, b}}}, {1, {P2{50, b}}}, {1, {P2{50, a}}}}}}});
      else
        source->regions.push_back({{{{a, -50}, {{1, {P2{b, -50}}}, {1, {P2{b, 50}}}, {1, {P2{a, 50}}}}}}});
      Draw white;
      white.paint.color = {1, 1, 1, 1};
      source->draws.push_back(white);
      Picture f;
      f.width = f.height = 5;
      f.regions.push_back({{{{-9, -9}, {{1, {P2{9, -9}}}, {1, {P2{9, 9}}}, {1, {P2{-9, 9}}}}}}});
      Draw d;
      d.paint.kind = Paint::Kind::Soft;
      d.paint.source = source;
      d.paint.sigma = {level ? 4 * sigma : sigma, level ? sigma : 4 * sigma};
      f.draws.push_back(d);
      std::vector<std::uint8_t> only(25, 0);
      only[2 * 5 + 2] = 1;
      const OverlayImage image = Overlay(f).draw(Ground::Nothing, only.data());
      const std::size_t at = (2 * 5 + 2) * 4 + 3;
      EXPECT_LE(255 * std::fabs(image.rgba[at] - (mean(a, sigma) - mean(b, sigma))), double(image.error[at]) + 0.1) << sigma << " " << a << " " << level;
      EXPECT_EQ(image.error[at] > 0.25F, sigma < 0.005) << sigma << " " << a << " " << level;
    }
}

// Two colours far apart, blurred and blurred again in linear light: a cubic's rounding is no light without alpha.
TEST(Blur, InLightOverAnother) {
  const auto square = [](double x) { return Region{{{{x, 0}, {{1, {P2{x + 1, 0}}}, {1, {P2{x + 1, 1}}}, {1, {P2{x, 1}}}}}}}; };
  auto source = std::make_shared<Picture>();
  source->regions = {square(0), square(4.2)};
  for (std::uint32_t k = 0; k < 2; ++k) {
    Draw d;
    d.region = k;
    d.paint.color = {double(k), 0, 0, 1};
    source->draws.push_back(d);
  }
  auto once = std::make_shared<Picture>();
  once->regions.push_back({{{{-9, -9}, {{1, {P2{19, -9}}}, {1, {P2{19, 9}}}, {1, {P2{-9, 9}}}}}}});
  Draw d;
  d.paint.kind = Paint::Kind::Soft;
  d.paint.source = source;
  d.paint.sigma = {0.4, 0.4};
  once->draws.push_back(d);
  const soft::Field field(once, {0.5, 0.5}, true);
  EXPECT_NEAR(field.at({4.7, 0.5}, 1).r, field.at({4.7, 0.5}, 2).r, 1e-3);
}

// Any picture, against the mean of its points where the Gaussian draws them: a grid of its quantiles, jittered.
double quantile(double u) {
  double a = -9, b = 9;
  for (int k = 0; k < 50; ++k) {
    const double m = 0.5 * (a + b);
    (0.5 * std::erfc(-m / std::sqrt(2.0)) < u ? a : b) = m;
  }
  return 0.5 * (a + b);
}
TEST(Blur, AnyPicture) {
  constexpr int side = 160;
  const char* more = std::getenv("PALLADION_EXACT_CASES");
  const int pictures = more ? std::atoi(more) : (4 + testing::kShare - 1) / testing::kShare;
  double worst = 0;
  std::mutex mutex;
  std::atomic<int> next{0};
  std::vector<std::thread> pool;
  for (int t = 0; t < 12; ++t)
    pool.emplace_back([&] {
      for (int seed; (seed = next.fetch_add(1)) < pictures;) {
        const bool light = seed % 2 != 0;
        const auto f = std::make_shared<const Picture>(random_picture(600000 + std::uint64_t(seed), {.gradients = false, .groups = false}));
        std::uint64_t s = std::uint64_t(seed) + 77;
        const auto unit = [&] { return double(mixed(s += 0x9E3779B97F4A7C15ull) >> 11) * 0x1p-53; };
        const std::array<double, 2> sigma{std::exp(-1 + 3 * unit()), std::exp(-1 + 3 * unit())};
        const soft::Field field(f, sigma, light);
        for (int k = 0; k < 3; ++k) {
          const P2 p{unit() * 24, unit() * 16};
          double sum[4] = {};
          for (int j = 0; j < side; ++j)
            for (int i = 0; i < side; ++i) {
              const P2 q{p.x + sigma[0] * quantile((i + unit()) / side), p.y + sigma[1] * quantile((j + unit()) / side)};
              const Rgba c = at_point(*f, q, false);
              const auto one = [&](double v) {
                if (!light || c.a <= 0) return v;
                const double e = v / c.a;
                return c.a * (e > 0.04045 ? std::pow((e + 0.055) / 1.055, 2.4) : e / 12.92);
              };
              sum[0] += one(c.r) / (side * side);
              sum[1] += one(c.g) / (side * side);
              sum[2] += one(c.b) / (side * side);
              sum[3] += c.a / (side * side);
            }
          if (light && sum[3] > 0)
            for (int q = 0; q < 3; ++q) {
              const double l = sum[q] / sum[3];
              sum[q] = sum[3] * (l > 0.0031308 ? 1.055 * std::pow(l, 1 / 2.4) - 0.055 : 12.92 * l);
            }
          const Rgba v = field.at(p, 1);
          const double off = 255 * std::max({std::fabs(v.r - sum[0]), std::fabs(v.g - sum[1]), std::fabs(v.b - sum[2]), std::fabs(v.a - sum[3])});
          std::scoped_lock lock(mutex);
          worst = std::max(worst, off);
          EXPECT_LT(off, 0.6) << "seed " << seed << (light ? " in light" : "") << ", alpha " << v.a << " and " << sum[3];
        }
      }
    });
  for (auto& t : pool) t.join();
  std::printf("%d blurred points: at most %.3f codes from the points' mean\n", 3 * pictures, worst);
}

// `at` is the function whose mean `draw` takes.
TEST(Overlay, PointsOfItsOwn) {
  for (std::uint64_t seed = 1; seed <= 40; ++seed) {
    const Picture f = random_picture(400000 + seed, {});
    const Overlay overlay(f);
    int off = 0;
    std::uint64_t s = seed;
    for (int k = 0; k < 200; ++k) {
      const double x = double(mixed(s += 0x9E3779B97F4A7C15ull) >> 11) * 0x1p-53 * f.width;
      const double y = double(mixed(s += 0x9E3779B97F4A7C15ull) >> 11) * 0x1p-53 * f.height;
      const Rgba a = overlay.at(x, y), b = at_point(f, {x, y}, false);
      if (std::fabs(a.r - b.r) + std::fabs(a.g - b.g) + std::fabs(a.b - b.b) + std::fabs(a.a - b.a) <= 1e-4) continue;
      ++off;
      std::printf("seed %d at %.6f, %.6f: %.5f %.5f %.5f %.5f and %.5f %.5f %.5f %.5f\n", int(seed), x, y, a.r, a.g, a.b, a.a,
                  b.r, b.g, b.b, b.a);
      if (off == 1) tell(f, {x, y});
    }
    EXPECT_LE(off, 1) << "seed " << seed;  // a point between a curve and its chord
  }
}

// The same of soft edges and of grains, whose points take the most to work out.
TEST(Overlay, PointsOfSoftEdges) {
  double worst = 0;
  for (std::uint64_t seed = 1; seed <= 30 / testing::kShare; ++seed) {
    const Picture f = random_picture(1500000 + seed, {.strokes = false, .gradients = true, .groups = true, .nets = true, .lit = true, .edges = true});
    const Overlay overlay(f);
    int off = 0;
    std::uint64_t s = seed;
    const auto unit = [&] { return double(mixed(s += 0x9E3779B97F4A7C15ull) >> 11) * 0x1p-53; };
    for (int k = 0; k < 100; ++k) {
      const P2 p{unit() * f.width, unit() * f.height};
      const Rgba a = overlay.at(p.x, p.y), b = at_point(f, p, false, nullptr, true);
      const double apart = std::max({std::fabs(a.r - b.r), std::fabs(a.g - b.g), std::fabs(a.b - b.b), std::fabs(a.a - b.a)});
      if (apart <= 2e-3) {
        worst = std::max(worst, apart);
        continue;
      }
      if (off++ == 0) std::printf("seed %d at %.6f, %.6f: %.5f %.5f %.5f %.5f and %.5f %.5f %.5f %.5f\n", int(seed), p.x, p.y, a.r, a.g, a.b, a.a, b.r, b.g, b.b, b.a), tell(f, p);
      if (off == 1)
        for (std::size_t d = 0; d < f.draws.size(); ++d) {
          Picture alone = f;
          alone.draws = {f.draws[d]};
          alone.draws[0].group = 0;
          alone.draws[0].clips.clear();
          for (int with = 0; with < 2; ++with) {
            if (with == 1) alone.draws[0].edge = nullptr;
            const Rgba a = Overlay(alone).at(p.x, p.y), b = at_point(alone, p, false, nullptr, true);
            std::printf("  draw %zu alone%s: %.5f %.5f %.5f %.5f and %.5f %.5f %.5f %.5f\n", d, with ? " without its edge" : "", a.r, a.g, a.b, a.a, b.r, b.g, b.b, b.a);
          }
        }
    }
    EXPECT_LE(off, 1) << "seed " << seed;
  }
  std::printf("at most %.6f apart\n", worst);
}

Draw plain(std::uint32_t region, std::array<double, 4> color = {1, 1, 1, 1}) {
  Draw d;
  d.region = region;
  d.paint.color = color;
  return d;
}
Picture one(Region r) {
  Picture f;
  f.width = 24;
  f.height = 16;
  f.regions.push_back(std::move(r));
  f.draws.push_back(plain(0));
  return f;
}
// Points all over the frame, by the renderer and by the definition; and the means of its pixels.
void same(const Picture& f, const char* what) {
  const Overlay overlay(f);
  const OverlayImage image = overlay.draw(Ground::Nothing);
  std::uint64_t s = 5;
  const auto unit = [&] { return double(mixed(s += 0x9E3779B97F4A7C15ull) >> 11) * 0x1p-53; };
  int off = 0;
  for (int k = 0; k < 6000; ++k) {
    const P2 p{unit() * f.width, unit() * f.height};
    off += std::fabs(overlay.at(p.x, p.y).a - at_point(f, p, false).a) > 1e-6;
  }
  EXPECT_LE(off, 2) << what << ": points";
  for (int k = 0; k < 40; ++k) {
    const int i = int(unit() * f.width), j = int(unit() * f.height);
    const Points p = points(f, i, j, 16, false, unit);
    const std::size_t at = (std::size_t(j) * std::size_t(f.width) + std::size_t(i)) * 4 + 3;
    EXPECT_LE(std::fabs(255 * (image.rgba[at] - p.mean[3])), 6 * p.error[3] + double(image.error[at]) + 0.2) << what << " " << i << "," << j;
  }
}

TEST(Overlay, LevelEdgesBetweenPixelRows) {
  same(one({{{{2.3, 3.7}, {{1, {P2{9.6, 3.7}}}, {1, {P2{9.6, 8.2}}}, {1, {P2{2.3, 8.2}}}}, true}}}), "a box");
}
TEST(Overlay, HandlesFarAway) {
  same(one({{{{4, 14}, {{3, {P2{4, -3e17}, P2{20, 2e17}, P2{20, 14}}}}, true}}}), "a fill");
  // Not farther: the points of the definition leave out a billionth of the parameter at either end.
  Region r{{{{4, 14}, {{3, {P2{4, -3e6}, P2{20, 2e6}, P2{20, 14}}}}}}};
  r.stroke = true;
  r.half_width = 1.3;
  same(one(r), "a stroke");
}
TEST(Overlay, ACurveThatTurnsRoundTwiceInNoTime) {
  // Along x with the speed (t - 0.505)(t - 0.525): two turns, each with its disc, that reach past the curve's ends.
  const double a = 0.505, b = 0.525, k = 40, c = a * b, m = -(a + b);
  const auto x = [&](double t) { return 12 + k * (t * t * t / 3 + m * t * t / 2 + c * t) - 0.5 * k * (1.0 / 3 + m / 2 + c); };
  const auto v = [&](double t) { return k * (t * t + m * t + c); };
  Region r{{{{x(0), 8}, {{3, {P2{x(0) + v(0) / 3, 8}, P2{x(1) - v(1) / 3, 8}, P2{x(1), 8}}}}}}};
  r.stroke = true;
  r.half_width = 6;
  same(one(r), "a hairpin");
}
TEST(Overlay, StripesFinerThanAPixel) {
  // A band of a fifth of each period, ten periods a pixel and then a hundred: right, or known not to be.
  for (const double period : {0.1, 0.01}) {
    Picture f = one({{{{-9, -9}, {{1, {P2{99, -9}}}, {1, {P2{99, 99}}}, {1, {P2{-9, 99}}}}, true}}});
    Paint& p = f.draws[0].paint;
    p.kind = Paint::Kind::Linear;
    p.spread = Paint::Spread::Repeat;
    p.to = {period, 0, 0};
    for (const auto& [place, v] : {std::pair{0.0, 0.0}, {0.4, 0.0}, {0.4, 1.0}, {0.6, 1.0}, {0.6, 0.0}, {1.0, 0.0}}) p.stops.push_back({place, {v, v, v, 1}});
    const OverlayImage image = Overlay(f).draw(Ground::Nothing);
    const double off = 255 * std::fabs(image.rgba[4 * 30] - 0.2);
    EXPECT_LE(off, double(image.error[4 * 30]) + 0.25);
    EXPECT_EQ(image.error[4 * 30] > 0.25F, period < 0.05);
  }
  // A band of a fiftieth, eight periods a pixel: no few points in each would meet it.
  Picture f = one({{{{-9, -9}, {{1, {P2{99, -9}}}, {1, {P2{99, 99}}}, {1, {P2{-9, 99}}}}, true}}});
  Paint& p = f.draws[0].paint;
  p.kind = Paint::Kind::Linear, p.spread = Paint::Spread::Repeat, p.to = {0.125, 0, 0};
  for (const auto& [place, v] : {std::pair{0.0, 0.0}, {0.06, 0.0}, {0.06, 1.0}, {0.08, 1.0}, {0.08, 0.0}, {1.0, 0.0}}) p.stops.push_back({place, {v, v, v, 1}});
  EXPECT_NEAR(Overlay(f).draw(Ground::Nothing).rgba[4 * 30], 0.02, 1e-4);
}

}  // namespace
}  // namespace palladion::reference
