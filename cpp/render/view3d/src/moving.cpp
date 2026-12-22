#include "palladion/render/view3d/moving.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "palladion/graph/graph.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

enum Param : U { View, Scene, Step, From, To, Scale };
enum Pass : U { Raster, Resolve };
constexpr U kMotions = raster_step::kSlots;
enum Component : U { Ow, S, Motion, Near };

struct Push {
  Bytes draws;
  U width, height;
  float scale;
  U first_row;
  Bytes color, depth, ow, s, motion, near;
};
static_assert(sizeof(Push) == shaders::push::view_moving::g::size);

const scene::FrameDescription& description(const void* frame) { return *regions::FrameContext::from(frame).description; }

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
  constexpr U cs = gpu::kStageCompute;
  Fragment f;
  f.cpu = true;
  f.slots = raster_step::slots();
  f.slots[raster_step::kDepth].usage |= gpu::kTexSampled;
  f.slots.push_back({"motions", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  f.passes = {raster_step::pass(pc.device_class, nodes.front()),
              {"motion", gpu::PassKind::Compute, 0, Axis::None,
               {{SlotRef::own(kMotions), Read, cs}, {SlotRef::own(raster_step::kColor), Read, cs},
                {SlotRef::own(raster_step::kDepth), Read, cs}, {SlotRef::output(), Write, cs}}, {}, {}}};
  f.passes[Resolve].cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(150'000)}}};
  f.passes[Resolve].cut = CutAxis{"rows", 8, std::nullopt};
  return f;
}

std::vector<Count> counts(const void* frame, U width, U height) {
  auto out = raster_step::counts(frame, width, height);
  out.push_back({"rows", height, 1});
  return out;
}

Sizes sizes(const SizeContext& c) {
  Sizes s = raster_step::sizes(c);
  if (!s.error.empty()) return s;
  const auto& d = description(c.frame);
  const auto& p = c.nodes.front()->params;
  const U steps = U(scene::scene3_steps(d));
  if (p[From].u >= steps || p[To].u >= steps) s.error = "the moving view's part of the shutter is outside the description's steps";
  s.slots.push_back(std::max<Bytes>(1, d.scene3->draws.size()) * sizeof(DrawMotion));
  s.counts = counts(c.frame, c.width, c.height);
  return s;
}

void upload(const CpuContext& c) {
  raster_step::upload(c);
  const auto& p = c.nodes.front()->params;
  const auto& f = regions::FrameContext::from(c.frame);
  const auto motions = prepare_motion(*f.description, f.width(), f.height(), p[Step].u, p[From].u, p[To].u);
  if (!motions.empty()) std::memcpy(c.stream[kMotions].data(), motions.data(), motions.size() * sizeof(DrawMotion));
}

void record(RecordContext& c) {
  if (c.template_index == Raster) return raster_step::record(c, c.pipelines[Raster], true);
  auto* e = c.open();
  if (!e) return;
  const auto& out = c.uses[3];
  const Push push{e->address(c.uses[0][0]), c.width, c.height, c.nodes.front()->params[Scale].f[0], U(c.chunk.begin),
                  e->handle(c.uses[1][0]), e->handle(c.uses[2][0]), e->handle(out[Ow]), e->handle(out[S]),
                  e->handle(out[Motion]), e->handle(out[Near])};
  e->dispatch(c.pipelines[Resolve], &push, sizeof push, (c.width + 7) / 8, U(c.chunk.end - c.chunk.begin + 7) / 8);
  e->end();
}

bool fits(const FitContext& c) {
  if (!raster_step::fits(c)) return false;
  return c.within("a draw past what a sample can name, a card, or a surface that changes its shape during the shutter",
                  moving_view_draws(description(c.frame)) ? 0 : 1, 0) &&
         (!c.hard_ceiling_ps || c.within(counts(c.frame, c.width, c.height)));
}

}  // namespace

bool moving_view_draws(const scene::FrameDescription& d) {
  if (!d.scene3 || !d.view || d.scene3->draws.size() > kMovingDraws) return false;
  if (std::ranges::any_of(d.scene3->cards, [](const scene::Card& c) { return c.content && !c.content->draws.empty(); })) return false;
  return std::ranges::none_of(d.scene3->draws, [](const scene::Draw3& draw) {
    if (draw.translucent) return true;
    if (draw.kind != scene::Draw3::Kind::Kernel) return false;
    const auto& k = draw.kernel;
    for (std::size_t i = k.leaf_count; i < k.params.size(); ++i)
      if (std::memcmp(&k.params[i], &k.params[i - k.leaf_count], sizeof k.params[i])) return true;
    return false;
  });
}

void register_moving_view(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_moving_view: " + error); };
  const auto* still = r.kind("engine.view3d");
  if (!still) throw std::logic_error("register_moving_view: engine.view3d is not registered");
  NodeKind k = *still;
  k.id = kMovingView;
  k.ids = false;
  for (const char* name : {"from", "to"}) k.params.push_back({name, ParamType::U32});
  k.params.push_back({"scale", ParamType::F32});
  require(r.add_kind(std::move(k), &error));

  constexpr U usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  Form form;
  form.id = kMoving;
  for (const auto& [name, format] : {std::pair{"ow", gpu::Format::RGBA16Float}, {"s", gpu::Format::RGBA16Float},
                                     {"motion", gpu::Format::RG16Float}, {"near", gpu::Format::R32Float}}) {
    graph::Component c;
    c.name = name;
    c.format = format;
    c.usage = usage;
    form.components.push_back(std::move(c));
  }
  form.rounding = "roundHalf";
  require(r.add_form(std::move(form), &error));

  exprnodes::ensure_streams_form(r);
  Implementation i;
  i.kind = kMovingView;
  i.id = "view3d.moving";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
             {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }},
             {"4x sampled Depth32Float", [](const auto& f) { return (f.msaa.sampledTargetDepth32Float & 4) != 0; }}};
  i.forms = {kMoving, "", {std::vector<std::string>{exprnodes::kForm}}};
  const auto raster = shaders::view_moving_raster(), resolve = shaders::view_moving();
  i.exec.modules = {raster, resolve};
  auto draw = raster_step::pipeline("view3d.moving");
  draw.module = raster;
  i.exec.pipelines = {draw, gpu::ComputePipelineDesc{resolve, "csMoving", "view3d.moving.resolve"}};
  i.exec.plan = plan;
  i.exec.sizes = sizes;
  i.exec.cpu = upload;
  i.exec.record = record;
  i.exec.fits = fits;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kMovingView, gpu::DeviceClass::VulkanCore, {"view3d.moving"}, &error));
}

}  // namespace palladion::render::view3d
