// Which frames the forms that read a view's raster take, and that their recordings hold, on the trace device.
#include "palladion/render/pictures/pictures.h"
#include "../src/tile_step.h"
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {

class RasterOutputs : public ::testing::TestWithParam<gpu::DeviceClass> {
 protected:
  RasterOutputs() : trace(gpu::trace::TraceDevice::create(GetParam())), store(trace->device()) {}
  /// The implementations that ran for a frame, each once a work.
  std::multiset<std::string> ran(const Scene& scene, const Ask& ask, bool raster = true, regions::ProducerCounts* counts = nullptr) {
    const auto reg = registry(linear(ask.form), raster);
    std::string why;
    const auto pl = Pipelines::warm(*reg, trace->device(), nullptr, &why);
    EXPECT_TRUE(pl) << why;
    Frame f;
    const auto desc = describe(meshes, scene, ask.width, ask.height);
    instantiate_frame(trace->device(), reg, pl, desc, meshes, store, ask, f);
    if (HasFatalFailure()) return {};
    reserved = f.inst.instance->units.back().reservation.total();
    std::vector<std::uint8_t> none;
    run(trace->device(), trace.get(), f, none, counts);
    EXPECT_EQ(trace->device().errorCount(), 0u);
    return f.ran();
  }
  std::string view() const { return view_implementation(GetParam(), CountLinks::Granted); }
  std::string raster(FusedOutput o) const { return raster_output_id(o, GetParam()); }
  bool runs(FusedOutput o) const { return !linear(o) || GetParam() == gpu::DeviceClass::VulkanCore; }

  std::unique_ptr<gpu::trace::TraceDevice> trace;
  Meshes meshes;
  TestStore store;
  A reserved = 0;
};
using Ran = std::multiset<std::string>;
const char* const kOverlay = "check.csOverlay";

TEST_P(RasterOutputs, AnOpaqueFrameOfOneStepIsOneWork) {
  for (FusedOutput o : loop::kFusedOutputs) {
    if (!runs(o)) continue;
    SCOPED_TRACE(loop::name(o));
    const char* const output = outputs_of(o).front();
    EXPECT_EQ(ran({}, {.form = o, .output = output}), (Ran{raster(o)}));
    EXPECT_EQ(ran({.overlay = true}, {.form = o, .output = output}), (Ran{raster(o), kOverlay}));
    EXPECT_EQ(ran({.empty = true}, {.form = o, .output = output}), (Ran{raster(o)}));
    EXPECT_EQ(ran({.formula = true}, {.form = o, .output = output}), (Ran{exprnodes::kTapeImplementation, raster(o)}));
    EXPECT_EQ(ran({}, {.form = o, .width = 1366, .height = 11, .dispatch_ns = 20'000, .output = output}), (Ran{raster(o)}));
  }
}

// A frame's shaders have their pictures from the set that its view reads: between the meshes and the surfaces' images.
TEST_P(RasterOutputs, WhatIsAskedForBesideTheViewIsFoundBeforeTheImagesOnSurfaces) {
  const ResourceFn resources = [&](const ir::Hash& h) { return meshes(h); };
  std::optional<ResolvedPreset> preset;
  std::shared_ptr<const schema::PresetSettingsT> settings;
  ASSERT_NO_FATAL_FAILURE(preset_of(trace->device(), *registry(false), {}, {}, preset, &settings));
  for (const auto& [name, of] : {std::pair{"meshes and images", Scene{.formula = true, .images = true}}, {"images alone", Scene{.empty = true, .formula = true, .images = true}}, {"meshes alone", Scene{}}}) {
    SCOPED_TRACE(name);
    const auto also = pictures::request(pictures::Kind::Numbers, {meshes.pattern}, resources);
    const FrameData f(describe(meshes, of, settings->output_width, settings->output_height), *settings, resources, store, {also});
    const auto& all = *f.residents();
    const auto& key = all.key(all.place(f.first_also()));
    EXPECT_EQ(key.content, meshes.pattern);
    EXPECT_EQ(key.layout, also.layout);
  }
}

// PQ's chroma reads the pixels before a block: a group that shades its own square has none, and two planes would compose
// nine texels for each four.
TEST_P(RasterOutputs, PqIsNotComposedWithItsView) {
  EXPECT_EQ(ran({}, {.form = FusedOutput::PlanesWide, .output = "Rec.709"}), (Ran{raster(FusedOutput::PlanesWide)}));
  EXPECT_EQ(ran({}, {.form = FusedOutput::PlanesWide, .output = "PQ"}), ran({}, {.form = FusedOutput::PlanesWide, .output = "PQ"}, false));
  if (runs(FusedOutput::LinearWide))
    EXPECT_EQ(ran({}, {.form = FusedOutput::LinearWide, .output = "PQ"}), (Ran{view() + ".opaque", loop::name(FusedOutput::LinearWide)}));
}

TEST_P(RasterOutputs, ItHoldsLessAndDrawsTheSameTriangles) {
  const Ask ask{.width = 640, .height = 360};
  regions::ProducerCounts form, chain;
  ASSERT_TRUE(ran({.formula = true}, ask, true, &form).contains(raster(ask.form)));
  const A with = reserved;
  ASSERT_TRUE(ran({.formula = true}, ask, false, &chain).contains(view() + ".opaque"));
  EXPECT_LT(with, reserved);
  EXPECT_EQ(form.view_draws, chain.view_draws);
  EXPECT_EQ(form.view_triangles, chain.view_triangles);
  EXPECT_EQ(form.view_raster_pixels, chain.view_raster_pixels);
  EXPECT_EQ(form.view_resolve_pixels, 0u);
}

// A tile GPU may have to end the raster part-way and load its targets again, however little of them is stored.
TEST(RasterOutputsRegistry, EveryTargetHasMemory) {
  for (auto cls : kClasses)
    for (FusedOutput o : loop::kFusedOutputs) {
      const FusedForm f = raster_output(o, cls);
      PlanContext pc;
      pc.device_class = cls;
      std::vector<NodeShape> chain(f.chain.size());
      for (NodeShape& link : chain) link.inputs.resize(2);  // no surface given as a formula, no overlay
      for (const SlotTemplate& s : f.exec.plan(chain, pc).slots) EXPECT_EQ(s.usage & gpu::kTexTransient, 0u) << f.id << " " << s.role;
    }
}

// Everything the form is not made for goes the way it went without it.
TEST_P(RasterOutputs, OtherFramesGoAsBefore) {
  const auto publish = [](const ProductRequest& r) {
    EXPECT_TRUE(r.label.starts_with(kStoredView)) << r.label;
    return Answer::Publish;
  };
  const std::string two = loop::name(FusedOutput::Rgba8);
  struct Case {
    const char* what;
    Scene scene;
    Ask ask;
    Ran expected;
  };
  const Case cases[] = {
      {"something translucent", {.translucent = true}, {}, {view() + (GetParam() == gpu::DeviceClass::AppleTile ? ".tile" : ""), two}},
      {"two steps", {.steps = 2}, {.steps = 2}, {view() + ".opaque", view() + ".opaque", "motion.composite", "loop.out.rgba8"}},
      {"unfused", {}, {.fused = false}, {view() + ".opaque", "motion.composite", "loop.out.rgba8"}},
      {"a kept view", {}, {.store = publish}, {view() + ".opaque", two}},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    EXPECT_EQ(ran(c.scene, c.ask), c.expected);
  }
}

// A rectangle light is engine.lit3d's to draw: every member that draws layers refuses the frame, and none leaves it out.
TEST_P(RasterOutputs, ARectangleLightIsNotLeftOut) {
  const Ask ask{.fused = false};
  auto desc = std::make_shared<scene::FrameDescription>(*describe(meshes, {.translucent = true}, ask.width, ask.height));
  auto lit = std::make_shared<scene::Scene3>(*desc->scene3);
  lit->lamps.front().kind = schema::LightKind::Rectangle;
  desc->scene3 = lit;
  const auto reg = registry(linear(ask.form), true);
  const auto pl = Pipelines::warm(*reg, trace->device(), nullptr);
  ASSERT_TRUE(pl);
  std::vector<std::string> members{view()};
  if (GetParam() == gpu::DeviceClass::AppleTile) members.push_back(view() + ".tile");
  for (const std::string& member : members) {
    SCOPED_TRACE(member);
    Ask by = ask;
    by.view = member;
    Frame f;
    ASSERT_NO_FATAL_FAILURE(try_frame(trace->device(), reg, pl, desc, meshes, store, by, f));
    EXPECT_FALSE(f.inst.instance);
    EXPECT_NE(f.inst.error.find("Rectangle light"), std::string::npos) << f.inst.error;
  }
}

// Layers in tile memory that one buffer does not hold are drawn a band of rows after another, with ids and without.
TEST_P(RasterOutputs, LayersInTileMemoryAreDrawnInBands) {
  if (GetParam() != gpu::DeviceClass::AppleTile) GTEST_SKIP() << "no tile memory";
  const Scene scene{.translucent = true};
  for (const bool ids : {false, true}) {
    Ask ask{.height = 128, .ids = ids, .pools = {{"nodes", 4 << 20}}, .view = view() + ".tile"};
    regions::ProducerCounts one, bands;
    ASSERT_TRUE(ran(scene, ask, true, &one).contains(view() + ".tile"));
    ask.slot_bytes = 32 << 20;  // of 80 MB: three of them, and a fourth of that more
    ASSERT_TRUE(ran(scene, ask, true, &bands).contains(view() + ".tile"));
    EXPECT_EQ(bands.view_draws, 4 * one.view_draws);
    EXPECT_EQ(bands.view_resolve_pixels, one.view_resolve_pixels);
  }
}

// With ids asked for, the view is drawn once, by its member, which writes them.
TEST_P(RasterOutputs, AFrameWithIdsDrawsItsViewOnce) {
  regions::ProducerCounts with, without;
  const Ask ask{.ids = true};
  const Ran got = ran({}, ask, true, &with);
  EXPECT_EQ(got, ran({}, ask, false, &without));
  EXPECT_EQ(got.count(raster(ask.form)), 0u);
  EXPECT_EQ(got.count(view() + ".opaque"), 1u);
  EXPECT_EQ(with.view_draws, without.view_draws);
}

INSTANTIATE_TEST_SUITE_P(Class, RasterOutputs, ::testing::ValuesIn(kClasses),
                         [](const auto& p) { return p.param == gpu::DeviceClass::AppleTile ? "Apple" : "Vulkan"; });

// Registering is where the forms' claims are checked: over the member that the count policy names, and over no other.
TEST(RasterOutputsRegistry, EachFormStandsForTheOpaqueMemberOfItsPolicy) {
  for (CountLinks counts : {CountLinks::Granted, CountLinks::Requested}) {
    Registry r;
    register_today_kinds(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    register_view3d(r, ViewStorage::Stored, counts);
    register_other_tail_sort(r, counts);
    regions::register_composite(r);
    loop::register_output_kinds(r);
    loop::register_fused_outputs(r);
    register_raster_outputs(r, counts);
    std::string why;
    const auto snapshot = r.freeze(&why);
    ASSERT_TRUE(snapshot) << why;
    U found = 0;
    for (const FusedForm* f : snapshot->fused_forms())
      if (f->id.starts_with("view3d.raster.")) {
        ++found;
        EXPECT_EQ(f->chain[0].member, std::string(view_implementation(f->classes.at(0), counts)) + ".opaque");
        EXPECT_EQ(check_declared_costs(*snapshot, f->classes[0]), std::vector<std::string>{});
      }
    EXPECT_EQ(found, 13u);  // the linear planes are Vulkan's alone
  }
}

// The tile member's nodes (tile.cpp): as many as the tiles asked for and a third more where they ask alike, and no more than
// four times that many where a few of them ask for all.
TEST(TileNodes, AFewDeepTilesDoNotSizeEveryPart) {
  std::vector<std::uint64_t> asked(64, 30'000);
  const std::uint64_t alike = tile_step::nodes_needed(asked);
  EXPECT_GE(alike, 64 * 30'000u);
  EXPECT_LE(alike, 64 * 30'000u * 4 / 3 + 128);
  std::ranges::fill(asked, 0);
  EXPECT_LE(tile_step::nodes_needed(asked), 1024u);
  asked[7] = 1'000'000;
  const std::uint64_t one = tile_step::nodes_needed(asked);
  EXPECT_GE(one, 1'000'000u);
  EXPECT_LE(one, 4'000'000u);
}

// A frame whose layers one buffer does not hold is drawn in bands. What a band that ran out asks for gives more of them.
TEST(TileNodes, MoreLayersThanABufferHoldsAreDrawnInBands) {
  constexpr std::uint64_t most = 1'000'000;
  const auto of = [](std::uint64_t wanted) { return tile_step::bands_of(wanted, most * 20); };
  EXPECT_EQ(of(most).count, 1u);
  EXPECT_EQ(of(most).nodes, most);
  EXPECT_EQ(of(most + 1).count, 2u);
  for (std::uint32_t bands = 2; bands < 6; ++bands) EXPECT_GT(of((most + 1) * bands).count, bands);
  EXPECT_EQ(of(most * tile_step::kMostBands).count, tile_step::kMostBands);
  EXPECT_EQ(of(most * tile_step::kMostBands * 2).count, tile_step::kMostBands);  // which may still do
  // A device whose buffers may be larger than a frame should take: 30 layers of a 2160p picture, four samples a pixel.
  for (const std::uint64_t device : {0ull, 9ull << 30}) {
    const auto many = tile_step::bands_of(30ull * 4 * 3840 * 2160, device);
    EXPECT_GE(many.nodes * many.count, 40ull * 3840 * 2160 * 3);
    EXPECT_LT(many.count, tile_step::kMostBands / 2);
    EXPECT_LE(many.nodes * 20, 1ull << 30);
  }
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
