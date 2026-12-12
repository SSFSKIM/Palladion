// The expression pre-pass (C1 FD11, contract Y7): evaluates ExprIR surfaces in compute
// passes into the streams of abi.h, by the evaluator the resolved preset names.
//
//  * Tape (preview presets): the fixed interpreter kernel runs each surface's tape; an
//    edit uploads a tape and compiles nothing.
//  * Kernel (master presets): each surface runs a kernel emitted from its graph,
//    compiled once per structure (Lowered::structure) and found again by it, so a
//    constant-only edit uploads constants and compiles nothing.
//
// The evaluator is fixed when the Prepass is made and comes from the preset only
// (FD8): nothing here chooses it from run-time progress. Under Kernel, recording a
// surface whose kernel is still compiling waits for it; the interpreter is never
// substituted, since the two agree within S5's tolerance but not bit for bit (root I3).
//
// Threads: like the Device, a Prepass is used from the recording thread, and so is the
// release of the last owner of a Surface (its shared_ptr or an Outputs::hold), which
// destroys the surface's buffers through the device.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>

#include "palladion/eval/expr_graph.h"
#include "palladion/ir/schema.h"
#include "palladion/render/expr/abi.h"
#include "palladion/rhi/rhi.h"

namespace palladion::render::expr {

enum class Evaluator : std::uint8_t { Tape, Kernel };

/// The evaluator a resolved preset names (`settings.expr_evaluator`, in the preset key).
Evaluator evaluator_of(const schema::ResolvedPreset& preset);

struct PrepassOptions {
  Evaluator evaluator = Evaluator::Tape;
  /// Metal: compiled kernels call Metal's fast transcendental functions (FD11).
  bool metal_fast_math = true;
  /// Benchmarks only (pld-expr-bench), never in a render.
  struct Bench {
    std::optional<std::uint32_t> nonce;  // every prepare compiles a never-seen kernel (EmitOptions::nonce)
    bool timestamps = false;              // Outputs::timestamps around the passes
    bool hold_compiles = false;           // tests: kernels wait for release_compiles()
    bool no_seam = false;                 // tests: closed ranges left as evaluated (abi.h kJobOutS = kNoRegion)
  } bench;
};

struct PrepassStats {
  std::uint64_t tape_dispatches = 0;    // evaluation passes run by the interpreter
  std::uint64_t kernel_dispatches = 0;  // evaluation passes run by compiled kernels
  std::uint64_t kernels_compiled = 0;   // kernels emitted and compiled (each a new structure)
  std::uint64_t kernel_reuses = 0;      // surfaces prepared with a kernel compiled before
  std::uint64_t compile_waits = 0;      // recordings that waited for their kernel's compile
  std::uint64_t seam_dispatches = 0;    // the seam's dispatches recorded (two per recording that welds, abi.h)
};

/// A surface ready for the pre-pass: its lowering and, under Kernel, its kernel.
class Surface;

/// What a surface's recordings write beyond the draw, flag and index streams.
struct SurfaceOptions {
  /// The derivative stream (abi.h region B), for consumers that need dP/du and dP/dv (a
  /// tangent frame, the checks against the CPU evaluator). The frame path does not ask
  /// for it. Under Kernel it is part of the kernel's identity (a second kernel per
  /// structure when both forms are used).
  bool derivative_stream = false;
};

/// The grid a surface is evaluated on (abi.h): u x v samples over [u0, u1] x [v0, v1].
struct Grid {
  std::uint32_t u = 2, v = 2;
  float u0 = 0, u1 = 1, v0 = 0, v1 = 1;
};

/// Where one recording's results are. Valid for the passes recorded after it in the same
/// frame. Holding it keeps the surface, and so the buffer, alive after the surface is
/// dropped; the next recording of the surface invalidates it, handle included (a larger
/// job replaces the buffer), so a consumer uses the newest Outputs.
struct Outputs {
  rhi::Buffer* buffer = nullptr;  // vertex, index and storage usage
  std::uint32_t steps = 0;        // 1 when the leaves were collapsed, else the shutter steps
  std::uint32_t count = 0;        // samples per step
  std::uint32_t cells = 0;        // grid cells per step (two triangles each)
  std::uint32_t seam_words = 0;   // seam words per step (abi.h S): ceil((gridU + gridV) / 64) with cells, else 0
  bool derivatives = false;       // the derivative stream was written (SurfaceOptions)
  /// With PrepassOptions::bench.timestamps: the encoder's timestamps before the evaluation,
  /// fix-up and flags passes and after them (Device::readTimestamps); else ~0u.
  std::array<std::uint32_t, 4> timestamps{~0u, ~0u, ~0u, ~0u};
  /// Why nothing was recorded (then `buffer` is null): a grid size or a job size abi.h
  /// refuses. Empty when the job was recorded, an empty grid included.
  std::string error;
  std::shared_ptr<const void> hold;  // the surface, kept while the outputs are held
  std::uint64_t draw_offset(std::uint32_t step) const;        // bytes: P, N per sample (abi::kDrawStride)
  std::uint64_t derivative_offset(std::uint32_t step) const;  // bytes: dP/du, dP/dv per sample; only with `derivatives`
  std::uint64_t flags_offset(std::uint32_t step) const;       // bytes: a uint per sample
  std::uint64_t index_offset(std::uint32_t step) const;       // bytes: 6 uint32 indices per cell
  std::uint64_t seam_offset(std::uint32_t step) const;        // bytes: the step's seam_words words
  std::uint64_t bytes() const;
};

class Prepass {
 public:
  static std::unique_ptr<Prepass> create(rhi::Device& device, const PrepassOptions& options, std::string& error);
  ~Prepass();
  Evaluator evaluator() const;
  PrepassStats stats() const;

