// The view's member for Apple's GPUs that keeps the layers of its transparent surfaces and cards in tile memory
// (shaders/view3d/tile_draw.slang, tile_fold.slang): one pass draws the solid surfaces and the layers into 32 bytes a sample
// that no memory backs, and a kernel at its end orders and blends each sample's layers and stores what the list member
// stores: the same bytes but for a rounding here and there, the shading being compiled in two modules. A sample's second
// layer and those after it go to device memory (Split); where that runs out the frame is drawn again with more. They take
// 80 bytes a pixel and layer, so a frame of very many is drawn in bands of rows, a pass each, whose layers go to the same
// memory one after another (bands_of).
//
// The pass's targets have no memory, so a GPU whose room for the pass's geometry runs out cannot write the tiles out and
// load them again: the command is lost. So the member takes only a frame with at most kMostGeometry, and the list member
// has the others.
#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <stdexcept>

#include "palladion/graph/graph.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "images_step.h"
#include "light_step.h"
#include "lit_step.h"
#include "tile_step.h"

namespace palladion::render::view3d::tile_step {
namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

// tile_draw.slang's: a counter for each part of the nodes, and one for the part all share, 64 bytes apart.
constexpr U kStripes = 64, kNodeWords = 5;
struct alignas(64) Stripe {
  gpu::BumpCounterWords nodes;
};
struct BandCounters {  // a band's
  std::array<Stripe, kStripes> stripes;
  Stripe shared;
};
struct Report {
  std::array<BandCounters, kMostBands> bands;  // all zero for one that the frame has not
  gpu::BumpCounterWords samples;  // from here on resolve.slang's ResolveReport
  U layers, truncated;
};
constexpr Bytes kReport = offsetof(Report, layers) + 2 * sizeof(U);
static_assert(sizeof(Stripe) == 64 && sizeof(BandCounters) == 64 * (kStripes + 1) && offsetof(Report, samples) == kMostBands * sizeof(BandCounters));

using DrawBlock = shaders::push::view_tile_draw::gScene;
using FoldBlock = shaders::push::view_tile_fold::gScene;
static_assert(sizeof(abi::Raster) == DrawBlock::size && offsetof(abi::Raster, counter) == DrawBlock::offset::counter &&
              offsetof(abi::Raster, nodes) == DrawBlock::offset::nodes);
static_assert(sizeof(abi::Resolve) == FoldBlock::size && offsetof(abi::Resolve, report) == FoldBlock::offset::report &&
              offsetof(abi::Resolve, ow) == FoldBlock::offset::outOW);

// The larger the tile, the fewer triangles are drawn in several. One of 32 x 32 has no room for 128 bytes a pixel, and one of
// 32 x 16 (DeviceFacts::tile) takes a kernel of 512 threads, which tile_fold.metal has its compiler make.
constexpr U kTileWidth = 32, kTileHeight = 16;

// What the vertices of a triangle hand on, for which the GPU keeps memory until the pass ends: tile_draw.slang's VSOut and
// TileCardOut.
constexpr Bytes kMeshTriangle = 3 * 18 * sizeof(float), kCardTriangle = 3 * 51 * sizeof(float);
// An M2 Pro with 16 GB held 3.6 GB of the first and 2.5 GB of the second, and lost twice as much (the battery's
// Tile.HowManyTrianglesHold). A Mac with half its memory is taken to hold half.
constexpr Bytes kMostGeometry = Bytes(1) << 30;

// How `nodes` nodes are parted: three quarters over the kStripes parts, the rest for the tiles whose own part is full.
struct Split {
  Bytes stripe, shared;
  explicit Split(Bytes nodes) : stripe((nodes - nodes / 4) / kStripes), shared(nodes / 4) {}
};
constexpr Bytes kFewestNodes = 1024;
// What the nodes of one band may take. A Mac's largest buffer is half its memory or more, which a frame alone would fill.
constexpr Bytes kMostNodeBytes = Bytes(1) << 30;  // a node's number has 26 bits (tile_draw.metal)

enum Slot : U { Step, Draws, Glyphs, Curves, Words, Entities, Initial, Counters, Readback, Meshes, Header, First, Depth, Nodes };
enum Use : U { StepUse, DrawsUse, GlyphsUse, CurvesUse, WordsUse, CountersUse, NodesUse, HeaderUse, FirstUse, DepthUse, MeshesUse, OutputUse, More };
enum Pipelines : U { Solid, SolidCut, SolidFacing, Layer, CardLayer, Fold, SolidAgain, SolidCutAgain, SolidFacingAgain, kPipelines };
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
             {"report", Bytes, gpu::Memory::Readback}, {"meshes", Bytes, Stream},
             {"header", Texture, Scratch, gpu::Format::RGBA32Uint, color, 4},
             {"first layer", Texture, Scratch, gpu::Format::RGBA32Uint, color, 4},
             {"depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget | gpu::kTexTransient, 4},
             {"nodes"}};
  f.slots[Nodes].lifetime_local = true;  // only what the pass's own draws linked is reached
  PassTemplate layers{"layers", gpu::PassKind::Render, 0, Axis::Band,
      {own(Step, Read, v | fr | tile), own(Draws, Read, v | fr | tile), own(Glyphs, Read, v | fr), own(Curves, Read, fr), own(Words, Read, fr),
       own(Counters, ReadWrite, fr | tile), own(Nodes, Write, fr | tile), own(Header, Write, gpu::kStageColorTarget),
       own(First, Write, gpu::kStageColorTarget), own(Depth, Write, gpu::kStageDepthTarget), own(Meshes, Read, v | fr),
       {.slot = SlotRef::output(), .access = Write, .stages = tile, .accumulate = true}}, {}, {}, Meshes};
  if (view.ids) {
    layers.uses.push_back(own(Entities, Read, tile));
    layers.uses.push_back({.slot = SlotRef::output(Port::Ids), .access = Write, .stages = tile, .accumulate = true});
  }
  parts::use_surfaces(layers, view, v | fr);
  layers.uses.push_back(light_step::raised(tile));
  layers.tile_width = kTileWidth, layers.tile_height = kTileHeight;
  layers.cost = parts::raster_cost(true, "triangles");
  f.passes = {light_step::clear(),
              {"initialize pools", gpu::PassKind::Copy, 0, Axis::None, {own(Initial, Read, copy), own(Counters, Write, copy)}, {}, {}},
              std::move(layers),
              {"report", gpu::PassKind::Copy, 0, Axis::None, {own(Counters, Read, copy), own(Slot::Readback, Write, copy)}, {}, {}}};
  f.judged = {{"view pools", {Slot::Readback}}};
  f.capacities = {"nodes", "edges"};
  return f;
}

