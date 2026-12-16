// Included in a private copy of the control harness, inside its namespace.
struct Error {
  double squares = 0, linear = 0;
  U peak = 0, at = 0, changed = 0, multiple = 0;
  void add(U i, U delta, double residual) {
    squares += delta * delta;
    linear += residual * residual;
    if (delta > peak) peak = delta, at = i;
  }
  void log(const char* kind) const {
    std::cout << kind << " rms=" << std::sqrt(squares / (count * 3))
              << " peak=" << peak << " xy=" << at % width << "," << at / width
              << " changed=" << changed << " over1=" << multiple
              << " linear=" << std::sqrt(linear / (count * 3)) << "\n";
  }
};

void quality(const Result& base, const Result& raw, const Result& lane, bool stress) {
  for (auto* p : {&base, &raw, &lane}) {
    ASSERT_EQ(p->linear.size(), count * 4);
    ASSERT_EQ(p->rgba8.size(), count * 4);
    ASSERT_EQ(p->entity.size(), count);
    ASSERT_EQ(p->entity, base.entity);
    ASSERT_EQ(p->attempts, 1u);
    ASSERT_EQ(p->tail_tickets, base.tail_tickets);
  }
  ASSERT_EQ(raw.view_nodes, base.view_nodes);
  ASSERT_EQ(lane.view_nodes, base.view_nodes * 2);
  Error e[2];
  U wins = 0, losses = 0, mx = 0, witness = 0;
  for (U i = 0; i < count; ++i) {
    U worst[2]{};
    for (U c = 0; c < 3; ++c) {
      const U k = i * 4 + c;
      auto f = [k](const Result& r) { return std::bit_cast<float>(r.linear[k]); };
      ASSERT_TRUE(std::isfinite(f(lane)) && std::isfinite(f(base)) && std::isfinite(f(raw)));
      for (U t : {0,1}) {
        const auto& r = t ? raw : base;
        const U delta = std::abs(int(r.rgba8[k]) - int(lane.rgba8[k]));
        worst[t] = std::max(worst[t], delta);
        e[t].add(i, delta, f(r) - f(lane));
      }
    }
    for (U t : {0,1}) {
      e[t].changed += worst[t] > 0;
      e[t].multiple += worst[t] > 1;
    }
    wins += worst[1] < worst[0];
    losses += worst[1] > worst[0];
    if (worst[1] > worst[0] + mx) mx = worst[1] - worst[0], witness = i;
  }
  e[0].log("centre");
  e[1].log("raw");
  std::cout << "wins=" << wins << " losses=" << losses << " worst regression=" << mx
            << " xy=" << witness % width << "," << witness / width << " centre/raw/lane";
  for (auto* r : {&base, &raw, &lane})
    for (U c = 0; c < 3; ++c) std::cout << " " << int(r->rgba8[4*witness+c]);
  std::cout << std::endl;
  EXPECT_GT(e[0].multiple, 0u);
  EXPECT_LT(e[1].squares, e[0].squares);
  EXPECT_LT(e[1].linear, e[0].linear);
  if (stress) EXPECT_GT(losses, 0u);
}

