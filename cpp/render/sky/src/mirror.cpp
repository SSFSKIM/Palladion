#include "palladion/render/sky/mirror.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <stdexcept>
#include <string>
#include <tuple>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/images_step.h"
#include "../../view3d/src/lit_step.h"
#include "frame.h"
#include "sends.h"
#include "palladion/graph/neighbours.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/exprnodes/groups.h"
#include "palladion/render/rays/met.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/groups.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_mirror_shaders.h"

namespace palladion::render::sky {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
namespace id_step = view3d::id_step;

using enum sends::Param;
using enum sends::Port;
using sends::MirrorFrame, sends::MirrorTable, sends::kMostRecords;
constexpr U kSet = sends::kOwnParams;
constexpr U Told = sends::kOwnPorts, Others = Told + 1;  // the last is the view's alone
enum Slot : U { StepRecord, Records, Addresses, Values, Own, Rays, More, Report, Table, Means, Sides, Meshes, Tiles, Marks, Stops, Cells, News };
enum Pass : U { WriteAddresses, Clear, ClearTiles, ClearMarks, ClearCells, ClearNew, First, Share, List, OwnRays, Join, Tell, Find, See, Mark, Light, Blend, Show, Keep, FirstLit, OwnLit, Over, Even = Over + 5, Mix = Even + 4, Spread = Mix + 3, SettleFirst, SettleOwn, SettleMark, Copy };
constexpr char kRecordForm[] = "mirror_record.v2";

constexpr A kRay = 16, kKept = 20, kSide = 20, kTold = 32, kApart = 24, kPiece = 20, kSays = 8, kShown = 8;  // bytes of Ray, Kept, Side, Told, Apart, Piece, Says there, and of what one shows
struct Push {
  A frame, shaded, own, rays, more, table, kept, sides, tiles;
  A pass;
};
static_assert(sizeof(Push) == shaders::push::mirror::g::size && sizeof(Push) <= gpu::kPushBytes);
constexpr A kOwnHead = 128;                                  // bytes
constexpr U kCount = 4, kRest = 5, kGiven = 6, kPieces = 19, kPiecesGiven = 20, kCellsTaken = 21, kCellsGiven = 22;  // words of it
constexpr A kTilesHead = 32;                                // bytes
// cells.slang's.
constexpr A kCell = 16, kStop = 28, kCellsHead = 32;  // bytes
constexpr U kMostCells = 1u << 22;  // no more than one dispatch of 64 a group lights
constexpr U kStops = 2;
constexpr U kLit = 4;                                       // the word of it where Light's dispatch is, which See counts

// From these widths of a lobe on, of a metal and of what is none, what a thing that a ray has met mirrors is the mean of what arrives there (mirror.slang's).
constexpr float kNarrow = .15f, kWide = .3f, kWidePlain = .25f;
// Whether a surface of any roughness asks; else those up to the same widths.
constexpr bool kEvery = false;

// Whether a record asks another view's before it sends rays.
bool asks_first(const Node& n) { return n.kind->id == kMirrorRays && !n.inputs[Told].empty(); }
bool makes_record(const Node& n) { return n.kind->id != kSkyMirror; }
// One place in so many pixels along and down has rays (mirror.slang's places): of a picture up to 810 high each pixel, else about as many as
// one of 540 has.
U grid_of(U width, U height) { return std::clamp((std::min(width, height) + 270) / 540, 1u, 4u); }
struct Grid {
  U width, height;
  A count() const { return A(width) * height; }
};
Grid places_of(U width, U height) {
  const U g = grid_of(width, height);
  return {(width + g - 1) / g, (height + g - 1) / g};
}
// A view's list holds a ray for each time that a surface stands in it, a record's all that a surface sends further.
constexpr U kMine = 8, kEvens = 4, kMixes = 3;
U rays_of(const MirrorQuality& q, bool tells) { return tells ? q.own : std::min(q.own, 1u); }
// The rays that a view's surface with rays of its own sends, to see what it mirrors; what they meet is lit apart.
U mine_of(U width, U height) { return grid_of(width, height) > 2 ? 4 : kMine; }
// The passes of a node, in order; `own`: with further rays.
std::vector<U> passes_of(bool tells, bool own) {
  std::vector<U> out{WriteAddresses, Clear, ClearTiles};
  if (tells) out.insert(out.end(), {ClearMarks, ClearCells, ClearNew, First, SettleFirst, Keep, FirstLit, Share});
  else
    for (const U pass : {U(Find), U(Over), Over + 1, Over + 2, Over + 3, Over + 4, U(Spread)}) out.push_back(pass);
  if (tells && own) out.push_back(List);
  if (own && tells) out.insert(out.end(), {ClearNew, OwnRays, SettleOwn, Keep, OwnLit, Join});
  if (own && !tells) out.insert(out.end(), {See, ClearMarks, ClearCells, ClearNew, Mark, SettleMark, Keep, Light, Even, Even + 1, Even + 2, Even + 3, Blend, Mix, Mix + 1, Mix + 2, Show});
  if (tells) out.push_back(Tell);
  out.push_back(Copy);
  return out;
}
U pass_of(U at, bool tells, bool own) { return passes_of(tells, own).at(at); }
constexpr U kEntries = Over - First + 5;  // of mirror.slang: those before csOver in the order of Pass, it, csEven, csMix, csSettle and csSpread
U entry_of(U pass) { return pass == Spread ? kEntries - 1 : pass > Spread ? kEntries - 2 : pass >= Mix ? kEntries - 3 : pass >= Even ? kEntries - 4 : std::min(pass, U(Over)) - First; }

Fragment plan(std::span<const NodeShape> nodes, bool own) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  const NodeShape& n = nodes.front();
  const bool tells = n.kind != kSkyMirror;
  Fragment f;
  f.cpu = true;
  const auto view = id_step::slots();
  f.slots = {view[0], view[1], view[id_step::kAddresses], {"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"own"}, {"rays"}, {"more"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}, {"table", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"means"}, {"sides"}, {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"tiles"}, {"marks"}, {"stops"}, {"cells"}, {"news"}};
  // A film's first frame makes five records: one after another in one room (Form::together).
  for (const U s : {U(Rays), U(More), U(Means), U(Sides), U(Marks), U(Stops), U(Cells), U(News)}) f.slots[s].lifetime_local = true;
  const auto shades = [&](const char* name) {
    PassTemplate p{name, gpu::PassKind::Compute};
    p.uses = sends::uses(n, SlotRef::own(Addresses), SlotRef::own(Values));
    p.uses.push_back({SlotRef::own(Table), Read, cs}), p.table = U(Table);
    return p;
  };
  constexpr const char* kNames[] = {"mirror.first", "mirror.share", "mirror.list", "mirror.own", "mirror.join", "mirror.tell", "mirror.find", "mirror.see", "mirror.mark", "mirror.light", "mirror.blend", "mirror.show", "mirror.keep", "mirror.first_lit", "mirror.own_lit", "mirror.over", "mirror.over2", "mirror.over4", "mirror.over8", "mirror.over16", "mirror.even", "mirror.even2", "mirror.even4", "mirror.even8", "mirror.mix", "mirror.mix2", "mirror.mix4", "mirror.spread", "mirror.settle", "mirror.settle2", "mirror.settle3"};
  const SlotRef kept = tells ? SlotRef::output(graph::Port::Main, 1) : SlotRef::own(Cells);  // a record hands its cells on
  for (const U pass : passes_of(tells, own)) {
    if (pass == WriteAddresses) f.passes.push_back(id_step::addresses_pass(n, {StepRecord, Records, Addresses, Meshes}));
    else if (pass == Clear) f.passes.push_back({"mirror.clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Own), Write, copy}}, {}, {}});
    else if (pass == ClearTiles) f.passes.push_back({"mirror.clear_tiles", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Tiles), Write, copy}}, {}, {}});
    else if (pass >= ClearMarks && pass <= ClearNew) f.passes.push_back({pass == ClearCells ? "mirror.clear_cells" : pass == ClearNew ? "mirror.clear_new" : "mirror.clear_marks", gpu::PassKind::Fill, 0, Axis::None, {{pass == ClearCells ? kept : SlotRef::own(pass == ClearNew ? News : Marks), Write, copy}}, {}, {}});
    else if (pass == Copy) f.passes.push_back({"mirror.report", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Own), Read, copy}, {SlotRef::own(Report), Write, copy}}, {}, {}});
    if (pass < First || pass == Copy) continue;
    PassTemplate p = shades(kNames[pass - First]);
    const auto of = [&](U slot, gpu::Access how, U stage = cs) { p.uses.push_back({SlotRef::own(slot), how, stage}); };
    const auto keeps = [&](gpu::Access how) { p.uses.push_back({kept, how, cs}); };
    // The cells of the records that this one reads.
    const auto had = [&] {
      if (n.inputs.size() <= Told) return;
      for (U e = 0; e < n.inputs[Told].size(); ++e) p.uses.push_back({SlotRef::input(Told, std::int32_t(e), 1), Read, cs});
    };
    const auto gives = [&](gpu::Access how) {
      if (tells) p.uses.push_back({SlotRef::output(), how, cs});
      else
        for (const U part : {view3d::MirrorLight, view3d::MirrorRest, view3d::MirrorNear}) p.uses.push_back({SlotRef::output(graph::Port::Main, part), how, cs});
    };
    switch (pass) {
      case First: of(Own, ReadWrite), of(Rays, Write), of(Sides, Write), of(Tiles, ReadWrite), of(Marks, ReadWrite), of(News, ReadWrite), keeps(Read), had(), of(Stops, Write), gives(Write);
        if (n.kind == kMirrorRays)
          for (U e = 0; e < n.inputs[Told].size(); ++e) p.uses.push_back({SlotRef::input(Told, std::int32_t(e)), Read, cs});
        break;
      // One entry for the three: what one of them reads, all have.
      case SettleFirst: case SettleOwn: case SettleMark:
        of(Own, Read, pass == SettleOwn ? indirect : cs), of(Tiles, Read, pass == SettleOwn ? cs : indirect), of(Stops, Read), of(Marks, ReadWrite);
        break;
      case Keep: of(News, Read, indirect), of(Marks, Read), of(Stops, Read), of(Own, ReadWrite), keeps(ReadWrite); break;
      case FirstLit: of(Tiles, Read, indirect), of(Rays, ReadWrite), keeps(Read), had(); break;
      case OwnLit: of(Own, Read, indirect), of(More, Write), keeps(Read), had(); break;
      case Share: of(Tiles, Read, indirect), of(Rays, Read), of(Means, Write); break;
      case List: of(Tiles, Read, indirect), of(Own, ReadWrite), of(Means, Read), of(Sides, Read); break;
      case OwnRays: of(Own, Read, indirect), of(More, Write), of(Marks, ReadWrite), of(News, ReadWrite), keeps(Read), had(), of(Stops, Write); break;
      case Join: of(Own, Read, indirect), of(More, Read), of(Means, ReadWrite); break;
      case See: of(Own, Read, indirect), of(Tiles, ReadWrite), of(More, Write); break;
      case Mark: of(Tiles, Read, indirect), of(Own, Read), of(More, Read), of(Marks, ReadWrite), of(News, ReadWrite), of(Stops, Write), keeps(Read), had(); break;
      case Light: keeps(Read), had(), of(Tiles, Read, indirect), of(Own, ReadWrite), of(More, ReadWrite), of(Sides, Read); break;
      case Even: case Even + 1: case Even + 2: case Even + 3: case Mix: case Mix + 1: case Mix + 2: of(Own, Read, indirect), of(More, ReadWrite), of(Sides, Read); break;
      case Blend: of(Own, Read, indirect), of(More, ReadWrite); break;
      case Show: of(Own, Read, indirect), of(More, Read), of(Means, Read), of(Sides, Read), gives(ReadWrite); break;
      case Tell: of(Tiles, Read, indirect), of(Means, Read), of(Sides, Read), gives(ReadWrite); break;
      case Find:
        of(Own, ReadWrite), of(Sides, Write), of(Tiles, ReadWrite), of(Means, Write);
        for (const U port : {U(Told), U(Others)})
          for (U e = 0; e < n.inputs[port].size(); ++e) p.uses.push_back({SlotRef::input(port, std::int32_t(e)), Read, cs});
        break;
      case Spread: of(Own, ReadWrite), of(Means, Read), of(Sides, ReadWrite), gives(Write); break;
      default: of(Tiles, Read, indirect), of(Means, ReadWrite), of(Sides, Read); break;
    }
    f.passes.push_back(std::move(p));
  }
  f.judged = {{"sky mirror", {Report}}};
  f.capacities = {"own", "rest", "pieces", "cells"};
  return f;
}

