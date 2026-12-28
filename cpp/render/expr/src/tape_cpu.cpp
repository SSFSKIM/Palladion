// The interpreter's semantics on the CPU in f32: the same rules as the Slang
// interpreter (shaders/expr/expr_interp.slang) and the emitted kernels (codegen.cpp),
// which are the operation table's derivative rules (palladion/eval/expr_ops.h) in f32.
#include <bit>
#include <cmath>
#include <limits>

#include "palladion/render/expr/columns.h"
#include "palladion/render/expr/tape.h"

namespace palladion::render::expr {

namespace {

struct R {
  float v = 0, a = 0, b = 0;  // value, d/du, d/dv
};

// The f32 functions, each called once per use (Apple's compiler would otherwise fuse a
// sin and a cos of one operand into a sincos, whose last bit differs).
[[gnu::noinline]] float fsin(float x) { return std::sin(x); }
[[gnu::noinline]] float fcos(float x) { return std::cos(x); }

float tm(float f, float t) { return t == 0.0f ? 0.0f : f * t; }
R chain(const R& x, float v, float f) { return {v, tm(f, x.a), tm(f, x.b)}; }

// C's float functions are the semantics the GPU helpers reproduce case by case (pow's
// signs and infinities, atan2 on the signed axes, tanh's saturation).
float pow_value(float a, float b) { return std::pow(a, b); }
float atan2_value(float y, float x) { return std::atan2(y, x); }

// Mod as the GPU computes it (codegen.cpp's mod_value): the quotient's floor, the
// remainder from it, the table's sign step; `k` is the quotient of the side taken.
float mod_value(float a, float b, float& k) {
  const float q = std::floor(a / b);
  const float p = std::isinf(b) ? (std::isinf(a) ? std::nanf("") : a) : a - b * q;
  const bool step = p != 0.0f && ((p < 0.0f) != (b < 0.0f));
  k = step ? q - 1.0f : q;
  const float r = step ? p + b : p;
  return r == 0.0f ? (std::signbit(b) ? -0.0f : 0.0f) : r;
}

// The nearest whole number modulo 2^32, and the hash of three (codegen.cpp's whole_bits and chance are the same).
std::uint32_t whole_bits(float x) {
  const float under = std::floor(x), n = x - under >= 0.5f ? under + 1.0f : under;  // from 2^23 on x + 0.5 is rounded, to the even neighbour
  const float size = std::fabs(n);
  const std::uint32_t bits = std::uint32_t(size - std::floor(size * 0x1p-32f) * 0x1p32f);
  return n < 0.0f ? 0u - bits : bits;
}
float chance(std::uint32_t seed, float x, float y, float z) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return std::nanf("");
  std::uint32_t a = whole_bits(x) ^ seed, b = whole_bits(y), c = whole_bits(z) ^ (seed * 0x85ebca6bu);
  const auto stir = [&] {
    const std::uint32_t bc = b * c, ca = c * a, ab = a * b;
    a += bc, b += ca, c += ab;
  };
  a = a * 1664525u + 1013904223u, b = b * 1664525u + 1013904223u, c = c * 1664525u + 1013904223u;
  stir();
  a ^= a >> 16, b ^= b >> 16, c ^= c >> 16;
  stir();
  return float(a >> 8) * 0x1p-24f;
}

// A column of a table at A (codegen.cpp's sampled is the same): `h` its header, `t` the words that it counts in.
R sampled(std::span<const std::uint32_t> t, const std::uint32_t* h, const R& A) {
  const auto at = [&](std::uint32_t k) { return std::bit_cast<float>(t[h[0] + k]); };
  const std::uint32_t count = h[1] & (kCurve - 1);
  const bool smooth = h[1] < kCorners;
  const float scale = std::bit_cast<float>(h[3]), last = float(count - 1u);
  const float free = (A.v - std::bit_cast<float>(h[2])) * scale;
  const float s = 0.0f < free ? (free < last ? free : last) : 0.0f;
  const float whole = std::floor(s), low = whole < last ? whole : last - 1.0f, f = s - low;
  const std::uint32_t i = std::uint32_t(low);
  const float a = at(i), b = at(i + 1), rise = b - a;
  if (h[1] & kNearest) return {std::isfinite(A.v) ? (f < .5f ? a : b) : std::nanf("")};
  const bool curve = (h[1] & kCurve) != 0;
  const bool left = smooth && i > 0, right = smooth && i + 2 < count;
  const float prev = left ? at(i - 1) : a, next = right ? at(i + 2) : b;
  const float before = left && (!curve || std::isfinite(prev)) ? .5f * (b - prev) : rise;
  const float after = right && (!curve || std::isfinite(next)) ? .5f * (next - a) : rise;
  const bool inside = std::fabs(free - s) <= 0x1p-20f * (last + std::fabs(A.v) * scale);
  if (curve) {
    const eval::SampleCurve<float> p(a, b, before, after);
    return chain(A, std::isfinite(A.v) ? (f < 1 ? p.value(f) : b) : std::nanf(""), inside ? p.slope(f) * scale : 0.f);
  }
  const float v = std::isfinite(A.v) ? (f < 1.0f ? a + f * rise : b) : std::nanf("");
  return chain(A, v, inside ? (before + f * (after - before)) * scale : 0.0f);
}

}  // namespace

