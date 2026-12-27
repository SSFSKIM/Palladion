// The operations of a formula along a curve in binary32: each one's value and its slope in the curve's parameter, by the
// operation table's rules (cpp/eval/include/palladion/eval/expr_ops.h). One text for C++ and Slang, made of f32.h's.
#pragma once
#include "palladion/formula/f32.h"
#ifdef __cplusplus
#define PLD_F32 inline
#define PLD_STEP inline constexpr uint
#define PLD_FLOATS const float*
namespace palladion::formula {
#else
#define PLD_F32
#define PLD_STEP static const uint
#define PLD_FLOATS float*
#endif

// The operations' numbers in the schema (cpp/ir/schema/expr.fbs, ExprOp).
PLD_STEP kStepAdd = 3u;
PLD_STEP kStepSub = 4u;
PLD_STEP kStepMul = 5u;
PLD_STEP kStepDiv = 6u;
PLD_STEP kStepNeg = 7u;
PLD_STEP kStepPow = 8u;
PLD_STEP kStepSin = 9u;
PLD_STEP kStepCos = 10u;
PLD_STEP kStepTan = 11u;
PLD_STEP kStepAsin = 12u;
PLD_STEP kStepAcos = 13u;
PLD_STEP kStepAtan = 14u;
PLD_STEP kStepAtan2 = 15u;
PLD_STEP kStepSinh = 16u;
PLD_STEP kStepCosh = 17u;
PLD_STEP kStepTanh = 18u;
PLD_STEP kStepExp = 19u;
PLD_STEP kStepLog = 20u;
PLD_STEP kStepSqrt = 21u;
PLD_STEP kStepAbs = 22u;
PLD_STEP kStepFloor = 23u;
PLD_STEP kStepCeil = 24u;
PLD_STEP kStepMin = 25u;
PLD_STEP kStepMax = 26u;
PLD_STEP kStepLt = 27u;
PLD_STEP kStepLe = 28u;
PLD_STEP kStepEq = 29u;
PLD_STEP kStepNot = 30u;
PLD_STEP kStepAnd = 31u;
PLD_STEP kStepOr = 32u;
PLD_STEP kStepSelect = 33u;
PLD_STEP kStepMod = 39u;

// A number along a curve, and what it changes by with the parameter.
struct F32Knot {
  float v, d;
};
PLD_F32 F32Knot f32_knot(float v, float d) {
  F32Knot k;
  k.v = v;
  k.d = d;
  return k;
}
// A slope of 0 stays 0, whatever it is multiplied by: what doesn't move has no pole.
PLD_F32 float f32_slope(float factor, float d) { return d == 0.0f ? 0.0f : f32_mul(factor, d); }

// Whether f32_step has the operation: no number for one that it doesn't have. A table's read is f32_table's.
PLD_F32 bool f32_has_step(uint op) { return (op >= kStepAdd && op <= kStepSelect) || op == kStepMod; }
PLD_F32 F32Knot f32_step(uint op, F32Knot a, F32Knot b, F32Knot c) {
  switch (op) {
    case kStepAdd: return f32_knot(f32_add(a.v, b.v), f32_add(a.d, b.d));
    case kStepSub: return f32_knot(f32_sub(a.v, b.v), f32_sub(a.d, b.d));
    case kStepMul: return f32_knot(f32_mul(a.v, b.v), f32_add(f32_slope(b.v, a.d), f32_slope(a.v, b.d)));
    case kStepDiv: {
      const float q = f32_div(a.v, b.v), n = f32_sub(a.d, f32_slope(q, b.d));
      return f32_knot(q, n == 0.0f ? 0.0f : f32_div(n, b.v));
    }
    case kStepNeg: return f32_knot(-a.v, -a.d);
    case kStepPow: {
      const float p = f32_pow(a.v, b.v);
      float d = 0.0f;
      if (a.d != 0.0f && b.v != 0.0f) d = f32_mul(f32_mul(b.v, f32_pow(a.v, f32_sub(b.v, 1.0f))), a.d);
      if (b.d != 0.0f && p != 0.0f) d = f32_add(d, f32_mul(f32_mul(p, f32_log(a.v)), b.d));
      return f32_knot(p, d);
    }
    case kStepSin: {
      const F32SinCos t = f32_sincos(a.v);
      return f32_knot(f32_tidy(t.s), f32_slope(t.c, a.d));
    }
    case kStepCos: {
      const F32SinCos t = f32_sincos(a.v);
      return f32_knot(f32_tidy(t.c), f32_slope(-t.s, a.d));
    }
    case kStepTan: {
      const float t = f32_tan(a.v);
      return f32_knot(t, f32_slope(1.0f + f32_mul(t, t), a.d));
    }
    case kStepAsin: return f32_knot(f32_asin(a.v), a.d == 0.0f ? 0.0f : f32_div(a.d, f32_sqrt((1.0f - a.v) * (1.0f + a.v))));
    case kStepAcos: return f32_knot(f32_acos(a.v), a.d == 0.0f ? 0.0f : f32_div(-a.d, f32_sqrt((1.0f - a.v) * (1.0f + a.v))));
    case kStepAtan: return f32_knot(f32_atan(a.v), a.d == 0.0f ? 0.0f : f32_div(a.d, 1.0f + f32_mul(a.v, a.v)));
    case kStepAtan2: {
      const float n = f32_sub(f32_slope(b.v, a.d), f32_slope(a.v, b.d));
      return f32_knot(f32_atan2(a.v, b.v), n == 0.0f ? 0.0f : f32_div(n, f32_add(f32_mul(b.v, b.v), f32_mul(a.v, a.v))));
    }
    case kStepSinh: return f32_knot(f32_sinh(a.v), a.d == 0.0f ? 0.0f : f32_mul(f32_cosh(a.v), a.d));
    case kStepCosh: return f32_knot(f32_cosh(a.v), a.d == 0.0f ? 0.0f : f32_mul(f32_sinh(a.v), a.d));
    case kStepTanh: {
      const float t = f32_tanh(a.v);
      return f32_knot(t, f32_slope(1.0f - f32_mul(t, t), a.d));
    }
    case kStepExp: {
      const float e = f32_exp(a.v);
      return f32_knot(e, f32_slope(e, a.d));
    }
    case kStepLog: return f32_knot(f32_tidy(f32_log(a.v)), a.d == 0.0f ? 0.0f : f32_div(a.d, a.v));
    case kStepSqrt: {
      const float s = f32_sqrt(a.v);
      return f32_knot(s, a.d == 0.0f ? 0.0f : f32_div(f32_mul(0.5f, a.d), s));
    }
    case kStepAbs: return a.v < 0.0f ? f32_knot(-a.v, -a.d) : a;
    case kStepFloor: return f32_knot(f32_floor(a.v), 0.0f);
    case kStepCeil: return f32_knot(f32_ceil(a.v), 0.0f);
    // At equal numbers the first where they're negative (min), or not (max).
    case kStepMin: return f32_knot(f32_min(a.v, b.v), a.v < b.v || (a.v == b.v && a.v < 0.0f) ? a.d : b.d);
    case kStepMax: return f32_knot(f32_max(a.v, b.v), b.v < a.v || (a.v == b.v && a.v >= 0.0f) ? a.d : b.d);
    case kStepLt: return f32_knot(a.v < b.v ? 1.0f : 0.0f, 0.0f);
    case kStepLe: return f32_knot(a.v <= b.v ? 1.0f : 0.0f, 0.0f);
    case kStepEq: return f32_knot(a.v == b.v ? 1.0f : 0.0f, 0.0f);
    case kStepNot: return f32_knot(a.v != 0.0f ? 0.0f : 1.0f, 0.0f);
    case kStepAnd: return f32_knot(a.v != 0.0f && b.v != 0.0f ? 1.0f : 0.0f, 0.0f);
    case kStepOr: return f32_knot(a.v != 0.0f || b.v != 0.0f ? 1.0f : 0.0f, 0.0f);
    case kStepSelect:
      if (a.v != 0.0f) return b;
      return c;
    case kStepMod: {
      const float r = f32_mod(a.v, b.v);
      if (b.d == 0.0f) return f32_knot(r, a.d);
      if (!f32_is_finite(r)) return f32_knot(r, f32_is_nan(r) ? r : f32_add(a.d, b.d));
      const float k = f32_div(f32_sub(a.v, r), b.v);  // a whole number but for its roundings
      if (!(f32_abs(k) < 8388608.0f)) return f32_knot(r, f32_nan());
      return f32_knot(r, f32_sub(a.d, f32_mul(float(f32_nearest(k)), b.d)));
    }
    default: return f32_knot(f32_nan(), f32_nan());
  }
}

// A number read from a table of `count` samples between `lo` and `hi`, `each` of them to a unit; the samples are `stride`
// apart. Held at the ends, and mixed between two samples otherwise.
PLD_F32 F32Knot f32_table(PLD_FLOATS samples, uint count, uint stride, float lo, float hi, float each, F32Knot x) {
  if (f32_is_nan(x.v) || !f32_is_finite(x.v)) return f32_knot(f32_nan(), f32_nan());
  if (x.v < lo) return f32_knot(samples[0], 0.0f);
  if (x.v >= hi) return f32_knot(samples[(count - 1u) * stride], 0.0f);
  const float s = f32_mul(f32_sub(x.v, lo), each);
  uint i = uint(s);
  if (i > count - 2u) i = count - 2u;
  const float p = samples[i * stride], q = samples[(i + 1u) * stride], f = f32_min(s - float(i), 1.0f);
  return f32_knot(f == 1.0f ? q : f32_add(p, f32_mul(f, f32_sub(q, p))), f32_slope(f32_mul(f32_sub(q, p), each), x.d));
}
#ifdef __cplusplus
}  // namespace palladion::formula
#endif
#undef PLD_F32
#undef PLD_STEP
#undef PLD_FLOATS
