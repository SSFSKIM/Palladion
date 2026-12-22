// The output kinds' implementations (C12 N4, the frame loop plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md,
// S16): engine.out.rgba8, engine.out.nv12 and engine.out.surface (graph/today.h), each one compute pass that reads the
// picture (regions::kPicture, the composite's display-linear RGBA32Float) and writes one form. Their kernels are
// shaders/loop/outputs.slang.
//
//   loop.rgba8.v1   RGBA8 sRGB-encoded in Readback memory: four bytes a texel, R, G, B and 255, rows 4 * width bytes
//                   apart, width the picture's. The frame cache's stored layout (a cache write roots this node).
//   loop.nv12.v1    NV12 in Readback memory, of the even extent (an odd width or height padded by repeating the last
//                   column or row): luma rows `width` bytes apart, then the interleaved CbCr rows, as the present
//                   readback sink lays a frame out (media's VideoFormat::nv12Bytes(width)), in whole 4-byte words, the
//                   last word's tail zero.
//   loop.nv12-surface.v1  the same NV12 in an encoder surface's two planes: R8Unorm luma of the even extent, RG8Unorm
//                   CbCr of half of it. The lowering's HandOff follows the pass (gpu.h, Surface).
//
// The bytes: writeFinal's code (shaders/frame/composite_common.slang) decided exactly by thresholds, then the
// conversion's BT.709 limited-range matrix (kVideoTags, cpp/media) on those codes as k / 255, in binary32 in a fixed
// order with contraction pinned off; chroma the mean of each 2x2 block, sited at its centre. Each kind's bytes equal the
// independent CPU reference's on every device (cpp/render/loop/tests/output_reference.h; the coordinator's gate).
//
// The cut (S16, M2's "the output kinds' costs"): not regional, so no output kind joins an L8 run with the picture's
// stages; each pass has an axis of its own, "rows" for engine.out.rgba8 and "pairs" (row pairs) for the NV12 kinds, so a
// chunk of the NV12 kinds is always whole row pairs. One dispatch a chunk. Each Cost is Provisional, per class, with its
// source beside it in outputs.cpp.
#pragma once
#include <cstdint>
#include <string>

#include "palladion/gpu/device_class.h"
#include "palladion/gpu/gpu.h"
#include "palladion/graph/exec.h"
#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"

namespace palladion::render::loop {

inline constexpr char kRgba8Form[] = "loop.rgba8.v1";
inline constexpr char kNv12Form[] = "loop.nv12.v1";
inline constexpr char kSurfaceForm[] = "loop.nv12-surface.v1";

/// The implementation of an output kind ("loop.out.rgba8", "loop.out.nv12", "loop.out.surface"), on both classes.
const char* output_implementation(graph::OutputKind k);
/// The form it writes.
const char* output_form(graph::OutputKind k);

/// The cut axis of each kind's pass: its name (the count its sizes give) and the picture rows one unit covers.
inline constexpr char kRowsAxis[] = "rows";
inline constexpr char kPairsAxis[] = "pairs";
/// The pixel count: the even extent's texels (the picture's for RGBA8), its worst unit one unit's.
inline constexpr char kPixelsCount[] = "pixels";
const char* output_axis(graph::OutputKind k);
std::uint32_t output_rows_per_unit(graph::OutputKind k);

/// An extent made even by padding, as the NV12 kinds take it (the encoders take even extents).
struct Extent {
  std::uint32_t width = 0, height = 0;
};
Extent even_extent(std::uint32_t width, std::uint32_t height);
/// The bytes of each kind's Readback product for a picture of this extent (whole 4-byte records).
std::uint64_t rgba8_bytes(std::uint32_t width, std::uint32_t height);
std::uint64_t nv12_bytes(std::uint32_t width, std::uint32_t height);
/// The threads for one row pair of a word kernel of NV12 (nv12Word) of an even width: its luma words (width / 2), then the most CbCr
/// words a pair owns (a CbCr row of an even width starts at a word boundary or two bytes into one).
constexpr std::uint64_t nv12_threads(std::uint32_t width) { return width / 2 + (width + 3) / 4; }

/// The matrix's rows in codes, as the present Converter's rows() makes them from kVideoTags (BT.709, limited range):
/// code = ((r * row[0] + g * row[1]) + b * row[2]) + row[3], rounded and clamped to 0..255. The loop cannot include
/// media's header until R7's split lands; a baseline test holds these equal to kVideoTags' derivation.
struct VideoRows {
  float y[4], cb[4], cr[4];
};
VideoRows video_rows();

/// Each kind's pass's declared Cost on a class (what its fragment declares).
graph::Cost output_cost(graph::OutputKind k, gpu::DeviceClass c);

/// The pushed blocks of the kinds' kernels (shaders/loop/outputs.slang), as record writes them; outputs.cpp asserts their
/// layout against the shader tool's.
namespace abi {
struct Rgba8 {
  std::uint64_t bytes;
  std::uint32_t width, height, row0, rows;
  std::uint64_t picture;
};
struct alignas(16) Rows {  // a float4 each: 16-byte aligned in the block, as in Slang's layout
  float y[4], cb[4], cr[4];
};
struct alignas(16) Nv12 {
  std::uint64_t bytes;
  std::uint32_t width, height, src_width, src_height;
  Rows rows;
  std::uint32_t pair0, pairs, pad0, pad1;
  std::uint64_t picture;
};
struct alignas(16) Planes {
  Rows rows;
  std::uint32_t width, height, src_width, src_height, pair0, pairs, pad0, pad1;
  std::uint64_t picture, luma, chroma;
};
/// video_rows() as the blocks hold them.
Rows video_rows_block();
/// The threads of one group of each kernel (x, y).
inline constexpr std::uint32_t kRgba8Group[2] = {8, 8};
inline constexpr std::uint32_t kWideGroup[2] = {32, 2};  // csRgba32 and csPack32
inline constexpr std::uint32_t kNv12Group[2] = {64, 1};
inline constexpr std::uint32_t kPlanesGroup[2] = {8, 8};
}  // namespace abi

/// Registers the three forms. On a registry with register_today_kinds and the picture's form
/// (regions::register_composite).
void register_output_forms(graph::Registry& r);
/// A kind's implementation, on both classes, as register_output_kinds registers it (a test wraps it).
graph::Implementation output_implementation_of(graph::OutputKind k);
/// The three forms and the three implementations, each the line of its kind on both classes.
void register_output_kinds(graph::Registry& r);

/// Why a sink's surface cannot be bound as a product of the surface form `form` for a picture of width x height, or
/// empty when it can. Any surface form: one plane a component, each of the component's kind, a texture plane of its
/// format with at least its usage, one layer, one level and one sample. engine.out.surface's form (kSurfaceForm) also needs the planes' extents to be the
/// picture's even extent and half of it. The engine asks before it binds, so a sink that does not fit fails the job by
/// name and is never indexed past its planes or written past them.
std::string surface_refusal(const graph::Form& form, const gpu::Surface& surface, std::uint32_t width,
                            std::uint32_t height);

}  // namespace palladion::render::loop
