// engine.overlay2d's first implementation (C12 N4's 2D nodes, plan 2026-12-14-p1-c12-n4-2d-nodes.md, D1 to D12 and
// D21's overlay half): today's Tier 0, as it is, recorded against the GPU layer. Its product is Y5's 16-byte record
// per pixel (`motion.overlay.v1`, regions::kOverlay), which engine.composite reads, and its ids are `ids.v1`.
//
//   kind engine.overlay2d (N3's declaration), implementation overlay2d.tier0, identity group tier0 (one member),
//   classes apple_tile and vulkan_core, forms main motion.overlay.v1 and ids ids.v1, no inputs.
//
// Fragment (D6): two own Stream slots, `words` and `paints`; one compute pass that reads both and writes the main
// product whole and, when demanded, the ids whole. The simple and complex dispatches share the pass (they write
// disjoint pixels); each list is cut into dispatches as D21 says (cost.h). Sizes builds the section's strips once per
// section per context (FrameData, D3) and sizes the streams exactly; the CPU work packs the strips straight into the
// two stream regions in today's order; record pushes the 96-byte block (the step's 64 bytes of uniforms, then the
// addresses of the words, the paints and the records, then the ids texture's handle).
//
// It reads its frame through the shared frame context (regions::FrameContext::from(frame)): `description`, `settings`
// (output size, tier0_mode) and `resources` (PathData bytes by hash); and `producers.overlay`, the FrameData the
// loop's factory made with the context (FrameData::make). An empty section (strips with no command) still resolves
// every wide tile, writing zero records and zero ids (D8).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/overlay2d/cost.h"
#include "palladion/render/overlay2d/frame_data.h"

namespace palladion::render::overlay2d {

inline constexpr char kKind[] = "engine.overlay2d";
inline constexpr char kImplementation[] = "overlay2d.tier0";
inline constexpr char kGroup[] = "tier0";

/// The node's pushed block (the generated modules' `gR`): 96 bytes, checked against the shader tool's layout.
struct ResolvePush {
  StepUniforms u;
  std::uint64_t words = 0, paints = 0, overlay = 0, ids = 0;
};
static_assert(sizeof(ResolvePush) == 96);

/// The test-only prefill's pushed block (shaders/overlay2d/overlay2d_prefill_ids.slang).
struct PrefillPush {
  std::uint32_t width = 0, height = 0, pattern = 0, pad = 0;
  std::uint64_t ids = 0;
};
static_assert(sizeof(PrefillPush) == 24);

/// How the implementation is registered. Production takes the defaults.
struct Options {
  /// D21's cut of each list. The harness forces Cut::Finest until N3's `Cost` / `Cut axis` / `dispatch_ns` rows land
  /// and the layer's own cut takes over; Cut::Bound uses `coefficients` and `bound_ns`.
  Cut cut = Cut::None;
  Coefficients coefficients;
  double bound_ns = 0;
  /// Test-only: the two modules to register in place of the generated ones (the harness's negative controls), with
  /// the same entry points. Null: the production modules.
  std::shared_ptr<const gpu::ShaderModule> plain, ids;
  /// Test-only: an implementation id other than kImplementation, and whether to give the line on each class (a second
  /// registration in one test registry gives none).
  const char* id = kImplementation;
  bool line = true;
  /// Test-only (the poison test): a module with a "prefill_ids" entry, run in a pass of its own ordered before the
  /// resolve where ids are demanded, writing `prefill_pattern` to every pixel of the ids texture, whose pushed block is
  /// PrefillPush. Null in production.
  std::shared_ptr<const gpu::ShaderModule> prefill;
  std::uint32_t prefill_pattern = 0;
  /// Test-only: called by `record` with the arguments of each dispatch call, just before the call (the list, the
  /// pushed block, the grid), so a test sees what reached the encoder. Null in production.
  std::function<void(bool complex, const ResolvePush& push, std::uint32_t x, std::uint32_t y)> observe;
};

/// One dispatch of the resolve as `record` makes it: a list (simple or complex), its range of the list's tiles, and
/// today's grid for it. The pipeline is the list's, with or without ids.
struct Dispatch {
  bool complex = false;
  Range range;
  Grid grid;
};

/// The dispatches `record` makes for `section` under `options`' cut, in order (simple, then complex; a list with no
/// tile makes none). Empty with `error` set when the cut refuses (sizes has refused the node by then).
std::vector<Dispatch> dispatches(const Section& section, const Options& options, std::string* error = nullptr);

/// The form motion.overlay.v1 exactly as engine.composite registers it (regions::register_composite), registered when
/// the registry has none; refused, by a throw, when it has another form under that id.
void ensure_overlay_form(graph::Registry& r);

/// Registers the implementation and the line on each class (prefer kind, class, {tier0}). On a registry holding the
/// kind (register_today_kinds) and ids.v1 (register_engine_forms); after regions::register_composite where both are
/// registered (it registers motion.overlay.v1; this registers it only where nothing has). Throws std::logic_error on a
/// refusal.
void register_overlay2d(graph::Registry& r, const Options& options = {});

}  // namespace palladion::render::overlay2d
