#include "palladion/eval/testing/reference_exprs.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace palladion::eval::testing {

namespace {

constexpr double kPi = 3.14159265358979323846;

using Fn1 = std::function<E(Builder&, E)>;
using Fn3 = std::function<void(Builder&, E, E, std::array<E, 3>&)>;

ReferenceExpr plot(const char* id, const char* name, const char* formula, double x0, double x1, double y0, double y1,
                   std::vector<double> specials, std::vector<std::string> tags, const Fn1& f) {
  ReferenceExpr e;
  e.id = id, e.name = name, e.formula = formula, e.kind = Kind::Plot;
  e.u0 = x0, e.u1 = x1;
  e.lo = {x0, y0, -1};
  e.hi = {x1, y1, 1};
  for (double s : specials) e.specials.push_back({s, 0});
  e.tags = std::move(tags);
  Builder b;
  const E x = b.param(0);
  const E y = f(b, x);
  e.outputs = {x.id, y.id, b.constant(0).id};
  e.graph = std::move(b.graph);
  return e;
}

ReferenceExpr shape(Kind kind, const char* id, const char* name, const char* formula, double u0, double u1, double v0,
                    double v1, bool is3d, double extent, std::vector<std::pair<double, double>> specials,
                    std::vector<std::string> tags, const Fn3& f) {
  ReferenceExpr e;
  e.id = id, e.name = name, e.formula = formula, e.kind = kind, e.is3d = is3d;
  e.u0 = u0, e.u1 = u1, e.v0 = v0, e.v1 = v1, e.extent = extent;
  e.lo = {-1e30, -1e30, -1e30};
  e.hi = {1e30, 1e30, 1e30};
  e.specials = std::move(specials);
  e.tags = std::move(tags);
  e.params = kind == Kind::Surface ? 2 : 1;
  Builder b;
  const E u = b.param(0);
  const E v = kind == Kind::Surface ? b.param(1) : u;
  std::array<E, 3> o{b.constant(0), b.constant(0), b.constant(0)};
  f(b, u, v, o);
  e.outputs = {o[0].id, o[1].id, o[2].id};
  e.graph = std::move(b.graph);
  return e;
}

/// sum_{k=-n/2..} r_k (cos(k s + p_k), sin(k s + p_k)), as S5 wrote it, in a loop or unrolled.
void epicycle_sum(Builder& b, E s, int terms, bool loop, std::array<E, 3>& o) {
  if (!loop) {
    E x = b.constant(0), y = b.constant(0);
    for (int j = 0; j < terms; ++j) {
      const int k = j - terms / 2;
      const double r = 1.2 / (1.0 + k * k * 0.6), p = 0.7 * k + 0.3;
      const E a = double(k) * s + p;
      x = x + r * cos(a);
      y = y + r * sin(a);
    }
    o[0] = x, o[1] = y;
    return;
  }
  const auto out = b.loop(static_cast<std::uint32_t>(terms), {b.constant(0), b.constant(0)},
                          [&](E j, std::span<const E> st) -> std::vector<E> {
                            const E k = j - double(terms / 2);
                            const E r = 1.2 / (1.0 + k * k * 0.6);
                            const E p = 0.7 * k + 0.3;
                            const E a = k * s + p;
                            return {st[0] + r * cos(a), st[1] + r * sin(a)};
                          });
  o[0] = out[0], o[1] = out[1];
}

}  // namespace

bool ReferenceExpr::tagged(const std::string& tag) const {
  return std::find(tags.begin(), tags.end(), tag) != tags.end();
}

