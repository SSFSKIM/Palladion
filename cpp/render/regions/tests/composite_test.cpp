#include <gtest/gtest.h>

#include <algorithm>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>

#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/composite.h"
// The structural output-neutrality check graph's run_test uses, by its path (no test target exports it).
#include "../../../graph/tests/neutral.h"

namespace palladion::render::regions {
namespace {

TEST(Composite, AppleDispatchBudgetChargesEveryStepAndPossibleRunClose) {
  using namespace graph;
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_composite(r);
  const auto& exec = r.implementation("engine.composite", "motion.composite")->exec;
  ASSERT_TRUE(exec.regional);
  for (U steps : {1u, 8u}) {
    PlanContext pc;
    pc.device_class = gpu::DeviceClass::AppleTile;
    pc.shutter_steps = steps;
    NodeShape node;
    node.inputs = {{InputShape{}}, {InputShape{}}};
    const auto held = exec.plan({&node, 1}, pc);
    ASSERT_EQ(held.passes.size(), steps);
    for (const auto& pass : held.passes) {
      ASSERT_TRUE(pass.cost);
      EXPECT_GT(pass.cost->fixed.value(), 0u);
      ASSERT_EQ(pass.cost->counts.size(), 1u);
      EXPECT_EQ(pass.cost->counts[0].name, kTexels);
      EXPECT_GT(pass.cost->counts[0].price.value(), 0u);
    }
    if (steps == 1) continue;
    // The final pass can close two runs, even when its first input holds.
    node.inputs[1].resize(steps);
    for (U k = 0; k < steps; ++k) {
      node.inputs[1][k].from = InputShape::From::Node;
      node.inputs[1][k].first_same = k;
    }
    const auto moving = exec.plan({&node, 1}, pc);
    const auto rate = [](const auto& pass) { return pass.cost.value().counts.at(0).price.value(); };
    EXPECT_GT(rate(moving.passes.back()), rate(held.passes.back()));
    EXPECT_GT(rate(moving.passes.back()), rate(moving.passes[1]));
  }
}

TEST(Composite, TheFoldsOfSeveralViewsJoinTheGroupAfterItsDefault) {
  using namespace graph;
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  EXPECT_THROW(register_composite_views(r), std::logic_error);
  register_composite(r);
  register_composite_views(r);
  const auto members = r.members("engine.composite", "motion.composite");
  ASSERT_EQ(members.size(), 3u);
  EXPECT_EQ(members[0]->id, "motion.composite");
  EXPECT_EQ(members[1]->id, "motion.composite.views8");
  EXPECT_EQ(members[2]->id, "motion.composite.views4");
  for (auto [member, views, steps, folds] : {std::array{1u, 8u, 1u, 1u}, {1u, 8u, 8u, 1u}, {1u, 8u, 9u, 2u}, {1u, 8u, 24u, 3u},
                                             {2u, 4u, 1u, 1u}, {2u, 4u, 4u, 1u}, {2u, 4u, 8u, 2u}, {2u, 4u, 9u, 3u}}) {
    SCOPED_TRACE(::testing::Message() << views << " views, " << steps << " steps");
    PlanContext pc;
    pc.shutter_steps = steps;
    NodeShape node;
    node.inputs = {std::vector<InputShape>(steps), {InputShape{}}};
    const auto f = members[member]->exec.plan({&node, 1}, pc);
    ASSERT_EQ(f.passes.size(), 2 * folds);
    EXPECT_EQ(std::ranges::count(f.slots, "runs", &SlotTemplate::role), folds > 1);
    // Each batch's views are read in its own two passes alone, so the next batch's could take their storage.
    for (U step = 0; step < steps; ++step)
      for (U p = 0; p < f.passes.size(); ++p)
        EXPECT_EQ(std::ranges::count(f.passes[p].uses, SlotRef::input(0, step, 0), &UseTemplate::slot), p / 2 == step / views);
  }
}

// The kernels are told how far the sums of the other three places lie from the runs, which Metal's validation makes more than
// they can be told where the two are buffers of their own.
TEST(Composite, OnMetalTheOtherPlacesSumsLieBehindTheRuns) {
  using namespace graph;
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_composite(r);
  register_composite_views(r);
  schema::PresetSettingsT p;
  p.output_width = 65, p.output_height = 33, p.shutter_steps = 9, p.samples_3d = 4;
  p.view_transform = "test:reinhard-w4";
  const CompositeFrame frame({}, p);
  const std::vector<InputShape> views(9);
  NodeShape shape;
  shape.inputs = {views, {InputShape{}}};
  Node node;
  node.inputs = {std::vector<Input>(9, Input::absent()), {Input::absent()}};
  const Node* nodes[] = {&node};
  for (const auto* member : r.members("engine.composite", "motion.composite")) {
    std::uint64_t bytes[2] = {};
    std::size_t slots[2] = {};
    for (const bool metal : {false, true}) {
      PlanContext pc;
      pc.shutter_steps = 9;
      pc.device_class = metal ? gpu::DeviceClass::AppleTile : gpu::DeviceClass::VulkanCore;
      const Fragment f = member->exec.plan({&shape, 1}, pc);
      SizeContext c{.nodes = nodes, .fragment = f, .width = 65, .height = 33, .frame = &frame};
      const Sizes s = member->exec.sizes(c);
      ASSERT_EQ(s.error, "");
      ASSERT_EQ(s.slots.size(), f.slots.size());
      slots[metal] = f.slots.size();
      const std::size_t runs = std::size_t(std::ranges::find(f.slots, "runs", &SlotTemplate::role) - f.slots.begin());
      for (std::size_t i = runs; i < s.slots.size(); ++i) bytes[metal] += (s.slots[i] + 255) / 256 * 256;
      for (const PassTemplate& pass : f.passes)
        for (const UseTemplate& use : pass.uses)
          if (use.slot.space == SlotRef::Space::Own) EXPECT_LT(use.slot.index, f.slots.size());
    }
    EXPECT_EQ(slots[0], slots[1] + 1);
    EXPECT_EQ(bytes[0], bytes[1]);
  }
}

TEST(Composite, AFrameWithFewerStepsThanTheGraphIsRefused) {
  using namespace graph;
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_composite(r);
  register_composite_views(r);
  for (const auto* member : r.members("engine.composite", "motion.composite")) for (U steps : {7u, 8u}) {
    SCOPED_TRACE(::testing::Message() << member->id << ", " << steps);
    schema::PresetSettingsT p;
    p.output_width = p.output_height = 64;
    p.shutter_steps = steps;
    p.samples_3d = 4;
    p.view_transform = "test:reinhard-w4";
    const CompositeFrame frame({}, p);
    NodeShape shape;
    shape.inputs = {std::vector<InputShape>(8), {InputShape{}}};
    Node node;
    node.inputs = {std::vector<Input>(8, Input::absent()), {Input::absent()}};
    const Node* nodes[] = {&node};
    PlanContext pc;
    pc.shutter_steps = 8;
    const auto fragment = member->exec.plan({&shape, 1}, pc);
    const auto sizes = member->exec.sizes({.nodes = nodes, .fragment = fragment, .width = 64, .height = 64, .frame = &frame});
    EXPECT_EQ(sizes.error.empty(), steps == 8) << sizes.error;
  }
}

TEST(Composite, UnknownViewOnlyRejectedForSceneReferredContent) {
  schema::PresetSettingsT p;
  p.output_width = p.output_height = p.shutter_steps = 1;
  p.samples_3d = 4;
  p.view_transform = "unknown";
  scene::FrameDescription d;
  EXPECT_EQ(CompositeFrame(d, p).view(), 0u);
  auto s = std::make_shared<scene::Scene3>();
  d.scene3 = s;
  scene::Draw3 draw;
  draw.domain = schema::RadiometricDomain::DisplayReferred;
  s->add(scene::make_run3({draw}));
  auto& card = s->cards.emplace_back();
  auto content = std::make_shared<scene::CardContent>();
  card.content = content;
  card.domain = schema::RadiometricDomain::SceneReferred;
  EXPECT_EQ(CompositeFrame(d, p).view(), 0u);
  content->draws.emplace_back();
  EXPECT_THROW(CompositeFrame(d, p), std::invalid_argument);
  card.domain = schema::RadiometricDomain::DisplayReferred;
  EXPECT_EQ(CompositeFrame(d, p).view(), 0u);
  draw.domain = schema::RadiometricDomain::SceneReferred;
  s->add(scene::make_run3({draw}));
  EXPECT_THROW(CompositeFrame(d, p), std::invalid_argument);
}

TEST(Composite, SingletonOnlyNeedsContiguousBuffersForPresentProducts) {
  using namespace graph;
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_composite(r);
  const auto* impl = r.implementation("engine.composite", "motion.composite");
  ASSERT_NE(impl, nullptr);
  auto fits = [&](U width, U height, bool overlay, bool ids, bool view = false) {
    schema::PresetSettingsT p;
    p.output_width = width;
    p.output_height = height;
    p.shutter_steps = 1;
    p.samples_3d = 4;
    p.view_transform = "test:reinhard-w4";
    const CompositeFrame frame({}, p);
    Node node;
    node.inputs = {{view ? Input::of({0}) : Input::absent()}, {overlay ? Input::of({0}) : Input::absent()}};
    const Node* nodes[] = {&node};
    NodeShape shape;
    shape.inputs = {{InputShape{}}, {InputShape{}}};
    if (view) shape.inputs[0][0].from = InputShape::From::Node;
    if (overlay) shape.inputs[1][0].from = InputShape::From::Node;
    shape.ids = ids;
    const auto fragment = impl->exec.plan({&shape, 1}, {});
    const SizeContext context{nodes, fragment, width, height, 65536, 0, {}, &frame};
    return impl->exec.sizes(context).error.empty();
  };
  EXPECT_TRUE(fits(64, 64, true, false));
  EXPECT_FALSE(fits(64, 64, true, false, true));
  EXPECT_FALSE(fits(4097, 1, true, false));
  EXPECT_TRUE(fits(128, 128, false, true));
  EXPECT_FALSE(fits(16385, 1, false, true));
  EXPECT_TRUE(fits(16385, 1, false, false));
}

TEST(Composite, IncludeOldFootprintsOnceAndKeepHoles) {
  scene::FrameDescription d;
  auto v = std::make_shared<scene::View>();
  v->steps.resize(1);
  auto s = std::make_shared<scene::Scene3>();
  scene::BlockArray<scene::Draw3> draws(1);
  draws[0].model.resize(8);
  s->add(scene::make_run3(std::move(draws)));
  d.scene3 = s;
  d.view = v;
  schema::PresetSettingsT p;
  p.output_width = 65;
  p.output_height = 33;
  p.shutter_steps = 8;
  p.samples_3d = 4;
  p.view_transform = "AgX";
  auto always = [](Rect r) {
    return [r](std::size_t, Region& out) {
      if (!r.empty()) out.push_back(r);
      return true;
    };
  };
  auto bounds = [](std::size_t, Region& out) {
    out.insert(out.end(), {{1, 1, 8, 8}, {64, 32, 65, 33}, {64, 32, 65, 33}});
    return true;
  };
  const CompositeFrame full(d, p, bounds);
  EXPECT_FALSE(full.local());
  EXPECT_EQ(full.run_bytes(), 65 * 33 * 64);
  const CompositeFrame sparse(d, p, bounds, true);
  ASSERT_TRUE(sparse.local());
  // Even two active tiles can require the whole rectangle. The other
  // corner alone needs the ragged pixel, not an out-of-frame tile.
  const Rect raster{0, 0, 65, 33};
  EXPECT_EQ(full.middle_bounds(), raster);
  EXPECT_EQ(sparse.middle_bounds(), raster);
  const CompositeFrame corner(d, p, always(Rect{64, 32, 65, 33}), true);
  EXPECT_EQ(corner.middle_bounds(), (Rect{64, 32, 65, 33}));
  const CompositeFrame island(d, p, always(Rect{9, 19, 23, 24}), true);
  EXPECT_EQ(island.middle_bounds(), (Rect{8, 16, 24, 24}));
  const CompositeFrame outside(d, p, always(Rect{}), true);
  EXPECT_TRUE(outside.middle_bounds().empty());
  ASSERT_EQ(sparse.active(), 2u);
  EXPECT_EQ(sparse.run_bytes(), 2 * 8 * 8 * 32);
  auto words = sparse.tiles();
  ASSERT_EQ(words.size(), 47u);
  EXPECT_EQ(words[45], 0u);
  EXPECT_EQ(words[46], 44u);
  for (U i = 0; i < 45; ++i) EXPECT_EQ(words[i], i == 0 ? 1u : i == 44 ? 2u : 0u);
  // Every pixel may move while its overlay stays fixed: accumulate O/W and S
  // but no closed runs or previous overlay records.
  const CompositeFrame moving(d, p, {}, true);
  EXPECT_FALSE(moving.local());
  EXPECT_EQ(moving.run_bytes(), 65 * 33 * 32);
  d.overlay.resize(8);
  const CompositeFrame varying(d, p, bounds, true);
  EXPECT_FALSE(varying.local());
  EXPECT_EQ(varying.middle_bounds(), raster);
  EXPECT_EQ(varying.run_bytes(), full.run_bytes());
  d.overlay.clear();
  v->steps.resize(8);
  // Under a moving camera the background beyond every draw still holds.
  const CompositeFrame orbit(d, p, bounds, true);
  ASSERT_TRUE(orbit.local());
  EXPECT_EQ(orbit.active(), 2u);
  EXPECT_FALSE(CompositeFrame(d, p, {}, true).local());
  // Skipping a sliver of the frame is not worth bounding every draw: stop at the first that shows it.
  s->add(scene::make_run3({2, s->draw(0)}));
  U calls = 0;
  const CompositeFrame room(d, p, [&](std::size_t, Region& out) {
    ++calls;
    out.push_back({0, 0, 64, 33});
    return true;
  }, true);
  EXPECT_FALSE(room.local());
  EXPECT_EQ(calls, 1u);
}


// ---- The bound on one dispatch (C12 N3): today's graph with the motion composite on apple_tile ----------------------

// The estimates, on apple_tile, from the advisor's declarations (936126e84): motion.composite's per-step pass declares its
// own in its fragment (so `kCompositeCost` is not read and stays empty), and this test's fixture producers carry the
// same figures as composite_gpu_test.cpp's: 6.5 us a dispatch, and 10 ps for each byte a texel reads or writes (ids
// included): 92 bytes for the view, 20 for the overlay and 32 for the capture. A hook left empty makes apple_tile refuse
// that compute pass when lowered, and the acceptance half of the test below is then skipped after it prints the
// figures of the information form.
using graph::Cost;
const std::optional<Cost> kCompositeCost;
const std::optional<Cost> kViewCost = Cost{Cost::Fs::fs(6'500'000'000), {}, {{std::string(graph::kTexels), Cost::Fs::fs(920'000)}}};
const std::optional<Cost> kOverlayCost = Cost{Cost::Fs::fs(6'500'000'000), {}, {{std::string(graph::kTexels), Cost::Fs::fs(200'000)}}};
const std::optional<Cost> kCaptureCost = Cost{Cost::Fs::fs(6'500'000'000), {}, {{std::string(graph::kTexels), Cost::Fs::fs(320'000)}}};