A roomier(A learned) { return learned + learned / 4; }
// The list's: a record has a place in it four times at most, by how uncertain it is, a view each surface of a pixel, of which there are up to
// one a sample.
A own_room(const SizeContext& c) {
  const A pixels = makes_record(*c.nodes[0]) ? places_of(c.width, c.height).count() : A(c.width) * c.height;
  return (std::min(4 * pixels, c.learned[0] ? roomier(*c.learned[0]) : view3d::first_room(pixels, 4, 360)) + 63) / 64 * 64;
}
// And the things that a view's surfaces mirror, up to four each.
A pieces_room(const SizeContext& c) {
  const A own = own_room(c);
  return makes_record(*c.nodes[0]) ? 0 : (std::min(4 * own, c.learned[2] ? roomier(*c.learned[2]) : own + own / 2) + 63) / 64 * 64;
}
// Cells, a power of two, of which no more than three in four are taken: at first as many as half of a record's first rays, or of a view's things.
U cells_of(const SizeContext& c, const MirrorQuality& q) {
  const A first = makes_record(*c.nodes[0]) ? q.first * places_of(c.width, c.height).count() / 2 : pieces_room(c) / 2;
  return std::bit_ceil(U(std::clamp<A>(c.learned[3] ? *c.learned[3] * 3 / 2 : first, 1024, kMostCells)));
}
A rest_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return std::min(3 * pixels, c.learned[1] ? roomier(*c.learned[1]) : view3d::first_rest(pixels));
}
Sizes sizes(const SizeContext& c, const MirrorQuality& q) {
  const Sizes view = id_step::sizes(c);
  Sizes s;
  s.error = view.error;
  if (!s.error.empty()) return s;
  const auto& f = sends::view_of(c.frame);
  const bool tells = makes_record(*c.nodes[0]);
  const Grid grid = places_of(c.width, c.height);
  const A places_all = grid.count(), pixels = A(c.width) * c.height, own = own_room(c), rest = tells ? 0 : rest_room(c);
  if (f.view3d.around.size() <= c.nodes[0]->params[kLight].u) s.error = "sky mirror: the frame has no light from all round";
  s.slots = {view.slots[0], view.slots[1], view.slots[id_step::kAddresses], sends::places(*c.nodes[0], f).bytes, kOwnHead + 8 * own, tells ? kRay * q.first * places_all : 16, std::max<A>(tells ? kRay * q.own * own : (kPiece + 2 * kSays) * pieces_room(c) + (kApart + 2 * kShown) * own, 16), kOwnHead, sends::table_bytes(*c.nodes[0]), (tells ? 1 : 2) * kKept * places_all, kSide * places_all + (tells ? 0 : 4 * pixels), view.slots[view3d::raster_step::kMeshes], kTilesHead + 4 * ((A(grid.width) + 7) / 8) * ((A(grid.height) + 7) / 8), 16, 16, 16, 16};
  if (tells) {
    const A cells = cells_of(c, q);
    s.slots[Marks] = kCellsHead + 12 * cells, s.slots[News] = kCellsHead + 4 * cells, s.slots[Stops] = kStop * kStops * std::max(q.first * places_all, q.own * own);
  } else if (q.own != 0) {
    const A pieces = pieces_room(c), cells = cells_of(c, q);
    s.slots[Marks] = kCellsHead + 12 * cells, s.slots[News] = kCellsHead + 4 * cells, s.slots[Cells] = kCell * cells, s.slots[Stops] = kStop * kStops * pieces;
  }
  if (c.dispatch_limit && (c.width + 7) / 8 > c.dispatch_limit) s.error = "sky mirror: more tiles in a row than one dispatch covers";
  else if (std::max(q.first * places_all, pixels + rest) > UINT32_MAX) s.error = "sky mirror: more surfaces than 32 bits count";
  else if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "sky mirror: a slot exceeds the contiguous byte limit";
  return s;
}

