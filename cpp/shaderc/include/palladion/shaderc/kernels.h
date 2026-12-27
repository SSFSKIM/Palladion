// The names of kernels round authors' code that the engine's own build decides.
#pragma once

namespace palladion::shaderc {

/// A surface material's (shaders/view3d/found_points.slang): its last part is of the engine's records that the kernel reads, so that a
/// package built with others is refused by name and not drawn wrong. Written by embed.py.
const char* surface_kernel();
/// That in which a Matter is a surface: a cut face, or that of a thing carved out of it. Likewise.
const char* matter_face_kernel();

}  // namespace palladion::shaderc
