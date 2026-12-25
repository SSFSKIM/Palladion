// A LineProgram's outputs over boxes to the fourth order (expr_line.h Jet), and at points with their
// slopes: what a curve drawn in cubics is certified by and made of (plot.cpp).
//
// jets carries, for each register, the enclosures of its Taylor coefficients c_k = f^(k) / k! over the
// box. The first two are enclose's value and derivative, by the table's rules and with its marks. The
// others are made here from the operands': sums and products of series, and for a function g of one
// operand the composition's terms (Faa di Bruno), which need only g's own coefficients over the
// operand's enclosure. A lane is `rough` where an operation is not known to be four times continuously
// differentiable on its operands' closed boxes, and so are all that read it. The ends are computed to
// the nearest and not rounded outward: what is read of them is compared with a drawing's tolerance. The
// coefficients are of the parameter in steps of the box's width, or up to twice it, so that they neither
// vanish nor overflow over a range of any size.
#include <algorithm>
#include <cmath>
#include <limits>

#include "expr_line.h"
#include "field_rule.h"

namespace palladion::eval {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

/// An enclosure without marks, of finite ends.
struct Range {
  double lo, hi;
};
inline Range operator+(Range a, Range b) { return {a.lo + b.lo, a.hi + b.hi}; }
inline Range operator-(Range a, Range b) { return {a.lo - b.hi, a.hi - b.lo}; }
inline Range operator*(double k, Range a) {
  const double p = k * a.lo, q = k * a.hi;
  return {std::min(p, q), std::max(p, q)};
}
inline Range operator*(Range a, Range b) {
  const double p = a.lo * b.lo, q = a.lo * b.hi, r = a.hi * b.lo, s = a.hi * b.hi;
  return {std::min(std::min(p, q), std::min(r, s)), std::max(std::max(p, q), std::max(r, s))};
}
inline Range square(Range a) {
  const double p = a.lo * a.lo, q = a.hi * a.hi;
  return {a.lo <= 0 && a.hi >= 0 ? 0 : std::min(p, q), std::max(p, q)};
}
inline Range of(const Interval& a) { return {a.lo, a.hi}; }
constexpr Range kZero{0, 0};

/// g's coefficients 1 to 4 over the enclosure of its operand; false where it has none there.
struct Terms {
  Range g[5];
};
using TermsRule = bool (*)(Range x, Range value, Terms& t);

bool exp_terms(Range, Range v, Terms& t) {
  t.g[1] = v, t.g[2] = (1.0 / 2) * v, t.g[3] = (1.0 / 6) * v, t.g[4] = (1.0 / 24) * v;
  return true;
}
bool log_terms(Range x, Range, Terms& t) {
  if (!(x.lo > 0)) return false;
  const Range i{1 / x.hi, 1 / x.lo}, i2 = square(i);
  t.g[1] = i, t.g[2] = -0.5 * i2, t.g[3] = (1.0 / 3) * (i * i2), t.g[4] = -0.25 * square(i2);
  return true;
}
bool sqrt_terms(Range x, Range, Terms& t) {
  if (!(x.lo > 0)) return false;
  const Range u{1 / std::sqrt(x.hi), 1 / std::sqrt(x.lo)}, u2 = square(u), u3 = u * u2, u5 = u3 * u2;
  t.g[1] = 0.5 * u, t.g[2] = -0.125 * u3, t.g[3] = 0.0625 * u5, t.g[4] = (-5.0 / 128) * (u5 * u2);
  return true;
}
bool tan_terms(Range, Range v, Terms& t) {
  const Range v2 = square(v), s = Range{1, 1} + v2;
  t.g[1] = s, t.g[2] = v * s, t.g[3] = (1.0 / 3) * (s * (Range{1, 1} + 3 * v2));
  t.g[4] = (1.0 / 3) * (v * (s * (Range{2, 2} + 3 * v2)));
  return true;
}
bool tanh_terms(Range, Range v, Terms& t) {
  const Range v2 = square(v), s = Range{1, 1} - v2;
  t.g[1] = s, t.g[2] = -1 * (v * s), t.g[3] = (1.0 / 3) * (s * (3 * v2 - Range{1, 1}));
  t.g[4] = (1.0 / 3) * (v * (s * (Range{2, 2} - 3 * v2)));
  return true;
}
bool atan_terms(Range x, Range, Terms& t) {
  const Range x2 = square(x), u{1 / (1 + x2.hi), 1 / (1 + x2.lo)}, u2 = square(u);
  t.g[1] = u, t.g[2] = -1 * (x * u2), t.g[3] = (1.0 / 3) * ((3 * x2 - Range{1, 1}) * (u * u2));
  t.g[4] = (x * (Range{1, 1} - x2)) * square(u2);
  return true;
}
bool asin_terms(Range x, Range, Terms& t) {
  if (!(x.lo > -1 && x.hi < 1)) return false;
  const Range x2 = square(x), w{1 / std::sqrt(1 - x2.lo), 1 / std::sqrt(1 - x2.hi)}, w2 = square(w), w3 = w * w2;
  t.g[1] = w, t.g[2] = 0.5 * (x * w3), t.g[3] = (1.0 / 6) * ((Range{1, 1} + 2 * x2) * (w3 * w2));
  t.g[4] = 0.125 * ((x * (Range{3, 3} + 2 * x2)) * (w3 * square(w2)));
  return true;
}
bool acos_terms(Range x, Range v, Terms& t) {
  if (!asin_terms(x, v, t)) return false;
  for (int k = 1; k <= 4; ++k) t.g[k] = -1 * t.g[k];
  return true;
}
bool hyperbolic_terms(Range value, const Interval& other, Terms& t) {
  t.g[1] = of(other), t.g[2] = 0.5 * value, t.g[3] = (1.0 / 6) * of(other), t.g[4] = (1.0 / 24) * value;
  return true;
}
bool sinh_terms(Range x, Range v, Terms& t) {
  const Interval a = Interval::of(x.lo, x.hi);
  return hyperbolic_terms(v, op_row(ExprOp::Cosh).interval(&a, {}), t);
}
bool cosh_terms(Range x, Range v, Terms& t) {
  const Interval a = Interval::of(x.lo, x.hi);
  return hyperbolic_terms(v, op_row(ExprOp::Sinh).interval(&a, {}), t);
}
/// x^p for a fixed p.
bool power_terms(Range x, double p, Terms& t) {
  double c = 1;
  for (int k = 1; k <= 4; ++k) {
    c *= (p - (k - 1)) / k;
    if (c == 0) {  // a whole power, differentiated away
      t.g[k] = kZero;
      continue;
    }
    if (p == k) {
      t.g[k] = {c, c};
      continue;
    }
    const Interval a[2] = {Interval::of(x.lo, x.hi), Interval::point(p - k)};
    const Interval r = op_row(ExprOp::Pow).interval(a, {});
    if (r.empty() || r.may_jump || r.may_be_nan) return false;
    t.g[k] = c * of(r);
  }
  return true;
}
/// b^x for a fixed b.
bool exponential_terms(double b, Range v, Terms& t) {
  if (!(b > 0 && std::isfinite(b))) return false;
  const double l = std::log(b);
  double c = 1;
  for (int k = 1; k <= 4; ++k) t.g[k] = (c *= l / k) * v;
  return true;
}
/// A table read within one of its cells, or beyond either end: the ends themselves are corners.
bool sampled_terms(Range x, const Interval& slope, const SampledTable& table, Terms& t) {
  t.g[1] = of(slope), t.g[2] = t.g[3] = t.g[4] = kZero;
  if (x.hi < table.domain_min || x.lo > table.domain_max) return true;
  if (!(x.lo > table.domain_min && x.hi < table.domain_max)) return false;
  const double cells = double(table.count() - 1), width = table.domain_max - table.domain_min;
  const double from = (x.lo - table.domain_min) / width * cells, to = (x.hi - table.domain_min) / width * cells;
  const double cell = std::floor(from);
  return from - cell > 1e-9 * cells && cell + 1 - to > 1e-9 * cells;
}

/// A value's Taylor coefficients, each within a range: what field_rule.h asks of a number.
struct Taylor {
  Range c[5] = {kZero, kZero, kZero, kZero, kZero};
  static Taylor of(double v) { return {{{v, v}, kZero, kZero, kZero, kZero}}; }
};
template <class F>
Taylor each(F f) {
  Taylor r;
  for (int k = 0; k < 5; ++k) r.c[k] = f(k);
  return r;
}
Taylor operator+(const Taylor& a, const Taylor& b) { return each([&](int k) { return a.c[k] + b.c[k]; }); }
Taylor operator-(const Taylor& a, const Taylor& b) { return each([&](int k) { return a.c[k] - b.c[k]; }); }
Taylor operator+(Taylor a, double b) { return a.c[0] = a.c[0] + Range{b, b}, a; }
Taylor operator-(Taylor a, double b) { return a.c[0] = a.c[0] - Range{b, b}, a; }
Taylor operator*(const Taylor& a, double b) { return each([&](int k) { return b * a.c[k]; }); }
Taylor operator/(const Taylor& a, double b) { return a * (1 / b); }
Taylor operator*(const Taylor& a, const Taylor& b) {
  return each([&](int k) {
    Range r = kZero;
    for (int j = 0; j <= k; ++j) r = r + a.c[j] * b.c[k - j];
    return r;
  });
}
/// None where it may touch a border.
std::optional<double> cell(const Taylor& a) {
  const double at = std::floor(a.c[0].lo), near = 1e-9 * std::max(1.0, std::abs(a.c[0].lo));
  const bool still = a.c[0].lo == a.c[0].hi;
  return still || (a.c[0].lo - at > near && at + 1 - a.c[0].hi > near) ? std::optional(at) : std::nullopt;
}
const Taylor& held(const Taylor& a) { return a; }  // one that far has no cell
std::optional<Taylor> over(const Taylor& a, const Taylor& b) {
  if (!(b.c[0].lo > 0 || b.c[0].hi < 0)) return {};
  const Range once{1 / b.c[0].hi, 1 / b.c[0].lo};
  Taylor r;
  for (int k = 0; k < 5; ++k) {
    Range v = a.c[k];
    for (int j = 1; j <= k; ++j) v = v - b.c[j] * r.c[k - j];
    r.c[k] = v * once;
  }
  return r;
}

}  // namespace

