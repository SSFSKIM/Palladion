// How what gives off light is cut up, as the build that sizes a film's cells, the kernels that fill them (shaders/glow) and
// their check on the processor do alike.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace palladion::ir {

/// The most cells that know by direction what they send, in one frame, and the most pieces: what a scene's cells are sized by.
inline constexpr std::uint32_t kMostGlowCells = 1u << 14, kMostGlowPieces = 1u << 20;
/// The most bits that say where along an axis of its body a piece lies.
inline constexpr std::uint32_t kMostGlowBits = 16;

/// What a colour of light counts for where one number stands for it, as in who is asked first: a pure red's or blue's shadow is
/// seen, too, so more evenly than by how bright they are.
inline constexpr std::array<double, 3> kGlowWeights{.34, .46, .20};

using Point3f = std::array<float, 3>;

/// A triangle in rows from the corner across from its shortest side, each of a width of about `side`, and every row in
/// columns: no side of a piece is longer than two of it, thin triangles are cut along alone, and together
/// the pieces are the triangle.
struct GlowCut {
  std::array<Point3f, 3> corner;  // the first is the one that the rows go out from; turned round as the triangle was
  float across = 0;               // the side facing it, in columns
  std::uint32_t rows = 1;

  static float length(const Point3f& a, const Point3f& b) {
    const float x = b[0] - a[0], y = b[1] - a[1], z = b[2] - a[2];
    return std::sqrt(x * x + y * y + z * z);
  }
  /// How many of `side` go into a length. What is a whole number of them but for rounding is that number.
  static std::uint32_t parts(float length, float most = 4096) { return std::uint32_t(std::clamp(std::ceil(length - 1e-3f), 1.f, most)); }

  GlowCut(const Point3f& a, const Point3f& b, const Point3f& c, float side) {
    const std::array<float, 3> facing{length(b, c) / side, length(c, a) / side, length(a, b) / side};
    const std::uint32_t first = facing[0] <= facing[1] && facing[0] <= facing[2] ? 0 : facing[1] <= facing[2] ? 1 : 2;
    corner = first == 0 ? std::array{a, b, c} : first == 1 ? std::array{b, c, a} : std::array{c, a, b};
    across = facing[first];
    rows = parts(std::max(facing[(first + 1) % 3], facing[(first + 2) % 3]));
  }
  std::uint32_t columns(std::uint32_t row) const { return parts(across * (float(row + 1) / float(rows))); }
  /// Of a row: its first has only the triangles that end at the corner.
  std::uint32_t pieces(std::uint32_t row) const { return row ? 2 * columns(row) : columns(row); }
  std::uint32_t pieces() const {
    std::uint32_t all = 0;
    for (std::uint32_t row = 0; row < rows; ++row) all += pieces(row);
    return all;
  }
  /// Where a place lies so far along the way from the corner and across, both from 0 to 1.
  Point3f at(float along, float over) const {
    Point3f out;
    for (std::size_t k = 0; k < 3; ++k) out[k] = corner[0][k] + (corner[1][k] - corner[0][k]) * (along * (1 - over)) + (corner[2][k] - corner[0][k]) * (along * over);
    return out;
  }
  std::array<Point3f, 3> piece(std::uint32_t row, std::uint32_t k) const {
    const float many = float(columns(row)), near = float(row) / float(rows), far = float(row + 1) / float(rows);
    const std::uint32_t column = row ? k / 2 : k;
    const float left = float(column) / many, right = float(column + 1) / many;
    if (row && k % 2) return {at(near, left), at(far, right), at(near, right)};
    return {at(near, left), at(far, left), at(far, right)};
  }
};

/// Which half of a cell along one axis a place lies in, that far from its body's low corner in units of half a cell.
inline std::uint32_t glow_step(float place, std::uint32_t bits) { return std::uint32_t(std::clamp(std::floor(place), 0.f, float((1u << bits) - 1))); }

}  // namespace palladion::ir