// The bytes of a node's cells: a record's are a product.
template <typename Context>
A kept_bytes(const Context& c) { return makes_record(*c.nodes[0]) ? c.sizes.output_bytes[0][1] : c.sizes.slots[Cells]; }

void put(const CpuContext& c, const MirrorQuality& q) {
  id_step::upload(c);
  const Node& n = *c.nodes[0];
  MirrorFrame f{};
  f.first = q.first, f.own = rays_of(q, makes_record(n)), f.grid = grid_of(c.width, c.height), f.mine = mine_of(c.width, c.height), f.evens = kEvens, f.same = .03f, f.leans = .05f, f.tires = 2, f.pools = 1, f.mixes = kMixes, f.narrow = kNarrow, f.wide = kWide, f.wide_plain = kWidePlain, f.little = .08f, f.widely = .05f, f.blends = 1, f.deep = 4, f.open = 0, f.slides = 2, f.cells = U(kept_bytes(c) / kCell), f.cell_step = .5f, f.keeps = 4, f.cell_least = 1, f.quiet = .015f, f.stops = kStops, f.past = 1, f.every = kEvery, f.asks = asks_first(n) ? 4.f : 0.f, f.steps = q.steps, f.least = std::max(q.least, 1u) / 1000.f, f.seen = q.seen / 10.f, f.times = q.times;
  f.overs = f.grid > 1 ? 4 : 5, f.turns = .5f, f.found = .5f, f.bent = .5f, f.dulls = .5f, f.chance = 2, f.far = .02f, f.slack = .5f, f.patches = 3, f.alike = 3;
  f.turn = makes_record(n) ? n.params[kSet].u : 0, f.records = makes_record(n) ? 0 : U(n.inputs[Told].size() + n.inputs[Others].size());
  f.room = makes_record(n) ? 0 : U(c.sizes.output_bytes[0][view3d::MirrorRest] / view3d::kMirrorBytes), f.list = U((c.sizes.slots[Own] - kOwnHead) / 8), f.pieces = f.records ? U((c.sizes.slots[More] - (kApart + 2 * kShown) * f.list) / (kPiece + 2 * kSays)) : 0;
  sends::put(c, f, c.stream[Values].data(), makes_record(n));
}

