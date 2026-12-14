// Recycling a shutter step's private view (C12 N3, Fragment::recyclable): graphs that declare nothing keep their
// instances byte for byte; a declared group is recycled or declined by name (Unit::recycling).
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "support.h"

namespace palladion::graph {
namespace {

using namespace test;
using gpu::DeviceClass;

std::string short_hash(const std::string& s) {
  return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}).hex().substr(0, 16);
}

constexpr std::uint32_t kC = gpu::kStageCompute;
constexpr gpu::Access R = gpu::Access::Read, W = gpu::Access::Write, RW = gpu::Access::ReadWrite;

// ---- The world: a shutter's views folded a step at a time -----------------------------------------------------------
//
// Today's kinds and forms with implementations of this file's own (each recording through a module of its own, as the
// trace device takes; graph-check runs no kernel of theirs):
//   engine.view3d     rv.view: "render" writes its y10.v1 whole (and its ids where demanded) and a scratch; "resolve"
//                     reads the scratch and updates the store (component 4) in place, and, judged, writes a report the
//                     judge reads (capacity "store", the store's records). Optionally cut on its own axis "pixels".
//   engine.composite  rv.fold (regional): per step k a pass "fold.k" reading view k's five components, the accumulator
//                     written at step 0 and updated after, the picture written at the last step; or rv.fold.acc (not
//                     regional): one pass per step on the Step axis, accumulating into the picture.
//   engine.out.rgba8  rv.encode: the picture into Readback bytes.
//   rv.post, rv.sep   stage 6 pointwise over a display picture: rv.post regional, rv.sep not.
struct Options {
  bool declare = true;       // rv.view declares its main product recyclable (Fragment::recyclable)
  bool judged = false;       // rv.view's resolve writes a report its judge reads
  bool cut = false;          // rv.view's render is cut on its own axis "pixels" (CutAxis)
  std::uint64_t view_ps = 2'000;     // render's estimate per pixel
  bool accumulate = false;   // engine.composite is rv.fold.acc
  std::uint64_t fold_ps = 100'000;   // a fold pass's estimate per texel
};

std::uint64_t pixels_of(const SizeContext& c) { return std::uint64_t(c.width) * c.height; }

NodeKind pointwise_kind(std::string id) {
  NodeKind k;
  k.id = std::move(id);
  k.stage = Stage::Frame;
  k.inputs = {port("in", display())};
  k.params = {f32("gain")};
  k.output = as_port(0);
  return k;
}

