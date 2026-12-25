// What the composite's pass holds, unit by unit of its axis in the order in which compose() (node.cpp) dispatches the
// lists: against the aligned runs that the node counted, and chunk by chunk against what each is charged. It shares nothing
// with the node's own counting.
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
    for (const TileList* list : {&l.edged, &l.few, &l.many, &l.drawn, &l.complex, &l.few_complex, &l.many_complex, &l.drawn_complex}) out.units += list->count;
  }
  for (const char* name : {kEdgedTiles, kEdgedEntries, kEdgedPayload, kEdgedDepth, kComplexTiles, kComplexEntries, kComplexMasks, kComplexDepth, kLevelEntries})
    out.of[name].resize(out.units);
  uint64_t at = 0;
  for (const StepData* s : drawn) {
    const TileLists& l = s->lists;
    at += tiles(l);  // every tile's record
    for (const bool complex : {false, true})
      for (const TileList* list : complex ? std::array{&l.complex, &l.few_complex, &l.many_complex, &l.drawn_complex} : std::array{&l.edged, &l.few, &l.many, &l.drawn})
        for (uint32_t k = 0; k < list->count; ++k, ++at) {
          const TileCounts& c = s->drawn->counts()[l.tiles.at(list->first + 2 * k)];
          const uint64_t trips = complex ? uint64_t((c.complex + 31u) / 32) * c.entries : c.entries;
          out.of[complex ? kComplexTiles : kEdgedTiles][at] = 1;
          out.of[complex ? kComplexEntries : kEdgedEntries][at] = trips;
          out.of[complex ? kComplexDepth : kEdgedDepth][at] = trips;
          out.of[complex ? kComplexMasks : kEdgedPayload][at] = complex ? 2 * c.masks : c.simple;
          if (list != (complex ? &l.complex : &l.edged)) out.of[kLevelEntries][at] = std::max<uint64_t>(c.levels, 2) * trips;
        }
  }
  return out;
}

// The first count whose aligned runs are not the greatest there are of their length.
inline std::string runs_error(const std::vector<graph::Count>& counts, const AxisWork& axis) {
  for (const graph::Count& c : counts) {
    if (c.name == kTiles && c.total != axis.units) return "an axis of " + std::to_string(c.total) + " units, not " + std::to_string(axis.units);
    if (c.name == kTiles || c.per_dispatch) {
      if (!c.runs.empty()) return c.name + " has runs";
      continue;
    }
    const std::vector<uint64_t>& of = axis.of.at(c.name);
    uint64_t length = 2;
    for (size_t k = 0; length < 2 * axis.units; ++k, length *= 2) {
      uint64_t most = 0;
      for (uint64_t at = 0; at < axis.units; at += length) {
        uint64_t n = 0;
        for (uint64_t u = at; u < std::min(axis.units, at + length); ++u) n += of[u];
        most = std::max(most, n);
      }
      const uint64_t said = k < c.runs.size() ? c.runs[k] : c.total;
      if (said != most) return c.name + ": a run of " + std::to_string(length) + " holds " + std::to_string(most) + " at most, and is said to hold " + std::to_string(said);
    }
  }
  return {};
}

struct ChunkWork {
  uint64_t chunks = 0;
  double nearest = 0;  // the greatest part of its estimate that a chunk's work comes to
  std::string wrong;   // the first chunk charged less than it holds
};

inline void add_chunk_work(ChunkWork& out, const graph::PassTemplate& pass, const graph::PassCut& cut, const AxisWork& axis) {
  const auto say = [&](const std::string& what) {
    if (out.wrong.empty()) out.wrong = what;
  };
  if (axis.units != cut.extent) return say("the lists hold " + std::to_string(axis.units) + " units of " + std::to_string(cut.extent));
  for (uint64_t begin = 0; begin < cut.extent; begin += cut.most, ++out.chunks) {
    const uint64_t end = std::min(cut.extent, begin + cut.most);
    const std::string where = "units " + std::to_string(begin) + " to " + std::to_string(end) + ": ";
    unsigned __int128 fs = (unsigned __int128)(cut.unit.value()) * (end - begin) + cut.fixed.value();
    const auto charged = cut.charged(end - begin, 1);
    for (size_t k = 0; k < cut.terms.size(); ++k) {
      const std::string& name = pass.cost->counts[k].name;
      const std::vector<uint64_t>& of = axis.of.at(name);
      uint64_t n = 0;
      for (uint64_t u = begin; u < end; ++u) n = cut.terms[k].per_dispatch ? std::max(n, of[u]) : n + of[u];
      if (charged[2 + k] < n) say(where + std::to_string(n) + " " + name + ", charged as " + std::to_string(charged[2 + k]));
      fs += (unsigned __int128)(cut.terms[k].coefficient.value()) * n;
    }
    const uint64_t estimate = cut.single(end - begin);
    if (fs > (unsigned __int128)(estimate) * 1000) say(where + "holds more than its estimate of " + std::to_string(estimate) + " ps");
    if (estimate) out.nearest = std::max(out.nearest, double(fs) / 1000 / double(estimate));
  }
}

}  // namespace palladion::render::coverage2d::test
