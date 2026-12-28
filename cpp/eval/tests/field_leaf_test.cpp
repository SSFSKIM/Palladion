// A formula that reads numbers on a grid (expr.fbs Field): its slopes, its bounds over boxes, and the evaluators of many
// places, against GridField's values.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <random>
#include <vector>

#include "../src/expr_line.h"
#include "../src/line_lanes.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/fields.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using Kind = S::ColumnKind;
using P = S::PropertyId;
using U = std::uint32_t;

/// Grids of numbers drawn at random, of every number of axes and every way past an end, still and moving in each way.
struct Grids {
  std::unique_ptr<Built> built;
  std::vector<FieldReading> all;

  explicit Grids(std::uint32_t seed, bool curve = false) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> any(-2, 2), part(0, 1);
    Package s;
    s.t().root = s.frames(60);
    struct Which {
      U node, column, component;
    };
    std::vector<Which> which;
    for (int axes = 1; axes <= 3; ++axes)
      for (const S::Spread past : {S::Spread::Pad, S::Spread::Repeat, S::Spread::Reflect}) {
        std::vector<S::FieldAxisT> at;
        const U sizes[3] = {axes == 1 ? 90u : 13u, 9, 6};
        U places = 1;
        for (int a = 0; a < axes; ++a) at.push_back(axis(sizes[a], a - 1.0, a == 1 ? -0.5 : 0.25, past)), places *= sizes[a];
        const auto numbers = [&](U count, double by = 1) {
          std::vector<double> v(count);
          for (double& x : v) x = any(rng) * by;
          return column_data(v);
        };
        const auto light = [&](U count) {
          std::vector<double> v;
          for (U k = 0; k < count; ++k) v.insert(v.end(), {any(rng) + 2, any(rng) + 2, any(rng) + 2, part(rng) < 0.3 ? 0.0 : 0.2 + part(rng)});
          return column_data(v);
        };
        const U n = s.grid(at, kFlicksPerSecond / 2), flowing = s.grid(at, kFlicksPerSecond / 2);
        s.grid_column(n, "still", 1, numbers(places));
        s.grid_column(n, "whole", 1, numbers(places), Kind::Whole);
        s.grid_column(n, "lit", 4, light(places), Kind::Light);
        s.grid_column(n, "mixed", 2);
        s.grid_column(n, "eased", 1).rate = 5;
        s.grid_column(n, "rate", 1);
        s.grid_samples(n, 4, {numbers(8 * places), numbers(4 * places), numbers(4 * places)});
        s.grid_column(flowing, "followed", 1), s.grid_column(flowing, "flow", std::uint8_t(axes)), s.grid_column(flowing, "light", 4, {}, Kind::Light);
        s.grid_samples(flowing, 4, {numbers(4 * places), numbers(4 * places * U(axes), 0.4), light(4 * places)});
        s.grid_of(flowing).flow = 1;
        if (curve)
          for (U node : {n, flowing})
            for (auto& col : s.grid_of(node).columns)
              if (col->kind == Kind::Number) col->between = S::SamplesBetween::Curve;
        which.insert(which.end(), {{n, 0, 0}, {n, 1, 0}, {n, 2, 1}, {n, 2, 3}, {n, 3, 1}, {n, 4, 0}, {flowing, 0, 0}, {flowing, 2, 2}});
      }
    built = build(s);
    if (!built) return;
    const ir::Container& c = *built->container;
    std::map<U, std::shared_ptr<const GridField>> fields;
    for (const Which& w : which) {
      auto& f = fields[w.node];
      if (!f) f = std::make_shared<const GridField>(*c.package()->composition()->nodes()->Get(w.node)->kind_as_SampledField(),
                                                    PackageResources{[&c](U i) { return c.resource(i); }, U(c.resources.size())});
      all.push_back({f, w.column, w.component});
    }
  }
};

