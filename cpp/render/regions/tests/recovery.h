// The same pass is called once per chunk with any optional-input mask.
// In particular, absent inputs do not make a zero-dispatch row.
namespace cal = graph::check;
struct Case {
  U width, height, chunks, mask;
  bool ids, growing;
  std::string transform;
  bool dense = false;
};

void point(Runner& runner, gpu::trace::TraceDevice& trace, const Case& c,
           cal::SweepPoint& result, const cal::KeepAwake* awake) {
  const auto& r = *runner.registry;
  auto& dev = runner.device;
  auto p = builtin_preset("preview", r);
  ASSERT_TRUE(p);
  auto& s = *p->settings;
  s.output_width = c.width;
  s.output_height = c.height;
  s.shutter_steps = 1;
  s.samples_3d = 4;
  s.view_transform = c.transform;
  const auto tune = [&](const char* key, A n) {
    auto entry = std::make_unique<schema::TuningEntryT>();
    entry->name = key;
    entry->value = n;
    p->tuning->entries.push_back(std::move(entry));
  };
  const bool apple = dev.deviceClass() == gpu::DeviceClass::AppleTile;
  // Ask the instance itself for exactly K rows-of-work chunks under
  // the current one-step provisional prices. No cuts inside a bracket
  // except the ones production would actually dispatch at this bound.
  ASSERT_EQ(c.height % c.chunks, 0u);
  const U rows = c.height / c.chunks;
  const A ps = (apple ? 6'500'000 : 8'000'000) + A(c.width) * rows * (apple ? 2250 : 1750);
  tune("dispatch_ns", (ps + 999) / 1000);
  tune("band_bytes", 0);
  tune("timed", 1);
  std::string why;
  const auto preset = resolve_preset(*p, r, dev.deviceClass(), dev.facts(), &why);
  ASSERT_TRUE(preset) << why;
  auto both = scene_for(1, false, false, 42);
  scene::DescriptionBuilder b;
  auto v = *both->view;
  v.frame_size = {float(c.width), float(c.height)};
  v.background = {.13f,.42f,.89f};
  b.view(v);
  if (c.mask & 1) b.draw3(both->scene3->draws.front());
  if (c.mask & 2) b.overlay_step({*both->overlay.front()->draws.front()});
  else b.overlay_step({});
  auto d = b.finish();
  Inputs inputs(*d, s, false, false);
  inputs.dense = c.dense;
  const auto built = build_today(*d, r, {{}, false, c.ids});
  ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
  auto canon = canonical(*built.graph);
  auto plan = graph::lower(canon.shape, *preset, r);
  ASSERT_TRUE(plan.plan) << plan.error;
  LocalResolver resolver(dev, dev.derivedBudget());
  resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  InstanceContext ctx;
  ctx.graph = &*built.graph;
  ctx.canonical = &canon;
  ctx.plan = plan.plan.get();
  ctx.registry = runner.registry;
  ctx.preset = &*preset;
  ctx.resolver = &resolver;
  ctx.pipelines = runner.pipelines;
  ctx.device = &dev;
  ctx.frame = static_cast<const CompositeFrame*>(&inputs);
  ctx.bracket_only = [](const Work& w) { return w.implementation == "motion.composite"; };
  ctx.count_dispatches = true;
  ctx.empty_bracket = true;
  ctx.handover_bracket = awake != nullptr;
  auto made = instantiate(ctx);
  ASSERT_TRUE(made.instance) << made.error;
  auto& inst = *made.instance;
  ASSERT_EQ(inst.units.size(), 1u);
  const auto& unit = inst.units.front();
  ASSERT_EQ(unit.graph.segments.size(), 1u);
  // Time cuts may turn a single regional work into a run of one.
  for (const auto& run : unit.runs) ASSERT_EQ(run.works.size(), 1u);
  std::vector<U> counts(unit.passes.size());
  ctx.recorded_dispatches = [&](U ui, U i, A n) { ASSERT_EQ(ui, 0u); counts.at(i) = U(n); };
  auto a = dev.admit(dev.frameBudget(), unit.reservation);
  ASSERT_TRUE(a.frame) << a.what;
  ASSERT_TRUE(prepare(inst, 0, *a.frame, ctx, &why)) << why;
  auto rec = dev.record(a.frame, unit.graph, unit.bindings, unit.labels);
  ASSERT_TRUE(record(inst, 0, *rec, dev, ctx, &why)) << why;
  const gpu::SegmentRef seg{rec, 0};
  const auto before = trace.submitted().size();
  const auto serial = awake ? awake->execute({&seg,1}, why) : dev.submit({&seg,1});
  ASSERT_NE(serial, 0u) << (awake ? why : rec->refusal());
  if (!awake) trace.completeAll();
  ASSERT_EQ(dev.wait(serial).outcome, gpu::Outcome::Completed);
  auto times = cal::run_times(dev, inst, 0, *rec, "one-step", cal::RunGranularity::Node, &counts);
  a.frame->release();
  ASSERT_TRUE(times.error.empty()) << times.error;
  // The trace must see the actual Apple filler and a separate H pair.
  // H is never a sweep point or the empty pair B. Vulkan has no filler.
  ASSERT_EQ(trace.submitted().size() - before, apple ? 2u : 1u);
  ASSERT_EQ(unit.empty_bracket, apple ? 2 : 0);
  ASSERT_EQ(times.handover_ns.has_value(), apple);
  ASSERT_EQ(times.unanswered, 0u);
  ASSERT_EQ(times.commits.size(), 1u);
  ASSERT_LE(times.commits.front(), cal::kCalibrationMaxCommits);
  ASSERT_EQ(times.runs.size(), 2u);
  ASSERT_TRUE(times.runs[0].empty);
  const auto& run = times.runs[1];
  ASSERT_EQ(run.implementation, "motion.composite");
  ASSERT_EQ(run.units, c.height);
  ASSERT_EQ(run.chunks, c.chunks);
  ASSERT_EQ(run.declared_dispatches, 1u);
  ASSERT_EQ(run.chunk_dispatches, std::vector<U>(c.chunks, 1));
  ASSERT_EQ(run.chunk_units, std::vector<A>(c.chunks, rows));
  ASSERT_EQ(run.columns.size(), 3u);
  EXPECT_EQ(run.columns[2].first, kTexels);
  EXPECT_EQ(run.columns[2].second, A(c.width) * c.height);
  EXPECT_EQ(run.chunk_columns, std::vector<std::vector<A>>(c.chunks, {1, rows, A(c.width) * rows}));
  // A new synthetic point. Deliberately discard all TraceDevice times.
  // Only plan_recovery supplies samples; this is never a device artifact.
  result.shape = std::string(c.growing ? "grow." : "split.") + std::to_string(c.width) + "x" +
      std::to_string(c.growing ? rows : c.height) + "." + std::to_string(c.mask) +
      "." + std::to_string(c.ids) + "." + c.transform + (c.dense ? ".dense" : ".ordinary");
  result.growing = c.growing;
  result.extent = c.height;
  result.chunk_units = c.growing ? rows : 0;
  result.chunks = run.chunks;
  result.columns = run.columns;
  result.chunk_columns = run.chunk_columns;
  result.per_dispatch_columns = run.per_dispatch;
  result.chunk_dispatches = run.chunk_dispatches;
  result.declared_dispatches = run.declared_dispatches;
  result.device = "synthetic recovery only";
  result.device_class = dev.deviceClass();
  result.eligible = true;
}

