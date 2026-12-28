// What the composite's pass holds, unit by unit of its axis in the order in which compose() (node.cpp) dispatches the
// lists: chunk by chunk, against what each is charged. It shares nothing with the node's own counting.
#pragma once
#include <algorithm>
#include <array>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/instance.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/coverage2d/node.h"

namespace palladion::render::coverage2d::test {

// By count, what each unit of the pass's axis holds.
struct AxisWork {
  uint64_t units = 0;
  std::map<std::string, std::vector<uint64_t>> of;
};
// `drawn`: the steps or pictures of one work, in turn.
inline AxisWork axis_work(std::span<const StepData* const> drawn) {
  AxisWork out;
  const auto tiles = [](const TileLists& l) { return uint64_t(l.tiles_x) * ((l.height + kTile - 1) / kTile); };
  for (const StepData* s : drawn) {
    const TileLists& l = s->lists;
    out.units += tiles(l);
    for (const TileList* list : {&l.edged, &l.few, &l.many, &l.drawn, &l.lit, &l.brush, &l.complex, &l.few_complex, &l.many_complex, &l.drawn_complex}) out.units += list->count;
  }
  for (const char* name : {kEdgedTiles, kEdgedEntries, kEdgedPayload, kEdgedDepth, kComplexTiles, kComplexEntries, kComplexMasks, kComplexDepth, kLevelEntries})
    out.of[name].resize(out.units);
  uint64_t at = 0;
  for (const StepData* s : drawn) {
    const TileLists& l = s->lists;
    at += tiles(l);  // every tile's record
    for (const bool complex : {false, true})
      for (const TileList* list : complex ? std::vector{&l.complex, &l.few_complex, &l.many_complex, &l.drawn_complex} : std::vector{&l.edged, &l.few, &l.many, &l.drawn, &l.lit, &l.brush})
        for (uint32_t k = 0; k < list->count; ++k, ++at) {
          const TileCounts& c = s->drawn->counts()[l.tiles.at(list->first + 2 * k)];
          const uint64_t trips = complex ? uint64_t((c.complex + 31u) / 32) * c.entries : c.entries;
          out.of[complex ? kComplexTiles : kEdgedTiles][at] = 1;
          out.of[complex ? kComplexEntries : kEdgedEntries][at] = trips;
          out.of[complex ? kComplexDepth : kEdgedDepth][at] = c.entries;  // a lane's: a batch has a group of its own
          out.of[complex ? kComplexMasks : kEdgedPayload][at] = complex ? 2 * c.masks : c.simple;
          if (list != (complex ? &l.complex : &l.edged)) out.of[kLevelEntries][at] = std::max<uint64_t>(c.levels, 2) * trips;
        }
  }
  return out;
}

struct ChunkWork {
  uint64_t chunks = 0, over = 0;  // of them over the bound, each one unit long
  double nearest = 0;  // the greatest part of its estimate that a chunk's work comes to
  std::string wrong;   // the first chunk that isn't what the rule says
};

// Every chunk of the pass, against its units. `counted`: the node counted running totals, so each is charged what it holds,
// to the unit; else no less.
inline void add_chunk_work(ChunkWork& out, const graph::PassTemplate& pass, const graph::PassCut& cut, const AxisWork& axis, uint64_t bound_ps, bool counted) {
  const auto say = [&](const std::string& what) {
    if (out.wrong.empty()) out.wrong = what;
  };
  if (axis.units != cut.extent) return say("the lists hold " + std::to_string(axis.units) + " units of " + std::to_string(cut.extent));
  uint64_t behind = 0;
  for (uint32_t k = 0; k < cut.chunks(); ++k, ++out.chunks) {
    const graph::Chunk c = cut.chunk(k);
    const uint64_t units = c.end - c.begin;
    const std::string where = "units " + std::to_string(c.begin) + " to " + std::to_string(c.end) + ": ";
    if (c.begin != behind || c.end <= c.begin || c.index != k) return say(where + "behind unit " + std::to_string(behind));
    behind = c.end;
    unsigned __int128 fs = (unsigned __int128)(cut.unit.value()) * units + cut.fixed.value();
    const auto charged = cut.charged(units, 1, k);
    for (size_t t = 0; t < cut.terms.size(); ++t) {
      const std::string& name = pass.cost->counts[t].name;
      const std::vector<uint64_t>& of = axis.of.at(name);
      uint64_t n = 0;
      for (uint64_t u = c.begin; u < c.end; ++u) n = cut.terms[t].per_dispatch ? std::max(n, of[u]) : n + of[u];
      if (charged[2 + t] < n || (counted && charged[2 + t] != n)) say(where + std::to_string(n) + " " + name + ", charged as " + std::to_string(charged[2 + t]));
      fs += (unsigned __int128)(cut.terms[t].coefficient.value()) * n;
    }
    const uint64_t estimate = cut.single(units, k);
    if (fs > (unsigned __int128)(estimate) * 1000) say(where + "holds more than its estimate of " + std::to_string(estimate) + " ps");
    if (estimate) out.nearest = std::max(out.nearest, double(fs) / 1000 / double(estimate));
    if (bound_ps && estimate > bound_ps) {
      ++out.over;
      if (units > 1) say(where + "over the bound, and longer than one unit");
    }
  }
  if (behind != cut.extent) say("the chunks end at unit " + std::to_string(behind) + " of " + std::to_string(cut.extent));
}

}  // namespace palladion::render::coverage2d::test
