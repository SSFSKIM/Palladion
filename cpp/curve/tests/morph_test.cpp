// Morph alignment (C3 V2, composite AD8): Manim's rule against goldens of the pinned Manim's
// align_points (tests/parity/goldens/v2_align.json, made by tests/parity/generators/v2_morph.py).
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "json_lite.h"
#include "palladion/curve/morph.h"

using namespace palladion::curve;

namespace {

json_lite::Value golden(const std::string& name) {
  const auto v = json_lite::read_file(std::string(PALLADION_PARITY_GOLDENS) + "/" + name);
  EXPECT_EQ(v["manim"].s, "0.20.1");
  return v;
}

double max_diff(const std::vector<double>& a, const std::vector<double>& b) {
  if (a.size() != b.size()) return INFINITY;
  double m = 0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (!std::isfinite(a[i]) || !std::isfinite(b[i])) return INFINITY;
    m = std::max(m, std::fabs(a[i] - b[i]));
  }
  return m;
}

int count(const PathD& p, Verb v) { return int(std::count(p.verbs.begin(), p.verbs.end(), std::uint8_t(v))); }

}  // namespace

// Equal within float64 noise: Manim multiplies its subdivision matrix through BLAS, whose order
// of additions and use of fused multiplies are its own, so the last bits of a subdivided point
// may differ. The tolerance is 1e-12 units on coordinates of a few units; the largest deviation
// is printed.
TEST(MorphParity, ManimAlignPoints) {
  const auto g = golden("v2_align.json");
  double worst = 0;
  int fixtures = 0;
  for (const auto& c : g["cases"].a) {
    SCOPED_TRACE(c["name"].s);
    const Aligned out = align(c["a"].numbers(), c["b"].numbers(), MorphRule::Manim);
    ASSERT_EQ(out.source.size(), out.target.size());
    const double diff = std::max(max_diff(out.source, c["aligned_a"].numbers()), max_diff(out.target, c["aligned_b"].numbers()));
    EXPECT_LE(diff, 1e-12);
    if (std::isfinite(diff)) worst = std::max(worst, diff);
    fixtures += c.has("fixture");
    // The straight path is the source at 0 and the target at 1, bit for bit.
    EXPECT_EQ(morph_points(out, 0), out.source);
    EXPECT_EQ(morph_points(out, 1), out.target);
  }
  EXPECT_EQ(fixtures, 18);  // the registered set, both directions, and the two reordered variants
  std::printf("largest deviation from Manim's align_points: %.3g units\n", worst);
}

TEST(Morph, ManimRuleStructure) {
  // A curve subdivided in three keeps its ends and its shape: the parts are cut at thirds.
  const std::vector<double> one = {0, 0, 3, 2, -1, 2, 2, 0};
  std::vector<double> three;
  for (int k = 0; k < 3; ++k) three.insert(three.end(), {double(k), 0, k + 1 / 3.0, 0, k + 2 / 3.0, 0, k + 1.0, 0});
  const Aligned out = align(one, three, MorphRule::Manim);
  ASSERT_EQ(out.source.size(), 24u);
  EXPECT_EQ(out.target, three);
  Curve c;
  c.degree = 3;
  std::copy(one.begin(), one.end(), c.p.begin());
  for (int k = 0; k < 3; ++k) {
    const Curve part = partial(c, k / 3.0, (k + 1) / 3.0);
    for (int j = 0; j < 8; ++j) EXPECT_NEAR(out.source[std::size_t(8 * k + j)], part.p[std::size_t(j)], 1e-14);
  }
  // Points that are not four per curve are refused, under either rule.
  const std::vector<double> ragged = {0, 0, 1, 1, 2, 2};
  EXPECT_THROW(align(ragged, one, MorphRule::Manim), std::invalid_argument);
  EXPECT_THROW(align(one, ragged, MorphRule::Manim), std::invalid_argument);
  // Two empty shapes are aligned as they are.
  EXPECT_TRUE(align({}, {}, MorphRule::Manim).source.empty());
}

TEST(Morph, PathOfManimPoints) {
  // Two subpaths: a closed triangle of lines, and an open curve that starts elsewhere.
  std::vector<double> p;
  auto line = [&](double x0, double y0, double x1, double y1) {
    p.insert(p.end(), {x0, y0, (2 * x0 + x1) / 3, (2 * y0 + y1) / 3, (x0 + 2 * x1) / 3, (y0 + 2 * y1) / 3, x1, y1});
  };
  line(0, 0, 1, 0);
  line(1, 0, 0, 1);
  line(0, 1, 0, 0);
  p.insert(p.end(), {5, 5, 6, 7, 7, 7, 8, 5});
  const PathD path = path_of_manim_points(p);
  EXPECT_EQ(path.verbs, (std::vector<std::uint8_t>{0, 3, 3, 3, 4, 0, 3}));
  EXPECT_EQ(Spline::of(path).size(), 4u);
  EXPECT_EQ(count(path, Verb::Close), 1);
  // A curve that starts within Manim's tolerance of the last end continues the subpath.
  std::vector<double> q = {0, 0, 1, 0, 2, 0, 3, 0, 3 + 5e-7, 0, 4, 1, 5, 1, 6, 0};
  EXPECT_EQ(path_of_manim_points(q).verbs, (std::vector<std::uint8_t>{0, 3, 3}));
  q[8] = 3 + 1e-3;
  EXPECT_EQ(path_of_manim_points(q).verbs, (std::vector<std::uint8_t>{0, 3, 0, 3}));
  EXPECT_TRUE(path_of_manim_points({}).empty());
}
