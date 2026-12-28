// What forms worked out from other forms are made with (docs/doperpowers/specs/2026-12-28-modelling-by-script.md): noise in space,
// and the way to the skin of a body of triangles with the normal that is drawn there. The SDK asks it by its compiled part
// (cpp/pywire, python/palladion/three_d/forms.py).
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace palladion::eval {

/// `soft`: smooth hills and hollows, -1 to 1. `ridges`: sharp crests, 0 to 1. `billows`: round heads with sharp clefts, 0 to 1.
/// `cells`: how far from the nearest of points strewn one a cell, 0 to about 1. `cracks`: how far from the border between the
/// cells of two of them, 0 on it. `pieces`: a number for each such cell, 0 to 1.
enum class NoiseKind : std::uint32_t { kSoft, kRidges, kBillows, kCells, kCracks, kPieces };

struct NoiseOf {
  NoiseKind kind = NoiseKind::kSoft;
  std::uint32_t seed = 0;
  std::uint32_t octaves = 1;  // each twice as fine as the one before it
  double share = 0.5;         // and so many times as strong
};

/// At `places`, three numbers each, counted in cells of the first octave. On several threads; the same numbers whatever their count.
void noise(const NoiseOf& of, std::span<const double> places, std::span<double> out);

/// A round body along a smooth way: `way` is points close to each other, four numbers each, the last the radius there. For each place how far
/// outside of it it is, below 0 inside, and the way out (`out` empty: not asked).
void tube(std::span<const double> way, std::span<const double> places, std::span<double> away, std::span<double> out);

/// The skin of a body of triangles, corner by corner with the normals that it is drawn with.
class Skin {
 public:
  using Point = std::array<double, 3>;
  Skin(std::span<const double> points, std::span<const double> normals, std::span<const std::uint32_t> triangles);
  ~Skin();
  /// For each place how far outside of the skin it is, below 0 inside, and the way out: the normal drawn at the nearest point of
  /// it, or with `straight` the straight way from there, as what lies at some distance round the body has it.
  void at(std::span<const double> places, bool straight, std::span<double> away, std::span<double> out) const;

 private:
  struct Tree;
  std::unique_ptr<const Tree> tree_;
};

}  // namespace palladion::eval
