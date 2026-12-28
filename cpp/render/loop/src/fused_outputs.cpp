#include "palladion/render/loop/fused_outputs.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/render/loop/fused_pass.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_loop_fused_shaders.h"
#include "palladion/shaders/pld_loop_trial_shaders.h"
#include "trial_out.h"

namespace palladion::render::loop {
namespace {

using namespace graph;
namespace step = regions::composite_step;
using U = std::uint32_t;

// The pushed blocks as record writes them, against the shader tool's layout.
namespace bytes_push = shaders::push::fused_bytes;
namespace planes_push = shaders::push::fused_planes;
static_assert(sizeof(abi::FusedBytes) == bytes_push::g::size && sizeof(abi::FusedBytes) <= gpu::kPushBytes);
static_assert(shaders::push::fused_squares::g::size == bytes_push::g::size);
static_assert(offsetof(abi::FusedBytes, tables) == bytes_push::g::offset::tables);
static_assert(offsetof(abi::FusedBytes, samples) == bytes_push::g::offset::samples);
static_assert(offsetof(abi::FusedBytes, overlay) == bytes_push::g::offset::overlay);
static_assert(offsetof(abi::FusedBytes, rows) == bytes_push::g::offset::yRow);
static_assert(offsetof(abi::FusedBytes, rows) + offsetof(abi::FusedRows, cb) == bytes_push::g::offset::chromaRows);
static_assert(offsetof(abi::FusedBytes, overlay_tiles) == bytes_push::g::offset::overlayTiles);
static_assert(offsetof(abi::FusedBytes, extent) == bytes_push::g::offset::extent);
static_assert(offsetof(abi::FusedBytes, chunk) == bytes_push::g::offset::chunk);
static_assert(offsetof(abi::FusedBytes, flags) == bytes_push::g::offset::flags);
static_assert(offsetof(abi::FusedBytes, records) == bytes_push::g::offset::records);
static_assert(offsetof(abi::FusedBytes, cells) == bytes_push::g::offset::cells);
static_assert(offsetof(abi::FusedBytes, ow) == bytes_push::g::offset::ow);
static_assert(offsetof(abi::FusedBytes, s) == bytes_push::g::offset::s);
static_assert(offsetof(abi::FusedBytes, edge) == bytes_push::g::offset::edge);
static_assert(sizeof(abi::FusedPlanes) == planes_push::g::size && sizeof(abi::FusedPlanes) <= gpu::kPushBytes);
static_assert(offsetof(abi::FusedPlanes, samples) == planes_push::g::offset::samples);
static_assert(offsetof(abi::FusedPlanes, rows) == planes_push::g::offset::yRow);
static_assert(offsetof(abi::FusedPlanes, rows) + offsetof(abi::FusedRows, cb) == planes_push::g::offset::chromaRows);
static_assert(offsetof(abi::FusedPlanes, cells) == planes_push::g::offset::cells);
static_assert(offsetof(abi::FusedPlanes, overlay_tiles) == planes_push::g::offset::overlayTiles);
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

// The same blocks where the view's raster is read in its place: `ow` is then its four samples.
static_assert(sizeof(abi::FusedBytes) == shaders::push::raster_bytes::g::size);
static_assert(offsetof(abi::FusedBytes, overlay) == shaders::push::raster_bytes::g::offset::overlay);
static_assert(offsetof(abi::FusedBytes, flags) == shaders::push::raster_bytes::g::offset::flags);
static_assert(offsetof(abi::FusedBytes, ow) == shaders::push::raster_bytes::g::offset::ow);
static_assert(sizeof(abi::FusedPlanes) == shaders::push::raster_planes::g::size);
static_assert(offsetof(abi::FusedPlanes, overlay) == shaders::push::raster_planes::g::offset::overlay);
static_assert(offsetof(abi::FusedPlanes, flags) == shaders::push::raster_planes::g::offset::flags);
static_assert(offsetof(abi::FusedPlanes, ow) == shaders::push::raster_planes::g::offset::ow);
static_assert(offsetof(abi::FusedPlanes, chroma) == shaders::push::raster_planes::g::offset::chroma);

constexpr U groups(std::uint64_t n, U size) { return U((n + size - 1) / size); }
// Rows of whole words: a 4x2 block then composes each of its texels once.
constexpr bool whole_words(U even_width) { return even_width % 4 == 0; }

// The host byte forms' pipelines after the narrow kernel's. The linear plane is Vulkan's alone and has just its wide one.
// That has one in squares more, for a stored view.
enum : U { kWide = 1, kWords = 2, kSquares = 1 };

std::uint64_t product_bytes(FusedOutput o, U width, U height) {
  switch (o) {
    case FusedOutput::Rgba8: return rgba8_bytes(width, height);
    case FusedOutput::Nv12: return nv12_bytes(width, height);
    case FusedOutput::Linear:
    case FusedOutput::Linear10:
    case FusedOutput::LinearWide: return linear_surface_bytes(width, height, bits_of(o));
    case FusedOutput::Planes:
    case FusedOutput::Planes10:
    case FusedOutput::PlanesWide: break;
  }
  return 0;  // textures
}

using fused_pass::Backdrop;
template <class N>
Backdrop backdrop_of(FusedOutput o, const N& composite) {  // a Node or its NodeShape
  if (!linear(o) || wide(o)) return Backdrop::Read;
  const auto& view = composite.inputs[0].at(0);
  return view.from != decltype(view.from)::Absent ? Backdrop::Stored : Backdrop::Read;
}

Fragment plan(FusedOutput o, const NodeShape& composite, const PlanContext& pc) {
  Fragment f;
  f.cpu = true;
  f.slots = {step::tables()};
  const Backdrop from = backdrop_of(o, composite);
  f.passes.push_back(fused_pass::pass(o, pc.device_class, step::uses(0, composite), 1, from));
  fused_pass::tell_rows(o, f, from);
  return f;
}

Sizes sizes(FusedOutput o, const SizeContext& c) {
  Sizes s = step::sizes(c);
  if (s.error.empty()) s.error = fused_pass::refusal(o, c);
  if (s.error.empty()) {
    s.counts = fused_pass::counts(o, c.frame, c.width, c.height);
    s.slots[0] += fused_pass::block_bytes(o, c.frame);
    if (const auto* of = fused_pass::cells(o, backdrop_of(o, *c.nodes.front())))
      s.slots.push_back(row_cells_bytes(*of, c.width, c.height));
  }
  return s;
}

}  // namespace

namespace fused_pass {

ir::OutputTransform output_of(FusedOutput o, const void* frame) {
  return wide(o) ? static_cast<const regions::CompositeFrame*>(frame)->output() : ir::OutputTransform::Srgb;
}

std::uint64_t block_bytes(FusedOutput o, const void* frame) { return wide(o) ? output_block(output_of(o, frame)).size_bytes() : 0; }

void upload(FusedOutput o, const CpuContext& c, U slot) {
  const std::uint64_t spare = block_bytes(o, c.frame);
  step::upload(c, slot, spare);
  if (!spare) return;
  const auto block = output_block(output_of(o, c.frame));
  const std::uint64_t at = c.sizes.slots[slot] - spare;
  const U first = U(at / sizeof(float));  // fused_picture.slang, outputBlock
  std::memcpy(c.stream[slot].data() + 3 * sizeof(float), &first, sizeof first);
  std::memcpy(c.stream[slot].data() + at, block.data(), spare);
}

std::shared_ptr<const gpu::ShaderModule> raster_module(FusedOutput o) {
  return planar(o) ? shaders::raster_planes() : shaders::raster_bytes();
}

std::vector<gpu::ComputePipelineDesc> pipelines(FusedOutput o, const std::shared_ptr<const gpu::ShaderModule>& module,
                                                const std::string& id, Backdrop backdrop) {
  if (backdrop == Backdrop::Shaded) {
    if (o == FusedOutput::Rgba8) return {{module, "csFusedRgba32", id}};
    if (planar(o)) return {{module, wide(o) ? "csFusedPlanesWide" : bits_of(o) == 10 ? "csFusedPlanes10" : "csFusedPlanes", id}};
    if (o == FusedOutput::Nv12) return {{module, "csFusedBlocks32", id}, {module, "csFusedWords", id + ".words"}};
    return {{module, wide(o) ? "csShadedBlocksWide" : bits_of(o) == 10 ? "csShadedBlocks10" : "csShadedBlocks", id}};
  }
  const char* entry = o == FusedOutput::Rgba8    ? "csFusedRgba8"
                      : o == FusedOutput::Planes ? "csFusedPlanes"
                      : o == FusedOutput::Linear ? "csFusedBlocks32"
                      : o == FusedOutput::Planes10 ? "csFusedPlanes10"
                      : o == FusedOutput::Linear10 ? "csFusedBlocks10"
                      : o == FusedOutput::PlanesWide ? "csFusedPlanesWide"
                      : o == FusedOutput::LinearWide ? "csFusedBlocksWide"
                                                   : "csFusedBlocks";
  std::vector<gpu::ComputePipelineDesc> out{{module, entry, id}};
  if (o == FusedOutput::Rgba8 || o == FusedOutput::Nv12)
    out.push_back({module, o == FusedOutput::Rgba8 ? "csFusedRgba32" : "csFusedBlocks32", id + ".wide"});
  if (o == FusedOutput::Nv12) out.push_back({module, "csFusedWords", id + ".words"});
  return out;
}

const RowCells* cells(FusedOutput o, Backdrop b) {
  static_assert(kSquareCells.width == abi::kShadedSquare && kSquareCells.height == abi::kShadedSquare);
  if (planar(o)) return &kPlaneCells;
  if (!linear(o)) return nullptr;
  return b == Backdrop::Read ? &kWideCells : &kSquareCells;
}

PassTemplate pass(FusedOutput o, gpu::DeviceClass cls, std::vector<UseTemplate> inputs, U link, Backdrop backdrop) {
  PassTemplate p;
  p.name = name(o);
  p.uses = std::move(inputs);
  const auto write = [&](U component) {
    p.uses.push_back({SlotRef::output(Port::Main, component, link), gpu::Access::Write, gpu::kStageCompute});
  };
  if (planar(o)) write(0), write(1);
  else write(SlotRef::kAll);
  p.cost = fused_output_cost(o, cls);
  p.cut = CutAxis{output_axis(kind_of(o)), finest_pairs(bits_of(o), cells(o, backdrop)), std::nullopt};
  return p;
}

void tell_rows(FusedOutput o, Fragment& f, Backdrop backdrop) {
  const auto* of = cells(o, backdrop);
  if (!of) return;
  const U slot = U(f.slots.size());
  f.slots.push_back(row_cells_slot(*of));
  auto& uses = f.passes.back().uses;
  uses.insert(uses.end() - (planar(o) ? 2 : 1), {SlotRef::own(slot), gpu::Access::Write, gpu::kStageCompute});  // the product stays last
  f.judged.push_back({of->point, {slot}});
}

// Chroma at the top left takes nine texels for each two by two. Composing them all took the mini 15.9 ms for a 4K picture
// where the chain took 8.5. (An L4 took 2.3 against 2.9, but its encoder takes the linear plane, whose wider blocks take
// 15 texels for eight.)
bool fits(FusedOutput o, const FitContext& c) {
  return !planar(o) || !chroma_top_left(output_of(o, c.frame)) || c.within("texels composed for a chroma sample at the top left", 9, 4);
}

std::vector<Count> counts(FusedOutput o, const void* frame, U width, U height) {
  if (o == FusedOutput::Rgba8) return {{kRowsAxis, height, 1}, {kComposedCount, std::uint64_t(width) * height, width}};
  const Extent e = even_extent(width, height);
  // Outside whole words a texel is composed for its luma word and again for its CbCr word, and a CbCr word that
  // straddles two rows composes the next row's first 2x2 (outputs.cpp counts the same). Padded rows end in a whole
  // block, whose last columns repeat the edge.
  const bool twice = o == FusedOutput::Nv12 && !whole_words(e.width);
  // Chroma at the top left composes the column and the row before a block too.
  if (chroma_top_left(output_of(o, frame))) {
    const std::uint64_t pair = 15ull * groups(e.width, 4);
    return {{kPairsAxis, e.height / 2, 1}, {kComposedCount, pair * (e.height / 2), pair}};
  }
  const std::uint64_t pair = twice ? 4ull * e.width : 2ull * (linear(o) ? groups(e.width, 4) * 4 : e.width);
  return {{kPairsAxis, e.height / 2, 1}, {kComposedCount, pair * (e.height / 2), pair + (twice && e.height > 2 ? 4 : 0)}};
}

std::string refusal(FusedOutput o, const SizeContext& c, bool finishes) {
  if (!c.width || !c.height || std::max(c.width, c.height) > abi::kMostHalf)
    return std::string(name(o)) + " of a picture of " + std::to_string(c.width) + "x" + std::to_string(c.height);
  const std::uint64_t bytes = product_bytes(o, c.width, c.height);
  if (c.slot_bytes_limit && bytes > c.slot_bytes_limit)
    return std::string(name(o)) + " needs one contiguous slot of " + std::to_string(bytes) + " bytes, past the slot limit";
  // The word kernel counts bytes in 32 bits. The chain never gets there: its picture is a texture.
  if (bytes > UINT32_MAX) return std::string(name(o)) + " of " + std::to_string(bytes) + " bytes";
  // A finish stands between the two then, so only a form that has it asks for it; the other kernels don't know such a picture (compose_step.slang's
  // UNFINISHED), and the word that says where a wide output's block lies is the exposure's.
  if (!finishes && c.frame && static_cast<const regions::CompositeFrame*>(c.frame)->finished()) return std::string(name(o)) + " of a picture before its finish";
  return {};
}

void record(FusedOutput o, RecordContext& c, std::size_t first,
            const std::function<step::Inputs(const RecordContext&, const gpu::PassEncoder&)>& inputs, Backdrop backdrop,
            const std::function<std::uint64_t(RecordContext&, gpu::PassEncoder&, const abi::FusedRows&)>& finish) {
  const bool shaded = backdrop == Backdrop::Shaded;
  for (const auto& use : c.uses)
    if (use.size() > 1) throw std::runtime_error(std::string(name(o)) + " received a split product");
  auto* e = c.open();
  if (!e) return;
  const U begin = U(c.chunk.begin), units = U(c.chunk.end - c.chunk.begin);
  if (!units) {
    e->end();
    return;
  }
  const step::Inputs in = inputs(c, *e);
  const Extent x = even_extent(c.width, c.height);
  const U extent = abi::halves(c.width, c.height), chunk = abi::halves(begin, units);
  abi::FusedRows rows = abi::fused_rows(bits_of(o), output_of(o, c.frame));
  if (finish) {
    const std::uint64_t at = finish(c, *e, rows);
    if (!at) return e->end();
    rows = {};
    std::memcpy(&rows, &at, sizeof at);
  }
  if (planar(o)) {
    const U luma = U(c.uses.size()) - 2, chroma = luma + 1;  // the output's own uses, last
    check_bound_planes(c, luma, chroma);
    const abi::FusedPlanes p{in.tables, in.samples, rows, e->address(c.uses[luma - 1][0]), in.overlay, in.overlay_tiles,
                             extent, chunk, in.flags, in.records, in.ow, in.s, in.edge,
                             e->handle(c.uses[luma][0]), e->handle(c.uses[chroma][0])};
    e->dispatch(c.pipelines[first], &p, sizeof p, groups(x.width / 2, abi::kFusedPlanesGroup[0]), groups(units, abi::kFusedPlanesGroup[1]));
  } else {
    const U stride = linear(o) ? surface_pitch(c.width, bits_of(o)) / 4 : x.width / 4;
    const std::uint64_t cells = linear(o) ? e->address(c.uses[c.uses.size() - 2][0]) : 0;
    const abi::FusedBytes p{e->address(c.uses.back()[0]), in.tables, in.samples, in.overlay, rows, in.overlay_tiles, extent, chunk,
                            in.flags | stride << 16, in.records, cells, in.ow, in.s, in.edge};
    const bool words = o == FusedOutput::Nv12 && !whole_words(x.width);
    const bool square = backdrop != Backdrop::Read && linear(o);
    const bool wide = !square && (linear(o) || (!words && c.device.deviceClass() == gpu::DeviceClass::VulkanCore));
    const auto& group = wide                      ? (bits_of(o) == 10 ? abi::kFusedWideGroup10 : abi::kFusedWideGroup)
                        : o == FusedOutput::Rgba8 ? abi::kFusedRgba8Group
                        : words                   ? abi::kFusedWordsGroup
                        : square                  ? abi::kShadedBlocksGroup
                                                  : abi::kFusedBlocksGroup;
    const std::uint64_t threads = o == FusedOutput::Rgba8 ? c.width : words ? nv12_threads(x.width) : groups(x.width, 4);
    const U pipeline = linear(o) ? (backdrop == Backdrop::Stored ? kSquares : 0) : shaded ? U(words) : wide ? kWide : words ? kWords : 0;
    e->dispatch(c.pipelines[first + pipeline], &p, sizeof p, groups(threads, group[0]), groups(units, group[1]));
  }
  e->end();
}

}  // namespace fused_pass

abi::FusedRows abi::fused_rows(std::uint32_t bits, ir::OutputTransform output) {
  const Rows all = video_rows_block(bits, output);
  const float offset = bits == 10 ? 512.f : 128.f;
  if (all.cb[3] != offset || all.cr[3] != offset) throw std::logic_error("the one-pass outputs hold another chroma offset");
  const float half = bits == 10 ? 448.f : 112.f;
  if (all.cb[2] != half || all.cr[0] != half) throw std::logic_error("the one-pass outputs hold another chroma range");
  FusedRows r;
  std::ranges::copy(all.y, r.y);
  std::copy_n(all.cb, 2, r.cb);
  std::copy_n(all.cr + 1, 2, r.cr);
  return r;
}

const char* name(FusedOutput o) {
  switch (o) {
    case FusedOutput::Rgba8: return "loop.fused.rgba8";
    case FusedOutput::Nv12: return "loop.fused.nv12";
    case FusedOutput::Planes: return "loop.fused.planes";
    case FusedOutput::Linear: return "loop.fused.linear";
    case FusedOutput::Planes10: return "loop.fused.planes10";
    case FusedOutput::Linear10: return "loop.fused.linear10";
    case FusedOutput::PlanesWide: return "loop.fused.planes10.wide";
    case FusedOutput::LinearWide: return "loop.fused.linear10.wide";
  }
  return "?";
}

OutputKind kind_of(FusedOutput o) {
  return o == FusedOutput::Rgba8  ? OutputKind::Rgba8
         : o == FusedOutput::Nv12 ? OutputKind::Nv12
         : bits_of(o) == 10       ? OutputKind::Surface10
                                  : OutputKind::Surface;
}

// Whether the form has a kernel in squares for a stored view, of a module of its own (fused_squares.slang).
constexpr bool squares(FusedOutput o) { return linear(o) && !wide(o); }

// Provisional: the sum of the two passes it replaces, each a texel, so it is never below what either would be charged.
Cost fused_output_cost(FusedOutput o, gpu::DeviceClass c) {
  Cost cost = wide(o) ? wide_surface_cost(linear(o), c) : linear(o) ? linear_surface_cost(bits_of(o)) : output_cost(kind_of(o), c);
  cost.counts = {{kComposedCount, Cost::Fs::fs(cost.counts.front().price.value() + step::price(c).value())}};
  return cost;
}

FusedForm fused_output(FusedOutput o) {
  const OutputKind kind = kind_of(o);
  FusedForm f;
  f.id = name(o);
  f.chain = {{"engine.composite", "motion.composite", 0, 1},
             {output_kind_id(kind),
              o == FusedOutput::Linear     ? kLinearSurfaceImplementation
              : o == FusedOutput::Linear10 ? kLinearSurface10Implementation
              : o == FusedOutput::LinearWide ? kWideLinearSurface10Implementation
              : o == FusedOutput::PlanesWide ? kWideSurface10Implementation
                                           : output_implementation(kind),
              0, 0}};
  f.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  if (linear(o)) f.classes = {gpu::DeviceClass::VulkanCore};
  const auto module = planar(o)                          ? shaders::fused_planes()
                      : trial_out() == TrialOut::NoRead ? trial::fused_bytes_no_read()
                      : trial_out() == TrialOut::FlatFree ? trial::fused_bytes_flat_free()
                      : trial_out() == TrialOut::Count  ? trial::fused_bytes_count()
                                                        : shaders::fused_bytes();
  f.exec.modules = {module};
  if (squares(o)) f.exec.modules.push_back(shaders::fused_squares());
  for (auto& p : fused_pass::pipelines(o, module, f.id)) f.exec.pipelines.push_back(std::move(p));
  if (squares(o))
    f.exec.pipelines.push_back(gpu::ComputePipelineDesc{shaders::fused_squares(), bits_of(o) == 10 ? "csSquareBlocks10" : "csSquareBlocks", f.id + ".stored"});
  f.exec.plan = [o](std::span<const NodeShape> nodes, const PlanContext& pc) { return plan(o, nodes.front(), pc); };
  f.exec.sizes = [o](const SizeContext& c) { return sizes(o, c); };
  f.exec.cpu = [o](const CpuContext& c) { fused_pass::upload(o, c, 0); };
  f.exec.record = [o](RecordContext& c) { fused_pass::record(o, c, 0, step::inputs, backdrop_of(o, *c.nodes.front())); };
  if (o == FusedOutput::PlanesWide) f.exec.fits = [o](const FitContext& c) { return fused_pass::fits(o, c); };
  if (linear(o) || planar(o)) f.exec.judge = judge_row_cells;
  return f;
}

void register_fused_outputs(Registry& r) {
  std::string error;
  for (FusedOutput o : kFusedOutputs)
    if (!r.add_fused(fused_output(o), &error)) throw std::logic_error("register_fused_outputs: " + error);
}

}  // namespace palladion::render::loop
