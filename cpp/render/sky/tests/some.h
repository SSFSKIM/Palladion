// A light as engine.light_kept says it, made from the whole of it: of one in `every` squares of `side` pixels nothing is told.
// What engine.sky_light finds of those is beside the rest as it was.
#pragma once
#include <algorithm>
#include <stdexcept>
#include <string>

#include "palladion/render/kept/kept.h"
#include "palladion/render/rays/parts.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_sky_check_shaders.h"

namespace palladion::render::sky::test {

inline constexpr char kSomeKept[] = "check.light_kept";

struct SomePush {  // shaders/sky/check_kept.slang
  std::uint32_t width, height, every, side;
  std::uint64_t asked, knots, round, rest, from, from_rest;
  std::uint32_t others, pad;
  std::uint64_t light, a, b, k, more;
};
static_assert(sizeof(SomePush) == check::push::check_kept::g::size);

inline void register_some_kept(graph::Registry& r) {
  using namespace graph;
  using U = std::uint32_t;
  using A = std::uint64_t;
  using enum gpu::Access;
  std::string why;
  NodeKind k;
  k.id = kSomeKept, k.stage = Stage::Data, k.reuse = Reuse::Frame;
  for (const char* name : {"surfaces", "light"}) {
    PortDecl p;
    p.name = name;
    k.inputs.push_back(p);
  }
  for (const char* name : {"every", "side"}) {
    ParamDecl p;
    p.name = name, p.type = ParamType::U32;
    k.params.push_back(p);
  }
  k.output = as_port(0);
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_some_kept: " + why); };
  require(r.add_kind(std::move(k), &why));
  Implementation i;
  i.kind = kSomeKept, i.id = "of the whole";
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {kept::kLightKeptForm, "", {{view3d::kSurfacesForm}, {view3d::kKnottedForm}}};
  auto& x = i.exec;
  x.modules = {check::check_kept()};
  static constexpr const char* kEntries[]{"csOthers", "csKnots", "csPixels"};
  for (const char* entry : kEntries) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[0], entry, std::string(kSomeKept) + "." + entry});
  static const auto out = [](U c) { return SlotRef::output(Port::Main, c); };
  static const auto light = [](U c) { return SlotRef::input(1, 0, c); };
  x.plan = [](std::span<const NodeShape>, const PlanContext& pc) {
    Fragment f;
    PassTemplate clear;
    clear.name = "clear", clear.kind = gpu::PassKind::Fill;
    clear.uses = {{out(kept::KeptAsked), Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(clear));
    for (U p = 0; p < 3; ++p) {
      PassTemplate t;
      t.name = kEntries[p];
      const auto use = [&](SlotRef s, gpu::Access a) { t.uses.push_back({s, a, gpu::kStageCompute}); };
      use(light(view3d::AroundKnots), Read);
      if (p == 0) use(light(view3d::AroundRest), Read), use(out(kept::KeptRoundRest), Write);
      if (p == 1) use(out(kept::KeptKnots), Write);
      if (p == 2) {
        for (const U c : {view3d::AroundLightPart, view3d::AroundA, view3d::AroundB}) use(light(c), Read);
        for (const U c : {view3d::SurfacesK, view3d::SurfacesMore}) use(SlotRef::input(0, 0, c), Read);
        for (const U c : {kept::KeptAsked, kept::KeptKnots, kept::KeptRoundRest}) use(out(c), ReadWrite);
        use(out(kept::KeptRound), Write);
      }
      if (rays::parts::held(pc.device_class)) t.cost = Cost{Cost::Fs::fs(20'000'000'000), {}, {}, 4096};  // not what it takes
      f.passes.push_back(std::move(t));
    }
    return f;
  };
  static const auto section = [](const auto& c) {  // the lamps' before it
    return kept::asked_of_round(c.width, c.height, U(view3d::share_nodes(*regions::FrameContext::from(c.frame).description->scene3).size()));
  };
  x.outputs = [](const SizeContext& c) {
    const A pixels = A(c.width) * c.height;
    std::vector<A> bytes(kept::kKeptComponents, 16);
    bytes[kept::KeptAsked] = section(c) + kept::asked_bytes(c.width, c.height, kept::kBitsOfRound);
    bytes[kept::KeptKnots] = view3d::knots_bytes(c.width, c.height), bytes[kept::KeptRound] = 16 * pixels, bytes[kept::KeptRoundRest] = view3d::kAroundBytes * pixels;
    return std::vector<std::vector<A>>{bytes};
  };
  x.sizes = [](const SizeContext&) { return Sizes{}; };
  x.record = [](RecordContext& c) {
    const auto bytes = [&](const SlotRef& at) -> A {
      const auto u = std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot) - c.tmpl.uses.begin();
      return u < A(c.tmpl.uses.size()) ? c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + u].slot].bytes : 0;
    };
    if (!c.template_index) {
      c.list.fill(c.pass, 0, bytes(out(kept::KeptAsked)) / 4 * 4, 0);
      return;
    }
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    const auto find = [&](const SlotRef& at) { return U(std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot) - c.tmpl.uses.begin()); };
    const auto address = [&](const SlotRef& at) { const U u = find(at); return u < c.tmpl.uses.size() ? e->address(c.uses[u].at(0)) : 0; };
    const auto handle = [&](const SlotRef& at) { const U u = find(at); return u < c.tmpl.uses.size() ? e->handle(c.uses[u].at(0)) : 0; };
    const U entry = c.template_index - 1;
    SomePush p{};
    p.width = c.width, p.height = c.height, p.every = c.nodes[0]->params[0].u, p.side = c.nodes[0]->params[1].u;
    if (entry == 2) p.asked = address(out(kept::KeptAsked)) + section(c);
    p.knots = address(out(kept::KeptKnots)), p.round = address(out(kept::KeptRound)), p.rest = address(out(kept::KeptRoundRest));
    p.from = address(light(view3d::AroundKnots)), p.from_rest = address(light(view3d::AroundRest));
    p.others = U(bytes(entry ? out(kept::KeptRoundRest) : light(view3d::AroundRest)) / view3d::kAroundBytes);
    if (!entry) p.others = std::min(p.others, U(bytes(out(kept::KeptRoundRest)) / view3d::kAroundBytes));
    p.light = handle(light(view3d::AroundLightPart)), p.a = handle(light(view3d::AroundA)), p.b = handle(light(view3d::AroundB));
    p.k = handle(SlotRef::input(0, 0, view3d::SurfacesK)), p.more = handle(SlotRef::input(0, 0, view3d::SurfacesMore));
    const U side = entry == 1 ? 8 * view3d::kKnotsApart : 8;
    if (!entry) e->dispatch(c.pipelines[0], &p, sizeof p, (p.others + 63) / 64, 1);
    else e->dispatch(c.pipelines[entry], &p, sizeof p, (c.width + side - 1) / side, (c.height + side - 1) / side);
    e->end();
  };
  require(r.add_implementation(std::move(i), &why));
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) require(r.prefer(kSomeKept, cls, {"of the whole"}, &why));
}

}  // namespace palladion::render::sky::test
