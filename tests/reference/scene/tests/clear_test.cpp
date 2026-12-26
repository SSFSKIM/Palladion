// Clear things that bend light, by the light definition's known answers.
#include "clear.h"

#include <gtest/gtest.h>

#include "world.h"

namespace {
using namespace palladion::reference::scene;

TEST(ExactClear, FacesAndSheets) {
  EXPECT_NEAR(fresnel(1, 1.5), 0.04, 1e-15);
  EXPECT_NEAR(fresnel(std::cos(std::atan(1.5)), 1.5), 0.5 * std::pow((1 - 2.25) / (1 + 2.25), 2), 1e-12);  // Brewster's angle: one of the two halves is none
  EXPECT_EQ(fresnel(0.5, 1 / 1.5), 1);
  // The mean over the cosine, from outside and from inside, as the page has it.
  for (const auto& [eta, outside, inside] : {std::array{1.333, .06641, .47459}, {1.5, .09178, .59635}, {2.42, .21254, .86554}}) {
    double out = 0, in = 0;
    constexpr int kMany = 200000;
    for (int k = 0; k < kMany; ++k) {
      const double c = std::sqrt((k + 0.5) / kMany);
      out += fresnel(c, eta) / kMany, in += fresnel(c, 1 / eta) / kMany;
    }
    EXPECT_NEAR(out, outside, 6e-6);
    EXPECT_NEAR(in, inside, 6e-6);
    EXPECT_NEAR(in, 1 - (1 - outside) / (eta * eta), 6e-6);
  }
  const Sheeted clear = sheeted(1, 1.5, {1, 1, 1}), half = sheeted(1, 1.5, {0.5, 0.5, 0.5});
  EXPECT_NEAR(clear.through.x, 0.92308, 5e-6);
    EXPECT_NEAR(clear.through.x + clear.back.x, 1, 1e-14);
  EXPECT_NEAR(half.through.y, 0.46098, 5e-6);
    EXPECT_NEAR(half.back.y, 0.04922, 5e-6);
  // Snell's law, there and back.
  const Vec v = unit({0.6, 0.2, 0.5}), n{0, 0, 1}, l = bent_through(v, n, 1.5);
  EXPECT_NEAR(std::hypot(l.x, l.y) * 1.5, std::hypot(v.x, v.y), 1e-14);
  EXPECT_LT(l.z, 0);
  EXPECT_NEAR(length(bent_through(l, -n, 1 / 1.5) - v), 0, 1e-14);
}

TEST(ExactClear, ADullFaceLosesNothing) {
  for (const double alpha : {0.002, 0.04, 0.25, 1.0})
    for (const double eta : {1.5, 1 / 1.5, 2.42}) {
      const Facets f(alpha, eta);
      for (const double c : {1.0, 0.6, 0.2}) {
        const Vec v{std::sqrt(1 - c * c), 0, c};
        // By its own ways all of it is sent on.
        const Point point(7, 0);
        constexpr std::uint32_t kMany = 1 << 17;
        double all = 0, beside = 0;
        for (std::uint32_t k = 0; k < kMany; ++k) {
          const Facets::Way w = f.way(v, point.pair(0, k, kMany), point.pair(1, k, kMany).a);
          all += w.weight / kMany;
          if (w.weight > 0) beside = std::max(beside, std::fabs(f.value(v, w.to) / f.density(v, w.to) / w.weight - 1));
        }
        EXPECT_NEAR(all, 1, 4e-3) << alpha << " " << eta << " " << c;
        EXPECT_LT(beside, alpha < 0.01 ? 1e-5 : 1e-8) << alpha << " " << eta << " " << c;
        if (alpha < 0.2) continue;
        // And the densities, over all directions, are those of the ways.
        double dense = 0, value = 0;
        for (std::uint32_t k = 0; k < kMany; ++k) {
          const Pair p = point.pair(2, k, kMany);
          const double z = 1 - 2 * p.a, s = std::sqrt(1 - z * z), turn = 2 * kPi * p.b;
          const Vec to{s * std::cos(turn), s * std::sin(turn), z};
          dense += f.density(v, to) * 4 * kPi / kMany, value += f.value(v, to) * 4 * kPi / kMany;
        }
        EXPECT_NEAR(value, 1, 0.02) << alpha << " " << eta << " " << c;
        EXPECT_LT(dense, 1.02);
      }
    }
}

TEST(ExactClear, WhatIsClosed) {
  Shape box;
  for (int k = 0; k < 8; ++k) box.points.push_back({k & 1 ? 1.0 : 0.0, k & 2 ? 2.0 : 0.0, k & 4 ? 3.0 : 0.0});
  for (const auto& f : {std::array<std::uint32_t, 4>{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}}) box.triangles.push_back({f[0], f[1], f[2]}), box.triangles.push_back({f[0], f[2], f[3]});
  EXPECT_TRUE(closed(box));
  EXPECT_NEAR(held_by(box), 6, 1e-12);
  EXPECT_NEAR(mean_thickness(box), 24.0 / 22, 1e-12);
  Shape parted = box;  // each triangle with corners of its own, off by a hair
  parted.points.clear();
  for (auto& t : parted.triangles)
    for (std::uint32_t& k : t) parted.points.push_back(box.points[k] + Vec{1e-8, -1e-8, 0} * double(parted.points.size() % 3)), k = std::uint32_t(parted.points.size() - 1);
  EXPECT_TRUE(closed(parted));
  parted.triangles.pop_back();
  EXPECT_FALSE(closed(parted));
  EXPECT_NEAR(taken_by({0.5, 1, 0}, 2).x, std::log(2) / 2, 1e-15);
}

TEST(ExactClear, WhereLightLanded) {
  std::vector<Landed::One> ones;
  const Point point(3, 0);
  for (std::uint32_t k = 0; k < 20000; ++k) {
    const Pair a = point.pair(0, k, 1 << 15), b = point.pair(1, k, 1 << 15);
    ones.push_back({{float(a.a), float(a.b), float(b.a * b.a)}, {0, 0, 1}, {1, 1, 1}, k});
  }
  for (const int threads : {1, 7}) {
    const Landed landed(ones, threads);
    for (std::uint32_t k = 0; k < 200; ++k) {
      const Pair a = point.pair(2, k, 256), b = point.pair(3, k, 256);
      const Vec at{a.a, a.b, b.a};
      const double radius = 0.2 * b.b;
      std::vector<std::uint32_t> found, all;
      landed.near(at, radius, [&](const Landed::One& o, double) { found.push_back(o.lamp); });
      for (const Landed::One& o : ones)
        if (length(Vec{double(o.at[0]), double(o.at[1]), double(o.at[2])} - at) <= radius) all.push_back(o.lamp);
      std::sort(found.begin(), found.end());
      ASSERT_EQ(found, all) << k;
    }
  }
}

}  // namespace
