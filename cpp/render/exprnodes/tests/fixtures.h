// D19's corpus beside expr_surface's frames, as engine.expr_surface surfaces: S5's
// reference expressions, the 200-term epicycle loop, one case per operation, the streams' surfaces (sphere, ripple,
// hemisphere, an infinite derivative), the seam's fixtures (closed, reversed, polar, runtime-driven, near-closed, small,
// large and long grids), two shutter steps of distinct leaves, reversed domains, and one graph read in two output orders.
#pragma once
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_ops.h"
#include "palladion/eval/testing/reference_exprs.h"
#include "palladion/render/expr/lowering.h"
#include "world.h"

namespace palladion::render::exprnodes::test {

namespace pe = palladion::eval;

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kTau = 2 * kPi;

/// The lowering's leaf count of a case (two parameters).
inline std::uint32_t leaf_count_of(const SurfaceCase& c) {
  std::string e;
  auto l = expr::lower(c.graph, c.outputs, 2, e);
  return l ? l->leaf_count : 0;
}

/// Every leaf of step s holds `times[s]` (each leaf the case's time).
inline std::vector<float> leaves_at(std::uint32_t leaf_count, const std::vector<float>& times) {
  std::vector<float> out;
  if (leaf_count == 0) return out;
  for (float t : times) out.insert(out.end(), leaf_count, t);
  return out;
}

/// A case's steps: its leaves per step (one when leaf_count is 0).
inline std::uint32_t steps_of(const SurfaceCase& c) {
  const std::uint32_t lc = leaf_count_of(c);
  return lc ? std::uint32_t(c.leaves.size() / lc) : 1;
}

inline SurfaceCase make_case(std::string name, pe::Builder&& b, std::array<std::uint32_t, 3> out, std::uint32_t u,
                             std::uint32_t v, std::array<float, 4> domain, const std::vector<float>& times) {
  SurfaceCase c;
  c.name = std::move(name);
  c.graph = std::move(b.graph);
  c.outputs = {out[0], out[1], out[2]};
  c.u = u;
  c.v = v;
  c.domain = domain;
  c.leaves = leaves_at(leaf_count_of(c), times);
  return c;
}

/// Samples of (sin 3x, cos 5x) over [-1, 1].
inline std::shared_ptr<const pe::SampledTable> wave_table(std::uint32_t count, schema::SamplesBetween between = schema::SamplesBetween::Curve) {
  auto t = std::make_shared<pe::SampledTable>();
  t->domain_min = -1, t->domain_max = 1, t->dims = 2, t->between = between;
  for (std::uint32_t k = 0; k < count; ++k) {
    const double x = -1 + 2.0 * k / (count - 1);
    t->values.insert(t->values.end(), {std::sin(3 * x), std::cos(5 * x)});
  }
  return t;
}

/// One operation, as a height over x from u0 to u1.
struct Op {
  std::string id;
  double u0, u1;
  std::function<pe::Builder::E(pe::Builder&, pe::Builder::E)> f;
};
inline std::vector<Op> operations() {
  using E = pe::Builder::E;
  auto un = [](pe::ExprOp op, double u0, double u1) {
    return Op{std::string(pe::op_row(op).name), u0, u1, [op](pe::Builder& b, E x) { return b.op(op, x); }};
  };
  return {
      {"Add", -2, 2, [](pe::Builder&, E x) { return x + pe::sin(x); }},
      {"Sub", -2, 2, [](pe::Builder&, E x) { return x - pe::cos(x); }},
      {"Mul", -2, 2, [](pe::Builder&, E x) { return x * pe::sin(3.0 * x); }},
      {"Div", 0.2, 3, [](pe::Builder&, E x) { return pe::sin(x) / x; }},
      {"Neg", -2, 2, [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Neg, x * x); }},
      {"Pow", 0.1, 3, [](pe::Builder&, E x) { return pe::pow(x, 2.5 - x); }},
      {"Pow-negative-base-odd", 0, 3, [](pe::Builder& b, E x) { return pe::pow(x - 1.5, b.constant(3)); }},
      {"Pow-negative-base-even", 0, 3, [](pe::Builder& b, E x) { return pe::pow(x - 1.5, b.constant(2)); }},
      un(pe::ExprOp::Sin, -6, 6),
      un(pe::ExprOp::Cos, -6, 6),
      un(pe::ExprOp::Tan, -1.4, 1.4),
      un(pe::ExprOp::Asin, -0.98, 0.98),
      un(pe::ExprOp::Acos, -0.98, 0.98),
      un(pe::ExprOp::Atan, -4, 4),
      {"Atan2", -1, 1, [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Atan2, pe::sin(3.0 * x), pe::cos(3.0 * x) + 0.5); }},
      un(pe::ExprOp::Sinh, -3, 3),
      un(pe::ExprOp::Cosh, -3, 3),
      un(pe::ExprOp::Tanh, -3, 3),
      un(pe::ExprOp::Exp, -3, 3),
      un(pe::ExprOp::Log, 0.05, 4),
      un(pe::ExprOp::Sqrt, 0.05, 4),
      {"Abs", -1, 1, [](pe::Builder&, E x) { return pe::abs(x - 0.2) + 0.5 * x; }},
      {"Floor", -1, 1, [](pe::Builder&, E x) { return pe::floor(3.0 * x) + x; }},
      {"Ceil", -1, 1, [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Ceil, 3.0 * x) + x; }},
      {"Mod", -2, 2, [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Mod, 3.0 * x, b.constant(0.7)) + 0.2 * x; }},
      {"Mod-negative-divisor", -2, 2,
       [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Mod, 2.0 * x + 0.1, b.constant(-0.45)); }},
      {"Mod-varying-divisor", -1, 1,
       [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Mod, x + 2.0, 0.6 + 0.3 * pe::sin(2.0 * x)); }},
      {"Min", -1, 1, [](pe::Builder&, E x) { return pe::min(x, 0.3 - x * x); }},
      {"Max", -2, 2, [](pe::Builder&, E x) { return pe::max(pe::sin(3.0 * x), pe::cos(2.0 * x)); }},
      {"Lt", -1, 1, [](pe::Builder&, E x) { return pe::select(pe::lt(x, x * x - 0.2), pe::sin(x), pe::cos(x)); }},
      {"Le", -1, 1, [](pe::Builder& b, E x) { return pe::select(b.op(pe::ExprOp::Le, x, b.constant(0.25)), x * x, -x); }},
      {"Eq", -1, 1, [](pe::Builder& b, E x) { return pe::select(pe::eq(pe::floor(4.0 * x), b.constant(1)), x, -x); }},
      {"Not", -1, 1, [](pe::Builder& b, E x) { return pe::select(b.op(pe::ExprOp::Not, pe::lt(x, b.constant(0.3))), x, x * x); }},
      {"And", -1, 1,
       [](pe::Builder& b, E x) {
         return pe::select(b.op(pe::ExprOp::And, pe::lt(x, b.constant(0.5)), pe::lt(b.constant(-0.5), x)), x * x, x);
       }},
      {"Or", -1, 1,
       [](pe::Builder& b, E x) {
         return pe::select(b.op(pe::ExprOp::Or, pe::lt(x, b.constant(-0.5)), pe::lt(b.constant(0.5), x)), x * x, x);
       }},
      {"Select", -1, 1, [](pe::Builder& b, E x) { return pe::select(pe::lt(x, b.constant(0)), pe::exp(x), 1.0 + x); }},
      {"Read", -1, 1, [](pe::Builder& b, E x) { return x * b.read(0) + pe::sin(b.read(1) * x); }},
      {"Sampled", -1.25, 1.25,
       [](pe::Builder& b, E x) {
         return b.sampled(wave_table(17), 0, x, 1) + 0.5 * b.sampled(wave_table(17), 0, x, 0) + b.sampled(wave_table(400), 1, x * x) +
                b.sampled(wave_table(9, schema::SamplesBetween::Straight), 2, x);
       }},
      // Its segments' slopes are near one another, so that the normal is known: a kernel mixes them (lowering.cpp).
      {"Sampled-fine", -0.9, 0.9,
       [](pe::Builder& b, E x) {
         return b.sampled(wave_table(4001), 0, x, 1) + 0.5 * b.sampled(wave_table(4001), 1, x * x, 0) +
                b.sampled(wave_table(4001, schema::SamplesBetween::Straight), 2, x);
       }},
      {"Loop", -1, 1,
       [](pe::Builder& b, E x) {
         return b.loop(6, {b.constant(0), x}, [&](E k, std::span<const E> s) {
           return std::vector<E>{s[0] + s[1] * (k + 1.0), s[1] * x};
         })[0];
       }},
  };
}

