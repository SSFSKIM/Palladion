// Included inside pixels.cpp, to exercise the same graph, readbacks,
// counters and overflow path as the native view controls.
namespace card_cost {
using Clock = std::chrono::steady_clock;
using Description = std::shared_ptr<const scene::FrameDescription>;

// Only the untimed census changes data. Every path is the solid square
// [-1,1]^2. Map the entire 4K viewport inside it with an axis-aligned
// dyadic footprint. Thus every call to cardColour after buildMask emits
// one real node, including fragments ordinary coverage would discard.
// Vertex locations, depth tests, sample masks and gating are unchanged.
void fill_ink(const CpuContext& c) {
  const auto& v = regions::FrameContext::from(c.frame).producers.view->view3d;
  auto draws = c.stream[1];
  if (draws.size() != v.record_count * sizeof(DrawRecord))
    throw std::runtime_error("card census: unexpected draw layout");
  DrawRecord map{};
  map.mvp[0] = map.model[4] = 1.f / 8192;
  map.normal[8] = 1;
  for (const auto& g : v.glyphs)
    std::memcpy(draws.data() + sizeof map * g.loc[3], &map, sizeof map);
}

A elapsed(Clock::time_point start) {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

// One implementation and one set of pipelines for both arms. Only the
// control's quads replace the prepared ones, after the timed upload.
void open(gpu::Device& d, CardMeter& meter, bool census) {
  meter.census = census;
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  Registry source = r;
  register_view3d(source, ViewStorage::Recyclable);
  std::string why;
  for (const auto& item : source.implementations()) {
    if (item->kind != "engine.view3d" || item->id != item->group_id()) continue;
    auto copy = *item;
    copy.exec.cpu = [upload = item->exec.cpu, &meter](const CpuContext& c) {
      const U k = c.nodes.front()->params[2].u;
      const auto* charge = regions::CounterScope::current();
      if (!charge) throw std::runtime_error("unbilled card upload");
      const A before = charge->view_stream_bytes;
      const auto start = meter.timed ? Clock::now() : Clock::time_point{};
      upload(c);
      if (meter.timed) meter.upload_ns.at(k) += elapsed(start);
      ++meter.uploads.at(k);
      meter.bytes.at(k) += charge->view_stream_bytes - before;
      if (meter.quads && !meter.quads->empty()) write_quads(c, *meter.quads);
      if (meter.census) fill_ink(c);
    };
    ASSERT_TRUE(r.add_implementation(copy, &why)) << why;
    ASSERT_TRUE(r.prefer(copy.kind, copy.classes.front(), {copy.id}, &why)) << why;
  }
  meter.base = r.freeze();
  meter.warmed = Pipelines::warm(*meter.base, d, nullptr, &why);
  ASSERT_TRUE(meter.warmed) << why;
}

// Keep the actual four movers, fixed opening camera and native opaque
// and transparent meshes. Keep W-3d's own labels, remove all cards, or
// replace the labels by a regular field of 2,304 moving cards facing the
// camera, with 16 marks each: 11/32 of a pixel wide, or eight pixels.
enum class Cards { None, Labels, Small, Wide };
constexpr const char* names[] = {"none", "labels", "small", "wide"};
Description shot(const perf::w3d::Workload& workload, U frame, Cards cards, bool trace) {
  ir::Diagnostics diagnostics;
  auto original = scene::describe_snapshot(snapshot(workload, Shot::Movers, frame), diagnostics);
  if (!original) throw std::runtime_error("missing card cost workload");
  scene::DescriptionBuilder b;
  b.view(*original->view);
  b.environment(original->scene3->environment);
  for (const auto& light : original->scene3->lights) b.light(light);
  for (const auto& draw : original->scene3->draws) b.draw3(draw);
  if (cards == Cards::Labels)
    for (const auto& c : original->scene3->cards) b.card(c.plane, c.domain, c.content->draws, c.entity);
  if (cards == Cards::Small || cards == Cards::Wide) {
    const U w = trace ? 256 : 3840, h = trace ? 144 : 2160;
    const auto& camera = original->view->steps.front();
    const auto& m = camera.view_from_world;
    // look_at is rigid with its eye at the rebased origin. One unit
    // in the plane at camera Z=-1 projects to one output pixel.
    const float unit = 2 * std::tan(camera.vertical_fov * .5f) / h;
    auto mark = plane_trial::squares(w, h)->scene3->cards.front().content->draws.front();
    if (cards == Cards::Wide)
      for (int j = 0; j < 4; ++j) mark.transform[j] *= 8 * 32 / 11.f;
    U id = 100;
    for (U y = 0; y + 60 <= h; y += 60) for (U x = 0; x + 60 <= w; x += 60) {
      std::vector<scene::Mat4> planes;
      for (U k = 0; k < steps; ++k) {
        const float phase = (int(k) - 3) / 32.f + (frame == 317 ? 0.f : .125f);
        const float dx = (float(x) - .5f * w + 7.5f + phase) * unit;
        const float dy = (.5f * h - float(y) - 7.5f) * unit;
        scene::Mat4 plane{};
        for (U j = 0; j < 3; ++j) {
          plane[j] = m[4*j] * unit;
          plane[4+j] = m[4*j+1] * unit;
          plane[8+j] = m[4*j+2];
          plane[12+j] = m[4*j]*dx + m[4*j+1]*dy - m[4*j+2];
        }
        plane[15] = 1;
        planes.push_back(plane);
      }
      std::vector<scene::Draw2> ink;
      for (U j = 0; j < 16; ++j) {
        mark.transform[4] = 15.f * (j % 4);
        mark.transform[5] = -15.f * (j / 4);
        mark.entity = id++;
        ink.push_back(mark);
      }
      b.card(std::move(planes), schema::RadiometricDomain::DisplayReferred, std::move(ink), id++);
    }
  }
  b.overlay_step({});
  return b.finish();
}

using Nodes = std::array<A, steps>;

void frame_pair(gpu::Device& d, gpu::trace::TraceDevice* trace, CardMeter& meter,
                const Description& desc, const ResourceFn& resources, TestStore& cache, ShapeCache& shapes,
                LocalCapacityTable (&history)[2], U frame, U lap, Nodes (&nodes)[2], Cards scene,
                const std::vector<CardGlyph>& tier1) {
  const std::string cards = names[int(scene)];
  const U first = ((frame == 321) + lap) % 2;
  Result results[2];
  for (U arm : {first, 1u - first}) {
    auto& r = results[arm];
    Cycle cycle{.enabled = true, .history = &history[arm], .position = frame - 317,
                .compare_policy = true, .candidate = true, .capture_large = true,
                .cards = &meter};
    meter.quads = arm ? nullptr : &tier1;
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, r, Fold::Whole,
                                      Arithmetic::Pinned, false, false, cycle));
    ASSERT_EQ(r.fitted, (1u << steps) - 1);
    ASSERT_EQ(r.width, trace ? 256u : 3840u);
    ASSERT_EQ(r.height, trace ? 144u : 2160u);
    if (meter.timed) ASSERT_TRUE(r.gpu.complete(r.attempts));
    A total_bytes = 0, upload_ns = 0;
    for (U k = 0; k < steps; ++k) {
      ASSERT_GT(meter.uploads[k], 0u);
      nodes[arm][k] = r.accepted[k][0];
      total_bytes += meter.bytes[k];
      upload_ns += meter.upload_ns[k];
      if (!trace && !meter.census) {
        std::cout << "cardStep frame=" << frame << " cards=" << cards << " lap=" << lap
                  << " covered=" << arm << " step=" << k << " uploads=" << meter.uploads[k]
                  << " upload_B=" << meter.bytes[k] << " nodes=" << nodes[arm][k]
                  << " edges=" << r.accepted[k][1] << " tail32=" << r.accepted[k][2]
                  << " tail128=" << r.accepted[k][3] << " tail512=" << r.accepted[k][4]
                  << " tail4096=" << r.accepted[k][5];
        if (meter.timed) std::cout << " upload_ns=" << meter.upload_ns[k];
        std::cout << '\n';
      }
    }
    ASSERT_EQ(total_bytes, r.work.view_stream_bytes);
    if (!trace && !meter.census) {
      std::cout << "cardFrame frame=" << frame << " cards=" << cards << " lap=" << lap
                << " covered=" << arm << " first=" << first << " retries=" << r.attempts - 1
                << " views=" << r.views << " readmits=" << r.readmissions << " peak_B=" << r.charge
                << " upload_B=" << total_bytes;
      if (meter.timed)
        std::cout << " gpu_ns=" << r.gpu.first + r.gpu.retry << " replay_ns=" << r.gpu.retry
                  << " upload_ns=" << upload_ns;
      std::cout << '\n';
    }
  }
  if (scene != Cards::Small) {
    ASSERT_EQ(nodes[0], nodes[1]);
    if (!trace) ASSERT_NO_FATAL_FAILURE(exact(results[0], results[1]));
  } else if (!trace && !meter.census) {
    ASSERT_NE(results[0].rgba8, results[1].rgba8);
    ASSERT_NE(results[0].entity, results[1].entity);
  }
  if (meter.timed) {
    const auto ns = [](const Result& r) { return std::int64_t(r.gpu.first + r.gpu.retry); };
    std::cout << "cardPair frame=" << frame << " cards=" << cards << " lap=" << lap
              << " delta_gpu_ns=" << ns(results[1]) - ns(results[0]) << '\n';
  }
}

