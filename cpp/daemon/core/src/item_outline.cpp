#include "palladion/daemon/core/item_outline.h"

#include <stdexcept>
#include <string>

#include <flatbuffers/flatbuffers.h>

#include "palladion/ir/schema.h"

namespace palladion::daemon {

std::vector<std::uint8_t> item_outline(const PldTsResults& arena, const PldTsItem& item) {
  if (item.outline >= arena.outline_count)
    throw std::out_of_range("typeset item names outline " + std::to_string(item.outline) + " of " +
                            std::to_string(arena.outline_count));
  const PldTsOutline& o = arena.outlines[item.outline];
  const std::vector<std::uint8_t> verbs(arena.verbs + o.first_verb, arena.verbs + o.first_verb + o.verb_count);
  std::vector<double> points;
  points.reserve(2 * std::size_t(o.point_count));
  for (std::uint32_t p = 0; p < 2 * o.point_count; ++p) points.push_back(double(arena.points[2 * std::size_t(o.first_point) + p]));
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(schema::CreatePathDataDirect(fbb, &verbs, &points));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

}  // namespace palladion::daemon