enum class Job { Flat, Source, Stress, Retry };
void exercise(Job job) {
  ASSERT_EQ(tk::executor(), "lavapipe");
  PLD_GPU_OPEN(device, tk::options());
  ASSERT_TRUE(tk::runsKernels(*device) && device->validationState().api);
  const perf::w3d::Workload workload;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> {
    return workload.resources().at(h);
  };
  TestStore cache(*device);
  ShapeCache shapes;
  const bool stress = job == Job::Stress;
  auto bytes = snapshot(workload, job == Job::Source ? Shot::NoOverlay : Shot::Movers);
  std::unique_ptr<schema::FrameSnapshotT> snap(flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data())->UnPack());
  if (job != Job::Retry) snap->tier1->cards.clear();
  if (job == Job::Flat) snap->tier1->lights.clear();
  if (stress) for (auto& draw : snap->tier1->draws) draw->material->roughness = .10f;
  flatbuffers::FlatBufferBuilder fb;
  fb.ForceDefaults(true);
  fb.Finish(schema::FrameSnapshot::Pack(fb, snap.get()));
  ir::Diagnostics diagnostics;
  bytes.assign(fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize());
  auto desc = scene::describe_snapshot(bytes, diagnostics);
  ASSERT_TRUE(desc && !scene::validate_description(*desc, steps).has_errors());
  auto run = [&](Placement mode, Result& result, Cycle cycle) {
    placement = mode;
    ASSERT_NO_FATAL_FAILURE(run_graph(*device, nullptr, desc, resources, cache, shapes, {}, result,
                                      Fold::Whole, Arithmetic::Pinned, false, false, cycle));
    std::cout << "mode=" << int(mode) << " shared=" << cycle.share << " attempts=" << result.attempts
              << " nodes=" << result.view_nodes << " retained=" << result.retained_nodes
              << " tails=" << result.tail_tickets << " triangles=" << result.work.view_triangles
              << " draws=" << result.work.view_draws << " counters";
    for (auto x : result.probes) std::cout << " " << x;
    std::cout << std::endl;
  };
  Result raw;
  ASSERT_NO_FATAL_FAILURE(run(Placement::Raw, raw, {.requested=true}));
  if (job != Job::Retry) {
    Result base, lane;
    ASSERT_NO_FATAL_FAILURE(run(Placement::Centre, base, {.requested=true}));
    ASSERT_NO_FATAL_FAILURE(run(Placement::Lane, lane, {.requested=true}));
    ASSERT_EQ(lane.probes[8], base.view_nodes);
    ASSERT_GT(lane.probes[0], 0u);
    ASSERT_GT(lane.probes[9], lane.probes[8]);
    if (job == Job::Flat) {
      // Only constant environment and emission: this catches wrong replay
      // coverage or payload addressing even if lighting metrics improve.
      ASSERT_NO_FATAL_FAILURE(exact(base, lane));
      ASSERT_NO_FATAL_FAILURE(exact(base, raw));
    } else {
      ASSERT_NO_FATAL_FAILURE(quality(base, raw, lane, stress));
    }
  } else {
    ASSERT_TRUE(std::ranges::any_of(raw.entity, [](U id) { return id > 13; }));
    Result shared, retry, fresh, post;
    ASSERT_NO_FATAL_FAILURE(run(Placement::Raw, shared, {.enabled=true,.requested=true,.share=true}));
    ASSERT_GT(shared.retained_nodes, 0u);
    ASSERT_LT(shared.retained_nodes + shared.view_nodes, raw.view_nodes);
    ASSERT_NO_FATAL_FAILURE(exact(raw, shared));
    ASSERT_NO_FATAL_FAILURE(run(Placement::Raw, retry, {.enabled=true,.requested=true,.share=true,.short_capture=true}));
    ASSERT_EQ(retry.attempts, 2u);
    ASSERT_NO_FATAL_FAILURE(exact(raw, retry));
    ASSERT_NO_FATAL_FAILURE(run(Placement::Raw, fresh, {.fail=3}));
    ASSERT_EQ(fresh.attempts, 2u);
    ASSERT_NO_FATAL_FAILURE(exact(raw, fresh));
    ASSERT_NO_FATAL_FAILURE(run(Placement::Post, post, {.requested=true}));
    ASSERT_EQ(raw.entity, post.entity);
    U changed = 0, codes = 0;
    for (U k = 0; k < count * 4; ++k) {
      changed += raw.linear[k] != post.linear[k];
      codes += raw.rgba8[k] != post.rgba8[k];
    }
    std::cout << "post changed words=" << changed << " codes=" << codes << std::endl;
    ASSERT_GT(changed, 0u);
    placement = Placement::Raw;
    ASSERT_NO_FATAL_FAILURE(check_hidden(*device));
  }
  EXPECT_TRUE(tk::noErrors(*device));
}

TEST(Placement, Flat) { exercise(Job::Flat); }
TEST(Placement, Source) { exercise(Job::Source); }
TEST(Placement, Stress) { exercise(Job::Stress); }
TEST(Placement, Retry) { exercise(Job::Retry); }
