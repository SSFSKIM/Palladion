// Private 4K placement controls. Size-only Readback roots, no shaders.
namespace shutter_sink {
using namespace palladion;
using namespace graph;
namespace rg = render::regions;

void add(Registry& r, gpu::DeviceClass cls, bool video) {
  std::string why;
  const char* form = video ? "fixture.video" : "fixture.rgba";
  Component terminal;
  terminal.name = "packed";
  terminal.kind = gpu::SlotKind::Bytes;
  terminal.memory = gpu::Memory::Readback;
  terminal.record_bytes = 4;
  ASSERT_TRUE(r.add_form({form, {terminal}, "exact"}, &why)) << why;
  Implementation out;
  out.id = form;
  out.kind = output_kind_id(video ? OutputKind::Nv12 : OutputKind::Rgba8);
  out.forms = {form, "", {{rg::kPicture}}};
  out.classes = {cls};
  if (video) out.exec.outputs = [](const SizeContext& c) {
    return std::vector<std::vector<uint64_t>>{{uint64_t(c.width) * c.height * 3 / 2}};
  };
  // The terminal owns its cuts. A video unit is one pair of luma
  // rows and its chroma row, never half a 2x2 block.
  out.exec.sizes = [video](const SizeContext& c) {
    Sizes s;
    const unsigned stride = video ? 2 : 1;
    if (video && (!c.width || !c.height || c.width % 4 || c.height % 2))
      s.error = "packed NV12 writer needs whole 4x2 blocks";
    s.counts = {{"stripes", c.height / stride, 1},
                {"pixels", uint64_t(c.width) * c.height, uint64_t(c.width) * stride}};
    return s;
  };
  out.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment part;
    PassTemplate pass;
    pass.name = "readback size only";
    // Stress the time cut with the provisional Apple capture slope
    // from view3d/tests/pixels.cpp. Not a calibrated output estimate.
    pass.cost.emplace();
    pass.cost->fixed_ps = 6'500'000;
    pass.cut = CutAxis{"stripes", 1, std::nullopt};
    pass.cost->counts.emplace_back("pixels", 1000);
    pass.uses.push_back({SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute});
    pass.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
    part.passes.push_back(pass);
    return part;
  };
  ASSERT_TRUE(r.add_implementation(out, &why)) << why;
  ASSERT_TRUE(r.prefer(out.kind, cls, {out.id}, &why)) << why;
}

