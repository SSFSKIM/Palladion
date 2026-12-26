// How far places are from a mesh's skin: at the corners of pieces of 8 cells everywhere round it, and at every cell's corners in
// the pieces near the skin.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace palladion::sim::gas {

struct Distances {
  std::array<float, 3> low{};
  std::array<std::uint32_t, 3> across{};  // pieces
  float cell = 0;                         // wider than was asked for where there would be too many
  std::vector<float> coarse;              // (across + 1)^3, x first
  std::vector<std::uint32_t> table;       // of each piece which of the fine ones it is, or ~0
  std::vector<float> fine;                // 9 x 9 x 9 each
};
/// How far one place is from a mesh's skin, exactly.
class SkinFar {
 public:
  SkinFar(std::span<const std::array<float, 3>> points, std::span<const std::array<std::uint32_t, 3>> faces, bool open);  // the faces are looked at for as long as this lives
  ~SkinFar();
  double operator()(const std::array<double, 3>& place) const;

 private:
  struct Skin_;
  std::unique_ptr<Skin_> skin_;
};
/// Below 0 inside; of an open skin never. Throws std::runtime_error where the mesh is none.
Distances distances_of(const std::function<double(const std::array<double, 3>&)>& far, const std::array<double, 3>& low, const std::array<double, 3>& high, float cell);
Distances distances_of(std::span<const std::array<float, 3>> points, std::span<const std::array<std::uint32_t, 3>> faces, bool open, float cell);

}  // namespace palladion::sim::gas
