// What a picture gives a finish: means over parts of pixels of what is no sum of its colours.
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <thread>

#include "palladion/reference/overlay.h"
#include "palladion/reference/point_picture.h"
#include "random_picture.h"
#include "world_cases.h"

namespace palladion::reference {
namespace {

using testing::decoded;

// Of light twice as bright, by how much its brightest channel is above 0.6, in its colour; and above 1.
Rgba gives(const Rgba& c) {
  const double h[3] = {2 * decoded(c.r), 2 * decoded(c.g), 2 * decoded(c.b)}, m = std::max({h[0], h[1], h[2]});
  if (m <= 0.6) return {};
  const double k = (m - 0.6) / m;
  return {k * h[0], k * h[1], k * h[2], std::max(m - 1, 0.0)};
}

void agree(const testing::Wants& wants, std::uint64_t first, int count, int pixels, int cells, int few = 16) {  // `few`: points along a side of a part, and eight times as many where those are off
  count = (count + testing::kShare - 1) / testing::kShare;
  if (const char* more = std::getenv("PALLADION_EXACT_CASES")) count = std::atoi(more);
  if (const char* one = std::getenv("PALLADION_EXACT_SEED")) first = std::uint64_t(std::atoll(one));
  if (const char* more = std::getenv("PALLADION_EXACT_POINTS")) few = std::atoi(more);
  constexpr int kBatches = 16;
  std::mutex mutex;
  double z2 = 0;
  long n = 0;
  int failed = 0;
  std::atomic<int> next{0};
  std::vector<std::thread> pool;
  for (unsigned t = 0; t < std::max(1u, std::thread::hardware_concurrency() / 4); ++t)
    pool.emplace_back([&] {
      for (int c; (c = next.fetch_add(1)) < count;) {
        const std::uint64_t seed = first + std::uint64_t(c);
        Picture f = testing::random_picture(seed, wants);
        f.above_white = seed % 2 == 0;
        for (Draw& d : f.draws)
          if (f.above_white && d.node % 3 == 0) d.paint.bright = 1.7;
        OverlayOptions options;
        options.threads = 1;
        const double enough = 1e-3;
        const std::size_t all = std::size_t(f.width) * std::size_t(f.height);
        const auto start = std::chrono::steady_clock::now();
        const Given given = Overlay(f, options).give(gives, cells, std::vector<double>(all, enough));
        if (const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); took > 5) std::printf("seed %llu took %.1f s\n", static_cast<unsigned long long>(seed), took);
        testing::Random r{seed * 104729};
        for (int k = 0; k < pixels; ++k) {
          const int i = int(r.unit() * f.width), j = int(r.unit() * f.height), part = int(r.unit() * cells * cells);
          const std::size_t p = std::size_t(j) * std::size_t(f.width) + std::size_t(i);
          bool off = true;
          for (int side = few; side <= 8 * few && off; side *= 8) {
            double sum[4] = {}, squares[4] = {};
            for (int b = 0; b < kBatches; ++b) {
              double of[4] = {};
              for (int m = 0; m < side * side; ++m) {
                const double x = i + (part % cells + (m % side + r.unit()) / side) / cells, y = j + (part / cells + (m / side + r.unit()) / side) / cells;
                const Rgba v = gives(at_point(f, {x, y}, true));
                of[0] += v.r, of[1] += v.g, of[2] += v.b, of[3] += v.a;
              }
              for (std::size_t q = 0; q < 4; ++q) of[q] /= side * side * cells * cells, sum[q] += of[q] / kBatches, squares[q] += of[q] * of[q] / kBatches;
            }
            off = false;
            for (std::size_t q = 0; q < 4; ++q) {
              const double is = double(given.parts[(p * std::size_t(cells * cells) + std::size_t(part)) * 4 + q]), error = std::sqrt(std::max(0.0, squares[q] - sum[q] * sum[q]) / (kBatches - 1));
              const bool bad = std::fabs(is - sum[q]) > 6 * error + std::fabs(given.change[p * 4 + q]) + 4.0 / (kBatches * side * side) + 1e-5;
              off |= bad;
              std::scoped_lock lock(mutex);
              if (side == few && error > 1e-4) z2 += std::pow((is - sum[q]) / std::hypot(error, 0.5 * given.change[p * 4 + q]), 2), ++n;
              if (std::getenv("PALLADION_EXACT_SHOW") != nullptr && error > 0) std::printf("%d points, %d,%d part %d number %zu: %.7g, by points %.7g, off by %.2g, their error %.2g, stated %.2g\n", side, i, j, part, q, is, sum[q], is - sum[q], error, given.change[p * 4 + q]);
              if (bad && side == 8 * few && failed++ < 5)
                ADD_FAILURE() << "seed " << seed << " pixel " << i << "," << j << " part " << part << " number " << q << ": " << is << ", by points " << sum[q] << " +- " << error << ", stated " << given.change[p * 4 + q];
            }
          }
          for (std::size_t q = 0; q < 4; ++q) {
            double sum = 0;
            for (std::size_t m = 0; m < std::size_t(cells * cells); ++m) sum += double(given.parts[(p * std::size_t(cells * cells) + m) * 4 + q]);
            EXPECT_NEAR(sum, given.mean[p * 4 + q], 1e-5 * (1 + given.mean[p * 4 + q]));
          }
        }
      }
    });
  for (auto& t : pool) t.join();
  std::printf("%d pictures, %ld values: spread %.3f of the points' own error (1.07 expected), %d failed\n", count, n, std::sqrt(z2 / double(std::max(n, 1L))), failed);
  if (testing::kShare == 1) EXPECT_GT(n, 0);
  EXPECT_LT(std::sqrt(z2 / double(std::max(n, 1L))), testing::most_spread(n));
}

TEST(Given, Shapes) { agree({.strokes = true, .gradients = false, .groups = false}, 100001, 40, 12, 2); }
TEST(Given, Gradients) { agree({.strokes = false, .gradients = true, .groups = true}, 200001, 30, 12, 1); }
TEST(Given, Images) { agree({.strokes = true, .gradients = true, .groups = true, .images = true}, 700001, 8, 6, 3, 4); }
TEST(Given, LitOnes) { agree({.strokes = false, .gradients = false, .groups = false, .lit = true, .edges = true}, 1000001, 6, 6, 2, 6); }

TEST(Given, EachPlaceByItself) {
  // White over black covers three tenths of a pixel, and gives there what white gives, not what the pixel's grey does.
  Picture f = *testing::picture({testing::box(0, 0, 2.3, 4)});
  f.width = f.height = 4;
  const Given given = Overlay(f).give(gives, 2, std::vector<double>(16, 1e-4));
  const double white = 1.4;
  const auto part = [&](std::size_t i, std::size_t n, std::size_t q) { return double(given.parts[((4 + i) * 4 + n) * 4 + q]); };
  EXPECT_NEAR(given.mean[(4 + 1) * 4], white, 1e-12);
  EXPECT_NEAR(given.mean[(4 + 2) * 4], 0.3 * white, 1e-9);
  EXPECT_NEAR(given.mean[(4 + 2) * 4 + 3], 0.3, 1e-9);
  EXPECT_NEAR(given.mean[(4 + 3) * 4], 0, 1e-12);
  for (std::size_t n = 0; n < 4; ++n) {
    EXPECT_NEAR(part(1, n, 0), white / 4, 1e-6);
    EXPECT_NEAR(part(2, n, 0), n % 2 == 0 ? 0.15 * white : 0, 1e-6);
  }
}

}  // namespace
}  // namespace palladion::reference
