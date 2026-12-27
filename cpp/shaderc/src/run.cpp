// Part 3 of the checker: a compiled shader run here, instruction by instruction (spirv.h, Runner).
#include "palladion/shaderc/spirv.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

#include <spirv/unified1/spirv.hpp>
#include <spirv/unified1/GLSL.std.450.h>

namespace palladion::shaderc {
namespace {

float as_float(std::uint32_t v) { return std::bit_cast<float>(v); }
std::uint32_t as_bits(float v) { return std::bit_cast<std::uint32_t>(v); }
std::int32_t as_int(std::uint32_t v) { return std::bit_cast<std::int32_t>(v); }
bool odd_bits(std::uint32_t v) { return (v & 0x7f800000u) == 0x7f800000u; }

std::uint32_t wrapped(std::int64_t x, std::uint32_t n, std::uint8_t wrap) {
  const std::int64_t m = n;
  if (wrap == 0) return std::uint32_t(std::clamp<std::int64_t>(x, 0, m - 1));
  const std::int64_t r = ((x % m) + m) % m;
  return std::uint32_t(wrap == 2 && ((x - r) / m & 1) ? m - 1 - r : r);
}

float from_half(std::uint32_t h) {
  const std::uint32_t e = h >> 10 & 31, f = h & 1023;
  const float s = h & 0x8000 ? -1.0f : 1.0f;
  if (e == 31) return f ? std::numeric_limits<float>::quiet_NaN() : s * std::numeric_limits<float>::infinity();
  return s * (e ? std::ldexp(1.0f + float(f) / 1024.0f, int(e) - 15) : std::ldexp(float(f), -24));
}
std::uint32_t to_half(float v) {
  const std::uint32_t s = as_bits(v) >> 16 & 0x8000;
  if (std::isnan(v)) return s | 0x7e00;
  const float a = std::fabs(v);
  if (a >= 65520.0f) return s | 0x7c00;
  if (a < 0x1p-14f) return s | std::uint32_t(std::nearbyint(std::ldexp(a, 24)));
  int e;
  const float f = std::frexp(a, &e);  // a = f * 2^e, f in [0.5, 1)
  std::uint32_t m = std::uint32_t(std::nearbyint((f * 2 - 1) * 1024));
  std::uint32_t x = std::uint32_t(e + 14);
  if (m == 1024) m = 0, ++x;
  return s | x << 10 | m;
}

/// What made a number that is none, as a message has it.
const char* born(std::uint32_t op, std::uint32_t function, bool nan) {
  using namespace spv;
  if (op == OpFDiv) return nan ? "a division of 0 by 0" : "a division by 0";
  if (op == OpFMod || op == OpFRem) return "a remainder of a division by 0";
  if (op == OpExtInst) switch (function) {
      case GLSLstd450Sqrt: return nan ? "the square root of a negative number" : "a square root";
      case GLSLstd450InverseSqrt: return nan ? "rsqrt of a negative number" : "rsqrt of 0";
      case GLSLstd450Normalize: return "normalize of a vector of length 0";
      case GLSLstd450Log:
      case GLSLstd450Log2: return nan ? "the logarithm of a negative number" : "the logarithm of 0";
      case GLSLstd450Pow: return nan ? "pow of a negative number, or of 0 to a power that is not above 0" : "pow, whose result is past the largest number";
      case GLSLstd450Asin:
      case GLSLstd450Acos: return "asin or acos of a number outside -1 to 1";
      case GLSLstd450Exp:
      case GLSLstd450Exp2: return "exp, whose result is past the largest number";
      case GLSLstd450SmoothStep: return "smoothstep between two equal edges";
      case GLSLstd450Refract:
      case GLSLstd450MatrixInverse: return "the inverse of a matrix that has none";
      default: return "a function outside what it is defined for";
    }
  if (op == OpBitcast || op == OpExtInst) return "bits that stand for no number";
  return nan ? "arithmetic with an infinite number" : "a result past the largest number";
}

/// Whether an operation decides something by the numbers it is given: which way the shader goes, where it reads or writes,
/// what it returns.
bool decides(std::uint32_t op) {
  using namespace spv;
  switch (Op(op)) {
    case OpBranchConditional:
    case OpSwitch:
    case OpAccessChain:
    case OpInBoundsAccessChain:
    case OpLoad:
    case OpStore:
    case OpVectorExtractDynamic:
    case OpVectorInsertDynamic:
    case OpImageSampleExplicitLod:
    case OpImageFetch:
    case OpImageRead:
    case OpImageGather:
    case OpImageWrite:
    case OpImageQuerySizeLod: return true;
    default: return false;
  }
}

}  // namespace

/// One run's work: the operations over leaves.
struct RunnerOps {
  using Leaf = Runner::Leaf;
  static constexpr std::uint32_t kUnset = Runner::kUnset;
  Runner& r;
  const Module& m;
  std::span<const RunResource> resources;
  const Instruction* i = nullptr;
  std::uint32_t index = 0;
  Outcome out;
  std::uint32_t first = 0;  // of the operands, where a function's arguments begin

  Leaf* reg(std::uint32_t id) { return r.regs_.data() + r.reg_[id]; }
  const Type& type_of(std::uint32_t id) const { return m.types[m.type_of[id]]; }
  std::uint32_t leaves(std::uint32_t id) const { return type_of(id).leaves; }
  [[noreturn]] void stop(std::string what) { throw Runner::Stop{std::move(what), 0}; }

  // A number read to compute with. What is made of one that was never set counts as never set too, and is no fault by itself:
  // where a shader uses two parts of a colour, the compiler leaves the third unset, and what is done to all three is done to
  // it. A fault is what decides() by one. It is told where the shader first computed with it.
  bool strict = false;
  std::uint32_t unset = 0;  // as Leaf's `from`, of what this operation read that was never set
  Leaf known(Leaf l) {
    if (!(l.from & kUnset)) return l;
    if (strict) throw Runner::Stop{"reads a value that was never set", l.from & ~kUnset};
    if (!unset) unset = l.from == kUnset ? kUnset | (index + 1) : l.from;
    return {};
  }
  Leaf read(std::uint32_t id, std::uint32_t k) { return known(reg(id)[k]); }
  std::uint32_t word(std::uint32_t id, std::uint32_t k = 0) { return read(id, k).v; }
  static Leaf made(Leaf l, std::uint32_t of_unset) { return of_unset ? Leaf{0, of_unset} : l; }
  void put(std::uint32_t k, std::uint32_t bits) { reg(i->result)[k] = made({bits, 0}, std::exchange(unset, 0)); }
  Leaf number(float v, Leaf a = {}, Leaf b = {}, Leaf c = {}) const {
    if (std::isfinite(v)) return {as_bits(v), 0};
    // Whatever came in as none is its cause; else this operation is.
    const std::uint32_t cause = odd_bits(a.v) && a.from ? a.from : odd_bits(b.v) && b.from ? b.from : odd_bits(c.v) && c.from ? c.from : index + 1;
    return {as_bits(v), cause};
  }
  Leaf add(Leaf a, Leaf b) const { return number(as_float(a.v) + as_float(b.v), a, b); }
  Leaf sub(Leaf a, Leaf b) const { return number(as_float(a.v) - as_float(b.v), a, b); }
  Leaf mul(Leaf a, Leaf b) const { return number(as_float(a.v) * as_float(b.v), a, b); }
  Leaf dot(std::uint32_t a, std::uint32_t b, std::uint32_t n, std::uint32_t from_a = 0, std::uint32_t from_b = 0, std::uint32_t step_a = 1) {
    Leaf s = mul(read(a, from_a), read(b, from_b));
    for (std::uint32_t k = 1; k < n; ++k) s = add(s, mul(read(a, from_a + k * step_a), read(b, from_b + k)));
    return s;
  }
  // A number a function takes that no device has to give the same result for.
  float real(std::uint32_t id, std::uint32_t k = 0) {
    const Leaf l = read(id, k);
    const float v = as_float(l.v);
    if (std::isnan(v)) stop("compares or clamps what is no number (NaN), which two devices answer differently; it comes from " + cause(l));
    return v;
  }
  std::string cause(Leaf l) const {
    if (!l.from || l.from & kUnset) return "a value given to it";
    const Instruction& b = m.instructions[l.from - 1];
    const Fault f = r.fault_at(l.from - 1, "");
    return std::string(born(b.op, b.op == spv::OpExtInst ? m.words[b.at + 1] : 0, std::isnan(as_float(l.v)))) + (f.at.line ? " in line " + std::to_string(f.at.line) : "");
  }

