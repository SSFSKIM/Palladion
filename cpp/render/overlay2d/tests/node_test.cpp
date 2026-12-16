// engine.overlay2d on the trace device (no GPU: nothing a kernel computes is checked here; that is the identity
// harness's, pld-overlay2d-check): its registration (D1), its fragment, sizes and CPU work (D6), its pushed block and
// declared uses, an empty section (D8), equal steps as one node (D7), the build once per section and the lease (D3),
// the refusals by name (D4, D6), and D12's two proofs that need no other lane.
#include <gtest/gtest.h>

#include <cstring>
#include <latch>
#include <thread>

#include "capture.h"
#include "frame_fixture.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/regions/worker.h"
#include "palladion/render/tier0/thread_pool.h"
#include "palladion/shaders/pld_overlay2d_control_shaders.h"
#include "palladion/shaders/pld_overlay2d_shaders.h"

namespace palladion::render::overlay2d::test {
namespace {

using namespace graph;
using gpu::DeviceClass;

constexpr DeviceClass kClasses[] = {DeviceClass::AppleTile, DeviceClass::VulkanCore};

std::shared_ptr<const scene::FrameDescription> one_step(PathStore& res, std::uint32_t entity = 10) {
  scene::DescriptionBuilder b;
  b.view(view());
  b.overlay_step(scene_draws(res, entity));
  return b.finish();
}

// Admits, prepares and records unit `u`, and submits its segments. Returns the recording, or null with the error.
struct Recorded {
  std::shared_ptr<gpu::Frame> frame;
  std::shared_ptr<gpu::Recording> rec;
  std::string error;
};
Recorded record_unit(FrameSetup& f, const Instance& in, std::uint32_t u, bool submit = true) {
  Recorded r;
  const Unit& unit = in.units[u];
  auto a = f.device.admit(f.device.frameBudget(), unit.reservation);
  if (!a.frame) {
    r.error = "not admitted: " + a.what;
    return r;
  }
  r.frame = a.frame;
  if (!prepare(in, u, *a.frame, f.ic, &r.error)) return r;
  r.rec = f.device.record(a.frame, unit.graph, unit.bindings, unit.labels);
  if (r.rec->state() != gpu::RecordingState::Recording) {
    r.error = "refused: " + r.rec->refusal();
    return r;
  }
  if (!record(in, u, *r.rec, f.device, f.ic, &r.error)) return r;
  if (submit)
    for (std::uint32_t s = 0; s < unit.graph.segments.size(); ++s) {
      const gpu::SegmentRef seg{r.rec, s};
      if (f.device.submit({&seg, 1}) == 0) r.error = "submit refused: " + r.rec->refusal();
    }
  return r;
}

TEST(Overlay2dNode, OneImplementationInGroupTier0WithTheLineOnEachClass) {
  const auto reg = registry();
  const Implementation* i = reg->implementation(kKind, kImplementation);
  ASSERT_NE(i, nullptr);
  EXPECT_EQ(i->group_id(), "tier0");
  EXPECT_EQ(i->classes, (std::vector<DeviceClass>{DeviceClass::AppleTile, DeviceClass::VulkanCore}));
  EXPECT_EQ(i->forms.main, regions::kOverlay);
  EXPECT_EQ(i->forms.ids, kIds);
  EXPECT_TRUE(i->forms.inputs.empty());
  EXPECT_EQ(reg->members(kKind, "tier0").size(), 1u);
  for (DeviceClass c : kClasses) {
    std::string e;
    auto p = builtin_preset("preview", *reg);
    ASSERT_TRUE(p);
    const auto pr = resolve_preset(*p, *reg, c, gpu::trace::factsFor(c), &e);
    ASSERT_TRUE(pr) << e;
    EXPECT_EQ(pr->group(kKind), "tier0");
  }
  // Built with today's contraction: the modules lack the noContract mark (D5, D14).
  for (const auto& m : i->exec.modules) EXPECT_FALSE(m->noContract) << m->id;
}

TEST(Overlay2dNode, TheOverlayFormIsTheCompositesAndThePushedBlockIs96Bytes) {
  Registry with_composite, alone;
  register_today_kinds(with_composite);
  register_engine_forms(with_composite);
  regions::register_composite(with_composite);
  ensure_overlay_form(alone);
  ASSERT_NE(alone.form(regions::kOverlay), nullptr);
  EXPECT_EQ(*alone.form(regions::kOverlay), *with_composite.form(regions::kOverlay));
  EXPECT_NO_THROW(ensure_overlay_form(with_composite));
  for (auto [m, entries] : {std::pair{shaders::overlay2d_resolve(), std::vector<std::string>{"resolve_simple", "resolve_complex"}},
                            std::pair{shaders::overlay2d_resolve_ids(),
                                      std::vector<std::string>{"resolve_simple_entity", "resolve_complex_entity"}}})
    for (const std::string& e : entries) {
      EXPECT_EQ(gpu::pushBytesOf(*m, e), sizeof(ResolvePush)) << e;
      EXPECT_EQ(gpu::groupThreadsOf(*m, e), 256u) << e;
    }
}

TEST(Overlay2dNode, RecordsWithItsDeclaredUsesAndTodaysPackedStreams) {
  PathStore res;
  const auto d = one_step(res);
  for (DeviceClass c : kClasses)
    for (bool ids : {false, true})
      for (bool finest : {false, true}) {
        SCOPED_TRACE(std::string(c == DeviceClass::AppleTile ? "apple_tile" : "vulkan_core") + (ids ? " ids" : "") +
                     (finest ? " finest" : ""));
        auto dev = gpu::trace::TraceDevice::running(c);
        std::vector<std::pair<std::string, std::uint64_t>> tuning;
        if (finest) tuning.push_back(stand_in_bound());
        FrameSetup f(*dev, registry(finest ? finest_stand_in() : Options{}), d, std::cref(res), ids, Answer::Keep, 1, 160,
                     90, tuning);
        ASSERT_TRUE(f.error.empty()) << f.error;
        const Instantiated in = instantiate(f.ic);
        ASSERT_TRUE(in.instance) << in.error;
        ASSERT_EQ(in.instance->units.size(), 1u);
        const Unit& u = in.instance->units[0];
        const FrameData& data = *f.data;
        const Section* sec = data.find(d->overlay[0]->hash);
        ASSERT_NE(sec, nullptr);
        ASSERT_TRUE(sec->error.empty()) << sec->error;
        // Uncut (production's row holds the fixture under the bound): one pass; forced to the finest chunk: one pass
        // per workgroup of both lists.
        const auto ps = overlay_passes(u);
        ASSERT_EQ(ps.size(), finest ? std::size_t(sec->work.simple.groups) + sec->work.complex.groups : 1u)
            << in.instance->print();
        // The declared uses: words and paints read, the product (and the ids) written whole by the first pass, and
        // kept by every later chunk (N3 records its Write as a ReadWrite).
        std::vector<gpu::SlotDecl> slots;
        for (std::size_t q = 0; q < ps.size(); ++q) {
          const gpu::PassDecl& pass = u.graph.passes[ps[q]];
          EXPECT_EQ(pass.kind, gpu::PassKind::Compute);
          ASSERT_EQ(pass.useCount, ids ? 4u : 3u);
          for (std::uint32_t k = 0; k < pass.useCount; ++k) {
            const gpu::UseDecl& use = u.graph.uses[pass.firstUse + k];
            if (q == 0) slots.push_back(u.graph.slots[use.slot]);
            EXPECT_EQ(use.access, k < 2 ? gpu::Access::Read : (q == 0 ? gpu::Access::Write : gpu::Access::ReadWrite))
                << q << " " << k;
            EXPECT_EQ(use.stages, gpu::kStageCompute);
            EXPECT_EQ(u.parts[pass.firstUse + k].parts, 0) << "a whole write or read";
          }
        }
        EXPECT_EQ(slots[0].memory, gpu::Memory::Stream);
        EXPECT_EQ(slots[1].memory, gpu::Memory::Stream);
        EXPECT_EQ(slots[0].bytes, sec->words * 4);
        EXPECT_EQ(slots[1].bytes, sec->paints * sizeof(tier0::Paint));
        EXPECT_EQ(slots[2].kind, gpu::SlotKind::Bytes);
        EXPECT_EQ(slots[2].bytes, 160u * 90u * 16u);
        if (ids) {
          EXPECT_EQ(slots[3].kind, gpu::SlotKind::Texture);
          EXPECT_EQ(slots[3].texture.format, gpu::Format::R32Uint);
          EXPECT_EQ(slots[3].texture.width, 160u);
          EXPECT_EQ(slots[3].texture.height, 90u);
        }
        Recorded r = record_unit(f, *in.instance, 0);
        ASSERT_TRUE(r.error.empty()) << r.error;
        // The stream regions hold today's packing (tiles, commands, data, simple, complex; the paints).
        std::vector<std::uint32_t> words(sec->words);
        std::vector<tier0::Paint> paints(sec->paints);
        pack(*sec, words, paints);
        const auto w = r.frame->stream(slots[0].key, slots[0].bytes);
        const auto pt = r.frame->stream(slots[1].key, slots[1].bytes);
        ASSERT_EQ(w.size(), slots[0].bytes);
        EXPECT_EQ(std::memcmp(w.data(), words.data(), words.size() * 4), 0);
        EXPECT_EQ(std::memcmp(pt.data(), paints.data(), paints.size() * sizeof(tier0::Paint)), 0);
        const gpu::Completion done = dev->wait(dev->mark());
        EXPECT_EQ(done.outcome, gpu::Outcome::Completed);
        EXPECT_EQ(dev->errorCount(), 0u);
        r.frame->release();
      }
}

TEST(Overlay2dNode, TheStepUniformsAreTodaysBasesForOneStep) {
  PathStore res;
  const auto d = one_step(res);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  FrameSetup f(*dev, registry(), d, std::cref(res));
  ASSERT_TRUE(f.error.empty()) << f.error;
  ASSERT_TRUE(instantiate(f.ic).instance);
  const Section& s = *f.data->find(d->overlay[0]->hash);
  const tier0::StripBuffer& b = s.strips;
  const StepUniforms& u = s.uniforms;
  EXPECT_EQ(u.tile_base, 0u);
  EXPECT_EQ(u.cmd_base, b.tiles.size());
  EXPECT_EQ(u.data_base, b.tiles.size() + b.commands.size());
  EXPECT_EQ(u.simple_base, u.data_base + b.data.size());
  EXPECT_EQ(u.simple_n, b.simple.size());
  EXPECT_EQ(u.complex_base, u.simple_base + b.simple.size());
  EXPECT_EQ(u.complex_n, b.complex.size());
  EXPECT_EQ(u.paint_base, 0u);
  EXPECT_EQ(u.out_base, 0u);
  EXPECT_EQ(u.sample_bits, b.sample_bits);
  EXPECT_EQ(u.wide_w, 64u);
  EXPECT_EQ(u.width, 160u);
  EXPECT_FALSE(b.commands.empty());
  EXPECT_FALSE(b.complex.empty()) << "the fixture reaches the complex kernel";
}

TEST(Overlay2dNode, TheCutReachesTheDispatchCalls) {
  // At 1920x1080 the fixture's lists span several workgroups. Uncut (vulkan_core holds no bound by default): one
  // dispatch per non-empty list over the whole list. Forced to the finest chunk through N3's lowering (the stand-in
  // row and its bound): one workgroup's range per dispatch, the list's base advancing by it, covering the list in order.
  PathStore res;
  const auto d = one_step(res);
  for (bool finest : {false, true}) {
    struct Call {
      bool complex;
      std::uint32_t base, n, x, y;
    };
    std::vector<Call> calls;
    Options o = finest ? finest_stand_in() : Options{};
    o.observe = [&](bool complex, const ResolvePush& p, std::uint32_t x, std::uint32_t y) {
      calls.push_back({complex, complex ? p.u.complex_base : p.u.simple_base, complex ? p.u.complex_n : p.u.simple_n, x,
                       y});
    };
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
    std::vector<std::pair<std::string, std::uint64_t>> tuning;
    if (finest) tuning.push_back(stand_in_bound());
    FrameSetup f(*dev, registry(o), d, std::cref(res), true, Answer::Keep, 1, 1920, 1080, tuning);
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    Recorded r = record_unit(f, *in.instance, 0);
    ASSERT_TRUE(r.error.empty()) << r.error;
    dev->wait(dev->mark());
    r.frame->release();
    const Section& s = *f.data->find(d->overlay[0]->hash);
    const std::uint32_t tpg = s.work.tiles_per_group;
    for (bool complex : {false, true}) {
      const std::uint32_t base = complex ? s.uniforms.complex_base : s.uniforms.simple_base;
      const std::uint32_t tiles = complex ? s.uniforms.complex_n : s.uniforms.simple_n;
      std::vector<Call> list;
      for (const Call& c : calls)
        if (c.complex == complex) list.push_back(c);
      if (!finest) {
        ASSERT_EQ(list.size(), tiles ? 1u : 0u) << complex;
        if (tiles) {
          EXPECT_EQ(list[0].base, base);
          EXPECT_EQ(list[0].n, tiles);
        }
        continue;
      }
      ASSERT_GT(tiles, tpg) << "the fixture's " << (complex ? "complex" : "simple") << " list spans several workgroups";
      ASSERT_EQ(list.size(), (tiles + tpg - 1) / tpg);
      std::uint32_t next = base;
      for (std::size_t k = 0; k < list.size(); ++k) {
        EXPECT_EQ(list[k].base, next) << k;
        EXPECT_EQ(list[k].n, k + 1 < list.size() ? tpg : tiles - tpg * std::uint32_t(k)) << k;
        EXPECT_EQ(list[k].x, 1u) << k;
        EXPECT_EQ(list[k].y, 1u) << k;
        next += list[k].n;
      }
      EXPECT_EQ(next, base + tiles);
    }
  }
}

TEST(Overlay2dNode, TheTestOnlyPrefillIsAPassOfItsOwnBeforeTheResolveWhereIdsAreDemanded) {
  PathStore res;
  const auto d = one_step(res);
  Options o;
  o.prefill = controls::overlay2d_prefill_ids();
  o.prefill_pattern = 0xA5A5A5A5u;
  for (DeviceClass c : kClasses)
    for (bool ids : {false, true}) {
      auto dev = gpu::trace::TraceDevice::running(c);
      FrameSetup f(*dev, registry(o), d, std::cref(res), ids);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Instantiated in = instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      const Unit& u = in.instance->units[0];
      std::optional<std::size_t> prefill, resolve;
      for (std::size_t p = 0; p < u.labels.passes.size(); ++p) {
        if (u.labels.passes[p].find("overlay2d.prefill") != std::string::npos) prefill = p;
        if (u.labels.passes[p].find("overlay2d.resolve") != std::string::npos) resolve = p;
      }
      ASSERT_TRUE(resolve);
      EXPECT_EQ(bool(prefill), ids) << "a prefill exactly where ids are demanded";
      if (prefill) EXPECT_LT(*prefill, *resolve);
      Recorded r = record_unit(f, *in.instance, 0);
      ASSERT_TRUE(r.error.empty()) << r.error;
      dev->wait(dev->mark());
      r.frame->release();
      EXPECT_TRUE(gpu::testkit::noErrors(*dev));
    }
}

TEST(Overlay2dNode, AnEmptySectionStillResolvesEveryWideTile) {
  // Draws that cover nothing in the frame: the node exists (its step has draws) and its strips hold no command, so
  // every wide tile is in the simple list and the resolve writes zero records and ids everywhere (D8).
  PathStore res;
  scene::DescriptionBuilder b;
  b.view(view());
  b.overlay_step({fill(star(0.5f), {1, 0, 0, 1, 40.f, 40.f}, {1, 0, 0, 1}, 1, 3)});
  const auto d = b.finish();
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  FrameSetup f(*dev, registry(), d, std::cref(res));
  ASSERT_TRUE(f.error.empty()) << f.error;
  const Instantiated in = instantiate(f.ic);
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_TRUE(overlay_pass(in.instance->units[0]));
  const Section& s = *f.data->find(d->overlay[0]->hash);
  EXPECT_TRUE(s.strips.commands.empty());
  EXPECT_TRUE(s.strips.complex.empty());
  EXPECT_EQ(s.strips.simple.size(), std::size_t(s.strips.tiles_x) * s.strips.tiles_y);
  Recorded r = record_unit(f, *in.instance, 0);
  ASSERT_TRUE(r.error.empty()) << r.error;
  dev->wait(dev->mark());
  r.frame->release();
}

TEST(Overlay2dNode, EqualStepsAreOneNodeBuiltOnceWithTheFirstStepsEntities) {
  PathStore res;
  scene::DescriptionBuilder b;
  b.view(view());
  for (int k = 0; k < 8; ++k) b.overlay_step(scene_draws(res, k % 2 ? 500 : 100 * std::uint32_t(k), k % 2 ? 0.5f : 0.f));
  const auto d = b.finish();
  // Steps 0, 2, 4, 6 have one hash (their entities differ: entities enter no hash); 1, 3, 5, 7 another.
  ASSERT_EQ(d->overlay[0]->hash, d->overlay[2]->hash);
  ASSERT_NE(d->overlay[0]->hash, d->overlay[1]->hash);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  FrameSetup f(*dev, registry(), d, std::cref(res), true, Answer::Keep, 8);
  ASSERT_TRUE(f.error.empty()) << f.error;
  std::uint32_t nodes = 0;
  for (const auto& n : f.graph->nodes()) nodes += n.kind->id == kKind;
  EXPECT_EQ(nodes, 2u);
  const Instantiated in = instantiate(f.ic);
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(f.data->sections(), 2u);
  EXPECT_EQ(f.data->counters().strip_builds, 2u);
  const Section& a = *f.data->find(d->overlay[0]->hash);
  EXPECT_EQ(a.step, 0u);
  ASSERT_FALSE(a.strips.paints.empty());
  EXPECT_EQ(a.strips.paints[0].entity, 1u) << "the opening step's entities (base 0 + 1)";
  EXPECT_EQ(f.data->find(d->overlay[1]->hash)->step, 1u);
  Recorded r = record_unit(f, *in.instance, 0);
  ASSERT_TRUE(r.error.empty()) << r.error;
  dev->wait(dev->mark());
  r.frame->release();
}

TEST(Overlay2dNode, TheWorkersLeaseBuildsAndAFreshBuilderIsCounted) {
  PathStore res;
  const auto d = one_step(res);
  for (bool leased : {false, true}) {
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
    FrameSetup f(*dev, registry(), d, std::cref(res));
    ASSERT_TRUE(f.error.empty()) << f.error;
    tier0::ThreadPool pool(2);
    tier0::StripBuilder builder(pool);
    std::optional<regions::WorkerScope> scope;
    if (leased) scope.emplace(&builder, nullptr);
    ASSERT_TRUE(instantiate(f.ic).instance);
    EXPECT_EQ(f.data->counters().strip_builds, 1u);
    EXPECT_EQ(f.data->counters().fresh_builders, leased ? 0u : 1u);
    // A second instance of the frame (a retry's, a shadow production's) builds nothing more.
    ASSERT_TRUE(instantiate(f.ic).instance);
    EXPECT_EQ(f.data->counters().strip_builds, 1u);
  }
}

TEST(Overlay2dNode, WorkersBuildingOneSectionAtOnceBuildItOnce) {
  // D3: any worker may reach a section first; the rest wait on the one build and read the same entry. Run under
  // the thread-sanitize preset for the race check.
  PathStore res;
  const auto d = one_step(res);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  FrameSetup f(*dev, registry(), d, std::cref(res));
  ASSERT_TRUE(f.error.empty()) << f.error;
  constexpr int kWorkers = 8;
  std::vector<const Section*> seen(kWorkers, nullptr);
  std::vector<std::thread> workers;
  std::latch start(kWorkers);  // every worker ready before any reaches the section: they contend
  for (int i = 0; i < kWorkers; ++i)
    workers.emplace_back([&, i] {
      tier0::ThreadPool pool(1);
      tier0::StripBuilder builder(pool);
      std::optional<regions::WorkerScope> scope;
      if (i % 2) scope.emplace(&builder, nullptr);  // leased and unleased workers alike
      start.arrive_and_wait();
      seen[i] = f.data->build(d->overlay[0]->hash, d->view->frame_size, *f.ctx);
    });
  for (auto& w : workers) w.join();
  for (const Section* s : seen) EXPECT_EQ(s, seen[0]);
  ASSERT_NE(seen[0], nullptr);
  EXPECT_TRUE(seen[0]->error.empty()) << seen[0]->error;
  EXPECT_EQ(f.data->counters().strip_builds, 1u);
  EXPECT_EQ(f.data->find(d->overlay[0]->hash), seen[0]);
}

TEST(Overlay2dNode, EveryFixtureInstantiatesThroughTheCaptureAMixedFrameIncluded) {
  // The harness's registry has no engine.view3d: a frame with 3D lowers through the overlay-only projection.
  PathStore res;
  bool mixed = false;
  for (DeviceClass c : kClasses) {
    auto dev = gpu::trace::TraceDevice::running(c);
    const auto reg = registry({}, register_capture);
    for (const Fixture& f : fixtures(res)) {
      mixed |= !f.d->scene3->lights.empty();
      FrameSetup s(*dev, reg, f.d, std::cref(res), true, Answer::Keep, f.steps);
      ASSERT_TRUE(s.error.empty()) << f.name << ": " << s.error;
      const Instantiated in = instantiate(s.ic);
      EXPECT_TRUE(in.instance) << f.name << ": " << in.error;
    }
  }
  EXPECT_TRUE(mixed) << "a fixture with a 3D section";
}

TEST(Overlay2dNode, TheBuildersRefusalFailsTheNodeWithTodaysMessage) {
  PathStore res;
  scene::DescriptionBuilder b;
  b.view(view());
  std::vector<Draw2> many(65537, fill(star(0.1f), {1, 0, 0, 1, 40.f, 40.f}, {1, 0, 0, 1}, 1, 1));
  b.overlay_step(std::move(many));
  const auto d = b.finish();
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  FrameSetup f(*dev, registry(), d, std::cref(res));
  ASSERT_TRUE(f.error.empty()) << f.error;
  const Instantiated in = instantiate(f.ic);
  ASSERT_FALSE(in.instance);
  EXPECT_NE(in.error.find("overlay2d.tier0"), std::string::npos) << in.error;
  EXPECT_NE(in.error.find("more than 65536 visible draws in one frame"), std::string::npos) << in.error;
  // A failure is kept by name, never a partial result.
  const Section* s = f.data->find(d->overlay[0]->hash);
  ASSERT_NE(s, nullptr);
  EXPECT_FALSE(s->error.empty());
  EXPECT_TRUE(s->strips.tiles.empty());
}

TEST(Overlay2dNode, AProductPastTheSlotLimitFailsByName) {
  // The node's own sizes (the composite refuses the same extent for its input, so the instance would name either).
  PathStore res;
  const auto d = one_step(res);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  FrameSetup f(*dev, registry(), d, std::cref(res));
  ASSERT_TRUE(f.error.empty()) << f.error;
  const Node* node = nullptr;
  for (const Node& n : f.graph->nodes())
    if (n.kind->id == kKind) node = &n;
  ASSERT_NE(node, nullptr);
  const Implementation& impl = *f.reg->implementation(kKind, kImplementation);
  NodeShape shape;
  shape.kind = kKind;
  shape.ids = true;
  const Fragment frag = impl.exec.plan(std::span<const NodeShape>(&shape, 1), PlanContext{});
  const Node* const nodes[] = {node};
  for (auto [limit, want] : {std::pair<std::uint64_t, std::string>{65536, "tier0: the overlay needs 230400 bytes as one buffer; "
                                                                           "the device binds at most 65536"},
                             {230400, ""}}) {
    SizeContext sc{nodes, frag, 160, 90, limit, 0, {}, f.ctx->context()};
    const Sizes s = impl.exec.sizes(sc);
    EXPECT_EQ(s.error, want);
    if (want.empty()) {
      ASSERT_EQ(s.slots.size(), 2u);
      // The product (230400 bytes here) is the record size times the raster, which the instance lays out itself.
      EXPECT_FALSE(impl.exec.outputs);
    }
  }
}

// The lowering reads the node's declaration (N3's Cost and CutAxis, cost.h), with rows a test injects through
// Options::costs (fixtures, not the node's table): (a) an estimate over the bound uncut and within it at a few groups
// cuts the pass into the fewest chunks within the bound, covering the axis in order; (b) on apple_tile an estimate over
// the bound at the finest chunk is refused, typed DispatchBound with the pass, its estimate and the bound; (c) the same
// on vulkan_core, with a bound set, is reported and not refused. An unmeasured row's case waits for N3's provenance
// field.
TEST(Overlay2dNode, TheLoweringReadsTheDeclaration) {
  PathStore res;
  const auto d = one_step(res);
  const std::uint64_t bound_ps = kStandInBoundNs * 1000;
  const auto setup = [&](DeviceClass c, const graph::Cost& cost) {
    Options o;
    o.costs = {{DeviceClass::AppleTile, cost}, {DeviceClass::VulkanCore, cost}};
    return std::make_tuple(gpu::trace::TraceDevice::running(c), registry(o));
  };
  {
    SCOPED_TRACE("(a) cut within the bound");
    graph::Cost three;  // a fixture: three groups' estimate is the bound, four are over
    three.unit = graph::Cost::Fs::fs(bound_ps / 3 * 1000);
    auto [dev, reg] = setup(DeviceClass::VulkanCore, three);
    FrameSetup f(*dev, reg, d, std::cref(res), true, Answer::Keep, 1, 1920, 1080, {stand_in_bound()});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    const Section& s = *f.data->find(d->overlay[0]->hash);
    const std::uint64_t groups = std::uint64_t(s.work.simple.groups) + s.work.complex.groups;
    ASSERT_GT(groups, 3u) << "the fixture spans several chunks";
    const Unit& u = in.instance->units[0];
    const auto ps = overlay_passes(u);
    ASSERT_EQ(ps.size(), (groups + 2) / 3);
    std::uint64_t next = 0;
    for (std::size_t k = 0; k < ps.size(); ++k) {
      const PassSite& site = u.passes[ps[k]];
      EXPECT_EQ(site.chunk.begin, next) << k;
      EXPECT_EQ(site.chunk.end, std::min(groups, next + 3)) << k;
      EXPECT_EQ(site.chunk.index, k);
      EXPECT_EQ(site.chunk.count, ps.size());
      ASSERT_TRUE(site.estimated);
      EXPECT_EQ(site.estimate_ps, three.unit.value() / 1000 * (site.chunk.end - site.chunk.begin)) << k;
      EXPECT_LE(site.estimate_ps, bound_ps) << k;
      next = site.chunk.end;
    }
    EXPECT_EQ(next, groups);
  }
  graph::Cost over;  // a fixture: over the bound at any chunk
  over.fixed = graph::Cost::Fs::fs(2 * bound_ps * 1000);
  over.unit = graph::Cost::Fs::fs(1'000'000);
  {
    SCOPED_TRACE("(b) apple_tile refuses, typed");
    auto [dev, reg] = setup(DeviceClass::AppleTile, over);
    FrameSetup f(*dev, reg, d, std::cref(res), true, Answer::Keep, 1, 160, 90, {stand_in_bound()});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    ASSERT_FALSE(in.instance);
    ASSERT_TRUE(in.refusal) << in.error;
    EXPECT_EQ(in.refusal->kind, Refusal::Kind::DispatchBound);
    EXPECT_EQ(in.refusal->pass, 0u) << "overlay2d.resolve, the fragment's only pass";
    EXPECT_EQ(in.refusal->estimate_ps, (over.fixed.value() + over.unit.value() + 999) / 1000);
    EXPECT_EQ(in.refusal->bound_ps, bound_ps);
    EXPECT_NE(in.error.find(kResolvePass), std::string::npos) << in.error;
  }
  {
    SCOPED_TRACE("(c) vulkan_core reports");
    auto [dev, reg] = setup(DeviceClass::VulkanCore, over);
    FrameSetup f(*dev, reg, d, std::cref(res), true, Answer::Keep, 1, 160, 90, {stand_in_bound()});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_FALSE(in.refusal);
    bool named = false;
    for (const std::string& r : in.instance->reports) named = named || r.find(kResolvePass) != std::string::npos;
    EXPECT_TRUE(named) << "the over-bound pass is reported";
  }
}

// D12, before recording: a stream region the frame cannot hold fails the node's unit in prepare, so nothing is
// recorded, its product stays Empty, and a reader of it cannot be prepared (L5.read refuses it by name). The rest of
// the proof (every dependent unit's scheduling stops by name; the pending publication retired and its waiters woken)
// is the loop's S3, requested of the loop lane.
TEST(Overlay2dNode, ARefusalBeforeRecordingLeavesTheProductEmptyAndRecordsNothing) {
  PathStore res;
  const auto d = one_step(res);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  FrameSetup f(*dev, registry(), d, std::cref(res), true, Answer::Publish);
  ASSERT_TRUE(f.error.empty()) << f.error;
  const Instantiated in = instantiate(f.ic);
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_EQ(in.instance->units.size(), 2u) << in.instance->print();
  const Unit& producer = in.instance->units[0];
  ASSERT_EQ(producer.kind, Unit::Kind::Producer);
  ASSERT_TRUE(overlay_pass(producer));
  const std::shared_ptr<gpu::Product> product = in.instance->answers[*producer.product].product;
  ASSERT_TRUE(product);
  gpu::Reservation small = producer.reservation;
  small.stream = 0;  // too small for the words
  auto a = dev->admit(dev->frameBudget(), small);
  ASSERT_TRUE(a.frame) << a.what;
  std::string why;
  EXPECT_FALSE(prepare(*in.instance, 0, *a.frame, f.ic, &why));
  EXPECT_NE(why.find("holds no stream region"), std::string::npos) << why;
  EXPECT_EQ(product->state(), gpu::ProductState::Empty);
  // The frame's unit reads it: refused before anything of it is recorded.
  EXPECT_NE(check_reads(*in.instance, 1).find("which is empty"), std::string::npos) << check_reads(*in.instance, 1);
  a.frame->release();
  EXPECT_EQ(dev->errorCount(), 0u);
}

// D12, after binding: a failure injected on the node's submission (the trace device's one test hook) leaves every
// reader recorded while the product was Producing accepted and Invalidated by the layer, with no error counted against
// any dependent.
TEST(Overlay2dNode, AFailureAfterBindingInvalidatesBoundReadersWithNoDependentError) {
  PathStore res;
  const auto d = one_step(res);
  for (DeviceClass c : kClasses) {
    auto dev = gpu::trace::TraceDevice::running(c);
    FrameSetup f(*dev, registry(), d, std::cref(res), true, Answer::Publish);
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    ASSERT_EQ(in.instance->units.size(), 2u);
    const std::shared_ptr<gpu::Product> product = in.instance->answers[*in.instance->units[0].product].product;
    Recorded producer = record_unit(f, *in.instance, 0, false);
    ASSERT_TRUE(producer.error.empty()) << producer.error;
    EXPECT_EQ(product->state(), gpu::ProductState::Producing);
    Recorded reader = record_unit(f, *in.instance, 1, false);  // bound while the product is Producing
    ASSERT_TRUE(reader.error.empty()) << reader.error;
    std::vector<gpu::Completion> readers;
    reader.rec->onDone([&](const gpu::Completion& x) { readers.push_back(x); });
    ASSERT_TRUE(gpu::testkit::armNext(*dev, gpu::testkit::Hook::FailSubmission));
    gpu::Serial failed = 0;
    for (std::uint32_t s = 0; s < in.instance->units[0].graph.segments.size(); ++s) {
      const gpu::SegmentRef seg{producer.rec, s};
      failed = dev->submit({&seg, 1});
    }
    for (std::uint32_t s = 0; s < in.instance->units[1].graph.segments.size(); ++s) {
      const gpu::SegmentRef seg{reader.rec, s};
      ASSERT_NE(dev->submit({&seg, 1}), 0u) << reader.rec->refusal();
    }
    dev->wait(dev->mark());
    ASSERT_EQ(readers.size(), 1u);
    EXPECT_EQ(readers[0].outcome, gpu::Outcome::Invalidated);
    EXPECT_TRUE(readers[0].incidents.empty()) << "no incident counted against the reader's submission";
    EXPECT_EQ(product->state(), gpu::ProductState::Failed);
    EXPECT_EQ(dev->errorCount(), 1u) << "the injected failure only, against the node's submission";
    (void)failed;
    producer.frame->release();
    reader.frame->release();
  }
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
