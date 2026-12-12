// fastdiv_check: exact.slang's div_rn and div_rn_fast transcribed to C++, compared bit for bit (G2_FASTDIV's proof).
//   c++ -O2 -std=c++20 spikes/tier0n/g2/tools/fastdiv_check.cpp -o fastdiv_check && ./fastdiv_check [N]
// The native quotient div_rn_fast starts from is modelled two ways, and every case is run with each model value:
//   - the specification bound: every float within 2.5 ulp of the exact quotient ma / mb (Vulkan's and Metal's bound
//     on float division; the interval is decided in exact integer arithmetic);
//   - the correctly rounded quotient moved by -2..+2 floats (nextafter), which near a power of two exceeds 2.5 ulp.
// Cases: edge values (zeros, infinities, NaN, subnormals, powers of two, the mantissa extremes), the ranges G2's
// callers give (flatten i / k with k <= 4096, a slope dx / dy of grid integers below 2^25, the area's
// (F1 - F0) / du), and N random bit patterns. Exit 1 on any mismatch; the most correction steps any case took is
// printed (the kernel allows 4 each way).
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <stdexcept>
#include <vector>

namespace {

float asfloat(uint32_t u) { return std::bit_cast<float>(u); }
uint32_t asuint(float f) { return std::bit_cast<uint32_t>(f); }
uint32_t firstbithigh(uint32_t v) { return 31u - uint32_t(std::countl_zero(v)); }

void unpack_f32(float x, uint32_t& m, int& e) {
  uint32_t bits = asuint(x) & 0x7fffffffu;
  int be = int(bits >> 23);
  m = bits & 0x7fffffu;
  if (be == 0) {
    uint32_t s = firstbithigh(m);
    m = m << (23u - s);
    be = 1 - int(23u - s);
  } else {
    m |= 0x800000u;
  }
  e = be;
}
float pack_f32(uint32_t sign, uint32_t Q, int s, int hc, bool fnz) {
  int be = s + 150;
  if (be >= 1) {
    if (hc > 0 || (hc == 0 && (Q & 1u) != 0u)) Q += 1u;
    if (Q == 0x1000000u) { Q = 0x800000u; be += 1; }
    if (be >= 255) return asfloat(sign | 0x7f800000u);
    return asfloat(sign | (uint32_t(be) << 23) | (Q & 0x7fffffu));
  }
  int d = 1 - be;
  if (d >= 26) return asfloat(sign);
  uint32_t low = Q & ((1u << uint32_t(d)) - 1u), half = 1u << uint32_t(d - 1);
  uint32_t q = Q >> uint32_t(d);
  if (low > half || (low == half && (fnz || (q & 1u) != 0u))) q += 1u;
  return asfloat(sign | q);
}
// the specials both share
bool special(float a, float b, uint32_t sign, float& out) {
  if (std::isnan(a) || std::isnan(b)) return out = asfloat(0x7fc00000u), true;
  if (std::isinf(a)) return out = std::isinf(b) ? asfloat(0x7fc00000u) : asfloat(sign | 0x7f800000u), true;
  if (std::isinf(b)) return out = asfloat(sign), true;
  if (b == 0.0f) return out = a == 0.0f ? asfloat(0x7fc00000u) : asfloat(sign | 0x7f800000u), true;
  if (a == 0.0f) return out = asfloat(sign), true;
  return false;
}
float div_rn(float a, float b) {
  uint32_t sign = (asuint(a) ^ asuint(b)) & 0x80000000u;
  float o;
  if (special(a, b, sign, o)) return o;
  uint32_t ma, mb;
  int ea, eb;
  unpack_f32(a, ma, ea);
  unpack_f32(b, mb, eb);
  uint32_t sh = ma >= mb ? 23u : 24u;
  uint64_t N = uint64_t(ma) << sh;
  uint64_t Q64 = N / uint64_t(mb);
  uint32_t r = uint32_t(N - Q64 * uint64_t(mb));
  uint64_t r2 = uint64_t(r) * 2u;
  int hc = r2 > uint64_t(mb) ? 1 : (r2 == uint64_t(mb) ? 0 : -1);
  return pack_f32(sign, uint32_t(Q64), ea - eb - int(sh), hc, r != 0u);
}
int g_steps_max = 0;
// The inner quotient step's contract (exact.slang): both mantissas in [2^23, 2^24). Checked in every build (not
// assert(), which the release preset compiles out).
struct ContractBroken : std::logic_error {
  using std::logic_error::logic_error;
};
// Q = floor(ma 2^sh / mb) and its remainder, from the native quotient t (exact.slang div_rn_fast's inner step)
void quotient_step(uint32_t ma, uint32_t mb, uint32_t sh, float t, uint32_t& q_out, int32_t& r_out) {
  if (ma < 0x800000u || ma > 0xFFFFFFu || mb < 0x800000u || mb > 0xFFFFFFu)
    throw ContractBroken("quotient_step: a mantissa outside [2^23, 2^24)");
  uint32_t q = uint32_t(std::floor(t * (sh == 23u ? 8388608.0f : 16777216.0f)));
  int32_t r = int32_t((ma << sh) - q * mb);
  int steps = 0;
  for (uint32_t i = 0; i < 4u; ++i)
    if (r < 0) { q -= 1u; r += int32_t(mb); ++steps; }
  for (uint32_t i = 0; i < 4u; ++i)
    if (r >= int32_t(mb)) { q += 1u; r -= int32_t(mb); ++steps; }
  if (steps > g_steps_max) g_steps_max = steps;
  q_out = q;
  r_out = r;
}
uint64_t n_cases = 0, n_bad = 0, n_tested = 0;
// the native quotient's stand-in: `pick` indexes the model values for (ma, mb) (spec interval, then nextafter skews)
std::vector<float> natives(uint32_t ma, uint32_t mb) {
  std::vector<float> v;
  const float rn = float(ma) / float(mb);  // correctly rounded on the CPU
  // the spec interval: floats t with |t mb - ma| <= 2.5 ulp(ma / mb) mb, in units of 2^-48 (t 2^48 is an integer
  // for every float in [2^-24, 4))
  const unsigned __int128 A = (unsigned __int128)ma << 48;
  const unsigned __int128 tol = (unsigned __int128)5 * mb << (ma >= mb ? 24 : 23);  // 2.5 ulp 2^48 mb
  auto in = [&](float t) {
    const unsigned __int128 T = (unsigned __int128)(uint64_t)std::ldexp(double(t), 48) * mb;
    return (T > A ? T - A : A - T) <= tol;
  };
  float lo = rn, hi = rn;
  while (in(std::nextafter(lo, 0.0f))) lo = std::nextafter(lo, 0.0f);
  while (in(std::nextafter(hi, INFINITY))) hi = std::nextafter(hi, INFINITY);
  for (float t = lo; t <= hi; t = std::nextafter(t, INFINITY)) v.push_back(t);
  float t = rn;
  for (int i = 0; i < 2; ++i) v.push_back(t = std::nextafter(t, INFINITY));
  t = rn;
  for (int i = 0; i < 2; ++i) v.push_back(t = std::nextafter(t, 0.0f));
  return v;
}
float div_rn_fast(float a, float b, int pick) {
  uint32_t sign = (asuint(a) ^ asuint(b)) & 0x80000000u;
  float o;
  if (special(a, b, sign, o)) return o;
  uint32_t ma, mb;
  int ea, eb;
  unpack_f32(a, ma, ea);
  unpack_f32(b, mb, eb);
  uint32_t sh = ma >= mb ? 23u : 24u;
  const std::vector<float> nv = natives(ma, mb);
  if (pick >= int(nv.size())) return div_rn(a, b);  // fewer model values for this pair: nothing to test
  ++n_tested;
  float t = nv[size_t(pick)];
  uint32_t q;
  int32_t r;
  quotient_step(ma, mb, sh, t, q, r);
  const uint32_t r2 = uint32_t(r) * 2u;
  int hc = r2 > mb ? 1 : (r2 == mb ? 0 : -1);
  return pack_f32(sign, q, ea - eb - int(sh), hc, r != 0);
}

void one(float a, float b) {
  const uint32_t want = asuint(div_rn(a, b));
  for (int pick = 0; pick < 12; ++pick) {
    ++n_cases;
    const uint32_t got = asuint(div_rn_fast(a, b, pick));
    if (got != want && n_bad++ < 20)
      std::printf("MISMATCH a=%a b=%a native #%d: div_rn %08x, fast %08x\n", double(a), double(b), pick, want, got);
  }
}

}  // namespace

