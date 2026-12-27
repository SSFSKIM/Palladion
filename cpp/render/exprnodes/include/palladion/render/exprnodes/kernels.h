// The Kernel evaluator's modules (C12 N4's 2D nodes, D17, D18): today's emitted kernels as modules of the GPU layer.
//
//  * Metal: today's emitter's text (emit_msl) with exact-once replacements on its prologue: the group struct gains the
//    address of the textures' handles and the chunk's four words after its five pointers (64 bytes, pushed at buffer(0),
//    ExprPush), and the entry takes its
//    workgroup's position and its thread's within it, finds its unit's surface, step and group (returning past the
//    chunk's end) and defines `gid` as today's id of that thread, and `g` as that surface's five pointers, before the
//    body. The body is unchanged. The layer's Metal backend compiles it as today's RHI does (MTLMathModeSafe,
//    preserveInvariance, the default language version), with today's emit options (metal_fast_math on, FD11).
//  * Vulkan: a second target behind the unchanged walker (walk_kernel, codegen.h) that loads the five addresses and the
//    chunk's words from a push-constant block, finds the same as the Metal prologue does, and reaches memory through
//    physical storage buffer pointers. Every arithmetic instruction is the walker's, as today; only the loads, stores
//    and the id differ.
//
// Both have contraction pinned off, as the layer's noContract mark says (gpu.h ShaderModule): a driver that compiles a
// busy pipeline again must give the bytes it gave before.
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

/// The pushed block of every dispatch, the interpreter's module's entries and the emitted kernels alike. `job` is the
/// node's table (frame_data.h Record), `leaves`, `aux` and `uv` what a record's places of its inputs count from, in words,
/// `out` the product, and `textures` the handles of what the surfaces read of fields (Record::textures), 0 without. The
/// dispatch holds the units [unit_base, unit_end) of the pass's axis (cost.h), all of them of
/// the `count` records from `first` on; a workgroup finds its own among them by their first units. 64 bytes.
struct ExprPush {
  std::uint64_t job = 0, leaves = 0, aux = 0, uv = 0, out = 0, textures = 0;
  std::uint32_t unit_base = 0, unit_end = 0, first = 0, count = 0;
};
static_assert(sizeof(ExprPush) == 64);

/// Production's emit options: the derivative stream off, Metal's fast math on (FD11).
expr::EmitOptions production_emit_options();

/// "exprnodes.kernel.<structure hex>.fast<0|1>.deriv<0|1>.nocontract[.nonce<n>]".
std::string kernel_module_id(const ir::Hash& structure, const expr::EmitOptions& options);

/// Today's MSL kernel for `lowered`, rebound: the prologue's replacements above. Throws std::logic_error when a
/// replacement does not match exactly once (the emitter's prologue changed).
std::string kernel_msl(const expr::Lowered& lowered, const expr::EmitOptions& options);
/// The SPIR-V 1.5 kernel through push constants and physical storage buffer pointers.
std::vector<std::uint32_t> kernel_spirv(const expr::Lowered& lowered, const expr::EmitOptions& options);

/// Both targets as one module, its entry expr::kKernelEntry (64 threads, the 64-byte block at buffer(0)).
std::shared_ptr<const gpu::ShaderModule> kernel_module(const expr::Lowered& lowered, const expr::EmitOptions& options);

}  // namespace palladion::render::exprnodes