// Information only, never a declaration: 10 us a dispatch and 0.5 ns a texel, the test kinds' placeholder.
const Cost kInformationForm{Cost::Fs::fs(10'000'000'000), {}, {{std::string(graph::kTexels), Cost::Fs::fs(500'000)}}};

std::shared_ptr<const scene::FrameDescription> today_scene(U width, U height, U steps) {
  scene::DescriptionBuilder builder;
  scene::View v;
  v.frame_size = {float(width), float(height)};
  constexpr scene::Mat4 identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  v.steps.push_back({identity, schema::Projection::Perspective, 1, 0, .1f, 100.f});
  builder.view(v);
  scene::Draw3 m;
  m.entity = 7;
  m.domain = schema::RadiometricDomain::SceneReferred;
  for (U k = 0; k < steps; ++k) {
    auto pose = identity;
    pose[12] = float(3 + k * 2);
    m.model.push_back(pose);
  }
  builder.draw3(m);
  scene::Draw2 draw;
  draw.entity = 8;
  draw.opacity = .25f;
  draw.color = {0, 0, 1, 1};
  draw.transform = {1, 0, 0, 1, 0, 0};
  builder.overlay_step({draw});
  return builder.finish();
}

/// The registry: today's kinds, the motion composite (its pass's estimate from its own fragment, else `composite`), and
/// fixture producers of the view, the overlay and the output (estimates `view`, `overlay`, `capture`; the capture
/// regional, as in #388's GPU test). No modules: the instances are for inspection on the CPU.
std::shared_ptr<const graph::RegistrySnapshot> world(std::optional<Cost> composite, std::optional<Cost> view,
                                                     std::optional<Cost> overlay, std::optional<Cost> capture,
                                                     bool override_composite) {
  using namespace graph;
  Registry scratch;
  register_today_kinds(scratch);
  register_engine_forms(scratch);
  register_composite(scratch);
  register_composite_views(scratch);
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  for (const char* id : {kOverlay, kOverlayTiled, kPicture, kPicking}) EXPECT_TRUE(r.add_form(*scratch.form(id)));
  std::string e;
  for (const char* id : {"motion.composite", "motion.composite.views8", "motion.composite.views4"}) {
    Implementation c = *scratch.implementation("engine.composite", id);
    c.exec.pipelines.clear();
    c.exec.modules.clear();
    c.exec.record = nullptr;
    c.exec.plan = [inner = c.exec.plan, composite, override_composite](std::span<const NodeShape> s, const PlanContext& pc) {
      Fragment f = inner(s, pc);
      for (PassTemplate& p : f.passes)
        if (override_composite || !p.cost) p.cost = composite;
      return f;
    };
    EXPECT_TRUE(r.add_implementation(c, &e)) << e;
    if (!c.group.empty()) continue;
    for (auto cls : c.classes) EXPECT_TRUE(r.prefer(c.kind, cls, {c.id}, &e)) << e;
  }
  Component sink;
  sink.name = "pixels";
  sink.kind = gpu::SlotKind::Bytes;
  sink.memory = gpu::Memory::Readback;
  sink.record_bytes = 16;
  EXPECT_TRUE(r.add_form({"check.out", {sink}, "exact"}));
  const auto fixture = [&](std::string kind, PortForms forms, bool capture, std::optional<Cost> cost) {
    Implementation i;
    i.id = "check." + kind;
    i.kind = kind;
    i.forms = std::move(forms);
    i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
    i.exec.regional = capture;
    i.exec.plan = [capture, cost](std::span<const NodeShape> nodes, const PlanContext&) {
      Fragment f;
      PassTemplate p;
      p.name = "fixture";
      if (capture) p.uses.push_back({SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute});
      p.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
      if (nodes[0].ids) p.uses.push_back({SlotRef::output(Port::Ids), gpu::Access::Write, gpu::kStageCompute});
      p.cost = cost;
      f.passes.push_back(p);
      return f;
    };
    EXPECT_TRUE(r.add_implementation(i, &e)) << e;
    for (auto cls : i.classes) EXPECT_TRUE(r.prefer(kind, cls, {i.id}, &e)) << e;
  };
  fixture("engine.view3d", {kStoredView, kIds, {}}, false, view);
  fixture("engine.overlay2d", {kOverlay, kIds, {}}, false, overlay);
  fixture("engine.out.rgba8", {"check.out", "", {{kPicture}}}, true, capture);
  return r.freeze();
}

