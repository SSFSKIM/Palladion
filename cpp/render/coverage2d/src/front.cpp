// N5 G.2: the member of engine.overlay2d's group that draws the coverage on
// the GPU. The CPU lays out the step's draws and paths and proves the size of
// everything the passes store (bin.h), so no buffer is grown and nothing is
// retried: a step it cannot prove is another member's (`fits`).
//
// P0 to P5 bin the paths' chords by tile (bin_layout.h), then the tiles'
// records and P6 write the overlay (fine.h). They are in a line: each reads
// what the last left in `work` and `report`, the frame's two scratch buffers.
// The judge compares what each pass found with what it was promised, and the
// kernels draw nothing once a promise is broken.
//
// A step with groups that clip or set draws apart, or with paints that aren't
// solid, is a second such member's, whose fragment has four passes more: they
// fold each tile, take the coverage of what P6 can't draw, lay the clips over it
// as the records member's records, and composite those with its kernels
// (bin_layout.h, "Groups").
//
// engine.layer2d (layer.h) has the same two: they draw a part of a layer into scratch, and one pass more packs it.
#include <algorithm>
#include <bit>
#include <cstring>
#include <iterator>
#include <tuple>

#include "front_cost.h"
#include "node_parts.h"
#include "palladion/graph/forms.h"
#include "palladion/ir/soft_reach.h"
#include "palladion/render/coverage2d/drawn_cards.h"
#include "palladion/render/coverage2d/drawn_soft.h"
#include "palladion/render/coverage2d/fine.h"
#include "palladion/render/coverage2d/frame_parts.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/coverage2d/on_processor.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_coverage2d_bin_shaders.h"
#include "palladion/shaders/pld_coverage2d_shaders.h"

namespace palladion::render::coverage2d::parts {
namespace {

using namespace graph;
using bin::Upload;
using U = uint32_t;

using BinLayout = bin::shaders::push::coverage2d_bin::pc;
static_assert(sizeof(bin::Push) == BinLayout::size && offsetof(bin::Push, count) == BinLayout::offset::count);
using FineLayout = bin::shaders::push::coverage2d_fine::g;
static_assert(sizeof(bin::FinePush) == FineLayout::size && offsetof(bin::FinePush, ids) == FineLayout::offset::ids &&
              offsetof(bin::FinePush, cover) == FineLayout::offset::cover);
static_assert(bin::shaders::push::coverage2d_fold::g::size == FineLayout::size);

enum Role : U { Constants, Draws, Paths, Work, Report, Found, Cover, Places, Pixels, Tiles, Ids };
constexpr U kOwn = Places + 1;  // slots of the member's own, by role
// Of a layer's node, whose overlay is its own too, after those: the pack pass's report as the host starts it, as the pass
// writes it, and as the judge reads it.
enum LayerSlot : U { LayerPixels, LayerTiles, ReportStart, PackReport, ReportFound, kLayerSlots,
                     HalfBlurred = ReportStart };  // of blurred pictures, after the first pass
U layer_slot(LayerSlot s, bool folds) { return (folds ? kOwn : U(Cover)) + s; }
using PackLayout = bin::shaders::push::coverage2d_pack::g;
struct PackPush {
  uint64_t pixels, tiles, out, report, front;
  U drawn_across, drawn_down, across, down, skip_x, skip_y, first, pad = 0;
  uint64_t strips = 0, all_pixels = 0, all_tiles = 0;
};
static_assert(sizeof(PackPush) == PackLayout::size && offsetof(PackPush, first) == PackLayout::offset::first);
using SoftLayout = bin::shaders::push::coverage2d_soft::g;
struct SoftPush {
  uint64_t pixels, tiles, mid, out, report;
  U width, height, colour, pad = 0;
  std::array<U, ir::kSoftTaps + 1> weights;
};
static_assert(sizeof(SoftPush) == SoftLayout::size && offsetof(SoftPush, weights) == SoftLayout::offset::weights);
constexpr U kPatternWords = 65, kConstantWords = C_WORDS + kPatternWords;  // P6's sample pattern behind the constants

struct Operand {
  Role role;
  gpu::Access access;
  U stages = gpu::kStageCompute;
};
<<<<<<< HEAD
// Of the cards' nodes, after those of their passes: the pack pass, that of a drawing in strips, and for drawings on planes P6's
// three and, where they fold, the levels' eight.
enum CardKernel : U { CardPack, CardStrips, CardLight, CardLevels = CardLight + 3, kCardKernels = CardLevels + 8 };
constexpr U card_kernel(U k, bool folds) { return (folds ? U(kAllKernels) : U(kKernels)) + k; }
||||||| merged common ancestors
enum Kernel : U { BinDraws, BinPrep, BinCurves, BinCount, BinRows, BinScan, BinPlace, Records, FineOne, FineBatch, FineAny, FlatIds, kKernels,
                  // The further ones of steps that fold.
                  FoldTiles = kKernels, FoldDeep, CoverDraws, CoverPixels, CoverDeep, LayTiles, Edged, EdgedComplex, Few, FewComplex, Many, ManyComplex, DrawnPaint, DrawnComplex, PicturePlaces,
                  FoldAny, RunsDraws, RunsCount, RunsRows, RunsPlace, kAllKernels,
                  PackLayer = kAllKernels, GatherReport };  // a layer's node's and that of several pictures, their last pipelines
// Of the cards' node, after P6's: the pack pass, that of a drawing in strips, and P6's three for drawings on planes.
enum CardKernel : U { CardPack = kKernels, CardStrips, CardLight, kCardKernels = CardLight + 3 };
=======
enum Kernel : U { BinDraws, BinPrep, BinCurves, BinCount, BinRows, BinScan, BinPlace, Records, FineOne, FineBatch, FineAny, FlatIds, kKernels,
                  // The further ones of steps that fold.
                  FoldTiles = kKernels, FoldDeep, CoverDraws, CoverPixels, CoverDeep, LayTiles, Edged, EdgedComplex, Few, Many, ManyComplex, DrawnPaint, DrawnComplex, Lit, Brush, Values, PicturePlaces,
                  FoldAny, RunsDraws, RunsCount, RunsRows, RunsPlace, kAllKernels,
                  PackLayer = kAllKernels, GatherReport,
                  SoftAlong = kAllKernels + 1, SoftAcross };  // of blurred pictures, after the report's; a layer's node's and that of several pictures, their last pipelines
// Of the cards' node, after P6's: the pack pass, that of a drawing in strips, and P6's three for drawings on planes.
enum CardKernel : U { CardPack = kKernels, CardStrips, CardLight, kCardKernels = CardLight + 3 };
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
struct Stage {
  const char* name;
  Kernel kernel;
  std::vector<Operand> operands;
  const char* groups = nullptr;  // the axis it is cut on: 64 lanes a unit
};

constexpr bool of_folds(Kernel k) { return k >= FoldTiles; }
// Of a step whose draws are bounded by what can be seen of them (seen.h); it folds.
constexpr Kernel runs_form(Kernel k) {
  switch (k) {
    case BinDraws: return RunsDraws;
    case BinCount: return RunsCount;
    case BinRows: return RunsRows;
    case BinPlace: return RunsPlace;
    default: return k;
  }
}
const std::vector<Stage>& stages(bool folds) {
  using enum gpu::Access;
  constexpr U both = gpu::kStageCompute | gpu::kStageIndirect;
  static const std::vector<Stage> all = {
      {kPlacesPass, PicturePlaces, {{Draws, Read}, {Places, Write}}},
      {"coverage2d.draws", BinDraws, {{Constants, Read}, {Draws, Read}, {Paths, Read}, {Work, Write}, {Report, Write}}, kDrawGroups},
      {"coverage2d.bases", BinPrep, {{Constants, Read}, {Work, ReadWrite}, {Report, ReadWrite}}},
      {"coverage2d.chords", BinCurves, {{Constants, Read}, {Draws, Read}, {Paths, Read}, {Work, ReadWrite}, {Report, ReadWrite}}, kVerbGroups},
      {"coverage2d.count", BinCount, {{Constants, Read}, {Draws, Read}, {Paths, Read}, {Work, ReadWrite}, {Report, ReadWrite}}, kChordGroups},
      {"coverage2d.rows", BinRows, {{Constants, Read}, {Draws, Read}, {Work, ReadWrite}, {Report, ReadWrite}}, kRowGroups},
      {"coverage2d.offsets", BinScan, {{Constants, Read}, {Work, ReadWrite}, {Report, ReadWrite}}},
      {"coverage2d.place", BinPlace, {{Constants, Read}, {Draws, Read}, {Paths, Read}, {Work, ReadWrite}, {Report, ReadWrite}}, kPlaceGroups},
      {"coverage2d.fold", FoldTiles, {{Constants, Read}, {Draws, Read}, {Work, ReadWrite}, {Report, ReadWrite}, {Cover, Write}}},
      {"coverage2d.fold_deep", FoldDeep, {{Constants, Read}, {Draws, Read}, {Work, ReadWrite}, {Report, ReadWrite}}},
      {"coverage2d.fold_any", FoldAny, {{Constants, Read}, {Draws, Read}, {Work, ReadWrite}, {Report, ReadWrite}}},
      {"coverage2d.records", Records, {{Constants, Read}, {Draws, Read}, {Work, Read}, {Report, Read}, {Tiles, Write}}},
      // Each of the three draws the tiles the one before left it, by a count
      // that one wrote.
      {"coverage2d.tiles", FineOne, {{Constants, Read}, {Draws, Read}, {Work, ReadWrite}, {Report, Read, both}, {Pixels, Write}, {Ids, Write}}},
      {"coverage2d.batches", FineBatch, {{Constants, Read}, {Draws, Read}, {Work, Read, both}, {Report, ReadWrite}, {Pixels, ReadWrite}, {Ids, ReadWrite}}},
      {"coverage2d.any", FineAny, {{Constants, Read}, {Draws, Read}, {Work, Read}, {Report, Read, both}, {Pixels, ReadWrite}, {Ids, ReadWrite}}},
      {"coverage2d.cover", CoverDraws, {{Constants, Read}, {Draws, Read}, {Work, Read, both}, {Report, ReadWrite}, {Cover, ReadWrite}}},
      {"coverage2d.pixels", CoverPixels, {{Constants, Read}, {Draws, Read}, {Work, Read}, {Report, Read, both}, {Cover, ReadWrite}}},
      {"coverage2d.cover_deep", CoverDeep, {{Constants, Read}, {Draws, Read}, {Work, Read, both}, {Report, ReadWrite}, {Cover, ReadWrite}}},
      {"coverage2d.lay", LayTiles, {{Constants, Read}, {Work, Read, both}, {Report, ReadWrite}, {Cover, ReadWrite}}},
      {"coverage2d.levels", Edged, {{Draws, Read}, {Cover, Read, both}, {Places, Read}, {Pixels, ReadWrite}, {Tiles, ReadWrite}, {Ids, ReadWrite}}},
      {"coverage2d.flat_ids", FlatIds, {{Constants, Read}, {Draws, Read}, {Work, Read}, {Report, Read}, {Ids, ReadWrite}}},
  };
  static const std::vector<Stage> others = [] {
    std::vector<Stage> some = all;
    std::erase_if(some, [](const Stage& s) { return of_folds(s.kernel); });
    return some;
  }();
  return folds ? all : others;
}
constexpr char kReportPass[] = "coverage2d.report", kPackStart[] = "coverage2d.pack.start", kPackReport[] = "coverage2d.pack.report";
constexpr char kSoftAlong[] = "coverage2d.soft.along", kSoftAcross[] = "coverage2d.soft.across";
constexpr char kLayerWords[] = "words";  // the capacity of a layer's node
constexpr char kCoverPixels[] = "cover_pixels", kCoverChunks[] = "cover_chunks";  // a step's, where it is bin::Upload::rough

<<<<<<< HEAD
||||||| merged common ancestors
// Guesses on both classes: about twice the least times of the densest
// illustration frame on the L4 at held clocks (2026-12-22, g-dispatch.md),
// and twenty times that on the Mac, where no pass of these has been timed.
Cost price(Kernel k, gpu::DeviceClass device_class) {
  const uint64_t scale = device_class == gpu::DeviceClass::AppleTile ? 20 : 1;
  const auto cost = [&](uint64_t fixed_ns, uint64_t unit_ps, std::vector<std::pair<const char*, uint64_t>> counts) {
    Cost c;
    c.fixed = Cost::Fs::fs(fixed_ns * 1'000'000 * scale);
    c.unit = Cost::Fs::fs(unit_ps * 1'000 * scale);
    for (const auto& [name, ps] : counts) c.counts.push_back({name, Cost::Fs::fs(ps * 1'000 * scale)});
    return c;
  };
  switch (k) {
    case BinDraws: return cost(4'000, 6'000, {});
    case BinPrep: return cost(4'000, 0, {{kFrontDraws, 1'000}});
    case BinCurves: return cost(4'000, 20'000, {});
    case BinCount: return cost(4'000, 40'000, {});
    case BinRows: return cost(4'000, 20'000, {{kPathTiles, 300}});
    case BinScan: return cost(4'000, 0, {{kFrontTiles, 4'000}});
    case BinPlace: return cost(4'000, 40'000, {{kPathTiles, 300}});
    case Records: return cost(4'000, 0, {{kFrontTiles, 1'000}});
    case FineOne: return cost(8'000, 0, {{kFrontTiles, 5'000}, {kSegments, 3'000}});
    case FineBatch: return cost(16'000, 0, {});
    case FineAny: return cost(16'000, 0, {});
    case FlatIds: return cost(4'000, 0, {{kFrontTiles, 28'000}});
    case FoldTiles: return cost(4'000, 0, {{kFrontTiles, 10'000}});
    case FoldDeep: return cost(4'000, 0, {{kFrontTiles, 1'000}});
    case FoldAny: return cost(4'000, 0, {{kDeepTiles, 1'000'000}});
    case CoverDraws:
    case CoverPixels:
    case CoverDeep: return cost(8'000, 0, {{kFrontTiles, 5'000}, {kSegments, 3'000}});
    case GatherReport: return cost(4'000, 0, {});
    case PackLayer: return cost(8'000, 0, {{kFrontTiles, 10'000}});
    case LayTiles: return cost(8'000, 0, {{kFrontTiles, 10'000}});
    case Edged: {
      Cost c = cost(16'000, 0, {{kFrontTiles, 60'000}});
      c.dispatches = 2 * V_KINDS + 3;
      return c;
    }
    default: break;
  }
  throw std::logic_error("coverage2d: no such kernel");
}