inline std::vector<SurfaceCase> op_surfaces() {
  std::vector<SurfaceCase> out;
  for (const Op& o : operations()) {
    pe::Builder b;
    const auto x = b.param(0), y = b.param(1);
    const auto z = o.f(b, x) + 0.25 * y;
    out.push_back(make_case("op " + o.id, std::move(b), {x.id, y.id, z.id}, 64, 4,
                            {float(o.u0), float(o.u1), 0, 1}, {1.37f}));
  }
  return out;
}

using SeamFn = std::function<std::array<pe::Builder::E, 3>(pe::Builder::E u, pe::Builder::E v, pe::Builder::E t,
                                                           pe::Builder::E read)>;
inline SurfaceCase seam_case(const std::string& name, std::uint32_t u, std::uint32_t v, std::array<float, 4> domain,
                             std::vector<float> leaves, const SeamFn& fn, bool reads = false) {
  pe::Builder b;
  const auto pu = b.param(0), pv = b.param(1), t = b.time();
  const auto o = fn(pu, pv, t, reads ? b.read(0) : t);
  SurfaceCase c;
  c.name = "seam " + name;
  c.graph = std::move(b.graph);
  c.outputs = {o[0].id, o[1].id, o[2].id};
  c.u = u, c.v = v, c.domain = domain;
  const std::uint32_t lc = leaf_count_of(c);
  c.leaves = reads ? std::move(leaves) : leaves_at(lc, leaves);
  return c;
}

