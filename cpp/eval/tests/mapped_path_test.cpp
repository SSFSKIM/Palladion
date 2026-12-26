// An outline whose points go through one formula (package.fbs MappedPath; mapped_path.h).
#include <bit>
#include <cmath>
#include <limits>
#include <random>

#include "palladion/eval/mapped_path.h"
#include "palladion/eval/path_ops.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using V = S::PathVerb;

bool same_bits(double a, double b) {
  return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b) || (std::isnan(a) && std::isnan(b));
}

/// A formula with something of each kind in it: what reads no Param, what does, a branch, a loop, a pole.
std::vector<E> formula(Builder& b, bool width) {
  using O = ExprOp;
  const E u = b.param(0), v = b.param(1), w = b.param(2), t = b.time();
  const E turn = b.op(O::Mul, b.op(O::Sin, t), b.constant(0.7));
  const E x = b.op(O::Div, b.op(O::Cos, b.op(O::Add, u, turn)), b.op(O::Add, v, b.constant(0.5)));
  const E near = b.op(O::Lt, b.op(O::Abs, u), b.op(O::Exp, turn));
  const auto sum = b.loop(5, {b.constant(0)}, [&](E k, std::span<const E> s) {
    return std::vector<E>{b.op(O::Add, s[0], b.op(O::Mul, b.op(O::Sin, b.op(O::Mul, k, v)), w))};
  });
  const E y = b.op(O::Select, near, sum[0], b.op(O::Atan2, u, b.op(O::Sub, v, t)));
  if (!width) return {x, y};
  return {x, y, b.op(O::Select, near, b.constant(1), b.op(O::Sub, u, b.constant(1)))};
}

struct Drawn {
  Package s;
  std::uint32_t node = 0;
  std::vector<double> data;
  std::size_t rows;
  Drawn(std::size_t n, bool narrow, bool width) : rows(n) {
    std::mt19937_64 rng(n);
    std::uniform_real_distribution<double> real(-3, 3);
    for (std::size_t i = 0; i < 3 * n; ++i) data.push_back(narrow ? double(float(real(rng))) : real(rng));
    if (n > 3) data[n + 3] = -0.5;  // a pole
    std::vector<V> verbs(n, V::LineTo);
    verbs[0] = V::MoveTo;
    s.t().root = s.frames(10);
    node = s.mapped_path(0, path_verbs(verbs), linear_data(std::uint32_t(n), data, narrow), formula(s.b, width));
    s.base(node, P::StrokeWidth, constant({0.1})), s.base(node, P::StrokeOpacity, constant({1}));
  }
};

TEST(MappedPath, APointIsWhatTheFormulaGivesForItsRowAlone) {
  for (const bool narrow : {false, true})
    for (const bool width : {false, true})
      for (const std::size_t n : {1u, 2u, 7u, 8u, 9u, 64u, 333u}) {
        Drawn d(n, narrow, width);
        const auto built = build(d.s);
        ASSERT_TRUE(built);
        const auto e = evaluator(*built);
        ASSERT_TRUE(e);
        std::string error;
        const S::Composition& comp = *built->container->package()->composition();
        const Graph graph = from_schema(comp.expr());
        const auto* map = comp.nodes()->Get(d.node)->kind_as_Path2D()->source_as_MappedPath()->map()->outputs();
        const std::vector<std::uint32_t> outputs(map->begin(), map->end());
        const auto program = Program::compile(graph, outputs, 3, error);
        ASSERT_TRUE(program) << error;
        for (const std::int64_t f : {7, 0, 3}) {
          const auto path = e->evaluate(f * d.s.frame).nodes[d.node].geometry.path;
          ASSERT_TRUE(path);
          ASSERT_EQ(path->points.size(), 2 * n);
          for (std::size_t i = 0; i < n; ++i) {
            const double row[3] = {d.data[i], d.data[n + i], d.data[2 * n + i]};
            double want[3] = {0, 0, 1};
            program->evaluate(Point{FrameGrid::seconds(f * d.s.frame), row, {}}, std::span<double>(want, outputs.size()));
            EXPECT_TRUE(same_bits(path->points[2 * i], want[0]) && same_bits(path->points[2 * i + 1], want[1])) << n << " " << i;
            const double got = path->widths.empty() ? 1 : path->widths[i];
            EXPECT_EQ(got, want[2] > 0 ? std::min(want[2], 1.0) : 0) << n << " " << i;
          }
        }
      }
}