void register_world(Registry& r, const Options& o) {
  register_today_kinds(r);
  register_engine_forms(r);
  register_test_forms(r);
  register_graph_tuning(r);
  {
    Implementation i = impl("engine.view3d", "rv.view", "", {kY10, kIds, {}}, [o](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("scratch"), bytes("report", gpu::Memory::Readback)};
      std::vector<UseTemplate> render{use(SlotRef::own(0), W, kC), use(SlotRef::output(), W, kC)};
      if (s[0].ids) render.push_back(use(SlotRef::output(Port::Ids), W, kC));
      PassTemplate p0 = pass("render", gpu::PassKind::Compute, std::move(render));
      p0.cost = Cost{1'000'000, o.cut ? o.view_ps : 0, {{"pixels", o.cut ? 0 : o.view_ps}}};
      if (o.cut) p0.cut = CutAxis{"pixels", 1, std::nullopt};
      std::vector<UseTemplate> resolve{use(SlotRef::own(0), R, kC), use(SlotRef::output(Port::Main, 4), RW, kC)};
      if (o.judged) resolve.push_back(use(SlotRef::own(1), W, kC));
      f.passes = {std::move(p0), pass("resolve", gpu::PassKind::Compute, std::move(resolve))};
      if (o.judged) f.judged = {{"store", {1}}};
      f.capacities = {"store"};
      f.recyclable = o.declare;
      return f;
    });
    i.exec.outputs = [](const SizeContext& c) {
      const std::uint64_t store = c.learned[0].value_or(std::max<std::uint64_t>(pixels_of(c) / 16, 1)) * 64;
      return std::vector<std::vector<std::uint64_t>>{{0, 0, 0, 0, store}, {0}};
    };
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {pixels_of(c) * 4, 16};
      s.counts = {{"pixels", pixels_of(c), std::nullopt}};
      return s;
    };
    i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>> words) {
      Judgement j;
      std::uint32_t demand = 0;
      if (words[0].size() >= 4) std::memcpy(&demand, words[0].data(), 4);
      if (demand) j.overflowed(0, demand);
      return j;
    };
    add(r, std::move(i));
    line(r, "engine.view3d", {"rv.view"});
  }
  if (!o.accumulate) {
    Implementation i = impl("engine.composite", "rv.fold", "", {"t.picture", kIds, {{kY10}, {}}},
                            [o](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("acc")};
      const std::uint32_t steps = std::max<std::uint32_t>(s[0].steps, 1);
      const bool single = s[0].inputs[0].size() == 1;
      for (std::uint32_t k = 0; k < steps; ++k) {
        std::vector<UseTemplate> u{use(SlotRef::input(0, single ? 0 : std::int32_t(k)), R, kC),
                                   use(SlotRef::own(0), k ? RW : W, kC)};
        if (k + 1 == steps) u.push_back(use(SlotRef::output(), W, kC));
        if (!k && s[0].ids) {
          u.push_back(use(SlotRef::input(0, 0, SlotRef::kAll, Port::Ids), R, kC));
          u.push_back(use(SlotRef::output(Port::Ids), W, kC));
        }
        PassTemplate p = pass("fold." + std::to_string(k), gpu::PassKind::Compute, std::move(u));
        p.cost = Cost{1'000'000, 0, {{std::string(kTexels), o.fold_ps}}};
        f.passes.push_back(std::move(p));
      }
      return f;
    });
    i.exec.regional = true;
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {pixels_of(c) * 16};
      return s;
    };
    add(r, std::move(i));
  } else {
    Implementation i = impl("engine.composite", "rv.fold.acc", "", {"t.picture", kIds, {{kY10}, {}}},
                            [](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      std::vector<UseTemplate> u{use(SlotRef::input(0, SlotRef::kStep), R, kC), use(SlotRef::output(), W, kC, 0, true)};
      if (s[0].ids) {
        u.push_back(use(SlotRef::input(0, SlotRef::kStep, SlotRef::kAll, Port::Ids), R, kC));
        u.push_back(use(SlotRef::output(Port::Ids), W, kC, 0, true));
      }
      PassTemplate p = pass("fold", gpu::PassKind::Compute, std::move(u), Axis::Step);
      p.cost = Cost{1'000'000, 0, {}};
      f.passes = {std::move(p)};
      return f;
    });
    add(r, std::move(i));
  }
  line(r, "engine.composite", {o.accumulate ? "rv.fold.acc" : "rv.fold"});
  {
    Implementation i = impl("engine.out.rgba8", "rv.encode", "", {"t.readback8", "", {{}}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      PassTemplate p = pass("encode", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)});
      p.cost = Cost{1'000'000, 0, {}};
      f.passes = {std::move(p)};
      return f;
    });
    add(r, std::move(i));
    line(r, "engine.out.rgba8", {"rv.encode"});
  }
  for (const bool regional : {true, false}) {
    const std::string id = regional ? "rv.post" : "rv.sep";
    r.add_kind(pointwise_kind(id));
    Implementation i = impl(id, id, "", {"t.picture", "", {{}}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      PassTemplate p = pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)});
      p.cost = Cost{1'000'000, 0, {{std::string(kTexels), 1'000}}};
      f.passes = {std::move(p)};
      return f;
    });
    i.exec.regional = regional;
    add(r, std::move(i));
    line(r, id, {id});
  }
}

/// What a frame of the world holds besides its views and fold: after the fold, `sep` (rv.sep) and then `posts` rv.post
/// nodes, in that order, before the encode.
struct Shape {
  std::uint32_t steps = 8;
  bool ids = false;       // an ids root on the fold
  bool sep = false;
  std::uint32_t posts = 0;
  int extra_reader = -1;  // a second fold over view k alone, under a second output root
};

Graph frame(const RegistrySnapshot& r, const Shape& sh) {
  const auto section = [](const std::string& s) {
    return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()});
  };
  GraphBuilder b(r);
  const std::array<float, 2> size{64, 64};
  const Params fold_params{Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(size)};
  std::vector<Input> views, overlays;
  for (std::uint32_t k = 0; k < sh.steps; ++k) {
    views.push_back(Input::of(b.add("engine.view3d", {Value::of(section("view")), Value::of(section("scene3")), Value::u32(k)})));
    overlays.push_back(Input::absent());
  }
  const NodeRef fold = b.add("engine.composite", fold_params, {views, overlays});
  NodeRef last = fold;
  if (sh.sep) last = b.add("rv.sep", {Value::f32(0.5f)}, {{Input::of(last)}});
  for (std::uint32_t k = 0; k < sh.posts; ++k) last = b.add("rv.post", {Value::f32(1.0f + float(k))}, {{Input::of(last)}});
  b.picture(last);
  b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(last)}}));
  if (sh.ids) b.root(RootKind::Ids, fold);
  if (sh.extra_reader >= 0) {
    const NodeRef other = b.add("engine.composite", fold_params, {{views[std::size_t(sh.extra_reader)]}, {Input::absent()}});
    b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(other)}}));
  }
  return built(b.build());
}

