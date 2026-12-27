// engine.light_arrived of one instant that is described, made alone on a device and read back: for its tests and for pld-arrived.
#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../sky/tests/world.h"
#include "palladion/render/traced/traced.h"
#include "palladion/render/view3d/arrived.h"

namespace palladion::render::traced::test {

inline constexpr char kReadArrived[] = "check.read_arrived", kArrivedRead[] = "check.arrived";
inline void register_arrived_reader(graph::Registry& r) {
  using namespace graph;
  std::string why;
  NodeKind k;
  k.id = kReadArrived, k.stage = Stage::Frame, k.conversion = Conversion::Ingest;
  PortDecl in;
  in.name = "arrived";
  k.inputs = {in};
  Raster raster;
  raster.grid = Grid::frame();
  k.output = fixed({Domain::DisplayLinear, Structure::PerPixel, Coverage::None, raster});
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = view3d::kArrivedBytes, words.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({kArrivedRead, {words}, ""}, &why)) << why;
  Implementation i;
  i.kind = kReadArrived, i.id = "read", i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kArrivedRead, "", {{view3d::kArrivedForm}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.passes.push_back({"read back", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::input(0, 0, view3d::ArrivedPlaces), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCopy}}, {}, {}});
    return f;
  };
  static const auto bytes = [](const SizeContext& c) { return view3d::kArrivedBytes * view3d::arrived_places(c.width, c.height, 1); };  // the most
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{bytes(c)}}; };
  i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  i.exec.record = [](RecordContext& c) { c.list.copy(c.pass, 0, 0, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse].slot].bytes); };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  ASSERT_TRUE(r.prefer(kReadArrived, gpu::DeviceClass::VulkanCore, {"read"}, &why)) << why;
}

struct ArrivedWorld {
  gpu::Device& d;
  std::shared_ptr<const graph::RegistrySnapshot> registry;
  std::shared_ptr<const graph::Pipelines> pipelines;
  view3d::TestStore store;
  graph::LocalCapacityTable capacities;
  std::uint32_t width = 320, height = 180;

  explicit ArrivedWorld(gpu::Device& device) : d(device), store(device) {
    using namespace graph;
    Registry r;
    register_today_kinds(r);
    exprnodes::register_kind(r), exprnodes::register_tape(r);
    register_engine_forms(r), register_graph_tuning(r);
    view3d::register_surfaces_kind(r), view3d::register_surfaces(r);
    rays::register_rays(r);
    register_arrived(r);
    register_arrived_reader(r);
    std::string why;
    registry = r.freeze(&why);
    EXPECT_TRUE(registry) << why;
    pipelines = Pipelines::begin(*registry, d, nullptr, &why, 0);
    EXPECT_TRUE(pipelines) << why;
  }

  /// `bytes`: the places by rows. `times`, where given: each pass's name and nanoseconds.
  void operator()(const std::shared_ptr<const scene::FrameDescription>& desc, const regions::ResourceFn& resources, const Arrived& how, std::vector<std::uint8_t>& bytes,
                  std::vector<std::pair<std::string, std::uint64_t>>* times = nullptr) {
    using namespace graph;
    auto p = builtin_preset("preview", *registry);
    ASSERT_TRUE(p);
    // The engine leaves it out; which group it is doesn't matter here, where the ways are the node's own parameter.
    std::erase_if(p->class_preferences, [](const auto& line) { return line->node == kLightArrived; });
    auto line = std::make_unique<schema::ClassPreferenceT>();
    line->node = kLightArrived, line->device_class = schema_class(d.deviceClass()), line->implementations = {paths_group(32)};
    p->class_preferences.push_back(std::move(line));
    p->settings->output_width = width, p->settings->output_height = height, p->settings->shutter_steps = 1, p->settings->samples_3d = 4;
    std::string why;
    const auto preset = resolve_preset(*p, *registry, d.deviceClass(), d.facts(), &why);
    ASSERT_TRUE(preset) << why;
    const auto settings = std::make_shared<const schema::PresetSettingsT>(*p->settings);
    const Things things = Things::of(desc, [&](const ir::Hash& h) { return resources(h).size(); });
    GraphBuilder b(*registry);
    const NodeRef surfaces = b.add(view3d::kSurfaces, {Value::of(desc->view->hash), Value::of(desc->scene3->hash), Value::u32(0)}, {{}});
    b.picture(b.add(kReadArrived, {}, {{Input::of(add_arrived(b, *desc, things, {}, Input::of(surfaces), 0, how))}}));
    const auto built = b.build();
    ASSERT_TRUE(built.graph) << built.errors.at(0).message;
    const Canonical canon = canonical(*built.graph);
    const Lowered lowered = lower(canon.shape, *preset, *registry);
    ASSERT_TRUE(lowered.plan) << lowered.error;
    regions::Producers producers;
    const auto view = std::make_shared<const view3d::FrameData>(desc, *settings, resources, store);
    producers.view = view;
    producers.rays = std::make_shared<const rays::FrameData>(things.all(), view->residents(), [&](std::uint32_t draw) { return rays::FrameData::Mesh{view->mesh(draw), view->mesh(draw).place}; });
    const regions::FrameContext data(desc, *settings, resources, producers);
    InstanceContext ctx;
    ctx.graph = &*built.graph, ctx.canonical = &canon, ctx.plan = lowered.plan.get();
    ctx.registry = registry, ctx.preset = &*preset, ctx.capacities = &capacities;
    ctx.pipelines = pipelines, ctx.device = &d, ctx.frame = data.context();
    ctx.time_each_pass = times != nullptr;
    for (std::uint32_t attempt = 1;; ++attempt) {
      ASSERT_LT(attempt, 9u);
      LocalResolver resolver(d, d.derivedBudget());
      ctx.resolver = &resolver;
      Instantiated made = instantiate(ctx);
      ASSERT_TRUE(made.instance) << made.error;
      bytes.clear();
      if (times) times->clear();
      bool again = false;
      ASSERT_NO_FATAL_FAILURE(sky::test::run(d, *made.instance, ctx, capacities, bytes, again, times));
      if (!again) break;
    }
    const std::size_t all = view3d::kArrivedBytes * view3d::arrived_places(width, height, how.cell);
    ASSERT_GE(bytes.size(), all);
    bytes.resize(all);
  }
};

}  // namespace palladion::render::traced::test
