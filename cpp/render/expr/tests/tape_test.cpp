// The tape compiler against S5's registered tolerance, on the CPU: the interpreter's
// rules run in f32 by the CPU model (tape.h) at S5's sample points. The GPU test runs
// the same tapes on the interpreter kernel.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstdio>
#include <functional>
#include <utility>

#include "check.h"
#include "palladion/eval/testing/reference_exprs.h"
#include "palladion/render/expr/columns.h"
#include "palladion/render/expr/tape.h"

namespace pe = palladion::eval;
using namespace palladion::render::expr;
using palladion::render::expr::testing::GpuSample;

namespace {

/// The kernel's normal, in f32 as the GPU computes it (abi.h).
GpuSample model_sample(const TapeResult& r, bool surface) {
  GpuSample s;
  s.p = r.p, s.du = r.du, s.dv = r.dv;
  float d[3];
  if (surface) {
    d[0] = r.du[1] * r.dv[2] - r.du[2] * r.dv[1];
    d[1] = r.du[2] * r.dv[0] - r.du[0] * r.dv[2];
    d[2] = r.du[0] * r.dv[1] - r.du[1] * r.dv[0];
  } else {
    d[0] = r.du[0], d[1] = r.du[1], d[2] = r.du[2];
  }
  const float m = std::fmax(std::fabs(d[0]), std::fmax(std::fabs(d[1]), std::fabs(d[2])));
  const bool ok = std::isfinite(d[0]) && std::isfinite(d[1]) && std::isfinite(d[2]) && m > 0;
  float n[3];
  for (int k = 0; k < 3; ++k) n[k] = d[k] / (ok ? m : 1.0f);
  const float len = std::sqrt(n[0] * n[0] + (n[1] * n[1] + n[2] * n[2]));
  for (int k = 0; k < 3; ++k) s.n[k] = ok ? n[k] / len : std::nanf("");
  return s;
}

struct TapeRun {
  Tape tape;
  std::vector<GpuSample> out;
};

TapeRun run(const pe::testing::ReferenceExpr& e, const std::vector<std::array<double, 2>>& pts) {
  std::string err;
  auto l = lower(e.graph, e.outputs, e.params, err);
  EXPECT_TRUE(l) << e.id << ": " << err;
  auto t = compile_tape(*l, err);
  EXPECT_TRUE(t) << e.id << ": " << err;
  put_samples(t->words, t->headers(), *l);
  TapeRun r{*t, {}};
  const std::vector<float> leaves(l->leaf_count, static_cast<float>(e.time));  // Time is the only leaf here
  for (const auto& p : pts) {
    const TapeResult tr = run_tape(t->words, static_cast<float>(p[0]), static_cast<float>(p[1]), leaves);
    r.out.push_back(model_sample(tr, e.kind == pe::testing::Kind::Surface));
  }
  return r;
}

}  // namespace

TEST(Tape, ReferenceExpressionsWithinS5Tolerance) {
  for (const auto& e : pe::testing::reference_expressions()) {
    const auto pts = pe::testing::sample_points(e);
    const TapeRun r = run(e, pts);
    const auto c = palladion::render::expr::testing::check(e, pts, r.out);
    EXPECT_TRUE(c.ok()) << e.id << " " << e.name << ": " << c.json();
    EXPECT_GT(c.pos_checked, 0) << e.id;
    std::printf("%s tape %u instr %u regs %s\n", e.id.c_str(), r.tape.instructions, r.tape.registers, c.json().c_str());
  }
}

TEST(Tape, ManyPlacesAtOnceAreTheSameToTheBit) {
  for (const auto& e : pe::testing::reference_expressions()) {
    const auto pts = pe::testing::sample_points(e);
    std::string err;
    const auto l = lower(e.graph, e.outputs, e.params, err);
    ASSERT_TRUE(l) << err;
    auto t = compile_tape(*l, err);
    ASSERT_TRUE(t) << err;
    put_samples(t->words, t->headers(), *l);
    const std::vector<float> leaves(l->leaf_count, static_cast<float>(e.time));
    TapePlaces u, v;
    for (std::size_t i = 0; i < kTapePlaces; ++i) u[i] = float(pts[i % pts.size()][0]), v[i] = float(pts[i % pts.size()][1]);
    const auto all = run_tape_over(t->words, u, v, leaves);
    for (std::size_t i = 0; i < kTapePlaces; ++i) {
      const auto p = run_tape(t->words, u[i], v[i], leaves).p;
      for (std::size_t a = 0; a < 3; ++a)
        EXPECT_TRUE(std::bit_cast<std::uint32_t>(all[a][i]) == std::bit_cast<std::uint32_t>(p[a]) || (std::isnan(all[a][i]) && std::isnan(p[a]))) << e.id << " " << i << " " << a << ": " << all[a][i] << " " << p[a];
    }
  }
}

