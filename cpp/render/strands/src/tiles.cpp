// engine.strands.tiles and engine.strands.drawn (frame.h). shaders/strands: tiles.slang and lay.slang have the kernels.
#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>
#include <string>

#include "bodies.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/strands/frame.h"
#include "palladion/render/view3d/lines_tiles.h"
#include "palladion/render/view3d/solids.h"
#include "palladion/shaders/pld_strands_shaders.h"

namespace palladion::render::strands {
namespace {
using namespace graph;
using U = std::uint32_t;
using Address = std::uint64_t;
using enum gpu::Access;
constexpr U cs = gpu::kStageCompute, kTile = 8, kBlock = 1024, kDigits = 256;
constexpr U over(Address n, U each) { return U((n + each - 1) / each); }

enum Port : U { Strands, Tiles, Solids };
enum Slot : U { Initial, Sums, First, Second, Counts, Report, Depths };
/// Of each round of the order three, and after them all `ranges` and `report`; the last round's third is the product's.
enum Pass : U { Begin, ClearAsked, ClearRanges, ClearDepths, Many, Sum, Pieces, Order };
enum Param : U { View, Section, Rounds };
enum Pipeline : U { CsMany, CsSum, CsPieces, CsCount, CsBefore, CsPlace, CsRanges };
constexpr Address kSomeBytes = 16;  // tiles.h.slang's kSomeWords
constexpr const char* kEntries[] = {"csMany", "csSum", "csPieces", "csCount", "csBefore", "csPlace", "csRanges"};
struct TilesHead { U pairs = 0, room = 0, across = 0, deep = 0, groups[3]{}, wide = 0; };  // StrandsTiles
struct TilesPush {
  Address drawn = 0, points = 0, solids = 0, asked = 0, tiles = 0, from = 0, to = 0, counts = 0, ranges = 0, depths = 0;
  U width = 0, height = 0, shift = 0, digits = 0;
};
struct LayPush {
  Address points = 0, pairs = 0, ranges = 0, asked = 0;
  U width = 0, height = 0;
  Address solid = 0, veil = 0, pictures[view3d::kLinePictures]{};
};
static_assert(sizeof(TilesPush) == shaders::push::tiles::g::size && sizeof(LayPush) == shaders::push::lay::g::size);

struct Size {
  U width, height, across, down, solids;
  explicit Size(const void* frame) {
    const auto& f = regions::FrameContext::from(frame);
    width = f.width(), height = f.height(), across = over(width, kTile), down = over(height, kTile);
    const auto of = view3d::solid_tiles(width, height);
    solids = of[0] * of[1];
  }
};
std::string mismatch(const SizeContext& c) {
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& p = c.nodes.front()->params;
  if (!f.producers.strands || f.description->view->hash != p[0].hash || f.description->scene3->hash != p[1].hash) return "the frame's strands have no prepared data";
  const Size size(c.frame);
  if (Address(size.across) * size.down > 1u << 20) return "strands: the picture is too large";
  return "";
}
SlotRef own(Slot s) { return SlotRef::own(s); }
PassTemplate compute(std::string name, std::vector<UseTemplate> uses, Address fs) {
  PassTemplate p{std::move(name), gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
  p.cost = Cost{Cost::Fs::fs(fs), {}, {}};  // provisional, by the study's times on an L4
  return p;
}

// ---- which pieces come into which tile
Fragment plan_tiles(U rounds) {
  constexpr U copy = gpu::kStageCopy, indirect = cs | gpu::kStageIndirect;
  Fragment f;
  f.cpu = true;
  f.slots = {{"initial", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"sums"}, {"first"}, {"second"}, {"counts"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}, {"depths"}};
  const SlotRef drawn = SlotRef::input(Strands, 0, StrandsDrawnOf), points = SlotRef::input(Strands, 0, StrandsPoints), solids = SlotRef::input(Tiles, 0, view3d::SolidTilesOf), head = out(StrandsTilesOf);
  f.passes = {{"strands.tiles.begin", gpu::PassKind::Copy, 0, Axis::None, {use(own(Initial), Read, copy), use(head, Write, copy)}, {}, {}},
              {"strands.clear.asked", gpu::PassKind::Fill, 0, Axis::None, {use(out(StrandsAsked), Write, copy)}, {}, {}},
              {"strands.clear.ranges", gpu::PassKind::Fill, 0, Axis::None, {use(out(StrandsRanges), Write, copy)}, {}, {}},
              {"strands.clear.depths", gpu::PassKind::Fill, 0, Axis::None, {use(own(Depths), Write, copy)}, {}, {}},
              compute("strands.many", {use(drawn, Read, indirect), use(points, Read), use(solids, Read), use(head, ReadWrite), use(own(Depths), ReadWrite), use(own(Sums), Write)}, 200'000'000'000),
              compute("strands.many.sum", {use(drawn, Read), use(head, ReadWrite), use(own(Sums), ReadWrite)}, 50'000'000'000),
              compute("strands.pieces", {use(drawn, Read, indirect), use(points, Read), use(solids, Read), use(head, Read), use(own(Depths), Read), use(own(Sums), Read), use(out(StrandsAsked), ReadWrite), use(own(First), Write)}, 300'000'000'000)};
  for (U k = 0; k < rounds; ++k) {
    const SlotRef from = own(k % 2 ? Second : First), to = k + 1 == rounds ? out(StrandsPairs) : own(k % 2 ? First : Second);
    const std::string of = std::to_string(k);
    f.passes.push_back(compute("strands.count." + of, {use(head, Read, indirect), use(from, Read), use(own(Counts), Write)}, 60'000'000'000));
    f.passes.push_back(compute("strands.before." + of, {use(head, Read), use(own(Counts), ReadWrite)}, 60'000'000'000));
    f.passes.push_back(compute("strands.place." + of, {use(head, Read, indirect), use(from, Read), use(own(Counts), Read), use(to, Write)}, 80'000'000'000));
  }
  f.passes.push_back(compute("strands.ranges", {use(head, Read, indirect), use(out(StrandsPairs), Read), use(out(StrandsRanges), ReadWrite)}, 50'000'000'000));
  f.passes.push_back({"strands.tiles.report", gpu::PassKind::Copy, 0, Axis::None, {use(head, Read, copy), use(own(Report), Write, copy)}, {}, {}});
  f.judged = {{"pairs", {Report}}};
  f.capacities = {"pairs"};
  return f;
}
U room_of(const SizeContext& c) {
  const Address points = regions::FrameContext::from(c.frame).producers.strands->points;
  return U(std::clamp<Address>(c.learned[0].value_or(std::min<Address>(2 * points, 1u << 21) + 4096), 64, UINT32_MAX / 8));
}
std::vector<std::vector<Address>> outputs_tiles(const SizeContext& c) {
  const Size size(c.frame);
  return {{4 * Address(size.solids), sizeof(TilesHead), 12 * Address(size.across) * size.down + kSomeBytes, 8 * Address(room_of(c))}};
}
Sizes sizes_tiles(const SizeContext& c) {
  Sizes s;
  s.error = mismatch(c);
  if (!s.error.empty()) return s;
  const Address pairs = 8 * Address(room_of(c)), points = regions::FrameContext::from(c.frame).producers.strands->points;
  // A strand is drawn by up to 8 pieces for each of its rows (picks.slang's kBetween).
  s.slots = {sizeof(TilesHead), 4 * Address(over(8 * points, 128) + 1), pairs, pairs, 4 * Address(over(room_of(c), kBlock) + 1) * kDigits, sizeof(TilesHead), 8 * Address(over(regions::FrameContext::from(c.frame).width(), kTile)) * over(regions::FrameContext::from(c.frame).height(), kTile)};
  if (c.slot_bytes_limit && pairs > c.slot_bytes_limit) s.error = "the strands of a frame need " + std::to_string(pairs) + " bytes as one buffer; the device binds at most " + std::to_string(c.slot_bytes_limit);
  return s;
}
void upload(const CpuContext& c) {
  const Size size(c.frame);
  TilesHead h;
  h.room = U(c.sizes.output_bytes[0][StrandsPairs] / 8), h.across = size.across, h.deep = std::min(8 * c.nodes.front()->params[Rounds].u - U(std::bit_width(size.across * size.down - 1)), 24u);
  std::memcpy(c.stream[Initial].data(), &h, sizeof h);
}
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  TilesHead h;
  if (!words.empty() && words[0].size() >= sizeof h) std::memcpy(&h, words[0].data(), sizeof h);
  if (!h.room) j.exceeded("invalid report of a frame's strands in tiles", 0, 1);
  if (h.pairs == UINT32_MAX) j.exceeded("tiles that the strands of a frame lie over: they are too wide for so many", 1u << 30, 16ull * h.wide);
  else h.pairs > h.room ? j.overflowed(0, h.pairs) : j.needed(0, h.pairs);
  return j;
}
void record_tiles(RecordContext& c) {
  const Size size(c.frame);
  const U pass = c.template_index, rounds = c.nodes.front()->params[Rounds].u, ranges = Order + 3 * rounds;
  switch (pass) {
    case Begin: c.list.copy(c.pass, 0, 0, sizeof(TilesHead)); return;
    case ClearAsked: c.list.fill(c.pass, 0, c.sizes.output_bytes[0][StrandsAsked], 0); return;
    case ClearRanges: c.list.fill(c.pass, 0, 8 * Address(size.across) * size.down + kSomeBytes, 0); return;
    case ClearDepths: c.list.fill(c.pass, 0, 8 * Address(size.across) * size.down, 0); return;
    default: break;
  }
  if (pass > ranges) return void(c.list.copy(c.pass, 0, 0, sizeof(TilesHead)));
  auto* e = c.open();
  if (!e) return;
  const auto address = [&](SlotRef s) { return c.names(s) ? c.address(*e, s) : 0; };
  const SlotRef head = out(StrandsTilesOf), drawn = SlotRef::input(Strands, 0, StrandsDrawnOf);
  TilesPush p;
  p.drawn = address(drawn), p.points = address(SlotRef::input(Strands, 0, StrandsPoints)), p.solids = address(SlotRef::input(Tiles, 0, view3d::SolidTilesOf)), p.asked = address(out(StrandsAsked));
  p.tiles = address(head), p.ranges = address(out(StrandsRanges)), p.depths = address(own(Depths)), p.width = size.width, p.height = size.height, p.digits = over(c.sizes.output_bytes[0][StrandsPairs] / 8, kBlock) * kDigits;
  constexpr Address kGroupsAt = offsetof(TilesHead, groups), kPiecesAt = offsetof(abi::StrandsDrawn, piece_groups);
  const auto run = [&](Pipeline k, SlotRef by, Address at) { e->dispatchIndirect(c.pipelines[k], &p, sizeof p, c.use(by), at); };
  if (pass < Order) {
    p.counts = address(own(Sums)), p.to = address(own(First));
    if (pass == Sum) e->dispatch(c.pipelines[CsSum], &p, sizeof p, 1);
    else run(pass == Many ? CsMany : CsPieces, drawn, kPiecesAt);
  } else if (pass < ranges) {
    const U round = (pass - Order) / 3, which = (pass - Order) % 3;
    p.shift = 8 * round, p.counts = address(own(Counts)), p.from = address(own(round % 2 ? Second : First)), p.to = address(round + 1 == rounds ? out(StrandsPairs) : own(round % 2 ? First : Second));
    if (which == 1) e->dispatch(c.pipelines[CsBefore], &p, sizeof p, kDigits);
    else run(which == 0 ? CsCount : CsPlace, head, kGroupsAt);
  } else {
    p.from = address(out(StrandsPairs));
    run(CsRanges, head, kGroupsAt);
  }
  e->end();
}

// ---- the picture of them
Fragment plan_drawn() {
  Fragment f;
  std::vector<UseTemplate> uses{use(SlotRef::input(Strands, 0, StrandsPoints), Read), use(SlotRef::input(Tiles, 0, StrandsPairs), Read), use(SlotRef::input(Tiles, 0, StrandsRanges), Read, cs | gpu::kStageIndirect), use(SlotRef::input(Solids, 0, view3d::SolidsAsked), Read),
                                use(SlotRef::input(Solids, 0, view3d::SolidsSolid), Read), use(SlotRef::input(Solids, 0, view3d::SolidsVeil), Read)};
  for (U k = 0; k < view3d::kLinePictures; ++k) uses.push_back(use(out(k), Write));
  f.passes = {compute("strands.lay", std::move(uses), 2'500'000'000'000)};
  return f;
}
Sizes sizes_drawn(const SizeContext& c) {
  Sizes s;
  s.error = mismatch(c);
  return s;
}
void record_drawn(RecordContext& c) {
  auto* e = c.open();
  if (!e) return;
  const Size size(c.frame);
  LayPush p;
  p.points = c.address(*e, SlotRef::input(Strands, 0, StrandsPoints)), p.pairs = c.address(*e, SlotRef::input(Tiles, 0, StrandsPairs)), p.ranges = c.address(*e, SlotRef::input(Tiles, 0, StrandsRanges)), p.asked = c.address(*e, SlotRef::input(Solids, 0, view3d::SolidsAsked));
  p.width = size.width, p.height = size.height;
  p.solid = c.address(*e, SlotRef::input(Solids, 0, view3d::SolidsSolid)), p.veil = c.address(*e, SlotRef::input(Solids, 0, view3d::SolidsVeil));
  for (U k = 0; k < view3d::kLinePictures; ++k) p.pictures[k] = c.handle(*e, out(k));
  e->dispatchIndirect(c.pipelines[0], &p, sizeof p, c.use(SlotRef::input(Tiles, 0, StrandsRanges)), 8 * Address(size.across) * size.down);
  e->dispatch(c.pipelines[1], &p, sizeof p, size.across, size.down);
  e->end();
}
NodeKind kind(const char* id, std::vector<PortDecl> ports) {
  const auto param = [](const char* name) {
    ParamDecl p;
    p.name = name, p.type = ParamType::Hash;
    return p;
  };
  NodeKind k;
  k.id = id;
  k.stage = Stage::Data;
  k.inputs = std::move(ports);
  k.params = {param("view"), param("scene3")};
  k.reuse = Reuse::Frame;
  return k;
}
PortDecl port(const char* name, Structure of) {
  PortDecl p;
  p.name = name, p.structure = of;
  return p;
}
}  // namespace

std::uint32_t rounds_for(U width, U height) { return std::bit_width(over(width, kTile) * over(height, kTile) - 1) <= 15 ? 3 : 4; }

void register_strands_tiles(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_strands_tiles: " + error); };
  view3d::ensure_lines_drawn_form(r), view3d::ensure_strand_tiles_form(r);
  // A key has its tile above and how far away it is there below: three rounds of eight bits leave nine for that in a picture of 1080p, between the nearest and the
  // farthest that come into the tile, which is finer than strands lie. A larger picture takes a fourth.
  NodeKind tiles = kind(kStrandTiles, {port("strands", Structure::PerPixel), port("solids", Structure::Records)}), drawn = kind(kStrandsDrawn, {port("strands", Structure::PerPixel), port("tiles", Structure::Records), port("solids", Structure::Records)});
  ParamDecl rounds;
  rounds.name = "rounds", rounds.type = ParamType::U32, rounds.shape = rounds.derived = true;
  tiles.params.push_back(rounds);
  tiles.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  Raster frame;
  frame.grid = Grid::frame();
  drawn.output = fixed(ProductType{Domain::Data, Structure::PerPixel, graph::Coverage::None, frame});
  require(r.add_kind(std::move(tiles), &error) && r.add_kind(std::move(drawn), &error));
  Implementation t, d;
  t.kind = t.id = t.group = kStrandTiles, d.kind = d.id = d.group = kStrandsDrawn;
  t.classes = d.classes = {gpu::DeviceClass::VulkanCore};
  t.forms = {view3d::kStrandTilesForm, "", {{kStrandsForm}, {view3d::kSolidTilesForm}}}, d.forms = {view3d::kLinesDrawnForm, "", {{kStrandsForm}, {view3d::kStrandTilesForm}, {view3d::kSolidsForm}}};
  const auto sorts = shaders::tiles(), lays = shaders::lay();
  t.exec.modules = {sorts}, d.exec.modules = {lays};
  for (const char* entry : kEntries) t.exec.pipelines.push_back(gpu::ComputePipelineDesc{sorts, entry, std::string("strands.tiles.") + entry});
  d.exec.pipelines = {gpu::ComputePipelineDesc{lays, "csLay", "strands.lay"}, gpu::ComputePipelineDesc{lays, "csNone", "strands.none"}};
  t.exec.plan = [](std::span<const NodeShape> n, const PlanContext&) { return plan_tiles(n.front().param("rounds")->u); }, d.exec.plan = [](std::span<const NodeShape>, const PlanContext&) { return plan_drawn(); };
  t.exec.sizes = sizes_tiles, t.exec.outputs = outputs_tiles, t.exec.cpu = upload, t.exec.record = record_tiles, t.exec.judge = judge;
  d.exec.sizes = sizes_drawn, d.exec.record = record_drawn;
  require(r.add_implementation(std::move(t), &error) && r.add_implementation(std::move(d), &error));
  for (const char* id : {kStrandTiles, kStrandsDrawn}) require(r.prefer(id, gpu::DeviceClass::VulkanCore, {id}, &error));
}

}  // namespace palladion::render::strands