inline std::array<pe::Builder::E, 3> torus(pe::Builder::E u0, pe::Builder::E v0, pe::Builder::E t, double R = 2.0) {
  const auto u = u0 * kTau, w = v0 * kTau;
  const auto ring = R + 0.3 * pe::sin(t) + 0.5 * pe::cos(w);
  return {ring * pe::cos(u), ring * pe::sin(u), 0.5 * pe::sin(w)};
}

inline std::vector<SurfaceCase> seam_surfaces() {
  const std::vector<float> steps = {0.0f, 0.4f, 1.3f, 2.9f};
  auto tor = [](auto u, auto v, auto t, auto) { return torus(u, v, t); };
  auto cyl = [](auto u, auto z, auto t, auto) {
    return std::array{(1.0 + 0.2 * pe::sin(t)) * pe::cos(u), pe::sin(u), z};
  };
  std::vector<SurfaceCase> c;
  c.push_back(seam_case("cylinder, u", 48, 6, {0, float(kTau), -1, 1}, steps, cyl));
  c.push_back(seam_case("cylinder, u reversed", 48, 6, {float(kTau), 0, -1, 1}, steps, cyl));
  c.push_back(seam_case("ripple disk, v and a pole", 32, 48, {0, 1, 0, 1}, steps, [](auto s0, auto a0, auto t, auto) {
    const auto s = 2.4 * s0, a = kTau * a0;
    const auto x = s * pe::cos(a), y = s * pe::sin(a), r2 = x * x + y * y;
    return std::array{x, y, 0.75 * pe::exp(-r2 / 4.0) * pe::cos(3.0 * pe::sqrt(r2 + 0.25) - 2.4 * t)};
  }));
  c.push_back(seam_case("torus, u and v", 48, 24, {0, 1, 0, 1}, steps, tor));
  c.push_back(seam_case("sphere, u with both poles", 33, 17, {0, float(kTau), 0, float(kPi)}, steps,
                        [](auto u, auto v, auto t, auto) {
                          const auto r = 1.0 + 0.1 * pe::sin(t);
                          return std::array{r * pe::sin(v) * pe::cos(u), r * pe::sin(v) * pe::sin(u), r * pe::cos(v)};
                        }));
  c.push_back(seam_case("torus driven by a read", 40, 20, {0, 1, 0, 1},
                        {0.0f, 0.0f, 0.5f, 0.7f, 1.0f, -0.4f, 2.0f, 3.5f},
                        [](auto u, auto v, auto t, auto in) {
                          const auto uu = u * kTau, w = v * kTau, ring = 2.0 + in + 0.1 * t + 0.5 * pe::cos(w);
                          return std::array{ring * pe::cos(uu), ring * pe::sin(uu), 0.5 * pe::sin(w)};
                        },
                        true));
  c.push_back(seam_case("ends 2^-20 apart", 48, 6, {0, 1, -1, 1}, steps, [](auto u, auto z, auto t, auto) {
    return std::array{u * (1.0 - u) + u / 1048576.0 + 0.0 * t, 0.3 * pe::sin(kPi * u), z};
  }));
  c.push_back(seam_case("torus 3 x 3", 3, 3, {0, 1, 0, 1}, steps, tor));
  c.push_back(seam_case("torus 96 x 96", 96, 96, {0, 1, 0, 1}, steps, tor));
  c.push_back(seam_case("torus 2048 x 16", 2048, 16, {0, 1, 0, 1}, steps, tor));
  c.push_back(seam_case("torus with rows outside the domain", 48, 24, {0, 1, 0, 1}, steps, [](auto u, auto v, auto t, auto) {
    auto q = torus(u, v, t);
    return std::array{q[0], q[1], q[2] + 0.0 * pe::sqrt(pe::cos(v * kTau))};
  }));
  c.push_back(seam_case("torus from 1000 rad", 96, 48, {1000, float(1000 + kTau), 0, float(kTau)}, steps,
                        [](auto u, auto w, auto t, auto) {
                          const auto ring = 2.0 + 0.3 * pe::sin(t) + 0.5 * pe::cos(w);
                          return std::array{ring * pe::cos(u), ring * pe::sin(u), 0.5 * pe::sin(w)};
                        }));
  return c;
}