=======
// Guesses on both classes: about twice the least times of the densest
// illustration frame on the L4 at held clocks (2026-12-22, g-dispatch.md),
// and twenty times that on the Mac, where no pass of these has been timed.
Cost price(Kernel k, gpu::DeviceClass device_class) {
  const uint64_t scale = device_class == gpu::DeviceClass::AppleTile ? 20 : 1;
  const auto cost = [&](uint64_t fixed_ns, uint64_t unit_ps, std::vector<std::pair<const char*, uint64_t>> counts) {
    Cost c;
    c.fixed = Cost::Fs::fs(fixed_ns * 1'000'000 * scale);
    c.unit = Cost::Fs::fs(unit_ps * 1'000 * scale);
    for (const auto& [name, ps] : counts) c.counts.push_back({name, Cost::Fs::fs(ps * 1'000 * scale)});
    return c;
  };
  switch (k) {
    case BinDraws: return cost(4'000, 6'000, {});
    case BinPrep: return cost(4'000, 0, {{kFrontDraws, 1'000}});
    case BinCurves: return cost(4'000, 20'000, {});
    case BinCount: return cost(4'000, 40'000, {});
    case BinRows: return cost(4'000, 20'000, {{kPathTiles, 300}});
    case BinScan: return cost(4'000, 0, {{kFrontTiles, 4'000}});
    case BinPlace: return cost(4'000, 40'000, {{kPathTiles, 300}});
    case Records: return cost(4'000, 0, {{kFrontTiles, 1'000}});
    case FineOne: return cost(8'000, 0, {{kFrontTiles, 5'000}, {kSegments, 3'000}});
    case FineBatch: return cost(16'000, 0, {});
    case FineAny: return cost(16'000, 0, {});
    case FlatIds: return cost(4'000, 0, {{kFrontTiles, 28'000}});
    case FoldTiles: return cost(4'000, 0, {{kFrontTiles, 10'000}});
    case FoldDeep: return cost(4'000, 0, {{kFrontTiles, 1'000}});
    case FoldAny: return cost(4'000, 0, {{kDeepTiles, 1'000'000}});
    case CoverDraws:
    case CoverPixels:
    case CoverDeep: return cost(8'000, 0, {{kFrontTiles, 5'000}, {kSegments, 3'000}});
    case GatherReport: return cost(4'000, 0, {});
    case PackLayer: return cost(8'000, 0, {{kFrontTiles, 10'000}});
    case LayTiles: return cost(8'000, 0, {{kFrontTiles, 10'000}});
    case Edged: {
      Cost c = cost(16'000, 0, {{kFrontTiles, 60'000}});
      c.dispatches = V_ARGS + 1;
      return c;
    }
    default: break;
  }
  throw std::logic_error("coverage2d: no such kernel");
}

