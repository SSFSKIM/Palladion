#include <future>
#include <mutex>
#include <numeric>
#include <set>
#include <gtest/gtest.h>

#include "fixed_store.h"
#include "folds.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/key.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/render/source/package.h"
#include "palladion/render/view3d/view.h"
#include "scene_build.h"

namespace palladion::render::source::test {
namespace {

class PackageTest : public ::testing::Test {
 protected:
  void SetUp() override {
    using eval::test::constant;
    eval::test::Package p;
    const auto span = p.frames(10);
    p.t().root = span;
    p.camera();
    p.tween(p.mesh(0), schema::PropertyId::Translation, span, constant({0, 0, 0}), constant({3, 0, 0}));
    auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    opened = scene::OpenedScene::open(std::move(package->file), diag);
    ASSERT_TRUE(opened) << eval::test::messages(diag);
    workers = std::make_shared<SceneWorkers>(opened);
    registry = registry_for(cls);
    auto input = graph::builtin_preset("preview", *registry).value();
    input.settings->shutter_steps = 2;
    auto resolved = graph::resolve_preset(input, *registry, cls, gpu::trace::factsFor(cls));
    ASSERT_TRUE(resolved);
    preset = std::make_shared<const graph::ResolvedPreset>(std::move(*resolved));
  }

  static std::shared_ptr<const graph::RegistrySnapshot> registry_for(gpu::DeviceClass c) {
    graph::Registry r;
    graph::register_today_kinds(r);
    graph::register_engine_forms(r);
    graph::register_graph_tuning(r);
    view3d::register_view3d(r);
    register_folds(r, c);
    overlay2d::register_overlay2d(r);
    loop::register_output_kinds(r);
    return r.freeze();
  }

