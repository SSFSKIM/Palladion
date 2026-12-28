// The Sampled expression op (K1.h) in built packages: its table travels as a
// SampledFunction resource that the build sorts and hashes like any other, the
// scene evaluator binds it from the package alone, the package hash and frame keys
// follow its samples, and the build refuses a table, component or resource it
// cannot evaluate. What a parametric surface (a GPU kernel) reads at one place of a table is
// an input of its kernel; a table that it reads along itself is the kernel's own.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <memory>
#include <random>

#include "../src/expr_line.h"

#include "palladion/eval/expr_program.h"
#include "palladion/eval/resources.h"
#include "palladion/ir/snapshot.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

/// Sampled's rule (expr_ops.h), written out: component `c` of a table over [lo, hi]
/// at x inside it.
double rule(double lo, double hi, std::uint32_t dims, const std::vector<double>& v, std::uint32_t c, double x) {
  const std::uint32_t n = std::uint32_t(v.size() / dims);
  if (x <= lo) return v[c];
  if (x >= hi) return v[(n - 1) * dims + c];
  const double s = (x - lo) / (hi - lo) * double(n - 1);
  const std::uint32_t i = std::min(std::uint32_t(std::floor(s)), n - 2);
  const double f = s - double(i);
  const double a = v[i * dims + c], b = v[(i + 1) * dims + c];
  return std::min(std::max(a + f * (b - a), std::min(a, b)), std::max(a, b));
}

TEST(SampledInPackages, BetweenTheSamples) {
  const auto table = [](const std::vector<double>& v, S::SamplesBetween by) {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(S::CreateSampledFunctionDirect(fbb, 0, double(v.size() - 1), 1, &v, false, by));
    return std::make_shared<const SampledTable>(*sampled_table({fbb.GetBufferPointer(), fbb.GetSize()}));
  };
  const auto wave = table({0, 1, 0, -1}, S::SamplesBetween::Curve), steps = table({0, 1, 0, -1}, S::SamplesBetween::Nearest);
  Builder b;
  const E x = b.param(0);
  const std::uint32_t out[] = {b.sampled(wave, 0, x).id, b.sampled(steps, 1, x).id};
  std::string error;
  auto p = Program::compile(b.graph, out, 1, error);
  ASSERT_TRUE(p) << error;
  auto line = LineProgram::make(*p, 0, {}, 0, 3);
  ASSERT_TRUE(line);
  for (int k = 0; k <= 16; ++k) {
    const double f = k / 16., u = 1 + f;
    Dual got[2];
    p->evaluate(Point{.params = {&u, 1}}, got);
    EXPECT_EQ(got[0].v, 1 - 2 * f * f + f * f * f);
    EXPECT_EQ(got[0].d[0], -4 * f + 3 * f * f);
    EXPECT_EQ(got[1].v, f < 0.5 ? 1 : 0);
    EXPECT_EQ(got[1].d[0], 0);
    double values[2];
    line->points({&u, 1}, values);
    EXPECT_EQ(values[0], got[0].v);
    EXPECT_EQ(values[1], got[1].v);
    const float u32 = float(u);
    float knots[4];
    ASSERT_TRUE(line->knots_f32({&u32, 1}, knots));
    for (int j = 0; j < 2; ++j) {
      EXPECT_EQ(knots[j], got[j].v);
      EXPECT_EQ(knots[j + 2], got[j].d[0]);
    }
  }
  const auto& op = op_row(ExprOp::Sampled);
  const double lo = 1.125, hi = 1.375;
  Jet jets[2];
  line->jets({&lo, 1}, {&hi, 1}, jets);
  EXPECT_EQ(jets[0].twist, 0.);
  EXPECT_GT(jets[0].bend, 0.);
  EXPECT_EQ(jets[1].bend, 0.);
  const Interval crossing{1.49, 1.51};
  EXPECT_TRUE(op.interval(&crossing, {.table = steps.get()}).may_jump);
  std::mt19937 rng(42);
  std::uniform_real_distribution<double> any(-1, 1);
  std::vector<double> v(201);
  for (double& a : v) a = any(rng);
  const auto t = table(v, S::SamplesBetween::Curve);
  const OpContext n{.table = t.get()};
  for (int i = 0; i < 1000; ++i) {
    const double a = 100 + 101 * any(rng), width = i % 5 ? 1 + any(rng) : 200.;
    const IntervalDual box{{a, a + width}, {1, 1}};
    const Interval val = op.interval(&box.v, n), d = op.interval_derivative(&box, val, n);
    for (int j = 0; j <= 256; ++j) {
      const Dual u{std::lerp(a, a + width, j / 256.), {1}};
      const Dual z = op.derivative(&u, n);
      ASSERT_TRUE(z.v >= val.lo && z.v <= val.hi) << z.v << " in " << val.lo << " " << val.hi;
      ASSERT_TRUE(z.d[0] >= d.lo && z.d[0] <= d.hi) << z.d[0] << " in " << d.lo << " " << d.hi;
    }
  }
}

