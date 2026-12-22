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
/// The same where a pixel may have its four samples composed already (FUSED_LISTS): Inputs::samples and records are
/// their store, Inputs::ow is the address of a word a pixel that names its record there, and Inputs::s is the raster.
std::shared_ptr<const gpu::ShaderModule> list_module(FusedOutput o);
/// The pass's pipelines, from `module`. `record` takes them from the form's, at the index where they start.
std::vector<gpu::ComputePipelineDesc> pipelines(FusedOutput o, const std::shared_ptr<const gpu::ShaderModule>& module,
                                                const std::string& id);
/// The pass: `inputs`, then its writes of link `link`'s product. Cut on the output kind's axis.
graph::PassTemplate pass(FusedOutput o, gpu::DeviceClass c, std::vector<graph::UseTemplate> inputs, std::uint32_t link);
/// The counts its cost and its cut name.
std::vector<graph::Count> counts(FusedOutput o, std::uint32_t width, std::uint32_t height);
/// Why it cannot write a picture of this extent, or "".
std::string refusal(FusedOutput o, const graph::SizeContext& c);
/// `inputs` reads the pass's first `input_uses` uses.
void record(FusedOutput o, graph::RecordContext& c, std::uint32_t input_uses, std::size_t first_pipeline,
            const std::function<regions::composite_step::Inputs(const graph::RecordContext&, const gpu::PassEncoder&)>& inputs);

}  // namespace palladion::render::loop::fused_pass
