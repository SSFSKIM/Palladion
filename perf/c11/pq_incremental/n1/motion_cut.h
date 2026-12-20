// CPU experiment: geometry evidence parallel to, never inferred from,
// Hybrid64 coverage. All references expire at callback return.
#pragma once
#include "motion.h"
#include <functional>

namespace palladion::pq::motion::cut {
struct Edge {
  uint16_t x,y; // absolute pixel, not a cell or strip index
  uint32_t ordinal; // original zero-based display list position
  // Stock flattened device segment, oriented so cross(end-start,
  // point-start)>0 is the painted side. No point tie rule implied.
  float x0,y0,x1,y1,opacity;
};
static_assert(sizeof(Edge)==28);
struct Row {
  uint32_t y; // strip index, first pixel row = 4*y
  const render::tier0::StripBuffer& stock; // local addresses, original entities
  std::span<const Edge> edges; // at most one per pixel, no assumed order
};
struct Cost {
  bool accepted=false;
  size_t candidates=0,eligible=0;
  size_t overlap=0,multiple=0,endpoint=0,grazing=0,winding=0,uncertain=0;
  size_t pieces=0,segments=0,draw_rows=0,links=0,contacts=0;
  size_t crossings=0,side_tests=0,gap_tiles=0,tiles=0;
  size_t provisional=0,relocated=0,payload_bytes=0;
  size_t peak_bytes=0,extra_peak_bytes=0;
};
std::ostream& operator<<(std::ostream&,const Cost&);
Cost scan(const render::tier0::DisplayList&,render::tier0::ThreadPool&,
          const std::function<void(const Row&)>&);
} // namespace palladion::pq::motion::cut