std::vector<ReferenceExpr> reference_expressions(bool loops) {
  std::vector<ReferenceExpr> v;
  v.push_back(plot("E01", "sine", "sin(x)", -7, 7, -1.5, 1.5, {0, kPi, -kPi}, {}, [](Builder&, E x) { return sin(x); }));
  v.push_back(plot("E02", "cubic", "x^3 - 3x", -2.5, 2.5, -9, 9, {-1, 1}, {},
                   [](Builder&, E x) { return x * x * x - 3.0 * x; }));
  v.push_back(plot("E03", "gaussian", "exp(-x^2/2)/sqrt(2pi)", -4, 4, -0.1, 0.5, {0}, {},
                   [](Builder&, E x) { return exp(-(x * x) / 2.0) * (1.0 / std::sqrt(2 * kPi)); }));
  v.push_back(plot("E04", "tan", "tan(x)", -kPi, kPi, -5, 5, {-kPi / 2, kPi / 2, 0}, {"discontinuity"},
                   [](Builder&, E x) { return tan(x); }));
  v.push_back(plot("E05", "reciprocal", "1/x", -3, 3, -5, 5, {0}, {"discontinuity"},
                   [](Builder&, E x) { return 1.0 / x; }));
  v.push_back(plot("E06", "floor", "floor(x)", -3.5, 3.5, -4, 4, {-3, -2, -1, 0, 1, 2, 3}, {"discontinuity"},
                   [](Builder&, E x) { return floor(x); }));
  v.push_back(plot("E07", "piecewise", "x < 0 ? -x^2 : sqrt(x)", -2, 4, -4.5, 2.5, {0}, {"conditional"},
                   [](Builder& b, E x) { return select(lt(x, b.constant(0)), -(x * x), sqrt(x)); }));
  v.push_back(plot("E08", "sinc", "x == 0 ? 1 : sin(x)/x", -12, 12, -0.5, 1.2, {0, kPi, -kPi}, {"conditional"},
                   [](Builder& b, E x) { return select(eq(x, b.constant(0)), b.constant(1), sin(x) / x); }));
  v.push_back(plot("E09", "square-wave Fourier sum", "4/pi * sum_{n<10} sin((2n+1)x)/(2n+1)", -2 * kPi, 2 * kPi, -1.5,
                   1.5, {0, kPi, -kPi}, {"loop"}, [loops](Builder& b, E x) {
                     if (!loops) {
                       E s = b.constant(0);
                       for (int n = 0; n < 10; ++n) {
                         const double k = 2 * n + 1;
                         s = s + sin(k * x) / k;
                       }
                       return s * (4.0 / kPi);
                     }
                     const auto s = b.loop(10, {b.constant(0)}, [&](E n, std::span<const E> st) -> std::vector<E> {
                       const E k = 2.0 * n + 1.0;
                       return {st[0] + sin(k * x) / k};
                     });
                     return s[0] * (4.0 / kPi);
                   }));
  v.push_back(plot("E10", "wave packet (animated)", "exp(-x^2/4) cos(4x - 3t)", -6, 6, -1.2, 1.2, {0}, {"time"},
                   [](Builder& b, E x) { return exp(-(x * x) / 4.0) * cos(4.0 * x - 3.0 * b.time()); }));
  v.push_back(plot("E11", "triangle wave", "|2(x - floor(x + 1/2))|", -3, 3, -0.2, 1.2,
                   {-2.5, -1.5, -0.5, 0.5, 1.5, 2.5, -2, -1, 0, 1, 2}, {"discontinuity", "conditional"},
                   [](Builder&, E x) { return abs(2.0 * (x - floor(x + 0.5))); }));
  v.push_back(plot("E12", "Manim smooth rate function", "clip((sigmoid(10(t-1/2)) - e)/(1-2e), 0, 1)", -0.25, 1.25,
                   -0.1, 1.1, {0, 1, 0.5}, {"conditional"}, [](Builder& b, E x) {
                     const double err = 1.0 / (1.0 + std::exp(5.0));
                     const E sig = 1.0 / (1.0 + exp(-(10.0 * (x - 0.5))));
                     return min(max((sig - err) / (1.0 - 2.0 * err), b.constant(0)), b.constant(1));
                   }));
  v.push_back(shape(Kind::Curve, "E13", "Lissajous", "(sin(3s + pi/2), sin(4s))", 0, 2 * kPi, 0, 0, false, 2.4,
                    {{0, 0}}, {}, [](Builder&, E s, E, std::array<E, 3>& o) {
                      o[0] = sin(3.0 * s + kPi / 2);
                      o[1] = sin(4.0 * s);
                    }));
  v.push_back(shape(Kind::Curve, "E14", "helix", "(cos s, sin s, 0.15 s)", 0, 6 * kPi, 0, 0, true, 3.0, {}, {},
                    [](Builder&, E s, E, std::array<E, 3>& o) {
                      o[0] = cos(s);
                      o[1] = sin(s);
                      o[2] = 0.15 * s;
                    }));
  v.push_back(shape(Kind::Curve, "E15", "Fourier epicycles", "sum_{k=-5..5} r_k (cos(ks + p_k), sin(ks + p_k))", 0,
                    2 * kPi, 0, 0, false, 5.0, {}, {"loop"},
                    [loops](Builder& b, E s, E, std::array<E, 3>& o) { epicycle_sum(b, s, 11, loops, o); }));
  v.push_back(shape(Kind::Curve, "E16", "rose r = cos 4θ", "(cos(4s) cos s, cos(4s) sin s)", 0, 2 * kPi, 0, 0, false,
                    2.4, {{kPi / 8, 0}}, {}, [](Builder&, E s, E, std::array<E, 3>& o) {
                      const E r = cos(4.0 * s);
                      o[0] = r * cos(s);
                      o[1] = r * sin(s);
                    }));
  v.push_back(shape(Kind::Surface, "E17", "sphere", "(cos u sin v, sin u sin v, cos v)", 0, 2 * kPi, 0, kPi, true, 2.0,
                    {{1.0, 0.0}, {1.0, kPi}}, {}, [](Builder&, E u, E v, std::array<E, 3>& o) {
                      const E sv = sin(v);
                      o[0] = cos(u) * sv;
                      o[1] = sin(u) * sv;
                      o[2] = cos(v);
                    }));
  v.push_back(shape(Kind::Surface, "E18", "torus", "((2 + 0.7 cos v) cos u, (2 + 0.7 cos v) sin u, 0.7 sin v)", 0,
                    2 * kPi, 0, 2 * kPi, true, 5.4, {}, {}, [](Builder&, E u, E v, std::array<E, 3>& o) {
                      const E w = 2.0 + 0.7 * cos(v);
                      o[0] = w * cos(u);
                      o[1] = w * sin(u);
                      o[2] = 0.7 * sin(v);
                    }));
  v.push_back(shape(Kind::Surface, "E19", "ripple (animated)", "z = sin(3r - 2t)/(1 + r), r = sqrt(x^2 + y^2)", -3, 3,
                    -3, 3, true, 6.0, {{0, 0}}, {"time", "singular-derivative"},
                    [](Builder& b, E x, E y, std::array<E, 3>& o) {
                      const E r = sqrt(x * x + y * y);
                      o[0] = x;
                      o[1] = y;
                      o[2] = sin(3.0 * r - 2.0 * b.time()) / (1.0 + r);
                    }));
  v.push_back(shape(Kind::Surface, "E20", "Mobius strip",
                    "((1 + v/2 cos(u/2)) cos u, (1 + v/2 cos(u/2)) sin u, v/2 sin(u/2))", 0, 2 * kPi, -0.5, 0.5, true,
                    2.6, {}, {}, [](Builder&, E u, E v, std::array<E, 3>& o) {
                      const E h = u * 0.5;
                      const E w = 1.0 + 0.5 * v * cos(h);
                      o[0] = w * cos(u);
                      o[1] = w * sin(u);
                      o[2] = 0.5 * v * sin(h);
                    }));
  return v;
}

