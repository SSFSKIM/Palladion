// The view's member for Apple's GPUs that keeps the layers of its transparent surfaces and cards in tile memory
// (shaders/view3d/tile_draw.slang, tile_fold.slang): one pass draws the solid surfaces and the layers into 32 bytes a sample
// that no memory backs, and a kernel at its end orders and blends each sample's layers and stores what the list member
// stores, the same bytes. A sample's second layer and those after it go to device memory, in kStripes parts; a part that
// runs out condemns the frame, which is drawn again with more.
//
// The pass's targets have no memory, so a GPU whose room for the pass's geometry runs out cannot write the tiles out and
// load them again: the command is lost. So the member takes only a frame with at most kMostTriangles, and the list member
// has the others.
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <stdexcept>

#include "palladion/graph/graph.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "tile_step.h"

namespace palladion::render::view3d::tile_step {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

// tile_draw.slang's: a counter for each part of the nodes, 64 bytes apart.
constexpr U kStripes = 64, kNodeWords = 5;
struct alignas(64) Stripe {
  gpu::BumpCounterWords nodes;
};
struct Report {
  std::array<Stripe, kStripes> stripes;
  gpu::BumpCounterWords samples;  // from here on resolve.slang's ResolveReport
  U layers, truncated;
};
constexpr Bytes kReport = offsetof(Report, layers) + 2 * sizeof(U);
static_assert(sizeof(Stripe) == 64 && offsetof(Report, samples) == 64 * kStripes);

using DrawBlock = shaders::push::view_tile_draw::gScene;
using FoldBlock = shaders::push::view_tile_fold::gScene;
static_assert(sizeof(abi::Raster) == DrawBlock::size && offsetof(abi::Raster, counter) == DrawBlock::offset::counter &&
              offsetof(abi::Raster, nodes) == DrawBlock::offset::nodes);
static_assert(sizeof(abi::Resolve) == FoldBlock::size && offsetof(abi::Resolve, report) == FoldBlock::offset::report &&
              offsetof(abi::Resolve, ow) == FoldBlock::offset::outOW);

// A tile of 32 x 16 pixels holds these 128 bytes a pixel too (DeviceFacts::tile), and takes a kernel of 512 threads.
constexpr U kTileWidth = 16, kTileHeight = 16;

// Provisional, until the battery's Tile.HowManyTrianglesHold has run on the Mac whose GPU has the least room.
constexpr Bytes kMostTriangles = 1u << 20;

enum Slot : U { Step, Draws, Glyphs, Curves, Words, Entities, Initial, Counters, Readback, Header, First, Depth, Nodes };
enum Use : U { StepUse, DrawsUse, GlyphsUse, CurvesUse, WordsUse, CountersUse, NodesUse, HeaderUse, FirstUse, DepthUse, OutputUse, More };
enum Pipelines : U { Solid, SolidCut, Layer, CardLayer, Fold };
enum Capacity : U { NodeRecords, EdgeRecords };

Fragment plan(const NodeShape& view, ViewStorage storage) {
  constexpr U v = gpu::kStageVertex, fr = gpu::kStageFragment, tile = gpu::kStageTile, copy = gpu::kStageCopy;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  constexpr U color = gpu::kTexColorTarget | gpu::kTexTransient;
  const auto own = [](Slot s, gpu::Access access, U stages) { return UseTemplate{SlotRef::own(s), access, stages}; };
  Fragment f;
  f.cpu = true;
  f.recyclable = storage == ViewStorage::Recyclable;
  f.slots = {{"step", Bytes, Stream}, {"draws", Bytes, Stream}, {"glyphs", Bytes, Stream}, {"curves", Bytes, Stream},
             {"words", Bytes, Stream}, {"entities", Bytes, Stream}, {"initial", Bytes, Stream}, {"pools"},
             {"report", Bytes, gpu::Memory::Readback},
             {"header", Texture, Scratch, gpu::Format::RGBA32Uint, color, 4},
             {"first layer", Texture, Scratch, gpu::Format::RGBA32Uint, color, 4},
             {"depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget | gpu::kTexTransient, 4},
             {"nodes"}};
  f.slots[Nodes].lifetime_local = true;  // only what the pass's own draws linked is reached
  PassTemplate layers{"layers", gpu::PassKind::Render, 0, Axis::None,
      {own(Step, Read, v | fr | tile), own(Draws, Read, v | fr | tile), own(Glyphs, Read, v | fr), own(Curves, Read, fr), own(Words, Read, fr),
       own(Counters, ReadWrite, fr | tile), own(Nodes, Write, fr | tile), own(Header, Write, gpu::kStageColorTarget),
       own(First, Write, gpu::kStageColorTarget), own(Depth, Write, gpu::kStageDepthTarget), {SlotRef::output(), Write, tile}}, {}, {}};
  if (view.ids) {
    layers.uses.push_back(own(Entities, Read, tile));
    layers.uses.push_back({SlotRef::output(Port::Ids), Write, tile});
  }
  parts::use_surfaces(layers, view, v | fr);
  layers.tile_width = kTileWidth, layers.tile_height = kTileHeight;
  layers.cost = parts::raster_cost(true, "triangles");
  f.passes = {{"initialize pools", gpu::PassKind::Copy, 0, Axis::None, {own(Initial, Read, copy), own(Counters, Write, copy)}, {}, {}},
              std::move(layers),
              {"report", gpu::PassKind::Copy, 0, Axis::None, {own(Counters, Read, copy), own(Slot::Readback, Write, copy)}, {}, {}}};
  f.judged = {{"view pools", {Slot::Readback}}};
  f.capacities = {"nodes", "edges"};
  return f;
}

Bytes all_triangles(const FrameData& f) {
  const auto& v = f.view3d;
  return parts::triangles(f, v.opaque) + parts::triangles(f, v.translucent) + 2 * v.glyphs.size();
}

bool fits(const FitContext& c) {
  try {
    const FrameData& f = parts::frame(c.frame);
    return c.within("triangles in one pass over tile memory", all_triangles(f), kMostTriangles);
  } catch (const std::invalid_argument&) {
    return c.within("missing or mismatched view", 1, 0);  // as raster_step::fits
  }
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const FrameData& f = parts::frame(c.frame);
    const auto& v = f.view3d;
    s.error = parts::mismatch(c, f);
    const Bytes pixels = Bytes(c.width) * c.height;
    const Bytes nodes = c.learned[NodeRecords].value_or(pixels), edges = parts::edge_records(c, EdgeRecords);
    if (nodes == kUnmeetableDemand) s.error = "transparency list exceeded its walk limit";
    const Bytes stripe = nodes / kStripes + 1;
    if (s.error.empty() && (!pixels || c.width > 65535 || c.height > 65535 || !parts::addressable(stripe * kStripes, kNodeWords) || !parts::addressable(edges, 16)))
      s.error = "view exceeds guarded pool addressing";
    if (!s.error.empty()) return s;
    s.slots = {sizeof(StepUniforms), v.record_count * sizeof(DrawRecord), v.glyphs.size() * sizeof(CardGlyph), v.curves.size() * sizeof(float),
               v.words.size() * sizeof(U), v.entities.size() * sizeof(U), kReport, kReport, kReport, 0, 0, 0,
               stripe * kStripes * kNodeWords * sizeof(U)};
    s.counts = {{"pixels", pixels, c.width}, {"triangles", all_triangles(f), std::nullopt}};
    if (c.slot_bytes_limit && std::max(std::ranges::max(s.slots), edges * 64) > c.slot_bytes_limit)
      s.error = "view requires banding: a slot exceeds the contiguous byte limit";
  } catch (const std::invalid_argument& error) {
    s.error = error.what();
  }
  return s;
}

U stripe_words(const Sizes& s) { return U(s.slots[Nodes] / sizeof(U) / kStripes); }
U edge_words(const Sizes& s) { return U(s.output_bytes[0][3] / sizeof(U)); }

void upload(const CpuContext& c) {
  const auto& f = parts::frame(c.frame);
  const auto& v = f.view3d;
  const U k = c.nodes.front()->params[2].u;
  raster_step::upload(c.frame, k, raster_step::target_of(f, c.width, c.height), c.stream[Step], c.stream[Draws]);
  if (const U light = parts::light_of(*c.nodes.front()); light != k) raster_step::light_at(c.frame, light, c.stream[Step]);
  std::uint64_t written = 0;
  const auto put = [&](Slot slot, auto data) {
    if (data.empty() || c.stream[slot].empty()) return;
    std::memcpy(c.stream[slot].data(), data.data(), data.size_bytes());
    written += data.size_bytes();
  };
  Report report{};
  for (Stripe& s : report.stripes) s.nodes.capacity = stripe_words(c.sizes);
  report.samples.capacity = edge_words(c.sizes);
  put(Initial, std::as_bytes(std::span(&report, 1)).first(kReport));
  put(Glyphs, std::span(v.glyphs));
  put(Curves, std::span(v.curves));
  put(Words, std::span(v.words));
  put(Entities, std::span(v.entities));
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += written;
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  Report r{};
  if (!words.empty() && words[0].size() >= kReport) std::memcpy(&r, words[0].data(), kReport);
  if (r.truncated || !r.samples.capacity) {
    j.overflowed(NodeRecords, kUnmeetableDemand);
    return j;
  }
  constexpr auto form = gpu::BumpForm::Guarded;
  Bytes most = 0;
  bool lost = false;
  for (const Stripe& s : r.stripes) most = std::max(most, s.nodes.demand(form)), lost |= s.nodes.overflowed(form);
  // Every part has as much room as the one that needs the most.
  const Bytes nodes = most / kNodeWords * kStripes;
  if (lost) {
    j.overflowed(NodeRecords, nodes);  // and pixels that miss layers say nothing of the edges
    return j;
  }
  j.needed(NodeRecords, nodes);
  if (r.samples.overflowed(form)) j.overflowed(EdgeRecords, r.samples.demand(form) / 16);
  else j.needed(EdgeRecords, r.samples.demand(form) / 16);
  return j;
}

void record(RecordContext& c) {
  if (c.template_index != 1) {
    c.list.copy(c.pass, 0, 0, kReport);
    return;
  }
  const auto& f = parts::frame(c.frame);
  const auto& v = f.view3d;
  const auto& need = c.needed;
  const bool empty = !need.width || !need.height, whole = need.width == c.width && need.height == c.height;
  const gpu::Attachment targets[] = {{.use = HeaderUse, .store = false}, {.use = FirstUse, .discard = true, .store = false}, {.use = DepthUse, .store = false}};
  auto* e = c.list.render(c.pass, targets, whole || empty ? gpu::RenderArea{} : gpu::RenderArea{need.x, need.y, need.width, need.height});
  if (!e) return;
  for (U s = 0; s < kStripes; ++s) e->bump({CountersUse, s * sizeof(Stripe), stripe_words(c.sizes), kNodeWords, 0, gpu::BumpForm::Guarded});
  e->bump({CountersUse, offsetof(Report, samples), edge_words(c.sizes), 16, 0, gpu::BumpForm::Guarded});
  if (empty) return e->end();
  if (auto* counts = regions::CounterScope::current()) {
    counts->view_raster_pixels += Bytes(need.width) * need.height, counts->view_resolve_pixels += Bytes(need.width) * need.height;
    counts->restricted_views += !whole;
  }
  const auto addr = [&](U use) { return e->address(c.uses[use][0]); };
  const bool ids = c.tmpl.uses.size() > More && c.tmpl.uses[More].slot == SlotRef::own(Entities);
  const U surfaces = More + (ids ? 2 : 0), k = c.nodes.front()->params[2].u;
  abi::Raster push{};
  push.step = addr(StepUse), push.draws = addr(DrawsUse), push.counter = addr(CountersUse), push.nodes = addr(NodesUse);
  if (!parts::draw_meshes(c, *e, c.pipelines[Solid], c.pipelines[SolidCut], push, f, v.opaque, surfaces, k)) return;
  if (!parts::draw_meshes(c, *e, c.pipelines[Layer], nullptr, push, f, v.translucent, surfaces, k)) return;
  if (!v.glyphs.empty()) {
    push.glyphs = addr(GlyphsUse), push.curves = addr(CurvesUse), push.words = addr(WordsUse);
    const U vertices = U(v.glyphs.size() * 6);
    e->draw(c.pipelines[CardLayer], &push, sizeof push, vertices);
    parts::count_draw(vertices);
  }
  const auto& y = c.uses[OutputUse];
  abi::Resolve fold{};
  fold.step = push.step, fold.draws = push.draws, fold.nodes = push.nodes;
  fold.report = push.counter + offsetof(Report, samples), fold.store = e->address(y[3]);
  fold.first_row = need.x | need.y << 16, fold.width = (need.x + need.width) | (need.y + need.height) << 16;
  fold.ow = e->handle(y[0]), fold.s = e->handle(y[1]), fold.edge = e->handle(y[2]);
  if (ids) fold.entities = addr(More), fold.entity = e->handle(c.uses[More + 1][0]);
  e->tile(c.pipelines[Fold], &fold, sizeof fold);
  e->end();
}

}  // namespace

