// Which frames engine.shutter draws, on the trace device, and what it is given: each draw's motion and the margin.
#include "../../../gpu/tests/builder.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "shutter_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {

std::multiset<std::string> ran(const Shutter& s, U steps, bool two_views = true, bool ids = false) {
  const auto d = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  const Meshes meshes;
  TestStore store(*d);
  const auto reg = registry(false);
  std::string why;
  const auto pl = Pipelines::warm(*reg, *d, nullptr, &why);
  EXPECT_TRUE(pl) << why;
  Frame f;
  const auto desc = shutter_frame(meshes, s, 320, 180);
  instantiate_frame(*d, reg, pl, desc, meshes, store,
                    {.width = 320, .height = 180, .steps = steps, .ids = ids, .two_views = two_views && shutter_draws(*desc, 320, 180)}, f);
  return ::testing::Test::HasFailure() ? std::multiset<std::string>{} : f.ran();
}

TEST(Shutter, TakesTheFramesItDrawsAndLeavesTheOthersTheirSteps) {
  const std::string lookup = "shutter.lookup.opaque", glass = "shutter.lookup";
  EXPECT_TRUE(ran({}, 8).contains(lookup));
  EXPECT_FALSE(ran({}, 8, false).contains(lookup)) << "no caller asked for it";
  EXPECT_TRUE(ran({.steps = 4}, 4).contains(lookup));
  EXPECT_FALSE(ran({.steps = 6}, 6).contains(lookup)) << "it takes four or a multiple";
  EXPECT_TRUE(ran({.overlay = true}, 8).contains(lookup));
  EXPECT_TRUE(ran({.moving_overlay = true}, 8).contains(lookup));
  for (const Shutter& s : {Shutter{.glass = true}, {.cards = true}, {.shapes = true}}) {
    EXPECT_TRUE(ran(s, 8).contains(glass));
    EXPECT_FALSE(ran(s, 8).contains(lookup)) << "a transparent surface or a card has another member";
  }
  EXPECT_FALSE(ran({.way = 0}, 8).contains(lookup)) << "nothing moves";
  EXPECT_FALSE(ran({}, 8, true, true).contains(lookup)) << "ids are of a step";
  EXPECT_EQ(ran({.way = 0, .dims = true}, 8), ran({.way = 0}, 8)) << "the light's mean is one view";
  EXPECT_NE(ran({.way = 0, .dims = true}, 8, false), ran({.way = 0}, 8));
}

// One block serves the lookup's kernels, and each pass fills in what its own reads: the shader tool finds out what that is, and
// the layer refuses a null pointer there and nowhere else.
TEST(Shutter, ANullListOfKindsIsRefusedToTheKernelsThatReadItAlone) {
  using Block = regions::shaders::push::shutter::g;
  const auto d = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  gpu::testing::Builder b;
  b.compute({{b.scratch(), gpu::Access::Write, gpu::kStageCompute}});
  const gpu::PassGraph graph = b.build();
  for (const auto& [entry, reads] : {std::pair{"csSweep", true}, {"csKinds", true}, {"csPlain", true}, {"csGeneral", true}, {"csClear", false},
                                     {"csAgain", false}, {"csLists", false}, {"csStill", false}}) {
    SCOPED_TRACE(entry);
    const auto pipeline = d->computePipeline({regions::shaders::shutter(), entry, entry});
    ASSERT_TRUE(pipeline);
    for (const bool null : {false, true}) {
      std::array<std::byte, Block::size> push;
      push.fill(std::byte{1});
      if (null) std::memset(push.data() + Block::offset::kinds, 0, 8);
      const auto frame = testing::serial_admit(*d, gpu::needOf(graph, gpu::DeviceClass::VulkanCore)).frame;
      ASSERT_TRUE(frame);
      const auto recording = d->record(frame, graph);
      auto* e = recording->list(0)->compute(0);
      ASSERT_TRUE(e) << recording->refusal();
      e->dispatch(pipeline.get(), push.data(), Block::size, 1);
      EXPECT_EQ(recording->refusal(), null && reads ? "dispatch: pass 0: pipeline '" + std::string(entry) + "' is pushed a null pointer in kinds, at byte " +
                                                          std::to_string(Block::offset::kinds) + ", which its entry reads"
                                                    : "");
      recording->drop();
      frame->release();
      d->reclaim();
    }
  }
}