>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
// What a layer's node does with the overlay it drew.
void plan_pack(Fragment& f, const PlanContext& pc, bool folds, bool cards) {
  using enum gpu::Access;
  constexpr auto Bytes = gpu::SlotKind::Bytes;
  f.slots.insert(f.slots.end(), {{"pixels"}, {"tiles"}, {"pack start", Bytes, gpu::Memory::Stream}, {"pack report"}, {"pack found", Bytes, gpu::Memory::Readback}});
  const auto own = [&](LayerSlot s) { return SlotRef::own(layer_slot(s, folds)); };
  f.slots[layer_slot(LayerPixels, folds)].lifetime_local = f.slots[layer_slot(LayerTiles, folds)].lifetime_local = true;
  const auto copy = [&](const char* name, LayerSlot from, LayerSlot to) {
    PassTemplate p;
    p.name = name;
    p.kind = gpu::PassKind::Copy;
    p.uses = {{own(from), Read, gpu::kStageCopy}, {own(to), Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(p));
  };
  copy(kPackStart, ReportStart, PackReport);
  PassTemplate p;
  p.name = kLayerPack;
  p.cost = price(PackLayer, pc.device_class);
  p.uses = {{own(LayerPixels), Read, gpu::kStageCompute}, {own(LayerTiles), Read, gpu::kStageCompute},
            {SlotRef::output(Port::Main), Write, gpu::kStageCompute}, {own(PackReport), ReadWrite, gpu::kStageCompute},
            {SlotRef::own(Report), Read, gpu::kStageCompute}};
  if (cards) p.uses.push_back({SlotRef::own(Constants), Read, gpu::kStageCompute});  // the strips' words
  f.passes.push_back(std::move(p));
  copy(kPackReport, PackReport, ReportFound);
  f.judged[0].readbacks.push_back(layer_slot(ReportFound, folds));
  f.capacities = {kLayerWords};
}

// What a member draws: a step, a part of a layer, or the cards that change (drawn_cards.h) or the parts that one frame reads
// (frame_parts.h), each as a layer's part, all of them in each pass; or the pictures of the layers that change (drawn_layers.h), likewise, each into its own tiles.
// Soft: the blurred pictures that a frame draws for itself (drawn_soft.h), each into scratch, and then blurred.
enum class What : U { Step, Layer, Cards, Parts, Pictures, Soft };

void plan_soft(Fragment& f) {
  using enum gpu::Access;
  f.slots.insert(f.slots.end(), {{"pixels"}, {"tiles"}, {"half blurred"}});
  const auto own = [&](LayerSlot s) { return SlotRef::own(layer_slot(s, true)); };
  for (const LayerSlot s : {LayerPixels, LayerTiles, HalfBlurred}) f.slots[layer_slot(s, true)].lifetime_local = true;
  Cost cost;  // guesses: about twice what a frame of eighteen took on the L4
  cost.fixed = Cost::Fs::fs(20'000'000'000);
  PassTemplate p;
  p.name = kSoftAlong, p.cost = cost;
  p.uses = {{own(LayerPixels), Read, gpu::kStageCompute}, {own(LayerTiles), Read, gpu::kStageCompute}, {own(HalfBlurred), Write, gpu::kStageCompute}, {SlotRef::own(Report), Read, gpu::kStageCompute}};
  f.passes.push_back(p);
  p.name = kSoftAcross;
  p.uses = {{own(HalfBlurred), Read, gpu::kStageCompute}, {SlotRef::output(Port::Main), Write, gpu::kStageCompute}};
  f.passes.push_back(std::move(p));
}

Fragment plan(std::span<const NodeShape> shapes, const PlanContext& pc, const Options& o, bool folds, What what) {
  const bool layer = what == What::Layer || what == What::Cards || what == What::Parts, several = what != What::Step && what != What::Layer;
  const bool soft = what == What::Soft, gathered = soft || what == What::Pictures;
  using enum gpu::Memory;
  constexpr auto Bytes = gpu::SlotKind::Bytes;
  const bool ids = shapes.front().ids;
  const U layers = folds && !layer && !soft ? layers_of(shapes.front()) : 0, views = folds && what == What::Step ? views_of(shapes.front()) : 0;
  Fragment f;
  f.cpu = true;
  f.slots = {{"constants", Bytes, Stream}, {"draws", Bytes, Stream}, {"paths", Bytes, Stream},
             {"work"}, {"report"}, {"found", Bytes, Readback}};
  if (folds) f.slots.insert(f.slots.end(), {{"cover"}, {"places"}});
  // P0 clears what the passes add to, and each reads only what one before it
  // wrote. Neither slot holds a bump pool's header: their counts are proven.
  f.slots[Work].lifetime_local = f.slots[Report].lifetime_local = true;
  if (folds) f.slots[Cover].lifetime_local = f.slots[Places].lifetime_local = true;
  for (const Stage& s : stages(folds)) {
    if (s.kernel == FlatIds && !ids) continue;
    if (s.kernel == PicturePlaces) {
      f.passes.push_back(places_pass(pc.device_class, Draws, Places, shapes.front()));
      continue;
    }
    PassTemplate p;
    p.name = s.name;
    p.cost = price(s.kernel, pc.device_class, o.front_parts);
    for (const CostRow& row : o.costs)
      if (row.device_class == pc.device_class) {
        const U most = p.cost->dispatches;
        p.cost = row.compose, p.cost->dispatches = std::max(p.cost->dispatches, most);
      }
    // On apple_tile a price says what the whole pass takes, which no cut would make less; none of these is long there.
    if (s.groups && !several && pc.device_class != gpu::DeviceClass::AppleTile) p.cut = CutAxis{s.groups, 1, std::nullopt};
    for (const Operand& x : s.operands) {
      if (x.role == Ids && !ids) continue;
      p.uses.push_back({x.role < kOwn       ? SlotRef::own(x.role)
                        : layer || soft     ? SlotRef::own(layer_slot(x.role == Pixels ? LayerPixels : LayerTiles, folds))
                        : x.role == Pixels ? SlotRef::output(Port::Main, regions::OverlayPixels)
                        : x.role == Tiles  ? SlotRef::output(Port::Main, regions::OverlayTiles)
                                           : SlotRef::output(Port::Ids),
                        x.access, x.stages});
    }
    if (s.kernel == Edged && !layer) read_shaded(p, shapes.front());
    if (s.kernel == Edged && (layers || views)) read_products(f, p, 0, layers, views);
    f.passes.push_back(std::move(p));
  }
  PassTemplate p;
  p.name = kReportPass;
  p.kind = gpu::PassKind::Copy;
  if (gathered) p.kind = gpu::PassKind::Compute, p.cost = price(GatherReport, pc.device_class);
  const U stage = gathered ? gpu::kStageCompute : gpu::kStageCopy;
  p.uses = {{SlotRef::own(Report), gpu::Access::Read, stage}, {SlotRef::own(Found), gpu::Access::Write, stage}};
  f.passes.push_back(std::move(p));
  f.judged = {{"front passes", {Found}}};
  f.abreast = what == What::Step;  // a shutter's steps; of layers the scratch of one serves the next (layer_sizes)
  if (what == What::Step && folds) f.capacities = {kCoverPixels, kCoverChunks};
  if (layer) plan_pack(f, pc, folds, what == What::Cards);
  if (soft) plan_soft(f);
  f.node_capacities = what == What::Layer;  // what one part needs says nothing of another, and learned from it would fill the store
  if (several)
    for (PassTemplate& each : f.passes) {
      const U room = shapes.front().param(kCardsRoom)->u;
      if (each.name == kPlacesPass) each.cost->dispatches += room;
      else if (each.cost) each.cost->dispatches *= room;
    }
  return f;
}

bool fits(const FitContext& c, uint64_t from, bool folds) {
  try {
    const regions::FrameContext& ctx = regions::FrameContext::from(c.frame);
    const ir::Hash step = step_of(c.nodes);
    if (from && frame_data(ctx).light_steps() == LightSteps::Gpu) from = 1;
    // Before the input is laid out, which a step left to the CPU does without. The CPU would draw every step of the frame,
    // so together they have the points.
    uint64_t points = from ? frame_data(ctx).points(step, ctx) : 0;
    if (points && points < from) points = frame_data(ctx).points(ctx);
    if (points < from)
      return c.within("path points short of what the front passes are for", from - points, 0);
    const FrontData* front = frame_data(ctx).front(step, ctx);
    if (!front) return c.within("a step the frame does not have", 1, 0);
    const Upload& u = front->upload;
    if (!u) return c.within(u.refusal, 1, 0);
    if (u.paints.places.size() > kMostPlaces) return c.within("pictures", u.paints.places.size(), kMostPlaces);
    if (u.folds != folds) return c.within(folds ? "a step of solid draws without groups" : "a step with groups or paints", 1, 0);
    return c.within(front_counts(u));
  } catch (const std::exception&) {
    return c.within("invalid frame data", 1, 0);  // the other member says of what kind
  }
}

void front_sizes(const Upload& u, Sizes& s) {
  s.slots = {4 * kConstantWords, std::max<uint64_t>(u.draws.size() * sizeof(bin::Draw) + 4 * u.table_words(), 4), std::max<uint64_t>(4ull * u.path_words, 4),
             4ull * u.bounds.work_words, 4ull * u.bounds.report_words, 4 * K_WORDS};
  if (u.folds) s.slots.insert(s.slots.end(), {4ull * u.bounds.cover_words, places_bytes(u.paints)});
  s.counts = front_counts(u);
}

const LayerData& layers(const regions::FrameContext& ctx) {
  if (!ctx.producers.layers) throw std::invalid_argument("the frame context holds no layers (coverage2d::LayerData::make)");
  return *ctx.producers.layers;
}
// Of a layer's part, asked in every frame that reads it.
std::shared_ptr<const LayerFacts> layer_facts(const void* frame, std::span<const Node* const> nodes) {
  const auto& ctx = regions::FrameContext::from(frame);
  return layers(ctx).facts(layer_name(nodes.front()->params), ctx.resources);
}
bool fits_layer(const FitContext& c, bool folds) {
  try {
    const auto in = layer_facts(c.frame, c.nodes);
    if (!in) return c.within("a layer the frame does not have", 1, 0);
    if (!in->error.empty()) return c.within(in->error, 1, 0);
    if (in->packed) return c.within("a layer that the front passes cannot take", 1, 0);
    if (in->folds != folds) return c.within(folds ? "a layer of solid draws without groups" : "a layer with groups or paints", 1, 0);
    return c.within(in->counts);
  } catch (const std::exception&) {
    return c.within("invalid frame data", 1, 0);
  }
}
// The words its product has room for: as counted on the host, or as a pass found, which the largest of another node's may
// be too, so no more than it can take; or that at once (LayerData::whole).
uint64_t layer_words(const SizeContext& c, const LayerFacts& in) {
  if (!in.packed && layers(regions::FrameContext::from(c.frame)).whole(layer_name(c.nodes.front()->params).content)) return in.most_words;
  return in.packed ? in.words : std::min<uint64_t>(in.most_words, std::max<uint64_t>(in.words, c.demand(0).value_or(0)));
}
std::vector<std::vector<uint64_t>> layer_outputs(const SizeContext& c) {
  const auto in = layer_facts(c.frame, c.nodes);
  return {{in && in->error.empty() ? 4 * (in->place.first() + layer_words(c, *in)) : 16}};
}
Sizes layer_sizes(const SizeContext& c) {
  Sizes s;
  try {
    const auto& ctx = regions::FrameContext::from(c.frame);
    const LayerInput* in = layers(ctx).build(layer_name(c.nodes.front()->params), ctx.resources);
    if (!in) s.error = "the frame has no layer of the node's hash";
    else s.error = in->facts->error;
    if (!s.error.empty()) return s;
    const LayerPlace& place = in->facts->place;
    front_sizes(in->upload, s);
    const U width = LAYER_TILE * place.drawn_across, height = LAYER_TILE * place.drawn_down;
    s.slots.insert(s.slots.end(), {regions::overlay_pixel_bytes(width, height), regions::overlay_tile_bytes(width, height),
                                   4 * LAYER_REPORT_WORDS, 4 * LAYER_REPORT_WORDS, 4 * LAYER_REPORT_WORDS});
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    // A frame may make many parts, one after another, and scratch of one size is one buffer for all of them (the graph's
    // reuse, of slots that are equal in bytes): so in powers of two, which hold all sizes in twice the largest.
    const bool folds = in->upload.folds;
    std::vector<U> scratch{Work, Report, layer_slot(LayerPixels, folds), layer_slot(LayerTiles, folds)};
    if (folds) scratch.insert(scratch.end(), {Cover, Places});
    for (const U slot : scratch) s.slots[slot] = std::max(s.slots[slot], std::min(std::bit_ceil(s.slots[slot]), limit));
    if (const uint64_t largest = std::ranges::max(s.slots); largest > limit)
      s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "coverage2d: a layer could not be laid out";
  }
  return s;
}

const DrawnCards& drawn_cards(const void* frame) {
  const auto& ctx = regions::FrameContext::from(frame);
  if (!ctx.producers.drawn) throw std::invalid_argument("the frame context holds no drawn cards (coverage2d::DrawnCards)");
  return *ctx.producers.drawn;
}
// What a node that draws several layers' parts draws: the cards that change, or parts that one frame reads.
struct Several {
  struct One {
    const Upload* upload;
    const LayerPlace* place;
    uint64_t first;  // of its words in the product, in bytes
    U words;
    const DrawnCard* plane = nullptr;  // one with strips, each of which comes after it where it shows something
    bool light = false;                // a drawing on a plane, or a strip of it
  };
  std::vector<One> all;
  bool folds = false;
  uint64_t bytes = 0;  // of the product
};
Several several_of(const void* frame, std::span<const Node* const> nodes) {
  Several out;
  if (nodes.front()->kind->id == kCardsKind) {
    const DrawnCards& cards = drawn_cards(frame);
    const DrawnCards::Maker* maker = cards.find(nodes.front()->params[0].hash);
    if (!maker) throw std::invalid_argument("the frame context holds no such cards (coverage2d::DrawnCards)");
    for (const uint32_t i : maker->cards) {
      const DrawnCard& c = cards.cards()[i];
      out.all.push_back({&cards.laid()[i].upload, &c.place, cards.laid()[i].first, cards.laid()[i].words, c.rows.empty() ? nullptr : &c, c.light});
      for (size_t k = 0; k < c.rows.size(); ++k)
        if (c.rows[k].place.drawn_across) out.all.push_back({&cards.laid()[i].rows[k], &c.rows[k].place, 0, 0, nullptr, c.light});
    }
    out.folds = maker->folds, out.bytes = maker->bytes;
    return out;
  }
  const auto& ctx = regions::FrameContext::from(frame);
  const FrameParts::Maker* maker = ctx.producers.parts ? ctx.producers.parts->find(nodes.front()->params[0].hash) : nullptr;
  if (!maker) throw std::invalid_argument("the frame context holds no such parts (coverage2d::FrameParts)");
  for (const uint32_t i : maker->parts) {
    const FrameParts::Part& p = ctx.producers.parts->parts()[i];
    out.all.push_back({&p.upload, &p.window, p.first, p.words});
  }
  out.folds = maker->folds, out.bytes = maker->bytes;
  return out;
}
// The bytes of one in each slot of a node that draws several.
constexpr U kCardSlots = kOwn + kLayerSlots;
using CardSlots = std::array<uint64_t, kCardSlots>;
// How many tiles the passes draw of it: they keep pixels of no others.
uint64_t drawn_tiles(const Upload& u) {
  const U* w = &u.constants[C_WINDOW];
  return w[2] ? uint64_t(w[2] - w[0]) * (w[3] - w[1]) : uint64_t(u.constants[C_TX]) * u.constants[C_TY];
}
CardSlots card_slots(const Several::One& one) {
  Sizes own;
  front_sizes(*one.upload, own);
  own.slots[Found] = own.slots[Report];  // read back whole
  own.slots.insert(own.slots.end(), {drawn_tiles(*one.upload) * kTilePixels, regions::overlay_tile_bytes(LAYER_TILE * one.place->drawn_across, LAYER_TILE * one.place->drawn_down),
                                     4 * LAYER_REPORT_WORDS, 4 * LAYER_REPORT_WORDS, 4 * LAYER_REPORT_WORDS});
  if (one.plane) own.slots[Constants] += 4 * (STRIPS_WORDS + STRIP_WORDS * one.plane->rows.size());
  CardSlots out{};
  std::ranges::copy(own.slots, out.begin());
  return out;
}
// Where each one's bytes start in them, and at the end what they come to. The reports lie at even steps, by which the
// judge finds them.
std::vector<CardSlots> card_places(const Several& of) {
  std::vector<CardSlots> out(of.all.size() + 1);
  uint64_t report = 0;
  for (const auto& one : of.all) report = std::max(report, card_slots(one)[Report]);
  for (size_t i = 0; i < of.all.size(); ++i) {
    CardSlots own = card_slots(of.all[i]);
    own[Report] = own[Found] = report;
    for (U k = 0; k < kCardSlots; ++k) out[i + 1][k] = out[i][k] + (k >= layer_slot(ReportStart, of.folds) ? own[k] : (own[k] + 255) & ~uint64_t(255));
  }
  return out;
}
// By dispatches of its own each. Packing a card reads the tiles of its strips, which come after it and are not packed.
std::vector<Count> several_counts(const Several& of) {
  std::vector<Count> all;
  uint64_t strips = 0;
  for (size_t i = of.all.size(); i-- > 0;) {
    std::vector<Count> own = front_counts(*of.all[i].upload);
    uint64_t& pack = std::ranges::find(own, std::string_view(kPackTime), [](const Count& n) { return std::string_view(n.name); })->total;
    if (of.all[i].place->across) pack += std::exchange(strips, 0);
    else strips += pack;
    join_counts(all, own);
  }
  return all;
}
bool fits_several(const FitContext& c, bool folds) {
  try {
    const Several of = several_of(c.frame, c.nodes);
    if (!c.within(folds ? "drawings of solid draws without groups" : "drawings with groups or paints", of.folds != folds, 0)) return false;
    if (!c.hard_ceiling_ps) return true;  // vulkan_core has none, and nothing to look up
    return c.within(several_counts(of));
  } catch (const std::exception&) {
    return c.within("invalid frame data", 1, 0);
  }
}
std::vector<std::vector<uint64_t>> card_outputs(const SizeContext& c) { return {{std::max<uint64_t>(several_of(c.frame, c.nodes).bytes, 16)}}; }
Sizes card_sizes(const SizeContext& c) {
  Sizes s;
  try {
    const Several of = several_of(c.frame, c.nodes);
    const auto all = card_places(of).back();
    s.slots.assign(all.begin(), all.begin() + layer_slot(LayerPixels, of.folds) + kLayerSlots);
    uint64_t places = 0;
    for (const auto& one : of.all) places += one.upload->paints.places.size();
    s.counts = several_counts(of);
    if (places > kMostPlaces) s.error = "coverage2d: more than " + std::to_string(kMostPlaces) + " pictures in the parts";
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    // As a part's own node: the frame's others take the same scratch after it.
    if (c.nodes.front()->kind->id == kPartsKind) {
      std::vector<U> scratch{Work, Report, layer_slot(LayerPixels, of.folds), layer_slot(LayerTiles, of.folds)};
      if (of.folds) scratch.insert(scratch.end(), {Cover, Places});
      for (const U slot : scratch) s.slots[slot] = std::max(s.slots[slot], std::min(std::bit_ceil(s.slots[slot]), limit));
    }
    if (const uint64_t largest = std::ranges::max(s.slots); largest > limit)
      s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "coverage2d: the cards could not be laid out";
  }
  return s;
}

// The pictures of the layers that change: what each takes of the node's slots, by role.
CardSlots picture_slots(const Upload& u) {
  Sizes own;
  front_sizes(u, own);
  CardSlots out{};
  std::ranges::copy(own.slots, out.begin());
  return out;
}
const FrontData& picture_front(const FrameData& data, size_t i) {
  const FrontData* front = data.find_front_picture(i);
  if (!front || !front->upload) throw std::logic_error("coverage2d: a layer's picture that does not fit the front passes");
  return *front;
}
// Where each picture's bytes start in them, and at the end what they come to. The reports are read back one behind another.
std::vector<CardSlots> picture_places(const FrameData& data) {
  const size_t n = data.pictures()->pictures().size();
  std::vector<CardSlots> out(n + 1);
  for (size_t i = 0; i < n; ++i) {
    const CardSlots own = picture_slots(picture_front(data, i).upload);
    for (U k = 0; k < kCardSlots; ++k) out[i + 1][k] = out[i][k] + (k == Found ? own[k] : (own[k] + 255) & ~uint64_t(255));
  }
  return out;
}
bool fits_pictures(const FitContext& c, bool folds) {
  try {
    const auto& ctx = regions::FrameContext::from(c.frame);
    const FrameData& data = frame_data(ctx);
    const DrawnLayers& all = drawn_layers(ctx);
    if (all.folds() != folds) return c.within(folds ? "pictures of solid draws without groups" : "pictures with groups or paints", 1, 0);
    std::vector<Count> together;
    for (size_t i = 0; i < all.pictures().size(); ++i) {
      const Upload& u = data.front_picture(i, ctx).upload;
      if (!u) return c.within(u.refusal, 1, 0);
      if (u.folds != folds) return c.within("a picture with groups or paints among those without", 1, 0);
      if (u.paints.places.size() > kMostPlaces) return c.within("pictures", u.paints.places.size(), kMostPlaces);
      if (c.hard_ceiling_ps) join_counts(together, front_counts(u));
    }
    return !c.hard_ceiling_ps || c.within(together);
  } catch (const std::exception&) {
    return c.within("invalid frame data", 1, 0);
  }
}
Sizes sizes_pictures(const SizeContext& c) {
  Sizes s;
  try {
    const auto& ctx = regions::FrameContext::from(c.frame);
    const FrameData& data = frame_data(ctx);
    const DrawnLayers& all = drawn_layers(ctx);
    uint64_t places = 0;
    for (size_t i = 0; i < all.pictures().size(); ++i) {
      const Upload& u = data.front_picture(i, ctx).upload;
      if (!u) s.error = "coverage2d: " + u.refusal;
      if (!s.error.empty()) return s;
      places += u.paints.places.size();
      const auto own = front_counts(u);
      join_counts(s.counts, own);
    }
    if (places > kMostPlaces) s.error = "coverage2d: more than " + std::to_string(kMostPlaces) + " pictures in the layers";
    if (!s.error.empty()) return s;
    const auto of = picture_places(data).back();
    s.slots.assign(of.begin(), of.begin() + (all.folds() ? kOwn : U(Cover)));
    for (uint64_t& n : s.slots) n = std::max<uint64_t>(n, 16);
    if (all.folds() && !all.names().empty()) s.slots.push_back(picture_table_bytes(all));
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    if (const uint64_t largest = std::max(std::ranges::max(s.slots), all.tiles() * kTilePixels); largest > limit)
      s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "coverage2d: the layers' pictures could not be laid out";
  }
  return s;
}

// The blurred pictures of a node, and where each one's bytes start in its slots; at the end what they come to.
struct SoftOf {
  std::vector<const DrawnSoft::Picture*> all;
  uint64_t bytes = 0;  // of the product
};
SoftOf soft_pictures(const void* frame, std::span<const Node* const> nodes) {
  const auto& soft = frame_data(regions::FrameContext::from(frame)).soft();
  const DrawnSoft::Maker* maker = soft ? soft->find(nodes.front()->params[0].hash) : nullptr;
  if (!maker) throw std::invalid_argument("the frame has no such blurred pictures (coverage2d::DrawnSoft)");
  SoftOf out{{}, maker->bytes};
  for (const uint32_t i : maker->pictures) out.all.push_back(&soft->pictures()[i]);
  return out;
}
std::vector<CardSlots> soft_places(const SoftOf& of) {
  std::vector<CardSlots> out(of.all.size() + 1);
  for (size_t i = 0; i < of.all.size(); ++i) {
    const CellsJob& job = of.all[i]->of->job;
    CardSlots own = picture_slots(of.all[i]->upload);
    own[layer_slot(LayerPixels, true)] = drawn_tiles(of.all[i]->upload) * kTilePixels;
    own[layer_slot(LayerTiles, true)] = regions::overlay_tile_bytes(job.width, job.height);
    own[layer_slot(HalfBlurred, true)] = uint64_t(job.width) * job.height * (job.mean.colour ? 8 : 4);
    for (U k = 0; k < kCardSlots; ++k) out[i + 1][k] = out[i][k] + (k == Found ? own[k] : (own[k] + 255) & ~uint64_t(255));
  }
  return out;
}
bool fits_soft(const FitContext& c) {
  try {
    soft_pictures(c.frame, c.nodes);
    return true;
  } catch (const std::exception&) {
    return c.within("invalid frame data", 1, 0);
  }
}
std::vector<std::vector<uint64_t>> soft_outputs(const SizeContext& c) { return {{std::max<uint64_t>(soft_pictures(c.frame, c.nodes).bytes, 16)}}; }
Sizes soft_sizes(const SizeContext& c) {
  Sizes s;
  try {
    const SoftOf of = soft_pictures(c.frame, c.nodes);
    const auto all = soft_places(of).back();
    s.slots.assign(all.begin(), all.begin() + layer_slot(HalfBlurred, true) + 1);
    for (uint64_t& n : s.slots) n = std::max<uint64_t>(n, 16);
    for (const auto* p : of.all) {
      const auto own = counts(p->upload);
      if (s.counts.empty()) s.counts = own;
      else for (size_t k = 0; k < own.size(); ++k) s.counts[k].total += own[k].total;
    }
    // In powers of two, so that nodes of one frame, and of the frames after it, take the same scratch.
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    for (const U slot : {U(Work), U(Report), U(Cover), U(Places), layer_slot(LayerPixels, true), layer_slot(LayerTiles, true), layer_slot(HalfBlurred, true)})
      s.slots[slot] = std::max(s.slots[slot], std::min(std::bit_ceil(s.slots[slot]), limit));
    if (const uint64_t largest = std::max(std::ranges::max(s.slots), of.bytes); largest > limit)
      s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "coverage2d: the blurred pictures could not be laid out";
  }
  return s;
}

// What a node draws, and at what size.
struct Drawing {
  const Upload& upload;
  U width, height;
  const LayerPlace* layer = nullptr;
  CardSlots at{};    // where its own bytes start in the node's slots
  uint64_t out = 0;  // and in the product
  uint64_t words = 0;  // that a layer's tiles have there
  uint64_t tile = 0;   // of a picture among several: the first of its tiles in the overlay
  const DrawnCard* plane = nullptr;  // Several::One's
  bool light = false;
  const CellsJob* soft = nullptr;  // it is a blurred picture
};
const Upload& upload(const void* frame, std::span<const Node* const> nodes);
Drawing drawing(const void* frame, std::span<const Node* const> nodes, U width, U height) {
  if (nodes.front()->kind->id != kLayerKind) return {upload(frame, nodes), width, height};
  const auto& ctx = regions::FrameContext::from(frame);
  const LayerInput* in = ctx.producers.layers ? ctx.producers.layers->find(layer_name(nodes.front()->params)) : nullptr;
  if (!in || !in->facts->error.empty()) throw std::logic_error("coverage2d: a layer that was not sized");
  const LayerPlace& at = in->facts->place;
  return {in->upload, LAYER_TILE * at.drawn_across, LAYER_TILE * at.drawn_down, &at, {}, 0, 0, 0};
}
std::vector<Drawing> drawings(const void* frame, std::span<const Node* const> nodes, const Sizes& sizes, U width, U height) {
  std::vector<Drawing> out;
  if (nodes.front()->kind->id == kLayersKind) {
    const FrameData& data = frame_data(regions::FrameContext::from(frame));
    const auto& all = data.pictures()->pictures();
    const auto places = picture_places(data);
    for (size_t i = 0; i < all.size(); ++i)
      out.push_back({picture_front(data, i).upload, all[i].width, all[i].height, nullptr, places[i], 0, 0, all[i].tile});
    return out;
  }
  if (nodes.front()->kind->id == kSoftKind) {
    const SoftOf of = soft_pictures(frame, nodes);
    const auto places = soft_places(of);
    for (size_t i = 0; i < of.all.size(); ++i) {
      const DrawnSoft::Picture& p = *of.all[i];
      out.push_back({p.upload, p.of->job.width, p.of->job.height, nullptr, places[i], p.first, 0, 0, nullptr, false, &p.of->job});
    }
    return out;
  }
  if (nodes.front()->kind->id != kCardsKind && nodes.front()->kind->id != kPartsKind) {
    out.push_back(drawing(frame, nodes, width, height));
    if (out[0].layer) out[0].words = sizes.output_bytes.at(0).at(0) / 4 - out[0].layer->first();
    return out;
  }
  const Several of = several_of(frame, nodes);
  const auto places = card_places(of);
  for (size_t i = 0; i < of.all.size(); ++i) {
    const auto& one = of.all[i];
    out.push_back({*one.upload, LAYER_TILE * one.place->drawn_across, LAYER_TILE * one.place->drawn_down, one.place, places[i], one.first, one.words, 0, one.plane, one.light});
  }
  return out;
}

const Upload& upload(const void* frame, std::span<const Node* const> nodes) {
  const FrontData* front = frame_data(regions::FrameContext::from(frame)).find_front(step_of(nodes));
  if (!front || !front->upload) throw std::logic_error("coverage2d: a step that does not fit the front passes");
  return front->upload;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const regions::FrameContext& ctx = regions::FrameContext::from(c.frame);
    const FrontData* front = frame_data(ctx).front(step_of(c.nodes), ctx);
    if (!front) s.error = "the frame has no overlay step of the node's hash";
    else if (!front->upload) s.error = "coverage2d: " + front->upload.refusal;
    else if (ctx.settings.output_width != c.width || ctx.settings.output_height != c.height)
      s.error = "coverage2d: the step was not laid out at the node's size";
    else s.error = shaded_error(ctx, c.nodes);
    if (!s.error.empty()) return s;
    const Upload& u = front->upload;
    front_sizes(u, s);
    if (u.rough) {  // room for what was asked, else for what steps before took and some more, else for what such steps take
      const auto room = [&](U capacity, U most, U first) {
        const uint64_t learned = capacity < c.learned.size() ? c.learned[capacity].value_or(first) : first;
        return U(std::min<uint64_t>(most, c.demanded(capacity) ? learned : learned + learned / 4));
      };
      const U* first = &u.constants[C_PROMISE];
      const U pixels = room(0, u.bounds.pixels, first[B_PIXELS]), chunks = room(1, u.bounds.chunk_words, first[B_CHUNK_WORDS]);
      auto constants = u.constants;
      s.slots[Cover] = 4 * std::max<uint64_t>(u.bounds.cover_words, bin::lay_cover(constants, u.bounds, pixels, chunks));
      s.counts.push_back({kCoverPixels, pixels, std::nullopt});  // from which `cpu` lays it out alike
      s.counts.push_back({kCoverChunks, chunks, std::nullopt});
    }
    if (const size_t layers = product_count(c), views = view_count(c.nodes); (layers || views) && u.folds) s.slots.push_back(product_table_bytes(0, layers, views));
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    const uint64_t largest = std::max(std::ranges::max(s.slots), regions::overlay_pixel_bytes(c.width, c.height));
    if (largest > limit)
      s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "coverage2d: the step could not be laid out";
  }
  return s;
}

// layer_layout.h's of a drawing's strips: of those that show something the drawings are the ones after it.
std::vector<U> strip_words(const DrawnCard& c, const Drawing* own) {
  const auto real = [](double v) { return std::bit_cast<U>(float(v)); };
  const PlaneStrips& s = c.strips;
  const double from = std::floor(s.at);
  std::vector<U> out{U(c.rows.size()), U(s.turned), real(s.slope), real(s.at - from), real(s.side), U(int(from)), U(LAYER_TILE * c.place.x), U(LAYER_TILE * c.place.y)};
  const Drawing* row = own;
  for (size_t i = 0; i < c.rows.size(); ++i) {
    const LayerPlace& p = c.rows[i].place;
    const auto& strip = s.all[i];
    if (!p.drawn_across) {
      out.insert(out.end(), {strip.cells, real(strip.from), real(strip.to), 0, 0, 0, 0, 0, 0, 0, 0, 0});
      continue;
    }
    ++row;
    out.insert(out.end(), {strip.cells, real(strip.from), real(strip.to), U(LAYER_TILE * p.x), U(LAYER_TILE * p.y + int(strip.cells) * int(s.first(i) - from)), p.drawn_across,
                           U(row->at[layer_slot(LayerPixels, own->upload.folds)] / 16), U(row->at[layer_slot(LayerTiles, own->upload.folds)] / 16), p.drawn_down, U((row->at[Report] - own->at[Report]) / 4), 0, 0});
  }
  if (out.size() != STRIPS_WORDS + STRIP_WORDS * c.rows.size()) throw std::logic_error("coverage2d: a strip's words");
  return out;
}

void cpu(const CpuContext& c) {
  static const auto pattern = bin::fine_pattern();
  static_assert(sizeof pattern == 4 * kPatternWords);
  const auto all = drawings(c.frame, c.nodes, c.sizes, 0, 0);
  for (const Drawing& d : all) {
    const Upload& u = d.upload;
    const auto to = [&](U slot) { return c.stream[slot].data() + (slot < kCardSlots ? d.at[slot] : 0); };
    if (d.layer) {
      const U start[LAYER_REPORT_WORDS] = {0, U(d.words)};
      std::memcpy(to(layer_slot(ReportStart, u.folds)), start, sizeof start);
    }
    auto constants = u.constants;
    if (u.rough) {
      const auto room = [&](std::string_view name) { return U(std::ranges::find(c.sizes.counts, name, &Count::name)->total); };
      bin::lay_cover(constants, u.bounds, room(kCoverPixels), room(kCoverChunks));
    }
    std::memcpy(to(Constants), constants.data(), sizeof constants);
    std::memcpy(to(Constants) + sizeof u.constants, pattern.data(), sizeof pattern);
    if (d.plane) {
      const auto words = strip_words(*d.plane, &d);
      std::memcpy(to(Constants) + 4 * kConstantWords, words.data(), 4 * words.size());
    }
    if (!u.draws.empty()) std::memcpy(to(Draws), u.draws.data(), u.draws.size() * sizeof(bin::Draw));
    if (!u.tables.empty()) std::memcpy(to(Draws) + u.draws.size() * sizeof(bin::Draw), u.tables.data(), 4 * u.tables.size());
    if (u.folds) u.paints.put_pictures(to(Draws) + u.places_at());
    bin::write_paths(u, c.stream[Paths].subspan(d.at[Paths]));
    count_stream(4 * kConstantWords + u.draws.size() * sizeof(bin::Draw) + 4 * u.table_words() + 4ull * u.path_words);
  }
}

// What tells a kernel which part of its list to draw, and in how many it is drawn (coverage2d_parts.slang).
U parts_word(U part, U parts) { return parts > 1 ? part << 1 | parts << 16 : 0; }

// The lists of layTiles, by the records member's kernels. Each writes tiles or pixels that no other does. `at`: the slots'
// addresses by role, where the drawing's own bytes are; `cover`: the first of those in the cover's slot. `parts`: in how many
// dispatches each list is drawn.
void composite(gpu::PassEncoder& e, const RecordContext& c, const Drawing& d, const std::array<U, Ids + 1>& use, const uint64_t (&at)[Ids + 1],
<<<<<<< HEAD
               uint64_t cover, uint64_t products, U parts) {
||||||| merged common ancestors
               uint64_t cover, uint64_t products) {
=======
               uint64_t cover, uint64_t products, bool exact) {
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
  const Upload& u = d.upload;
  ComposePush p;
  p.tiles = p.words = at[Cover];
  p.paints = at[Draws], p.pixels = at[Pixels], p.records = at[Tiles];
  p.places = at[Places];
  const bool ids = c.tmpl.uses.size() > 5 && c.tmpl.uses[5].slot == SlotRef::output(Port::Ids);
  if (ids) p.ids = e.handle(use[Ids]);
  p.products = products;
  p.width = d.width, p.height = d.height;
  p.count = UINT32_MAX, p.columns = 1;
  p.points = point_samples();
  if (const U* w = &u.constants[C_WINDOW]; w[2]) p.empties = w[0] | w[1] << 16, p.flats = w[2] - w[0];
  p.base = (u.constants[C_BASE + 3] ? u.constants[C_ROWS] + u.rows + 1 : 0) | (u.constants[C_ABOVE] ? COMPOSE_ABOVE : 0) | (exact ? COMPOSE_EXACT : 0) | (u.constants[C_CELLS] ? COMPOSE_CELLS : 0) | U(ids) << 31;
  p.ends = u.constants[C_ENDS];
  const U tiles = u.constants[C_TX] * u.constants[C_TY];
  const auto draw = [&](U k, U args, U list) {
    p.list = u.constants[C_COVER + V_LISTS] + 2 * list * tiles;
    for (U part = 0; part < parts; ++part) {
      p.values = parts_word(part, parts);
      e.dispatchIndirect(c.pipelines[k], &p, sizeof p, use[Cover], cover + 12ull * args);
    }
  };
<<<<<<< HEAD
  constexpr Kernel kinds[2 * V_KINDS] = {Edged, Few, Many, DrawnPaint, EdgedComplex, FewComplex, ManyComplex, DrawnComplex};
  const auto of = [&](Kernel k) { return d.light ? card_kernel(CardLevels + (k - Edged), true) : U(k); };
  for (U k = 0; k < 2 * V_KINDS; ++k) draw(of(kinds[k]), k, k);
  const Kernel values = u.constants[C_ABOVE] || u.further ? DrawnPaint : Many;  // which alone blends what may pass white
  if (ids) draw(values, V_VALUES + 1, V_VALUES);  // their ids; no reader takes the pixels
||||||| merged common ancestors
  constexpr Kernel kinds[2 * V_KINDS] = {Edged, Few, Many, DrawnPaint, EdgedComplex, FewComplex, ManyComplex, DrawnComplex};
  for (U k = 0; k < 2 * V_KINDS; ++k) draw(kinds[k], k, k);
  const Kernel values = u.constants[C_ABOVE] || u.further ? DrawnPaint : Many;  // which alone blends what may pass white
  if (ids) draw(values, V_VALUES + 1, V_VALUES);  // their ids; no reader takes the pixels
=======
  constexpr Kernel kinds[2 * V_KINDS] = {Edged, Few, Many, DrawnPaint, EdgedComplex, ManyComplex, ManyComplex, DrawnComplex};
  for (U k = 0; k < 2 * V_KINDS; ++k) draw(kinds[k], k, k);
  const auto direct = [&](Kernel k, U args, U list) {
    p.list = u.constants[C_COVER + V_LISTS] + 2 * ((list + 1) * tiles - 1);
    e.dispatchIndirect(c.pipelines[k], &p, sizeof p, use[Cover], cover + 12ull * args);
  };
  if (u.lit & FORM_SIMPLE) direct(Lit, V_LIT, V_DRAWN);
  if (u.lit & FORM_BRUSH) direct(Brush, V_BRUSH, V_DRAWN + V_KINDS);
  if (ids) draw(u.constants[C_ABOVE] || u.further || (u.lit & FORM_EVEN) ? DrawnPaint : Many, V_VALUES + 1, V_VALUES);  // their ids; no reader takes the pixels
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
  p.one = V_FIRST - 1;
<<<<<<< HEAD
  draw(of(values), V_VALUES, V_VALUES);
||||||| merged common ancestors
  draw(values, V_VALUES, V_VALUES);
=======
  draw(Values, V_VALUES, V_VALUES);
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
}

void record_pack(RecordContext& c, const std::vector<Drawing>& all) {
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const bool cards = c.nodes.front()->kind->id == kCardsKind;
  for (const Drawing& d : all) {
    const LayerPlace& at = *d.layer;
    if (!at.across) continue;  // a strip
    const auto slot = [&](LayerSlot s) { return d.at[layer_slot(s, d.upload.folds)]; };
    PackPush p{e->address(c.uses[0][0]) + slot(LayerPixels), e->address(c.uses[1][0]) + slot(LayerTiles), e->address(c.uses[2][0]) + d.out,
                     e->address(c.uses[3][0]) + slot(PackReport), e->address(c.uses[4][0]) + d.at[Report],
                     at.drawn_across, at.drawn_down, at.across, at.down, at.skip_x, at.skip_y, at.first()};
    e->bump({c.uses[3][0], slot(PackReport), U(d.words), LAYER_FULL_WORDS});
    if (cards && d.plane) p.strips = e->address(c.uses[5][0]) + d.at[Constants] + 4 * kConstantWords, p.all_pixels = e->address(c.uses[0][0]), p.all_tiles = e->address(c.uses[1][0]);
    e->dispatch(c.pipelines[card_kernel(p.strips ? CardStrips : CardPack, d.upload.folds)], &p, sizeof p, at.across, at.down);
  }
  e->end();
}

void record_soft(RecordContext& c, const std::vector<Drawing>& all) {
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const bool along = c.tmpl.name == kSoftAlong;
  for (const Drawing& d : all) {
    const auto at = [&](size_t use, uint64_t own) { return e->address(c.uses[use][0]) + own; };
    const auto slot = [&](LayerSlot s) { return d.at[layer_slot(s, true)]; };
    SoftPush p{};
    if (along) p.pixels = at(0, slot(LayerPixels)), p.tiles = at(1, slot(LayerTiles)), p.mid = at(2, slot(HalfBlurred)), p.report = at(3, d.at[Report]);
    else p.mid = at(0, slot(HalfBlurred)), p.out = at(1, d.out);
    p.width = d.width, p.height = d.height, p.colour = d.soft->mean.colour;
    for (const Tap& t : along ? d.soft->along : d.soft->across) p.weights[size_t(std::abs(along ? t.x : t.y))] = t.weight;
    if (along) e->dispatch(c.pipelines[SoftAlong], &p, sizeof p, (d.width + 63) / 64, d.height);
    else e->dispatch(c.pipelines[SoftAcross], &p, sizeof p, (d.width + 1) / 2, (d.height + 31) / 32);
  }
  e->end();
}

void record(RecordContext& c, const Options& o) {
  const bool soft = c.nodes.front()->kind->id == kSoftKind;
  const bool pictures = c.nodes.front()->kind->id == kLayersKind, gathered = pictures || soft, several = gathered || c.nodes.front()->kind->id == kCardsKind || c.nodes.front()->kind->id == kPartsKind;
  if (c.tmpl.name == kReportPass && !gathered) {
    c.list.copy(c.pass, 0, 0, several ? c.sizes.slots.at(Found) : 4 * K_WORDS);
    return;
  }
  const auto all = drawings(c.frame, c.nodes, c.sizes, c.width, c.height);
  if (c.tmpl.name == kReportPass) {
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    for (const Drawing& d : all) {
      const uint64_t push[2] = {e->address(c.uses[0][0]) + d.at[Report], e->address(c.uses[1][0]) + d.at[Found]};
      e->dispatch(c.pipelines[d.upload.folds ? U(kAllKernels) : U(kKernels)], push, sizeof push, 1);
    }
    return e->end();
  }
  if (c.tmpl.name == kPackStart || c.tmpl.name == kPackReport) {
    c.list.copy(c.pass, 0, 0, 4 * LAYER_REPORT_WORDS * all.size());
    return;
  }
  if (c.tmpl.name == kLayerPack) return record_pack(c, all);
  if (c.tmpl.name == kSoftAlong || c.tmpl.name == kSoftAcross) return record_soft(c, all);
  const Stage& s = *std::ranges::find(stages(all[0].upload.folds), c.tmpl.name, [](const Stage& t) { return std::string_view(t.name); });
  if (s.kernel == PicturePlaces) {
    std::vector<PlacesOf> places;
    for (const Drawing& d : all) places.push_back({&d.upload.paints, d.at[Draws] + d.upload.places_at(), d.at[Places]});
    const auto& ctx = regions::FrameContext::from(c.frame);
    const loop::ResidentSet* lie = nullptr;  // (what another picture that the frame draws is painted by is the frame's too)
    if (!all[0].layer && !soft) lie = frame_data(ctx).residents().get();
    else if (c.nodes.front()->kind->id == kLayerKind) lie = layers(ctx).residents().get();
    return record_places(c, places, c.pipelines[PicturePlaces], lie);
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  std::vector<uint64_t> products(all.size());
  if (s.kernel == Edged && pictures) products = write_picture_products(c, *e, drawn_layers(regions::FrameContext::from(c.frame)));
  else if (s.kernel == Edged && !several) products[0] = write_products(c, *e, step_layers(c));
  for (const Drawing& d : all) {
    const Upload& u = d.upload;
    std::array<U, Ids + 1> use{};
    uint64_t at[Ids + 1] = {}, own[Ids + 1] = {};
    for (U k = 0; k < std::min(c.uses.size(), s.operands.size()); ++k) {  // what kept layers add comes after
      if (c.uses[k].empty() || (s.operands[k].role == Ids && c.tmpl.uses[k].slot != SlotRef::output(Port::Ids))) continue;
      const Role role = s.operands[k].role;
      use[role] = c.uses[k][0];
      if (pictures) own[role] = role == Pixels ? kTilePixels * d.tile : role == Tiles ? kTileRecord * d.tile : d.at[role];
      else if (several) own[role] = d.at[role < kOwn ? U(role) : layer_slot(role == Pixels ? LayerPixels : LayerTiles, u.folds)];
      at[role] = role == Ids ? e->handle(use[role]) : e->address(use[role]) + own[role];
    }
    const auto parts_of = [&](Kernel k) { return o.front_parts ? *o.front_parts : c.device.deviceClass() == gpu::DeviceClass::AppleTile ? timed(k, u).parts : 1; };
    const U parts = parts_of(s.kernel);
    if (s.kernel == Edged) {
<<<<<<< HEAD
      composite(*e, c, d, use, at, own[Cover], products[size_t(&d - all.data())], parts);
||||||| merged common ancestors
      composite(*e, c, d, use, at, own[Cover], products[size_t(&d - all.data())]);
=======
      composite(*e, c, d, use, at, own[Cover], products[size_t(&d - all.data())], o.exact || soft);
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
      continue;
    }
    // (A card's step has no walk: drawn_cards.cpp.)
    gpu::Pipeline* pipeline = c.pipelines[u.constants[C_SEEN]                                        ? U(runs_form(s.kernel))
                                          : d.light && s.kernel >= FineOne && s.kernel <= FineAny ? card_kernel(CardLight + (s.kernel - FineOne), u.folds)
                                                                                                   : U(s.kernel)];
    if (s.kernel < Records) {
      bin::Push p{at[Constants], at[Draws], at[Paths], at[Work], at[Report]};
      U groups = 1;
      if (s.groups && !c.tmpl.cut) {
        const auto counted = front_counts(u);
        groups = U(std::ranges::find(counted, std::string_view(s.groups), [](const Count& n) { return std::string_view(n.name); })->total);
        if (!groups) continue;
        p.first = 0, p.count = 64 * groups;
      } else if (s.groups) {
        groups = U(c.chunk.end - c.chunk.begin);
        p.first = 64 * U(c.chunk.begin), p.count = 64 * groups;
      }
      if (const U drawn = parts_of(FineOne); s.kernel == BinScan && drawn > 1) p.first = drawn;  // in so many the list that it counts
      e->dispatch(pipeline, &p, sizeof p, groups);
    } else {
      bin::FinePush p{at[Constants], at[Draws], at[Work], at[Report], at[Pixels], at[Tiles], at[Constants] + sizeof u.constants, at[Cover],
                            d.width, d.height, 0, o.front_fault, U(at[Ids] != 0), 0, at[Ids]};
      const U tiles = u.constants[C_TX] * u.constants[C_TY];
      const auto part_of = [&](U groups) { return (groups + parts - 1) / parts; };
      const auto list = [&](const Role role, uint64_t args) { e->dispatchIndirect(pipeline, &p, sizeof p, use[role], own[role] + args); };
      for (U part = 0; part < parts; ++part) {
        p.hard = U(s.kernel == FineAny) | parts_word(part, parts);
        switch (s.kernel) {
          case FineOne: list(Report, 4 * K_ARGS); break;
          case FineBatch: list(Work, 4ull * u.constants[C_REG + 2 * R_DENSE]); break;
          case FineAny: list(Report, 4 * K_HARD); break;
          case FoldTiles:
          case FlatIds: e->dispatch(pipeline, &p, sizeof p, part_of(tiles)); break;
          case FoldDeep: e->dispatch(pipeline, &p, sizeof p, part_of((tiles + 7) / 8)); break;
          case FoldAny:
            if (u.bounds.deep_tiles) e->dispatch(pipeline, &p, sizeof p, part_of(u.bounds.deep_tiles));
            break;
          case CoverDraws: list(Work, 4ull * u.constants[C_REG + 2 * R_ARGS]); break;
          case CoverPixels: list(Report, 4 * K_PIXELS); break;
          case CoverDeep: list(Work, 4ull * u.constants[C_REG + 2 * R_ARGS] + 24); break;
          case LayTiles: list(Work, 4ull * u.constants[C_REG + 2 * R_ARGS] + 12); break;
          default: e->dispatch(pipeline, &p, sizeof p, part_of((tiles + 63) / 64));
        }
      }
    }
  }
  e->end();
}

// What each pair of the report is, in bin_layout.h's order.
constexpr FigureName kFigures[B_COUNT] = {
    "coverage2d: points of the draws' boxes", "coverage2d: words cleared", "coverage2d: verbs", "coverage2d: path tiles",
    "coverage2d: path tile rows", "coverage2d: steps of the draws' scan", "coverage2d: steps of the count",
    "coverage2d: steps of a chord's count", "coverage2d: row visits of the count", "coverage2d: row visits of a chord's count",
    "coverage2d: segments counted", "coverage2d: segments counted of a chord", "coverage2d: tiles across a path",
    "coverage2d: segments of a path in a tile", "coverage2d: segment places", "coverage2d: tile entries",
    "coverage2d: entries of a tile", "coverage2d: pairs ranked", "coverage2d: steps of the tiles' scan",
    "coverage2d: tiles drawn", "coverage2d: steps of the placing", "coverage2d: steps of a chord's placing",
    "coverage2d: row visits of the placing", "coverage2d: row visits of a chord's placing", "coverage2d: segments placed",
    "coverage2d: segments placed of a chord", "coverage2d: the entries' end", "coverage2d: the segments' end",
    "coverage2d: chords", "coverage2d: chords of a verb", "coverage2d: words of folded tiles", "coverage2d: tiles held for their groups or paints",
    "coverage2d: edge lists of such tiles", "coverage2d: their pixels", "coverage2d: words of their records",
    "coverage2d: words of the records' chunks", "coverage2d: a step whose rooms may be passed"};

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, K_WORDS> r{};
  if (words.empty() || words[0].size() < sizeof r) {
    j.exceeded("coverage2d: words of the report missing", 0, K_WORDS);
    return j;
  }
  std::memcpy(r.data(), words[0].data(), sizeof r);
  if (r[K_PAIRS + 2 * B_ROUGH] == 1) {  // Upload::rough: a step, whose capacities are these
    const std::array<std::pair<U, U>, 2> rooms{{{0, B_PIXELS}, {1, B_CHUNK_WORDS}}};
    for (const auto& [capacity, of] : rooms) {
      const U room = r[K_PAIRS + 2 * of], took = r[K_PAIRS + 2 * of + 1];
      if (took > room) j.overflowed(capacity, took);
      else j.needed(capacity, took);
      r[K_PAIRS + 2 * of + 1] = std::min(room, took);
    }
    if (j.count) r[K_ERROR + 5] = 0;  // which the pool that was passed says too
  }
  for (U k = 0; k < B_COUNT; ++k)
    if (r[K_PAIRS + 2 * k + 1] > r[K_PAIRS + 2 * k]) j.exceeded(kFigures[k], r[K_PAIRS + 2 * k], r[K_PAIRS + 2 * k + 1]);
  for (U k = 0; k < K_PAIRS - K_ERROR; ++k)
    if (r[K_ERROR + k]) j.exceeded("coverage2d: errors of a front pass", 0, r[K_ERROR + k]);
  return j;
}

Judgement judge_layer(U point, std::span<const std::span<const std::byte>> words) {
  Judgement j = judge(point, words);
  gpu::BumpCounterWords pack;
  if (words.size() < 2 || words[1].size() < sizeof pack) {
    j.exceeded("coverage2d: words of the pack pass's report missing", 0, LAYER_REPORT_WORDS);
    return j;
  }
  std::memcpy(&pack, words[1].data(), sizeof pack);
  if (pack.overflowed(gpu::BumpForm::Unguarded)) j.overflowed(0, pack.demand(gpu::BumpForm::Unguarded));
  return j;
}

// Of several cards, whose reports lie at even steps.
Judgement judge_cards(U point, std::span<const std::span<const std::byte>> words) {
  Judgement all;
  const size_t cards = words.size() < 2 ? 0 : words[1].size() / (4 * LAYER_REPORT_WORDS);
  if (!cards) return judge_layer(point, words);
  const size_t step = words[0].size() / cards;
  for (size_t i = 0; i < cards; ++i) {
    const std::array<std::span<const std::byte>, 2> own{words[0].subspan(i * step, step), words[1].subspan(i * 4 * LAYER_REPORT_WORDS, 4 * LAYER_REPORT_WORDS)};
    const Judgement j = judge_layer(point, own);
    if (!j.fits()) all = j;
    if (j.broken) break;
  }
  return all;
}

// Of several pictures, one report behind another.
Judgement judge_pictures(U point, std::span<const std::span<const std::byte>> words) {
  constexpr size_t kReport = 4 * K_WORDS;
  if (words.empty() || words[0].size() < kReport) return judge(point, words);
  for (size_t at = 0; at + kReport <= words[0].size(); at += kReport) {
    const std::array<std::span<const std::byte>, 1> own{words[0].subspan(at, kReport)};
    if (Judgement j = judge(point, own); !j.fits()) return j;
  }
  return {};
}

}  // namespace

