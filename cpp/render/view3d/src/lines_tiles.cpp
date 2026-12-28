// engine.lines.tiles and engine.lines.drawn (lines_tiles.h). shaders/view3d/lines_tiles.slang and lines_lay.slang have the kernels.
#include "palladion/render/view3d/lines_tiles.h"
#include "palladion/render/view3d/air_over.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/graph/graph.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/view3d/lines.h"
#include "palladion/render/view3d/lines_halo.h"
#include "palladion/render/view3d/solids.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "moment_step.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using shutter_step::Address;
using shutter_step::Named;
using shutter_step::U;
using enum gpu::Access;

enum Port : U { Lines, Tiles, Solids, Pictures, Halo /* engine.lines.drawn's: of the cards; and the light round those that glow */ };
enum Param : U { View, Scene, ShownOnes };
enum Slot : U { Initial, Rooms, Entries, Report };
enum Pass : U { Begin, ClearAsked, Set, Count, Scan, Bases, Fill, Order, Keep };
enum Pipeline : U { CsSet, CsCount, CsScan, CsBases, CsFill, CsOrder };
constexpr const char* kEntries[] = {"csSet", "csCount", "csScan", "csBases", "csFill", "csOrder"};
enum Capacity : U { EntriesRoom, TimesRoom };
constexpr U kFold = 32768, kLanes = 64, kBlock = 256;  // lines_tiles.slang's

struct TilesPush {
  Address head = 0, quick = 0, rooms = 0, asked = 0, lists = 0, ends = 0, bases = 0, entries = 0, sorted = 0, solids = 0;
  U width = 0, height = 0, shown = 0, pad = 0;
};
struct LayPush {
  Address head = 0, quick = 0, asked = 0, lists = 0, cards = 0, sorted = 0;
  U width = 0, height = 0, shown = 0, margin = 0;
  Address solid = 0, veil = 0, quarters = 0, pictures[kLinePictures]{};
};
struct GlowPush {
  Address head = 0, asked = 0, solid = 0, veil = 0, cards = 0;
  U width = 0, height = 0, margin = 0, pad = 0;
  abi::HaloAt at;
  Address to = 0;
};
static_assert(sizeof(GlowPush) == shaders::push::lines_glow::g::size && sizeof(GlowPush) <= gpu::kPushBytes);
static_assert(sizeof(TilesPush) == shaders::push::lines_tiles::g::size && sizeof(LayPush) == shaders::push::lines_lay::g::size && sizeof(LayPush) <= gpu::kPushBytes);
struct Lists { U entries = 0, times = 0, entries_room = 0, times_room = 0; };  // LineLists
constexpr Address kQuickBytes = 160, kRoomBytes = 64;                          // LineQuick, LineRoom
constexpr Address kBasesAt = sizeof(Lists), kEndsAt = kBasesAt + 4 * kBlock;    // a picture has at most kBlock * kBlock tiles
constexpr U over(Address n, U each) { return U((n + each - 1) / each); }

const ViewLines& lines_of(const void* frame) {
  const auto& l = regions::FrameContext::from(frame).producers.lines;
  if (!l || l->head.steps != 1) throw std::invalid_argument("the frame context holds no lines of its whole shutter (view3d::ViewLines)");
  return *l;
}
struct Size {
  U width, height;
  std::array<U, 2> of;
  U tiles;
  explicit Size(const void* frame) {
    const auto& f = regions::FrameContext::from(frame);
    width = f.width(), height = f.height(), of = solid_tiles(width, height), tiles = of[0] * of[1];
  }
};
std::string mismatch(const SizeContext& c) {
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& p = c.nodes.front()->params;
  if (!f.producers.lines || f.producers.lines->head.steps != 1 || f.description->view->hash != p[View].hash || f.description->scene3->hash != p[Scene].hash) return "the shutter's lines have no prepared data of the whole shutter";
  if (Size(c.frame).tiles > kBlock * kBlock) return "the shutter's lines: the picture is too large";
  return "";
}

