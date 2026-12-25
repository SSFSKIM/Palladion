#include "misses_lanes.h"

#include <cstring>

// Vectors go into and out of functions here that are always inlined, so no call has them.
#pragma clang diagnostic ignored "-Wpsabi"

namespace palladion::eval::misses {

namespace base {
#include "misses_lanes.inc"
}  // namespace base

#if defined(__x86_64__)
#pragma clang attribute push(__attribute__((target("avx2"))), apply_to = function)
namespace avx2 {
#include "misses_lanes.inc"
}  // namespace avx2
#pragma clang attribute pop
#pragma clang attribute push(__attribute__((target("avx512f,avx512dq,avx512vl"))), apply_to = function)
namespace avx512 {
#include "misses_lanes.inc"
}  // namespace avx512
#pragma clang attribute pop
#endif

const Kernels* kernels_named(const char* name) {
  if (std::strcmp(name, "base") == 0) return &base::kThese;
#if defined(__x86_64__)
  if (std::strcmp(name, "avx2") == 0 && __builtin_cpu_supports("avx2")) return &avx2::kThese;
  if (std::strcmp(name, "avx512") == 0 && __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512dq") && __builtin_cpu_supports("avx512vl"))
    return &avx512::kThese;
#endif
  return nullptr;
}

const Kernels& kernels() {
  static const Kernels* const chosen = [] {
    for (const char* name : {"avx512", "avx2"})
      if (const Kernels* k = kernels_named(name)) return k;
    return &base::kThese;
  }();
  return *chosen;
}

}  // namespace palladion::eval::misses