std::vector<uint64_t> front_slots(const bin::Upload& u) {
  Sizes own;
  front_sizes(u, own);
  return {own.slots.begin(), own.slots.end()};
}

uint64_t front_from(const Options& o) {
  if (o.members == Options::Members::Front) return 0;
  if (o.front_from) return *o.front_from;
  for (const CostRow& row : o.costs.empty() ? cost_rows() : std::span<const CostRow>(o.costs))
    if (row.device_class == gpu::DeviceClass::VulkanCore) return row.front_from;  // its one class
  return 0;
}

namespace {
constexpr const char* kLevels[] = {"coverage_edged_ids.paint", "coverage_complex_ids.paint", "coverage_few", "coverage_few_complex", "coverage_many", "coverage_many_complex", "coverage_drawn", "coverage_drawn_complex"};
// The kernels that steps that fold have more.
void add_folds(Implementation& i, const Options& o) {
  using namespace bin::shaders;
  const auto levels = o.found ? shaders::coverage2d_compose_paint() : paint_kernels(o);  // the check build counts in the records member alone
  const std::tuple<std::shared_ptr<const gpu::ShaderModule>, const char*, const char*> kernels[] = {
      {coverage2d_fold(), "foldTiles", "fold"}, {coverage2d_fold_deep(), "foldDeep", "fold_deep"}, {coverage2d_cover(), "coverDraws", "cover"},
      {coverage2d_pixels(), "coverPixels", "pixels"}, {coverage2d_cover_deep(), "coverDraws", "cover_deep"}, {coverage2d_lay(), "layTiles", "lay"}};
  for (const auto& [module, entry, name] : kernels) {
    i.exec.modules.push_back(module);
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, "coverage2d." + std::string(name)});
  }
  i.exec.modules.push_back(levels);
  // As the records member names them, which has them made already.
