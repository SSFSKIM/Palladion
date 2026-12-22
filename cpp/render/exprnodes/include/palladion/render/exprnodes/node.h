// engine.expr_surface's two implementations (C12 N4's 2D nodes, D15 to D18 and D21's expression half): today's
// expression pre-pass, as it is, recorded against the GPU layer. Its product is abi.h's output buffer in the form
// expr.streams.v1 (layout.h).
//
//   Tape    implementation exprnodes.tape, identity group `tape`, registered with the engine: the fixed interpreter
//           runs each surface's tape, which the package lowered once (package.h).
//   Kernel  implementation exprnodes.kernel, identity group `kernel`, registered in each package's registry snapshot
//           through the package hook (add_kernel_evaluator): one emitted kernel per structure (kernels.h).
// The two give different bytes (they agree within S5's tolerance, not bit for bit), so only the preset's own evaluator
// chooses between them (graph/preset.h, kExprSurface): the registration gives no line. A preset resolves a group for
// every implemented kind, so a package with no surface registers an empty `kernel` group (add_kernel_evaluator over an
// empty Package), the same for every such package; against a snapshot with no `kernel` group no master preset resolves.
// Classes apple_tile and vulkan_core; forms main expr.streams.v1, no ids, no inputs.
//
// Fragment: two own Stream slots, `input` (the job record, abi.h's 16 words, then the leaf block) and `aux` (the tape,
// or the hoisted constants), and today's three passes in today's order: evaluate (reads both, writes the product),
// fix-up with the seam's decision and flags with the seam's copy (each reads `input` and reads and writes the product).
// Sizes reads the node's values, the opened package's lowering and the frame's leaf block (FrameData) and sizes the
// streams exactly; the CPU work packs the job record, the leaves and the auxiliary data, checking the leaves' hash; each
// pass pushes a 56-byte block per dispatch. Each pass declares its cost and its cut axis (cost.h), and N3's lowering
// cuts it under dispatch_ns; a chunk is one dispatch of the fused entries (kernels.h ExprPush, fused_dispatch), or in
// the separate form (Options::form) a fix-up or flags chunk is the rectangles it covers (SeparatePush, rects).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include "palladion/graph/registry.h"
#include "palladion/render/exprnodes/cost.h"
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/exprnodes/kernels.h"
#include "palladion/render/exprnodes/kind.h"
#include "palladion/render/exprnodes/package.h"

namespace palladion::render::exprnodes {

inline constexpr char kTapeImplementation[] = "exprnodes.tape";
inline constexpr char kTapeGroup[] = "tape";
inline constexpr char kKernelImplementation[] = "exprnodes.kernel";
inline constexpr char kKernelGroup[] = "kernel";

/// How an implementation is registered. Production takes the defaults.
struct Options {
  /// Test-only: a fixture row of coefficients in place of the table's (cost.h), for every class. With the tuning
  /// `dispatch_ns`, it sets how N3's lowering cuts the passes (finest_fixture forces the finest chunk).
  std::optional<Coefficients> coefficients;
  /// How fix-up and flags are recorded (cost.h Form): fused in production; the separate form is the comparison arm
  /// until the re-sit's interleaved pair is read.
  Form form = Form::Fused;
  /// Test-only: the fused module, and the separate form's interpreter and seam modules, in place of the generated ones
  /// (the negative controls), with the same entries. Null: the production modules.
  std::shared_ptr<const gpu::ShaderModule> fused, interp, seam;
  /// Test-only: rows of workgroups added to every fused dispatch past its last (y + pad_rows rows of x), every one of
  /// them padding (an id at or past unit_end, which returns before it reads or writes): the fold's guard, widened so
  /// that a padded group that wrote would land across the product's later regions and past its end.
  std::uint32_t pad_rows = 0;
  /// Test-only: an implementation id other than the evaluator's, for a second registration in one test registry.
  const char* id = nullptr;
  /// What one dispatch call hands the pass's encoder, read at the encoder: the pushed block as given (the fused
  /// entry's, or the separate form's with its rectangle), its byte count and workgroups (x by y by z; an indirect
  /// dispatch has none), and the record call's pass site (RecordContext::pass, its index in the unit's graph) and chunk
  /// (RecordContext::chunk, PassSite::chunk).
  struct Dispatched {
    bool fused = true;
    ExprPush push;          // fused
    Rect rect;              // separate: the rectangle, its seam flag naming the pipeline
    SeparatePush separate;  // separate
    std::uint32_t x = 0, y = 0, z = 0;
    bool indirect = false;
    std::uint32_t bytes = 0;
    std::uint32_t site = 0;
    graph::Chunk chunk;
  };
  /// Test-only: called on the recording thread for each dispatch call `record` makes, inside the call and before the
  /// encoder beneath (N3's counting encoder under count_dispatches) receives it.
  std::function<void(Pass pass, const Dispatched& d)> observe;
};

/// The Tape evaluator, registered with the engine. On a registry holding the kind (register_kind); registers
/// expr.streams.v1 where nothing has. Registered before any `kernel` member, and none of its members has a need: the
/// "shared" preset takes the first group that needs nothing. Throws std::logic_error on a refusal.
void register_tape(graph::Registry& r, const Options& options = {});

/// The package hook's add step (D18): the Kernel evaluator of `package`'s surfaces, one kernel per structure under
/// production's emit options, into `r`, a builder made from the engine's snapshot (graph::Registry(base)). The caller
/// then freezes it and warms the snapshot's pipelines (graph::Pipelines::warm, with the base's set) before any frame uses
/// it, all off every frame's path. Returns the number of kernel modules added. Throws std::logic_error on a refusal.
std::size_t add_kernel_evaluator(graph::Registry& r, std::shared_ptr<const Package> package, const Options& options = {});

}  // namespace palladion::render::exprnodes
