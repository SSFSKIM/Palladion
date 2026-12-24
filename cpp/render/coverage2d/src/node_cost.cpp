#include "palladion/render/coverage2d/node.h"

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
    c.dispatches = 9;
    for (const auto& [name, ps] : counts) c.counts.push_back({name, Cost::Fs::fs(ps * 1'000)});
    return c;
  };
  static const CostRow rows[] = {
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
       // Between the four films' steps (2026-12-22, ledger g-dispatch.md):
       // with up to 11,300 points the CPU member spends 0.2 to 0.6 ms on a
       // changed one, which saves less than the front passes ask of the GPU;
       // from 12,300 it spends 2 ms, and at 45,000 up to 30. Of a blurred
       // frame its steps count together (2026-12-24-count-ladder.md): in one
       // of eight steps the front passes gain from 8 moving names on, which
       // have 12,000 to 24,000 points in all, and at 32 take 2.2 ms for 5.9.
       12'000}};
  return rows;
}

}  // namespace palladion::render::coverage2d
