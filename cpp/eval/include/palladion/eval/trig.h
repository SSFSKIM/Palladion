// Sine and cosine of an expression, a node's turn, and a constant in the compiled SDK.
// The Python SDK carries the same arithmetic in palladion/expr/_nodes.py.
#pragma once
#include <cmath>

namespace palladion::eval::trig {

typedef double Lanes __attribute__((ext_vector_type(8)));

/// Both of x, |x| at most kFar: x less the nearest whole number of quarter turns, in two doubles (the first quarter in
/// three parts, of 33 bits, 33 and 53, so that each product with that number is exact but the last), and the minimax
/// polynomials of fdlibm (Sun, 1993) over an eighth of a turn. The low bits of `shifted` give the quarter.
constexpr double kFar = 0x1p20;
[[gnu::always_inline]] inline void reduced(Lanes& s, Lanes& c, const Lanes& x) {
  using D = Lanes;
  typedef long I __attribute__((ext_vector_type(8)));
  static_assert(sizeof(long) == sizeof(double));
  const D far = (D)0x1.8p52;
  const D shifted = x * 6.36619772367581382433e-01 + far, q = shifted - far;
  const D r0 = x - q * 1.57079632673412561417e+00;
  const D w0 = q * 6.07710050630396597660e-11, r = r0 - w0;
  const D w = q * 2.02226624879595063154e-21 - ((r0 - r) - w0);
  const D y = r - w, tail = (r - y) - w;
  const D z = y * y, v = z * y;
  const D p = 8.33333333332248946124e-03 +
              z * (-1.98412698298579493134e-04 +
                   z * (2.75573137070700676789e-06 + z * (-2.50507602534068634195e-08 + z * 1.58969099521155010221e-10)));
  const D sine = y - ((z * (0.5 * tail - v * p) - tail) - v * -1.66666666666666324348e-01);
  const D zz = z * z;
  const D e = z * (4.16666666666666019037e-02 + z * (-1.38888888888741095749e-03 + z * 2.48015872894767294178e-05)) +
              zz * zz * (-2.75573143513906633035e-07 + z * (2.08757232129817482790e-09 + z * -1.13596475577881948265e-11));
  const D half = 0.5 * z, near = (D)1.0 - half;
  const D cosine = near + ((((D)1.0 - near) - half) + (z * e - y * tail));
  const I quarter = (I)shifted, one = (I)1L, two = (I)2L;
  const I odd = (quarter & one) == one;
  const D a = odd ? cosine : sine, b = odd ? sine : cosine;
  // The sine turns its sign in the third and the fourth quarter, the cosine in the second and the third.
  s = (D)((I)a ^ ((quarter & two) << 62)), c = (D)((I)b ^ (((quarter + one) & two) << 62));
}

// A fused sincos can differ in its last bit on Apple. Keep these calls separate.
[[gnu::noinline]] inline double library(bool is_sin, double x) { return is_sin ? std::sin(x) : std::cos(x); }

struct SinCos {
  double sin, cos;
};

inline SinCos of(double x) {
  if (!(std::abs(x) <= kFar)) return {library(true, x), library(false, x)};
  // Use one lane of the same kernel. Only that lane survives compilation.
  Lanes s, c;
  reduced(s, c, (Lanes)x);
  return {s[0], c[0]};
}

}  // namespace palladion::eval::trig
