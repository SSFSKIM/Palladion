#include <stdlib.h>

#include <atomic>
#include <cmath>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <numbers>
#include <numeric>
#include <set>
#include <gtest/gtest.h>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/key.h"
#include "palladion/graph/neighbours.h"
#include "palladion/ir/footage.h"
#include "palladion/ir/look.h"
#include "palladion/ir/self_check.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/coverage2d/on_processor.h"
#include "palladion/render/exprnodes/kind.h"
#include "palladion/render/exprnodes/node.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/loop/finish.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/loop/tally_view.h"
#include "palladion/render/overlay2d/frame_data.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/sky/mirror.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/glow.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/meter.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/moments.h"
#include "scene_build.h"
#include "shape_build.h"
#include "table_build.h"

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

// The frames of one video, and which of them were asked for.
class Video final : public ir::PictureSource {
 public:
  explicit Video(ir::FootageClip clip) : clip_(std::move(clip)) {}
  std::optional<Extent> extent(const ir::Hash& name) const override {
    return clip_.frame_of(name) ? std::optional(Extent{clip_.width(), clip_.height(), true}) : std::nullopt;
  }
  std::shared_ptr<const std::vector<std::uint8_t>> pixels(const ir::Hash&) const override {
    ++read;
    return std::make_shared<const std::vector<std::uint8_t>>(std::size_t(clip_.width()) * clip_.height() * 4, std::uint8_t(255));
  }
  mutable std::atomic<int> read = 0;

 private:
  const ir::FootageClip clip_;
};

// A video's frames are no resources: they are made when somebody asks for one. What comes between a frame's description and what
// draws it, and hands on more resources than it was given, hands on those that are made too.
TEST(PackageVideo, AFrameKeepsItsVideosPicturesOnAPageAndOnABodyThatIsCutToo) {
  using eval::test::constant;
  using P = schema::PropertyId;
  static constexpr auto cls = gpu::DeviceClass::VulkanCore;
  for (const std::string kind : {"a page", "a body", "a cut body"}) {
    SCOPED_TRACE(kind);
    eval::test::Package p;
    p.t().root = p.frames(10);
    const std::uint32_t shown = p.footage(), video = p.video_paint(shown);
    if (kind == "a page") {
      p.paint_with(p.path(0, eval::test::unit_square()), true, video);
    } else {
      p.camera(), p.light();
      schema::MeshDataT m;  // a cube, by its corners
      for (int k = 0; k < 8; ++k)
        for (int a = 0; a < 3; ++a) m.positions.push_back(k >> a & 1 ? 1.f : -1.f);
      for (int k = 0; k < 8; ++k) m.uvs.push_back(float(k & 1)), m.uvs.push_back(float(k >> 1 & 1));
      m.indices = {0, 2, 3, 0, 3, 1, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4, 2, 6, 7, 2, 7, 3, 0, 4, 6, 0, 6, 2, 1, 3, 7, 1, 7, 5};
      const std::uint32_t body = p.mesh(0);
      flatbuffers::FlatBufferBuilder b;
      b.ForceDefaults(true);
      p.resources.back() = eval::test::finish(b, schema::MeshData::Pack(b, &m));
      p.base(body, P::Translation, constant({0, 0, -8}));
      auto& surface = *p.pkg->composition->nodes[body]->kind.AsSurface();
      surface.body = true;
      auto map = std::make_unique<schema::SurfaceMapT>();
      map->kind = schema::SurfaceMapKind::Color;
      map->paint = std::make_unique<schema::PaintUseT>();
      map->paint->node = video;
      surface.maps.push_back(std::move(map));
      if (kind == "a cut body") {
        schema::NodeKindUnion k;
        k.Set(schema::CutterT{});
        const std::uint32_t cutter = p.add(std::move(k), 0, "HalfSpace");
        p.base(cutter, P::Translation, constant({0, 0, -8}));
        p.pkg->composition->nodes[body]->cut_by = {cutter};
      }
    }
    auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    const auto scene = scene::OpenedScene::open(std::move(package->file), diag);
    ASSERT_TRUE(scene) << eval::test::messages(diag);
    const auto* footage = scene->container().package()->composition()->nodes()->Get(shown)->kind_as_Footage();
    ASSERT_TRUE(footage);
    const auto clip = ir::footage_of(*scene->container().package(), *footage);
    ASSERT_TRUE(clip);
    const auto source = std::make_shared<const Video>(*clip);
    const auto workers = std::make_shared<SceneWorkers>(scene, Brought{}, "", SceneWorkers::Ahead{}, source);
    Parts parts;
    parts.overlay = coverage2d::kGroup;
    const auto registry = make_registry(cls, parts);
    auto resolved = graph::resolve_preset(graph::builtin_preset("preview", *registry).value(), *registry, cls, gpu::trace::factsFor(cls));
    ASSERT_TRUE(resolved);
    auto device = gpu::trace::TraceDevice::running(cls);
    loop::Engine engine(*device, {});
    PackageSource frames(workers, {3}, registry, std::make_shared<const graph::ResolvedPreset>(std::move(*resolved)), engine.residents());
    const auto frame = frames.describe(0, 0);
    ASSERT_TRUE(frame->refusal.empty()) << frame->refusal;
    const auto& made = frame->contexts.at(0)->resources;
    const auto extent = made.made(clip->picture(clip->frame_at(3 / 60.0)));
    ASSERT_TRUE(extent) << "the frame has lost its video";
    EXPECT_EQ(extent->width, clip->width());
    EXPECT_FALSE(made.made(clip->name)) << "what is no frame of it";
    // The cut face has the mean colour of what its body wears.
    EXPECT_EQ(source->read > 0, kind == "a cut body");
  }
}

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
  EXPECT_EQ(other->contexts[0]->description->digest, scene::Worker(opened).describe_oracle(1, {2})->digest);
  EXPECT_EQ(first->contexts[0]->description->digest, scene::Worker(opened).describe_oracle(8, {2})->digest);

  source.reset();
  workers.reset();
  opened.reset();
  store.reset();
  first.reset();
  other.reset();
  auto& ctx = *again->contexts[0];
  const auto& mesh = ctx.producers.view->mesh(0);
  EXPECT_EQ(mesh.index_count, 3u);
  const ir::Hash content = again->residents->key(mesh.place).content;
  EXPECT_EQ(ir::blake3(ctx.resources(content)), content);
  EXPECT_EQ(ctx.producers.view->source, ctx.description);
  EXPECT_EQ(ctx.steps(), 2u);
  EXPECT_TRUE(ctx.single_run());  // no moving overlay, so not the general fold's larger record
  EXPECT_EQ(ctx.run_bytes(), 32u * ctx.width() * ctx.height());
}

TEST(PackageRegistry, EveryPartIsRegisteredBesideTheOthers) {
  for (const gpu::DeviceClass c : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile})
    for (const char* overlay : {"tier0", "coverage2d"})
      for (const bool lit : {false, true}) {
        Parts parts;
        parts.overlay = overlay, parts.lit = parts.cards = lit, parts.two_views = c == gpu::DeviceClass::VulkanCore;
        // With and without rays; and what a finish and a film's shutter add to it.
        for (const bool rays : {false, true}) {
          parts.rays = rays;
          std::shared_ptr<const graph::RegistrySnapshot> made;
          EXPECT_NO_THROW(EXPECT_TRUE(made = make_registry(c, parts))) << overlay << ", lit " << lit << ", rays " << rays;
          if (made) EXPECT_NO_THROW(EXPECT_TRUE(add_finish(*made))) << overlay << ", lit " << lit << ", rays " << rays;
        }
      }
}

// Parts::mirrors: without, what is polished has no node that finds the things beside it, as on a Mac, and nothing else goes.
TEST(PackageRegistry, WhatIsMirroredMayBeLeftOut) {
  Parts parts{.rays = true};
  const auto whole = make_registry(gpu::DeviceClass::VulkanCore, parts), mac = make_registry(gpu::DeviceClass::AppleTile, parts);
  parts.mirrors = false;
  const auto without = make_registry(gpu::DeviceClass::VulkanCore, parts), mac_without = make_registry(gpu::DeviceClass::AppleTile, parts);
  EXPECT_NE(whole->kind(sky::kSkyMirror), nullptr);
  EXPECT_EQ(mac->kind(sky::kSkyMirror), nullptr);
  EXPECT_NE(whole->content_hash(), without->content_hash());
  EXPECT_EQ(mac->content_hash(), mac_without->content_hash());
  for (const auto& registry : {without, add_layers(*without), add_two_views(*without), add_world(*without), add_all_light(*without)}) {
    ASSERT_TRUE(registry);
    EXPECT_EQ(registry->kind(sky::kSkyMirror), nullptr);
    EXPECT_NE(registry->kind(sky::kSkyLight), nullptr);
  }
}

// What the closed-form fixtures rest on (closedform.cpp): a frame given as a snapshot, with no package, is made as the
// package's own frame is. A snapshot holds its 3D draws as the camera sees them and not where the camera stands
// (Scene3::origin), so what it gives is another description of the same picture, under a key of its own.
TEST_F(PackageTest, AFrameGivenAsASnapshotIsMadeAsThePackagesIs) {
  auto device = gpu::trace::TraceDevice::running(cls);
  loop::Engine engine(*device, {});
  PackageSource source(workers, {4}, registry, preset, engine.residents());
  const auto own = source.describe(0, 0);
  ASSERT_TRUE(own->refusal.empty()) << own->refusal;
  const auto snapshot = scene::to_snapshot(*own->contexts[0]->description);
  const FrameMaker maker(registry, preset, engine.residents(), {{graph::OutputKind::Rgba8}, false, false});
  const auto given = maker.make("a snapshot", [&](ir::Diagnostics& d, std::span<const ir::Hash>) { return scene::describe_snapshot(snapshot, d); },
                                own->contexts[0]->resources, workers->brought);
  ASSERT_TRUE(given->refusal.empty()) << given->refusal;
  EXPECT_EQ(given->name, "a snapshot");
  EXPECT_EQ(scene::to_snapshot(*given->contexts[0]->description), snapshot);
  const auto same = maker.make("the package's description", [&](ir::Diagnostics&, std::span<const ir::Hash>) { return own->contexts[0]->description; },
                               own->contexts[0]->resources, workers->brought);
  ASSERT_TRUE(same->refusal.empty()) << same->refusal;
  EXPECT_EQ(same->frameKey, own->frameKey);
  EXPECT_EQ(graph::frame_key(*same->graph), graph::frame_key(*own->graph));
  EXPECT_EQ(given->residents, own->residents);
  const auto broken = maker.make("half of one", [&](ir::Diagnostics& d, std::span<const ir::Hash>) {
    return scene::describe_snapshot(std::span(snapshot).first(snapshot.size() / 2), d);
  }, {}, workers->brought);
  EXPECT_TRUE(broken->refusal.starts_with("half of one: frame description failed") && broken->refusal.contains("SNAPSHOT_INVALID"))
      << broken->refusal;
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
      EXPECT_EQ(run->contexts[0]->description->digest, scene::Worker(opened).describe_oracle(at, {2})->digest) << "frame " << at;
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
    const auto digest = quarter.describe(0, p)->contexts[0]->description->digest;
    EXPECT_EQ(digest, scene::Worker(opened).describe_oracle(p, {4, 90})->digest) << p;
    EXPECT_EQ(digest == whole.describe(0, p)->contexts[0]->description->digest, p == 4) << p;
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
    EXPECT_EQ(before->contexts[0]->description->digest, oracle.describe_oracle(7, {2})->digest);
    EXPECT_EQ(between->contexts[0]->description->digest, oracle.describe_oracle(2, {2})->digest);
    EXPECT_EQ(after->contexts[0]->description->digest, oracle.describe_oracle(9, {2})->digest);
  }
  opened.reset();
  workers.reset();
  EXPECT_TRUE(lifetime.expired());
}

TEST_F(PackageTest, RefusesBadPositionOrMeshInsteadOfDroppingTheDraw) {
  struct Torn final : loop::ResidentStore {
    std::shared_ptr<const loop::ResidentSet> request(std::span<const loop::ResidentRequest> r) override {
      throw std::runtime_error("view3d.mesh " + r[0].contents.at(0).hex() + " is torn");
    }
    std::uint64_t sampler(const gpu::SamplerDesc&) const override { return 0; }
  };
  PackageSource source(workers, {2, -1, opened->duration()}, registry, preset, std::make_shared<Torn>());
  for (auto pos : {1u, 2u}) EXPECT_TRUE(source.describe(0, pos)->refusal.contains("duration"));
  EXPECT_TRUE(source.describe(0, 3)->refusal.contains("position"));
  EXPECT_TRUE(source.describe(1, 0)->refusal.contains("stream"));
  const auto refusal = source.describe(0, 0)->refusal;
  EXPECT_TRUE(refusal.contains("is torn") && refusal.contains("entity")) << refusal;
}

// Surfaces given as a formula: one node for those that hold still and one for those that change, however many draws and
// shutter steps read them, and the scene's formulas lowered once. The trace device runs no shader, but the loop records
// every pass of the job.
TEST_F(PackageTest, SurfacesGivenAsAFormulaAreEvaluatedOnceAndDrawn) {
  using eval::test::constant;
  eval::test::Package p;
  const auto span = p.frames(10);
  p.t().root = span;
  p.camera();
  const auto u = p.b.param(0), v = p.b.param(1), t = p.b.time();
  const auto moving = p.surface(0, u, v, u * v);
  p.surface(0, u, v, u * v);      // the same surface at another place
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
  ASSERT_EQ(shared->brought.formulas->surfaces().size(), 2u);
  for (const auto& s : shared->brought.formulas->surfaces()) EXPECT_EQ(s.error + s.tape_error, "");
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
    ASSERT_EQ(node.inputs.at(0).size(), 2u);
    EXPECT_NE(node.inputs[0][0].node, node.inputs[0][1].node);
  }
  EXPECT_EQ(evaluated, 2u);
  EXPECT_EQ(views, 8u);
  ASSERT_TRUE(frame->contexts[0]->producers.expressions);
  EXPECT_EQ(frame->contexts[0]->producers.expressions->groups().size(), 2u);
  EXPECT_EQ(frame->contexts[0]->producers.view->view3d.list->surfaces.size(), 3u);
  EXPECT_EQ(frame->contexts[0]->producers.view->view3d.list->surface_groups, 2u);

  graph::InstanceContext ctx;
  ctx.device = device.get();
  ctx.graph = &*frame->graph;
  ctx.canonical = frame->canonical.get();
  ctx.plan = frame->plan.get();
  ctx.registry = registry;
  ctx.preset = preset.get();
  ctx.frame = frame->contexts[0]->context();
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

// Frame 0's refusal, and the kinds of its graph's nodes, by a source on a device with rays or without.
std::pair<std::string, std::set<std::string>> graph_of(eval::test::Package& p, gpu::DeviceClass c, bool rays,
                                                       const std::function<void(schema::PresetT&)>& change = {}) {
  p.t().root = p.frames(1);
  auto package = eval::test::build(p);
  if (!package) return {"no package", {}};
  ir::Diagnostics diag;
  const auto shared = std::make_shared<SceneWorkers>(scene::OpenedScene::open(std::move(package->file), diag));
  auto device = gpu::trace::TraceDevice::running(c);
  loop::Engine engine(*device, {});
  Parts parts;
  parts.rays = rays;
  const auto registry = make_registry(c, parts);
  auto facts = gpu::trace::factsFor(c);
  facts.rays.enabled = rays;
  std::string why;
  auto input = graph::builtin_preset("preview", *registry).value();
  if (change) change(input);
  auto resolved = graph::resolve_preset(input, *registry, c, facts, &why);
  EXPECT_TRUE(resolved) << why;
  PackageSource source(shared, {0}, registry, std::make_shared<const graph::ResolvedPreset>(std::move(*resolved)), engine.residents());
  const auto frame = source.describe(0, 0);
  std::set<std::string> kinds;
  if (frame->graph)
    for (const auto& node : frame->graph->nodes()) kinds.insert(node.kind->id);
  return {frame->refusal, kinds};
}