  /// Lowers a surface: three outputs (x, y, z) and 1 or 2 parameters. Under Kernel,
  /// its kernel is compiled now unless one of its structure exists.
  std::shared_ptr<Surface> prepare(const eval::Graph& graph, std::span<const std::uint32_t> outputs,
                                   std::uint32_t params, std::string& error, const SurfaceOptions& options = {});
  /// A snapshot's KernelGeometry, with `kernel` the ExprGraph resource its hash names:
  /// checks outputs and leaf_count against the graph.
  std::shared_ptr<Surface> prepare(const eval::Graph& kernel, const schema::KernelGeometry& geometry,
                                   std::string& error, const SurfaceOptions& options = {});
  /// Tests only (PrepassOptions::bench.hold_compiles): lets the held kernel compiles start.
  void release_compiles();
  /// Whether the surface's evaluator is ready to record without waiting.
  bool ready(const Surface& surface) const;

  /// Why record would refuse the job (Outputs::error), or empty: every limit record checks, and,
  /// under Kernel, a rejected kernel (it waits for the compile, as record would). Records
  /// nothing, so a caller can check every job before recording any.
  std::string check(const Surface& surface, const Grid& grid, std::span<const float> leaves) const;
  /// The same for a KernelGeometry (its grid and leaves).
  std::string check(const Surface& surface, const schema::KernelGeometry& geometry) const;

  /// Records three passes over the grid for every step of `leaves` (KernelGeometry.params'
  /// encoding: leaf_count values, or leaf_count x steps): evaluation, fix-up and flags. For a
  /// surface's grid (one with cells) it also records the seam's two dispatches, the decision
  /// in the fix-up pass and the copy in the flags pass, which weld each range that closes on
  /// itself (abi.h; not under PrepassOptions::bench.no_seam); a curve's grid has none. A job
  /// of no samples records no pass. A grid or job of a size abi.h refuses records nothing and
  /// returns Outputs with no buffer and the reason in Outputs::error. A
  /// surface is recorded at most once per submission: its uploads land before the next
  /// submission, so a second recording into the same encoder would overwrite the first's.
  Outputs record(rhi::CommandEncoder& encoder, Surface& surface, const Grid& grid, std::span<const float> leaves);
  /// The same for a KernelGeometry (its grid and leaves).
  Outputs record(rhi::CommandEncoder& encoder, Surface& surface, const schema::KernelGeometry& geometry);
  /// Explicit (u, v) samples, for checks against the CPU evaluator; no cells.
  Outputs record_points(rhi::CommandEncoder& encoder, Surface& surface, std::span<const float> uv,
                        std::span<const float> leaves, bool surface_normal);

  struct Impl;

 private:
  explicit Prepass(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::render::expr
