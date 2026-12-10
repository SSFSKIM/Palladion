// lattice_lines.h: the ladder, which lines exist, the read path and the draws (C3 V7, M3).
#include "palladion/eval/lattice_lines.h"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <set>
#include <utility>

namespace palladion::eval {
namespace {

namespace S = schema;
constexpr double kInf = std::numeric_limits<double>::infinity();
const std::array<double, 2> kFrame{128.0 / 9, 8.0};
const std::vector<std::uint32_t> kLadder{2, 5};  // the SDK's ladder (plot/plane.py): 1, 1/2, 1/10, 1/20, ...

LatticeSpec plane_a() {  // NumberPlane(): no ranges, follows the view
  LatticeSpec s;
  s.first = {-7, -3};
  s.last = {7, 3};
  s.domain_min = {-64.0 / 9, -4};
  s.domain_max = {64.0 / 9, 4};
  s.follows_view = true;
  s.ratios = kLadder;
  return s;
}

LatticeSpec plane_b() {  // NumberPlane(x_range=(-5, 5, 1), y_range=(-3, 3, 1))
  LatticeSpec s;
  s.first = {-4, -2};
  s.last = {4, 2};
  s.domain_min = {-5, -3};
  s.domain_max = {5, 3};
  s.ratios = kLadder;
  return s;
}

Mat4 view(double z, double cx = 0, double cy = 0) {  // a scene point p is drawn at z (p - c)
  Mat4 m{};
  m[0] = m[5] = z;
  m[10] = m[15] = 1;
  m[12] = -z * cx;
  m[13] = -z * cy;
  return m;
}

/// (family, position) of each two-point subpath of a draw, family 0 vertical.
std::vector<std::pair<int, double>> lines(const EvaluatedPath& p) {
  std::vector<std::pair<int, double>> out;
  for (std::size_t i = 0; i + 3 < p.points.size(); i += 4) {
    if (p.points[i] == p.points[i + 2])
      out.emplace_back(0, p.points[i]);
    else
      out.emplace_back(1, p.points[i + 1]);
  }
  return out;
}

TEST(LatticeLevel, WalksTheLadderByExactComparisons) {
  const auto at = [](double z) { return lattice_level(z, kLadder); };
  EXPECT_EQ(at(1).index, 0);
  EXPECT_EQ(at(1).weight, 0);
  EXPECT_EQ(at(std::nextafter(2.0, 0.0)).index, 0);
  EXPECT_EQ(at(2).index, 1);
  EXPECT_EQ(at(2).den, 2);
  EXPECT_EQ(at(10).index, 2);
  EXPECT_EQ(at(10).den, 10);
  EXPECT_EQ(at(1000).den, 1000);
  EXPECT_EQ(at(0.5).index, -1);  // L(-1) = 5: z L = 2.5
  EXPECT_EQ(at(0.5).num, 5);
  EXPECT_EQ(at(0.2).index, -1);
  EXPECT_EQ(at(std::nextafter(0.2, 0.0)).index, -2);  // L(-2) = 10
  EXPECT_EQ(at(std::nextafter(0.2, 0.0)).num, 10);
  // the weight: log(z L(m)) / log(r), 0 at the threshold, tending to 1 at the next
  EXPECT_DOUBLE_EQ(at(std::sqrt(2.0)).weight, 0.5);
  EXPECT_EQ(at(std::sqrt(2.0)).ratio, 2u);
  EXPECT_DOUBLE_EQ(at(2 * std::sqrt(5.0)).weight, 0.5);
  EXPECT_EQ(at(2 * std::sqrt(5.0)).ratio, 5u);
  EXPECT_LT(at(std::nextafter(2.0, 0.0)).weight, 1);
  EXPECT_GT(at(std::nextafter(2.0, 0.0)).weight, 0.999999);
}

TEST(LatticeLevel, NothingIsDrawnUnlessZIsFiniteAndAboveZero) {
  for (double z : {0.0, -1.0, kInf, -kInf, std::nan("")}) EXPECT_FALSE(lattice_level(z, kLadder).drawn) << z;
  // a denormal and a huge one walk to the ladder's ends, bounded (2^53)
  const LatticeLevel tiny = lattice_level(std::numeric_limits<double>::denorm_min(), kLadder);
  EXPECT_TRUE(tiny.drawn);
  EXPECT_LE(tiny.num, 0x1p53);
  EXPECT_EQ(tiny.weight, 0);
  const LatticeLevel huge = lattice_level(1e300, kLadder);
  EXPECT_LE(huge.den, 0x1p53);
  EXPECT_EQ(huge.ratio, 0u);  // the finest existing level: nothing finer
  EXPECT_EQ(huge.weight, 0);
  EXPECT_EQ(lattice_level(3.0, {}).index, 0);  // one level
  EXPECT_EQ(lattice_level(3.0, {}).weight, 0);
}

TEST(LatticeReadPath, IsManimsLinesInManimsOrder) {
  const EvaluatedPath p = lattice_read_path(plane_a());
  const auto ls = lines(p);
  ASSERT_EQ(ls.size(), 22u);  // 7 horizontal, 15 vertical
  EXPECT_EQ(ls[0], std::make_pair(1, 0.0));
  EXPECT_EQ(ls[1], std::make_pair(1, 1.0));
  EXPECT_EQ(ls[4], std::make_pair(1, -1.0));
  EXPECT_EQ(ls[7], std::make_pair(0, 0.0));
  EXPECT_EQ(p.points[0], -64.0 / 9);  // runs the other axis's whole range
  EXPECT_EQ(p.points[2], 64.0 / 9);
  const Bounds b = lattice_local_bounds(plane_a());
  EXPECT_EQ(b.min[0], -kInf);  // follows the view: unbounded
  const Bounds bb = lattice_local_bounds(plane_b());
  EXPECT_EQ(bb.min[0], -5);
  EXPECT_EQ(bb.max[1], 3);
}

TEST(LatticeDraws, AtOneXTheMainDrawsAreManimsLines) {
  const auto ds = lattice_draws(plane_b(), view(1), 1, kFrame);
  ASSERT_EQ(ds.size(), 2u);  // nothing finer at a threshold
  const auto h = lines(ds[0].path), v = lines(ds[1].path);
  EXPECT_EQ(h.size(), 5u);
  EXPECT_EQ(v.size(), 9u);
  EXPECT_EQ(ds[0].weight, 1);
  EXPECT_EQ(ds[1].path.points[1], -3);  // each runs the other range
  EXPECT_EQ(ds[1].path.points[3], 3);
}

TEST(LatticeDraws, NoLevelHasALineOnTheRangesEnd) {
  for (double z : {1.0, 1.5, 2.0, 3.0, 10.0, 30.0, 100.0}) {
    for (const LatticeDraw& d : lattice_draws(plane_b(), view(z, 4.6, 2.6), z, kFrame))
      for (auto [f, x] : lines(d.path)) EXPECT_LT(std::fabs(x), f == 0 ? 5.0 : 3.0) << z;
  }
  // level 1 adds the halves out to 4.5
  std::set<double> xs;
  for (const LatticeDraw& d : lattice_draws(plane_b(), view(2, 4.5, 0), 2, kFrame))
    for (auto [f, x] : lines(d.path))
      if (f == 0) xs.insert(x);
  EXPECT_TRUE(xs.count(4.5));
  EXPECT_TRUE(xs.count(4.0));
}

TEST(LatticeDraws, TheFinerLevelFadesInAndHoldsNoMainLine) {
  const double z = std::sqrt(2.0);
  const auto ds = lattice_draws(plane_a(), view(z), z, kFrame);
  ASSERT_EQ(ds.size(), 4u);
  EXPECT_DOUBLE_EQ(ds[0].weight, 0.5);
  for (int k = 0; k < 2; ++k)
    for (auto [f, x] : lines(ds[std::size_t(k)].path)) EXPECT_NE(std::fmod(std::fabs(x), 1.0), 0.0) << x;
}

TEST(LatticeDraws, TheCapThinsByRankAndNeverEmptiesTheFinerDraw) {
  // plane A under its own scale 1/500 at 1.5x: lines 1/500 apart, level 0 has ~4,800 across
  Mat4 w = view(1.5);
  w[0] = w[5] = 1.5 / 500;
  const auto ds = lattice_draws(plane_a(), w, 1.5, kFrame);
  ASSERT_EQ(ds.size(), 4u);
  for (const LatticeDraw& d : ds) {
    EXPECT_LE(std::int64_t(d.path.verbs.size() / 2), kLatticeMaxLines);
    EXPECT_FALSE(d.path.verbs.empty());
  }
}

TEST(LatticeDraws, BoundedForExtremeInputs) {
  for (double z : {0.0, std::numeric_limits<double>::denorm_min(), 1e-300, 1e300, kInf, std::nan("")}) {
    for (double scale : {0.0, std::numeric_limits<double>::denorm_min(), 1e-300, 1.0, 1e300, kInf, std::nan("")}) {
      Mat4 w = view(1);
      w[0] = w[5] = scale;
      for (const LatticeSpec& s : {plane_a(), plane_b()}) {
        const auto ds = lattice_draws(s, w, z, kFrame);
        EXPECT_LE(ds.size(), kLatticeMaxDraws);
        for (const LatticeDraw& d : ds) {
          EXPECT_LE(std::int64_t(d.path.verbs.size() / 2), kLatticeMaxLines);
          for (double v : d.path.points) EXPECT_TRUE(std::isfinite(v)) << z << " " << scale;
        }
      }
    }
  }
}

TEST(LatticeDraws, RankOneDrawsTheLineItsLinesFallOn) {
  Mat4 w = view(1);
  w[0] = w[1] = w[4] = w[5] = 1;  // (1, 1; 1, 1)
  const auto a = lattice_draws(plane_a(), w, 1, kFrame);
  ASSERT_EQ(a.size(), 2u);
  for (const LatticeDraw& d : a) EXPECT_EQ(d.path.verbs.size(), 2u);
  const auto b = lattice_draws(plane_b(), w, 1, kFrame);
  ASSERT_EQ(b.size(), 2u);
  EXPECT_EQ(b[0].path.verbs.size(), 2u * 5);
  EXPECT_EQ(b[1].path.verbs.size(), 2u * 9);
}

TEST(LatticeDraws, AnAxisLineIsOneLineAtEveryMagnification) {
  LatticeSpec s = plane_a();
  s.part = S::LatticePart::XAxis;
  for (double z : {0.001, 1.0, 1000.0}) {
    const auto ds = lattice_draws(s, view(z, 0.5, 0.0), z, kFrame);
    ASSERT_EQ(ds.size(), 1u);
    EXPECT_EQ(lines(ds[0].path), (std::vector<std::pair<int, double>>{{1, 0.0}}));
  }
}

TEST(LatticeSpecTest, RefusesWhatTheSchemaRefuses) {
  flatbuffers::FlatBufferBuilder b;
  const S::Vec2 zero(0, 0), one(1, 1), neg(-1, -1);
  auto build = [&](const S::Vec2& step, std::int64_t first, std::vector<std::uint32_t> ratios) {
    b.Clear();
    auto r = b.CreateVector(ratios);
    b.Finish(S::CreateLatticeLines(b, &zero, &step, first, 1, -1, 1, &neg, &one, false, S::LatticePart::Grid, r));
    std::string why;
    lattice_spec(*flatbuffers::GetRoot<S::LatticeLines>(b.GetBufferPointer()), why);
    return why;
  };
  EXPECT_EQ(build(one, -1, {2, 5}), "");
  EXPECT_NE(build(zero, -1, {2, 5}), "");
  EXPECT_NE(build(one, 1, {2, 5}), "");
  EXPECT_NE(build(one, -1, {1}), "");
}

}  // namespace
}  // namespace palladion::eval
