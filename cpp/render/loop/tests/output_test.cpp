// The output kinds (C12 N4, the frame loop plan, S16) on the trace device and the CPU: their registration under every
// set of roots; each pass's declared Cost against what it dispatches (the drift tests); the real surface binding and its
// HandOff; the engine's surface for a surface root; and the proof of engine.out.rgba8's threshold table against the
// independent reference, at every binary32 of [0, 1]. Their bytes are output_gpu_test.cpp's, on a GPU.
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <regex>
#include <sstream>
#include <thread>

#include "exec_kinds.h"
#include "frame_context.h"
#include "output_planes.h"
#include "output_reference.h"
#include "no_load_guard.h"
#include "output_world.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/ir/hash.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_loop_fused_shaders.h"
#include "palladion/shaders/pld_loop_shaders.h"

namespace palladion::render::loop {

// An engine without threads: its events, effects and tasks one at a time, in a fixed order.
struct EngineTestPeer {
  struct Sync {
    Engine::ProductProbe probe{[](Key) {}, [](auto&&...) {}, [](const Event&) {}, {}};
    std::unique_ptr<Engine> engine;
    std::deque<Effect> pool, stream;
    std::function<void()> stepped;  // between a step of the core and its effects, where another thread can run
    Sync(gpu::Device& dev, EngineOptions o) : engine(new Engine(dev, std::move(o), &probe)) {}
    const Core& core() const { return engine->core_; }
    void reclaim() { engine->reclaim(); }  // lets go of the attempts the core is done with
    bool next() {
      Event ev;
      if (engine->takePosted(ev)) {
        engine->readCharge(ev);
        engine->learnTiming(ev);
        std::vector<Effect> out;
        engine->core_.step(ev, out);
        if (stepped) stepped();
        for (Effect& x : out)
          if (x.lane == Lane::Scheduler) engine->execSched(x);
          else (x.lane == Lane::Pool ? pool : stream).push_back(std::move(x));
        engine->reclaim();
        return true;
      }
      std::deque<Effect>& q = stream.empty() ? pool : stream;
      if (q.empty()) return false;
      const Effect x = std::move(q.front());
      q.pop_front();
      if (x.lane == Lane::Stream) engine->execStream(*engine->streams_.at(x.stream), x);
      else engine->execPool(x);
      return true;
    }
  };
};

namespace {

using namespace std::chrono_literals;
using graph::OutputKind;
using U = std::uint32_t;
constexpr OutputKind kKinds[] = {OutputKind::Rgba8, OutputKind::Nv12, OutputKind::Surface, OutputKind::Surface10};
constexpr gpu::DeviceClass kClasses[] = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};

// ---- The world ----------------------------------------------------------------------------------------------------

// A picture fixture in the composite's place: one pass writing the picture, recording through a module with no code.
void fixture(graph::Registry& r) {
  using namespace graph::test;
  graph::Implementation i = impl("engine.composite", "check.picture", "", {regions::kPicture, "", {}},
                                 [](std::span<const graph::NodeShape>, const graph::PlanContext&) {
                                   graph::Fragment f;
                                   f.passes = {pass("picture", gpu::PassKind::Compute,
                                                    {use(graph::SlotRef::output(), gpu::Access::Write, gpu::kStageCompute)})};
                                   return f;
                                 });
  add(r, std::move(i));
  line(r, "engine.composite", {"check.picture"});
}

struct World {
  graph::Registry r;
  gpu::DeviceClass cls;
  std::unique_ptr<gpu::trace::TraceDevice> td;
  std::shared_ptr<const graph::RegistrySnapshot> snapshot;
  std::shared_ptr<const graph::Pipelines> pipelines;
  explicit World(gpu::DeviceClass c, const std::function<void(graph::Registry&)>& registered = [](graph::Registry& r) {
    test::world(r, fixture);
  }) : cls(c) {
    registered(r);
    td = gpu::trace::TraceDevice::create(c);
    snapshot = r.freeze();
    std::string e;
    pipelines = graph::Pipelines::warm(*snapshot, td->device(), nullptr, &e);
    EXPECT_TRUE(pipelines) << e;
  }
  // "preview" at the extent, with `dispatch_ns` when given (0: the class's default).
  std::optional<graph::ResolvedPreset> preset(U width, U height, std::uint64_t dispatch_ns = 0, U steps = 1, bool timed = false) const {
    std::vector<std::pair<std::string, std::uint64_t>> tuning;
    if (dispatch_ns) tuning.push_back({"dispatch_ns", dispatch_ns});
    if (timed) tuning.push_back({"timed", 1});
    std::string e;
    auto p = graph::test::preset_for(r, cls, tuning, steps, width, height, &e);
    EXPECT_TRUE(p) << e;
    return p;
  }
};

struct Planned {
  std::shared_ptr<const graph::Graph> graph;
  graph::Canonical canonical;
  std::shared_ptr<const graph::Plan> plan;
  std::string error;
};
Planned plan_of(const World& w, const graph::ResolvedPreset& p, const std::set<OutputKind>& kinds, U width, U height,
                bool cache = false) {
  Planned out;
  graph::BuildResult b = test::picture_graph(*w.snapshot, kinds, width, height, cache);
  if (!b.graph) {
    out.error = b.errors.empty() ? "no graph" : b.errors[0].rule + ": " + b.errors[0].message;
    return out;
  }
  out.graph = std::make_shared<const graph::Graph>(std::move(*b.graph));
  out.canonical = graph::canonical(*out.graph);
  graph::Lowered l = graph::lower(out.canonical.shape, p, *w.snapshot);
  out.plan = l.plan;
  out.error = l.error;
  return out;
}

// A two-plane surface of the even extent, as an encoder's NV12 surface (R8 luma, RG8 CbCr at half size), or its P010 one.
std::shared_ptr<gpu::Surface> nv12_surface(gpu::trace::TraceDevice& td, U width, U height, U bits = 8, U luma_width = 0) {
  const Extent e = even_extent(width, height);
  gpu::PlaneDesc luma, chroma;
  luma.texture = {bits > 8 ? gpu::Format::R16Unorm : gpu::Format::R8Unorm, luma_width ? luma_width : e.width, e.height, 1, 1, 1, gpu::kTexStorage};
  chroma.texture = {bits > 8 ? gpu::Format::RG16Unorm : gpu::Format::RG8Unorm, (luma_width ? luma_width : e.width) / 2, e.height / 2, 1, 1, 1, gpu::kTexStorage};
  auto a = td.surface({luma, chroma}, "nv12 surface");
  EXPECT_TRUE(a.surface) << a.what;
  return a.surface;
}

// The surface engine.out.surface writes on a class: the two planes, or on vulkan_core NVENC's one padded buffer.
std::shared_ptr<gpu::Surface> encoder_surface(gpu::trace::TraceDevice& td, U width, U height, U bits = 8) {
  if (td.device().deviceClass() == gpu::DeviceClass::AppleTile) return nv12_surface(td, width, height, bits);
  gpu::PlaneDesc p;
  p.kind = gpu::SlotKind::Bytes;
  p.bytes = linear_surface_bytes(width, height, bits);
  auto a = td.surface({p}, "linear nv12 surface");
  EXPECT_TRUE(a.surface) << a.what;
  return a.surface;
}

// ---- The modules and the forms ------------------------------------------------------------------------------------

// The kinds' bytes equal the reference's on every device only with contraction pinned off: a later edit that drops
// NO_CONTRACT from shaders/loop fails here by name.
TEST(OutputKinds, ModuleIsPinned) {
  const auto m = shaders::outputs();
  ASSERT_TRUE(m);
  EXPECT_TRUE(m->noContract) << "shaders/loop/outputs.slang must be built with NO_CONTRACT";
  for (const char* entry : {"csRgba8", "csRgba32", "csNv12", "csPack32", "csPack10", "csPackWide", "csPlanes", "csPlanes10", "csPlanesWide"}) {
    EXPECT_TRUE(std::ranges::any_of(m->entries, [&](const gpu::ShaderEntry& e) { return e.name == entry; })) << entry;
    EXPECT_NE(gpu::pushBytesOf(*m, entry), gpu::kPushBytesUnknown) << entry;
  }
}

// A place's hash is the sum of its cells': a cell that changes changes its place's and no other, and the last places are
// short.
TEST(OutputKinds, PlacesAreTheSumsOfTheirCells) {
  constexpr U width = 1366, height = 41;  // 11 places across, the last of 86 px; 42 even rows: bands of 16, 16 and 10
  for (const RowCells& of : {kWideCells, kSquareCells}) {
    SCOPED_TRACE(of.point);
    const std::size_t across = (1366 + of.width - 1) / of.width, down = (42 + of.height - 1) / of.height;
    struct Cell { std::uint64_t hash, samples; };
    std::vector<Cell> cells(across * down);
    ASSERT_EQ(row_cells_bytes(of, width, height), sizeof(Cell) * cells.size());
    for (std::size_t i = 0; i < cells.size(); ++i) cells[i].hash = 0x9E3779B97F4A7C15ull * (i + 1);
    const auto fold = [&] { return fold_row_cells(of, std::as_bytes(std::span(cells)), width, height).rows; };
    const RowHashes before = fold();
    ASSERT_EQ(before.size(), 33u);
    for (std::size_t cell = 0; cell < cells.size(); ++cell) {
      cells[cell].hash += 1ull << 40;
      const RowHashes after = fold();
      const std::size_t place = cell / across * of.height / 16 * 11 + cell % across * of.width / 128;
      for (std::size_t p = 0; p < 33; ++p) ASSERT_EQ(after[p] != before[p], p == place) << cell << " place " << p;
      cells[cell].hash -= 1ull << 40;
    }
    EXPECT_THROW(fold_row_cells(of, std::as_bytes(std::span(cells)).first(sizeof(Cell) * cells.size() - 8), width, height), std::invalid_argument);
  }
}

// Two passes with groups of other shapes give a picture the same hashes: a place's is the sum of its blocks' parts.
TEST(OutputKinds, APlacesHashIsTheSameInEveryShapeOfCells) {
  constexpr U width = 1366, height = 41;
  for (const U bits : {8u, 10u}) {
    std::vector<std::uint8_t> plane(linear_surface_bytes(width, height, bits));
    for (std::size_t i = 0; i < plane.size(); ++i) plane[i] = std::uint8_t(i * 2654435761u >> 24);
    const auto hashes = [&](const RowCells& of) {
      const auto cells = test::cells_of(plane, width, height, bits, of);
      const auto folded = fold_row_cells(of, std::as_bytes(std::span(cells)), width, height);
      EXPECT_EQ(folded.small, test::small_of(plane, width, height, bits));
      return folded.rows;
    };
    EXPECT_EQ(hashes(kWideCells), hashes(kSquareCells)) << bits;
  }
}

// The record callbacks size their groups from abi's constants: each kernel's own (the module's reflection) must be them,
// or a kernel of another group size would launch other lanes than the drift test counts.
TEST(OutputKinds, GroupSizesAreTheKernels) {
  const auto outputs = shaders::outputs(), bytes = shaders::fused_bytes(), planes = shaders::fused_planes();
  ASSERT_TRUE(outputs && bytes && planes);
  const struct { const gpu::ShaderModule* module; const char* name; const U* group; } kernels[] = {
      {outputs.get(), "csRgba8", abi::kRgba8Group},           {outputs.get(), "csRgba32", abi::kWideGroup},
      {outputs.get(), "csNv12", abi::kNv12Group},             {outputs.get(), "csPack32", abi::kWideGroup},
      {outputs.get(), "csPack10", abi::kWideGroup10},         {bytes.get(), "csFusedBlocks10", abi::kFusedWideGroup10},
      {outputs.get(), "csPackWide", abi::kWideGroup10},       {bytes.get(), "csFusedBlocksWide", abi::kFusedWideGroup10},
      {outputs.get(), "csPlanes", abi::kPlanesGroup},         {bytes.get(), "csFusedRgba8", abi::kFusedRgba8Group},
      {bytes.get(), "csFusedRgba32", abi::kFusedWideGroup},   {bytes.get(), "csFusedBlocks", abi::kFusedBlocksGroup},
      {bytes.get(), "csFusedBlocks32", abi::kFusedWideGroup}, {bytes.get(), "csFusedWords", abi::kFusedWordsGroup},
      {planes.get(), "csFusedPlanes", abi::kFusedPlanesGroup}, {planes.get(), "csFusedPlanes10", abi::kFusedPlanesGroup},
      {outputs.get(), "csPlanes10", abi::kPlanesGroup}};
  for (const auto& [module, name, group] : kernels) {
    const auto e = std::ranges::find_if(module->entries, [&](const gpu::ShaderEntry& x) { return x.name == name; });
    ASSERT_NE(e, module->entries.end()) << name;
    EXPECT_EQ(e->threads[0], group[0]) << name;
    EXPECT_EQ(e->threads[1], group[1]) << name;
    EXPECT_EQ(e->threads[2], 1u) << name;
  }
}

// The fixture world's picture form is the composite's.
TEST(OutputKinds, PictureFormIsTheComposites) {
  graph::Registry r;
  graph::register_today_kinds(r);
  graph::register_engine_forms(r);
  regions::register_composite(r);
  const graph::Form* f = r.form(regions::kPicture);
  ASSERT_TRUE(f);
  EXPECT_EQ(*f, test::picture_form());
  // And the output kinds register beside the real composite.
  EXPECT_NO_THROW(register_output_kinds(r));
}

TEST(OutputKinds, Layouts) {
  EXPECT_EQ(rgba8_bytes(1366, 768), 1366ull * 768 * 4);
  EXPECT_EQ(nv12_bytes(1366, 768), 1366ull * 768 * 3 / 2);
  EXPECT_EQ(nv12_bytes(1, 1), 8u);                          // 2x2: 6 bytes, in two words
  EXPECT_EQ(nv12_bytes(65, 33), (66ull * 34 * 3 / 2 + 3) / 4 * 4);  // 3366 bytes, in 842 words
  const Extent e = even_extent(65, 33);
  EXPECT_EQ(e.width, 66u);
  EXPECT_EQ(e.height, 34u);
}

// ---- Every set of roots plans, on both classes ----------------------------------------------------------------------

TEST(OutputKinds, EverySetOfRootsPlans) {
  for (gpu::DeviceClass cls : kClasses) {
    World w(cls);
    auto p = w.preset(64, 48);
    ASSERT_TRUE(p);
    for (U set = 0; set < 1u << std::size(kKinds); ++set)
      for (bool cache : {false, true}) {
        std::set<OutputKind> kinds;
        for (U k = 0; k < std::size(kKinds); ++k)
          if (set & (1u << k)) kinds.insert(kKinds[k]);
        const Planned pl = plan_of(w, *p, kinds, 64, 48, cache);
        ASSERT_TRUE(pl.plan) << gpu::className(cls) << " set " << set << " cache " << cache << ": " << pl.error;
        // Each kind's node is its own implementation, and every one of its passes is on the provisional list.
        std::set<std::string> listed;
        for (const graph::ProvisionalCost& c : pl.plan->provisional_costs()) {
          EXPECT_FALSE(c.no_cost) << c.implementation;
          listed.insert(c.implementation);
        }
        for (OutputKind k : kinds)
          if (cls == gpu::DeviceClass::AppleTile) EXPECT_TRUE(listed.count(output_implementation(k))) << output_implementation(k);
        if (cache && cls == gpu::DeviceClass::AppleTile) EXPECT_TRUE(listed.count(output_implementation(OutputKind::Rgba8)));
      }
  }
}

// The graph's check of every registered Cost (M2's point 5) holds for the kinds on both classes.
TEST(OutputKinds, DeclaredCostsLower) {
  for (gpu::DeviceClass cls : kClasses) {
    World w(cls);
    std::vector<std::string> refused = graph::check_declared_costs(*w.snapshot, cls);
    std::erase_if(refused, [](const std::string& s) { return s.find("loop.out.") == std::string::npos; });
    EXPECT_TRUE(refused.empty()) << refused.front();
  }
}

// ---- The drift tests: each Cost against what its pass dispatches ----------------------------------------------------

// What one record call dispatched, captured by a list of the test's own around the production record callback.
struct Dispatch {
  gpu::Pipeline* pipeline = nullptr;
  std::vector<std::byte> push;
  U x = 0, y = 0, z = 0;
};
class CaptureEncoder final : public gpu::PassEncoder {
 public:
  std::vector<Dispatch> dispatches;
  std::uint64_t address(std::uint32_t use) const override { return 0x10000 + use; }
  std::uint64_t handle(std::uint32_t use) const override { return 0x20000 + use; }
  gpu::Location location(std::uint32_t) const override { return {}; }
  std::span<std::byte> stream(std::uint32_t) const override { return {}; }
  void dispatch(gpu::Pipeline* pipeline, const void* push, std::uint32_t bytes, U x, U y, U z) override {
    Dispatch d;
    d.pipeline = pipeline;
    d.push.resize(bytes);
    std::memcpy(d.push.data(), push, bytes);
    d.x = x, d.y = y, d.z = z;
    dispatches.push_back(std::move(d));
  }
  void dispatchIndirect(gpu::Pipeline*, const void*, std::uint32_t, std::uint32_t, std::uint64_t) override { ++indirect; }
  void draw(gpu::Pipeline*, const void*, std::uint32_t, U, U) override { ++indirect; }
  void drawIndirect(gpu::Pipeline*, const void*, std::uint32_t, std::uint32_t, std::uint64_t) override { ++indirect; }
  void drawIndexed(gpu::Pipeline*, const void*, std::uint32_t, const gpu::IndexSource&, U, U) override { ++indirect; }
  void cull(gpu::CullFaces) override {}
  void tile(gpu::Pipeline*, const void*, std::uint32_t) override { ++indirect; }
  void bump(const gpu::BumpPool&) override {}
  void buildBottom(std::span<const gpu::BottomBuild>) override {}
  void buildTop(const gpu::TopBuild&) override {}
  void references(std::span<const gpu::StructurePlace>, std::uint32_t, std::uint64_t) override {}
  void compactedSizes(std::span<const gpu::StructurePlace>, std::uint32_t, std::uint64_t) override {}
  void compact(const gpu::StructurePlace&, const gpu::StructurePlace&) override {}
  void* native() override { return nullptr; }
  void end() override { ++ends; }
  U indirect = 0, ends = 0;
};
class CaptureList final : public gpu::List {
 public:
  CaptureEncoder encoder;
  gpu::PassEncoder* compute(std::uint32_t) override { return &encoder; }
  gpu::PassEncoder* render(std::uint32_t, std::span<const gpu::Attachment>, gpu::RenderArea) override { return nullptr; }
  gpu::PassEncoder* native(std::uint32_t, gpu::NativeSafety) override { return nullptr; }
  bool copy(std::uint32_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint32_t, std::uint32_t) override { return false; }
  bool fill(std::uint32_t, std::uint64_t, std::uint64_t, std::uint32_t) override { return false; }
  gpu::PassEncoder* build(std::uint32_t) override { return nullptr; }
  bool handOff(std::uint32_t) override { return false; }
  bool timestamp(std::uint32_t) override { return false; }
  bool end() override { return true; }
};

template <class T>
T push_of(const Dispatch& d) {
  T t{};
  EXPECT_EQ(d.push.size(), sizeof t);
  std::memcpy(&t, d.push.data(), std::min(d.push.size(), sizeof t));
  return t;
}

struct Case {
  OutputKind kind;
  U width, height;
  std::uint64_t dispatch_ns;  // 0: the class's default
};

// For one kind, class, extent and bound: the work's cut is its declared axis over the declared extent; its chunks are
// the fewest the declared Cost allows, whole units (rows, or row pairs), covering the axis once in order; and each chunk's
// record call makes exactly the declared dispatches (one), whose pushed range is the chunk's and whose groups cover
// exactly its rows and the extent's columns. Then the instance is recorded by N3 under the over-count check, which counts
// each record call.
void drift(gpu::DeviceClass cls, const Case& c) {
  SCOPED_TRACE(std::string(gpu::className(cls)) + " " + output_implementation(c.kind) + " " + std::to_string(c.width) +
               "x" + std::to_string(c.height) + " dispatch_ns " + std::to_string(c.dispatch_ns));
  World w(cls);
  auto p = w.preset(c.width, c.height, c.dispatch_ns);
  ASSERT_TRUE(p);
  const Planned pl = plan_of(w, *p, {c.kind}, c.width, c.height);
  ASSERT_TRUE(pl.plan) << pl.error;
  graph::LocalResolver resolver(w.td->device(), w.td->device().derivedBudget());
  resolver.policy = [](const graph::ProductRequest&) { return graph::Answer::Keep; };
  graph::InstanceContext ctx;
  ctx.graph = pl.graph.get();
  ctx.canonical = &pl.canonical;
  ctx.plan = pl.plan.get();
  ctx.registry = w.snapshot;
  ctx.preset = &*p;
  ctx.resolver = &resolver;
  ctx.pipelines = w.pipelines;
  ctx.device = &w.td->device();
  ctx.count_dispatches = true;
  std::mutex m;
  std::map<U, std::vector<std::uint64_t>> counted;  // per graph pass, each record call's dispatches
  ctx.recorded_dispatches = [&](U, U pass, std::uint64_t n) {
    std::lock_guard l(m);
    counted[pass].push_back(n);
  };
  const bool ten = c.kind == OutputKind::Surface10;
  if (ten || c.kind == OutputKind::Surface) ctx.surfaces = {encoder_surface(*w.td, c.width, c.height, ten ? 10 : 8)};
  graph::Instantiated inst = graph::instantiate(ctx);
  ASSERT_TRUE(inst.instance) << inst.error;
  const graph::Instance& I = *inst.instance;
  ASSERT_EQ(I.units.size(), 1u);
  const graph::Unit& unit = I.units[0];

  // Its work, and the Cost it declared on this class. On vulkan_core a surface kind is the linear buffer.
  const bool linear = cls == gpu::DeviceClass::VulkanCore && (ten || c.kind == OutputKind::Surface);
  const char* implementation = !linear ? output_implementation(c.kind) : ten ? kLinearSurface10Implementation : kLinearSurfaceImplementation;
  const graph::Work* work = nullptr;
  for (U wi : unit.works)
    if (I.works[wi].implementation == implementation) work = &I.works[wi];
  ASSERT_TRUE(work);
  ASSERT_EQ(work->fragment->passes.size(), 1u);
  const graph::PassTemplate& tmpl = work->fragment->passes[0];
  const graph::Cost declared = linear ? linear_surface_cost(ten ? 10 : 8) : output_cost(c.kind, cls);
  ASSERT_TRUE(tmpl.cost);
  EXPECT_EQ(*tmpl.cost, declared);
  ASSERT_TRUE(tmpl.cut);
  EXPECT_EQ(tmpl.cut->extent, output_axis(c.kind));
  const U finest = ten || (c.kind == OutputKind::Surface && !linear) ? kChromaSquare / 2 : linear ? kWideCells.pairs() : 1;  // a square has one chunk, and a cell one writer
  EXPECT_EQ(tmpl.cut->finest, finest);
  ASSERT_EQ(work->cuts.size(), 1u);
  const graph::PassCut& cut = work->cuts[0];
  const Extent even = even_extent(c.width, c.height);
  const bool vk = cls == gpu::DeviceClass::VulkanCore;
  const bool packed = vk && c.kind == OutputKind::Nv12 && even.width % 4 == 0;
  const U units = c.kind == OutputKind::Rgba8 ? c.height : even.height / 2;
  EXPECT_EQ(cut.axis, graph::PassCut::Axis::Own);
  EXPECT_EQ(cut.extent, units);
  EXPECT_EQ(cut.dispatches, declared.dispatches);

  // The most units a chunk may hold, from the declared figures alone: the largest e whose one dispatch, the fixed term
  // with the pixels of e units (each unit's rows: one picture row, or two even rows), stays within the bound.
  // A padded row is coded in whole words.
  const std::uint64_t unit_pixels = c.kind == OutputKind::Rgba8 ? c.width : 2ull * (linear ? (even.width + 3) / 4 * 4 : even.width);
  // Vulkan raw NV12 prices texel conversions. The worst fallback pair owns a straddling CbCr word:
  // the next row's first 2x2 block is charged here, not twice in the total.
  const bool word = vk && c.kind == OutputKind::Nv12 && !packed;
  const auto total = unit_pixels * units * (word ? 2 : 1);
  const auto worst = word ? unit_pixels * 2 + (units > 1 ? 4 : 0) : unit_pixels;
  ASSERT_EQ(cut.terms.size(), 1u);
  EXPECT_EQ(cut.terms[0].total, total);
  EXPECT_EQ(cut.terms[0].per_unit, worst);
  const std::uint64_t bound_ps = p->tuning("dispatch_ns").value_or(0) * 1000;
  std::uint64_t most = units;
  if (bound_ps) {
    const auto ps = [&](std::uint64_t e) {
      const std::uint64_t f = declared.fixed.value() + declared.counts[0].price.value() * std::min(total, e * worst);
      return (f + 999) / 1000;
    };
    most = std::min(units, finest);
    while (most < units && ps(std::min<std::uint64_t>(units, most + finest)) <= bound_ps) most = std::min<std::uint64_t>(units, most + finest);
  }
  EXPECT_EQ(cut.most, most);

  // Its sites: one a chunk, in order, covering the axis once.
  std::vector<U> sites;
  for (U i = 0; i < unit.passes.size(); ++i)
    if (unit.passes[i].kind == graph::PassSite::Kind::Work && &I.works[unit.passes[i].work] == work) sites.push_back(i);
  ASSERT_FALSE(sites.empty());
  EXPECT_EQ(sites.size(), (units + most - 1) / most);
  std::uint64_t next = 0;
  for (U i : sites) {
    const graph::PassSite& s = unit.passes[i];
    EXPECT_EQ(s.chunk.begin, next);
    EXPECT_GT(s.chunk.end, s.chunk.begin);
    EXPECT_LE(s.chunk.end - s.chunk.begin, most);
    next = s.chunk.end;
    if (bound_ps && !cut.over) EXPECT_LE(s.estimate_ps, bound_ps);

    // The record call of this chunk, through a list that captures its dispatches.
    CaptureList list;
    graph::RecordContext rc{list,     w.td->device(), work->pipelines, unit.graph,  i,          tmpl,
                            s.tmpl,   s.repetition,   s.count,         s.uses,      work->nodes, work->sizes,
                            work->width, work->height, work->frame,    {},          s.region,   s.chunk};
    work->exec->record(rc);
    ASSERT_EQ(list.encoder.dispatches.size(), declared.dispatches) << "chunk " << s.chunk.begin;
    EXPECT_EQ(list.encoder.indirect, 0u);
    EXPECT_EQ(list.encoder.ends, 1u);
    const Dispatch& d = list.encoder.dispatches[0];
    const U count = U(s.chunk.end - s.chunk.begin);
    EXPECT_EQ(d.z, 1u);
    const bool wide = packed || (vk && c.kind == OutputKind::Rgba8);
    ASSERT_GT(work->pipelines.size(), U(wide));
    EXPECT_EQ(d.pipeline, work->pipelines[U(wide)]);
    if (c.kind == OutputKind::Rgba8) {
      const abi::Rgba8 q = push_of<abi::Rgba8>(d);
      EXPECT_EQ(q.row0, s.chunk.begin);
      EXPECT_EQ(q.rows, count);
      EXPECT_EQ(q.width, c.width);
      EXPECT_EQ(q.height, c.height);
      EXPECT_EQ(d.x, vk ? (c.width + 31) / 32 : (c.width + 7) / 8);
      EXPECT_EQ(d.y, vk ? (count + 1) / 2 : (count + 7) / 8);
    } else if (c.kind == OutputKind::Nv12 || linear) {
      const abi::Nv12 q = push_of<abi::Nv12>(d);
      if (packed || linear) EXPECT_EQ(q.pitch, linear ? surface_pitch(c.width, ten ? 10 : 8) : even.width);
      EXPECT_EQ(q.pair0, s.chunk.begin);
      EXPECT_EQ(q.pairs, count);
      EXPECT_EQ(q.width, even.width);
      EXPECT_EQ(q.height, even.height);
      EXPECT_EQ(q.src_width, c.width);
      EXPECT_EQ(q.src_height, c.height);
      // A packed group covers 128 columns of two pairs, or of eight for 10 bits. Otherwise each lane owns one word.
      const U words = even.width / 2 + (even.width + 3) / 4;
      EXPECT_EQ(d.x, packed || linear ? (even.width + 127) / 128 : (words + 63) / 64);
      EXPECT_EQ(d.y, linear && ten ? (count + 7) / 8 : packed || linear ? (count + 1) / 2 : count);
    } else {
      const abi::Planes q = push_of<abi::Planes>(d);
      EXPECT_EQ(q.pair0, s.chunk.begin);
      EXPECT_EQ(q.pairs, count);
      EXPECT_EQ(q.width, even.width);
      EXPECT_EQ(q.height, even.height);
      EXPECT_EQ(d.x, (even.width / 2 + abi::kPlanesGroup[0] - 1) / abi::kPlanesGroup[0]);
      EXPECT_EQ(d.y, (count + abi::kPlanesGroup[1] - 1) / abi::kPlanesGroup[1]);
    }
  }
  EXPECT_EQ(next, units);

  // N3's own recording of the unit, under its over-count check: each record call of the pass made the declared count.
  auto a = w.td->device().admit(w.td->device().frameBudget(), unit.reservation);
  ASSERT_TRUE(a.frame) << a.what;
  std::string why;
  ASSERT_TRUE(graph::prepare(I, 0, *a.frame, ctx, &why)) << why;
  auto rec = w.td->device().record(a.frame, unit.graph, unit.bindings, unit.labels);
  ASSERT_TRUE(graph::record(I, 0, *rec, w.td->device(), ctx, &why)) << why;
  {
    std::lock_guard l(m);
    for (U i : sites) {
      ASSERT_EQ(counted[i].size(), 1u) << "pass " << i;
      EXPECT_EQ(counted[i][0], declared.dispatches) << "pass " << i;
    }
  }
  std::vector<gpu::SegmentRef> segs;
  for (U s = 0; s < unit.graph.segments.size(); ++s) segs.push_back({rec, s});
  ASSERT_NE(w.td->device().submit(segs), 0u) << rec->refusal();
  w.td->completeAll();
  a.frame->release();
}

// The fixture extents (S16): 1366 wide, an odd width and height padded, a small frame whose NV12 ends in a padded word;
// whole (no bound, or the class's default) and under bounds of 7, 9 and 20 us, which cut them into chunks of one unit
// (a fixed term past the bound: over-bound chunks, one unit each) and of several, the last chunk short.
TEST(OutputKinds, CostMatchesWhatThePassDispatches) {
  for (gpu::DeviceClass cls : kClasses)
    for (OutputKind k : {OutputKind::Rgba8, OutputKind::Nv12, OutputKind::Surface, OutputKind::Surface10})
      for (const auto& [wd, ht] : std::vector<std::pair<U, U>>{{64, 48}, {1366, 11}, {1367, 13}, {1368, 11},
                                                               {65, 33}, {1, 1}, {130, 7}})
        for (std::uint64_t ns : {0, 7'000, 9'000, 20'000}) {
          drift(cls, {k, wd, ht, ns});
          if (HasFatalFailure()) return;
        }
}

// ---- The surface binding and its HandOff ------------------------------------------------------------------------

TEST(OutputKinds, SurfaceIsBoundAndHandedOff) {
  for (const auto& [cls, timed] : {std::pair{kClasses[0], false}, {kClasses[1], false}, {kClasses[0], true}, {kClasses[1], true}}) {
    SCOPED_TRACE(std::string(gpu::className(cls)) + (timed ? " timed" : ""));
    World w(cls);
    auto p = w.preset(65, 33, 0, 1, timed);
    ASSERT_TRUE(p);
    // A timed frame is taken node by node, and here in an order that puts the other output last.
    const Planned pl = plan_of(w, *p, timed ? std::set{OutputKind::Surface} : std::set{OutputKind::Surface, OutputKind::Rgba8}, 65, 33);
    ASSERT_TRUE(pl.plan) << pl.error;
    graph::LocalResolver resolver(w.td->device(), w.td->device().derivedBudget());
    resolver.policy = [](const graph::ProductRequest&) { return graph::Answer::Keep; };
    graph::InstanceContext ctx;
    ctx.graph = pl.graph.get();
    ctx.canonical = &pl.canonical;
    ctx.plan = pl.plan.get();
    ctx.registry = w.snapshot;
    ctx.preset = &*p;
    ctx.resolver = &resolver;
    ctx.pipelines = w.pipelines;
    ctx.device = &w.td->device();
    {
      // No surface given: refused by name.
      graph::Instantiated none = graph::instantiate(ctx);
      EXPECT_FALSE(none.instance);
      EXPECT_NE(none.error.find("has no surface to bind"), std::string::npos) << none.error;
    }
    auto surface = encoder_surface(*w.td, 65, 33);
    ctx.surfaces = {surface};
    graph::Instantiated inst = graph::instantiate(ctx);
    ASSERT_TRUE(inst.instance) << inst.error;
    const graph::Unit& unit = inst.instance->units.at(0);
    // Every plane is the surface's, and one HandOff names them all, after their last write.
    std::vector<U> planes;
    for (U s = 0; s < unit.graph.slots.size(); ++s)
      if (unit.graph.slots[s].own == gpu::Ownership::EncoderSurface) planes.push_back(s);
    if (cls == gpu::DeviceClass::AppleTile) {
      ASSERT_EQ(planes.size(), 2u);
      EXPECT_EQ(unit.graph.slots[planes[0]].texture.format, gpu::Format::R8Unorm);
      EXPECT_EQ(unit.graph.slots[planes[0]].texture.width, 66u);
      EXPECT_EQ(unit.graph.slots[planes[1]].texture.format, gpu::Format::RG8Unorm);
      EXPECT_EQ(unit.graph.slots[planes[1]].texture.height, 17u);
    } else {
      ASSERT_EQ(planes.size(), 1u);
      EXPECT_EQ(unit.graph.slots[planes[0]].kind, gpu::SlotKind::Bytes);
      EXPECT_EQ(unit.graph.slots[planes[0]].bytes, 256u * 34 * 3 / 2);
    }
    std::int64_t last_write = -1, handoff = -1;
    for (U i = 0; i < unit.graph.passes.size(); ++i) {
      const gpu::PassDecl& pd = unit.graph.passes[i];
      std::set<U> named;
      for (U u = 0; u < pd.useCount; ++u) named.insert(unit.graph.uses[pd.firstUse + u].slot);
      const bool both = named.count(planes.front()) && named.count(planes.back());
      if (pd.kind == gpu::PassKind::HandOff) {
        EXPECT_TRUE(both);
        handoff = i;
      } else if (both) {
        last_write = i;
      }
    }
    EXPECT_GE(last_write, 0);
    EXPECT_GT(handoff, last_write);
    EXPECT_EQ(unit.graph.segments.size(), 1u) << "the hand-off is a submission of its own";
    // It records and submits on the trace device.
    auto a = w.td->device().admit(w.td->device().frameBudget(), unit.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    std::string why;
    ASSERT_TRUE(graph::prepare(*inst.instance, 0, *a.frame, ctx, &why)) << why;
    auto rec = w.td->device().record(a.frame, unit.graph, unit.bindings, unit.labels);
    ASSERT_TRUE(graph::record(*inst.instance, 0, *rec, w.td->device(), ctx, &why)) << why;
    std::vector<gpu::SegmentRef> segs;
    for (U s = 0; s < unit.graph.segments.size(); ++s) segs.push_back({rec, s});
    ASSERT_NE(w.td->device().submit(segs), 0u) << rec->refusal();
    w.td->completeAll();
    EXPECT_EQ(surface->state(), gpu::SurfaceState::Finished);
    a.frame->release();
  }
}

// A surface whose planes are not the picture's even extent is refused when recorded, by name, rather than written past
// or short of.
void refuses_planes_of_another_extent(const World& w) {
  auto p = w.preset(64, 64);
  ASSERT_TRUE(p);
  const Planned pl = plan_of(w, *p, {OutputKind::Surface}, 64, 64);
  ASSERT_TRUE(pl.plan) << pl.error;
  graph::LocalResolver resolver(w.td->device(), w.td->device().derivedBudget());
  resolver.policy = [](const graph::ProductRequest&) { return graph::Answer::Keep; };
  graph::InstanceContext ctx;
  ctx.graph = pl.graph.get();
  ctx.canonical = &pl.canonical;
  ctx.plan = pl.plan.get();
  ctx.registry = w.snapshot;
  ctx.preset = &*p;
  ctx.resolver = &resolver;
  ctx.pipelines = w.pipelines;
  ctx.device = &w.td->device();
  const auto frame = test::frame_context(0);
  ctx.frame = frame->context();
  ctx.surfaces = {nv12_surface(*w.td, 64, 64, 8, /*luma_width=*/128)};
  graph::Instantiated inst = graph::instantiate(ctx);
  ASSERT_TRUE(inst.instance) << inst.error;
  const graph::Unit& unit = inst.instance->units.at(0);
  auto a = w.td->device().admit(w.td->device().frameBudget(), unit.reservation);
  ASSERT_TRUE(a.frame) << a.what;
  std::string why;
  ASSERT_TRUE(graph::prepare(*inst.instance, 0, *a.frame, ctx, &why)) << why;
  auto rec = w.td->device().record(a.frame, unit.graph, unit.bindings, unit.labels);
  bool recorded = false;
  try {
    recorded = graph::record(*inst.instance, 0, *rec, w.td->device(), ctx, &why);
  } catch (const std::exception& e) {
    why = e.what();
  }
  EXPECT_FALSE(recorded);
  EXPECT_NE(why.find("not the picture's even extent"), std::string::npos) << why;
  rec.reset();
  a.frame->release();
}

TEST(OutputKinds, SurfaceOfAnotherExtentIsRefused) {
  ASSERT_NO_FATAL_FAILURE(refuses_planes_of_another_extent(World(gpu::DeviceClass::AppleTile)));
}

// ---- The engine gives a surface root the attempt's ring surface ------------------------------------------------------

// A sink of encoder surfaces whose consumer keeps the last `hold` committed ones and releases an older one as a new one
// comes, or when it is drained. The engine gave each before its commit (`given` counts those that were the consumer's).
using MakeSurface = std::function<std::shared_ptr<gpu::Surface>(gpu::trace::TraceDevice&, U width, U height)>;

class SurfaceSink final : public Sink {
 public:
  SurfaceSink(gpu::trace::TraceDevice& td, U ring, U width, U height, bool tokens = false, const MakeSurface& make = {},
              U hold = 0)
      : hold_(hold) {
    for (U i = 0; i < ring; ++i)
      surfaces_.push_back(tokens ? nullptr : make ? make(td, width, height) : encoder_surface(td, width, height));
  }
  // A ring that outlives its jobs, as an encoder session's does.
  explicit SurfaceSink(std::vector<std::shared_ptr<gpu::Surface>> ring) : hold_(1), surfaces_(std::move(ring)) {}
  std::uint32_t ring() const override { return U(surfaces_.size()); }
  std::array<std::uint32_t, 2> pictureSize() const override { return size_; }
  void reads(U width, U height) { size_ = {width, height}; }
  std::shared_ptr<gpu::Surface> surface(std::uint32_t i) override { return surfaces_.at(i); }
  void onRelease(std::function<void(std::uint32_t)> wake) override {
    std::lock_guard l(m_);
    wake_ = std::move(wake);
  }
  void commit(const Output& o) override {
    {
      std::lock_guard l(m_);
      for (U k = 0; k < o.count; ++k) committed_.push_back(o.position + k);
      used_.push_back(o.surface);
      if (o.surface < 0) return;
      rows_.push_back(o.rows ? *o.rows : RowHashes{});
      small_.push_back(o.small ? *o.small : SmallPicture{});
      if (const auto& s = surfaces_.at(U(o.surface))) given_ += s->state() == gpu::SurfaceState::ConsumerHeld;
      held_.push_back(U(o.surface));
    }
    let_go(hold_);
  }
  bool drain() override {
    ++drains_;
    return let_go(0);
  }
  U drains() const { return drains_; }
  // The states of the ring's surfaces, once the job has ended and the consumer has let go of what it held.
  std::vector<gpu::SurfaceState> states() {
    let_go(0);
    std::vector<gpu::SurfaceState> out;
    for (const auto& s : surfaces_) out.push_back(s ? s->state() : gpu::SurfaceState::Free);
    return out;
  }
  std::uint32_t finish() override {
    std::lock_guard l(m_);
    return U(committed_.size());
  }
  std::vector<std::uint32_t> committed() const {
    std::lock_guard l(m_);
    return committed_;
  }
  std::vector<std::int32_t> used() const {
    std::lock_guard l(m_);
    return used_;
  }
  U given() const {
    std::lock_guard l(m_);
    return given_;
  }
  U released() const {
    std::lock_guard l(m_);
    return released_;
  }
  std::vector<RowHashes> rows() const {  // of each commit; empty where it had none
    std::lock_guard l(m_);
    return rows_;
  }
  std::vector<SmallPicture> small() const {
    std::lock_guard l(m_);
    return small_;
  }

 private:
  // Releases the oldest held surfaces down to `keep`: the surface first, then the ring's wake. Whether any was.
  bool let_go(U keep) {
    std::vector<U> gone;
    std::function<void(std::uint32_t)> wake;
    {
      std::lock_guard l(m_);
      while (held_.size() > keep) {
        if (const auto& s = surfaces_.at(held_.front())) released_ += s->released();
        gone.push_back(held_.front());
        held_.pop_front();
      }
      wake = wake_;
    }
    if (wake)
      for (U i : gone) wake(i);
    return !gone.empty();
  }
  const U hold_;
  std::array<std::uint32_t, 2> size_{0, 0};
  std::atomic<U> drains_{0};
  std::deque<U> held_;
  mutable std::mutex m_;
  std::vector<std::shared_ptr<gpu::Surface>> surfaces_;
  std::function<void(std::uint32_t)> wake_;
  std::vector<std::uint32_t> committed_;
  std::vector<std::int32_t> used_;
  std::vector<RowHashes> rows_;
  std::vector<SmallPicture> small_;
  U given_ = 0, released_ = 0;
};

class Source final : public JobSource {
 public:
  Source(std::shared_ptr<const graph::Graph> g, std::shared_ptr<const graph::Canonical> c,
         std::shared_ptr<const graph::Plan> p)
      : g_(std::move(g)), c_(std::move(c)), p_(std::move(p)) {}
  // Positions from `from` on are described only once `open` is set.
  void gate(U from, std::shared_ptr<const std::atomic<bool>> open) { from_ = from, open_ = std::move(open); }
  std::shared_ptr<const Described> describe(std::uint32_t, std::uint32_t pos) override {
    while (open_ && pos >= from_ && !*open_) std::this_thread::sleep_for(50us);
    auto d = std::make_shared<Described>();
    d->contexts = {test::frame_context(pos)};
    d->graph = g_;
    d->canonical = c_;
    d->plan = p_;
    d->frameKey = 7000 + pos;
    return d;
  }

 private:
  std::shared_ptr<const graph::Graph> g_;
  std::shared_ptr<const graph::Canonical> c_;
  std::shared_ptr<const graph::Plan> p_;
  U from_ = 0;
  std::shared_ptr<const std::atomic<bool>> open_;
};

// The test plays the GPU: every submission completes cleanly, in order.
class Gpu {
 public:
  explicit Gpu(gpu::trace::TraceDevice& td) : td_(td), th_([this] {
    while (!stop_) {
      if (td_.pending().empty()) std::this_thread::sleep_for(50us);
      else td_.complete();
    }
  }) {}
  ~Gpu() {
    stop_ = true;
    th_.join();
  }

 private:
  gpu::trace::TraceDevice& td_;
  std::atomic<bool> stop_{false};
  std::thread th_;
};

struct EngineRun {
  Failure failure = Failure::None;
  std::string text;
  std::vector<std::uint32_t> committed;
  std::vector<std::int32_t> used;
  U given = 0, released = 0, drains = 0;
  std::vector<RowHashes> rows;
  std::vector<SmallPicture> small;
  std::vector<gpu::SurfaceState> ring;  // at the end
};

EngineRun run_engine(const World& w, const std::set<OutputKind>& kinds, U ring, bool tokens, U positions,
                     const MakeSurface& make = {}, U hold = 0, U cancel_after = 0, Extent reads = {}, U width = 65,
                     U height = 33, Class of = Class::Master) {
  auto p = w.preset(width, height);
  EngineRun out;
  if (!p) return out;
  Planned pl = plan_of(w, *p, kinds, width, height);
  EXPECT_TRUE(pl.plan) << pl.error;
  if (!pl.plan) return out;
  auto sink = std::make_shared<SurfaceSink>(*w.td, ring, width, height, tokens, make, hold);
  sink->reads(reads.width, reads.height);
  Gpu gpu(*w.td);
  {
    EngineOptions o;
    o.poolThreads = 3;
    Engine engine(w.td->device(), o);
    EngineJob job;
    job.spec.id = 1;
    job.spec.cls = of;
    job.spec.streams.resize(1);
    job.spec.streams[0].positions = positions;
    auto source = std::make_shared<Source>(pl.graph, std::make_shared<const graph::Canonical>(std::move(pl.canonical)), pl.plan);
    // On a busy machine this thread may not run again before the last frame: the job's second half waits for the cancel.
    const auto cancelled = std::make_shared<std::atomic<bool>>(false);
    if (cancel_after) source->gate(positions / 2, cancelled);
    job.source = std::move(source);
    job.registry = w.snapshot;
    job.preset = std::make_shared<const graph::ResolvedPreset>(*p);
    job.pipelines = w.pipelines;
    job.sinks = {sink};
    job.estimateNs = 1000;
    engine.add(std::move(job));
    if (cancel_after) {
      while (sink->committed().size() < cancel_after) std::this_thread::sleep_for(20us);
      engine.cancel(1);
      *cancelled = true;
    }
    EXPECT_TRUE(engine.wait(1, 20s));
    out.failure = engine.failure(1);
    out.text = engine.failureText(1);
    EXPECT_TRUE(engine.settle(20s));
  }
  out.committed = sink->committed();
  out.used = sink->used();
  out.given = sink->given();
  out.ring = sink->states();
  out.released = sink->released();
  out.drains = sink->drains();
  return out;
}

// A job of `positions` frames through an engine without threads, `stepped` run between each step of the core and its
// effects with the engine and the ring's surfaces.
EngineRun run_stepped(gpu::DeviceClass cls, U ring, U positions,
                      const std::function<void(EngineTestPeer::Sync&, const std::vector<std::shared_ptr<gpu::Surface>>&)>& stepped) {
  World w(cls);
  auto p = w.preset(65, 33);
  EngineRun out;
  if (!p) return out;
  Planned pl = plan_of(w, *p, {OutputKind::Surface}, 65, 33);
  EXPECT_TRUE(pl.plan) << pl.error;
  if (!pl.plan) return out;
  std::vector<std::shared_ptr<gpu::Surface>> surfaces;
  for (U i = 0; i < ring; ++i) surfaces.push_back(encoder_surface(*w.td, 65, 33));
  const auto sink = std::make_shared<SurfaceSink>(surfaces);
  {
    EngineOptions options;
    options.onSubmitted = [&](gpu::Serial, const std::vector<SubmittedSegment>& segments) {
      for (const SubmittedSegment& x : segments)  // the GPU's part: position p's cells are p + 1 each
        for (const U slot : x.readbacks) {
          const std::span<std::byte> cells = w.td->bytes(*x.recording, slot);
          if (cls == gpu::DeviceClass::AppleTile) {
            for (std::size_t i = 0; i < cells.size() / 8; ++i) {  // 66x34 pixels are five squares across and three down.
              const U pixels = (i % 5 == 4 ? 2 : 16) * (i / 5 == 2 ? 2 : 16);
              const std::uint64_t sum = 4 * pixels * (x.pos + 1);
              std::memcpy(cells.data() + 8 * i, &sum, 8);
            }
          } else for (std::size_t at = 0; at + 16 <= cells.size(); at += 16) {
            const U pixels = 66 * (at + 16 == cells.size() ? 2 : 4);
            const std::uint64_t cell[] = {x.pos + 1, 4 * pixels * (x.pos + 1)};
            std::memcpy(cells.data() + at, cell, sizeof cell);
          }
        }
    };
    EngineTestPeer::Sync s(w.td->device(), options);
    s.stepped = [&] { stepped(s, surfaces); };
    EngineJob job;
    job.spec.id = 1;
    job.spec.streams.resize(1);
    job.spec.streams[0].positions = positions;
    job.source = std::make_shared<Source>(pl.graph, std::make_shared<const graph::Canonical>(std::move(pl.canonical)), pl.plan);
    job.registry = w.snapshot;
    job.preset = std::make_shared<const graph::ResolvedPreset>(*p);
    job.pipelines = w.pipelines;
    job.sinks = {sink};
    job.estimateNs = 1000;
    s.engine->add(std::move(job));
    for (int i = 0; i < 20'000 && !s.core().jobDone(1); ++i)
      if (!s.next() && !w.td->complete()) std::this_thread::sleep_for(1ms);  // the device's own threads post too
    EXPECT_TRUE(s.core().jobDone(1)) << s.core().describe();
    out.failure = s.engine->failure(1);
    out.text = s.engine->failureText(1);
    while (s.next() || w.td->complete()) {}
  }
  out.committed = sink->committed();
  out.used = sink->used();
  out.given = sink->given();
  out.ring = sink->states();
  out.released = sink->released();
  out.rows = sink->rows();
  out.small = sink->small();
  return out;
}

// A pool thread that finds the store full lets go of every attempt the core is done with, and it can come between the step
// that ends an attempt's frame and the frame's release, which is where the surface is given: it is the consumer's all the
// same when its commit comes, which has what the pass that wrote it said of its rows.
TEST(OutputKinds, AnAttemptTakenOutBeforeItsFramesReleaseStillGivesItsSurface) {
  for (gpu::DeviceClass cls : kClasses) {
    SCOPED_TRACE(gpu::className(cls));
    const EngineRun r = run_stepped(cls, 3, 6, [](EngineTestPeer::Sync& s, const auto&) { s.reclaim(); });
    EXPECT_EQ(r.failure, Failure::None) << r.text;
    EXPECT_EQ(r.committed.size(), 6u);
    EXPECT_EQ(r.given, 6u);
    EXPECT_EQ(r.released, 6u);
    for (gpu::SurfaceState s : r.ring) EXPECT_EQ(s, gpu::SurfaceState::Free);
    ASSERT_EQ(r.rows.size(), 6u);
    ASSERT_EQ(r.small.size(), 6u);
    for (std::uint8_t p = 1; p <= 6; ++p) EXPECT_EQ(r.small[p - 1], SmallPicture({p, p, p, 0, 0, 0, 0, 0, 0}));
    for (std::uint64_t p = 0; p < 6; ++p)  // 34 rows of one cell across: bands of four cells, four and one
      EXPECT_EQ(r.rows[p], cls == gpu::DeviceClass::VulkanCore ? RowHashes({4 * (p + 1), 4 * (p + 1), p + 1}) : RowHashes{}) << p;
  }
}

// A surface the engine could not give never reaches the sink: the job ends by name, with what the engine met. Here another
// hand gives each surface first.
TEST(OutputKinds, ASurfaceThatWasNotGivenIsRefusedByName) {
  const EngineRun r = run_stepped(gpu::DeviceClass::VulkanCore, 3, 6, [](EngineTestPeer::Sync&, const auto& surfaces) {
    for (const auto& s : surfaces) s->give();
  });
  EXPECT_EQ(r.failure, Failure::Sink);
  EXPECT_NE(r.text.find("position 0: its surface was not given to the sink: the layer refused to give it, the consumer's already"),
            std::string::npos) << r.text;
  EXPECT_TRUE(r.committed.empty());
}

TEST(OutputKinds, EngineBindsTheAttemptsSurface) {
  for (gpu::DeviceClass cls : kClasses) {
    SCOPED_TRACE(gpu::className(cls));
    const EngineRun r = run_engine(World(cls), {OutputKind::Surface, OutputKind::Nv12}, 2, false, 6);
    EXPECT_EQ(r.failure, Failure::None) << r.text;
    ASSERT_EQ(r.committed.size(), 6u);
    for (U i = 0; i < 6; ++i) EXPECT_EQ(r.committed[i], i);
    ASSERT_EQ(r.used.size(), 6u);
    for (std::int32_t s : r.used) EXPECT_TRUE(s == 0 || s == 1) << s;
    EXPECT_EQ(r.given, 6u);  // every one the consumer's when its commit came
    EXPECT_EQ(r.released, 6u);
    for (gpu::SurfaceState s : r.ring) EXPECT_EQ(s, gpu::SurfaceState::Free);
  }
}

// The smallest rings under a consumer that keeps every surface it can: the loop drains it when a frame needs one, and
// every position still reaches it.
TEST(OutputKinds, AConsumerThatHoldsEverySurfaceIsDrained) {
  for (gpu::DeviceClass cls : kClasses)
    for (U ring : {1u, 2u, 3u}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + " ring " + std::to_string(ring));
      const EngineRun r = run_engine(World(cls), {OutputKind::Surface}, ring, false, 12, {}, /*hold=*/ring);
      EXPECT_EQ(r.failure, Failure::None) << r.text;
      ASSERT_EQ(r.committed.size(), 12u);
      for (U i = 0; i < 12; ++i) EXPECT_EQ(r.committed[i], i);
      EXPECT_EQ(r.given, 12u);
      EXPECT_EQ(r.released, 12u);
      EXPECT_GE(r.drains, 1u);
      for (gpu::SurfaceState s : r.ring) EXPECT_EQ(s, gpu::SurfaceState::Free);
    }
}

// A cancelled job's surfaces all come back: those given and never committed, and those never given.
TEST(OutputKinds, ACancelledJobLeavesEverySurfaceFree) {
  for (gpu::DeviceClass cls : kClasses)
    for (U after : {1u, 3u, 9u, 20u}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + " after " + std::to_string(after));
      const EngineRun r = run_engine(World(cls), {OutputKind::Surface}, 6, false, 400, {}, /*hold=*/1, after);
      EXPECT_LT(r.committed.size(), 400u);
      EXPECT_EQ(r.given, r.committed.size());
      for (gpu::SurfaceState s : r.ring) EXPECT_EQ(s, gpu::SurfaceState::Free);
    }
}

// A ring of tokens (a sink that hands out no surface) under a surface root: the instance is refused by name, never run.
TEST(OutputKinds, SurfaceRootWithoutASurfaceFailsByName) {
  const EngineRun r = run_engine(World(gpu::DeviceClass::VulkanCore), {OutputKind::Surface}, 2, true, 2);
  EXPECT_NE(r.failure, Failure::None);
  EXPECT_NE(r.text.find("has no surface to bind"), std::string::npos) << r.text;
  EXPECT_TRUE(r.committed.empty());
}

// A ring that outlives its jobs: one job is cancelled and the next takes the ring over as soon as the first has ended,
// while the first may still be letting go of attempts. What those return is theirs alone, never the next job's.
TEST(OutputKinds, TheNextJobKeepsWhatItGaveOnACancelledJobsRing) {
  for (gpu::DeviceClass cls : kClasses) {
    SCOPED_TRACE(gpu::className(cls));
    World w(cls);
    auto p = w.preset(65, 33);
    ASSERT_TRUE(p);
    Planned pl = plan_of(w, *p, {OutputKind::Surface}, 65, 33);
    ASSERT_TRUE(pl.plan) << pl.error;
    const auto canonical = std::make_shared<const graph::Canonical>(std::move(pl.canonical));
    std::vector<std::shared_ptr<gpu::Surface>> ring;
    for (U i = 0; i < 4; ++i) ring.push_back(encoder_surface(*w.td, 65, 33));
    Gpu gpu(*w.td);
    EngineOptions o;
    o.poolThreads = 3;
    Engine engine(w.td->device(), o);
    const auto add = [&](JobId id, U positions) {
      auto sink = std::make_shared<SurfaceSink>(ring);
      EngineJob job;
      job.spec.id = id;
      job.spec.streams.resize(1);
      job.spec.streams[0].positions = positions;
      job.source = std::make_shared<Source>(pl.graph, canonical, pl.plan);
      job.registry = w.snapshot;
      job.preset = std::make_shared<const graph::ResolvedPreset>(*p);
      job.pipelines = w.pipelines;
      job.sinks = {sink};
      job.estimateNs = 1000;
      engine.add(std::move(job));
      return sink;
    };
    for (U round = 0; round < 40; ++round) {
      auto first = add(2 * round + 1, 400);
      while (first->committed().size() < round % 5) std::this_thread::sleep_for(20us);
      engine.cancel(2 * round + 1);
      ASSERT_TRUE(engine.wait(2 * round + 1, 20s));
      first->drain();
      auto second = add(2 * round + 2, 12);
      ASSERT_TRUE(engine.wait(2 * round + 2, 20s));
      EXPECT_EQ(engine.failure(2 * round + 2), Failure::None) << engine.failureText(2 * round + 2);
      EXPECT_EQ(second->committed().size(), 12u);
      EXPECT_EQ(second->given(), 12u) << "round " << round << ": a surface was taken back before its commit";
      second->drain();
    }
    EXPECT_TRUE(engine.settle(20s));
    for (const auto& s : ring) EXPECT_EQ(s->state(), gpu::SurfaceState::Free);
  }
}

// Two widths whose padded rows are equally long have planes of the same size: only what the sink says tells them apart.
TEST(OutputKinds, ASinkOfAnotherPictureSizeFailsByName) {
  const EngineRun fits = run_engine(World(gpu::DeviceClass::VulkanCore), {OutputKind::Surface}, 2, false, 2, {}, 0, 0, {66, 34});
  EXPECT_EQ(fits.failure, Failure::None) << fits.text;
  const EngineRun wide = run_engine(World(gpu::DeviceClass::VulkanCore), {OutputKind::Surface}, 2, false, 2, {}, 0, 0, {128, 34});
  EXPECT_NE(wide.failure, Failure::None);
  EXPECT_NE(wide.text.find("the sink reads pictures of 128 x 34, and the job renders 66 x 34"), std::string::npos) << wide.text;
  EXPECT_TRUE(wide.committed.empty());
}

// A surface sink whose frames would never write its surface: refused before anything renders, where a consumer would
// otherwise read what an earlier frame left there. (Two such roots cannot be built: a graph's outputs all read its one
// picture, and equal nodes are one node.)
TEST(OutputKinds, ASurfaceSinkWithoutASurfaceRootFailsByName) {
  for (gpu::DeviceClass cls : kClasses) {
    SCOPED_TRACE(gpu::className(cls));
    const EngineRun none = run_engine(World(cls), {OutputKind::Rgba8}, 2, false, 2);
    EXPECT_NE(none.failure, Failure::None);
    EXPECT_NE(none.text.find("the plan has no engine.out.surface or engine.out.surface10 root"), std::string::npos) << none.text;
    EXPECT_TRUE(none.committed.empty());
  }
}

// A ring whose surfaces do not fit the surface form: the engine refuses each by name before N3 reads a plane of it, and
// the job fails without a throw reaching a pool thread (this test catches nothing).
TEST(OutputKinds, SurfaceThatDoesNotFitFailsByName) {
  const auto plane = [](gpu::Format f, U width, U height, std::uint32_t usage = gpu::kTexStorage, U layers = 1) {
    gpu::PlaneDesc p;
    p.texture = {f, width, height, layers, 1, 1, usage};
    return p;
  };
  const auto make = [](std::vector<gpu::PlaneDesc> planes) -> MakeSurface {
    return [planes](gpu::trace::TraceDevice& td, U, U) {
      auto a = td.surface(planes, "misfit surface");
      EXPECT_TRUE(a.surface) << a.what;
      return a.surface;
    };
  };
  const Extent e = even_extent(65, 33);
  gpu::PlaneDesc tight;
  tight.kind = gpu::SlotKind::Bytes;
  tight.bytes = nv12_bytes(65, 33);
  using enum gpu::DeviceClass;
  const struct {
    const char* name;
    MakeSurface make;
    const char* why;
    gpu::DeviceClass cls = AppleTile;
  } cases[] = {
      {"rows that are not padded", make({tight}), "of rows 256 bytes apart", VulkanCore},
      {"textures for the linear plane", make({plane(gpu::Format::R8Unorm, e.width, e.height)}), "is not of the component's kind", VulkanCore},
      {"one plane", make({plane(gpu::Format::R8Unorm, e.width, e.height)}), "has 1 planes, not the form's 2"},
      {"a chroma plane of R8", make({plane(gpu::Format::R8Unorm, e.width, e.height),
                                     plane(gpu::Format::R8Unorm, e.width / 2, e.height / 2)}), "is of format"},
      {"no storage usage", make({plane(gpu::Format::R8Unorm, e.width, e.height, gpu::kTexSampled),
                                 plane(gpu::Format::RG8Unorm, e.width / 2, e.height / 2)}), "lacks the component's usage"},
      {"an array plane", make({plane(gpu::Format::R8Unorm, e.width, e.height, gpu::kTexStorage, 2),
                               plane(gpu::Format::RG8Unorm, e.width / 2, e.height / 2)}), "2 layers"},
      {"another extent", make({plane(gpu::Format::R8Unorm, 2 * e.width, e.height),
                               plane(gpu::Format::RG8Unorm, e.width, e.height / 2)}), "not the picture's even extent"},
  };
  for (const auto& c : cases) {
    SCOPED_TRACE(c.name);
    const EngineRun r = run_engine(World(c.cls), {OutputKind::Surface}, 2, false, 2, c.make);
    EXPECT_NE(r.failure, Failure::None);
    EXPECT_NE(r.text.find(c.why), std::string::npos) << r.text;
    EXPECT_TRUE(r.committed.empty());
  }
}

// The surfaces of an encoder that takes the kind.
MakeSurface ring(OutputKind k) {
  return [bits = k == OutputKind::Surface10 ? 10u : 8u](gpu::trace::TraceDevice& td, U width, U height) { return encoder_surface(td, width, height, bits); };
}

// An encoder of 10-bit samples: a job in 10 bits has its surfaces, and neither depth takes the other's ring: its planes
// are of another format, and in one linear plane rows of more than 128 samples are longer in 10 bits.
TEST(OutputKinds, AnotherDepthsSurfaceFailsByName) {
  for (gpu::DeviceClass cls : kClasses) for (U kind : {8u, 10u})
    for (U surface : {8u, 10u}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + ", " + std::to_string(kind) + " bits into a ring of " + std::to_string(surface));
      const EngineRun r = run_engine(World(cls), {kind == 10 ? OutputKind::Surface10 : OutputKind::Surface},
                                     2, false, 3, ring(surface == 10 ? OutputKind::Surface10 : OutputKind::Surface), 0, 0, {}, 130, 34);
      if (kind == surface) {
        EXPECT_EQ(r.failure, Failure::None) << r.text;
        EXPECT_EQ(r.given, 3u);
        continue;
      }
      EXPECT_NE(r.failure, Failure::None);
      const std::string why = cls == gpu::DeviceClass::AppleTile ? "is of format" : "of rows " + std::string(kind == 10 ? "512" : "256") + " bytes apart";
      EXPECT_NE(r.text.find(why), std::string::npos) << r.text;
      EXPECT_TRUE(r.committed.empty());
    }
}

// ---- The composite and an output kind in one pass (fused_outputs.h) -------------------------------------------------

// Production's composite, output kinds and fused forms, counting how often each one's record callback runs.
struct FusedWorld {
  struct Counts {
    std::atomic<U> composite{0}, output{0}, fused{0};
  };
  std::shared_ptr<Counts> counts = std::make_shared<Counts>();
  World w;
  explicit FusedWorld(gpu::DeviceClass cls) : w(cls, [counts = counts](graph::Registry& r) {
    graph::register_today_kinds(r);
    graph::register_engine_forms(r);
    graph::register_graph_tuning(r);
    graph::Registry production = r;
    regions::register_composite(production);
    std::string e;
    for (const char* form : {regions::kOverlay, regions::kOverlayTiled, regions::kPicture, regions::kPicking}) ASSERT_TRUE(r.add_form(*production.form(form), &e)) << e;
    register_output_forms(r);
    const auto counted = [](graph::Executable& x, std::atomic<U>& n) {
      x.record = [record = x.record, &n](graph::RecordContext& c) { ++n, record(c); };
    };
    const auto add = [&](graph::Implementation i, std::atomic<U>& n) {
      counted(i.exec, n);
      ASSERT_TRUE(r.add_implementation(i, &e)) << e;
      for (auto c : i.classes) ASSERT_TRUE(r.prefer(i.kind, c, {i.id}, &e)) << e;
    };
    add(*production.implementation("engine.composite", "motion.composite"), counts->composite);
    for (OutputKind k : {OutputKind::Rgba8, OutputKind::Nv12}) add(output_implementation_of(k), counts->output);
    for (OutputKind k : {OutputKind::Surface, OutputKind::Surface10}) {
      graph::Implementation planes = output_implementation_of(k), one = linear_surface_implementation(k == OutputKind::Surface10 ? 10 : 8);
      for (graph::Implementation* i : {&planes, &one}) {
        counted(i->exec, counts->output);
        ASSERT_TRUE(r.add_implementation(*i, &e)) << e;
      }
      ASSERT_TRUE(r.prefer(planes.kind, gpu::DeviceClass::AppleTile, {planes.id}, &e)) << e;
      ASSERT_TRUE(r.prefer(planes.kind, gpu::DeviceClass::VulkanCore, {one.id}, &e)) << e;
    }
    for (bool one_plane : {false, true}) ASSERT_TRUE(r.add_implementation(wide_surface_implementation(one_plane), &e)) << e;
    for (FusedOutput o : kFusedOutputs) {
      graph::FusedForm f = fused_output(o);
      counted(f.exec, counts->fused);
      ASSERT_TRUE(r.add_fused(std::move(f), &e)) << e;
    }
  }) {}
};

FusedOutput form_of(OutputKind k, gpu::DeviceClass cls) {
  for (FusedOutput o : kFusedOutputs)
    if (kind_of(o) == k && (cls == gpu::DeviceClass::VulkanCore ? !planar(o) : !linear(o))) return o;
  throw std::logic_error("no form of this kind");
}

// What the graph takes a form for: one step and one reader of the picture. The rest is the chain's.
TEST(FusedOutputs, OneStepWithOneReaderIsAChain) {
  for (gpu::DeviceClass cls : kClasses) {
    const FusedWorld f(cls);
    const auto chains = [&](const std::set<OutputKind>& kinds, U steps) {
      const auto p = f.w.preset(64, 64, 0, steps);
      const Planned pl = plan_of(f.w, *p, kinds, 64, 64);
      EXPECT_TRUE(pl.plan) << pl.error;
      std::vector<std::string> ids;
      if (pl.plan) for (const auto& c : pl.plan->chains) ids.push_back(c.id);
      return ids;
    };
    for (OutputKind k : kKinds) {
      EXPECT_EQ(chains({k}, 1), std::vector<std::string>{name(form_of(k, cls))});
      EXPECT_TRUE(chains({k}, 8).empty());
    }
    EXPECT_TRUE(chains({OutputKind::Rgba8, OutputKind::Nv12}, 1).empty());
  }
}

// Through the loop's engine: a frame runs the form, and neither the composite nor the output kind.
TEST(FusedOutputs, TheEnginesFramesTakeTheForm) {
  for (gpu::DeviceClass cls : kClasses)
    for (OutputKind k : kKinds)
      for (Class of : {Class::Master, Class::Edit}) {
        SCOPED_TRACE(std::string(gpu::className(cls)) + " " + name(form_of(k, cls)) + (of == Class::Edit ? " edit" : " master"));
        const FusedWorld f(cls);
        const bool surface = k == OutputKind::Surface || k == OutputKind::Surface10;
        const EngineRun r = run_engine(f.w, {k}, surface ? 2 : 0, false, 3, surface ? ring(k) : MakeSurface{}, 0, 0, {}, 64, 64, of);
        EXPECT_EQ(r.failure, Failure::None) << r.text;
        EXPECT_EQ(r.committed.size(), 3u);
        if (surface) EXPECT_EQ(r.given, 3u);  // the form's surfaces are the consumer's before its commits
        EXPECT_GE(f.counts->fused, 3u);
        EXPECT_EQ(f.counts->composite, 0u);
        EXPECT_EQ(f.counts->output, 0u);
      }
}

TEST(FusedOutputs, PlanesOfAnotherExtentAreRefused) {
  const FusedWorld f(gpu::DeviceClass::AppleTile);
  ASSERT_NO_FATAL_FAILURE(refuses_planes_of_another_extent(f.w));
  EXPECT_EQ(f.counts->fused, 1u);
}

// No picture texture bounds the extent of a frame that is a background alone, so the form itself refuses one whose
// bytes its kernel cannot count.
TEST(FusedOutputs, AProductPastTheKernelsCountIsRefused) {
  const FusedWorld f(gpu::DeviceClass::VulkanCore);
  const auto sized = [&](U width, U height) {
    const auto built = test::picture_graph(*f.w.snapshot, {OutputKind::Nv12}, width, height);
    EXPECT_TRUE(built.graph);
    std::vector<const graph::Node*> nodes;
    for (const graph::Node& n : built.graph->nodes()) nodes.push_back(&n);
    schema::PresetSettingsT s;
    s.output_width = width, s.output_height = height, s.samples_3d = 4, s.shutter_steps = 1;
    const auto desc = scene::DescriptionBuilder{}.finish();
    const regions::CompositeFrame frame(*desc, s);
    static const graph::Fragment none;
    return fused_output(FusedOutput::Nv12).exec.sizes({.nodes = nodes, .fragment = none, .width = width, .height = height, .frame = &frame}).error;
  };
  EXPECT_EQ(sized(50002, 50000), "");
  EXPECT_NE(sized(60002, 50000), "");
}

TEST(FusedOutputs, DeclaredCostsLower) {
  for (gpu::DeviceClass cls : kClasses) {
    const FusedWorld f(cls);
    std::vector<std::string> refused = graph::check_declared_costs(*f.w.snapshot, cls);
    std::erase_if(refused, [](const std::string& s) { return s.find("loop.fused.") == std::string::npos; });
    EXPECT_TRUE(refused.empty()) << refused.front();
  }
}

// ---- The NV12 rounding witnesses, on the reference ----------------------------------------------------------------

// The reference keeps the normalization and the addition orders S16 states (output_world.h): the GPU kinds equal it
// byte for byte (output_gpu_test.cpp), which checks the same witnesses on the kernels.
TEST(OutputReference, RoundingWitnesses) {
  const reference::Picture p = test::witness_picture();
  for (U y = 0; y < 2; ++y)
    for (U x = 0; x < 4; ++x)
      for (U c = 0; c < 3; ++c) {
        static constexpr U kRgb[2][4][3] = {{{9, 198, 149}, {9, 198, 149}, {45, 116, 103}, {166, 147, 28}},
                                            {{9, 198, 149}, {9, 198, 149}, {165, 180, 171}, {19, 220, 122}}};
        EXPECT_EQ(reference::srgb_code(p.at(x, y)[c]), kRgb[y][x][c]) << x << "," << y << " channel " << c;
      }
  const auto nv12 = reference::nv12(p);
  ASSERT_GT(nv12.size(), test::kWitnessNv12Cb);
  EXPECT_EQ(nv12[test::kWitnessLuma], test::kWitnessY);
  EXPECT_EQ(nv12[test::kWitnessNv12Cb], test::kWitnessCbColumns);
  const reference::Planes planes = reference::planes(p);
  ASSERT_GT(planes.chroma.size(), test::kWitnessPlanesCb);
  EXPECT_EQ(planes.luma[test::kWitnessLuma], test::kWitnessY);
  EXPECT_EQ(planes.chroma[test::kWitnessPlanesCb], test::kWitnessCbRows);
}

// ---- engine.out.rgba8's threshold table, proved against the reference ---------------------------------------------

// The table the shader compiles (shaders/loop/srgb_thresholds.slang), read from the file.
std::vector<std::uint32_t> table(const char* path = PLD_LOOP_SRGB_THRESHOLDS) {
  std::ifstream in(path);
  std::stringstream ss;
  ss << in.rdbuf();
  const std::string text = ss.str();
  std::vector<std::uint32_t> bits;
  const std::regex word("0x([0-9a-f]{8})u");
  for (auto it = std::sregex_iterator(text.begin(), text.end(), word); it != std::sregex_iterator(); ++it)
    bits.push_back(std::uint32_t(std::stoul((*it)[1].str(), nullptr, 16)));
  return bits;
}

float as_float(std::uint32_t b) { return std::bit_cast<float>(b); }

// The shader's rule (outputs.slang, srgbCode), step for step.
U rule(const std::vector<std::uint32_t>& t, float x) {
  U c = 0;
  for (U s = 128; s > 0; s >>= 1)
    if (x >= as_float(t[c + s - 1])) c += s;
  return c;
}

// Each threshold is the smallest binary32 of [0, 1] whose reference code is at least k, found by a search over the bit
// patterns (the coordinator's definition).
TEST(OutputReference, ThresholdsAreTheReferencesBoundaries) {
  const std::vector<std::uint32_t> t = table();
  ASSERT_EQ(t.size(), 255u) << PLD_LOOP_SRGB_THRESHOLDS;
  for (U k = 1; k <= 255; ++k) {
    std::uint32_t lo = 0, hi = 0x3F800000u;
    ASSERT_GE(reference::srgb_code(as_float(hi)), k);
    while (lo < hi) {
      const std::uint32_t mid = lo + (hi - lo) / 2;
      if (reference::srgb_code(as_float(mid)) >= k) hi = mid;
      else lo = mid + 1;
    }
    EXPECT_EQ(t[k - 1], lo) << "k " << k;
  }
}

// The rule equals the reference at every binary32 of [0, 1] (about 1.07e9 values; in release, a stride under the
// sanitizers, with every threshold's two neighbours), and at the edges the saturate maps: below 0, -0, above 1, the
// infinities and NaN.
TEST(OutputReference, RuleEqualsReferenceAtEveryFloat) {
#ifdef PLD_LOOP_OUTPUT_WALK_STRIDE
  constexpr std::uint32_t kStride = PLD_LOOP_OUTPUT_WALK_STRIDE;
#else
  constexpr std::uint32_t kStride = 1;
#endif
  const std::vector<std::uint32_t> t = table();
  ASSERT_EQ(t.size(), 255u);
  for (std::uint32_t b : t)
    for (std::uint32_t n : {b - 1, b, b + 1}) EXPECT_EQ(rule(t, as_float(n)), reference::srgb_code(as_float(n))) << n;
  for (float x : {-0.0f, -1e-30f, -0.5f, -std::numeric_limits<float>::infinity(), 1.0f, std::nextafter(1.0f, 2.0f), 1.5f,
                  1e30f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(),
                  -std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::denorm_min()})
    EXPECT_EQ(rule(t, x), reference::srgb_code(x)) << x;
  EXPECT_EQ(reference::srgb_code(std::numeric_limits<float>::quiet_NaN()), 0u);
  EXPECT_EQ(reference::srgb_code(2.0f), 255u);
  EXPECT_EQ(reference::srgb_code(-2.0f), 0u);

  const auto start = std::chrono::steady_clock::now();
  constexpr std::uint32_t kLast = 0x3F800000u;  // 1.0f
  const U threads = std::max(1u, std::thread::hardware_concurrency());
  std::atomic<std::uint64_t> walked{0}, wrong{0};
  std::atomic<std::uint32_t> first_wrong{~0u};
  std::vector<std::thread> pool;
  for (U i = 0; i < threads; ++i)
    pool.emplace_back([&, i] {
      std::uint64_t n = 0, bad = 0;
      for (std::uint64_t b = std::uint64_t(i) * kStride; b <= kLast; b += std::uint64_t(threads) * kStride) {
        const float x = as_float(std::uint32_t(b));
        ++n;
        if (rule(t, x) != reference::srgb_code(x)) {
          ++bad;
          std::uint32_t expected = ~0u;
          first_wrong.compare_exchange_strong(expected, std::uint32_t(b));
        }
      }
      walked += n;
      wrong += bad;
    });
  for (auto& th : pool) th.join();
  const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  std::printf("[outputs] sRGB rule against the reference: %llu binary32 values of [0, 1] (stride %u) in %.1f s on %u "
              "threads, %llu differ\n",
              (unsigned long long)walked.load(), kStride, s, threads, (unsigned long long)wrong.load());
  EXPECT_EQ(wrong.load(), 0u) << "first at bits 0x" << std::hex << first_wrong.load();
  EXPECT_EQ(walked.load(), (std::uint64_t(kLast) + kStride) / kStride);
}

// ---- engine.out.surface10's encoding ------------------------------------------------------------------------------

// The table the shader compiles is the reference's chords, by the reference's own values at each one's two ends; and the
// encoding is the sRGB curve to 0.025 of a 10-bit code, rising everywhere, with both ends exact.
TEST(OutputReference, ChordsAreTheCurveToAFractionOfACode) {
  const std::vector<std::uint32_t> t = table(PLD_LOOP_SRGB_SEGMENTS);
  ASSERT_EQ(t.size(), 2u * 9 * 32);
  const std::uint32_t first = std::bit_cast<std::uint32_t>(std::ldexp(1.0f, -9)) >> 18;
  const auto rule = [&](float v) {
    const float x = v > 0.0f ? std::min(v, 1.0f) : 0.0f;
    const int i = std::clamp(int(std::bit_cast<std::uint32_t>(x) >> 18) - int(first), 0, 9 * 32 - 1);
    return x * as_float(t[2 * std::size_t(i)]) + as_float(t[2 * std::size_t(i) + 1]);
  };
  double most = 0;
  float before = 0;
  constexpr std::uint32_t kStep = 1021;
  for (std::uint32_t b = 0; b <= 0x3F800000u; b += kStep) {
    const float x = as_float(b), y = rule(x);
    ASSERT_EQ(y, reference::srgb_value(x)) << x;
    ASSERT_GE(y, before - 1.2e-7f) << x;
    before = y;
    const double curve = x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(double(x), 1.0 / 2.4) - 0.055;
    most = std::max(most, std::abs(double(y) - curve));
  }
  std::printf("[outputs] the chords against the sRGB curve: at most %.2e, %.3f of a 10-bit code\n", most, most * 1023);
  EXPECT_LT(most * 1023, 0.025);
  for (float x : {-0.0f, -1.0f, -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
    EXPECT_EQ(rule(x), 0.0f);
    EXPECT_EQ(reference::srgb_value(x), 0.0f);
  }
  for (float x : {1.0f, 2.0f, std::numeric_limits<float>::infinity()}) {
    EXPECT_NEAR(rule(x), 1.0f, 1.2e-7f);
    EXPECT_EQ(rule(x), reference::srgb_value(x));
  }
  reference::Picture white{2, 2, std::vector<float>(16, 1.0f)}, black{2, 2, std::vector<float>(16, 0.0f)};
  EXPECT_EQ(reference::p010(white), (std::vector<std::uint16_t>{940 << 6, 940 << 6, 940 << 6, 940 << 6, 512 << 6, 512 << 6}));
  EXPECT_EQ(reference::p010(black), (std::vector<std::uint16_t>{64 << 6, 64 << 6, 64 << 6, 64 << 6, 512 << 6, 512 << 6}));
}

// ---- The outputs beside sRGB --------------------------------------------------------------------------------------

constexpr ir::OutputTransform kBeside[] = {ir::OutputTransform::Rec709, ir::OutputTransform::DisplayP3, ir::OutputTransform::Pq};

// What the kernels are given is the reference's own derivation, by its values at each segment's two ends, and the encoding
// so made is within 0.05 of a 10-bit code of the curve's definition, rising everywhere.
TEST(OutputReference, TheOtherOutputsTablesAreTheirCurves) {
  for (const auto t : kBeside) {
    SCOPED_TRACE(std::string(ir::name(t)));
    const std::span<const float> block = output_block(t);
    const int first = int(std::bit_cast<U>(block[10])), count = int(std::bit_cast<U>(block[11]));
    ASSERT_EQ(block.size(), std::size_t(kOutputBlockHead) + 2 * std::size_t(count));
    const auto rule = [&](float r, float g, float b, int i) {
      const float light = (r * block[3 * i] + g * block[3 * i + 1]) + b * block[3 * i + 2];
      const float x = light > 0.0f ? std::min(light, block[9]) : 0.0f;
      const int at = std::clamp(int(std::bit_cast<U>(x) >> 18) - first, 0, count - 1);
      return x * block[kOutputBlockHead + 2 * at] + block[kOutputBlockHead + 2 * at + 1];
    };
    // Greys, which every matrix but its rounding leaves alone.
    double most = 0, at_most = 0, before = 0;
    for (U b = 0; b <= std::bit_cast<U>(8.0f); b += 1021) {
      const float x = as_float(b), grey[3] = {x, x, x};
      const auto want = reference::output_value(t, grey);
      const auto exact = reference::exact_output_value(t, grey);
      for (int i = 0; i < 3; ++i) {
        ASSERT_EQ(rule(x, x, x, i), want[i]) << x << " channel " << i;
        if (const double by = std::abs(double(want[i]) - exact[i]); by > most) most = by, at_most = x;
      }
      ASSERT_GE(want[1], before - 2.4e-7) << x;
      before = want[1];
    }
    std::uint64_t s = 7;
    for (U k = 0; k < 200'000; ++k) {
      float v[3];
      for (float& c : v) {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        c = std::ldexp(float(s >> 40) / float(1 << 24) * 1.25f - .25f, int(s >> 32 & 31) % 20 - 16);
      }
      const auto want = reference::output_value(t, v);
      const auto exact = reference::exact_output_value(t, v);
      for (int i = 0; i < 3; ++i) {
        ASSERT_EQ(rule(v[0], v[1], v[2], i), want[i]);
        if (const double by = std::abs(double(want[i]) - exact[i]); by > most) most = by, at_most = v[i];
      }
    }
    std::printf("[outputs] %s: %d segments, at most %.2e from its curve, %.3f of a 10-bit code, at %.3g\n",
                std::string(ir::name(t)).c_str(), count, most, most * 1023, at_most);
    EXPECT_LT(most * 1023, 0.05);
  }
  EXPECT_THROW((void)output_block(ir::OutputTransform::Srgb), std::logic_error);
}

// Built where the engine runs, the blocks are the same bits on every host.
TEST(OutputReference, TheBlocksArePinned) {
  const auto hash = [](ir::OutputTransform t) {
    const auto b = output_block(t);
    return ir::blake3({reinterpret_cast<const std::uint8_t*>(b.data()), b.size_bytes()}).hex().substr(0, 16);
  };
  EXPECT_EQ(hash(ir::OutputTransform::Rec709), "e587c90f401eb629");
  EXPECT_EQ(hash(ir::OutputTransform::DisplayP3), "4c2aa0ca5d744c4c");
  EXPECT_EQ(hash(ir::OutputTransform::Pq), "e4f59d736f49a5a8");
}

// White is where each output has it: Rec.709's and Display P3's at the top of the range, PQ's at 203 cd/m2 with its peak
// at 1,000.
TEST(OutputReference, WhiteAndPeakOfEveryOutput) {
  const auto grey = [](float v, ir::OutputTransform t) {
    const auto samples = reference::p010({2, 2, std::vector<float>(16, v)}, t);
    EXPECT_EQ(samples[4], 512 << 6) << v;
    EXPECT_EQ(samples[5], 512 << 6) << v;
    return samples[0] >> 6;
  };
  for (const auto t : {ir::OutputTransform::Rec709, ir::OutputTransform::DisplayP3}) {
    EXPECT_EQ(grey(1, t), 940);
    EXPECT_EQ(grey(4, t), 940);
    EXPECT_EQ(grey(0, t), 64);
  }
  // ST 2084 by its published values: 0.5807 at 203 cd/m2 and 0.7518 at 1,000, of 876 codes from 64.
  EXPECT_EQ(grey(1, ir::OutputTransform::Pq), int(std::lround(64 + 876 * 0.58069)));
  EXPECT_EQ(grey(1000.f / 203, ir::OutputTransform::Pq), int(std::lround(64 + 876 * 0.75183)));
  EXPECT_EQ(grey(100, ir::OutputTransform::Pq), int(std::lround(64 + 876 * 0.75183)));
  EXPECT_EQ(grey(0, ir::OutputTransform::Pq), 64);
}

// ---- Chroma sharpened for the player that spreads it ----------------------------------------------------------------

// Cb and Cr of every texel, in codes, unrounded, and samples whose chroma is no more than a mean about its place.
struct Plain {
  std::vector<double> pixels;  // two a texel
  std::vector<std::uint16_t> samples;
};
Plain plain_of(const reference::Picture& p, ir::OutputTransform t) {
  const VideoRows m = video_rows(10, t);
  Plain out{{}, reference::p010(p, t)};
  for (std::size_t i = 0; i < std::size_t(p.width) * p.height; ++i) {
    const float* lin = &p.rgba[4 * i];
    const std::array<float, 3> v = t == ir::OutputTransform::Srgb
                                       ? std::array{reference::srgb_value(lin[0]), reference::srgb_value(lin[1]), reference::srgb_value(lin[2])}
                                       : reference::output_value(t, lin);
    for (const auto& r : {m.cb, m.cr}) out.pixels.push_back(double(v[0]) * r[0] + double(v[1]) * r[1] + double(v[2]) * r[2] + r[3]);
  }
  const int w = int(p.width), h = int(p.height);
  const auto at = [&](int x, int y, int c) { return out.pixels[2 * (std::size_t(std::clamp(y, 0, h - 1)) * std::size_t(w) + std::size_t(std::clamp(x, 0, w - 1))) + std::size_t(c)]; };
  for (int y = 0; y < h; y += 2)
    for (int x = 0; x < w; x += 2)
      for (int c = 0; c < 2; ++c) {
        double sum = 0, weight = 0;
        const bool top_left = chroma_top_left(t);
        for (int j = top_left ? -1 : 0; j < 2; ++j)
          for (int i = -1; i < 2; ++i) {
            const double by = (2 - std::abs(i)) * (top_left ? 2 - std::abs(j) : 1);
            sum += by * at(x + i, y + j, c), weight += by;
          }
        out.samples[std::size_t(h + y / 2) * std::size_t(w) + std::size_t(x + c)] = std::uint16_t(std::uint16_t(std::floor(sum / weight + .5)) << 6);
      }
  return out;
}
// Chroma as a player shows it, spread bilinearly, less each texel's own: the sum of the squares.
double off(const std::vector<std::uint16_t>& samples, const Plain& want, U w, U h, ir::OutputTransform t) {
  const bool top_left = chroma_top_left(t);
  const auto chroma = [&](int x, int y, int c) {
    x = std::clamp(x, 0, int(w / 2) - 1), y = std::clamp(y, 0, int(h / 2) - 1);
    return double(samples[std::size_t(h + U(y)) * w + 2 * std::size_t(x) + std::size_t(c)] >> 6);
  };
  double sum = 0;
  for (int y = 0; y < int(h); ++y)
    for (int x = 0; x < int(w); ++x) {
      const int nx = x / 2 + 1, ny = y / 2 + (y % 2 || top_left ? 1 : -1);
      const double wx = x % 2 ? .5 : 0, wy = !top_left ? .25 : y % 2 ? .5 : 0;
      for (int c = 0; c < 2; ++c) {
        const double is = (1 - wy) * ((1 - wx) * chroma(x / 2, y / 2, c) + wx * chroma(nx, y / 2, c)) +
                          wy * ((1 - wx) * chroma(x / 2, ny, c) + wx * chroma(nx, ny, c));
        const double d = is - want.pixels[2 * (std::size_t(y) * w + std::size_t(x)) + std::size_t(c)];
        sum += d * d;
      }
    }
  return sum;
}

// Edges between two colours and lines are shown with chroma nearer to their own than its mean gives. An even gradient has the
// mean itself, across the squares' edges too, and so has a flat colour; and the luma is the matrix's everywhere.
TEST(OutputReference, ChromaIsSharpenedForThePlayer) {
  constexpr U w = 64, h = 48;
  for (const auto t : {ir::OutputTransform::Srgb, ir::OutputTransform::Rec709, ir::OutputTransform::DisplayP3, ir::OutputTransform::Pq}) {
    SCOPED_TRACE(std::string(ir::name(t)));
    std::uint64_t s = 11;
    const auto draw = [&] {
      s = s * 6364136223846793005ull + 1442695040888963407ull;
      return double(s >> 40) / double(1ull << 24);
    };
    const auto light = [&](double v) {  // the inverse of the output's curve, so that a gradient of these is one of its codes
      if (t == ir::OutputTransform::Rec709) return std::pow(v, 2.4);
      if (t != ir::OutputTransform::Pq) return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4);
      const double y = std::pow(v * .75, 1 / 78.84375);
      return std::pow(std::max(y - .8359375, 0.) / (18.8515625 - 18.6875 * y), 1 / .1593017578125) * 10000 / 203;
    };
    double before = 0, after = 0;
    for (U k = 0; k < 96; ++k) {
      const bool line = k % 2;
      reference::Picture p{w, h, std::vector<float>(std::size_t(w) * h * 4, 1.f)};
      double c[2][3];
      for (auto& colour : c)
        for (double& v : colour) v = k % 3 ? draw() : std::round(draw());
      const double way = draw() * 6.2832, by = draw() * 8 - 4;
      for (U y = 0; y < h; ++y)
        for (U x = 0; x < w; ++x) {
          const double d = (x - w / 2.) * std::cos(way) + (y - h / 2.) * std::sin(way) + by, much = std::clamp(line ? 1.5 - std::abs(d) : d + .5, 0., 1.);
          for (int i = 0; i < 3; ++i) p.rgba[(std::size_t(y) * w + x) * 4 + std::size_t(i)] = float(light(c[0][i] * (1 - much) + c[1][i] * much));
        }
      const Plain plain = plain_of(p, t);
      before += off(plain.samples, plain, w, h, t), after += off(reference::p010(p, t), plain, w, h, t);
    }
    std::printf("[outputs] %s: chroma off by %.2f codes (rms) as the mean, by %.2f sharpened\n", std::string(ir::name(t)).c_str(),
                std::sqrt(before / (w * h * 192.)), std::sqrt(after / (w * h * 192.)));
    EXPECT_LT(after, before * .8);

    if (t == ir::OutputTransform::DisplayP3) continue;  // a gradient of its codes isn't one of the picture's colours
    reference::Picture even{w, h, std::vector<float>(std::size_t(w) * h * 4, 1.f)};
    for (U y = 0; y < h; ++y)
      for (U x = 0; x < w; ++x) {
        const double at = double(x) / w * .7 + double(y) / h * .3, v[3] = {.9 - .8 * at, .5, .1 + .8 * at};
        for (int i = 0; i < 3; ++i) even.rgba[(std::size_t(y) * w + x) * 4 + std::size_t(i)] = float(light(t == ir::OutputTransform::Pq ? .5 : v[i]));
      }
    const auto samples = reference::p010(even, t), plain = plain_of(even, t).samples;
    for (U y = 0; y < h * 3 / 2; ++y)
      for (U x = 0; x < w; ++x) {
        const bool rim = y >= h && (x < 2 || x + 2 >= w || y == h || y + 1 == h * 3 / 2);  // a player has nothing past the picture
        if (!rim) EXPECT_LE(std::abs(int(samples[std::size_t(y) * w + x] >> 6) - int(plain[std::size_t(y) * w + x] >> 6)), y < h ? 0 : 1) << x << " " << y;
      }
  }
}

// A preset asks for its output by name, and its lines then name the kinds that draw it. sRGB's stay what they were.
TEST(OutputKinds, APresetsLinesNameItsOutputsKinds) {
  graph::Registry r;
  test::world(r, fixture);
  const auto snapshot = r.freeze();
  for (const char* output : {"sRGB", "Rec.709", "Display P3", "PQ"}) {
    SCOPED_TRACE(output);
    auto p = graph::builtin_preset("preview", *snapshot);
    ASSERT_TRUE(p);
    p->settings->output_transform = output;
    choose_output(*p);
    const bool srgb = output == std::string("sRGB");
    for (gpu::DeviceClass cls : kClasses) {
      const auto line = std::ranges::find_if(p->class_preferences, [&](const auto& l) {
        return l->node == "engine.out.surface10" && (l->device_class == schema::DeviceClass::vulkan_core) == (cls == gpu::DeviceClass::VulkanCore);
      });
      ASSERT_NE(line, p->class_preferences.end());
      std::vector<std::string> want{srgb ? "loop.out.surface10" : kWideSurface10Implementation};
      if (cls == gpu::DeviceClass::VulkanCore) want.insert(want.begin(), srgb ? kLinearSurface10Implementation : kWideLinearSurface10Implementation);
      EXPECT_EQ((*line)->implementations, want);
    }
  }
}

}  // namespace
}  // namespace palladion::render::loop