TEST(MappedPath, WhatHoldsStillIsMadeOnce) {
  Package s;
  s.t().root = s.frames(3);
  const E u = s.b.param(0), v = s.b.param(1);
  const auto n = s.mapped_path(0, path_verbs(std::vector<V>{V::MoveTo, V::LineTo}), linear_data(2, {1, 2, 3, 4}),
                               {s.b.op(ExprOp::Mul, u, v), v});
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  const EvaluatedScene a = e->evaluate(0), b = e->evaluate(2 * s.frame);
  EXPECT_EQ(a.nodes[n].geometry.path, b.nodes[n].geometry.path);
  EXPECT_EQ(a.nodes[n].geometry.path->points, (std::vector<double>{3, 3, 8, 4}));
}

TEST(MappedPath, WhatIsNotKeptIsLeftOut) {
  std::mt19937_64 rng(5);
  Package s;
  s.t().root = s.frames(40);
  // Rings and lines of 1 to 30 points; a row stays while its third number is above the time's.
  std::vector<V> verbs;
  std::vector<double> x, y, much;
  while (x.size() < 700) {
    const std::size_t n = 1 + rng() % 30;
    for (std::size_t i = 0; i < n; ++i) {
      verbs.push_back(i ? V::LineTo : V::MoveTo);
      x.push_back(double(rng() % 1000)), y.push_back(double(rng() % 1000)), much.push_back(double(rng() % 100) / 100);
    }
    if (rng() % 2) verbs.push_back(V::Close);
  }
  const std::size_t rows = x.size();
  std::vector<double> data = x;
  data.insert(data.end(), y.begin(), y.end());
  data.insert(data.end(), much.begin(), much.end());
  using O = ExprOp;
  const E u = s.b.param(0), v = s.b.param(1), w = s.b.param(2), t = s.b.time();
  const auto n = s.mapped_path(0, path_verbs(verbs), linear_data(std::uint32_t(rows), data),
                               {s.b.op(O::Mul, u, s.b.op(O::Cos, t)), s.b.op(O::Add, v, t), s.b.op(O::Div, u, s.b.constant(1000))},
                               {s.b.op(O::Sub, w, s.b.op(O::Mul, t, s.b.constant(2)))});
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  std::size_t least = rows;
  for (int f = 0; f < 40; ++f) {
    const auto path = e->evaluate(f * s.frame).nodes[n].geometry.path;
    ASSERT_TRUE(path);
    const double at = FrameGrid::seconds(f * s.frame);
    std::vector<std::uint8_t> want;
    std::vector<double> points, widths;
    std::size_t row = 0;
    bool begun = false;
    for (const V k : verbs) {
      if (k == V::Close) {
        if (begun) want.push_back(std::uint8_t(k));
        continue;
      }
      begun = begun && k != V::MoveTo;
      if (much[row] - at * 2 > 0) {
        want.push_back(std::uint8_t(begun ? V::LineTo : V::MoveTo));
        begun = true;
        points.push_back(x[row] * std::cos(at)), points.push_back(y[row] + at), widths.push_back(x[row] / 1000);
      }
      ++row;
    }
    EXPECT_EQ(path->verbs, want) << f;
    ASSERT_EQ(path->points.size(), points.size());
    for (std::size_t i = 0; i < points.size(); ++i) EXPECT_NEAR(path->points[i], points[i], 1e-9);
    if (!points.empty()) EXPECT_EQ(path->widths, widths);
    least = std::min(least, points.size() / 2);
  }
  EXPECT_EQ(least, 0u);
}