TEST(FieldLeaf, LocalCornersAndUploadsAgreeToTheBit) {
  const Grids grids(19, true);
  ASSERT_FALSE(grids.all.empty());
  for (const auto& r : grids.all) {
    if (!r.field->curved(r.column)) continue;
    const auto& f = *r.field;
    const U k = f.rows().sampled(r.column) ? 2 : 0;
    const auto read = [&](int i) {
      std::array<Dual, 4> q{};
      for (U a = 0; a < f.axes(); ++a) {
        const auto& x = f.axis(a);
        const double t = i == 0 ? 0 : i == 1 ? x.count - 1 : i == 2 ? -.625 : i == 3 ? x.count + .25 : i * .435;
        q[a].v = x.first + x.step * t, q[a].d[a] = 1;
      }
      q[f.axes()].v = k * f.rows().seconds();
      return r.value(q.data());
    };
    std::array<Dual, 10> sparse;
    for (int i = 0; i < 10; ++i) sparse[i] = read(i);
    ASSERT_FALSE(f.curve(r.column, k, GridField::Use::Cell));  // not a whole relief for ten places
    const auto all = f.curve(r.column, k);
    ASSERT_TRUE(all);
    for (int i = 0; i < 10; ++i) {
      const auto v = read(i);
      EXPECT_EQ(std::bit_cast<std::uint64_t>(sparse[i].v), std::bit_cast<std::uint64_t>(v.v));
      for (U j = 0; j < f.axes(); ++j)
        EXPECT_EQ(std::bit_cast<std::uint64_t>(sparse[i].d[j]), std::bit_cast<std::uint64_t>(v.d[j]));
    }
  }
}

TEST(FieldLeaf, BetweenTheSamples) {
  Package s;
  s.t().root = s.frames(60);
  const auto add = [&](std::vector<double> v, S::Spread past = S::Spread::Pad) {
    const U node = s.grid({axis(U(v.size()), 0, 1, past)});
    s.grid_column(node, "wave", 1, column_data(v)).between = S::SamplesBetween::Curve;
    s.grid_column(node, "line", 1, column_data(v));
    return node;
  };
  const U wave = add({0, 1, 0, -1}), one = add({7}), two = add({5, 7}), three = add({0, 1, 0}), ring = add({0, 1, 0, -1}, S::Spread::Repeat);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto& c = *built->container;
  const auto grid = [&](U node) {
    return grid_field(*c.package()->composition()->nodes()->Get(node)->kind_as_SampledField(), {[&](U i) { return c.resource(i); }, U(c.resources.size())});
  };
  const auto check = [&](U node, double x, double value, double slope) {
    const auto f = grid(node);
    ASSERT_TRUE(f);
    const FieldReading curve{f}, line{f, 1};
    EXPECT_NE(curve.key(), line.key());
    const Dual place[]{{x, {1}}, {}};
    const Dual d = curve.value(place);
    EXPECT_DOUBLE_EQ(d.v, value) << x;
    EXPECT_DOUBLE_EQ(d.d[0], slope) << x;
  };
  check(one, 0.5, 7, 0);
  check(two, 0.25, 5.5, 2);
  check(two, 1, 7, 2);
  check(three, 0.5, 0.625, 1.25);
  check(three, -0.5, 0, 0);
  check(three, 2.01, 0, 0);
  check(three, 2, 0, -1);
  check(ring, -0.5, -0.625, 1.25);
  check(ring, 3.5, -0.625, 1.25);
  for (int i = 0; i < 16; ++i) {
    const double x = i / 16.;
    check(wave, 1 + x, 1 - 2 * x * x + x * x * x, -4 * x + 3 * x * x);
  }
}

TEST(FieldLeaf, TheSamePatchAlongEveryAxis) {
  Package s;
  s.t().root = s.frames(60);
  const auto add = [&](std::vector<S::FieldAxisT> axes, std::vector<double> v) {
    const U node = s.grid(axes);
    s.grid_column(node, "wave", 1, column_data(v)).between = S::SamplesBetween::Curve;
    return node;
  };
  const auto line = axis(6, 0, 1);
  const U hold = add({line}, {0, 0, 1, 1, 2, 2}), top = add({line}, {0, 0, 1, 1, 0, 0});
  const U ring = add({axis(4, 0, 1, S::Spread::Repeat)}, {1, 0, 0, 1});
  const U mirror = add({axis(3, 0, 1, S::Spread::Reflect)}, {0, 1, 2});
  std::vector<double> a(216), b(216);
  for (U z = 0; z < 6; ++z)
    for (U y = 0; y < 6; ++y)
      for (U x = 0; x < 6; ++x)
        a[x + y * 6 + z * 36] = b[z + x * 6 + y * 36] = double((x * y + z * z + x) % 13) + 4 * (x / 2);
  const U xyz = add({line, line, line}, a), zxy = add({line, line, line}, b);
  const U orders = add({axis(3), axis(3), axis(2)}, {0, 0, 0, 0, 0, 0, 0, 1, 1,
                                                     0, 0, 0, 0, 1, 2, 0, 2, 4});
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto& c = *built->container;
  const auto get = [&](U node) {
    return FieldReading{grid_field(*c.package()->composition()->nodes()->Get(node)->kind_as_SampledField(),
                                   {[&](U i) { return c.resource(i); }, U(c.resources.size())})};
  };
  const auto at = [&](FieldReading f, double x, double y = 0, double z = 0) {
    const Dual q[]{{x, {1, 0}}, {y, {0, 1}}, {z, {}}, {}};
    return f.value(q);
  };
  // At (1,1,0) the six orders xyz, xzy, yxz, yzx, zxy, zyx give 1, 1, 1, 1, 3/4 and 0.
  // Applying the last axis to the averaged pair instead fails: X of the averaged yz is 7/8, not 1/2.
  EXPECT_DOUBLE_EQ(get(orders).field->curve(0, 0)->at(7, 4), 19. / 24);
  EXPECT_EQ(at(get(hold), 2.25).v, 1);
  EXPECT_EQ(at(get(hold), 2.25).d[0], 0);
  EXPECT_EQ(at(get(top), 2.5).v, 1.125);
  EXPECT_EQ(at(get(ring), -.5).v, 1.125);
  EXPECT_EQ(at(get(mirror), 2).d[0], 0);
  EXPECT_EQ(at(get(mirror), 2.25).d[0], -at(get(mirror), 1.75).d[0]);
  const auto f = get(xyz), g = get(zxy);
  for (int i = 1; i < 5; ++i) {
    const double y = i + .31, z = 4.25 - i;
    const Dual p = at(f, i + .37, y, z), q = at(g, z, i + .37, y);
    EXPECT_NEAR(p.v, q.v, 1e-12);
    EXPECT_NEAR(p.d[0], q.d[1], 1e-12);
    for (int j = 0; j < 2; ++j)
      EXPECT_NEAR(at(f, i - 1e-10, y, z).d[j], at(f, i + 1e-10, y, z).d[j], 1e-7);
  }
}