/// A table of `dims` components added to the package as a resource, and its node.
E sampled(Package& s, double lo, double hi, std::uint32_t dims, const std::vector<double>& v, E x,
          std::uint32_t component = 0) {
  std::vector<std::uint8_t> bytes = sampled_function(lo, hi, dims, v);
  const auto table = sampled_table(bytes);
  const std::uint32_t r = s.resource(std::move(bytes));
  return s.b.sampled(table ? std::make_shared<const SampledTable>(*table) : nullptr, r, x, component);
}

/// Two shapes, each translated along a table of time over the scene's second: one
/// table of two components, one of one; a path resource ahead of both, so the
/// build's sort by hash moves their indices.
struct Lookup {
  Package s;
  std::uint32_t pair_shape, single_shape;
  std::vector<double> pair{0, 1, 0.5, -1, 2, 0.25, 1.5, 3, -0.5, 2};  // 5 samples x 2
  std::vector<double> single{4, 3, 7, 1};                              // 4 samples

  explicit Lookup(double last = -0.5) {
    pair[8] = last;
    s.t().root = s.seq({s.frames(60, "all")});
    pair_shape = s.path(0, unit_square());
    single_shape = s.path(0, unit_square());
    const E t = s.b.time();
    const E zero = s.b.constant(0);
    const E px = sampled(s, 0, 1, 2, pair, t, 0), py = sampled(s, 0, 1, 2, pair, t, 1);
    s.base(pair_shape, P::Translation, expr({px.id, py.id, zero.id}));
    const E sx = sampled(s, 0.25, 0.75, 1, single, t);
    s.base(single_shape, P::Translation, expr({sx.id, zero.id, zero.id}));
  }
};

TEST(SampledInPackages, ValuesComeThroughTheBuildFromThePackageAlone) {
  Lookup l;
  auto b = build(l.s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (std::int64_t f : {0, 1, 7, 14, 15, 16, 29, 30, 44, 45, 46, 59}) {
    const double x = FrameGrid::seconds(e->grid().frame_start(f));
    const EvaluatedScene sc = e->evaluate(e->grid().frame_start(f));
    const auto& p = sc.nodes[l.pair_shape][P::Translation];
    const auto& q = sc.nodes[l.single_shape][P::Translation];
    EXPECT_EQ(std::bit_cast<std::uint64_t>(p[0]), std::bit_cast<std::uint64_t>(rule(0, 1, 2, l.pair, 0, x))) << f;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(p[1]), std::bit_cast<std::uint64_t>(rule(0, 1, 2, l.pair, 1, x))) << f;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(q[0]), std::bit_cast<std::uint64_t>(rule(0.25, 0.75, 1, l.single, 0, x)))
        << f;
  }
}

TEST(SampledInPackages, OneSampleMovesThePackageHashAndOnlyTheFramesItReaches) {
  Lookup l, m(-0.25);  // the pair table's last sample of component 0 differs
  auto bl = build(l.s), bm = build(m.s);
  ASSERT_TRUE(bl && bm);
  EXPECT_NE(bl->container->package_hash, bm->container->package_hash);
  auto el = evaluator(*bl), em = evaluator(*bm);
  ASSERT_TRUE(el && em);
  // The last sample is reached by the last segment, [0.75, 1): frames 45 .. 59, of
  // which frame 45 takes sample 3 alone (f = 0).
  for (std::int64_t f = 0; f < 60; ++f) {
    const ir::SectionHashes hl = ir::section_hashes(root(snapshot_of(*el, f)));
    const ir::SectionHashes hm = ir::section_hashes(root(snapshot_of(*em, f)));
    if (f <= 45) {
      EXPECT_EQ(hl, hm) << f;
    } else {
      EXPECT_NE(hl.overlay, hm.overlay) << f;
      EXPECT_EQ(hl.tier1, hm.tier1) << f;
      EXPECT_EQ(hl.view, hm.view) << f;
    }
  }
}

std::string refusal(const std::function<void(Package&)>& add) {
  Package s;
  s.t().root = s.seq({s.frames(10)});
  add(s);
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  return messages(d);
}

