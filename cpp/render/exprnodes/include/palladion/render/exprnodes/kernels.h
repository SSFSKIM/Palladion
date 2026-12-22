// The Kernel evaluator's modules (C12 N4's 2D nodes, D17, D18): today's emitted kernels as modules of the GPU layer.
//
//  * Metal: today's emitter's text (emit_msl) with two exact-once replacements on its prologue: the group struct gains
//    the chunk's four words after its five pointers (56 bytes, pushed at buffer(0), ExprPush), and the entry takes its
//    workgroup's position and its thread's within it, derives its unit (returning past the chunk's end) and defines
//    `gid` as today's id of that unit's thread before the body. The body is unchanged. The layer's Metal backend compiles
//    it as today's RHI does (MTLMathModeSafe, preserveInvariance, the default language version), with today's emit
//    options (metal_fast_math on, FD11).
//  * Vulkan: a second target behind the unchanged walker (walk_kernel, codegen.h) that loads the five addresses and the
//    chunk's words from a push-constant block, derives the invocation id as the Metal prologue does, and reaches memory
//    through physical storage buffer pointers. Every arithmetic instruction is the walker's, as today; only the loads,
//    stores and the id differ.
//
// A module's id carries the structure's hash and the emit options (N3's binding: the registry's content hash records a
// module by its id, and the layer's Metal library cache is keyed by it, so two packages' kernels never share a plan, a
// library or a pipeline).
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/render/expr/emit.h"
#include "palladion/render/expr/lowering.h"

namespace palladion::render::exprnodes {

/// The fold of a chunk's dispatch (D21): a chunk of `units` units is dispatched as min(units, kFold) x
/// ceil(units / kFold) workgroups, and workgroup (x, y) is unit unit_base + y kFold + x (the wrapper's stride, a
/// constant of the fused module, bind.py; under Vulkan's guaranteed 65,535 workgroups a dimension).
inline constexpr std::uint32_t kFold = 32768;

/// The pushed block of the fused form (every pass's one dispatch a chunk; the interpreter's and seam's fused entries and
/// the emitted kernels alike): abi.h's five buffers as addresses, then the chunk [unit_base, unit_end) on the pass's
/// step-major axis, the units a step (n) and the main units a step (g; the rest of a step's units are seam words).
/// Each workgroup derives its own unit, and from it its step (id / n) and its group (id % n), main below g. 56 bytes.
struct ExprPush {
  std::uint64_t job = 0, leaves = 0, aux = 0, uv = 0, out = 0;
  std::uint32_t unit_base = 0, unit_end = 0, units_a_step = 0, main_units = 0;
};
static_assert(sizeof(ExprPush) == 56);

/// The pushed block of the separate form's fix-up and flags dispatches (today's four pipelines, the comparison arm):
/// the same addresses, then a rectangle's sample, step and group bases, which every invocation adds to its ids.
struct SeparatePush {
  std::uint64_t job = 0, leaves = 0, aux = 0, uv = 0, out = 0;
  std::uint32_t sample_base = 0, step_base = 0, group_base = 0, pad = 0;
};
static_assert(sizeof(SeparatePush) == 56);

/// Production's emit options: the derivative stream off, Metal's fast math on (FD11).
expr::EmitOptions production_emit_options();

/// "exprnodes.kernel.<structure hex>.fast<0|1>.deriv<0|1>[.nonce<n>]".
std::string kernel_module_id(const ir::Hash& structure, const expr::EmitOptions& options);

/// Today's MSL kernel for `lowered`, rebound: the two prologue replacements above. Throws std::logic_error when a
/// replacement does not match exactly once (the emitter's prologue changed).
std::string kernel_msl(const expr::Lowered& lowered, const expr::EmitOptions& options);
/// The SPIR-V 1.5 kernel through push constants and physical storage buffer pointers.
std::vector<std::uint32_t> kernel_spirv(const expr::Lowered& lowered, const expr::EmitOptions& options);

/// Both targets as one module, its entry expr::kKernelEntry (64 threads, the 56-byte block at buffer(0)).
std::shared_ptr<const gpu::ShaderModule> kernel_module(const expr::Lowered& lowered, const expr::EmitOptions& options);

}  // namespace palladion::render::exprnodes
