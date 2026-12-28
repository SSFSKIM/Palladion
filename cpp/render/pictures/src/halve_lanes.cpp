#include "halve_lanes.h"

#include <cstring>
#include <initializer_list>

#include "palladion/ir/srgb_series.h"

namespace palladion::render::pictures::lanes {
namespace {

// Of two vectors of whole texels, `firsts` has the first of each two texels, and `seconds` the second.
namespace base {
constexpr std::size_t kLanes = 4;
template <class V>
static inline V firsts(V a, V) { return a; }
template <class V>
static inline V seconds(V, V b) { return b; }
#include "halve_lanes.inc"
}  // namespace base

#if defined(__x86_64__)
#pragma clang attribute push(__attribute__((target("avx2"))), apply_to = function)
namespace avx2 {
constexpr std::size_t kLanes = 8;
template <class V>
static inline V firsts(V a, V b) { return __builtin_shufflevector(a, b, 0, 1, 2, 3, 8, 9, 10, 11); }
template <class V>
static inline V seconds(V a, V b) { return __builtin_shufflevector(a, b, 4, 5, 6, 7, 12, 13, 14, 15); }
#include "halve_lanes.inc"
}  // namespace avx2
#pragma clang attribute pop
#pragma clang attribute push(__attribute__((target("avx512f,avx512bw,avx512dq,avx512vl"))), apply_to = function)
namespace avx512 {
constexpr std::size_t kLanes = 16;
template <class V>
static inline V firsts(V a, V b) { return __builtin_shufflevector(a, b, 0, 1, 2, 3, 8, 9, 10, 11, 16, 17, 18, 19, 24, 25, 26, 27); }
template <class V>
static inline V seconds(V a, V b) { return __builtin_shufflevector(a, b, 4, 5, 6, 7, 12, 13, 14, 15, 20, 21, 22, 23, 28, 29, 30, 31); }
#include "halve_lanes.inc"
}  // namespace avx512
#pragma clang attribute pop
#endif

}  // namespace

const Halve* halve_named(const char* name) {
  if (std::strcmp(name, "base") == 0) return &base::kHalve;
#if defined(__x86_64__)
  if (std::strcmp(name, "avx2") == 0 && __builtin_cpu_supports("avx2")) return &avx2::kHalve;
  if (std::strcmp(name, "avx512") == 0 && __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512bw") && __builtin_cpu_supports("avx512dq") &&
      __builtin_cpu_supports("avx512vl"))
    return &avx512::kHalve;
#endif
  return nullptr;
}

const Halve& halve() {
  static const Halve& widest = *[] {
    for (const char* name : {"avx512", "avx2"})
      if (const Halve* h = halve_named(name)) return h;
    return &base::kHalve;
  }();
  return widest;
}

}  // namespace palladion::render::pictures::lanes
