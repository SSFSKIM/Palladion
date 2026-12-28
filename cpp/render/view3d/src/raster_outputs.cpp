#include "palladion/render/view3d/raster_outputs.h"

#include <algorithm>
#include <array>
#include <stdexcept>

#include "id_step.h"
#include "images_step.h"
#include "lit_step.h"
#include "palladion/render/loop/fused_pass.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/shaders/pld_view3d_fused_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {

using namespace graph;
using loop::FusedOutput;
namespace fused = loop::fused_pass;
namespace step = regions::composite_step;

// The composite's one slot follows the raster's.
constexpr std::uint32_t tables(bool shaded) { return shaded ? id_step::kSlots : raster_step::kSlots; }
constexpr std::uint32_t kComposite = 1, kOutput = 2;    // links

template <class Context>
Context without_view(Context c) {
  c.nodes = c.nodes.subspan(kComposite);
  return c;
}

std::vector<Count> counts(FusedOutput o, const void* frame, std::uint32_t width, std::uint32_t height) {
  auto out = raster_step::counts(frame, width, height);
  for (auto& c : fused::counts(o, frame, width, height)) out.push_back(std::move(c));
  return out;
}

// The raster holds triangle numbers, and the pass that composes shades them.
void shade(FusedForm& f, FusedOutput o) {
  constexpr std::uint32_t kTables = tables(true);
  enum Pass : std::uint32_t { Addresses, Raster, Compose };
  const auto kernel = planar(o) ? shaders::shaded_planes() : shaders::shaded_bytes();
  const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> with_images[]{{kernel, planar(o) ? shaders::shaded_planes_images() : shaders::shaded_bytes_images()}};
  f.exec.modules = {shaders::addresses(), shaders::view_ids(), kernel};
  const auto view = id_step::pipeline(f.id + ".view"), cut = raster_step::cut(view);
  f.exec.pipelines = {id_step::addresses_pipeline(), view, cut, raster_step::touching(view), raster_step::touching(cut)};
  for (auto& p : fused::pipelines(o, kernel, f.id, fused::Backdrop::Shaded)) f.exec.pipelines.push_back(std::move(p));
  images_step::with_images(f.exec, with_images);
  f.exec.plan = [o, id = f.id](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment g;
    g.cpu = true;
    g.slots = id_step::slots();
    g.slots.push_back(step::tables());
    auto inputs = step::raster_uses(kTables, SlotRef::own(id_step::kIds), nodes[kComposite], kComposite);
    std::ranges::copy(id_step::uses(nodes.front()), std::back_inserter(inputs));
    g.passes = {id_step::addresses_pass(nodes.front()), id_step::pass(pc.device_class, nodes.front()),
                fused::pass(o, pc.device_class, std::move(inputs), kOutput, fused::Backdrop::Shaded)};
    g.passes[Compose].name = id;
    fused::tell_rows(o, g, fused::Backdrop::Shaded);
    return g;
  };
  f.exec.record = [o](RecordContext& c) {
    if (c.template_index == Addresses) return id_step::record_addresses(c, c.pipelines[0]);
    if (c.template_index == Raster) return id_step::record(c, images_step::of_draws(c.pipelines, 1, 2, 3));
    c.pipelines = images_step::of_frame(c, !regions::FrameContext::from(c.frame).producers.view->view3d.images.empty());
    fused::record(o, c, 5, [](const RecordContext& r, const gpu::PassEncoder& e) {
      auto in = step::raster_inputs(r, e);
      const auto it = std::ranges::find(r.tmpl.uses, SlotRef::own(id_step::kAddresses), &UseTemplate::slot);
      in.samples = e.address(r.uses[std::size_t(it - r.tmpl.uses.begin())][0]);
      return in;
    }, fused::Backdrop::Shaded);
  };
}

