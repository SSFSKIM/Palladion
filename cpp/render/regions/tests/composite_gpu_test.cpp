// Real engine.composite between fixture producers of the two input forms and a
// display-linear readback sink. The colour and ID comparisons are same-executor.
#include <gtest/gtest.h>

#include <array>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <string>

#include "palladion/ir/light_colour.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/counters.h"
#include "palladion/shaders/pld_regions_check_shaders.h"

namespace palladion::render::regions {
namespace {
using namespace graph;
namespace tk = gpu::testkit;
constexpr U width = 65, height = 33;
using A = std::uint64_t;
struct ViewPush {
  A store;
  U w, h, x, id;
  Rect drawn;
  A ow, s, edge, entity;
};
struct OverlayPush {
  A records;
  U w, h, id, opaque;
  A tiles, entity;
};
struct CapturePush {
  A pixels;
  U w, h, x, y, pitch, pad;
  A picture;
};
static_assert(sizeof(ViewPush) == 72 && sizeof(OverlayPush) == 40 && sizeof(CapturePush) == 40);

struct Inputs : CompositeFrame {
  const scene::FrameDescription& desc;
  bool stale = false, sent = false;
  std::function<Rect(U)> drawn;  // of each step's view; none, all of it
  Inputs(const scene::FrameDescription& d, const schema::PresetSettingsT& s, bool local, bool shrink,
         OverlaySource source, bool bounded = true)
      : CompositeFrame(d, s, !bounded ? Footprint{} : [&](size_t i, Region& out) {
          for (const auto& pose : d.scene3->draw(U(i)).model) {
            const U x = U(pose.at[0]);
            out.push_back(shrink ? Rect{0, 0, 1, 1} : Rect{x, 9, x + 6, 19});
          }
          return true;
        }, local, source), desc(d) {}
};

enum Producer { View, Overlay, Tiled, Capture };  // Tiled: Overlay's values in motion.overlay.v2

void fixture(Registry& r, Producer what, std::string kind, PortForms forms, const char* entry) {
  Implementation impl;
  impl.id = "check." + kind;
  impl.kind = kind;
  impl.forms = std::move(forms);
  impl.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  auto mod = check::input_check();
  impl.exec.modules = {mod};
  impl.exec.pipelines = {gpu::ComputePipelineDesc{mod, entry, entry}};
  impl.exec.regional = what == Capture;
  if (what == Tiled) {
    impl.exec.outputs = [](const SizeContext& c) {
      return std::vector<std::vector<A>>{{overlay_pixel_bytes(c.width, c.height), overlay_tile_bytes(c.width, c.height)}};
    };
  }
  impl.exec.plan = [what](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment f;
    PassTemplate p;
    p.name = "fixture";
    // Tiny synthetic passes. Charge each byte read or written (IDs
    // included) twice the ~5 ps/B slope of the 64 vs 32 B run sweep.
    // L4's direct RGBA32F readback reached 156.66 ms / 4K including
    // composition; use that envelope instead for a readback on Vulkan.
    const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
    const U bytes = what == View ? 92 : what == Overlay ? 20 : what == Tiled ? 40 : 32;
    const U texel_fs = !apple && what == Capture ? 19'000'000 : 10'000 * bytes;
    p.cost = Cost{Cost::Fs::fs(apple ? 6'500'000'000ull : 8'000'000'000ull), {}, {{std::string(kTexels), Cost::Fs::fs(texel_fs)}}};
    if (what == Capture) p.uses.push_back({SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute});
    p.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
    if (nodes[0].ids) p.uses.push_back({SlotRef::output(Port::Ids), gpu::Access::Write, gpu::kStageCompute});
    f.passes.push_back(p);
    return f;
  };
  impl.exec.record = [what](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    auto emit = [&](auto p) { e->dispatch(c.pipelines[0], &p, sizeof p, (width + 7) / 8, (height + 7) / 8); };
    const auto& d = static_cast<const Inputs&>(*static_cast<const CompositeFrame*>(c.frame)).desc;
    const bool ids = c.uses.size() == 2;
    auto& u = c.uses[0];
    if (what == Capture) {
      const auto& a = c.region;
      const CapturePush p{e->address(c.uses[1][0]), a.width, a.height, a.x, a.y, width, 0, e->handle(u[0])};
      e->dispatch(c.pipelines[0], &p, sizeof p, (a.width + 7) / 8, (a.height + 7) / 8);
    } else if (what == View) {
      const auto& draw = d.scene3->draw(0);
      const auto& data = static_cast<const Inputs&>(*static_cast<const CompositeFrame*>(c.frame));
      // Stands in for projection: the column follows the mesh's pose, or a held mesh the camera's.
      const U step = c.nodes[0]->params[2].u;
      const auto& camera = d.view->steps;
      const float column = draw.model.size() == 1 && camera.size() > 1 ? camera[step].view_from_world[12] : float(draw.model[step].at[0]);
      const U x = U(column) | U(data.stale) << 31 | U(data.sent) << 30;
      emit(ViewPush{e->address(u[3]), width, height, x, ids ? draw.entity : 0,
                    data.drawn ? data.drawn(step) : Rect{0, 0, width, height}, e->handle(u[0]), e->handle(u[1]), e->handle(u[2]), ids ? e->handle(c.uses[1][0]) : 0});
    } else {
      for (auto& step : d.overlay) {
        if (step->hash != c.nodes[0]->params[0].hash) continue;
        auto& draw = *step->draws[0];
        emit(OverlayPush{e->address(u[0]), width, height, ids ? draw.entity : 0, draw.opacity == .5f ? 2u : U(draw.opacity == 1),
                         what == Tiled ? e->address(u[1]) : 0, ids ? e->handle(c.uses[1][0]) : 0});
        break;
      }
    }
    e->end();
  };
  std::string error;
  ASSERT_TRUE(r.add_implementation(impl, &error)) << error;
  for (auto cls : impl.classes) ASSERT_TRUE(r.prefer(kind, cls, {impl.id}, &error)) << error;
}

struct Output {
  std::vector<std::array<float, 4>> picture;
  std::vector<U> ids;
  A uploaded = 0;
};

// The same graph with some steps' views absent, which today's builder never makes and the kind allows.
BuildResult without_views(const Graph& g, const RegistrySnapshot& registry, std::span<const U> steps) {
  GraphBuilder b(registry);
  std::vector<std::optional<NodeRef>> at(g.nodes().size());
  const auto absent = [&](const Node& n) {
    return n.kind->id == "engine.view3d" && std::ranges::find(steps, n.params[2].u) != steps.end();
  };
  for (std::size_t i = 0; i < at.size(); ++i) {
    const Node& n = g.nodes()[i];
    if (absent(n)) continue;
    auto inputs = n.inputs;
    for (auto& port : inputs) for (Input& in : port)
      if (in.from == Input::From::Node) in = at[in.node.index] ? Input::of(*at[in.node.index]) : Input::absent();
    at[i] = b.add(n.kind->id, n.params, std::move(inputs), n.place, n.frame);
  }
  b.picture(*at[g.picture_index()]);
  for (const Root& r : g.roots()) if (at[r.node]) b.root(r.kind, *at[r.node]);
  return b.build();
}

// By name, never by position: a group without it fails the frame.
struct Pick final : Chooser {
  std::string id;
  U choose(std::string_view kind, std::string_view, std::span<const std::string> members) override {
    return kind == "engine.composite" ? U(std::ranges::find(members, id) - members.begin()) : 0;
  }
};

// Whether views are drawn only where the fold says it reads them, or not even in the step it wants whole.
enum class Drawn { Whole, AsRead, Nowhere };

struct World {
  std::shared_ptr<const RegistrySnapshot> registry;
  std::shared_ptr<const Pipelines> pipelines;
};

struct Runner {
  gpu::Device& device;
  World worlds[2];  // the overlay as motion.overlay.v1, and as v2
  bool tiled = false;
  std::vector<U> absent;  // the steps without a view
  U granted = 0;  // of the last fold's views, those it did not want whole
  bool stale = false, sent = false;
  bool bounded = true;      // false: nothing says where the view changes, as from a source that gives no bounds
  bool single_run = false;  // of the last run
  Drawn drawn = Drawn::Whole;
  // Every frame is folded by each member of the group from each form of the overlay, and each must give the first
  // one's bytes. Not where the frame's own bounds are false: each member then reads another part of what is wrong.
  bool every_member = true;

