// Whether a cut lowering of a unit is output-neutral against its whole lowering, structurally (the bound on one
// dispatch: chunks never change a byte; byte equality is graph-check's). Shared by run_test and the motion composite's
// acceptance (cpp/render/regions/tests/composite_test.cpp), which includes it by its path.
#pragma once

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "palladion/graph/instance.h"

namespace palladion::graph::test {

/// "" when `cut` is output-neutral against `whole`, else what breaks it: the same slots, declared with the same bytes,
/// kind and texture; the same (work, template, repetition) keys; and per key, the cut's passes on the axis the whole
/// one's are (rows of its rectangle, or its own axis's chunk range), disjoint and covering exactly what the whole
/// lowering's cover, from 0 to the whole's final endpoint.
inline std::string neutral(const Unit& cut, const Unit& whole) {
  const auto slots = [](const Unit& u) {
    std::multiset<std::string> out;
    for (std::size_t i = 0; i < u.graph.slots.size(); ++i) {
      const gpu::SlotDecl& d = u.graph.slots[i];
      out.insert(u.labels.slots[i] + " kind " + std::to_string(int(d.kind)) + " bytes " + std::to_string(d.bytes) +
                 " tex " + std::to_string(d.texture.width) + "x" + std::to_string(d.texture.height) + " fmt " +
                 std::to_string(int(d.texture.format)));
    }
    return out;
  };
  if (slots(cut) != slots(whole)) return "the slots or their bytes differ";
  using Key = std::array<std::uint32_t, 3>;      // work, template, repetition
  using Span = std::array<std::uint64_t, 3>;     // axis (0 rows, 1 its own), begin, end
  const auto spans = [](const Unit& u) {
    std::map<Key, std::vector<Span>> out;
    for (const PassSite& s : u.passes) {
      if (s.kind != PassSite::Kind::Work) continue;
      // A pass outside a run with a range of its own axis (or a combine's) is placed on that axis; any other, by rows.
      if (s.run < 0 && s.chunk.end > s.chunk.begin)
        out[{s.work, s.tmpl, s.repetition}].push_back({1, s.chunk.begin, s.chunk.end});
      else
        out[{s.work, s.tmpl, s.repetition}].push_back({0, s.region.y, std::uint64_t(s.region.y) + s.region.height});
    }
    for (auto& [k, v] : out) std::sort(v.begin(), v.end());
    return out;
  };
  const auto name = [](const Key& k) {
    return "work " + std::to_string(k[0]) + " template " + std::to_string(k[1]) + " repetition " + std::to_string(k[2]);
  };
  // What each key covers, from the whole lowering: one axis, contiguous from 0, to its final endpoint.
  const std::map<Key, std::vector<Span>> want = spans(whole), got = spans(cut);
  std::map<Key, Span> cover;  // key -> (axis, 0, end)
  for (const auto& [k, v] : want) {
    std::uint64_t at = 0;
    for (const Span& x : v) {
      if (x[0] != v.front()[0] || x[1] != at) return name(k) + ": the whole lowering itself is not one contiguous cover";
      at = x[2];
    }
    cover[k] = {v.front()[0], 0, at};
  }
  for (const auto& [k, c] : cover)
    if (!got.count(k)) return name(k) + ": no pass in the cut lowering";
  for (const auto& [k, v] : got) {
    const auto it = cover.find(k);
    if (it == cover.end()) return name(k) + ": not in the whole lowering";
    const Span& c = it->second;
    std::uint64_t at = 0;
    for (const Span& x : v) {
      if (x[0] != c[0]) return name(k) + ": cut on another axis than the whole lowering's";
      if (x[1] != at) return name(k) + ": a gap or overlap at " + std::to_string(at);
      at = x[2];
    }
    if (at != c[2]) return name(k) + ": covers to " + std::to_string(at) + ", the whole to " + std::to_string(c[2]);
  }
  return {};
}

}  // namespace palladion::graph::test