void LineProgram::raise_op(const Op& op, std::size_t n) {
  using E = EnclosureLanes;
  static constexpr double kNone[kLanes] = {};
  static constexpr std::uint8_t kSmooth[kLanes] = {};
  /// An operand's coefficients: c_k of lane i is within [lo[k][i], hi[k][i]], and 0 above `top`.
  struct Series {
    const double *lo[5], *hi[5];
    const std::uint8_t* rough;
    int top;
    Range at(int k, std::size_t i) const { return {lo[k][i], hi[k][i]}; }
  };
  double fixed[kMostOperands][2][kLanes];
  Series x[kMostOperands];
  for (int k = 0; k < op.count; ++k) {
    Series& s = x[k];
    std::fill_n(s.lo, 5, kNone), std::fill_n(s.hi, 5, kNone);
    s.rough = kSmooth;
    if (op.in[k] < 0) {
      const Interval& v = constants_[std::size_t(~op.in[k])].box.v;
      std::fill_n(fixed[k][0], n, v.lo), std::fill_n(fixed[k][1], n, v.hi);
      s.lo[0] = fixed[k][0], s.hi[0] = fixed[k][1], s.top = 0;
      continue;
    }
    const std::size_t r = std::size_t(op.in[k]);
    const E e = lanes(op.in[k]);
    s.lo[0] = e.lo, s.hi[0] = e.hi, s.lo[1] = e.dlo, s.hi[1] = e.dhi, s.top = 1;
    if (affine_[r]) continue;
    const double* high = high_.data() + r * 6 * kLanes;
    for (int c = 2; c <= 4; ++c) s.lo[c] = high + std::size_t(2 * c - 4) * kLanes, s.hi[c] = high + std::size_t(2 * c - 3) * kLanes;
    s.rough = rough_.data() + r * kLanes, s.top = 4;
  }
  const std::size_t out = std::size_t(op.out);
  const E value = lanes(op.out);
  double* high = high_.data() + out * 6 * kLanes;
  double *lo[5] = {value.lo, value.dlo, high, high + 2 * kLanes, high + 4 * kLanes},
         *hi[5] = {value.hi, value.dhi, high + kLanes, high + 3 * kLanes, high + 5 * kLanes};
  std::uint8_t* rough = rough_.data() + out * kLanes;
  affine_[out] = 0;
  const auto set = [&](int k, std::size_t i, Range r) { lo[k][i] = r.lo, hi[k][i] = r.hi; };
  // Rough where an operand is, and where a coefficient came out beyond the doubles.
  const auto inherit = [&] {
    std::fill_n(rough, n, std::uint8_t(0));
    for (int k = 0; k < op.count; ++k)
      if (x[k].rough != kSmooth)
        for (std::size_t i = 0; i < n; ++i) rough[i] |= x[k].rough[i];
  };
  const auto settle = [&] {
    for (std::size_t i = 0; i < n; ++i) {
      double sum = 0;  // 0 where all are finite: inf - inf and NaN - NaN are NaN
      for (int k = 2; k <= 4; ++k) sum += (lo[k][i] - lo[k][i]) + (hi[k][i] - hi[k][i]);
      rough[i] |= sum == 0 ? 0 : 1;
    }
  };
  const auto scale = [&](const Series& a, double k) {
    if (a.top <= 1) {
      affine_[out] = 1;
      return;
    }
    inherit();
    for (int c = 2; c <= 4; ++c)
      for (std::size_t i = 0; i < n; ++i) set(c, i, k * a.at(c, i));
    settle();
  };
  // A function of operand `a` alone, by its terms at each lane; where it is not one, rough.
  const auto compose = [&](const Series& a, auto&& terms) {
    inherit();
    for (std::size_t i = 0; i < n; ++i) {
      Terms t;
      const bool jumps = (value.mark[i] & (E::kValueJump | E::kValueNan)) != 0;
      if (rough[i] || jumps || !terms(i, t)) {
        rough[i] = 1;
        for (int c = 2; c <= 4; ++c) set(c, i, kZero);
        continue;
      }
      const Range a1 = a.at(1, i), a11 = square(a1);
      if (a.top <= 1) {
        set(2, i, t.g[2] * a11), set(3, i, t.g[3] * (a1 * a11)), set(4, i, t.g[4] * square(a11));
        continue;
      }
      const Range a2 = a.at(2, i), a3 = a.at(3, i), a4 = a.at(4, i);
      set(2, i, t.g[1] * a2 + t.g[2] * a11);
      set(3, i, t.g[1] * a3 + 2 * (t.g[2] * (a1 * a2)) + t.g[3] * (a1 * a11));
      set(4, i, t.g[1] * a4 + t.g[2] * (square(a2) + 2 * (a1 * a3)) + 3 * (t.g[3] * (a11 * a2)) + t.g[4] * square(a11));
    }
    settle();
  };
  const auto unary = [&](TermsRule rule) {
    compose(x[0], [&](std::size_t i, Terms& t) { return rule(x[0].at(0, i), {value.lo[i], value.hi[i]}, t); });
  };
  // Of operands of which one is passed on: `which` names it at a lane, -1 where that is not decided.
  const auto pass = [&](auto&& which) {
    for (std::size_t i = 0; i < n; ++i) {
      const int k = which(i);
      rough[i] = k < 0 || x[k].rough[i];
      for (int c = 2; c <= 4; ++c) set(c, i, k < 0 ? kZero : x[k].at(c, i));
    }
  };
  const auto marked = [&](std::size_t i) { return (value.mark[i] & (E::kValueJump | E::kValueNan)) != 0; };
  switch (op.op) {
    case ExprOp::Add:
    case ExprOp::Sub: {
      if (x[0].top <= 1 && x[1].top <= 1) {
        affine_[out] = 1;
        return;
      }
      inherit();
      for (int c = 2; c <= 4; ++c)
        if (op.op == ExprOp::Add)
          for (std::size_t i = 0; i < n; ++i) set(c, i, x[0].at(c, i) + x[1].at(c, i));
        else
          for (std::size_t i = 0; i < n; ++i) set(c, i, x[0].at(c, i) - x[1].at(c, i));
      settle();
      return;
    }
    case ExprOp::Neg: scale(x[0], -1); return;
    case ExprOp::Mul: {
      if (x[0].top == 0 || x[1].top == 0) {
        const Series &k = x[x[0].top == 0 ? 0 : 1], &a = x[x[0].top == 0 ? 1 : 0];
        if (k.lo[0][0] == k.hi[0][0]) return scale(a, k.lo[0][0]);
      }
      inherit();
      for (int c = 2; c <= 4; ++c) {
        std::fill_n(lo[c], n, 0.0), std::fill_n(hi[c], n, 0.0);
        for (int j = std::max(0, c - x[1].top); j <= std::min(c, x[0].top); ++j)
          for (std::size_t i = 0; i < n; ++i) {
            const Range p = x[0].at(j, i) * x[1].at(c - j, i);
            lo[c][i] += p.lo, hi[c][i] += p.hi;
          }
      }
      for (std::size_t i = 0; i < n; ++i) rough[i] |= marked(i);
      settle();
      return;
    }
    case ExprOp::Div: {
      if (x[1].top == 0 && x[1].lo[0][0] == x[1].hi[0][0] && x[1].lo[0][0] != 0) return scale(x[0], 1 / x[1].lo[0][0]);
      inherit();
      for (std::size_t i = 0; i < n; ++i) {
        const Range b = x[1].at(0, i);
        if (rough[i] || marked(i) || !(b.lo > 0 || b.hi < 0)) {
          rough[i] = 1;
          for (int c = 2; c <= 4; ++c) set(c, i, kZero);
          continue;
        }
        const Range over{1 / b.hi, 1 / b.lo};
        for (int c = 2; c <= 4; ++c) {
          Range r = x[0].at(c, i);
          for (int j = 1; j <= std::min(c, x[1].top); ++j) r = r - x[1].at(j, i) * Range{lo[c - j][i], hi[c - j][i]};
          set(c, i, r * over);
        }
      }
      settle();
      return;
    }
    case ExprOp::Sin:
    case ExprOp::Cos: {
      const bool is_sin = op.op == ExprOp::Sin;
      const ExprOp other = is_sin ? ExprOp::Cos : ExprOp::Sin;
      compose(x[0], [&](std::size_t i, Terms& t) {
        const Range v{value.lo[i], value.hi[i]};
        Range w;
        if (other_made_) {
          w = {other_[i], other_[kLanes + i]};
        } else {
          const Interval a = Interval::of(x[0].lo[0][i], x[0].hi[0][i]);
          w = of(op_row(other).interval(&a, {}));
        }
        const double sign = is_sin ? 1 : -1;  // sin' = cos, cos' = -sin
        t.g[1] = sign * w, t.g[2] = -0.5 * v, t.g[3] = (-sign / 6) * w, t.g[4] = (1.0 / 24) * v;
        return true;
      });
      return;
    }
    case ExprOp::Exp: unary(exp_terms); return;
    case ExprOp::Log: unary(log_terms); return;
    case ExprOp::Sqrt: unary(sqrt_terms); return;
    case ExprOp::Tan: unary(tan_terms); return;
    case ExprOp::Tanh: unary(tanh_terms); return;
    case ExprOp::Atan: unary(atan_terms); return;
    case ExprOp::Asin: unary(asin_terms); return;
    case ExprOp::Acos: unary(acos_terms); return;
    case ExprOp::Sinh: unary(sinh_terms); return;
    case ExprOp::Cosh: unary(cosh_terms); return;
    case ExprOp::Pow:
      if (x[1].top == 0 && x[1].lo[0][0] == x[1].hi[0][0])
        return compose(x[0], [&](std::size_t i, Terms& t) { return power_terms(x[0].at(0, i), x[1].lo[0][0], t); });
      if (x[0].top == 0 && x[0].lo[0][0] == x[0].hi[0][0])
        return compose(x[1], [&](std::size_t i, Terms& t) {
          return exponential_terms(x[0].lo[0][0], {value.lo[i], value.hi[i]}, t);
        });
      break;
    case ExprOp::Sampled:
      return compose(x[0], [&](std::size_t i, Terms& t) {
        const IntervalDual a{Interval::of(x[0].lo[0][i], x[0].hi[0][i]), Interval::point(1)};
        const OpContext& ctx = op.context;
        return sampled_terms(x[0].at(0, i), op_row(ExprOp::Sampled).interval_derivative(&a, {}, ctx), *ctx.table, t);
      });
    case ExprOp::Field: {  // a polynomial in the cell that all of the box lies in, at a moment that stands still
      const GridField& field = *op.context.field->field;
      const std::uint32_t column = op.context.field->column, axes = field.axes();
      const Series& moment = x[axes];
      inherit();
      for (std::size_t i = 0; i < n; ++i) {
        std::array<Taylor, 3> q{};
        bool known = !rough[i] && !marked(i) && moment.top == 0 && moment.lo[0][i] == moment.hi[0][i];
        for (std::uint32_t a = 0; known && a < axes; ++a) {
          for (int c = 0; c <= x[a].top; ++c) q[a].c[c] = x[a].at(c, i);
          q[a] = (q[a] - field.axis(a).first) / field.axis(a).step;
          known = std::isfinite(q[a].c[0].lo) && std::isfinite(q[a].c[0].hi) && std::fabs(q[a].c[0].lo) < 1e15;
        }
        std::optional<std::array<Taylor, 4>> v;
        if (known) {
          const RowTable::Moment at = field.rows().after(moment.lo[0][i]);
          const Taylor w = Taylor::of(at.share);
          v = FieldRule<Taylor>{field}.at(column, q, at.k, field.moves(column) && at.share != 0 ? &w : nullptr);
        }
        rough[i] = !v;
        for (int c = 2; c <= 4; ++c) set(c, i, v ? (*v)[op.context.field->component].c[c] : kZero);
      }
      settle();
      return;
    }
    // Piecewise: the piece that holds over the whole box, its ends not corners.
    case ExprOp::Abs:
      inherit();
      for (std::size_t i = 0; i < n; ++i) {
        const double sign = x[0].lo[0][i] > 0 ? 1 : -1;
        rough[i] |= !(x[0].lo[0][i] > 0 || x[0].hi[0][i] < 0);
        for (int c = 2; c <= 4; ++c) set(c, i, sign * x[0].at(c, i));
      }
      return;
    case ExprOp::Min:
    case ExprOp::Max:
      return pass([&](std::size_t i) {
        const bool below = x[0].hi[0][i] < x[1].lo[0][i], above = x[0].lo[0][i] > x[1].hi[0][i];
        return !below && !above ? -1 : below == (op.op == ExprOp::Min) ? 0 : 1;
      });
    case ExprOp::Select:
      return pass([&](std::size_t i) {
        const bool decided = x[0].lo[0][i] == x[0].hi[0][i] && !marked(i);
        return !decided ? -1 : x[0].lo[0][i] != 0 ? 1 : 2;
      });
    case ExprOp::Mod:
      if (x[1].top == 0) return pass([&](std::size_t i) { return marked(i) ? -1 : 0; });
      break;
    case ExprOp::Floor:
    case ExprOp::Ceil:
    case ExprOp::Lt:
    case ExprOp::Le:
    case ExprOp::Eq:
    case ExprOp::Not:
    case ExprOp::And:
    case ExprOp::Or:
    case ExprOp::Random:  // constant over the box, or not known
      for (std::size_t i = 0; i < n; ++i) {
        rough[i] = value.lo[i] != value.hi[i] || marked(i);
        for (int c = 2; c <= 4; ++c) set(c, i, kZero);
      }
      return;
    default: break;
  }
  std::fill_n(rough, n, std::uint8_t(1));
  std::fill_n(high, 6 * kLanes, 0.0);
}

