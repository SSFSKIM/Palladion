#include "palladion/render/overlay2d/node.h"

#include <cstddef>
#include <stdexcept>
#include <string>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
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
enum Pipe : std::uint32_t { kSimple, kComplex, kSimpleIds, kComplexIds, kPrefill };
constexpr std::uint64_t kRecordBytes = 16;

constexpr char kPrefillPass[] = "overlay2d.prefill";

Fragment plan(std::span<const NodeShape> shapes, const PlanContext&, const Options& o) {
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  f.slots = {{"words", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"paints", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  if (o.prefill && shapes.front().ids) {  // test-only: the ids texture written with a pattern before the resolve
    PassTemplate q;
    q.name = kPrefillPass;
    q.kind = gpu::PassKind::Compute;
    q.uses.push_back({SlotRef::output(Port::Ids), Write, gpu::kStageCompute});
    f.passes.push_back(std::move(q));
  }
  PassTemplate p;
  p.name = "overlay2d.resolve";
  p.kind = gpu::PassKind::Compute;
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

Sizes sizes(const SizeContext& c, const Options& o) {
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
    for (bool complex : {false, true}) {
      const CutPlan cp = cut(complex ? sec->work.complex : sec->work.simple, sec->work.tiles_per_group, o.cut,
                             o.coefficients, complex, o.bound_ns);
      if (!cp.error.empty()) {
        s.error = cp.error;
        return s;
      }
    }
    s.slots = {words, paints};
    s.outputs = {{product}};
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
}

void record(RecordContext& c, const Options& o) {
  if (c.tmpl.name == kPrefillPass) {
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    PrefillPush q{c.width, c.height, o.prefill_pattern, 0, e->handle(c.uses[0][0])};
    e->dispatch(c.pipelines[kPrefill], &q, sizeof q, (c.width + 7) / 8, (c.height + 7) / 8);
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
  for (const Dispatch& dp : dispatches(*sec, o)) {
    gpu::Pipeline* pipe = c.pipelines[ids ? (dp.complex ? kComplexIds : kSimpleIds) : (dp.complex ? kComplex : kSimple)];
    ResolvePush q = p;
    if (dp.complex) {
      q.u.complex_base = p.u.complex_base + dp.range.first;
      q.u.complex_n = dp.range.count;
    } else {
      q.u.simple_base = p.u.simple_base + dp.range.first;
      q.u.simple_n = dp.range.count;
    }
    if (o.observe) o.observe(dp.complex, q, dp.grid.x, dp.grid.y);
    e->dispatch(pipe, &q, sizeof q, dp.grid.x, dp.grid.y);
  }
  e->end();
}

}  // namespace

std::vector<Dispatch> dispatches(const Section& sec, const Options& o, std::string* error) {
  std::vector<Dispatch> out;
  const std::uint32_t tpg = sec.work.tiles_per_group;
  for (bool complex : {false, true}) {
    const CutPlan cp = cut(complex ? sec.work.complex : sec.work.simple, tpg, o.cut, o.coefficients, complex, o.bound_ns);
    if (!cp.error.empty()) {
      if (error) *error = cp.error;
      return {};
    }
    for (const Range& r : cp.ranges) out.push_back({complex, r, grid(r.count, tpg)});
  }
  return out;
}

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
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {regions::kOverlay, graph::kIds, {}};
  const auto plain = o.plain ? o.plain : shaders::overlay2d_resolve();
  const auto with_ids = o.ids ? o.ids : shaders::overlay2d_resolve_ids();
  i.exec.modules = {plain, with_ids};
  i.exec.pipelines = {gpu::ComputePipelineDesc{plain, "resolve_simple", "overlay2d.resolve_simple"},
                      gpu::ComputePipelineDesc{plain, "resolve_complex", "overlay2d.resolve_complex"},
                      gpu::ComputePipelineDesc{with_ids, "resolve_simple_entity", "overlay2d.resolve_simple_ids"},
                      gpu::ComputePipelineDesc{with_ids, "resolve_complex_entity", "overlay2d.resolve_complex_ids"}};
  if (o.prefill) {
    i.exec.modules.push_back(o.prefill);
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{o.prefill, "prefill_ids", "overlay2d.prefill_ids"});
  }
  i.exec.plan = [o](std::span<const NodeShape> shapes, const PlanContext& pc) { return plan(shapes, pc, o); };
  i.exec.sizes = [o](const SizeContext& c) { return sizes(c, o); };
  i.exec.cpu = cpu;
  i.exec.record = [o](RecordContext& c) { record(c, o); };
  std::string error;
  if (!r.add_implementation(i, &error)) throw std::logic_error(error);
  if (o.line)
    for (gpu::DeviceClass cls : i.classes)
      if (!r.prefer(kKind, cls, {kGroup}, &error)) throw std::logic_error(error);
}

}  // namespace palladion::render::overlay2d
