// Compiled expression kernels (C1 FD11, contract Y7): emitted directly from a lowered
// ExprIR graph as SPIR-V words (Vulkan) and MSL text (Metal), with no front end, as
// S5 selected. Constants are hoisted into the `aux` buffer, so a kernel depends only on
// the graph's structure (Lowered::structure) and its options; loops stay loops.
//
// Every kernel has one compute entry point, kKernelEntry, with the bindings of
// abi.h and kernel_bindings() (kernel_bindings.h). The derivative rules are the
// operation table's, in f32, with structurally zero tangents dropped; the tape
// interpreter and the CPU model (tape.h) implement the same rules.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/render/expr/lowering.h"

namespace palladion::render::expr {

inline constexpr const char* kKernelEntry = "pld_expr_main";

struct EmitOptions {
  /// MSL: Metal's fast transcendental functions (FD11). Off: the precise ones.
  bool metal_fast_math = true;
  /// Benchmarks only: a literal that changes the code but never the result, so a
  /// timed edit is never served by a driver's cache (S5's protocol).
  std::optional<std::uint32_t> nonce;
  /// Writes the derivative stream (abi.h region B). Part of the kernel's identity: the
  /// pre-pass keys kernels by structure and this.
  bool derivative_stream = false;
};

std::vector<std::uint32_t> emit_spirv(const Lowered& lowered, const EmitOptions& options = {});
std::string emit_msl(const Lowered& lowered, const EmitOptions& options = {});

/// A formula of a place (lower_place) as the body of a Slang function of `float4 x`, its first `takes` arguments, that gives a float4: its
/// outputs, and 0 for the rest. The arguments after those are pldGiven[first], pldGiven[first + 1] and so on, which whoever writes the
/// function declares. By the rules of a surface's kernel, without its slopes.
std::string emit_slang(const Lowered& lowered, std::uint32_t takes, std::uint32_t first);

}  // namespace palladion::render::expr
