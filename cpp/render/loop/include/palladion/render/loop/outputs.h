// The output kinds' implementations (C12 N4, the frame loop plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md,
// S16): engine.out.rgba8, engine.out.nv12, engine.out.surface and engine.out.surface10 (graph/today.h), each one compute pass that reads the
// picture (regions::kPicture, the composite's display-linear RGBA32Float) and writes one form. Their kernels are
// shaders/loop/outputs.slang.
//
//   loop.rgba8.v1   RGBA8 sRGB-encoded in Readback memory: four bytes a texel, R, G, B and 255, rows 4 * width bytes
//                   apart, width the picture's. The frame cache's stored layout (a cache write roots this node).
//   loop.nv12.v1    NV12 in Readback memory, of the even extent (an odd width or height padded by repeating the last
//                   column or row): luma rows `width` bytes apart, then the interleaved CbCr rows (media's
//                   VideoFormat::nv12Bytes(width)), in whole 4-byte words, the last word's tail zero.
//   loop.nv12-surface.v1  the same NV12 in an encoder surface's two planes: R8Unorm luma of the even extent, RG8Unorm
//                   CbCr of half of it. The lowering's HandOff follows the pass (gpu.h, Surface).
//   loop.nv12-linear.v1  loop.nv12.v1's rows `surface_pitch` bytes apart in an encoder surface's one linear plane (NVENC
//                   reads one buffer through CUDA: gpu/export.h). A second implementation of engine.out.surface, on
//                   vulkan_core only and preferred there. Its bytes are loop.nv12.v1's, not the two-plane form's, whose
//                   chroma sums in another order; what a row holds past the picture's width is unspecified.
//   loop.p010-surface.v1  engine.out.surface10's: loop.nv12-surface.v1's planes with a 10-bit sample in the high bits of
//                   16 (R16Unorm, RG16Unorm). Its samples come from the picture's own values and not from an 8-bit
//                   code of them, and its chroma is sharpened for the player that spreads it (shaders/loop/samples10.slang).
//   loop.p010-linear.v1  the same samples in one linear plane, as loop.nv12-linear.v1 lays it out with rows twice as long;
//                   on vulkan_core only and preferred there.
//
// engine.out.surface10 has a second identity group on each class, ".wide", for the outputs beside sRGB (palladion/ir/
// output_transform.h): the same forms, whose samples one kernel makes for all of them, from the output's block (output_block)
// and its rows (video_rows). A preset's line names one group or the other, by its settings.output_transform (choose_output).
//
// The bytes: writeFinal's code (shaders/frame/composite_common.slang) decided exactly by thresholds, then the
// conversion's BT.709 limited-range matrix (videoTags, cpp/media) on those codes as k / 255, in binary32 in a fixed
// order with contraction pinned off (engine.out.surface10 has the sRGB encoding by a table of 288 straight segments,
// within 0.02 of its code, in the place of the 8-bit code); chroma the mean of each 2x2 block, sited at its centre, and in
// 10 bits at its left or, of PQ, at its top left sample (chroma_top_left). Each kind's bytes equal the
// independent CPU reference's on every device (cpp/render/loop/tests/output_reference.h; the coordinator's gate).
//
// The cut (S16, M2's "the output kinds' costs"): not regional, so no output kind joins an L8 run with the picture's
// stages; each pass has an axis of its own, "rows" for engine.out.rgba8 and "pairs" (row pairs) for the NV12 kinds, so a
// chunk of the NV12 kinds is always whole row pairs. One dispatch a chunk. Each Cost is Provisional, per class, with its
// source beside it in outputs.cpp.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/gpu/device_class.h"
#include "palladion/gpu/gpu.h"
#include "palladion/graph/exec.h"
#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"
#include "palladion/ir/output_transform.h"
#include "palladion/render/loop/row_hashes.h"