/// Two surfaces that keep a kernel busy: every operation in one formula, with a loop of `trips` that carries a rounding on
/// and on, and a stepped one whose tangents are all 0, so that every normal is the fallback's.
inline std::vector<SurfaceCase> busy_surfaces(std::uint32_t trips) {
  std::vector<SurfaceCase> out;
  {
    pe::Builder b;
    const auto u = b.param(0), v = b.param(1), t = b.time();
    std::array<pe::Builder::E, 3> sum = {u + t, v * 1.0, u * v};
    std::size_t k = 0;
    for (const Op& o : operations()) sum[k % 3] = sum[k % 3] + o.f(b, o.u0 + (o.u1 - o.u0) * u) * (1.0 + 0.1 * v), ++k;
    sum[2] = sum[2] + b.loop(trips, {b.constant(0), u}, [&](pe::Builder::E i, std::span<const pe::Builder::E> s) {
      return std::vector<pe::Builder::E>{s[0] * 0.75 + s[1] * pe::sin(s[0] * 3.0 + i), s[1] * 0.999 + 0.001 * v};
    })[0];
    out.push_back(make_case("every operation at once", std::move(b), {sum[0].id, sum[1].id, sum[2].id}, 512, 256, {0, 1, 0, 1}, {0.3f, 0.7f}));
  }
  {
    pe::Builder b;
    const auto i = pe::floor(b.param(0)), j = pe::floor(b.param(1));
    out.push_back(make_case("fallback normals", std::move(b), {(i + 0.3 * pe::sin(7.0 * i + j)).id, (j + 0.3 * pe::cos(5.0 * j - i)).id, pe::sin(3.0 * i + 2.0 * j).id},
                            512, 512, {0.5f, 511.5f, 0.5f, 511.5f}, {}));
  }
  return out;
}

