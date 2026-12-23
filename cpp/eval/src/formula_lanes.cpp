#include "formula_lanes.h"

#include <cstring>
#include <limits>

namespace palladion::eval::lanes {

namespace base {
#include "formula_lanes.inc"
}  // namespace base

#if defined(__x86_64__)
#pragma clang attribute push(__attribute__((target("avx2"))), apply_to = function)
namespace avx2 {
#include "formula_lanes.inc"
}  // namespace avx2
#pragma clang attribute pop
#pragma clang attribute push(__attribute__((target("avx512f,avx512dq,avx512vl"))), apply_to = function)
namespace avx512 {
#include "formula_lanes.inc"
}  // namespace avx512
#pragma clang attribute pop
#endif

const Kernels* kernels_named(bool wide, const char* name) {
  if (std::strcmp(name, "base") == 0) return wide ? &base::kWide : &base::kOne;
#if defined(__x86_64__)
  if (std::strcmp(name, "avx2") == 0 && __builtin_cpu_supports("avx2")) return wide ? &avx2::kWide : &avx2::kOne;
  if (std::strcmp(name, "avx512") == 0 && __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512dq") &&
      __builtin_cpu_supports("avx512vl"))
    return wide ? &avx512::kWide : &avx512::kOne;
#endif
  return nullptr;
}

const Kernels& kernels(bool wide) {
  static const Kernels* const chosen[2] = {[] {
                                             const Kernels* k = kernels_named(false, "avx2");
                                             return k ? k : kernels_named(false, "base");
                                           }(),
                                           [] {
                                             for (const char* name : {"avx512", "avx2"})
                                               if (const Kernels* k = kernels_named(true, name)) return k;
                                             return kernels_named(true, "base");
                                           }()};
  return *chosen[wide];
}

}  // namespace palladion::eval::lanes