TEST(FieldLeaf, OnlyTheCornersOfTheOpenFaceAreNeeded) {
  // The package refuses nonfinite data. Supply a hole directly, as for the bare Sampled op.
  Package s;
  s.t().root = s.frames(60);
  const U g = s.grid({axis(3), axis(3)});
  s.grid_column(g, "wave", 1, column_data(std::vector<double>(9))).between = S::SamplesBetween::Curve;
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto& record = *built->container->package()->composition()->nodes()->Get(g)->kind_as_SampledField();
  const auto bytes = column_data(std::vector<double>{1, 2, NAN, 2, 3, NAN, NAN, NAN, NAN});
  const GridField grid(record, {[&](U) { return std::span<const std::uint8_t>(bytes); }, U(built->container->resources.size())});
  const auto at = [&](double x, double y) {
    const Dual q[]{{x, {1, 0}}, {y, {0, 1}}};
    Dual r;
    grid.value(0, q, {}, std::span(&r, 1));
    return r;
  };
  for (const auto& [x, y] : {std::pair{1., .5}, std::pair{.5, 1.}, std::pair{1., 1.}}) {
    const auto d = at(x, y);
    EXPECT_EQ(d.v, 1 + x + y);
    EXPECT_EQ(d.d[0], 1);
    EXPECT_EQ(d.d[1], 1);
  }
  EXPECT_TRUE(std::isnan(at(1.25, .5).v));
  EXPECT_TRUE(std::isnan(at(.5, 1.25).v));
}

TEST(FieldLeaf, RoundingCannotLoseTheLastSlopesNeighbour) {
  Package s;
  s.t().root = s.frames(60);
  const U g = s.grid({axis(5, 0, 1)});
  s.grid_column(g, "wave", 1, column_data(std::vector<double>{1e40, 0, 0, 1e40, 0})).between = S::SamplesBetween::Curve;
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto& c = *built->container;
  const FieldReading f{grid_field(*c.package()->composition()->nodes()->Get(g)->kind_as_SampledField(), {[&](U i) { return c.resource(i); }, U(c.resources.size())})};
  ASSERT_TRUE(f.field);
  // The upper end lies in cell 1, but plus one it rounds to 2. The slope at 2 still reads sample 3.
  const double end[] = {std::nextafter(1., 2.), 0};
  const Interval box[] = {{-1, end[0]}, {0, 0}};
  EXPECT_LT(f.value(end), -1);
  EXPECT_TRUE(f.over(box).contains(f.value(end)));
}

