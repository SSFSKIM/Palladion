// The Kernel evaluator's modules (C12 N4's 2D nodes, D17, D18): today's emitted kernels as modules of the GPU layer.
//
//  * Metal: today's emitter's text (emit_msl) with two exact-once replacements on its prologue: the group struct gains
//    the three chunk bases after its five pointers (56 bytes, pushed at buffer(0)), and the entry's invocation id is
//    renamed so that `gid` is the rebased id before the body. The body is unchanged. The layer's Metal backend compiles
//    it as today's RHI does (MTLMathModeSafe, preserveInvariance, the default language version), with today's emit
//    options (metal_fast_math on, FD11).
//  * Vulkan: a second target behind the unchanged walker (walk_kernel, codegen.h) that loads the five addresses and the
//    bases from a push-constant block, adds the bases in its invocation id, and reaches memory through physical storage
//    buffer pointers. Every arithmetic instruction is the walker's, as today; only the loads, stores and the id differ.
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

/// The pushed block of every expression pass, interpreter, seam and emitted kernel alike: abi.h's five buffers as
/// addresses, then D21's chunk bases. 56 bytes (today's group struct is 40).
struct ExprPush {
  std::uint64_t job = 0, leaves = 0, aux = 0, uv = 0, out = 0;
  std::uint32_t sample_base = 0, step_base = 0, group_base = 0, pad = 0;
};
static_assert(sizeof(ExprPush) == 56);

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