Implementation member(const Implementation& like, ViewStorage storage) {
  Implementation i;
  i.kind = like.kind, i.id = like.id + ".tile", i.group = like.group_id();
  i.classes = {gpu::DeviceClass::AppleTile};
  i.forms = like.forms;
  i.needs = like.needs;
  i.needs.push_back({"tile kernels over 128 bytes a pixel", [](const gpu::DeviceFacts& f) { return f.tile.pixelBytes16x16 >= 128; }});
  i.needs.push_back({"4x RGBA32Uint in tile memory", [](const gpu::DeviceFacts& f) { return (f.msaa.transientTargetRGBA32Uint & 4) != 0; }});
  auto& x = i.exec;
  const auto draw = shaders::view_tile_draw(), fold = shaders::view_tile_fold();
  x.modules = {draw, fold};
  const auto pipeline = [&](const char* vertex, const char* fragment, bool solid) {
    gpu::RenderPipelineDesc p;
    p.module = draw, p.vertex = vertex, p.fragment = fragment, p.label = std::string("view3d.") + fragment;
    p.samples = 4;
    p.depth = gpu::Format::Depth32Float, p.depthCompare = gpu::CompareOp::GreaterEqual, p.depthWrite = solid;
    p.colors = {{.format = gpu::Format::RGBA32Uint}, {.format = gpu::Format::RGBA32Uint, .writeMask = solid ? 0u : 0xFu}};
    return p;
  };
  x.pipelines = {pipeline("vsMesh", "fsTileSolid", true), pipeline("vsMesh", "fsTileSolidCut", true), pipeline("vsMesh", "fsTileLayer", false),
                 pipeline("vsTileCard", "fsTileCard", false),
                 gpu::TilePipelineDesc{fold, "tkTileFold", {gpu::Format::RGBA32Uint, gpu::Format::RGBA32Uint}, 4, "view3d.tile.fold"}};
  x.plan = [storage](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes.front(), storage); };
  x.outputs = [](const SizeContext& c) { return std::vector<std::vector<Bytes>>{{0, 0, 0, parts::edge_records(c, EdgeRecords) * 64}, {0}}; };
  x.fits = fits;
  x.sizes = sizes;
  x.cpu = upload;
  x.record = record;
  x.judge = judge;
  return i;
}

}  // namespace palladion::render::view3d::tile_step
