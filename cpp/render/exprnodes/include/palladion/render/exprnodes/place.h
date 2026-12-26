// A formula where a kernel of the engine's asks for a place on its surface: its position at (u, v) and the two slopes there
// (shaders/view3d/surface_place.slang, ISurfacePlace). The interpreter answers in Slang, from the tape. The Kernel evaluator
// answers by the formula's own instructions: the engine's kernel is compiled once with a function that says nothing useful,
// kPlaceFunction, and `place_module` writes that function anew for each structure, so no front end runs when a package
// opens and the kernel around it is the same for both.
//
// For Vulkan alone, as engine.surfaces is, whose kernels ask: the module has no text for Metal.
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/render/expr/lowering.h"

namespace palladion::render::exprnodes {

/// In the host: `[noinline] SurfacePlace formulaPlace(float2 uv, float* leaves, uint* aux)`, whose result is a struct of three
/// float3: the position and what it changes by with u and with v. Leaf i is leaves[i], and `aux` holds Surface::constants.
inline constexpr char kPlaceFunction[] = "formulaPlace";

/// The host with that function's body the formula's, each of its operations rounded by itself. Throws std::logic_error where
/// the host has no such function.
std::vector<std::uint32_t> place_spirv(std::span<const std::uint32_t> host, const expr::Lowered& lowered);
std::shared_ptr<const gpu::ShaderModule> place_module(const gpu::ShaderModule& host, const expr::Lowered& lowered);

}  // namespace palladion::render::exprnodes
