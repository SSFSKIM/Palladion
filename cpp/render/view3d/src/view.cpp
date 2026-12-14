#include "palladion/render/view3d/view.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {

// Resolve meshes once, before building the composite's CPU-only footprint.
// The callback runs synchronously, before these inputs move into the frame.
struct ViewFrame::Inputs {
  PreparedView view;
  std::vector<std::shared_ptr<const ResidentMesh>> meshes;

  Inputs(PreparedView&& v, MeshCache& cache, const ResourceFn& resources) : view(std::move(v)) {
    meshes.reserve(view.meshes.size());
    for (const auto& hash : view.meshes) meshes.push_back(cache.get(hash, resources));
  }
};

ViewFrame::ViewFrame(const scene::FrameDescription& d, const schema::PresetSettingsT& s, const ResourceFn& resources,
                     MeshCache& meshes, ShapeCache& shapes, Fold fold)
    : ViewFrame(d, s, Inputs{prepare_view(d, s, resources, shapes), meshes, resources}, fold) {}

ViewFrame::ViewFrame(const scene::FrameDescription& d, const schema::PresetSettingsT& s, Inputs&& in, Fold fold)
    : CompositeFrame(d, s, [&](std::size_t draw, std::uint32_t step) {
        const auto& record = in.view.records.at(std::size_t(step) * in.view.record_count + draw);
        scene::Mat4 clip;
        std::copy_n(record.mvp, clip.size(), clip.begin());
        return regions::project({&in.meshes.at(draw)->bounds, 1}, clip, s.output_width, s.output_height);
      }, fold == Fold::Swept),
      description(d), view3d(std::move(in.view)), meshes_(std::move(in.meshes)) {}

namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;
using enum gpu::PassKind;

const ViewFrame& frame(const void* context) {
  return *static_cast<const ViewFrame*>(static_cast<const regions::CompositeFrame*>(context));
}

// Counters are initialized with one copy. Both headers and the diagnostics are
// judged together: a successful node build does not imply the edge store fit.
struct Report {
  gpu::BumpCounterWords nodes, samples;
  U layers, truncated;
};
static_assert(sizeof(Report) == 40);
static_assert(offsetof(Report, samples) == 16 && offsetof(Report, layers) == 32 && offsetof(Report, truncated) == 36);

// The shared report and per-dispatch origin must fit alongside all eight handles on both targets.
using ResolveBlock = shaders::push::view_resolve::gScene;
static_assert(sizeof(abi::Resolve) == ResolveBlock::size && sizeof(abi::Resolve) <= gpu::kPushBytes);
static_assert(offsetof(abi::Resolve, report) == ResolveBlock::offset::report);
static_assert(offsetof(abi::Resolve, store) == ResolveBlock::offset::store);
static_assert(offsetof(abi::Resolve, first_row) == ResolveBlock::offset::firstRow);
static_assert(offsetof(abi::Resolve, width) == ResolveBlock::offset::width);
static_assert(offsetof(abi::Resolve, opaque_color) == ResolveBlock::offset::opaqueColor);
static_assert(offsetof(abi::Resolve, depth) == ResolveBlock::offset::outDepth);