<<<<<<< HEAD
  for (const std::string e : kLevels)
||||||| merged common ancestors
  for (const std::string e : {"coverage_edged_ids.paint", "coverage_complex_ids.paint", "coverage_few", "coverage_few_complex", "coverage_many", "coverage_many_complex", "coverage_drawn", "coverage_drawn_complex"})
=======
  for (const std::string e : {"coverage_edged_ids.paint", "coverage_complex_ids.paint", "coverage_few", "coverage_many", "coverage_many_complex", "coverage_drawn", "coverage_drawn_complex", "coverage_lit", "coverage_brush", "coverage_values"})
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{levels, e.substr(0, e.find('.')), "coverage2d." + e});
  i.exec.pipelines.push_back(places_kernel(i.exec.modules));
  const auto runs = coverage2d_bin_runs(), any = coverage2d_fold_any();
  i.exec.modules.push_back(runs);
  i.exec.modules.push_back(any);
  i.exec.pipelines.push_back(gpu::ComputePipelineDesc{any, "foldAny", "coverage2d.fold_any"});
  for (const std::string e : {"binDraws", "binCount", "binRows", "binPlace"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{runs, e, "coverage2d.runs." + e});
  if (i.exec.pipelines.size() != kAllKernels) throw std::logic_error("coverage2d: the front member's kernels");
}
}  // namespace