void covered(const Instance& in, const Plan& plan, bool video, bool cache, bool bounded) {
  const auto& u = in.units.at(0);
  std::array<uint64_t, 2> rows{};
  std::array<unsigned, 2> chunks{};
  unsigned ready = 0;
  for (unsigned i = 0; i < u.passes.size(); ++i) {
    const auto& pass = u.passes[i];
    if (pass.kind != PassSite::Kind::Work) continue;
    const auto& work = in.works.at(pass.work);
    const auto& region = pass.region;
    if (work.node == plan.picture && pass.tmpl == 7) {
      ASSERT_EQ(ready, region.y);
      ready += region.height;
    }
    const bool pair = work.implementation == "fixture.video";
    if (!pair && work.implementation != "fixture.rgba") continue;
    const auto& g = u.graph;
    const auto& sink = g.passes.at(i);
    ASSERT_EQ(sink.useCount, 2u);
    const auto& src = g.uses.at(sink.firstUse);
    ASSERT_EQ(src.access, gpu::Access::Read);
    const auto& picture = u.slots.at(src.slot);
    ASSERT_EQ(picture.role, SlotSite::Role::Product);
    ASSERT_EQ(picture.index, *plan.nodes.at(plan.picture).main);
    const auto& dst = g.uses.at(sink.firstUse + 1);
    const auto& slot = u.slots.at(dst.slot);
    ASSERT_EQ(slot.role, SlotSite::Role::Product);
    ASSERT_EQ(slot.index, *plan.nodes.at(work.node).main);
    const auto& decl = g.slots.at(dst.slot);
    ASSERT_TRUE(plan.products.at(slot.index).root && decl.kept && !decl.carried);
    ASSERT_EQ(decl.memory, gpu::Memory::Readback);
    ASSERT_EQ(decl.bytes, 3840ull * 2160 * (pair ? 3 : 8) / 2);
    const unsigned stride = pair ? 2 : 1;
    const uint64_t lo = work.exec->regional ? region.y : pass.chunk.begin * stride;
    const uint64_t hi = work.exec->regional ? region.y + region.height : pass.chunk.end * stride;
    ASSERT_EQ(region.x, 0u);
    ASSERT_EQ(region.width, 3840u);
    ASSERT_EQ(lo, rows[pair]);
    ASSERT_LT(lo, hi);
    ASSERT_LE(hi, ready);
    ASSERT_EQ(hi % stride, 0u) << "2x2 chroma straddles exclusive boundary " << hi;
    ASSERT_EQ(ready, 2160u);
    ASSERT_EQ(dst.access, lo ? gpu::Access::ReadWrite : gpu::Access::Write);
    ASSERT_TRUE(pass.estimated);
    if (bounded) ASSERT_LE(pass.estimate_ps, 8'000'000'000ull);
    rows[pair] = hi;
    ++chunks[pair];
  }
  ASSERT_EQ(rows[0], !video || cache ? 2160u : 0u);
  ASSERT_EQ(rows[1], video ? 2160u : 0u);
  ASSERT_EQ(chunks[0], (!video || cache) ? (bounded ? 2u : 1u) : 0u);
  ASSERT_EQ(chunks[1], video ? (bounded ? 2u : 1u) : 0u);
}

void placement(InstanceContext c, const scene::FrameDescription& desc, bool screen, bool scene,
               bool video, bool cache, bool ids) {
  const auto& reg = *c.registry;
  auto& d = *c.device;
  const auto built = build_today(desc, reg, {{video ? OutputKind::Nv12 : OutputKind::Rgba8}, cache, ids});
  ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
  c.graph = &*built.graph;
  const auto canon = canonical(*c.graph);
  c.canonical = &canon;
  const auto plan = graph::lower(canon.shape, *c.preset, reg);
  ASSERT_TRUE(plan.plan) << plan.error;
  c.plan = plan.plan.get();
  const auto& roots = c.plan->roots;
  ASSERT_EQ(roots.size(), 1u + unsigned(cache) + unsigned(ids));
  const auto output = std::ranges::find(roots, RootKind::Output, &Root::kind);
  ASSERT_NE(output, roots.end());
  ASSERT_EQ(c.plan->nodes.at(output->node).shape.kind, output_kind_id(video ? OutputKind::Nv12 : OutputKind::Rgba8));
  const auto write = std::ranges::find(roots, RootKind::CacheWrite, &Root::kind);
  if (cache) {
    ASSERT_NE(write, roots.end());
    ASSERT_EQ(c.plan->nodes.at(write->node).shape.kind, output_kind_id(OutputKind::Rgba8));
    ASSERT_EQ(output->node == write->node, !video);
  }
  ASSERT_EQ(std::ranges::count(roots, Root{RootKind::Ids, c.plan->picture}), int(ids));
  ASSERT_EQ(c.plan->nodes.at(c.plan->picture).ids.has_value(), ids);
  LocalResolver resolver(d, d.derivedBudget());
  resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  c.resolver = &resolver;
  const auto made = instantiate(c);
  ASSERT_TRUE(made.instance) << made.error;
  ASSERT_EQ(made.instance->units.size(), 1u);
  const auto& unit = made.instance->units.front();
  const bool bounded = d.deviceClass() == gpu::DeviceClass::AppleTile;
  ASSERT_NO_FATAL_FAILURE(covered(*made.instance, *c.plan, video, cache, bounded));
  ASSERT_EQ(unit.recycling.groups, unsigned(screen) + unsigned(scene)) << unit.recycling.declined;
  shutter_order::Counts seen;
  ASSERT_TRUE(shutter_order::verify(*made.instance, *c.plan, screen, scene, seen));
  EXPECT_EQ(seen.screen, screen ? 1u : 8u);
  EXPECT_EQ(seen.scene, scene ? 5u : 40u);
  if (screen && scene) {
    const auto check = [&](const Instance& again) { covered(again, *c.plan, video, cache, bounded); };
    ASSERT_NO_FATAL_FAILURE(shutter_order::replay(*made.instance, c, screen, scene, check));
  }
  const auto& q = unit.reservation;
  std::cout << gpu::className(d.deviceClass()) << " terminal ink=" << screen << " view=" << scene
            << " video=" << video << " cache=" << cache << " ids=" << ids << " folds=" << seen.folds
            << " groups=" << unit.recycling.groups << " scratch=" << q.scratch << " textures=" << q.textures
            << " readback=" << q.readback << " charge=" << d.frameCharge(q) << '\n';
}

void probe(InstanceContext c, const scene::FrameDescription& desc, bool screen, bool scene) {
  ASSERT_GT(c.preset->tuning("band_bytes").value(), 0u);
  ASSERT_NO_FATAL_FAILURE(placement(c, desc, screen, scene, true, false, false));
  ASSERT_NO_FATAL_FAILURE(placement(c, desc, screen, scene, true, true, true));
  ASSERT_NO_FATAL_FAILURE(placement(c, desc, screen, scene, false, true, true));
}
}  // namespace shutter_sink
