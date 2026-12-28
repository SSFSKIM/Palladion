// The names of kernels round authors' code that the engine's own build decides.
#pragma once

namespace palladion::shaderc {

/// A surface material's (shaders/view3d/found_points.slang): its last part is of the engine's records that the kernel reads, so that a
/// package built with others is refused by name and not drawn wrong. Written by embed.py.
const char* surface_kernel();
/// The written point and the wrapper of a painted surface, including its light-place kernel.
const char* painted_kernel();
/// After either's name, the kernel that gives first answers and nothing else, which a shader has that may be asked at more than one place.
inline constexpr char kFirst[] = ".first";
/// That in which a Matter is a surface: a cut face, or that of a thing carved out of it. As surface_kernel.
const char* matter_kernel();

/// What gives rows (data_row.v1) runs a call to a thread: so many to a group, and so many groups in a line of a dispatch, below every
/// device's limit; the calls go on in the next line.
constexpr unsigned kRowsGroup = 32, kRowsAcross = 1 << 14;

}  // namespace palladion::shaderc
