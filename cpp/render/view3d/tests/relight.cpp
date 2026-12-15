#include "relight.h"
#include <algorithm>
#include <cstring>
#include "palladion/render/regions/counters.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d::relight {
using namespace graph;
namespace {
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
constexpr U cs = gpu::kStageCompute, fr = gpu::kStageFragment, vf = gpu::kStageVertex | fr;
constexpr U words = 11, pages = 4, page_size = hits / pages;
constexpr A head_bytes = A(320) * 180 * 8;
static_assert(page_size * pages == hits && page_size % 64 == 0 && page_size / 64 <= 65535);
struct Launch {
  A header, args;
  U page_size, pages;
};
static_assert(sizeof(Launch) == shaders::push::relight_args::gLaunch::size);
constexpr A bytes = A(hits) * words * 4;
static_assert(sizeof(abi::Raster) == shaders::push::view_retain::gScene::size);
static_assert(sizeof(abi::Raster) == shaders::push::view_retain_metal::gScene::size);
static_assert(sizeof(abi::Raster) == shaders::push::view_relight::gScene::size);
static_assert(words * (A(hits) + gpu::kBumpInFlight) < UINT32_MAX);

const FrameData& data(const void* f) {
  return *regions::FrameContext::from(f).producers.view;
}

// Sizing hint, never visibility evidence. Small stacks of short meshes
// need not retain a worst-case full-screen pool. Unknown bounds or dense
// meshes keep the full trial budget. The same guarded grant and refusal
// path applies regardless of the estimate.
A capacity(const SizeContext& c) {
  auto f = regions::FrameContext::from(c.frame).producers.view;
  const auto project = footprint(f);
  A n = 0;
  for (U j : f->view3d.translucent) {
    auto box = project(j, 0);
    if (!box) return hits;
    if (box->empty()) continue;
    const A area = A(box->x1 - box->x0) * (box->y1 - box->y0);
    const U triangles = f->mesh(j).index_count / 3;
    if (triangles > (hits - n) / area) return hits;
    n += triangles * area;
  }
  return std::max<A>(1, n);
}

Implementation retain(gpu::DeviceClass cls) {
  Implementation i;
  const bool apple = cls == gpu::DeviceClass::AppleTile;
  i.id = apple ? "capture.metal" : "capture";
  i.kind = form;
  i.classes = {cls};
  i.forms.main = form;
  auto& x = i.exec;
  x.modules = {apple ? shaders::view_retain_metal() : shaders::view_retain()};
  gpu::RenderPipelineDesc p;
  p.module = x.modules[0];
  p.vertex = "vsMesh";
  p.fragment = apple ? "fsBuildGated" : "fsBuild";
  p.label = i.id;
  p.samples = 4;
  p.depth = gpu::Format::Depth32Float;
  p.depthCompare = gpu::CompareOp::Always;
  p.depthWrite = false;
  x.pipelines.push_back(p);
  x.modules.push_back(shaders::relight_args());
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules.back(), "csRelightArgs", "trial.launch"});
  x.plan = [apple](auto, const auto&) {
    Fragment f;
    f.cpu = true;
    f.capacities = {"visibility"};
    const U extent = gpu::kTexDepthTarget | (apple ? U(gpu::kTexTransient) : 0u);
    using enum gpu::Memory;
    using enum gpu::SlotKind;
    constexpr U copy = gpu::kStageCopy;
    f.slots = {{"step", Bytes, Stream}, {"draws", Bytes, Stream}, {"initial", Bytes, Stream},
               {"extent", Texture, Scratch, gpu::Format::Depth32Float, extent, 4}, {"report", Bytes, Readback},
               {"commands", Bytes, Readback}};
    const auto header = SlotRef::output(Port::Main, 0);
    const auto heads = SlotRef::output(Port::Main, 2);
    f.passes = {
      {"heads", gpu::PassKind::Fill, 0, Axis::None, {{heads, Write, copy}}, {}, {}},
      {"initialize", gpu::PassKind::Copy, 0, Axis::None,
        {{SlotRef::own(2), Read, copy}, {header, Write, copy}}, {}, {}},
      {"capture", gpu::PassKind::Render, 0, Axis::None,
        {{SlotRef::own(0), Read, vf}, {SlotRef::own(1), Read, vf}, {header, ReadWrite, fr},
         {SlotRef::output(Port::Main, 1), Write, fr}, {SlotRef::own(3), Write, gpu::kStageDepthTarget}, {heads, ReadWrite, fr}},
        Cost{8'000'000, 0, {{"triangles", 20'000}}}, {}},
      {"launch", gpu::PassKind::Compute, 0, Axis::None,
        {{header, Read, cs}, {SlotRef::output(Port::Main, 3), Write, cs}}, Cost{32'000'000, 0, {}}, {}},
      {"check", gpu::PassKind::Copy, 0, Axis::None,
        {{header, Read, copy}, {SlotRef::own(4), Write, copy}}, {}, {}},
      {"commands", gpu::PassKind::Copy, 0, Axis::None,
        {{SlotRef::output(Port::Main, 3), Read, copy}, {SlotRef::own(5), Write, copy}}, {}, {}}};
    f.judged = {{"complete hit list", {4, 5}}};
    return f;
  };
  x.outputs = [](const SizeContext& c) {
    return std::vector<std::vector<A>>{{16, capacity(c) * words * 4, head_bytes, pages * 12}};
  };
  x.sizes = [](const SizeContext& c) {
    const auto& frame = data(c.frame);
    Sizes sizes;
    if ((c.slot_bytes_limit && c.slot_bytes_limit < bytes) || c.width != 320 || c.height != 180 ||
        frame.width != c.width || frame.height != c.height || frame.steps != 1 ||
        visibility(*frame.source) != c.nodes.front()->params.at(0).hash) {
      sizes.error = "visibility probe requires one unsplit 320x180 mesh view";
      return sizes;
    }
    sizes.slots = {sizeof(StepUniforms), frame.view3d.records.size() * sizeof(DrawRecord), 16, 0, 16, pages * 12};
    A triangles = 0;
    for (U j : frame.view3d.translucent) triangles += frame.mesh(j).index_count / 3;
    sizes.counts = {{"triangles", triangles, {}}};
    return sizes;
  };
  x.cpu = [](const CpuContext& c) {
    const auto& v = data(c.frame).view3d;
    const gpu::BumpCounterWords header{0, U(c.sizes.output_bytes[0][1] / 4)};
    std::memcpy(c.stream[0].data(), v.steps.data(), sizeof(StepUniforms));
    std::memcpy(c.stream[1].data(), v.records.data(), c.sizes.slots[1]);
    std::memcpy(c.stream[2].data(), &header, sizeof header);
    if (auto* counts = regions::CounterScope::current())
      counts->view_stream_bytes += sizeof(StepUniforms) + c.sizes.slots[1] + sizeof header;
  };
  x.record = [](RecordContext& c) {
    if (c.tmpl.name == "heads") { c.list.fill(c.pass, 0, head_bytes, 0); return; }
    if (c.tmpl.name == "launch") {
      auto* e = c.open();
      if (!e) return;
      const Launch cmd{e->address(0), e->address(1), page_size, pages};
      e->dispatch(c.pipelines[1], &cmd, sizeof cmd, 1);
      e->end();
      return;
    }
    if (c.tmpl.kind == gpu::PassKind::Copy) { c.list.copy(c.pass, 0, 0, c.tmpl.name == "commands" ? pages * 12 : 16); return; }
    const gpu::Attachment extent{.use = 4, .discard = true, .store = false};
    auto* e = c.list.render(c.pass, {&extent, 1});
    if (!e) return;
    abi::Raster push{};
    push.step = e->address(0);
    push.draws = e->address(1);
    push.counter = e->address(2);
    push.nodes = e->address(3);
    push.heads = e->address(5);
    e->bump({2, 0, U(c.sizes.output_bytes[0][1] / 4), words, 0, gpu::BumpForm::Guarded});
    const auto& frame = data(c.frame);
    for (U draw : frame.view3d.translucent) {
      const auto& mesh = frame.mesh(draw);
      const auto pin = mesh.entry->pin(c);
      if (!pin.ok()) return;
      push.vertices = pin.address;
      push.indices = pin.address + mesh.index_offset;
      push.draw = draw;
      push.double_sided = frame.view3d.double_sided[draw];
      e->draw(c.pipelines[0], &push, sizeof push, mesh.index_count);
      if (auto* work = regions::CounterScope::current()) {
        ++work->view_draws;
        work->view_triangles += mesh.index_count / 3;
      }
    }
    e->end();
  };
  x.judge = [](U, std::span<const std::span<const std::byte>> raw) {
    Judgement j;
    gpu::BumpCounterWords h{};
    if (raw.size() == 2 && raw[0].size() == sizeof h) std::memcpy(&h, raw[0].data(), sizeof h);
    if (!h.capacity || h.capacity > hits * words || h.capacity % words || h.rest() || h.used > h.capacity || h.used % words)
      j.overflowed(0, UINT64_MAX);  // never publish an incomplete capture
    // Validation only. A guard in the replay kernel would hide excessive
    // group counts from the pixel and allocation-report comparisons.
    std::array<U, pages * 3> args{};
    if (raw.size() == 2 && raw[1].size() == sizeof args) std::memcpy(args.data(), raw[1].data(), sizeof args);
    for (U k = 0; k < pages; ++k) {
      U n = std::clamp(h.used / words, k * page_size, (k + 1) * page_size) - k * page_size;
      if (args[k * 3] != (n + 63) / 64 || args[k * 3 + 1] != 1 || args[k * 3 + 2] != 1)
        j.overflowed(0, UINT64_MAX);
    }
    return j;
  };
  return i;
}

// Keep the view's native sort, tie-breaking, deep queues, resolve and picks.
// The empty opaque pass clears the original attachments; no raster draws.
Implementation replay(Implementation i) {
  i.kind = kind;
  i.forms.inputs = {{form}};
  auto& x = i.exec;
  x.modules.push_back(shaders::view_relight());
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules.back(), "csRelight", "trial.reshade"});
  x.plan = [base = x.plan](auto nodes, const PlanContext& pc) {
    auto f = base(nodes, pc);
    auto it = std::ranges::find(f.passes, "build", &PassTemplate::name);
    if (it == f.passes.end()) throw std::logic_error("build not found");
    auto use = [&](U k) { return UseTemplate{it->uses.at(k).slot, it->uses.at(k).access, cs}; };
    auto clear = std::ranges::find(f.passes, "clear heads", &PassTemplate::name);
    if (clear == f.passes.end()) throw std::logic_error("missing private heads");
    // The tail sorter uses these two planes as scratch after the shallow
    // pass. Copy the live prefix only, never lend it the frozen original.
    *clear = {"restore links", gpu::PassKind::Copy, 0, Axis::None,
              {{SlotRef::input(0, 0, 2), Read, gpu::kStageCopy},
               {it->uses.at(7).slot, Write, gpu::kStageCopy}}, {}, {}};
    auto nodes_out = use(9);
    nodes_out.accumulate = true;
    *it = {"reshade", gpu::PassKind::Compute, 0, Axis::Tile,
           {use(0), use(1), {SlotRef::input(0, 0, 0), Read, cs}, {SlotRef::input(0, 0, 1), Read, cs},
            use(8), nodes_out, {SlotRef::input(0, 0, 3), Read, gpu::kStageIndirect}},
           Cost{8'000'000, 0, {{"hit page", 30'000}}}, {}};
    return f;
  };
  x.sizes = [base = x.sizes](const SizeContext& c) {
    auto s = base(c);
    if (!s.error.empty()) return s;
    const auto& slots = c.fragment.slots;
    auto index = [&](const char* role) { return std::ranges::find(slots, role, &SlotTemplate::role) - slots.begin(); };
    if (s.slots.at(index("nodes")) < A(hits) * 32 || s.slots.at(index("heads")) < head_bytes ||
        (c.dispatch_limit && c.dispatch_limit < page_size / 64) || (c.slot_bytes_limit && c.slot_bytes_limit < bytes))
      s.error = "replay requires unsplit, full-sized node and head planes and a bounded indirect page";
    s.tiles = pages;
    s.counts.push_back({"hit page", page_size, {}});
    return s;
  };
  x.record = [base = x.record, shade = x.pipelines.size() - 1](RecordContext& c) {
    if (c.tmpl.name == "restore links") { c.list.copy(c.pass, 0, 0, head_bytes); return; }
    if (c.tmpl.name != "reshade") { base(c); return; }
    auto* e = c.open();
    if (!e) return;
    abi::Raster push{};
    auto addr = [&](U u) { return e->address(c.uses[u].front()); };
    push.step = addr(0);
    push.draws = addr(1);
    push.indices = addr(2);
    push.words = addr(3);
    push.draw = c.repetition * page_size;
    push.double_sided = push.draw + page_size;
    push.counter = addr(4);
    push.nodes = addr(5);
    e->dispatchIndirect(c.pipelines[shade], &push, sizeof push, c.uses[6].at(0), A(c.repetition) * 12);
    e->end();
  };
  return i;
}

// This pass belongs to the validation registry only: never charge its
// dense readback to a delivery or a timing comparison.
Implementation inspect_samples(Implementation i) {
  struct Inspect {
    A store, samples;
    U width, first_row, rows, capacity;
    A ow, s, edge;
  };
  static_assert(sizeof(Inspect) == shaders::push::inspect_samples::gInspect::size);
  auto& x = i.exec;
  x.modules.push_back(shaders::inspect_samples());
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules.back(), "csInspect", "trial.ordered_samples"});
  x.plan = [base = x.plan](auto nodes, const PlanContext& pc) {
    auto f = base(nodes, pc);
    const U index = U(f.slots.size());
    f.slots.push_back({"ordered samples", gpu::SlotKind::Bytes, gpu::Memory::Readback});
    f.passes.push_back({"inspect", gpu::PassKind::Compute, 0, Axis::None,
                        {{SlotRef::output(), Read, cs}, {SlotRef::own(index), Write, cs}},
                        Cost{8'000'000, 0, {{"pixels", 50'000}}}, CutAxis{"rows", 1, {}}});
    f.judged.at(0).readbacks.push_back(index);
    return f;
  };
  x.sizes = [base = x.sizes](const SizeContext& c) {
    auto s = base(c);
    s.slots.push_back(A(c.width) * c.height * 64);
    return s;
  };
  x.record = [base = x.record](RecordContext& c) {
    if (c.tmpl.name != "inspect") { base(c); return; }
    auto* e = c.open();
    if (!e) return;
    const auto& y = c.uses[0];
    Inspect p{e->address(y.at(4)), e->address(c.uses[1].front()), c.width, U(c.chunk.begin),
              U(c.chunk.end - c.chunk.begin), U(c.sizes.output_bytes[0][4] / 64),
              e->handle(y.at(0)), e->handle(y.at(1)), e->handle(y.at(2))};
    e->dispatch(c.pipelines.back(), &p, sizeof p, (p.width + 7) / 8, (p.rows + 7) / 8);
    e->end();
  };
  return i;
}
}  // namespace

void install(Registry& r) {
  std::string why;
  NodeKind capture;
  capture.id = form;
  capture.stage = Stage::Data;
  capture.params = {{"geometry", ParamType::Hash, 1, {}}};
  capture.output = fixed({Domain::Data, Structure::Records, Coverage::None, {}});
  capture.reuse = Reuse::Shared;
  if (!r.add_kind(capture, &why)) throw std::logic_error(why);
  auto shade = *r.kind("engine.view3d");
  shade.id = kind;
  PortDecl input;
  input.name = "hits";
  input.structure = Structure::Records;
  shade.inputs = {input};
  if (!r.add_kind(shade, &why)) throw std::logic_error(why);
  Component header, records;
  header.name = "count";
  records.name = "fragments";
  header.kind = records.kind = gpu::SlotKind::Bytes;
  header.record_bytes = 16;
  records.record_bytes = words * 4;
  Component heads, launch;
  heads.name = "links";
  launch.name = "dispatch";
  heads.kind = launch.kind = gpu::SlotKind::Bytes;
  heads.record_bytes = 4;
  launch.record_bytes = 12;
  if (!r.add_form({form, {header, records, heads, launch}, "exact"}, &why)) throw std::logic_error(why);
  auto source = r;
  register_view3d(source);
  for (const auto& item : source.implementations()) {
    if (item->kind != "engine.view3d") continue;
    auto cls = item->classes.at(0);
    for (auto i : {retain(cls), inspect_samples(*item), inspect_samples(replay(*item))}) {
      if (!r.add_implementation(i, &why) || !r.prefer(i.kind, cls, {i.id}, &why)) throw std::logic_error(why);
    }
  }
}

// Match build_today on the one-pose mesh fixture. Both paths use the
// same production composite, output and current-description pick mapping.
BuildResult build(const scene::FrameDescription& f, const RegistrySnapshot& r, const TodayRoots& roots) {
  GraphBuilder b(r);
  const auto geometry = b.add(form, {Value::of(visibility(f))});
  const auto lit = b.add(kind, {Value::of(f.view->hash), Value::of(f.scene3->hash), Value::u32(0)},
                         {{Input::of(geometry)}});
  if (f.overlay.size() != 1 || !f.overlay.front()->draws.empty() || roots.cache_write)
    throw std::invalid_argument("expected the bare 3D control");
  const auto picture = b.add("engine.composite", {Value::f32s(f.view->background), Value::f32s(f.view->frame_size)},
                             {{Input::of(lit)}, {Input::absent()}});
  b.picture(picture);
  for (auto o : roots.outputs) b.root(RootKind::Output, b.add(output_kind_id(o), {}, {{Input::of(picture)}}));
  if (roots.ids) b.root(RootKind::Ids, picture);
  return b.build();
}
}  // namespace palladion::render::view3d::relight
