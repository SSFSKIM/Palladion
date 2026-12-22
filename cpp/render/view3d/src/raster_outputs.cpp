#include "palladion/render/view3d/raster_outputs.h"

#include <algorithm>
#include <stdexcept>

#include "palladion/render/loop/fused_pass.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {

using namespace graph;
using loop::FusedOutput;
namespace fused = loop::fused_pass;
namespace step = regions::composite_step;

enum Pass : std::uint32_t { Raster, Compose };
constexpr std::uint32_t kTables = raster_step::kSlots;  // the composite's one slot follows the raster's
constexpr std::uint32_t kComposite = 1, kOutput = 2;    // links

template <class Context>
Context without_view(Context c) {
  c.nodes = c.nodes.subspan(kComposite);
  return c;
}

std::vector<Count> counts(FusedOutput o, const void* frame, std::uint32_t width, std::uint32_t height) {
  auto out = raster_step::counts(frame, width, height);
  for (auto& c : fused::counts(o, width, height)) out.push_back(std::move(c));
  return out;
}

}  // namespace

static std::string id_of(const char* what, FusedOutput o, gpu::DeviceClass c) {
  const std::string kind = o == FusedOutput::Rgba8 ? "rgba8" : o == FusedOutput::Nv12 ? "nv12" : o == FusedOutput::Planes ? "planes" : "linear";
  return std::string("view3d.") + what + "." + kind + (c == gpu::DeviceClass::AppleTile ? ".metal" : "");
}

std::string raster_output_id(FusedOutput o, gpu::DeviceClass c) { return id_of("raster", o, c); }
std::string list_output_id(FusedOutput o, gpu::DeviceClass c) { return id_of("lists", o, c); }

FusedForm list_output(FusedOutput o, gpu::DeviceClass cls, CountLinks links) {
  // The composed output before the pools' report, so that nothing waits for a judged point within the frame: a frame
  // whose pools overflowed is made again whole, its output with it.
  constexpr std::uint32_t kCompose = list_step::kReport, kTable = list_step::kSlots;
  FusedForm f;
  f.id = list_output_id(o, cls);
  f.chain = loop::fused_output(o).chain;
  const std::string view = view_implementation(cls, links);
  f.chain.insert(f.chain.begin(), ChainLink{"engine.view3d", view, 0, 0, {}, view});
  f.classes = {cls};
  f.without_ids = true;
  list_step::kernels(f.exec, cls, links);
  const std::size_t first = f.exec.pipelines.size();
  const auto kernel = fused::list_module(o);
  f.exec.modules.push_back(kernel);
  for (auto& p : fused::pipelines(o, kernel, f.id)) f.exec.pipelines.push_back(std::move(p));
  f.exec.plan = [o, id = f.id](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment g = list_step::plan(nodes.front(), pc);
    g.slots.push_back(step::tables());
    auto uses = step::raster_uses(kTable, SlotRef::own(list_step::kColor), nodes[kComposite], kComposite);
    for (const std::uint32_t slot : {list_step::kSamples, list_step::kHeads})
      uses.push_back({SlotRef::own(slot), gpu::Access::Read, gpu::kStageCompute});
    PassTemplate compose = fused::pass(o, pc.device_class, std::move(uses), kOutput);
    compose.name = id;
    g.passes.insert(g.passes.begin() + kCompose, std::move(compose));
    return g;
  };
  f.exec.sizes = [o, cls](const SizeContext& c) {
    Sizes s = list_step::sizes(c, cls);
    if (!s.error.empty()) return s;
    const Sizes composite = step::sizes(without_view(c));
    s.error = composite.error.empty() ? fused::refusal(o, c) : composite.error;
    if (!s.error.empty()) return s;
    s.slots.push_back(composite.slots.at(0));
    for (auto& n : fused::counts(o, c.width, c.height))  // both may cut on rows, the same ones
      if (std::ranges::find(s.counts, n.name, &Count::name) == s.counts.end()) s.counts.push_back(std::move(n));
    return s;
  };
  f.exec.cpu = [](const CpuContext& c) {
    list_step::upload(c);
    step::upload(without_view(c), kTable);
  };
  f.exec.judge = [cls, links](std::uint32_t, std::span<const std::span<const std::byte>> words) {
    return list_step::judge(cls, links, words);
  };
  f.exec.record = [o, links, first](RecordContext& c) {
    if (c.template_index != kCompose)
      return list_step::record(c, c.template_index > kCompose ? c.template_index - 1 : c.template_index, links);
    // Between the overlay's uses and the output's own, the samples and then the heads.
    const std::size_t samples = c.uses.size() - (o == FusedOutput::Planes ? 2 : 1) - 2;
    fused::record(o, c, first, [samples](const RecordContext& c, const gpu::PassEncoder& e) {
      auto in = step::raster_inputs(c, e);
      in.samples = e.address(c.uses[samples][0]);
      in.records = std::uint32_t(c.sizes.slots[list_step::kSamples] / 64);
      in.s = in.ow;
      in.ow = e.address(c.uses[samples + 1][0]);  // the heads (loop::fused_pass::list_module)
      return in;
    });
  };
  return f;
}