void record(RecordContext& c, bool own) {
  const Node& n = *c.nodes[0];
  const U pass = pass_of(U(c.template_index), makes_record(n), own);
  const bool glass = n.params[kThrough].hash != ir::Hash{};
  const auto pipelines = view3d::images_step::of_frame(c, !sends::view_of(c.frame).view3d.images.empty());
  switch (pass) {
    case WriteAddresses: return id_step::record_addresses(c, pipelines[0]);
    case Clear: c.list.fill(c.pass, 0, kOwnHead, 0); return;
    case ClearTiles: c.list.fill(c.pass, 0, kTilesHead, 0); return;
    case ClearMarks: c.list.fill(c.pass, 0, c.sizes.slots[Marks], 0); return;
    case ClearNew: c.list.fill(c.pass, 0, kCellsHead, 0); return;
    case ClearCells: c.list.fill(c.pass, 0, kept_bytes(c), 0); return;
    case Copy: c.list.copy(c.pass, 0, 0, kOwnHead); return;
    default: break;
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const sends::Reads of{c, *e};
  const auto address = [&](const SlotRef& at) { return of.address(at); };
  const auto out = [](U part) { return SlotRef::output(graph::Port::Main, part); };
  MirrorTable to = sends::table(of);
  to.marks = address(SlotRef::own(Marks)), to.news = address(SlotRef::own(News)), to.stops = address(SlotRef::own(Stops));
  if (makes_record(n)) {
    to.record = address(SlotRef::output()), to.cells = address(SlotRef::output(graph::Port::Main, 1));
    if (asks_first(n)) to.of[0] = address(SlotRef::input(Told, 0));
  } else {
    U k = 0;
    to.cells = address(SlotRef::own(Cells));
    to.rest = address(out(view3d::MirrorRest)), to.light = of.handle(out(view3d::MirrorLight)), to.near = of.handle(out(view3d::MirrorNear));
    for (const U port : {U(Told), U(Others)})
      for (U e = 0; e < n.inputs[port].size(); ++e) to.of.at(k++) = address(SlotRef::input(port, std::int32_t(e)));
  }
  if (n.inputs.size() > Told)
    for (U e = 0; e < std::min(n.inputs[Told].size(), to.lit.size()); ++e) {
      const SlotRef cells = SlotRef::input(Told, std::int32_t(e), 1);
      if (!address(cells)) break;  // a pass that asks none
      to.lit[e] = address(cells), to.had[e] = std::bit_floor(U(of.bytes(cells) / kCell));
    }
  const TableRow row = sends::put_table(of, to);
  const Push p{address(SlotRef::own(Values)), address(SlotRef::own(Addresses)), address(SlotRef::own(Own)), address(SlotRef::own(Rays)), address(SlotRef::own(More)), row.address, address(SlotRef::own(Means)), address(SlotRef::own(Sides)), address(SlotRef::own(Tiles)), pass >= SettleFirst ? pass - SettleFirst : pass >= Mix ? pass - Mix : pass >= Even ? pass - Even : pass >= Over ? pass - Over : 0};
  gpu::Pipeline* pipeline = pipelines[1 + (glass ? kEntries : 0) + entry_of(pass)];
  const Grid grid = places_of(c.width, c.height);
  const auto of_list = [](U p) { return p == OwnRays || p == SettleOwn || p == OwnLit || p == Join || p == See || p == Blend || p == Show || (p >= Even && p < Spread); };
  if (of_list(pass)) e->dispatchIndirect(pipeline, &p, sizeof p, c.uses[of.find(SlotRef::own(Own))].at(0), 0);
  else if (pass == Keep) e->dispatchIndirect(pipeline, &p, sizeof p, c.uses[of.find(SlotRef::own(News))].at(0), 0);
  else if (pass == Spread) e->dispatch(pipeline, &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  else if (pass != First && pass != Find) e->dispatchIndirect(pipeline, &p, sizeof p, c.uses[of.find(SlotRef::own(Tiles))].at(0), pass == Light || pass == Mark || pass == SettleMark ? 4 * kLit : 0);
  else e->dispatch(pipeline, &p, sizeof p, (grid.width + 7) / 8, (grid.height + 7) / 8);
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, kOwnHead / 4> w{};
  if (!words.empty() && words[0].size() >= kOwnHead) std::memcpy(w.data(), words[0].data(), kOwnHead);
  for (const U k : {0u, 1u}) {
    if (w[kCount + k] > w[kGiven + k]) j.overflowed(k, w[kCount + k]);
    else j.needed(k, w[kCount + k]);
  }
  if (w[kPieces] > w[kPiecesGiven]) j.overflowed(2, w[kPieces]);
  else j.needed(2, w[kPieces]);
  // More than there can be doesn't draw a frame again.
  if (w[kCellsGiven] < kMostCells && w[kCellsTaken] > w[kCellsGiven] / 4 * 3) j.overflowed(3, w[kCellsTaken]);
  else j.needed(3, std::min(w[kCellsTaken], kMostCells));
  return j;
}

// The nodes' implementations: those of a frame where nothing wears a package's shader, and those of one where something does,
// whose kernels read what that says of its surface.
void add_members(Registry& r, bool worn) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_mirror: " + error); };
  view3d::ensure_surface_forms(r);
  const auto addresses = id_step::addresses_pipeline();
  for (const MirrorQuality& quality : kMirrorQualities)
    for (const char* kind : {kSkyMirror, kMirrorRays, kRecord}) {
    const bool tells = kind != kSkyMirror;
    Implementation i;
    i.kind = kind;
    i.group = mirror_group(quality), i.id = worn ? i.group + ".materials" : i.group;
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    i.forms = {tells ? kRecordForm : view3d::kMirrorForm, "", sends::forms()};
    if (kind != kRecord) i.forms.inputs.insert(i.forms.inputs.end(), tells ? 1 : 2, {kRecordForm});
    auto& x = i.exec;
    x.modules = worn ? decltype(x.modules){addresses.module, shaders::mirror_materials(), shaders::mirror_materials_glass()} : decltype(x.modules){addresses.module, shaders::mirror(), shaders::mirror_glass()};
    x.fits = [worn](const FitContext& c) { return c.within(worn ? "surfaces without a package's shader" : "surfaces that wear a package's shader", c.nodes[0]->inputs[Materials].empty() == worn, 0); };
    x.pipelines = {addresses};
    for (const U glass : {1u, 2u})
      for (const char* entry : {"csFirst", "csShare", "csList", "csOwn", "csJoin", "csTell", "csFind", "csSee", "csMark", "csLight", "csBlend", "csShow", "csKeep", "csFirstLit", "csOwnLit", "csOver", "csEven", "csMix", "csSettle", "csSpread"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[glass], entry, std::string("sky_mirror.") + entry});
    const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{shaders::mirror(), shaders::mirror_images()}, {shaders::mirror_glass(), shaders::mirror_glass_images()},
        {shaders::mirror_materials(), shaders::mirror_materials_images()}, {shaders::mirror_materials_glass(), shaders::mirror_materials_glass_images()}};
    view3d::images_step::with_images(x, pairs);
    const bool own = quality.own != 0;
    x.plan = [own](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, own); };
    x.outputs = [tells, quality](const SizeContext& c) { return std::vector<std::vector<A>>{tells ? std::vector<A>{sizeof(view3d::SurfaceCamera) + kTold * places_of(c.width, c.height).count(), A(kCell) * cells_of(c, quality)} : std::vector<A>{0, rest_room(c) * view3d::kMirrorBytes, 0}}; };
    x.sizes = [quality](const SizeContext& c) { return sizes(c, quality); }, x.judge = judge;
    x.cpu = [quality](const CpuContext& c) { put(c, quality); };
    x.record = [own](RecordContext& c) { record(c, own); };
    require(r.add_implementation(std::move(i), &error));
  }
}

}  // namespace