// A frame as lit as an author can ask for makes all that it stores in one unit of its own, with one verdict; and how many
// capacities that verdict is on.
TEST_F(PackageTest, AFullyLitFrameHostsWhatItStores) {
  using eval::test::constant;
  using P = schema::PropertyId;
  enum : unsigned { Fades = 1, Glass = 2, Wears = 4, Sun = 8, Panels = 16, Sky = 32, Painted = 64, All = 127 };
  std::size_t most = 0;
  std::string what;
  for (const unsigned has : {unsigned(Panels), unsigned(Fades | Glass | Panels), unsigned(Sun | Panels | Sky), unsigned(All & ~Wears & ~Painted), unsigned(All & ~Painted), unsigned(All)})
    for (const std::uint32_t steps : {1u, 8u})
      for (const bool two : {false, true}) {
        if (two && steps == 1) continue;
        SCOPED_TRACE(::testing::Message() << has << ", " << steps << " steps, " << (two ? "two views" : "one"));
        eval::test::Package p;
        const auto span = p.frames(30);
        p.t().root = span;
        const auto camera = p.camera();
        p.base(camera, P::Translation, constant({0, 0, 9}));
        const auto solid = [&] {
          const auto n = p.mesh(0);
          p.pkg->composition->nodes[n]->domain = schema::RadiometricDomain::SceneReferred;
          return n;
        };
        p.tween(solid(), P::Translation, span, constant({0, 0, 0}), constant({3, 0, 0}));
        if (has & Glass) p.base(solid(), P::Opacity, constant({.1}));
        if (has & Fades) p.tween(solid(), P::Opacity, span, constant({1}), constant({.2}));
        if (has & Wears) {
          const auto n = solid();
          const auto shader = p.shader(schema::ShaderPoint::SurfaceMaterial, "Plain", R"(import palladion.shader;
struct Plain : ISurfaceMaterial {
    struct Params { float3 base; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(p.base, 0.0, 0.5); }
};
)");
          p.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
          p.shader_value(shader, "base", {.5, .4, .3});
        }
        if (has & Painted) {
          const auto n = solid();
          const auto shader = p.shader(schema::ShaderPoint::SurfaceMaterial, "Drawn", R"(import palladion.shader;
struct Drawn : IPaintedSurface {
    struct Params { float3 ink; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(p.ink * light.together.value); }
};
)");
          p.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
          p.shader_value(shader, "ink", {.2, .4, .6});
        }
        const auto light = [&](schema::LightKind kind, P strength, double value) {
          const auto n = p.light(0, kind);
          auto& of = *p.pkg->composition->nodes[n]->kind.AsLight();
          of.casts_shadows = true;
          if (kind == schema::LightKind::Rectangle) of.width = of.height = 1;
          p.base(n, strength, constant({value}));
        };
        if (has & Sun) light(schema::LightKind::Directional, P::Illuminance, 2);
        if (has & Panels) light(schema::LightKind::Rectangle, P::Power, 500), light(schema::LightKind::Rectangle, P::Power, 300);
        if (has & Sky) light(schema::LightKind::Sky, P::Illuminance, 1);
        ir::Diagnostics diag;
        auto package = daemon::jobs::build_package(p.wire(), diag);
        ASSERT_TRUE(package) << eval::test::messages(diag);
        auto opened_here = scene::OpenedScene::open(std::move(package->file), diag);
        ASSERT_TRUE(opened_here) << eval::test::messages(diag);
        const auto shared = std::make_shared<SceneWorkers>(opened_here);
        auto facts = gpu::trace::factsFor(cls);
        facts.rays.enabled = true;
        gpu::DeviceOptions options;
        options.rays = true;
        const auto trace = gpu::trace::TraceDevice::create(cls, facts, options);
        gpu::Device& device = trace->device();
        loop::Engine engine(device, {});
        Parts parts;
        parts.rays = true, parts.two_views = two, parts.overlay = "coverage2d";
        auto registry = make_registry(cls, parts);
        if (shared->brought.shaders) registry = add_shaders(*registry, shared->brought.shaders);
        const auto preset = make_preset("preview", *registry, device, [&](schema::PresetT& t) { t.settings->shutter_steps = steps; });
        PackageSource source(shared, {3}, registry, preset, engine.residents(), graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false, two});
        const auto frame = source.describe(0, 0);
        ASSERT_EQ(frame->refusal, "");
        graph::InstanceContext ctx;
        ctx.device = &device;
        ctx.graph = &*frame->graph;
        ctx.canonical = frame->canonical.get();
        ctx.plan = frame->plan.get();
        ctx.registry = registry;
        ctx.preset = preset.get();
        ctx.frame = frame->contexts[0]->context();
        ctx.frame_at = [&](std::int32_t offset) -> const void* {  // what a package's material mirrors is shared with the frames beside this one
          return frame->neighbours.empty() || !frame->neighbours[0].contains(offset) ? nullptr : frame->neighbours[0].at(offset)->context();
        };
        ctx.node_frame = [&](const ir::Hash& node) -> const void* {
          const auto it = frame->others.find(node);
          return it == frame->others.end() ? nullptr : it->second->context();
        };
        if (!frame->neighbours.empty())  // what its glossy things mirror is told by the frames beside it too
          ctx.frame_at = [&](std::int32_t offset) -> const void* {
            const auto it = frame->neighbours[0].find(offset);
            return it == frame->neighbours[0].end() ? nullptr : it->second->context();
          };
        std::string why;
        ctx.pipelines = graph::Pipelines::warm(*registry, device, nullptr, &why);
        ASSERT_TRUE(ctx.pipelines) << why;
        graph::LocalResolver resolver(device, device.derivedBudget());
        resolver.policy = [](const graph::ProductRequest&) { return graph::Answer::Publish; };
        resolver.own_unit = [](const graph::ProductRequest&) { return false; };
        ctx.resolver = &resolver;
        const auto made = graph::instantiate(ctx);
        ASSERT_TRUE(made.instance) << made.error;
        const auto& i = *made.instance;
        EXPECT_EQ(i.units.size(), 1u);
        for (const graph::Unit& u : i.units)
          for (const graph::JudgedSegment& s : u.judged) {
            std::set<std::uint32_t> caps;
            for (const graph::JudgedSegment& other : u.judged)
              if (other.segment == s.segment) caps.insert(i.works[other.work].capacities.begin(), i.works[other.work].capacities.end());
            if (caps.size() <= most) continue;
            most = caps.size(), what.clear();
            for (const auto c : caps) what += " " + i.capacities[c].kind + "/" + i.capacities[c].role;
          }
        std::printf("a lit frame of %3u at %u steps%s: %zu units, %zu capacities in all", has, steps, two ? " from two views" : "", i.units.size(), i.capacities.size());
        std::uint64_t bytes = 0;
        for (const graph::Unit& u : i.units) bytes += device.frameCharge(u.reservation);
        std::printf(", %.1f MB\n", double(bytes) / 1e6);
        for (const auto& r : i.reports) std::printf("  %s\n", r.c_str());
      }
  std::printf("at most %zu capacities to a judged segment:%s\n", most, what.c_str());
  EXPECT_GT(most, 20u) << "every kind of light was there";
}

// A frame in which only a shader's numbers change within the shutter has its surfaces found once, and what light arrives at them,
// however many steps it is shaded at; a lamp that dims meanwhile arrives anew at each; and where a thing moves each step has its own.
TEST_F(PackageTest, WhatStandsStillIsFoundOnceForEveryStep) {
  using eval::test::constant;
  using P = schema::PropertyId;
  struct Ask { bool paints, dims, moves; int steps, seen, shares; };
  for (const Ask& ask : {Ask{true, false, false, 8, 1, 1}, Ask{true, true, false, 8, 1, 8}, Ask{true, false, true, 8, 8, 8}, Ask{false, false, false, 1, 1, 1}}) {
    SCOPED_TRACE(::testing::Message() << ask.paints << ask.dims << ask.moves);
    eval::test::Package p;
    const auto span = p.frames(30);
    p.t().root = span;
    p.base(p.camera(), P::Translation, constant({0, 0, 9}));
    const auto n = p.mesh(0);
    p.pkg->composition->nodes[n]->domain = schema::RadiometricDomain::SceneReferred;
    if (ask.moves) p.tween(n, P::Translation, span, constant({0, 0, 0}), constant({3, 0, 0}));
    const auto shader = p.shader(schema::ShaderPoint::SurfaceMaterial, "Plain", R"(import palladion.shader;
struct Plain : ISurfaceMaterial {
    struct Params { float base; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(float3(p.base), 0.0, 0.5); }
};
)");
    p.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
    const auto base = p.shader_value(shader, "base", {.5});
    if (ask.paints) {
      p.pkg->composition->nodes[base]->properties.clear();
      const auto zero = p.b.constant(0.);
      p.base(base, P::ShaderElement, eval::test::expr({p.b.time().id, zero.id, zero.id, zero.id}));
    }
    const auto lamp = p.light(0, schema::LightKind::Directional);
    p.pkg->composition->nodes[lamp]->kind.AsLight()->casts_shadows = true;
    if (ask.dims) p.tween(lamp, P::Illuminance, span, constant({2}), constant({1}));
    else p.base(lamp, P::Illuminance, constant({2}));
    ir::Diagnostics diag;
    auto package = daemon::jobs::build_package(p.wire(), diag);
    ASSERT_TRUE(package) << eval::test::messages(diag);
    const auto shared = std::make_shared<SceneWorkers>(scene::OpenedScene::open(std::move(package->file), diag));
    auto facts = gpu::trace::factsFor(gpu::DeviceClass::VulkanCore);
    facts.rays.enabled = true;
    gpu::DeviceOptions options;
    options.rays = true;
    const auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::VulkanCore, facts, options);
    loop::Engine engine(trace->device(), {});
    Parts parts;
    parts.rays = true;
    const auto registry = add_shaders(*make_registry(gpu::DeviceClass::VulkanCore, parts), shared->brought.shaders);
    const auto preset = make_preset("preview", *registry, trace->device(), [&](schema::PresetT& t) { t.settings->shutter_steps = 8; });
    PackageSource source(shared, {3}, registry, preset, engine.residents(), graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false, false});
    const auto frame = source.describe(0, 0);
    ASSERT_EQ(frame->refusal, "");
    std::map<std::string, int> kinds;
    for (const auto& node : frame->graph->nodes()) ++kinds[node.kind->id];
    EXPECT_EQ(scene::placing_steps(*frame->contexts[0]->description), ask.moves ? 8u : 1u);
    EXPECT_EQ(kinds["engine.surfaces"] + kinds["engine.surfaces.drawn"], ask.seen);
    EXPECT_EQ(kinds["engine.lamp_shares"], ask.shares);
    EXPECT_EQ(kinds["engine.materials"], ask.steps);
  }
}

// A lamp that casts puts its shadows into the graph where the device has rays. A Vulkan device without refuses the frame by
// name; a Mac's registry has no such nodes then, and draws the lamp as it did before.
TEST_F(PackageTest, ALampsShadowsAreInTheGraphOfADeviceWithRays) {
  eval::test::Package p;
  p.camera();
  p.mesh(0);
  p.light(0, schema::LightKind::Directional);
  const auto [with, nodes] = graph_of(p, gpu::DeviceClass::VulkanCore, true);
  EXPECT_EQ(with, "");
  for (const char* kind : {"engine.surfaces.drawn", "engine.scene_rays", "engine.lamp_shares", view3d::kLitClean}) EXPECT_TRUE(nodes.contains(kind)) << kind;
  EXPECT_FALSE(nodes.contains("engine.sky_light") || nodes.contains("engine.key_light") || nodes.contains("engine.surfaces.front"));
  const auto [without, unasked] = graph_of(p, gpu::DeviceClass::VulkanCore, false);
  EXPECT_EQ(without, "");
  EXPECT_FALSE(unasked.contains("engine.scene_rays") || unasked.contains("engine.lamp_shares"));
  const auto [too, on_a_mac] = graph_of(p, gpu::DeviceClass::AppleTile, true);  // whose lit view cleans no edges yet, so its raster is of the surfaces alone
  EXPECT_EQ(too, "");
  auto same = nodes;
  same.erase(view3d::kLitClean), same.insert(view3d::kLit), same.erase("engine.surfaces.drawn"), same.insert("engine.surfaces");
  EXPECT_EQ(on_a_mac, same);
  const auto [mac, there] = graph_of(p, gpu::DeviceClass::AppleTile, false);
  EXPECT_EQ(mac, "");
  EXPECT_TRUE(there.contains("engine.view3d") && !there.contains("engine.lit3d"));
}

// A sharp frame's view has its edges cleaned on Vulkan, unless the preset asks for the samples as they are; a Mac's not.
TEST_F(PackageTest, ASharpFramesEdgesAreCleanedOnVulkan) {
  const auto kind_of = [&](gpu::DeviceClass c, bool light, const std::function<void(schema::PresetT&)>& change = {}) {
    eval::test::Package p;
    p.camera();
    p.mesh(0);
    if (light) p.light(0, schema::LightKind::Directional);
    const auto [refusal, kinds] = graph_of(p, c, light, change);
    EXPECT_EQ(refusal, "");
    std::string views;
    for (const char* kind : {"engine.view3d", view3d::kClean, view3d::kLit, view3d::kLitClean})
      if (kinds.contains(kind)) views += std::string(views.empty() ? "" : " ") + kind;
    return views;
  };
  const auto samples = [](schema::PresetT& p) {
    for (auto& line : p.class_preferences)
      if (view3d::cleans(line->node)) line->implementations = {view3d::edge_group(0)};
  };
  const auto left_out = [](schema::PresetT& p) {
    for (auto& line : p.class_preferences)
      if (view3d::cleans(line->node)) line->implementations.clear();
  };
  EXPECT_EQ(kind_of(cls, false), view3d::kClean);
  EXPECT_EQ(kind_of(cls, true), view3d::kLitClean);
  EXPECT_EQ(kind_of(cls, false, samples), "engine.view3d");
  EXPECT_EQ(kind_of(cls, true, samples), view3d::kLit);
  EXPECT_EQ(kind_of(cls, false, left_out), "engine.view3d");
  EXPECT_EQ(kind_of(cls, true, left_out), view3d::kLit);
  EXPECT_EQ(kind_of(gpu::DeviceClass::AppleTile, false), "engine.view3d");

  const auto registry = make_registry(cls);
  auto device = gpu::trace::TraceDevice::running(cls);
  EXPECT_EQ(view3d::edge_contrast(*make_preset("preview", *registry, *device), false), 16);
  EXPECT_EQ(view3d::edge_contrast(*make_preset("preview", *registry, *device, samples), false), 0);
  EXPECT_EQ(view3d::edge_contrast(*make_preset("preview", *registry, *device, left_out), false), 0);
}

// So does the light from all round, which no device refuses, and what is seen through is asked for apart.
TEST_F(PackageTest, TheLightFromAllRoundIsInTheGraphOfADeviceWithRays) {
  for (const auto kind : {schema::LightKind::Sky, schema::LightKind::Environment, schema::LightKind::Fill}) {
    eval::test::Package p;
    p.camera();
    p.mesh(0);
    const auto pane = p.mesh(0);
    for (const auto n : {pane - 1, pane}) p.pkg->composition->nodes[n]->domain = schema::RadiometricDomain::SceneReferred;
    p.base(pane, schema::PropertyId::Opacity, eval::test::constant({.5}));
    p.base(p.light(0, kind), schema::PropertyId::Illuminance, eval::test::constant({1}));
    const auto [with, nodes] = graph_of(p, gpu::DeviceClass::VulkanCore, true);
    EXPECT_EQ(with, "");
    auto on_a_mac = nodes;  // whose lit view cleans no edges yet
    on_a_mac.erase(view3d::kLitClean), on_a_mac.insert("engine.lit3d");
    EXPECT_EQ(graph_of(p, gpu::DeviceClass::AppleTile, true).second, on_a_mac);
    for (const char* one : {"engine.sky_light", "engine.key_light", "engine.surfaces.drawn", "engine.surfaces.front", view3d::kLitClean}) EXPECT_TRUE(nodes.contains(one)) << one;
    EXPECT_FALSE(nodes.contains("engine.lamp_shares") || nodes.contains("engine.surfaces"));
    for (const auto c : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) {
      const auto [without, there] = graph_of(p, c, false);
      EXPECT_EQ(without, "");
      EXPECT_TRUE(there.contains(c == cls ? view3d::kClean : "engine.view3d") && !there.contains("engine.lit3d") && !there.contains(view3d::kLitClean));
    }
    if (kind == schema::LightKind::Fill) continue;
    p.pkg->composition->nodes.back()->kind.AsLight()->casts_shadows = false;
    const auto [open, plain] = graph_of(p, gpu::DeviceClass::VulkanCore, true);
    EXPECT_EQ(open, "");
    for (const char* one : {"engine.sky_light", "engine.key_light", "engine.sky_now", "engine.lit3d"}) EXPECT_FALSE(plain.contains(one)) << one;
    // Beside panels, of which one casts, it is a light of the lit way's.
    for (const bool casts : {true, false}) {
      const auto panel = p.light(0, schema::LightKind::Rectangle);
      auto& of = *p.pkg->composition->nodes[panel]->kind.AsLight();
      of.width = of.height = 1, of.casts_shadows = casts;
      p.base(panel, schema::PropertyId::Power, eval::test::constant({500}));
    }
    const auto [beside, lit] = graph_of(p, gpu::DeviceClass::VulkanCore, true);
    EXPECT_EQ(beside, "");
    for (const char* one : {"engine.lamp_shares", view3d::kLitClean}) EXPECT_TRUE(lit.contains(one)) << one;
    for (const char* one : {"engine.sky_light", "engine.key_light", "engine.sky_now"}) EXPECT_FALSE(lit.contains(one)) << one;
  }
}

// A sky that casts nothing but differs by side: engine.view3d would mirror it by the surface's normal alone, where a film's two views, which
// engine.lit3d lights, have it in the mirrored direction. An even one is engine.view3d's.
TEST_F(PackageTest, ASkyWithAHorizonOfItsOwnIsLitAsAFilmLightsIt) {
  for (const bool even : {false, true}) {
    eval::test::Package p;
    p.camera();
    p.pkg->composition->nodes[p.mesh(0)]->domain = schema::RadiometricDomain::SceneReferred;
    const auto sky = p.light(0, schema::LightKind::Sky);
    p.pkg->composition->nodes[sky]->kind.AsLight()->casts_shadows = false;
    p.base(sky, schema::PropertyId::Illuminance, eval::test::constant({1}));
    for (const auto side : {schema::PropertyId::LightColor, schema::PropertyId::HorizonColor, schema::PropertyId::GroundColor})
      p.base(sky, side, eval::test::constant({.1, .2, even || side == schema::PropertyId::LightColor ? .4 : .2}));
    const auto [refusal, nodes] = graph_of(p, gpu::DeviceClass::VulkanCore, true);
    EXPECT_EQ(refusal, "");
    EXPECT_EQ(nodes.contains(view3d::kLitClean), !even);
    EXPECT_EQ(nodes.contains(view3d::kClean), even);
    EXPECT_FALSE(nodes.contains("engine.sky_light"));
  }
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
  const auto plain = add_kernels(*registry, workers->brought.formulas), own = add_kernels(*registry, curved.brought.formulas);
  EXPECT_THROW(make_preset("master-1080p", *registry, *device), std::runtime_error);
  const auto one = make_preset("master-1080p", *plain, *device), other = make_preset("master-1080p", *own, *device);
  EXPECT_EQ(one->key, other->key);
  EXPECT_EQ(other->group(graph::kExprSurface), exprnodes::kKernelGroup);
  EXPECT_EQ(plain->content_hash(), add_kernels(*registry, std::make_shared<const exprnodes::Package>())->content_hash());
  const auto shared = warm_pipelines(*plain, *one, *device), more = warm_pipelines(*own, *other, *device, shared.get());
  // Its own: those that evaluate it, and those that find a view's hits on it and move them, once for every kind of a view's surfaces.
  EXPECT_EQ(other->group("engine.surfaces"), exprnodes::kKernelGroup);
  EXPECT_EQ(more->of("engine.surfaces", "surfaces.ids.kernel")->size(), shared->of("engine.surfaces", "surfaces.ids.kernel")->size() + 1);
  // The node of surfaces cut by the picture has the formula's kernel in common with the other.
  EXPECT_EQ(more->created(), more->of(graph::kExprSurface, exprnodes::kKernelImplementation)->size() + more->of(exprnodes::kPatchesKind, exprnodes::kKernelImplementation)->size() - 1 + 2);
}