  void run(const scene::FrameDescription& d, U steps, std::string view, bool local, bool shrink, bool ids, Output& result,
           U rows = 0, OverlaySource source = OverlaySource::Unknown, bool expect_sparse_ink = false) {
    const auto members = worlds[0].registry->members("engine.composite", "motion.composite");
    if (members.empty()) {  // a control of its own
      fold({}, d, steps, view, local, shrink, ids, result, rows, source, expect_sparse_ink);
      return;
    }
    ASSERT_EQ(members.size(), 3u);
    ASSERT_NO_FATAL_FAILURE(fold(members[0]->id, d, steps, view, local, shrink, ids, result, rows, source, expect_sparse_ink));
    if (!every_member || shrink) return;
    for (const auto* member : members) for (bool tiles : {false, true}) {
      if (member == members[0] && !tiles) continue;
      SCOPED_TRACE(member->id + (tiles ? " from tiles" : ""));
      Output other;
      tiled = tiles;
      fold(member->id, d, steps, view, local, shrink, ids, other, rows, source, expect_sparse_ink);
      tiled = false;
      if (::testing::Test::HasFatalFailure()) return;
      EXPECT_EQ(result.ids, other.ids);
      EXPECT_EQ(result.uploaded, other.uploaded);
      EXPECT_EQ(std::memcmp(result.picture.data(), other.picture.data(), width * height * 16), 0);
    }
  }

