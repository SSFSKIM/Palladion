// The FXP workstream's builder (spikes/tier0n/fxp): production's strip builder with the canonical-edge
// decision re-derived as an exact integer test on a 2^-F px grid (src/strips_fxp.cpp says how). Same
// display list, config and strip buffer as production, so production's CPU mirror and GPU resolve read it.
#pragma once
#include "palladion/render/tier0/strips.h"

namespace tier0n::fxp {

// Diagnostics (not output): MASK-tile samples lying exactly on a snapped edge, and samples tested.
uint64_t ties_seen();
uint64_t samples_tested();
uint64_t pieces_made();  // pieces (a segment within one pixel row) built, all frames
void set_diagnostics(bool on);  // the three counters above count only while on (they cost time)

class FxpBuilder {
 public:
  explicit FxpBuilder(palladion::render::tier0::ThreadPool& pool);
  ~FxpBuilder();
  FxpBuilder(const FxpBuilder&) = delete;
  FxpBuilder& operator=(const FxpBuilder&) = delete;
  // As StripBuilder::build; `frac_bits` is F (3..10; 8 keeps every snapped coordinate an exact float).
  // `float_setup`: compute each piece's column range and analytic crossings in float32 (no binary64 at all,
  // as a GPU would) instead of production's binary64; the side test is the same exact integer test either way.
  void build(const palladion::render::tier0::DisplayList& list, const palladion::render::tier0::Config& config,
             palladion::render::tier0::StripBuffer& out, int frac_bits = 8, bool float_setup = false);

 private:
  struct Impl;
  Impl* impl_;
};

}  // namespace tier0n::fxp