TEST(Shutter, AFlatObjectsMotionIsThatOfItsPlane) {
  const Meshes meshes;
  // A cube pressed flat along a direction that is not an axis of its own, moving by one unit in x.
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {8, 8};
  v.steps = {{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -10, 1}, schema::Projection::Orthographic, 0, 10, .1f, 100.f}};
  b.view(v);
  scene::Draw3 d;
  d.mesh = meshes.cube;
  const float c = std::sqrt(.5f);
  // The projection of space onto the plane x + y = 0, z free, then shifted.
  for (float x : {0.f, .5f, 1.f}) d.model.push_back(scene::Mat4{.5f, -.5f, 0, 0, -.5f, .5f, 0, 0, 0, 0, 1, 0, x, 0, 0, 1});
  d.material = {{c, c, c, 1}, 0, .5f, {}};
  b.draw3(d);
  const auto motion = prepare_motion(*b.finish(), 100, 100, 1, 0, 2);
  ASSERT_EQ(motion.size(), 1u);
  // 100 px show 10 units. The plane as step 1 shows it: x - .5 = -y, at any z.
  for (const auto& [x, y, z] : {std::array{.7f, -.2f, .3f}, {.1f, .4f, -.6f}, {.5f, 0.f, 0.f}}) {
    const float px[4] = {50 + 10 * x, 50 - 10 * y, (100.f - (10 - z)) / 99.9f, 1};
    for (int e = 0; e < 2; ++e) {
      const auto dot = [&](int row) {
        float sum = 0;
        for (int k = 0; k < 4; ++k) sum += motion[0].end[e][row][k] * px[k];
        return sum;
      };
      EXPECT_NEAR(dot(0), e ? 5 : -5, 1e-3);
      EXPECT_NEAR(dot(1), 0, 1e-3);
      EXPECT_NEAR(dot(2), 0, 1e-5);
    }
  }
}

TEST(Shutter, TheMarginHoldsWhatComesIn) {
  const Meshes meshes;
  const auto d = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  TestStore store(*d);
  const auto margin = [&](float way) {
    schema::PresetSettingsT s;
    s.output_width = 1920, s.output_height = 1080, s.shutter_steps = 8, s.samples_3d = 4;
    const auto desc = shutter_frame(meshes, {.way = way}, 1920, 1080);
    const ResourceFn resources = [&meshes](const ir::Hash& h) { return meshes(h); };
    return ShutterData(std::make_shared<const FrameData>(desc, s, resources, store)).margin;
  };
  // The fastest thing moves 1.8 units in a shutter, at 9 units' distance: 1080 / (2 * 9 * tan(.45)) px a unit, and its
  // near side a little more. A view needs 5/16 of that: it is that far from its half's farther end.
  const float px = 1.8f * 1080 / (2 * 9 * std::tan(.45f)) * 5 / 16;
  EXPECT_GE(margin(1), px);
  EXPECT_LE(margin(1), 1.5f * px + 16);
  EXPECT_EQ(margin(.01f), 16u);
  EXPECT_EQ(margin(12), 128u) << "never more than the widest";
}

// Every pass of the shutter's members, and of the composite's, is recorded over the shapes that a frame gives them, and none
// of them asks for a slot that its pass doesn't name or that the frame has none of (RecordContext::use): such a pass fails
// a frame by the refusal, and would else have pushed a null pointer. Of the block that the shutter's sweep, sort and shading
// share this says nothing: it holds the slots that each pass names, whatever its kernel reads.
struct Fold final : Chooser {
  std::string member;
  U choose(std::string_view kind, std::string_view, std::span<const std::string> members) override {
    if (kind != "engine.composite") return 0;
    const auto it = std::ranges::find(members, member);
    return it == members.end() ? 0 : U(it - members.begin());  // one that doesn't take this shutter leaves the default
  }
};
struct Overlays {
  const char* name;
  bool still, moving, tiled;
};
constexpr Overlays kOverlayShapes[] = {{"no overlay", false, false, false},     {"a flat overlay", true, false, false},
                                       {"a tiled overlay", true, false, true},  {"an overlay a step, flat", false, true, false},
                                       {"an overlay a step, tiled", false, true, true}};

/// Instantiates the frame, asks every callback, and adds each pass that ran as "implementation: pass".
void ask_all(gpu::Device& d, const std::shared_ptr<const RegistrySnapshot>& reg, const std::shared_ptr<const Pipelines>& pl, const Meshes& meshes,
             TestStore& store, const Shutter& s, Ask ask, const char* fold, std::set<std::string>& passes) {
  Frame f;
  const auto desc = shutter_frame(meshes, s, ask.width, ask.height);
  ask.two_views = ask.two_views && shutter_draws(*desc, ask.width, ask.height);
  ASSERT_NO_FATAL_FAILURE(instantiate_frame(d, reg, pl, desc, meshes, store, ask, f));
  Fold chooser;
  if (fold) {
    chooser.member = fold;
    f.ctx.chooser = &chooser;
    f.inst = instantiate(f.ctx);
    ASSERT_TRUE(f.inst.instance) << f.inst.error;
  }
  EXPECT_EQ(record_refusals(*f.inst.instance, d), std::vector<std::string>{});
  for (const Unit& u : f.inst.instance->units)
    for (const PassSite& p : u.passes)
      if (p.kind == PassSite::Kind::Work) {
        const Work& w = f.inst.instance->works[p.work];
        passes.insert(w.implementation + ": " + w.fragment->passes[p.tmpl].name);
      }
}