namespace {
Implementation front(Implementation i, const Options& o, bool folds, What what) {
  const bool layer = what == What::Layer || what == What::Cards || what == What::Parts;
  i.classes = {gpu::DeviceClass::VulkanCore};
  // A flat step is the records member's on apple_tile: an M2 Pro draws few paints and solid draws faster so. Many paints over
  // one another these passes draw faster (a landscape of 970 draws at 1080p in 29 ms, by the records in 300; 2026-12-26).
  if (what != What::Step || o.steps_everywhere) i.classes.insert(i.classes.begin(), gpu::DeviceClass::AppleTile);
  const auto front = bin::shaders::coverage2d_bin(), record_of = folds ? bin::shaders::coverage2d_record_folds() : bin::shaders::coverage2d_record(),
             one = folds ? bin::shaders::coverage2d_tile_folds() : bin::shaders::coverage2d_tile(),
             batch = folds ? bin::shaders::coverage2d_batch_folds() : bin::shaders::coverage2d_batch(),
             any = folds ? bin::shaders::coverage2d_fine_folds() : bin::shaders::coverage2d_fine();
  i.exec.modules = {front, record_of, one, batch, any};
  const std::pair<std::shared_ptr<const gpu::ShaderModule>, const char*> kernels[] = {
      {front, "binDraws"}, {front, "binPrep"}, {front, "binCurves"}, {front, "binCount"}, {front, "binRows"}, {front, "binScan"},
      {front, "binPlace"}, {record_of, "tileRecords"}, {one, "fineTiles"}, {batch, "fineTiles"}, {any, "fineTiles"}, {record_of, "flatIds"}};
  static_assert(std::size(kernels) == kKernels);
  constexpr const char* names[] = {"draws", "bases", "chords", "count", "rows", "offsets", "place", "records", "tiles", "batches", "any", "flat_ids"};
  static_assert(std::size(names) == kKernels);
  for (U k = 0; k < kKernels; ++k)
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{kernels[k].first, kernels[k].second,
                                                        "coverage2d." + std::string(names[k]) + (folds && k >= Records ? ".folds" : "")});
  if (folds) add_folds(i, o);
  if (layer) {
    i.exec.modules.push_back(bin::shaders::coverage2d_pack());
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{bin::shaders::coverage2d_pack(), "packLayer", "coverage2d.packLayer"});
  }
  if (what == What::Cards) {  // CardPack's
    i.exec.modules.push_back(bin::shaders::coverage2d_pack_strips());
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{bin::shaders::coverage2d_pack_strips(), "packLayer", "coverage2d.packStrips"});
    using namespace bin::shaders;
    for (const auto& [module, name] : {std::pair{folds ? coverage2d_tile_folds_light() : coverage2d_tile_light(), "tiles"},
                                       {folds ? coverage2d_batch_folds_light() : coverage2d_batch_light(), "batches"},
                                       {folds ? coverage2d_fine_folds_light() : coverage2d_fine_light(), "any"}}) {
      i.exec.modules.push_back(module);
      i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, "fineTiles", "coverage2d." + std::string(name) + (folds ? ".folds.light" : ".light")});
    }
    if (folds) {
      const auto levels = shaders::coverage2d_compose_paint_light();
      i.exec.modules.push_back(levels);
      for (const std::string e : kLevels)
        i.exec.pipelines.push_back(gpu::ComputePipelineDesc{levels, e.substr(0, e.find('.')), "coverage2d." + e.substr(0, e.find('.')) + ".light"});
    }
    if (i.exec.pipelines.size() != card_kernel(folds ? kCardKernels : CardLevels, folds)) throw std::logic_error("coverage2d: the cards' kernels");
  }
  if (what == What::Pictures || what == What::Soft) {
    i.exec.modules.push_back(bin::shaders::coverage2d_gather());
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{bin::shaders::coverage2d_gather(), "gatherReport", "coverage2d.gatherReport"});
  }
  if (what == What::Soft) {
    i.exec.modules.push_back(bin::shaders::coverage2d_soft());
    for (const char* e : {"softAlong", "softAcross"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{bin::shaders::coverage2d_soft(), e, "coverage2d." + std::string(e)});
    if (i.exec.pipelines.size() != SoftAcross + 1) throw std::logic_error("coverage2d: the blurred pictures' kernels");
  }
  i.exec.plan = [o, folds, what](auto shapes, const PlanContext& pc) { return plan(shapes, pc, o, folds, what); };
  if (what == What::Cards || what == What::Parts) i.exec.fits = [folds](const FitContext& c) { return fits_several(c, folds); }, i.exec.sizes = card_sizes, i.exec.outputs = card_outputs;
  else if (layer) i.exec.fits = [folds](const FitContext& c) { return fits_layer(c, folds); }, i.exec.sizes = layer_sizes, i.exec.outputs = layer_outputs;
  else if (what == What::Soft) i.exec.fits = fits_soft, i.exec.sizes = soft_sizes, i.exec.outputs = soft_outputs;
  else if (what == What::Pictures) i.exec.fits = [folds](const FitContext& c) { return fits_pictures(c, folds); }, i.exec.sizes = sizes_pictures, i.exec.outputs = layers2d_outputs;
  else i.exec.fits = [from = front_from(o), folds](const FitContext& c) { return fits(c, from, folds); }, i.exec.sizes = sizes;
  i.exec.cpu = cpu;
  i.exec.record = [o](RecordContext& c) { record(c, o); };
  i.exec.judge = what == What::Cards || what == What::Parts ? judge_cards : what == What::Pictures || what == What::Soft ? judge_pictures : layer ? judge_layer : judge;
  return i;
}
}  // namespace