  static constexpr auto cls = gpu::DeviceClass::VulkanCore;
  std::shared_ptr<const scene::OpenedScene> opened;
  std::shared_ptr<SceneWorkers> workers;
  std::shared_ptr<const graph::RegistrySnapshot> registry;
  std::shared_ptr<const graph::ResolvedPreset> preset;
};

TEST_F(PackageTest, ArbitraryPositionsAndRepeatedFramesKeepTheirOwnValuesAndPins) {
  auto device = gpu::trace::TraceDevice::running(cls);
  auto store = std::make_shared<FixedStore>(*device);
  auto source = std::make_unique<PackageSource>(workers, std::vector<std::int64_t>{8, 1, 8}, registry, preset, store);
  auto first = source->describe(0, 0);
  ASSERT_TRUE(first->refusal.empty()) << first->refusal;
  store->seal();
  auto earlier = std::async(std::launch::async, [&] { return source->describe(0, 1); });
  auto again = source->describe(0, 2);
  auto other = earlier.get();
  ASSERT_TRUE(again->refusal.empty()) << again->refusal;
  ASSERT_TRUE(other->refusal.empty()) << other->refusal;
  EXPECT_EQ(first->frameKey, again->frameKey);
  EXPECT_NE(first->frameKey, other->frameKey);
  EXPECT_EQ(graph::frame_key(*first->graph), graph::frame_key(*again->graph));
  EXPECT_TRUE(first->ranges.empty());
  EXPECT_TRUE(other->ranges.empty());
  EXPECT_EQ(other->context->description->digest, scene::Worker(opened).describe_oracle(1, 2)->digest);
  EXPECT_EQ(first->context->description->digest, scene::Worker(opened).describe_oracle(8, 2)->digest);
  EXPECT_EQ(first->context->producers.view->mesh(0).entry, other->context->producers.view->mesh(0).entry);

  source.reset();
  workers.reset();
  opened.reset();
  store.reset();
  first.reset();
  other.reset();
  auto& ctx = *again->context;
  const auto& mesh = ctx.producers.view->mesh(0);
  EXPECT_EQ(mesh.index_count, 3u);
  EXPECT_EQ(ir::blake3(ctx.resources(mesh.entry->key().content)), mesh.entry->key().content);
  EXPECT_EQ(ctx.producers.view->source, ctx.description);
  EXPECT_EQ(ctx.steps(), 2u);
  EXPECT_TRUE(ctx.single_run());  // no moving overlay, so not the general fold's larger record
  EXPECT_EQ(ctx.run_bytes(), 32u * ctx.width() * ctx.height());
}

TEST_F(PackageTest, NeighboursTheSceneProvesEqualAreOnePosition) {
  {  // moves over frames 0 to 3, then holds to frame 9
    using eval::test::constant;
    eval::test::Package p;
    const auto span = p.frames(4);
    p.t().root = p.seq({span, p.frames(6)});
    p.camera();
    p.tween(p.mesh(0), schema::PropertyId::Translation, span, constant({0, 0, 0}), constant({3, 0, 0}));
    auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    opened = scene::OpenedScene::open(std::move(package->file), diag);
    ASSERT_TRUE(opened) << eval::test::messages(diag);
    workers = std::make_shared<SceneWorkers>(opened);
  }
  auto device = gpu::trace::TraceDevice::running(cls);
  auto store = std::make_shared<FixedStore>(*device);
  const std::int64_t end = opened->duration();
  std::vector<std::int64_t> all(end), around{end - 1, end, 0, 1, 3, 3, 4};
  std::iota(all.begin(), all.end(), 0);
  PackageSource runs(workers, all, registry, preset, store);
  PackageSource frames(workers, all, registry, preset, store, {{graph::OutputKind::Rgba8}, false, false}, ViewBounds::Whole,
                       Positions::Frames);
  EXPECT_EQ(frames.positions(), end);
  EXPECT_EQ(runs.positions(), 5u);
  EXPECT_EQ(runs.frames(0, 4), 6u);
  std::int64_t at = 0;
  for (std::uint32_t p = 0; p < runs.positions(); ++p) {
    const std::uint32_t n = runs.frames(0, p);
    const auto run = runs.describe(0, p);
    ASSERT_TRUE(run->refusal.empty()) << run->refusal;
    for (std::uint32_t k = 0; k < n; ++k, ++at) {
      EXPECT_EQ(frames.frames(0, at), 1u);
      EXPECT_EQ(run->frameKey, frames.describe(0, at)->frameKey) << "frame " << at;
      EXPECT_EQ(run->context->description->digest, scene::Worker(opened).describe_oracle(at, 2)->digest) << "frame " << at;
    }
  }
  EXPECT_EQ(at, end);
  // Only the frames asked for, and never across the scene's end, a jump or a frame asked for twice.
  PackageSource some(workers, around, registry, preset, store);
  std::int64_t covered = 0;
  for (std::uint32_t p = 0; p < some.positions(); ++p) covered += some.frames(0, p);
  EXPECT_EQ(covered, std::int64_t(around.size()));
  EXPECT_EQ(some.frames(0, 0), 1u);
  EXPECT_TRUE(some.describe(0, 1)->refusal.contains("duration"));
  // A range that ends inside a hold ends its run there, as a file made in chunks does, and the next one takes it up.
  PackageSource one(workers, {0, 1, 2, 3, 4, 5}, registry, preset, store), two(workers, {6, 7, 8, 9}, registry, preset, store);
  EXPECT_EQ(one.frames(0, one.positions() - 1), 2u);
  ASSERT_EQ(two.positions(), 1u);
  EXPECT_EQ(two.frames(0, 0), 4u);
  EXPECT_EQ(two.describe(0, 0)->frameKey, one.describe(0, one.positions() - 1)->frameKey);
  // One frame inside a hold, and frames backwards.
  PackageSource inside(workers, {7}, registry, preset, store), back(workers, {9, 8, 7, 6}, registry, preset, store);
  EXPECT_EQ(inside.positions(), 1u);
  EXPECT_EQ(inside.describe(0, 0)->frameKey, two.describe(0, 0)->frameKey);
  EXPECT_EQ(back.positions(), 4u);
}

TEST_F(PackageTest, AChangeInsideAHoldSplitsItWhateverItsEndsSay) {
  {  // rests over frames 0 to 3, is somewhere else over 4 and 5, and rests where it was from 6 to 9
    using eval::test::constant;
    eval::test::Package p;
    const auto out = p.frames(1), back = p.frames(1);
    p.t().root = p.seq({p.frames(4), out, back, p.frames(4)});
    p.camera();
    const auto mesh = p.mesh(0);
    p.tween(mesh, schema::PropertyId::Translation, out, constant({0, 0, 0}), constant({3, 0, 0}));
    p.tween(mesh, schema::PropertyId::Translation, back, constant({3, 0, 0}), constant({0, 0, 0}));
    auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    opened = scene::OpenedScene::open(std::move(package->file), diag);
    ASSERT_TRUE(opened) << eval::test::messages(diag);
    workers = std::make_shared<SceneWorkers>(opened);
  }
  auto device = gpu::trace::TraceDevice::running(cls);
  auto store = std::make_shared<FixedStore>(*device);
  std::vector<std::int64_t> all(opened->duration());
  std::iota(all.begin(), all.end(), 0);
  PackageSource runs(workers, all, registry, preset, store);
  PackageSource frames(workers, all, registry, preset, store, {{graph::OutputKind::Rgba8}, false, false}, ViewBounds::Whole,
                       Positions::Frames);
  EXPECT_EQ(frames.describe(0, 3)->frameKey, frames.describe(0, 7)->frameKey) << "the fixture's holds differ";
  std::vector<std::uint32_t> lengths;
  std::uint32_t at = 0;
  for (std::uint32_t p = 0; p < runs.positions(); ++p) {
    lengths.push_back(runs.frames(0, p));
    const auto key = runs.describe(0, p)->frameKey;
    for (std::uint32_t k = 0; k < lengths.back(); ++k, ++at) EXPECT_EQ(frames.describe(0, at)->frameKey, key) << at;
  }
  EXPECT_EQ(at, all.size());
  EXPECT_GE(lengths.size(), 4u) << "the two holds, and the frames between them";
  EXPECT_GE(lengths.front(), 3u);
  EXPECT_GE(lengths.back(), 3u);
}

TEST_F(PackageTest, APositionLikeTheOneBeforeRepeatsItsPicture) {
  using namespace schema;
  {  // reads the clock, so the scene takes every frame as another; in truth it moves once, inside frame 6
    using eval::test::constant;
    eval::test::Package p;
    p.t().root = p.frames(70);
    p.camera();
    const auto mesh = p.mesh(0), other = p.mesh(0);
    p.base(other, PropertyId::Translation, constant({0, 2, 0}));
    const auto at = p.b.constant(6.25 * double(p.frame) / double(eval::kFlicksPerSecond));
    p.base(mesh, PropertyId::Translation,
           eval::test::expr({eval::select(eval::lt(p.b.time(), at), p.b.constant(0), p.b.constant(1)).id, p.b.constant(0).id,
                             p.b.constant(0).id}));
    auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    opened = scene::OpenedScene::open(std::move(package->file), diag);
    ASSERT_TRUE(opened) << eval::test::messages(diag);
    workers = std::make_shared<SceneWorkers>(opened);
  }
  ASSERT_EQ(opened->duration(), 70);
  auto device = gpu::trace::TraceDevice::running(cls);
  auto store = std::make_shared<FixedStore>(*device);
  const auto lengths = [&](std::vector<std::int64_t> frames, std::span<const ir::Hash> keys = {}, bool ids = false) {
    PackageSource source(workers, frames, registry, preset, store, {{graph::OutputKind::Rgba8}, false, ids},
                         ViewBounds::Whole, Positions::Runs, keys);
    const auto count = source.positions();
    std::vector<std::int64_t> first;  // of each position, its first frame
    for (std::uint32_t p = 0, at = 0; p < count; at += source.frames(0, p++)) first.push_back(frames[at]);
    std::vector<char> repeats(count), again(count);
    const auto ask = [&](std::uint32_t p, std::vector<char>& into) {
      const auto d = source.describe(0, p);
      into[p] = d->repeats;
      EXPECT_EQ(d->graph != nullptr, !d->repeats && d->refusal.empty()) << "position " << p;
      if (d->graph) EXPECT_EQ(d->context->description->digest, scene::Worker(opened).describe_oracle(first[p], 2)->digest);
    };
    // From several threads at once, each starting from the end and leaving the others' positions out.
    std::vector<std::future<void>> threads;
    for (std::uint32_t t = 0; t < 3; ++t)
      threads.push_back(std::async(std::launch::async, [&, t] {
        for (std::uint32_t p = count; p-- > 0;)
          if (p % 3 == t) ask(p, repeats);
      }));
    for (auto& t : threads) t.get();
    for (std::uint32_t p = 0; p < count; ++p) ask(p, again);
    EXPECT_EQ(repeats, again);
    std::vector<std::uint32_t> out;
    for (std::uint32_t p = 0; p < count; ++p)
      if (repeats[p])
        out.back() += source.frames(0, p);
      else
        out.push_back(source.frames(0, p));
    EXPECT_EQ(source.drawn(), out.size());
    return out;
  };
  using Lengths = std::vector<std::uint32_t>;
  std::vector<std::int64_t> all(70);
  std::iota(all.begin(), all.end(), 0);
  EXPECT_EQ(opened->runs(0, 70, 2).size(), 70u);
  EXPECT_EQ(lengths(all), (Lengths{6, 1, 57, 6})) << "its two shutter steps make frame 6 one of its own; 64 is always drawn";
  // Only frames that follow one another meet: neither equal ones apart, nor one outside the scene.
  EXPECT_EQ(lengths({3}), (Lengths{1}));
  EXPECT_EQ(lengths({3, 1, 2, 2, 8, 68, 69, 70}), (Lengths{1, 2, 1, 1, 2, 1}));
  // The caller's keys stand in for the scene's: here they say that only frames 2 and 3 are equal.
  std::vector<ir::Hash> keys;
  for (std::uint8_t k : {0, 1, 2, 2, 4, 5}) keys.push_back(ir::blake3({&k, 1}));
  EXPECT_EQ(lengths({0, 1, 2, 3, 4, 5}, keys), (Lengths{1, 1, 2, 1, 1}));
  keys.assign(4, keys[0]);
  EXPECT_EQ(lengths({2, 3, 7, 8}, keys), (Lengths{2, 2}));
  EXPECT_EQ(lengths({69, 70, 71, -1}, keys), (Lengths{1, 1, 1, 1})) << "each refused by its own name";
  EXPECT_EQ(lengths({2, 3, 7, 8}, keys, true), (Lengths{1, 1, 1, 1})) << "keys say nothing of the entity ids";
  EXPECT_EQ(lengths(all, {}, true).size(), 70u);
  EXPECT_THROW(lengths({2, 3}, keys), std::invalid_argument);
}

TEST_F(PackageTest, SequentialHandoffBetweenThreadsAndJobsPreservesFrameValues) {
  std::weak_ptr<const scene::OpenedScene> lifetime = opened;
  auto device = gpu::trace::TraceDevice::running(cls);
  auto store = std::make_shared<FixedStore>(*device);
  {
    // Only one N1 call is ever live: force the warm worker to move
    // from this thread to the other and back, with a backwards seek.
    PackageSource a(workers, {7, 9}, registry, preset, store);
    PackageSource b(workers, {2}, registry, preset, store);
    auto before = a.describe(0, 0);
    ASSERT_TRUE(before->refusal.empty()) << before->refusal;
    store->seal();
    auto between = std::async(std::launch::async, [&] { return b.describe(0, 0); }).get();
    auto after = a.describe(0, 1);
    ASSERT_TRUE(between->refusal.empty()) << between->refusal;
    ASSERT_TRUE(after->refusal.empty()) << after->refusal;
    scene::Worker oracle(opened);
    EXPECT_EQ(before->context->description->digest, oracle.describe_oracle(7, 2)->digest);
    EXPECT_EQ(between->context->description->digest, oracle.describe_oracle(2, 2)->digest);
    EXPECT_EQ(after->context->description->digest, oracle.describe_oracle(9, 2)->digest);
  }
  opened.reset();
  workers.reset();
  EXPECT_TRUE(lifetime.expired());
}

TEST_F(PackageTest, RefusesBadPositionOrMeshInsteadOfDroppingTheDraw) {
  gpu::DeviceOptions options;
  options.budgets.resident = 1;
  auto device = gpu::trace::TraceDevice::running(cls, options);
  auto store = std::make_shared<FixedStore>(*device);
  PackageSource source(workers, {2, -1, opened->duration()}, registry, preset, store);
  for (auto pos : {1u, 2u}) EXPECT_TRUE(source.describe(0, pos)->refusal.contains("duration"));
  EXPECT_TRUE(source.describe(0, 3)->refusal.contains("position"));
  EXPECT_TRUE(source.describe(1, 0)->refusal.contains("stream"));
  const auto refusal = source.describe(0, 0)->refusal;
  EXPECT_TRUE(refusal.contains(device->residentBudget().name())) << refusal;
  EXPECT_TRUE(refusal.contains("view3d.mesh") && refusal.contains("entity")) << refusal;
  EXPECT_EQ(device->residentBudget().used(), 0u);
}

// A 2D shot needs nothing resident. The same picture at another frame is the same graph, so its overlay is
// already published; each frame still carries its own data, made but not built until the node asks.
TEST_F(PackageTest, TwoDimensionalFramesCarryTheirOverlaySections) {
  using eval::test::constant;
  eval::test::Package p;
  const auto span = p.frames(10);
  p.t().root = span;
  p.path(0, eval::test::unit_square());
  p.tween(p.path(0, eval::test::unit_square()), schema::PropertyId::Translation, p.frames(5), constant({0, 0, 0}),
          constant({3, 0, 0}));
  auto package = eval::test::build(p);
  ASSERT_TRUE(package);
  ir::Diagnostics diag;
  auto flat = scene::OpenedScene::open(std::move(package->file), diag);
  ASSERT_TRUE(flat) << eval::test::messages(diag);
  auto device = gpu::trace::TraceDevice::running(cls);
  auto store = std::make_shared<FixedStore>(*device);
  store->seal();
  PackageSource source(std::make_shared<SceneWorkers>(flat), {1, 7, 8}, registry, preset, store,
                       {{graph::OutputKind::Rgba8}, false, false}, ViewBounds::Whole, Positions::Frames);
  const auto moving = source.describe(0, 0), held = source.describe(0, 1), again = source.describe(0, 2);
  for (const auto& frame : {moving, held, again}) {
    ASSERT_TRUE(frame->refusal.empty()) << frame->refusal;
    const auto& data = frame->context->producers;
    EXPECT_FALSE(data.view);
    ASSERT_TRUE(data.overlay);
    EXPECT_GE(data.overlay->sections(), 1u);
    for (const auto& step : frame->context->description->overlay) EXPECT_FALSE(data.overlay->find(step->hash));
  }
  EXPECT_NE(moving->frameKey, held->frameKey);
  EXPECT_EQ(held->frameKey, again->frameKey);
  EXPECT_NE(held->context->producers.overlay, again->context->producers.overlay);
}

TEST_F(PackageTest, RefusesAResolvedOutputTransformTheEncoderCannotWrite) {
  auto device = gpu::trace::TraceDevice::running(cls);
  auto store = std::make_shared<FixedStore>(*device);
  auto input = graph::builtin_preset("preview", *registry).value();
  input.settings->output_transform = "Rec.709";
  auto resolved = graph::resolve_preset(input, *registry, cls, device->facts());
  ASSERT_TRUE(resolved);
  PackageSource source(workers, {0}, registry, std::make_shared<const graph::ResolvedPreset>(std::move(*resolved)),
                       store);
  auto frame = source.describe(0, 0);
  EXPECT_TRUE(frame->refusal.contains("Rec.709")) << frame->refusal;
  EXPECT_EQ(device->residentBudget().used(), 0u);
}

// The fold a job at eight steps takes on each class. The trace device draws nothing, so how the job ends isn't asked.
TEST_F(PackageTest, AnAppleJobKeepsTheFoldOfOneView) {
  for (const auto& [c, fold] : {std::pair{gpu::DeviceClass::VulkanCore, "motion.composite.views8"},
                                std::pair{gpu::DeviceClass::AppleTile, "motion.composite"}}) {
    SCOPED_TRACE(gpu::className(c));
    auto device = gpu::trace::TraceDevice::running(c);
    std::string why;
    loop::EngineJob job;
    job.registry = registry_for(c);
    ASSERT_TRUE(job.registry);
    auto input = graph::builtin_preset("preview", *job.registry).value();
    input.settings->shutter_steps = 8;
    auto resolved = graph::resolve_preset(input, *job.registry, c, device->facts(), &why);
    ASSERT_TRUE(resolved) << why;
    job.preset = std::make_shared<const graph::ResolvedPreset>(std::move(*resolved));
    job.pipelines = graph::Pipelines::warm(*job.registry, *device, nullptr, &why);
    ASSERT_TRUE(job.pipelines) << why;
    auto store = std::make_shared<FixedStore>(*device);
    job.source = std::make_shared<PackageSource>(workers, std::vector<std::int64_t>{1}, job.registry, job.preset, store);
    ASSERT_TRUE(job.source->describe(0, 0)->refusal.empty());
    store->seal();
    media::LoopRawSinkOptions raw;
    raw.format.width = input.settings->output_width;
    raw.format.height = input.settings->output_height;
    raw.deliver = [](std::uint32_t, auto) { return true; };
    job.sinks.push_back(media::createLoopRawSink(raw, &why));
    ASSERT_TRUE(job.sinks.front()) << why;
    job.spec.id = 1;
    job.spec.streams.push_back({1, 0});
    std::mutex m;
    std::set<std::string> folds;
    loop::EngineOptions options;
    options.onInstance = [&](loop::JobId, std::uint32_t, bool, const graph::Instance& i) {
      std::lock_guard l(m);
      for (const auto& w : i.works)
        if (w.implementation.starts_with("motion.composite")) folds.insert(w.implementation);
    };
    loop::Engine engine(*device, options);
    engine.add(std::move(job));
    ASSERT_TRUE(engine.settle(std::chrono::seconds(30)));
    EXPECT_EQ(folds, std::set<std::string>{fold}) << engine.failureText(1);
  }
}

}  // namespace
}  // namespace palladion::render::source::test