TapeResult run_tape(std::span<const std::uint32_t> t, float u, float v, std::span<const float> leaves) {
  R reg[kTapeRegisters];
  std::uint32_t counter[kTapeCounters] = {};
  TapeResult out;
  const std::uint32_t n = t[0];
  std::uint32_t pc = 1;
  while (pc <= n) {
    const std::uint32_t* w = &t[4 * pc];
    const std::uint32_t op = w[0] & 255u, d = (w[0] >> 8) & (kTapeRegisters - 1);
    const R& A = reg[w[1] & (kTapeRegisters - 1)];
    const R& B = reg[w[2] & (kTapeRegisters - 1)];
    const R& C = reg[w[3] & (kTapeRegisters - 1)];
    std::uint32_t next = pc + 1;
    R o;
    bool write = true;
    switch (static_cast<TapeOp>(op)) {
      case TapeOp::Const: o.v = std::bit_cast<float>(w[1]); break;
      case TapeOp::Leaf: o.v = leaves[w[1]]; break;
      case TapeOp::Param:
        o.v = w[1] == 0 ? u : v;
        (w[1] == 0 ? o.a : o.b) = 1.0f;
        break;
      case TapeOp::LoopIndex: o.v = static_cast<float>(counter[w[1] & (kTapeCounters - 1)]); break;
      case TapeOp::LoopBegin:
        write = false;
        counter[w[2] & (kTapeCounters - 1)] = 0;
        if (w[1] == 0) next = w[3];
        break;
      case TapeOp::LoopEnd:
        write = false;
        if (++counter[w[1] & (kTapeCounters - 1)] < w[3]) next = w[2];
        break;
      case TapeOp::Mov: o = A; break;
      case TapeOp::Out:
        write = false;
        out.p[d] = A.v;
        out.du[d] = A.a;
        out.dv[d] = A.b;
        break;
      default:
        switch (static_cast<ExprOp>(op)) {
          case ExprOp::Add: o = {A.v + B.v, A.a + B.a, A.b + B.b}; break;
          case ExprOp::Sub: o = {A.v - B.v, A.a - B.a, A.b - B.b}; break;
          case ExprOp::Mul: o = {A.v * B.v, tm(B.v, A.a) + tm(A.v, B.a), tm(B.v, A.b) + tm(A.v, B.b)}; break;
          case ExprOp::Div: {
            const float q = A.v / B.v;
            const float na = A.a - tm(q, B.a), nb = A.b - tm(q, B.b);
            o = {q, na == 0.0f ? 0.0f : na / B.v, nb == 0.0f ? 0.0f : nb / B.v};
          } break;
          case ExprOp::Neg: o = {-A.v, -A.a, -A.b}; break;
          case ExprOp::Pow: {
            const float r = pow_value(A.v, B.v);
            const float ka = B.v == 0.0f ? 0.0f : B.v * pow_value(A.v, B.v - 1.0f);
            const float kb = r == 0.0f ? 0.0f : r * std::log(A.v);
            o = {r, tm(ka, A.a) + tm(kb, B.a), tm(ka, A.b) + tm(kb, B.b)};
          } break;
          case ExprOp::Sin: o = chain(A, fsin(A.v), fcos(A.v)); break;
          case ExprOp::Cos: o = chain(A, fcos(A.v), -fsin(A.v)); break;
          case ExprOp::Tan: {
            const float r = std::tan(A.v);
            o = chain(A, r, 1.0f + r * r);
          } break;
          case ExprOp::Asin: o = chain(A, std::asin(A.v), 1.0f / std::sqrt(1.0f - A.v * A.v)); break;
          case ExprOp::Acos: o = chain(A, std::acos(A.v), -1.0f / std::sqrt(1.0f - A.v * A.v)); break;
          case ExprOp::Atan: o = chain(A, std::atan(A.v), 1.0f / (1.0f + A.v * A.v)); break;
          case ExprOp::Atan2: {
            const float s = B.v * B.v + A.v * A.v;
            const float na = tm(B.v, A.a) - tm(A.v, B.a), nb = tm(B.v, A.b) - tm(A.v, B.b);
            o = {atan2_value(A.v, B.v), na == 0.0f ? 0.0f : na / s, nb == 0.0f ? 0.0f : nb / s};
          } break;
          case ExprOp::Sinh: o = chain(A, std::sinh(A.v), std::cosh(A.v)); break;
          case ExprOp::Cosh: o = chain(A, std::cosh(A.v), std::sinh(A.v)); break;
          case ExprOp::Tanh: {
            const float r = std::tanh(A.v);
            o = chain(A, r, 1.0f - r * r);
          } break;
          case ExprOp::Exp: {
            const float r = std::exp(A.v);
            o = chain(A, r, r);
          } break;
          case ExprOp::Log: o = chain(A, std::log(A.v), 1.0f / A.v); break;
          case ExprOp::Sqrt: {
            const float r = std::sqrt(A.v);
            o = chain(A, r, 0.5f / r);
          } break;
          case ExprOp::Abs: {
            const bool neg = std::signbit(A.v);
            o = {std::fabs(A.v), neg ? -A.a : A.a, neg ? -A.b : A.b};
          } break;
          case ExprOp::Floor: o.v = std::floor(A.v); break;
          case ExprOp::Ceil: o.v = std::ceil(A.v); break;
          case ExprOp::Mod: {
            float k = 0;
            o.v = mod_value(A.v, B.v, k);
            o.a = A.a - tm(k, B.a);
            o.b = A.b - tm(k, B.b);
          } break;
          case ExprOp::Min:
          case ExprOp::Max: {
            const bool first = static_cast<ExprOp>(op) == ExprOp::Min
                                   ? (A.v < B.v || (A.v == B.v && std::signbit(A.v)))
                                   : (B.v < A.v || (A.v == B.v && !std::signbit(A.v)));
            o = first ? A : B;
            o.v = std::isnan(A.v) ? A.v : std::isnan(B.v) ? B.v : o.v;
          } break;
          case ExprOp::Sampled: o = sampled(t, &t[w[2]], A); break;
          case ExprOp::Random: o.v = chance((w[1] >> 16) | (w[2] & 0xFFFF0000u), A.v, B.v, C.v); break;
          case ExprOp::Lt: o.v = A.v < B.v ? 1.0f : 0.0f; break;
          case ExprOp::Le: o.v = A.v <= B.v ? 1.0f : 0.0f; break;
          case ExprOp::Eq: o.v = A.v == B.v ? 1.0f : 0.0f; break;
          case ExprOp::Not: o.v = A.v != 0.0f ? 0.0f : 1.0f; break;
          case ExprOp::And: o.v = (A.v != 0.0f && B.v != 0.0f) ? 1.0f : 0.0f; break;
          case ExprOp::Or: o.v = (A.v != 0.0f || B.v != 0.0f) ? 1.0f : 0.0f; break;
          case ExprOp::Select: o = A.v != 0.0f ? B : C; break;
          default: write = false; break;
        }
    }
    if (write) reg[d] = o;
    pc = next;
  }
  return out;
}

