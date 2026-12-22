// Which frames the forms that read a view's raster take, and that their recordings hold, on the trace device.
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {

class RasterOutputs : public ::testing::TestWithParam<gpu::DeviceClass> {
 protected:
  RasterOutputs() : trace(gpu::trace::TraceDevice::create(GetParam())), store(trace->device()) {}
  /// The implementations that ran for a frame, each once a work.
  std::multiset<std::string> ran(const Scene& scene, const Ask& ask, bool raster = true, regions::ProducerCounts* counts = nullptr) {
    const auto reg = registry(ask.form == FusedOutput::Linear, raster);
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
  std::string lists(FusedOutput o) const { return list_output_id(o, GetParam()); }
  bool runs(FusedOutput o) const { return o != FusedOutput::Linear || GetParam() == gpu::DeviceClass::VulkanCore; }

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
    EXPECT_EQ(ran({}, {.form = o}), (Ran{raster(o)}));
    EXPECT_EQ(ran({.overlay = true}, {.form = o}), (Ran{raster(o), kOverlay}));
    EXPECT_EQ(ran({.empty = true}, {.form = o}), (Ran{raster(o)}));
    EXPECT_EQ(ran({.formula = true}, {.form = o}), (Ran{exprnodes::kTapeImplementation, exprnodes::kTapeImplementation, raster(o)}));
    EXPECT_EQ(ran({}, {.form = o, .width = 1366, .height = 11, .dispatch_ns = 20'000}), (Ran{raster(o)}));
  }
}

// With something translucent the form with lists takes the same frames, whatever its pools hold.
TEST_P(RasterOutputs, AFrameWithListsIsOneWork) {
  for (FusedOutput o : loop::kFusedOutputs) {
    if (!runs(o)) continue;
    SCOPED_TRACE(loop::name(o));
    EXPECT_EQ(ran({.translucent = true}, {.form = o}), (Ran{lists(o)}));
    EXPECT_EQ(ran({.overlay = true, .layers = 40, .formula = true}, {.form = o, .links = 48}),
              (Ran{exprnodes::kTapeImplementation, exprnodes::kTapeImplementation, lists(o), kOverlay}));
    EXPECT_EQ(ran({.translucent = true}, {.form = o, .width = 1366, .height = 11, .dispatch_ns = 20'000}), (Ran{lists(o)}));
  }
}

TEST_P(RasterOutputs, WithListsItHoldsLessAndDrawsTheSameTriangles) {
  const Ask ask{.width = 640, .height = 360};
  const Scene scene{.translucent = true, .layers = 5};
  regions::ProducerCounts form, chain;
  ASSERT_EQ(ran(scene, ask, true, &form), (Ran{lists(ask.form)}));
  const A with = reserved;
  ASSERT_EQ(ran(scene, ask, false, &chain), (Ran{view(), loop::name(ask.form)}));
  EXPECT_LT(with, reserved);
  EXPECT_EQ(form.view_draws, chain.view_draws);
  EXPECT_EQ(form.view_triangles, chain.view_triangles);
  EXPECT_EQ(form.view_raster_pixels, chain.view_raster_pixels);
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
    EXPECT_TRUE(r.label.starts_with(kY10)) << r.label;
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
      {"lists, two steps", {.translucent = true, .steps = 2}, {.steps = 2}, {view(), view(), "motion.composite", "loop.out.rgba8"}},
      {"lists, unfused", {.translucent = true}, {.fused = false}, {view(), "motion.composite", "loop.out.rgba8"}},
      {"lists, a kept view", {.translucent = true}, {.store = publish}, {view(), two}},
      {"two steps", {.steps = 2}, {.steps = 2}, {view() + ".opaque", view() + ".opaque", "motion.composite", "loop.out.rgba8"}},
      {"unfused", {}, {.fused = false}, {view() + ".opaque", "motion.composite", "loop.out.rgba8"}},
      {"a kept view", {}, {.store = publish}, {view() + ".opaque", two}},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    EXPECT_EQ(ran(c.scene, c.ask), c.expected);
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
TEST(RasterOutputsRegistry, EachFormStandsForOneMemberOfItsPolicy) {
  for (CountLinks counts : {CountLinks::Granted, CountLinks::Requested}) {
    Registry r;
    register_today_kinds(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    register_view3d(r, ViewStorage::Stored, counts);
    register_other_tail32(r, counts);
    regions::register_composite(r);
    loop::register_output_kinds(r);
    loop::register_fused_outputs(r);
    register_raster_outputs(r, counts);
    std::string why;
    const auto snapshot = r.freeze(&why);
    ASSERT_TRUE(snapshot) << why;
    U found = 0;
    for (const FusedForm* f : snapshot->fused_forms())
      if (const bool lists = f->id.starts_with("view3d.lists."); lists || f->id.starts_with("view3d.raster.")) {
        ++found;
        EXPECT_EQ(f->chain[0].member, std::string(view_implementation(f->classes.at(0), counts)) + (lists ? "" : ".opaque"));
        EXPECT_EQ(check_declared_costs(*snapshot, f->classes[0]), std::vector<std::string>{});
      }
    EXPECT_EQ(found, 14u);  // the linear plane is Vulkan's alone
  }
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