// A formula that a card has no registers for is evaluated by a kernel of its own, as every one is, but no hit on it is moved:
// that would be asked some millions of times a frame, and take most of a second. Its surface looks as its corners' normals say.
TEST_F(PackageTest, AFormulaTooLargeForTheHitKeepsItsCornersNormals) {
  const auto device = gpu::trace::TraceDevice::running(cls);
  // Of the sum of so many waves, each of which moves x, y and z: how many kernels move hits, and how many evaluate.
  const auto made = [&](int waves) {
    eval::test::Package p;
    p.t().root = p.frames(2);
    p.camera();
    const eval::E u = p.b.param(0), v = p.b.param(1), t = p.b.time();
    // All of x before y, and that before z, as a script's formula is written down. In that order what they share would be held
    // meanwhile, more than a card has room for from some 70 waves on.
    const auto q = [&](int k) { return u * (.31 * k) + v * (.17 * k) - t * (.7 * k); };
    eval::E x = u, y = v, z = p.b.constant(0);
    for (int k = 1; k <= waves; ++k) x = x - sin(q(k)) * (.01 / k);
    for (int k = 1; k <= waves; ++k) y = y - sin(q(k)) * (.02 / k);
    for (int k = 1; k <= waves; ++k) z = z + cos(q(k)) * (.03 / k);
    p.surface(0, x, y, z);
    auto package = eval::test::build(p);
    EXPECT_TRUE(package);
    ir::Diagnostics diag;
    const SceneWorkers scene(scene::OpenedScene::open(std::move(package->file), diag));
    const auto own = add_kernels(*registry, scene.brought.formulas);
    const auto preset = make_preset("master-1080p", *own, *device);
    const auto lines = warm_pipelines(*own, *preset, *device);
    return std::pair{lines->of("engine.surfaces", "surfaces.ids.kernel")->size(), lines->of(graph::kExprSurface, exprnodes::kKernelImplementation)->size()};
  };
  const auto few = made(24), many = made(96), most = made(300);
  EXPECT_EQ(few, many);
  EXPECT_EQ(few.first, most.first + 1);
  EXPECT_EQ(few.second, most.second);
}

// Squares at rest in a layer that moves; `stands`: flat until frame 5, and in the world from there on. `shines`: the
// first one's own brightness.
std::shared_ptr<const scene::OpenedScene> moving_layer(bool stands, double shines = 1) {
  using eval::test::constant;
  using P = schema::PropertyId;
  eval::test::Package p;
  const auto whole = p.frames(10);
  p.t().root = whole;
  const auto camera = p.camera();
  p.base(camera, P::VerticalFov, constant({0.4}));
  p.base(camera, P::Translation, constant({0, 0, 20}));
  const auto view = p.group(), layer = p.group(view), square = p.path(layer, eval::test::unit_square());
  p.pkg->composition->view_group = view;
  p.base(square, P::FillOpacity, constant({1}));
  for (int i = 0; i < 24; ++i) {  // enough soft edges for a kept picture to be worth its reads
    const auto more = p.path(layer, eval::test::unit_square());
    p.edge_with(more, p.edge(.3));
    p.base(more, P::FillOpacity, constant({1}));
    p.base(more, P::Translation, constant({.1 * i - 1, .05 * i, 0}));
    if (!stands) p.base(more, P::Scale, constant({3, 3, 1}));
  }
  p.tween(layer, P::Translation, whole, constant({0, 0, 0}), constant({3, 0, 0}));
  if (stands) {
    if (shines != 1) p.base(square, P::Brightness, constant({shines}));
    auto entry = std::make_unique<schema::WorldLayerT>();
    entry->laid_out_at = std::make_unique<schema::TimeAnchor>(schema::TimeAnchorKind::SceneStart, 0);
    entry->shutter = schema::LayerShutter::Blurred;
    p.pkg->composition->nodes[layer]->world.push_back(std::move(entry));
    p.base(layer, P::Distance, constant({10}));
    const auto from = p.elastic(0);
    p.t().root = p.par({p.t().root, p.seq({p.frames(5), from})});
    p.tween(layer, P::WorldChoice, from, constant({0}), constant({1}));
  }
  const auto package = eval::test::build(p);
  ir::Diagnostics diag;
  auto scene = package ? scene::OpenedScene::open(package->file, diag) : nullptr;
  if (!scene) ADD_FAILURE() << eval::test::messages(diag);
  return scene;
}

// The frames of a scene that hold a layer in the world have it in their descriptions, and those around them none. A video
// whose shutter nobody asked for blurs them, as it does what is 3D, and leaves flat frames sharp.
TEST_F(PackageTest, AFrameIsDescribedWithItsLayersInTheWorld) {
  const auto scene = moving_layer(true);
  ASSERT_TRUE(scene);
  EXPECT_TRUE(scene->has_world());
  EXPECT_FALSE(scene->shows_world(4));
  EXPECT_TRUE(scene->shows_world(5));
  ir::Diagnostics diag;
  Describer describer(scene);
  const Blur blur{.shutter = {8, 180}, .only_3d = true};
  const auto before = describer.describe(4, blur, diag), with = describer.describe(5, blur, diag);
  ASSERT_TRUE(before && with) << eval::test::messages(diag);
  EXPECT_EQ(before->world.size(), 0u);
  EXPECT_EQ(before->overlay.size(), 1u);
  ASSERT_EQ(with->world.size(), 1u);
  // Its map as the shutter opens, in the middle and as it closes, however the frame's steps lie: 3 units go by in 10 frames.
  for (const Blur& how : {blur, Blur{.shutter = {8, 180}, .size = {1920, 1080}, .lit = true}, Blur{.shutter = {2, 180}}}) {
    const auto d = describer.describe(5, how, diag);
    ASSERT_TRUE(d) << eval::test::messages(diag);
    ASSERT_EQ(d->world.at(0).seen.size(), 3u);
    const auto x = [&](std::size_t k) { return d->world[0].seen[k].transform[4] / d->world[0].seen[k].transform[0]; };
    for (const std::size_t k : {0, 1, 2}) EXPECT_NEAR(x(k), .3 * (5 + .25 * double(k)), 1e-6) << k;
  }
  EXPECT_EQ(describer.describe(5, {}, diag)->world[0].seen.size(), 1u) << "and one without a shutter";
}

// A drawing's brightness inside a layer in the world is its draw's, in a kept picture as in the layer's own draws. One above
// white is drawn for the frame: kept pictures stop at white.
TEST_F(PackageTest, ABrightnessInsideALayerInTheWorldIsItsDraws) {
  for (const double shines : {0.5, 5.}) {
    const auto scene = moving_layer(true, shines);
    ASSERT_TRUE(scene);
    for (const Kept kept : {Kept::None, Kept::Worlds}) {
      ir::Diagnostics diag;
      const auto d = Describer(scene).describe(6, {.shutter = {8, 180}, .kept = kept}, diag);
      ASSERT_TRUE(d) << eval::test::messages(diag);
      const auto& draws = d->world.at(0).content->draws;
      const bool read = draws.size() == 1;
      EXPECT_EQ(read, kept == Kept::Worlds && shines < 1);
      const float first = read ? draws[0]->picture->soft->content->draws[0].brightness : draws[0]->brightness;
      EXPECT_EQ(first, float(shines));
    }
  }
}

// A metal ball that moves in the sun, and with `carded` a card of squares before it, whose picture is kept.
std::shared_ptr<const scene::OpenedScene> lit_ball(bool carded) {
  using eval::test::constant;
  using P = schema::PropertyId;
  eval::test::Package p;
  const auto whole = p.frames(10);
  p.t().root = whole;
  p.base(p.camera(), P::Translation, constant({0, 0, 10}));
  const auto ball = p.mesh(0), sun = p.light(0, schema::LightKind::Directional);
  p.pkg->composition->nodes[ball]->domain = schema::RadiometricDomain::SceneReferred;
  p.base(ball, P::Metalness, constant({1}));
  p.tween(ball, P::Translation, whole, constant({0, 0, 0}), constant({3, 0, 0}));
  p.pkg->composition->nodes[sun]->kind.AsLight()->casts_shadows = true;
  p.base(sun, P::Illuminance, constant({2}));
  p.base(p.light(0, schema::LightKind::Sky), P::Illuminance, constant({1}));
  if (carded) {
    const auto card = p.group(0, schema::Embedding::PlanarInWorld);
    for (int k = 0; k < 12; ++k) {
      const auto square = p.path(card, eval::test::unit_square());
      p.base(square, P::FillOpacity, constant({0.5})), p.base(square, P::StrokeOpacity, constant({0}));
      p.base(square, P::Translation, constant({.1 * k, .05 * k, 0}));
    }
    p.tween(card, P::Translation, whole, constant({0, 0, 1}), constant({3, 0, 1}));
    // and on the screen a blurred picture that is another in each frame
    const auto shown = p.group(), blurred = p.group();
    p.pkg->composition->nodes[blurred]->part = schema::Part::Source;
    p.whole_picture(shown, p.soft_picture(blurred, {0.1, 0.1}));
    for (int k = 0; k < 2; ++k) {
      const auto square = p.path(blurred, eval::test::unit_square());
      p.base(square, P::FillOpacity, constant({1}));
      if (k) p.tween(square, P::Translation, whole, constant({0, 0, 0}), constant({3, 0, 0}));
    }
  }
  const auto package = eval::test::build(p);
  ir::Diagnostics diag;
  auto scene = package ? scene::OpenedScene::open(package->file, diag) : nullptr;
  if (!scene) ADD_FAILURE() << eval::test::messages(diag);
  return scene;
}

// One picture has those beside it described on threads of their own: it is what one thread makes of it, also where all of them
// read the parts of one kept 2D picture.
TEST_F(PackageTest, OnePictureIsTheSameWhicheverOfThoseBesideItIsReadyFirst) {
  struct Set {
    ~Set() { PackageSource::set_threads_beside(loop::usableCpus()), ir::set_self_check(checked); }
    const bool checked = ir::self_check();
  } set;
  ir::set_self_check(true);
  for (const bool carded : {false, true}) {
    SCOPED_TRACE(carded ? "with a card" : "alone");
    const auto scene = lit_ball(carded);
    ASSERT_TRUE(scene);
    gpu::DeviceOptions options;
    options.rays = true;
    const auto device = gpu::trace::TraceDevice::running(cls, options);
    loop::Engine engine(*device, {});
    Parts parts;
    parts.rays = true, parts.overlay = "coverage2d", parts.soft = true;
    const auto registry = make_registry(cls, parts);
    const auto preset = make_preset("preview", *registry, *device);
    const auto asking = std::this_thread::get_id();
    std::atomic<int> elsewhere{0};  // frames described on other threads
    const SceneWorkers::Ahead looks = [&](std::int64_t) { return elsewhere += std::this_thread::get_id() != asking, nullptr; };
    const auto plans = std::make_shared<graph::PlanMemo>();
    const auto described = [&](std::int64_t frame) {  // with nothing kept but the plans, as a picture of a scene that was just opened
      auto stores = OverlayStores::make();
      stores.plans = plans;
      const auto workers = std::make_shared<SceneWorkers>(scene, Brought{}, std::string{}, looks);
      PackageSource source(workers, {frame}, registry, preset, engine.residents(), graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false},
                           ViewBounds::Whole, Positions::Frames, {}, stores, {}, {}, Kept::All);
      const auto out = source.describe(0, 0);
      EXPECT_EQ(workers->resting(), 1u) << "what the frames beside it were described by is let go";
      return out;
    };
    const auto what = [](const loop::Described& d) {
      std::vector<std::string> out{d.refusal, std::to_string(d.frameKey), std::to_string(d.contexts.size())};
      if (!d.graph) return out;
      out.push_back(d.graph->order_key().hex());
      for (const graph::Node& n : d.graph->nodes()) out.push_back(std::to_string(n.frame) + " " + n.hash.hex());
      for (const auto& c : d.contexts) out.push_back(c->description->digest.hex());
      for (const auto& [node, c] : d.others) out.push_back(node.hex() + " of " + c->description->digest.hex());
      for (const auto& by : d.neighbours)
        for (const auto& [offset, c] : by) out.push_back(std::to_string(offset) + ": " + c->description->digest.hex());
      return out;
    };
    int read = 0;  // frames that read the card from its kept picture
    for (std::int64_t f = 0; f < 10; ++f) {
      PackageSource::set_threads_beside(0);
      const int before = elsewhere;
      const auto serial = described(f);
      EXPECT_EQ(elsewhere, before);
      ASSERT_EQ(serial->refusal, "");
      ASSERT_TRUE(graph::has_record(*serial->graph) && !serial->neighbours.empty()) << "the case is one that reads those beside it";
      read += std::ranges::any_of(serial->graph->nodes(), [](const graph::Node& n) { return n.kind->id == "engine.layer2d"; });
      for (const std::uint32_t threads : {1, 4, 4, 4, 4, 3}) {  // the last: once its own frame is made
        PackageSource::set_threads_beside(threads, threads == 3 ? std::chrono::hours(1) : std::chrono::hours(0));
        const auto one = described(f);
        ASSERT_EQ(what(*one), what(*serial)) << "frame " << f << " with " << threads;
        EXPECT_EQ(one->plan, serial->plan);
      }
    }
    EXPECT_EQ(read, carded ? 10 : 0);
    EXPECT_GT(elsewhere, 0);
  }
}

// The nodes that draw such layers come with their scene alone (add_world), and so do the kept pictures they are read from: a
// flat shot beside it in one film is described, keyed and drawn as it is alone.
static void only_a_worlds_own_scene_reads_kept_pictures(gpu::DeviceClass c) {
  SCOPED_TRACE(gpu::className(c));
  auto device = gpu::trace::TraceDevice::running(c);
  loop::Engine engine(*device, {});
  Parts parts;
  parts.overlay = "coverage2d";
  const auto usual = add_finish(*make_registry(c, parts)), more = add_world(*usual);  // its picture may pass white
  const auto world = std::make_shared<SceneWorkers>(moving_layer(true)), flat = std::make_shared<SceneWorkers>(moving_layer(false));
  ASSERT_TRUE(world->brought.world);
  ASSERT_FALSE(flat->brought.world);
  struct Drawn {
    std::string refusal;
    std::set<std::string> kinds;
    ir::Hash content;
  };
  const auto drawn = [&](const std::shared_ptr<SceneWorkers>& of, std::int64_t frame, const std::shared_ptr<const graph::RegistrySnapshot>& r, Kept whose = Kept::Worlds,
                         std::uint64_t layer_bytes = 0) {
    OverlayStores stores;
    stores.layer_bytes = layer_bytes;
    PackageSource source(of, {frame}, r, make_preset("preview", *r, *device), engine.residents(), {{graph::OutputKind::Rgba8}, false, false},
                         ViewBounds::Whole, Positions::Runs, {}, stores, {}, {}, whose);
    const auto made = source.describe(0, 0);
    Drawn out{made->refusal, {}, {}};
    if (!made->graph) return out;
    for (const auto& n : made->graph->nodes()) out.kinds.insert(n.kind->id);
    out.content = made->contexts[0]->description->digest;
    return out;
  };
  const Drawn before = drawn(world, 4, more), with = drawn(world, 6, more);
  EXPECT_EQ(before.refusal + with.refusal, "");
  EXPECT_TRUE(before.kinds.contains("engine.composite") && !before.kinds.contains(graph::kWorld2d));
  EXPECT_TRUE(!with.kinds.contains("engine.composite") && with.kinds.contains(graph::kWorld2d) && !with.kinds.contains(graph::kOver2d));
  EXPECT_TRUE(with.kinds.contains("engine.layer2d")) << "the squares are one kept picture";
  const Drawn alone = drawn(flat, 6, usual), beside = drawn(flat, 6, more);
  EXPECT_EQ(alone.refusal + beside.refusal, "");
  EXPECT_FALSE(beside.kinds.contains("engine.layer2d"));
  EXPECT_EQ(alone.kinds, beside.kinds);
  EXPECT_EQ(alone.content, beside.content);
  ir::Diagnostics diag;
  EXPECT_EQ(Describer(flat->scene).describe(6, {.kept = Kept::Worlds}, diag)->digest, Describer(flat->scene).describe(6, {}, diag)->digest);
  EXPECT_NE(Describer(flat->scene).describe(6, {.kept = Kept::All}, diag)->digest, Describer(flat->scene).describe(6, {}, diag)->digest)
      << "the case is one that a preset with kept layers draws otherwise";
  const auto layers = add_kept_layers(*usual);
  const Drawn kept = drawn(flat, 6, layers, Kept::All), kept_beside = drawn(flat, 6, add_world(*layers), Kept::All);
  EXPECT_EQ(kept.refusal + kept_beside.refusal, "");
  EXPECT_TRUE(kept.kinds.contains("engine.layer2d") || kept.kinds.contains("engine.parts2d"));
  EXPECT_NE(kept.content, alone.content);
  EXPECT_EQ(kept.kinds, kept_beside.kinds);
  EXPECT_EQ(kept.content, kept_beside.content);
  // Kept pictures that take more than a frame may read are not read: it is the frame that a preset without them draws.
  const Drawn over = drawn(flat, 6, layers, Kept::All, 1);
  EXPECT_EQ(over.refusal, "");
  EXPECT_EQ(over.kinds, alone.kinds);
  EXPECT_EQ(over.content, alone.content);

  // Nor does it wait for what draws layers on planes, which is as much again to compile.
  EXPECT_FALSE(world->brought.planes);
  std::string why;
  const auto held = [&](const std::shared_ptr<const graph::RegistrySnapshot>& r) {
    const auto preset = make_preset("preview", *r, *device);
    const auto all = graph::Pipelines::warm(*r, *device, nullptr, &why, 1, &*preset);
    if (!all) throw std::runtime_error(why);
    const auto of = [&](const char* kind) { return all->of(kind, "world2d") ? all->of(kind, "world2d")->size() : 0; };
    return std::array{all->size(), of(graph::kWorld2d), of(graph::kWorld2dPlanes) + of(graph::kPlanes2d) + of(graph::kLens2dPlane)};
  };
  const auto upright = held(more), both = held(add_planes(*more));
  EXPECT_EQ(upright[1], 13u);
  EXPECT_EQ(upright[2], 0u);
  EXPECT_EQ(both[1], 13u);
  EXPECT_EQ(both[0], upright[0] + both[2]);

  // Where they are not, such a frame is refused by name, and the others of its scene are drawn.
  EXPECT_NE(drawn(world, 6, usual).refusal.find("LAYER_UNSUPPORTED"), std::string::npos);
  EXPECT_EQ(drawn(world, 4, usual).refusal, "");
}
TEST_F(PackageTest, OnlyAWorldsOwnSceneReadsKeptPicturesForIt) {
  for (const auto c : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) only_a_worlds_own_scene_reads_kept_pictures(c);
}