UseTemplate use(SlotRef s, gpu::Access a, U stage = gpu::kStageCompute) { return {s, a, stage}; }
SlotRef out(U component) { return SlotRef::output(graph::Port::Main, component); }
PassTemplate compute(const char* name, std::vector<UseTemplate> uses, const char* count = nullptr, Address fs = 0) {
  PassTemplate p{name, gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
  p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {}};
  if (count) p.cost->counts = {{count, Cost::Fs::fs(fs)}};
  return p;
}

// ---- Which pieces come into which tile
// What there is room for: as much as earlier frames needed, or at first what lines in films do. A line crosses few tiles beside its pieces' own, and few of its pieces go unevenly.
constexpr U kMostEntries = UINT32_MAX / 4;
Lists rooms_of(const SizeContext& c) {
  const Address points = lines_of(c.frame).head.points, tiles = Size(c.frame).tiles;
  Lists l;
  l.entries_room = U(std::min<Address>(c.learned[EntriesRoom].value_or(4 * points + 64 * tiles), kMostEntries)), l.times_room = U(std::clamp<Address>(c.learned[TimesRoom].value_or(points / 8 + 256), 1, 3 * points + 1));
  return l;
}
Address pieces(const SizeContext& c) { return lines_of(c.frame).head.points + Address(rooms_of(c).times_room); }