void LineProgram::jets(std::span<const double> lo, std::span<const double> hi, Jet* out) {
  using E = EnclosureLanes;
  double other[2 * kLanes];
  other_ = other;
  high_.resize(registers_ * 6 * kLanes), rough_.resize(registers_ * kLanes), affine_.resize(registers_);
  affine_[0] = 1;  // Param 0
  const std::size_t all = lo.size();
  for (std::size_t from = 0; from < all; from += kLanes) {
    const std::size_t n = std::min(kLanes, all - from);
    const E t = lanes(0);
    std::copy_n(lo.data() + from, n, t.lo);
    std::copy_n(hi.data() + from, n, t.hi);
    double step[kLanes];  // powers of two, so that the first coefficients over them are enclose's derivatives
    for (std::size_t i = 0; i < n; ++i) {
      int exponent = 0;
      std::frexp(t.hi[i] - t.lo[i], &exponent);
      step[i] = std::ldexp(1.0, exponent);
    }
    std::copy_n(step, n, t.dlo);
    std::copy_n(step, n, t.dhi);
    std::fill_n(t.mark, n, std::uint8_t(0));
    for (const Op& op : ops_) {
      enclose_op(op, n);
      raise_op(op, n);
    }
    for (std::size_t k = 0; k < outputs_.size(); ++k) {
      Jet* to = out + k * all + from;
      const Ref r = outputs_[k];
      if (r < 0) {
        const IntervalDual& box = constants_[std::size_t(~r)].box;
        const double none = box.v.may_be_nan || !std::isfinite(box.v.lo) || !std::isfinite(box.v.hi) ? kInf : 0;
        std::fill_n(to, n, Jet{box, none, none});
        continue;
      }
      const E x = lanes(r);
      const std::size_t at = std::size_t(r);
      const double* high = high_.data() + at * 6 * kLanes;
      for (std::size_t i = 0; i < n; ++i) {
        const auto most = [&](int c) {
          return std::max(std::abs(high[std::size_t(2 * c - 4) * kLanes + i]), std::abs(high[std::size_t(2 * c - 3) * kLanes + i]));
        };
        const bool known = std::isfinite(x.lo[i]) && std::isfinite(x.hi[i]) && std::isfinite(x.dlo[i]) && std::isfinite(x.dhi[i]) &&
                           !x.mark[i] && (affine_[at] || !rough_[at * kLanes + i]);
        to[i].e = {{x.lo[i], x.hi[i], (x.mark[i] & E::kValueJump) != 0, (x.mark[i] & E::kValueNan) != 0},
                   {x.dlo[i] / step[i], x.dhi[i] / step[i], (x.mark[i] & E::kSlopeJump) != 0, (x.mark[i] & E::kSlopeNan) != 0}};
        const double width = (t.hi[i] - t.lo[i]) / step[i], area = width * width;
        to[i].bend = !known ? kInf : affine_[at] ? 0 : most(2) * area;
        to[i].twist = !known ? kInf : affine_[at] ? 0 : most(4) * (area * area);
      }
    }
  }
  other_ = nullptr;
}

