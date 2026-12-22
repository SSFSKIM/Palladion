#include "palladion/render/loop/fused_outputs.h"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string>

#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/shaders/pld_loop_fused_shaders.h"

namespace palladion::render::loop {
namespace {

using namespace graph;
namespace step = regions::composite_step;
using U = std::uint32_t;

// The pushed blocks as record writes them, against the shader tool's layout.
namespace bytes_push = shaders::push::fused_bytes;
namespace planes_push = shaders::push::fused_planes;
static_assert(sizeof(abi::FusedBytes) == bytes_push::g::size && sizeof(abi::FusedBytes) <= gpu::kPushBytes);
static_assert(offsetof(abi::FusedBytes, tables) == bytes_push::g::offset::tables);
static_assert(offsetof(abi::FusedBytes, samples) == bytes_push::g::offset::samples);
static_assert(offsetof(abi::FusedBytes, overlay) == bytes_push::g::offset::overlay);
static_assert(offsetof(abi::FusedBytes, rows) == bytes_push::g::offset::rows);
static_assert(offsetof(abi::FusedBytes, extent) == bytes_push::g::offset::extent);
static_assert(offsetof(abi::FusedBytes, chunk) == bytes_push::g::offset::chunk);
static_assert(offsetof(abi::FusedBytes, stride) == bytes_push::g::offset::stride);
static_assert(offsetof(abi::FusedBytes, flags) == bytes_push::g::offset::flags);
static_assert(offsetof(abi::FusedBytes, records) == bytes_push::g::offset::records);
static_assert(offsetof(abi::FusedBytes, ow) == bytes_push::g::offset::ow);
static_assert(offsetof(abi::FusedBytes, s) == bytes_push::g::offset::s);
static_assert(offsetof(abi::FusedBytes, edge) == bytes_push::g::offset::edge);
static_assert(sizeof(abi::FusedPlanes) == planes_push::g::size && sizeof(abi::FusedPlanes) <= gpu::kPushBytes);
static_assert(offsetof(abi::FusedPlanes, samples) == planes_push::g::offset::samples);
static_assert(offsetof(abi::FusedPlanes, rows) == planes_push::g::offset::rows);
static_assert(offsetof(abi::FusedPlanes, overlay) == planes_push::g::offset::overlay);
static_assert(offsetof(abi::FusedPlanes, extent) == planes_push::g::offset::extent);
static_assert(offsetof(abi::FusedPlanes, chunk) == planes_push::g::offset::chunk);
static_assert(offsetof(abi::FusedPlanes, flags) == planes_push::g::offset::flags);
static_assert(offsetof(abi::FusedPlanes, records) == planes_push::g::offset::records);
static_assert(offsetof(abi::FusedPlanes, ow) == planes_push::g::offset::ow);
static_assert(offsetof(abi::FusedPlanes, s) == planes_push::g::offset::s);
static_assert(offsetof(abi::FusedPlanes, edge) == planes_push::g::offset::edge);
static_assert(offsetof(abi::FusedPlanes, luma) == planes_push::g::offset::luma);
static_assert(offsetof(abi::FusedPlanes, chroma) == planes_push::g::offset::chroma);

constexpr U groups(std::uint64_t n, U size) { return U((n + size - 1) / size); }
// Rows of whole words: a 4x2 block then composes each of its texels once.
constexpr bool whole_words(U even_width) { return even_width % 4 == 0; }

Fragment plan(OutputKind k, const PlanContext& pc) {
  PassTemplate p;
  p.name = fused_output(k);
  p.uses = step::uses(0);
  const auto write = [&](U component) {
    p.uses.push_back({SlotRef::output(Port::Main, component, 1), gpu::Access::Write, gpu::kStageCompute});
  };
  if (k == OutputKind::Surface) write(0), write(1);
  else write(SlotRef::kAll);
  p.cost = fused_output_cost(k, pc.device_class);
  p.cut = CutAxis{output_axis(k), 1, std::nullopt};
  Fragment f;
  f.cpu = true;
  f.slots = {step::tables()};
  f.passes.push_back(std::move(p));
  return f;
}

Sizes sizes(OutputKind k, const SizeContext& c) {
  Sizes s = step::sizes(c);
  if (!s.error.empty()) return s;
  if (!c.width || !c.height || std::max(c.width, c.height) > abi::kMostHalf) {
    s.error = std::string(fused_output(k)) + " of a picture of " + std::to_string(c.width) + "x" + std::to_string(c.height);
    return s;
  }
  if (k == OutputKind::Rgba8) {
    s.counts = {{kRowsAxis, c.height, 1}, {kComposedCount, std::uint64_t(c.width) * c.height, c.width}};
  } else {
    const Extent e = even_extent(c.width, c.height);
    // Outside whole words a texel is composed for its luma word and again for its CbCr word, and a CbCr word that
    // straddles two rows composes the next row's first 2x2 (outputs.cpp counts the same).
    const bool twice = k == OutputKind::Nv12 && !whole_words(e.width);
    const std::uint64_t pair = (twice ? 4ull : 2ull) * e.width;
    s.counts = {{kPairsAxis, e.height / 2, 1}, {kComposedCount, pair * (e.height / 2), pair + (twice && e.height > 2 ? 4 : 0)}};
  }
  const std::uint64_t bytes = k == OutputKind::Rgba8 ? rgba8_bytes(c.width, c.height) : k == OutputKind::Nv12 ? nv12_bytes(c.width, c.height) : 0;
  if (c.slot_bytes_limit && bytes > c.slot_bytes_limit)
    s.error = std::string(fused_output(k)) + " needs one contiguous slot of " + std::to_string(bytes) + " bytes, past the slot limit";
  return s;
}

void record(OutputKind k, RecordContext& c) {
  for (const auto& use : c.uses)
    if (use.size() > 1) throw std::runtime_error(std::string(fused_output(k)) + " received a split product");
  auto* e = c.open();
  if (!e) return;
  const U begin = U(c.chunk.begin), units = U(c.chunk.end - c.chunk.begin);
  if (!units) {
    e->end();
    return;
  }
  const step::Inputs in = step::inputs(c, *e);
  const Extent x = even_extent(c.width, c.height);
  const U extent = abi::halves(c.width, c.height), chunk = abi::halves(begin, units);
  const abi::Rows rows = abi::video_rows_block();
  if (k == OutputKind::Surface) {
    const abi::FusedPlanes p{in.tables, in.samples, rows, in.overlay, extent, chunk, in.flags, in.records, in.ow, in.s, in.edge,
                             e->handle(c.uses[step::kUses][0]), e->handle(c.uses[step::kUses + 1][0])};
    e->dispatch(c.pipelines[0], &p, sizeof p, groups(x.width / 2, abi::kFusedPlanesGroup[0]), groups(units, abi::kFusedPlanesGroup[1]));
  } else {
    const abi::FusedBytes p{e->address(c.uses[step::kUses][0]), in.tables, in.samples, in.overlay, rows, extent, chunk,
                            x.width / 4, in.flags, in.records, 0, in.ow, in.s, in.edge};
    const bool words = k == OutputKind::Nv12 && !whole_words(x.width);
    const auto& group = k == OutputKind::Rgba8 ? abi::kFusedRgba8Group : words ? abi::kFusedWordsGroup : abi::kFusedBlocksGroup;
    const std::uint64_t threads = k == OutputKind::Rgba8 ? c.width : words ? nv12_threads(x.width) : x.width / 4;
    e->dispatch(c.pipelines[words ? 1 : 0], &p, sizeof p, groups(threads, group[0]), groups(units, group[1]));
  }
  e->end();
}

}  // namespace

const char* fused_output(OutputKind k) {
  switch (k) {
    case OutputKind::Rgba8: return "loop.fused.rgba8";
    case OutputKind::Nv12: return "loop.fused.nv12";
    case OutputKind::Surface: return "loop.fused.surface";
  }
  return "?";
}

// Provisional: the sum of the two passes it replaces, each a texel, so it is never below what either would be charged.
Cost fused_output_cost(OutputKind k, gpu::DeviceClass c) {
  Cost cost = output_cost(k, c);
  cost.counts = {{kComposedCount, Cost::Fs::fs(cost.counts.front().price.value() + step::price(c).value())}};
  return cost;
}

FusedForm fused_output_of(OutputKind k) {
  FusedForm f;
  f.id = fused_output(k);
  f.chain = {{"engine.composite", "motion.composite", 0, 1}, {output_kind_id(k), output_implementation(k), 0, 0}};
  f.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  const auto module = k == OutputKind::Surface ? shaders::fused_planes() : shaders::fused_bytes();
  f.exec.modules = {module};
  const char* entry = k == OutputKind::Rgba8 ? "csFusedRgba8" : k == OutputKind::Nv12 ? "csFusedBlocks" : "csFusedPlanes";
  f.exec.pipelines = {gpu::ComputePipelineDesc{module, entry, f.id}};
  if (k == OutputKind::Nv12) f.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, "csFusedWords", f.id + ".words"});
  f.exec.plan = [k](std::span<const NodeShape>, const PlanContext& pc) { return plan(k, pc); };
  f.exec.sizes = [k](const SizeContext& c) { return sizes(k, c); };
  f.exec.cpu = [](const CpuContext& c) { step::upload(c, 0); };
  f.exec.record = [k](RecordContext& c) { record(k, c); };
  return f;
}

void register_fused_outputs(Registry& r) {
  std::string error;
  for (OutputKind k : {OutputKind::Rgba8, OutputKind::Nv12, OutputKind::Surface})
    if (!r.add_fused(fused_output_of(k), &error)) throw std::logic_error("register_fused_outputs: " + error);
}

}  // namespace palladion::render::loop
