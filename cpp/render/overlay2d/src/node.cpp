#include "palladion/render/overlay2d/node.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <stdexcept>
#include <string>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"
#include "palladion/shaders/pld_overlay2d_shaders.h"

namespace palladion::render::overlay2d {
namespace {

using namespace graph;
namespace layout = shaders::push::overlay2d_resolve;
namespace layout_ids = shaders::push::overlay2d_resolve_ids;

static_assert(layout::gR::size == sizeof(ResolvePush) && layout_ids::gR::size == sizeof(ResolvePush));
static_assert(layout::gR::offset::u == offsetof(ResolvePush, u) && layout::gR::offset::words == offsetof(ResolvePush, words) &&
              layout::gR::offset::paints == offsetof(ResolvePush, paints) &&
              layout::gR::offset::overlay == offsetof(ResolvePush, overlay) &&
              layout::gR::offset::ids == offsetof(ResolvePush, ids));
static_assert(layout_ids::gR::offset::ids == offsetof(ResolvePush, ids));

enum Use : std::uint32_t { kWords, kPaints, kMain, kIds };
// Within each set of pipelines: Fused's two entries (plain, ids); Separate's and Boundary's today's four.
enum Pipe : std::uint32_t { kFused = 0, kFusedIds = 1, kSimple = 0, kComplex = 1, kSimpleIds = 2, kComplexIds = 3 };

/// Where each set of pipelines starts in the implementation's list: the fused pair where any class's form is Fused,
/// then today's four where any is Separate or Boundary, then the test-only prefill.
struct PipeLayout {
  std::uint32_t fused = 0, four = 0, prefill = 0;
  bool has_fused = false, has_four = false;
};
PipeLayout pipe_layout(const Options& o, std::span<const gpu::DeviceClass> classes) {
  PipeLayout l;
  for (const gpu::DeviceClass c : classes) {
    const ResolveForm f = form_on(o, c);
    (f == ResolveForm::Fused ? l.has_fused : l.has_four) = true;
  }
  std::uint32_t at = 0;
  if (l.has_fused) l.fused = at, at += 2;
  if (l.has_four) l.four = at, at += 4;
  l.prefill = at;
  return l;
}
constexpr gpu::DeviceClass kClasses[] = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
constexpr std::uint64_t kRecordBytes = 16;

constexpr char kPrefillPass[] = "overlay2d.prefill";

Fragment plan(std::span<const NodeShape> shapes, const PlanContext& pc, const Options& o) {
  using enum gpu::Access;
  const ResolveForm form = form_on(o, pc.device_class);
  Fragment f;
  f.cpu = true;
  f.slots = {{"words", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"paints", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  std::optional<Cost> cost =
      declared_cost(o.costs.empty() ? cost_rows() : std::span<const CostRow>(o.costs), pc.device_class);
  // The form decides what a chunk records, whatever row prices it: Fused one dispatch, Separate up to two.
  if (cost) cost->dispatches = form_dispatches(form);
  // The Separate arm (a comparison, never swept at its two dispatches) prices Provisionally: a Calibrated row's figures
  // and ranges were measured on the fused form, so it takes the row's provisional terms (its own bound outside the
  // swept ranges) and drops the swept ranges, never declaring a Calibrated two.
  if (cost && form == ResolveForm::Separate && cost->provenance == Cost::Provenance::Calibrated) {
    if (cost->provisional) {
      cost->fixed = cost->provisional->fixed;
      cost->unit = cost->provisional->unit;
      cost->counts = cost->provisional->counts;
    }
    cost->provenance = Cost::Provenance::Provisional;
    cost->swept.clear();
    cost->swept_run.reset();
    cost->provisional.reset();
  }
  if (o.prefill && shapes.front().ids) {  // test-only: the ids texture written with a pattern before the resolve
    PassTemplate q;
    q.name = kPrefillPass;
    q.kind = gpu::PassKind::Compute;
    // Test-only, where the class declares the resolve's row: one dispatch writing every pixel once, so the fixed term
    // and a generous figure a texel (a 4K frame, 1.7 ms), none of the resolve's command terms.
    if (cost) q.cost = Cost{cost->fixed, {}, {{std::string(kTexels), Cost::Fs::fs(200'000)}}, 1};
    q.uses.push_back({SlotRef::output(Port::Ids), Write, gpu::kStageCompute});
    f.passes.push_back(std::move(q));
  }
  if (form == ResolveForm::Boundary) {
    // The boundary cut: a pass a list, the simple list's first. Together they write every pixel once (each wide tile is
    // in exactly one list, which sizes checks).
    //
    // The outputs' access: both passes declare Write, and the fragment declares them one complementary set over the
    // outputs (N3's Complement: the lowering makes the set's first emitted chunk the Write and every later chunk of the
    // set a ReadWrite, so a pass whose list is empty has no chunk and the other writes the outputs whole). Neither
    // kernel reads the outputs (each pixel is stored once, by the one list holding its tile); `disjoint` records that.
    const std::span<const CostRow> rows = o.costs.empty() ? cost_rows() : std::span<const CostRow>(o.costs);
    Complement set;
    set.slots.push_back(SlotRef::output(Port::Main));
    if (shapes.front().ids) set.slots.push_back(SlotRef::output(Port::Ids));
    set.disjoint = true;
    for (const bool complex : {false, true}) {
      PassTemplate p;
      p.name = complex ? kResolveComplexPass : kResolveSimplePass;
      p.kind = gpu::PassKind::Compute;
      p.cut = CutAxis{complex ? kComplexGroups : kSimpleGroups, 1, std::nullopt};  // one workgroup's tiles of its list
      p.cost = declared_list_cost(rows, pc.device_class, complex);
      if (p.cost) p.cost->dispatches = form_dispatches(form);
      p.uses.push_back({SlotRef::own(0), Read, gpu::kStageCompute});
      p.uses.push_back({SlotRef::own(1), Read, gpu::kStageCompute});
      for (const SlotRef& out : set.slots) p.uses.push_back({out, Write, gpu::kStageCompute});
      set.members.push_back(std::uint32_t(f.passes.size()));
      f.passes.push_back(std::move(p));
    }
    f.complements.push_back(std::move(set));
    return f;
  }
  PassTemplate p;
  p.name = kResolvePass;
  p.kind = gpu::PassKind::Compute;
  p.cut = CutAxis{kGroups, 1, std::nullopt};  // one workgroup's tiles, of either list
  p.cost = cost;
  p.uses.push_back({SlotRef::own(0), Read, gpu::kStageCompute});
  p.uses.push_back({SlotRef::own(1), Read, gpu::kStageCompute});
  p.uses.push_back({SlotRef::output(Port::Main), Write, gpu::kStageCompute});
  if (shapes.front().ids) p.uses.push_back({SlotRef::output(Port::Ids), Write, gpu::kStageCompute});
  f.passes.push_back(std::move(p));
  return f;
}

struct NodeValues {
  ir::Hash step;
  scene::Vec2 frame_size;
};
NodeValues values(const Node& n) { return {n.params[0].hash, {n.params[1].f[0], n.params[1].f[1]}}; }

const FrameData& frame_data(const regions::FrameContext& ctx) {
  if (!ctx.producers.overlay)
    throw std::invalid_argument("the frame context holds no overlay producer data (overlay2d::FrameData::make)");
  return *ctx.producers.overlay;
}

std::string too_large(const char* what, std::uint64_t needed, std::uint64_t limit) {
  return std::string("tier0: the ") + what + " needs " + std::to_string(needed) +
         " bytes as one buffer; the device binds at most " + std::to_string(limit);
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const regions::FrameContext& ctx = regions::FrameContext::from(c.frame);
    const NodeValues v = values(*c.nodes.front());
    const Section* sec = frame_data(ctx).build(v.step, v.frame_size, ctx);
    if (!sec) {
      s.error = "the frame has no overlay section of the node's hash";
      return s;
    }
    if (!sec->error.empty()) {
      s.error = sec->error;
      return s;
    }
    if (std::uint32_t(sec->strips.width) != c.width || std::uint32_t(sec->strips.height) != c.height) {
      s.error = "the overlay's strips are not at the node's raster";
      return s;
    }
    // The section's lists partition the raster's wide tiles (FrameData::build checks it before deriving the counts).
    if (sec->words > UINT32_MAX) {
      s.error = "tier0: a frame's strips exceed 2^32 words";
      return s;
    }
    const std::uint64_t product = std::uint64_t(c.width) * c.height * kRecordBytes;
    const std::uint64_t words = std::max<std::uint64_t>(4, sec->words * 4);
    const std::uint64_t paints = std::max<std::uint64_t>(sizeof(tier0::Paint), sec->paints * sizeof(tier0::Paint));
    // Record indices are uint32 in the shader: at most 2^32 records whatever the device binds (gpu_resolve.cpp).
    const std::uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    const std::uint64_t product_limit = std::min(limit, kRecordBytes << 32);
    if (product > product_limit) s.error = too_large("overlay", product, product_limit);
    else if (words > limit) s.error = too_large("strip words", words, limit);
    else if (paints > limit) s.error = too_large("paints", paints, limit);
    if (!s.error.empty()) return s;
    s.slots = {words, paints};
    // The fragment bounds walk every complex pixel's masks: counted only where a pass of the plan prices them (the
    // boundary cut's complex row), else they read 0 and the frame pays nothing for them.
    const bool bounds = std::any_of(c.fragment.passes.begin(), c.fragment.passes.end(),
                                    [](const PassTemplate& t) { return t.cost && prices_fragment_bounds(*t.cost); });
    if (bounds) {
      Work w = sec->work;
      add_fragment_bounds(sec->strips, w);
      s.counts = counts(w);
    } else {
      s.counts = counts(sec->work);
    }
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

void cpu(const CpuContext& c) {
  const regions::FrameContext& ctx = regions::FrameContext::from(c.frame);
  const Section* sec = frame_data(ctx).find(values(*c.nodes.front()).step);
  if (!sec || !sec->error.empty()) throw std::logic_error("overlay2d: CPU work on a section that was not sized");
  auto* words = reinterpret_cast<std::uint32_t*>(c.stream[0].data());
  auto* paints = reinterpret_cast<tier0::Paint*>(c.stream[1].data());
  pack(*sec, {words, c.stream[0].size() / sizeof(std::uint32_t)}, {paints, c.stream[1].size() / sizeof(tier0::Paint)});
  if (auto* counts = regions::CounterScope::current())  // the bytes written, not the regions' size
    counts->overlay_stream_bytes += sec->words * sizeof(std::uint32_t) + sec->paints * sizeof(tier0::Paint);
}

void record(RecordContext& c, const Options& o, const PipeLayout& l) {
  const ResolveForm form = form_on(o, c.device.deviceClass());
  if (c.tmpl.name == kPrefillPass) {
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    PrefillPush q{c.width, c.height, o.prefill_pattern, 0, e->handle(c.uses[0][0])};
    e->dispatch(c.pipelines[l.prefill], &q, sizeof q, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
    return;
  }
  const regions::FrameContext& ctx = regions::FrameContext::from(c.frame);
  const Section* sec = frame_data(ctx).find(values(*c.nodes.front()).step);
  if (!sec || !sec->error.empty()) throw std::logic_error("overlay2d: a record of a section that was not sized");
  if (c.uses[kMain].size() != 1) throw std::logic_error("overlay2d: its product is one slot (sizes refuses a split)");
  const bool ids = c.uses.size() > kIds && !c.uses[kIds].empty();
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  ResolvePush p{};
  p.u = sec->uniforms;
  p.words = e->address(c.uses[kWords][0]);
  p.paints = e->address(c.uses[kPaints][0]);
  p.overlay = e->address(c.uses[kMain][0]);
  if (ids) p.ids = e->handle(c.uses[kIds][0]);
  // The chunk the lowering handed this pass, in groups of both lists (uncut: all of them), as each list's tiles in it.
  const std::vector<ListRange> ranges = chunk_ranges(sec->work, c.chunk.begin, c.chunk.end);
  const auto said = [&](bool complex, const ResolvePush& q, const Grid& g) {
    if (o.observe) o.observe(Options::Dispatched{form, complex, c.pass, c.chunk, q, g.x, g.y});
  };
  if (form == ResolveForm::Fused) {
    // One dispatch: the chunk's simple groups, then its complex groups, on the compact grid (fused_grid); the fused entry
    // takes a workgroup's body by its flattened index against the simple groups and hands it its group on today's grid
    // (bind.py's FUSED), so each list's push fields are exactly what its own dispatch would push, and a list the chunk
    // does not reach pushes none.
    ResolvePush q = p;
    q.u.simple_n = 0;
    q.u.complex_n = 0;
    std::uint64_t groups = 0;
    for (const ListRange& r : ranges) {
      (r.complex ? q.u.complex_base : q.u.simple_base) = (r.complex ? p.u.complex_base : p.u.simple_base) + r.first;
      (r.complex ? q.u.complex_n : q.u.simple_n) = r.count;
      const std::uint64_t tpg = std::max<std::uint32_t>(sec->work.tiles_per_group, 1);
      groups += (std::uint64_t(r.count) + tpg - 1) / tpg;
    }
    if (groups > std::uint64_t(65535) * 65535) throw std::logic_error("overlay2d: a chunk past one dispatch's grid");
    if (groups) {
      const Grid g = fused_grid(groups);
      said(false, q, g);
      e->dispatch(c.pipelines[l.fused + (ids ? kFusedIds : kFused)], &q, sizeof q, g.x, g.y);
    }
  } else if (form == ResolveForm::Boundary) {
    // The boundary cut: this pass's list alone, the chunk's groups of it as its tiles, one dispatch on today's grid (an
    // empty list's pass has no chunk: the complementary set's lowering emits none).
    const bool complex = c.tmpl.name == kResolveComplexPass;
    if (const std::optional<ListRange> r = list_chunk(sec->work, complex, c.chunk.begin, c.chunk.end)) {
      gpu::Pipeline* pipe = c.pipelines[l.four + (ids ? (complex ? kComplexIds : kSimpleIds) : (complex ? kComplex : kSimple))];
      // As Separate pushes it: the other list's fields as the step's (the entry reads its own list's alone).
      ResolvePush q = p;
      (complex ? q.u.complex_base : q.u.simple_base) = (complex ? p.u.complex_base : p.u.simple_base) + r->first;
      (complex ? q.u.complex_n : q.u.simple_n) = r->count;
      const Grid g = grid(r->count, sec->work.tiles_per_group);
      said(complex, q, g);
      e->dispatch(pipe, &q, sizeof q, g.x, g.y);
    }
  } else {
    // Today's form: a dispatch per list the chunk reaches, over that list's tiles in it, each on today's grid (a list past
    // 65,535 groups is one dispatch's second grid row), so a chunk records one or two dispatches.
    for (const ListRange& r : ranges) {
      gpu::Pipeline* pipe = c.pipelines[l.four + (ids ? (r.complex ? kComplexIds : kSimpleIds) : (r.complex ? kComplex : kSimple))];
      ResolvePush q = p;
      if (r.complex) {
        q.u.complex_base = p.u.complex_base + r.first;
        q.u.complex_n = r.count;
      } else {
        q.u.simple_base = p.u.simple_base + r.first;
        q.u.simple_n = r.count;
      }
      const Grid g = grid(r.count, sec->work.tiles_per_group);
      said(r.complex, q, g);
      e->dispatch(pipe, &q, sizeof q, g.x, g.y);
    }
  }
  e->end();
}

}  // namespace

void ensure_overlay_form(Registry& r) {
  Component overlay;
  overlay.name = "overlay";
  overlay.kind = gpu::SlotKind::Bytes;
  overlay.record_bytes = 16;
  const Form f{regions::kOverlay, {overlay}, "roundHalf"};
  if (const Form* have = r.form(regions::kOverlay)) {
    if (!(*have == f)) throw std::logic_error("overlay2d: the registry's motion.overlay.v1 is not the composite's");
    return;
  }
  std::string error;
  if (!r.add_form(f, &error)) throw std::logic_error(error);
}

void register_overlay2d(Registry& r, const Options& o) {
  ensure_overlay_form(r);
  Implementation i;
  i.kind = kKind;
  i.id = o.id;
  i.group = kGroup;
  i.classes = {std::begin(kClasses), std::end(kClasses)};
  i.forms = {regions::kOverlay, graph::kIds, {}};
  const auto plain = o.plain ? o.plain : shaders::overlay2d_resolve();
  const auto with_ids = o.ids ? o.ids : shaders::overlay2d_resolve_ids();
  i.exec.modules = {plain, with_ids};
  // Every class's form's pipelines, once each (pipe_layout's order): today, with Fused on both, the fused pair alone.
  const PipeLayout l = pipe_layout(o, kClasses);
  if (l.has_fused) {
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{plain, "resolve_fused", "overlay2d.resolve_fused"});
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{with_ids, "resolve_fused_entity", "overlay2d.resolve_fused_ids"});
  }
  if (l.has_four)
    for (const gpu::ComputePipelineDesc& d :
         {gpu::ComputePipelineDesc{plain, "resolve_simple", "overlay2d.resolve_simple"},
          gpu::ComputePipelineDesc{plain, "resolve_complex", "overlay2d.resolve_complex"},
          gpu::ComputePipelineDesc{with_ids, "resolve_simple_entity", "overlay2d.resolve_simple_ids"},
          gpu::ComputePipelineDesc{with_ids, "resolve_complex_entity", "overlay2d.resolve_complex_ids"}})
      i.exec.pipelines.push_back(d);
  if (o.prefill) {
    i.exec.modules.push_back(o.prefill);
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{o.prefill, "prefill_ids", "overlay2d.prefill_ids"});
  }
  i.exec.plan = [o](std::span<const NodeShape> shapes, const PlanContext& pc) { return plan(shapes, pc, o); };
  i.exec.sizes = sizes;
  i.exec.cpu = cpu;
  i.exec.record = [o, l](RecordContext& c) { record(c, o, l); };
  std::string error;
  if (!r.add_implementation(i, &error)) throw std::logic_error(error);
  if (o.line)
    for (gpu::DeviceClass cls : i.classes)
      if (!r.prefer(kKind, cls, {kGroup}, &error)) throw std::logic_error(error);
}

}  // namespace palladion::render::overlay2d