TEST(Slots, NoPassOfTheShutterAsksForOneThatItDoesNotNameOrHave) {
  const auto d = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  const Meshes meshes;
  std::set<std::string> passes;
  const std::pair<const char*, Shutter> scenes[] = {
      {"opaque", {}},           {"display-referred", {.display = true}}, {"valued", {.valued = true}},     {"glass", {.glass = true}}, {"display glass", {.display_glass = true}},
      {"cards", {.cards = true}}, {"shapes", {.shapes = true}},           {"a covered shape", {.covered_shape = true}}, {"shapes, glass and cards", {.glass = true, .cards = true, .shapes = true}}};
  for (const bool under : {true, false})
    for (const Overlays& o : kOverlayShapes) {
      if (o.moving && !under) continue;  // that one takes a single overlay
      const auto reg = registry(false, true, o.tiled, 64, under);
      std::string why;
      const auto pl = Pipelines::warm(*reg, *d, nullptr, &why);
      ASSERT_TRUE(pl) << why;
      for (const auto& [name, scene] : scenes)
        for (const auto& [steps, given] : {std::pair{4u, false}, {8u, false}, {16u, false}, {4u, true}, {8u, true}, {16u, true}}) {
          if (o.moving && steps > 8) continue;  // it takes eight at the most
          if (given && !under) continue;  // that one is engine.shutter's own
          SCOPED_TRACE(std::string(name) + ", " + o.name + ", " + std::to_string(steps) + " steps" + (under ? "" : ", no hidden layer") + (given ? ", given views" : ""));
          TestStore store(*d);
          Shutter s = scene;
          s.steps = steps, s.overlay = o.still, s.moving_overlay = o.moving;
          s.glass |= s.display_glass;
          ASSERT_NO_FATAL_FAILURE(ask_all(*d, reg, pl, meshes, store, s, {.width = 320, .height = 180, .steps = steps, .two_views = true, .wide = given, .lit = given}, nullptr, passes));
        }
    }
  for (const char* pass : {"shutter.lookup.opaque: shutter.overlays", "shutter.lookup: shutter.overlays", "shutter.given.rigid: shutter.overlays",
                           "shutter.given: shutter.overlays", "shutter.need.rigid: shutter.need0", "shutter.need: shutter.need0", "shutter.motion.rigid: shutter.open1",
                           "shutter.motion: shutter.open1", "shutter.glass: shutter.glass.layer"})
    EXPECT_TRUE(passes.contains(pass)) << pass;
}

TEST(Slots, NoPassOfTheCompositeAsksForOneThatItDoesNotNameOrHave) {
  const Meshes meshes;
  for (const auto cls : kClasses) {
    const auto d = gpu::trace::TraceDevice::running(cls);
    std::set<std::string> passes;
    for (const Overlays& o : kOverlayShapes) {
      const auto reg = registry(false, true, o.tiled);
      std::string why;
      const auto pl = Pipelines::warm(*reg, *d, nullptr, &why);
      ASSERT_TRUE(pl) << why;
      for (const char* fold : {"motion.composite", "motion.composite.views8", "motion.composite.views4"})
        for (const bool moves : {true, false})
          for (const bool ids : {false, true})
            for (const U steps : {1u, 2u, 4u, 6u, 8u, 16u}) {
              SCOPED_TRACE(std::string(fold) + (moves ? ", a view a step, " : ", a still view, ") + o.name + ", " + std::to_string(steps) + " steps" + (ids ? ", ids" : ""));
              TestStore store(*d);
              ASSERT_NO_FATAL_FAILURE(ask_all(*d, reg, pl, meshes, store, {.steps = steps, .way = moves ? 1.f : 0.f, .overlay = o.still, .moving_overlay = o.moving},
                                              {.width = 320, .height = 180, .steps = steps, .fused = false, .ids = ids}, fold, passes));
            }
    }
    for (const char* pass : {"motion.composite: compose.0", "motion.composite: compose.15", "motion.composite.views8: steps.8", "motion.composite.views8: compose.8",
                             "motion.composite.views4: steps.12", "motion.composite.views4: compose.12"})
      EXPECT_TRUE(passes.contains(pass)) << pass;
  }
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
