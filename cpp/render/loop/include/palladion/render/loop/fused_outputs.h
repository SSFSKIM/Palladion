// The composite of a one-step exposure and an output kind in one pass (C12 N4, the frame loop plan
// docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md, "The fused composite-to-output form"): a graph::FusedForm
// for each output kind. Each texel is composed where the kind codes it, so the picture's 16 bytes a texel are neither
// stored nor read back, and the composing runs while the product's bytes go out. The bytes are the unfused chain's.
//
// The graph takes a form where the exposure has one step and nothing else reads the picture; otherwise the chain runs. So
// does it for PQ in two planes, whose chroma sits at the top left: nine texels composed for four took longer there.
// A form writes no ids: where a frame asks for the composite's, the composite runs beside it for them alone.
#pragma once
#include <cstdint>

#include "palladion/graph/exec.h"
#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"
#include "palladion/render/loop/outputs.h"

namespace palladion::render::loop {

/// One for each output implementation: engine.out.rgba8's, engine.out.nv12's, and engine.out.surface's two planes and
/// its one linear plane, and engine.out.surface10's, for sRGB and for the outputs beside it.
enum class FusedOutput : std::uint8_t { Rgba8, Nv12, Planes, Linear, Planes10, Linear10, PlanesWide, LinearWide };
inline constexpr FusedOutput kFusedOutputs[] = {FusedOutput::Rgba8,    FusedOutput::Nv12,       FusedOutput::Planes,
                                                FusedOutput::Linear,   FusedOutput::Planes10,   FusedOutput::Linear10,
                                                FusedOutput::PlanesWide, FusedOutput::LinearWide};
/// Whether the form is of the outputs beside sRGB: which one, the frame says (regions::CompositeFrame::output).
constexpr bool wide(FusedOutput o) { return o == FusedOutput::PlanesWide || o == FusedOutput::LinearWide; }
/// Whether the form writes a surface's two planes, or its one linear plane (on vulkan_core alone).
constexpr bool planar(FusedOutput o) { return o == FusedOutput::Planes || o == FusedOutput::Planes10 || o == FusedOutput::PlanesWide; }
constexpr bool linear(FusedOutput o) { return o == FusedOutput::Linear || o == FusedOutput::Linear10 || o == FusedOutput::LinearWide; }
/// The bits of a sample of its video, 8 for a form of none.
constexpr std::uint32_t bits_of(FusedOutput o) { return o == FusedOutput::Planes10 || o == FusedOutput::Linear10 || wide(o) ? 10 : 8; }
/// "loop.fused.rgba8", "loop.fused.nv12", "loop.fused.planes", "loop.fused.linear", "loop.fused.planes10",
/// "loop.fused.linear10", "loop.fused.planes10.wide", "loop.fused.linear10.wide".
const char* name(FusedOutput o);
graph::OutputKind kind_of(FusedOutput o);

/// The form, on the classes of the implementation it replaces.
graph::FusedForm fused_output(FusedOutput o);

/// Every form. After regions::register_composite, its other members (every member of a group that a form replaces is
/// checked when the form is registered) and register_output_kinds.
void register_fused_outputs(graph::Registry& r);

/// The work count of the texels one pass composes and codes, a texel counted as often as it is composed.
inline constexpr char kComposedCount[] = "composed";
graph::Cost fused_output_cost(FusedOutput o, gpu::DeviceClass c);

namespace abi {
/// Two 16-bit halves in a word: an extent, or a chunk's first unit and count.
constexpr std::uint32_t halves(std::uint32_t low, std::uint32_t high) { return low | high << 16; }
inline constexpr std::uint32_t kMostHalf = 0xffff;
/// The conversion's rows (video_rows_block) without the chroma offsets and the two fixed half-range coefficients
/// (Cb's blue, Cr's red), so the planes' push has room for the cells' address. fused_rows checks all four.
struct FusedRows {
  float y[4], cb[2], cr[2];
};
FusedRows fused_rows(std::uint32_t bits = 8, ir::OutputTransform output = ir::OutputTransform::Srgb);
struct alignas(16) FusedBytes {
  std::uint64_t bytes, tables, samples, overlay;
  FusedRows rows;
  std::uint64_t overlay_tiles;
  std::uint32_t extent, chunk, flags, records;  // above the composite's flags, the words from one luma row to the next
  std::uint64_t cells;
  std::uint64_t ow, s, edge;
};
struct alignas(16) FusedPlanes {
  std::uint64_t tables, samples;
  FusedRows rows;
  std::uint64_t cells, overlay, overlay_tiles;
  std::uint32_t extent, chunk, flags, records;
  std::uint64_t ow, s, edge, luma, chroma;
};
/// csFusedRgba32 and csFusedBlocks32, for Vulkan. On L4 (n4-view3d-fusedtime-time at ef120270e, natural clocks, 4K, a 3D
/// scene) 32x2 against the narrow groups below took 2.52 ms against 6.55 for RGBA8 into host memory, 0.97 against 2.47
/// for NV12 there, and 0.43 against 0.40 for the linear plane in device memory.
inline constexpr std::uint32_t kFusedWideGroup[2] = {32, 2};
/// csFusedBlocks10 and csFusedBlocksWide: eight squares of kChromaSquare.
inline constexpr std::uint32_t kFusedWideGroup10[2] = {32, 8};
inline constexpr std::uint32_t kFusedRgba8Group[2] = {8, 8};
inline constexpr std::uint32_t kFusedBlocksGroup[2] = {8, 4};
inline constexpr std::uint32_t kFusedWordsGroup[2] = {64, 1};
inline constexpr std::uint32_t kFusedPlanesGroup[2] = {8, 8};
/// csShadedBlocks', in the same units: a square of so many pixels.
inline constexpr std::uint32_t kShadedSquare = 16;
inline constexpr std::uint32_t kShadedBlocksGroup[2] = {kShadedSquare / 4, kShadedSquare / 2};
}  // namespace abi

}  // namespace palladion::render::loop