// How many copies of things the picture shows is known on the GPU alone, so all of them are counted.
Bytes mesh_triangles(const FrameData& f) { return parts::triangles(f, f.opaque()) + parts::triangles(f, f.translucent()) + parts::most_copied_triangles(f); }

bool fits(const FitContext& c) {
  try {
    const FrameData& f = parts::frame(c.frame);
    if (parts::has_air(c)) return c.within("light or mist in the air", 1, 0);
    return c.within("bytes of geometry in one pass over tile memory",
                    mesh_triangles(f) * kMeshTriangle + 2 * f.view3d.glyphs.size() * kCardTriangle, kMostGeometry);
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
    const Bytes wanted = std::max(c.learned[NodeRecords].value_or(pixels), kFewestNodes), edges = parts::edge_records(c, EdgeRecords);
    const auto [bands, nodes] = bands_of(wanted, c.slot_bytes_limit);
    if (wanted == kUnmeetableDemand) s.error = "a view's layers in tile memory are more than its bands or a sample's list hold";
    if (s.error.empty() && (!pixels || c.width > 65535 || c.height > 65535 || !parts::addressable(nodes, 1) || !parts::addressable(edges, 16)))
      s.error = "view exceeds guarded pool addressing";
    if (!s.error.empty()) return s;
    s.slots = {sizeof(StepUniforms), parts::whole_records(f, c.nodes.front()->params[2].u), v.glyphs.size() * sizeof(CardGlyph), v.curves.size() * sizeof(float),
               v.words.size() * sizeof(U), (v.list->entities.size() + v.entities.size()) * sizeof(U), kReport, kReport, kReport,
               raster_step::addresses_bytes(f, c.nodes.front()->params[2].u), 0, 0, 0, nodes * kNodeWords * sizeof(U)};
    s.bands = bands;
    s.counts = {{"pixels", pixels, c.width}, {"triangles", mesh_triangles(f) + 2 * v.glyphs.size(), std::nullopt}};
    if (c.slot_bytes_limit && std::max(std::ranges::max(s.slots), edges * 64) > c.slot_bytes_limit)
      s.error = "view requires banding: a slot exceeds the contiguous byte limit";
  } catch (const std::invalid_argument& error) {
    s.error = error.what();
  }
  return s;
}