// S5's mutation check: the tolerance is not vacuous. A position three tolerances off
// is rejected on (nearly) every compared sample of every expression.
TEST(Tape, ToleranceRejectsAnOffsetPosition) {
  for (const auto& e : pe::testing::reference_expressions()) {
    const auto pts = pe::testing::grid_points(e);
    TapeRun r = run(e, pts);
    for (GpuSample& s : r.out)
      for (int k = 0; k < 3; ++k) {
        const double w = e.kind == pe::testing::Kind::Plot ? e.hi[k] - e.lo[k] : e.extent;
        s.p[k] += static_cast<float>(3 * palladion::render::expr::testing::kPosTol * w);
      }
    const auto c = palladion::render::expr::testing::check(e, pts, r.out);
    EXPECT_GE(c.fail, (c.pos_checked - c.widened_pos) * 9 / 10) << e.id << ": " << c.json();
    EXPECT_GT(c.fail, 0) << e.id;
  }
}

/// Mod in the interpreter's f32 rules (the quotient's floor, then the table's sign step)
/// against S5's tolerance, across many multiples of a constant, a negative and a varying
/// divisor.
TEST(Tape, ModWithinS5Tolerance) {
  using E = pe::E;
  const std::pair<const char*, std::function<E(pe::Builder&, E)>> cases[] = {
      {"3x mod 0.7", [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Mod, 3.0 * x, b.constant(0.7)) + 0.2 * x; }},
      {"(2x + 0.1) mod -0.45", [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Mod, 2.0 * x + 0.1, b.constant(-0.45)); }},
      {"(x + 2) mod (0.6 + 0.3 sin 2x)",
       [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Mod, x + 2.0, 0.6 + 0.3 * pe::sin(2.0 * x)); }},
  };
  for (const auto& [what, f] : cases) {
    pe::testing::ReferenceExpr e;
    e.id = e.name = what;
    e.kind = pe::testing::Kind::Plot;
    e.u0 = -2, e.u1 = 2;
    pe::Builder b;
    const auto x = b.param(0);
    e.outputs = {x.id, f(b, x).id, b.constant(0).id};
    e.graph = std::move(b.graph);
    e.lo = {-2, -1, -1};
    e.hi = {2, 1, 1};
    const auto pts = pe::testing::grid_points(e);
    const TapeRun r = run(e, pts);
    const auto c = palladion::render::expr::testing::check(e, pts, r.out);
    EXPECT_TRUE(c.ok()) << what << ": " << c.json();
    EXPECT_GT(c.pos_checked, 0) << what;
  }
}

/// Chance has the operation table's own bits, for whole numbers of any sign that f32 has.
TEST(Tape, RandomIsTheTablesToTheBit) {
  pe::Builder b;
  const pe::E n[3] = {b.param(0), b.param(1), -b.param(1)};
  const std::uint32_t outputs[3] = {b.random(0xFFFF0001u, {n, 1}).id, b.random(12345u, {n, 2}).id, b.random(7u, n).id};
  std::string error;
  const auto l = lower(b.graph, outputs, 2, error);
  ASSERT_TRUE(l) << error;
  const auto tape = compile_tape(*l, error);
  ASSERT_TRUE(tape) << error;
  const auto program = pe::Program::compile(b.graph, outputs, 2, error);
  ASSERT_TRUE(program) << error;
  std::vector<double> asked{0., 1., -1., 77., -4096., 16777216., 3e9, -5e9, 1e15, 2.4, -2.5, .49999997};
  for (const double x : {0x1p22, 0x1p23, 0x1p24})  // where a half is no longer between two of them
    for (int k = -3; k <= 3; ++k) asked.insert(asked.end(), {x + k, -x - k, x + k + .5});
  for (const double x : asked) {
    const double at[2] = {double(float(x)), double(float(x / 2))};
    double want[3];
    program->evaluate(pe::Point{0, at}, want);
    const TapeResult got = run_tape(tape->words, float(at[0]), float(at[1]), {});
    for (int k = 0; k < 3; ++k) EXPECT_EQ(double(got.p[std::size_t(k)]), want[k]) << x << " " << k;
  }
  const auto first = [&](float x) { return run_tape(tape->words, x, 0, {}).p[0]; };
  EXPECT_NE(first(8388609), first(8388610));
  // And at many places at once.
  for (std::size_t from = 0; from < asked.size(); from += kTapePlaces) {
    const auto x = [&](std::size_t i) { return float(asked[std::min(from + i, asked.size() - 1)]); };
    TapePlaces u, v;
    for (std::size_t i = 0; i < kTapePlaces; ++i) u[i] = x(i), v[i] = x(i) / 2;
    const auto all = run_tape_over(tape->words, u, v, {});
    for (std::size_t i = 0; i < kTapePlaces; ++i) {
      const TapeResult got = run_tape(tape->words, u[i], v[i], {});
      for (std::size_t k = 0; k < 3; ++k) EXPECT_EQ(all[k][i], got.p[k]) << x(i) << " " << k;
    }
  }
}