struct RWorld {
  Registry r;
  gpu::DeviceClass cls;
  std::unique_ptr<gpu::trace::TraceDevice> td;
  std::uint32_t width = 64, height = 64;
  std::shared_ptr<const RegistrySnapshot> snap;
  std::shared_ptr<const Pipelines> warmed;

  RWorld(gpu::DeviceClass c, const Options& o) : cls(c) {
    register_world(r, o);
    td = gpu::trace::TraceDevice::create(c);
    snap = r.freeze();
    std::string e;
    warmed = Pipelines::warm(*snap, td->device(), nullptr, &e);
    if (!warmed) ADD_FAILURE() << "the pipelines were not warmed: " << e;
  }
  ResolvedPreset preset(const std::vector<std::pair<std::string, std::uint64_t>>& tuning, std::uint32_t steps) const {
    std::string e;
    std::optional<ResolvedPreset> p = preset_for(r, cls, tuning, steps, width, height, &e);
    if (!p) {
      ADD_FAILURE() << "the preset did not resolve: " << e;
      return {};
    }
    return std::move(*p);
  }
};

/// A frame of the world planned and instantiated: everything an instance points at, held.
struct Made {
  Graph graph;
  ResolvedPreset preset;
  Planned planned;
  std::unique_ptr<FixedResolver> resolver;
  InstanceContext ctx;
  Instantiated in;
};

std::unique_ptr<Made> make(const RWorld& w, const Shape& sh,
                           const std::vector<std::pair<std::string, std::uint64_t>>& tuning,
                           const std::function<void(InstanceContext&)>& adjust = {}) {
  auto m = std::make_unique<Made>();
  m->graph = frame(*w.snap, sh);
  m->preset = w.preset(tuning, sh.steps);
  m->planned = plan_of(m->graph, m->preset, w.r);
  if (!m->planned.plan) {
    ADD_FAILURE() << m->planned.error;
    return m;
  }
  m->resolver = std::make_unique<FixedResolver>(w.td->device(), Answer::Keep);
  InstanceContext& x = m->ctx;
  x.graph = &m->graph;
  x.canonical = &m->planned.canonical;
  x.plan = m->planned.plan.get();
  x.registry = w.snap;
  x.pipelines = w.warmed;
  x.device = &w.td->device();
  x.preset = &m->preset;
  x.resolver = m->resolver.get();
  if (adjust) adjust(x);
  m->in = instantiate(x);
  return m;
}

// ---- The declaration --------------------------------------------------------------------------------------------

// A main product a member declares recyclable is marked in the plan's print, so the plan's hash moves for the plans that
// use it and for no other: the views' products alone, and nothing where nothing declares.
TEST(RecycleDeclaration, ThePlanMarksTheDeclaredProductsOnly) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    std::string printed[2];
    for (const bool declare : {false, true}) {
      Options o;
      o.declare = declare;
      RWorld w(cls, o);
      const auto m = make(w, Shape{}, {});
      ASSERT_TRUE(m->planned.plan);
      const Plan& p = *m->planned.plan;
      printed[declare] = p.print();
      std::uint32_t marked = 0;
      for (const PlanProduct& q : p.products) {
        const bool view = p.nodes[q.node].shape.kind == "engine.view3d" && q.port == Port::Main;
        EXPECT_EQ(q.recyclable, declare && view) << q.node;
        marked += q.recyclable;
      }
      EXPECT_EQ(marked, declare ? 8u : 0u);
    }
    EXPECT_EQ(printed[0].find("recyclable"), std::string::npos);
    std::size_t lines = 0;
    for (std::size_t at = printed[1].find(" recyclable\n"); at != std::string::npos; at = printed[1].find(" recyclable\n", at + 1))
      ++lines;
    EXPECT_EQ(lines, 8u) << printed[1];
    EXPECT_NE(short_hash(printed[0]), short_hash(printed[1]));
  }
}

