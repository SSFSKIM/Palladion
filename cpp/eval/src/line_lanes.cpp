#include "line_lanes.h"

#include <cmath>
#include <cstring>

namespace palladion::eval::line {

double library_sine(bool is_sin, double x) { return is_sin ? std::sin(x) : std::cos(x); }

namespace base {
#include "line_lanes.inc"
}  // namespace base

#if defined(__x86_64__)
#pragma clang attribute push(__attribute__((target("avx2"))), apply_to = function)
namespace avx2 {
#include "line_lanes.inc"
}  // namespace avx2
#pragma clang attribute pop
#pragma clang attribute push(__attribute__((target("avx512f,avx512dq,avx512vl"))), apply_to = function)
namespace avx512 {
#include "line_lanes.inc"
}  // namespace avx512
#pragma clang attribute pop
#endif

const Kernels* kernels_named(const char* name) {
  if (std::strcmp(name, "base") == 0) return &base::kKernels;
#if defined(__x86_64__)
  if (std::strcmp(name, "avx2") == 0 && __builtin_cpu_supports("avx2")) return &avx2::kKernels;
  if (std::strcmp(name, "avx512") == 0 && __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512dq") &&
      __builtin_cpu_supports("avx512vl"))
    return &avx512::kKernels;
#endif
  return nullptr;
}

namespace {
const Kernels* widest() {
  for (const char* name : {"avx512", "avx2"})
    if (const Kernels* k = kernels_named(name)) return k;
  return kernels_named("base");
}
const Kernels* g_used = widest();
bool g_short_cuts = true;
}  // namespace

const Kernels& kernels() { return *g_used; }
bool short_cuts() { return g_short_cuts; }
Instead::Instead(const Kernels& with, bool short_cuts) : before_(g_used), short_cuts_(g_short_cuts) {
  g_used = &with, g_short_cuts = short_cuts;
}
Instead::~Instead() { g_used = before_, g_short_cuts = short_cuts_; }

}  // namespace palladion::eval::line