// What preparation pays: the whole of Tier 1's, then the added pass
// alone on its result. Every pose uploads the same number of bytes.
void prepare_cost(const Description& desc, const schema::PresetSettingsT& settings, const ResourceFn& resources,
                  Cards scene, U frame, bool timed, std::vector<CardGlyph>& tier1) {
  for (U lap = 0; lap < (timed ? 7u : 1u); ++lap) {
    auto start = Clock::now();
    auto p = detail::prepare_tier1(*desc, settings, resources);
    const A prepare_ns = elapsed(start);
    tier1 = p.glyphs;
    start = Clock::now();
    detail::cover_cards(p, *desc);
    const A cover_ns = elapsed(start);
    U changed = 0;
    for (size_t i = 0; i < tier1.size(); ++i) changed += std::memcmp(&tier1[i], &p.glyphs[i], sizeof(CardGlyph)) != 0;
    if (scene == Cards::Small) ASSERT_EQ(changed, tier1.size());
    if (scene == Cards::Wide || scene == Cards::Labels) ASSERT_EQ(changed, 0u);  // identical GPU work
    std::cout << "cardPrepare frame=" << frame << " cards=" << names[int(scene)] << " lap=" << lap
              << " glyphs=" << tier1.size() << " changed=" << changed;
    if (timed) std::cout << " prepare_ns=" << prepare_ns << " cover_ns=" << cover_ns;
    std::cout << '\n';
  }
}