std::vector<Case> sweep() {
  std::vector<Case> cases;
  for (U k : {1u,2u,4u,8u})
    cases.push_back({32,8*k,k,0,false,true,"AgX"});
  for (auto transform : {"test:reinhard-w4", "AgX", "ACES 2.1"})
    for (U mask : {0u,1u,2u,3u})
      for (bool ids : {false,true})
        for (U k : {1u,2u})
          cases.push_back({320,180,k,mask,ids,false,transform});
  for (U k : {1u,2u}) {
    cases.push_back({1920,1080,k,3,true,false,"AgX"});
    cases.push_back({3840,2160,k,3,true,false,"ACES 2.1"});
  }
  // A separate worst-path control for the expensive input-dependent
  // work: not just two rows of edge samples and a few moving pixels.
  for (auto transform : {"AgX", "ACES 2.1"}) {
    for (U k : {1u,2u}) {
      cases.push_back({320,180,k,3,true,false,transform,true});
      cases.push_back({1920,1080,k,3,true,false,transform,true});
      cases.push_back({3840,2160,k,3,true,false,transform,true});
    }
  }
  return cases;
}

TEST(CompositeRecovery, OneStepOfEachClass) {
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    auto& dev = trace->device();
    Registry r;
    register_today_kinds(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    register_composite(r);
    fixture(r, View, "engine.view3d", {kY10, kIds, {}}, "csView");
    fixture(r, Overlay, "engine.overlay2d", {kOverlay, kIds, {}}, "csOverlay");
    Runner runner{dev, r.freeze(), {}};
    std::string why;
    runner.pipelines = Pipelines::warm(*runner.registry, dev, nullptr, &why);
    ASSERT_TRUE(runner.pipelines) << why;
    std::optional<cal::KeepAwake> awake;
    if (cls == gpu::DeviceClass::AppleTile) awake.emplace(dev, [&] {
      EXPECT_EQ(trace->pending().size(), 2u);
      trace->completeAll();
    });
    std::vector<cal::SweepPoint> points;
    U dispatches = 0;
    for (U pass : {0u,1u}) {
      for (const auto& c : sweep()) {
        SCOPED_TRACE(::testing::Message() << c.width << 'x' << c.height << " K=" << c.chunks << " mask=" << c.mask);
        auto& p = points.emplace_back();
        ASSERT_NO_FATAL_FAILURE(point(runner, *trace, c, p, awake ? &*awake : nullptr));
        p.pass = pass;
        dispatches += p.chunks;
        ASSERT_TRUE(dev.reclaim());
      }
    }
    ASSERT_EQ(dev.errorCount(), 0u);
    ASSERT_EQ(trace->lifetimeViolations(), 0u);
    cal::CalibrationSpec spec;
    spec.terms = {"fixed", std::string(kTexels)};
    spec.device_class = cls;
    spec.run_id = "synthetic";
    for (U pixel : {250u, 2250u}) {
      cal::SyntheticSitting sim;
      sim.truth_ps = {{"fixed",4e6},{std::string(kTexels),double(pixel)}};
      auto exact = cal::plan_recovery(points, spec, sim, 1.100001);
      ASSERT_TRUE(exact.ok) << ::testing::PrintToString(exact.lines);
      ASSERT_EQ(exact.fit.provenance, Cost::Provenance::Calibrated) << exact.fit.refusal;
      ASSERT_EQ(exact.terms.size(), 2u);
      for (auto& t : exact.terms) ASSERT_EQ(t.final_fs, A(t.truth_ps) * 1100);
      double worst = 0, best = 2;
      sim.pass_scale = {.98,1.02};
      sim.point_noise = .01;
      for (U i = 1; i <= 16; ++i) {
        sim.seed = i;
        sim.empty_offset_ns = i % 2 ? 1 : -1;
        const auto noisy = cal::plan_recovery(points, spec, sim, 1.25);
        ASSERT_TRUE(noisy.ok) << i << ::testing::PrintToString(noisy.lines);
        ASSERT_EQ(noisy.fit.provenance, Cost::Provenance::Calibrated);
        for (auto& t : noisy.terms) {
          worst = std::max(worst, t.ratio);
          best = std::min(best, t.ratio);
        }
      }
      std::cout << gpu::className(cls) << " synthetic " << pixel << " ps/pixel, " << points.size()
                << " runs, " << dispatches << " dispatches, noisy ratios " << best << ".." << worst << '\n';
    }
  }
}
