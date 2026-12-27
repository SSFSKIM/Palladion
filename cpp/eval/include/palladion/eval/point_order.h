#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/ir/schema.h"

namespace palladion::eval {

/// Posed vertex by author point number for Points. Empty means identity. Vertices split by UV alone still
/// give exactly one position and normal. Never infer a shared point from coincident positions at rest.
inline std::vector<std::uint32_t> point_order(const schema::ShapeMesh& mesh) {
  const auto n = mesh.points();
  const auto* vertices = mesh.vertices();
  const auto* numbers = mesh.numbers();
  const bool by_point = vertices && vertices->size(), numbered = numbers && numbers->size();
  if (!by_point && !numbered) return {};
  const auto count = by_point ? vertices->size() : n;
  const auto* shares = mesh.shares();
  if (count < n) throw std::invalid_argument("missing points: " + std::to_string(count) + " vertices for " + std::to_string(n) + " points");
  if (numbered && numbers->size() != n)
    throw std::invalid_argument(std::to_string(numbers->size()) + " author numbers for " + std::to_string(n) + " points");

  std::vector<std::uint32_t> inverse(n, count);
  std::uint32_t found = 0;
  bool identity = true;
  for (std::uint32_t vertex = 0; vertex < count; ++vertex) {
    const auto point = by_point ? vertices->Get(vertex) : vertex;
    if (point >= n)
      throw std::invalid_argument("vertex " + std::to_string(vertex) + " names point " + std::to_string(point) + " outside [0, " + std::to_string(n) + ")");
    const auto number = numbered ? numbers->Get(point) : point;
    if (number >= n)
      throw std::invalid_argument("sparse numbering: author number " + std::to_string(number) + " outside [0, " + std::to_string(n) + ")");
    const auto previous = inverse[number];
    if (previous != count) {
      if (by_point && vertices->Get(previous) == point) {
        if (shares && shares->size() == count && shares->Get(previous) == shares->Get(vertex)) continue;
        throw std::invalid_argument("point " + std::to_string(point) + " has different normal groups at vertices " + std::to_string(previous) + " and " + std::to_string(vertex));
      }
      throw std::invalid_argument("duplicate author number " + std::to_string(number) + " at vertices " + std::to_string(previous) + " and " + std::to_string(vertex));
    }
    ++found;
    inverse[number] = vertex;
    if (number != vertex) identity = false;
  }
  if (found != n) throw std::invalid_argument("missing points: only " + std::to_string(found) + " of " + std::to_string(n) + " have posed vertices");
  if (identity) return {};
  return inverse;
}

}  // namespace palladion::eval