/// A plot of `f` of the parameter over [u0, u1].
pe::testing::ReferenceExpr plot(const char* id, double u0, double u1, const std::function<pe::E(pe::Builder&, pe::E)>& f) {
  pe::testing::ReferenceExpr e;
  e.id = e.name = id;
  e.kind = pe::testing::Kind::Plot;
  e.u0 = u0, e.u1 = u1;
  pe::Builder b;
  const auto x = b.param(0);
  e.outputs = {x.id, f(b, x).id, b.constant(0).id};
  e.graph = std::move(b.graph);
  e.lo = {u0, -1.5, -1};
  e.hi = {u1, 1.5, 1};
  return e;
}
std::shared_ptr<const pe::SampledTable> samples(std::uint32_t count, double lo, double hi, const std::function<double(double)>& f) {
  auto t = std::make_shared<pe::SampledTable>();
  t->domain_min = lo, t->domain_max = hi;
  for (std::uint32_t k = 0; k < count; ++k) t->values.push_back(f(lo + (hi - lo) * k / (count - 1)));
  return t;
}

/// A table read along the parameter: within it, past both of its ends, far from zero, through another expression, and of
/// so few samples that its segments are seen.
TEST(Tape, TablesWithinS5Tolerance) {
  const auto wave = [](double x) { return std::sin(x); };
  const auto fine = samples(4001, -2, 2, wave), narrow = samples(1501, -1, 0.5, wave), far = samples(2001, 1000, 1002, wave);
  const auto coarse = samples(7, -2, 2, wave);
  const pe::testing::ReferenceExpr cases[] = {
      plot("fine", -2, 2, [&](pe::Builder& b, pe::E x) { return b.sampled(fine, 0, x); }),
      plot("past its ends", -2, 2, [&](pe::Builder& b, pe::E x) { return b.sampled(narrow, 0, x); }),
      plot("far from zero", 1000, 1002, [&](pe::Builder& b, pe::E x) { return b.sampled(far, 0, x); }),
      plot("of a sine", -2, 2, [&](pe::Builder& b, pe::E x) { return b.sampled(fine, 0, pe::sin(2.0 * x)) * x; }),
      plot("coarse", -2, 2, [&](pe::Builder& b, pe::E x) { return b.sampled(coarse, 0, x); }),
  };
  for (const auto& e : cases) {
    const auto pts = pe::testing::grid_points(e);
    const TapeRun r = run(e, pts);
    const auto c = palladion::render::expr::testing::check(e, pts, r.out);
    EXPECT_TRUE(c.ok()) << e.id << ": " << c.json();
    EXPECT_GT(c.pos_checked, 0) << e.id;
    EXPECT_EQ(c.unbounded, 0) << e.id;
    EXPECT_EQ(c.widened_pos, 0) << e.id << ": " << c.json();
    if (e.id == "past its ends") EXPECT_EQ(c.excl_degenerate_dir, 0) << c.json();
    std::printf("%s %s\n", e.id.c_str(), c.json().c_str());
  }
}

TEST(Tape, BetweenTheSamples) {
  const auto check = [](palladion::schema::SamplesBetween by, float v, float slope) {
    auto t = std::make_shared<pe::SampledTable>();
    t->values = {0, 1, 0}, t->domain_max = 2, t->between = by;
    pe::Builder b;
    const auto y = b.sampled(t, 0, b.param(0));
    std::string err;
    const auto l = lower(b.graph, std::vector<std::uint32_t>{y.id, y.id, y.id}, 1, err);
    ASSERT_TRUE(l) << err;
    auto tape = compile_tape(*l, err);
    ASSERT_TRUE(tape) << err;
    put_samples(tape->words, tape->headers(), *l);
    const TapeResult r = run_tape(tape->words, .5f, 0, {});
    EXPECT_EQ(r.p[0], v);
    EXPECT_EQ(r.du[0], slope);
  };
  check(palladion::schema::SamplesBetween::Curve, .625f, 1.25f);
  check(palladion::schema::SamplesBetween::Nearest, 1, 0);
}

