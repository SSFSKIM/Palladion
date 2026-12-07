// Compiled expression kernels (C1 FD11, contract Y7): emitted directly from a lowered
// ExprIR graph as SPIR-V words (Vulkan) and MSL text (Metal), with no front end, as
// S5 selected. Constants are hoisted into the `aux` buffer, so a kernel depends only on
// the graph's structure (Lowered::structure) and its options; loops stay loops.
//
// Every kernel has one compute entry point, kKernelEntry, with the bindings of
// abi.h and kernel_bindings(). The derivative rules are the operation table's, in f32,
// with structurally zero tangents dropped; the tape interpreter and the CPU model
// (tape.h) implement the same rules.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/render/expr/lowering.h"
#include "palladion/rhi/rhi.h"

namespace palladion::render::expr {

inline constexpr const char* kKernelEntry = "pld_expr_main";

struct EmitOptions {
  /// MSL: Metal's fast transcendental functions (FD11). Off: the precise ones.
  bool metal_fast_math = true;
  /// Benchmarks only: a literal that changes the code but never the result, so a
  /// timed edit is never served by a driver's cache (S5's protocol).
  std::optional<std::uint32_t> nonce;
  /// Benchmarks only: the derivative stream (B) is not written, to measure its share of
  /// frame cost. Never in a render: Y7 writes it always.
  bool skip_derivative_stream = false;
};

std::vector<std::uint32_t> emit_spirv(const Lowered& lowered, const EmitOptions& options = {});
std::string emit_msl(const Lowered& lowered, const EmitOptions& options = {});

/// The bindings every kernel's entry point uses (ShaderEntryPoint::bindings), from the
/// same table the emitters declare them from.
std::span<const rhi::ShaderBindingUse> kernel_bindings();

}  // namespace palladion::render::expr
