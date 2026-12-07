// The 2D sample pattern: 64 samples per pixel that contain the 3D pass's sample positions, so
// the overlay's alpha at each of them (b_s) is an exact point test (C1 FD9, binding).
//
// A pattern is N-rooks (one sample in each of 64 columns and each of 64 rows of the pixel) and
// multi-jittered (one in each cell of an 8 x 8 grid). Bit k of a coverage mask is the sample in
// row k, so a span of rows is a contiguous run of bits. The pattern is a pure function of the 3D
// positions, computed with IEEE arithmetic only (no transcendental functions), so every host
// derives the same pattern and therefore the same strip buffers. For the standard 4x positions
// it is S1's annealed pattern, which FD15's fixture figures were measured with.
#pragma once
#include <array>
#include <span>
#include <vector>

namespace palladion::render::tier0 {

inline constexpr int kSamples = 64;

struct SamplePosition {
  float x, y;  // in [0, 1) within the pixel, y down
  friend bool operator==(const SamplePosition&, const SamplePosition&) = default;
};

struct SamplePattern {
  std::array<float, kSamples> x{}, y{};  // sample k lies in row k: k / 64 <= y[k] < (k + 1) / 64
  std::vector<int> bits;                 // the mask bit of each 3D position, in the order given
  std::vector<SamplePosition> positions;  // the 3D positions, as given
};

// The standard 4x positions (Vulkan's standard sample locations, Metal's default), in sample
// order: (0.375, 0.125), (0.875, 0.375), (0.125, 0.625), (0.625, 0.875).
std::span<const SamplePosition> standard_4x();

// The pattern that contains `positions` at their exact coordinates. Throws std::invalid_argument
// when no N-rooks multi-jittered pattern can hold them: a position outside [0, 1), or two that
// share a sample row, column or 8 x 8 cell.
SamplePattern make_pattern(std::span<const SamplePosition> positions);

// make_pattern(standard_4x()), built once.
const SamplePattern& standard_pattern();

// The worst coverage error of a single straight edge across a pixel: over edge directions
// (a, b) = (T - t, t) and (-t, T - t) for t in [0, T), and over every offset, the largest
// difference between the fraction of samples on one side and the exact area there.
double single_edge_error(const SamplePattern& p, int T);

}  // namespace palladion::render::tier0