// A scene whose only layer lies on a plane has nothing among the upright ones, and is drawn as they are: its plane sharp, in one
// picture, through the lens where the camera has one.
TEST_F(PackageTest, ALayerOnAPlaneIsDrawnByTheNodesOfTheWorld) {
  using eval::test::constant;
  using P = schema::PropertyId;
  const auto scene = [&](double aperture, bool finish = false) {
    eval::test::Package p;
    if (finish) {
      const auto f = p.picture_finish({});
      p.base(f, P::Bloom, constant({.25})), p.base(f, P::Halation, constant({.2}));
    }
    const auto whole = p.frames(10);
    p.t().root = whole;
    const auto camera = p.camera();
    p.base(camera, P::VerticalFov, constant({0.4})), p.tween(camera, P::Translation, whole, constant({-1, 0, 20}), constant({1, 0, 20}));
    p.base(camera, P::Aperture, constant({aperture})), p.base(camera, P::FocusDistance, constant({14}));
    const auto view = p.group(), layer = p.group(view), square = p.path(layer, eval::test::unit_square());
    p.pkg->composition->view_group = view;
    p.base(square, P::FillOpacity, constant({1}));
    auto entry = std::make_unique<schema::WorldLayerT>();
    entry->laid_out_at = std::make_unique<schema::TimeAnchor>(schema::TimeAnchorKind::SceneStart, 0);
    entry->plane = schema::LayerPlane::InPlan, entry->anchor = std::make_unique<schema::Vec2>(0, 0);
    p.pkg->composition->nodes[layer]->world.push_back(std::move(entry));
    p.base(layer, P::Distance, constant({10})), p.base(layer, P::WorldChoice, constant({1}));
    p.base(layer, P::PlaneTurn, constant({0, std::sin(.4), 0, std::cos(.4)}));
    const auto package = eval::test::build(p);
    ir::Diagnostics diag;
    auto out = package ? scene::OpenedScene::open(package->file, diag) : nullptr;
    if (!out) ADD_FAILURE() << eval::test::messages(diag);
    return out;
  };
  const auto in_steps = std::make_shared<InSteps>();
  const auto made = [&](const std::shared_ptr<const scene::OpenedScene>& of, gpu::DeviceClass on) -> std::pair<std::string, std::set<std::string>> {
    auto device = gpu::trace::TraceDevice::running(on);
    loop::Engine engine(*device, {});
    Parts parts;
    parts.overlay = "coverage2d";
    auto registry = add_finish(*make_registry(on, parts));
    registry = add_planes(*add_world(*registry));
    if (on == gpu::DeviceClass::VulkanCore) registry = add_two_views(*registry);
    PackageSource source(std::make_shared<SceneWorkers>(of), {4}, registry, make_preset("preview", *registry, *device, [](schema::PresetT& x) { x.settings->shutter_steps = 8, x.settings->shutter_angle = 180; }), engine.residents(),
                         {{graph::OutputKind::Rgba8}, false, false, true}, ViewBounds::Whole, Positions::Runs, {}, {}, {}, {}, Kept::Worlds, in_steps);
    const auto described = source.describe(0, 0);
    std::set<std::string> kinds;
    if (described->graph)
      for (const auto& n : described->graph->nodes()) kinds.insert(n.kind->id);
    return {described->refusal, kinds};
  };
  // Quick light lays them otherwise, under a group of its own, so that its frames are never the finished ones.
  for (const auto on : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) {
    Parts parts;
    parts.overlay = "coverage2d";
    const auto upright = add_world(*make_registry(on, parts)), full = add_planes(*upright), quick = add_planes(*upright, true);
    EXPECT_NE(full->content_hash(), quick->content_hash());
    auto device = gpu::trace::TraceDevice::running(on);
    EXPECT_EQ(make_preset("preview", *full, *device)->group(graph::kWorld2dPlanes), "world2d");
    EXPECT_EQ(make_preset("preview", *quick, *device)->group(graph::kWorld2dPlanes), "world2d.quick");
  }
  const auto sharp = scene(0), soft = scene(.5), glowing = scene(0, true);
  ASSERT_TRUE(sharp && soft && glowing);
  ASSERT_TRUE(sharp->shows_world(4));
  const auto [no, of_sharp] = made(sharp, gpu::DeviceClass::VulkanCore);
  const auto [none, of_soft] = made(soft, gpu::DeviceClass::VulkanCore);
  EXPECT_EQ(no + none, "");
  EXPECT_EQ(made(glowing, gpu::DeviceClass::VulkanCore).first, "") << "its glow is found in the world's picture, as one of upright layers is";
  EXPECT_TRUE(SceneWorkers(sharp).brought.planes);
  for (const auto* kinds : {&of_sharp, &of_soft}) {
    EXPECT_TRUE(kinds->contains("engine.cards2d") && kinds->contains(graph::kPlanes2d) && kinds->contains(graph::kWorld2dPlanes) && !kinds->contains(graph::kWorld2d));
    EXPECT_FALSE(kinds->contains("engine.composite"));
  }
  EXPECT_TRUE(!of_sharp.contains(graph::kLens2dPlane) && of_soft.contains(graph::kLens2dPlane));
  ir::Diagnostics told;
  in_steps->tell(told);
  EXPECT_TRUE(told.items().empty()) << "a shutter over planes is one picture, not one for each step: " << eval::test::messages(told);
  // The world's own shutter is independent of the two-view 3D one.
  EXPECT_EQ(made(sharp, gpu::DeviceClass::AppleTile), std::make_pair(no, of_sharp));
  EXPECT_EQ(made(soft, gpu::DeviceClass::AppleTile), std::make_pair(none, of_soft));
}

// The 3D view reads a card from a picture where nothing is asked for: by "coverage2d", with no kept layer of the
// overlay's. Not where the frame's ids are asked for, nor by a caller that says no.
TEST_F(PackageTest, ACardIsReadAsAPictureUnlessSomethingElseIsAskedFor) {
  using eval::test::constant;
  using P = schema::PropertyId;
  eval::test::Package p;
  p.base(p.camera(), P::Translation, constant({0, 0, 10}));
  p.t().root = p.frames(60);
  const auto card = p.group(0, schema::Embedding::PlanarInWorld), space = p.group();
  for (const auto above : {card, space})
    for (int k = 0; k < 12; ++k) {
      const auto square = p.path(above, eval::test::unit_square());
      p.base(square, P::FillOpacity, constant({0.5})), p.base(square, P::StrokeOpacity, constant({0}));
    }
  for (const auto moves : {card, space}) p.tween(moves, P::Translation, p.t().root, constant({0, 0, 0}), constant({3, 0, 0}));
  const auto package = eval::test::build(p);
  ASSERT_TRUE(package);
  ir::Diagnostics diag;
  const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(package->file, diag);
  ASSERT_TRUE(scene) << eval::test::messages(diag);
  const auto shared = std::make_shared<SceneWorkers>(scene);
  for (const auto c : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) {
    auto device = gpu::trace::TraceDevice::running(c);
    loop::Engine engine(*device, {});
    Parts parts;
    parts.overlay = "coverage2d";
    const auto r = make_registry(c, parts);
    const auto preset = make_preset("preview", *r, *device);
    EXPECT_FALSE(keeps_layers(*preset));
    const auto reads = [&](graph::TodayRoots roots) {
      PackageSource source(shared, {30}, r, preset, engine.residents(), std::move(roots));
      const auto made = source.describe(0, 0);
      EXPECT_EQ(made->refusal, "");
      return made->graph && std::ranges::any_of(made->graph->nodes(), [](const auto& n) {
        return n.kind->id == "engine.cards2d" || n.kind->id == "engine.layer2d" || n.kind->id == "engine.parts2d";
      });
    };
    EXPECT_TRUE(reads({{graph::OutputKind::Rgba8}, false, false}));
    graph::TodayRoots paths{{graph::OutputKind::Rgba8}, false, false};
    paths.cards = false;
    EXPECT_FALSE(reads(paths)) << "nor any of what lies on the screen";
    EXPECT_FALSE(reads({{graph::OutputKind::Rgba8}, false, true}));
  }
}

// Under a lamp that casts too: sharp, in the two views of a moving frame, and where only the lamp changes in the shutter.
// The card has a gradient, which its paths cannot draw.
TEST_F(PackageTest, ACardAmongLitSurfacesIsReadAsAPictureHoweverTheFrameIsDrawn) {
  using eval::test::constant;
  using P = schema::PropertyId;
  struct Case { const char* name; std::uint32_t steps; bool moves, dims; const char* view; bool turned = false; gpu::DeviceClass device = gpu::DeviceClass::VulkanCore; };
  for (const Case& one : {Case{"sharp", 1, true, true, view3d::kLitClean}, {"moving", 8, true, false, "engine.shutter.lookup"},
                          {"dimming", 8, false, true, view3d::kLitClean}, {"stretched and turned", 1, false, false, view3d::kLitClean, true},
                          {"sharp on Metal", 1, true, true, view3d::kLit, false, gpu::DeviceClass::AppleTile},
                          {"moving on Metal", 8, true, false, view3d::kLit, false, gpu::DeviceClass::AppleTile},
                          {"moving and turned on Metal", 8, true, false, view3d::kLit, true, gpu::DeviceClass::AppleTile},
                          {"stretched and turned on Metal", 1, false, false, view3d::kLit, true, gpu::DeviceClass::AppleTile}}) {
    const auto c = one.device;
    SCOPED_TRACE(one.name);
    eval::test::Package p;
    p.base(p.camera(), P::Translation, constant({0, 0, 10}));
    p.t().root = p.frames(60);
    const auto mesh = p.mesh(0), lamp = p.light(0, schema::LightKind::Directional), card = p.group(0, schema::Embedding::PlanarInWorld);
    const auto square = p.path(card, eval::test::unit_square());
    p.base(square, P::FillOpacity, constant({1})), p.base(square, P::StrokeOpacity, constant({0}));
    p.paint_with(square, true, p.gradient<schema::LinearGradientT>(p.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}}), {0, 0, 0}, {1, 1, 0}));
    if (one.turned) p.base(card, P::Scale, constant({3, 1, 1})), p.base(card, P::Rotation, constant({0, 0, std::sin(.2), std::cos(.2)}));
    if (one.moves)
      for (const auto n : {mesh, card}) p.tween(n, P::Translation, p.t().root, constant({0, 0, 0}), constant({3, 0, 0}));
    if (one.dims) p.tween(lamp, P::Illuminance, p.t().root, constant({1}), constant({5}));
    const auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(package->file, diag);
    ASSERT_TRUE(scene) << eval::test::messages(diag);
    auto device = gpu::trace::TraceDevice::running(c);
    loop::Engine engine(*device, {});
    Parts parts;
    parts.overlay = "coverage2d", parts.rays = true, parts.two_views = c == gpu::DeviceClass::VulkanCore;
    const auto r = make_registry(c, parts);
    auto input = graph::builtin_preset("preview", *r).value();
    input.settings->shutter_steps = one.steps;
    auto facts = gpu::trace::factsFor(c);
    facts.rays.enabled = true;
    std::string why;
    auto resolved = graph::resolve_preset(input, *r, c, facts, &why);
    ASSERT_TRUE(resolved) << why;
    graph::TodayRoots roots{{graph::OutputKind::Rgba8}, false, false};
    roots.two_views = one.steps > 1;
    PackageSource source(std::make_shared<SceneWorkers>(scene), {30}, r, std::make_shared<const graph::ResolvedPreset>(std::move(*resolved)), engine.residents(), std::move(roots));
    const auto made = source.describe(0, 0);
    EXPECT_EQ(made->refusal, "");
    ASSERT_TRUE(made->graph);
    const auto has = [&](std::string_view kind) { return std::ranges::any_of(made->graph->nodes(), [&](const auto& n) { return n.kind->id == kind; }); };
    EXPECT_TRUE(has("engine.lamp_shares") && has(one.view));
    // An upright one is kept, one at an angle, or stretched as it turns, is drawn for the frame.
    std::string kinds;
    for (const auto& n : made->graph->nodes()) kinds += " " + n.kind->id;
    EXPECT_TRUE(has(one.turned ? "engine.cards2d" : "engine.layer2d")) << kinds;
  }
}

// A drawing's brightness is its draw's, also where the frame reads the drawing from a picture: one kept because it holds
// still in a space that moves, or the blurred picture of a node.
TEST_F(PackageTest, ABrightnessInsideAPictureIsItsDraws) {
  using eval::test::constant;
  using P = schema::PropertyId;
  for (const bool soft : {false, true})
    for (const bool dim : {false, true}) {
      eval::test::Package p;
      p.t().root = p.frames(60);
      const auto space = p.group();
      std::uint32_t above = space;
      if (soft) {
        above = p.group();
        p.pkg->composition->nodes[above]->part = schema::Part::Source;
        p.whole_picture(space, p.soft_picture(above, {0.1, 0.1}));
      }
      for (int k = 0; k < 12; ++k) {
        const auto square = p.path(above, eval::test::unit_square());
        p.base(square, P::Scale, constant({12, 8, 1}));
        p.base(square, P::FillOpacity, constant({0.5}));
        if (dim) p.base(square, P::Brightness, constant({0.5}));
      }
      p.tween(space, P::Translation, p.t().root, constant({0, 0, 0}), constant({3, 0, 0}));
      const auto package = eval::test::build(p);
      ASSERT_TRUE(package);
      ir::Diagnostics diag;
      const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(package->file, diag);
      ASSERT_TRUE(scene) << eval::test::messages(diag);
      Describer describer(scene);
      const auto d = describer.describe(30, {.shutter = {1, 180}, .kept = Kept::All}, diag);
      ASSERT_TRUE(d) << eval::test::messages(diag);
      ASSERT_EQ(d->overlay[0]->draws.size(), 1u) << "one picture has them all";
      ASSERT_TRUE(d->overlay[0]->draws[0]->picture && d->overlay[0]->draws[0]->picture->soft);
      for (const scene::Draw2& in : d->overlay[0]->draws[0]->picture->soft->content->draws) EXPECT_EQ(in.brightness, dim ? 0.5f : 1.f) << soft;
    }
}