int run(int argc, char** argv) {
  const uint64_t N = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 20000000ull;
  // the guard bites: a directed call of the inner step outside its contract must be refused
  for (auto [ma, mb] : {std::pair<uint32_t, uint32_t>{0x400000u, 0x800000u}, {0x800000u, 0x1000000u}, {0u, 0xC00000u}}) {
    uint32_t q;
    int32_t r;
    bool refused = false;
    try {
      quotient_step(ma, mb, 23u, float(ma) / float(mb), q, r);
    } catch (const ContractBroken&) {
      refused = true;
    }
    if (!refused) {
      std::printf("FAIL: the inner step accepted ma=%#x mb=%#x, outside its contract\n", ma, mb);
      return 1;
    }
  }
  std::printf("the guard refuses 3 directed out-of-range calls\n");
  // edge values, every pair
  std::vector<float> edge = {0.f, -0.f, INFINITY, -INFINITY, NAN, 1.f, -1.f, 2.f, 0.5f, 3.f, 7.f,
                             asfloat(1u), asfloat(0x007fffffu), asfloat(0x00800000u), asfloat(0x00400000u),
                             asfloat(0x7f7fffffu), asfloat(0x3f800001u), asfloat(0x3fffffffu), asfloat(0x4b7fffffu),
                             asfloat(0x4b000000u), asfloat(0x4b000001u), 16777215.f, 8388608.f, 33554431.f,
                             1e-38f, 1e38f, 1e-45f, 65536.f, 1.f / 3.f};
  for (float a : edge)
    for (float b : edge) one(a, b);
  // every mantissa pair's extremes and neighbours
  for (uint32_t ma : {0x800000u, 0x800001u, 0xAAAAAAu, 0xFFFFFEu, 0xFFFFFFu})
    for (uint32_t mb : {0x800000u, 0x800001u, 0xAAAAABu, 0xFFFFFEu, 0xFFFFFFu})
      for (int ea : {1, 100, 127, 254})
        for (int eb : {1, 100, 127, 254}) one(asfloat(uint32_t(ea) << 23 | (ma & 0x7fffffu)), asfloat(uint32_t(eb) << 23 | (mb & 0x7fffffu)));
  // G2's callers' ranges
  for (uint32_t k = 1; k <= 4096; ++k)  // flatten: i / k, 0 < i < k
    for (uint32_t i = 1; i < k; i += (k > 512 ? 7u : 1u)) one(float(i), float(k));
  std::mt19937_64 rng(12345);
  std::uniform_int_distribution<int32_t> grid(-(1 << 25) + 1, (1 << 25) - 1);
  for (uint64_t n = 0; n < N / 4; ++n) {  // the slope: grid integers below 2^25
    int32_t dx = grid(rng), dy = grid(rng);
    if (dy <= 0) dy = 1 - dy;
    one(float(dx), float(dy));
  }
  std::uniform_real_distribution<float> unit(-2.f, 2.f);
  std::uniform_real_distribution<float> du(1e-6f, 65536.f);
  for (uint64_t n = 0; n < N / 4; ++n) one(unit(rng), (rng() & 1) ? du(rng) : -du(rng));  // the area's ratio
  for (uint64_t n = 0; n < N / 2; ++n) {  // random bit patterns
    const float a = asfloat(uint32_t(rng())), b = asfloat(uint32_t(rng()));
    one(a, b);
  }
  // every case above reached the inner step through unpack_f32 (a ContractBroken there ends the run with an error)
  std::printf("%llu cases, %llu (case, native quotient) pairs through the estimate, %llu mismatches; most correction "
              "steps %d\n", (unsigned long long)(n_cases / 12), (unsigned long long)n_tested, (unsigned long long)n_bad,
              g_steps_max);
  return n_bad ? 1 : 0;
}

int main(int argc, char** argv) {
  try {
    return run(argc, argv);
  } catch (const ContractBroken& e) {
    std::printf("FAIL: %s (a path reached the inner step outside its contract)\n", e.what());
    return 1;
  }
}
