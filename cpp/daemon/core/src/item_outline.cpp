#include "palladion/daemon/core/item_outline.h"

#include <algorithm>
#include <iterator>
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

bool outline_is_rectangle(std::span<const std::uint8_t> outline) {
  if (outline.empty()) return false;
  flatbuffers::Verifier verifier(outline.data(), outline.size());
  if (!verifier.VerifyBuffer<schema::PathData>(nullptr)) return false;
  const auto* path = flatbuffers::GetRoot<schema::PathData>(outline.data());
  const auto* verbs = path->verbs();
  const auto* p = path->points();
  if (!verbs || !p) return false;
  // MOVE, three LINEs and CLOSE, whose CLOSE draws the fourth side; or MOVE, four LINEs and
  // CLOSE, the fourth LINE returning to the MOVE's point exactly, so that the CLOSE draws
  // nothing: a zero-length closing segment still counts as four segments.
  static constexpr std::uint8_t kClosed[] = {PLD_TS_MOVE, PLD_TS_LINE, PLD_TS_LINE, PLD_TS_LINE, PLD_TS_CLOSE};
  static constexpr std::uint8_t kReturned[] = {PLD_TS_MOVE, PLD_TS_LINE, PLD_TS_LINE, PLD_TS_LINE, PLD_TS_LINE,
                                               PLD_TS_CLOSE};
  const bool closed = verbs->size() == std::size(kClosed) && std::equal(verbs->begin(), verbs->end(), kClosed);
  const bool returned = verbs->size() == std::size(kReturned) && std::equal(verbs->begin(), verbs->end(), kReturned);
  if (!(closed && p->size() == 8) && !(returned && p->size() == 10)) return false;
  const double x[4] = {p->Get(0), p->Get(2), p->Get(4), p->Get(6)};
  const double y[4] = {p->Get(1), p->Get(3), p->Get(5), p->Get(7)};
  if (returned && !(p->Get(8) == x[0] && p->Get(9) == y[0])) return false;
  // Sides p0p1, p1p2, p2p3 and p3p0 alternate horizontal and vertical, starting with either;
  // the opposite corners p0 and p2 differ in both coordinates. Exact compares: NaN fails.
  const bool horizontal_first = y[0] == y[1] && x[1] == x[2] && y[2] == y[3] && x[3] == x[0];
  const bool vertical_first = x[0] == x[1] && y[1] == y[2] && x[2] == x[3] && y[3] == y[0];
  return (horizontal_first || vertical_first) && x[0] != x[2] && y[0] != y[2];
}

}  // namespace palladion::daemon
