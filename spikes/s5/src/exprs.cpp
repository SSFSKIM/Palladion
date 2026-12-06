#include "exprs.hpp"
#include <cmath>

namespace s5 {

static const double PI = 3.14159265358979323846;

static ExprDef plot(const char* id, const char* name, const char* formula, double x0, double x1,
                    double y0, double y1, std::vector<double> specials, std::vector<std::string> tags,
                    E (*f)(Builder&, E x)) {
  ExprDef e; e.id = id; e.name = name; e.formula = formula; e.kind = Kind::Plot;
  e.u0 = x0; e.u1 = x1; e.t = 1.37;
  e.lo[0] = x0; e.hi[0] = x1; e.lo[1] = y0; e.hi[1] = y1; e.lo[2] = -1; e.hi[2] = 1;
  for (double s : specials) e.specials.push_back({s, 0});
  e.tags = tags;
  Builder b; E x = b.u(); E y = f(b, x);
  b.G.out[0] = x.id; b.G.out[1] = y.id; b.G.out[2] = b.c(0.0).id; b.G.n_out = 3;
  e.g = b.G; return e;
}

std::vector<ExprDef> make_exprs() {
  std::vector<ExprDef> v;
  // ---- plotted functions y = f(x) ----
  v.push_back(plot("E01", "sine", "sin(x)", -7, 7, -1.5, 1.5, {0, PI, -PI}, {},
    [](Builder&, E x) { return sin(x); }));
  v.push_back(plot("E02", "cubic", "x^3 - 3x", -2.5, 2.5, -9, 9, {-1, 1}, {},
    [](Builder&, E x) { return x * x * x - 3.0 * x; }));
  v.push_back(plot("E03", "gaussian", "exp(-x^2/2)/sqrt(2pi)", -4, 4, -0.1, 0.5, {0}, {},
    [](Builder&, E x) { return exp(-(x * x) / 2.0) * (1.0 / std::sqrt(2 * PI)); }));
  v.push_back(plot("E04", "tan", "tan(x)", -PI, PI, -5, 5, {-PI / 2, PI / 2, 0}, {"discontinuity"},
    [](Builder&, E x) { return tan(x); }));
  v.push_back(plot("E05", "reciprocal", "1/x", -3, 3, -5, 5, {0}, {"discontinuity"},
    [](Builder&, E x) { return 1.0 / x; }));
  v.push_back(plot("E06", "floor", "floor(x)", -3.5, 3.5, -4, 4, {-3, -2, -1, 0, 1, 2, 3}, {"discontinuity"},
    [](Builder&, E x) { return floor(x); }));
  v.push_back(plot("E07", "piecewise", "x < 0 ? -x^2 : sqrt(x)", -2, 4, -4.5, 2.5, {0}, {"conditional"},
    [](Builder& b, E x) { return select(lt(x, b.c(0)), -(x * x), sqrt(x)); }));
  v.push_back(plot("E08", "sinc", "x == 0 ? 1 : sin(x)/x", -12, 12, -0.5, 1.2, {0, PI, -PI}, {"conditional"},
    [](Builder& b, E x) { return select(eq(x, b.c(0)), b.c(1), sin(x) / x); }));
  v.push_back(plot("E09", "square-wave Fourier sum", "4/pi * sum_{n<10} sin((2n+1)x)/(2n+1)", -2 * PI, 2 * PI,
    -1.5, 1.5, {0, PI, -PI}, {"loop"},
    [](Builder& b, E x) {
      E s = b.c(0);
      for (int n = 0; n < 10; ++n) { double k = 2 * n + 1; s = s + sin(k * x) / k; }
      return s * (4.0 / PI);
    }));
  v.push_back(plot("E10", "wave packet (animated)", "exp(-x^2/4) cos(4x - 3t)", -6, 6, -1.2, 1.2, {0}, {"time"},
    [](Builder& b, E x) { return exp(-(x * x) / 4.0) * cos(4.0 * x - 3.0 * b.t()); }));
  v.push_back(plot("E11", "triangle wave", "|2(x - floor(x + 1/2))|", -3, 3, -0.2, 1.2,
    {-2.5, -1.5, -0.5, 0.5, 1.5, 2.5, -2, -1, 0, 1, 2}, {"discontinuity", "conditional"},
    [](Builder&, E x) { return abs(2.0 * (x - floor(x + 0.5))); }));
  v.push_back(plot("E12", "Manim smooth rate function", "clip((sigmoid(10(t-1/2)) - e)/(1-2e), 0, 1)", -0.25, 1.25,
    -0.1, 1.1, {0, 1, 0.5}, {"conditional"},
    [](Builder& b, E x) {
      double err = 1.0 / (1.0 + std::exp(5.0));  // sigmoid(-inflection/2), inflection = 10
      E sig = 1.0 / (1.0 + exp(-(10.0 * (x - 0.5))));
      return min(max((sig - err) / (1.0 - 2.0 * err), b.c(0)), b.c(1));
    }));

  // ---- parametric curves ----
  auto curve = [&](const char* id, const char* name, const char* formula, double s0, double s1, bool is3d,
                   double extent, std::vector<double> specials, std::vector<std::string> tags,
                   void (*f)(Builder&, E s, E out[3])) {
    ExprDef e; e.id = id; e.name = name; e.formula = formula; e.kind = Kind::Curve; e.is3d = is3d;
    e.u0 = s0; e.u1 = s1; e.t = 1.37; e.extent = extent;
    for (double s : specials) e.specials.push_back({s, 0});
    e.tags = tags;
    Builder b; E s = b.u(); E o[3] = {b.c(0), b.c(0), b.c(0)}; f(b, s, o);
    for (int k = 0; k < 3; ++k) b.G.out[k] = o[k].id; b.G.n_out = 3;
    e.g = b.G; v.push_back(e);
  };
  curve("E13", "Lissajous", "(sin(3s + pi/2), sin(4s))", 0, 2 * PI, false, 2.4, {0}, {},
    [](Builder&, E s, E o[3]) { o[0] = sin(3.0 * s + PI / 2); o[1] = sin(4.0 * s); });
  curve("E14", "helix", "(cos s, sin s, 0.15 s)", 0, 6 * PI, true, 3.0, {}, {},
    [](Builder&, E s, E o[3]) { o[0] = cos(s); o[1] = sin(s); o[2] = 0.15 * s; });
  curve("E15", "Fourier epicycles", "sum_{k=-5..5} r_k (cos(ks + p_k), sin(ks + p_k))", 0, 2 * PI, false, 5.0, {}, {"loop"},
    [](Builder& b, E s, E o[3]) {
      E x = b.c(0), y = b.c(0);
      for (int k = -5; k <= 5; ++k) {
        double r = 1.2 / (1.0 + k * k * 0.6), p = 0.7 * k + 0.3;
        E a = (double)k * s + p;
        x = x + r * cos(a); y = y + r * sin(a);
      }
      o[0] = x; o[1] = y;
    });
  curve("E16", "rose r = cos 4θ", "(cos(4s) cos s, cos(4s) sin s)", 0, 2 * PI, false, 2.4, {PI / 8}, {},
    [](Builder&, E s, E o[3]) { E r = cos(4.0 * s); o[0] = r * cos(s); o[1] = r * sin(s); });

  // ---- parametric surfaces (normal = normalize(dP/du x dP/dv)) ----
  auto surf = [&](const char* id, const char* name, const char* formula, double u0, double u1, double v0, double v1,
                  double extent, std::vector<std::pair<double,double>> specials, std::vector<std::string> tags,
                  void (*f)(Builder&, E u, E v, E out[3])) {
    ExprDef e; e.id = id; e.name = name; e.formula = formula; e.kind = Kind::Surface; e.is3d = true;
    e.u0 = u0; e.u1 = u1; e.v0 = v0; e.v1 = v1; e.t = 1.37; e.extent = extent; e.specials = specials; e.tags = tags;
    Builder b; E u = b.u(), vv = b.v(); E o[3] = {b.c(0), b.c(0), b.c(0)}; f(b, u, vv, o);
    for (int k = 0; k < 3; ++k) b.G.out[k] = o[k].id; b.G.n_out = 3;
    e.g = b.G; v.push_back(e);
  };
  surf("E17", "sphere", "(cos u sin v, sin u sin v, cos v)", 0, 2 * PI, 0, PI, 2.0, {{1.0, 0.0}, {1.0, PI}}, {},
    [](Builder&, E u, E v, E o[3]) { E sv = sin(v); o[0] = cos(u) * sv; o[1] = sin(u) * sv; o[2] = cos(v); });
  surf("E18", "torus", "((2 + 0.7 cos v) cos u, (2 + 0.7 cos v) sin u, 0.7 sin v)", 0, 2 * PI, 0, 2 * PI, 5.4, {}, {},
    [](Builder&, E u, E v, E o[3]) { E w = 2.0 + 0.7 * cos(v); o[0] = w * cos(u); o[1] = w * sin(u); o[2] = 0.7 * sin(v); });
  surf("E19", "ripple (animated)", "z = sin(3r - 2t)/(1 + r), r = sqrt(x^2 + y^2)", -3, 3, -3, 3, 6.0, {{0, 0}},
    {"time", "singular-derivative"},
    [](Builder& b, E x, E y, E o[3]) {
      E r = sqrt(x * x + y * y);
      o[0] = x; o[1] = y; o[2] = sin(3.0 * r - 2.0 * b.t()) / (1.0 + r);
    });
  surf("E20", "Mobius strip", "((1 + v/2 cos(u/2)) cos u, (1 + v/2 cos(u/2)) sin u, v/2 sin(u/2))", 0, 2 * PI, -0.5, 0.5,
    2.6, {}, {},
    [](Builder&, E u, E v, E o[3]) {
      E h = u * 0.5; E w = 1.0 + 0.5 * v * cos(h);
      o[0] = w * cos(u); o[1] = w * sin(u); o[2] = 0.5 * v * sin(h);
    });
  for (auto& e : v) if (e.kind != Kind::Plot) for (int k = 0; k < 3; ++k) { e.lo[k] = -1e30; e.hi[k] = 1e30; }
  return v;
}

ExprDef make_epicycle_expr(int terms) {
  ExprDef e; e.id = "S" + std::to_string(terms); e.name = "epicycles x" + std::to_string(terms);
  e.formula = "sum_k r_k (cos(ks + p_k), sin(ks + p_k))"; e.kind = Kind::Curve; e.u0 = 0; e.u1 = 2 * PI; e.t = 1.37; e.extent = 5.0;
  e.tags = {"loop", "size-probe"};
  Builder b; E s = b.u(); E x = b.c(0), y = b.c(0);
  for (int j = 0; j < terms; ++j) {
    int k = j - terms / 2;
    double r = 1.2 / (1.0 + k * k * 0.6), p = 0.7 * k + 0.3;
    E a = (double)k * s + p;
    x = x + r * cos(a); y = y + r * sin(a);
  }
  b.G.out[0] = x.id; b.G.out[1] = y.id; b.G.out[2] = b.c(0).id; b.G.n_out = 3;
  e.g = b.G;
  for (int k = 0; k < 3; ++k) { e.lo[k] = -1e30; e.hi[k] = 1e30; }
  return e;
}

std::vector<Sample> make_samples(const ExprDef& e) {
  std::vector<Sample> s;
  // Neighbours of a special point: +-1 and +-2 ulp (probing branch decisions), except at exact zero, whose
  // ulp neighbours are denormals that GPU targets may flush (the IR leaves denormals unspecified, as it does
  // the sign of zero); there the neighbours are +-1e-6 and +-1e-5 of the domain width (sub-pixel offsets).
  auto nb0 = [](float x, int k, double w) {
    if (x == 0.0f && k != 0) return (float)((k < 0 ? -1 : 1) * (k == 1 || k == -1 ? 1e-6 : 1e-5) * w);
    for (int i = 0; i < (k < 0 ? -k : k); ++i) x = std::nextafterf(x, k < 0 ? -INFINITY : INFINITY); return x; };
  auto nb = [&](float x, int k) { return nb0(x, k, e.u1 - e.u0); };
  if (e.kind != Kind::Surface) {
    const int N = 2048;
    for (int i = 0; i < N; ++i) s.push_back({(float)(e.u0 + (e.u1 - e.u0) * i / (N - 1)), 0.f});
    for (auto [a, b] : e.specials) for (int k = -2; k <= 2; ++k) s.push_back({nb((float)a, k), 0.f});
  } else {
    const int N = 64;
    for (int j = 0; j < N; ++j) for (int i = 0; i < N; ++i)
      s.push_back({(float)(e.u0 + (e.u1 - e.u0) * i / (N - 1)), (float)(e.v0 + (e.v1 - e.v0) * j / (N - 1))});
    for (auto [a, b] : e.specials) for (int k = -2; k <= 2; ++k) for (int l = -2; l <= 2; ++l)
      s.push_back({nb((float)a, k), nb((float)b, l)});
  }
  return s;
}

} // namespace s5
