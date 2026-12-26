// A formula's arithmetic in binary32 (shaders/formula/palladion/formula/f32.h) against the operation table's own rules in
// binary64: how far off each function is at most, and that it says infinite, 0 and no number where the table does.
// PALLADION_FORMULA_EVERY=1 takes every float in place of one in 1021: some minutes on many processors. The figures in
// the header and the bounds here are from it.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <limits>
#include <random>
#include <thread>
#include <vector>

#include "palladion/eval/expr_ops.h"
#include "palladion/formula/f32.h"

namespace palladion::eval {
namespace {
namespace f = formula;

constexpr double kMost = 0x1.fffffep127, kLeast = 0x1p-126;

double rule(ExprOp op, double a, double b = 0) {
  const double x[3] = {a, b, 0};
  return op_row(op).value(x, {});
}
double ulp(double v) {
  int e;
  std::frexp(v, &e);
  return std::ldexp(1., e - 24);
}
bool drawn(float x) { return f::f32_tidy(x) == x || std::isnan(x); }

// The error in units of the last place; infinite where one of the two is a number and the other isn't, 0 where the
// value is too large or too small to tell them apart.
double off(float got, double want) {
  constexpr double wrong = std::numeric_limits<double>::infinity();
  if (std::isnan(want) || std::isnan(got)) return std::isnan(want) && std::isnan(got) ? 0 : wrong;
  if (std::isinf(got)) return std::fabs(want) > kMost * (1 - 0x1p-22) && (got > 0) == (want > 0) ? 0 : wrong;
  if (std::fabs(want) > kMost) return wrong;
  if (got == 0 && std::fabs(want) < kLeast * (1 + 0x1p-22)) return 0;
  return want == 0 ? wrong : std::fabs(double(got) - want) / ulp(want);
}

struct Worst {
  double off = 0;
  float a = 0, b = 0, got = 0;
  void take(float x, float y, float g, double want) {
    if (const double o = eval::off(g, want); o > off) *this = {o, x, y, g};
  }
};
std::ostream& operator<<(std::ostream& out, const Worst& w) {
  out.precision(9);
  return out << w.off << " units at " << w.a << ", " << w.b << ": " << w.got;
}
Worst worst_of(const std::function<void(unsigned, unsigned, Worst&)>& part) {
  const unsigned n = std::getenv("PALLADION_FORMULA_EVERY") ? std::max(1u, std::thread::hardware_concurrency()) : 4;
  std::vector<Worst> each(n);
  std::vector<std::thread> threads;
  for (unsigned i = 0; i < n; ++i) threads.emplace_back([&, i] { part(i, n, each[i]); });
  for (std::thread& t : threads) t.join();
  return *std::max_element(each.begin(), each.end(), [](const Worst& a, const Worst& b) { return a.off < b.off; });
}

struct One {
  ExprOp op;
  float (*value)(float);
  double most;                                              // units in the last place
  float end = std::numeric_limits<float>::infinity();  // the inputs it is for, in size
};
TEST(F32, OneNumber) {
  const One functions[] = {
      {ExprOp::Sin, f::f32_sin, 1.03, 12799.999f}, {ExprOp::Cos, f::f32_cos, 1.03, 12799.999f},
      {ExprOp::Tan, f::f32_tan, 2.5, 12799.999f},  {ExprOp::Exp, f::f32_exp, 1.03},
      {ExprOp::Log, f::f32_log, 1.03},             {ExprOp::Asin, f::f32_asin, 2.5},
      {ExprOp::Acos, f::f32_acos, 2.5},            {ExprOp::Atan, f::f32_atan, 2.5},
      {ExprOp::Sinh, f::f32_sinh, 1.7},            {ExprOp::Cosh, f::f32_cosh, 1.7},
      {ExprOp::Tanh, f::f32_tanh, 1.7},            {ExprOp::Sqrt, f::f32_sqrt, .5},
      {ExprOp::Floor, f::f32_floor, 0},            {ExprOp::Ceil, f::f32_ceil, 0},
  };
  const uint64_t step = std::getenv("PALLADION_FORMULA_EVERY") ? 1 : 1021;
  for (const One& one : functions) {
    const Worst w = worst_of([&](unsigned i, unsigned n, Worst& w) {
      for (uint64_t bits = i * step; bits < uint64_t(1) << 32; bits += n * step) {
        const float x = f::asfloat(uint32_t(bits));
        if (drawn(x) && !(std::fabs(x) > one.end)) w.take(x, 0, one.value(x), rule(one.op, x));
      }
    });
    EXPECT_LE(w.off, one.most) << op_row(one.op).name << ": " << w;
    std::printf("%-6s %.3f units\n", std::string(op_row(one.op).name).c_str(), w.off);
  }
}
// Past 12800 an input's own last bit is a thousandth of a radian and more, and a sine is right to 1.9 of 2^-24.
TEST(F32, SinesOfLargeNumbers) {
  const uint32_t from = f::asuint(12800.f), to = f::asuint(std::numeric_limits<float>::infinity()), step = std::getenv("PALLADION_FORMULA_EVERY") ? 1 : 1021;
  const Worst w = worst_of([&](unsigned i, unsigned n, Worst& w) {
    for (uint32_t bits = from + i * step; bits < to; bits += n * step)
      for (const float x : {f::asfloat(bits), -f::asfloat(bits)}) {
        const double s = std::fabs(f::f32_sin(x) - std::sin(double(x))), c = std::fabs(f::f32_cos(x) - std::cos(double(x)));
        if (const double o = std::max(s, c) * 0x1p24; o > w.off) w = {o, x, 0, f::f32_sin(x)};
      }
  });
  EXPECT_LE(w.off, 1.9) << w;
  EXPECT_TRUE(std::isnan(f::f32_sin(INFINITY)) && std::isnan(f::f32_cos(-INFINITY)) && std::isnan(f::f32_tan(NAN)));
}

struct Two {
  ExprOp op;
  float (*value)(float, float);
  double most;
};
TEST(F32, TwoNumbers) {
  const Two functions[] = {
      {ExprOp::Add, f::f32_add, .5},  {ExprOp::Sub, f::f32_sub, .5},      {ExprOp::Mul, f::f32_mul, .5},
      {ExprOp::Div, f::f32_div, .5},  {ExprOp::Pow, f::f32_pow, 1.03},    {ExprOp::Atan2, f::f32_atan2, 2.5},
      {ExprOp::Mod, f::f32_mod, .5},  {ExprOp::Min, f::f32_min, 0},       {ExprOp::Max, f::f32_max, 0},
  };
  const long count = std::getenv("PALLADION_FORMULA_EVERY") ? 100'000'000 : 1'000'000;
  for (const Two& two : functions) {
    const Worst w = worst_of([&](unsigned i, unsigned n, Worst& w) {
      std::mt19937_64 random(i + 1);
      const auto from = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random); };
      for (long k = 0; k < count / n; ++k) {
        float a, b;
        switch (random() % 5) {
          case 0: a = f::asfloat(uint32_t(random())), b = f::asfloat(uint32_t(random())); break;    // any two
          case 1: a = from(-20, 20), b = from(-20, 20); break;                                      // a plot's
          case 2: a = from(-20, 20), b = float(int(random() % 41) - 20) * .5f; break;               // a whole number or a half
          case 3: a = 1 + float(int(random() % 2001) - 1000) * 0x1p-23f, b = from(-1, 1) * std::ldexp(1.f, int(random() % 34)); break;
          default: b = float(random() % 16 + 1) * .25f, a = b * float(int(random() % 2001) - 1000), a = f::asfloat(f::asuint(a) + uint32_t(random() % 3) - 1);
        }
        if (!drawn(a) || !drawn(b)) continue;
        if (two.op == ExprOp::Mod && (std::fabs(b) < 0x1p-60 || !(std::fabs(double(a) / b) < 4194303) == !std::isinf(a))) continue;
        double want = rule(two.op, a, b);
        if (two.op == ExprOp::Atan2 && b < 0 && a == 0) want = M_PI;  // a zero has no sign
        if (two.op == ExprOp::Div && b == 0) want = a == 0 || std::isnan(a) ? NAN : std::copysign(INFINITY, a);
        w.take(a, b, two.value(a, b), want);
      }
    });
    EXPECT_LE(w.off, two.most) << op_row(two.op).name << ": " << w;
    std::printf("%-6s %.3f units\n", std::string(op_row(two.op).name).c_str(), w.off);
  }
  EXPECT_TRUE(std::isnan(f::f32_mod(1e10f, .5f)));
}