/// What a table's column gives in f32: the samples themselves at the ends and past them, nothing where the argument is no
/// number, and a slope that goes from segment to segment without a step, the end's own at both ends and none past them.
TEST(Tape, ATablesColumn) {
  const auto smooth = samples(5, 0, 4, [](double x) { return x * x; });  // 0 1 4 9 16
  auto folded = std::make_shared<pe::SampledTable>(*smooth);
  folded->corners = true;
  const auto at = [&](double u, bool corners = false) {
    pe::Builder b;
    const auto y = b.sampled(corners ? folded : smooth, 0, b.param(0));
    std::string err;
    const auto l = lower(b.graph, std::vector<std::uint32_t>{y.id, y.id, y.id}, 1, err);
    auto tape = compile_tape(*l, err);
    EXPECT_TRUE(tape) << err;
    put_samples(tape->words, tape->headers(), *l);
    const TapeResult r = run_tape(tape->words, float(u), 0, {});
    return std::pair(r.p[0], r.du[0]);
  };
  using R = std::pair<float, float>;
  EXPECT_EQ(at(0), R(0, 1));
  EXPECT_EQ(at(0.5), R(0.5f, 1.5f));  // between its segment's own slope, 1, and the 2 at the next sample
  EXPECT_EQ(at(1), R(1, 2));
  EXPECT_EQ(at(2.5), R(6.5f, 5));
  EXPECT_EQ(at(4), R(16, 7));
  EXPECT_EQ(at(std::nextafter(4.0f, 5.0f)), R(16, 7));
  EXPECT_EQ(at(4.5), R(16, 0));
  // With corners a segment has one slope, and a sample the slope of the segment after it.
  for (double u : {0.0, 0.5}) EXPECT_EQ(at(u, true), R(float(u), 1));
  EXPECT_EQ(at(1, true), R(1, 3));
  EXPECT_EQ(at(2.75, true), R(7.75f, 5));
  EXPECT_EQ(at(4, true), R(16, 7));
  EXPECT_EQ(at(-1), R(0, 0));
  EXPECT_EQ(at(1e30), R(16, 0));
  for (double u : {double(NAN), double(INFINITY), -double(INFINITY)}) EXPECT_TRUE(std::isnan(at(u).first)) << u;
}

TEST(Tape, LoopsAreInstructionsNotUnrolled) {
  const auto t10 = run(pe::testing::epicycles(10), {}).tape;
  const auto t200 = run(pe::testing::epicycles(200), {}).tape;
  EXPECT_EQ(t10.instructions, t200.instructions);
  EXPECT_LE(t200.registers, 16u);
  bool begin = false, end = false;
  for (std::uint32_t k = 1; k <= t200.instructions; ++k) {
    const auto op = static_cast<TapeOp>(t200.words[4 * k] & 255u);
    begin |= op == TapeOp::LoopBegin;
    end |= op == TapeOp::LoopEnd;
  }
  EXPECT_TRUE(begin && end);
  // The unrolled form of the same curve is a tape S5's way, proportional to the terms.
  std::string err;
  const auto u = pe::testing::epicycles(200, false);
  const auto lu = lower(u.graph, u.outputs, u.params, err);
  ASSERT_TRUE(lu) << err;
  const auto tu = compile_tape(*lu, err);
  ASSERT_TRUE(tu) << err;
  EXPECT_GT(tu->instructions, 20 * t200.instructions);
}

TEST(Tape, EpicycleOf200TermsMatches) {
  const auto e = pe::testing::epicycles(200);
  const auto pts = pe::testing::sample_points(e);
  const TapeRun r = run(e, pts);
  const auto c = palladion::render::expr::testing::check(e, pts, r.out);
  EXPECT_TRUE(c.ok()) << c.json();
  // The loop and its unrolled form agree on the CPU model too.
  const auto u = pe::testing::epicycles(200, false);
  const TapeRun ru = run(u, pts);
  EXPECT_TRUE(palladion::render::expr::testing::check(u, pts, ru.out).ok());
}