Split split_of(const Sizes& s) { return Split(s.slots[Nodes] / (kNodeWords * sizeof(U))); }
U edge_words(const Sizes& s) { return U(s.output_bytes[0][3] / sizeof(U)); }

void upload(const CpuContext& c) {
  const auto& f = parts::frame(c.frame);
  const auto& v = f.view3d;
  const U k = c.nodes.front()->params[2].u;
  raster_step::upload(c.frame, k, raster_step::target_of(f, c.width, c.height), c.stream[Step], c.stream[Draws], c.handles);
  const U light = parts::light_of(*c.nodes.front());
  if (light != k) raster_step::light_at(c.frame, light, c.stream[Step]);
  parts::put_whole(f, k, light, c.width, c.stream[Step], c.stream[Draws]);
  std::uint64_t written = 0;
  const auto put = [&](Slot slot, auto data) {
    if (data.empty() || c.stream[slot].empty()) return;
    std::memcpy(c.stream[slot].data(), data.data(), data.size_bytes());
    written += data.size_bytes();
  };
  const auto made = std::make_unique<Report>();  // a quarter of a megabyte: more than some threads' stacks spare
  Report& report = *made;
  const Split split = split_of(c.sizes);
  for (BandCounters& band : std::span(report.bands).first(c.sizes.bands)) {
    for (Stripe& s : band.stripes) s.nodes.capacity = U(split.stripe);
    band.shared.nodes.capacity = U(split.shared);
  }
  report.samples = light_step::pool(c.width, c.height, c.sizes.output_bytes[0][3]);
  put(Initial, std::as_bytes(std::span(&report, 1)).first(kReport));
  put(Glyphs, std::span(v.glyphs));
  put(Curves, std::span(v.curves));
  put(Words, std::span(v.words));
  if (const auto& own = v.list->entities; !c.stream[Entities].empty()) {
    std::memcpy(c.stream[Entities].data(), own.data(), own.size() * sizeof(U));
    if (!v.entities.empty()) std::memcpy(c.stream[Entities].data() + own.size() * sizeof(U), v.entities.data(), v.entities.size() * sizeof(U));
    written += c.stream[Entities].size();
  }
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += written;
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  const auto read = std::make_unique<Report>();
  Report& r = *read;
  if (!words.empty() && words[0].size() >= kReport) std::memcpy(&r, words[0].data(), kReport);
  if (r.truncated || !r.samples.capacity) {
    j.overflowed(NodeRecords, kUnmeetableDemand);
    return j;
  }
  constexpr auto form = gpu::BumpForm::Guarded;
  Bytes most = 0, bands = 0;
  bool over = false;
  for (const BandCounters& band : r.bands) {
    if (!band.shared.nodes.capacity) break;
    std::array<Bytes, kStripes> asked;
    for (U i = 0; i < kStripes; ++i) asked[i] = band.stripes[i].nodes.demand(form);
    most = std::max(most, nodes_needed(asked)), over |= band.shared.nodes.overflowed(form), ++bands;
  }
  if (over) {
    j.overflowed(NodeRecords, bands == kMostBands ? kUnmeetableDemand : most * bands);  // and pixels that miss layers say nothing of the edges
    return j;
  }
  j.needed(NodeRecords, most * bands);
  if (r.samples.overflowed(form)) j.overflowed(EdgeRecords, r.samples.demand(form) / 16);
  else j.needed(EdgeRecords, r.samples.demand(form) / 16);
  return j;
}