/// A straight table over [0, last]; `smooth`: a curve.
inline std::shared_ptr<const pe::SampledTable> folded_table(std::vector<double> values, bool smooth = false) {
  auto t = std::make_shared<pe::SampledTable>();
  t->domain_min = 0, t->domain_max = double(values.size() - 1), t->dims = 1, t->between = smooth ? schema::SamplesBetween::Curve : schema::SamplesBetween::Straight;
  t->values = std::move(values);
  return t;
}
/// What `of(b, u, v)` makes of three numbers.
template <class Of>
SurfaceCase folded_case(std::string name, std::uint32_t u, std::uint32_t v, std::array<float, 4> domain, Of of, const std::vector<float>& times = {}) {
  pe::Builder b;
  const std::array<pe::Builder::E, 3> p = of(b, b.param(0), b.param(1));
  return make_case("folds " + std::move(name), std::move(b), {p[0].id, p[1].id, p[2].id}, u, v, domain, times);
}

/// Surfaces that are folded at entries of their tables: along v, u and both, beside a smooth table, between lines of the grid,
/// where a range closes, with a place that moves, inside a loop, and with ranges that run backwards. The lines of the first
/// kFoldedOnLines of them all lie on entries, or none does.
inline std::vector<SurfaceCase> folded_surfaces() {
  using E = pe::Builder::E;
  std::vector<double> radius, height, ring_x, ring_y;
  for (int k = 0; k < 3; ++k) {
    const double r = k == 1 ? 1.2 : 1.6 - .1 * k;
    radius.insert(radius.end(), {0, r, r, 0}), height.insert(height.end(), {k * .6, k * .6, k * .6 + .5, k * .6 + .5});
  }
  for (int k = 0; k <= 5; ++k) ring_x.push_back(2 + std::cos(kTau * (k % 5) / 5)), ring_y.push_back(std::sin(kTau * (k % 5) / 5));
  const std::vector<double> teeth{0, .8, .3, .9, .1, 0, .5};
  const auto plates = [=](pe::Builder& b, E turn, E place) {
    const E r = b.sampled(folded_table(radius), 0, place);
    return std::array{r * pe::cos(turn), r * pe::sin(turn), b.sampled(folded_table(height), 1, place)};
  };
  const float turn = float(kTau);
  std::vector<SurfaceCase> c;
  c.push_back(folded_case("plates along v", 48, 12, {0, turn, 0, 11}, [&](auto& b, E u, E v) { return plates(b, u, v); }));
  c.push_back(folded_case("plates along u", 12, 48, {0, 11, 0, turn}, [&](auto& b, E u, E v) { return plates(b, v, u); }));
  c.push_back(folded_case("plates, 4 lines a stretch", 48, 45, {0, turn, 0, 11}, [&](auto& b, E u, E v) { return plates(b, u, v); }));
  c.push_back(folded_case("plates, v backwards", 48, 12, {0, turn, 11, 0}, [&](auto& b, E u, E v) { return plates(b, u, v); }));
  c.push_back(folded_case("tents along both", 13, 7, {0, 6, 0, 6}, [&](auto& b, E u, E v) {
    return std::array{u, v, b.sampled(folded_table(teeth), 0, u) + b.sampled(folded_table({.2, 0, .6, .1, .4, 0, .3}), 1, v)};
  }));
  c.push_back(folded_case("a strip along u over a smooth one along v", 7, 40, {0, 6, 0, 6}, [&](auto& b, E u, E v) {
    return std::array{u, v, b.sampled(folded_table(teeth), 0, u) + b.sampled(folded_table({0, .1, .15, .05, .1, .2, .15}, true), 1, v)};
  }));
  c.push_back(folded_case("a ring of five sides, closed both ways", 48, 6, {0, turn, 0, 5}, [&](auto& b, E u, E v) {
    const E r = b.sampled(folded_table(ring_x), 0, v);
    return std::array{r * pe::cos(u), r * pe::sin(u), b.sampled(folded_table(ring_y), 1, v)};
  }));
  c.push_back(folded_case("a strip in a loop, its place not of the loop", 25, 4, {0, 6, 0, 1}, [&](auto& b, E u, E v) {
    const E z = b.loop(3, {b.constant(0)}, [&](E, std::span<const E> s) { return std::vector<E>{0.5 * s[0] + b.sampled(folded_table(teeth), 0, u)}; })[0];
    return std::array{u, v, z};
  }));
  c.push_back(folded_case("a fan whose folds run into one point", 9, 25, {0, 1, 0, 6}, [&](auto& b, E u, E v) {
    const E turn = v * (kTau / 14);
    return std::array{u * pe::cos(turn), u * pe::sin(turn), u * b.sampled(folded_table(teeth), 0, v)};
  }));
  c.push_back(folded_case("a strip far along its parameter", 6, 11, {0, 1, 100, 101}, [&](auto& b, E u, E v) {
    const E place = 10.0 * (v - 100.0);
    return std::array{u, place, b.sampled(folded_table({0, .8, .3, .9, .1, 0, .5, .2, .9, .4, .7}), 0, place)};
  }));
  c.push_back(folded_case("a strip that moves", 25, 4, {0, 6, 0, 1}, [&](auto& b, E u, E v) {
    return std::array{u, v, b.sampled(folded_table(teeth), 0, u - b.time())};
  }, {0.0f, 0.1f, 0.25f, 1.0f}));
  c.push_back(folded_case("a strip whose entries lie between the lines", 11, 4, {0.05f, 5.9f, 0, 1}, [&](auto& b, E u, E v) {
    return std::array{u, v, b.sampled(folded_table(teeth), 0, u)};
  }));
  return c;
}
/// Those of them on whose lines every entry lies.
inline constexpr std::size_t kFoldedOnLines = 10;

