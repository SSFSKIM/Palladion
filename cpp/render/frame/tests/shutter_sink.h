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
    pass.cost.emplace();
    pass.cost->fixed_ps = 6'500'000;
    pass.cost->counts.emplace_back(std::string(kTexels), 200);
    pass.uses.push_back({SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute});
    pass.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
    part.passes.push_back(pass);
    return part;
  };
  ASSERT_TRUE(r.add_implementation(out, &why)) << why;
  ASSERT_TRUE(r.prefer(out.kind, cls, {out.id}, &why)) << why;
}

void placement(InstanceContext c, const scene::FrameDescription& desc, bool screen, bool scene, bool split) {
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
  const auto stages = std::ranges::count_if(unit.runs, [](const RunSite& r) { return r.works.size() > 1; });
  ASSERT_EQ(stages, split ? 0 : 1);
  if (!split && (screen || scene))
    EXPECT_NE(unit.recycling.declined.find("run of 2 stages"), std::string::npos) << unit.recycling.declined;
  const bool use_screen = split && screen, use_scene = split && scene;
  ASSERT_EQ(unit.recycling.groups, unsigned(use_screen) + unsigned(use_scene)) << unit.recycling.declined;
  shutter_order::Counts seen;
  ASSERT_TRUE(shutter_order::verify(*made.instance, *c.plan, use_screen, use_scene, seen));
  EXPECT_EQ(seen.screen, use_screen ? 1u : 8u);
  EXPECT_EQ(seen.scene, use_scene ? 5u : 40u);
  // Explicit RGBA and CacheWrite are two roots of the same product.
  unsigned ready = 0, copied = 0, writes = 0, roots = 0;
  for (unsigned i = 0; i < unit.slots.size(); ++i) {
    const auto& slot = unit.slots[i];
    if (slot.role != SlotSite::Role::Product || c.plan->products.at(slot.index).form != "fixture.rgba") continue;
    ++roots;
    const auto& decl = unit.graph.slots.at(i);
    ASSERT_TRUE(c.plan->products.at(slot.index).root && decl.kept && !decl.carried);
    ASSERT_EQ(decl.memory, gpu::Memory::Readback);
    ASSERT_EQ(decl.bytes, 3840ull * 2160 * 4);
  }
  ASSERT_EQ(roots, 1u);
  for (const auto& pass : unit.passes) {
    if (pass.kind != PassSite::Kind::Work) continue;
    const auto& work = made.instance->works.at(pass.work);
    const auto& region = pass.region;
    if (work.node == c.plan->picture && pass.tmpl == 7) {
      ASSERT_EQ(ready, region.y);
      ready += region.height;
    }
    if (work.implementation != "fixture.rgba.readback") continue;
    ASSERT_EQ(region.x, 0u);
    ASSERT_EQ(region.width, 3840u);
    ASSERT_EQ(copied, region.y);
    copied += region.height;
    ASSERT_LE(copied, ready);
    ++writes;
  }
  ASSERT_EQ(copied, 2160u);
  std::cout << gpu::className(d.deviceClass()) << " terminal ink=" << screen << " view=" << scene
            << " split=" << split << " folds=" << seen.folds << " writes=" << writes
            << " groups=" << unit.recycling.groups << " scratch=" << q.scratch << " textures=" << q.textures
            << " readback=" << q.readback << " charge=" << d.frameCharge(q) << '\n';
  if (screen && scene) ASSERT_NO_FATAL_FAILURE(shutter_order::replay(*made.instance, c, use_screen, use_scene));
}

void probe(InstanceContext c, const scene::FrameDescription& desc, bool screen, bool scene) {
  ASSERT_GT(c.preset->tuning("band_bytes").value(), 0u);
  ASSERT_NO_FATAL_FAILURE(placement(c, desc, screen, scene, false));
  // Disable the cross-stage bytes rule alone. A regional stage remains
  // subject to the device's per-dispatch time limit even on its own.
  auto p = builtin_preset("preview", *c.registry);
  ASSERT_TRUE(p);
  *p->settings = *c.preset->table.settings;
  auto band = std::make_unique<schema::TuningEntryT>();
  band->name = "band_bytes";
  band->value = 0;
  p->tuning->entries.push_back(std::move(band));
  std::string why;
  const auto own = resolve_preset(*p, *c.registry, c.device->deviceClass(), c.device->facts(), &why);
  ASSERT_TRUE(own) << why;
  ASSERT_EQ(own->tuning("band_bytes").value(), 0u);
  ASSERT_EQ(own->tuning("dispatch_ns"), c.preset->tuning("dispatch_ns"));
  ASSERT_EQ(own->key, c.preset->key);
  c.preset = &*own;
  ASSERT_NO_FATAL_FAILURE(placement(c, desc, screen, scene, true));
}
}  // namespace shutter_sink