std::string mirror_group(const MirrorQuality& q) { return std::to_string(q.first) + "." + std::to_string(q.own) + "." + std::to_string(q.times) + "." + std::to_string(q.steps) + "." + std::to_string(q.least) + "." + std::to_string(q.seen); }

std::optional<NodeRef> Lit::mirror(GraphBuilder& b, const std::vector<Input>& formulas, NodeRef surfaces, const std::vector<Input>& shares, NodeRef around, const std::vector<Input>& materials, U step, U light, bool whole, std::span<const std::array<std::optional<NodeRef>, 2>> casters) {
  if (!all_at_) return std::nullopt;  // with nothing in the way the closed form is all
  bool some = false;
  // What is alone has only itself to mirror, which shows on a metal; a graph's surface or a solid by itself pays for no rays.
  U things = 0;
  d_->scene3->each_draw([&](U, const scene::Draw3& d) { things += d.copied ? 2 : 1; });
  d_->scene3->each_draw([&](U, const scene::Draw3& d) {
    if (some || d.domain != schema::RadiometricDomain::SceneReferred || d.translucent || scene::answers_light(d)) return;
    if (d.shader) {  // what it says of its surface is known on the GPU alone
      some = !materials.empty();
      return;
    }
    const auto& m = d.material;
    if (things == 1 && d.maps.empty() && m.metalness == 0) return;
    // A map's own words, or a row's, are known on the GPU alone.
    some = kEvery || m.roughness * m.roughness < (m.metalness > 0 ? kWide : kWidePlain) || std::ranges::any_of(d.maps, [](const scene::SurfaceMap& map) { return map.kind == schema::SurfaceMapKind::MetalRoughness; }) ||
           (d.copied && d.copied->looks && (d.copied->own[1] != eval::kNone || d.copied->own[2] != eval::kNone));
  });
  if (!some) return std::nullopt;
  auto [params, inputs] = sends::made(b, *d_, formulas, surfaces, all_at_, materials, step, light, whole, casters);
  std::vector<Input> told;
  const auto rays_of_it = [&](bool shared, std::vector<Input> asked) {
    // Its rays are lit as the view has it where that says how much arrives. One for other frames to read is made of the scene alone:
    // each of those would else have to know what arrives in this one.
    Params record = params;
    record.push_back(Value::u32(0));
    std::vector<std::vector<Input>> reads = inputs;
    if (!shared) reads[Shares] = shares, reads[Round] = {Input::of(around)}, reads.push_back(std::move(asked));
    return shared ? b.add(kRecord, std::move(record), std::move(reads), kRecordPlace) : b.add(kMirrorRays, std::move(record), std::move(reads));
  };
  if (!record_) record_ = {rays_of_it(beside_, {}), step};
  // Another view of the frame has moved by a part of the shutter, and what moves fast mirrors something else in it: it has a record of its own, whose
  // places ask the first view's before they send rays.
  else if (record_->second != step) told.push_back(Input::of(rays_of_it(false, {Input::of(record_->first)})));
  told.push_back(Input::of(record_->first));
  inputs[Shares] = shares, inputs[Round] = {Input::of(around)}, inputs.push_back(std::move(told)), inputs.emplace_back();
  return b.add(kSkyMirror, std::move(params), std::move(inputs));
}