// The corners of the functions of two, as the table has them.
TEST(F32, Corners) {
  const float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
  const float corners[] = {0, 1, -1, .5f, -.5f, 2, -2, 3, -3, 2.5f, 8388609, -8388609, 1e30f, -1e30f, inf, -inf, nan};
  for (const float a : corners)
    for (const float b : corners) {
      SCOPED_TRACE(std::to_string(a) + ", " + std::to_string(b));
      EXPECT_LE(off(f::f32_pow(a, b), a == 0 && b < 0 ? HUGE_VAL : rule(ExprOp::Pow, a, b)), 1.03) << f::f32_pow(a, b);
      EXPECT_LE(off(f::f32_atan2(a, b), rule(ExprOp::Atan2, a, b)), 2.5) << f::f32_atan2(a, b);
      if (!(std::fabs(double(a) / b) > 4194303) || std::isinf(a))
        EXPECT_LE(off(f::f32_mod(a, b), rule(ExprOp::Mod, a, b)), .5) << f::f32_mod(a, b);
    }
}

// What a kernel may meet as a denormal, a processor meets as 0 too.
TEST(F32, DenormalsAreZero) {
  EXPECT_EQ(f::f32_mul(0x1p-63f, 0x1p-63f), 0);
  EXPECT_EQ(f::f32_mul(0x1p-63f, 0x1.000002p-63f), 0x1.000002p-126f);
  EXPECT_EQ(f::f32_sub(0x1.8p-126f, 0x1.4p-126f), 0);
  EXPECT_EQ(f::f32_div(0x1p-66f, 0x1p61f), 0);
  EXPECT_EQ(f::f32_exp(-87.4f), 0);
  EXPECT_GT(f::f32_exp(-87.3f), 0);
  EXPECT_EQ(f::f32_pow(.5f, 126.f), 0);
  EXPECT_EQ(f::f32_pow(.5f, 125.f), 0x1p-125f);
  EXPECT_EQ(f::asuint(f::f32_tidy(-0.f)), 0u);
}
}  // namespace
}  // namespace palladion::eval