void record(RecordContext& c) {
  if (c.template_index == 0) return light_step::record_clear(c, c.width, c.height);
  if (c.template_index != 2) {
    c.list.copy(c.pass, 0, 0, kReport);
    return;
  }
  const auto& f = parts::frame(c.frame);
  const auto& v = f.view3d;
  // The band's rows, whole tiles of them, and what of them is asked for.
  const U rows = (c.height + c.count * kTileHeight - 1) / (c.count * kTileHeight) * kTileHeight, band = c.repetition;
  auto need = c.needed;
  const U top = std::max(need.y, band * rows), end = std::min(need.y + need.height, (band + 1) * rows);
  need.y = top, need.height = end > top ? end - top : 0;
  const bool empty = !need.width || !need.height, whole = need.width == c.width && need.height == c.height;
  const gpu::Attachment targets[] = {{.use = HeaderUse, .store = false}, {.use = FirstUse, .discard = true, .store = false}, {.use = DepthUse, .store = false}};
  auto* e = c.list.render(c.pass, targets, whole || empty ? gpu::RenderArea{} : gpu::RenderArea{need.x, need.y, need.width, need.height});
  if (!e) return;
  const Split split = split_of(c.sizes);
  for (U s = 0; s <= kStripes; ++s)
    e->bump({CountersUse, band * sizeof(BandCounters) + s * sizeof(Stripe), U(s < kStripes ? split.stripe : split.shared), 1, 0, gpu::BumpForm::Guarded});
  e->bump({CountersUse, offsetof(Report, samples), edge_words(c.sizes), 16, 0, gpu::BumpForm::Guarded});
  if (empty) return e->end();
  if (auto* counts = regions::CounterScope::current()) {
    counts->view_raster_pixels += Bytes(need.width) * need.height, counts->view_resolve_pixels += Bytes(need.width) * need.height;
    counts->restricted_views += band == 0 && (c.needed.width != c.width || c.needed.height != c.height);
  }
  const auto addr = [&](U use) { return e->address(c.uses[use][0]); };
  const bool ids = c.tmpl.uses.size() > More && c.tmpl.uses[More].slot == SlotRef::own(Entities);
  const U surfaces = More + (ids ? 2 : 0), k = c.nodes.front()->params[2].u;
  abi::Raster push{};
  push.step = addr(StepUse), push.draws = addr(DrawsUse), push.counter = addr(CountersUse) + band * sizeof(BandCounters), push.nodes = addr(NodesUse);
  const bool lamps = lit_step::whole(f);
  if (mesh_triangles(f)) {
    if (!parts::push_table(c, *e, push, f, surfaces, k)) return;
    const auto solid = images_step::of_draws(c.pipelines, lamps, Solid, SolidCut, SolidFacing, SolidAgain, SolidFacingAgain), layer = images_step::of_draws(c.pipelines, lamps, Layer, Layer, Layer);
    const auto draw = [&](const raster_step::Faces& with) { parts::draw_ranges(*e, with, push, f, f.opaque()), parts::draw_copies(c, *e, with, push, f, true, surfaces); };
    draw(solid);
    if (parts::draws_twice(f)) draw(solid.again);
    parts::draw_ranges(*e, layer, push, f, f.translucent());
    parts::draw_copies(c, *e, layer, push, f, false, surfaces);
  }
  if (!v.glyphs.empty()) {
    push.first = 0, push.glyphs = addr(GlyphsUse), push.curves = addr(CurvesUse), push.words = addr(WordsUse);
    const U vertices = U(v.glyphs.size() * 6);
    e->draw(c.pipelines[(lamps ? kPipelines : 0) + CardLayer], &push, sizeof push, vertices);
    parts::count_draw(vertices);
  }
  const auto& y = c.uses[OutputUse];
  abi::Resolve fold{};
  fold.step = push.step, fold.draws = push.draws, fold.nodes = push.nodes;
  fold.report = addr(CountersUse) + offsetof(Report, samples), fold.store = e->address(y[3]);
  fold.first_row = need.x | need.y << 16, fold.width = (need.x + need.width) | (need.y + need.height) << 16;
  fold.ow = e->handle(y[0]), fold.s = e->handle(y[1]), fold.edge = e->handle(y[2]);
  if (ids) fold.entities = addr(More), fold.entity = e->handle(c.uses[More + 1][0]);
  e->tile(c.pipelines[Fold], &fold, sizeof fold);
  e->end();
}

}  // namespace

