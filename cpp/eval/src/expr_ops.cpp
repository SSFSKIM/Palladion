// The operation table: the CPU rules of each ExprOp (C1 FD4). See expr_ops.h.
//
// Value rules are the f64 semantics of ExprIR, and they are NumPy's where the
// tracer maps a NumPy function onto an op (IEEE arithmetic, C's libm, NaN-propagating
// minimum and maximum). NumPy leaves the sign of min/max over an equal pair of zeros
// to the host (x86 returns the second operand); the table fixes -0 below +0. Interval rules enclose what the value rules
// produce over a box: correctly rounded operations (+ - * / sqrt, floor, abs, min,
// max) are monotone under rounding, so their endpoint results bound every point's;
// libm results are widened outward by two ulps unless the operand is a point, which
// absorbs a non-monotone last bit.
#include "palladion/eval/expr_ops.h"

#include "palladion/eval/fields.h"
#include "palladion/eval/scales.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <utility>

namespace palladion::eval {

Interval Interval::point(double v) {
  if (std::isnan(v)) return nan();
  return {v, v, false, false};
}

bool Interval::contains(double v) const {
  if (std::isnan(v)) return may_be_nan;
  return lo <= v && v <= hi;
}

namespace {

// Every rule's value is the value rule's, bit for bit. Clang fuses sin(x) and cos(x)
// in one function into one sincos call, whose results differ from sin's and cos's in
// the last bit on Apple's libm; calling them through these keeps each call separate.
[[gnu::noinline]] double lsin(double x) { return std::sin(x); }
[[gnu::noinline]] double lcos(double x) { return std::cos(x); }

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kPi = 3.14159265358979323846;
constexpr double kU = 0x1p-24;   // f32 unit roundoff
constexpr double kTA = 0x1p-21;  // absolute error of a fast sin, cos or log

// ------------------------------------------------------------------ helpers

/// A tangent scaled by a derivative factor; a zero tangent stays zero.
double tmul(double factor, double tangent) { return tangent == 0 ? 0 : factor * tangent; }

Dual chain(const Dual& x, double v, double factor) {
  Dual o;
  o.v = v;
  for (int i = 0; i < kTangents; ++i) o.d[i] = tmul(factor, x.d[i]);
  return o;
}

double down(double v, int ulps = 2) {
  if (std::fabs(v) > 0x1p-1000 && std::fabs(v) < 0x1p1000)  // here the neighbours are the next bit patterns
    return std::bit_cast<double>(std::bit_cast<std::int64_t>(v) + (v > 0 ? -ulps : ulps));
  for (int i = 0; i < ulps && std::isfinite(v); ++i) v = std::nextafter(v, -kInf);
  return v;
}
double up(double v, int ulps = 2) {
  if (std::fabs(v) > 0x1p-1000 && std::fabs(v) < 0x1p1000)
    return std::bit_cast<double>(std::bit_cast<std::int64_t>(v) + (v > 0 ? ulps : -ulps));
  for (int i = 0; i < ulps && std::isfinite(v); ++i) v = std::nextafter(v, kInf);
  return v;
}

/// Ors the operands' marks into `r`.
Interval inherit(Interval r, std::initializer_list<Interval> xs) {
  for (const Interval& x : xs) {
    r.may_jump |= x.may_jump;
    r.may_be_nan |= x.may_be_nan;
  }
  return r;
}

/// The hull of the non-NaN values among `vs`; NaN among them marks may_be_nan.
Interval hull(std::initializer_list<double> vs) {
  Interval r{kInf, -kInf, false, false};
  for (double v : vs) {
    if (std::isnan(v)) {
      r.may_be_nan = true;
      continue;
    }
    r.lo = std::min(r.lo, v);
    r.hi = std::max(r.hi, v);
  }
  if (r.lo > r.hi) return Interval::nan();
  return r;
}

Interval join(const Interval& a, const Interval& b) {
  if (a.empty()) return inherit(b, {a});
  if (b.empty()) return inherit(a, {b});
  Interval r{std::min(a.lo, b.lo), std::max(a.hi, b.hi), false, false};
  return inherit(r, {a, b});
}

/// A zero endpoint stands for both signed zeros: an interval does not track the
/// sign of zero, so [0, 1] holds -0 as well as +0 (abs and products land on either),
/// and a rule that tells the zeros apart (division, atan2, pow) must see both.
template <class G>
void each_zero_sign(double v, G g) {
  g(v);
  if (v == 0) g(-v);
}

/// The hull of `f` at the given operand values, zeros taken with both signs.
template <class F>
Interval eval1(F f, std::initializer_list<double> as) {
  Interval r{kInf, -kInf, false, false};
  for (double a : as)
    each_zero_sign(a, [&](double p) {
      const double v = f(p);
      if (std::isnan(v)) {
        r.may_be_nan = true;
        return;
      }
      r.lo = std::min(r.lo, v);
      r.hi = std::max(r.hi, v);
    });
  if (r.lo > r.hi) return Interval::nan();
  return r;
}
template <class F>
Interval eval2(F f, std::initializer_list<double> as, std::initializer_list<double> bs) {
  Interval r{kInf, -kInf, false, false};
  for (double a : as)
    for (double b : bs)
      each_zero_sign(a, [&](double p) {
        each_zero_sign(b, [&](double q) {
          const double v = f(p, q);
          if (std::isnan(v)) {
            r.may_be_nan = true;
            return;
          }
          r.lo = std::min(r.lo, v);
          r.hi = std::max(r.hi, v);
        });
      });
  if (r.lo > r.hi) return Interval::nan();
  return r;
}

/// A libm result's enclosure: widened outward unless the operand was a point.
Interval libm(Interval r, bool exact) {
  if (exact || r.empty()) return r;
  r.lo = down(r.lo);
  r.hi = up(r.hi);
  return r;
}

/// A monotone unary function (either way): the hull of its endpoints' values.
template <class F>
Interval monotone(const Interval& a, F f, bool correctly_rounded) {
  if (a.empty()) return inherit(Interval::nan(), {a});
  return inherit(libm(eval1(f, {a.lo, a.hi}), correctly_rounded || a.is_point()), {a});
}

/// The four corners of a function monotone in each argument (or bilinear).
template <class F>
Interval corners(const Interval& a, const Interval& b, F f, bool correctly_rounded) {
  if (a.empty() || b.empty()) return inherit(Interval::nan(), {a, b});
  const bool exact = a.is_point() && b.is_point();
  return inherit(libm(eval2(f, {a.lo, a.hi}, {b.lo, b.hi}), correctly_rounded || exact), {a, b});
}

bool contains_zero(const Interval& a) { return !a.empty() && a.lo <= 0 && 0 <= a.hi; }
bool contains_inf(const Interval& a) { return !a.empty() && (a.lo == -kInf || a.hi == kInf); }

/// Whether some phase + k * period may lie in [lo, hi] (conservatively: rounding
/// in the division is absorbed by a relative margin).
bool hits(double lo, double hi, double phase, double period) {
  const double eps = 1e-12 * std::max({1.0, std::fabs(lo), std::fabs(hi)}) / period;
  return std::ceil((lo - phase) / period - eps) <= std::floor((hi - phase) / period + eps);
}

/// The f32 representation error of a value an f32 evaluator receives.
double representation(double v) {
  const float f = static_cast<float>(v);
  if (std::isnan(v)) return 0;
  return std::fabs(v - static_cast<double>(f));
}

/// No finite bound: a pole or a domain edge is within the operand's reach (see Err).
Err unbounded() {
  Err e;
  e.v = kInf;
  e.d.fill(kInf);
  e.unbounded = true;
  return e;
}

bool has_tangent(const Dual& a) {
  for (double d : a.d)
    if (d != 0) return true;
  return false;
}

/// Whether the f32 tangent may be nonzero: a zero f64 tangent with an error is not
/// a zero f32 tangent (cancellation leaves one behind).
bool may_vary(const Dual& a, const Err& e) {
  if (has_tangent(a)) return true;
  for (double d : e.d)
    if (d != 0) return true;
  return false;
}
/// Whether f32 holds exactly this value, with zero tangents.
bool exact(const Dual& a, const Err& e) { return e.v == 0 && !may_vary(a, e); }

/// Whether tangent `i` may be nonzero in f32 for any operand.
bool may_vary_at(int i, std::initializer_list<std::pair<const Dual*, const Err*>> operands) {
  for (const auto& [x, e] : operands)
    if (x->d[i] != 0 || e->d[i] != 0) return true;
  return false;
}

/// S5's unary error rule, made to hold beyond first order: r = f(a), r' = k(a) a'.
/// The caller passes the largest values over the operand's reach [a - ea, a + ea]
/// (the mean value theorem then bounds the differences, and no product of errors
/// is dropped): fp = max |f'|, kv = max |k|, kp = max |k'|; and the f32 path's own
/// errors in the value (ef) and in the factor (ek). The f32 tangent is
/// (k(a') + dk)(a'_d) rounded, so its error is at most
/// kp ea |a_d| + (kv + ek) ea_d + ek |a_d|, plus the rounding of the product.
/// An error that is zero propagates as zero through an infinite factor (sqrt at 0).
Err unary(const Dual& A, const Err& EA, const Dual& O, double fp, double ef, double kv, double kp, double ek) {
  Err e;
  e.v = tmul(fp, EA.v) + ef;
  for (int i = 0; i < kTangents; ++i) {
    const double err = tmul(std::fabs(kv) + ek, EA.d[i]) + tmul(tmul(kp, EA.v) + ek, std::fabs(A.d[i]));
    e.d[i] = err + kU * (std::fabs(O.d[i]) + err);
  }
  return e;
}

// ------------------------------------------------------------------ leaves

// A leaf's value is bound by the evaluator (the constant, the time, a slot, a
// parameter with its seed tangent, the loop's index or state) and passed as x[0].
double v_leaf(const double* x, const OpContext&) { return x[0]; }
Dual d_leaf(const Dual* x, const OpContext&) { return x[0]; }
Dual d_held(const Dual* x, const OpContext&) { return {x[0].v, {}}; }
Interval i_leaf(const Interval* x, const OpContext&) { return x[0]; }
/// Const, Time, Param, LoopIndex: rounded once into f32.
Err b_input(const Dual* x, const Err*, const Dual&, const OpContext&) { return Err{representation(x[0].v), {}}; }
/// LoopState, Loop's carry, LoopResult: the state's own error.
Err b_pass(const Dual*, const Err* e, const Dual&, const OpContext&) { return e[0]; }

// ------------------------------------------------------------------ arithmetic

double v_add(const double* x, const OpContext&) { return x[0] + x[1]; }
Dual d_add(const Dual* x, const OpContext&) {
  Dual o;
  o.v = x[0].v + x[1].v;
  for (int i = 0; i < kTangents; ++i) o.d[i] = x[0].d[i] + x[1].d[i];
  return o;
}
Interval i_add(const Interval* x, const OpContext&) {
  return corners(x[0], x[1], [](double a, double b) { return a + b; }, true);
}
Err b_addsub(const Dual*, const Err* e, const Dual& r, const OpContext&) {
  // The f32 sum is rounded once, at its own value: within the operands' errors of r.
  Err o;
  const double ev = e[0].v + e[1].v;
  o.v = ev + kU * (std::fabs(r.v) + ev);
  for (int i = 0; i < kTangents; ++i) {
    const double ed = e[0].d[i] + e[1].d[i];
    o.d[i] = ed + kU * (std::fabs(r.d[i]) + ed);
  }
  return o;
}

double v_sub(const double* x, const OpContext&) { return x[0] - x[1]; }
Dual d_sub(const Dual* x, const OpContext&) {
  Dual o;
  o.v = x[0].v - x[1].v;
  for (int i = 0; i < kTangents; ++i) o.d[i] = x[0].d[i] - x[1].d[i];
  return o;
}
Interval i_sub(const Interval* x, const OpContext&) {
  return corners(x[0], x[1], [](double a, double b) { return a - b; }, true);
}

double v_mul(const double* x, const OpContext&) { return x[0] * x[1]; }
Dual d_mul(const Dual* x, const OpContext&) {
  Dual o;
  o.v = x[0].v * x[1].v;
  for (int i = 0; i < kTangents; ++i) o.d[i] = tmul(x[1].v, x[0].d[i]) + tmul(x[0].v, x[1].d[i]);
  return o;
}
Interval i_mul(const Interval* x, const OpContext&) {
  Interval r = corners(x[0], x[1], [](double a, double b) { return a * b; }, true);
  // 0 * inf: NaN, at a corner or inside the box; a zero against the finite values
  // next to an infinite end is 0, which a corner that is NaN does not show.
  if ((contains_zero(x[0]) && contains_inf(x[1])) || (contains_inf(x[0]) && contains_zero(x[1]))) {
    r = join(r, Interval::point(0.0));
    r.may_be_nan = true;
  }
  return r;
}
Err b_mul(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  // (a + da)(b + db) - ab = b da + a db + da db: the joint term too, and roundings
  // at the f32 operands' magnitudes (|a| + ea, |b| + eb).
  const Dual &A = x[0], &B = x[1];
  const Err &EA = e[0], &EB = e[1];
  const double ma = std::fabs(A.v) + EA.v, mb = std::fabs(B.v) + EB.v;
  Err o;
  o.v = std::fabs(B.v) * EA.v + std::fabs(A.v) * EB.v + EA.v * EB.v + kU * ma * mb;
  for (int i = 0; i < kTangents; ++i) {
    // r' = a' b + a b': each product's error with its joint term, each product's
    // rounding, and the sum's.
    const double lin = mb * EA.d[i] + std::fabs(A.d[i]) * EB.v + ma * EB.d[i] + std::fabs(B.d[i]) * EA.v;
    const double products = mb * (std::fabs(A.d[i]) + EA.d[i]) + ma * (std::fabs(B.d[i]) + EB.d[i]);
    const double err = lin + kU * products;
    o.d[i] = err + kU * (std::fabs(r.d[i]) + err);
  }
  return o;
}

double v_div(const double* x, const OpContext&) { return x[0] / x[1]; }
Dual d_div(const Dual* x, const OpContext&) {
  Dual o;
  o.v = x[0].v / x[1].v;
  for (int i = 0; i < kTangents; ++i) {
    const double num = x[0].d[i] - tmul(o.v, x[1].d[i]);
    o.d[i] = num == 0 ? 0 : num / x[1].v;
  }
  return o;
}
Interval i_div(const Interval* x, const OpContext&) {
  const Interval &a = x[0], &b = x[1];
  if (a.empty() || b.empty()) return inherit(Interval::nan(), {a, b});
  if (a.is_point() && b.is_point()) return inherit(eval2([](double p, double q) { return p / q; }, {a.lo}, {b.lo}), {a, b});
  if (contains_zero(b)) {
    if (a.is_point() && a.lo == 0) {  // 0 / b: a signed zero, or NaN at b = 0
      Interval r = Interval::of(-0.0, 0.0);
      r.may_be_nan = true;
      return inherit(r, {a, b});
    }
    Interval r = Interval::of(-kInf, kInf);
    r.may_jump = true;  // the pole at b = 0
    r.may_be_nan = contains_zero(a) || contains_inf(a);
    return inherit(r, {a, b});
  }
  Interval r = corners(a, b, [](double p, double q) { return p / q; }, true);
  // inf / inf: NaN at a corner; the finite values next to an infinite end over an
  // infinite denominator are zeros, which a corner that is NaN does not show.
  if (contains_inf(a) && contains_inf(b)) {
    r = join(r, Interval::of(-0.0, 0.0));
    r.may_be_nan = true;
  }
  return r;
}
Err b_div(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  const Dual& B = x[1];
  const Err &EA = e[0], &EB = e[1];
  if (EB.v >= std::fabs(B.v)) return unbounded();  // the denominator may reach zero: the pole
  // |a'/b' - a/b| <= (|a' - a| + |q| |b' - b|) / |b'|, with |b'| >= |b| - EB.
  const double q = r.v, bi = 1.0 / (std::fabs(B.v) - EB.v);
  Err o;
  const double lin = (EA.v + std::fabs(q) * EB.v) * bi;
  o.v = lin + 3 * kU * (std::fabs(q) + lin);
  for (int i = 0; i < kTangents; ++i) {
    // r' = (a' - q b') / b. The numerator's error: ea' + |q' - q| |b'_d| + |q| eb',
    // with |b'_d| <= |b_d| + eb'; then 1/b' against 1/b moves r' by |r'| eb bi.
    const double num = EA.d[i] + o.v * (std::fabs(B.d[i]) + EB.d[i]) + std::fabs(q) * EB.d[i];
    const double err = num * bi + std::fabs(r.d[i]) * EB.v * bi +
                       kU * (std::fabs(q) + o.v) * (std::fabs(B.d[i]) + EB.d[i]) * bi;
    o.d[i] = err + 4 * kU * (std::fabs(r.d[i]) + err);
  }
  return o;
}

double v_neg(const double* x, const OpContext&) { return -x[0]; }
Dual d_neg(const Dual* x, const OpContext&) {
  Dual o;
  o.v = -x[0].v;
  for (int i = 0; i < kTangents; ++i) o.d[i] = -x[0].d[i];
  return o;
}
Interval i_neg(const Interval* x, const OpContext&) {
  if (x[0].empty()) return x[0];
  Interval r = x[0];
  r.lo = -x[0].hi;
  r.hi = -x[0].lo;
  return r;
}
Err b_same(const Dual*, const Err* e, const Dual&, const OpContext&) { return e[0]; }

double v_pow(const double* x, const OpContext&) { return std::pow(x[0], x[1]); }
Dual d_pow(const Dual* x, const OpContext&) {
  const Dual &a = x[0], &b = x[1];
  Dual o;
  o.v = std::pow(a.v, b.v);
  // r' = b a^(b-1) a' + a^b ln(a) b'; each term only where its tangent is nonzero.
  // Where b = 0, a^b is 1 for every a; where a^b = 0 (a = 0, b > 0), it is 0 for
  // every b near: those factors are 0, not 0 * inf.
  const double ka = b.v == 0 ? 0.0 : b.v * std::pow(a.v, b.v - 1.0);
  const double kb = o.v == 0 ? 0.0 : o.v * std::log(a.v);
  for (int i = 0; i < kTangents; ++i) o.d[i] = tmul(ka, a.d[i]) + tmul(kb, b.d[i]);
  return o;
}
/// pow over the operands' non-NaN values.
Interval pow_values(const Interval& a, const Interval& b) {
  auto f = [](double p, double q) { return std::pow(p, q); };
  if (a.empty() || b.empty()) return {Interval::kNaN, Interval::kNaN, false, false};  // no pair of values
  if (a.is_point() && b.is_point()) return inherit(eval2(f, {a.lo}, {b.lo}), {a, b});
  if (b.is_point() && std::nearbyint(b.lo) == b.lo && std::fabs(b.lo) <= 0x1p53) {
    const double n = b.lo;
    if (n == 0) return inherit(Interval::point(1.0), {a, b});
    const bool even = std::fmod(n, 2.0) == 0;
    if (!contains_zero(a)) return inherit(libm(hull({f(a.lo, n), f(a.hi, n)}), false), {a, b});
    Interval r;
    if (n > 0) {
      r = even ? Interval::of(0.0, std::max(f(a.lo, n), f(a.hi, n))) : hull({f(a.lo, n), f(a.hi, n)});
      r = libm(r, false);
      if (even) r.lo = 0.0;
    } else {
      r = even ? Interval::of(down(std::min(f(a.lo, n), f(a.hi, n))), kInf) : Interval::of(-kInf, kInf);
      r.may_jump = true;  // the pole at 0
    }
    return inherit(r, {a, b});
  }
  if (a.lo < 0 && b.is_point() && std::isfinite(b.lo) && std::nearbyint(b.lo) != b.lo) {
    // A fixed non-integer exponent has no real value at a finite negative base:
    // undefined there, the non-negative part's values elsewhere, and pow(-inf, b)
    // (C99 F.9.4.4: +0 below a zero exponent, +inf above) when -inf is a base.
    Interval r = a.hi < 0 ? Interval::nan() : pow_values(Interval::of(0.0, a.hi), b);
    if (a.lo == -kInf) r = join(r, Interval::point(b.lo < 0 ? 0.0 : kInf));
    r.may_be_nan = true;
    return inherit(r, {a, b});
  }
  if (a.lo < 0) {
    // A negative base under a varying exponent is defined only where it is an
    // integer: anything may happen.
    Interval r = Interval::of(-kInf, kInf);
    r.may_jump = r.may_be_nan = true;
    return inherit(r, {a, b});
  }
  // a >= 0: monotone in a for fixed b, and in b for fixed a, so the corners bound it
  // (a zero corner taken with both signs: pow(-0, -1) is -inf).
  Interval r = corners(a, b, f, false);
  if (contains_zero(a) && b.lo <= 0) r.may_jump = true;  // 0^b jumps at b = 0 and has a pole below
  // pow(-0, b) is -inf at a negative odd b inside the range, not at its corners.
  if (contains_zero(a) && b.lo <= -1) r = join(r, Interval::point(-kInf));
  return r;
}
Interval i_pow(const Interval* x, const OpContext&) {
  Interval a = x[0], b = x[1];
  // NaN operands (C99 F.9.4.4): pow(NaN, +-0) = 1 and pow(1, NaN) = 1; any other
  // pair with a NaN is NaN.
  const bool b_nonzero = !b.empty() && !(b.lo == 0 && b.hi == 0);
  const bool a_not_one = !a.empty() && !(a.lo == 1 && a.hi == 1);
  const bool one = (a.may_be_nan && contains_zero(b)) || (b.may_be_nan && a.contains(1.0));
  const bool nan = (a.may_be_nan && (b_nonzero || b.may_be_nan)) || (b.may_be_nan && (a_not_one || a.may_be_nan));
  a.may_be_nan = b.may_be_nan = false;
  Interval r = pow_values(a, b);
  if (one) r = join(r, Interval::point(1.0));
  r.may_be_nan |= nan;
  return r;
}
Err b_pow(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  // As exp(y), y = b ln|a| (S5's exp and log models), bounded over the operands'
  // reach rather than linearized: |y' - y| <= ey, so |r' - r| <= |r| (e^ey - 1).
  const Dual &A = x[0], &B = x[1];
  const Err &EA = e[0], &EB = e[1];
  if (B.v == 0 && exact(B, EB)) return {};  // a^0 = 1 for every a
  if (A.v == 0 && exact(A, EA) && B.v - EB.v > 0) return {};  // 0^b = 0 for every b > 0
  if (std::fabs(A.v) <= EA.v) return unbounded();  // the base may reach zero: log's pole
  if (A.v < 0 && (EB.v > 0 || may_vary(B, EB))) return unbounded();  // a negative base needs an exact integer exponent
  const double aa = std::fabs(A.v), low = aa - EA.v, la = std::log(aa), ar = std::fabs(r.v);
  const double dl = EA.v / low;                      // |ln|a'| - ln|a||
  const double lm = std::fabs(la) + dl;              // max |ln|a'||
  const double bm = std::fabs(B.v) + EB.v;           // max |b'|
  const double ey = std::fabs(B.v) * dl + EB.v * lm;  // |y' - y|
  const double ym = std::fabs(B.v * la) + ey;        // max |y'|
  // The fast path's own relative error: ln's absolute error scaled by b, exp's.
  const double own = bm * (kTA + 3 * kU * lm) + kU * ym + kU * (2 + 1.2 * ym);
  const double rel = std::expm1(ey) + own * std::exp(ey);  // |r' - r| / |r|, rounding included
  Err o;
  o.v = ar * rel;
  for (int i = 0; i < kTangents; ++i) {
    if (!may_vary_at(i, {{&A, &EA}, {&B, &EB}})) continue;  // zero in f64 and in f32
    // r' = r g, g = b a_d / a + b_d ln|a|; |g' - g| over the reach:
    const double g = std::fabs(B.v * A.d[i] / A.v) + std::fabs(B.d[i] * la);
    const double eg = (EB.v * (std::fabs(A.d[i]) + EA.d[i]) + std::fabs(B.v) * EA.d[i]) / low +
                      std::fabs(B.v * A.d[i]) * EA.v / (aa * low) + EB.d[i] * lm + std::fabs(B.d[i]) * dl;
    const double err = ar * rel * (g + eg) + ar * eg;
    o.d[i] = err + 2 * kU * (std::fabs(r.d[i]) + err);
  }
  return o;
}

// ------------------------------------------------------------------ elementary functions

double sin_cos_abs_error(double a) { return kTA * std::max(1.0, std::fabs(a) / kPi) + 2 * kU; }

Interval trig(const Interval& a, bool is_sin) {
  auto f = [is_sin](double v) { return is_sin ? lsin(v) : lcos(v); };
  if (a.empty()) return inherit(Interval::nan(), {a});
  if (a.is_point()) return inherit(eval1(f, {a.lo}), {a});
  Interval r = Interval::of(-1, 1);
  if (!std::isfinite(a.lo) || !std::isfinite(a.hi)) {
    r.may_be_nan = true;
  } else if (a.hi - a.lo < 2 * kPi && std::max(std::fabs(a.lo), std::fabs(a.hi)) < 0x1p40) {
    r = libm(hull({f(a.lo), f(a.hi)}), false);
    r.lo = std::max(r.lo, -1.0);
    r.hi = std::min(r.hi, 1.0);
    if (hits(a.lo, a.hi, is_sin ? kPi / 2 : 0.0, 2 * kPi)) r.hi = 1;
    if (hits(a.lo, a.hi, is_sin ? -kPi / 2 : kPi, 2 * kPi)) r.lo = -1;
  }
  return inherit(r, {a});
}

double v_sin(const double* x, const OpContext&) { return lsin(x[0]); }
Dual d_sin(const Dual* x, const OpContext&) { return chain(x[0], lsin(x[0].v), lcos(x[0].v)); }
Interval i_sin(const Interval* x, const OpContext&) { return trig(x[0], true); }
/// sin and cos are 1-Lipschitz, so over the reach |sin| <= |sin a| + ea (and cos).
Err b_sin(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  const double a = x[0].v, ea = e[0].v, ta = sin_cos_abs_error(std::fabs(a) + ea);
  const double sm = std::min(1.0, std::fabs(lsin(a)) + ea), cm = std::min(1.0, std::fabs(lcos(a)) + ea);
  return unary(x[0], e[0], r, cm, ta, cm, sm, ta);
}

double v_cos(const double* x, const OpContext&) { return lcos(x[0]); }
Dual d_cos(const Dual* x, const OpContext&) { return chain(x[0], lcos(x[0].v), -lsin(x[0].v)); }
Interval i_cos(const Interval* x, const OpContext&) { return trig(x[0], false); }
Err b_cos(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  const double a = x[0].v, ea = e[0].v, ta = sin_cos_abs_error(std::fabs(a) + ea);
  const double sm = std::min(1.0, std::fabs(lsin(a)) + ea), cm = std::min(1.0, std::fabs(lcos(a)) + ea);
  return unary(x[0], e[0], r, sm, ta, sm, cm, ta);
}

double v_tan(const double* x, const OpContext&) { return std::tan(x[0]); }
Dual d_tan(const Dual* x, const OpContext&) {
  const double t = std::tan(x[0].v);
  return chain(x[0], t, 1.0 + t * t);
}
Interval i_tan(const Interval* x, const OpContext&) {
  const Interval& a = x[0];
  if (a.empty()) return inherit(Interval::nan(), {a});
  if (a.is_point()) return inherit(eval1([](double v) { return std::tan(v); }, {a.lo}), {a});
  if (!std::isfinite(a.lo) || !std::isfinite(a.hi) || a.hi - a.lo >= kPi ||
      std::max(std::fabs(a.lo), std::fabs(a.hi)) >= 0x1p40 || hits(a.lo, a.hi, kPi / 2, kPi)) {
    Interval r = Interval::of(-kInf, kInf);
    r.may_jump = true;  // a pole
    r.may_be_nan = !std::isfinite(a.lo) || !std::isfinite(a.hi);
    return inherit(r, {a});
  }
  return monotone(a, [](double v) { return std::tan(v); }, false);
}
Err b_tan(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  const double a = x[0].v, ea = e[0].v;
  if (!std::isfinite(a) || hits(a - ea, a + ea, kPi / 2, kPi)) return unbounded();  // a pole within reach
  // sec^2 is convex between poles: its largest value within reach is at an end.
  const double t = r.v, tl = std::tan(a - ea), th = std::tan(a + ea);
  const double k = 1 + std::max({t * t, tl * tl, th * th}), tm = std::sqrt(k - 1);
  const double ta = kTA * std::max(1.0, (std::fabs(a) + ea) / kPi);
  // tan = sin / cos: their errors over the least |cos| within reach, 1 / sqrt(k).
  const double et = (ta + tm * ta) * std::sqrt(k) + 4 * kU * tm;
  return unary(x[0], e[0], r, k, et, k, 2 * tm * k, 2 * tm * et + 2 * kU * k);
}

/// Inverse trigonometric functions: an assumed fast path of 2^-21 absolute + 3 ulp.
double inverse_trig_error(double r) { return kTA + 3 * kU * std::fabs(r); }

Interval inverse_sine(const Interval& a, bool is_asin) {
  if (a.empty()) return inherit(Interval::nan(), {a});
  if (a.hi < -1 || a.lo > 1) return inherit(Interval::nan(), {a});
  Interval c = a;
  if (a.lo < -1 || a.hi > 1) {
    c.lo = std::max(a.lo, -1.0);
    c.hi = std::min(a.hi, 1.0);
    c.may_be_nan = true;
  }
  return is_asin ? monotone(c, [](double v) { return std::asin(v); }, false)
                 : monotone(c, [](double v) { return std::acos(v); }, false);
}

double v_asin(const double* x, const OpContext&) { return std::asin(x[0]); }
Dual d_asin(const Dual* x, const OpContext&) {
  return chain(x[0], std::asin(x[0].v), 1.0 / std::sqrt(1.0 - x[0].v * x[0].v));
}
Interval i_asin(const Interval* x, const OpContext&) { return inverse_sine(x[0], true); }
/// asin and acos: the slope 1/sqrt(1 - a^2) at the end of the operand's reach;
/// none at +-1, the domain's edge and an infinite slope.
Err inverse_sine_bound(const Dual* x, const Err* e, const Dual& r) {
  const double m = std::fabs(x[0].v) + e[0].v;
  if (!(m < 1)) return unbounded();
  const double k = 1.0 / std::sqrt(1.0 - m * m);
  return unary(x[0], e[0], r, k, inverse_trig_error(std::fabs(r.v) + k * e[0].v), k, m * k * k * k, 4 * kU * k);
}
Err b_asin(const Dual* x, const Err* e, const Dual& r, const OpContext&) { return inverse_sine_bound(x, e, r); }

double v_acos(const double* x, const OpContext&) { return std::acos(x[0]); }
Dual d_acos(const Dual* x, const OpContext&) {
  return chain(x[0], std::acos(x[0].v), -1.0 / std::sqrt(1.0 - x[0].v * x[0].v));
}
Interval i_acos(const Interval* x, const OpContext&) { return inverse_sine(x[0], false); }
Err b_acos(const Dual* x, const Err* e, const Dual& r, const OpContext&) { return inverse_sine_bound(x, e, r); }

double v_atan(const double* x, const OpContext&) { return std::atan(x[0]); }
Dual d_atan(const Dual* x, const OpContext&) {
  return chain(x[0], std::atan(x[0].v), 1.0 / (1.0 + x[0].v * x[0].v));
}
Interval i_atan(const Interval* x, const OpContext&) {
  return monotone(x[0], [](double v) { return std::atan(v); }, false);
}
Err b_atan(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  // k = 1 / (1 + x^2) is largest at the least |x| within reach; |k'| = 2|x| k^2
  // never exceeds 3 sqrt(3) / 8 < 0.65.
  const double lo = std::max(std::fabs(x[0].v) - e[0].v, 0.0), hi = std::fabs(x[0].v) + e[0].v;
  const double k = 1.0 / (1.0 + lo * lo), kp = std::min(0.65, 2 * hi * k * k);
  const double lost = 1.0 / (1.0 + hi * hi) < 0x1p-126 ? k : 0;  // flushed to zero, or 1 + x^2 past f32's range
  return unary(x[0], e[0], r, k, inverse_trig_error(std::fabs(r.v) + k * e[0].v), k, kp, 3 * kU * k + lost);
}

double v_atan2(const double* x, const OpContext&) { return std::atan2(x[0], x[1]); }
Dual d_atan2(const Dual* x, const OpContext&) {
  const Dual &y = x[0], &xx = x[1];
  Dual o;
  o.v = std::atan2(y.v, xx.v);
  const double s = xx.v * xx.v + y.v * y.v;
  for (int i = 0; i < kTangents; ++i) {
    const double num = tmul(xx.v, y.d[i]) - tmul(y.v, xx.d[i]);
    o.d[i] = num == 0 ? 0 : num / s;
  }
  return o;
}
Interval i_atan2(const Interval* x, const OpContext&) {
  const Interval &y = x[0], &xx = x[1];
  if (y.empty() || xx.empty()) return inherit(Interval::nan(), {y, xx});
  if (y.is_point() && xx.is_point())
    return inherit(eval2([](double p, double q) { return std::atan2(p, q); }, {y.lo}, {xx.lo}), {y, xx});
  const double pi = std::atan2(0.0, -1.0);
  if (contains_zero(y) && (xx.lo < 0 || contains_zero(xx))) {
    // The box holds the origin or crosses the cut along the negative x axis.
    Interval r = Interval::of(-pi, pi);
    r.may_jump = true;
    return inherit(r, {y, xx});
  }
  Interval r = corners(y, xx, [](double p, double q) { return std::atan2(p, q); }, false);
  r.lo = std::max(r.lo, -pi);
  r.hi = std::min(r.hi, pi);
  return r;
}
Err b_atan2(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  const Dual &Y = x[0], &X = x[1];
  const Err &EY = e[0], &EX = e[1];
  if (std::fabs(X.v) <= EX.v && std::fabs(Y.v) <= EY.v) return unbounded();  // the origin within reach
  // The value's slope over the reach: |x'| |dy| + |y'| |dx| over the least x'^2 + y'^2.
  const double gx = std::max(std::fabs(X.v) - EX.v, 0.0), gy = std::max(std::fabs(Y.v) - EY.v, 0.0);
  Err o;
  o.v = ((std::fabs(X.v) + EX.v) * EY.v + (std::fabs(Y.v) + EY.v) * EX.v) / (gx * gx + gy * gy) +
        inverse_trig_error(r.v);
  // The cut along the negative x axis: y may change sign where x may be negative, and -0 has none in f32 (f32.h).
  if ((EY.v > 0 || std::signbit(Y.v)) && std::fabs(Y.v) <= EY.v && X.v - EX.v < 0) o.v += 2 * kPi;
  // r' = (x y_d - y x_d) / s over s' >= the least s within reach, the products'
  // joint terms and roundings at the f32 operands' magnitudes included. f32 forms
  // s from two squares, each of which may be flushed to zero (or held subnormal)
  // where its least value is below FLT_MIN: such a square counts as zero in the
  // least s, and its whole value (at most FLT_MIN) as error.
  const double sx = gx * gx, sy = gy * gy, mx = std::fabs(X.v) + EX.v, my = std::fabs(Y.v) + EY.v;
  const bool flush_x = sx < 0x1p-126, flush_y = sy < 0x1p-126;
  const double smin = (flush_x ? 0.0 : sx) + (flush_y ? 0.0 : sy);
  const double es = 2 * std::fabs(X.v) * EX.v + EX.v * EX.v + 2 * std::fabs(Y.v) * EY.v + EY.v * EY.v +
                    2 * kU * (mx * mx + my * my) + (flush_x ? 0x1p-126 : 0.0) + (flush_y ? 0x1p-126 : 0.0);
  for (int i = 0; i < kTangents; ++i) {
    if (!may_vary_at(i, {{&X, &EX}, {&Y, &EY}})) continue;  // zero in f64 and in f32
    // Where s may leave f32's normal range (underflow, flushed or subnormal, or
    // overflow), its tangent has no finite bound.
    if (smin < 0x1p-126 || mx * mx + my * my > 0x1.fffffep127) return unbounded();
    const double en = (std::fabs(Y.d[i]) + EY.d[i]) * EX.v + std::fabs(X.v) * EY.d[i] +
                      (std::fabs(X.d[i]) + EX.d[i]) * EY.v + std::fabs(Y.v) * EX.d[i] +
                      kU * (mx * (std::fabs(Y.d[i]) + EY.d[i]) + my * (std::fabs(X.d[i]) + EX.d[i]));
    const double err = en / smin + std::fabs(r.d[i]) * es / smin;
    o.d[i] = err + 2 * kU * (std::fabs(r.d[i]) + err);
  }
  return o;
}

/// exp's error model (S5): (2 + 1.2 |x|) ulp of the result.
double exp_error(double a, double r) { return std::fabs(r) * kU * (2 + 1.2 * std::fabs(a)); }

double v_sinh(const double* x, const OpContext&) { return std::sinh(x[0]); }
Dual d_sinh(const Dual* x, const OpContext&) { return chain(x[0], std::sinh(x[0].v), std::cosh(x[0].v)); }
Interval i_sinh(const Interval* x, const OpContext&) {
  return monotone(x[0], [](double v) { return std::sinh(v); }, false);
}
/// sinh, cosh: |sinh| and cosh grow with |x|, so their largest values within reach
/// are at |a| + ea.
Err b_sinh(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  const double m = std::fabs(x[0].v) + e[0].v, c = std::cosh(m), s = std::sinh(m);
  const double ef = exp_error(m, c) + kU * s;
  return unary(x[0], e[0], r, c, ef, c, s, ef);
}

double v_cosh(const double* x, const OpContext&) { return std::cosh(x[0]); }
Dual d_cosh(const Dual* x, const OpContext&) { return chain(x[0], std::cosh(x[0].v), std::sinh(x[0].v)); }
Interval i_cosh(const Interval* x, const OpContext&) {
  const Interval& a = x[0];
  if (!a.empty() && !a.is_point() && a.lo < 0 && 0 < a.hi) {
    Interval r = Interval::of(1.0, up(std::max(std::cosh(a.lo), std::cosh(a.hi))));
    return inherit(r, {a});
  }
  return monotone(a, [](double v) { return std::cosh(v); }, false);
}
Err b_cosh(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  const double m = std::fabs(x[0].v) + e[0].v, c = std::cosh(m), s = std::sinh(m);
  const double ef = exp_error(m, c) + kU * c;
  return unary(x[0], e[0], r, s, ef, s, c, ef);
}

double v_tanh(const double* x, const OpContext&) { return std::tanh(x[0]); }
Dual d_tanh(const Dual* x, const OpContext&) {
  const double t = std::tanh(x[0].v);
  return chain(x[0], t, 1.0 - t * t);
}
Interval i_tanh(const Interval* x, const OpContext&) {
  return monotone(x[0], [](double v) { return std::tanh(v); }, false);
}
Err b_tanh(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  // k = 1 - tanh^2 is largest at the least |x| within reach; |k'| = 2|t| k never
  // exceeds 4 / (3 sqrt(3)) < 0.77.
  const double lo = std::max(std::fabs(x[0].v) - e[0].v, 0.0), m = std::fabs(x[0].v) + e[0].v;
  const double tl = std::tanh(lo), tm = std::tanh(m), k = 1 - tl * tl;
  const double ef = kU * (3 * tm + (2 + 2.4 * m) * k);
  return unary(x[0], e[0], r, k, ef, k, std::min(0.77, 2 * tm * k), ef * 2 * tm + 2 * kU * k);
}

double v_exp(const double* x, const OpContext&) { return std::exp(x[0]); }
Dual d_exp(const Dual* x, const OpContext&) {
  const double v = std::exp(x[0].v);
  return chain(x[0], v, v);
}
Interval i_exp(const Interval* x, const OpContext&) {
  return monotone(x[0], [](double v) { return std::exp(v); }, false);
}
Err b_exp(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  const double v = std::exp(x[0].v + e[0].v);  // the largest value within reach
  const double ee = exp_error(std::fabs(x[0].v) + e[0].v, v);
  return unary(x[0], e[0], r, v, ee, v, v, ee);
}

double v_log(const double* x, const OpContext&) { return std::log(x[0]); }
Dual d_log(const Dual* x, const OpContext&) { return chain(x[0], std::log(x[0].v), 1.0 / x[0].v); }
Interval i_log(const Interval* x, const OpContext&) {
  const Interval& a = x[0];
  if (a.empty() || a.hi < 0) return inherit(Interval::nan(), {a});
  Interval c = a;
  if (a.lo < 0) {
    c.lo = 0.0;
    c.may_be_nan = true;
  }
  return monotone(c, [](double v) { return std::log(v); }, false);
}
Err b_log(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  if (e[0].v >= x[0].v) return unbounded();  // zero within reach: the pole
  const double ia = 1.0 / (x[0].v - e[0].v);  // the steepest slope within reach
  return unary(x[0], e[0], r, ia, kTA + 3 * kU * (std::fabs(r.v) + ia * e[0].v), ia, ia * ia, 3 * kU * ia);
}

double v_sqrt(const double* x, const OpContext&) { return std::sqrt(x[0]); }
Dual d_sqrt(const Dual* x, const OpContext&) {
  const double s = std::sqrt(x[0].v);
  return chain(x[0], s, 0.5 / s);
}
Interval i_sqrt(const Interval* x, const OpContext&) {
  const Interval& a = x[0];
  if (a.empty() || a.hi < 0) return inherit(Interval::nan(), {a});
  Interval c = a;
  if (a.lo < 0) {
    c.lo = 0.0;
    c.may_be_nan = true;
  }
  return monotone(c, [](double v) { return std::sqrt(v); }, true);
}
Err b_sqrt(const Dual* x, const Err* e, const Dual& r, const OpContext&) {
  const double a = x[0].v, ea = e[0].v;
  // Below zero within reach (NaN), or at zero with a tangent (an infinite slope).
  if (a < ea || (a <= ea && may_vary(x[0], e[0]))) return unbounded();
  // |sqrt(a') - sqrt(a)| = |a' - a| / (sqrt(a') + sqrt(a)), with a' >= a - ea.
  const double s = r.v, low = std::sqrt(a - ea), k = 0.5 / low;
  return unary(x[0], e[0], r, 1.0 / (low + s), 3 * kU * std::sqrt(a + ea), k, k / (2 * (a - ea)), 4 * kU * k);
}

// ------------------------------------------------------------------ piecewise (decisions)

double relative(double margin, std::initializer_list<double> scale) {
  double s = 1.0;
  for (double v : scale) s = std::max(s, std::fabs(v));
  return margin / s;
}

Decision c_abs(const double* x) { return {std::signbit(x[0]) ? 1 : 0, std::fabs(x[0])}; }
double v_abs(const double* x, const OpContext& n) {
  if (n.side < 0 || n.side == c_abs(x).side) return std::fabs(x[0]);
  return n.side == 1 ? -x[0] : x[0];
}
Dual d_abs(const Dual* x, const OpContext& n) {
  const int side = n.side < 0 ? (std::signbit(x[0].v) ? 1 : 0) : n.side;
  Dual o = x[0];
  o.v = v_abs(&x[0].v, n);
  if (side == 1)
    for (double& d : o.d) d = -d;
  return o;
}
Err b_abs(const Dual* x, const Err* e, const Dual&, const OpContext&) {
  Err o = e[0];
  // The sign may differ in f32 (a zero's included): the tangent may flip.
  if (std::fabs(x[0].v) <= e[0].v)
    for (int i = 0; i < kTangents; ++i) o.d[i] += 2 * std::fabs(x[0].d[i]);
  return o;
}
Interval i_abs(const Interval* x, const OpContext&) {
  const Interval& a = x[0];
  if (a.empty()) return a;
  Interval r = a;
  if (a.lo >= 0) {
    r.lo = std::fabs(a.lo);  // abs(-0.0) is +0
    return r;
  }
  if (a.hi <= 0) {
    r.lo = -a.hi;
    r.hi = -a.lo;
    return r;
  }
  r.lo = 0;
  r.hi = std::max(-a.lo, a.hi);
  return r;
}

Decision c_floor(const double* x) {
  const double r = std::nearbyint(x[0]);
  return {x[0] >= r ? 1 : 0, relative(std::fabs(x[0] - r), {x[0]})};
}
// A forced side that is the natural one gives the natural value bit for bit (-0.0 included).
double v_floor(const double* x, const OpContext& n) {
  if (n.side < 0 || n.side == c_floor(x).side) return std::floor(x[0]);
  const double r = std::nearbyint(x[0]);
  return n.side == 1 ? r : r - 1.0;
}
Dual d_floor(const Dual* x, const OpContext& n) { return Dual{v_floor(&x[0].v, n), {}}; }
Interval i_floor(const Interval* x, const OpContext&) {
  const Interval& a = x[0];
  if (a.empty()) return a;
  Interval r = a;
  r.lo = std::floor(a.lo);
  r.hi = std::floor(a.hi);
  if (r.lo != r.hi) r.may_jump = true;
  return r;
}
Decision c_ceil(const double* x) {
  const double r = std::nearbyint(x[0]);
  return {x[0] <= r ? 0 : 1, relative(std::fabs(x[0] - r), {x[0]})};
}
double v_ceil(const double* x, const OpContext& n) {
  if (n.side < 0 || n.side == c_ceil(x).side) return std::ceil(x[0]);
  const double r = std::nearbyint(x[0]);
  return n.side == 0 ? r : r + 1.0;
}
Dual d_ceil(const Dual* x, const OpContext& n) { return Dual{v_ceil(&x[0].v, n), {}}; }
Interval i_ceil(const Interval* x, const OpContext&) {
  const Interval& a = x[0];
  if (a.empty()) return a;
  Interval r = a;
  r.lo = std::ceil(a.lo);
  r.hi = std::ceil(a.hi);
  if (r.lo != r.hi) r.may_jump = true;
  return r;
}
/// Floor and ceil: exact, unless the operand's error reaches an integer, where the
/// f32 result may land up to floor(error) + 1 away.
Err b_step(const Dual* x, const Err* e, const Dual&, const OpContext&) {
  Err o;
  const double a = x[0].v, ea = e[0].v;
  if (ea > 0 && std::fabs(a - std::nearbyint(a)) <= ea) o.v = std::floor(ea) + 1;
  return o;
}

// Mod: Python's % on floats, which is NumPy's np.mod (CPython's float_rem, NumPy's
// npy_divmod): C's fmod, which is exact (the remainder of the truncated quotient, always
// representable), then the divisor added where the remainder's sign is not the
// divisor's, a sum rounded once that can equal the divisor (-1e-20 mod 1 is 1); a zero
// result takes the divisor's sign. A zero divisor gives fmod's NaN, as
// NumPy does (Python raises); an infinite divisor gives the dividend, or the divisor
// where their signs differ; an infinite dividend gives NaN.
//
// What V6 (the digits of a number that follows a value) relies on: for finite a >= 0 and
// a positive b, both integer-valued below 2^53, the result is the exact remainder in
// [0, b), as fmod's: the sign step never runs there. This is never computed as
// a - b * floor(a / b) in floating point, which rounds where the quotient is large
// (op_table_test's grid holds operands where that form gives another answer).
double mod_natural(double a, double b) {
  double m = std::fmod(a, b);
  if (m != 0) {
    if ((b < 0) != (m < 0)) m += b;
  } else {
    m = std::copysign(0.0, b);
  }
  return m;
}
/// Mod's sides at a point: 1 is the value nearer zero (just past the nearest multiple of
/// b), 0 the value a period from it (just before that multiple). The margin is the
/// distance to the multiple relative to the operands, as Floor's is in the quotient.
Decision c_mod(const double* x) {
  const double a = x[0], b = x[1], near = std::fabs(mod_natural(a, b)), far = std::fabs(b) - near;
  const double scale = std::max(std::fabs(a), std::fabs(b));
  const double margin = std::min(near, far) / scale;
  return {near <= far ? 1 : 0, std::isnan(margin) ? kInf : margin};
}
// A forced side that is the natural one gives the natural value bit for bit. The other
// side is formed from fmod's exact value with one rounding, fmod + j b, j the natural
// branch's moved by one (never by undoing the natural value's rounded sum: -1 mod 1e20
// is 1e20, and its other side is -1).
double v_mod(const double* x, const OpContext& n) {
  const double a = x[0], b = x[1], r = mod_natural(a, b);
  if (n.side < 0 || n.side == c_mod(x).side) return r;
  const double m = std::fmod(a, b);
  const int j = (m != 0 && (b < 0) != (m < 0) ? 1 : 0) + (n.side == 1 ? -1 : 1);
  return j == 0 ? m : j == 2 ? std::fma(2.0, b, m) : m + j * b;  // 2 b may overflow where the sum does not
}
/// The floor Q of the real quotient a / b, for finite a and finite nonzero b whose rounded
/// quotient is below 2^53 in magnitude (false otherwise), exactly. fl(a / b) is within
/// one of the real quotient there, so Q is floor(fl(a / b)) or a neighbour, and the one
/// whose remainder a - Q b, formed with one rounding by fma, lies in b's half-open period
/// ([0, b) for b > 0): a wrong neighbour's exact remainder lies a period away and rounds
/// no nearer, except that a remainder just inside the period may round onto b itself,
/// which is a wrong neighbour's exactly when a is a multiple of b (fmod is zero).
bool floor_quotient(double a, double b, double& q) {
  if (!std::isfinite(a) || !std::isfinite(b) || b == 0) return false;
  const double f = a / b;
  if (!(std::fabs(f) < 0x1p53)) return false;
  const double k0 = std::floor(f);
  const bool multiple = std::fmod(a, b) == 0;
  for (double k : {k0, k0 - 1, k0 + 1}) {
    const double rem = std::fma(-k, b, a);
    const bool inside = b > 0 ? rem >= 0 && (rem < b || (rem == b && !multiple))
                              : rem <= 0 && (rem > b || (rem == b && !multiple));
    if (inside) {
      q = k;
      return true;
    }
  }
  return false;  // not reached: one neighbour's remainder is inside
}
/// The floors of the real quotients over a box, from its corners (a / b is monotone in
/// each operand where b keeps one sign, and so is its floor), when each is known.
bool quotient_floors(const Interval& a, const Interval& b, double& lo, double& hi) {
  if (a.empty() || b.empty() || contains_zero(b)) return false;
  lo = kInf, hi = -kInf;
  for (double p : {a.lo, a.hi})
    for (double s : {b.lo, b.hi}) {
      double q;
      if (!floor_quotient(p, s, q)) return false;
      lo = std::min(lo, q), hi = std::max(hi, q);
    }
  return true;
}
/// r = a - k b with k the floor of the quotient, moved by one for a forced side:
/// r' = a' - k b'.
Dual d_mod(const Dual* x, const OpContext& n) {
  const double a = x[0].v, b = x[1].v, xv[2] = {a, b};
  Dual o;
  o.v = v_mod(xv, n);
  double k;
  if (std::isinf(b) && std::isfinite(a)) {
    k = mod_natural(a, b) == a ? 0.0 : -1.0;
  } else if (!floor_quotient(a, b, k)) {
    // A quotient past 2^53 (or a NaN): k b' as (a - r) (b' / b), which neither forms k,
    // whose last unit is beside the point there, nor overflows where k would.
    for (int i = 0; i < kTangents; ++i) {
      if (x[1].d[i] == 0) continue;
      double kb = (a - o.v) * (x[1].d[i] / b);
      if (!std::isfinite(kb)) kb = ((a - o.v) / b) * x[1].d[i];  // b' / b alone left f64's range
      o.d[i] = x[0].d[i] - kb;
    }
    return o;
  }
  if (n.side >= 0 && n.side != c_mod(xv).side) k += n.side == 1 ? 1 : -1;
  for (int i = 0; i < kTangents; ++i) o.d[i] = x[0].d[i] - tmul(k, x[1].d[i]);
  return o;
}
/// Exact (the hull of the corner values) on a box where the quotient's floor k is one
/// integer, where Mod is a - k b rounded once, monotone in each operand; the hull of a
/// period, marked may_jump, where the dividend may cross a multiple of the divisor
/// (b included: fmod + b may round to b).
Interval i_mod(const Interval* x, const OpContext&) {
  const Interval &a = x[0], &b = x[1];
  if (a.empty() || b.empty()) return inherit(Interval::nan(), {a, b});
  auto f = [](double p, double q) { return mod_natural(p, q); };
  if (a.is_point() && b.is_point()) return inherit(eval2(f, {a.lo}, {b.lo}), {a, b});
  double k0, k1;
  if (quotient_floors(a, b, k0, k1) && k0 == k1) return inherit(eval2(f, {a.lo, a.hi}, {b.lo, b.hi}), {a, b});
  if (b.is_point() && std::isinf(b.lo) && std::isfinite(a.lo) && std::isfinite(a.hi)) {
    // An infinite divisor: the dividend where its sign is the divisor's (a zero's
    // included), the divisor itself where it is not.
    const bool pos = b.lo > 0;
    if (pos ? a.lo >= 0 : a.hi <= 0) return inherit(Interval::of(a.lo, a.hi), {a, b});
    if (pos ? a.hi < 0 : a.lo > 0) return inherit(Interval::point(b.lo), {a, b});
    Interval r = pos ? Interval::of(0.0, kInf) : Interval::of(-kInf, 0.0);
    r.may_jump = true;
    return inherit(r, {a, b});
  }
  // A period of each sign the divisor takes: [0, b] for b > 0, [b, 0] for b < 0;
  // infinite ends included (b = inf with a < 0 gives inf).
  Interval r{kInf, -kInf, true, false};
  if (b.hi > 0) r.lo = 0, r.hi = b.hi;
  if (b.lo < 0) r.lo = b.lo, r.hi = std::max(r.hi, 0.0);
  if (r.lo > r.hi) return inherit(Interval::nan(), {a, b});  // b is zero: NaN only
  r.may_be_nan = contains_zero(b) || contains_inf(a);  // fmod by zero, fmod of an infinity
  return inherit(r, {a, b});
}
/// K8's kernels compute Mod in f32 as q = floor(a / b), p = a - b q (a itself where b is
/// infinite), b added to p where p's sign is not b's, a zero given b's sign; the tangent
/// is a' - k b' with k = q, less 1 where b was added. Over the operands' reach the
/// remainder moves by ea + |k| eb with the quotient fixed (|k| at most
/// K = (|a| + ea) / (|b| - eb) + 1), and the kernel's own roundings (the product, the
/// difference, the sum; the quotient's only chooses k) add at most
/// u (2 |a| + (3K + 1) |b|). Where a multiple of b is within that reach or within the
/// quotient's rounding (u |a|), f32 may take another k: as many periods more as that
/// reach spans, plus one, each moving the value by |b| + eb and the tangent by
/// |b'| + eb'. A divisor that may reach zero (the NaN) or is not finite, a non-finite
/// dividend, a quotient past 2^22 (f32 then keeps too few bits for the remainder) and a
/// product b q or k b' past f32's range have no finite bound.
Err b_mod(const Dual* x, const Err* e, const Dual& r, const OpContext& n) {
  const Dual &A = x[0], &B = x[1];
  const Err &EA = e[0], &EB = e[1];
  if (!std::isfinite(A.v) || !std::isfinite(B.v) || EB.v >= std::fabs(B.v)) return unbounded();
  const double ma = std::fabs(A.v) + EA.v, mb = std::fabs(B.v) + EB.v, lb = std::fabs(B.v) - EB.v;
  const double k = ma / lb + 1;  // at least |the quotient's floor| over the reach
  constexpr double kF32Max = 0x1.fffffep127;
  if (k >= 0x1p22 || ma + (k + 1) * mb > kF32Max) return unbounded();
  for (int i = 0; i < kTangents; ++i)
    if ((k + 1) * (std::fabs(B.d[i]) + EB.d[i]) > kF32Max) return unbounded();
  const double move = EA.v + k * EB.v;
  const double own = kU * (2 * ma + (3 * k + 1) * mb);
  const double xv[2] = {A.v, B.v};
  const double near = std::fabs(mod_natural(A.v, B.v)), dist = std::min(near, std::fabs(B.v) - near);
  const bool forced = n.side >= 0 && n.side != c_mod(xv).side;
  const double reach = move + 2 * own;
  // How many integers the f32 quotient's floor may be from the f64 rule's.
  const double steps = (forced || dist <= reach) ? std::floor(reach / lb) + 1 + (forced ? 1 : 0) : 0;
  Err o;
  o.v = move + own + steps * mb;
  for (int i = 0; i < kTangents; ++i) {
    const double bd = std::fabs(B.d[i]) + EB.d[i];
    const double err = EA.d[i] + k * EB.d[i] + steps * bd + kU * k * bd;
    o.d[i] = err + kU * (std::fabs(r.d[i]) + err);
  }
  return o;
}

// ------------------------------------------------------------------ sampled functions

double sample_at(const SampledTable& t, std::uint32_t k, std::uint32_t c) { return t.values[std::size_t(k) * t.dims + c]; }
/// The segment (0 .. n - 2) whose rule a point of the domain's interior takes, and that
/// of the nearest end outside it.
std::uint32_t segment_of(const SampledTable& t, double x) {
  const double n1 = double(t.count() - 1);
  if (!(x > t.domain_min)) return 0;
  if (x >= t.domain_max) return t.count() - 2;
  const double s = (x - t.domain_min) / (t.domain_max - t.domain_min) * n1;
  return static_cast<std::uint32_t>(std::min(std::floor(s), n1 - 1));
}
double position(const SampledTable& t, double x) {
  return (std::clamp(x, t.domain_min, t.domain_max) - t.domain_min) / (t.domain_max - t.domain_min) * (t.count() - 1);
}
/// The value rule (expr_ops.h states it); Python's constant evaluator mirrors it op for op.
double sampled_value(const SampledTable& t, std::uint32_t c, double x) {
  if (!std::isfinite(x)) return Interval::kNaN;
  const std::uint32_t n = t.count();
  if (x <= t.domain_min) return sample_at(t, 0, c);
  if (x >= t.domain_max) return sample_at(t, n - 1, c);
  const double n1 = double(n - 1);
  const double s = (x - t.domain_min) / (t.domain_max - t.domain_min) * n1;
  const double fi = std::min(std::floor(s), n1 - 1);
  const double f = s - fi;
  const std::uint32_t i = static_cast<std::uint32_t>(fi);
  const double a = sample_at(t, i, c), b = sample_at(t, i + 1, c);
  if (t.between == schema::SamplesBetween::Nearest) return f < .5 ? a : b;
  if (t.between == schema::SamplesBetween::Curve) return f == 0 ? a : f == 1 ? b : t.curve(i, c).value(f);
  const double r = a + f * (b - a);
  // The sum and the difference each round: clamped, a value stays within its segment's
  // samples and monotone in x, which the interval rule relies on.
  return std::min(std::max(r, std::min(a, b)), std::max(a, b));
}
/// The slope of segment i.
double segment_slope(const SampledTable& t, std::uint32_t i, std::uint32_t c) {
  const double rise = sample_at(t, i + 1, c) - sample_at(t, i, c), n1 = double(t.count() - 1);
  const double w = t.domain_max - t.domain_min;
  const double r = rise * n1 / w;
  return std::isfinite(r) ? r : rise / w * n1;  // the product overflowed: the other order, which overflows only with the slope
}
/// The knot that x's rounded position lies on, or within a few ulps above (`up`) or below: there the
/// segment the evaluator takes may be the one past the knot. None where x is outside the domain's
/// interior or no knot is so near. The knot's own index, not one worked out from segment_of's,
/// which on a knot gives the segment after it, a few ulps below one the segment before it, and at
/// the last knot always the segment before it.
std::optional<std::uint32_t> knot_near(const SampledTable& t, double x, bool up) {
  if (!(x > t.domain_min && x < t.domain_max)) return std::nullopt;
  const double s = (x - t.domain_min) / (t.domain_max - t.domain_min) * double(t.count() - 1);
  const double k = up ? std::floor(s) : std::ceil(s);
  if (std::fabs(s - k) > 8 * std::numeric_limits<double>::epsilon() * std::max(1.0, s)) return std::nullopt;
  return static_cast<std::uint32_t>(k);
}
/// The derivative at x. A curve keeps its inward derivative at both ends.
double slope_at(const SampledTable& t, std::uint32_t c, double x) {
  if (t.between == schema::SamplesBetween::Nearest) return 0;
  if (t.between == schema::SamplesBetween::Curve && x >= t.domain_min && x <= t.domain_max) {
    const auto i = segment_of(t, x);
    const double f = position(t, x) - i;
    const double rise = f == 0 ? t.slope(i, c) : f == 1 ? t.slope(i + 1, c) : t.curve(i, c).slope(f);
    return rise * (t.count() - 1) / (t.domain_max - t.domain_min);
  }
  return x >= t.domain_min && x < t.domain_max ? segment_slope(t, segment_of(t, x), c) : 0.0;
}
/// Joins component c of the samples [first, last) to lo and hi, in their order, by the blocks of SampledTable::ranges where whole
/// ones lie inside. `level` 0 is the samples', and `items` how many a level has, whose ranges begin at `at`.
void join_samples(const SampledTable& t, std::uint32_t c, std::size_t first, std::size_t last, double& lo, double& hi, std::uint32_t level = 0,
                  std::size_t items = 0, std::size_t at = 0) {
  constexpr std::size_t kBlock = SampledTable::kBlock;
  const auto each = [&](std::size_t from, std::size_t to) {
    for (std::size_t k = from; k < to; ++k) {
      const double* const both = level ? &t.ranges[at + 2 * (k * t.dims + c)] : nullptr;
      const double least = both ? both[0] : t.values[k * t.dims + c], most = both ? both[1] : least;
      lo = std::min(lo, least), hi = std::max(hi, most);
    }
  };
  if (!level) items = t.count();
  const std::size_t from = (first + kBlock - 1) / kBlock, to = last / kBlock;
  if (t.ranges.empty() || from >= to) return each(first, last);
  each(first, from * kBlock);
  join_samples(t, c, from, to, lo, hi, level + 1, items / kBlock, level ? at + 2 * items * t.dims : 0);
  each(to * kBlock, last);
}
/// As for a grid, restrict short stretches to the box, and for long ones use the pyramid with a halo for slopes.
Interval curve_over(const SampledTable& t, std::uint32_t c, const Interval& x, bool derivative) {
  const double lo = position(t, x.lo), hi = position(t, x.hi);
  const auto first = segment_of(t, x.lo), last = segment_of(t, x.hi);
  SampleSpan s{kInf, -kInf};
  if (last - first > 8) {
    join_samples(t, c, first ? first - 1 : first, std::min(last + 3, t.count()), s.lo, s.hi);
    const double size = std::max(std::fabs(s.lo), std::fabs(s.hi)), width = s.hi - s.lo;
    const double pad = 256 * (std::numeric_limits<double>::epsilon() * size + std::numeric_limits<double>::denorm_min());
    if (size >= std::numeric_limits<double>::max() / 64) s = {-kInf, kInf};
    else if (derivative) s = {-3.5 * width - pad, 3.5 * width + pad};
    else s = {s.lo - .25 * width - pad, s.hi + .25 * width + pad};
  } else {
    const auto sample = [&](std::uint32_t k) {
      const double v = sample_at(t, k, c);
      return SampleSpan{v, v};
    };
    for (std::uint32_t i = first; i <= last; ++i) {
      const double m = t.slope(i, c), n = t.slope(i + 1, c);
      const auto v = curve_span(sample(i), {m, m}, sample(i + 1), {n, n},
                                std::max(lo - i, 0.), std::min(hi - i, 1.), derivative);
      s.lo = std::min(s.lo, v.lo), s.hi = std::max(s.hi, v.hi);
    }
  }
  if (derivative) {
    s.lo = s.lo * (t.count() - 1) / (t.domain_max - t.domain_min);
    s.hi = s.hi * (t.count() - 1) / (t.domain_max - t.domain_min);
    if (x.lo <= t.domain_min || x.hi >= t.domain_max) s.lo = std::min(s.lo, 0.), s.hi = std::max(s.hi, 0.);
  }
  return {s.lo, s.hi, false, !std::isfinite(s.lo) || !std::isfinite(s.hi)};
}

bool bound_table(const OpContext& n) { return n.table != nullptr && n.index < n.table->dims && n.table->count() >= 2; }

double v_sampled(const double* x, const OpContext& n) {
  return bound_table(n) ? sampled_value(*n.table, n.index, x[0]) : Interval::kNaN;
}
Dual d_sampled(const Dual* x, const OpContext& n) {
  const double v = v_sampled(&x[0].v, n);
  if (!bound_table(n)) return Dual{v, {}};
  const SampledTable& t = *n.table;
  const double a = x[0].v;
  return chain(x[0], v, slope_at(t, n.index, a));
}
/// For Straight and Nearest: within a segment the computed values lie between its two samples and are monotone
/// in x, so over a box they lie between the values at its ends and the samples of
/// the segments it reaches between them, and of a knot within a few ulps of an end
/// (strictly inside the box whichever segment the rounded position there takes); an
/// infinite end may also give NaN, and the values near it are the end sample's; a box
/// of one infinity gives NaN only.
Interval i_sampled(const Interval* x, const OpContext& n) {
  const Interval& a = x[0];
  if (a.empty() || !bound_table(n) || (a.is_point() && std::isinf(a.lo))) return inherit(Interval::nan(), {a});
  const SampledTable& t = *n.table;
  if (t.between == schema::SamplesBetween::Curve) {
    Interval r = curve_over(t, n.index, a, false);
    r.may_be_nan |= std::isinf(a.lo) || std::isinf(a.hi);
    return inherit(r, {a});
  }
  Interval r = hull({sampled_value(t, n.index, std::max(a.lo, t.domain_min)),
                     sampled_value(t, n.index, std::min(a.hi, t.domain_max))});
  r.may_be_nan = std::isinf(a.lo) || std::isinf(a.hi);
  const std::uint32_t k0 = segment_of(t, a.lo), k1 = segment_of(t, a.hi);
  auto add = [&](std::uint32_t k) { r.lo = std::min(r.lo, sample_at(t, k, n.index)), r.hi = std::max(r.hi, sample_at(t, k, n.index)); };
  join_samples(t, n.index, std::size_t(k0) + 1, std::max(std::size_t(k0), std::size_t(k1)) + 1, r.lo, r.hi);
  if (const auto k = knot_near(t, a.lo, true)) add(*k);
  if (const auto k = knot_near(t, a.hi, false)) add(*k);
  if (t.between == schema::SamplesBetween::Nearest && !r.is_point()) r.may_jump = true;
  return inherit(r, {a});
}
/// K8's f32 form at an argument off by ea: the place among the samples is off by ea, the rounding of the domain's minimum
/// and of the difference, and three roundings of the quotient, which the steepest segment within that reach turns into
/// value; the samples are rounded to f32 and the line's three operations at their size. Its tangent is the slopes at the
/// two samples beside the place, each the mean of the segments beside it, mixed (lowering.cpp's row): off by at most what
/// the slopes of the segments within reach, and one more on each side, differ from this one's, and the roundings.
Err b_sampled(const Dual* x, const Err* e, const Dual& r, const OpContext& n) {
  const Dual& A = x[0];
  if (!bound_table(n) || !std::isfinite(A.v) || !std::isfinite(e[0].v)) return unbounded();
  const SampledTable& t = *n.table;
  const double off = std::fabs(A.v - t.domain_min), reach = e[0].v + kU * (std::fabs(t.domain_min) + 4 * off);
  const double scale = double(t.count() - 1) / (t.domain_max - t.domain_min);
  constexpr double kF32Max = 0x1.fffffep127;
  if (scale > kF32Max || off * scale > kF32Max || std::fabs(t.domain_min) > kF32Max) return unbounded();
  if (t.between != schema::SamplesBetween::Straight) {
    const Interval around{A.v - reach, A.v + reach};
    const Interval v = i_sampled(&around, n);
    const double change = std::max(v.hi - r.v, r.v - v.lo);
    if (t.between == schema::SamplesBetween::Nearest) {
      const double size = std::max(std::fabs(v.hi), std::fabs(v.lo));
      if (size > kF32Max) return unbounded();
      return {change + kU * size};
    }
    // Charge the polynomial's operations at the size of all four samples: the two middle ones may both be 0.
    double lo = kInf, hi = -kInf;
    const auto first = segment_of(t, around.lo), last = segment_of(t, around.hi);
    join_samples(t, n.index, first ? first - 1 : 0, std::min(last + 3, t.count()), lo, hi);
    const double size = std::max(std::fabs(lo), std::fabs(hi));
    if (64 * size > kF32Max || 64 * size * scale > kF32Max || scale < 0x1p-126) return unbounded();
    const Interval d = curve_over(t, n.index, around, true);
    const double here = slope_at(t, n.index, A.v);
    const double round = 256 * kU * size;
    double slope = std::max(d.hi - here, here - d.lo);
    const double margin = reach + 0x1p-19 * (t.domain_max - t.domain_min + std::fabs(A.v));
    if (A.v <= t.domain_min + margin || A.v >= t.domain_max - margin) slope = std::max(slope, std::fabs(here));
    slope += round * scale;
    Err out{change + round};
    for (int i = 0; i < kTangents; ++i) {
      const double err = tmul(std::fabs(here) + slope, e[0].d[i]) + tmul(slope, std::fabs(A.d[i]));
      out.d[i] = err + kU * (std::fabs(r.d[i]) + err);
    }
    return out;
  }
  const std::uint32_t last = t.count() - 2;
  std::uint32_t k0 = segment_of(t, A.v - reach), k1 = segment_of(t, A.v + reach);
  double steep = 0, size = 0;
  for (std::uint32_t k = k0; k <= k1; ++k) {
    steep = std::max(steep, std::fabs(segment_slope(t, k, n.index)));
    size = std::max({size, std::fabs(sample_at(t, k, n.index)), std::fabs(sample_at(t, k + 1, n.index))});
  }
  if (2 * size > kF32Max) return unbounded();
  const double here = slope_at(t, n.index, A.v);
  // Past an end the slope is 0 or, within a few roundings of the end, that end's segment's.
  const double margin = 8 * reach + 0x1p-19 * (t.domain_max - t.domain_min + std::fabs(A.v));
  const bool outside = A.v < t.domain_min - margin || A.v > t.domain_max + margin;
  const bool ends = A.v <= t.domain_min + margin || A.v >= t.domain_max - margin;
  double lo = ends ? std::min(here, 0.0) : here, hi = ends ? std::max(here, 0.0) : here;
  k0 -= k0 > 0, k1 += k1 < last;
  for (std::uint32_t k = k0; k <= k1; ++k) lo = std::min(lo, segment_slope(t, k, n.index)), hi = std::max(hi, segment_slope(t, k, n.index));
  const double slope = outside ? 0 : std::max(hi - here, here - lo) + 4 * kU * (2 * size * scale + std::max(std::fabs(lo), std::fabs(hi)));
  Err o;
  o.v = steep * reach + 6 * kU * size;
  for (int i = 0; i < kTangents; ++i) {
    const double err = tmul(std::fabs(here) + slope, e[0].d[i]) + tmul(slope, std::fabs(A.d[i]));
    o.d[i] = err + kU * (std::fabs(r.d[i]) + err);
  }
  return o;
}

// ------------------------------------------------------------------ numbers on a grid

double v_field(const double* x, const OpContext& n) { return n.field ? n.field->value(x) : Interval::kNaN; }
Dual d_field(const Dual* x, const OpContext& n) { return n.field ? n.field->value(x) : Dual{Interval::kNaN, {}}; }
Interval i_field(const Interval* x, const OpContext& n) {
  if (!n.field) return Interval::nan();
  Interval marks = Interval::of(0, 0);
  for (std::uint32_t k = 0; k < n.field->operands(); ++k) {
    if (x[k].empty()) return Interval::nan();
    marks = inherit(marks, {x[k]});
  }
  return inherit(n.field->over(x), {marks});
}
Err b_field(const Dual*, const Err*, const Dual&, const OpContext&) { return unbounded(); }

// ------------------------------------------------------------------ a scale from value to colour

double v_scale(const double* x, const OpContext& n) {
  if (!n.scale) return Interval::kNaN;
  const ColourScale& s = *n.scale->scale;
  return s.colour(x[0], x[1], x[2])[n.scale->component];
}
Dual d_scale(const Dual* x, const OpContext& n) {
  if (!n.scale) return {Interval::kNaN, {}};
  const ColourScale& s = *n.scale->scale;
  const double v = x[0].v, low = x[1].v, high = x[2].v, t = s.place(v, low, high);
  std::array<double, 4> slope;
  Dual r{s.colour(v, low, high, &slope)[n.scale->component], {}};
  if (!(t > 0 && t < 1) || low == high || slope[n.scale->component] == 0) return r;  // held at an end, or none
  const bool ratio = s.spacing() == schema::ScaleSpacing::Ratio;
  const double width = ratio ? std::log(high / low) : high - low;
  for (int k = 0; k < kTangents; ++k) {
    const double a = tmul(ratio ? 1 / v : 1, x[0].d[k]), b = tmul(ratio ? 1 / low : 1, x[1].d[k]), c = tmul(ratio ? 1 / high : 1, x[2].d[k]);
    r.d[k] = tmul(slope[n.scale->component], (a - b - tmul(t, c - b)) / width);
  }
  return r;
}
Interval i_scale(const Interval* x, const OpContext& n) {
  if (!n.scale || x[0].empty() || x[1].empty() || x[2].empty()) return Interval::nan();
  const bool may_be_nan = x[0].may_be_nan || x[1].may_be_nan || x[2].may_be_nan;
  if (x[0].is_point() && x[1].is_point() && x[2].is_point() && !may_be_nan) {
    const double at[3] = {x[0].lo, x[1].lo, x[2].lo};
    return Interval::point(v_scale(at, n));
  }
  return {0, 1, true, n.scale->component < 3 && !n.scale->scale->none()};
}
Err b_scale(const Dual*, const Err*, const Dual&, const OpContext&) { return unbounded(); }

// ------------------------------------------------------------------ chance

/// The nearest whole number; x + 0.5 would be rounded itself where x is large.
double nearest(double x) {
  const double under = std::floor(x);
  return x - under >= 0.5 ? under + 1 : under;
}
/// It modulo 2^32.
std::uint32_t whole(double x) {
  const double m = std::fmod(nearest(x), 0x1p32);
  return std::uint32_t(std::int64_t(m));  // of a negative one, two's complement
}
/// palladion.shader random(seed, 0, int3(a, b, c)): PCG's three-dimensional hash.
double v_random(const double* x, const OpContext& n) {
  if (!std::isfinite(x[0]) || !std::isfinite(x[1]) || !std::isfinite(x[2])) return Interval::kNaN;
  std::uint32_t a = whole(x[0]) ^ n.index, b = whole(x[1]), c = whole(x[2]) ^ (n.index * 0x85ebca6bu);
  const auto stir = [&] {
    const std::uint32_t bc = b * c, ca = c * a, ab = a * b;
    a += bc, b += ca, c += ab;
  };
  a = a * 1664525u + 1013904223u, b = b * 1664525u + 1013904223u, c = c * 1664525u + 1013904223u;
  stir();
  a ^= a >> 16, b ^= b >> 16, c ^= c >> 16;
  stir();
  return double(a >> 8) * 0x1p-24;
}
Dual d_random(const Dual* x, const OpContext& n) {
  const double at[3] = {x[0].v, x[1].v, x[2].v};
  return {v_random(at, n), {}};
}
Interval i_random(const Interval* x, const OpContext& n) {
  Interval marks = Interval::of(0, 0);
  bool one = true, endless = false;
  double at[3];
  for (int k = 0; k < 3; ++k) {
    if (x[k].empty()) return Interval::nan();
    marks = inherit(marks, {x[k]});
    at[k] = x[k].lo;
    endless |= !std::isfinite(x[k].lo) || !std::isfinite(x[k].hi);
    one &= nearest(x[k].lo) == nearest(x[k].hi);
  }
  if (one && !endless) return inherit(Interval::point(v_random(at, n)), {marks});
  Interval r{0, 1 - 0x1p-24, true, endless};
  return inherit(r, {marks});
}
/// Exact while the rounded operands name the same whole numbers; else any of its values.
Err b_random(const Dual* x, const Err* e, const Dual&, const OpContext&) {
  Err o;
  for (int k = 0; k < 3; ++k) {
    const double a = x[k].v, to = std::fabs(a + 0.5 - std::nearbyint(a + 0.5));
    if (std::fabs(a) + e[k].v >= 0x1p24 || to <= e[k].v + 2 * kU * (std::fabs(a) + 1)) o.v = 1;
  }
  return o;
}

// NumPy's minimum and maximum: NaN propagates; at equal values -0 is the smaller
// (fixed here; NumPy's own choice for zeros differs by host).
bool min_picks_first(double a, double b) { return a < b || (a == b && std::signbit(a)); }
bool max_picks_first(double a, double b) { return b < a || (a == b && !std::signbit(a)); }

Decision c_min(const double* x) {
  return {min_picks_first(x[0], x[1]) ? 1 : 0, relative(std::fabs(x[0] - x[1]), {x[0], x[1]})};
}
Decision c_max(const double* x) {
  return {max_picks_first(x[0], x[1]) ? 1 : 0, relative(std::fabs(x[0] - x[1]), {x[0], x[1]})};
}
int min_side(const double* x, const OpContext& n) { return n.side >= 0 ? n.side : (min_picks_first(x[0], x[1]) ? 1 : 0); }
int max_side(const double* x, const OpContext& n) { return n.side >= 0 ? n.side : (max_picks_first(x[0], x[1]) ? 1 : 0); }
double v_min(const double* x, const OpContext& n) {
  if (std::isnan(x[0])) return x[0];
  if (std::isnan(x[1])) return x[1];
  return min_side(x, n) == 1 ? x[0] : x[1];
}
double v_max(const double* x, const OpContext& n) {
  if (std::isnan(x[0])) return x[0];
  if (std::isnan(x[1])) return x[1];
  return max_side(x, n) == 1 ? x[0] : x[1];
}
Dual pick2(const Dual* x, double v, int side) {
  Dual o = side == 1 ? x[0] : x[1];
  o.v = v;
  return o;
}
Dual d_min(const Dual* x, const OpContext& n) {
  const double xv[2] = {x[0].v, x[1].v};
  return pick2(x, v_min(xv, n), min_side(xv, n));
}
Dual d_max(const Dual* x, const OpContext& n) {
  const double xv[2] = {x[0].v, x[1].v};
  return pick2(x, v_max(xv, n), max_side(xv, n));
}
Interval i_min(const Interval* x, const OpContext&) {
  const Interval &a = x[0], &b = x[1];
  if (a.empty() || b.empty()) return inherit(Interval::nan(), {a, b});
  return inherit(Interval::of(std::min(a.lo, b.lo), std::min(a.hi, b.hi)), {a, b});
}
Interval i_max(const Interval* x, const OpContext&) {
  const Interval &a = x[0], &b = x[1];
  if (a.empty() || b.empty()) return inherit(Interval::nan(), {a, b});
  return inherit(Interval::of(std::max(a.lo, b.lo), std::max(a.hi, b.hi)), {a, b});
}
/// Min and max are 1-Lipschitz in value; where the operands are within their
/// errors' reach of each other (equal ones included) f32 may pick the other, and
/// the tangent may be the other's.
Err pick_bound(const Dual* x, const Err* e, int side) {
  if (std::fabs(x[0].v - x[1].v) > e[0].v + e[1].v) return side == 1 ? e[0] : e[1];
  Err o;
  o.v = std::max(e[0].v, e[1].v);
  for (int i = 0; i < kTangents; ++i) o.d[i] = std::max(e[0].d[i], e[1].d[i]) + std::fabs(x[0].d[i] - x[1].d[i]);
  return o;
}
Err b_min(const Dual* x, const Err* e, const Dual&, const OpContext& n) {
  const double xv[2] = {x[0].v, x[1].v};
  return pick_bound(x, e, min_side(xv, n));
}
Err b_max(const Dual* x, const Err* e, const Dual&, const OpContext& n) {
  const double xv[2] = {x[0].v, x[1].v};
  return pick_bound(x, e, max_side(xv, n));
}

// ------------------------------------------------------------------ comparisons and logic

/// A Bool interval: decided (a point) or undecided over the box, which is a jump.
Interval boolean(bool can_be_false, bool can_be_true, std::initializer_list<Interval> operands) {
  Interval r = Interval::of(can_be_true && !can_be_false ? 1 : 0, can_be_true ? 1 : 0);
  for (const Interval& x : operands) r.may_jump |= x.may_jump;
  if (can_be_false && can_be_true) r.may_jump = true;
  return r;
}

/// A Bool's error is 1 where f32 may decide the other way, else 0: a comparison's
/// operands within their errors' reach of each other.
Err b_compare(const Dual* x, const Err* e, const Dual&, const OpContext&) {
  Err o;
  const double reach = e[0].v + e[1].v;
  if (reach > 0 && std::fabs(x[0].v - x[1].v) <= reach) o.v = 1;
  return o;
}
Err b_logic(const Dual*, const Err* e, const Dual&, const OpContext&) {
  Err o;
  o.v = std::max(e[0].v, e[1].v);
  return o;
}

Decision c_lt(const double* x) { return {x[0] < x[1] ? 1 : 0, relative(std::fabs(x[0] - x[1]), {x[0], x[1]})}; }
Decision c_le(const double* x) { return {x[0] <= x[1] ? 1 : 0, relative(std::fabs(x[0] - x[1]), {x[0], x[1]})}; }
Decision c_eq(const double* x) { return {x[0] == x[1] ? 1 : 0, relative(std::fabs(x[0] - x[1]), {x[0], x[1]})}; }
double v_lt(const double* x, const OpContext& n) { return n.side >= 0 ? n.side : (x[0] < x[1] ? 1.0 : 0.0); }
double v_le(const double* x, const OpContext& n) { return n.side >= 0 ? n.side : (x[0] <= x[1] ? 1.0 : 0.0); }
double v_eq(const double* x, const OpContext& n) { return n.side >= 0 ? n.side : (x[0] == x[1] ? 1.0 : 0.0); }
Dual d_lt(const Dual* x, const OpContext& n) {
  const double xv[2] = {x[0].v, x[1].v};
  return Dual{v_lt(xv, n), {}};
}
Dual d_le(const Dual* x, const OpContext& n) {
  const double xv[2] = {x[0].v, x[1].v};
  return Dual{v_le(xv, n), {}};
}
Dual d_eq(const Dual* x, const OpContext& n) {
  const double xv[2] = {x[0].v, x[1].v};
  return Dual{v_eq(xv, n), {}};
}
Interval i_lt(const Interval* x, const OpContext&) {
  const Interval &a = x[0], &b = x[1];
  if (a.empty() || b.empty()) return boolean(true, false, {a, b});
  const bool nan = a.may_be_nan || b.may_be_nan;
  return boolean(nan || a.hi >= b.lo, a.lo < b.hi, {a, b});
}
Interval i_le(const Interval* x, const OpContext&) {
  const Interval &a = x[0], &b = x[1];
  if (a.empty() || b.empty()) return boolean(true, false, {a, b});
  const bool nan = a.may_be_nan || b.may_be_nan;
  return boolean(nan || a.hi > b.lo, a.lo <= b.hi, {a, b});
}
Interval i_eq(const Interval* x, const OpContext&) {
  const Interval &a = x[0], &b = x[1];
  if (a.empty() || b.empty()) return boolean(true, false, {a, b});
  const bool nan = a.may_be_nan || b.may_be_nan;
  const bool same_point = a.is_point() && b.is_point() && a.lo == b.lo;
  const bool overlap = a.lo <= b.hi && b.lo <= a.hi;
  return boolean(nan || !same_point, overlap, {a, b});
}

double v_not(const double* x, const OpContext&) { return x[0] != 0 ? 0.0 : 1.0; }
double v_and(const double* x, const OpContext&) { return (x[0] != 0 && x[1] != 0) ? 1.0 : 0.0; }
double v_or(const double* x, const OpContext&) { return (x[0] != 0 || x[1] != 0) ? 1.0 : 0.0; }
Dual d_not(const Dual* x, const OpContext& n) { return Dual{v_not(&x[0].v, n), {}}; }
Dual d_and(const Dual* x, const OpContext& n) {
  const double xv[2] = {x[0].v, x[1].v};
  return Dual{v_and(xv, n), {}};
}
Dual d_or(const Dual* x, const OpContext& n) {
  const double xv[2] = {x[0].v, x[1].v};
  return Dual{v_or(xv, n), {}};
}
Interval i_not(const Interval* x, const OpContext&) {
  Interval r = x[0];
  r.lo = 1 - x[0].hi;
  r.hi = 1 - x[0].lo;
  return r;
}
Interval i_and(const Interval* x, const OpContext&) {
  return inherit(Interval::of(std::min(x[0].lo, x[1].lo), std::min(x[0].hi, x[1].hi)), {x[0], x[1]});
}
Interval i_or(const Interval* x, const OpContext&) {
  return inherit(Interval::of(std::max(x[0].lo, x[1].lo), std::max(x[0].hi, x[1].hi)), {x[0], x[1]});
}

double v_select(const double* x, const OpContext&) { return x[0] != 0 ? x[1] : x[2]; }
Dual d_select(const Dual* x, const OpContext&) { return x[0].v != 0 ? x[1] : x[2]; }
Interval i_select(const Interval* x, const OpContext&) {
  const Interval& c = x[0];
  if (c.lo == 1) return x[1];
  if (c.hi == 0) return x[2];
  Interval r = join(x[1], x[2]);
  r.may_jump = true;
  return r;
}
/// The taken branch's error; where the condition may flip in f32, also the distance
/// to the other branch. A branch not taken and out of reach adds nothing, its
/// `unbounded` mark included (the evaluator leaves Select's marks to this rule).
Err b_select(const Dual* x, const Err* e, const Dual&, const OpContext&) {
  Err o;
  if (e[0].v == 0) {
    o = x[0].v != 0 ? e[1] : e[2];
  } else {
    o.v = std::max(e[1].v, e[2].v) + std::fabs(x[1].v - x[2].v);
    for (int i = 0; i < kTangents; ++i) o.d[i] = std::max(e[1].d[i], e[2].d[i]) + std::fabs(x[1].d[i] - x[2].d[i]);
    o.unbounded = e[1].unbounded || e[2].unbounded;
  }
  o.unbounded |= e[0].unbounded;
  return o;
}

// ------------------------------------------------------------------ interval derivatives

// The chain rule over enclosures: each rule's factor is formed by the interval
// rules of the ops that would compute it, so it holds every point's factor (up to
// the half ulp each correctly rounded operation may move a real value; overflow is
// rounded outward); a zero tangent stays zero (a constant operand contributes
// nothing even where the factor is infinite, as in the forward-mode rules).

const Interval kZero = Interval::point(0.0);
bool zero(const Interval& d) { return d.lo == 0 && d.hi == 0 && !d.may_be_nan; }
bool finite(const Interval& a) { return !a.empty() && std::isfinite(a.lo) && std::isfinite(a.hi); }
/// The enclosures enclose the f64 operations' results, which round to nearest; a
/// factor's overflow from finite operands is rounded outward instead, so that its
/// real value stays enclosed (x^2 + y^2 at 1e300 is at least DBL_MAX, not +inf, and
/// a quotient by it is not 0).
Interval outward(Interval r, std::initializer_list<Interval> operands) {
  for (const Interval& a : operands)
    if (!finite(a)) return r;
  if (r.lo == kInf) r.lo = std::numeric_limits<double>::max();
  if (r.hi == -kInf) r.hi = -std::numeric_limits<double>::max();
  return r;
}
Interval iadd(Interval a, Interval b) {
  const Interval x[2] = {a, b};
  return outward(i_add(x, {}), {a, b});
}
Interval isub(Interval a, Interval b) {
  const Interval x[2] = {a, b};
  return outward(i_sub(x, {}), {a, b});
}
Interval imul(Interval a, Interval b) {
  const Interval x[2] = {a, b};
  return outward(i_mul(x, {}), {a, b});
}
Interval idiv(Interval a, Interval b) {
  const Interval x[2] = {a, b};
  return outward(i_div(x, {}), {a, b});
}
Interval ineg(Interval a) { return i_neg(&a, {}); }
/// a * a, as the forward-mode rules form a square (correctly rounded, so monotone in |a|).
Interval isq(Interval a) {
  if (a.empty()) return inherit(Interval::nan(), {a});
  Interval r = hull({a.lo * a.lo, a.hi * a.hi});
  if (contains_zero(a)) r.lo = 0;
  return outward(inherit(r, {a}), {a});
}
Interval one() { return Interval::point(1.0); }
/// factor * tangent; a zero tangent stays zero.
Interval ichain(const Interval& factor, const Interval& d) { return zero(d) ? kZero : imul(factor, d); }

/// A leaf's derivative is seeded by the evaluator (1 for Param 0); loop states carry theirs.
Interval di_pass(const IntervalDual* x, const Interval&, const OpContext&) { return x[0].d; }
/// Piecewise constant (floor, ceil) and Bool results: zero wherever there is a
/// derivative (their jumps are marked on the value).
Interval di_zero(const IntervalDual*, const Interval&, const OpContext&) { return kZero; }

Interval di_add(const IntervalDual* x, const Interval&, const OpContext&) { return iadd(x[0].d, x[1].d); }
Interval di_sub(const IntervalDual* x, const Interval&, const OpContext&) { return isub(x[0].d, x[1].d); }
Interval di_neg(const IntervalDual* x, const Interval&, const OpContext&) { return ineg(x[0].d); }
Interval di_mul(const IntervalDual* x, const Interval&, const OpContext&) {
  return iadd(ichain(x[1].v, x[0].d), ichain(x[0].v, x[1].d));
}
Interval di_div(const IntervalDual* x, const Interval& r, const OpContext&) {
  // (a' - q b') / b
  if (zero(x[0].d) && zero(x[1].d)) return kZero;
  return idiv(isub(x[0].d, ichain(r, x[1].d)), x[1].v);
}
Interval di_pow(const IntervalDual* x, const Interval& r, const OpContext&) {
  // b a^(b-1) a' + a^b ln(a) b'; a^0 is 1 for every a.
  const IntervalDual &a = x[0], &b = x[1];
  const bool b_zero = b.v.is_point() && b.v.lo == 0 && !b.v.may_be_nan;
  const Interval ta = zero(a.d) || b_zero ? kZero : ichain(imul(b.v, [&] {
                        const Interval e[2] = {a.v, isub(b.v, one())};
                        return i_pow(e, {});
                      }()), a.d);
  const Interval tb = zero(b.d) ? kZero : ichain(imul(r, i_log(&a.v, {})), b.d);
  return iadd(ta, tb);
}
Interval di_sin(const IntervalDual* x, const Interval&, const OpContext&) { return ichain(i_cos(&x[0].v, {}), x[0].d); }
Interval di_cos(const IntervalDual* x, const Interval&, const OpContext&) {
  return ichain(ineg(i_sin(&x[0].v, {})), x[0].d);
}
Interval di_tan(const IntervalDual* x, const Interval& r, const OpContext&) {
  return ichain(iadd(one(), isq(r)), x[0].d);
}
Interval di_asin(const IntervalDual* x, const Interval&, const OpContext&) {
  const Interval k = isub(one(), isq(x[0].v));
  return ichain(idiv(one(), i_sqrt(&k, {})), x[0].d);
}
Interval di_acos(const IntervalDual* x, const Interval& r, const OpContext& n) { return ineg(di_asin(x, r, n)); }
Interval di_atan(const IntervalDual* x, const Interval&, const OpContext&) {
  return ichain(idiv(one(), iadd(one(), isq(x[0].v))), x[0].d);
}
Interval di_atan2(const IntervalDual* x, const Interval&, const OpContext&) {
  // (x y' - y x') / (x^2 + y^2), y = x[0] and x = x[1].
  const IntervalDual &y = x[0], &xx = x[1];
  if (zero(y.d) && zero(xx.d)) return kZero;
  return idiv(isub(ichain(xx.v, y.d), ichain(y.v, xx.d)), iadd(isq(xx.v), isq(y.v)));
}
Interval di_sinh(const IntervalDual* x, const Interval&, const OpContext&) { return ichain(i_cosh(&x[0].v, {}), x[0].d); }
Interval di_cosh(const IntervalDual* x, const Interval&, const OpContext&) { return ichain(i_sinh(&x[0].v, {}), x[0].d); }
Interval di_tanh(const IntervalDual* x, const Interval& r, const OpContext&) {
  return ichain(isub(one(), isq(r)), x[0].d);
}
Interval di_exp(const IntervalDual* x, const Interval& r, const OpContext&) { return ichain(r, x[0].d); }
Interval di_log(const IntervalDual* x, const Interval&, const OpContext&) { return ichain(idiv(one(), x[0].v), x[0].d); }
Interval di_sqrt(const IntervalDual* x, const Interval& r, const OpContext&) {
  return ichain(idiv(Interval::point(0.5), r), x[0].d);
}
Interval di_abs(const IntervalDual* x, const Interval&, const OpContext&) {
  const Interval &a = x[0].v, &d = x[0].d;
  if (zero(d)) return kZero;
  if (a.empty()) return Interval::nan();
  if (a.lo > 0) return d;
  if (a.hi < 0) return ineg(d);
  return join(d, ineg(d));  // a corner at 0 (and either sign of zero)
}
/// min and max: the operand surely taken, or either.
Interval di_min(const IntervalDual* x, const Interval&, const OpContext&) {
  if (x[0].v.hi < x[1].v.lo) return x[0].d;
  if (x[1].v.hi < x[0].v.lo) return x[1].d;
  return join(x[0].d, x[1].d);
}
Interval di_max(const IntervalDual* x, const Interval&, const OpContext&) {
  if (x[0].v.lo > x[1].v.hi) return x[0].d;
  if (x[1].v.lo > x[0].v.hi) return x[1].d;
  return join(x[0].d, x[1].d);
}
Interval di_select(const IntervalDual* x, const Interval&, const OpContext&) {
  const Interval& c = x[0].v;
  if (c.lo == 1) return x[1].d;
  if (c.hi == 0) return x[2].d;
  return join(x[1].d, x[2].d);
}
/// Sampled: the slopes of the segments the box reaches, 0 where it reaches outside
/// (min, max), and both sides of a knot at either end of the box, times the argument's
/// derivative.
Interval di_field(const IntervalDual* x, const Interval&, const OpContext& n) {
  if (!n.field) return Interval::nan();
  const std::uint32_t count = n.field->operands();
  bool still = true, there = true;
  std::array<Interval, kMostOperands> box{}, slope{};
  for (std::uint32_t k = 0; k < count; ++k) box[k] = x[k].v, still &= zero(x[k].d), there &= !x[k].v.empty();
  if (still) return kZero;
  if (!there) return Interval::nan();
  n.field->over(box.data(), {slope.data(), count});
  Interval d = kZero;
  for (std::uint32_t k = 0; k < count; ++k)
    if (!zero(x[k].d)) d = iadd(d, ichain(slope[k], x[k].d));
  return d;
}
/// A scale's colour: not known over a box, unless nothing moves.
Interval di_scale(const IntervalDual* x, const Interval&, const OpContext&) {
  return zero(x[0].d) && zero(x[1].d) && zero(x[2].d) ? kZero : Interval::nan();
}
Interval di_sampled(const IntervalDual* x, const Interval&, const OpContext& n) {
  const IntervalDual& a = x[0];
  if (zero(a.d)) return kZero;
  if (a.v.empty() || !bound_table(n)) return Interval::nan();
  const SampledTable& t = *n.table;
  if (t.between == schema::SamplesBetween::Nearest) return kZero;
  if (t.between == schema::SamplesBetween::Curve) return ichain(curve_over(t, n.index, a.v, true), a.d);
  Interval s{kInf, -kInf, false, false};
  auto add = [&](double v) { s.lo = std::min(s.lo, v), s.hi = std::max(s.hi, v); };
  if (a.v.lo <= t.domain_min || a.v.hi >= t.domain_max) add(0);  // outside, or a corner at an end
  if (a.v.hi >= t.domain_min && a.v.lo <= t.domain_max) {        // reaches [min, max]
    const std::uint32_t k0 = segment_of(t, a.v.lo), k1 = segment_of(t, a.v.hi);
    for (std::uint32_t k = k0; k <= k1; ++k) add(segment_slope(t, k, n.index));
    // A knot at an end of the box is a corner whether or not the rounded position
    // there crossed it: the segment on its far side too.
    if (const auto k = knot_near(t, a.v.lo, true); k && *k > 0) add(segment_slope(t, *k - 1, n.index));
    if (const auto k = knot_near(t, a.v.hi, false); k && *k + 1 < t.count()) add(segment_slope(t, *k, n.index));
  }
  return ichain(s, a.d);
}
/// Mod: a' - k b', k the floors of the quotients over the box. Also 0 where the box may
/// hold a multiple of the divisor or the value is one point: a period far below a sum's
/// ulp leaves the sum constant over the box in f64 (mod(x, 1e-300) - 0.5), and a dividend
/// whose rounding holds it still (x + 1e300) does too, while its exact value would
/// cross multiples; the evaluator drops the jump mark of a value that is one point, so
/// the slopes must hold the flat one between its points.
Interval di_mod(const IntervalDual* x, const Interval& r, const OpContext&) {
  const IntervalDual &a = x[0], &b = x[1];
  Interval d = a.d;  // a constant divisor: the slope is the dividend's
  if (!zero(b.d)) {
    double k0, k1;
    Interval k = Interval::of(-kInf, kInf);
    if (quotient_floors(a.v, b.v, k0, k1)) {
      k = Interval::of(k0, k1);
    } else if (const Interval q = idiv(a.v, b.v); !q.empty() && !q.may_be_nan) {
      k = Interval::of(std::floor(down(q.lo, 1)), std::floor(up(q.hi, 1)));
    }
    d = isub(a.d, ichain(k, b.d));
  }
  return (r.may_jump || r.is_point()) && !zero(d) ? join(d, kZero) : d;
}

// ------------------------------------------------------------------ the table

using O = Operand;
constexpr std::array<Operand, 3> kNone3{O::F64, O::F64, O::F64};
constexpr std::array<Operand, 3> kF1{O::F64, O::F64, O::F64};
constexpr std::array<Operand, 3> kB{O::Bool, O::Bool, O::Bool};
constexpr std::array<Operand, 3> kSel{O::Bool, O::Any, O::Any};
constexpr std::array<Operand, 3> kTup{O::Tuple, O::F64, O::F64};

#define LEAF(OP, BOUND) \
  OpRow { ExprOp::OP, #OP, 0, kNone3, O::F64, kLeaf, v_leaf, d_leaf, i_leaf, BOUND, nullptr, di_pass }
#define UNARY(OP, F, FLAGS) \
  OpRow { ExprOp::OP, #OP, 1, kF1, O::F64, FLAGS, v_##F, d_##F, i_##F, b_##F, nullptr, di_##F }

constexpr std::array kTable = {
    OpRow{ExprOp::Const, "Const", 0, kNone3, O::Any, kLeaf, v_leaf, d_leaf, i_leaf, b_input, nullptr, di_pass},
    LEAF(Time, b_input),
    LEAF(Param, b_input),
    OpRow{ExprOp::Add, "Add", 2, kF1, O::F64, 0, v_add, d_add, i_add, b_addsub, nullptr, di_add},
    OpRow{ExprOp::Sub, "Sub", 2, kF1, O::F64, 0, v_sub, d_sub, i_sub, b_addsub, nullptr, di_sub},
    OpRow{ExprOp::Mul, "Mul", 2, kF1, O::F64, 0, v_mul, d_mul, i_mul, b_mul, nullptr, di_mul},
    OpRow{ExprOp::Div, "Div", 2, kF1, O::F64, kMayJump, v_div, d_div, i_div, b_div, nullptr, di_div},
    OpRow{ExprOp::Neg, "Neg", 1, kF1, O::F64, 0, v_neg, d_neg, i_neg, b_same, nullptr, di_neg},
    OpRow{ExprOp::Pow, "Pow", 2, kF1, O::F64, kMayJump, v_pow, d_pow, i_pow, b_pow, nullptr, di_pow},
    UNARY(Sin, sin, 0),
    UNARY(Cos, cos, 0),
    UNARY(Tan, tan, kMayJump),
    UNARY(Asin, asin, 0),
    UNARY(Acos, acos, 0),
    UNARY(Atan, atan, 0),
    OpRow{ExprOp::Atan2, "Atan2", 2, kF1, O::F64, kMayJump, v_atan2, d_atan2, i_atan2, b_atan2, nullptr, di_atan2},
    UNARY(Sinh, sinh, 0),
    UNARY(Cosh, cosh, 0),
    UNARY(Tanh, tanh, 0),
    UNARY(Exp, exp, 0),
    UNARY(Log, log, 0),
    UNARY(Sqrt, sqrt, 0),
    OpRow{ExprOp::Abs, "Abs", 1, kF1, O::F64, kDecision, v_abs, d_abs, i_abs, b_abs, c_abs, di_abs},
    OpRow{ExprOp::Floor, "Floor", 1, kF1, O::F64, kDecision | kMayJump, v_floor, d_floor, i_floor, b_step, c_floor, di_zero},
    OpRow{ExprOp::Ceil, "Ceil", 1, kF1, O::F64, kDecision | kMayJump, v_ceil, d_ceil, i_ceil, b_step, c_ceil, di_zero},
    OpRow{ExprOp::Min, "Min", 2, kF1, O::F64, kDecision, v_min, d_min, i_min, b_min, c_min, di_min},
    OpRow{ExprOp::Max, "Max", 2, kF1, O::F64, kDecision, v_max, d_max, i_max, b_max, c_max, di_max},
    OpRow{ExprOp::Lt, "Lt", 2, kF1, O::Bool, kDecision | kMayJump, v_lt, d_lt, i_lt, b_compare, c_lt, di_zero},
    OpRow{ExprOp::Le, "Le", 2, kF1, O::Bool, kDecision | kMayJump, v_le, d_le, i_le, b_compare, c_le, di_zero},
    OpRow{ExprOp::Eq, "Eq", 2, kF1, O::Bool, kDecision | kMayJump, v_eq, d_eq, i_eq, b_compare, c_eq, di_zero},
    OpRow{ExprOp::Not, "Not", 1, kB, O::Bool, 0, v_not, d_not, i_not, b_same, nullptr, di_zero},
    OpRow{ExprOp::And, "And", 2, kB, O::Bool, 0, v_and, d_and, i_and, b_logic, nullptr, di_zero},
    OpRow{ExprOp::Or, "Or", 2, kB, O::Bool, 0, v_or, d_or, i_or, b_logic, nullptr, di_zero},
    OpRow{ExprOp::Select, "Select", 3, kSel, O::Any, kMayJump, v_select, d_select, i_select, b_select, nullptr, di_select},
    OpRow{ExprOp::LoopIndex, "LoopIndex", 0, kNone3, O::F64, kLeaf | kLoop, v_leaf, d_leaf, i_leaf, b_input,
          nullptr, di_pass},
    OpRow{ExprOp::LoopState, "LoopState", 0, kNone3, O::Any, kLeaf | kLoop, v_leaf, d_leaf, i_leaf, b_pass,
          nullptr, di_pass},
    // A loop's rules carry each state's update into the next iteration unchanged;
    // the iteration itself is the evaluator's (expr_program.cpp).
    OpRow{ExprOp::Loop, "Loop", 0, kNone3, O::Tuple, kLoop | kVariadic, v_leaf, d_leaf, i_leaf, b_pass, nullptr, di_pass},
    OpRow{ExprOp::LoopResult, "LoopResult", 1, kTup, O::Any, kLoop, v_leaf, d_leaf, i_leaf, b_pass, nullptr, di_pass},
    // A read of another node's evaluated state (C3 AD6): a supplied leaf, as Time is.
    LEAF(Read, b_input),
    OpRow{ExprOp::Mod, "Mod", 2, kF1, O::F64, kDecision | kMayJump, v_mod, d_mod, i_mod, b_mod, c_mod, di_mod},
    // Exact at the domain's two ends only: at an interior sample's own argument the
    // rounded t may fall just below it, giving the left segment at f just under 1.
    OpRow{ExprOp::Sampled, "Sampled", 1, kF1, O::F64, kResource | kMayJump, v_sampled, d_sampled, i_sampled, b_sampled, nullptr,
          di_sampled},
    // A value of a table of rows, which the caller works out (Point::columns). Over a box it is any number.
    OpRow{ExprOp::Column, "Column", 0, kNone3, O::F64, kLeaf | kOfRow, v_leaf, d_leaf, i_leaf, b_sampled, nullptr, di_pass},
    // A field at a place and a moment: a kernel reads texels, so no bound of its own in f32.
    OpRow{ExprOp::Field, "Field", 0, kNone3, O::F64, kResource | kOfGrid, v_field, d_field, i_field, b_field, nullptr, di_field},
    // A scale's colour (Program::Node::scale). A kernel runs it written out (scales.h): no bound of its own in f32.
    OpRow{ExprOp::ScaleColor, "ScaleColor", 3, kF1, O::F64, kResource | kMayJump, v_scale, d_scale, i_scale, b_scale, nullptr, di_scale},
    OpRow{ExprOp::Random, "Random", 1, kF1, O::F64, kOptional | kMayJump, v_random, d_random, i_random, b_random, nullptr, di_zero},
    OpRow{kFetch, "Fetch", 2, kF1, O::F64, kOfKernel, v_leaf, d_floor, i_floor, b_step, nullptr, di_zero},
    OpRow{kHeld, "Held", 1, kF1, O::F64, kOfKernel, v_leaf, d_held, i_leaf, b_step, nullptr, di_zero},
};

#undef LEAF
#undef UNARY

constexpr bool in_id_order() {
  for (std::size_t i = 0; i < kTable.size(); ++i)
    if (static_cast<std::size_t>(kTable[i].op) != i) return false;
  return true;
}
static_assert(in_id_order(), "the operation table is in op-id order with no gap");

}  // namespace

std::span<const OpRow> op_table() { return kTable; }

double SampledTable::slope(std::uint32_t i, std::uint32_t c) const {
  if (!slopes.empty()) return slopes[std::size_t(i) * dims + c];
  const auto at = [&](std::uint32_t k) { return k < count() ? sample_at(*this, k, c) : NAN; };
  return sample_slope(at(i - 2), at(i - 1), at(i), at(i + 1), at(i + 2));
}

SampleCurve<double> SampledTable::curve(std::uint32_t i, std::uint32_t c) const {
  return {sample_at(*this, i, c), sample_at(*this, i + 1, c), slope(i, c), slope(i + 1, c)};
}

void SampledTable::find_ranges() {
  slopes.clear();
  if (between == schema::SamplesBetween::Curve) {
    std::vector<double> made(values.size());
    for (std::uint32_t i = 0; i < count(); ++i)
      for (std::uint32_t c = 0; c < dims; ++c) made[std::size_t(i) * dims + c] = slope(i, c);
    slopes = std::move(made);
  }
  ranges.clear();
  std::size_t at = 0;  // of the level that is read, once the first is there
  for (std::size_t items = count(), level = 0; items >= kBlock; ++level) {
    const std::size_t blocks = items / kBlock, to = ranges.size();
    ranges.resize(to + 2 * blocks * dims);
    for (std::size_t b = 0; b < blocks; ++b)
      for (std::uint32_t c = 0; c < dims; ++c) {
        double lo = std::numeric_limits<double>::infinity(), hi = -lo;
        for (std::size_t k = b * kBlock; k < (b + 1) * kBlock; ++k) {
          lo = std::min(lo, level ? ranges[at + 2 * (k * dims + c)] : values[k * dims + c]);
          hi = std::max(hi, level ? ranges[at + 2 * (k * dims + c) + 1] : values[k * dims + c]);
        }
        ranges[to + 2 * (b * dims + c)] = lo, ranges[to + 2 * (b * dims + c) + 1] = hi;
      }
    at = to, items = blocks;
  }
}

const OpRow* find_op(std::uint32_t id) { return id < kTable.size() ? &kTable[id] : nullptr; }

}  // namespace palladion::eval
