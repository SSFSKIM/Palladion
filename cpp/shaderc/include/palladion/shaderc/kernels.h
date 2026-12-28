// The names of kernels round authors' code that the engine's own build decides.
#pragma once

namespace palladion::shaderc {

/// A surface material's (shaders/view3d/found_points.slang): its last part is of the engine's records that the kernel reads, so that a
/// package built with others is refused by name and not drawn wrong. Written by embed.py.
const char* surface_kernel();
/// The written point and the wrapper of a painted surface, including its light-place kernel.
const char* painted_kernel();
/// That which asks a surface's shader its opacity alone, where rays go through it (cpp/render/opacity). A package has it for each shader that can
/// let something through (eval::kLetsThrough).
const char* opacity_kernel();
/// After either's name, the kernel that gives first answers and nothing else, which a shader has that may be asked at more than one place.
inline constexpr char kFirst[] = ".first";
/// That in which a Matter is a surface: a cut face, or that of a thing carved out of it. As surface_kernel.
const char* matter_kernel();

}  // namespace palladion::shaderc