std::array<TapePlaces, 3> run_tape_over(std::span<const std::uint32_t> t, const TapePlaces& u, const TapePlaces& v, std::span<const float> leaves) {
  struct Lanes {
    TapePlaces v;
    bool one;  // the same at all places: the first says it, and the others may hold nothing
    void spread() {
      if (one) v.fill(v[0]), one = false;
    }
  };
  std::array<Lanes, kTapeRegisters> reg;
  for (Lanes& r : reg) r.v[0] = 0, r.one = true;
  std::uint32_t counter[kTapeCounters] = {};
  std::array<TapePlaces, 3> out{};
  const std::uint32_t n = t[0];
  std::uint32_t pc = 1;
  while (pc <= n) {
    const std::uint32_t* w = &t[4 * pc];
    const std::uint32_t op = w[0] & 255u, d = (w[0] >> 8) & (kTapeRegisters - 1);
    Lanes &A = reg[w[1] & (kTapeRegisters - 1)], &B = reg[w[2] & (kTapeRegisters - 1)], &C = reg[w[3] & (kTapeRegisters - 1)], &to = reg[d];
    ++pc;
    const auto same = [&](float value) { to.v[0] = value, to.one = true; };
    const auto one = [&](const auto& f) {
      if (A.one) return same(f(A.v[0]));
      for (std::size_t i = 0; i < kTapePlaces; ++i) to.v[i] = f(A.v[i]);
      to.one = false;
    };
    const auto two = [&](const auto& f) {
      if (A.one && B.one) return same(f(A.v[0], B.v[0]));
      A.spread(), B.spread();
      for (std::size_t i = 0; i < kTapePlaces; ++i) to.v[i] = f(A.v[i], B.v[i]);
      to.one = false;
    };
    switch (static_cast<TapeOp>(op)) {
      case TapeOp::Const: same(std::bit_cast<float>(w[1])); continue;
      case TapeOp::Leaf: same(leaves[w[1]]); continue;
      case TapeOp::Param: to.v = w[1] == 0 ? u : v, to.one = false; continue;
      case TapeOp::LoopIndex: same(static_cast<float>(counter[w[1] & (kTapeCounters - 1)])); continue;
      case TapeOp::LoopBegin:
        counter[w[2] & (kTapeCounters - 1)] = 0;
        if (w[1] == 0) pc = w[3];
        continue;
      case TapeOp::LoopEnd:
        if (++counter[w[1] & (kTapeCounters - 1)] < w[3]) pc = w[2];
        continue;
      case TapeOp::Mov: one([](float a) { return a; }); continue;
      case TapeOp::Out:
        if (d < 3) A.spread(), out[d] = A.v;
        continue;
      default: break;
    }
    switch (static_cast<ExprOp>(op)) {
      case ExprOp::Add: two([](float a, float b) { return a + b; }); break;
      case ExprOp::Sub: two([](float a, float b) { return a - b; }); break;
      case ExprOp::Mul: two([](float a, float b) { return a * b; }); break;
      case ExprOp::Div: two([](float a, float b) { return a / b; }); break;
      case ExprOp::Neg: one([](float a) { return -a; }); break;
      case ExprOp::Pow: two(pow_value); break;
      case ExprOp::Sin: one(fsin); break;
      case ExprOp::Cos: one(fcos); break;
      case ExprOp::Tan: one([](float a) { return std::tan(a); }); break;
      case ExprOp::Asin: one([](float a) { return std::asin(a); }); break;
      case ExprOp::Acos: one([](float a) { return std::acos(a); }); break;
      case ExprOp::Atan: one([](float a) { return std::atan(a); }); break;
      case ExprOp::Atan2: two(atan2_value); break;
      case ExprOp::Sinh: one([](float a) { return std::sinh(a); }); break;
      case ExprOp::Cosh: one([](float a) { return std::cosh(a); }); break;
      case ExprOp::Tanh: one([](float a) { return std::tanh(a); }); break;
      case ExprOp::Exp: one([](float a) { return std::exp(a); }); break;
      case ExprOp::Log: one([](float a) { return std::log(a); }); break;
      case ExprOp::Sqrt: one([](float a) { return std::sqrt(a); }); break;
      case ExprOp::Abs: one([](float a) { return std::fabs(a); }); break;
      case ExprOp::Floor: one([](float a) { return std::floor(a); }); break;
      case ExprOp::Ceil: one([](float a) { return std::ceil(a); }); break;
      case ExprOp::Mod: two([](float a, float b) { float k = 0; return mod_value(a, b, k); }); break;
      case ExprOp::Min:
        two([](float a, float b) { return std::isnan(a) ? a : std::isnan(b) ? b : a < b || (a == b && std::signbit(a)) ? a : b; });
        break;
      case ExprOp::Max:
        two([](float a, float b) { return std::isnan(a) ? a : std::isnan(b) ? b : b < a || (a == b && !std::signbit(a)) ? a : b; });
        break;
      case ExprOp::Sampled: one([&](float a) { return sampled(t, &t[w[2]], {a}).v; }); break;
      case ExprOp::Random: {
        const auto f = [&](std::size_t i) { return chance((w[1] >> 16) | (w[2] & 0xFFFF0000u), A.v[i], B.v[i], C.v[i]); };
        if (A.one && B.one && C.one) {
          same(f(0));
          break;
        }
        A.spread(), B.spread(), C.spread();
        for (std::size_t i = 0; i < kTapePlaces; ++i) to.v[i] = f(i);
        to.one = false;
      } break;
      case ExprOp::Lt: two([](float a, float b) { return a < b ? 1.0f : 0.0f; }); break;
      case ExprOp::Le: two([](float a, float b) { return a <= b ? 1.0f : 0.0f; }); break;
      case ExprOp::Eq: two([](float a, float b) { return a == b ? 1.0f : 0.0f; }); break;
      case ExprOp::Not: one([](float a) { return a != 0.0f ? 0.0f : 1.0f; }); break;
      case ExprOp::And: two([](float a, float b) { return a != 0.0f && b != 0.0f ? 1.0f : 0.0f; }); break;
      case ExprOp::Or: two([](float a, float b) { return a != 0.0f || b != 0.0f ? 1.0f : 0.0f; }); break;
      case ExprOp::Select: {
        if (A.one) {
          const Lanes& from = A.v[0] != 0.0f ? B : C;
          if (from.one) same(from.v[0]);
          else to = from;
          break;
        }
        A.spread(), B.spread(), C.spread();
        for (std::size_t i = 0; i < kTapePlaces; ++i) to.v[i] = A.v[i] != 0.0f ? B.v[i] : C.v[i];
        to.one = false;
      } break;
      default: break;
    }
  }
  return out;
}

}  // namespace palladion::render::expr
