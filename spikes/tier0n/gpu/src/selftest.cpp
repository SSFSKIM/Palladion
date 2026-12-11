// tier0n-gpu-selftest [--backend vulkan|metal] [--validation]: the GPU layer works and the exactness the spike's
// kernels rely on holds on this device. Checks, each over random and edge inputs against the CPU (IEEE): div_rn and
// sqrt_rn (exact.slang) correctly rounded; whether the device's own float division, sqrt, double division and double
// sqrt are (reported, not required); no fused multiply-add under the NoContraction pass (Metal: the contraction-off
// pragmas); the double tests where the device has binary64 (not Metal); subgroup ballot at width 32; WaveReadLaneAt
// at a lane chosen per thread (a shuffle); signed 32 x 32 -> 64-bit products; indirect dispatch. Reported: timestamps
// around a long dispatch, and around a short one queued behind a long one.
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "tier0n/gpu.h"

tier0n::gpu::Module tier0n_mod_selftest();
#ifdef __APPLE__
tier0n::gpu::Module tier0n_mod_selftest_metal();
#endif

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
  std::string backend = "vulkan";
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--validation") == 0) {
      o.validation = true;
    } else if (std::strcmp(argv[i], "--backend") == 0 && i + 1 < argc) {
      backend = argv[++i];
    } else {
      std::fprintf(stderr, "usage: tier0n-gpu-selftest [--backend vulkan|metal] [--validation]\n");
      return 2;
    }
  }
  std::unique_ptr<Device> dev;
  Module mod;
  if (backend == "vulkan") {
    dev = vulkan(o);
    mod = tier0n_mod_selftest();
#ifdef __APPLE__
  } else if (backend == "metal") {
    dev = metal(o);
    mod = tier0n_mod_selftest_metal();
#endif
  } else {
    std::fprintf(stderr, "tier0n-gpu-selftest: no backend %s in this build\n", backend.c_str());
    return 2;
  }
  // the double tests run where the module has them (the Metal build drops them: TIER0N_NO_FP64)
  const bool fp64_tests = backend == "vulkan";
  const Info& inf = dev->info();
  std::printf("device: %s | %s | %s | subgroup %u | fp64 %d int64 %d int64 atomics %d rebar %d | ts %.3f ns\n",
              inf.backend.c_str(), inf.adapter.c_str(), inf.driver.c_str(), inf.subgroup, inf.fp64, inf.int64,
              inf.int64_atomics, inf.rebar, inf.timestamp_ns);
  std::printf("float controls: denorm preserve %d/%d, RTE %d/%d, signed zero inf nan %d/%d (float32/float64)\n",
              inf.denorm32, inf.denorm64, inf.rte32, inf.rte64, inf.sz32, inf.sz64);
  Kernel* k = dev->kernel(mod, "exact_test");
  Kernel* ka = dev->kernel(mod, "set_args");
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
    if (mode == 7 && !fp64_tests) {
      std::printf("%-22s [reported]: not built (no fp64)\n", names[mode]);
      continue;
    }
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
  if (fp64_tests) {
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
  } else {
    std::printf("double tests: not built (no fp64)\n");
  }
  run(9, 64, true);
  std::printf("ballot: %08x %08x (want 0xaaaaaaaa with lane count 32 in the top byte: %s)\n", fo[0], fo[33],
              fo[0] == (0xaaaaaaaau ^ (32u << 24)) ? "ok" : "BAD");
  if (fo[0] != (0xaaaaaaaau ^ (32u << 24))) ++failures;
  // WaveReadLaneAt at a lane chosen per thread: lane j of a subgroup reads lane s[j] (the subgroups being the
  // dispatch's consecutive runs of 32 threads, which the kernel's own lane index confirms)
  {
    auto* u = static_cast<uint32_t*>(in->map);
    std::vector<uint32_t> V(N), S(N);
    for (uint32_t i = 0; i < N; ++i) {
      V[i] = uint32_t(rng());
      S[i] = uint32_t(rng());
      u[i] = V[i];
      u[N + i] = S[i];
    }
    run(10, N, false);
    uint64_t bad = 0, lanes = 0, first = ~0ull;
    for (uint32_t i = 0; i < N; ++i) {
      if (fo[2 * i + 1] != (i & 31u)) ++lanes;
      if (fo[2 * i] != V[(i & ~31u) + (S[i] & 31u)]) {
        ++bad;
        if (first == ~0ull) first = i;
      }
    }
    std::printf("%-22s [required]: %llu of %u differ, %llu lanes out of order", "shuffle (read lane at)",
                (unsigned long long)bad, N, (unsigned long long)lanes);
    if (bad) std::printf(" (first: thread %llu lane %u got %08x)", (unsigned long long)first, S[first] & 31u, fo[2 * first]);
    std::printf("\n");
    if (bad || lanes) ++failures;
  }
  // signed 32 x 32 -> 64-bit products: random words, random by small (|b| < 2^16), and every pair of edge values
  {
    const int32_t edge[] = {INT32_MIN, INT32_MIN + 1, -65536, -65535, -2, -1, 0, 1, 2, 65535, 65536, INT32_MAX - 1,
                            INT32_MAX};
    const uint32_t E = sizeof edge / sizeof edge[0];
    auto* u = static_cast<uint32_t*>(in->map);
    std::vector<int32_t> PA(N), PB(N);
    for (uint32_t i = 0; i < N; ++i) {
      int32_t a = int32_t(uint32_t(rng())), b = int32_t(uint32_t(rng()));
      if (i % 4 == 2) {
        a = edge[(i / 4) % E];
        b = edge[(i / 4 / E) % E];
      } else if (i % 4 == 3) {
        b >>= 16;
      }
      PA[i] = a;
      PB[i] = b;
      u[2 * i] = uint32_t(a);
      u[2 * i + 1] = uint32_t(b);
    }
    run(11, N, false);
    uint64_t bad = 0, first = ~0ull;
    for (uint32_t i = 0; i < N; ++i) {
      uint64_t want = uint64_t(int64_t(PA[i]) * int64_t(PB[i]));
      if (fo[2 * i] != uint32_t(want) || fo[2 * i + 1] != uint32_t(want >> 32)) {
        ++bad;
        if (first == ~0ull) first = i;
      }
    }
    std::printf("%-22s [required]: %llu of %u differ", "int32 x int32 -> int64", (unsigned long long)bad, N);
    if (bad)
      std::printf(" (first: %d * %d got %08x%08x)", PA[first], PB[first], fo[2 * first + 1], fo[2 * first]);
    std::printf("\n");
    if (bad) ++failures;
  }
  // Timestamps (reported): a long dispatch between two stamps, and a short one between two stamps submitted right
  // behind a long unstamped one. A stamp follows the work recorded before it, so the second figure is the short
  // dispatch's; a figure near the first means a stamp was taken before earlier work completed.
  {
    uint32_t heavy[4] = {N, 0, 0, 0}, light[4] = {64, 4, 0, 0};  // div_rn over N threads; 64 threads of a*b+c
    Encoder* e = dev->begin();
    e->dispatch(k, N / 64, 1, 1, heavy, 16);
    e->barrier();
    uint64_t s_behind = dev->submit(e);
    e = dev->begin();
    e->barrier();
    e->timestamp();
    e->dispatch(k, 1, 1, 1, light, 16);
    e->barrier();
    e->timestamp();
    uint64_t s_light = dev->submit(e);
    dev->wait(s_light);
    dev->wait(s_behind);
    e = dev->begin();
    e->barrier();
    e->timestamp();
    e->dispatch(k, N / 64, 1, 1, heavy, 16);
    e->barrier();
    e->timestamp();
    auto t0 = std::chrono::steady_clock::now();
    uint64_t s_heavy = dev->submit(e);
    dev->wait(s_heavy);
    double wall = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    auto th = dev->timestamps(s_heavy), tl = dev->timestamps(s_light);
    std::printf("timestamps [reported]: long dispatch %.3f ms (%.3f ms wall from submit); short dispatch queued "
                "behind a long one %.3f ms\n",
                (th[1] - th[0]) * 1e-6, wall, (tl[1] - tl[0]) * 1e-6);
  }
  std::printf("%s\n", failures ? "FAIL" : "PASS");
  return failures ? 1 : 0;
}