  // Each part of the result, never set where `f` read what was not; and all of them, where that was read before.
  template <class F>
  void each(F f) {
    const std::uint32_t n = m.types[i->type].leaves, all = std::exchange(unset, 0);
    for (std::uint32_t k = 0; k < n; ++k) {
      const Leaf l = f(k);
      const std::uint32_t own = std::exchange(unset, 0);
      reg(i->result)[k] = made(l, all ? all : own);
    }
  }
  // Whether one of `n` truths is `what`. One that is settles it, whether the others were set or not.
  template <class F>
  bool among(bool what, std::uint32_t n, F truth) {
    for (std::uint32_t k = 0; k < n; ++k)
      if (const Leaf l = truth(k); !(l.from & kUnset) && (l.v != 0) == what) return true;
    for (std::uint32_t k = 0; k < n; ++k) known(truth(k));
    return false;
  }
  template <class F>
  void floats1(F f) {
    const std::uint32_t a = m.words[i->at + first];
    each([&](std::uint32_t k) { const Leaf x = read(a, k); return number(f(as_float(x.v)), x); });
  }
  template <class F>
  void floats2(F f) {
    const std::uint32_t a = m.words[i->at + first], b = m.words[i->at + first + 1];
    each([&](std::uint32_t k) { const Leaf x = read(a, k), y = read(b, k); return number(f(as_float(x.v), as_float(y.v)), x, y); });
  }
  template <class F>
  void words1(F f) {
    const std::uint32_t a = m.words[i->at + first];
    each([&](std::uint32_t k) { return Leaf{std::uint32_t(f(word(a, k))), 0}; });
  }
  template <class F>
  void words2(F f) {
    const std::uint32_t a = m.words[i->at + first], b = m.words[i->at + first + 1];
    each([&](std::uint32_t k) {
      const std::uint32_t x = word(a, k), y = word(b, k);
      return unset ? Leaf{} : Leaf{std::uint32_t(f(x, y)), 0};
    });
  }
  template <class F>
  void compare(F f) {
    const std::uint32_t a = m.words[i->at + first], b = m.words[i->at + first + 1];
    each([&](std::uint32_t k) {
      const float x = real(a, k), y = real(b, k);
      return Leaf{std::uint32_t(f(x, y)), 0};
    });
  }

  std::pair<std::uint32_t, std::uint32_t> along(std::uint32_t type, std::uint32_t k) const {
    const Type& t = m.types[type];
    if (t.kind != Type::Struct) return {k * m.types[t.of].leaves, t.of};
    std::uint32_t leaf = 0;
    for (std::uint32_t j = 0; j < k; ++j) leaf += m.types[t.members[j]].leaves;
    return {leaf, t.members[k]};
  }

  const RunResource& resource(Leaf l) {
    if (l.v >= resources.size()) stop("reads a texture or a sampler it was not given");
    return resources[l.v];
  }
  const RunTexture& texture(Leaf l) {
    const RunResource& x = resource(l);
    if (!x.texture) stop("reads a texture it was not given");
    return *x.texture;
  }
  static std::uint32_t size_at(std::uint32_t n, std::uint32_t level) { return std::max(n >> std::min(level, 31u), 1u); }

  void texel(const std::array<std::uint32_t, 4>& t) {
    each([&](std::uint32_t k) { return Leaf{t[k], odd_bits(t[k]) && m.types[m.types[i->type].of].kind == Type::Float ? index + 1 : 0}; });
  }

  void image() {
    using namespace spv;
    const auto o = m.operands(*i);
    const RunTexture& t = texture(reg(o[0])[0]);
    const std::size_t extra = i->op == OpImageGather ? 3 : 2;
    const std::uint32_t mask = o.size() > extra ? o[extra] : 0;
    std::size_t at = extra + 1;
    if (mask & ImageOperandsBiasMask) ++at;
    float lod = 0;
    std::uint32_t level = 0;
    if (mask & ImageOperandsLodMask) {
      if (i->op == OpImageFetch) level = word(o[at]);
      else lod = real(o[at]);
      ++at;
    }
    if (mask & ImageOperandsGradMask) {
      float rho = 0;
      for (const std::uint32_t g : {o[at], o[at + 1]}) {
        const float x = real(g, 0) * float(t.width), y = real(g, 1) * float(t.height);
        rho = std::max(rho, std::sqrt(x * x + y * y));
      }
      lod = rho > 0 ? float(std::log2(double(rho))) : 0;
      at += 2;
    }
    std::array<std::int64_t, 2> offset{};
    if (mask & (ImageOperandsConstOffsetMask | ImageOperandsOffsetMask)) offset = {as_int(word(o[at], 0)), as_int(word(o[at], 1))};
    if (i->op == OpImageFetch || i->op == OpImageRead) {
      const std::int64_t x = as_int(word(o[1], 0)) + offset[0], y = as_int(word(o[1], 1)) + offset[1];
      if (level >= t.levels || x < 0 || y < 0 || x >= size_at(t.width, level) || y >= size_at(t.height, level)) return texel({});
      return texel(t.texel(level, std::uint32_t(x), std::uint32_t(y)));
    }
    const RunSampler& s = resource(reg(o[0])[1]).sampler;
    if (t.single && s.smooth && i->op != OpImageGather)
      stop("takes the mean of a table's texels, whose numbers have 32 bits, which not every GPU does; read them with Load, give the array as float16, or its sampler smooth=False");
    // As the engine's samplers: enlarged, a square or the mean of four texels; reduced, that mean in two levels.
    const float held = std::clamp(lod, 0.0f, float(t.levels - 1)), between = held - std::floor(held);
    const auto four = [&](std::uint32_t l) {
      const std::uint32_t w = size_at(t.width, l), h = size_at(t.height, l);
      const double u = double(real(o[1], 0)) * w + double(offset[0]), v = double(real(o[1], 1)) * h + double(offset[1]);
      if (!(std::fabs(u) < 1e15 && std::fabs(v) < 1e15)) stop("samples a texture infinitely far from it");
      const auto one = [&](double x, double y) { return t.texel(l, wrapped(std::int64_t(x), w, s.wrap_u), wrapped(std::int64_t(y), h, s.wrap_v)); };
      if (!s.smooth && !(lod > 0) && i->op != OpImageGather) {
        const auto a = one(std::floor(u), std::floor(v));
        return std::array{a, a, a, a, std::array<std::uint32_t, 4>{}};
      }
      const double x = std::floor(u - 0.5), y = std::floor(v - 0.5);
      return std::array{one(x, y), one(x + 1, y), one(x, y + 1), one(x + 1, y + 1), std::array<std::uint32_t, 4>{as_bits(float(u - 0.5 - x)), as_bits(float(v - 0.5 - y))}};
    };
    level = std::uint32_t(held);
    const auto near = four(level);
    if (i->op == OpImageGather) {
      const std::uint32_t c = word(o[2]) & 3;
      return texel({near[2][c], near[3][c], near[1][c], near[0][c]});
    }
    const auto mean = [](const auto& q, std::size_t k) {
      const float ax = as_float(q[4][0]), ay = as_float(q[4][1]);
      return (as_float(q[0][k]) * (1 - ax) + as_float(q[1][k]) * ax) * (1 - ay) + (as_float(q[2][k]) * (1 - ax) + as_float(q[3][k]) * ax) * ay;
    };
    std::array<std::uint32_t, 4> mix;
    if (!s.smooth && !(lod > 0)) mix = near[0];
    else
      for (std::size_t k = 0; k < 4; ++k) mix[k] = as_bits(mean(near, k));
    if (between > 0) {
      const auto far = four(level + 1);
      for (std::size_t k = 0; k < 4; ++k) mix[k] = as_bits(as_float(mix[k]) * (1 - between) + mean(far, k) * between);
    }
    texel(mix);
  }

