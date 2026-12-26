#include "palladion/render/coverage2d/node.h"

namespace palladion::render::coverage2d {

std::span<const CostRow> cost_rows() {
  using graph::Cost;
  // Guesses until this form is timed. The L4's come from its times when every
  // pixel was stored (2026-12-22, held clocks, g-dispatch.md): 5 to 14 ns a
  // flat tile, up to 30 an edged one, 15 to 42 a batch of complex pixels,
  // taken twice; the ids are priced as a flat tile's pixels were. A dispatch
  // lasts at least as long as its deepest tile's walk, which is priced apart;
  // no frame was deep enough to show it. The Mac's are guesses still. Those
  // of a tile come from the overlay node's row, whose groups are 256 pixels
  // too. Those of an entry are the L4's times 20, as the batches of front.cpp
  // are, and that of the deepest walk, one lane's work that more cores don't
  // shorten, 2.5 times the L4's: with the overlay node's, 125 and 8 times
  // them, a tile of a thousand draws in groups was refused before it was drawn.
  const auto cost = [](uint64_t fixed, uint64_t tile, std::vector<std::pair<const char*, uint64_t>> counts) {
    Cost c;  // in picoseconds
    c.fixed = Cost::Fs::fs(fixed * 1'000);
    c.unit = Cost::Fs::fs(tile * 1'000);
    c.dispatches = kComposeDispatches;
    for (const auto& [name, ps] : counts) c.counts.push_back({name, Cost::Fs::fs(ps * 1'000)});
    return c;
  };
  static const CostRow rows[] = {
      {gpu::DeviceClass::AppleTile,
       cost(100'000'000, 20'000,
            {{kEdgedTiles, 2'000'000}, {kEdgedEntries, 100'000}, {kEdgedPayload, 8'000}, {kEdgedDepth, 1'250'000},
             {kComplexTiles, 1'000'000}, {kComplexEntries, 100'000}, {kComplexMasks, 8'000}, {kComplexDepth, 1'250'000},
             {kLevelEntries, 160'000}}),
       Cost::Fs::fs(1'000'000'000)},
      {gpu::DeviceClass::VulkanCore,
       cost(8'000'000, 1'000,
            {{kEdgedTiles, 56'000}, {kEdgedEntries, 2'000}, {kEdgedPayload, 100}, {kEdgedDepth, 500'000},
             {kComplexTiles, 16'000}, {kComplexEntries, 5'000}, {kComplexMasks, 100}, {kComplexDepth, 500'000},
             {kLevelEntries, 8'000}}),
       Cost::Fs::fs(28'000'000),
       // Beside a 3D view the front passes ask about 0.1 ms more of the GPU
       // than the CPU member's composite, for one step or for the eight of a
       // blurred frame, which run abreast; the CPU member spends about
       // 0.35 ms of a thread on each moving name in each step (2026-12-24,
       // ledger g-dispatch.md). With the loop's 13 threads that is even at
       // about 10 names (1,800 points) in a sharp frame, and at 2 in a
       // blurred one, whose steps count together (2,800).
       1'500}};
  return rows;
}

}  // namespace palladion::render::coverage2d