TEST(SampledInPackages, TheBuildRefusesATableItCannotEvaluate) {
  auto translate = [](Package& s, E x) {
    const E zero = s.b.constant(0);
    s.base(s.path(0, unit_square()), P::Translation, expr({x.id, zero.id, zero.id}));
  };
  const std::string short_table =
      refusal([&](Package& s) { translate(s, sampled(s, 0, 1, 1, {0.5}, s.b.time())); });
  EXPECT_NE(short_table.find("PACKAGE_INVALID"), std::string::npos) << short_table;
  EXPECT_NE(short_table.find("(Sampled)"), std::string::npos) << short_table;
  EXPECT_NE(short_table.find("fewer than 2 samples"), std::string::npos) << short_table;

  const auto between = [&](S::SamplesBetween by, bool corners) {
    flatbuffers::FlatBufferBuilder fbb;
    const std::vector<double> v{0, 1, 0};
    fbb.Finish(S::CreateSampledFunctionDirect(fbb, 0, 1, 1, &v, corners, by));
    return sampled_expression_problem({fbb.GetBufferPointer(), fbb.GetSize()});
  };
  for (const auto by : {S::SamplesBetween::Straight, S::SamplesBetween::Curve, S::SamplesBetween::Nearest}) EXPECT_EQ(between(by, false), "");
  EXPECT_EQ(between(S::SamplesBetween::Straight, true), "");
  EXPECT_NE(between(S::SamplesBetween::Curve, true).find("has corners"), std::string::npos);
  EXPECT_NE(between(S::SamplesBetween(3), false).find("unknown way"), std::string::npos);

  const std::string component =
      refusal([&](Package& s) { translate(s, sampled(s, 0, 1, 2, {0, 1, 2, 3}, s.b.time(), 2)); });
  EXPECT_NE(component.find("PACKAGE_INVALID"), std::string::npos) << component;
  EXPECT_NE(component.find("component 2"), std::string::npos) << component;

  const std::string wide = refusal([&](Package& s) { translate(s, sampled(s, -1e308, 1e308, 1, {0, 1}, s.b.time())); });
  EXPECT_NE(wide.find("finite width"), std::string::npos) << wide;
  const std::string steep =
      refusal([&](Package& s) { translate(s, sampled(s, 0, 1, 2, {0, -1e308, 1, 1e308}, s.b.time(), 1)); });
  EXPECT_NE(steep.find("difference overflows"), std::string::npos) << steep;

  const std::string kind = refusal([&](Package& s) {
    const std::uint32_t r = s.resource(unit_square());
    translate(s, s.b.sampled(nullptr, r, s.b.time()));
  });
  EXPECT_NE(kind.find("PACKAGE_INVALID"), std::string::npos) << kind;
  EXPECT_NE(kind.find("(Sampled)"), std::string::npos) << kind;
}

/// A surface whose z reads a table along v, `last` its last sample; `others`: how many other resources the package has.
struct Along {
  Package s;
  std::uint32_t surface = 0;
  explicit Along(double last, int others = 0) {
    s.camera();
    for (int k = 0; k < others; ++k) sampled(s, 0, 1, 1, {double(k), 2}, s.b.time());
    const E u = s.b.param(0), v = s.b.param(1);
    const E wave = sampled(s, -1, 1, 2, {5, 0, 5, 1, 5, last}, v * 2.0 - 1.0, 1);
    const auto sum = s.b.loop(3, {u}, [&](E k, std::span<const E> x) {
      return std::vector<E>{x[0] + sampled(s, 0, 2, 1, {0, 1, 0}, k)};
    });
    surface = s.surface(0, u, sum[0], wave);
  }
};

/// The kernel names a table by what it holds, so that a frame's key has it and no number of the package's.
TEST(SampledInPackages, ATableReadAlongASurfaceIsItsKernels) {
  Along a(0), b(-1), c(0, 3);
  std::vector<ir::Hash> kernels;
  for (Along* one : {&a, &b, &c}) {
    const auto built = build(one->s);
    ASSERT_TRUE(built);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const EvaluatedScene scene = e->evaluate(0);
    kernels.push_back(scene.nodes[one->surface].geometry.resource);
    EXPECT_TRUE(e->surface_inputs(one->surface, scene).empty());
    TablesByContent tables;
    const auto resource = [&](const ir::Hash& h) { return e->resource(h).value_or(std::span<const std::uint8_t>()); };
    const auto g = kernel_graph(resource(kernels.back()), resource, tables);
    ASSERT_TRUE(g);
    EXPECT_EQ(g->contents.size(), 2u);
    EXPECT_EQ(tables.size(), 2u);
    const auto snapshot = snapshot_of(*e, 0);
    const auto* k = root(snapshot).tier1()->draws()->Get(0)->geometry_as_KernelGeometry();
    const std::vector<std::uint32_t> outputs(k->outputs()->begin(), k->outputs()->end());
    std::string error;
    const auto program = Program::compile(*g, outputs, 2, error);
    ASSERT_TRUE(program) << error;
    const double uv[] = {0.25, 0.75};
    double xyz[3];
    program->evaluate(Point{0, uv, {}}, std::span<double>(xyz));
    EXPECT_EQ(xyz[1], 1.25);
    EXPECT_EQ(xyz[2], one == &b ? 0 : 0.5);
  }
  EXPECT_NE(kernels[0], kernels[1]);
  EXPECT_EQ(kernels[0], kernels[2]);
}

