// Pairs of shapes that meet the pixel [7,8]^2 in its closed box only: the first touches its right or lower
// side, or its corner, from outside or as a full cover, and the second covers a 1/256 px sliver that holds
// no sample. Two touching draws make a pixel complex, so the sliver contributes nothing; were the first draw
// missed, the second would contribute its area. An executor must give the same picture at every whole-pixel
// translation, wherever tile boundaries fall. Geometry only, so that any executor's test can use it.
#pragma once
#include <initializer_list>
#include <vector>

#include "palladion/curve/path.h"

namespace palladion::render::coverage2d::testing {

using Polygon = std::vector<curve::Point>;

inline curve::Path polygon(const Polygon& points, float dx = 0, float dy = 0) {
  curve::Path p;
  p.move_to({points[0].x + dx, points[0].y + dy});
  for (size_t i = 1; i < points.size(); ++i) p.line_to({points[i].x + dx, points[i].y + dy});
  p.close();
  return p;
}

struct BoundaryPair {
  const char* name;
  Polygon first, second;
  bool first_covers;  // the pixel (7,7)
};

inline constexpr int kBoundaryPixel = 7, kBoundaryExtent = 16;

inline std::vector<BoundaryPair> boundary_pairs() {
  constexpr float s = 7 + 0x1p-8f;
  const Polygon tall{{2, 2}, {s, 2}, {s, 14}, {2, 14}}, wide{{2, 2}, {14, 2}, {14, s}, {2, s}};
  return {{"right side", {{2, 2}, {8, 2}, {8, 14}, {2, 14}}, tall, true},
          {"lower side", {{2, 2}, {14, 2}, {14, 8}, {2, 8}}, wide, true},
          {"corner", {{8, 8}, {12, 8}, {12, 12}, {8, 12}}, tall, false},
          {"vertex on the right", {{8, 7.5f}, {12, 2}, {12, 13}}, tall, false},
          {"vertex below", {{7.5f, 8}, {13, 12}, {2, 12}}, wide, false}};
}

}  // namespace palladion::render::coverage2d::testing