// ---- Graphs that declare nothing ----------------------------------------------------------------------------------

/// The instance print's hash of graphs that declare nothing, over the stand-ins and the test kinds, on both classes and
/// under the tunings that move the order (lists, stream_steps, band_bytes, dispatch_ns): pinned at bbbb9e64d, before a
/// fragment could declare its main product recyclable. The print holds every slot, pass and list in order, so an equal
/// hash is an equal order, reuse and reservation.
TEST(RecycleUndeclared, InstancePrintsArePinned) {
  struct Case {
    std::string name;
    bool standins;
    std::function<Graph(const RegistrySnapshot&)> make;
    std::uint32_t steps;
  };
  const std::vector<Case> cases{
      {"3d8", true, [](const RegistrySnapshot& r) { return built(today_3d(r, 8)); }, 8},
      {"3d2ids", true, [](const RegistrySnapshot& r) { return built(today_3d(r, 2, true)); }, 2},
      {"3d1", true, [](const RegistrySnapshot& r) { return built(today_3d(r, 1)); }, 1},
      {"three", false, [](const RegistrySnapshot& r) { return three_segments(r); }, 1},
  };
  const std::vector<std::vector<std::pair<std::string, std::uint64_t>>> tunings{
      {},
      {{"lists_per_frame", 4}, {"stream_steps", 1}},
      {{"band_bytes", 1 << 16}, {"lists_per_frame", 2}},
      {{"dispatch_ns", 100'000}},
  };
  std::vector<std::string> got;
  for (const Case& c : cases)
    for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
      for (std::size_t t = 0; t < tunings.size(); ++t) {
        World w(c.standins, cls);
        const Graph g = c.make(*w.snapshot());
        const ResolvedPreset pr = w.preset(tunings[t], c.steps);
        const Planned p = plan_of(g, pr, w.r);
        ASSERT_TRUE(p.plan) << p.error;
        FixedResolver res(w.td->device(), Answer::Keep);
        const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
        const Instantiated in = instantiate(ctx);
        const std::string print = in.instance ? in.instance->print() : "refused: " + in.error;
        got.push_back(c.name + " " + gpu::className(cls) + " " + std::to_string(t) + " " + short_hash(print));
      }
  const std::vector<std::string> pinned{
    "3d8 vulkan_core 0 a9a1a84a43f8d371",
    "3d8 vulkan_core 1 6050e9102cb0a8f4",
    "3d8 vulkan_core 2 a0f2a28e80eadd49",
    "3d8 vulkan_core 3 a9a1a84a43f8d371",
    "3d8 apple_tile 0 f7534564225ec693",
    "3d8 apple_tile 1 88cab01ada825dda",
    "3d8 apple_tile 2 f7534564225ec693",
    "3d8 apple_tile 3 f7534564225ec693",
    "3d2ids vulkan_core 0 4d917fb35e07e73f",
    "3d2ids vulkan_core 1 30884ef294c7e5d4",
    "3d2ids vulkan_core 2 4d917fb35e07e73f",
    "3d2ids vulkan_core 3 4d917fb35e07e73f",
    "3d2ids apple_tile 0 deafe1a7db18882c",
    "3d2ids apple_tile 1 ec92a17841bae45f",
    "3d2ids apple_tile 2 deafe1a7db18882c",
    "3d2ids apple_tile 3 deafe1a7db18882c",
    "3d1 vulkan_core 0 6b25f086873c4ecf",
    "3d1 vulkan_core 1 372b2860d6438708",
    "3d1 vulkan_core 2 026bea8e9781f659",
    "3d1 vulkan_core 3 6b25f086873c4ecf",
    "3d1 apple_tile 0 9bd738397fa1733a",
    "3d1 apple_tile 1 9caf526642d8335b",
    "3d1 apple_tile 2 0bc75bb292b2cd87",
    "3d1 apple_tile 3 9bd738397fa1733a",
    "three vulkan_core 0 3fb53a68aede4129",
    "three vulkan_core 1 9be691130775b5a4",
    "three vulkan_core 2 caaaba5caa809c08",
    "three vulkan_core 3 3fb53a68aede4129",
    "three apple_tile 0 2a51e848cf4a0e24",
    "three apple_tile 1 6fe8d7e23e265a85",
    "three apple_tile 2 2a51e848cf4a0e24",
    "three apple_tile 3 2a51e848cf4a0e24",
  };
  EXPECT_EQ(got, pinned);
}

}  // namespace
}  // namespace palladion::graph
