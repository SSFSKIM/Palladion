// What the tests of layers in the world share: worlds held against points drawn at random, and small pictures by hand.
#pragma once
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

namespace palladion::reference::testing {

inline double encoded(double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }
inline double decoded(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }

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

/// Frames of 24 by 16 pixels, by their seeds; `pixels` of each. `long_points`: a point takes long, so fewer of them. `meeting`:
/// pixels in which drawings on planes meet others, where there are any. `seeds`: these in place of `count` from `first` on.
inline void agree(const std::function<World(std::uint64_t, bool)>& random_world, std::uint64_t first, int count, bool moves, int pixels, bool long_points = false, bool meeting = false,
                  const std::vector<std::uint64_t>& seeds = {}) {
  if (!seeds.empty()) count = int(seeds.size());
  count = (count + kShare - 1) / kShare;
  if (const char* more = std::getenv("PALLADION_EXACT_CASES")) count = std::atoi(more);
  if (const char* one = std::getenv("PALLADION_EXACT_SEED")) first = std::uint64_t(std::atoll(one));
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  constexpr int batches = 16;
  const char* more_points = std::getenv("PALLADION_EXACT_FINER");  // so many times the points along each side
  const int finer = more_points != nullptr ? std::atoi(more_points) : 1;
  std::mutex mutex;
  double z2 = 0, worst = 0;
  long n = 0;
  int failed = 0;
  std::atomic<int> next{0}, refused{0}, met{0};
  std::vector<std::thread> pool;
  for (unsigned t = 0; t < std::max(1u, std::thread::hardware_concurrency() / 8); ++t)
    pool.emplace_back([&] {
      for (int c; (c = next.fetch_add(1)) < count;) {
        const std::uint64_t seed = std::getenv("PALLADION_EXACT_SEED") == nullptr && std::size_t(c) < seeds.size() ? seeds[std::size_t(c)] : first + std::uint64_t(c);
        const World w = random_world(seed, moves);
        if (std::getenv("PALLADION_EXACT_SHOW") != nullptr)
          for (const WorldLayer& l : w.layers) {
            std::printf("%s%s, z %.4g %.4g %.4g, ground %d, painted %zu, blur %.3g, opacity %.3g, bright %.3g, blend %d, %zu draws\n", l.plane ? "plane" : "sharp",
                        l.upright ? " upright" : "", l.z[0], l.z[1], l.z[2], l.ground ? int(*l.ground) : -1, l.painted, l.blur, l.opacity, l.brightness, int(l.blend), l.picture->draws.size());
            if (!l.plane) continue;
            std::printf("  lens %.4g focus %.4g most %.4g\n", l.plane->lens, l.plane->focus, l.plane->most);
            for (const auto* m : {&l.plane->drawing, &l.plane->seen})
              for (const auto& nine : *m) {
                for (double v : nine) std::printf(" %9.5g", v);
                std::printf("\n");
              }
          }
        const auto start = std::chrono::steady_clock::now();
        OverlayOptions options;
        options.threads = 1;
        options.max_level = 2;
        Random r{seed};
        std::vector<std::uint8_t> only(24 * 16, 0);
        std::vector<int> chosen;
        WorldImage image;
        try {
          std::vector<int> all;
          if (meeting) {
            OverlayOptions rough;
            rough.threads = 1, rough.max_level = 1, rough.tolerance_codes = 255;
            const WorldImage first_look = draw_layers(w, rough);
            for (std::size_t p = 0; p < first_look.by_ray.size(); ++p)
              if (first_look.by_ray[p] != 0) all.push_back(int(p));
          }
          for (int k = 0; k < pixels; ++k) chosen.push_back(all.empty() ? int(r.unit() * 24 * 16) : all[std::size_t(r.unit() * double(all.size()))]), only[std::size_t(chosen.back())] = 1;
          met += all.empty() ? 0 : 1;
          image = draw_layers(w, options, only.data());
        } catch (const Refused& why) {
          std::printf("seed %llu refused: %s\n", static_cast<unsigned long long>(seed), why.what());
          ++refused;
          continue;
        }
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (seconds > 5) std::printf("seed %llu took %.1f s, %d moments, %zu layers\n", static_cast<unsigned long long>(seed), seconds, image.moments, w.layers.size());
        const std::function<double()> random = [&] { return r.unit(); };
        for (int p : chosen) {
          bool off = true;
          for (int tries = 0; tries < 2 && off; ++tries) {
            const int moments = moves ? tries ? 128 : 48 : 1, side = finer * (moves ? tries ? 24 : 12 : long_points ? tries ? 48 : 12 : tries ? 160 : 48);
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
              if (std::getenv("PALLADION_EXACT_SHOW") != nullptr)
                std::printf("pixel %d,%d channel %zu: %.8g, off by %.4f codes, points' error %.4f, stated %.4f\n", p % 24, p / 24, q, is, by, error, stated);
              // The lens's places are points as well, whose own error is about half of what is said of it.
              const double both = meeting ? std::hypot(error, 0.5 * stated) : error;
              if (error > 0.02 && tries == 0) z2 += by * by / (both * both), ++n;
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
  if (meeting) {
    std::printf("in %d of them drawings meet\n", met.load());
    EXPECT_GE(met, count / 2);
  }
  EXPECT_GT(n, 0);
  EXPECT_LE(refused, 1 + count / 8);
  EXPECT_LT(std::sqrt(z2 / double(std::max(n, 1L))), most_spread(n));
}
// ---- by hand ---------------------------------------------------------------------------------------------------

inline Region box(double x0, double y0, double x1, double y1) { return {{{{x0, y0}, {{1, {P2{x1, y0}}}, {1, {P2{x1, y1}}}, {1, {P2{x0, y1}}}}, true}}}; }
inline std::shared_ptr<Picture> picture(std::vector<Region> regions, double white = 1, double alpha = 1) {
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
inline WorldLayer still(std::shared_ptr<const Picture> p, double blur = 0) {
  WorldLayer l;
  l.picture = std::move(p);
  l.seen.fill({1, 0, 0, 1, 0, 0});
  l.blur = blur;
  return l;
}
inline WorldLayer panned(std::shared_ptr<const Picture> p, double by) {
  WorldLayer l = still(std::move(p));
  for (std::size_t k = 0; k < 3; ++k) l.seen[k][4] = by * (0.5 * double(k) - 0.5);
  return l;
}
inline void near(const WorldImage& image, int i, int j, double light, const char* what) {
  const std::size_t at = std::size_t(j * image.width + i) * 3;
  EXPECT_LE(std::fabs(255 * (encoded(image.light[at]) - encoded(light))), double(image.error[at]) + 0.05) << what << " at " << i << "," << j << ": " << image.light[at] << ", not " << light;
  EXPECT_LE(image.error[at], 0.25F) << what;
}

}  // namespace palladion::reference::testing