// The native counts are fragment-pixel evaluations, not unique screen
// positions. A pixel on the quad diagonal can cost two evaluations.
// The no-card run has the same mesh draws, depth and opacity. Translucent
// cards never change the opaque test that gates a mesh link.
void probe(gpu::Device& d, gpu::trace::TraceDevice* trace, bool timed) {
  CardMeter meter, census;
  meter.timed = timed;
  ASSERT_NO_FATAL_FAILURE(open(d, meter, false));
  if (!timed) ASSERT_NO_FATAL_FAILURE(open(d, census, true));
  const perf::w3d::Workload workload({.frames = 417});
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  schema::PresetSettingsT settings;
  settings.output_width = trace ? 256 : 3840;
  settings.output_height = trace ? 144 : 2160;
  settings.shutter_steps = steps;
  TestStore cache(d);
  ShapeCache shapes;
  // Where the quads are equal so is the GPU's work: the labels' pairs
  // show the noise. Without a clock also check the mesh-only baseline.
  std::vector<Cards> scenes{Cards::Labels, Cards::Wide, Cards::Small};
  if (!timed) scenes.insert(scenes.begin(), Cards::None);
  struct Input {
    Cards scene;
    U frame;
    Description desc;
    std::vector<CardGlyph> tier1;
  };
  std::vector<Input> inputs;
  for (U frame : {317u, 321u})
    for (auto scene : scenes) {
      Input in{scene, frame, shot(workload, frame, scene, trace != nullptr), {}};
      const auto errors = scene::validate_description(*in.desc, steps);
      ASSERT_FALSE(errors.has_errors()) << errors.items().front().message;
      ASSERT_EQ(scene::scene3_steps(*in.desc), steps);
      if (scene == Cards::None) ASSERT_TRUE(in.desc->scene3->cards.empty());
      if (scene == Cards::Labels) ASSERT_FALSE(in.desc->scene3->cards.empty());
      if (scene == Cards::Small || scene == Cards::Wide) ASSERT_EQ(in.desc->scene3->cards.size(), trace ? 8u : 2304u);
      ASSERT_NO_FATAL_FAILURE(prepare_cost(in.desc, settings, resources, scene, frame, timed, in.tier1));
      inputs.push_back(std::move(in));
    }
  LocalCapacityTable history[4][2], audit[2];
  for (U lap = 0; lap < (timed ? 7u : 1u); ++lap) {
    Nodes mesh[2], ink[2], all[2];
    for (const auto& in : inputs) {
      const bool small = in.scene == Cards::Small;
      Nodes other[2];
      auto& nodes = in.scene == Cards::None ? mesh : small ? ink : other;
      ASSERT_NO_FATAL_FAILURE(frame_pair(d, trace, meter, in.desc, resources, cache, shapes, history[int(in.scene)],
                                         in.frame, lap, nodes, in.scene, in.tier1));
      if (!small || timed) continue;
      ASSERT_NO_FATAL_FAILURE(frame_pair(d, trace, census, in.desc, resources, cache, shapes, audit,
                                         in.frame, lap, all, in.scene, in.tier1));
      if (trace) continue;
      A shaded[2]{};
      for (U k = 0; k < steps; ++k) {
        for (U a : {0u, 1u}) {
          ASSERT_GE(ink[a][k], mesh[a][k]);
          ASSERT_GE(all[a][k], ink[a][k]);
          shaded[a] += all[a][k] - mesh[a][k];
        }
        std::cout << "cardShades frame=" << in.frame << " step=" << k << " tier1=" << all[0][k] - mesh[0][k]
                  << " covered=" << all[1][k] - mesh[1][k] << " keptTier1=" << ink[0][k] - mesh[0][k]
                  << " keptCovered=" << ink[1][k] - mesh[1][k] << '\n';
      }
      ASSERT_GT(shaded[1], shaded[0]);
      std::cout << "cardExtra frame=" << in.frame << " shaded=" << shaded[1] - shaded[0] << '\n';
    }
  }
  ASSERT_EQ(d.errorCount(), 0u);
}
}  // namespace card_cost

TEST(ViewControlTrace, CardCost) {
  traced([](gpu::Device& d, gpu::trace::TraceDevice* trace) { card_cost::probe(d, trace, false); });
}
TEST(ViewControl, CardCost) {
  validated([](gpu::Device& d, gpu::trace::TraceDevice* trace) { card_cost::probe(d, trace, false); }, true);
}
TEST(ViewCost, CardCost) {
  ASSERT_NE(std::getenv("PALLADION_MEASURE_LOCK_FILE"), nullptr);
  ASSERT_NE(std::getenv("PALLADION_VIEW_TIMING"), nullptr);
  auto options = tk::options();
  ASSERT_FALSE(options.validation);
  options.submissionTiming = true;
  options.reclaimThread = false;
  PLD_GPU_OPEN(d, options);
  ASSERT_EQ(d->facts().executor, gpu::Executor::Hardware);
  ASSERT_TRUE(tk::runsKernels(*d));
  ASSERT_FALSE(d->validationState().api || d->validationState().shader);
  ASSERT_NO_FATAL_FAILURE(card_cost::probe(*d, nullptr, true));
  EXPECT_TRUE(tk::noErrors(*d));
}
