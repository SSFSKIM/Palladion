// engine.overlay2d's first implementation (C12 N4's 2D nodes, plan 2026-12-14-p1-c12-n4-2d-nodes.md, D1 to D12 and
// D21's overlay half): today's Tier 0, as it is, recorded against the GPU layer. Its product is Y5's 16-byte record
// per pixel (`motion.overlay.v1`, regions::kOverlay), which engine.composite reads, and its ids are `ids.v1`.
//
//   kind engine.overlay2d (N3's declaration), implementation overlay2d.tier0, identity group tier0 (one member),
//   classes apple_tile and vulkan_core, forms main motion.overlay.v1 and ids ids.v1, no inputs.
//
// Fragment (D6): two own Stream slots, `words` and `paints`; one compute pass that reads both and writes the main
// product whole and, when demanded, the ids whole. The simple and complex groups share the pass (they write disjoint
// pixels) along one cut axis, simple groups then complex; the pass declares its estimate and its cut axis through N3's
// types (cost.h), and the lowering cuts it into chunks within dispatch_ns, each chunk one pass recording one dispatch
// (ResolveForm::Fused: the generated fused entry, which runs each workgroup through today's simple or complex body; the
// comparison arm, ResolveForm::Separate, records a dispatch per list the chunk reaches). Sizes builds the section's strips once per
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

/// How a chunk is dispatched. Fused (production): one dispatch a chunk over its simple groups then its complex groups on
/// one grid, through the generated fused entries (shaders/overlay2d/bind.py), so a chunk records exactly the declared
/// 1. Separate (test-only, the comparison arm for speed, as M3's Form::Separate): today's two entries, a dispatch per
/// list the chunk reaches, declared 2; it records 1 or 2, so its row stays Provisional (N3's rule binds a Calibrated row
/// to record exactly its declared dispatches).
enum class ResolveForm : std::uint8_t { Fused, Separate };

/// The resolve's declared dispatches a chunk under `form`: what the pass's Cost declares whatever row prices it.
constexpr std::uint32_t form_dispatches(ResolveForm form) { return form == ResolveForm::Fused ? 1 : 2; }

/// How the implementation is registered. Production takes the defaults.
struct Options {
  ResolveForm form = ResolveForm::Fused;
  /// Test-only: cost rows in place of the node's table (cost_rows()), for a fixture's estimate (a forced cut, the
  /// lowering's tests, the timed sweep). Empty: the table. A row standing in for a figure is named a stand-in where it
  /// is made; production never takes one.
  std::vector<CostRow> costs;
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
  /// What one dispatch call of the resolve is handed: its form, under Separate the list (complex or simple), the record
  /// call's pass (its index in the graph) and chunk, the pushed block and the grid.
  struct Dispatched {
    ResolveForm form = ResolveForm::Fused;
    bool complex = false;  // Separate only
    std::uint32_t pass = 0;
    graph::Chunk chunk;
    ResolvePush push;
    std::uint32_t x = 0, y = 0;
  };
  /// Test-only: called by `record` with each dispatch call's arguments, just before the call, so a test sees what reached
  /// the encoder. Null in production.
  std::function<void(const Dispatched&)> observe;
};

/// The resolve's pass template, by name (one per work; a cut gives it one pass per chunk).
inline constexpr char kResolvePass[] = "overlay2d.resolve";

/// The form motion.overlay.v1 exactly as engine.composite registers it (regions::register_composite), registered when
/// the registry has none; refused, by a throw, when it has another form under that id.
void ensure_overlay_form(graph::Registry& r);

/// Registers the implementation and the line on each class (prefer kind, class, {tier0}). On a registry holding the
/// kind (register_today_kinds) and ids.v1 (register_engine_forms); after regions::register_composite where both are
/// registered (it registers motion.overlay.v1; this registers it only where nothing has). Throws std::logic_error on a
/// refusal.
void register_overlay2d(graph::Registry& r, const Options& options = {});

}  // namespace palladion::render::overlay2d