enum Slot : U {
  Step, Draws, Glyphs, Curves, Words, Entities, Initial, Counters, Readback,
  Color, DrawId, Depth, RasterExtent, Heads, Nodes
};
enum Pass : U { Opaque, ClearHeads, InitCounters, Build, Resolve, ReportPools };

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  constexpr U color = gpu::kTexColorTarget | gpu::kTexSampled;
  constexpr U vf = gpu::kStageVertex | gpu::kStageFragment, fr = gpu::kStageFragment;
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  using enum gpu::Format;
  auto own = [](Slot s, gpu::Access access, U stage) { return UseTemplate{SlotRef::own(s), access, stage}; };
  Fragment f;
  f.cpu = true;
  f.slots = {{"step", Bytes, Stream}, {"draws", Bytes, Stream}, {"glyphs", Bytes, Stream},
             {"curves", Bytes, Stream}, {"words", Bytes, Stream}, {"entities", Bytes, Stream},
             {"initial", Bytes, Stream}, {"pools"}, {"report", Bytes, Readback},
             {"color", Texture, Scratch, RGBA16Float, color, 4},
             {"draw", Texture, Scratch, R32Uint, color, 4},
             {"depth", Texture, Scratch, Depth32Float, gpu::kTexDepthTarget | gpu::kTexSampled, 4},
             // Sample the opaque depth in the fragment. A separate memoryless target
             // fixes the 4x raster extent without using that depth as an attachment.
             {"extent", Texture, Scratch, Depth32Float, gpu::kTexDepthTarget | gpu::kTexTransient, 4},
             {"heads"}, {"nodes"}};
  f.passes = {
    {"opaque", Render, 0, Axis::None,
      {own(Step, Read, vf), own(Draws, Read, vf), own(Color, Write, gpu::kStageColorTarget),
       own(DrawId, Write, gpu::kStageColorTarget), own(Depth, Write, gpu::kStageDepthTarget)}},
    {"clear heads", Fill, 0, Axis::None, {own(Heads, Write, copy)}},
    {"initialize pools", Copy, 0, Axis::None, {own(Initial, Read, copy), own(Counters, Write, copy)}},
    {"build", Render, 0, Axis::None,
      {own(Step, Read, vf), own(Draws, Read, vf), own(Glyphs, Read, vf), own(Curves, Read, fr),
       own(Words, Read, fr), own(Depth, Read, fr), own(DrawId, Read, fr), own(Heads, ReadWrite, fr),
       own(Counters, ReadWrite, fr), own(Nodes, Write, fr), own(RasterExtent, Write, gpu::kStageDepthTarget)}},
    {"resolve", Compute, 0, Axis::None,
      {own(Step, Read, cs), own(Draws, Read, cs), own(Heads, Read, cs), own(Nodes, Read, cs),
       own(Counters, ReadWrite, cs), own(Color, Read, cs), own(DrawId, Read, cs), own(Depth, Read, cs),
       {SlotRef::output(), Write, cs}}},
    {"report", Copy, 0, Axis::None, {own(Counters, Read, copy), own(Slot::Readback, Write, copy)}}};
  if (nodes.front().ids) {
    auto& uses = f.passes[Resolve].uses;
    uses.push_back(own(Entities, Read, cs));
    uses.push_back({SlotRef::output(Port::Ids), Write, cs});
  }
  f.judged = {{"view pools", {Slot::Readback}}};
  f.capacities = {"nodes", "edges"};
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  if (!c.frame) {
    s.error = "missing ViewFrame";
    return s;
  }
  const auto& f = frame(c.frame);
  const auto& v = f.view3d;
  const auto& p = c.nodes.front()->params;
  if (!f.description.view || !f.description.scene3 || p[0].hash != f.description.view->hash ||
      p[1].hash != f.description.scene3->hash || p[2].u >= v.steps3d ||
      f.width() != c.width || f.height() != c.height) {
    s.error = "view does not match the prepared description, step or preset";
    return s;
  }
  const Bytes pixels = Bytes(c.width) * c.height;
  const Bytes nodes = c.learned[0].value_or(pixels);
  const Bytes edges = c.learned[1].value_or(std::max<Bytes>(1, pixels / 16));
  // Capacities are in records at the graph boundary and words at the GPU boundary.
  auto fits = [](Bytes count, U words) {
    return count && count <= (UINT32_MAX - gpu::kBumpInFlight * words) / words;
  };
  if (nodes == UINT64_MAX) {
    s.error = "transparency list exceeded its walk limit";
    return s;
  }
  if (!fits(nodes, 8) || !fits(edges, 16)) {
    s.error = "view exceeds guarded pool addressing";
    return s;
  }
  s.slots = {sizeof(StepUniforms), v.record_count * sizeof(DrawRecord), v.glyphs.size() * sizeof(CardGlyph),
             v.curves.size() * sizeof(float), v.words.size() * sizeof(U), v.entities.size() * sizeof(U),
             sizeof(Report), sizeof(Report), sizeof(Report), 0, 0, 0, 0, pixels * 4, nodes * 32};
  s.outputs = {{0, 0, 0, 0, edges * 64}, {0}};
  if (c.slot_bytes_limit && std::max(std::ranges::max(s.slots), edges * 64) > c.slot_bytes_limit)
    s.error = "view requires banding: a slot exceeds the contiguous byte limit";
  return s;
}

void prepare_step(const CpuContext& c) {
  const auto& v = frame(c.frame).view3d;
  const U k = c.nodes.front()->params[2].u;
  const Report report{{0, U(c.sizes.slots[Nodes] / 4)}, {0, U(c.sizes.outputs[0][4] / 4)}, 0, 0};
  auto put = [&](Slot slot, auto data) {
    if (!data.empty() && !c.stream[slot].empty()) std::memcpy(c.stream[slot].data(), data.data(), data.size_bytes());
  };
  put(Initial, std::span(&report, 1));
  put(Step, std::span(&v.steps[k], 1));
  put(Draws, std::span(v.records).subspan(std::size_t(k) * v.record_count, v.record_count));
  put(Glyphs, std::span(v.glyphs));
  put(Curves, std::span(v.curves));
  put(Words, std::span(v.words));
  put(Entities, std::span(v.entities));
}

Judgement judge_pools(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  Report r{};
  if (!words.empty() && words[0].size() >= sizeof r) std::memcpy(&r, words[0].data(), sizeof r);
  if (r.truncated || !r.nodes.capacity || !r.samples.capacity) {
    // Not recoverable by growing a pool. Refuse before any output escapes,
    // and name the terminal failure at the retry's size check.
    j.overflowed(0, UINT64_MAX);
    return j;
  }
  constexpr auto form = gpu::BumpForm::Guarded;
  if (r.nodes.overflowed(form)) j.overflowed(0, r.nodes.demand(form) / 8);
  if (r.samples.overflowed(form)) j.overflowed(1, r.samples.demand(form) / 16);
  return j;
}

enum Pipeline : U { OpaqueMesh, BuildMesh, BuildCards, ResolveLists };