// A sliding cut changes visibility even on a motionless draw. The film should light two views, not every step.
// The mesh has the same corners with and without its lid: a closed body also exercises the generated cut face.
TEST_F(PackageTest, TwoViewsOfACutThroughAStillOrMovingMesh) {
  using eval::test::constant;
  using P = schema::PropertyId;
  auto device = gpu::trace::TraceDevice::running(cls);
  loop::Engine engine(*device, {});
  Parts parts;
  parts.overlay = coverage2d::kGroup, parts.two_views = parts.rays = true;
  const auto r = make_registry(cls, parts);
  auto input = graph::builtin_preset("preview", *r).value();
  input.settings->shutter_steps = 8;
  auto facts = gpu::trace::factsFor(cls);
  facts.rays.enabled = true;
  auto resolved = graph::resolve_preset(input, *r, cls, facts);
  ASSERT_TRUE(resolved);
  const auto film = std::make_shared<const graph::ResolvedPreset>(std::move(*resolved));
  for (const bool closed : {false, true})
    for (const auto& [move_body, transient] : {std::pair{false, false}, {true, false}, {false, true}}) {
      SCOPED_TRACE(::testing::Message() << closed << " closed, body moves " << move_body << ", transient " << transient);
      eval::test::Package p;
      p.t().root = p.frames(60);
      p.camera(), p.light();
      schema::MeshDataT m;
      for (int k = 0; k < 8; ++k)
        for (int a = 0; a < 3; ++a) m.positions.push_back(k >> a & 1 ? 1.f : -1.f);
      m.indices = {0, 2, 3, 0, 3, 1, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4, 2, 6, 7, 2, 7, 3, 0, 4, 6, 0, 6, 2, 1, 3, 7, 1, 7, 5};
      if (!closed && transient) m.indices = {4, 5, 7, 4, 7, 6};  // the parallel sheet passes all at once
      else if (!closed) m.indices.erase(m.indices.begin() + 6, m.indices.begin() + 12);
      const auto body = p.mesh(0);
      flatbuffers::FlatBufferBuilder b;
      b.ForceDefaults(true);
      p.resources.back() = eval::test::finish(b, schema::MeshData::Pack(b, &m));
      p.pkg->composition->nodes[body]->kind.AsSurface()->body = closed;
      schema::NodeKindUnion kind;
      kind.Set(schema::CutterT{});
      const auto cutter = p.add(std::move(kind), 0, "HalfSpace");
      p.pkg->composition->nodes[body]->cut_by = {cutter};
      p.base(move_body ? cutter : body, P::Translation, constant({0, 0, -8}));
      // In the last case the plane passes the top of the box inside this exposure.
      const double z = transient ? -7.01 : -8;
      p.tween(move_body ? body : cutter, P::Translation, p.t().root, constant({0, 0, z - 1}), constant({0, 0, z + 1}));
      const auto package = eval::test::build(p);
      ASSERT_TRUE(package);
      ir::Diagnostics diag;
      const auto scene = scene::OpenedScene::open(package->file, diag);
      ASSERT_TRUE(scene) << eval::test::messages(diag);
      graph::TodayRoots roots{{graph::OutputKind::Rgba8}, false, false};
      roots.two_views = true;
      PackageSource source(std::make_shared<SceneWorkers>(scene), {30}, r, film, engine.residents(), roots);
      const auto made = source.describe(0, 0);
      ASSERT_TRUE(made->graph) << made->refusal;
      const auto& nodes = made->graph->nodes();
      EXPECT_EQ(std::ranges::any_of(nodes, [](const auto& n) { return n.kind->id == "engine.shutter.lookup"; }), !transient);
    }
}

// Two views draw what is in the air where nothing else is in the scene, as they draw lines alone. The frame is described at two moments then: a graph that
// drew each step would have two pictures for a composite of eight.
TEST_F(PackageTest, TwoViewsOfAirWithNothingInIt) {
  using eval::test::constant;
  using P = schema::PropertyId;
  auto device = gpu::trace::TraceDevice::running(cls);
  loop::Engine engine(*device, {});
  Parts parts;
  parts.overlay = coverage2d::kGroup, parts.two_views = parts.rays = true;
  const auto r = make_registry(cls, parts);
  auto input = graph::builtin_preset("preview", *r).value();
  input.settings->shutter_steps = 8;
  auto facts = gpu::trace::factsFor(cls);
  facts.rays.enabled = true;
  auto resolved = graph::resolve_preset(input, *r, cls, facts);
  ASSERT_TRUE(resolved);
  const auto film = std::make_shared<const graph::ResolvedPreset>(std::move(*resolved));
  for (const bool moves : {false, true}) {
    SCOPED_TRACE(moves ? "the camera moves" : "only the light of the glow changes");
    eval::test::Package p;
    p.t().root = p.frames(60);
    const auto camera = p.camera(), glow = p.density(schema::DensityKind::Halo);
    p.base(glow, P::LightColor, constant({4, 2, 1})), p.base(camera, P::Translation, constant({0, 0, 10}));
    if (moves) p.tween(camera, P::Translation, p.t().root, constant({0, 0, 10}), constant({9, 0, 10}));
    else p.tween(glow, P::LightColor, p.t().root, constant({4, 2, 1}), constant({40, 20, 10}));
    const auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(package->file, diag);
    ASSERT_TRUE(scene) << eval::test::messages(diag);
    graph::TodayRoots roots{{graph::OutputKind::Rgba8}, false, false};
    roots.two_views = true;
    PackageSource source(std::make_shared<SceneWorkers>(scene), {30}, r, film, engine.residents(), roots);
    const auto made = source.describe(0, 0);
    ASSERT_TRUE(made->graph) << made->refusal;
    const auto& nodes = made->graph->nodes();
    EXPECT_EQ(std::ranges::any_of(nodes, [](const auto& n) { return n.kind->id == "engine.shutter.lookup"; }), moves);
    for (const auto& n : nodes)
      if (n.kind->id == "engine.composite") EXPECT_EQ(n.inputs[0].size(), 1u);
    // A device whose views have no air asks for every step; a glow's own light is one within the shutter.
    Describer by(scene);
    for (const bool lit : {false, true}) {
      const auto d = by.describe(30, Blur{.shutter = {8, 180}, .size = {320, 180}, .lit = lit}, diag);
      ASSERT_TRUE(d) << eval::test::messages(diag);
      EXPECT_EQ(scene::scene3_steps(*d), !moves ? 1u : lit ? 2u : 8u);
    }
  }
}

// How far the arc bends in pixels counts, not the angle alone. The description must have all the poses that the
// graph asks for, and the graph must not look up just two of them again.
TEST_F(PackageTest, ALongBladeNeedsStepsBeforeATinyScrewDoes) {
  using P = schema::PropertyId;
  using eval::test::constant;
  auto device = gpu::trace::TraceDevice::running(cls);
  loop::Engine engine(*device, {});
  const auto both = add_two_views(*registry);
  const auto settings = make_preset("preview", *both, *device, [](schema::PresetT& x) {
    x.settings->shutter_steps = 8, x.settings->shutter_angle = 180;
    x.settings->output_width = 1920, x.settings->output_height = 1080;
  });
  for (const auto& [radius, angle, steps] : {std::tuple{1., 120., 2u}, {20., 15., 2u}, {500., 45., 2u}, {500., 60., 8u}, {8., 100., 2u}, {60., 100., 8u}}) {
    SCOPED_TRACE(::testing::Message() << radius << " px, " << angle << " degrees");
    eval::test::Package p;
    p.t().root = p.frames(2);
    const auto camera = p.camera(0, schema::Projection::Orthographic);
    p.base(camera, P::OrthoHeight, constant({1080}));
    const auto blade = p.mesh(0);  // a unit triangle with one corner at its pivot
    p.base(blade, P::Translation, constant({0, 0, -8}));
    p.base(blade, P::Scale, constant({radius, radius, radius}));
    const auto zero = p.b.constant(0), half = p.b.time() * (120 * angle * std::numbers::pi / 180);
    p.base(blade, P::Rotation, eval::test::expr({zero.id, zero.id, sin(half).id, cos(half).id}));
    const auto built = eval::test::build(p);
    ASSERT_TRUE(built);
    ir::Diagnostics diag;
    const auto of = scene::OpenedScene::open(built->file, diag);
    ASSERT_TRUE(of) << eval::test::messages(diag);
    const auto why = std::make_shared<InSteps>();
    PackageSource source(std::make_shared<SceneWorkers>(of), {0}, both, settings, engine.residents(),
                         {{graph::OutputKind::Rgba8}, false, false, true}, ViewBounds::Whole, Positions::Runs, {}, {}, {}, {}, Kept::All, why);
    const auto frame = source.describe(0, 0);
    ASSERT_TRUE(frame->refusal.empty()) << frame->refusal;
    EXPECT_EQ(scene::scene3_steps(*frame->contexts[0]->description), steps);
    why->tell(diag);
    EXPECT_EQ(eval::test::messages(diag).contains("something large turns by more than a third of a circle"), steps == 8u) << eval::test::messages(diag);
  }
}

// Neither quarter sees the pulse, but the requested shutter does. In the next frame the control really is still.
TEST(PackageShutter, MatchingQuartersDoNotHideAPulseInPaintOrMist) {
  using At = schema::ShaderPoint;
  for (const At point : {At::SurfaceMaterial, At::AlongRay}) {
    SCOPED_TRACE(int(point));
    eval::test::Package p;
    p.t().root = p.frames(2);
    p.camera();
    const auto shader = p.shader(point, "Pulse", "pulse");
    const auto value = p.shader_value(shader, "amount", {0});
    const auto zero = p.b.constant(0.);
    const auto pulse = max(zero, p.b.constant(.25) - abs(p.b.time() * 60. - .5));
    p.pkg->composition->nodes[value]->properties.clear();
    p.base(value, schema::PropertyId::ShaderElement, eval::test::expr({pulse.id, zero.id, zero.id, zero.id}));
    if (point == At::AlongRay) {
      const auto gas = p.density(schema::DensityKind::Shader, true);
      auto& d = *p.pkg->composition->nodes[gas]->kind.AsDensity();
      d.shader = shader, d.detail = .25, d.low = std::make_unique<schema::Vec3>(-1, -2, -3), d.high = std::make_unique<schema::Vec3>(1, 2, 3);
    } else {
      const auto plate = p.mesh(0);
      p.pkg->composition->nodes[plate]->kind.AsSurface()->shader = shader;
    }
    const auto package = eval::test::build(p, [](ir::PackageBuild& pb) {
      eval::test::add_shaders(pb, {{"Pulse", {eval::test::shader_field("amount", schema::ShaderFieldType::Float)}}});
    });
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    const auto scene = scene::OpenedScene::open(package->file, diag);
    ASSERT_TRUE(scene) << eval::test::messages(diag);
    Describer by(scene);
    const Blur blur{.shutter = {8, 360}, .size = {320, 180}, .lit = true};
    const auto first = by.describe(0, blur, diag), next = by.describe(1, blur, diag);
    ASSERT_TRUE(first && next) << eval::test::messages(diag);
    EXPECT_EQ(scene::scene3_steps(*first), 8u);
    EXPECT_EQ(scene::scene3_steps(*next), 1u);
    EXPECT_NE(first->digest, next->digest);
  }
}

// A lit surface that changes its shape is described at every step while it is small. A dense one is at two, and each half of the
// shutter then shows one shape, to the views and to the rays. A lamp that flickers meanwhile gives a dense one its mean.
TEST_F(PackageTest, ADenseLitSurfaceThatChangesIsDescribedAtTwoMoments) {
  for (const bool flickers : {false, true})
    for (const std::uint32_t side : {64u, 400u}) {
      eval::test::Package p;
      p.t().root = p.frames(10);
      p.camera();
      const auto lamp = p.light(0, schema::LightKind::Directional);
      const auto u = p.b.param(0), v = p.b.param(1);
      p.surface(0, u, v, u * v * p.b.time(), side);
      if (flickers) p.tween(lamp, schema::PropertyId::Illuminance, p.t().root, eval::test::constant({0}), eval::test::constant({1000}));
      const auto package = eval::test::build(p);
      ASSERT_TRUE(package);
      ir::Diagnostics diag;
      const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(package->file, diag);
      ASSERT_TRUE(scene) << eval::test::messages(diag);
      const auto d = Describer(scene).describe(3, {.shutter = {8, 180}, .size = {320, 180}, .lit = true}, diag);
      ASSERT_TRUE(d) << eval::test::messages(diag);
      const bool small = side == 64;
      EXPECT_EQ(scene::scene3_steps(*d), small ? 8u : 2u) << side << flickers;
      EXPECT_EQ(exprnodes::leaf_steps(d->scene3->draw(0).kernel), small ? 8u : 2u) << side << flickers;
      EXPECT_EQ(scene::light_steps(*d->scene3), small && flickers ? 8u : 1u) << side;
      // The mean over the shutter, which is what the lamp gives in its middle, a quarter of a frame after its opening.
      if (!small && flickers) EXPECT_NEAR(d->scene3->lamps[0].value.at(0).strength, 325, 1e-2);
    }
  // So is a mesh whose shape holds still and whose bend changes (Surface.bend).
  for (const std::uint32_t side : {64u, 400u}) {
    eval::test::Sheet p(1, {.points = side * side});
    p.base(p.mesh, schema::PropertyId::SampleTime, eval::test::constant({0}));
    auto& bend = p.surface().bend = std::make_unique<schema::ExprRefT>();
    bend->outputs = {p.b.param(0).id, p.b.param(1).id, (p.b.param(2) + p.b.param(0) * p.b.time()).id};
    const auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(package->file, diag);
    ASSERT_TRUE(scene) << eval::test::messages(diag);
    const auto d = Describer(scene).describe(3, {.shutter = {8, 180}, .size = {320, 180}, .lit = true}, diag);
    ASSERT_TRUE(d) << eval::test::messages(diag);
    EXPECT_EQ(scene::shape_steps(*d->scene3->draw(0).shape), side == 64 ? 8u : 2u) << side;
  }
}

// Things that are copied leave a dense surface beside them at its two moments, whether their rows stand still or move.
TEST_F(PackageTest, CopiesAskForNoMoreMoments) {
  for (const auto& [go, bends] : {std::pair(false, false), std::pair(true, false), std::pair(true, true)}) {
    eval::test::Rows p;
    p.t().root = p.frames(10);
    p.camera();
    p.light(0, schema::LightKind::Directional);
    const auto u = p.b.param(0), v = p.b.param(1), none = p.b.constant(0);
    p.surface(0, u, v, u * v * p.b.time(), 400);
    const auto rows = p.table(2);
    if (go) p.formula(rows, "at", {p.b.time(), none, none}, eval::test::Kind::Place);
    else p.constants(rows, "at", eval::test::Kind::Place, 3, {0, 0, 0, 1, 0, 0});
    p.constants(rows, "turn", eval::test::Kind::Turn, 4, {0, 0, 0, 1, 0, 0, 0, 1});
    p.constants(rows, "size", eval::test::Kind::Number, 1, {1, 1});
    schema::CopiesT c;
    c.table = rows, c.place = 0, c.turn = 1, c.size = 2;
    schema::NodeKindUnion kind;
    kind.Set(std::move(c));
    const auto copies = p.add(std::move(kind), 0, "Copies");
    if (!bends) {
      p.mesh(copies);
    } else {
      const auto thing = eval::test::sheet(p, copies, 1);
      p.base(thing, schema::PropertyId::SampleTime, eval::test::constant({0}));
      p.pkg->composition->nodes[thing]->domain = schema::RadiometricDomain::SceneReferred;
      auto& bend = p.pkg->composition->nodes[thing]->kind.AsSurface()->bend = std::make_unique<schema::ExprRefT>();
      bend->outputs = {u.id, v.id, (p.b.param(2) + u * p.b.time()).id};
    }
    const auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(package->file, diag);
    ASSERT_TRUE(scene) << eval::test::messages(diag);
    const auto d = Describer(scene).describe(3, {.shutter = {8, 180}, .size = {320, 180}, .lit = true}, diag);
    ASSERT_TRUE(d) << eval::test::messages(diag);
    ASSERT_TRUE(std::ranges::any_of(d->scene3->runs, [](const auto& placed) { return placed.run->copied; }));
    EXPECT_EQ(scene::scene3_steps(*d), 2u) << (go ? "moving" : "still");
    // Rays meet a copy on its way between the two, but one that bends too in the shape and at the place of the nearer: the light on it
    // is asked for there.
    const auto casters = rays::Casters::of(d, 2, rays::kMoments, {.between = true});
    ASSERT_TRUE(casters);
    ASSERT_EQ(casters->copies.size(), !go ? 1u : bends ? 2u : 8u);
    EXPECT_EQ(std::ranges::count(casters->copies, 1u, &rays::CopiesOf::alone), std::ptrdiff_t(!go ? 1 : bends ? 2 : 0));
    if (bends) {
      const rays::CopiesOf &first = casters->copies[0], &last = casters->copies[1];
      EXPECT_EQ(first.index >> 24, 0x0Fu);
      EXPECT_EQ(last.index >> 24, 0xF0u);
      EXPECT_NE(first.what, last.what);  // a shape each
      EXPECT_NE(first.matrices, last.matrices);
    }
  }
}

// Under a sky that casts nothing no ray asks, so a small one is at two moments as under a plain sun, whatever the sky's horizon is; where
// engine.lit3d lights no film's views it is at every step.
TEST_F(PackageTest, ASkyThatCastsNothingAsksForNoMoreMoments) {
  for (const bool lit : {true, false}) {
    eval::test::Package p;
    p.t().root = p.frames(10);
    p.camera();
    const auto sky = p.light(0, schema::LightKind::Sky);
    p.pkg->composition->nodes[sky]->kind.AsLight()->casts_shadows = false;
    p.base(sky, schema::PropertyId::Illuminance, eval::test::constant({1}));
    p.base(sky, schema::PropertyId::HorizonColor, eval::test::constant({.1, .2, .3}));
    const auto u = p.b.param(0), v = p.b.param(1);
    p.surface(0, u, v, u * v * p.b.time(), 64);
    const auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(package->file, diag);
    ASSERT_TRUE(scene) << eval::test::messages(diag);
    const auto d = Describer(scene).describe(3, {.shutter = {8, 180}, .size = {320, 180}, .lit = lit}, diag);
    ASSERT_TRUE(d) << eval::test::messages(diag);
    EXPECT_TRUE(view3d::needs_lit(*d->scene3));
    EXPECT_EQ(scene::scene3_steps(*d), lit ? 2u : 8u);
  }
}

