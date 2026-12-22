#include "palladion/render/coverage2d/node.h"

namespace palladion::render::coverage2d {

std::span<const CostRow> cost_rows() {
  using graph::Cost;
  // Starting prices, not fits: the plan's table for the L4, about four times
  // what the spike's composite took there. On the Mac the overlay node's
  // provisional row, whose groups are 256 pixels too: 1 us a group, 0.5 us a
  // command, 8 ns a word, and a slow single lane for the deep tiles. Neither
  // is evidence about this node's time.
  const auto cost = [](uint64_t fixed_ns, uint64_t tile_ns, std::vector<std::pair<const char*, uint64_t>> counts) {
    Cost c;
    c.fixed = Cost::Fs::fs(fixed_ns * 1'000'000);
    c.unit = Cost::Fs::fs(tile_ns * 1'000'000);
    for (const auto& [name, ns] : counts) c.counts.push_back({name, Cost::Fs::fs(ns * 1'000'000)});
    return c;
  };
  static const CostRow rows[] = {
      {gpu::DeviceClass::AppleTile, cost(100'000, 1'000, {}),
       cost(100'000, 1'000, {{kEdgedEntries, 500}, {kEdgedPayload, 8}, {kEdgedDepth, 4'000}}),
       cost(100'000, 1'000, {{kComplexEntries, 500}, {kComplexMasks, 8}, {kComplexDepth, 4'000}}),
       cost(100'000, 100'000, {})},
      {gpu::DeviceClass::VulkanCore, cost(8'000, 96, {}),
       cost(8'000, 96, {{kEdgedEntries, 16}, {kEdgedPayload, 1}, {kEdgedDepth, 64}}),
       cost(8'000, 96, {{kComplexEntries, 64}, {kComplexMasks, 1}, {kComplexDepth, 64}}),
       cost(8'000, 32'000, {})}};
  return rows;
}

}  // namespace palladion::render::coverage2d
