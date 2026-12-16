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

#include "adaptive.h"
enum class Job { Flat, Source, Stress, Retry, Direct, Gloss, Holdout, Replay, Blind };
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
  auto bytes = snapshot(workload, job == Job::Source || job == Job::Direct ? Shot::NoOverlay : Shot::Movers,
                        job == Job::Holdout ? 51 : job == Job::Blind ? 83 : 17);
  std::unique_ptr<schema::FrameSnapshotT> snap(flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data())->UnPack());
  if (job != Job::Retry && job != Job::Replay) snap->tier1->cards.clear();
  if (job == Job::Flat) snap->tier1->lights.clear();
  if (stress || job == Job::Gloss || job == Job::Holdout || job == Job::Blind)
    for (auto& draw : snap->tier1->draws)
      draw->material->roughness = job == Job::Holdout ? .065f : job == Job::Blind ? .08f : .10f;
  flatbuffers::FlatBufferBuilder fb;
  fb.ForceDefaults(true);
  fb.Finish(schema::FrameSnapshot::Pack(fb, snap.get()));
  ir::Diagnostics diagnostics;
  bytes.assign(fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize());
  auto desc = scene::describe_snapshot(bytes, diagnostics);
  ASSERT_TRUE(desc && !scene::validate_description(*desc, steps).has_errors());
  auto run = [&](Placement mode, Result& result, Cycle cycle) {
    placement = mode;
    if (job == Job::Blind) cycle.tail128 = 4096;  // f83 raw requested up to 900; headroom for splits
    ASSERT_NO_FATAL_FAILURE(run_graph(*device, nullptr, desc, resources, cache, shapes, {}, result,
                                      Fold::Whole, Arithmetic::Pinned, false, false, cycle));
    std::cout << "mode=" << int(mode) << " shared=" << cycle.share << " attempts=" << result.attempts
              << " nodes=" << result.view_nodes << " retained=" << result.retained_nodes
              << " tails=" << result.tail_tickets << " peakNodes=" << result.peak_nodes
              << " triangles=" << result.work.view_triangles
              << " draws=" << result.work.view_draws << " counters";
    for (auto x : result.probes) std::cout << " " << x;
    std::cout << std::endl;
  };
  if (job >= Job::Direct) {
    ASSERT_NO_FATAL_FAILURE(adaptive_test(run, job == Job::Replay, job == Job::Direct));
    EXPECT_TRUE(tk::noErrors(*device));
    return;
  }
  Result raw;
  ASSERT_NO_FATAL_FAILURE(run(Placement::Raw, raw, {.requested=true}));
  if (job != Job::Retry) {
    Result base, lane;
    ASSERT_NO_FATAL_FAILURE(run(Placement::Centre, base, {.requested=true}));
    ASSERT_NO_FATAL_FAILURE(run(Placement::Lane, lane, {.requested=true}));
    ASSERT_EQ(lane.probes[8], base.view_nodes);
    ASSERT_EQ(lane.probes[0], raw.probes[1]);
    ASSERT_EQ(lane.probes[9], raw.probes[9]);
    ASSERT_EQ(raw.probes[8], base.view_nodes);
    ASSERT_GT(raw.probes[11], 0u);
    ASSERT_EQ(raw.probes[6] + raw.probes[14] + lane.probes[6] + lane.probes[14], 0u);
    ASSERT_GT(lane.probes[0], 0u);
    ASSERT_GT(lane.probes[9], lane.probes[8]);
    if (job == Job::Flat) {
      // Only constant environment and emission: this catches wrong replay
      // coverage or payload addressing even if lighting metrics improve.
      ASSERT_NO_FATAL_FAILURE(exact(base, lane));
      ASSERT_NO_FATAL_FAILURE(exact(base, raw));
    } else {
      ASSERT_NO_FATAL_FAILURE(quality(base, raw, lane, stress));
      Result solved;
      ASSERT_NO_FATAL_FAILURE(run(Placement::SolvedLane, solved, {.requested=true}));
      ASSERT_EQ(solved.entity, lane.entity);
      ASSERT_EQ(solved.view_nodes, lane.view_nodes);
      ASSERT_EQ(solved.probes[6] + solved.probes[14], 0u);
      U changed = 0, codes = 0, peak = 0;
      for (U k = 0; k < count * 4; ++k) {
        changed += lane.linear[k] != solved.linear[k];
        const U diff = std::abs(int(lane.rgba8[k]) - int(solved.rgba8[k]));
        codes += diff > 0;
        peak = std::max(peak, diff);
      }
      std::cout << "lane Jacobian sensitivity words=" << changed << " codes=" << codes
                << " peak=" << peak << std::endl;
      ASSERT_NO_FATAL_FAILURE(quality(base, raw, solved, stress));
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
TEST(Placement, Direct) { exercise(Job::Direct); }
TEST(Placement, Gloss) { exercise(Job::Gloss); }
TEST(Placement, Holdout) { exercise(Job::Holdout); }
TEST(Placement, Replay) { exercise(Job::Replay); }
TEST(Placement, Blind) { exercise(Job::Blind); }

// Half-pixel glossy foil: the raw mean lies exactly on the specular
// peak, but both covered lanes are far outside the peak. A moving
// opaque edge hides one of them on alternating steps. Offset the deep
// stack leftward, always behind the edge, for a failed-pair control.
void foil_test(bool shift) {
  ASSERT_EQ(tk::executor(), "lavapipe");
  PLD_GPU_OPEN(device, tk::options());
  ASSERT_TRUE(tk::runsKernels(*device) && device->validationState().api);
  const auto single = testing::pressure(width, height, 1, 1);
  const auto stack = testing::pressure(width, height, 1, 4097);
  std::vector<double> positions{0,-40,0, .5,-40,0, .5,40,0, 0,40,0};
  std::vector<double> normals;
  for (double x : {-.2, .2, .2, -.2}) {
    if (shift) x -= .1;
    normals.insert(normals.end(), {x,0,std::sqrt(1-x*x)});
  }
  std::vector<U> indices{0,1,2,0,2,3};
  flatbuffers::FlatBufferBuilder fb;
  fb.Finish(schema::CreateMeshDataDirect(fb, &positions, &normals, nullptr, &indices));
  std::span<const std::uint8_t> foil(fb.GetBufferPointer(), fb.GetSize());
  auto strip = single.frame->scene3->draws.front();
  strip.mesh = ir::blake3(foil);
  strip.entity = 3;
  strip.material = {{.01f,.01f,.01f,.75f},0,shift ? .065f : .10f};
  strip.domain = schema::RadiometricDomain::SceneReferred;
  auto wall = single.frame->scene3->draws.front();
  wall.entity = 2;
  wall.translucent = false;
  wall.material.base_color = {0,0,0,1};
  wall.model.resize(steps, wall.model.front());
  for (U j = 0; j < steps; ++j) {
    wall.model[j][12] = j % 2 ? -55.75f : -57.f;
    wall.model[j][14] = 1;
  }
  auto pile = stack.frame->scene3->draws.front();
  pile.model.front()[0] = pile.model.front()[5] = .03125f;
  pile.model.front()[10] = .125f;
  pile.model.front()[12] = -30;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> {
    if (h == strip.mesh) return foil;
    return h == wall.mesh ? single.mesh : stack.mesh;
  };
  TestStore cache(*device);
  ShapeCache shapes;
  auto run = [&](Placement mode, Result& result, bool deep = false, bool share = false) {
    scene::DescriptionBuilder b;
    b.view(*single.frame->view);
    b.light({{0,0,1}, {1,1,1}, .03f});  // keep the peak below AgX clipping
    b.draw3(strip);
    b.draw3(wall);
    if (deep) b.draw3(pile);
    b.overlay_step({});
    auto desc = b.finish();
    ASSERT_FALSE(scene::validate_description(*desc, steps).has_errors());
    placement = mode;
    ASSERT_NO_FATAL_FAILURE(run_graph(*device, nullptr, desc, resources, cache, shapes, {}, result,
                                      Fold::Whole, Arithmetic::Pinned, false, false,
                                      {.enabled=true,.requested=true,.share=share}));
  };
  Result raw, post, base, lane, shared, fallback;
  ASSERT_NO_FATAL_FAILURE(run(Placement::Raw, raw));
  ASSERT_NO_FATAL_FAILURE(run(Placement::Post, post));
  ASSERT_NO_FATAL_FAILURE(run(Placement::Centre, base));
  ASSERT_NO_FATAL_FAILURE(run(Placement::Lane, lane));
  ASSERT_NO_FATAL_FAILURE(run(Placement::Raw, shared, false, true));
  ASSERT_NO_FATAL_FAILURE(run(Placement::Raw, fallback, true, true));
  ASSERT_TRUE(fallback.paired_limit);
  ASSERT_EQ(fallback.attempts, 2u);
  ASSERT_NO_FATAL_FAILURE(exact(raw, shared));
  ASSERT_NO_FATAL_FAILURE(exact(raw, fallback));
  ASSERT_EQ(base.entity, lane.entity);
  ASSERT_EQ(raw.entity, lane.entity);
  ASSERT_GT(raw.probes[11], 0u);
  const U i = (height / 2 + 32) * width + width / 2;
  ASSERT_EQ(raw.entity[i], 3u);
  U losses = 0;
  for (U k = 0; k < count; ++k) {
    auto error = [&](const Result& r) { return std::abs(int(r.rgba8[k*4]) - int(lane.rgba8[k*4])); };
    losses += error(raw) > error(base);
  }
  std::cout << "foil red centre/raw/post/lane at 160,122";
  for (auto* r : {&base,&raw,&post,&lane}) std::cout << " " << int(r->rgba8[4*i]);
  std::cout << " losses=" << losses << " clipped=" << raw.probes[11] << std::endl;
  if (!shift) {
    EXPECT_GT(losses, 20u);
    EXPECT_GT(raw.rgba8[4*i], lane.rgba8[4*i] + 40);
    EXPECT_GT(raw.rgba8[4*i], post.rgba8[4*i]);
  }
  for (auto mode : {Placement::Adaptive, Placement::Separate, Placement::Sparse}) {
    Result fresh, retained, failed;
    ASSERT_NO_FATAL_FAILURE(run(mode, fresh));
    ASSERT_NO_FATAL_FAILURE(run(mode, retained, false, true));
    ASSERT_NO_FATAL_FAILURE(run(mode, failed, true, true));
    ASSERT_TRUE(failed.paired_limit);
    ASSERT_EQ(failed.attempts, 2u);
    ASSERT_NO_FATAL_FAILURE(exact(fresh, retained));
    ASSERT_NO_FATAL_FAILURE(exact(fresh, failed));
    ASSERT_EQ(fresh.entity, lane.entity);
    std::cout << "foil mode=" << int(mode) << " red=" << int(fresh.rgba8[4*i])
              << " nodes=" << fresh.view_nodes << " retained=" << retained.retained_nodes
              << " calls=" << fresh.probes[12] << " retainedCalls=" << retained.probes[12] << std::endl;
    if (mode == Placement::Separate || (mode == Placement::Sparse && shift)) {
      ASSERT_EQ(fresh.view_nodes, lane.probes[9]);
      EXPECT_EQ(fresh.rgba8[4*i], lane.rgba8[4*i]);
    } else ASSERT_EQ(fresh.view_nodes, raw.view_nodes);
  }
  EXPECT_TRUE(tk::noErrors(*device));
}
TEST(Placement, Foil) { foil_test(false); }
TEST(Placement, Shift) { foil_test(true); }