struct Lowered {
  std::string error;  // the plan's or the instance's refusal
  std::optional<graph::Instance> instance;
};

Lowered lower_today(const graph::RegistrySnapshot& r, U width, U height, U steps,
                    const std::vector<std::pair<std::string, std::uint64_t>>& tuning, U member = 0) {
  using namespace graph;
  const auto d = today_scene(width, height, steps);
  auto p = builtin_preset("preview", r);
  EXPECT_TRUE(p);
  for (const auto& [name, value] : tuning) {
    auto e = std::make_unique<schema::TuningEntryT>();
    e->name = name;
    e->value = value;
    p->tuning->entries.push_back(std::move(e));
  }
  auto& s = *p->settings;
  s.shutter_steps = steps;
  s.output_width = width;
  s.output_height = height;
  gpu::DeviceFacts facts;
  facts.backend = gpu::Backend::Metal;
  facts.unifiedMemory = true;
  facts.limits.maxSlotBytes = std::uint64_t(1) << 32;
  facts.limits.maxDispatch[0] = 65535;
  std::string why;
  const auto preset = resolve_preset(*p, r, gpu::DeviceClass::AppleTile, facts, &why);
  if (!preset) return {"the preset: " + why, {}};
  const auto built = build_today(*d, r, {{OutputKind::Rgba8}, false, false});
  if (!built.graph) return {"the graph: " + built.errors.at(0).to_string(), {}};
  const auto canon = canonical(*built.graph);
  const auto plan = graph::lower(canon.shape, *preset, r);
  if (!plan.plan) return {plan.error, {}};
  const CompositeFrame frame(*d, s);
  struct Keep : Resolver {
    Resolution resolve(const ProductRequest&) override { return {}; }
  } keeper;
  InstanceContext ctx;
  struct Pick : Chooser {
    U member = 0;
    U choose(std::string_view kind, std::string_view, std::span<const std::string>) override {
      return kind == "engine.composite" ? member : 0;
    }
  } pick;
  pick.member = member;
  ctx.chooser = &pick;
  ctx.resolver = &keeper;
  ctx.graph = &*built.graph;
  ctx.canonical = &canon;
  ctx.plan = plan.plan.get();
  std::shared_ptr<const RegistrySnapshot> keep(&r, [](const RegistrySnapshot*) {});
  ctx.registry = keep;
  ctx.preset = &*preset;
  ctx.frame = &frame;
  ctx.reuse_scratch = false;
  auto in = instantiate(ctx);
  if (!in.instance) return {in.error, {}};
  return {{}, std::move(in.instance)};
}