void register_mirror(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_mirror: " + error); };
  if (!r.kind(kSkyLight)) throw std::logic_error("register_mirror: after register_sky");
  require(r.add_form({.id = kRecordForm, .components = {{.name = "told", .kind = gpu::SlotKind::Bytes, .record_bytes = 4}, {.name = "cells", .kind = gpu::SlotKind::Bytes, .record_bytes = 16}}, .rounding = "", .together = true}, &error));
  PortDecl told, others;
  told.name = "records", told.list = true;
  others.name = "others", others.list = others.other_frames = true;
  NodeKind k = sends::kind(r);
  k.id = kSkyMirror;
  k.reuse = Reuse::Frame;  // it has records beside its surfaces' own, as kSkyLight has
  k.inputs.push_back(told), k.inputs.push_back(others);
  require(r.add_kind(k, &error));
  k.inputs.resize(Told);
  ParamDecl set;
  set.name = "set", set.type = ParamType::U32;
  k.params.push_back(set);
  k.id = kMirrorRays;
  k.inputs.push_back(told);
  require(r.add_kind(k, &error));
  k.inputs.pop_back();
  k.id = kRecord, k.reuse = Reuse::Shared;
  require(r.add_kind(k, &error));

  add_members(r, false);
  for (const char* kind : {kSkyMirror, kMirrorRays, kRecord}) require(r.prefer(kind, gpu::DeviceClass::VulkanCore, {mirror_group(kMirrorQualities[0])}, &error));
}

void add_mirror_materials(Registry& r) {
  if (r.kind(kSkyMirror) && r.kind(view3d::kMaterials)) add_members(r, true);
}

}  // namespace palladion::render::sky
