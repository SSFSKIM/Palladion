// The names of kernels round authors' code that the engine's own build decides.
#pragma once

namespace palladion::shaderc {

/// A surface material's (shaders/view3d/found_points.slang): its last part is of the engine's records that the kernel reads, so that a
/// package built with others is refused by name and not drawn wrong. Written by embed.py.
const char* surface_kernel();
/// The written point and the wrapper of a painted surface, including its light-place kernel.
const char* painted_kernel();
/// The same of what a body is made of, where a face of it shows.
const char* matter_kernel();

}  // namespace palladion::shaderc