void record(RecordContext& c) {
  switch (c.template_index) {
    case ClearHeads: c.list.fill(c.pass, 0, c.sizes.slots[Heads], 0); return;
    case InitCounters:
    case ReportPools: c.list.copy(c.pass, 0, 0, sizeof(Report)); return;
  }
  const auto& f = frame(c.frame);
  const auto& v = f.view3d;
  const bool build = c.template_index == Build;
  const gpu::Attachment extent{.use = 10, .discard = true, .store = false};
  auto* e = build ? c.list.render(c.pass, {&extent, 1}) : c.open();
  if (!e) return;
  auto addr = [&](U i) { return e->address(c.uses[i][0]); };
  auto tex = [&](U i) { return e->handle(c.uses[i][0]); };
  if (c.template_index == Resolve) {
    const auto& y = c.uses[8];
    const bool ids = c.uses.size() > 9;
    e->bump({4, offsetof(Report, samples), U(c.sizes.outputs[0][4] / 4), 16, 0, gpu::BumpForm::Guarded});
    const abi::Resolve push{addr(0), addr(1), addr(2), addr(3), ids ? addr(9) : 0,
                            addr(4) + offsetof(Report, samples), e->address(y[4]), 0, c.width,
                            tex(5), tex(6), tex(7), e->handle(y[0]), e->handle(y[1]), e->handle(y[2]),
                            ids ? tex(10) : 0, e->handle(y[3])};
    e->dispatch(c.pipelines[ResolveLists], &push, sizeof push, (c.width + 7) / 8, c.height);
    e->end();
    return;
  }
  abi::Raster push{};
  push.step = addr(0);
  push.draws = addr(1);
  if (build) {
    push.opaque_depth = tex(5);
    push.opaque_draw = tex(6);
    push.heads = addr(7);
    push.counter = addr(8);
    push.nodes = addr(9);
    e->bump({8, 0, U(c.sizes.slots[Nodes] / 4), 8, 0, gpu::BumpForm::Guarded});
  }
  for (U draw : build ? v.translucent : v.opaque) {
    const auto& mesh = f.mesh(draw);
    const auto pin = c.pin(mesh.data);
    if (!pin.ok()) return;
    push.vertices = pin.address;
    push.indices = pin.address + mesh.index_offset;
    push.draw = draw;
    push.double_sided = v.double_sided[draw];
    e->draw(c.pipelines[build ? BuildMesh : OpaqueMesh], &push, sizeof push, mesh.index_count);
  }
  if (build && !v.glyphs.empty()) {
    push.glyphs = addr(2);
    push.curves = addr(3);
    push.words = addr(4);
    push.draw = 0;
    e->draw(c.pipelines[BuildCards], &push, sizeof push, U(v.glyphs.size() * 6));
  }
  e->end();
}

}  // namespace

static void register_variant(graph::Registry& r, gpu::DeviceClass cls) {
  const bool metal = cls == gpu::DeviceClass::AppleTile;
  graph::Implementation i;
  i.kind = "engine.view3d";
  i.id = metal ? "abuf_px_cs.metal" : "abuf_px_cs";
  i.classes = {cls};
  i.needs = {{"32-lane subgroup", [](const auto& f) { return f.subgroupSize == 32; }},
             {"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }}};
  i.forms = {graph::kY10, graph::kIds, {}};
  auto& x = i.exec;
  x.modules = {shaders::view_opaque(), metal ? shaders::view_build_metal() : shaders::view_build(),
               metal ? shaders::view_card_build_metal() : shaders::view_card_build(), shaders::view_resolve()};
  gpu::RenderPipelineDesc p;
  p.module = x.modules[0];
  p.vertex = "vsMesh";
  p.fragment = "fsOpaque";
  p.label = "view3d.opaque";
  p.samples = 4;
  p.depth = gpu::Format::Depth32Float;
  p.depthCompare = gpu::CompareOp::GreaterEqual;
  p.depthWrite = true;
  p.colors = {{gpu::Format::RGBA16Float}, {gpu::Format::R32Uint}};
  x.pipelines.push_back(p);
  p.colors.clear();
  p.depthCompare = gpu::CompareOp::Always;
  p.depthWrite = false;
  for (bool card : {false, true}) {
    p.module = x.modules[card ? 2 : 1];
    p.vertex = card ? "vsCard" : "vsMesh";
    p.fragment = std::string(card ? "fsCardBuild" : "fsBuild") + (metal ? "Gated" : "");
    p.label = "view3d." + p.fragment;
    x.pipelines.push_back(p);
  }
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], "csResolve", "view3d.resolve"});
  x.plan = plan;
  x.sizes = sizes;
  x.cpu = prepare_step;
  x.record = record;
  x.judge = judge_pools;
  std::string error;
  if (!r.add_implementation(i, &error)) throw std::logic_error(error);
  if (!r.prefer(i.kind, cls, {i.id}, &error)) throw std::logic_error(error);
}

void register_view3d(graph::Registry& r) {
  register_variant(r, gpu::DeviceClass::VulkanCore);
  register_variant(r, gpu::DeviceClass::AppleTile);
}

}  // namespace palladion::render::view3d