namespace palladion::render::loop {

inline constexpr char kRgba8Form[] = "loop.rgba8.v1";
inline constexpr char kNv12Form[] = "loop.nv12.v1";
inline constexpr char kSurfaceForm[] = "loop.nv12-surface.v1";
inline constexpr char kLinearSurfaceForm[] = "loop.nv12-linear.v1";
inline constexpr char kLinearSurfaceImplementation[] = "loop.out.surface-linear";
inline constexpr char kSurface10Form[] = "loop.p010-surface.v1";
inline constexpr char kLinearSurface10Form[] = "loop.p010-linear.v1";
inline constexpr char kLinearSurface10Implementation[] = "loop.out.surface10-linear";
inline constexpr char kWideSurface10Implementation[] = "loop.out.surface10.wide";
inline constexpr char kWideLinearSurface10Implementation[] = "loop.out.surface10-linear.wide";

/// The implementation of an output kind on both classes: "loop.out.rgba8", "loop.out.nv12", "loop.out.surface",
/// "loop.out.surface10".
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
/// The linear surface form's row pitch (256-byte aligned, as today's NVENC sink lays its buffer out) and its plane's bytes.
/// `bits` of a sample: 8, or 10, which take two bytes.
std::uint32_t surface_pitch(std::uint32_t width, std::uint32_t bits = 8);
std::uint64_t linear_surface_bytes(std::uint32_t width, std::uint32_t height, std::uint32_t bits = 8);

/// What the surface's writer says of each cell of the even extent (shaders/loop/row_cells.slang): the sums of the codes,
/// with a hash before them on a linear plane. They lie row-major in an own Readback slot that its judged point names.
/// A cell has one writer, a work group,
/// which covers one cell or several whole ones. It lies in one place of row_hashes.h, and a chunk starts at a cell's top. Two
/// pictures of one extent with the same hash in a cell have the same samples there, whichever pass wrote them.
struct RowCells {
  const char* point;
  std::uint32_t width, height;
  bool hash = true;
  constexpr std::uint32_t pairs() const { return height / 2; }  // of rows; a pass's finest chunk is finest_pairs
};
inline constexpr RowCells kWideCells{"row cells", 128, 4}, kSquareCells{"row cells of squares", 16, 16};
inline constexpr RowCells kPlaneCells{"plane sums", 16, 16, false};
inline constexpr RowCells kRowCells[] = {kWideCells, kSquareCells, kPlaneCells};
/// A chroma sample of 10 bits is sharpened by those about it, within its own square of so many px (shaders/loop/samples10.slang):
/// a pass that writes them starts its chunks at a square's first row, so that no sample depends on where they are cut.
inline constexpr std::uint32_t kChromaSquare = 16;
/// The finest chunk, in row pairs, of a pass that writes samples of `bits`, and `cells` with them where it tells its rows.
constexpr std::uint32_t finest_pairs(std::uint32_t bits, const RowCells* cells) {
  const std::uint32_t own = cells ? cells->pairs() : 1;
  return bits == 10 && own < kChromaSquare / 2 ? kChromaSquare / 2 : own;
}
std::uint64_t row_cells_bytes(const RowCells& of, std::uint32_t width, std::uint32_t height);
/// The slot, and the judge of the point over it, which asks for nothing.
graph::SlotTemplate row_cells_slot(const RowCells& of);
graph::Judgement judge_row_cells(std::uint32_t point, std::span<const std::span<const std::byte>> words);
/// The hash and the mean of each place (row_hashes.h), whatever cells its samples are in.
struct FoldedRows {
  RowHashes rows;  // empty for a surface in two planes
  SmallPicture small;
};
FoldedRows fold_row_cells(const RowCells& of, std::span<const std::byte> cells, std::uint32_t width, std::uint32_t height);

/// The matrix's rows in codes (BT.709, limited range):
/// code = ((r * row[0] + g * row[1]) + b * row[2]) + row[3], rounded and clamped to 0..255, or to 0..1023 for `bits` of 10. The files say
/// which matrix that is by videoTags (cpp/media, which the loop does not link): sinks_test.cpp holds the two together.
struct VideoRows {
  float y[4], cb[4], cr[4];
};
/// PQ's are BT.2020's non-constant luminance; every other output's are BT.709's.
VideoRows video_rows(std::uint32_t bits = 8, ir::OutputTransform output = ir::OutputTransform::Srgb);

/// PQ in light: graphics white, and the peak that its curve takes. What is brighter is the peak.
inline constexpr double kPqWhiteNits = 203, kPqPeakNits = 1000;
/// What the kernels of the outputs beside sRGB read of one (shaders/loop/output_codes.slang, OutputBlock): kOutputBlockHead
/// words, then a slope and a value at 0 for each segment of its transfer curve, 32 of equal length between each power of two
/// and the next. The curve so made is within 0.023 of a 10-bit code of its definition, and the same bits on every device.
/// std::logic_error for sRGB, which has kernels of its own.
inline constexpr std::uint32_t kOutputBlockHead = 16;
std::span<const float> output_block(ir::OutputTransform);
/// Whether its chroma sits at the top left sample of each 2x2 block, by 1 2 1 each way, or at its left, between the rows,
/// by 1 2 1 across. Of 10 bits: a video of 8 has each block's mean, at the centre.
bool chroma_top_left(ir::OutputTransform);
/// Has a preset's lines for engine.out.surface10 name the group that draws its settings.output_transform, in place of
/// sRGB's. Before it is resolved, whoever set that output.
void choose_output(schema::PresetT& preset);

/// Each kind's pass's declared Cost on a class (what its fragment declares).
graph::Cost output_cost(graph::OutputKind k, gpu::DeviceClass c);
graph::Cost linear_surface_cost(std::uint32_t bits);  // on vulkan_core, their one class; for sRGB
/// engine.out.surface10's for the outputs beside sRGB, its one linear plane or its two.
graph::Cost wide_surface_cost(bool one_plane, gpu::DeviceClass c);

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
  std::uint32_t pair0, pairs, pitch, pad1;
  std::uint64_t cells, output, picture;
};
struct alignas(16) Planes {
  Rows rows;
  std::uint32_t width, height, src_width, src_height, pair0, pairs;
  std::uint64_t cells, output, picture, luma, chroma;
};
/// video_rows as the blocks hold them.
Rows video_rows_block(std::uint32_t bits = 8, ir::OutputTransform output = ir::OutputTransform::Srgb);
/// The threads of one group of each kernel (x, y).
inline constexpr std::uint32_t kRgba8Group[2] = {8, 8};
inline constexpr std::uint32_t kWideGroup[2] = {32, 2};    // csRgba32 and csPack32
inline constexpr std::uint32_t kWideGroup10[2] = {32, 8};  // csPack10 and csPackWide: eight squares
inline constexpr std::uint32_t kNv12Group[2] = {64, 1};
inline constexpr std::uint32_t kPlanesGroup[2] = {8, 8};
}  // namespace abi

