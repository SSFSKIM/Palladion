// tier0n-gpu-selftest: the GPU layer works and the exactness the spike's kernels rely on holds on this device.
// Checks, each over random and edge inputs against the CPU (IEEE): div_rn and sqrt_rn (exact.slang) correctly
// rounded; whether the device's own float division, sqrt, double division and double sqrt are (reported, not
// required); no fused multiply-add under the NoContraction pass; subgroup ballot at width 32; indirect dispatch.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "tier0n/gpu.h"

extern const uint32_t tier0n_spv_selftest[];
extern const size_t tier0n_spv_selftest_words;

using namespace tier0n::gpu;

namespace {

uint32_t fbits(float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  return u;
}
float bitsf(uint32_t u) {
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}
bool same(float a, float b) { return fbits(a) == fbits(b) || (std::isnan(a) && std::isnan(b)); }

}  // namespace

int main(int argc, char** argv) {
  Options o;
  o.validation = argc > 1 && std::strcmp(argv[1], "--validation") == 0;
  auto dev = vulkan(o);
  const Info& inf = dev->info();
  std::printf("device: %s | %s | subgroup %u | fp64 %d int64 %d int64 atomics %d rebar %d | ts %.3f ns\n",
              inf.adapter.c_str(), inf.driver.c_str(), inf.subgroup, inf.fp64, inf.int64, inf.int64_atomics, inf.rebar,
              inf.timestamp_ns);
  std::printf("float controls: denorm preserve %d/%d, RTE %d/%d, signed zero inf nan %d/%d (float32/float64)\n",
              inf.denorm32, inf.denorm64, inf.rte32, inf.rte64, inf.sz32, inf.sz64);
  std::span<const uint32_t> spv(tier0n_spv_selftest, tier0n_spv_selftest_words);
  Kernel* k = dev->kernel(spv, "exact_test");
  Kernel* ka = dev->kernel(spv, "set_args");
  const uint32_t N = 1u << 22;
  Buffer* in = dev->create(uint64_t(N) * 16, Mem::Upload);
  Buffer* out = dev->create(uint64_t(N) * 8, Mem::Readback);
  Buffer* args = dev->create(64, Mem::Device);
  dev->bind(0, in);
  dev->bind(1, out);
  dev->bind(2, args);
  std::mt19937_64 rng(20261211);
  int failures = 0;
  auto run = [&](uint32_t mode, uint32_t n, bool indirect) {
    uint32_t push[4] = {n, mode, 0, 0};
    Encoder* e = dev->begin();
    if (indirect) {
      e->dispatch(ka, 1, 1, 1, push, 16);
      e->barrier();
      e->dispatch_indirect(k, args, 0, push, 16);
    } else {
      e->dispatch(k, (n + 63) / 64, 1, 1, push, 16);
    }
    e->barrier();
    dev->wait(dev->submit(e));
  };
  // float inputs: random bit patterns of finite floats, plus edge sets
  auto* fin = static_cast<uint32_t*>(in->map);
  std::vector<float> A(N), B(N), C(N);
  for (uint32_t i = 0; i < N; ++i) {
    uint32_t sel = i % 8;
    float a, b, c;
    auto rf = [&]() {
      for (;;) {
        float f = bitsf(uint32_t(rng()));
        if (std::isfinite(f)) return f;
      }
    };
    if (sel < 3) {
      a = rf();
      b = rf();
    } else if (sel < 6) {  // the spike's ranges: moderate magnitudes and small integers
      std::uniform_real_distribution<float> u(-4096.f, 4096.f);
      a = u(rng);
      b = u(rng);
      if (sel == 5) {
        a = float(rng() % 4096);
        b = float(1 + rng() % 4096);
      }
    } else if (sel == 6) {  // subnormal results and operands
      a = bitsf(uint32_t(rng()) & 0x807fffffu);
      b = bitsf(0x3f800000u + (uint32_t(rng()) & 0x0fffffffu));
    } else {
      a = bitsf(uint32_t(rng()) | 0x7f000000u & 0x7f7fffffu);
      b = bitsf(uint32_t(rng()) & 0x3fffffffu);
    }
    c = rf();
    A[i] = a;
    B[i] = b;
    C[i] = c;
    fin[3 * i] = fbits(a);
    fin[3 * i + 1] = fbits(b);
    fin[3 * i + 2] = fbits(c);
  }
  auto* fo = static_cast<uint32_t*>(out->map);
  const char* names[] = {"div_rn", "sqrt_rn", "hw a/b", "hw sqrt", "a*b+c unfused", "", "", "float(double/double)"};
  for (uint32_t mode : {0u, 1u, 2u, 3u, 4u, 7u}) {
    run(mode, N, mode == 0);
    uint64_t bad = 0, first = ~0ull;
    for (uint32_t i = 0; i < N; ++i) {
      float a = A[i], b = B[i], c = C[i], want;
      switch (mode) {
        case 0: case 2: case 7: want = a / b; break;
        case 1: case 3: want = std::sqrt(std::fabs(a)); a = std::fabs(a); break;
        default: {
          volatile float p = a * b;
          want = p + c;
        }
      }
      if ((mode == 1 || mode == 3)) {
        // the GPU got the signed input: compare on non-negative inputs only
        if (std::signbit(A[i])) continue;
      }
      if (!same(bitsf(fo[i]), want)) {
        ++bad;
        if (first == ~0ull) first = i;
      }
    }
    bool required = mode == 0 || mode == 1 || mode == 4;
    std::printf("%-22s %s: %llu of %u differ from IEEE", names[mode], required ? "[required]" : "[reported]",
                (unsigned long long)bad, N);
    if (bad) std::printf(" (first: a=%a b=%a got %a)", A[first], B[first], bitsf(fo[first]));
    std::printf("\n");
    if (required && bad) ++failures;
  }
  // doubles
  auto* din = static_cast<double*>(in->map);
  std::vector<double> DA(N / 2), DB(N / 2);
  for (uint32_t i = 0; i < N / 2; ++i) {
    auto rd = [&]() {
      for (;;) {
        double d;
        uint64_t u = rng();
        std::memcpy(&d, &u, 8);
        if (std::isfinite(d)) return d;
      }
    };
    double a, b;
    if (i % 3 == 0) {
      a = rd();
      b = rd();
    } else if (i % 3 == 1) {
      a = double(bitsf(uint32_t(rng()) & 0x4fffffffu)) - double(bitsf(uint32_t(rng()) & 0x4fffffffu));
      b = double(bitsf(uint32_t(rng()) & 0x4fffffffu)) - double(bitsf(uint32_t(rng()) & 0x4fffffffu));
      if (b == 0) b = 1;
    } else {
      std::uniform_real_distribution<double> u(-1e4, 1e4);
      a = u(rng);
      b = u(rng);
    }
    DA[i] = a;
    DB[i] = b;
    din[2 * i] = a;
    din[2 * i + 1] = b;
  }
  auto* dout = static_cast<double*>(out->map);
  for (uint32_t mode : {5u, 6u, 8u}) {
    run(mode, N / 2, false);
    uint64_t bad = 0;
    for (uint32_t i = 0; i < N / 2; ++i) {
      double want;
      if (mode == 5) want = DA[i] / DB[i];
      else if (mode == 6) {
        if (DA[i] < 0) continue;
        want = std::sqrt(DA[i]);
      } else {
        volatile double p = DA[i] * DB[i];
        want = p + DA[i];
      }
      if (std::memcmp(&want, &dout[i], 8) && !(std::isnan(want) && std::isnan(dout[i]))) ++bad;
    }
    const char* nm = mode == 5 ? "double a/b" : mode == 6 ? "double sqrt" : "double a*b+a unfused";
    bool required = mode == 8;
    std::printf("%-22s %s: %llu of %u differ from IEEE\n", nm, required ? "[required]" : "[reported]",
                (unsigned long long)bad, N / 2);
    if (required && bad) ++failures;
  }
  run(9, 64, true);
  std::printf("ballot: %08x %08x (want 0xaaaaaaaa with lane count 32 in the top byte: %s)\n", fo[0], fo[33],
              fo[0] == (0xaaaaaaaau ^ (32u << 24)) ? "ok" : "BAD");
  if (fo[0] != (0xaaaaaaaau ^ (32u << 24))) ++failures;
  std::printf("%s\n", failures ? "FAIL" : "PASS");
  return failures ? 1 : 0;
}