ReferenceExpr epicycles(int terms, bool loop) {
  return shape(Kind::Curve, ("S" + std::to_string(terms)).c_str(), ("epicycles x" + std::to_string(terms)).c_str(),
               "sum_k r_k (cos(ks + p_k), sin(ks + p_k))", 0, 2 * kPi, 0, 0, false, 5.0, {}, {"loop", "size-probe"},
               [terms, loop](Builder& b, E s, E, std::array<E, 3>& o) { epicycle_sum(b, s, terms, loop, o); });
}

std::vector<std::array<double, 2>> grid_points(const ReferenceExpr& e) {
  std::vector<std::array<double, 2>> s;
  if (e.kind != Kind::Surface) {
    const int n = 2048;
    for (int i = 0; i < n; ++i) s.push_back({double(float(e.u0 + (e.u1 - e.u0) * i / (n - 1))), 0.0});
  } else {
    const int n = 64;
    for (int j = 0; j < n; ++j)
      for (int i = 0; i < n; ++i)
        s.push_back({double(float(e.u0 + (e.u1 - e.u0) * i / (n - 1))), double(float(e.v0 + (e.v1 - e.v0) * j / (n - 1)))});
  }
  return s;
}

std::vector<std::array<double, 2>> sample_points(const ReferenceExpr& e) {
  std::vector<std::array<double, 2>> s = grid_points(e);
  auto nb = [&](float x, int k) {
    if (x == 0.0f && k != 0)
      return float((k < 0 ? -1 : 1) * (k == 1 || k == -1 ? 1e-6 : 1e-5) * (e.u1 - e.u0));
    for (int i = 0; i < std::abs(k); ++i) x = std::nextafterf(x, k < 0 ? -INFINITY : INFINITY);
    return x;
  };
  for (const auto& [a, b] : e.specials) {
    if (e.kind != Kind::Surface) {
      for (int k = -2; k <= 2; ++k) s.push_back({double(nb(float(a), k)), 0.0});
    } else {
      for (int k = -2; k <= 2; ++k)
        for (int l = -2; l <= 2; ++l) s.push_back({double(nb(float(a), k)), double(nb(float(b), l))});
    }
  }
  return s;
}

}  // namespace palladion::eval::testing