TEST(Tape, NestedLoopsAndSwappedStates) {
  // sum_{i<3} sum_{j<4} (i + 1) * j * u, with an inner loop carrying i as a state, and a
  // loop whose states swap each iteration.
  pe::Builder b;
  const auto u = b.param(0);
  const auto outer = b.loop(3, {b.constant(0)}, [&](pe::E i, std::span<const pe::E> s) {
    const auto inner = b.loop(4, {b.constant(0), i}, [&](pe::E j, std::span<const pe::E> t) {
      return std::vector<pe::E>{t[0] + (t[1] + 1.0) * j * u, t[1]};
    });
    return std::vector<pe::E>{s[0] + inner[0]};
  });
  const auto swap = b.loop(5, {u, b.constant(2)}, [&](pe::E, std::span<const pe::E> s) {
    return std::vector<pe::E>{s[1], s[0]};
  });
  std::string err;
  const auto l = lower(b.graph, std::vector<std::uint32_t>{outer[0].id, swap[0].id, swap[1].id}, 1, err);
  ASSERT_TRUE(l) << err;
  const auto t = compile_tape(*l, err);
  ASSERT_TRUE(t) << err;
  const TapeResult r = run_tape(t->words, 0.5f, 0.0f, {});
  EXPECT_FLOAT_EQ(r.p[0], (1 + 2 + 3) * (0 + 1 + 2 + 3) * 0.5f);
  EXPECT_FLOAT_EQ(r.du[0], 36.0f);
  EXPECT_FLOAT_EQ(r.p[1], 2.0f);  // odd number of swaps
  EXPECT_FLOAT_EQ(r.p[2], 0.5f);
  EXPECT_FLOAT_EQ(r.du[2], 1.0f);
  EXPECT_FLOAT_EQ(r.du[1], 0.0f);
}

TEST(Tape, ZeroTripLoopKeepsItsInitialValues) {
  pe::Builder b;
  const auto u = b.param(0);
  const auto r = b.loop(0, {u * 3.0}, [&](pe::E k, std::span<const pe::E> s) { return std::vector<pe::E>{s[0] + k}; });
  std::string err;
  const auto l = lower(b.graph, std::vector<std::uint32_t>{r[0].id, u.id, u.id}, 1, err);
  ASSERT_TRUE(l) << err;
  const auto t = compile_tape(*l, err);
  ASSERT_TRUE(t) << err;
  const TapeResult x = run_tape(t->words, 2.0f, 0.0f, {});
  EXPECT_FLOAT_EQ(x.p[0], 6.0f);
  EXPECT_FLOAT_EQ(x.du[0], 3.0f);
}

// The interpreter does not zero its registers: every tape reads only what it wrote
// before on every path, which compile_tape checks and this checks the checker on.
TEST(Tape, EveryReadFollowsAWrite) {
  // Header, then {op | dst << 8, a, b, c}.
  auto tape = [](std::vector<std::array<std::uint32_t, 4>> code) {
    std::vector<std::uint32_t> w = {static_cast<std::uint32_t>(code.size()), 4, kTapeMagic, 0};
    for (const auto& i : code) w.insert(w.end(), i.begin(), i.end());
    return w;
  };
  constexpr std::uint32_t kConst = 0, kParam = 2, kAdd = 3, kBegin = 36, kMov = 60, kEnd = 61, kOut = 62;
  EXPECT_EQ(tape_undefined_read(tape({{kParam | 0 << 8, 0, 0, 0}, {kAdd | 1 << 8, 0, 0, 0}, {kOut, 1, 0, 0}})), "");
  EXPECT_NE(tape_undefined_read(tape({{kParam | 0 << 8, 0, 0, 0}, {kAdd | 1 << 8, 0, 2, 0}})), "");
  // Written only inside a loop's body, read after it: undefined when the body runs no times.
  EXPECT_NE(tape_undefined_read(tape({{kBegin, 3, 0, 4}, {kConst | 1 << 8, 0, 0, 0}, {kEnd, 0, 2, 3}, {kOut, 1, 0, 0}})),
            "");
  EXPECT_EQ(tape_undefined_read(tape({{kConst | 1 << 8, 0, 0, 0}, {kBegin, 3, 0, 5}, {kConst | 2 << 8, 0, 0, 0},
                                      {kMov | 1 << 8, 2, 0, 0}, {kEnd, 0, 3, 3}, {kOut, 1, 0, 0}})),
            "");
  // ExprOp::Read's number is no tape opcode: a tape carrying it is refused, not run.
  constexpr std::uint32_t kReadOp = static_cast<std::uint32_t>(pe::ExprOp::Read);
  EXPECT_NE(tape_undefined_read(tape({{kReadOp | 0 << 8, 0, 0, 0}, {kOut, 0, 0, 0}})).find("unknown op"), std::string::npos);
  std::string err;
  for (const auto& e : pe::testing::reference_expressions()) {
    const auto l = lower(e.graph, e.outputs, e.params, err);
    ASSERT_TRUE(l) << err;
    const auto t = compile_tape(*l, err);
    ASSERT_TRUE(t) << e.id << ": " << err;
    EXPECT_EQ(tape_undefined_read(t->words), "") << e.id;
  }
}
