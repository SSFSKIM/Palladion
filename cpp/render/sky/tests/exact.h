// engine.sky_light by many rays of every surface's own, without a key view: what its other implementations are compared
// with. Group "exact.<rays>".
#pragma once
#include <cstring>
#include <stdexcept>
#include <string>

#include "../src/frame.h"
#include "palladion/render/opacity/kept.h"
#include "palladion/render/rays/parts.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_sky_check_shaders.h"

namespace palladion::render::sky::test {

struct ExactPush {
  std::uint64_t frame, lists, own, work, turn, others, rest, light, a, b, k, s, more, scene, moving, still;
};
static_assert(sizeof(ExactPush) == check::push::check::g::size);

inline std::string exact_group(std::uint32_t rays) { return "exact." + std::to_string(rays); }

inline void register_exact(graph::Registry& r, std::uint32_t rays) {
  using namespace graph;
  using U = std::uint32_t;
  using enum gpu::Access;
  const U turns = std::max(rays / 64, 1u);
  enum Use : U { Values, K, S, More, Others, Scene, Work, Light, OpenA, OpenB, Rest };
  Implementation i;
  i.kind = kSkyLight, i.id = exact_group(rays);
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {view3d::kAroundForm, "", {{view3d::kSurfacesForm}, {rays::kSceneForm}, {opacity::kKeptForm}, {kKeyForm}, {view3d::kAroundForm}, {view3d::kSurfacesForm}, {view3d::kCopiesForm}}};
  auto& x = i.exec;
  x.modules = {check::check(), check::check_glass()};
  for (const auto& m : x.modules) x.pipelines.push_back(gpu::ComputePipelineDesc{m, "csExact", "sky_light.exact"});
  x.plan = [turns](std::span<const NodeShape>, const PlanContext& pc) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"tiles"}, {"own"}, {"work"}, {"given", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    for (U t = 0; t < turns; ++t) {
      PassTemplate p;
      p.name = "sky_light.exact." + std::to_string(t);
      const auto use = [&](SlotRef s, gpu::Access a) { p.uses.push_back({s, a, gpu::kStageCompute}); };
      use(SlotRef::own(0), Read);
      for (const U c : {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest}) use(SlotRef::input(0, 0, c), Read);
      use(SlotRef::input(1, 0), Read), use(SlotRef::own(3), t ? ReadWrite : Write);
      if (t + 1 == turns)
        for (const U part : {view3d::AroundLightPart, view3d::AroundA, view3d::AroundB, view3d::AroundRest}) use(SlotRef::output(Port::Main, part), Write);
      use(SlotRef::own(4), Read), p.table = 4;
      rays::parts::tell(p, pc.device_class, rays::parts::Over::Whole);
      f.passes.push_back(std::move(p));
    }
    return f;
  };
  const auto room = [](const SizeContext& c) { return std::uint64_t(c.width) * c.height; };  // of the other surfaces
  x.outputs = [room](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{0, 0, 0, room(c) * view3d::kAroundBytes}}; };
  x.sizes = [room, turns](const SizeContext& c) {
    Sizes s;
    s.slots = {frame_bytes(*c.nodes[0], *regions::FrameContext::from(c.frame).producers.view), 64, 64, 128 * room(c), 16};
    // Not what it takes, which no bound of a Mac's lets by at more than a few hundred lines.
    for (U t = 0; t < turns; ++t) rays::parts::count(s, "sky_light.exact." + std::to_string(t), 1, rays::parts::kPixel);
    return s;
  };
  x.cpu = [](const CpuContext& c) { put_frame(c, kQualities[0]); };
  x.record = [turns](RecordContext& c) {
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    const auto address = [&](U u) { return e->address(c.uses[u].at(0)); };
    const auto handle = [&](U u) { return e->handle(c.uses[u].at(0)); };
    ExactPush p{};
    p.frame = address(Values), p.k = handle(K), p.s = handle(S), p.more = handle(More), p.others = address(Others), p.scene = handle(Scene), p.work = address(Work);
    if (c.template_index + 1 == turns) p.light = handle(Light), p.a = handle(OpenA), p.b = handle(OpenB), p.rest = address(Rest);
    if (c.nodes[0]->params[0].hash != ir::Hash{}) {  // around.slang's Given
      const TableRow row = c.table(*e);
      const std::uint64_t given[2] = {p.frame, 0};
      if (!row.bytes.empty()) std::memcpy(row.bytes.data(), given, sizeof given);
      p.frame = row.address;
    }
    // Some rows at a time: a dispatch that takes a second takes the card from everyone.
    const U rows = std::max((1u << 22) / (128 * std::max(c.width, 1u)), 8u) / 8 * 8;
    for (U row = 0; row < c.height; row += rows) {
      p.turn = c.template_index | (turns - 1) << 16 | std::uint64_t(row) << 32;
      e->dispatch(c.pipelines[c.nodes[0]->params[0].hash != ir::Hash{}], &p, sizeof p, (c.width + 7) / 8, (std::min(rows, c.height - row) + 7) / 8);
    }
    e->end();
  };
  std::string error;
  if (!r.add_implementation(std::move(i), &error)) throw std::logic_error("register_exact: " + error);
}

}  // namespace palladion::render::sky::test