Fragment plan_tiles(const NodeShape&) {
  constexpr U copy = gpu::kStageCopy;
  Fragment f;
  f.cpu = true;
  f.slots = {{"initial", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"rooms"}, {"entries"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  const SlotRef lines = SlotRef::input(Lines, 0), solids = SlotRef::input(Tiles, 0, SolidTilesOf), rooms = SlotRef::own(Rooms), entries = SlotRef::own(Entries);
  // Provisional, by the trial of 2026-12-26 on an L4: 10,000 threads in .14 ms for all but the last.
  f.passes = {{"lines.begin", gpu::PassKind::Copy, 0, Axis::None, {use(SlotRef::own(Initial), Read, copy), use(out(LineListsOf), Write, copy)}, {}, {}},
              {"lines.clear.asked", gpu::PassKind::Fill, 0, Axis::None, {use(out(LineAsked), Write, copy)}, {}, {}},
              compute("lines.set", {use(lines, Read), use(out(LineListsOf), ReadWrite), use(out(LineRecords), Write), use(rooms, Write)}, "pieces", 10'000'000),
              compute("lines.count", {use(lines, Read), use(solids, Read), use(out(LineListsOf), ReadWrite), use(rooms, Read)}, "pieces", 10'000'000),
              compute("lines.sum", {use(out(LineListsOf), ReadWrite)}, "tiles", 2'000'000),
              compute("lines.sum.all", {use(out(LineListsOf), ReadWrite)}),
              compute("lines.file", {use(lines, Read), use(solids, Read), use(out(LineListsOf), ReadWrite), use(rooms, Read), use(out(LineAsked), ReadWrite), use(entries, Write)}, "pieces", 10'000'000),
              compute("lines.order", {use(out(LineListsOf), Read), use(entries, ReadWrite), use(out(LineSorted), Write)}, "tiles", 40'000'000),
              {"lines.report", gpu::PassKind::Copy, 0, Axis::None, {use(out(LineListsOf), Read, copy), use(SlotRef::own(Report), Write, copy)}, {}, {}}};
  f.judged = {{"lines", {Report}}};
  f.capacities = {"entries", "times"};
  return f;
}
std::vector<std::vector<Address>> outputs_tiles(const SizeContext& c) {
  const Address tiles = Size(c.frame).tiles;
  return {{4 * tiles, kEndsAt + 4 * tiles, kQuickBytes * pieces(c), 4 * Address(std::max(rooms_of(c).entries_room, 1u))}};
}
Sizes sizes_tiles(const SizeContext& c) {
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const Address entries = 4 * Address(std::max(rooms_of(c).entries_room, 1u)), records = kQuickBytes * pieces(c);
  s.slots = {kEndsAt + 4 * Address(Size(c.frame).tiles), kRoomBytes * pieces(c), entries, sizeof(Lists)};
  s.counts = {{"pieces", lines_of(c.frame).head.points, std::nullopt}, {"tiles", Size(c.frame).tiles, std::nullopt}};
  if (c.slot_bytes_limit && std::max(entries, records) > c.slot_bytes_limit) s.error = "the lines of a frame need " + std::to_string(std::max(entries, records)) + " bytes as one buffer; the device binds at most " + std::to_string(c.slot_bytes_limit);
  return s;
}
void upload(const CpuContext& c) {
  // As much as was laid out, which is what an attempt was given.
  const auto& bytes = c.sizes.output_bytes[0];
  Lists l;
  l.entries_room = U(bytes[LineSorted] / 4), l.times_room = U(bytes[LineRecords] / kQuickBytes - lines_of(c.frame).head.points);
  std::ranges::fill(c.stream[Initial], std::byte{});
  std::memcpy(c.stream[Initial].data(), &l, sizeof l);
}
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  Lists l;
  if (!words.empty() && words[0].size() >= sizeof l) std::memcpy(&l, words[0].data(), sizeof l);
  if (!l.entries_room) j.exceeded("invalid report of a frame's lines", 0, 1);
  const auto say = [&](U capacity, U room, U need) { need > room ? j.overflowed(capacity, need) : j.needed(capacity, need); };
  l.entries > kMostEntries ? j.overflowed(EntriesRoom, kUnmeetableDemand) : say(EntriesRoom, l.entries_room, l.entries);
  say(TimesRoom, l.times_room, l.times);
  return j;
}
void record_tiles(RecordContext& c) {
  const Size size(c.frame);
  switch (c.template_index) {
    case Begin: c.list.copy(c.pass, 0, 0, c.sizes.output_bytes[0][LineListsOf]); return;
    case ClearAsked: c.list.fill(c.pass, 0, c.sizes.output_bytes[0][LineAsked], 0); return;
    case Keep: c.list.copy(c.pass, 0, 0, sizeof(Lists)); return;
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  const U groups = over(lines_of(c.frame).head.points, kLanes), rooms = over(c.sizes.output_bytes[0][LineRecords] / kQuickBytes, kLanes);
  TilesPush p;
  p.head = by.if_named(SlotRef::input(Lines, 0)), p.quick = by.if_named(out(LineRecords)), p.rooms = by.if_named(SlotRef::own(Rooms)), p.asked = by.if_named(out(LineAsked));
  p.lists = by.address(out(LineListsOf)), p.bases = p.lists + kBasesAt, p.ends = p.lists + kEndsAt;
  p.entries = by.if_named(SlotRef::own(Entries)), p.sorted = by.if_named(out(LineSorted)), p.solids = by.if_named(SlotRef::input(Tiles, 0, SolidTilesOf));
  p.width = size.width, p.height = size.height, p.shown = c.nodes.front()->params[ShownOnes].u;
  const auto run = [&](Pipeline k, U x, U y = 1) { e->dispatch(c.pipelines[k], &p, sizeof p, x, y); };
  switch (c.template_index) {
    case Set: run(CsSet, std::min(groups, kFold), over(groups, kFold)); break;
    case Count: run(CsCount, std::min(rooms, kFold), over(rooms, kFold)); break;
    case Scan: run(CsScan, over(size.tiles, kBlock)); break;
    case Bases: run(CsBases, 1); break;
    case Fill: run(CsFill, std::min(rooms, kFold), over(rooms, kFold)); break;
    case Order: run(CsOrder, size.of[0], size.of[1]); break;
    default: break;
  }
  e->end();
}

// ---- The picture of them
bool veils(const void* frame) { return shutter_step::has_layer(frame); }
// Where a frame's cards are read as pictures (moment_step.h) their slots are its own, and what fills them comes before the lines.
enum LayPass : U { CardAddresses, ClearBins, CardBins, Lay, LayGlow };
enum LayPipeline : U { CsLay, CsLayVeils, CsLayCards, CsLayVeilsCards, WriteAddresses, SortBins, CsGlow, CsGlowCards };
moment_step::Shape shape_of(const void* frame) {
  const auto& f = regions::FrameContext::from(frame);
  return {f.width(), f.height(), f.producers.shutter->margin, 1, 1};
}
Fragment plan_drawn(const NodeShape& node) {
  Fragment f;
  const auto& pictures = node.inputs[Pictures];
  std::vector<UseTemplate> uses{use(SlotRef::input(Lines, 0), Read)};
  for (const U k : {LineListsOf, LineRecords, LineSorted}) uses.push_back(use(SlotRef::input(Tiles, 0, k), Read));
  for (const U k : {SolidsAsked, SolidsSolid, SolidsVeil}) uses.push_back(use(SlotRef::input(Solids, 0, k), Read));
  for (U k = 0; k < kLinePictures; ++k) uses.push_back(use(out(k), Write));
  if (node.kind == kLinesToAir) uses.push_back(use(out(kLinePictures), Write));
  if (!pictures.empty()) {
    f.cpu = true;
    const auto all = moment_step::slots();
    for (const U s : moment_step::kAsks) f.slots.push_back(all[s]);
    // What reads the cards themselves; the first two of them may be written.
    const auto card_uses = [&](std::vector<UseTemplate>& to, gpu::Access ref, gpu::Access bins) {
      to.push_back(use(SlotRef::own(0), Read)), to.push_back(use(SlotRef::own(1), ref)), to.push_back(use(SlotRef::own(2), bins));
      for (U e = 0; e < pictures.size(); ++e)
        if (pictures[e].first_same == e) to.push_back(use(SlotRef::input(Pictures, std::int32_t(e)), Read));
    };
    std::vector<UseTemplate> addresses, bins;
    card_uses(addresses, Write, Write), card_uses(bins, Read, ReadWrite), card_uses(uses, Read, Read);
    addresses.push_back(use(SlotRef::own(3), Read));
    f.passes = {compute("lines.cards.addresses", std::move(addresses)), {"lines.cards.clear", gpu::PassKind::Fill, 0, Axis::None, {use(SlotRef::own(2), Write, gpu::kStageCopy)}, {}, {}}, compute("lines.cards.bins", std::move(bins), "card tiles", 400'000)};
    f.passes[CardAddresses].table = 3, f.passes[CardBins].cost->dispatches = moment_step::kMostSorts;
  }
  const auto lays = uses;
  f.passes.push_back(compute("lines.lay", std::move(uses), "pixels", 400'000));
  if (node.inputs.size() > Halo) {  // the light round them, which is hidden by the same things
    std::vector<UseTemplate> of;
    for (const UseTemplate& u : lays)
      if (u.access == Read && !(u.slot.space == SlotRef::Space::Input && u.slot.index == Tiles)) of.push_back(u);
    of.push_back(use(SlotRef::input(Halo, 0, HaloLight), Read)), of.push_back(use(SlotRef::input(Halo, 0, HaloWhere), Read)), of.push_back(use(out(kLinePictures), Write));
    f.passes.push_back(compute("lines.glow", std::move(of), "pixels", 150'000));
  }
  return f;
}
Sizes sizes_drawn(const SizeContext& c) {
  Sizes s;
  s.error = mismatch(c);
  s.counts = {{"pixels", Address(c.width) * c.height, std::nullopt}};
  if (c.nodes.front()->inputs[Pictures].empty()) return s;
  const auto* pictures = shutter_step::pictures_of(c.frame);
  if (!pictures) return s.error = "the shutter's lines have no prepared cards", s;
  std::ranges::copy(moment_step::asks_bytes(*pictures, shape_of(c.frame)), std::back_inserter(s.slots));
  s.counts.push_back({"card tiles", pictures->tiles, std::nullopt});
  return s;
}
void upload_cards(const CpuContext& c) {
  if (!c.stream.empty() && !c.stream[0].empty()) moment_step::upload(*shutter_step::pictures_of(c.frame), shape_of(c.frame), c.stream[0]);
}
void record_drawn(RecordContext& c) {
  const bool cards = !c.nodes.front()->inputs[Pictures].empty();
  const auto pass = LayPass(c.template_index + (cards ? 0 : Lay));
  const auto* pictures = cards ? shutter_step::pictures_of(c.frame) : nullptr;
  if (pass == ClearBins) {
    c.list.fill(c.pass, 0, moment_step::bin_bytes(*pictures, shape_of(c.frame)), 0);
    return;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  if (pass == CardAddresses) {
    const U steps = U(scene::scene3_steps(*regions::FrameContext::from(c.frame).description));
    std::array<Address, moment_step::Spans + 1> slots{};
    for (U k = 0; k < 3; ++k) slots[moment_step::kAsks[k]] = by.address(SlotRef::own(k));
    const float ranges[] = {shutter_step::depth_range(c.frame, shutter_step::part(0, steps).step), shutter_step::depth_range(c.frame, shutter_step::part(1, steps).step)};
    moment_step::record_addresses(*e, c.pipelines[WriteAddresses], c.table(*e), *pictures, shape_of(c.frame), slots, moment_step::products(*pictures, by, Pictures), ranges);
    return e->end();
  }
  if (pass == CardBins) {
    moment_step::record_bins(*e, c.pipelines[SortBins], *pictures, by.address(SlotRef::own(1)));
    return e->end();
  }
  const Size size(c.frame);
  if (pass == LayGlow) {
    GlowPush p;
    const auto shape = halo_shape(*regions::FrameContext::from(c.frame).description, size.width, size.height, c.nodes.front()->params[ShownOnes].u != 0);
    if (!shape) throw std::logic_error("the lines' glow: none of them does");
    p.at = halo_at(*shape), p.at.light = by.handle(SlotRef::input(Halo, 0, HaloLight)), p.at.where = by.handle(SlotRef::input(Halo, 0, HaloWhere)), p.at.between = c.device.samplerHandle({});
    p.head = by.address(SlotRef::input(Lines, 0)), p.asked = by.address(SlotRef::input(Solids, 0, SolidsAsked)), p.solid = by.address(SlotRef::input(Solids, 0, SolidsSolid)), p.veil = by.address(SlotRef::input(Solids, 0, SolidsVeil));
    if (cards) p.cards = by.address(SlotRef::own(1)), p.margin = regions::FrameContext::from(c.frame).producers.shutter->margin;
    p.to = by.handle(out(kLinePictures)), p.width = size.width, p.height = size.height;
    e->dispatch(c.pipelines[cards ? CsGlowCards : CsGlow], &p, sizeof p, over(size.width, 8), over(size.height, 8));
    return e->end();
  }
  const auto tiles = [&](U k) { return by.address(SlotRef::input(Tiles, 0, k)); };
  LayPush p;
  p.head = by.address(SlotRef::input(Lines, 0)), p.quick = tiles(LineRecords), p.asked = by.address(SlotRef::input(Solids, 0, SolidsAsked)), p.lists = tiles(LineListsOf), p.sorted = tiles(LineSorted);
  p.solid = by.address(SlotRef::input(Solids, 0, SolidsSolid)), p.veil = by.address(SlotRef::input(Solids, 0, SolidsVeil));
  if (cards) p.cards = by.address(SlotRef::own(1)), p.margin = regions::FrameContext::from(c.frame).producers.shutter->margin;
  for (U k = 0; k < kLinePictures; ++k) p.pictures[k] = by.handle(out(k));
  if (c.nodes.front()->kind->id == kLinesToAir) p.quarters = by.handle(out(kLinePictures));
  p.width = size.width, p.height = size.height, p.shown = c.nodes.front()->params[ShownOnes].u;
  e->dispatch(c.pipelines[(veils(c.frame) ? CsLayVeils : CsLay) + (cards ? CsLayCards : 0)], &p, sizeof p, 2 * size.of[0], 4 * size.of[1]);  // a group is an eighth of a tile
  e->end();
}

NodeKind kind(const char* id, std::vector<PortDecl> ports) {
  const auto param = [](const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    return p;
  };
  NodeKind k;
  k.id = id;
  k.stage = Stage::Data;
  k.inputs = std::move(ports);
  k.params = {param("view", ParamType::Hash), param("scene3", ParamType::Hash), param("shown", ParamType::U32)};
  k.reuse = Reuse::Frame;
  return k;
}
PortDecl port(const char* name, Structure of) {
  PortDecl p;
  p.name = name, p.structure = of;
  return p;
}
}  // namespace

std::uint32_t lined_of(const scene::FrameDescription& d) {
  U out = 0;
  if (d.scene3)
    for (const scene::Lines& l : d.scene3->lines) out |= l.domain == schema::RadiometricDomain::DisplayReferred ? 2 : 1;
  return out;
}

void ensure_lines_drawn_form(Registry& r) {
  if (r.form(kLinesDrawnForm)) return;
  std::vector<Component> pictures;
  const auto more = [&](const char* name) { pictures.push_back({name, gpu::SlotKind::Texture, gpu::Format::RGBA16Float, gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc}); };
  for (const char* name : {"light.0", "light.1", "light.2", "light.3", "more"}) more(name);
  std::string error;
  if (!r.add_form({kLinesDrawnForm, pictures, ""}, &error)) throw std::logic_error("lines: " + error);
  more("glow");
  if (!r.add_form({kLinesDrawnGlowForm, std::move(pictures), ""}, &error)) throw std::logic_error("lines: " + error);
}

void register_lines_tiles(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_lines_tiles: " + error); };
  if (!r.kind(kLines) || !r.form(kLinesForm)) throw std::logic_error("register_lines_tiles: after register_lines");
  const auto bytes = [](const char* name, U record, const char* defined_by = "") { return Component{name, gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, record, gpu::Memory::Scratch, defined_by}; };
  require(r.add_form({kLineTilesForm, {bytes("asked", 4), bytes("lists", 4), bytes("records", kQuickBytes, "lists"), bytes("sorted", 4, "lists")}, ""}, &error));
  ensure_lines_drawn_form(r);
  register_halo_asks_form(r);
  ensure_air_forms(r);
  register_solids(r, {kLineTilesForm, kHaloAsksForm, kAirTilesForm});
  register_halo_asks(r);

  NodeKind tiles = kind(kLineTiles, {port("lines", Structure::Records), port("solids", Structure::Records)}), drawn = kind(kLinesDrawn, {port("lines", Structure::Records), port("tiles", Structure::Records), port("solids", Structure::Records), r.kind("engine.view3d")->inputs.at(1)});
  tiles.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  Raster frame;
  frame.grid = Grid::frame();
  drawn.output = fixed(ProductType{Domain::Data, Structure::PerPixel, graph::Coverage::None, frame});
  NodeKind glows = drawn, to_air = drawn;
  glows.id = kLinesDrawnGlow, glows.inputs.push_back(port("halo", Structure::PerPixel));
  to_air.id = kLinesToAir;
  auto pictures = r.form(kLinesDrawnForm)->components;
  pictures.push_back({"quarters", gpu::SlotKind::Texture, gpu::Format::RGBA32Uint, gpu::kTexSampled | gpu::kTexStorage, 0, gpu::Memory::Scratch, "more"});
  require(r.add_form({kLinesToAirForm, std::move(pictures), ""}, &error));
  require(r.add_kind(std::move(tiles), &error) && r.add_kind(std::move(drawn), &error) && r.add_kind(std::move(glows), &error) && r.add_kind(std::move(to_air), &error));

  Implementation t, d;
  t.kind = t.id = t.group = kLineTiles, d.kind = d.id = d.group = kLinesDrawn;
  t.classes = d.classes = {gpu::DeviceClass::VulkanCore};
  t.forms = {kLineTilesForm, "", {{kLinesForm}, {kSolidTilesForm}}}, d.forms = {kLinesDrawnForm, "", {{kLinesForm}, {kLineTilesForm}, {kSolidsForm}, {coverage2d::kLayerForm}}};
  const auto sorts = shaders::lines_tiles();
  const std::shared_ptr<const gpu::ShaderModule> lays[] = {shaders::lines_lay(), shaders::lines_lay_veils(), shaders::lines_lay_cards(), shaders::lines_lay_veils_cards()}, round[] = {shaders::lines_glow(), shaders::lines_glow_cards()};  // LayPipeline's
  t.exec.modules = {sorts}, d.exec.modules = {lays[0], lays[1], lays[2], lays[3]};
  for (const char* entry : kEntries) t.exec.pipelines.push_back(gpu::ComputePipelineDesc{sorts, entry, std::string("lines.tiles.") + entry});
  for (std::size_t k = 0; const char* name : {"lines.lay", "lines.lay.veils", "lines.lay.cards", "lines.lay.veils.cards"}) d.exec.pipelines.push_back(gpu::ComputePipelineDesc{lays[k++], "csLay", name});
  std::ranges::copy(moment_step::modules(), std::back_inserter(d.exec.modules));
  const auto cards = moment_step::pipelines();
  for (const U k : {moment_step::WriteAddresses, moment_step::SortBins}) d.exec.pipelines.push_back(cards[k]);
  coverage2d::ensure_layer_form(r);
  t.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan_tiles(nodes.front()); }, d.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan_drawn(nodes.front()); };
  t.exec.sizes = sizes_tiles, t.exec.outputs = outputs_tiles, t.exec.cpu = upload, t.exec.record = record_tiles, t.exec.judge = judge;
  d.exec.sizes = sizes_drawn, d.exec.cpu = upload_cards, d.exec.record = record_drawn;
  Implementation g = d;
  g.kind = g.id = g.group = kLinesDrawnGlow, g.forms.main = kLinesDrawnGlowForm, g.forms.inputs.push_back({kLineHaloForm});
  for (std::size_t k = 0; const char* name : {"lines.glow", "lines.glow.cards"}) g.exec.modules.push_back(round[k]), g.exec.pipelines.push_back(gpu::ComputePipelineDesc{round[k++], "csGlow", name});
  Implementation a = d;
  a.kind = a.id = a.group = kLinesToAir, a.forms.main = kLinesToAirForm;
  // The air's frames have no cards read as pictures. Only these two pipelines need distances per quarter.
  for (const U k : {CsLay, CsLayVeils}) {
    auto& p = std::get<gpu::ComputePipelineDesc>(a.exec.pipelines[k]);
    p.constants = {{"kToAir", true}}, p.label += ".air";
  }
  require(r.add_implementation(std::move(t), &error) && r.add_implementation(std::move(d), &error) && r.add_implementation(std::move(g), &error) && r.add_implementation(std::move(a), &error));
  for (const char* id : {kLineTiles, kLinesDrawn, kLinesDrawnGlow, kLinesToAir}) require(r.prefer(id, gpu::DeviceClass::VulkanCore, {id}, &error));
}

}  // namespace palladion::render::view3d