// Today's graph with the motion composite at 1080p, 1440p and 4K, at 1 and 8 steps, on apple_tile at its default bound
// (8 ms): nothing refused, every cut output-neutral against the whole lowering (byte equality is graph-check's). The
// declarations are the advisor's (the hooks above); were one empty, the figures of the information form would be
// printed and the acceptance half skipped.
TEST(DispatchBound, TodaysGraphWithTheMotionCompositeOnAppleTileAtTheDefaultBound) {
  using namespace graph;
  const std::vector<std::pair<U, U>> sizes{{1920, 1080}, {2560, 1440}, {3840, 2160}};
  // Information: each composite pass's estimate under the information form, and what the bound makes of it.
  const auto info = world(kInformationForm, kInformationForm, kInformationForm, kInformationForm, true);
  for (const auto [w, h] : sizes)
    for (const U steps : {1u, 8u}) {
      const Lowered l = lower_today(*info, w, h, steps, {});
      std::uint64_t most = 0;
      std::size_t passes = 0;
      std::string cut = "whole";
      if (l.instance) {
        const Unit& u = l.instance->units.back();
        for (std::size_t p = 0; p < u.passes.size(); ++p)
          if (u.passes[p].kind == PassSite::Kind::Work && u.labels.passes[p].rfind("engine.composite#", 0) == 0) {
            most = std::max(most, u.passes[p].estimate_ps);
            ++passes;
          }
        for (const RunSite& x : u.runs)
          cut = std::to_string(x.works.size()) + " stage(s), " + std::to_string(x.bands) + " bands of " +
                std::to_string(x.band_rows) + " rows";
      }
      // The same pass whole (no run, no bound): what one dispatch of it would be estimated at uncut.
      const Lowered whole = lower_today(*info, w, h, steps, {{"band_bytes", 0}, {"dispatch_ns", 25'000'000}});
      std::uint64_t whole_most = 0;
      if (whole.instance)
        for (std::size_t p = 0; p < whole.instance->units.back().passes.size(); ++p)
          if (whole.instance->units.back().labels.passes[p].rfind("engine.composite#", 0) == 0)
            whole_most = std::max(whole_most, whole.instance->units.back().passes[p].estimate_ps);
      std::cout << "information form " << w << "x" << h << " steps " << steps << ": whole pass "
                << whole_most / 1000 << " ns; at the default tuning: "
                << (l.instance ? "composite passes " + std::to_string(passes) + ", largest estimate " +
                                     std::to_string(most / 1000) + " ns, " + cut
                               : "refused: " + l.error)
                << "\n";
      EXPECT_TRUE(l.instance) << l.error;
    }
  // Acceptance, with the advisor's declarations.
  const auto acceptance = world(kCompositeCost, kViewCost, kOverlayCost, kCaptureCost, false);
  const Lowered probe = lower_today(*acceptance, 1920, 1080, 1, {});
  if (!probe.instance && probe.error.find("no estimate") != std::string::npos)
    GTEST_SKIP() << "the declarations of motion.composite and the fixtures are not all given: "
                 << probe.error;
  for (const auto [w, h, steps, member] : [&] {
         std::vector<std::tuple<U, U, U, U>> all;
         for (const auto [w, h] : sizes) for (const U steps : {1u, 8u}) for (const U member : {0u, 1u, 2u}) all.push_back({w, h, steps, member});
         return all;
       }()) {
      const std::string where = std::to_string(w) + "x" + std::to_string(h) + " steps " + std::to_string(steps) +
                                " member " + std::to_string(member);
      const Lowered cut = lower_today(*acceptance, w, h, steps, {}, member);
      ASSERT_TRUE(cut.instance) << where << ": " << cut.error;
      EXPECT_TRUE(cut.instance->reports.empty()) << where << ": " << cut.instance->reports.front();
      {
        // What the bound made of it: each run's stages, bands and rows, and the largest estimate of each kind's pass.
        const Unit& u = cut.instance->units.back();
        std::map<std::string, std::pair<std::size_t, std::uint64_t>> kinds;  // kind -> (passes, largest estimate)
        for (std::size_t p = 0; p < u.passes.size(); ++p)
          if (u.passes[p].kind == PassSite::Kind::Work) {
            const std::string& label = u.labels.passes[p];
            auto& [n, most] = kinds[label.substr(0, label.find('#'))];
            ++n;
            most = std::max(most, u.passes[p].estimate_ps);
          }
        std::cout << "declared " << where << ":";
        for (const RunSite& x : u.runs)
          std::cout << " run of " << x.works.size() << (x.run == RunSite::kAlone ? " (alone)" : "") << ", " << x.bands
                    << " bands of " << x.band_rows << " rows;";
        for (const auto& [kind, f] : kinds)
          std::cout << " " << kind << " x" << f.first << " at most " << f.second / 1000 << " ns;";
        std::cout << "\n";
      }
      const Lowered whole = lower_today(*acceptance, w, h, steps, {{"band_bytes", 0}, {"dispatch_ns", 25'000'000}}, member);
      ASSERT_TRUE(whole.instance) << where << ": " << whole.error;
      ASSERT_EQ(cut.instance->units.size(), whole.instance->units.size());
      for (std::size_t k = 0; k < cut.instance->units.size(); ++k) {
        EXPECT_EQ(graph::test::neutral(cut.instance->units[k], whole.instance->units[k]), "") << where;
        // The check sees a cut that misses its last band.
        const Unit& cu = cut.instance->units[k];
        if (!cu.runs.empty()) {
          Unit no_last = cu;
          std::erase_if(no_last.passes, [&](const PassSite& s) { return s.run == 0 && s.band + 1 == cu.runs[0].bands; });
          EXPECT_NE(graph::test::neutral(no_last, whole.instance->units[k]), "") << where << ": the last band removed";
        }
        for (const PassSite& s : cut.instance->units[k].passes)
          if (s.kind == PassSite::Kind::Work) EXPECT_LE(s.estimate_ps, 8'000'000'000u) << where;
      }
    }
}
}  // namespace
}  // namespace palladion::render::regions