void check_bounds(bool curve) {
  const Grids grids(7, curve);
  ASSERT_FALSE(grids.all.empty());
  std::mt19937 rng(11);
  std::uniform_real_distribution<double> unit(0, 1);
  for (std::size_t g = 0; g < grids.all.size(); ++g) {
    const FieldReading& f = grids.all[g];
    const U count = f.operands();
    const bool whole = f.field->kind(f.column) == Kind::Whole;
    for (int round = 0; round < 60; ++round) {
      const double size = std::pow(10.0, -4 * unit(rng));  // up to far wider than the grid, down to well within a cell
      std::array<double, kMostOperands> from{}, by{};
      Interval box[kMostOperands], slopes[kMostOperands];
      for (U a = 0; a < count; ++a) {
        const bool moment = a + 1 == count;
        from[a] = moment ? 1.7 * unit(rng) - 0.1 : 6 * unit(rng) - 3;
        by[a] = round % 3 == 0 && moment ? 0 : unit(rng) * size * (moment ? 1 : 6);
        if (round % 4 == 0 && !moment) from[a] = std::round(from[a] * 4) / 4;  // a border of a cell at the end of the box
        box[a] = Interval::of(from[a], from[a] + by[a]);
      }
      const Interval v = f.over(box, {slopes, count}), alone = f.over(box);
      ASSERT_EQ(v.lo, alone.lo);
      ASSERT_EQ(v.hi, alone.hi);
      for (int k = 0; k < 40; ++k) {
        double x[kMostOperands], y[kMostOperands];
        for (U a = 0; a < count; ++a) {
          const auto end = [&] { return unit(rng) < 0.2 ? std::round(unit(rng)) : unit(rng); };
          x[a] = std::min(from[a] + by[a] * end(), from[a] + by[a]), y[a] = x[a];
        }
        const double p = f.value(x);
        ASSERT_TRUE(p >= v.lo && p <= v.hi) << "grid " << g << " round " << round << ": " << p << " in " << v.lo << " " << v.hi;
        if (whole) continue;
        const U a = U(rng() % count);
        y[a] = from[a] + by[a] * unit(rng);
        const double off = y[a] - x[a];
        if (std::fabs(off) < 1e-7) continue;
        // The seconds are read in whole flicks.
        const double slope = (f.value(y) - p) / off;
        const double slack = (1e-6 + (a + 1 == count ? 2 / (double(kFlicksPerSecond) * std::fabs(off)) : 0)) * (1 + std::fabs(slope));
        ASSERT_TRUE(slope >= slopes[a].lo - slack && slope <= slopes[a].hi + slack)
            << "grid " << g << " round " << round << " operand " << a << ": " << slope << " in " << slopes[a].lo << " " << slopes[a].hi;
      }
    }
    if (whole) continue;
    // Around one place inside a cell the bounds close in on the value and on the slopes there.
    Dual at[kMostOperands];
    Interval box[kMostOperands], slopes[kMostOperands];
    for (U a = 0; a < count; ++a) {
      const bool moment = a + 1 == count;
      const double x = moment ? 0.61 : a == 1 ? 0.13 : a - 0.9 + 0.013;
      at[a].v = x, box[a] = Interval::of(x - 1e-7, x + 1e-7);
      if (a < U(kTangents)) at[a].d[a] = 1;
    }
    const Interval v = f.over(box, {slopes, count});
    const Dual d = f.value(at);
    EXPECT_LT(v.hi - v.lo, 1e-4) << g;
    for (U a = 0; a < std::min<U>(count, kTangents); ++a) {
      EXPECT_LT(slopes[a].hi - slopes[a].lo, 1e-3) << g << " " << a;
      EXPECT_TRUE(d.d[a] >= slopes[a].lo && d.d[a] <= slopes[a].hi) << g << " " << a << ": " << d.d[a] << " in " << slopes[a].lo << " " << slopes[a].hi;
    }
  }
}

TEST(FieldLeaf, ItsBoundsHoldEveryValueAndEverySlopeAndCloseIn) { check_bounds(false); }
TEST(FieldLeaf, BoundsOfTheCurve) { check_bounds(true); }

