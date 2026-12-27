#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/ir/schema.h"

namespace palladion::eval {

/// Posed vertex by author point number for a shader's Points input. Empty means identity. A split can give one point
/// several normals: refuse it here, not for ordinary drawing. The caller names the source on std::invalid_argument.
inline std::vector<std::uint32_t> point_order(const schema::ShapeMesh& mesh) {
  const auto n = mesh.points();
  const auto* vertices = mesh.vertices();
  const auto* numbers = mesh.numbers();
  const bool by_point = vertices && vertices->size(), numbered = numbers && numbers->size();
  if (!by_point && !numbered) return {};
  if (by_point && vertices->size() != n)
    throw std::invalid_argument(std::string(vertices->size() > n ? "split points: " : "missing points: ") +
                                std::to_string(vertices->size()) + " posed vertices for " + std::to_string(n) + " points");
  if (numbered && numbers->size() != n)
    throw std::invalid_argument(std::to_string(numbers->size()) + " author numbers for " + std::to_string(n) + " points");

  // n distinct numbers below n cover the whole range. Use n itself for an unfilled slot.
  std::vector<std::uint32_t> inverse(n, n);
  bool identity = true;
  for (std::uint32_t vertex = 0; vertex < n; ++vertex) {
    const auto point = by_point ? vertices->Get(vertex) : vertex;
    if (point >= n)
      throw std::invalid_argument("vertex " + std::to_string(vertex) + " names point " + std::to_string(point) + " outside [0, " + std::to_string(n) + ")");
    const auto number = numbered ? numbers->Get(point) : point;
    if (number >= n)
      throw std::invalid_argument("sparse numbering: author number " + std::to_string(number) + " outside [0, " + std::to_string(n) + ")");
    const auto previous = inverse[number];
    if (previous != n) {
      if (by_point && vertices->Get(previous) == point)
        throw std::invalid_argument("point " + std::to_string(point) + " is split between vertices " + std::to_string(previous) + " and " + std::to_string(vertex));
      throw std::invalid_argument("duplicate author number " + std::to_string(number) + " at vertices " + std::to_string(previous) + " and " + std::to_string(vertex));
    }
    inverse[number] = vertex;
    if (number != vertex) identity = false;
  }
  if (identity) return {};
  return inverse;
}

}  // namespace palladion::eval