Implementation front_member(const Options& o, bool folds) { return front(member(folds ? kFrontGroups : kFront), o, folds, What::Step); }
Implementation layer_member(const Options& o, bool folds) {
  Implementation i;
  i.kind = kLayerKind;
  i.id = folds ? "coverage2d.layer.groups" : "coverage2d.layer";
  i.group = kGroup;
  i.forms = {kLayerForm, "", {}};
  return front(std::move(i), o, folds, What::Layer);
}
Implementation cards_member(const Options& o, bool folds) {
  Implementation i;
  i.kind = kCardsKind;
  i.id = folds ? "coverage2d.cards.groups" : "coverage2d.cards";
  i.group = kGroup;
  i.forms = {kLayerForm, "", {}};
  return front(std::move(i), o, folds, What::Cards);
}

Implementation layers2d_member(const Options& o, bool folds) {
  Implementation i;
  i.kind = kLayersKind;
  i.id = folds ? "coverage2d.layers.groups" : "coverage2d.layers";
  i.group = kGroup;
  i.forms = {kLayersForm, "", {{kLayerForm}, {regions::kShaderPaint}, {kLayerForm}}};
  return front(std::move(i), o, folds, What::Pictures);
}

Implementation soft_member(const Options& o) {
  Implementation i;
  i.kind = kSoftKind;
  i.id = "coverage2d.soft";
  i.group = kGroup;
  i.forms = {kLayerForm, "", {{kLayerForm}}};
  return front(std::move(i), o, true, What::Soft);
}