/// A surface whose z is made of tables read at the time and at a tracker's value, alone, in products, in a condition and in
/// a loop of their own; `scale` is a sample of one table.
struct Tables {
  Package s;
  std::uint32_t surface = 0;
  static constexpr double kRead = 0.375;

  explicit Tables(double scale = 2) {
    s.camera();
    S::NodeKindUnion tracker;
    tracker.Set(S::TrackerT{});
    auto r = std::make_unique<S::ReadT>();
    r->node = s.add(std::move(tracker), 0, "Tracker");
    r->channel = S::ReadChannel::Property;
    r->property = P::Value;
    s.base(r->node, P::Value, constant({kRead, 0}));
    s.pkg->composition->reads.push_back(std::move(r));
    const E u = s.b.param(0), v = s.b.param(1), t = s.b.time();
    const E wide = sampled(s, 0, 1, 2, {1, 0, scale, 5, 3, 1}, t, 0), high = sampled(s, 0, 1, 1, {0, 4, 1}, s.b.read(0));
    const auto own = s.b.loop(3, {s.b.constant(0)}, [&](E k, std::span<const E> x) {
      return std::vector<E>{x[0] + sampled(s, 0, 2, 1, {1, 10, 100}, k)};
    });
    const E sign = s.b.op(ExprOp::Select, s.b.op(ExprOp::Lt, wide, s.b.constant(1.5)), u, v);
    surface = s.surface(0, u * (wide * high + t), v + own[0], sign * wide);
  }
};

TEST(SampledInPackages, ASurfaceIsGivenWhatItReadsAtOnePlaceOfATable) {
  Tables tables, moved(7);
  const auto b = build(tables.s), c = build(moved.s);
  ASSERT_TRUE(b && c);
  const auto e = evaluator(*b), f = evaluator(*c);
  ASSERT_TRUE(e && f);
  const std::uint32_t surface = tables.surface;
  for (const std::int64_t frame : {0, 7, 40}) {
    const std::int64_t at = e->grid().frame_start(frame);
    const double x = FrameGrid::seconds(at);
    const EvaluatedScene scene = e->evaluate(at);
    const double wide = rule(0, 1, 2, {1, 0, 2, 5, 3, 1}, 0, x), high = rule(0, 1, 1, {0, 4, 1}, 0, Tables::kRead);

    // The kernel is an ordinary one, and with its inputs gives the formula's points.
    const auto bytes = e->resource(scene.nodes[surface].geometry.resource);
    ASSERT_TRUE(bytes);
    const Graph g = from_schema(flatbuffers::GetRoot<S::ExprGraph>(bytes->data()));
    EXPECT_TRUE(std::ranges::none_of(g.nodes, [](const ExprNode& n) { return n.op == ExprOp::Sampled; }));
    const std::vector<double> inputs = e->surface_inputs(surface, scene);
    EXPECT_EQ(inputs.size(), std::size_t(std::ranges::count_if(
                                 g.nodes, [](const ExprNode& n) { return n.op == ExprOp::Read || n.op == ExprOp::Time; })));
    const auto snapshot = snapshot_of(*e, frame);
    const auto* draws = root(snapshot).tier1()->draws();
    const auto* k = draws->Get(0)->geometry_as_KernelGeometry();
    ASSERT_TRUE(k);
    ASSERT_EQ(k->params()->size() % inputs.size(), 0u);
    for (std::size_t i = 0; i < inputs.size(); ++i) EXPECT_EQ(k->params()->Get(std::uint32_t(i)), float(inputs[i])) << i;
    std::string error;
    const std::vector<std::uint32_t> outputs(k->outputs()->begin(), k->outputs()->end());
    const auto program = Program::compile(g, outputs, 2, error);
    ASSERT_TRUE(program) << error;
    // A Read's index is its place among the leaves.
    const double uv[] = {0.25, 0.75};
    double xyz[3];
    program->evaluate(Point{x, uv, inputs}, std::span<double>(xyz));
    EXPECT_DOUBLE_EQ(xyz[0], 0.25 * (wide * high + x));
    EXPECT_DOUBLE_EQ(xyz[1], 0.75 + 111);
    EXPECT_DOUBLE_EQ(xyz[2], (wide < 1.5 ? 0.25 : 0.75) * wide);

    // Another table is another input of the same kernel.
    const EvaluatedScene other = f->evaluate(at);
    EXPECT_EQ(other.nodes[surface].geometry.resource, scene.nodes[surface].geometry.resource);
    EXPECT_EQ(f->surface_inputs(surface, other) == inputs, frame == 0);
  }
}

}  // namespace
}  // namespace palladion::eval::test