// Whether another draw has copies must not multiply a changing surface's points and ray structures by the shutter length.
TEST(PackageShutter, DenseSurfaceBesideCopies) {
  for (const bool moving : {false, true}) {
    eval::test::Rows p;
    p.camera();
    p.light(0, schema::LightKind::Directional);
    const auto u = p.b.param(0), v = p.b.param(1);
    p.surface(0, u, v, u * v * p.b.time(), 400);
    const auto table = p.table(3);
    p.formula(table, "centres", {u, moving ? p.b.time() : p.b.constant(0), p.b.constant(0)}, eval::test::Kind::Place);
    schema::CopiesT c;
    c.table = table, c.place = 0;
    schema::NodeKindUnion kind;
    kind.Set(std::move(c));
    p.mesh(p.add(std::move(kind), 0, "Copies"));
    const auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    const auto scene = scene::OpenedScene::open(package->file, diag);
    ASSERT_TRUE(scene) << eval::test::messages(diag);
    const auto d = Describer(scene).describe(3, {.shutter = {8, 180}, .size = {320, 180}, .lit = true}, diag);
    ASSERT_TRUE(d) << eval::test::messages(diag);
    EXPECT_EQ(scene::scene3_steps(*d), 2u);
    EXPECT_EQ(d->scene3->draw(0).kernel.steps(), 2u);
    ASSERT_TRUE(d->scene3->draw(1).copied);
    EXPECT_EQ(d->scene3->draw(1).copied->places->steps, moving ? 2u : 1u);
  }
}

// A copied child's own transform can vanish even though both the row and its parent are present.
TEST(PackageShutter, AChildOfACopyThatDisappearsNeedsAllTheSteps) {
  eval::test::Rows p;
  p.camera();
  const auto table = p.table(2);
  p.constants(table, "at", eval::test::Kind::Place, 3, {0, 0, 0, 1, 0, 0});
  schema::CopiesT c;
  c.table = table, c.place = 0;
  schema::NodeKindUnion kind;
  kind.Set(std::move(c));
  const auto child = p.mesh(p.add(std::move(kind), 0, "Copies"));
  const auto side = eval::max(p.b.constant(0), 3.25 - p.b.time() * 60.);
  p.base(child, schema::PropertyId::Scale, eval::test::expr({side.id, side.id, side.id}));
  const auto package = eval::test::build(p);
  ASSERT_TRUE(package);
  ir::Diagnostics diag;
  const auto scene = scene::OpenedScene::open(package->file, diag);
  ASSERT_TRUE(scene) << eval::test::messages(diag);
  const auto d = Describer(scene).describe(3, {.shutter = {8, 180}, .size = {320, 180}, .lit = true}, diag);
  ASSERT_TRUE(d) << eval::test::messages(diag);
  ASSERT_TRUE(d->scene3->draw(0).copied);
  EXPECT_EQ(d->scene3->draw(0).copied->below.size(), 8u);
}

// The lights at every step, worked out without the things that they shine on: a lamp that something carries and that changes, one that
// flashes between the two moments, a sky that dims and a fill, a picture all round that turns, a lantern whose changing glow the things
// about it send on. What a frame keeps of them is what the whole description at every step gives.
TEST_F(PackageTest, TheLightsAloneAreThoseOfTheWholeFrame) {
  using schema::LightKind;
  using schema::PropertyId;
  using eval::test::constant;
  enum class Case { None, Steady, Flash, Broken, Picture, Lantern };
  for (const Case of : {Case::None, Case::Steady, Case::Flash, Case::Broken, Case::Picture, Case::Lantern}) {
    SCOPED_TRACE(int(of));
    const bool flash = of == Case::Flash;
    eval::test::Package p;
    p.t().root = p.frames(10);
    p.base(p.camera(), PropertyId::Translation, constant({0, 0, 5}));
    const auto u = p.b.param(0), v = p.b.param(1), late = p.b.time() * 60;
    p.surface(0, u, v, u * v * p.b.time(), 24);
    if (of != Case::None) {
      const auto held = p.group(0);
      p.tween(held, PropertyId::Translation, p.t().root, constant({0, 0, 0}), constant({3, 1, 2}));
      const auto carried = p.light(held, LightKind::Ball);
      p.tween(carried, PropertyId::Power, p.t().root, constant({0}), constant({1000}));
      p.tween(carried, PropertyId::LightColor, p.t().root, constant({1, .5, .2}), constant({.1, .9, 1}));
      const auto sun = p.light(0, LightKind::Directional);
      p.base(sun, PropertyId::Illuminance, flash ? eval::test::expr({(1000 * eval::max(p.b.constant(0), 1 - eval::abs(late - 3.25) * 10)).id}) : constant({100}));
      if (of == Case::Picture) {
        const auto sky = p.light(0, LightKind::Environment);
        p.pkg->composition->nodes[sky]->kind.AsLight()->picture = std::make_unique<schema::ResourceRef>(p.ref(eval::test::half_data(4, 2, std::vector<std::uint16_t>(24, 0x3C00))));
        p.tween(sky, PropertyId::Rotation, p.t().root, constant({0, 0, 0, 1}), constant({0, 0, std::sqrt(.5), std::sqrt(.5)}));
        p.tween(sky, PropertyId::Illuminance, p.t().root, constant({2}), constant({.5}));
      } else {
        p.tween(p.light(0, LightKind::Sky), PropertyId::Illuminance, p.t().root, constant({500}), constant({0}));
      }
      if (of == Case::Lantern) {  // a glow is sent on where some light throws shadows
        const auto lantern = p.mesh(held);
        p.pkg->composition->nodes[sun]->kind.AsLight()->casts_shadows = true;
        p.tween(lantern, PropertyId::Emission, p.t().root, constant({5, 4, 3}), constant({50, 10, 3}));
      }
      p.base(p.light(0, LightKind::Fill), PropertyId::Illuminance, constant({3}));
      if (of == Case::Broken)  // no number at one step alone, which neither of the two moments is
        p.base(p.light(0, LightKind::Ball), PropertyId::Power, eval::test::expr({(100 * sqrt(eval::abs(late - 3.21875) - .01)).id}));
    }
    const auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(package->file, diag);
    ASSERT_TRUE(scene) << eval::test::messages(diag);
    scene::Worker worker(scene);
    for (const std::int64_t frame : {3, 7, 3}) {
      const auto two = worker.describe(frame, {2, 180}, diag);
      ASSERT_TRUE(two) << eval::test::messages(diag);
      const auto alone = worker.lights(*two, frame, {8, 180});
      if (of == Case::Broken && frame == 3) {
        EXPECT_FALSE(alone);
        continue;
      }
      const auto every = scene::Worker(scene).describe(frame, {8, 180}, diag);
      ASSERT_TRUE(alone && every) << eval::test::messages(diag);
      if (of != Case::None) EXPECT_GE(scene::light_steps(*alone->scene3).value_or(0), 8u);
      EXPECT_EQ(!!alone->scene3->picture, of == Case::Picture);
      if (of == Case::Lantern) EXPECT_EQ(alone->scene3->sent.light.values.size(), 8u);
      ASSERT_EQ(scene::same_lights(*two, *alone), scene::same_lights(*two, *every)) << frame;
      EXPECT_EQ(scene::same_lights(*two, *alone), !(flash && frame == 3)) << frame;
      if (scene::same_lights(*two, *alone)) EXPECT_EQ(scene::with_still_light(*two, *alone)->digest, scene::with_still_light(*two, *every)->digest) << frame;
    }
  }
}

// Light that shines between the two moments alone is in neither of their descriptions, nor what stands in its way: a frame that has
// some is described at every step, as dense as it may be.
TEST_F(PackageTest, ADenseSurfaceUnderAFlashIsDescribedAtEveryStep) {
  using schema::LightKind;
  for (const LightKind kind : {LightKind::Directional, LightKind::Fill, LightKind::Sky})
    for (const bool flash : {false, true}) {
      eval::test::Package p;
      p.t().root = p.frames(10);
      p.camera();
      p.base(p.light(0, LightKind::Directional), schema::PropertyId::Illuminance, eval::test::constant({1}));
      const auto u = p.b.param(0), v = p.b.param(1), late = p.b.time() * 60;  // in frames
      p.surface(0, u, v, u * v * p.b.time(), 400);
      const auto shines = flash ? 1000 * eval::max(p.b.constant(0), 1 - eval::abs(late - 3.25) * 10) : p.b.constant(1000);
      p.base(p.light(0, kind), schema::PropertyId::Illuminance, eval::test::expr({shines.id}));
      const auto package = eval::test::build(p);
      ASSERT_TRUE(package);
      ir::Diagnostics diag;
      const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(package->file, diag);
      ASSERT_TRUE(scene) << eval::test::messages(diag);
      const auto d = Describer(scene).describe(3, {.shutter = {8, 180}, .size = {320, 180}, .lit = true}, diag);
      ASSERT_TRUE(d) << eval::test::messages(diag);
      EXPECT_EQ(scene::scene3_steps(*d), flash ? 8u : 2u) << int(kind);
      EXPECT_EQ(scene::light_steps(*d->scene3), flash ? 8u : 1u) << int(kind);
      EXPECT_EQ(d->scene3->lamps.size(), kind == LightKind::Directional ? 2u : 1u);
      EXPECT_EQ(d->around != nullptr, kind != LightKind::Directional) << int(kind);
    }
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
std::shared_ptr<const scene::OpenedScene> flat_scene(bool over_a_mesh = false, bool by_a_panel = false) {
  using eval::test::constant;
  using schema::PropertyId;
  eval::test::Package p;
  const auto span = p.frames(10);
  p.t().root = span;
  if (over_a_mesh) p.camera(), p.mesh(0);
  if (by_a_panel) {
    const auto panel = p.light(0, schema::LightKind::Rectangle);
    auto& of = *p.pkg->composition->nodes[panel]->kind.AsLight();
    of.width = of.height = 1;
    p.base(panel, PropertyId::Power, constant({900}));
  }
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
    const auto& data = frame->contexts[0]->producers;
    EXPECT_FALSE(data.view);
    EXPECT_FALSE(data.coverage);
    ASSERT_TRUE(data.overlay);
    EXPECT_GE(data.overlay->sections(), 1u);
    for (const auto& step : frame->contexts[0]->description->overlay) EXPECT_FALSE(data.overlay->find(step->hash));
  }
  EXPECT_NE(moving->frameKey, held->frameKey);
  EXPECT_EQ(held->frameKey, again->frameKey);
  EXPECT_NE(held->contexts[0]->producers.overlay, again->contexts[0]->producers.overlay);
}

