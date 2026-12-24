// Layers in the world (world.h): against points drawn at random, and what can be worked out by hand.
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <thread>

#include "palladion/reference/point_world.h"
#include "palladion/reference/world.h"
#include "random_picture.h"

namespace palladion::reference {
namespace {

double encoded(double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }
double decoded(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }

struct Random {
  std::uint64_t s;
  double unit() {
    std::uint64_t z = (s += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return double((z ^ (z >> 31)) >> 11) * 0x1p-53;
  }
  double in(double a, double b) { return a + (b - a) * unit(); }
  bool one_in(int n) { return unit() * n < 1; }
};

// Up to four layers of 24 by 16 pixels: turned, scaled, some leaning, moving by up to a third of the frame.
World random_world(std::uint64_t seed, bool moves) {
  Random r{seed * 6007 + 5};
  World w;
  w.width = 24;
  w.height = 16;
  w.background = {r.unit(), r.unit(), r.unit()};
  const int n = 1 + int(4 * r.unit());
  for (int k = 0; k < n; ++k) {
    WorldLayer l;
    const bool images = r.one_in(3);
    Picture p = testing::random_picture(seed * 31 + std::uint64_t(k), {.groups = r.one_in(2), .images = images});
    p.above_white = true;
    for (Draw& d : p.draws)
      if (r.one_in(3)) d.paint.bright = std::exp(r.in(-1, 1.5));
    for (std::size_t g = 1; g < p.groups.size(); ++g)
      if (r.one_in(4)) p.groups[g].bright = std::exp(r.in(-1, 1));
    l.picture = std::make_shared<const Picture>(std::move(p));
    const double turn = r.one_in(2) ? 0 : r.in(-3, 3), size = std::exp(r.in(-0.7, 0.7)), lean = !images && r.one_in(3) ? r.in(-0.5, 0.5) : 0;
    const std::array<double, 2> at{r.in(-6, 6), r.in(-4, 4)}, by{r.in(-8, 8), r.in(-5, 5)}, bend{r.in(-1, 1), r.in(-1, 1)};
    const double turns = r.one_in(2) ? 0 : r.in(-0.3, 0.3), grows = r.one_in(2) ? 0 : r.in(-0.3, 0.3);
    const bool still = !moves || (k > 0 && r.one_in(3));
    for (int m = 0; m < 3; ++m) {
      const double s = still ? 0 : 0.5 * m - 0.5, z = size * std::exp(grows * s), a = turn + turns * s;
      l.seen[std::size_t(m)] = {z * std::cos(a), z * std::sin(a), z * (lean * std::cos(a) - std::sin(a)), z * (lean * std::sin(a) + std::cos(a)),
                                at[0] + by[0] * s + (s == 0 ? bend[0] : 0), at[1] + by[1] * s + (s == 0 ? bend[1] : 0)};
    }
    l.blur = r.one_in(3) ? 0 : r.one_in(4) ? r.in(0.2, 1.6) : std::exp(r.in(0, 2.5));
    l.opacity = r.one_in(2) ? 1 : r.unit();
    l.brightness = r.one_in(2) ? 1 : std::exp(r.in(-1, 1.5));
    l.blend = r.one_in(4) ? Blend::Plus : r.one_in(5) ? Blend::Multiply : Blend::Normal;
    w.layers.push_back(std::move(l));
  }
  return w;
}

void agree(std::uint64_t first, int count, bool moves, int pixels) {
  if (const char* more = std::getenv("PALLADION_EXACT_CASES")) count = std::atoi(more);
  if (const char* one = std::getenv("PALLADION_EXACT_SEED")) first = std::uint64_t(std::atoll(one));
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  constexpr int batches = 16;
  std::mutex mutex;
  double z2 = 0, worst = 0;
  long n = 0;
  int failed = 0;
  std::atomic<int> next{0};
  std::vector<std::thread> pool;
  for (unsigned t = 0; t < std::max(1u, std::thread::hardware_concurrency() / 8); ++t)
    pool.emplace_back([&] {
      for (int c; (c = next.fetch_add(1)) < count;) {
        const std::uint64_t seed = first + std::uint64_t(c);
        const World w = random_world(seed, moves);
        const auto start = std::chrono::steady_clock::now();
        OverlayOptions options;
        options.threads = 1;
        options.max_level = 2;
        Random r{seed};
        std::vector<std::uint8_t> only(24 * 16, 0);
        std::vector<int> chosen;
        for (int k = 0; k < pixels; ++k) chosen.push_back(int(r.unit() * 24 * 16)), only[std::size_t(chosen.back())] = 1;
        const WorldImage image = draw_layers(w, options, only.data());
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (seconds > 5) std::printf("seed %llu took %.1f s, %d moments, %zu layers\n", static_cast<unsigned long long>(seed), seconds, image.moments, w.layers.size());
        const std::function<double()> random = [&] { return r.unit(); };
        for (int p : chosen) {
          bool off = true;
          for (int tries = 0; tries < 2 && off; ++tries) {
            const int moments = moves ? tries ? 128 : 48 : 1, side = moves ? tries ? 24 : 12 : tries ? 160 : 48;
            double sum[3] = {}, squares[3] = {};
            for (int b = 0; b < batches; ++b) {
              const auto v = light_by_points(w, p % 24, p / 24, moments, side, random);
              for (std::size_t q = 0; q < 3; ++q) sum[q] += v[q] / batches, squares[q] += v[q] * v[q] / batches;
            }
            off = false;
            for (std::size_t q = 0; q < 3; ++q) {
              const double is = image.light[std::size_t(p) * 3 + q], stated = double(image.error[std::size_t(p) * 3 + q]);
              const double slope = 255 * (encoded(sum[q] + 1e-5) - encoded(sum[q])) / 1e-5;  // codes to a unit of light
              const double error = slope * std::sqrt(std::max(0.0, squares[q] - sum[q] * sum[q]) / (batches - 1));
              const double by = slope * (is - sum[q]), bound = 6 * error + stated + 255.0 / (batches * moments * side * side) + 0.02;
              std::scoped_lock lock(mutex);
              if (error > 0.02 && tries == 0) z2 += by * by / (error * error), ++n;
              if (std::fabs(by) > bound) {
                off = true;
                if (tries == 1) {
                  if (failed++ < 8)
                    ADD_FAILURE() << "seed " << seed << " pixel " << p % 24 << "," << p / 24 << " channel " << q << ": " << is << " and by points "
                                  << sum[q] << ", off by " << by << " codes, points' error " << error << ", stated " << stated;
                }
              } else {
                worst = std::max(worst, std::fabs(by) / bound);
              }
            }
          }
        }
      }
    });
  for (auto& t : pool) t.join();
  std::printf("%d worlds, %ld values: spread %.3f of the points' own error (1.07 expected), worst %.2f of the bound, %d failed\n", count, n,
              std::sqrt(z2 / double(std::max(n, 1L))), worst, failed);
  EXPECT_GT(n, count);
  EXPECT_LT(std::sqrt(z2 / double(std::max(n, 1L))), testing::most_spread(n));
}
TEST(World, Still) { agree(1, 12, false, 4); }
TEST(World, Moving) { agree(5001, 8, true, 3); }

// ---- by hand ---------------------------------------------------------------------------------------------------

Region box(double x0, double y0, double x1, double y1) { return {{{{x0, y0}, {{1, {P2{x1, y0}}}, {1, {P2{x1, y1}}}, {1, {P2{x0, y1}}}}, true}}}; }
std::shared_ptr<Picture> picture(std::vector<Region> regions, double white = 1, double alpha = 1) {
  auto p = std::make_shared<Picture>();
  p->above_white = true;
  p->regions = std::move(regions);
  for (std::uint32_t k = 0; k < p->regions.size(); ++k) {
    Draw d;
    d.region = k;
    d.paint.color = {1, 1, 1, 1};
    d.paint.bright = white;
    d.alpha = alpha;
    p->draws.push_back(d);
  }
  return p;
}
WorldLayer still(std::shared_ptr<const Picture> p, double blur = 0) {
  WorldLayer l;
  l.picture = std::move(p);
  l.seen.fill({1, 0, 0, 1, 0, 0});
  l.blur = blur;
  return l;
}
WorldLayer panned(std::shared_ptr<const Picture> p, double by) {
  WorldLayer l = still(std::move(p));
  for (std::size_t k = 0; k < 3; ++k) l.seen[k][4] = by * (0.5 * double(k) - 0.5);
  return l;
}
void near(const WorldImage& image, int i, int j, double light, const char* what) {
  const std::size_t at = std::size_t(j * image.width + i) * 3;
  EXPECT_LE(std::fabs(255 * (encoded(image.light[at]) - encoded(light))), double(image.error[at]) + 0.05) << what << " at " << i << "," << j << ": " << image.light[at] << ", not " << light;
  EXPECT_LE(image.error[at], 0.25F) << what;
}

TEST(World, APointOfLightOutOfFocus) {
  // A lamp of 2 by 2 pixels, 70 times as bright as white in light, whose light falls on a disc of 20 pixels.
  World w{48, 48, {0, 0, 0}, {still(picture({box(23, 23, 25, 25)}, encoded(70)), 20)}};
  const WorldImage image = draw_layers(w);
  double all = 0;
  for (std::size_t p = 0; p < 48 * 48; ++p) all += image.light[p * 3];
  EXPECT_NEAR(all, 4 * 70, 0.05);
  near(image, 24, 24, 4 * 70 / (M_PI * 100), "the middle");
  near(image, 30, 28, 4 * 70 / (M_PI * 100), "the disc");
  near(image, 35, 24, 0, "past its edge");
  near(image, 24, 12, 0, "past its edge");
}

TEST(World, AStraightEdgeOutOfFocus) {
  World w{40, 6, {0, 0, 0}, {still(picture({box(-100, -100, 20.3, 100)}), 11)}};
  const WorldImage image = draw_layers(w);
  for (int i = 8; i < 32; ++i) {
    // The part of a disc to the left of the edge, over the pixel.
    double want = 0;
    for (int k = 0; k < 2000; ++k) {
      const double z = std::clamp((20.3 - (i + (k + 0.5) / 2000)) / 5.5, -1.0, 1.0);
      want += (0.5 + (z * std::sqrt(1 - z * z) + std::asin(z)) / M_PI) / 2000;
    }
    near(image, i, 3, want, "an edge");
  }
}

TEST(World, HalfTransparentIsHalfTheLight) {
  auto glass = still(picture({box(0, 0, 4, 4)}, 1, 0.5));
  for (double blur : {0.0, 1.0, 3.0}) {
    glass.blur = blur;
    World w{4, 4, {0, 0, 0}, {glass}};
    w.layers[0].picture = picture({box(-9, -9, 19, 19)}, 1, 0.5);
    near(draw_layers(w), 1, 2, 0.5, "white glass over black");
    w.background = {1, 1, 1};
    w.layers[0].blend = Blend::Multiply;
    near(draw_layers(w), 1, 2, 1, "white glass that multiplies");
    w.layers[0].blend = Blend::Plus;
    w.layers[0].brightness = 4;
    w.layers[0].opacity = 0.25;
    near(draw_layers(w), 1, 2, 1.5, "a light on white");
  }
}

TEST(World, TwoThatMeetAtAnEdgeUnderAPan) {
  // Each pixel that the edge passes lies half under one and half under the other for a moment, where a sharp cover lets a
  // quarter of the ground through; over the shutter that is a sixth of a pixel's time.
  for (double by : {8.0, 30.0}) {
    World w{64, 4, {0, 0, 0}, {panned(picture({box(-200, -9, 32, 13)}), by), panned(picture({box(32, -9, 300, 13)}), by)}};
    const WorldImage image = draw_layers(w);
    near(image, 32, 2, 1 - 1 / (6 * by), "where the edge passes");
    near(image, 60, 2, 1, "where it doesn't");
  }
}

TEST(World, AnEdgeSmearedIsARamp) {
  World w{40, 4, {0, 0, 0}, {panned(picture({box(-200, -9, 20, 13)}), 16)}};
  const WorldImage image = draw_layers(w);
  for (int i = 13; i < 27; ++i) near(image, i, 1, (28 - (i + 0.5)) / 16, "a ramp");
}

TEST(World, LightAddedInALayer) {
  auto p = picture({box(-9, -9, 9, 9), box(-9, -9, 9, 9)});
  p->draws[0].paint.color = {0.5, 0, 0, 1};
  p->draws[0].alpha = 0.5;
  p->draws[1].paint.color = {0.4, 0.4, 0.4, 1};
  Group plus;
  plus.blend = Blend::Plus;
  p->groups.push_back(plus);
  p->draws[1].group = 1;
  // c = (0.65, 0.4, 0.4) over an alpha of 0.5.
  const double red = 0.5 * 1 + decoded(0.65) - decoded(0.5), green = 0.5 * decoded(0.8);
  for (double blur : {0.0, 5.0}) {
    World w{4, 4, {0, 0, 0}, {still(p, blur)}};
    const WorldImage image = draw_layers(w);
    near(image, 1, 1, red, "red");
    EXPECT_NEAR(image.light[4 * 3 * 1 + 3 + 1], green, 1e-6);
  }
}

}  // namespace
}  // namespace palladion::reference
