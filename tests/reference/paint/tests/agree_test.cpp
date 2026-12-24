// The renderer by area against points of the definition: two ways that share the picture and nothing else.
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <sstream>
#include <thread>

#include "palladion/reference/overlay.h"
#include "palladion/reference/point_picture.h"
#include "random_picture.h"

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
  for (int b = 0; b < kBatches; ++b) {
    double part[4] = {};
    for (int y = 0; y < side; ++y)
      for (int x = 0; x < side; ++x) {
        const Rgba v = at_point(f, {i + (x + unit()) / side, j + (y + unit()) / side}, ground);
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
  if (seconds > 2 || rough > 0)
    std::printf("seed %llu took %.1f s, %ld values over the tolerance\n", static_cast<unsigned long long>(seed), seconds, rough);
  std::uint64_t s = seed * 104729;
  const auto unit = [&] { return double(mixed(s += 0x9E3779B97F4A7C15ull) >> 11) * 0x1p-53; };
  for (int k = 0; k < pixels; ++k) {
    const int i = int(unit() * f.width), j = int(unit() * f.height);
    const double* area = &image.rgba[(std::size_t(j) * std::size_t(f.width) + std::size_t(i)) * 4];
    const float* stated = &image.error[(std::size_t(j) * std::size_t(f.width) + std::size_t(i)) * 4];
    // A sliver of the area of a few points can be missed by all of them: a pixel that is off is taken again with 64
    // times the points before it counts.
    for (int side : {16, 128}) {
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
      if (side == 16)
        for (int q = 0; q < 4; ++q)
          if (p.error[q] > 0.02) {
            tally.z2 += std::pow(255 * (area[q] - p.mean[q]) / p.error[q], 2);
            ++tally.n;
          }
      if (worst <= 1) {
        tally.worst = std::max(tally.worst, worst);
        break;
      }
      ++tally.again;
      if (side == 128 && tally.failed++ < 5) tally.failures << said.str();
    }
  }
}

void agree(const Wants& wants, std::uint64_t first, int count, int pixels) {
  if (const char* more = std::getenv("PALLADION_EXACT_CASES")) count = std::atoi(more);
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
  ASSERT_GT(tally.n, 100);
  // The mean over 16 batches spreads as Student's t with 15 degrees of freedom: a variance of 15 / 13.
  const double spread = std::sqrt(tally.z2 / double(tally.n));
  std::printf("%d pictures, %ld values: spread %.3f of the points' own error (1.07 expected), worst %.2f of the bound, %d taken again\n",
              count, tally.n, spread, tally.worst, tally.again);
  EXPECT_LT(spread, 1.25);
}

void tell(const Picture& f, P2 p) {
  for (std::size_t g = 1; g < f.groups.size(); ++g)
    std::printf("  group %zu in %u: opacity %.3f blend %d mask %d luminance %d masked %d\n", g, f.groups[g].parent,
                f.groups[g].opacity, int(f.groups[g].blend), f.groups[g].is_mask, f.groups[g].luminance, f.groups[g].masked);
  for (std::size_t d = 0; d < f.draws.size(); ++d) {
    bool shows = covers(f.regions[f.draws[d].region], p);
    for (std::uint32_t c : f.draws[d].clips) shows = shows && covers(f.regions[c], p);
    std::printf("  draw %zu in group %u: shows %d alpha %.3f paint %d space %d spread %d premultiplied %d color %.3f %.3f %.3f %.3f\n", d,
                f.draws[d].group, shows, f.draws[d].alpha, int(f.draws[d].paint.kind), int(f.draws[d].paint.space),
                int(f.draws[d].paint.spread), f.draws[d].paint.premultiplied, f.draws[d].paint.color[0],
                f.draws[d].paint.color[1], f.draws[d].paint.color[2], f.draws[d].paint.color[3]);
  }
}

TEST(Agree, Fills) { agree({.strokes = false, .gradients = false, .groups = false}, 1, 200, 12); }
TEST(Agree, Strokes) { agree({.strokes = true, .gradients = false, .groups = false}, 100001, 300, 12); }
TEST(Agree, Gradients) { agree({.strokes = false, .gradients = true, .groups = false}, std::getenv("ONE") ? 200015 : 200001, 300, 12); }
TEST(Agree, Groups) { agree({.strokes = true, .gradients = true, .groups = true}, 300001, 100, 12); }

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

}  // namespace
}  // namespace palladion::reference
