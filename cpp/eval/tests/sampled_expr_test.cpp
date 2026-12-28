// The Sampled op (C3 B2): a sampled function as an expression, CPU only. Its value
// held at the ends and between its segment's samples (clamped), monotone inside a
// segment; its right-continuous slope; its interval and interval-derivative rules
// enclosing what the evaluator computes; a program refusing an unbound table.
#include <gtest/gtest.h>

#include <bit>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <tuple>

#include "palladion/eval/expr_program.h"

namespace palladion::eval {
namespace {

std::shared_ptr<SampledTable> table(double lo, double hi, std::uint32_t dims, std::vector<double> v) {
  auto t = std::make_shared<SampledTable>();
  t->domain_min = lo;
  t->domain_max = hi;
  t->dims = dims;
  t->values = std::move(v);
  return t;
}

struct One {
  Builder b;
  Program p;
};

/// Component `c` of `t` at Param 0, compiled.
One program(const std::shared_ptr<SampledTable>& t, std::uint32_t c = 0) {
  Builder b;
  const E y = b.sampled(t, 0, b.param(0), c);
  std::string error;
  const std::uint32_t out[1] = {y.id};
  auto p = Program::compile(b.graph, out, 1, error);
  EXPECT_TRUE(p) << error;
  return {std::move(b), std::move(*p)};
}

double at(const Program& p, double x) {
  double v[1];
  const double params[1] = {x};
  p.evaluate(Point{0, params}, v);
  return v[0];
}
Dual dual_at(const Program& p, double x) {
  std::vector<Dual> v(1);
  const double params[1] = {x};
  p.evaluate(Point{0, params}, v);
  return v[0];
}

double up(double x) { return std::nextafter(x, INFINITY); }
double down(double x) { return std::nextafter(x, -INFINITY); }

TEST(SampledExpr, ALevelStepIsAHoldUnlessTheNumbersTurnBack) {
  for (const double last : {0., 2.}) {
    const auto t = table(0, 5, 1, {0, 0, 1, 1, last, last});
    t->between = schema::SamplesBetween::Curve;
    const auto p = program(t);
    EXPECT_DOUBLE_EQ(at(p.p, 2.5), last == 0 ? 1.125 : 1.);
    EXPECT_DOUBLE_EQ(dual_at(p.p, 2).d[0], last == 0 ? .5 : 0.);
    EXPECT_DOUBLE_EQ(dual_at(p.p, 3).d[0], last == 0 ? -.5 : 0.);
    EXPECT_DOUBLE_EQ(at(p.p, .5), 0);
  }
  const auto t = table(0, 4, 1, {1, 2, NAN, 7, 8});
  t->between = schema::SamplesBetween::Curve;
  const auto p = program(t);
  EXPECT_DOUBLE_EQ(at(p.p, 1), 2);
  EXPECT_DOUBLE_EQ(dual_at(p.p, 1).d[0], 1);
  EXPECT_TRUE(std::isnan(at(p.p, 1.5)));
  EXPECT_TRUE(std::isnan(at(p.p, 2.5)));
  EXPECT_DOUBLE_EQ(at(p.p, 3), 7);
}

TEST(SampledExpr, DerivativesAndValuesStayInsideTheCurvesControls) {
  std::mt19937 rng(47);
  std::vector<double> v(591);
  for (auto& x : v) x = int(rng() % 11) - 5;
  const auto t = table(0, 590, 1, v);
  t->between = schema::SamplesBetween::Curve;
  t->find_ranges();
  const One o = program(t);
  for (int i = 0; i < 300; ++i) {
    const double lo = int(rng() % 600) - 5 + double(rng() % 16) / 16;
    const double hi = lo + double(rng() % (i % 2 ? 16 : 2600)) / 16;
    const Interval box[]{Interval::of(lo, hi)};
    std::vector<IntervalDual> iv(1);
    o.p.evaluate(Box{Interval::point(0), box}, iv);
    for (int k = 0; k <= 128; ++k) {
      const auto d = dual_at(o.p, lo + (hi - lo) * k / 128);
      ASSERT_TRUE(iv[0].v.contains(d.v)) << lo << " to " << hi << ", " << k;
      ASSERT_TRUE(iv[0].d.contains(d.d[0])) << lo << " to " << hi << ", " << k;
    }
  }
}

TEST(SampledExpr, SlopesOnEveryShortRowIncludingGaps) {
  // An independent step form over small integers, then one turn whose product would underflow.
  for (unsigned row = 0; row < 4096; ++row) {
    std::vector<double> y(6);
    constexpr double numbers[]{0, 1, 3, NAN};
    for (unsigned i = 0; i < 6; ++i) y[i] = numbers[(row >> (2 * i)) & 3];
    const auto t = table(0, 5, 1, y);
    t->between = schema::SamplesBetween::Curve;
    t->find_ranges();
    const auto step = [&](int j) { return j < 0 || j >= 5 ? NAN : y[std::size_t(j + 1)] - y[std::size_t(j)]; };
    for (int i = 0; i < 6; ++i) {
      const auto d = t->slope(std::uint32_t(i), 0);
      if (!std::isfinite(y[std::size_t(i)])) {
        ASSERT_TRUE(std::isnan(d));
        continue;
      }
      const double a = step(i - 2), b = step(i - 1), c = step(i), e = step(i + 1);
      double want = std::isfinite(b) ? b : std::isfinite(c) ? c : 0;
      if (std::isfinite(b) && std::isfinite(c)) {
        const double l = a * c < 0 ? std::max(std::abs(a), std::abs(b)) : std::abs(b);
        const double r = b * e < 0 ? std::max(std::abs(e), std::abs(c)) : std::abs(c);
        const double cap = 3 * std::min(l, r);
        want = std::clamp((b + c) * .5, -cap, cap);
      }
      ASSERT_EQ(d, want) << row << " at " << i;
    }
  }
  const auto tiny = table(0, 4, 1, {0, 1e-190, 1e-190, 0, 0});
  tiny->between = schema::SamplesBetween::Curve;
  EXPECT_EQ(tiny->slope(1, 0), 5e-191);
}

TEST(SampledExpr, MissingOuterSamplesTakeTheOneSidedSlope) {
  // On the bare graph (packages refuse nonfinite data), the missing side contributes no slope.
  const auto t = table(0, 3, 1, {NAN, 1, 3, INFINITY});
  t->between = schema::SamplesBetween::Curve;
  const auto p = program(t);
  EXPECT_DOUBLE_EQ(at(p.p, 1.25), 1.5);
  EXPECT_DOUBLE_EQ(dual_at(p.p, 1.25).d[0], 2);
}

TEST(SampledExpr, TheF32ErrorIncludesANearbyStepAndTheCurvesOuterSamples) {
  const auto& op = op_row(ExprOp::Sampled);
  const auto t = table(0, 3, 1, {1, 0, 0, -1});
  const OpContext n{.table = t.get()};
  const Err err{1e-6};
  t->between = schema::SamplesBetween::Nearest;
  const Dual x{.4999999, {1}};
  EXPECT_GE(op.f32_bound(&x, &err, op.derivative(&x, n), n).v, 1.);
  t->between = schema::SamplesBetween::Curve;
  const Dual y{1.125, {1}};
  const auto z = op.derivative(&y, n);
  const auto e = op.f32_bound(&y, &err, z, n);
  const Dual other{y.v + err.v, {1}};
  const auto moved = op.derivative(&other, n);
  EXPECT_GE(e.v, std::fabs(z.v - moved.v));
  EXPECT_GE(e.d[0], std::fabs(z.d[0] - moved.d[0]));
}

TEST(SampledExpr, HeldAtTheEndsAndExactThere) {
  const auto t = table(-1, 2, 2, {5, -1, 0.3, 7, -2.5, 9, 4, 0.1});  // 4 samples of 2 components
  for (std::uint32_t c = 0; c < 2; ++c) {
    const One o = program(t, c);
    const double first = t->values[c], last = t->values[6 + c];
    for (double x : {-1.0, down(-1.0), -1e300, -DBL_MAX}) EXPECT_EQ(at(o.p, x), first) << x;
    for (double x : {2.0, up(2.0), 1e300, DBL_MAX}) EXPECT_EQ(at(o.p, x), last) << x;
    // One ulp inside each end: between the end's segment's samples.
    const double in_lo = at(o.p, up(-1.0)), in_hi = at(o.p, down(2.0));
    EXPECT_TRUE(in_lo >= std::min(first, t->values[2 + c]) && in_lo <= std::max(first, t->values[2 + c]));
    EXPECT_TRUE(in_hi >= std::min(last, t->values[4 + c]) && in_hi <= std::max(last, t->values[4 + c]));
    EXPECT_NEAR(in_lo, first, 1e-14);
    EXPECT_NEAR(in_hi, last, 1e-14);
    EXPECT_TRUE(std::isnan(at(o.p, NAN)));
  }
}

/// Inside a segment the computed value lies between its two samples, ends included,
/// and is monotone in x; at and one ulp around every knot too. Random tables and
/// domains make the unclamped sum overshoot a sample now and then; the clamp holds.
TEST(SampledExpr, ValuesStayBetweenTheirSegmentsSamples) {
  std::mt19937_64 rng(20261207);
  std::uniform_real_distribution<double> u(-1, 1);
  int overshoots = 0;
  for (int trial = 0; trial < 200; ++trial) {
    const std::uint32_t n = 2 + std::uint32_t(rng() % 40);
    std::vector<double> v(n);
    for (double& x : v) x = u(rng) * std::pow(10.0, double(rng() % 6));
    const double lo = u(rng) * 10, hi = lo + 0.1 + std::fabs(u(rng)) * 100;
    const auto t = table(lo, hi, 1, v);
    const One o = program(t);
    for (std::uint32_t k = 0; k + 1 < n; ++k) {
      const double x0 = lo + (hi - lo) * k / (n - 1), x1 = lo + (hi - lo) * (k + 1) / (n - 1);
      const double a = v[k], b = v[k + 1];
      double prev = at(o.p, x0);
      for (int i = 0; i <= 64; ++i) {
        for (double x : {x0 + (x1 - x0) * i / 64, up(x0 + (x1 - x0) * i / 64), down(x0 + (x1 - x0) * i / 64)}) {
          if (x < x0 || x > x1) continue;
          const double y = at(o.p, x);
          // At a knot either neighbouring segment's rule may apply: within the samples around it.
          const double lo_s = std::min({a, b, k ? v[k - 1] : a, k + 2 < n ? v[k + 2] : b});
          const double hi_s = std::max({a, b, k ? v[k - 1] : a, k + 2 < n ? v[k + 2] : b});
          EXPECT_TRUE(y >= lo_s && y <= hi_s) << y << " at " << x;
          const double s = (x - lo) / (hi - lo) * (n - 1);
          const std::uint32_t seg = std::uint32_t(std::min(std::floor(s), double(n - 2)));
          if (seg == k) {
            EXPECT_TRUE(y >= std::min(a, b) && y <= std::max(a, b)) << y << " at " << x << " in segment " << k;
            const double raw = a + (s - seg) * (b - a);
            overshoots += raw > std::max(a, b) || raw < std::min(a, b);
          }
        }
        const double x = x0 + (x1 - x0) * i / 64;
        const double y = at(o.p, x);
        if (x < x1) EXPECT_TRUE(b >= a ? y >= prev : y <= prev) << "not monotone at " << x;
        prev = y;
      }
    }
  }
  std::printf("unclamped sums past a sample: %d\n", overshoots);
}

TEST(SampledExpr, SlopeIsTheSegmentsAndRightContinuous) {
  // Knots at 0, 1, 2, 3, 4, where s = x / 4 * 4 is exact; slopes 2, -1, 4, 1.
  const auto t = table(0, 4, 1, {0, 2, 1, 5, 6});
  const One o = program(t);
  EXPECT_EQ(dual_at(o.p, -0.5).d[0], 0);
  EXPECT_EQ(dual_at(o.p, 0).d[0], 2);  // the segment starting at the argument
  EXPECT_EQ(dual_at(o.p, 0.5).d[0], 2);
  EXPECT_EQ(dual_at(o.p, 1).d[0], -1);
  EXPECT_EQ(dual_at(o.p, down(1.0)).d[0], 2);
  EXPECT_EQ(dual_at(o.p, 2).d[0], 4);
  EXPECT_EQ(dual_at(o.p, down(4.0)).d[0], 1);
  EXPECT_EQ(dual_at(o.p, 4).d[0], 0);  // the upper end
  EXPECT_EQ(dual_at(o.p, 7).d[0], 0);
  EXPECT_EQ(dual_at(o.p, 1.5).v, 1.5);
}

/// Every computed value and derivative over random boxes lies in the enclosures.
TEST(SampledExpr, EnclosuresHoldWhatTheEvaluatorComputes) {
  std::mt19937_64 rng(7);
  std::uniform_real_distribution<double> u(-1, 1);
  int failures = 0;
  for (int trial = 0; trial < 300 && failures < 5; ++trial) {
    const std::uint32_t n = 2 + std::uint32_t(rng() % 20);
    std::vector<double> v(n);
    for (double& x : v) x = u(rng) * 10;
    const auto t = table(-1, 1 + std::fabs(u(rng)), 1, v);
    Builder b;
    const E x = b.param(0);
    const E y = b.sampled(t, 3, 2.0 * x + 0.25);
    std::string error;
    const std::uint32_t out[1] = {y.id};
    auto p = Program::compile(b.graph, out, 1, error);
    ASSERT_TRUE(p) << error;
    for (int box_trial = 0; box_trial < 20; ++box_trial) {
      const double c = u(rng) * 1.5, w = std::fabs(u(rng)) * std::pow(10.0, -double(rng() % 5));
      const Interval box[1] = {Interval::of(c - w, c + w)};
      std::vector<IntervalDual> iv(1);
      p->evaluate(Box{Interval::point(0), box}, iv);
      for (int i = 0; i <= 50; ++i) {
        const double xi = i == 50 ? c + w : c - w + 2 * w * i / 50;
        const Dual d = dual_at(*p, xi);
        if (!iv[0].v.contains(d.v) || !iv[0].d.contains(d.d[0])) {
          if (++failures <= 5)
            ADD_FAILURE() << "at " << xi << ": " << d.v << " (d " << d.d[0] << ") outside [" << iv[0].v.lo << ", "
                          << iv[0].v.hi << "] (d [" << iv[0].d.lo << ", " << iv[0].d.hi << "])";
        }
      }
      EXPECT_FALSE(iv[0].v.may_jump);
    }
  }
  EXPECT_EQ(failures, 0);
}

TEST(SampledExpr, NonFiniteArgumentsGiveNaN) {
  const auto t = table(0, 2, 1, {3, 1, 4});
  const One o = program(t);
  EXPECT_TRUE(std::isnan(at(o.p, INFINITY)));
  EXPECT_TRUE(std::isnan(at(o.p, -INFINITY)));
  EXPECT_TRUE(std::isnan(at(o.p, NAN)));
  // A box reaching an infinity may give NaN, and holds the end sample beside it.
  std::vector<Interval> iv(1);
  const Interval below[1] = {Interval::of(-INFINITY, 0.5)};
  o.p.evaluate(Box{Interval::point(0), below}, iv);
  EXPECT_TRUE(iv[0].may_be_nan);
  EXPECT_TRUE(iv[0].contains(3) && iv[0].contains(at(o.p, 0.5))) << iv[0].lo << " " << iv[0].hi;
  const Interval above[1] = {Interval::of(1.5, INFINITY)};
  o.p.evaluate(Box{Interval::point(0), above}, iv);
  EXPECT_TRUE(iv[0].may_be_nan);
  EXPECT_TRUE(iv[0].contains(4) && iv[0].contains(at(o.p, 1.5))) << iv[0].lo << " " << iv[0].hi;
  for (double inf : {INFINITY, -INFINITY}) {  // one infinity: NaN only
    const Interval one[1] = {Interval::point(inf)};
    o.p.evaluate(Box{Interval::point(0), one}, iv);
    EXPECT_TRUE(iv[0].may_be_nan && iv[0].empty()) << inf;
  }
  // A knot strictly inside a box whose ends' rounded positions take one segment.
  std::vector<double> v(23, 1e16);
  v[15] = 0;
  const One q = program(table(-15, 7, 1, v));
  const Interval around[1] = {Interval::of(-1, 1e-16)};
  q.p.evaluate(Box{Interval::point(0), around}, iv);
  EXPECT_TRUE(iv[0].contains(0)) << iv[0].lo << " " << iv[0].hi;
  const Interval all[1] = {Interval::of(-INFINITY, INFINITY)};
  o.p.evaluate(Box{Interval::point(0), all}, iv);
  EXPECT_TRUE(iv[0].may_be_nan && iv[0].contains(1) && iv[0].contains(3) && iv[0].contains(4));
  const Interval inside[1] = {Interval::of(-1e300, 1e300)};
  o.p.evaluate(Box{Interval::point(0), inside}, iv);
  EXPECT_FALSE(iv[0].may_be_nan);
}

TEST(SampledExpr, ACornerWhoseKnotTheRoundedPositionReachesHoldsBothSides) {
  // On [-1, 1] the knot at 0: one ulp below it, the rounded position is still on it.
  const One o = program(table(-1, 1, 1, {0, 1, 0}));
  const Interval box[1] = {Interval::point(0)};
  std::vector<IntervalDual> iv(1);
  o.p.evaluate(Box{Interval::point(0), box}, iv);
  EXPECT_TRUE(iv[0].d.contains(1) && iv[0].d.contains(-1)) << iv[0].d.lo << " " << iv[0].d.hi;
  // On [0, 22] with 23 samples, 15's position rounds just below it: the segment past it too.
  std::vector<double> v(23, 0.0);
  v[14] = 1;
  const One q = program(table(0, 22, 1, v));
  const Interval at15[1] = {Interval::point(15)};
  q.p.evaluate(Box{Interval::point(0), at15}, iv);
  EXPECT_TRUE(iv[0].d.contains(-1) && iv[0].d.contains(0)) << iv[0].d.lo << " " << iv[0].d.hi;
}

TEST(SampledExpr, AFiniteSlopeDoesNotOverflow) {
  const One o = program(table(0, 1e308, 1, {0, 1e308, 0}));  // slopes 2 and -2
  EXPECT_EQ(dual_at(o.p, 2e307).d[0], 2);
  const Interval box[1] = {Interval::of(1e307, 3e307)};
  std::vector<IntervalDual> iv(1);
  o.p.evaluate(Box{Interval::point(0), box}, iv);
  EXPECT_TRUE(iv[0].d.contains(2) && iv[0].d.hi < 3) << iv[0].d.lo << " " << iv[0].d.hi;
}

TEST(SampledExpr, AnIntervalDerivativeHoldsBothSidesOfACorner) {
  const One o = program(table(0, 2, 1, {0, 1, 0}));
  auto slopes = [&](double x) {
    const Interval box[1] = {Interval::point(x)};
    std::vector<IntervalDual> iv(1);
    o.p.evaluate(Box{Interval::point(0), box}, iv);
    return iv[0].d;
  };
  for (auto [x, left, right] : {std::tuple{1.0, 1.0, -1.0}, {0.0, 0.0, 1.0}, {2.0, -1.0, 0.0}}) {
    const Interval d = slopes(x);
    EXPECT_TRUE(d.contains(left) && d.contains(right)) << x << ": [" << d.lo << ", " << d.hi << "]";
    EXPECT_EQ(dual_at(o.p, x).d[0], right) << x;  // the point derivative stays right-continuous
  }
}

/// A box over many samples is bounded by blocks of them, to the same bits as by each of them, signs of zero too.
TEST(SampledExpr, ABoxOverManySamplesIsBoundedByBlocksAsByEachSample) {
  std::uint64_t seed = 7;
  const auto draw = [&](std::uint64_t below) { return seed = seed * 6364136223846793005u + 1442695040888963407u, (seed >> 33) % below; };
  for (const std::uint32_t count : {2u, 63u, 64u, 65u, 4095u, 4096u, 4097u, 300'001u}) {
    std::vector<double> v(std::size_t(count) * 3);
    for (std::size_t k = 0; k < v.size(); ++k)
      v[k] = k % 3 == 0 ? double(draw(2'000'001)) - 1e6 : k % 3 == 1 ? (draw(2) ? 0.0 : -0.0) : double(k) - 1000;
    const auto by_each = table(0, count - 1, 3, v), by_blocks = table(0, count - 1, 3, v);
    by_blocks->find_ranges();
    EXPECT_EQ(by_blocks->ranges.empty(), count < 64);
    for (std::uint32_t c = 0; c < 3; ++c) {
      const One a = program(by_each, c), b = program(by_blocks, c);
      for (int k = 0; k < 200; ++k) {
        const double from = double(draw(count)) + (k % 3) * .25, to = k == 0 ? count : k % 2 ? from + double(draw(200)) : from + double(draw(count));
        const Interval box[1] = {Interval::of(k == 0 ? -1 : from, to)};
        Interval x[1], y[1];
        a.p.evaluate(Box{Interval::point(0), box}, std::span<Interval>(x, 1)), b.p.evaluate(Box{Interval::point(0), box}, std::span<Interval>(y, 1));
        ASSERT_EQ(std::bit_cast<std::uint64_t>(x[0].lo), std::bit_cast<std::uint64_t>(y[0].lo)) << count << " from " << from << " to " << to << " component " << c;
        ASSERT_EQ(std::bit_cast<std::uint64_t>(x[0].hi), std::bit_cast<std::uint64_t>(y[0].hi)) << count << " from " << from << " to " << to << " component " << c;
      }
    }
  }
}

/// On a sample, and one ulp to either side, the bound is that sample and the slopes on its two
/// sides: nothing of the segment after them. (A read of the clock lands on a sample at most frames
/// of a film whose table holds one or more a frame; a bound a whole step wide there cost a curve
/// up to a thousand times its chords.)
TEST(SampledExpr, ABoundOnASampleHoldsNothingPastItsNeighbours) {
  std::vector<double> falling, mixed, film(6061);
  for (int k = 0; k < 9; ++k) falling.push_back(20.0 - k * k), mixed.push_back((k * 37) % 11 - 5.0);
  for (int k = 0; k < 6061; ++k) film[std::size_t(k)] = std::sin(k * 0.11) + ((k * 7919) % 13) * 0.1;
  const std::vector<std::shared_ptr<SampledTable>> tables = {
      table(0, 8, 1, falling), table(-1, 1, 1, falling), table(0, 8, 1, mixed),
      table(-0.7, 5.3, 1, mixed), table(3e5, 3e5 + 8, 1, mixed), table(0, 50.5, 1, film)};  // the last: 120 a second
  for (const auto& t : tables) {
    const One o = program(t);
    const std::uint32_t last = t->count() - 1;
    auto sample = [&](std::uint32_t k) { return t->values[k]; };
    const double step = (t->domain_max - t->domain_min) / last;
    auto slope = [&](std::int64_t k) {  // 0 outside the domain
      return k < 0 || k >= last ? 0.0 : (sample(std::uint32_t(k) + 1) - sample(std::uint32_t(k))) / step;
    };
    auto enclosed = [&](double lo, double hi) {
      const Interval box[1] = {Interval::of(lo, hi)};
      std::vector<IntervalDual> iv(1);
      o.p.evaluate(Box{Interval::point(0), box}, iv);
      return iv[0];
    };
    int failures = 0;
    for (std::uint32_t k = 0; k <= last && failures < 3; ++k) {
      const double knot = k == last ? t->domain_max : t->domain_min + k * step;
      const double left = slope(std::int64_t(k) - 1), right = slope(k), steepest = std::max(std::fabs(left), std::fabs(right));
      // A few ulps of the argument, times the slope, and the value's own rounding.
      const double near = 1e-15 * (std::fabs(t->domain_min) + std::fabs(t->domain_max)) * 8 * steepest + 1e-14 * 21;
      const double flat = 1e-9 * (1 + steepest);
      for (const double x : {down(knot), knot, up(knot)}) {
        const IntervalDual e = enclosed(x, x);
        const Dual d = dual_at(o.p, x);
        const bool holds = e.v.contains(d.v) && e.d.contains(d.d[0]);
        const bool narrow = e.v.lo >= sample(k) - near && e.v.hi <= sample(k) + near &&
                            e.d.lo >= std::min({left, right}) - flat && e.d.hi <= std::max({left, right}) + flat;
        // On the sample itself: a corner, both of its slopes.
        const bool corner = x != knot || (e.d.lo <= std::min(left, right) + flat && e.d.hi >= std::max(left, right) - flat);
        if ((!holds || !narrow || !corner) && ++failures <= 3)
          ADD_FAILURE() << "sample " << k << " of " << last + 1 << " over [" << t->domain_min << ", " << t->domain_max
                        << "], x " << x << ": [" << e.v.lo << ", " << e.v.hi << "] for " << sample(k) << ", slopes ["
                        << e.d.lo << ", " << e.d.hi << "] for " << left << " and " << right;
      }
      if (k == 0) continue;
      // From one sample to the next: the two, whichever way the table runs.
      const double before = t->domain_min + (k - 1) * step;
      const IntervalDual e = enclosed(before, knot);
      const double lo = std::min(sample(k - 1), sample(k)), hi = std::max(sample(k - 1), sample(k));
      const double both = 1e-15 * (std::fabs(t->domain_min) + std::fabs(t->domain_max)) * 8 *
                              std::max({std::fabs(slope(std::int64_t(k) - 2)), steepest}) + 1e-14 * 21;
      if (!(e.v.lo <= lo + both && e.v.lo >= lo - both && e.v.hi >= hi - both && e.v.hi <= hi + both) && ++failures <= 3)
        ADD_FAILURE() << "samples " << k - 1 << " to " << k << ": [" << e.v.lo << ", " << e.v.hi << "] for [" << lo
                      << ", " << hi << "]";
    }
    EXPECT_EQ(failures, 0);
  }
}

TEST(SampledExpr, AProgramRefusesAnUnboundOrNarrowTable) {
  Builder b;
  const E x = b.param(0);
  const E y = b.sampled(table(0, 1, 2, {0, 1, 2, 3}), 0, x, 1);
  Graph bare;
  bare.nodes = b.graph.nodes;  // no tables: a bare graph
  std::string error;
  const std::uint32_t out[1] = {y.id};
  EXPECT_FALSE(Program::compile(bare, out, 1, error));
  EXPECT_NE(error.find("not bound"), std::string::npos) << error;
  EXPECT_TRUE(Program::compile(b.graph, out, 1, error)) << error;
  const E z = b.sampled(table(0, 1, 2, {0, 1, 2, 3}), 0, x, 2);  // component 2 of 2
  const std::uint32_t out2[1] = {z.id};
  EXPECT_FALSE(Program::compile(b.graph, out2, 1, error));
  EXPECT_NE(error.find("component 2"), std::string::npos) << error;
  // A resource index names one table, the first bound.
  Builder c;
  const E first = c.sampled(table(0, 1, 1, {0, 1}), 4, c.param(0));
  const E again = c.sampled(table(0, 1, 1, {5, 6}), 4, c.param(0));
  EXPECT_EQ(first.id, again.id);
  EXPECT_EQ(c.graph.tables.at(4)->values[1], 1);
  // No table given: unbound, refused (not a null dereference).
  const E w = b.sampled(nullptr, 7, x);
  const std::uint32_t out3[1] = {w.id};
  EXPECT_FALSE(Program::compile(b.graph, out3, 1, error));
  EXPECT_NE(error.find("not bound"), std::string::npos) << error;
}

/// The evaluator checks a graph before its tables are bound and binds them after (validate.h CheckedExpressions): what
/// validate finds of the graph with its tables is what it found without them, and sampled_error's word, the first node's.
TEST(SampledExpr, AGraphCheckedBeforeItsTablesAreBoundIsCheckedAsWithThem) {
  Builder b;
  const E x = b.time() * 2.0;
  const E good = b.sampled(nullptr, 4, x, 1);
  const E first = b.sampled(nullptr, 7, good + b.param(0), 3);  // of a function of two components
  b.sampled(nullptr, 4, first, 5);                              // and a later one of three
  Graph bound = b.graph;
  bound.tables.emplace(4, table(0, 1, 3, {0, 1, 2, 3, 4, 5}));
  std::string error;
  const std::vector<NodeFacts> before = validate(b.graph, error);
  ASSERT_EQ(before.size(), b.graph.nodes.size()) << error;
  EXPECT_EQ(sampled_error(b.graph), "");  // no table: a program's to refuse
  const std::string late = sampled_error(bound);
  EXPECT_NE(late.find("reads component 5 of a sampled function of 3"), std::string::npos) << late;
  EXPECT_TRUE(validate(bound, error).empty());
  EXPECT_EQ(error, late);
  bound.tables.emplace(7, table(0, 1, 2, {0, 1, 2, 3}));
  EXPECT_TRUE(validate(bound, error).empty());
  EXPECT_EQ(error, sampled_error(bound));
  EXPECT_NE(error.find("reads component 3 of a sampled function of 2"), std::string::npos) << error;
  bound.tables[4] = table(0, 1, 6, std::vector<double>(12, 0.5));
  bound.tables[7] = table(0, 1, 4, std::vector<double>(8, 0.5));
  EXPECT_EQ(sampled_error(bound), "");
  const std::vector<NodeFacts> after = validate(bound, error);
  ASSERT_EQ(after.size(), before.size()) << error;
  for (std::size_t i = 0; i < after.size(); ++i)
    EXPECT_EQ(std::tie(after[i].has_time, after[i].has_read, after[i].free, after[i].params, after[i].states),
              std::tie(before[i].has_time, before[i].has_read, before[i].free, before[i].params, before[i].states));
}

/// The cost of one evaluation beside Add's (reported, not asserted): the value
/// evaluator over a node of each, 10^6 points.
TEST(SampledExpr, CostBesideAdd) {
  std::vector<double> v(4096);
  for (std::size_t i = 0; i < v.size(); ++i) v[i] = std::sin(double(i) * 0.01);
  const auto t = table(0, 1, 1, v);
  Builder b;
  const E x = b.param(0);
  const E s = b.sampled(t, 0, x), a = x + b.constant(0.5);
  std::string error;
  for (const auto& [name, e] : {std::pair{"Add", a}, std::pair{"Sampled", s}}) {
    const std::uint32_t out[1] = {e.id};
    auto p = Program::compile(b.graph, out, 1, error);
    ASSERT_TRUE(p) << error;
    double sink = 0, value[1];
    const int n = 1000000;
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; ++i) {
      const double params[1] = {double(i % 1000) / 999.0};
      p->evaluate(Point{0, params}, value);
      sink += value[0];
    }
    const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / n;
    std::printf("%s: %.1f ns per evaluation (a program of 2 nodes; checksum %g)\n", name, ns, sink);
  }
}

// A surface's folds are the places of its straight tables that go by one of its ways alone, those that its outputs reach.
TEST(SampledExpr, ASurfaceIsFoldedAcrossTheWayThatAStraightTableIsReadAlong) {
  const auto sharp = table(0, 2, 1, {0, 1, 0}), smooth = table(0, 2, 1, {0, 1, 0});
  smooth->between = schema::SamplesBetween::Curve;
  Builder b;
  const E u = b.param(0), v = b.param(1), t = b.time();
  const E along_u = b.sampled(sharp, 0, 2.0 * u + t), along_v = b.sampled(sharp, 0, b.sampled(smooth, 1, v));
  const E of_both = b.sampled(sharp, 0, u + v), of_none = b.sampled(sharp, 0, t), rounded = b.sampled(smooth, 1, u), whole = b.sampled(sharp, 0, floor(2.0 * u));
  const E in_loop = b.loop(2, {b.constant(0)}, [&](E k, std::span<const E> s) { return std::vector<E>{s[0] + b.sampled(sharp, 0, u * k)}; })[0];
  const E of_loop = b.sampled(sharp, 0, b.loop(2, {v}, [&](E, std::span<const E> s) { return std::vector<E>{s[0] * 0.5}; })[0]);
  const auto axes = [&](std::initializer_list<E> outputs) {
    std::vector<std::uint32_t> ids;
    for (const E& e : outputs) ids.push_back(e.id);
    return fold_axes(b.graph, ids);
  };
  EXPECT_EQ(axes({u, v, along_u}), 1u);
  EXPECT_EQ(axes({u, v, along_v}), 2u);
  EXPECT_EQ(axes({along_u, v, along_v}), 3u);
  EXPECT_EQ(axes({u, v, of_loop}), 2u) << "what comes of a loop goes by what went into it";
  for (const E& none : {of_both, of_none, rounded, whole, in_loop}) EXPECT_EQ(axes({u, v, none}), 0u) << none.id;
  const std::uint32_t outputs[] = {u.id, v.id, (along_u * along_v).id};
  EXPECT_EQ(folds_of(b.graph, outputs), (std::vector<Fold>{{b.graph.nodes[along_u.id].a, 0, 0, 1, 2}, {b.graph.nodes[along_v.id].a, 1, 0, 1, 2}}));
}

}  // namespace
}  // namespace palladion::eval