// Every kind that is there on a class is named by the preset, kept layers with the frame's own parts too.
TEST_F(PackageTest, APresetHoldsWithKeptLayersOnEveryClass) {
  for (const auto c : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) {
    Parts parts;
    parts.overlay = coverage2d::kGroup, parts.layers = true;
    const auto r = add_kernels(*make_registry(c, parts), workers->brought.formulas);
    for (const char* preset : {"preview", "master-1080p"}) {
      std::string why;
      EXPECT_TRUE(graph::resolve_preset(graph::builtin_preset(preset, *r).value(), *r, c, gpu::trace::factsFor(c), &why)) << gpu::className(c) << " " << preset << ": " << why;
    }
  }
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
    const auto kernels = add_kernels(*today, workers->brought.formulas);  // the masters name a scene's own formula kernels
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

// Frames of a scene as its source describes them.
struct Asked {
  gpu::DeviceClass cls = gpu::DeviceClass::VulkanCore;
  std::string overlay = coverage2d::kGroup;
  std::uint32_t steps = 1;
  bool ids = false, picture = true;
  OverlayStores kept = {};
  bool measured = false;
};
std::vector<std::shared_ptr<const loop::Described>> described(std::shared_ptr<const scene::OpenedScene> scene,
                                                              std::vector<std::int64_t> frames, const Asked& o = {}) {
  Parts parts;
  parts.overlay = o.overlay;
  auto registry = make_registry(o.cls, parts);
  if (scene->may_finish()) registry = add_finish(*registry);
  if (o.measured) registry = add_meter(*registry);
  auto input = graph::builtin_preset("preview", *registry).value();
  input.settings->shutter_steps = o.steps;
  std::string why;
  auto preset = graph::resolve_preset(input, *registry, o.cls, gpu::trace::factsFor(o.cls), &why);
  EXPECT_TRUE(preset) << why;
  std::shared_ptr device = gpu::trace::TraceDevice::running(o.cls);
  const auto engine = std::shared_ptr<loop::Engine>(new loop::Engine(*device, {}), [device](loop::Engine* e) { delete e; });
  auto store = engine->residents();
  const auto count = std::uint32_t(frames.size());
  graph::TodayRoots roots{.ids = o.ids, .ids_alone = o.ids && !o.picture};
  roots.measured = o.measured;
  if (o.picture) roots.outputs = {graph::OutputKind::Rgba8};
  PackageSource source(std::make_shared<SceneWorkers>(scene), std::move(frames), registry,
                       std::make_shared<const graph::ResolvedPreset>(std::move(*preset)), store, std::move(roots), ViewBounds::Whole,
                       Positions::Frames, {}, o.kept);
  std::vector<std::shared_ptr<const loop::Described>> out;
  for (std::uint32_t pos = 0; pos < count; ++pos) {
    // A frame that holds a mesh needs the engine and the device to let go of it, and its nodes' kinds are the registry's: each
    // keeps them for as long.
    auto frame = source.describe(0, pos);
    const loop::Described* at = frame.get();
    out.emplace_back(at, [engine, registry, frame = std::move(frame)](const loop::Described*) mutable { frame.reset(); });
    EXPECT_TRUE(out.back()->refusal.empty()) << out.back()->refusal;
  }
  return out;
}

// A frame that is measured has the meter in its picture's place, over what the composite reads, and nothing of its finish.
TEST_F(PackageTest, AMeasuredFrameIsTheMetersOfTheViewOrOfThePicture) {
  using P = schema::PropertyId;
  for (const bool mesh : {false, true}) {
    SCOPED_TRACE(mesh);
    eval::test::Package p;
    p.t().root = p.frames(4);
    if (mesh) p.camera(), p.mesh(0);
    p.base(p.path(0, eval::test::unit_square()), P::StrokeWidth, eval::test::constant({.1}));
    const auto f = p.picture_finish();
    p.base(f, P::Exposure, eval::test::constant({2}));
    p.base(f, P::Halation, eval::test::constant({.1}));
    const auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(package->file, diag);
    ASSERT_TRUE(scene) << eval::test::messages(diag);
    const auto frame = described(scene, {1}, {.measured = true})[0];
    ASSERT_TRUE(frame->graph);
    std::map<std::string, std::vector<const graph::Node*>> nodes;
    for (const graph::Node& n : frame->graph->nodes()) nodes[n.kind->id].push_back(&n);
    ASSERT_EQ(nodes[view3d::kMeter].size(), 1u);
    EXPECT_EQ(&frame->graph->picture(), nodes[view3d::kMeter][0]);
    const auto given = [&](std::size_t port) { return nodes[view3d::kMeter][0]->inputs[port].at(0).from != graph::Input::From::Absent; };
    EXPECT_EQ((std::array{given(0), given(1), given(2), given(3)}), (std::array{mesh, mesh, !mesh, mesh}));
    EXPECT_EQ(nodes[loop::kFinish].size(), 0u);
    EXPECT_EQ(nodes[view3d::kGlowLight].size() + nodes[loop::kFinishSource].size(), 0u);
  }
}

// A finish in a frame's graph: over the composite, with what is fixed to the frame over it, which the 2D nodes draw as they draw
// the overlay. Before it begins, a flat frame is that of the scene without one; with 3D, which may show light above white, its
// caption lies over the finish at rest already.
TEST_F(PackageTest, AFinishStandsOverTheCompositeAndUnderWhatIsFixedToTheFrame) {
  using eval::test::constant;
  using P = schema::PropertyId;
  const auto shot = [](bool mesh, bool finish) {
    eval::test::Package p;
    const auto fades = p.frames(4);
    p.t().root = p.seq({p.frames(2), fades, p.frames(6)});
    const auto view = p.group();
    p.pkg->composition->view_group = view;
    if (mesh) p.camera(), p.mesh(0);
    p.base(p.path(view, eval::test::unit_square()), P::StrokeWidth, constant({.1}));
    const auto caption = p.path(0, eval::test::unit_square());
    p.base(caption, P::StrokeWidth, constant({.2}));
    if (finish) {
      const auto f = p.picture_finish({caption});
      p.tween(f, P::Exposure, fades, constant({0}), constant({-1}));
      p.tween(f, P::Halation, fades, constant({0}), constant({.1}));
    }
    auto package = eval::test::build(p);
    ir::Diagnostics diag;
    return package ? scene::OpenedScene::open(std::move(package->file), diag) : nullptr;
  };
  for (const bool mesh : {false, true})
    for (const char* overlay : {overlay2d::kGroup, coverage2d::kGroup})
      for (const std::uint32_t steps : {1u, 8u}) {
        SCOPED_TRACE(std::string(overlay) + (mesh ? ", 3D, " : ", flat, ") + std::to_string(steps) + " steps");
        const auto scene = shot(mesh, true), bare = shot(mesh, false);
        ASSERT_TRUE(scene && bare);
        const Asked with{.overlay = overlay, .steps = steps};
        const auto f = described(scene, {0, 8}, with), plain = described(bare, {0}, with);
        ASSERT_TRUE(f[0]->graph && f[1]->graph && plain[0]->graph);
        if (mesh) EXPECT_TRUE(f[0]->contexts[0]->description->finish && f[0]->contexts[0]->description->finish->fixed);
        else EXPECT_EQ(f[0]->frameKey, plain[0]->frameKey);
        const auto& d = *f[1]->contexts[0]->description;
        ASSERT_TRUE(d.finish && d.finish->fixed);
        EXPECT_EQ(d.finish->fixed->draws.size(), d.overlay.at(0)->draws.size());
        std::map<std::string, std::vector<const graph::Node*>> nodes;
        for (const graph::Node& n : f[1]->graph->nodes()) nodes[n.kind->id].push_back(&n);
        EXPECT_EQ(nodes[loop::kFinish].size(), 1u);
        // The glow of a frame with 3D starts from a view and the overlay over it, a flat one's from the picture.
        EXPECT_EQ(nodes[loop::kFinishSource].size(), mesh ? 0u : 1u);
        ASSERT_EQ(nodes[view3d::kGlowLight].size(), mesh ? 1u : 0u);
        if (mesh) {
          const graph::Node& glow = *nodes[view3d::kGlowLight][0];
          EXPECT_EQ(std::ranges::count_if(glow.inputs, [](const auto& port) { return !port.empty() && port[0].from != graph::Input::From::Absent; }), 2);
          EXPECT_EQ(glow.params[1].f[0], .5f);
        }
        EXPECT_EQ(nodes["engine.overlay2d"].size(), 2u);
        ASSERT_EQ(nodes["engine.composite"].size(), 1u);
        EXPECT_EQ(graph::look_exposure(nodes["engine.composite"][0]->params[2].u), mesh ? .5f : 1.f);  // only a look sees it
        const auto& made = f[1]->contexts[0]->producers;
        for (const ir::Hash& step : {d.overlay[0]->hash, d.finish->fixed->hash}) {
          if (made.coverage) {
            const auto* drawn = made.coverage->build(step, *f[1]->contexts[0]);
            EXPECT_TRUE(drawn && drawn->error.empty() && !drawn->lists.tiles.empty());
            const auto* front = made.coverage->front(step, *f[1]->contexts[0]);
            EXPECT_TRUE(front && front->upload.refusal.empty());
          } else {
            const auto* drawn = made.overlay->build(step, d.view->frame_size, *f[1]->contexts[0]);
            EXPECT_TRUE(drawn && drawn->error.empty() && drawn->words);
          }
        }
      }
}

// Under a finish an overlay holds light above white. What a draw paints with, a blurred picture or a kept part, holds none: a
// light in a blurred picture ends at white, and what may pass it is drawn and not kept.
TEST_F(PackageTest, LightAboveWhiteIsInNoPicture) {
  using eval::test::constant;
  using P = schema::PropertyId;
  enum What { Soft, Bright, Adds };
  for (const What what : {Soft, Bright, Adds})
    for (const bool finish : {false, true}) {
      if (!finish && what != Adds) continue;  // no brightness is above 1 without one
      SCOPED_TRACE(std::to_string(what) + (finish ? " under a finish" : ""));
      eval::test::Package p;
      p.t().root = p.frames(60);
      const auto space = p.group();
      std::uint32_t above = space;
      if (what == Soft) {
        above = p.group();
        p.pkg->composition->nodes[above]->part = schema::Part::Source;
        p.whole_picture(space, p.soft_picture(above, {0.1, 0.1}));
      } else if (what == Adds) {
        above = p.group(space);
        p.pkg->composition->nodes[above]->isolate = true;
      }
      for (int k = 0; k < 12; ++k) {
        const auto square = p.path(above, eval::test::unit_square());
        p.base(square, P::Scale, constant({12, 8, 1}));
        p.base(square, P::FillOpacity, constant({0.5}));
        if (what == Adds) p.pkg->composition->nodes[square]->blend = schema::BlendMode::Plus;
        else if (k % 2) p.base(square, P::Brightness, constant({5}));
      }
      p.tween(space, P::Translation, p.t().root, constant({0, 0, 0}), constant({3, 0, 0}));
      if (finish) p.base(p.picture_finish({}), P::Bloom, constant({.25}));
      const auto package = eval::test::build(p);
      ASSERT_TRUE(package);
      ir::Diagnostics diag;
      const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(package->file, diag);
      ASSERT_TRUE(scene) << eval::test::messages(diag);
      Describer describer(scene);
      const auto d = describer.describe(30, {.shutter = {1, 180}, .kept = Kept::All}, diag);
      ASSERT_TRUE(d) << eval::test::messages(diag);
      const auto& draws = d->overlay[0]->draws;
      EXPECT_EQ(d->overlay[0]->above, finish);
      if (what == Soft || !finish) EXPECT_EQ(draws.size(), 1u);
      else EXPECT_GE(draws.size(), 12u);  // each drawn, with its stroke
      if (what != Soft) continue;
      ASSERT_TRUE(draws[0]->picture && draws[0]->picture->soft);
      for (const scene::Draw2& in : draws[0]->picture->soft->content->draws) EXPECT_EQ(in.brightness, 1.f);
      const auto f = described(scene, {30})[0];  // its pictures are drawn on the CPU too
      EXPECT_TRUE(f->contexts[0]->producers.coverage->build(d->overlay[0]->hash, *f->contexts[0]));
    }
}

// What is fixed over a finish is as it is in the middle of the shutter, whether the frame is described at two moments or eight.
TEST_F(PackageTest, WhatIsFixedOverAFinishStandsInTheShuttersMiddle) {
  using eval::test::constant;
  using P = schema::PropertyId;
  eval::test::Package p;
  p.t().root = p.frames(8);
  p.camera();
  const auto mesh = p.mesh(0);
  p.tween(mesh, P::Translation, p.t().root, constant({0, 0, 0}), constant({1, 0, 0}));
  const auto caption = p.path(0, eval::test::unit_square());
  p.tween(caption, P::Translation, p.t().root, constant({0, 0, 0}), constant({8, 0, 0}));
  p.base(p.picture_finish({caption}), P::Bloom, constant({.25}));
  auto package = eval::test::build(p);
  ASSERT_TRUE(package);
  ir::Diagnostics diag;
  const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(std::move(package->file), diag);
  ASSERT_TRUE(scene) << eval::test::messages(diag);
  Describer describer(scene);
  Blur blur{.shutter = {8, 180}};
  const auto eight = describer.describe(3, blur, diag);
  blur.size = {1920, 1080}, blur.lit = true;
  const auto two = describer.describe(3, blur, diag);
  ASSERT_TRUE(eight && two) << eval::test::messages(diag);
  ASSERT_EQ(scene::moving_steps(*two), 2u);
  ASSERT_TRUE(eight->finish && eight->finish->fixed && two->finish && two->finish->fixed);
  EXPECT_FLOAT_EQ(two->finish->fixed->draws[0]->transform[4], eight->finish->fixed->draws[0]->transform[4]);
  EXPECT_EQ(two->finish->earlier, nullptr);
}

// Whatever a finish says is in the frame's key, over 3D and over a flat picture: two that differ share no picture.
TEST_F(PackageTest, EveryNumberOfAFinishIsInTheKey) {
  using eval::test::constant;
  using P = schema::PropertyId;
  const std::pair<P, std::vector<double>> said[] = {
      {P::Bloom, {.25}}, {P::Bloom, {.5}}, {P::BloomFrom, {.5}}, {P::Halation, {.25}}, {P::Glare, {.25}}, {P::Vignette, {.5}}, {P::Contrast, {2}}, {P::ContrastAround, {.5}}, {P::Saturation, {.5}}, {P::ContrastColor, {.5}}, {P::Exposure, {-1}},
      {P::TintDarks, {0, 0, .125}}, {P::TintDarks, {0, .125, 0}}, {P::TintLights, {0, 0, .125}}, {P::TintLights, {.125, 0, 0}}, {P::FilmGrain, {.125}}};
  for (const bool mesh : {false, true}) {
    std::map<std::uint64_t, std::string> keys;
    using Said = std::vector<std::pair<P, std::vector<double>>>;
    const auto key_of = [&](const std::string& name, const Said& numbers) {
      eval::test::Package p;
      p.t().root = p.frames(4);
      const auto view = p.group();
      p.pkg->composition->view_group = view;
      if (mesh) p.camera(), p.mesh(0);
      p.path(view, eval::test::unit_square());
      const auto f = p.picture_finish({});
      for (const auto& [id, value] : numbers) p.base(f, id, constant(value));
      auto package = eval::test::build(p);
      ASSERT_TRUE(package);
      ir::Diagnostics diag;
      const std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open(std::move(package->file), diag);
      ASSERT_TRUE(scene) << eval::test::messages(diag);
      for (const std::int64_t frame : {1, 2}) {
        const auto [at, is_new] = keys.emplace(described(scene, {frame})[0]->frameKey, name);
        // A finish draws a frame as the one before it, but for its grain.
        EXPECT_EQ(is_new, frame == 1 || name.ends_with("grain")) << name << " is " << at->second;
      }
    };
    // Beside a bloom and a contrast, without which their own two others say nothing.
    const Said base{{P::Bloom, {.125}}, {P::Contrast, {1.5}}};
    key_of("nothing", base);
    for (std::size_t k = 0; k < std::size(said); ++k) {
      auto numbers = base;
      const auto& [id, value] = said[k];
      const auto same = std::ranges::find(numbers, id, &std::pair<P, std::vector<double>>::first);
      if (same != numbers.end()) same->second = value;
      else numbers.emplace_back(id, value);
      key_of(std::to_string(k) + (id == P::FilmGrain ? ": grain" : ""), numbers);
    }
  }
}

// Where the GPU has a 3D view to draw, the CPU keeps the light steps.
TEST_F(PackageTest, TheGpuDrawsLightStepsUnlessItHasAViewToDraw) {
  const auto light = [&](bool over_a_mesh) {
    const auto scene = flat_scene(over_a_mesh);
    const auto f = scene ? described(scene, {1})[0] : nullptr;
    const auto* drawn = f && !f->contexts.empty() ? f->contexts[0]->producers.coverage.get() : nullptr;
    EXPECT_TRUE(drawn);
    return drawn ? std::optional(drawn->light_steps()) : std::nullopt;
  };
  EXPECT_EQ(light(false), coverage2d::LightSteps::Gpu);
  EXPECT_EQ(light(true), coverage2d::LightSteps::Cpu);
}

// Which entity each pixel is of, with no picture beside it: what the blurred frame's first step has, composited once.
TEST_F(PackageTest, IdsAloneAreTheFirstStepsOnly) {
  const auto scene = flat_scene(true);
  ASSERT_TRUE(scene);
  const auto nodes = [](const loop::Described& f, const std::string& kind) {
    std::vector<const graph::Node*> out;
    for (const graph::Node& n : f.graph->nodes())
      if (n.kind->id == kind) out.push_back(&n);
    return out;
  };
  const auto both = described(scene, {1}, {.steps = 4, .ids = true})[0], alone = described(scene, {1}, {.steps = 4, .ids = true, .picture = false})[0];
  ASSERT_EQ(both->contexts[0]->description->overlay.size(), 4u);
  EXPECT_EQ(nodes(*both, "engine.overlay2d").size(), 4u);
  const auto overlay = nodes(*alone, "engine.overlay2d");
  ASSERT_EQ(overlay.size(), 1u);
  EXPECT_EQ(overlay[0]->params[0], graph::Value::of(alone->contexts[0]->description->overlay[0]->hash));
  EXPECT_EQ(alone->graph->nodes().size(), 3u) << "the view, the overlay and their composite";
  ASSERT_EQ(alone->graph->roots().size(), 1u);
  EXPECT_EQ(alone->graph->roots()[0].kind, graph::RootKind::Ids);
  // Nor does it need a pass for light, not even for that which no other than the lit view draws.
  const auto by_a_panel = flat_scene(true, true);
  ASSERT_TRUE(by_a_panel);
  const auto lit = described(by_a_panel, {1}, {})[0], dark = described(by_a_panel, {1}, {.ids = true, .picture = false})[0];
  EXPECT_EQ(lit->contexts[0]->description->scene3->lamps.size(), 1u);
  EXPECT_EQ(nodes(*lit, view3d::kLitClean).size(), 1u);
  EXPECT_FALSE(scene::lit(*dark->contexts[0]->description->scene3));
  EXPECT_EQ(dark->contexts[0]->description->scene3->draw_count, lit->contexts[0]->description->scene3->draw_count);
  EXPECT_EQ(nodes(*dark, "engine.view3d").size(), 1u);
  EXPECT_EQ(dark->graph->nodes().size(), 3u);
  // What stands in the world is drawn there with the overlay, and needs no pass of its own.
  const auto stands = moving_layer(true);
  ASSERT_TRUE(stands);
  const auto layer = described(stands, {7}, {.steps = 4, .ids = true, .picture = false})[0];
  EXPECT_TRUE(layer->contexts[0]->description->world.empty());
  ir::Diagnostics diag;
  EXPECT_EQ(layer->contexts[0]->description->overlay[0]->draws.size(), Describer(stands).describe(7, {}, diag)->world.at(0).content->draws.size());
  EXPECT_EQ(nodes(*layer, "engine.overlay2d").size(), 1u);
  EXPECT_EQ(layer->graph->nodes().size(), 2u) << "the overlay and its composite";
}

// What an edit's first picture finds of the render before it: another package's, whose content is the same but for an
// animation, beside a job that still runs.
TEST_F(PackageTest, SourcesOfSeveralPackagesShareWhatTheCallerKeeps) {
  const auto before = flat_scene(), after = flat_scene();
  ASSERT_TRUE(before && after && before != after);
  auto kept = OverlayStores::make();
  kept.refused = std::make_shared<coverage2d::ProcessorTally>();
  const auto laid_out = [&](const loop::Described& f) {
    const auto& step = f.contexts[0]->description->overlay[0]->hash;
    EXPECT_TRUE(f.contexts[0]->producers.coverage->build(step, *f.contexts[0]));  // the CPU's member too, whose outlines are kept
    const auto* front = f.contexts[0]->producers.coverage->front(step, *f.contexts[0]);
    EXPECT_TRUE(front && front->upload.refusal.empty());
    std::vector<std::byte> bytes(front ? 4 * std::size_t(front->upload.path_words) : 0);
    if (front) coverage2d::bin::write_paths(front->upload, bytes);
    return bytes;
  };
  const Asked with{.kept = kept};
  const auto first = laid_out(*described(before, {1}, with)[0]);
  EXPECT_FALSE(first.empty());
  const auto outlines = kept.outlines->built();
  const auto bytes = kept.paths->bytes();
  EXPECT_EQ(outlines, 2u);
  EXPECT_GT(bytes, 0u);
  std::vector<std::future<std::vector<std::byte>>> jobs;
  for (int i = 0; i < 4; ++i)
    jobs.push_back(std::async(std::launch::async, [&, i] { return laid_out(*described(i % 2 ? before : after, {2 + i}, with)[0]); }));
  for (auto& j : jobs) EXPECT_EQ(j.get(), first);  // the same paths, elsewhere
  EXPECT_EQ(kept.outlines->built(), outlines);
  EXPECT_EQ(kept.paths->bytes(), bytes);
  EXPECT_EQ(laid_out(*described(after, {3})[0]), first);  // and what a source of its own makes
  EXPECT_EQ(kept.plans->misses(), 1u) << "the frames of both packages have one shape";
  EXPECT_EQ(described(before, {1}, with)[0]->plan, described(after, {3}, with)[0]->plan);
  // Its frames tell the caller what the processor drew, where it asks.
  EXPECT_TRUE(described(after, {3}, with)[0]->contexts[0]->producers.on_processor);
  EXPECT_FALSE(described(after, {3})[0]->contexts[0]->producers.on_processor);
}

// The tables' passes follow the levels of their formulas, which no kernel says: a memo of plans tells two scenes' apart by it.
TEST_F(PackageTest, TheLevelsOfATablesFormulasAreInItsRegistrysHash) {
  const auto hash = [](std::uint32_t after) {
    auto ask = std::make_shared<eval::RowAsk>();
    eval::RowPlan::Value v;
    v.of = eval::RowPlan::Value::Of::Formula, v.graph = std::make_shared<const eval::Graph>(), v.after = after;
    ask->plan.values = {v};
    const std::shared_ptr<const eval::RowAsk> asks[] = {ask};
    return add_rows(*make_registry(gpu::DeviceClass::VulkanCore), rows::Package::open(asks))->content_hash();
  };
  EXPECT_EQ(hash(0), hash(0));
  EXPECT_NE(hash(0), hash(1));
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
    const auto& context = *frames[i]->contexts[0];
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
  auto of = workers;
  const auto in_steps = std::make_shared<InSteps>();
  const auto refusal = [&](const char* output, graph::OutputKind kind, bool chosen = true, bool cache_write = false, const char* view = "") {
    auto input = graph::builtin_preset("preview", *registry).value();
    input.settings->view_transform = view;
    input.settings->output_transform = output;
    if (chosen) loop::choose_output(input);
    auto resolved = graph::resolve_preset(input, *registry, cls, device->facts());
    EXPECT_TRUE(resolved);
    PackageSource source(of, {0}, registry, std::make_shared<const graph::ResolvedPreset>(std::move(*resolved)), store,
                         {{kind}, cache_write, false}, ViewBounds::Whole, Positions::Runs, {}, {}, {}, {}, Kept::All, in_steps);
    const auto frame = source.describe(0, 0);
    if (!frame->refusal.empty()) EXPECT_TRUE(frame->refusal.contains(output)) << frame->refusal;
    return frame->refusal;
  };
  using enum graph::OutputKind;
  for (const char* output : {"Rec.709", "Display P3"}) {
    EXPECT_EQ(refusal(output, Surface10), "");
    for (const auto kind : {Rgba8, Nv12, Surface}) EXPECT_TRUE(refusal(output, kind).contains("only a video of 10 bits"));
    EXPECT_TRUE(refusal(output, Surface10, true, true).contains("only a video of 10 bits"));
    EXPECT_TRUE(refusal(output, Surface10, false).contains("names no output kind"));  // it would be drawn as sRGB
  }
  // The scene has a lit mesh, which each look can show there, and a transform that ends at white can not.
  EXPECT_EQ(refusal("PQ", Surface10), "");
  for (const ir::Look& l : ir::kLooks) EXPECT_EQ(refusal("PQ", Surface10, true, false, l.view_transform.data()), "") << l.name;
  EXPECT_TRUE(refusal("PQ", Surface10, true, false, "ACES 2.1").contains("on PQ, 3D light is shown by the looks film, vivid and soft"));
  EXPECT_EQ(refusal("sRGB", Surface10, true, false, "ACES 2.1"), "");
  {
    // A scene whose only light is in the air.
    using eval::test::constant;
    eval::test::Package p;
    p.t().root = p.frames(4);
    p.base(p.camera(), schema::PropertyId::Translation, constant({0, 0, 9}));
    p.base(p.density(schema::DensityKind::Halo), schema::PropertyId::LightColor, constant({4, 2, 1}));
    auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    const auto air = scene::OpenedScene::open(std::move(package->file), diag);
    ASSERT_TRUE(air) << eval::test::messages(diag);
    of = std::make_shared<SceneWorkers>(air);
    EXPECT_EQ(refusal("PQ", Surface10), "");
    EXPECT_TRUE(refusal("PQ", Surface10, true, false, "ACES 2.1").contains("on PQ, 3D light is shown by the looks film, vivid and soft"));
    of = workers;
  }
  {
    // A view of light is made as for an sRGB screen, which each transform is for, and that it ends there is told once.
    using eval::test::constant;
    eval::test::Package p;
    p.t().root = p.frames(4);
    const auto eye = p.camera();
    p.base(eye, schema::PropertyId::Translation, constant({0, 0, 9}));
    const auto halo = p.density(schema::DensityKind::Halo);
    p.base(halo, schema::PropertyId::LightColor, constant({4, 2, 1}));
    schema::ViewT v;
    v.camera = p.camera();
    p.base(v.camera, schema::PropertyId::Translation, constant({0, 0, 7}));
    const auto footage = p.view(std::move(v));
    auto from = std::make_unique<schema::ProvenanceT>();
    from->file = "inset.py", from->line = 7;
    p.pkg->composition->nodes[footage]->provenance = std::move(from);
    const auto inset = p.path(0, eval::test::unit_square());
    p.base(inset, schema::PropertyId::FillOpacity, constant({1}));
    p.paint_with(inset, true, p.video_paint(footage), schema::PaintUnit::Box);
    auto package = eval::test::build(p);
    ASSERT_TRUE(package);
    ir::Diagnostics diag;
    const auto shown = scene::OpenedScene::open(std::move(package->file), diag);
    ASSERT_TRUE(shown) << eval::test::messages(diag);
    of = std::make_shared<SceneWorkers>(shown);
    EXPECT_EQ(refusal("PQ", Surface10), "");
    ir::Diagnostics told;
    in_steps->tell(told);
    ASSERT_EQ(told.items().size(), 1u) << eval::test::messages(told);
    EXPECT_EQ(told.items()[0].code->code, "VIEW_ENDS_AT_WHITE");
    EXPECT_EQ(told.items()[0].file, "inset.py");
    EXPECT_EQ(told.items()[0].line, 7u);
    EXPECT_EQ(refusal("Display P3", Surface10), "");
    ir::Diagnostics none;
    in_steps->tell(none);
    EXPECT_TRUE(none.items().empty());
    of = workers;
  }
  EXPECT_TRUE(refusal("HLG", Surface10).contains("Display P3")) << "the names there are";
  EXPECT_EQ(refusal("sRGB", Surface10), "");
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

// A film's shots have frames of the same numbers, and a frame may be made more than once.
TEST(InSteps, CountsEachShotsFramesOnceAndNamesTheEarliest) {
  const auto all = std::make_shared<InSteps>();
  InSteps area(all, "shot area"), proof(all, "shot proof");
  const InSteps::Why many{"too many things stand there", "Take some away.", {}};
  proof.add(many, 8, 12);
  area.add(many, 8, 12);
  area.add(many, 8, 9);
  area.add(many, 8, 12);
  const std::vector<InSteps::Shown> shown{{"shot area", 8}, {"shot area", 9}, {"shot proof", 9}};
  std::vector<media::BlurSteps> of;
  for (std::size_t k = 0; k < shown.size(); ++k)
    for (const auto& s : all->of(shown[k], std::int64_t(k))) media::addSteps(of, s);
  ASSERT_EQ(of.size(), 1u);
  EXPECT_EQ(of[0].frames, (std::vector<std::pair<std::int64_t, std::int64_t>>{{1, 2}}));
  ir::Diagnostics diag;
  all->tell(diag);
  all->tell(diag);
  ASSERT_EQ(diag.items().size(), 1u);
  EXPECT_EQ(diag.items()[0].message, "Motion blur drew shot area, frame 9 and 2 more as 8 whole pictures each, because too many things stand there. "
                                     "That can take several times as long as usual. Take some away.");
}

// Each thing for which a frame is drawn at every step of its shutter says so to the author, by its name and line; and no other frame does.
TEST(InSteps, SaysWhatInTheSceneAsksForEveryStep) {
  using eval::test::constant;
  using P = schema::PropertyId;
  using Made = std::function<void(eval::test::Package&)>;
  constexpr std::int64_t kFrame = 30;
  struct With {
    std::uint32_t width = 320, height = 180, steps = 8;
    bool two_views = true;
    InSteps::Why plainly{};
  };
  const auto from = [](eval::test::Package& p, std::uint32_t node, std::uint32_t line, const char* key = "") {
    auto at = std::make_unique<schema::ProvenanceT>();
    at->file = "scene.py", at->line = line;
    p.pkg->composition->nodes[node]->provenance = std::move(at), p.pkg->composition->nodes[node]->key = key;
    return node;
  };
  const auto moves = [](eval::test::Package& p, std::uint32_t node) { p.tween(node, P::Translation, p.t().root, constant({0, 0, 0}), constant({9, 0, 0})); };
  const auto told = [&](const Made& make, const With& with) {
    eval::test::Rows p;
    p.base(p.camera(), P::Translation, constant({0, 0, 10}));
    make(p);
    const auto package = eval::test::build(p);
    ir::Diagnostics diag;
    const std::shared_ptr<const scene::OpenedScene> scene = package ? scene::OpenedScene::open(package->file, diag) : nullptr;
    std::vector<media::BlurSteps> out;
    if (!scene) return ADD_FAILURE() << eval::test::messages(diag), out;
    auto device = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
    loop::Engine engine(*device, {});
    Parts parts;
    parts.overlay = "coverage2d", parts.rays = true;
    parts.rows = rows::Package::open(scene->row_asks());  // of the lines
    auto registry = make_registry(gpu::DeviceClass::VulkanCore, parts);
    if (with.two_views) registry = add_two_views(*registry);
    auto input = graph::builtin_preset("preview", *registry).value();
    auto& settings = *input.settings;
    settings.shutter_steps = with.steps, settings.shutter_angle = 180, settings.output_width = with.width, settings.output_height = with.height;
    auto facts = gpu::trace::factsFor(gpu::DeviceClass::VulkanCore);
    facts.rays.enabled = true;
    std::string why;
    auto preset = graph::resolve_preset(input, *registry, gpu::DeviceClass::VulkanCore, facts, &why);
    if (!preset) return ADD_FAILURE() << why, out;
    const auto in_steps = std::make_shared<InSteps>();
    in_steps->plainly(with.plainly);
    PackageSource source(std::make_shared<SceneWorkers>(scene), {kFrame}, registry, std::make_shared<const graph::ResolvedPreset>(std::move(*preset)), engine.residents(),
                         {{graph::OutputKind::Rgba8}, false, false, with.two_views}, ViewBounds::Whole, Positions::Runs, {}, {}, {}, {}, Kept::Worlds, in_steps);
    EXPECT_EQ(source.describe(0, 0)->refusal, "");
    for (const auto& s : in_steps->of({"", kFrame}, 0)) media::addSteps(out, s);
    for (auto& s : out) media::nameThings(s, std::array{scene->container().package()});
    return out;
  };
  const auto one = [&](const Made& make, const std::string& why, const std::vector<std::string>& things, const With& with = {}) {
    const auto all = told(make, with);
    if (why.empty()) {
      EXPECT_TRUE(all.empty()) << media::stepsTold(all[0], "it", false);
      return;
    }
    ASSERT_EQ(all.size(), 1u);
    EXPECT_EQ(all[0].why, why);
    std::vector<std::string> named;
    for (const auto& t : all[0].things) named.push_back(t.what);
    EXPECT_EQ(named, things);
    EXPECT_EQ(all[0].pictures, with.steps);
  };
  const Made ball = [&](eval::test::Package& p) { moves(p, p.mesh(0)); };
  const auto flat = [&](eval::test::Package& p) {
    const auto square = p.path(0, eval::test::unit_square());
    p.base(square, P::FillOpacity, constant({1}));
    return square;
  };
  const auto fog = [&](eval::test::Package& p) { p.base(from(p, p.density(schema::DensityKind::Haze, true), 12, "fog"), P::Strength, constant({.1})); };
  // A flat square on a plane in the scene, which has a form of its own in 3D unless it has an outline.
  const auto card = [&](eval::test::Package& p, bool outline) {
    const auto plane = from(p, p.group(0, schema::Embedding::PlanarInWorld), 9), square = p.path(plane, eval::test::unit_square());
    p.base(square, P::FillOpacity, constant({1})), p.base(square, P::StrokeOpacity, constant({outline ? 1. : 0.})), p.base(square, P::StrokeWidth, constant({.05}));
  };
  const std::string outlined = "a flat drawing with an outline, a gradient or an effect stands in 3D with something in the air";
  {
    SCOPED_TRACE("something moves, and nothing asks for more than two views");
    one(ball, "", {});
  }
  {
    SCOPED_TRACE("what is in the air");
    one([&](auto& p) {
      ball(p), fog(p);
      const auto lamp = from(p, p.group(), 41);  // the glow of it, which the SDK made
      const auto glow = p.density(schema::DensityKind::Halo, false, lamp);
      p.pkg->composition->nodes[glow]->provenance = nullptr;
      p.base(glow, P::LightColor, constant({4, 2, 1})), p.base(from(p, p.density(schema::DensityKind::Halo), 41), P::LightColor, constant({4, 2, 1}));
    }, "", {});
    one([&](auto& p) { ball(p), fog(p), card(p, false); }, "", {});
    one([&](auto& p) { ball(p), card(p, true); }, "", {});
    one([&](auto& p) { ball(p), fog(p), card(p, true); }, outlined, {"the `Group` (scene.py:9)"});
    one([&](auto& p) { p.mesh(0), fog(p), card(p, true); }, "", {});  // where all of it rests
  }
  {
    SCOPED_TRACE("a line that glows");
    const auto line = [&](eval::test::Package& p, bool glows) {
      auto& rows = static_cast<eval::test::Rows&>(p);
      const auto table = rows.table(3);
      rows.constants(table, "at", eval::test::Kind::Place, 3, {-1, 0, 1, 0, 1, 1, 1, 0, 1});
      const auto drawn = from(p, rows.lines(table, 0), 23);
      p.base(drawn, P::Emission, constant({4, 2, 1})), p.base(drawn, P::StrokeWidth, constant({.02}));
      if (glows) rows.of_lines(drawn).glow = schema::LineGlow::Own, p.base(drawn, P::GlowSize, constant({.5})), p.base(drawn, P::GlowStrength, constant({1}));
    };
    one([&](auto& p) { ball(p), line(p, true); }, "", {});
    one([&](auto& p) { ball(p), fog(p), line(p, false); }, "", {});
    one([&](auto& p) { ball(p), fog(p), line(p, true); }, "lines glow in the air of a frame that moves", {"the `Lines` (scene.py:23)"});
  }
  {
    SCOPED_TRACE("a cut that moves in what it cuts");
    const auto cut = [&](eval::test::Package& p, std::uint32_t body) {
      schema::NodeKindUnion k;
      k.Set(schema::CutterT{});
      const auto cutter = p.add(std::move(k), 0, "HalfSpace");
      p.pkg->composition->nodes[from(p, body, 7)]->cut_by = {cutter};
      return cutter;
    };
    const auto rippled = [](eval::test::Package& p, bool goes) {
      const auto u = p.b.param(0), v = p.b.param(1);
      return p.surface(0, u, v, goes ? u * v * p.b.time() : u * v);
    };
    one([&](auto& p) { moves(p, cut(p, p.mesh(0))); }, "", {});  // which two views show
    one([&](auto& p) {  // a sheet that it goes through at once, in the middle of the exposure
      p.tween(cut(p, p.mesh(0)), P::Translation, p.t().root, constant({0, 0, -3.025}), constant({0, 0, 2.975}));
    }, "a cut reaches or leaves a part of a solid within the frame", {"the `Mesh` (scene.py:7)"});
    one([&](auto& p) {
      const auto pane = p.mesh(0);
      p.base(pane, P::Opacity, constant({.5}));
      moves(p, cut(p, pane));
    }, "a cut moves through something transparent", {"the `Mesh` (scene.py:7)"});
    one([&](auto& p) { moves(p, cut(p, rippled(p, true))); }, "a cut goes through something that changes its shape", {"the `Surface` (scene.py:7)"});
    one([&](auto& p) { moves(p, cut(p, rippled(p, false))); }, "a cut moves over an open surface given by a formula", {"the `Surface` (scene.py:7)"});
  }
  {
    SCOPED_TRACE("a light that changes under flat drawing that does");
    const auto dims = [&](eval::test::Package& p, bool slides) {
      p.mesh(0);
      p.tween(p.light(), P::Illuminance, p.t().root, constant({1}), constant({500}));
      const auto square = flat(p);
      if (slides) moves(p, square);
    };
    one([&](auto& p) { dims(p, true); }, "a light changes while flat drawing over the 3D changes too", {});
    one([&](auto& p) { dims(p, false); }, "", {});
    one([&](auto& p) { dims(p, false), fog(p); }, "", {});
  }
  {
    SCOPED_TRACE("the picture's size");
    const Made both = [&](auto& p) { ball(p), moves(p, flat(p)); };
    one(both, "", {}, {.width = 3840, .height = 2160});
    one(both, "the picture is too large for flat drawing that changes over 3D", {}, {.width = 7680, .height = 4320});
  }
  {
    SCOPED_TRACE("too many things");
    one([&](auto& p) {
      const auto all = p.group();
      moves(p, all);
      for (int k = 0; k < 30721; ++k) p.mesh(all);
    }, "more than 30720 separate things stand in 3D", {});
  }
  {
    SCOPED_TRACE("a job that is asked for steps, or has no other way");
    const InSteps::Why asked{"`--shutter-steps 4` asks for them", "", {}};
    one(ball, asked.why, {}, {.steps = 4, .two_views = false, .plainly = asked});
    one(ball, "", {}, {.steps = 2, .two_views = false, .plainly = asked});  // as many as there are otherwise
    one([&](auto& p) { p.mesh(0); }, "", {}, {.two_views = false, .plainly = asked});
    one(ball, "", {}, {.two_views = false});  // nobody asked to hear of it
  }
  {
    SCOPED_TRACE("a view that the frame shows");
    one([&](auto& p) {
      ball(p), fog(p), card(p, true);
      schema::ViewT v;
      v.camera = p.camera();
      p.base(v.camera, P::Translation, constant({0, 0, 7}));
      const auto inset = flat(p);
      p.paint_with(inset, true, p.video_paint(p.view(std::move(v))), schema::PaintUnit::Box);
    }, outlined, {"the drawing in a view that they show", "the `Group` (scene.py:9)"});
  }
}

// A driver may compile a pipeline again while it runs and round a product's sum once where it rounded it twice before
// (tools/shaders/CMakeLists.txt, NO_CONTRACT). A frame's bytes then hang on how long its process has run. A module may
// stay out of the rule where the rule costs more than some 3 % of a frame, with that figure here, and then what it
// draws is compared within a bound.
TEST(Registry, EveryKernelOfAFrameRoundsEachOperationByItself) {
  const std::set<std::string> known{};
  // What a scene brings: a surface's formula, whose kernel is made for it, and tables, which have kernels of their own.
  eval::test::Package p;
  p.t().root = p.frames(2);
  p.camera();
  p.surface(0, p.b.param(0), p.b.param(1), p.b.param(0) * p.b.param(1));
  auto package = eval::test::build(p);
  ASSERT_TRUE(package);
  ir::Diagnostics diag;
  const SceneWorkers curved(scene::OpenedScene::open(std::move(package->file), diag));
  ASSERT_EQ(curved.brought.formulas->structures().size(), 1u);
  Parts parts;
  parts.two_views = parts.rays = true;
  parts.rows = rows::Package::open({});
  std::set<std::string> fused;
  for (const char* overlay : {"tier0", coverage2d::kGroup}) {
    parts.overlay = overlay;
    parts.cards = parts.layers = parts.overlay != "tier0";
    const auto registry = add_kernels(*add_world(*make_registry(gpu::DeviceClass::VulkanCore, parts)), curved.brought.formulas);
    ASSERT_TRUE(registry);
    for (const auto& i : registry->implementations())
      for (const auto& m : i->exec.modules)
        if (m && !m->noContract) fused.insert(m->id.substr(m->id.rfind(':') + 1));
  }
  EXPECT_EQ(fused, known);
}

}  // namespace
}  // namespace palladion::render::source::test