Implementation parts_member(const Options& o, bool folds) {
  Implementation i;
  i.kind = kPartsKind;
  i.id = folds ? "coverage2d.parts.groups" : "coverage2d.parts";
  i.group = kGroup;
  i.forms = {kLayerForm, "", {}};
  return front(std::move(i), o, folds, What::Parts);
}

// A part whose words the CPU made (LayerFacts::packed), uploaded.
Implementation packed_layer_member() {
  Implementation i;
  i.kind = kLayerKind;
  i.id = "coverage2d.layer.packed";
  i.group = kGroup;
  i.forms = {kLayerForm, "", {}};
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"words", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate p;
    p.name = "coverage2d.upload";
    p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.fits = [](const FitContext& c) {
    try {
      const auto in = layer_facts(c.frame, c.nodes);
      return c.within(!in ? "a layer the frame does not have" : !in->error.empty() ? in->error : "a layer for the front passes", in && in->error.empty() && in->packed ? 0 : 1, 0);
    } catch (const std::exception&) {
      return c.within("invalid frame data", 1, 0);
    }
  };
  i.exec.outputs = layer_outputs;
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    try {
      const auto& ctx = regions::FrameContext::from(c.frame);
      const LayerInput* in = layers(ctx).build(layer_name(c.nodes.front()->params), ctx.resources);
      if (!in || !in->words) s.error = in && !in->facts->error.empty() ? in->facts->error : "the frame has no such layer";
      else s.slots = {4 * in->words->size()};
    } catch (const std::exception& e) {
      s.error = *e.what() ? e.what() : "coverage2d: a layer could not be drawn";
    }
    return s;
  };
  i.exec.cpu = [](const CpuContext& c) {
    const auto& ctx = regions::FrameContext::from(c.frame);
    const LayerInput* in = layers(ctx).find(layer_name(c.nodes.front()->params));
    if (!in || !in->words || c.stream[0].size() < 4 * in->words->size()) throw std::logic_error("coverage2d: a layer that was not sized");
    std::memcpy(c.stream[0].data(), in->words->data(), 4 * in->words->size());
    count_stream(4 * in->words->size());
    if (ctx.producers.on_processor) ctx.producers.on_processor->refused(in->facts->refusal, in->facts->draws);
  };
  i.exec.record = [](RecordContext& c) { c.list.copy(c.pass, 0, 0, c.sizes.slots.at(0)); };
  return i;
}

}  // namespace palladion::render::coverage2d::parts