  void fold(const std::string& member, const scene::FrameDescription& d, U steps, std::string view, bool local, bool shrink,
            bool ids, Output& result, U rows, OverlaySource source, bool expect_sparse_ink) {
    const auto& [registry, pipelines] = worlds[tiled];
    auto p = builtin_preset("preview", *registry);
    ASSERT_TRUE(p);
    auto band = std::make_unique<schema::TuningEntryT>();
    band->name = "band_bytes";
    band->value = rows * width * (ids ? 36u : 32u);  // two float4 outputs, optional picking
    p->tuning->entries.push_back(std::move(band));
    auto& s = *p->settings;
    s.shutter_steps = steps;
    s.output_width = width;
    s.output_height = height;
    s.view_transform = std::move(view);
    Inputs data(d, s, local, shrink, source, bounded);
    // Without bounds only a backdrop that holds still is known not to change.
    const bool held = d.view->steps.size() == 1 && (!d.scene3 || std::ranges::all_of(d.scene3->runs, [](const auto& r) { return r.run->steps == 1; }));
    single_run = data.single_run();
    data.stale = stale, data.sent = sent;
    EXPECT_EQ(data.local(), local && (bounded || held) && steps >= 3 && (d.overlay.size() <= 1 || expect_sparse_ink));
    std::string why;
    const auto preset = resolve_preset(*p, *registry, device.deviceClass(), device.facts(), &why);
    ASSERT_TRUE(preset) << why;
    auto built = build_today(d, *registry, {{OutputKind::Rgba8}, false, ids});
    ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
    if (!absent.empty()) built = without_views(*built.graph, *registry, absent);
    ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
    const auto canon = canonical(*built.graph);
    const auto plan = graph::lower(canon.shape, *preset, *registry);
    ASSERT_TRUE(plan.plan) << plan.error;
    LocalResolver resolver(device, device.derivedBudget());
    resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
    InstanceContext ctx;
    ctx.graph = &*built.graph;
    ctx.canonical = &canon;
    ctx.plan = plan.plan.get();
    ctx.registry = registry;
    ctx.preset = &*preset;
    ctx.resolver = &resolver;
    ctx.pipelines = pipelines;
    ctx.count_dispatches = true;
    ctx.device = &device;
    ctx.frame = static_cast<const CompositeFrame*>(&data);
    Pick pick;
    pick.id = member;
    if (!member.empty()) ctx.chooser = &pick;
    if (drawn != Drawn::Whole) {
      const auto node = std::ranges::find(built.graph->nodes(), "engine.composite", [](const Node& n) { return n.kind->id; });
      ASSERT_NE(node, built.graph->nodes().end());
      const auto& reads = registry->implementation("engine.composite", member)->exec.input_region;
      ASSERT_TRUE(reads);
      data.drawn = [this, &data, &reads, node = &*node](U step) {
        const Node* nodes[]{node};
        static const Fragment none;
        const auto r = reads({.nodes = nodes, .fragment = none, .width = width, .height = height,
                              .frame = static_cast<const CompositeFrame*>(&data)}, 0, step);
        if (!r) return drawn == Drawn::Nowhere ? Rect{} : Rect{0, 0, width, height};
        ++granted;
        return Rect{r->x, r->y, r->x + r->width, r->y + r->height};
      };
      granted = 0;
    }
    const auto inst = instantiate(ctx);
    ASSERT_TRUE(inst.instance) << inst.error;
    ASSERT_EQ(inst.instance->units.size(), 1u);
    if (!member.empty()) {
      ASSERT_TRUE(std::ranges::any_of(inst.instance->works, [&](const Work& w) { return w.implementation == member; }));
    }
    const auto& unit = inst.instance->units[0];
    if (rows) {
      ASSERT_EQ(unit.runs.size(), 1u) << "composite and capture did not form a run";
      const auto& run = unit.runs.front();
      ASSERT_EQ(run.works.size(), 2u);
      ASSERT_EQ(run.band_rows, rows);
      ASSERT_EQ(run.bands, (height + rows - 1) / rows);
    } else {
      ASSERT_TRUE(unit.runs.empty());
    }
    auto a = device.admit(device.frameBudget(), unit.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    {
      ProducerCounts counts;
      CounterScope scope(&counts);
      ASSERT_TRUE(prepare(*inst.instance, 0, *a.frame, ctx, &why)) << why;
      result.uploaded = counts.composite_stream_bytes;
    }
    auto rec = device.record(a.frame, unit.graph, unit.bindings, unit.labels);
    ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
    ASSERT_TRUE(record(*inst.instance, 0, *rec, device, ctx, &why)) << why;
    ASSERT_EQ(unit.graph.segments.size(), 1u);
    result.picture.resize(width * height);
    if (ids) result.ids.resize(width * height);
    U captured = 0;
    rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
      for (U i = 0; i < unit.slots.size(); ++i) {
        if (unit.graph.slots[i].memory != gpu::Memory::Readback) continue;
        const auto bytes = raw->readback(i);
        if (bytes.size() == result.picture.size() * 16) {
          std::memcpy(result.picture.data(), bytes.data(), bytes.size());
          captured |= 1;
        } else if (ids && bytes.size() == result.ids.size() * 4) {
          std::memcpy(result.ids.data(), bytes.data(), bytes.size());
          captured |= 2;
        }
      }
    });
    const gpu::SegmentRef seg{rec, 0};
    const auto serial = device.submit({&seg, 1});
    ASSERT_NE(serial, 0u) << rec->refusal();
    device.wait(serial);
    a.frame->release();
    ASSERT_EQ(captured, ids ? 3u : 1u);
  }
};

std::shared_ptr<const scene::FrameDescription> scene_for(U n, bool moving, bool split, U id, bool flash = false, bool omit_corner = false) {
  scene::DescriptionBuilder builder;
  scene::View v;
  v.frame_size = {width, height};
  constexpr scene::Mat4 identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
  v.steps.push_back({identity, schema::Projection::Perspective, 1, 0, .1f, 100.f});
  builder.view(v);
  scene::Draw3 m;
  m.entity = id;
  m.domain = schema::RadiometricDomain::SceneReferred;
  for (U k = 0; k < (moving ? n : 1); ++k) {
    auto pose = identity;
    // A disjoint column on two tile rows, in the ragged rightmost group.
    pose[12] = float(k == 6 ? width - 3 : 3 + k * 2);
    m.model.push_back(pose);
  }
  builder.draw3(m);
  for (U k = 0; k < (split ? n : 1); ++k) {
    scene::Draw2 draw;
    draw.entity = id + 1;
    draw.opacity = split && k >= n / 2 ? 1.f : .25f;
    if (flash) draw.opacity = k == 3 ? .5f : .25f;
    draw.color = {0, 0, 1, 1};
    draw.transform = {1, 0, 0, 1, 0, 0};
    if (!flash) {
      builder.overlay_step({draw});
      continue;
    }
    // The fixture shader uses opacity as its switch. These two screen
    // footprints bound the resulting changes, not the constant blue column.
    draw.geometry = scene::GeometryRef::generated(scene::make_path32(
        {0,1,1,1,4}, {{0,0}, {1,0}, {1,-1}, {0,-1}}));
    draw.transform[4] = 3 - width * .5f;
    draw.transform[5] = height * .5f - 9;
    auto corner = draw;
    corner.transform[4] += 61;
    corner.transform[5] -= 23;
    if (omit_corner) builder.overlay_step({draw});
    else builder.overlay_step({draw, corner});
  }
  return builder.finish();
}

void setup(Runner& runner, bool full_table = false, bool tiled = false) {
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  if (full_table) {
    Registry source = r;
    register_composite(source);
    for (auto form : {kPicture, kOverlay, kOverlayTiled, kPicking}) ASSERT_TRUE(r.add_form(*source.form(form)));
    auto control = *source.implementation("engine.composite", "motion.composite");
    control.id = "check.composite.full_table";
    // Size the colour stream as for a view. The graph, bindings, upload
    // and shader still receive the original overlay-only frame.
    control.exec.sizes = [size = control.exec.sizes](SizeContext c) {
      Node node = *c.nodes.front();
      node.inputs[0] = {Input::of({0})};
      const Node* nodes[]{&node};
      c.nodes = nodes;
      return size(c);
    };
    std::string why;
    ASSERT_TRUE(r.add_implementation(control, &why)) << why;
    for (auto cls : control.classes) ASSERT_TRUE(r.prefer(control.kind, cls, {control.id}, &why)) << why;
  } else {
    register_composite(r, ViewReads::ActiveTiles);
    register_composite_views(r, ViewReads::ActiveTiles);
  }
  Component sink;
  sink.name = "pixels";
  sink.kind = gpu::SlotKind::Bytes;
  sink.memory = gpu::Memory::Readback;
  sink.record_bytes = 16;
  ASSERT_TRUE(r.add_form({"check.out", {sink}, "exact"}));
  fixture(r, View, "engine.view3d", {kStoredView, kIds, {}}, "csView");
  if (tiled) fixture(r, Tiled, "engine.overlay2d", {kOverlayTiled, kIds, {}}, "csOverlayTiled");
  else fixture(r, Overlay, "engine.overlay2d", {kOverlay, kIds, {}}, "csOverlay");
  fixture(r, Capture, "engine.out.rgba8", {"check.out", "", {{kPicture}}}, "csCapture");
  World& world = runner.worlds[tiled];
  world.registry = r.freeze();
  std::string why;
  world.pipelines = Pipelines::begin(*world.registry, runner.device, nullptr, &why, 0);
  ASSERT_TRUE(world.pipelines) << why;
  if (!full_table && !tiled) setup(runner, false, true);
}

// A fold's second store is told by how far it lies from the first (beside.slang), and a frame may lay either first.
TEST(RegionsGpu, AStoreIsFoundOnEitherSideOfTheOther) {
  PLD_GPU_OPEN(d, tk::options());
  if (!tk::runsKernels(*d)) GTEST_SKIP() << tk::kRunsNoKernels;
  constexpr U count = 1000;
  constexpr A runs = (count * 16 + 255) / 256 * 256, rest = (count * 96 + 255) / 256 * 256, whole = runs + rest;
  struct Push {
    A runs, out;
    U rest, count;
  };
  const auto pipe = [&](const char* entry) { return d->computePipeline(gpu::ComputePipelineDesc{check::input_check(), entry, entry}); };
  const auto write = pipe("csBesideWrite"), read = pipe("csBesideRead");
  ASSERT_TRUE(write && read);
  for (const bool behind : {true, false}) {
    SCOPED_TRACE(behind ? "behind it" : "before it");
    using enum gpu::Access;
    gpu::PassGraph g;
    g.slots = {{.memory = gpu::Memory::Scratch, .key = 1, .bytes = whole, .texture = {}}, {.memory = gpu::Memory::Scratch, .key = 2, .bytes = rest, .texture = {}},
               {.memory = gpu::Memory::Readback, .key = 3, .bytes = whole + rest, .texture = {}}};
    g.uses = {{0, Write, gpu::kStageCompute}, {0, Read, gpu::kStageCompute}, {1, Write, gpu::kStageCompute},
              {0, Read, gpu::kStageCopy}, {2, Write, gpu::kStageCopy}, {1, Read, gpu::kStageCopy}, {2, Write, gpu::kStageCopy}};
    g.passes = {{gpu::PassKind::Compute, 0, 1}, {gpu::PassKind::Compute, 1, 2}, {gpu::PassKind::Copy, 3, 2}, {gpu::PassKind::Copy, 5, 2}};
    g.lists = {{0, 4}};
    g.segments = {{0, 1}};
    auto frame = tk::admit(*d, g);
    ASSERT_TRUE(frame);
    auto rec = d->record(frame, g);
    ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
    for (const U pass : {0u, 1u}) {
      auto* e = rec->list(0)->compute(pass);
      ASSERT_TRUE(e) << rec->refusal();
      const A at = e->address(0);
      const Push p{behind ? at : at + rest, pass ? e->address(1) : 0, behind ? U(runs / 256) : U(0) - U(rest / 256), count};
      e->dispatch(pass ? read.get() : write.get(), &p, sizeof p, (count + 63) / 64);
      e->end();
    }
    ASSERT_TRUE(rec->list(0)->copy(2, 0, 0, whole) && rec->list(0)->copy(3, 0, whole, rest) && rec->list(0)->end()) << rec->refusal();
    std::vector<std::array<float, 4>> got;
    rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
      const auto data = raw->readback(2);
      got.resize(data.size() / 16);
      std::memcpy(got.data(), data.data(), got.size() * 16);
    });
    const gpu::SegmentRef seg{rec, 0};
    const auto serial = d->submit({&seg, 1});
    ASSERT_NE(serial, 0u) << rec->refusal();
    d->wait(serial);
    frame->release();
    ASSERT_GE(got.size(), (whole + rest) / 16);
    U there = 0, read_so = 0;
    for (U i = 0; i < count; ++i)
      for (U j = 0; j < 3; ++j)
        for (U half = 0; half < 2; ++half) {
          const std::array<float, 4> want{float(i), float(j), float(half + 1), 0};
          there += got[(behind ? runs : 0) / 16 + 6 * i + 2 * j + half] == want;
          read_so += got[whole / 16 + 6 * i + 2 * j + half] == want;
        }
    EXPECT_EQ(there, 6 * count);
    EXPECT_EQ(read_so, 6 * count);
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(RegionsGpu, LocalInkOverStaticAndMovingViews) {
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::options().validation && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  Runner runner{*d};
  ASSERT_NO_FATAL_FAILURE(setup(runner));
  // Only step 3 changes: an edge inside the moving region and a disjoint,
  // doubly ragged corner. Opening and closing records are identical.
  for (bool moving : {false, true}) {
    const auto scene = scene_for(8, moving, true, 42, true);
    Output oracle;
    ASSERT_NO_FATAL_FAILURE(runner.run(*scene, 8, "AgX", false, false, true, oracle));
    ASSERT_EQ(oracle.ids[10 * width + 3], 42u);
    ASSERT_EQ(oracle.ids[10 * width + 4], 43u);
    ASSERT_EQ(oracle.ids.back(), 0u);
    ASSERT_GE(oracle.picture.back()[2], .124f);  // One opaque blue step; the view may lift black.
    for (U rows : {0u, 1u, 7u}) {
      SCOPED_TRACE(::testing::Message() << "moving=" << moving << " rows=" << rows);
      Output result;
      ASSERT_NO_FATAL_FAILURE(runner.run(*scene, 8, "AgX", true, false, true, result, rows,
                                         OverlaySource::Tier0, true));
      EXPECT_EQ(oracle.ids, result.ids);
      EXPECT_EQ(std::memcmp(oracle.picture.data(), result.picture.data(), width * height * 16), 0);
    }
    Output wrong;
    // Deliberately lie about the shader's support: a flash at just the edge.
    const auto incomplete = scene_for(8, moving, true, 42, true, true);
    runner.every_member = false;
    ASSERT_NO_FATAL_FAILURE(runner.run(*incomplete, 8, "AgX", true, false, true, wrong, 0,
                                       OverlaySource::Tier0, true));
    runner.every_member = true;
    EXPECT_NE(oracle.picture.back(), wrong.picture.back());
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// What a package under a moving camera asks for: every tile folds, and a still or absent overlay keeps the smaller
// record. It must give the general fold's picture; an overlay that changes must keep the general fold.
TEST(RegionsGpu, AStillOverlayFoldsWholeFramesWithTheSmallerRecord) {
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::options().validation && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  Runner runner{*d};
  ASSERT_NO_FATAL_FAILURE(setup(runner));
  runner.bounded = false;
  // A moving camera alone, or with a moving mesh, folds every tile; with neither, only the last pass has work.
  for (auto [overlays, camera_moves, mesh_moves] : {std::tuple{0u, true, true}, {1u, true, true}, {8u, true, true}, {0u, true, false},
                                                    {1u, true, false}, {1u, false, true}, {1u, false, false}}) {
    SCOPED_TRACE(::testing::Message() << overlays << " overlays, camera " << camera_moves << ", mesh " << mesh_moves);
    const auto source = scene_for(8, mesh_moves, overlays == 8, 42);
    scene::DescriptionBuilder builder;
    scene::View camera = *source->view;
    if (camera_moves) camera.steps.front().view_from_world[12] = 3;
    for (U k = 1; camera_moves && k < 8; ++k) {
      camera.steps.push_back(camera.steps.front());
      camera.steps.back().view_from_world[12] = 3 + 2 * float(k);
    }
    builder.view(camera);
    builder.draw3(source->scene3->draw(0));
    for (U k = 0; k < overlays; ++k) {
      std::vector<scene::Draw2> draws;
      for (const auto* draw : source->overlay[k]->draws) draws.push_back(*draw);
      builder.overlay_step(std::move(draws));
    }
    const auto scene = builder.finish();
    Output general, whole;
    ASSERT_NO_FATAL_FAILURE(runner.run(*scene, 8, "AgX", false, false, true, general));
    EXPECT_FALSE(runner.single_run);
    ASSERT_NO_FATAL_FAILURE(runner.run(*scene, 8, "AgX", true, false, true, whole));
    EXPECT_EQ(runner.single_run, overlays < 2);
    EXPECT_EQ(general.ids, whole.ids);
    EXPECT_EQ(std::memcmp(general.picture.data(), whole.picture.data(), width * height * 16), 0);
    EXPECT_NE(general.picture[10 * width + 3], general.picture[10 * width + 40]) << "nothing moved through the shutter";
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// More steps than one pass takes: the runs that a pass writes out are the next one's to go on with.
TEST(RegionsGpu, EveryMemberFoldsAnyNumberOfSteps) {
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::options().validation && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  Runner runner{*d};
  ASSERT_NO_FATAL_FAILURE(setup(runner));
  for (U steps : {3u, 9u, 16u, 20u}) for (bool split : {false, true}) {
    SCOPED_TRACE(::testing::Message() << steps << " steps, overlay changes " << split);
    const auto scene = scene_for(steps, true, split, 42);
    Output general, sparse, banded;
    ASSERT_NO_FATAL_FAILURE(runner.run(*scene, steps, "AgX", false, false, true, general));
    ASSERT_NO_FATAL_FAILURE(runner.run(*scene, steps, "AgX", true, false, true, sparse));
    ASSERT_NO_FATAL_FAILURE(runner.run(*scene, steps, "AgX", true, false, false, banded, 7));
    EXPECT_EQ(std::memcmp(general.picture.data(), sparse.picture.data(), width * height * 16), 0);
    EXPECT_EQ(std::memcmp(general.picture.data(), banded.picture.data(), width * height * 16), 0);
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(RegionsGpu, EveryMemberTakesAStepWithoutAView) {
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::options().validation && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  Runner runner{*d};
  ASSERT_NO_FATAL_FAILURE(setup(runner));
  const auto scene = scene_for(9, true, true, 42);
  Output all;
  ASSERT_NO_FATAL_FAILURE(runner.run(*scene, 9, "AgX", false, false, true, all));
  for (std::vector<U> absent : {std::vector<U>{0}, {1, 5}, {8}}) {
    SCOPED_TRACE(::testing::Message() << "from step " << absent.front());
    runner.absent = absent;
    Output some;
    ASSERT_NO_FATAL_FAILURE(runner.run(*scene, 9, "AgX", false, false, absent.front(), some));
    EXPECT_NE(std::memcmp(all.picture.data(), some.picture.data(), width * height * 16), 0);
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// Each member says which views it needs whole. The views are wrong everywhere else, and no pixel may show it.
TEST(RegionsGpu, EveryMemberReadsOnlyWhatItSays) {
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::options().validation && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  Runner runner{*d};
  ASSERT_NO_FATAL_FAILURE(setup(runner));
  for (U steps : {8u, 9u, 20u}) {
    const auto scene = scene_for(steps, true, false, 42);
    Output whole;
    runner.drawn = Drawn::Whole;
    ASSERT_NO_FATAL_FAILURE(runner.run(*scene, steps, "AgX", true, false, true, whole));
    for (auto [id, wanted] : {std::pair{"motion.composite", 2u}, {"motion.composite.views8", 1u}, {"motion.composite.views4", 1u}}) {
      SCOPED_TRACE(::testing::Message() << id << ", " << steps << " steps");
      Output part, none;
      runner.drawn = Drawn::AsRead;
      ASSERT_NO_FATAL_FAILURE(runner.fold(id, *scene, steps, "AgX", true, false, true, part, 0, OverlaySource::Unknown, false));
      EXPECT_EQ(runner.granted, steps - wanted);
      EXPECT_EQ(whole.ids, part.ids);
      EXPECT_EQ(std::memcmp(whole.picture.data(), part.picture.data(), width * height * 16), 0);
      runner.drawn = Drawn::Nowhere;
      ASSERT_NO_FATAL_FAILURE(runner.fold(id, *scene, steps, "AgX", true, false, true, none, 0, OverlaySource::Unknown, false));
      EXPECT_NE(std::memcmp(whole.picture.data(), none.picture.data(), width * height * 16), 0) << "the views' wrong part shows nowhere";
    }
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// What test:reinhard-w4 shows of light that has only the first channel, in red: it curves the channels of sRGB, up to 1.
float reinhard_red(float light) {
  const float x = ir::from_light(std::array{light, 0.f, 0.f})[0];
  return std::min(x * (1 + x / 16) / (1 + x), 1.f);
}

// Red light of 2, sent at half of a pixel that something dark covers whole, before nothing that shows: half of the look of 4.
// The view says so beside S. A pixel with records has it in them.
TEST(RegionsGpu, LightIsSeenAtTheCoverItWasSentAt) {
  PLD_GPU_OPEN(d, tk::options());
  Runner runner{*d};
  ASSERT_NO_FATAL_FAILURE(setup(runner));
  for (const U steps : {1u, 8u}) {
    SCOPED_TRACE(steps);
    const auto scene = scene_for(steps, false, false, 42);
    Output plain, kept;
    ASSERT_NO_FATAL_FAILURE(runner.run(*scene, steps, "test:reinhard-w4", false, false, false, plain));
    runner.sent = true;
    ASSERT_NO_FATAL_FAILURE(runner.run(*scene, steps, "test:reinhard-w4", false, false, false, kept));
    runner.sent = false;
    const auto red = [](const Output& o, U x, U y) { return o.picture[y * width + x][0]; };
    const float two = reinhard_red(2), encoded = .75f * (1.055f * std::pow(two, 1 / 2.4f) - .055f);
    EXPECT_NEAR(red(plain, 5, 12), two, 1e-6f);
    EXPECT_NEAR(red(kept, 5, 12), reinhard_red(4) / 2, 1e-3f);  // by a C in halves
    EXPECT_EQ(plain.picture[9 * width + 5], kept.picture[9 * width + 5]);
    EXPECT_NEAR(red(plain, 5, 9), std::pow((encoded + .055f) / 1.055f, 2.4f), 1e-5f);  // at four places, three of them alike, under a quarter of black
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// A granted view may leave `edge` unwritten outside what the fold reads. If the fold ever read there, the
// word must cost a wrong pixel at worst, never an address: an index past the store reads as no edge.
TEST(RegionsGpu, AStaleEdgeIndexNeverBecomesAnAddress) {
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::options().validation && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  Runner runner{*d};
  ASSERT_NO_FATAL_FAILURE(setup(runner));
  const auto scene = scene_for(8, true, true, 42);
  Output clean, stale;
  ASSERT_NO_FATAL_FAILURE(runner.run(*scene, 8, "AgX", false, false, true, clean));
  runner.stale = true;
  ASSERT_NO_FATAL_FAILURE(runner.run(*scene, 8, "AgX", false, false, true, stale));
  EXPECT_EQ(clean.ids, stale.ids);
  EXPECT_EQ(std::memcmp(clean.picture.data(), stale.picture.data(), width * height * 16), 0);
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(RegionsGpu, OrderedLocalCompositeMatchesEveryDisplayWordAndId) {
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::options().validation && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  Runner runner{*d};
  ASSERT_NO_FATAL_FAILURE(setup(runner));
  auto sliced = [&](const scene::FrameDescription& scene, U steps, const char* view, const Output& oracle,
                    U rows, bool local, bool ids) {
    SCOPED_TRACE(::testing::Message() << "rows " << rows << ", local " << local << ", ids " << ids);
    Output result;
    ASSERT_NO_FATAL_FAILURE(runner.run(scene, steps, view, local, false, ids, result, rows));
    if (ids) EXPECT_EQ(oracle.ids, result.ids);
    EXPECT_EQ(std::memcmp(oracle.picture.data(), result.picture.data(), width * height * 16), 0);
  };
  // Two steps have no sparse interior passes. The fixed-overlay path must
  // still preserve the final contribution and the opening pose's IDs.
  auto two = scene_for(2, true, false, 19);
  Output general, single;
  ASSERT_NO_FATAL_FAILURE(runner.run(*two, 2, "AgX", false, false, true, general));
  ASSERT_NO_FATAL_FAILURE(runner.run(*two, 2, "AgX", true, false, true, single));
  ASSERT_EQ(general.ids, single.ids);
  ASSERT_EQ(std::memcmp(general.picture.data(), single.picture.data(), width * height * 16), 0);
  ASSERT_NO_FATAL_FAILURE(sliced(*two, 2, "AgX", general, 7, true, true));
  // The background is an actual input even with both optional lists absent.
  scene::DescriptionBuilder empty;
  scene::View background;
  background.frame_size = {width, height};
  background.background = {128, -128, 0};
  background.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
  empty.view(background);
  auto blank = empty.finish();
  Output bg;
  ASSERT_NO_FATAL_FAILURE(runner.run(*blank, 8, "unregistered", true, false, true, bg));
  EXPECT_EQ(bg.picture[0], (std::array<float, 4>{65504, -65504, 0, 1}));
  EXPECT_EQ(bg.ids[0], 0u);
  ASSERT_NO_FATAL_FAILURE(sliced(*blank, 8, "unregistered", bg, 7, true, true));
  // Overlay-only AgX, both one contribution and a change of overlay
  // mid-shutter. Compare with the former full-table upload on this device.
  Runner with_table{*d};
  ASSERT_NO_FATAL_FAILURE(setup(with_table, true));
  for (U steps : {1u, 8u}) {
    scene::DescriptionBuilder builder;
    builder.view(background);
    for (U k = 0; k < steps; ++k) {
      scene::Draw2 draw;
      draw.entity = 43;
      draw.color = {0, 0, 1, 1};
      draw.transform = {1, 0, 0, 1, 0, 0};
      draw.opacity = k >= 4 ? 1.f : .25f;
      builder.overlay_step({draw});
    }
    const auto ink = builder.finish();
    Output before, after;
    ASSERT_NO_FATAL_FAILURE(with_table.run(*ink, steps, "AgX", false, false, true, before));
    ASSERT_NO_FATAL_FAILURE(runner.run(*ink, steps, "AgX", false, false, true, after));
    EXPECT_GT(before.uploaded, after.uploaded);
    EXPECT_EQ(after.uploaded, 20u);
    EXPECT_EQ(after.ids[4], 43u);
    EXPECT_EQ(after.ids[3], 0u);
    EXPECT_EQ(before.ids, after.ids);
    EXPECT_EQ(std::memcmp(before.picture.data(), after.picture.data(), width * height * 16), 0);
  }
  for (auto view : {"test:reinhard-w4", "AgX", "ACES 2.1", "Khronos PBR Neutral", "film 2"}) {
    for (auto [n, moving, split] : {std::tuple{1u, false, false}, {8u, false, false}, {8u, true, false}, {8u, true, true}}) {
      SCOPED_TRACE(std::string(view) + (moving ? " moving" : " held") + (split ? " split" : ""));
      auto scene = scene_for(n, moving, split, 42);
      Output full, sparse, colour;
      ASSERT_NO_FATAL_FAILURE(runner.run(*scene, n, view, false, false, true, full));
      ASSERT_NO_FATAL_FAILURE(runner.run(*scene, n, view, true, false, true, sparse));
      ASSERT_NO_FATAL_FAILURE(runner.run(*scene, n, view, true, false, false, colour));
      for (U rows : {1u, 7u}) {
        ASSERT_NO_FATAL_FAILURE(sliced(*scene, n, view, full, rows, false, true));
        ASSERT_NO_FATAL_FAILURE(sliced(*scene, n, view, full, rows, true, true));
      }
      ASSERT_NO_FATAL_FAILURE(sliced(*scene, n, view, full, 7, true, false));
      ASSERT_EQ(full.ids, sparse.ids);
      ASSERT_EQ(full.ids[10 * width + 3], 42u);
      ASSERT_EQ(full.ids[10 * width + 4], 43u);
      ASSERT_EQ(full.ids[10 * width + 20], 0u);
      ASSERT_EQ(std::memcmp(full.picture.data(), sparse.picture.data(), width * height * 16), 0);
      ASSERT_EQ(std::memcmp(full.picture.data(), colour.picture.data(), width * height * 16), 0);
      if (!split) EXPECT_NEAR(full.picture[width][0], 1.f / 6, 1e-6f);
      if (std::string_view(view) == "test:reinhard-w4") {
        // One lit step at x=3, or every step for a held pose. Close each run once.
        const float red = reinhard_red(moving ? (split ? .5f : .25f) : 2.f);
        EXPECT_NEAR(full.picture[10 * width + 3][0], split ? red / 2 : red, 1e-6);
        EXPECT_NEAR(full.picture[10 * width + 3][2], split ? .5f : 0.f, 1e-6);
        EXPECT_FLOAT_EQ(full.picture[width + 1][1], 0.f);
        if (moving && !split) {
          EXPECT_GT(full.picture[10 * width + width - 1][0], 0.f);
          EXPECT_GT(full.picture[17 * width + width - 1][0], 0.f);
        }
      }
      if (moving && !split) {
        Output wrong;
        ASSERT_NO_FATAL_FAILURE(runner.run(*scene, n, view, true, true, true, wrong));
        EXPECT_NE(std::memcmp(full.picture.data(), wrong.picture.data(), width * height * 16), 0);
      }
    }
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::regions