TEST(MappedPath, ATrimOfWhatComesAndGoesGoesByLength) {
  for (const bool by_length : {false, true}) {
    Package s;
    s.t().root = s.frames(3);
    const auto n = s.mapped_path(0, path_verbs(std::vector<V>{V::MoveTo, V::LineTo}), linear_data(2, {1, 2, 3, 4}),
                                 {s.b.param(0), s.b.param(1)}, {s.b.param(0)});
    s.base(n, P::TrimEnd, constant({0.5}));
    if (by_length) s.pkg->composition->nodes[n]->kind.AsPath2D()->trim_mode = S::TrimMode::ArcLength;
    ir::Diagnostics d;
    if (const auto made = ir::build_package(s.wire(), d))
      if (const auto c = ir::parse_container(made->file, ir::Verify::Full, d)) SceneEvaluator::create(*c, d);
    EXPECT_EQ(messages(d).find("goes by length") != std::string::npos, !by_length) << messages(d);
  }
}

TEST(MappedPath, OneOfASwitchsSources) {
  Package s;
  const auto now = s.frames(0);
  s.t().root = s.seq({s.frames(2), now, s.frames(2)});
  const auto verbs = path_verbs(std::vector<V>{V::MoveTo, V::LineTo});
  std::vector<S::PathSourceUnion> k(2);
  const E u = s.b.param(0);
  k[0].Set(s.mapped(verbs, linear_data(2, {1, 2}), {u, s.b.op(ExprOp::Add, u, s.b.time())}));
  k[1].Set(s.mapped(verbs, linear_data(2, {5, 6}), {u, u}));
  const auto n = s.path_switch(0, std::move(k));
  s.base(n, P::Choice, constant({1}));
  s.tween(n, P::Choice, now, from_current(), constant({2}));
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  const double t = FrameGrid::seconds(s.frame);
  EXPECT_EQ(e->evaluate(s.frame).nodes[n].geometry.path->points, (std::vector<double>{1, 1 + t, 2, 2 + t}));
  EXPECT_EQ(e->evaluate(3 * s.frame).nodes[n].geometry.path->points, (std::vector<double>{5, 5, 6, 6}));
}

TEST(MappedPath, WhatIsMalformedIsRefusedByName) {
  struct Case {
    const char* says;
    std::vector<std::uint8_t> data;
    int outputs;
    std::uint32_t param;
  };
  const std::vector<double> xy = {1, 2, 3, 4};
  const std::vector<Case> cases = {
      {"has 1 outputs, not x, y and at most a width", linear_data(2, xy), 1, 0},
      {"has 4 outputs, not x, y and at most a width", linear_data(2, xy), 4, 0},
      {"has 1 rows, and the path has 2 points", linear_data(1, xy), 2, 0},
      {"an entry that is not finite", linear_data(2, {1, 2, std::nan(""), 4}), 2, 0},
      {"Param 2", linear_data(2, xy), 2, 2},
      {"has 300 columns, more than 256", linear_data(2, std::vector<double>(600, 1.0)), 2, 0},
  };
  for (const Case& c : cases) {
    Package s;
    s.t().root = s.frames(3);
    s.mapped_path(0, path_verbs(std::vector<V>{V::MoveTo, V::LineTo}), c.data,
                  std::vector<E>(std::size_t(c.outputs), s.b.param(c.param)));
    ir::Diagnostics d;
    if (const auto made = ir::build_package(s.wire(), d))
      if (const auto c = ir::parse_container(made->file, ir::Verify::Full, d)) SceneEvaluator::create(*c, d);
    EXPECT_NE(messages(d).find(c.says), std::string::npos) << c.says << ": " << messages(d);
  }
}

}  // namespace
}  // namespace palladion::eval::test