FusedForm raster_output(FusedOutput o, gpu::DeviceClass cls, CountLinks links) {
  FusedForm f;
  f.id = raster_output_id(o, cls);
  f.chain = loop::fused_output(o).chain;
  const std::string view = view_implementation(cls, links);
  f.chain.insert(f.chain.begin(), ChainLink{"engine.view3d", view, 0, 0, {}, view + ".opaque"});
  f.classes = {cls};
  f.without_ids = true;  // the view's ids would draw it again
  const auto kernel = fused::raster_module(o);
  f.exec.modules = {shaders::view_opaque(), kernel};
  f.exec.pipelines = {raster_step::pipeline(f.id + ".view")};
  for (auto& p : fused::pipelines(o, kernel, f.id)) f.exec.pipelines.push_back(std::move(p));
  f.exec.plan = [o, id = f.id](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment g;
    g.cpu = true;
    g.slots = raster_step::slots();
    g.slots.push_back(step::tables());
    g.passes = {raster_step::pass(pc.device_class, nodes.front()),
                fused::pass(o, pc.device_class, step::raster_uses(kTables, SlotRef::own(raster_step::kColor), nodes[kComposite], kComposite), kOutput)};
    g.passes[Compose].name = id;
    return g;
  };
  f.exec.fits = [o](const FitContext& c) {
    return raster_step::fits(c) && (!c.hard_ceiling_ps || c.within(counts(o, c.frame, c.width, c.height)));
  };
  f.exec.sizes = [o](const SizeContext& c) {
    Sizes s = raster_step::sizes(c);
    if (!s.error.empty()) return s;
    const Sizes composite = step::sizes(without_view(c));
    s.error = composite.error.empty() ? fused::refusal(o, c) : composite.error;
    if (!s.error.empty()) return s;
    s.slots.push_back(composite.slots.at(0));
    s.counts = counts(o, c.frame, c.width, c.height);
    return s;
  };
  f.exec.cpu = [](const CpuContext& c) {
    raster_step::upload(c);
    step::upload(without_view(c), kTables);
  };
  f.exec.record = [o](RecordContext& c) {
    if (c.template_index == Raster) raster_step::record(c, c.pipelines[0]);
    else fused::record(o, c, 1, step::raster_inputs);
  };
  return f;
}

void register_raster_outputs(Registry& r, CountLinks links) {
  std::string error;
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile})
    for (const FusedOutput o : loop::kFusedOutputs) {
      const auto over = loop::fused_output(o);  // the linear plane is Vulkan's alone
      if (!over.runs_on(cls)) continue;
      for (auto form : {raster_output, list_output})
        if (!r.add_fused(form(o, cls, links), &error)) throw std::logic_error("register_raster_outputs: " + error);
    }
}

}  // namespace palladion::render::view3d