Bands bands_of(Bytes wanted, Bytes most_bytes) {
  const Bytes most = std::max(std::min(most_bytes ? most_bytes : kMostNodeBytes, kMostNodeBytes) / (kNodeWords * sizeof(U)), kFewestNodes);
  if (wanted <= most) return {1, wanted};
  // A band may hold what it was asked for with less to spare than `wanted` has, so only judge says what is too much.
  return {U(std::min<Bytes>((wanted + wanted / 4 + most - 1) / most, kMostBands)), most};
}

Bytes nodes_needed(std::span<const Bytes> asked) {
  Bytes all = 0;
  for (const Bytes a : asked) all += a;
  const auto holds = [&](Bytes nodes) {
    const Split s(nodes);
    Bytes over = 0;
    for (const Bytes a : asked) over += a - std::min(a, s.stripe);
    return over <= s.shared && (over <= all / 16 || nodes >= 4 * all);
  };
  Bytes low = kFewestNodes, high = std::max(low, 4 * all);  // which holds
  while (low < high) {
    const Bytes middle = low + (high - low) / 2;
    if (holds(middle)) high = middle;
    else low = middle + 1;
  }
  return low;
}

Implementation member(const Implementation& like, ViewStorage storage) {
  Implementation i;
  i.kind = like.kind, i.id = like.id + ".tile", i.group = like.group_id();
  i.classes = {gpu::DeviceClass::AppleTile};
  i.forms = like.forms;
  i.needs = like.needs;
  i.needs.push_back({"tile kernels over 128 bytes a pixel", [](const gpu::DeviceFacts& f) { return f.tile.pixelBytes32x16 >= 128; }});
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
  x.pipelines = {pipeline("vsMesh", "fsTileSolid", true), pipeline("vsMesh", "fsTileSolidCut", true), pipeline("vsMesh", "fsTileSolidFacing", true),
                 pipeline("vsMesh", "fsTileLayer", false),
                 pipeline("vsTileCard", "fsTileCard", false),
                 gpu::TilePipelineDesc{fold, "tkTileFold", {gpu::Format::RGBA32Uint, gpu::Format::RGBA32Uint}, 4, "view3d.tile.fold"}};
  for (const U of : {Solid, SolidCut, SolidFacing}) x.pipelines.push_back(raster_step::touching(std::get<gpu::RenderPipelineDesc>(x.pipelines[of])));
  x.plan = [storage](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes.front(), storage); };
  x.outputs = [](const SizeContext& c) { return std::vector<std::vector<Bytes>>{{0, 0, 0, parts::edge_records(c, EdgeRecords) * 64}, {0}}; };
  x.fits = fits;
  x.sizes = sizes;
  x.cpu = upload;
  x.record = record;
  x.judge = judge;
  images_step::with_lamps(x);
  images_step::with_images(x);
  return i;
}

}  // namespace palladion::render::view3d::tile_step
