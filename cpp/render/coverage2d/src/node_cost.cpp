#include "palladion/render/coverage2d/node.h"

#include <cstdlib>
#include <string>
#include <vector>

namespace palladion::render::coverage2d {

std::span<const CostRow> cost_rows() {
  using graph::Cost;
  // Guesses until this form is timed. The L4's come from its times when every
  // pixel was stored (2026-12-22, held clocks, g-dispatch.md): 5 to 14 ns a
  // flat tile, up to 30 an edged one, 15 to 42 a batch of complex pixels,
  // taken twice; the ids are priced as a flat tile's pixels were. A dispatch
  // lasts at least as long as its deepest tile's walk, which is priced apart;
  // no frame was deep enough to show it. The Mac's come from the overlay
  // node's row, whose groups are 256 pixels too, and are no evidence about
  // this node's time.
  const auto cost = [](uint64_t fixed, uint64_t tile, std::vector<std::pair<const char*, uint64_t>> counts) {
    Cost c;  // in picoseconds
    c.fixed = Cost::Fs::fs(fixed * 1'000);
    c.unit = Cost::Fs::fs(tile * 1'000);
    c.dispatches = kComposeDispatches;
    for (const auto& [name, ps] : counts) c.counts.push_back({name, Cost::Fs::fs(ps * 1'000)});
    return c;
  };
  // THROWAWAY: PLD_CUTS_RATE=12 makes the Mac's rates that much lower.
  static const uint64_t lower = std::getenv("PLD_CUTS_RATE") ? std::stoull(std::getenv("PLD_CUTS_RATE")) : 1;
  static std::vector<CostRow> rows = {
      {gpu::DeviceClass::AppleTile,
       cost(100'000'000, 20'000,
            {{kEdgedTiles, 2'000'000}, {kEdgedEntries, 500'000}, {kEdgedPayload, 8'000}, {kEdgedDepth, 4'000'000},
             {kComplexTiles, 1'000'000}, {kComplexEntries, 500'000}, {kComplexMasks, 8'000}, {kComplexDepth, 4'000'000},
             {kLevelEntries, 1'000'000}}),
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
  static const bool once = [] {
    CostRow& r = rows[0];
    const auto by = [](Cost::Fs& f) { f = Cost::Fs::fs(f.value() / lower); };
    by(r.compose.fixed), by(r.compose.unit), by(r.ids);
    for (auto& n : r.compose.counts) by(n.price);
    return true;
  }();
  (void)once;
  return rows;
}

}  // namespace palladion::render::coverage2d