/// Registers the six forms. On a registry with register_today_kinds and the picture's form
/// (regions::register_composite).
void register_output_forms(graph::Registry& r);
/// A kind's implementation on both classes, as register_output_kinds registers it (a test wraps it).
graph::Implementation output_implementation_of(graph::OutputKind k);
/// The linear implementation of engine.out.surface, or of engine.out.surface10 for `bits` of 10, on vulkan_core.
graph::Implementation linear_surface_implementation(std::uint32_t bits = 8);
/// engine.out.surface10's for the outputs beside sRGB: its linear plane, or its two planes on both classes. Of the frame
/// (InstanceContext::frame) they read regions::CompositeFrame::output.
graph::Implementation wide_surface_implementation(bool linear);
/// Every kind's passes over a picture that their kernels make where they code it, in the place of a stored one: `module` is
/// outputs.slang compiled so, and `picture` gives what stands in the pushed blocks for the picture's handle. For a fused form.
using PictureOf = std::function<std::uint64_t(graph::RecordContext&, gpu::PassEncoder&)>;
std::vector<graph::Implementation> output_implementations_over(const std::shared_ptr<const gpu::ShaderModule>& module, const PictureOf& picture);
/// The forms and the implementations, each the line of its kind on both classes (a surface kind's on vulkan_core: the
/// linear one, then the planes; the outputs beside sRGB have no line of their own, choose_output).
void register_output_kinds(graph::Registry& r);

/// Why a sink's surface cannot be bound as a product of the surface form `form` for a picture of width x height, or
/// empty when it can. Any surface form: one plane a component, each of the component's kind, a texture plane of its
/// format with at least its usage, one layer, one level and one sample. The surface kinds' own forms also need the picture's
/// even extent: the two planes that extent and half of it, the linear plane exactly linear_surface_bytes. The engine asks before it binds, so a sink that does not fit fails the job by
/// name and is never indexed past its planes or written past them.
std::string surface_refusal(const graph::Form& form, const gpu::Surface& surface, std::uint32_t width,
                            std::uint32_t height);

/// For a record callback that writes the two planes, by its uses of them: throws where they are not the picture's even
/// extent and half of it. The engine refuses such a surface before it binds one, so this is a caller's broken contract,
/// thrown rather than written past or short of (a record callback has no refusal to return).
void check_bound_planes(const graph::RecordContext& c, std::uint32_t luma_use, std::uint32_t chroma_use);

}  // namespace palladion::render::loop