  void standard(std::uint32_t f);
  std::vector<Leaf> inverse(std::uint32_t id, Leaf& determinant);
};

std::vector<RunnerOps::Leaf> RunnerOps::inverse(std::uint32_t id, Leaf& determinant) {
  const std::uint32_t n = m.types[m.type_of[id]].count;
  std::array<std::array<double, 8>, 4> a{};
  Leaf odd{};
  for (std::uint32_t c = 0; c < n; ++c)
    for (std::uint32_t row = 0; row < n; ++row) {
      const Leaf l = read(id, c * n + row);
      if (l.from) odd = l;
      a[row][c] = as_float(l.v);
      a[row][n + c] = row == c;
    }
  double det = 1;
  for (std::uint32_t c = 0; c < n; ++c) {
    std::uint32_t best = c;
    for (std::uint32_t row = c + 1; row < n; ++row)
      if (std::fabs(a[row][c]) > std::fabs(a[best][c])) best = row;
    if (best != c) std::swap(a[best], a[c]), det = -det;
    det *= a[c][c];
    const double by = a[c][c];
    for (double& x : a[c]) x /= by;
    for (std::uint32_t row = 0; row < n; ++row)
      if (row != c)
        for (std::uint32_t k = 2 * n; k-- > 0;) a[row][k] -= a[row][c] * a[c][k];
  }
  determinant = number(float(det), odd);
  std::vector<Leaf> r(n * n);
  for (std::uint32_t c = 0; c < n; ++c)
    for (std::uint32_t row = 0; row < n; ++row) r[c * n + row] = number(float(a[row][n + c]), odd);
  return r;
}

void RunnerOps::standard(std::uint32_t f) {
  const auto o = m.operands(*i).subspan(2);
  first = 2;
  const std::uint32_t n = leaves(o[0]);
  constexpr float kDegree = 0.01745329251994329577f;
  const auto reals2 = [&](auto g) { each([&](std::uint32_t k) { return number(g(real(o[0], k), real(o[1], k)), read(o[0], k), read(o[1], k)); }); };
  const auto length = [&](std::uint32_t id) { Leaf s = dot(id, id, leaves(id)); return number(std::sqrt(as_float(s.v)), s); };
  const auto ints2 = [&](auto g) { words2([&](std::uint32_t a, std::uint32_t b) { return std::uint32_t(g(as_int(a), as_int(b))); }); };
  switch (f) {
    case GLSLstd450Round:
    case GLSLstd450RoundEven: return floats1([](float x) { return std::nearbyint(x); });
    case GLSLstd450Trunc: return floats1([](float x) { return std::trunc(x); });
    case GLSLstd450FAbs: return floats1([](float x) { return std::fabs(x); });
    case GLSLstd450SAbs: return words1([](std::uint32_t x) { return as_int(x) < 0 ? 0u - x : x; });
    case GLSLstd450FSign: return floats1([](float x) { return x > 0 ? 1.0f : x < 0 ? -1.0f : x; });
    case GLSLstd450SSign: return words1([](std::uint32_t x) { return std::uint32_t((as_int(x) > 0) - (as_int(x) < 0)); });
    case GLSLstd450Floor: return floats1([](float x) { return std::floor(x); });
    case GLSLstd450Ceil: return floats1([](float x) { return std::ceil(x); });
    case GLSLstd450Fract: return floats1([](float x) { return x - std::floor(x); });
    case GLSLstd450Radians: return floats1([](float x) { return x * kDegree; });
    case GLSLstd450Degrees: return floats1([](float x) { return x / kDegree; });
    // Worked out in doubles and rounded once: the last bit of a C library's own floats differs from one machine to another, and of these
    // it does for one number in some hundred millions.
    case GLSLstd450Sin: return floats1([](float x) { return float(std::sin(double(x))); });
    case GLSLstd450Cos: return floats1([](float x) { return float(std::cos(double(x))); });
    case GLSLstd450Tan: return floats1([](float x) { return float(std::tan(double(x))); });
    case GLSLstd450Asin: return floats1([](float x) { return float(std::asin(double(x))); });
    case GLSLstd450Acos: return floats1([](float x) { return float(std::acos(double(x))); });
    case GLSLstd450Atan: return floats1([](float x) { return float(std::atan(double(x))); });
    case GLSLstd450Sinh: return floats1([](float x) { return float(std::sinh(double(x))); });
    case GLSLstd450Cosh: return floats1([](float x) { return float(std::cosh(double(x))); });
    case GLSLstd450Tanh: return floats1([](float x) { return float(std::tanh(double(x))); });
    case GLSLstd450Asinh: return floats1([](float x) { return float(std::asinh(double(x))); });
    case GLSLstd450Acosh: return floats1([](float x) { return float(std::acosh(double(x))); });
    case GLSLstd450Atanh: return floats1([](float x) { return float(std::atanh(double(x))); });
    case GLSLstd450Atan2: return floats2([](float y, float x) { return float(std::atan2(double(y), double(x))); });
    case GLSLstd450Pow:
      return floats2([](float x, float y) { return x < 0 || (x == 0 && y <= 0) ? std::numeric_limits<float>::quiet_NaN() : float(std::pow(double(x), double(y))); });
    case GLSLstd450Exp: return floats1([](float x) { return float(std::exp(double(x))); });
    case GLSLstd450Log: return floats1([](float x) { return float(std::log(double(x))); });
    case GLSLstd450Exp2: return floats1([](float x) { return float(std::exp2(double(x))); });
    case GLSLstd450Log2: return floats1([](float x) { return float(std::log2(double(x))); });
    case GLSLstd450Sqrt: return floats1([](float x) { return std::sqrt(x); });
    case GLSLstd450InverseSqrt: return floats1([](float x) { return 1.0f / std::sqrt(x); });
    case GLSLstd450Determinant: {
      Leaf d;
      inverse(o[0], d);
      return each([&](std::uint32_t) { return d; });
    }
    case GLSLstd450MatrixInverse: {
      Leaf d;
      const auto v = inverse(o[0], d);
      return each([&](std::uint32_t k) { return v[k]; });
    }
    case GLSLstd450Modf:
    case GLSLstd450ModfStruct: {
      Leaf* whole = f == GLSLstd450Modf ? r.memory_.data() + word(o[1]) : reg(i->result) + n;
      for (std::uint32_t k = 0; k < n; ++k) {
        const Leaf x = read(o[0], k);
        const std::uint32_t none = std::exchange(unset, 0);
        const float w = std::trunc(as_float(x.v));
        reg(i->result)[k] = made(number(as_float(x.v) - w, x), none);
        whole[k] = made(number(w, x), none);
      }
      return;
    }
    case GLSLstd450Frexp:
    case GLSLstd450FrexpStruct: {
      Leaf* power = f == GLSLstd450Frexp ? r.memory_.data() + word(o[1]) : reg(i->result) + n;
      for (std::uint32_t k = 0; k < n; ++k) {
        const Leaf x = read(o[0], k);
        const std::uint32_t none = std::exchange(unset, 0);
        int e = 0;
        reg(i->result)[k] = made(number(std::frexp(as_float(x.v), &e), x), none);
        power[k] = made({std::uint32_t(e), 0}, none);
      }
      return;
    }
    case GLSLstd450Ldexp: return each([&](std::uint32_t k) { return number(std::ldexp(as_float(word(o[0], k)), as_int(word(o[1], k))), read(o[0], k)); });
    case GLSLstd450FMin:
    case GLSLstd450NMin: return reals2([](float a, float b) { return b < a ? b : a; });
    case GLSLstd450FMax:
    case GLSLstd450NMax: return reals2([](float a, float b) { return a < b ? b : a; });
    case GLSLstd450FClamp:
    case GLSLstd450NClamp:
      return each([&](std::uint32_t k) { return number(std::min(std::max(real(o[0], k), real(o[1], k)), real(o[2], k)), read(o[0], k), read(o[1], k), read(o[2], k)); });
    case GLSLstd450UMin: return words2([](std::uint32_t a, std::uint32_t b) { return std::min(a, b); });
    case GLSLstd450UMax: return words2([](std::uint32_t a, std::uint32_t b) { return std::max(a, b); });
    case GLSLstd450SMin: return ints2([](std::int32_t a, std::int32_t b) { return std::min(a, b); });
    case GLSLstd450SMax: return ints2([](std::int32_t a, std::int32_t b) { return std::max(a, b); });
    case GLSLstd450UClamp: return each([&](std::uint32_t k) { return Leaf{std::min(std::max(word(o[0], k), word(o[1], k)), word(o[2], k)), 0}; });
    case GLSLstd450SClamp:
      return each([&](std::uint32_t k) { return Leaf{std::uint32_t(std::min(std::max(as_int(word(o[0], k)), as_int(word(o[1], k))), as_int(word(o[2], k)))), 0}; });
    case GLSLstd450FMix:
      return each([&](std::uint32_t k) {
        const Leaf x = read(o[0], k), y = read(o[1], k), a = read(o[2], k);
        return add(mul(x, sub({as_bits(1.0f), 0}, a)), mul(y, a));
      });
    case GLSLstd450Step: return reals2([](float edge, float x) { return x < edge ? 0.0f : 1.0f; });
    case GLSLstd450SmoothStep:
      return each([&](std::uint32_t k) {
        const float a = real(o[0], k), b = real(o[1], k), x = real(o[2], k);
        if (unset) return Leaf{};
        const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
        return number(a == b ? std::numeric_limits<float>::quiet_NaN() : t * t * (3 - 2 * t));
      });
    case GLSLstd450Fma: return each([&](std::uint32_t k) { return add(mul(read(o[0], k), read(o[1], k)), read(o[2], k)); });
    case GLSLstd450PackSnorm4x8:
    case GLSLstd450PackUnorm4x8:
    case GLSLstd450PackSnorm2x16:
    case GLSLstd450PackUnorm2x16:
    case GLSLstd450PackHalf2x16: {
      const bool s = f == GLSLstd450PackSnorm4x8 || f == GLSLstd450PackSnorm2x16;
      const std::uint32_t bits = n == 4 ? 8 : 16, mask = (1u << bits) - 1;
      std::uint32_t w = 0;
      for (std::uint32_t k = 0; k < n; ++k) {
        const float x = real(o[0], k);
        const std::uint32_t v = f == GLSLstd450PackHalf2x16 ? to_half(x)
                                : s ? std::uint32_t(std::int32_t(std::nearbyint(std::clamp(x, -1.0f, 1.0f) * float(mask >> 1))))
                                    : std::uint32_t(std::nearbyint(std::clamp(x, 0.0f, 1.0f) * float(mask)));
        w |= (v & mask) << (k * bits);
      }
      return put(0, w);
    }
    case GLSLstd450UnpackSnorm2x16:
    case GLSLstd450UnpackSnorm4x8:
    case GLSLstd450UnpackUnorm2x16:
    case GLSLstd450UnpackUnorm4x8:
    case GLSLstd450UnpackHalf2x16: {
      const std::uint32_t w = word(o[0]), bits = m.types[i->type].leaves == 4 ? 8 : 16, mask = (1u << bits) - 1;
      return each([&](std::uint32_t k) {
        const std::uint32_t v = w >> (k * bits) & mask;
        if (f == GLSLstd450UnpackHalf2x16) return number(from_half(v));
        if (f == GLSLstd450UnpackUnorm2x16 || f == GLSLstd450UnpackUnorm4x8) return number(float(v) / float(mask));
        const std::int32_t x = std::int32_t(v << (32 - bits)) >> (32 - bits);
        return number(std::max(float(x) / float(mask >> 1), -1.0f));
      });
    }
    case GLSLstd450Length: return each([&](std::uint32_t) { return length(o[0]); });
    case GLSLstd450Distance: {
      Leaf s{};
      for (std::uint32_t k = 0; k < n; ++k) {
        const Leaf d = sub(read(o[0], k), read(o[1], k));
        s = k ? add(s, mul(d, d)) : mul(d, d);
      }
      return each([&](std::uint32_t) { return number(std::sqrt(as_float(s.v)), s); });
    }
    case GLSLstd450Cross:
      return each([&](std::uint32_t k) {
        const std::uint32_t a = (k + 1) % 3, b = (k + 2) % 3;
        return sub(mul(read(o[0], a), read(o[1], b)), mul(read(o[1], a), read(o[0], b)));
      });
    case GLSLstd450Normalize: {
      const Leaf l = length(o[0]);
      return each([&](std::uint32_t k) { const Leaf x = read(o[0], k); return number(as_float(x.v) / as_float(l.v), x, l); });
    }
    case GLSLstd450FaceForward: {
      const Leaf d = dot(o[2], o[1], n);
      const bool keep = as_float(d.v) < 0;
      return each([&](std::uint32_t k) { const Leaf x = read(o[0], k); return number(keep ? as_float(x.v) : -as_float(x.v), x); });
    }
    case GLSLstd450Reflect: {
      const Leaf d = mul({as_bits(2.0f), 0}, dot(o[1], o[0], n));
      return each([&](std::uint32_t k) { return sub(read(o[0], k), mul(d, read(o[1], k))); });
    }
    case GLSLstd450Refract: {
      const float d = as_float(dot(o[1], o[0], n).v), eta = real(o[2]), under = 1 - eta * eta * (1 - d * d);
      return each([&](std::uint32_t k) {
        const Leaf a = read(o[0], k), b = read(o[1], k);
        return under < 0 ? Leaf{} : number(eta * as_float(a.v) - (eta * d + std::sqrt(under)) * as_float(b.v), a, b);
      });
    }
    case GLSLstd450FindILsb: return words1([](std::uint32_t x) { return x ? std::uint32_t(std::countr_zero(x)) : 0xffffffffu; });
    case GLSLstd450FindUMsb: return words1([](std::uint32_t x) { return x ? 31u - std::uint32_t(std::countl_zero(x)) : 0xffffffffu; });
    case GLSLstd450FindSMsb: return words1([](std::uint32_t x) { x = as_int(x) < 0 ? ~x : x; return x ? 31u - std::uint32_t(std::countl_zero(x)) : 0xffffffffu; });
    default: stop("calls a function the checker does not know (" + std::to_string(f) + ")");
  }
}

Runner::Runner(const Module& m, const Given& given) : m_(m), engines_(m.strings.size()), call_(given.call), reg_(m.where.size()), memory_of_(m.where.size()), function_(m.where.size()) {
  for (std::size_t k = 0; k < m.strings.size(); ++k)
    engines_[k] = given.is_engines(m.strings[k]);
  std::uint32_t regs = 0, last = 0;
  for (std::uint32_t k = 0; k < m.instructions.size(); ++k) {
    const Instruction& i = m.instructions[k];
    if (i.op == spv::OpFunction) function_[i.result] = k, last = 0;
    if (i.file && !engines_[i.file]) last = k + 1;
    authors_.push_back(last);
    if (i.op == spv::OpLabel) function_[i.result] = k;
    if (!i.result || !i.type) continue;
    reg_[i.result] = regs;
    const std::uint32_t n = i.op == spv::OpFunction ? 0 : m.types[i.type].leaves;
    regs += n;
    if (i.op == spv::OpVariable) {
      memory_of_[i.result] = std::uint32_t(first_memory_.size());
      first_memory_.resize(first_memory_.size() + m.types[m.types[i.type].of].leaves, Leaf{0, kUnset});
    }
  }
  first_regs_.assign(regs, Leaf{0, kUnset});
  for (std::uint32_t id = 0; id < m.where.size(); ++id)
    if (m.type_of[id])
      for (std::size_t k = 0; k < m.constants[id].size(); ++k) first_regs_[reg_[id] + k] = {m.constants[id][k], 0};
  // A constant with a part that was never set.
  for (const Instruction& i : m.instructions)
    if (i.op == spv::OpConstantComposite && m.constants[i.result].empty()) {
      std::uint32_t to = reg_[i.result];
      for (const std::uint32_t c : m.operands(i))
        for (std::uint32_t k = 0; k < m.types[m.type_of[c]].leaves; ++k) first_regs_[to++] = first_regs_[reg_[c] + k];
    }
}

Fault Runner::fault_at(std::uint32_t k, std::string what) const {
  const std::uint32_t a = authors_[k];
  if (!a) return {{}, std::move(what)};
  return {{m_.strings[m_.instructions[a - 1].file], m_.instructions[a - 1].line}, std::move(what)};
}

Outcome Runner::within(std::uint64_t& left, std::span<const std::uint32_t> push, std::array<std::uint32_t, 3> thread, std::span<const RunResource> resources) {
  const std::uint64_t most = std::max<std::uint64_t>(left, 1) - 1;
  using namespace spv;
  // A texture it reads may be this module's own work: what an earlier pass wrote.
  struct Outer {
    Runner& r;
    std::vector<Leaf> regs, memory;
    ~Outer() { r.regs_.swap(regs), r.memory_.swap(memory); }
  } outer{*this, std::move(regs_), std::move(memory_)};
  regs_ = first_regs_;
  memory_ = first_memory_;
  RunnerOps x{*this, m_, resources, nullptr, 0, {}, 0};
  for (const Instruction& i : m_.instructions) {
    if (i.op == OpFunction) break;
    if (i.op != OpVariable) continue;
    regs_[reg_[i.result]] = {memory_of_[i.result], 0};
    Leaf* at = memory_.data() + memory_of_[i.result];
    const std::uint32_t storage = m_.operands(i)[0], n = m_.types[m_.types[i.type].of].leaves;
    if (storage == StorageClassPushConstant)
      for (std::uint32_t k = 0; k < std::min<std::size_t>(n, push.size()); ++k) at[k] = {push[k], 0};
    if (storage == StorageClassInput)
      for (std::uint32_t k = 0; k < std::min(n, 3u); ++k) at[k] = {thread[k], 0};
    if (storage == StorageClassPrivate && m_.operands(i).size() > 1) std::copy_n(regs_.data() + reg_[m_.operands(i)[1]], n, at);
  }
  struct Call {
    std::uint32_t back, block, before;
  };
  std::vector<Call> calls;
  std::uint32_t pc = function_[m_.entry], block = 0, before = 0;
  std::vector<Leaf> scratch;
  const auto jump = [&](std::uint32_t label) {
    before = block;
    block = label;
    pc = function_[label];
    // A block's phis read what held before it, all at once.
    scratch.clear();
    std::uint32_t k = pc + 1;
    for (; m_.instructions[k].op == OpPhi || m_.instructions[k].op == OpLine || m_.instructions[k].op == OpNoLine; ++k) {
      const Instruction& phi = m_.instructions[k];
      if (phi.op != OpPhi) continue;
      const auto o = m_.operands(phi);
      for (std::size_t j = 0; j + 1 < o.size(); j += 2)
        if (o[j + 1] == before) scratch.insert(scratch.end(), regs_.data() + reg_[o[j]], regs_.data() + reg_[o[j]] + m_.types[phi.type].leaves);
    }
    const Leaf* from = scratch.data();
    for (std::uint32_t j = pc + 1; j < k; ++j)
      if (const Instruction& phi = m_.instructions[j]; phi.op == OpPhi) {
        const std::uint32_t n = m_.types[phi.type].leaves;
        std::copy_n(from, n, regs_.data() + reg_[phi.result]);
        from += n;
      }
    pc = k;
  };
  std::uint32_t author = 0;  // the last line of the author's that ran
  try {
    for (;; ++pc) {
      const Instruction& i = m_.instructions[pc];
      const auto o = m_.operands(i);
      x.i = &i;
      x.index = pc;
      x.first = 0;
      x.strict = decides(i.op);
      x.unset = 0;
      if (i.file && !engines_[i.file]) author = pc;
      ++x.out.steps;
      if (!left || !--left) x.stop("did not end within " + std::to_string(most) + " steps");
      const auto pointee = [&](std::uint32_t id) -> const Type& { return m_.types[m_.types[m_.type_of[id]].of]; };
      const auto resource_pointer = [&](std::uint32_t id) { return m_.types[m_.type_of[id]].storage == StorageClassUniformConstant; };
      switch (Op(i.op)) {
        case OpFunction:
        case OpFunctionParameter:
        case OpLine:
        case OpNoLine:
        case OpNop:
        case OpLoopMerge:
        case OpSelectionMerge:
        case OpPhi: break;
        case OpLabel:
          block = i.result;
          break;
        case OpBranch: jump(o[0]); --pc; break;
        case OpBranchConditional: jump(x.word(o[0]) ? o[1] : o[2]); --pc; break;
        case OpSwitch: {
          const std::uint32_t v = x.word(o[0]);
          std::uint32_t to = o[1];
          for (std::size_t k = 2; k + 1 < o.size(); k += 2)
            if (o[k] == v) { to = o[k + 1]; break; }
          jump(to);
          --pc;
          break;
        }
        case OpUnreachable: x.stop("reaches the end of a function without a value to return");
        case OpReturn:
        case OpReturnValue: {
          if (calls.empty()) return std::move(x.out);
          const Call c = calls.back();
          calls.pop_back();
          const Instruction& call = m_.instructions[c.back];
          if (i.op == OpReturnValue) std::copy_n(x.reg(o[0]), m_.types[call.type].leaves, x.reg(call.result));
          pc = c.back;
          block = c.block;
          before = c.before;
          break;
        }
        case OpFunctionCall: {
          std::uint32_t k = function_[o[0]];
          for (std::size_t j = 1; j < o.size(); ++j) {
            while (m_.instructions[++k].op != OpFunctionParameter) {}
            std::copy_n(x.reg(o[j]), x.leaves(o[j]), x.reg(m_.instructions[k].result));
          }
          calls.push_back({pc, block, before});
          pc = k;
          break;
        }
        case OpVariable: {
          *x.reg(i.result) = {memory_of_[i.result], 0};
          Leaf* at = memory_.data() + memory_of_[i.result];
          const std::uint32_t n = pointee(i.result).leaves;
          if (o.size() > 1) std::copy_n(x.reg(o[1]), n, at);
          else std::fill_n(at, n, Leaf{0, kUnset});
          break;
        }
        case OpAccessChain:
        case OpInBoundsAccessChain: {
          if (resource_pointer(o[0])) {
            *x.reg(i.result) = x.read(o[1], 0);
            break;
          }
          std::uint32_t at = x.word(o[0]), type = m_.types[m_.type_of[o[0]]].of;
          for (const std::uint32_t index : o.subspan(1)) {
            const std::uint32_t k = x.word(index), count = m_.types[type].count;
            if (k >= count) x.stop("reads or writes element " + (m_.types[m_.type_of[index]].is_signed ? std::to_string(as_int(k)) : std::to_string(k)) + " of an array of " + std::to_string(count));
            const auto [leaf, inner] = x.along(type, k);
            at += leaf;
            type = inner;
          }
          *x.reg(i.result) = {at, 0};
          break;
        }
        case OpLoad:
          if (resource_pointer(o[0])) *x.reg(i.result) = *x.reg(o[0]);
          else std::copy_n(memory_.data() + x.word(o[0]), m_.types[i.type].leaves, x.reg(i.result));
          break;
        case OpStore: std::copy_n(x.reg(o[1]), x.leaves(o[1]), memory_.data() + x.word(o[0])); break;
        case OpUndef: x.each([&](std::uint32_t) { return Leaf{0, kUnset}; }); break;
        case OpCopyObject:
        case OpCopyLogical: std::copy_n(x.reg(o[0]), m_.types[i.type].leaves, x.reg(i.result)); break;
        case OpCompositeConstruct: {
          Leaf* to = x.reg(i.result);
          for (const std::uint32_t k : o) to = std::copy_n(x.reg(k), x.leaves(k), to);
          break;
        }
        case OpCompositeExtract: {
          std::uint32_t leaf = 0, type = m_.type_of[o[0]];
          for (const std::uint32_t k : o.subspan(1)) {
            const auto [l, t] = x.along(type, k);
            leaf += l, type = t;
          }
          std::copy_n(x.reg(o[0]) + leaf, m_.types[i.type].leaves, x.reg(i.result));
          break;
        }
        case OpCompositeInsert: {
          std::uint32_t leaf = 0, type = i.type;
          for (const std::uint32_t k : o.subspan(2)) {
            const auto [l, t] = x.along(type, k);
            leaf += l, type = t;
          }
          std::copy_n(x.reg(o[1]), m_.types[i.type].leaves, x.reg(i.result));
          std::copy_n(x.reg(o[0]), x.leaves(o[0]), x.reg(i.result) + leaf);
          break;
        }
        case OpVectorShuffle: {
          const std::uint32_t n = x.leaves(o[0]);
          x.each([&](std::uint32_t k) { const std::uint32_t c = o[2 + k]; return c == 0xffffffffu ? Leaf{0, kUnset} : c < n ? x.reg(o[0])[c] : x.reg(o[1])[c - n]; });
          break;
        }
        case OpVectorExtractDynamic:
        case OpVectorInsertDynamic: {
          const bool insert = i.op == OpVectorInsertDynamic;
          const std::uint32_t k = x.word(o[insert ? 2 : 1]), n = x.leaves(o[0]);
          if (k >= n) x.stop("reads or writes component " + std::to_string(as_int(k)) + " of a vector of " + std::to_string(n));
          if (!insert) *x.reg(i.result) = x.reg(o[0])[k];
          else x.each([&](std::uint32_t j) { return j == k ? *x.reg(o[1]) : x.reg(o[0])[j]; });
          break;
        }
        case OpTranspose: {
          const std::uint32_t c = m_.types[i.type].count, rows = m_.types[i.type].leaves / c;
          x.each([&](std::uint32_t k) { return x.reg(o[0])[k % rows * c + k / rows]; });
          break;
        }
        case OpSampledImage:
          x.reg(i.result)[0] = *x.reg(o[0]);
          x.reg(i.result)[1] = *x.reg(o[1]);
          break;
        case OpImage: *x.reg(i.result) = *x.reg(o[0]); break;
        case OpImageSampleExplicitLod:
        case OpImageFetch:
        case OpImageRead:
        case OpImageGather: x.image(); break;
        case OpImageWrite: {
          x.out.stored = true;
          x.out.at = {x.word(o[1], 0), x.word(o[1], 1)};
          const std::uint32_t n = x.leaves(o[2]);
          const bool real = (x.type_of(o[2]).kind == Type::Vector ? m_.types[x.type_of(o[2]).of] : x.type_of(o[2])).kind == Type::Float;
          for (std::uint32_t k = 0; k < 4; ++k) {
            const Leaf l = k < n ? x.read(o[2], k) : Leaf{};
            x.out.bits[k] = l.v;
            x.out.odd[k].reset();
            if (!real || !odd_bits(l.v)) continue;
            if (!l.from) x.out.odd[k] = Fault{{}, "a value given to it"};
            else {
              const Instruction& b = m_.instructions[l.from - 1];
              x.out.odd[k] = fault_at(l.from - 1, born(b.op, b.op == OpExtInst ? m_.words[b.at + 1] : 0, std::isnan(as_float(l.v))));
            }
          }
          if (!call_) break;
          for (const auto& odd : x.out.odd)
            if (odd) {
              x.out.stored = false;
              x.out.fault = Fault{odd->at.line ? odd->at : fault_at(pc, {}).at, "gives what is no finite number, from " + odd->what};
              return std::move(x.out);
            }
          x.out.writes.push_back({x.out.at, x.out.bits, pc});
          break;
        }
        case OpImageQuerySizeLod:
        case OpImageQuerySize: {
          const RunTexture& t = x.texture(*x.reg(o[0]));
          const std::uint32_t level = i.op == OpImageQuerySizeLod ? x.word(o[1]) : 0;
          x.each([&](std::uint32_t k) { return Leaf{RunnerOps::size_at(k ? t.height : t.width, level), 0}; });
          break;
        }
        case OpImageQueryLevels: x.put(0, x.texture(*x.reg(o[0])).levels); break;

        case OpConvertFToU:
        case OpConvertFToS: {
          const bool s = i.op == OpConvertFToS;
          x.each([&](std::uint32_t k) {
            const Leaf l = x.read(o[0], k);
            const double v = std::trunc(double(as_float(l.v)));
            if (!(v >= (s ? -2147483648.0 : 0.0) && v <= (s ? 2147483647.0 : 4294967295.0)))
              x.stop(std::string("turns ") + (std::isnan(v) ? "what is no number (NaN), from " + x.cause(l) : std::to_string(as_float(l.v))) + " into " + (s ? "an int" : "a uint") +
                     ", which cannot hold it; two devices answer that differently");
            return Leaf{s ? std::uint32_t(std::int32_t(v)) : std::uint32_t(v), 0};
          });
          break;
        }
        case OpConvertSToF: x.each([&](std::uint32_t k) { return Leaf{as_bits(float(as_int(x.word(o[0], k)))), 0}; }); break;
        case OpConvertUToF: x.each([&](std::uint32_t k) { return Leaf{as_bits(float(x.word(o[0], k))), 0}; }); break;
        case OpBitcast:
          if (i.file && m_.strings[i.file] == "palladion/graph/rounding.slang")  // the engine rounds what the shader returned
            for (std::uint32_t k = 0; k < x.leaves(o[0]); ++k)
              if (const Leaf l = x.reg(o[0])[k]; odd_bits(l.v)) throw Runner::Stop{std::string(std::isnan(as_float(l.v)) ? "returns what is no number (NaN), from " : "returns an infinite number, from ") + x.cause(l), l.from};
          x.each([&](std::uint32_t k) {
            Leaf l = x.reg(o[0])[k];
            if (!l.from && odd_bits(l.v)) l.from = pc + 1;
            return l;
          });
          break;

        case OpSNegate: x.words1([](std::uint32_t a) { return 0u - a; }); break;
        case OpFNegate: x.floats1([](float a) { return -a; }); break;
        case OpIAdd: x.words2([](std::uint32_t a, std::uint32_t b) { return a + b; }); break;
        case OpISub: x.words2([](std::uint32_t a, std::uint32_t b) { return a - b; }); break;
        case OpIMul: x.words2([](std::uint32_t a, std::uint32_t b) { return a * b; }); break;
        case OpFAdd: x.floats2([](float a, float b) { return a + b; }); break;
        case OpFSub: x.floats2([](float a, float b) { return a - b; }); break;
        case OpFMul: x.floats2([](float a, float b) { return a * b; }); break;
        case OpFDiv: x.floats2([](float a, float b) { return a / b; }); break;
        case OpFRem: x.floats2([](float a, float b) { return std::fmod(a, b); }); break;
        case OpFMod: x.floats2([](float a, float b) { return a - b * std::floor(a / b); }); break;
        case OpUDiv:
        case OpUMod:
        case OpSDiv:
        case OpSRem:
        case OpSMod:
          x.words2([&](std::uint32_t a, std::uint32_t b) -> std::uint32_t {
            if (!b) x.stop("divides a whole number by 0, which two devices answer differently");
            if (i.op == OpUDiv) return a / b;
            if (i.op == OpUMod) return a % b;
            const std::int64_t p = as_int(a), q = as_int(b);
            if (i.op == OpSDiv) return std::uint32_t(p / q);
            const std::int64_t rest = p % q;
            return std::uint32_t(i.op == OpSMod && rest && (rest < 0) != (q < 0) ? rest + q : rest);
          });
          break;
        case OpVectorTimesScalar:
        case OpMatrixTimesScalar: x.each([&](std::uint32_t k) { return x.mul(x.read(o[0], k), x.read(o[1], 0)); }); break;
        case OpVectorTimesMatrix: {
          const std::uint32_t rows = x.leaves(o[0]);
          x.each([&](std::uint32_t k) { return x.dot(o[0], o[1], rows, 0, k * rows); });
          break;
        }
        case OpMatrixTimesVector: {
          const std::uint32_t rows = m_.types[i.type].leaves, columns = x.leaves(o[1]);
          x.each([&](std::uint32_t k) { return x.dot(o[0], o[1], columns, k, 0, rows); });
          break;
        }
        case OpMatrixTimesMatrix: {
          const std::uint32_t inner = x.type_of(o[0]).count, rows = x.leaves(o[0]) / inner;
          x.each([&](std::uint32_t k) { return x.dot(o[0], o[1], inner, k % rows, k / rows * inner, rows); });
          break;
        }
        case OpOuterProduct: {
          const std::uint32_t rows = x.leaves(o[0]);
          x.each([&](std::uint32_t k) { return x.mul(x.read(o[0], k % rows), x.read(o[1], k / rows)); });
          break;
        }
        case OpDot: x.each([&](std::uint32_t) { return x.dot(o[0], o[1], x.leaves(o[0])); }); break;
        case OpIAddCarry:
        case OpISubBorrow:
        case OpUMulExtended:
        case OpSMulExtended: {
          const std::uint32_t n = x.leaves(o[0]);
          for (std::uint32_t k = 0; k < n; ++k) {
            const std::uint32_t a = x.word(o[0], k), b = x.word(o[1], k);
            const std::uint64_t wide = i.op == OpSMulExtended ? std::uint64_t(std::int64_t(as_int(a)) * as_int(b)) : i.op == OpUMulExtended ? std::uint64_t(a) * b
                                       : i.op == OpIAddCarry ? std::uint64_t(a) + b : std::uint64_t(a < b) << 32 | (a - b);
            const std::uint32_t none = std::exchange(x.unset, 0);
            x.reg(i.result)[k] = RunnerOps::made({std::uint32_t(wide), 0}, none);
            x.reg(i.result)[n + k] = RunnerOps::made({std::uint32_t(wide >> 32), 0}, none);
          }
          break;
        }
        case OpAny:
        case OpAll: {
          const bool any = i.op == OpAny, one = x.among(any, x.leaves(o[0]), [&](std::uint32_t k) { return x.reg(o[0])[k]; });
          x.put(0, one == any);
          break;
        }
        case OpIsNan: x.words1([](std::uint32_t a) { return std::isnan(as_float(a)); }); break;
        case OpIsInf: x.words1([](std::uint32_t a) { return std::isinf(as_float(a)); }); break;
        case OpLogicalEqual:
        case OpIEqual: x.words2([](std::uint32_t a, std::uint32_t b) { return a == b; }); break;
        case OpLogicalNotEqual:
        case OpINotEqual: x.words2([](std::uint32_t a, std::uint32_t b) { return a != b; }); break;
        case OpLogicalOr:
        case OpLogicalAnd: {
          const bool any = i.op == OpLogicalOr;
          x.each([&](std::uint32_t k) { return Leaf{x.among(any, 2, [&](std::uint32_t j) { return x.reg(o[j])[k]; }) == any, 0}; });
          break;
        }
        case OpLogicalNot: x.words1([](std::uint32_t a) { return !a; }); break;
        case OpSelect: {
          const std::uint32_t n = x.leaves(o[0]);
          x.each([&](std::uint32_t k) { return x.reg(x.word(o[0], n == 1 ? 0 : k % n) ? o[1] : o[2])[k]; });
          break;
        }
        case OpUGreaterThan: x.words2([](std::uint32_t a, std::uint32_t b) { return a > b; }); break;
        case OpUGreaterThanEqual: x.words2([](std::uint32_t a, std::uint32_t b) { return a >= b; }); break;
        case OpULessThan: x.words2([](std::uint32_t a, std::uint32_t b) { return a < b; }); break;
        case OpULessThanEqual: x.words2([](std::uint32_t a, std::uint32_t b) { return a <= b; }); break;
        case OpSGreaterThan: x.words2([](std::uint32_t a, std::uint32_t b) { return as_int(a) > as_int(b); }); break;
        case OpSGreaterThanEqual: x.words2([](std::uint32_t a, std::uint32_t b) { return as_int(a) >= as_int(b); }); break;
        case OpSLessThan: x.words2([](std::uint32_t a, std::uint32_t b) { return as_int(a) < as_int(b); }); break;
        case OpSLessThanEqual: x.words2([](std::uint32_t a, std::uint32_t b) { return as_int(a) <= as_int(b); }); break;
        case OpFOrdEqual: x.compare([](float a, float b) { return a == b; }); break;
        case OpFUnordEqual: x.compare([](float a, float b) { return !(a < b || a > b); }); break;
        case OpFOrdNotEqual: x.compare([](float a, float b) { return a < b || a > b; }); break;
        case OpFUnordNotEqual: x.compare([](float a, float b) { return a != b; }); break;
        case OpFOrdLessThan: x.compare([](float a, float b) { return a < b; }); break;
        case OpFUnordLessThan: x.compare([](float a, float b) { return !(a >= b); }); break;
        case OpFOrdGreaterThan: x.compare([](float a, float b) { return a > b; }); break;
        case OpFUnordGreaterThan: x.compare([](float a, float b) { return !(a <= b); }); break;
        case OpFOrdLessThanEqual: x.compare([](float a, float b) { return a <= b; }); break;
        case OpFUnordLessThanEqual: x.compare([](float a, float b) { return !(a > b); }); break;
        case OpFOrdGreaterThanEqual: x.compare([](float a, float b) { return a >= b; }); break;
        case OpFUnordGreaterThanEqual: x.compare([](float a, float b) { return !(a < b); }); break;

        case OpShiftRightLogical:
        case OpShiftRightArithmetic:
        case OpShiftLeftLogical:
          x.words2([&](std::uint32_t a, std::uint32_t b) -> std::uint32_t {
            if (b > 31) x.stop("shifts by " + std::to_string(as_int(b)) + " bits, which two devices answer differently");
            return i.op == OpShiftLeftLogical ? a << b : i.op == OpShiftRightLogical ? a >> b : std::uint32_t(as_int(a) >> b);
          });
          break;
        case OpBitwiseOr: x.words2([](std::uint32_t a, std::uint32_t b) { return a | b; }); break;
        case OpBitwiseXor: x.words2([](std::uint32_t a, std::uint32_t b) { return a ^ b; }); break;
        case OpBitwiseAnd: x.words2([](std::uint32_t a, std::uint32_t b) { return a & b; }); break;
        case OpNot: x.words1([](std::uint32_t a) { return ~a; }); break;
        case OpBitReverse:
          x.words1([](std::uint32_t a) {
            std::uint32_t v = 0;
            for (int k = 0; k < 32; ++k) v |= (a >> k & 1) << (31 - k);
            return v;
          });
          break;
        case OpBitCount: x.words1([](std::uint32_t a) { return std::uint32_t(std::popcount(a)); }); break;
        case OpBitFieldInsert:
        case OpBitFieldSExtract:
        case OpBitFieldUExtract: {
          const bool insert = i.op == OpBitFieldInsert;
          const std::uint32_t from = x.word(o[insert ? 2 : 1]), n = x.word(o[insert ? 3 : 2]);
          if (from > 32 || n > 32 || from + n > 32) x.stop("reads or writes bits past the 32 of a number");
          const std::uint32_t mask = n == 32 ? ~0u : (1u << n) - 1;
          x.each([&](std::uint32_t k) {
            const std::uint32_t a = x.word(o[0], k);
            if (!n) return Leaf{insert ? a : 0, 0};
            if (insert) return Leaf{(a & ~(mask << from)) | (x.word(o[1], k) & mask) << from, 0};
            const std::uint32_t v = a >> from & mask;
            return Leaf{i.op == OpBitFieldSExtract && v >> (n - 1) ? v | ~mask : v, 0};
          });
          break;
        }
        case OpExtInst: x.standard(o[1]); break;
        default: x.stop("does what the checker does not know (operation " + std::to_string(i.op) + ")");
      }
    }
  } catch (Stop& s) {
    x.out.stored = false;
    if (s.from) {
      x.out.fault = fault_at(s.from - 1, std::move(s.what));
      if (!x.out.fault->at.line && author) x.out.fault = fault_at(author, std::move(x.out.fault->what));
      return std::move(x.out);
    }
    x.out.fault = author && m_.instructions[pc].file && engines_[m_.instructions[pc].file] ? fault_at(author, std::move(s.what)) : fault_at(pc, std::move(s.what));
    if (!x.out.fault->at.line && author) x.out.fault = fault_at(author, std::move(x.out.fault->what));
  }
  return std::move(x.out);
}

}  // namespace palladion::shaderc
