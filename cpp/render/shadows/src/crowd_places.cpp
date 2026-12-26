// engine.crowd.places: where a crowd's copies ask for their light (view3d/crowd.h; shaders/shadows/crowd_places.slang).
#include <stdexcept>
#include <string>

#include "frame.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/view3d/crowd.h"
#include "palladion/shaders/pld_shadows_shaders.h"

namespace palladion::render::shadows {
namespace {
using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;

constexpr char kCrowdPlaces[] = "engine.crowd.places";
struct Push {
  A head, copies, seen, places;
};
static_assert(sizeof(Push) == shaders::push::crowd_places::gPush::size);
SlotRef listed(U component) { return SlotRef::input(0, 0, component); }

void record(RecordContext& c) {
  auto* e = c.open();
  if (!e) return;
  const Push push{c.address(*e, listed(view3d::CrowdListHead)), c.address(*e, listed(view3d::CrowdListCopies)), c.address(*e, listed(view3d::CrowdListSeen)), c.address(*e, SlotRef::output())};
  if (c.template_index == 0) e->dispatch(c.pipelines[0], &push, sizeof push, 1);
  else e->dispatchIndirect(c.pipelines[1], &push, sizeof push, c.use(listed(view3d::CrowdListHead)), sizeof(view3d::abi::CrowdHead) + offsetof(view3d::abi::CrowdFound, lit));
  e->end();
}
}  // namespace

std::vector<NodeRef> add_crowd_light(GraphBuilder& b, const scene::FrameDescription& d, NodeRef list, std::span<const CastScenes> scenes, U step) {
  U most = 0;
  for (const auto& placed : d.scene3->runs)
    for (std::size_t k = 0; placed.run->crowd && k < placed.run->draws.size(); ++k)
      if (const scene::Draw3& draw = placed.run->draws[k]; draw.flat) most += (draw.copied->places->rows + 63) / 64 * 64;
  const NodeRef places = b.add(kCrowdPlaces, {Value::of(d.view->hash), Value::of(d.scene3->hash)}, {{Input::of(list)}});
  return add_placed_light(b, d, places, scenes, step, false, most);
}

void register_crowd_places(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_crowd_places: " + error); };
  view3d::register_crowd_kinds(r);
  NodeKind k;
  k.id = kCrowdPlaces;
  k.stage = Stage::Data;
  PortDecl list;
  list.name = "list", list.structure = Structure::Records;
  k.inputs = {list};
  for (const char* name : {"view", "scene3"}) {
    ParamDecl p;
    p.name = name, p.type = ParamType::Hash;
    k.params.push_back(p);
  }
  k.output = fixed({Domain::Data, Structure::Records, Coverage::None, {}});
  k.reuse = Reuse::Frame;
  require(r.add_kind(std::move(k), &error));

  Implementation i;
  i.kind = i.id = kCrowdPlaces;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kLightPlacesForm, "", {{view3d::kCrowdListForm}}};
  auto& x = i.exec;
  const auto module = shaders::crowd_places();
  x.modules = {module};
  for (const char* entry : {"csCrowdHead", "csCrowdPlaces"}) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("crowd.places.") + entry});
  x.plan = [](std::span<const NodeShape>, const PlanContext&) {
    constexpr U cs = gpu::kStageCompute;
    Fragment f;
    for (const bool head : {true, false}) {
      PassTemplate p;
      p.name = head ? "crowd.places.head" : "crowd.places";
      p.uses = {{listed(view3d::CrowdListHead), Read, head ? cs : cs | gpu::kStageIndirect}, {listed(view3d::CrowdListCopies), Read, cs}, {listed(view3d::CrowdListSeen), Read, cs}, {SlotRef::output(), head ? Write : ReadWrite, cs}};
      f.passes.push_back(std::move(p));
    }
    return f;
  };
  x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{sizeof(LightPlacesHead) + sizeof(LightPlace) * std::max<A>(view3d::Crowd::of_frame(c.frame).head.rows, 1)}}; };
  x.record = record;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kCrowdPlaces, gpu::DeviceClass::VulkanCore, {kCrowdPlaces}, &error));
}

}  // namespace palladion::render::shadows
