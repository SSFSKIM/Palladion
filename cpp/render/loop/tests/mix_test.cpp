// engine.mix without a GPU (loop/mix.h): what its frames share and what others keep, how its pass is cut, and the curve
// of the reference that mix_gpu_test.cpp holds the kernel to.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "output_reference.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/loop/mix.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/composite.h"

namespace palladion::render::loop {
namespace {

using namespace graph;

// The composite, the outputs and their fused forms, as production has them.
Registry production() {
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  regions::register_composite(r);
  register_output_kinds(r);
  register_fused_outputs(r);
  return r;
}

struct Made {
  std::shared_ptr<const RegistrySnapshot> registry;
  std::optional<ResolvedPreset> preset;
  std::optional<Graph> graph;
  Canonical canonical;
  Lowered plan;
};

enum class Of { Background, Mix, Colour };  // a background alone, half of it and half a colour, or that colour
Made frame(gpu::DeviceClass cls, bool mixes, Of what, std::uint32_t width = 64, std::uint32_t height = 48, std::uint64_t dispatch_ns = 0) {
  Made m;
  Registry r = production();
  if (mixes) register_mix(r);
  m.registry = r.freeze();
  schema::PresetT p = builtin_preset("preview", *m.registry).value();
  p.settings->output_width = width, p.settings->output_height = height;
  if (dispatch_ns) {
    std::erase_if(p.tuning->entries, [](const auto& e) { return e->name == "dispatch_ns"; });
    auto t = std::make_unique<schema::TuningEntryT>();
    t->name = "dispatch_ns", t->value = dispatch_ns;
    p.tuning->entries.push_back(std::move(t));
  }
  std::string why;
  m.preset = resolve_preset(p, *m.registry, cls, gpu::trace::factsFor(cls), &why);
  EXPECT_TRUE(m.preset) << why;
  GraphBuilder b(*m.registry);
  NodeRef picture;
  if (what != Of::Colour)
    picture = b.add("engine.composite",
                    {Value::f32s(std::array<float, 3>{.25f, .5f, .75f}), Value::f32s(std::array<float, 2>{16, 9}), Value::u32(0)},
                    {{Input::absent()}, {Input::absent()}});
  if (what != Of::Background)
    picture = b.add(kMix, mix_params(1, 2, {1, 0, 0}), {{what == Of::Mix ? Input::of(picture) : Input::absent()}, {Input::absent()}});
  b.picture(picture);
  add_roots(b, picture, {{OutputKind::Rgba8}, false, false});
  BuildResult built = b.build();
  EXPECT_TRUE(built.graph) << (built.errors.empty() ? "" : built.errors[0].to_string());
  m.graph = std::move(built.graph);
  m.canonical = canonical(*m.graph);
  m.plan = lower(m.canonical.shape, *m.preset, *m.registry);
  EXPECT_TRUE(m.plan.plan) << m.plan.error;
  return m;
}
const PlanProduct& picture_of(const Made& m, const std::string& kind) {
  const Plan& p = *m.plan.plan;
  return p.products[*std::ranges::find_if(p.nodes, [&](const PlanNode& n) { return n.shape.kind == kind; })->main];
}

constexpr gpu::DeviceClass kClasses[] = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};

// A mixed frame's picture is asked of the store. Every other frame has the plan it had where nothing mixes, and its one
// pass that composes and codes.
TEST(Mix, OnlyAMixedFramesPictureIsShared) {
  for (const gpu::DeviceClass cls : kClasses) {
    const Made before = frame(cls, false, Of::Background), plain = frame(cls, true, Of::Background), mixed = frame(cls, true, Of::Mix);
    EXPECT_EQ(plain.graph->order_key(), before.graph->order_key());
    EXPECT_EQ(plain.graph->picture().hash, before.graph->picture().hash);
    EXPECT_EQ(plain.plan.plan->print(), before.plan.plan->print());
    ASSERT_EQ(plain.plan.plan->chains.size(), 1u);
    EXPECT_EQ(plain.plan.plan->chains[0].id, "loop.fused.rgba8");
    EXPECT_EQ(picture_of(plain, "engine.composite").storage, Storage::Local);

    EXPECT_TRUE(mixed.plan.plan->chains.empty());
    EXPECT_EQ(picture_of(mixed, "engine.composite").storage, Storage::Shared);
    EXPECT_TRUE(picture_of(mixed, "engine.composite").context_read);
    EXPECT_EQ(picture_of(mixed, kMix).storage, Storage::Local);
  }
}

TEST(Mix, ItsWeightAndColourAreItsKeyAndNotItsPlans) {
  EXPECT_EQ(mix_params(2, 4, {}), mix_params(1, 2, {}));
  EXPECT_NE(mix_params(1, 3, {}), mix_params(1, 2, {}));
  EXPECT_THROW(mix_params(0, 4, {}), std::invalid_argument);
  EXPECT_THROW(mix_params(5, 4, {}), std::invalid_argument);
  Registry r = production();
  register_mix(r);
  for (const ParamDecl& p : r.kind(kMix)->params) EXPECT_FALSE(p.shape) << p.name;
}

// The rows of the picture, each in one chunk, and one dispatch a chunk.
TEST(Mix, IsCutByRows) {
  for (const gpu::DeviceClass cls : kClasses)
    for (const std::uint64_t ns : {0, 9'000}) {
      const Made m = frame(cls, true, Of::Colour, 1367, 13, ns);
      const auto device = gpu::trace::TraceDevice::create(cls);
      std::string why;
      LocalResolver resolver(device->device(), device->device().derivedBudget());
      InstanceContext ctx;
      ctx.graph = &*m.graph, ctx.canonical = &m.canonical, ctx.plan = m.plan.plan.get(), ctx.registry = m.registry;
      ctx.preset = &*m.preset, ctx.resolver = &resolver, ctx.device = &device->device();
      ctx.pipelines = Pipelines::warm(*m.registry, device->device(), nullptr, &why);
      ASSERT_TRUE(ctx.pipelines) << why;
      std::vector<std::uint64_t> dispatches;
      ctx.count_dispatches = true;
      ctx.recorded_dispatches = [&](std::uint32_t, std::uint32_t, std::uint64_t n) { dispatches.push_back(n); };
      const Instantiated made = instantiate(ctx);
      ASSERT_TRUE(made.instance) << made.error;
      const Unit& unit = made.instance->units.at(0);
      std::uint64_t next = 0, chunks = 0;
      for (const PassSite& s : unit.passes)
        if (s.kind == PassSite::Kind::Work && made.instance->works[s.work].implementation == kMixImplementation) {
          EXPECT_EQ(s.chunk.begin, next);
          next = s.chunk.end, ++chunks;
        }
      EXPECT_EQ(next, 13u);
      if (ns) EXPECT_GT(chunks, 1u);
      auto a = device->device().admit(device->device().frameBudget(), unit.reservation);
      ASSERT_TRUE(a.frame) << a.what;
      ASSERT_TRUE(prepare(*made.instance, 0, *a.frame, ctx, &why)) << why;
      const auto rec = device->device().record(a.frame, unit.graph, unit.bindings, unit.labels);
      ASSERT_TRUE(record(*made.instance, 0, *rec, device->device(), ctx, &why)) << why;
      EXPECT_TRUE(std::ranges::all_of(dispatches, [](std::uint64_t n) { return n == 1; }));
      EXPECT_GE(dispatches.size(), chunks);
    }
}

// The reference's curve is sRGB's, goes on above white and is mirrored below 0; a mix with no picture is its colour.
TEST(MixReference, TheCurveGoesOnPastBothEnds) {
  using reference::extended_linear, reference::extended_srgb;
  EXPECT_NEAR(extended_srgb(.5), .735356983052, 1e-9);
  EXPECT_NEAR(extended_srgb(1), 1, 1e-15);
  EXPECT_NEAR(extended_srgb(4), 1.055 * std::pow(4., 1 / 2.4) - .055, 1e-12);
  double last = extended_srgb(-8);
  for (double x = -8; x <= 8; x += 1. / 1024) {
    const double e = extended_srgb(x);
    EXPECT_NEAR(extended_linear(e), x, 1e-7 * std::max(1., std::abs(x)));
    EXPECT_EQ(extended_srgb(-x), -e);
    EXPECT_GE(e, last);
    last = e;
  }
  const float colour[3] = {.25f, .5f, .75f}, black[3] = {};
  EXPECT_EQ(reference::rgba8(reference::mix(nullptr, nullptr, 1, 1, colour, 1, 1)), (std::vector<std::uint8_t>{64, 128, 191, 255}));
  // Under a quarter of black, light of 4 is still above white, and what lies below 0 still does.
  const reference::Picture bright{1, 1, {4, 1, -.01f, 1}};
  const reference::Picture quarter = reference::mix(&bright, nullptr, 1, 1, black, 1, 4);
  EXPECT_GT(quarter.rgba[0], 1);
  EXPECT_LT(quarter.rgba[2], 0);
}

}  // namespace
}  // namespace palladion::render::loop