/// Every surface of the corpus.
inline std::vector<SurfaceCase> corpus_cases() {
  std::vector<SurfaceCase> out;
  for (pe::testing::ReferenceExpr& e : pe::testing::reference_expressions(true)) {
    SurfaceCase c;
    c.name = "S5 " + e.id;
    c.graph = std::move(e.graph);
    c.outputs = {e.outputs[0], e.outputs[1], e.outputs[2]};
    c.u = 64, c.v = e.params == 2 ? 64 : 4;
    c.domain = {float(e.u0), float(e.u1), float(e.v0), float(e.params == 2 ? e.v1 : 1.0)};
    c.leaves = leaves_at(leaf_count_of(c), {float(e.time)});
    out.push_back(std::move(c));
  }
  {
    pe::testing::ReferenceExpr e = pe::testing::epicycles(200, true);
    SurfaceCase c;
    c.name = "epicycles 200 (a loop)";
    c.graph = std::move(e.graph);
    c.outputs = {e.outputs[0], e.outputs[1], e.outputs[2]};
    c.u = 256, c.v = 2;
    c.domain = {float(e.u0), float(e.u1), 0, 1};
    c.leaves = leaves_at(leaf_count_of(c), {float(e.time)});
    out.push_back(std::move(c));
  }
  for (SurfaceCase& c : op_surfaces()) out.push_back(std::move(c));
  {
    pe::Builder b;
    const auto u = b.param(0), v = b.param(1);
    const auto r = 1.0 + 0.1 * pe::sin(b.time());
    const std::array out3 = {(r * pe::sin(v) * pe::cos(u)).id, (r * pe::sin(v) * pe::sin(u)).id, (r * pe::cos(v)).id};
    out.push_back(make_case("sphere", std::move(b), out3, 33, 17, {0, float(kTau), 0, float(kPi)}, {0.0f, 0.7f}));
  }
  {
    pe::Builder b;
    const auto x = b.param(0), y = b.param(1);
    const auto r = pe::sqrt(x * x + y * y);
    const auto z = pe::sin(3.0 * r - 2.0 * b.time()) / (1.0 + r);
    out.push_back(make_case("ripple", std::move(b), {x.id, y.id, z.id}, 21, 21, {-1, 1, -1, 1}, {0.0f, 0.5f}));
  }
  {
    pe::Builder b;
    const auto x = b.param(0), y = b.param(1);
    const auto z = pe::sqrt(1.0 - x * x - y * y + 0.0 * b.time());
    out.push_back(make_case("hemisphere", std::move(b), {x.id, y.id, z.id}, 25, 25, {-1.2f, 1.2f, -1.2f, 1.2f}, {0.0f}));
  }
  {
    pe::Builder b;
    const auto x = b.param(0), y = b.param(1);
    const auto z = pe::sqrt(x) + 0.0 * b.time();
    out.push_back(make_case("sqrt edge", std::move(b), {x.id, y.id, z.id}, 9, 9, {0, 1, 0, 1}, {0.0f}));
  }
  {
    pe::Builder b;
    const auto u = b.param(0), v = b.param(1);
    const auto z = b.time() + 2.0 * b.read(0) + u * v;
    SurfaceCase c = make_case("two shutter steps", std::move(b), {u.id, v.id, z.id}, 3, 2, {0, 1, 0, 1}, {});
    c.leaves = {1.0f, 10.0f, 2.0f, 20.0f};
    out.push_back(std::move(c));
  }
  for (std::array<float, 4> d : {std::array<float, 4>{1, -1, -1, 1}, {-1, 1, 1, -1}, {1, -1, 1, -1}}) {
    pe::Builder b;
    const auto x = b.param(0), y = b.param(1);
    const auto z = 0.3 * pe::sin(2.0 * x + b.time()) * pe::cos(y);
    out.push_back(make_case("reversed domain " + std::to_string(int(d[0])) + "," + std::to_string(int(d[2])), std::move(b),
                            {x.id, y.id, z.id}, 12, 10, d, {0.25f}));
  }
  for (SurfaceCase& c : seam_surfaces()) out.push_back(std::move(c));
  for (SurfaceCase& c : folded_surfaces()) out.push_back(std::move(c));
  return out;
}