void LineProgram::knot_op(const Op& op, std::size_t n) {
  double *v = values_.data() + std::size_t(op.out) * kLanes, *d = slopes_.data() + std::size_t(op.out) * kLanes;
  double fixed[kMostOperands][kLanes];
  static constexpr double kNone[kLanes] = {};
  const double *x[kMostOperands], *dx[kMostOperands];
  for (int k = 0; k < op.count; ++k) {
    if (op.in[k] >= 0) {
      x[k] = values_.data() + std::size_t(op.in[k]) * kLanes, dx[k] = slopes_.data() + std::size_t(op.in[k]) * kLanes;
      continue;
    }
    std::fill_n(fixed[k], n, constants_[std::size_t(~op.in[k])].value);
    x[k] = fixed[k], dx[k] = kNone;
  }
  // The table's rules: a slope of 0 stays 0 whatever it is multiplied by.
  const auto times = [](double factor, double slope) { return slope == 0 ? 0 : factor * slope; };
  switch (op.op) {
    case ExprOp::Add:
      for (std::size_t i = 0; i < n; ++i) v[i] = x[0][i] + x[1][i], d[i] = dx[0][i] + dx[1][i];
      return;
    case ExprOp::Sub:
      for (std::size_t i = 0; i < n; ++i) v[i] = x[0][i] - x[1][i], d[i] = dx[0][i] - dx[1][i];
      return;
    case ExprOp::Neg:
      for (std::size_t i = 0; i < n; ++i) v[i] = -x[0][i], d[i] = -dx[0][i];
      return;
    case ExprOp::Mul:
      for (std::size_t i = 0; i < n; ++i)
        v[i] = x[0][i] * x[1][i], d[i] = times(x[1][i], dx[0][i]) + times(x[0][i], dx[1][i]);
      return;
    case ExprOp::Sin:
    case ExprOp::Cos: sine_knots(op.op == ExprOp::Sin, x[0], dx[0], v, d, n); return;
    default: break;
  }
  const DerivativeRule rule = op_row(op.op).derivative;
  const OpContext& ctx = op.context;
  for (std::size_t i = 0; i < n; ++i) {
    Dual a[kMostOperands];
    for (int k = 0; k < op.count; ++k) a[k].v = x[k][i], a[k].d[0] = dx[k][i];
    const Dual r = rule(a, ctx);
    v[i] = r.v, d[i] = r.d[0];
  }
}

void LineProgram::knots(std::span<const double> t, double* out) {
  slopes_.resize(registers_ * kLanes);
  for (std::size_t from = 0; from < t.size(); from += kLanes) {
    const std::size_t n = std::min(kLanes, t.size() - from);
    std::copy_n(t.data() + from, n, values_.data());
    std::fill_n(slopes_.data(), n, 1.0);
    for (const Op& op : ops_) knot_op(op, n);
    for (std::size_t k = 0; k < outputs_.size(); ++k) {
      double *to = out + k * t.size() + from, *slope = to + outputs_.size() * t.size();
      if (const Ref r = outputs_[k]; r >= 0) {
        std::copy_n(values_.data() + std::size_t(r) * kLanes, n, to);
        std::copy_n(slopes_.data() + std::size_t(r) * kLanes, n, slope);
      } else {
        std::fill_n(to, n, constants_[std::size_t(~r)].value);
        std::fill_n(slope, n, 0.0);
      }
    }
  }
}

}  // namespace palladion::eval
