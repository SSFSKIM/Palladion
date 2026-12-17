// Private placement probe. The terminal has no shader, just a regional
// read of the picture and a 4 B/pixel write to a kept Readback root.
namespace shutter_sink {
using namespace palladion;
using namespace graph;
namespace rg = render::regions;

void add(Registry& r, gpu::DeviceClass cls) {
  std::string why;
  Component terminal;
  terminal.name = "rgba";
  terminal.kind = gpu::SlotKind::Bytes;
  terminal.memory = gpu::Memory::Readback;
  terminal.record_bytes = 4;
  ASSERT_TRUE(r.add_form({"fixture.rgba", {terminal}, "exact"}, &why)) << why;
  Implementation out;
  out.id = "fixture.rgba.readback";
  out.kind = output_kind_id(OutputKind::Rgba8);
  out.forms = {"fixture.rgba", "", {{rg::kPicture}}};
  out.classes = {cls};
  out.exec.regional = true;
  out.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment part;
    PassTemplate pass;
    pass.name = "regional readback size only";
    // Same provisional slope per byte as the Apple capture fixture in
    // regions/tests/composite_gpu_test.cpp, now 16 B read + 4 B written.
    pass.cost = Cost{6'500'000u, 0, {{std::string(kTexels), 200}}};
    pass.uses.push_back({SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute});
    pass.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
    part.passes.push_back(pass);
    return part;
  };
  ASSERT_TRUE(r.add_implementation(out, &why)) << why;
  ASSERT_TRUE(r.prefer(out.kind, cls, {out.id}, &why)) << why;
}

void probe(InstanceContext c, const scene::FrameDescription& desc, bool screen, bool scene) {
  const auto& reg = *c.registry;
  auto& d = *c.device;
  const auto built = build_today(desc, reg, {{OutputKind::Rgba8}, true, true});
  ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
  c.graph = &*built.graph;
  const auto canon = canonical(*c.graph);
  c.canonical = &canon;
  const auto plan = graph::lower(canon.shape, *c.preset, reg);
  ASSERT_TRUE(plan.plan) << plan.error;
  c.plan = plan.plan.get();
  LocalResolver resolver(d, d.derivedBudget());
  resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  c.resolver = &resolver;
  const auto made = instantiate(c);
  ASSERT_TRUE(made.instance) << made.error;
  ASSERT_EQ(made.instance->units.size(), 1u);
  const auto& unit = made.instance->units.front();
  const auto& q = unit.reservation;
  std::cout << gpu::className(d.deviceClass()) << " terminal ink=" << screen << " view=" << scene
            << " groups=" << unit.recycling.groups << " scratch=" << q.scratch << " textures=" << q.textures
            << " readback=" << q.readback << " charge=" << d.frameCharge(q) << '\n';
  ASSERT_EQ(unit.recycling.groups, unsigned(screen) + unsigned(scene)) << unit.recycling.declined;
  shutter_order::Counts seen;
  ASSERT_TRUE(shutter_order::verify(*made.instance, *c.plan, screen, scene, seen));
  EXPECT_EQ(seen.screen, screen ? 1u : 8u);
  EXPECT_EQ(seen.scene, scene ? 5u : 40u);
}
}  // namespace shutter_sink
