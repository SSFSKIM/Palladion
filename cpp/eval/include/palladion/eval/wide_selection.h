// A drawing is one selection in the film's tree, not a stack of independent snapshots. Keep ancestors
// for their order and fades, and the complete masks and clips of those groups. A named Source is shown.
#pragma once
#include <cstdint>
#include <vector>
#include "palladion/schema/palladion_generated.h"

namespace palladion::eval {
struct WideSelection {
  static constexpr std::int32_t skipped = -3, ancestor = -2, mask = -1;
  std::vector<std::int32_t> of;

  WideSelection(const schema::Composition& comp, const flatbuffers::Vector<std::uint32_t>& roots)
      : of(comp.nodes()->size(), skipped) {
    const auto at = [&](std::uint32_t i) { return comp.nodes()->Get(i); };
    for (std::uint32_t j = 0; j < roots.size(); ++j) {
      const auto n = roots.Get(j);
      if (n >= of.size()) continue;  // validation
      of[n] = std::int32_t(j);
      for (auto p = at(n)->parent(); p >= 0 && std::size_t(p) < of.size() && of[std::size_t(p)] == skipped; p = at(p)->parent()) of[std::size_t(p)] = ancestor;
    }
    const auto descend = [&] {
      for (std::uint32_t i = 0; i < of.size(); ++i) {
        const auto p = at(i)->parent();
        if (p < 0 || std::uint32_t(p) >= i || of[std::size_t(p)] == skipped) continue;
        const auto part = at(i)->part();
        if (part == schema::Part::Mask || part == schema::Part::Clip) of[i] = mask;
        else if (of[i] < 0 && part != schema::Part::Source && of[std::size_t(p)] != ancestor) of[i] = of[std::size_t(p)];
      }
    };
    descend();  // an ordered child can leave even its selected group's place
    // paint_in_order reaches an ordered node through its host, not through
    // its own siblings. Walk all possible host paths (including their masks)
    // without letting the hosts contribute ink. The same selection determines
    // which order, fade, placement and paint inputs the room waits for.
    std::vector<std::uint32_t> visit;
    for (std::uint32_t i = 0; i < of.size(); ++i)
      if (of[i] != skipped && at(i)->order_by()) visit.push_back(i);
    for (std::size_t i = 0; i < visit.size(); ++i)
      if (const auto* by = at(visit[i])->order_by())
        for (const auto* entry : *by)
          for (auto n = entry->node(); n < of.size() && of[n] == skipped; n = std::uint32_t(at(n)->parent())) {
            of[n] = ancestor;
            visit.push_back(n);
          }
    if (!visit.empty()) descend();  // masks and clips on the host paths
  }
};
}  // namespace palladion::eval
