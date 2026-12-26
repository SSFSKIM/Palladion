//! mutation-safe
// Test-only: the functions of palladion/formula/f32.h and steps.h as a kernel computes them, for the processor to compare word for
// word, and loops that say what each costs beside the driver's own (cpp/gpu/tests/formula_gpu_test.cpp).
#include "palladion/formula/steps.h"

struct CheckPush {
  uint* out_;
  float* in_;  // two numbers an input for the functions of two, six (three knots) for the steps
  uint n;
  uint function_;
  uint first;  // the functions of one take the floats whose bits are first + i step
  uint step;
};
[[vk::push_constant]] ConstantBuffer<CheckPush> gCheck;

[shader("compute")]
[numthreads(64, 1, 1)]
void csOne(uint3 t : SV_DispatchThreadID) {
  if (t.x >= gCheck.n) return;
  const float x = f32_tidy(asfloat(gCheck.first + t.x * gCheck.step));
  float y = 0.0f;
  switch (gCheck.function_) {
    case 0u: y = f32_sin(x); break;
    case 1u: y = f32_cos(x); break;
    case 2u: y = f32_tan(x); break;
    case 3u: y = f32_exp(x); break;
    case 4u: y = f32_log(x); break;
    case 5u: y = f32_asin(x); break;
    case 6u: y = f32_acos(x); break;
    case 7u: y = f32_atan(x); break;
    case 8u: y = f32_sinh(x); break;
    case 9u: y = f32_cosh(x); break;
    case 10u: y = f32_tanh(x); break;
    case 11u: y = f32_sqrt(x); break;
    case 12u: y = f32_floor(x); break;
    case 13u: y = f32_ceil(x); break;
    default: break;
  }
  gCheck.out_[t.x] = asuint(f32_tidy(y));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csTwo(uint3 t : SV_DispatchThreadID) {
  if (t.x >= gCheck.n) return;
  const float a = f32_tidy(gCheck.in_[2u * t.x]), b = f32_tidy(gCheck.in_[2u * t.x + 1u]);
  float y = 0.0f;
  switch (gCheck.function_) {
    case 0u: y = f32_add(a, b); break;
    case 1u: y = f32_sub(a, b); break;
    case 2u: y = f32_mul(a, b); break;
    case 3u: y = f32_div(a, b); break;
    case 4u: y = f32_pow(a, b); break;
    case 5u: y = f32_atan2(a, b); break;
    case 6u: y = f32_mod(a, b); break;
    case 7u: y = f32_min(a, b); break;
    case 8u: y = f32_max(a, b); break;
    default: break;
  }
  gCheck.out_[t.x] = asuint(f32_tidy(y));
}

F32Knot knotAt(uint i) { return f32_knot(f32_tidy(gCheck.in_[i]), f32_tidy(gCheck.in_[i + 1u])); }

// The steps of a formula by their numbers, each thread the next one; past the last, a table of 5 samples of `in_`, 2 apart,
// from -7 to 11.
[shader("compute")]
[numthreads(64, 1, 1)]
void csSteps(uint3 t : SV_DispatchThreadID) {
  if (t.x >= gCheck.n) return;
  const uint op = t.x % 41u, i = 6u * t.x;
  F32Knot y;
  if (op == 40u) y = f32_table(gCheck.in_ + 6u * 64u, 5u, 2u, -7.0f, 11.0f, 0.222222224f, knotAt(i));
  else y = f32_step(op, knotAt(i), knotAt(i + 2u), knotAt(i + 4u));
  gCheck.out_[2u * t.x] = asuint(f32_tidy(y.v));
  gCheck.out_[2u * t.x + 1u] = asuint(f32_tidy(y.d));
}

// The sum of a function over `step` places a thread, `first` of them over a unit. The places of two threads differ, so
// nothing is worked out once for all.
#define PLD_COST(name, value)                                                                    \
  [shader("compute")]                                                                            \
  [numthreads(64, 1, 1)]                                                                         \
  void name(uint3 t : SV_DispatchThreadID) {                                                     \
    if (t.x >= gCheck.n) return;                                                                 \
    const float d = 1.0f / float(gCheck.first);                                                  \
    float x = float(t.x & 1023u) * 1.0e-4f + 0.25f, sum = 0.0f;                                  \
    for (uint i = 0u; i < gCheck.step; ++i) {                                                    \
      sum += value;                                                                              \
      x += d;                                                                                    \
    }                                                                                            \
    gCheck.out_[t.x & 1023u] = asuint(sum);                                                      \
  }
PLD_COST(csNothing, x)
PLD_COST(csProduct, f32_mul(x, x))
PLD_COST(csProductDriver, x * x)
PLD_COST(csQuotient, f32_div(d, x))
PLD_COST(csQuotientDriver, d / x)
PLD_COST(csRoot, f32_sqrt(x))
PLD_COST(csRootDriver, sqrt(x))
PLD_COST(csSine, f32_sin(x))
PLD_COST(csSineDriver, sin(x))
PLD_COST(csExp, f32_exp(x))
PLD_COST(csExpDriver, exp(x))
PLD_COST(csLog, f32_log(x))
PLD_COST(csLogDriver, log(x))
PLD_COST(csPow, f32_pow(x, 1.7f))
PLD_COST(csPowDriver, pow(x, 1.7f))
PLD_COST(csAtan2, f32_atan2(x, 1.5f))
PLD_COST(csAtan2Driver, atan2(x, 1.5f))
PLD_COST(csMod, f32_mod(x, 0.7f))
PLD_COST(csModDriver, x - 0.7f * floor(x / 0.7f))
