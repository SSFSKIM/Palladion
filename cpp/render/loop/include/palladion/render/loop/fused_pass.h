// The one pass of a fused output (fused_outputs.h), for a form with links before the composite: one that makes what the
// pass composes itself, in passes before it. fused_bytes.slang and fused_planes.slang are written over where the backdrop
// comes from, so such a form names a module of theirs compiled for its own source and takes the rest from here.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/regions/composite_step.h"

namespace palladion::render::loop::fused_pass {

/// The module of `o` that reads a view's opaque raster in the stored view's place (fused_picture.slang, FUSED_RASTER).
std::shared_ptr<const gpu::ShaderModule> raster_module(FusedOutput o);
/// Whether `pipelines` of Read has a kernel in squares for a stored view, of the module shaders::fused_squares().
constexpr bool squares(FusedOutput o) { return linear(o) && !wide(o); }
/// How the pass's kernel gets a pixel's backdrop: read; from a stored view, for a linear plane in squares (csSquareBlocks), which `pipelines`
/// of Read has too; or shaded there (fused_picture.slang, FUSED_SHADED).
enum class Backdrop : std::uint8_t { Read, Stored, Shaded };
/// The pass's pipelines, from `module`. `record` takes them from the form's, at the index where they start.
std::vector<gpu::ComputePipelineDesc> pipelines(FusedOutput o, const std::shared_ptr<const gpu::ShaderModule>& module,
                                                const std::string& id, Backdrop = Backdrop::Read);
/// The pass: `inputs`, then its writes of link `link`'s product. Cut on the output kind's axis.
graph::PassTemplate pass(FusedOutput o, gpu::DeviceClass c, std::vector<graph::UseTemplate> inputs, std::uint32_t link,
                         Backdrop = Backdrop::Read);
/// The cells of a linear plane (outputs.h) that the pass writes: its groups'.
const RowCells& cells(Backdrop);
/// For a linear plane, the slot of those cells: the fragment's last own one, written by its last
/// pass, which is `pass`'s, and judged. The form's judge is judge_row_cells and its sizes give the slot row_cells_bytes.
void tell_rows(FusedOutput o, graph::Fragment& f, Backdrop = Backdrop::Read);
/// The video's output, from a frame's CompositeFrame: sRGB for a form that is not one of those beside it.
ir::OutputTransform output_of(FusedOutput o, const void* frame);
/// The composite's tables' slot (composite_step.h) has the output's block (outputs.h) behind them in a form of the outputs
/// beside sRGB: its bytes, 0 for any other form, and the CPU work of the slot, in the place of composite_step::upload.
std::uint64_t block_bytes(FusedOutput o, const void* frame);
void upload(FusedOutput o, const graph::CpuContext& c, std::uint32_t slot);
/// Whether it is the quicker way to this frame's output (graph::Executable::fits).
bool fits(FusedOutput o, const graph::FitContext& c);
/// The counts its cost and its cut name.
std::vector<graph::Count> counts(FusedOutput o, const void* frame, std::uint32_t width, std::uint32_t height);
/// Why it cannot write a picture of this extent, or "". `finishes`: a form with the frame's finish in it, which any other refuses.
std::string refusal(FusedOutput o, const graph::SizeContext& c, bool finishes = false);
/// `inputs` reads the uses that `pass` was given. `finish`, of a form that finishes the picture too (finish.cpp): the address of its
/// Finish, written with the conversion's rows, which has the place of those in the pushed block.
void record(FusedOutput o, graph::RecordContext& c, std::size_t first_pipeline,
            const std::function<regions::composite_step::Inputs(const graph::RecordContext&, const gpu::PassEncoder&)>& inputs,
            Backdrop = Backdrop::Read,
            const std::function<std::uint64_t(graph::RecordContext&, gpu::PassEncoder&, const abi::FusedRows&)>& finish = {});

}  // namespace palladion::render::loop::fused_pass
