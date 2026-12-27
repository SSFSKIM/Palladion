// The math library's identity (C12 N1, the plan's D12; contract NX2): the functions the new path
// calls whose results the library defines (sin, cos, tan, their inverses and hyperbolics, exp,
// exp2, expm1, log, log1p, log2, pow, hypot, and Apple's __sincos_stret) are called inside cpp/eval/, which N1 equals
// bit for bit and does not edit; so the library's identity enters the render epoch, and whoever
// assembles the epoch on the new path hashes this in. The functions whose results are the same
// bits from any conforming library (sqrt, fabs, floor, ceil, nearbyint, fmod, fma, nextafter,
// frexp, ldexp, copysign) need nothing. pld_scene_math_census_test lists the math symbols the
// new path imports and fails, naming one, when it is in neither list.
#pragma once
#include <cstdint>
#include <span>
#include <vector>
#include <string_view>

#include "palladion/ir/hash.h"

namespace palladion::scene {

/// A hash of the bytes loading does not write (code, constants, tables) of every loaded image that
/// defines one of the library-defined functions below, found by symbol at run time (so a library swapped under the
/// same path is a new identity). Computed once per process.
const ir::Hash& math_library_identity();
/// The loaded byte ranges the identity hashes, image by image in its order (for tests and for the
/// cost of computing it: the identity is their hash).
std::vector<std::span<const std::uint8_t>> math_library_ranges();

/// The two lists of D12, by C name.
std::span<const std::string_view> math_functions_exact();    // the same bits from any conforming library
std::span<const std::string_view> math_functions_library();  // defined by the library: its identity covers them

}  // namespace palladion::scene
