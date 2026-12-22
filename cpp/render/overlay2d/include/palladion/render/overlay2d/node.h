// engine.overlay2d's first implementation (C12 N4's 2D nodes, plan 2026-12-14-p1-c12-n4-2d-nodes.md, D1 to D12 and
// D21's overlay half): today's Tier 0, as it is, recorded against the GPU layer. Its product is Y5's 16-byte record
// per pixel (`motion.overlay.v1`, regions::kOverlay), which engine.composite reads, and its ids are `ids.v1`.
//
//   kind engine.overlay2d (N3's declaration), implementation overlay2d.tier0, identity group tier0 (one member),
//   classes apple_tile and vulkan_core, forms main motion.overlay.v1 and ids ids.v1, no inputs.
//
// Fragment (D6): two own Stream slots, `words` and `paints`, and the resolve, which reads both and writes the main
// product whole and, when demanded, the ids whole. Every wide tile of the raster is in exactly one of the strips' two
// lists (simple or complex: strips.cpp), and each tile is resolved alone into its own pixels, so the lists write
// disjoint pixels that together are every pixel. The resolve declares its estimate and its cut axis through N3's types
// (cost.h), and the lowering cuts it into chunks within dispatch_ns, each chunk one pass. How a chunk dispatches is the
// form (ResolveForm): Fused, one pass over both lists' groups, each chunk one dispatch of the generated fused entry;
// Boundary, two passes, one a list, each chunk one dispatch of that list's own entry; Separate (the comparison arm),
// Fused's one pass with a dispatch per list the chunk reaches. Sizes builds the section's strips once per section per
// context (FrameData, D3), refuses strips whose lists do not partition the raster's tiles, and sizes the streams
// exactly; the CPU work packs the strips straight into the two stream regions in today's order; record pushes the
// 96-byte block (the step's 64 bytes of uniforms, then the addresses of the words, the paints and the records, then the
// ids texture's handle).
//
// It reads its frame through the shared frame context (regions::FrameContext::from(frame)): `description`, `settings`
// (output size, tier0_mode) and `resources` (PathData bytes by hash); and `producers.overlay`, the FrameData the
// loop's factory made with the context (FrameData::make). An empty section (strips with no command) still resolves
// every wide tile, writing zero records and zero ids (D8).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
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

/// How a chunk is dispatched.
/// - Fused: one pass over both lists' groups (kGroups); a chunk is one dispatch over its simple groups then its complex
///   groups on one grid, through the generated fused entries (shaders/overlay2d/bind.py), so it records exactly the
///   declared 1. Production's default today.
/// - Boundary (the boundary cut, the 2D plan's ruling of 2026-12-16): two passes, kResolveSimplePass over the simple
///   list's groups (kSimpleGroups) and then kResolveComplexPass over the complex list's (kComplexGroups), each chunk one
///   dispatch of today's entry for its list on today's grid, so no chunk crosses the boundary and each declares 1,
///   priced by its own list's row (CostRow::simple, complex). Both passes declare the main and ids outputs Write, and
///   the fragment declares them one complementary set over the outputs (graph::Complement): the lowering makes the
///   set's first emitted chunk the Write and every later one a ReadWrite, and an empty list's pass has no chunk.
///   Neither pass reads the outputs.
/// - Separate (test-only, the comparison arm for speed, kept in the pair as the barrier-free reference): Fused's one
///   pass with today's two entries, a dispatch per list the chunk reaches, declared 2; it records 1 or 2, so its row
///   stays Provisional (N3's rule binds a Calibrated row to record exactly its declared dispatches).
enum class ResolveForm : std::uint8_t { Fused, Separate, Boundary };

/// The resolve's declared dispatches a chunk under `form`: what each resolve pass's Cost declares whatever row prices it.
constexpr std::uint32_t form_dispatches(ResolveForm form) { return form == ResolveForm::Separate ? 2 : 1; }

/// Each class's production form, where Options::form is unset: one entry a class, which a ruling flips with no other
/// change. Both stay Fused (the coordinator, 2026-12-22): apple_tile's measured pair favours Boundary wherever simple
/// tiles are present, but N5 replaces this node's coverage work (docs/doperpowers/ledgers/
/// 2026-12-22-c12-n4-2d-calibration.md holds the figures and the condition that reopens it). Registration takes the
/// pipelines of every class's form.
constexpr ResolveForm default_form(gpu::DeviceClass device_class) {
  switch (device_class) {
    case gpu::DeviceClass::AppleTile: return ResolveForm::Fused;
    case gpu::DeviceClass::VulkanCore: return ResolveForm::Fused;
  }
  return ResolveForm::Fused;
}

/// The form's name as the sitting and the pair print it.
constexpr const char* form_name(ResolveForm form) {
  return form == ResolveForm::Fused ? "fused" : form == ResolveForm::Separate ? "separate" : "boundary";
}

/// How the implementation is registered. Production takes the defaults.
struct Options {
  /// The form on every class; unset, each class's default_form (production).
  std::optional<ResolveForm> form;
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
    bool complex = false;  // Separate and Boundary: the list dispatched
    std::uint32_t pass = 0;
    graph::Chunk chunk;
    ResolvePush push;
    std::uint32_t x = 0, y = 0;
  };
  /// Test-only: called by `record` with each dispatch call's arguments, just before the call, so a test sees what reached
  /// the encoder. Null in production.
  std::function<void(const Dispatched&)> observe;
};

/// The form `options` resolves on `device_class`: Options::form where set, else the class's default_form.
inline ResolveForm form_on(const Options& options, gpu::DeviceClass device_class) {
  return options.form ? *options.form : default_form(device_class);
}

/// The resolve's pass template under Fused and Separate, by name (one per work; a cut gives it one pass per chunk).
inline constexpr char kResolvePass[] = "overlay2d.resolve";
/// The boundary cut's two pass templates, in their order (ResolveForm::Boundary).
inline constexpr char kResolveSimplePass[] = "overlay2d.resolve.simple";
inline constexpr char kResolveComplexPass[] = "overlay2d.resolve.complex";
/// Whether a pass template is one of the resolve's, under any form.
inline bool is_resolve_pass(std::string_view name) {
  return name == kResolvePass || name == kResolveSimplePass || name == kResolveComplexPass;
}

/// The form motion.overlay.v1 exactly as engine.composite registers it (regions::register_composite), registered when
/// the registry has none; refused, by a throw, when it has another form under that id.
void ensure_overlay_form(graph::Registry& r);

/// Registers the implementation and the line on each class (prefer kind, class, {tier0}). On a registry holding the
/// kind (register_today_kinds) and ids.v1 (register_engine_forms); after regions::register_composite where both are
/// registered (it registers motion.overlay.v1; this registers it only where nothing has). Throws std::logic_error on a
/// refusal.
void register_overlay2d(graph::Registry& r, const Options& options = {});

}  // namespace palladion::render::overlay2d