/// Along a line through a grid: one place's and many places' evaluators, and what bounds a curve drawn by it.
TEST(FieldLeaf, AlongALineEveryEvaluatorSaysTheSame) {
  const Grids grids(23, true);
  std::mt19937 rng(5);
  std::uniform_real_distribution<double> unit(0, 1);
  for (std::size_t g = 0; g < grids.all.size(); ++g) {
    const FieldReading& f = grids.all[g];
    Builder b;
    const E t = b.param(0);
    std::vector<E> place;
    for (U a = 0; a < f.field->axes(); ++a) place.push_back((0.3 + 0.2 * a) * t - (0.7 - 0.3 * a));
    if (g % 2) place[0] = place[0] + 0.1 * sin(t);
    place.push_back(b.constant(0.8));
    const U out = (b.field(std::make_shared<const FieldReading>(f), 0, place) * 2.0 + t).id;
    std::string error;
    const auto program = Program::compile(b.graph, std::span(&out, 1), 1, error);
    ASSERT_TRUE(program) << error;
    line::Kernels rules = line::kernels();  // with the library's sine, as the program has it
    rules.sine = nullptr, rules.sine_points = nullptr;
    const line::Instead exact(rules);
    auto line = LineProgram::make(*program, 0, {}, -2, 6);
    ASSERT_TRUE(line);
    std::vector<double> ts, got, knots;
    for (int k = 0; k < 200; ++k) ts.push_back(-2 + 8 * unit(rng));
    got.resize(ts.size()), knots.resize(2 * ts.size());
    line->points(ts, got.data()), line->knots(ts, knots.data());
    const auto value = [&](double x) {
      double v;
      program->evaluate(Point{.params = std::span(&x, 1)}, std::span(&v, 1));
      return v;
    };
    for (std::size_t k = 0; k < ts.size(); ++k) {
      Dual d;
      program->evaluate(Point{.params = std::span(&ts[k], 1)}, std::span(&d, 1));
      ASSERT_EQ(got[k], value(ts[k]));
      ASSERT_EQ(knots[k], got[k]);
      ASSERT_EQ(knots[ts.size() + k], d.d[0]);
    }
    const bool followed = f.field->flow() != kNone && f.field->moves(f.column), whole = f.field->kind(f.column) == Kind::Whole;
    std::vector<double> at = line->corners_between(-2, 6);
    if (g % 2 == 0) EXPECT_GE(at.size(), 9u) << g;
    if (g % 2 || followed || whole) continue;
    // From one border to the next it is a polynomial, and known as one: a cubic fits it to what `twist` says.
    int smooth = 0;
    for (std::size_t k = 0; k + 1 < at.size(); ++k) {
      const double lo = at[k] + 0.01 * (at[k + 1] - at[k]), hi = at[k + 1] - 0.01 * (at[k + 1] - at[k]);
      Jet jet;
      line->jets(std::span(&lo, 1), std::span(&hi, 1), &jet);
      if (hi - lo < 1e-3 || !std::isfinite(jet.bend)) continue;
      ++smooth;
      for (int i = 0; i <= 8; ++i) {
        const double s = i / 8.0, x = lo + s * (hi - lo), chord = value(lo) + s * (value(hi) - value(lo));
        ASSERT_LE(std::fabs(value(x) - chord), jet.bend / 4 + 1e-9) << g << " " << k;
        ASSERT_TRUE(value(x) >= jet.e.v.lo && value(x) <= jet.e.v.hi);
      }
    }
    EXPECT_GT(smooth, f.field->kind(f.column) == Kind::Light ? 0 : int(at.size()) / 3) << g;  // no jet where a colour's alpha may be 0
  }
}

/// A formula of a scene reads the field at its own moment, or at another that it states; and so does a table's.
TEST(FieldLeaf, AFormulaReadsTheMomentOfTheFieldOrItsOwn) {
  Package s;
  s.t().root = s.frames(60);
  const U f = s.grid({axis(5, 0, 1)}, kFlicksPerSecond);
  s.grid_column(f, "a", 1);
  std::vector<double> v;
  for (int t = 0; t < 3; ++t)
    for (int x = 0; x < 5; ++x) v.push_back(10 * t + x);
  s.grid_samples(f, 3, {column_data(v)});
  s.base(f, P::SampleTime, expr({(0.5 * s.b.time()).id}));  // at half speed
  auto r = std::make_unique<S::ColumnReadT>();
  r->table = f, r->column = 0, r->component = 0;
  s.pkg->composition->column_reads.push_back(std::move(r));
  auto own = std::make_unique<S::ReadT>();
  own->node = f, own->channel = S::ReadChannel::Property, own->property = P::SampleTime;
  s.pkg->composition->reads.push_back(std::move(own));
  const E now = s.b.read(0);
  const auto field = [&](E x, E moment) { return s.b.field(nullptr, 0, std::array{x, moment}); };
  const U node = s.path(0, unit_square());
  s.base(node, P::Translation, expr({field(s.b.time() + 1, now).id, field(s.b.constant(2), s.b.constant(1.5)).id, s.b.constant(0).id}));
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (const int frame : {0, 6, 30, 45}) {
    const double t = frame / 60.0;
    const EvaluatedScene scene = e->evaluate(frame * s.frame);
    EXPECT_NEAR(scene.nodes[node][P::Translation][0], 10 * 0.5 * t + t + 1, 1e-9) << frame;
    EXPECT_NEAR(scene.nodes[node][P::Translation][1], 17, 1e-12) << frame;
  }
}

}  // namespace
}  // namespace palladion::eval::test