/// One graph read in two output orders, (u, v, z) and (v, u, z): equal graph bytes, other lowerings (the constants
/// follow output order).
inline std::array<SurfaceCase, 2> two_orders() {
  pe::Builder b;
  const auto u = b.param(0), v = b.param(1);
  const auto x = 1.5 * u + 0.25 * pe::sin(b.time()), y = 0.75 * v - 0.5, z = pe::sin(3.0 * u) * pe::cos(2.0 * v);
  SurfaceCase a = make_case("order (u, v, z)", std::move(b), {x.id, y.id, z.id}, 24, 16, {-1, 1, -1, 1}, {0.6f});
  SurfaceCase c = a;
  c.name = "order (v, u, z)";
  c.outputs = {y.id, x.id, z.id};
  c.leaves = leaves_at(leaf_count_of(c), {0.6f});
  return {a, c};
}

/// The surfaces of one frame at 4 shutter steps, each too small for a node of its own: of many grids and kernels, with
/// leaves that change inside the shutter, with leaves that do not, and without any, the seam's cases among them.
inline std::vector<SurfaceCase> many_surfaces() {
  std::vector<SurfaceCase> out = seam_surfaces();
  std::erase_if(out, [](const SurfaceCase& c) { return streams_layout(c.u, c.v, steps_of(c)).bytes() >= kAloneBytes; });
  for (SurfaceCase& c : two_orders()) out.push_back(std::move(c));
  std::vector<SurfaceCase> ops = op_surfaces();
  for (std::size_t i = 0; i < ops.size(); i += 4) out.push_back(std::move(ops[i]));
  for (SurfaceCase& c : folded_surfaces()) out.push_back(std::move(c));
  return out;
}

}  // namespace palladion::render::exprnodes::test