void take_colours(FusedForm& f, FusedOutput o) {
  constexpr std::uint32_t kTables = tables(false);
  enum Pass : std::uint32_t { Raster, Compose };
  const auto kernel = fused::raster_module(o);
  f.exec.modules = {shaders::view_opaque(), kernel};
  const auto view = raster_step::pipeline(f.id + ".view"), cut = raster_step::cut(view), facing = raster_step::facing(view);
  f.exec.pipelines = {view, cut, facing, raster_step::touching(view), raster_step::touching(cut), raster_step::touching(facing)};
  for (auto& p : fused::pipelines(o, kernel, f.id)) f.exec.pipelines.push_back(std::move(p));
  images_step::with_lamps(f.exec);
  images_step::with_images(f.exec);
  f.exec.plan = [o, id = f.id](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment g;
    g.cpu = true;
    g.slots = raster_step::slots();
    g.slots.push_back(step::tables());
    g.passes = {raster_step::pass(pc.device_class, nodes.front()),
                fused::pass(o, pc.device_class, step::raster_uses(kTables, SlotRef::own(raster_step::kColor), nodes[kComposite], kComposite), kOutput)};
    g.passes[Compose].name = id;
    fused::tell_rows(o, g);
    return g;
  };
  f.exec.record = [o](RecordContext& c) {
    if (c.template_index == Raster) raster_step::record(c, images_step::of_draws(c.pipelines, lit_step::whole(*regions::FrameContext::from(c.frame).producers.view), 0, 1, 2, 3, 5));
    else fused::record(o, c, 6, step::raster_inputs);
  };
}

}  // namespace

std::string raster_output_id(FusedOutput o, gpu::DeviceClass c) {
  const std::string kind = std::string(loop::name(o)).substr(sizeof "loop.fused." - 1);
  return "view3d.raster." + kind + (c == gpu::DeviceClass::AppleTile ? ".metal" : "");
}

FusedForm raster_output(FusedOutput o, gpu::DeviceClass cls, CountLinks links) {
  FusedForm f;
  f.id = raster_output_id(o, cls);
  f.chain = loop::fused_output(o).chain;
  const std::string view = view_implementation(cls, links);
  f.chain.insert(f.chain.begin(), ChainLink{"engine.view3d", view, 0, 0, {1, 2}, view + ".opaque"});
  f.classes = {cls};
  f.without_ids = true;  // the view's ids would draw it again
  const bool shaded = id_step::shades(cls);
  if (shaded) shade(f, o);
  else take_colours(f, o);
  if (loop::linear(o) || loop::planar(o)) f.exec.judge = loop::judge_row_cells;
  f.exec.fits = [o](const FitContext& c) {
    // A group that shades its square has no pixel before it, which chroma at the top left reads: the chain draws those.
    if (linear(o) && loop::chroma_top_left(fused::output_of(o, c.frame)))
      return c.within("chroma at the top left of a view shaded in squares", 1, 0);
    if (!fused::fits(o, c)) return false;
    if (const auto* s = regions::FrameContext::from(c.frame).description->scene3.get(); s && !(s->densities.empty() && s->lines.empty()))
      return c.within("light and mist in the air, or lines in space", 1, 0);
    return raster_step::fits(c) && (!c.hard_ceiling_ps || c.within(counts(o, c.frame, c.width, c.height)));
  };
  f.exec.sizes = [o, shaded](const SizeContext& c) {
    Sizes s = shaded ? id_step::sizes(c) : raster_step::sizes(c, true);
    if (!s.error.empty()) return s;
    const Sizes composite = step::sizes(without_view(c));
    s.error = composite.error.empty() ? fused::refusal(o, c) : composite.error;
    if (!s.error.empty()) return s;
    s.slots.push_back(composite.slots.at(0) + fused::block_bytes(o, c.frame));
    if (const auto* of = fused::cells(o, shaded ? fused::Backdrop::Shaded : fused::Backdrop::Read))
      s.slots.push_back(loop::row_cells_bytes(*of, c.width, c.height));
    s.counts = counts(o, c.frame, c.width, c.height);
    return s;
  };
  f.exec.cpu = [o, shaded](const CpuContext& c) {
    if (shaded) id_step::upload(c);
    else raster_step::upload(c, true);
    fused::upload(o, without_view(c), tables(shaded));
  };
  return f;
}

void register_raster_outputs(Registry& r, CountLinks links) {
  std::string error;
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile})
    for (const FusedOutput o : loop::kFusedOutputs) {
      const auto over = loop::fused_output(o);  // the linear plane is Vulkan's alone
      if (over.runs_on(cls) && !r.add_fused(raster_output(o, cls, links), &error))
        throw std::logic_error("register_raster_outputs: " + error);
    }
}

}  // namespace palladion::render::view3d
