#include <stdlib.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <future>
#include <mutex>
#include <numeric>
#include <random>
#include <set>
#include <gtest/gtest.h>
#include <string>
#include <vector>

#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/key.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/exprnodes/node.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/loop/tally_view.h"
#include "palladion/render/overlay2d/frame_data.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/view.h"
#include "scene_build.h"

namespace palladion::render::source::test {
namespace {

class PackageTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ::unsetenv("PALLADION_LOAD_CEILING");  // as the loop's tests do (their no_load_guard.h)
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
    registry = make_registry(cls);
    auto input = graph::builtin_preset("preview", *registry).value();
    input.settings->shutter_steps = 2;
    auto resolved = graph::resolve_preset(input, *registry, cls, gpu::trace::factsFor(cls));
    ASSERT_TRUE(resolved);
    preset = std::make_shared<const graph::ResolvedPreset>(std::move(*resolved));
  }

  static constexpr auto cls = gpu::DeviceClass::VulkanCore;
  std::shared_ptr<const scene::OpenedScene> opened;
  std::shared_ptr<SceneWorkers> workers;
  std::shared_ptr<const graph::RegistrySnapshot> registry;
  std::shared_ptr<const graph::ResolvedPreset> preset;
};

TEST_F(PackageTest, ArbitraryPositionsAndRepeatedFramesKeepTheirOwnValuesAndPins) {
  auto device = gpu::trace::TraceDevice::running(cls);
  loop::Engine engine(*device, {});
  auto store = engine.residents();
  auto source = std::make_unique<PackageSource>(workers, std::vector<std::int64_t>{8, 1, 8}, registry, preset, store);
  auto first = source->describe(0, 0);
  ASSERT_TRUE(first->refusal.empty()) << first->refusal;
  auto earlier = std::async(std::launch::async, [&] { return source->describe(0, 1); });
  auto again = source->describe(0, 2);
  auto other = earlier.get();
  ASSERT_TRUE(again->refusal.empty()) << again->refusal;
  ASSERT_TRUE(other->refusal.empty()) << other->refusal;
  EXPECT_EQ(first->frameKey, again->frameKey);
  EXPECT_NE(first->frameKey, other->frameKey);
  EXPECT_EQ(graph::frame_key(*first->graph), graph::frame_key(*again->graph));
  ASSERT_TRUE(first->residents);
  EXPECT_EQ(first->residents, other->residents) << "frames of the same meshes read one set";
  EXPECT_EQ(other->context->description->digest, scene::Worker(opened).describe_oracle(1, {2})->digest);
  EXPECT_EQ(first->context->description->digest, scene::Worker(opened).describe_oracle(8, {2})->digest);

  source.reset();
  workers.reset();
  opened.reset();
  store.reset();
  first.reset();
  other.reset();
  auto& ctx = *again->context;
  const auto& mesh = ctx.producers.view->mesh(0);
  EXPECT_EQ(mesh.index_count, 3u);
  const ir::Hash content = again->residents->key(mesh.place).content;
  EXPECT_EQ(ir::blake3(ctx.resources(content)), content);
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
  loop::Engine engine(*device, {});
  auto store = engine.residents();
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
      EXPECT_EQ(run->context->description->digest, scene::Worker(opened).describe_oracle(at, {2})->digest) << "frame " << at;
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

// The engine loads what a frame reads before it draws it, and once for all jobs; a frame whose meshes never fit ends its job
// by their name. The trace device draws nothing, so how a job that draws ends isn't asked.
TEST_F(PackageTest, TheEngineLoadsAFramesMeshesOnceOrSaysWhatTheyTake) {
  ASSERT_EQ(opened->meshes().size(), 1u);
  for (const bool fits : {true, false}) {
    gpu::DeviceOptions budgets;
    if (!fits) budgets.budgets.resident = 64;  // the triangle takes 84 bytes
    auto device = gpu::trace::TraceDevice::running(cls, budgets);
    std::string why;
    const auto pipelines = graph::Pipelines::warm(*registry, *device, nullptr, &why);
    ASSERT_TRUE(pipelines) << why;
    loop::Engine engine(*device, {});
    for (loop::JobId id = 1; id <= 2; ++id) {
      loop::EngineJob job;
      job.registry = registry;
      job.preset = preset;
      job.pipelines = pipelines;
      const auto source = std::make_shared<PackageSource>(workers, std::vector<std::int64_t>{4}, registry, preset, engine.residents());
      const auto described = source->describe(0, 0);
      ASSERT_EQ(described->refusal, "");
      ASSERT_TRUE(described->residents);
      EXPECT_EQ(described->residents->size(), 1u);
      EXPECT_EQ(device->residentBudget().used() > 0, id > 1 && fits) << "a description loaded something";
      job.source = source;
      media::LoopRawSinkOptions raw;
      raw.format.width = preset->table.settings->output_width;
      raw.format.height = preset->table.settings->output_height;
      raw.deliver = [](std::uint32_t, auto) { return true; };
      job.sinks.push_back(media::createLoopRawSink(raw, &why));
      ASSERT_TRUE(job.sinks.front()) << why;
      job.spec.id = id;
      job.spec.streams.push_back({1, 0});
      engine.add(std::move(job));
      ASSERT_TRUE(engine.settle(std::chrono::seconds(30)));
      const std::string text = engine.failureText(id);
      if (!fits) {
        EXPECT_EQ(engine.failure(id), loop::Failure::Impossible);
        EXPECT_TRUE(text.contains("(scene frame ") && text.contains("over the resident limit of 64") &&
                    text.contains("view3d.mesh.packed " + opened->meshes()[0].hex() + " of 84 bytes")) << text;
      }
    }
    engine.read([&](const loop::Core& c) { EXPECT_EQ(counters(c).rangeLoads, fits ? 1u : 0u); });
  }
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
  loop::Engine engine(*device, {});
  auto store = engine.residents();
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

TEST_F(PackageTest, AnotherAngleIsAnotherPictureOnlyWhereSomethingMoves) {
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
  loop::Engine engine(*device, {});
  auto store = engine.residents();
  std::vector<std::int64_t> all(10);
  std::iota(all.begin(), all.end(), 0);
  const auto at = [&](std::uint32_t angle) {
    auto input = graph::builtin_preset("preview", *registry).value();
    input.settings->shutter_steps = 4;
    input.settings->shutter_angle = angle;
    auto resolved = graph::resolve_preset(input, *registry, cls, gpu::trace::factsFor(cls));
    return PackageSource(workers, all, registry, std::make_shared<const graph::ResolvedPreset>(std::move(*resolved)), store);
  };
  PackageSource whole = at(360), quarter = at(90);
  ASSERT_EQ(whole.positions(), 5u);
  ASSERT_EQ(quarter.positions(), 5u);
  for (std::uint32_t p = 0; p < 5; ++p) {
    const auto digest = quarter.describe(0, p)->context->description->digest;
    EXPECT_EQ(digest, scene::Worker(opened).describe_oracle(p, {4, 90})->digest) << p;
    EXPECT_EQ(digest == whole.describe(0, p)->context->description->digest, p == 4) << p;
  }
}

TEST_F(PackageTest, SequentialHandoffBetweenThreadsAndJobsPreservesFrameValues) {
  std::weak_ptr<const scene::OpenedScene> lifetime = opened;
  auto device = gpu::trace::TraceDevice::running(cls);
  loop::Engine engine(*device, {});
  auto store = engine.residents();
  {
    // Only one N1 call is ever live: force the warm worker to move
    // from this thread to the other and back, with a backwards seek.
    PackageSource a(workers, {7, 9}, registry, preset, store);
    PackageSource b(workers, {2}, registry, preset, store);
    auto before = a.describe(0, 0);
    ASSERT_TRUE(before->refusal.empty()) << before->refusal;
      auto between = std::async(std::launch::async, [&] { return b.describe(0, 0); }).get();
    auto after = a.describe(0, 1);
    ASSERT_TRUE(between->refusal.empty()) << between->refusal;
    ASSERT_TRUE(after->refusal.empty()) << after->refusal;
    scene::Worker oracle(opened);
    EXPECT_EQ(before->context->description->digest, oracle.describe_oracle(7, {2})->digest);
    EXPECT_EQ(between->context->description->digest, oracle.describe_oracle(2, {2})->digest);
    EXPECT_EQ(after->context->description->digest, oracle.describe_oracle(9, {2})->digest);
  }
  opened.reset();
  workers.reset();
  EXPECT_TRUE(lifetime.expired());
}

TEST_F(PackageTest, RefusesBadPositionOrMeshInsteadOfDroppingTheDraw) {
  struct Torn final : loop::ResidentStore {
    std::shared_ptr<const loop::ResidentSet> request(const loop::ResidentRequest& r) override {
      throw std::runtime_error("view3d.mesh " + r.contents.at(0).hex() + " is torn");
    }
  };
  PackageSource source(workers, {2, -1, opened->duration()}, registry, preset, std::make_shared<Torn>());
  for (auto pos : {1u, 2u}) EXPECT_TRUE(source.describe(0, pos)->refusal.contains("duration"));
  EXPECT_TRUE(source.describe(0, 3)->refusal.contains("position"));
  EXPECT_TRUE(source.describe(1, 0)->refusal.contains("stream"));
  const auto refusal = source.describe(0, 0)->refusal;
  EXPECT_TRUE(refusal.contains("is torn") && refusal.contains("entity")) << refusal;
}

// Surfaces given as a formula: one node per distinct evaluation, however many draws and shutter steps read it, and the
// scene's formulas lowered once. The trace device runs no shader, but the loop records every pass of the job.
TEST_F(PackageTest, SurfacesGivenAsAFormulaAreEvaluatedOnceAndDrawn) {
  using eval::test::constant;
  eval::test::Package p;
  const auto span = p.frames(10);
  p.t().root = span;
  p.camera();
  const auto u = p.b.param(0), v = p.b.param(1), t = p.b.time();
  const auto moving = p.surface(0, u, v, u * v);
  p.surface(0, u, v, u * v);       // the same evaluation at another place
  p.surface(0, u, v, u * v * t);  // changes inside the shutter
  p.tween(moving, schema::PropertyId::Translation, span, constant({0, 0, 0}), constant({3, 0, 0}));
  auto package = eval::test::build(p);
  ASSERT_TRUE(package);
  ir::Diagnostics diag;
  auto scene = scene::OpenedScene::open(std::move(package->file), diag);
  ASSERT_TRUE(scene) << eval::test::messages(diag);
  EXPECT_EQ(scene->formulas().size(), 2u);
  EXPECT_TRUE(scene->meshes().empty());
  auto device = gpu::trace::TraceDevice::running(cls);
  loop::Engine engine(*device, {});
  auto store = engine.residents();
  const auto shared = std::make_shared<SceneWorkers>(scene);
  ASSERT_EQ(shared->formulas->surfaces().size(), 2u);
  for (const auto& s : shared->formulas->surfaces()) EXPECT_EQ(s.error + s.tape_error, "");
  // Eight steps, one view a fold: the views still take turns with one view's storage, as without surfaces.
  Parts parts;
  parts.reads = regions::ViewReads::ActiveTiles;
  parts.folds = [](graph::Registry& r) { regions::register_composite(r); };
  const auto registry = make_registry(cls, parts);
  auto input = graph::builtin_preset("preview", *registry).value();
  input.settings->shutter_steps = 8;
  auto resolved = graph::resolve_preset(input, *registry, cls, gpu::trace::factsFor(cls));
  ASSERT_TRUE(resolved);
  const auto preset = std::make_shared<const graph::ResolvedPreset>(std::move(*resolved));
  PackageSource source(shared, {2, 3}, registry, preset, store);
  const auto frame = source.describe(0, 0);
  ASSERT_TRUE(frame->refusal.empty()) << frame->refusal;
  std::size_t evaluated = 0, views = 0;
  for (const auto& node : frame->graph->nodes()) {
    evaluated += node.kind->id == exprnodes::kKind;
    if (node.kind->id != "engine.view3d") continue;
    ++views;
    ASSERT_EQ(node.inputs.at(0).size(), 3u);
    EXPECT_EQ(node.inputs[0][0].node, node.inputs[0][1].node);
    EXPECT_NE(node.inputs[0][0].node, node.inputs[0][2].node);
  }
  EXPECT_EQ(evaluated, 2u);
  EXPECT_EQ(views, 8u);
  ASSERT_TRUE(frame->context->producers.expressions);
  EXPECT_EQ(frame->context->producers.expressions->nodes().size(), 2u);
  EXPECT_EQ(frame->context->producers.view->view3d.surfaces.size(), 3u);

  graph::InstanceContext ctx;
  ctx.device = device.get();
  ctx.graph = &*frame->graph;
  ctx.canonical = frame->canonical.get();
  ctx.plan = frame->plan.get();
  ctx.registry = registry;
  ctx.preset = preset.get();
  ctx.frame = frame->context->context();
  ctx.frame_at = [&](std::int32_t) { return ctx.frame; };
  std::string why;
  ctx.pipelines = graph::Pipelines::warm(*registry, *device, nullptr, &why);
  ASSERT_TRUE(ctx.pipelines) << why;
  graph::LocalResolver resolver(*device, device->derivedBudget());
  resolver.policy = [](const graph::ProductRequest&) { return graph::Answer::Keep; };
  ctx.resolver = &resolver;
  const auto made = graph::instantiate(ctx);
  ASSERT_TRUE(made.instance) << made.error;
  std::uint32_t recycled = 0;
  std::string declined;
  for (const auto& unit : made.instance->units) recycled += unit.recycling.views, declined += "[" + unit.recycling.declined + "]";
  EXPECT_EQ(recycled, 8u) << declined;
}

// A `master` preset draws a scene's surfaces with kernels of their own: it is the same preset for every scene, and all
// the other pipelines are shared.
TEST_F(PackageTest, AScenesKernelsJoinTheRegistryUnderOnePreset) {
  auto device = gpu::trace::TraceDevice::running(cls);
  eval::test::Package p;
  p.t().root = p.frames(2);
  p.camera();
  p.surface(0, p.b.param(0), p.b.param(1), p.b.param(0) * p.b.param(1));
  auto package = eval::test::build(p);
  ASSERT_TRUE(package);
  ir::Diagnostics diag;
  const SceneWorkers curved(scene::OpenedScene::open(std::move(package->file), diag));
  const auto plain = add_kernels(*registry, workers->formulas), own = add_kernels(*registry, curved.formulas);
  EXPECT_THROW(make_preset("master-1080p", *registry, *device), std::runtime_error);
  const auto one = make_preset("master-1080p", *plain, *device), other = make_preset("master-1080p", *own, *device);
  EXPECT_EQ(one->key, other->key);
  EXPECT_EQ(other->group(graph::kExprSurface), exprnodes::kKernelGroup);
  EXPECT_EQ(plain->content_hash(), add_kernels(*registry, std::make_shared<const exprnodes::Package>())->content_hash());
  const auto shared = warm_pipelines(*plain, *one, *device), more = warm_pipelines(*own, *other, *device, shared.get());
  EXPECT_GT(more->created(), 0u);
  EXPECT_EQ(more->size(), shared->size() - shared->of(graph::kExprSurface, exprnodes::kKernelImplementation)->size() + more->created());
}

// A scene that reads its clock could change at any frame, so the scene proves none equal; the caller's keys may.
TEST_F(PackageTest, TheCallersKeysJoinWhatTheSceneCannotProve) {
  auto device = gpu::trace::TraceDevice::running(cls);
  loop::Engine engine(*device, {});
  auto store = engine.residents();
  using Lengths = std::vector<std::uint32_t>;
  const auto lengths = [&](std::vector<std::int64_t> frames, const std::vector<int>& keyed, bool ids = false,
                           Positions positions = Positions::Runs) {
    std::vector<ir::Hash> keys;
    for (const int k : keyed) keys.push_back(ir::blake3({reinterpret_cast<const std::uint8_t*>(&k), sizeof k}));
    PackageSource source(workers, std::move(frames), registry, preset, store, {{graph::OutputKind::Rgba8}, false, ids},
                         ViewBounds::Whole, positions, keys);
    Lengths out;
    for (std::uint32_t p = 0; p < source.positions(); ++p) out.push_back(source.frames(0, p));
    return out;
  };
  const std::vector<std::int64_t> six{0, 1, 2, 3, 4, 5};
  EXPECT_EQ(lengths(six, {}), (Lengths{1, 1, 1, 1, 1, 1}));
  EXPECT_EQ(lengths(six, {0, 1, 2, 2, 2, 5}), (Lengths{1, 1, 3, 1}));
  EXPECT_EQ(lengths(six, {0, 1, 2, 2, 2, 5}, true), (Lengths{1, 1, 1, 1, 1, 1})) << "keys say nothing of the entity ids";
  EXPECT_EQ(lengths(six, {0, 1, 2, 2, 2, 5}, false, Positions::Frames), (Lengths{1, 1, 1, 1, 1, 1}));
  EXPECT_EQ(lengths({2, 3, 7, 8}, {0, 0, 0, 0}), (Lengths{2, 2})) << "frames that do not follow one another";
  const std::int64_t end = opened->duration();
  EXPECT_EQ(lengths({end - 1, end, end + 1, -1, 0}, {0, 0, 0, 0, 0}), (Lengths{1, 1, 1, 1, 1})) << "each refused by its own name";
  EXPECT_THROW(lengths({2, 3}, {0}), std::invalid_argument);
}

// A square that moves for five frames in front of one that stays, both filled and stroked.
std::shared_ptr<const scene::OpenedScene> flat_scene(bool over_a_mesh = false) {
  using eval::test::constant;
  using schema::PropertyId;
  eval::test::Package p;
  const auto span = p.frames(10);
  p.t().root = span;
  if (over_a_mesh) p.camera(), p.mesh(0);
  const auto still = p.path(0, eval::test::unit_square()), moving = p.path(0, eval::test::unit_square());
  p.base(still, PropertyId::StrokeWidth, constant({.1}));
  p.base(moving, PropertyId::StrokeWidth, constant({.2}));
  p.tween(moving, PropertyId::Translation, p.frames(5), constant({0, 0, 0}), constant({3, 0, 0}));
  auto package = eval::test::build(p);
  if (!package) return nullptr;
  ir::Diagnostics diag;
  auto opened = scene::OpenedScene::open(std::move(package->file), diag);
  EXPECT_TRUE(opened) << eval::test::messages(diag);
  return opened;
}

// A 2D shot needs nothing resident. The same picture at another frame is the same graph, so its overlay is
// already published; each frame still carries its own data, made but not built until the node asks.
TEST_F(PackageTest, TwoDimensionalFramesCarryTheirOverlaySections) {
  const auto flat = flat_scene();
  ASSERT_TRUE(flat);
  auto device = gpu::trace::TraceDevice::running(cls);
  loop::Engine engine(*device, {});
  auto store = engine.residents();
  PackageSource source(std::make_shared<SceneWorkers>(flat), {1, 7, 8}, registry, preset, store,
                       {{graph::OutputKind::Rgba8}, false, false}, ViewBounds::Whole, Positions::Frames);
  EXPECT_FALSE(source.outlines());
  const auto moving = source.describe(0, 0), held = source.describe(0, 1), again = source.describe(0, 2);
  for (const auto& frame : {moving, held, again}) {
    ASSERT_TRUE(frame->refusal.empty()) << frame->refusal;
    const auto& data = frame->context->producers;
    EXPECT_FALSE(data.view);
    EXPECT_FALSE(data.coverage);
    ASSERT_TRUE(data.overlay);
    EXPECT_GE(data.overlay->sections(), 1u);
    for (const auto& step : frame->context->description->overlay) EXPECT_FALSE(data.overlay->find(step->hash));
  }
  EXPECT_NE(moving->frameKey, held->frameKey);
  EXPECT_EQ(held->frameKey, again->frameKey);
  EXPECT_NE(held->context->producers.overlay, again->context->producers.overlay);
}

// Today's nodes draw the overlay for every caller, and N5's only where they are asked for by name.
TEST_F(PackageTest, TheOverlayIsTodaysUnlessN5sIsAskedForByName) {
  for (const auto c : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) {
    SCOPED_TRACE(gpu::className(c));
    const auto drawn_by = [&](const graph::RegistrySnapshot& r, std::string_view name) {
      std::string why;
      const auto resolved = graph::resolve_preset(graph::builtin_preset(name, r).value(), r, c, gpu::trace::factsFor(c), &why);
      EXPECT_TRUE(resolved) << why;
      return resolved ? std::string(resolved->group(overlay2d::kKind)) : "";
    };
    const auto today = make_registry(c);
    EXPECT_TRUE(today->members(overlay2d::kKind, coverage2d::kGroup).empty());
    const auto kernels = add_kernels(*today, workers->formulas);  // the masters name a scene's own formula kernels
    for (const char* preset : {"preview", "master-1080p", "master-4k"}) EXPECT_EQ(drawn_by(*kernels, preset), overlay2d::kGroup) << preset;
    std::set<ir::Hash> contents{today->content_hash()};
    for (const char* name : {coverage2d::kGroup, coverage2d::kFront, coverage2d::kRecords}) {
      Parts parts;
      parts.overlay = name;
      const auto r = make_registry(c, parts);
      EXPECT_EQ(drawn_by(*r, "preview"), coverage2d::kGroup) << name;
      EXPECT_FALSE(contents.contains(r->content_hash())) << name;
    }
    Parts unknown;
    unknown.overlay = "coverage3d";
    EXPECT_THROW(make_registry(c, unknown), std::runtime_error);
  }
}

// Which rows a picture shows what in, for a sink that leaves out those that did not change.
struct RowsAsked {
  gpu::DeviceClass cls = gpu::DeviceClass::VulkanCore;
  std::string overlay = coverage2d::kGroup;
  std::uint32_t steps = 1;
  bool ids = false;
  Rows rows = Rows::Hashed;
  OverlayStores kept = {};
};
std::vector<std::shared_ptr<const loop::Described>> with_rows(std::shared_ptr<const scene::OpenedScene> scene,
                                                              std::vector<std::int64_t> frames, const RowsAsked& o = {}) {
  Parts parts;
  parts.overlay = o.overlay;
  const auto registry = make_registry(o.cls, parts);
  auto input = graph::builtin_preset("preview", *registry).value();
  input.settings->shutter_steps = o.steps;
  std::string why;
  auto preset = graph::resolve_preset(input, *registry, o.cls, gpu::trace::factsFor(o.cls), &why);
  EXPECT_TRUE(preset) << why;
  std::shared_ptr device = gpu::trace::TraceDevice::running(o.cls);
  const auto engine = std::shared_ptr<loop::Engine>(new loop::Engine(*device, {}), [device](loop::Engine* e) { delete e; });
  auto store = engine->residents();
  const auto count = std::uint32_t(frames.size());
  PackageSource source(std::make_shared<SceneWorkers>(scene), std::move(frames), registry,
                       std::make_shared<const graph::ResolvedPreset>(std::move(*preset)), store,
                       {{graph::OutputKind::Rgba8}, false, o.ids}, ViewBounds::Whole, Positions::Frames, {}, o.rows, o.kept);
  std::vector<std::shared_ptr<const loop::Described>> out;
  for (std::uint32_t pos = 0; pos < count; ++pos) {
    // A frame that holds a mesh needs the engine and the device to let go of it: each keeps them for as long.
    auto frame = source.describe(0, pos);
    const loop::Described* at = frame.get();
    out.emplace_back(at, [engine, frame = std::move(frame)](const loop::Described*) mutable { frame.reset(); });
    EXPECT_TRUE(out.back()->refusal.empty()) << out.back()->refusal;
  }
  return out;
}

TEST_F(PackageTest, RowsThatShowTheSameHaveEqualHashes) {
  const auto flat = flat_scene();
  ASSERT_TRUE(flat);
  const auto frames = with_rows(flat, {1, 2, 7, 8});
  const std::size_t bands = (preset->table.settings->output_height + 15) / 16;
  for (const auto& f : frames) {
    ASSERT_TRUE(f->rows);
    EXPECT_EQ(f->rows->size(), bands);
    // Whole when describe returns, and drawn once: the node finds it.
    EXPECT_TRUE(f->context->producers.coverage->find(f->context->description->overlay[0]->hash));
  }
  EXPECT_EQ(*frames[2]->rows, *frames[3]->rows);
  EXPECT_NE(*frames[0]->rows, *frames[1]->rows);
  // The squares move sideways: above and below them nothing changes.
  EXPECT_EQ(frames[0]->rows->front(), frames[1]->rows->front());
  EXPECT_EQ(frames[0]->rows->back(), frames[1]->rows->back());
  for (const auto& f : with_rows(flat, {1, 7}, {.rows = Rows::None})) {
    EXPECT_FALSE(f->rows);
    EXPECT_FALSE(f->context->producers.coverage->find(f->context->description->overlay[0]->hash));
  }
}

TEST_F(PackageTest, RowsAreGivenOnlyWhereTheOverlayIsAllThatShows) {
  const auto flat = flat_scene();
  ASSERT_TRUE(flat);
  EXPECT_FALSE(with_rows(flat, {1}, {.overlay = "tier0"})[0]->rows);
  EXPECT_FALSE(with_rows(flat, {1}, {.ids = true})[0]->rows);
  const auto blurred = with_rows(flat, {1, 7}, {.steps = 4});
  ASSERT_GT(blurred[0]->context->description->overlay.size(), 1u);
  EXPECT_FALSE(blurred[0]->rows);
  EXPECT_TRUE(blurred[1]->rows);  // nothing moves in it: one step
  EXPECT_FALSE(with_rows(opened, {1})[0]->rows);  // a mesh in view
}

// A disc of so many points, or nothing, over a plain background.
std::shared_ptr<const scene::OpenedScene> disc_scene(std::size_t points, double background) {
  eval::test::Package p;
  p.t().root = p.frames(6);
  p.pkg->composition->background = std::make_unique<schema::Vec3>(background, background, background);
  if (points) {
    std::vector<schema::PathVerb> verbs(points, schema::PathVerb::LineTo);
    verbs[0] = schema::PathVerb::MoveTo;
    verbs.push_back(schema::PathVerb::Close);
    std::vector<double> at;
    for (std::size_t i = 0; i < points; ++i) {
      const double a = 6.283185307 * double(i) / double(points);
      at.push_back(std::cos(a)), at.push_back(std::sin(a));
    }
    p.path(0, eval::test::path_data(verbs, at));
  }
  auto package = eval::test::build(p);
  if (!package) return nullptr;
  ir::Diagnostics diag;
  auto opened = scene::OpenedScene::open(std::move(package->file), diag);
  EXPECT_TRUE(opened) << eval::test::messages(diag);
  return opened;
}

// Where the GPU has a 3D view to draw, or the rows that changed are asked for, the CPU keeps the light steps.
TEST_F(PackageTest, TheGpuDrawsLightStepsWhereNothingElseKeepsItAndNoRowsAreAsked) {
  const auto flat = flat_scene(), over_a_mesh = flat_scene(true);
  ASSERT_TRUE(flat && over_a_mesh);
  const auto light = [&](const std::shared_ptr<const scene::OpenedScene>& scene, Rows rows) {
    const auto f = with_rows(scene, {1}, {.rows = rows})[0];
    EXPECT_TRUE(f->context && f->context->producers.coverage) << f->refusal;
    return f->context && f->context->producers.coverage ? f->context->producers.coverage->light_steps() : coverage2d::LightSteps::Cpu;
  };
  EXPECT_EQ(light(flat, Rows::None), coverage2d::LightSteps::Gpu);
  EXPECT_EQ(light(flat, Rows::Hashed), coverage2d::LightSteps::Cpu);
  EXPECT_EQ(light(over_a_mesh, Rows::None), coverage2d::LightSteps::Cpu);
}

TEST_F(PackageTest, RowsHoldTheBackground) {
  const auto rows = [&](std::size_t points, double background) {
    const auto scene = disc_scene(points, background);
    const auto got = scene ? with_rows(scene, {0})[0]->rows : nullptr;
    EXPECT_TRUE(got);
    return got ? *got : loop::RowHashes{};
  };
  const auto disc = rows(100, .1), other = rows(100, .2), none = rows(0, .1);
  ASSERT_TRUE(disc.size() && disc.size() == other.size() && disc.size() == none.size());
  EXPECT_EQ(none, rows(0, .1));
  for (std::size_t r = 0; r < disc.size(); ++r) {
    EXPECT_NE(disc[r], other[r]) << r;
    EXPECT_NE(disc[r], none[r]) << r;  // a picture without an overlay is no drawn one's equal
  }
}

// Such a step is the front passes' to draw, for the coverage would cost the CPU more: its draws say what the rows show.
// A Mac has no front passes.
TEST_F(PackageTest, RowsOfAStepForTheFrontPassesComeOfItsDraws) {
  const auto few = disc_scene(11'000, .1), many = disc_scene(12'500, .1), other = disc_scene(12'500, .2);
  ASSERT_TRUE(few && many && other);
  const auto drawn = [](const loop::Described& f) {
    return f.context->producers.coverage->find(f.context->description->overlay[0]->hash) != nullptr;
  };
  EXPECT_TRUE(drawn(*with_rows(few, {0})[0]));
  const auto front = with_rows(many, {0, 1});
  EXPECT_FALSE(drawn(*front[0]));
  ASSERT_TRUE(front[0]->rows && front[1]->rows);
  EXPECT_EQ(*front[0]->rows, *front[1]->rows);
  const auto mac = with_rows(many, {0}, {.cls = gpu::DeviceClass::AppleTile})[0], light = with_rows(other, {0})[0];
  EXPECT_TRUE(drawn(*mac));
  ASSERT_TRUE(mac->rows && light->rows && mac->rows->size() == front[0]->rows->size());
  for (std::size_t r = 0; r < mac->rows->size(); ++r) {
    EXPECT_NE((*mac->rows)[r], (*front[0]->rows)[r]) << r;
    EXPECT_NE((*light->rows)[r], (*front[0]->rows)[r]) << r;  // another background
  }
}

// What an edit's first picture finds of the render before it: another package's, whose content is the same but for an
// animation, beside a job that still runs.
TEST_F(PackageTest, SourcesOfSeveralPackagesShareWhatTheCallerKeeps) {
  const auto before = flat_scene(), after = flat_scene();
  ASSERT_TRUE(before && after && before != after);
  const auto kept = OverlayStores::make();
  const auto laid_out = [&](const loop::Described& f) {
    const auto& step = f.context->description->overlay[0]->hash;
    const auto* front = f.context->producers.coverage->front(step, *f.context);
    EXPECT_TRUE(front && front->upload.refusal.empty());
    std::vector<std::byte> bytes(front ? 4 * std::size_t(front->upload.path_words) : 0);
    if (front) coverage2d::bin::write_paths(front->upload, bytes);
    return bytes;
  };
  const RowsAsked with{.kept = kept};
  const auto first = laid_out(*with_rows(before, {1}, with)[0]);
  EXPECT_FALSE(first.empty());
  const auto outlines = kept.outlines->built();
  const auto bytes = kept.paths->bytes();
  EXPECT_EQ(outlines, 2u);
  EXPECT_GT(bytes, 0u);
  std::vector<std::future<std::vector<std::byte>>> jobs;
  for (int i = 0; i < 4; ++i)
    jobs.push_back(std::async(std::launch::async, [&, i] { return laid_out(*with_rows(i % 2 ? before : after, {2 + i}, with)[0]); }));
  for (auto& j : jobs) EXPECT_EQ(j.get(), first);  // the same paths, elsewhere
  EXPECT_EQ(kept.outlines->built(), outlines);
  EXPECT_EQ(kept.paths->bytes(), bytes);
  EXPECT_EQ(laid_out(*with_rows(after, {3})[0]), first);  // and what a source of its own makes
}

// N5's group of the same kind: the source makes that group's data in place of today's, and its frames share the
// strokes' outlines and the tiles of the frame before.
TEST_F(PackageTest, FramesOfTheCoverageGroupShareTheirSourcesStores) {
  Parts parts;
  parts.overlay = coverage2d::kGroup;
  const auto both = make_registry(cls, parts);
  std::string why;
  auto resolved = graph::resolve_preset(graph::builtin_preset("preview", *both).value(), *both, cls, gpu::trace::factsFor(cls), &why);
  ASSERT_TRUE(resolved) << why;
  const auto flat = flat_scene();
  ASSERT_TRUE(flat);
  auto device = gpu::trace::TraceDevice::running(cls);
  loop::Engine engine(*device, {});
  auto store = engine.residents();
  auto source = std::make_unique<PackageSource>(std::make_shared<SceneWorkers>(flat), std::vector<std::int64_t>{1, 2, 3, 7, 8},
                                                both, std::make_shared<const graph::ResolvedPreset>(std::move(*resolved)), store,
                                                graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false}, ViewBounds::Whole,
                                                Positions::Frames);
  const auto outlines = source->outlines();
  ASSERT_TRUE(outlines);
  // Several workers describe at once, and a frame outlives its source.
  std::vector<std::future<std::shared_ptr<const loop::Described>>> asked;
  for (std::uint32_t pos = 0; pos < 5; ++pos)
    asked.push_back(std::async(std::launch::async, [&, pos] { return source->describe(0, pos); }));
  std::vector<std::shared_ptr<const loop::Described>> frames;
  for (auto& f : asked) frames.push_back(f.get());
  source.reset();
  for (std::size_t i = 0; i < frames.size(); ++i) {
    ASSERT_TRUE(frames[i]->refusal.empty()) << frames[i]->refusal;
    const auto& context = *frames[i]->context;
    EXPECT_FALSE(context.producers.overlay);
    ASSERT_TRUE(context.producers.coverage);
    const auto& data = *context.producers.coverage;
    ASSERT_EQ(data.steps(), 1u);
    const auto& step = context.description->overlay[0]->hash;
    EXPECT_FALSE(data.find(step));  // the node's to build
    const auto* built = data.build(step, context);
    ASSERT_TRUE(built && built->drawn) << (built ? built->error : "no step");
    EXPECT_EQ(built->drawn->reused() > 0, i > 0);
  }
  EXPECT_EQ(outlines->built(), 2u);  // one for each stroke, wherever it is
  EXPECT_EQ(frames[3]->frameKey, frames[4]->frameKey);
}

TEST_F(PackageTest, RefusesAResolvedOutputTransformTheEncoderCannotWrite) {
  auto device = gpu::trace::TraceDevice::running(cls);
  loop::Engine engine(*device, {});
  auto store = engine.residents();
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
    job.registry = make_registry(c);
    ASSERT_TRUE(job.registry);
    auto input = graph::builtin_preset("preview", *job.registry).value();
    input.settings->shutter_steps = 8;
    auto resolved = graph::resolve_preset(input, *job.registry, c, device->facts(), &why);
    ASSERT_TRUE(resolved) << why;
    job.preset = std::make_shared<const graph::ResolvedPreset>(std::move(*resolved));
    job.pipelines = graph::Pipelines::warm(*job.registry, *device, nullptr, &why);
    ASSERT_TRUE(job.pipelines) << why;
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
    job.source = std::make_shared<PackageSource>(workers, std::vector<std::int64_t>{1}, job.registry, job.preset, engine.residents());
    engine.add(std::move(job));
    ASSERT_TRUE(engine.settle(std::chrono::seconds(30)));
    EXPECT_EQ(folds, std::set<std::string>{fold}) << engine.failureText(1);
  }
}

TEST(SceneWorkersPick, TheNearestAtOrBelowGoesThenTheNearestAbove) {
  EXPECT_EQ(pick_distance(7, 7), 0u);                   // the frame itself
  EXPECT_LT(pick_distance(6, 7), pick_distance(2, 7));  // nearer below
  EXPECT_LT(pick_distance(0, 7), pick_distance(8, 7));  // below, however far, before above
  EXPECT_LT(pick_distance(9, 7), pick_distance(40, 7));  // nearer above
  EXPECT_LT(pick_distance(1000000, 0), pick_distance(1000001, 0));
}

TEST(SceneWorkersPick, EachFrameHasItsBytesWhicheverIdleWorkerTakesIt) {
  // Four threads describe a film's frames twice over in a shuffled order, so workers jump forward and back by any
  // distance: every frame's digest is the one a fresh worker gives it (the order of the choice is the test above's).
  using eval::test::constant;
  eval::test::Package p;
  const auto span = p.frames(48);
  p.t().root = span;
  p.camera();
  p.tween(p.mesh(0), schema::PropertyId::Translation, span, constant({0, 0, 0}), constant({3, 0, 0}));
  p.tween(p.mesh(0), schema::PropertyId::Scale, span, constant({1, 1, 1}), constant({2, 1, 1}));
  auto package = eval::test::build(p);
  ASSERT_TRUE(package);
  ir::Diagnostics diag;
  const auto opened = scene::OpenedScene::open(std::move(package->file), diag);
  ASSERT_TRUE(opened) << eval::test::messages(diag);
  const eval::Shutter shutter{2};
  const std::int64_t frames = opened->duration();
  std::vector<ir::Hash> want(static_cast<std::size_t>(frames));
  for (std::int64_t f = 0; f < frames; ++f) {
    const auto d = scene::Worker(opened).describe(f, shutter, diag);
    ASSERT_TRUE(d) << eval::test::messages(diag);
    want[std::size_t(f)] = d->digest;
  }
  std::vector<std::int64_t> order;
  for (int lap = 0; lap < 2; ++lap)
    for (std::int64_t f = 0; f < frames; ++f) order.push_back(f);
  std::shuffle(order.begin(), order.end(), std::mt19937(7));
  SceneWorkers workers(opened);
  std::vector<ir::Hash> got(order.size());
  std::atomic<std::size_t> next{0};
  std::vector<std::future<void>> threads;
  for (int k = 0; k < 4; ++k)
    threads.push_back(std::async(std::launch::async, [&] {
      for (std::size_t at; (at = next.fetch_add(1)) < order.size();) {
        ir::Diagnostics x;
        if (const auto d = workers.describe(order[at], shutter, x)) got[at] = d->digest;
      }
    }));
  for (auto& t : threads) t.get();
  for (std::size_t at = 0; at < order.size(); ++at)
    EXPECT_EQ(got[at], want[std::size_t(order[at])]) << "frame " << order[at];
}

}  // namespace
}  // namespace palladion::render::source::test
