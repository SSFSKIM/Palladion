#include "conform_lanes.h"

#include "palladion/ir/srgb_series.h"

#include <cstring>

namespace palladion::media::lanes {
namespace {

typedef uint16_t Two __attribute__((aligned(1), may_alias));  // little-endian, as every processor of ours

// Least greatest errors, in floats as `series` goes; behind each, by how much of a byte a grey is off at most.
constexpr float kHlg[] = {0.485066801f, -4.40604687f, 17.9393654f, -38.6682281f, 48.0372391f, -32.1628723f, 9.77544498f};  // of v: 0.004
// PQ's light, where 1 is 1,000 cd/m2, to the fourth root, of v: 0.05.
constexpr float kPq[] = {0.0282525774f, 1.43756652f, -6.56804562f, 39.1303864f, -137.00325f, 307.775879f, -435.903656f, 377.261261f, -181.730347f, 37.3504295f};
// What HLG's screen gives light by its own luminance y, y^0.2, of y^(1/8): 0.007.
constexpr float kScreensOwnFrom = 6.25e-6f, kScreensOwn[] = {-0.0110291094f, 0.240644664f, 1.03897393f, -0.358333051f, 0.0898037776f};
// 1 / `rolled` of the brightest, where 1 is the screen's peak, of its root, from the knee on: 0.04.
constexpr float kRolledFrom = 0.0878362676f, kRolled[] = {3.913275f, -28.5495281f, 106.893211f, -205.169357f, 232.269257f, -137.777298f, 33.3482399f};

namespace base {
constexpr size_t kLanes = 4;
#include "conform_lanes.inc"
}  // namespace base

#if defined(__x86_64__)
#pragma clang attribute push(__attribute__((target("avx2"))), apply_to = function)
namespace avx2 {
constexpr size_t kLanes = 8;
#include "conform_lanes.inc"
}  // namespace avx2
#pragma clang attribute pop
#pragma clang attribute push(__attribute__((target("avx512f,avx512bw,avx512dq,avx512vl"))), apply_to = function)
namespace avx512 {
constexpr size_t kLanes = 16;
#include "conform_lanes.inc"
}  // namespace avx512
#pragma clang attribute pop
#endif

}  // namespace

const Kernels* kernelsNamed(const char* name) {
    if (std::strcmp(name, "base") == 0) return &base::kKernels;
#if defined(__x86_64__)
    if (std::strcmp(name, "avx2") == 0 && __builtin_cpu_supports("avx2")) return &avx2::kKernels;
    if (std::strcmp(name, "avx512") == 0 && __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512bw") && __builtin_cpu_supports("avx512dq") &&
        __builtin_cpu_supports("avx512vl"))
        return &avx512::kKernels;
#endif
    return nullptr;
}

const Kernels& kernels() {
    static const Kernels& widest = *[] {
        for (const char* name : {"avx512", "avx2"})
            if (const Kernels* k = kernelsNamed(name)) return k;
        return &base::kKernels;
    }();
    return widest;
}

}  // namespace palladion::media::lanes
