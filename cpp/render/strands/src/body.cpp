// engine.strands.body (strands.h): once for a body, in its rows' own space. shaders/strands has the kernels: look, cells, sums, near, answers.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>

#include "palladion/graph/exec.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/strands/strands.h"
#include "palladion/scene/encoder.h"
#include "palladion/shaders/pld_strands_shaders.h"

namespace palladion::render::strands {
namespace {
using namespace graph;
using scene::Lines;
using U = std::uint32_t;
using Address = std::uint64_t;
using enum gpu::Access;
constexpr U over(Address n, U each) { return U((n + each - 1) / each); }

// make.h.slang's.
struct Ask {
  float base[3], width, roughness, specular, tilt;
  U colored, strands, each, room, entries;
};
struct Counts { U active = 0, entries = 0, cells[abi::kLevels]{}, room = 0, entries_room = 0, pad = 0; };
struct RowsAt { Address places = 0, shown = 0, widths = 0, colors = 0, ground = 0; };
constexpr Address kPartBytes = 32, kNearBytes = 16, kAnswerBytes = 12, kAimBytes = 20, kFiledBytes = 20;
constexpr U kPart = 4096, kKept = 19, kBlock = 256;  // rows to a part of the box; numbers to a cell; how many are summed at a time
constexpr U kCells = abi::kGrid * abi::kGrid * abi::kGrid, kBins = 8 * kCells;
constexpr U side_of(U level) { return abi::kGrid >> level; }
constexpr U cells_of(U level) { return side_of(level) * side_of(level) * side_of(level); }

struct LookPush { Address ask, look; };
struct CellsPush {
  Address ask = 0;
  RowsAt rows;
  Address head = 0, sums = 0, roots = 0;
  U first = 0, level = 0;
  Address cells = 0;
};
struct ListPush {
  Address head = 0, marks = 0, list = 0, counts = 0, ask = 0;
  U level = 0, room = 0;
  Address cells = 0;
};
struct SumsPush { Address of = 0, above = 0; U count = 0, third = 0; };
struct NearPush {
  Address ask = 0;
  RowsAt rows;
  Address head = 0, bins = 0, entries = 0, near = 0, counts = 0, order = 0;
  U first = 0, pad = 0;
  Address cells = 0, smooth = 0;
};
struct AnswersPush {
  Address ask = 0, head = 0, look = 0, counts = 0, list = 0, aims = 0, answers = 0;
  U first = 0, which = 0, room = 0;
  float fast = 1, on = 1;
  U pad = 0;
  Address cells = 0, held = 0, held1 = 0, held2 = 0, to = 0, smooth = 0;
};
namespace pushed = shaders::push;
static_assert(sizeof(LookPush) == pushed::look::g::size && sizeof(CellsPush) == pushed::cells::g::size && sizeof(ListPush) == pushed::cells::gList::size && sizeof(SumsPush) == pushed::sums::g::size &&
              sizeof(NearPush) == pushed::near::g::size && sizeof(AnswersPush) == pushed::answers::g::size && sizeof(AnswersPush) <= gpu::kPushBytes);

// ---- the light's rounds -------------------------------------------------------------------------------------------------
// How many ways of light a level's pictures hold at a time (answers.slang's kBatches): all of them in the coarsest, a third in the next, a sixth in the finest.
constexpr U kBatches[abi::kLevels] = {8, 16, abi::kWays};
// How many rounds at each level, the finest first; a byte each of the node's parameter.
constexpr U kRounds = 4 | 8 << 8 | 16 << 16;
constexpr U rounds_of(U all, U level) { return all >> (8 * level) & 255; }

enum Slot : U { AskOf, Parts, Sums, Roots, Marks, Coarse, CountsOf, Bins, Entries, Seats, Order, Report, Aims, Held, kSlots = Held + 2 * abi::kLevels };
constexpr U held(U level, U which) { return Held + 2 * level + which; }
enum Pass : U {
  Look, Smooth, Box, Head, ClearSums, ClearRoots, ClearBins, ClearSeats, ClearCounts, Pieces, RootsOf, Ground, Volumes, Mark, MarksUp, MarksTop, MarksDown, List,
  BinsOf, BinsUp, BinsNext, BinsTop, BinsDown, Fits, Tell, File, SeatsOf, SeatsUp, SeatsNext, SeatsTop, SeatsDown, Seat, Near, ClearHeld, Rounds
};
enum Port : U { RowsPort };
enum Param : U { Which, RoundsParam };
enum Capacity : U { CellsRoom, EntriesRoom };
enum Pipeline : U {
  CsLook, CsSmooth, CsRows, CsSides, CsParts, CsHead, CsStrands, CsRoots, CsGround, CsVolumes, CsMark, CsList, CsCounts, CsScan, CsFinish, CsCount, CsFile, CsSeats, CsSeat, CsNear,
  CsClear, CsFirst, CsBegin, CsWhole, CsFar, CsRound, CsKeep
};

struct Round {
  Pipeline kernel;
  U level, batch, from;  // the first of its ways; which of the level's two pictures it reads
  U n = 0;               // of the level's rounds of a batch
};
// Which picture of a level has its light at the end.
U stood(U all, U level) { return rounds_of(all, level) & 1; }
void add_rounds(std::vector<Round>& out, U all, U level, U batch) {
  const bool coarsest = level + 1 == abi::kLevels;
  out.push_back({coarsest ? CsFirst : CsBegin, level, batch, 1});
  if (!coarsest) out.push_back({CsFar, level, batch, 0});
  for (U k = 0; k < rounds_of(all, level); ++k) out.push_back({coarsest ? CsWhole : CsRound, level, batch, k & 1, k});
  if (!level) out.push_back({CsKeep, level, batch, stood(all, 0)});
  else for (U k = 0; k < kBatches[level]; k += kBatches[level - 1]) add_rounds(out, all, level - 1, batch + k);
}
std::vector<Round> rounds(U all) {
  std::vector<Round> out;
  add_rounds(out, all, abi::kLevels - 1, 0);
  return out;
}

// Chebyshev's way through the rounds (answers.slang's hasten). What is wrong in a cell's light a round turns into something between `low` and `high` of itself, by
// measure (24 to 96 plain rounds of white strands over a white ground against these): less than none where neighbours trade their light, and nearly all of it deep
// in a white body. Too high a `high`, or a `low` of 0, makes some cells worse.
struct Pace { float fast = 1, on = 1; };
Pace pace_of(U level, U n) {
  const double low = level == 2 ? -.2 : -.3, high = level == 2 ? .95 : .8;
  const double on = 2 / (2 - high - low), r = (high - low) / (2 - high - low);
  double fast = 1;
  for (U k = 1; k <= n; ++k) fast = 1 / (1 - r * r * fast / (k == 1 ? 2 : 4));
  return {float(fast), float(on)};
}

// ---- the rows -------------------------------------------------------------------------------------------------------------
ir::Hash hash_of(const Lines& l) {
  scene::Encoder e("palladion.strands.body.v1");
  e.hash(l.places->hash).present(bool(l.looks));
  if (l.looks) e.hash(l.looks->hash);
  for (const U v : l.values) e.u32(v);
  e.u32(l.rows).u32(l.strand).u8(l.color_encoded).f32(l.width).f32s(l.base_color).f32(l.roughness).f32(l.specular).f32(l.scale_tilt);
  return e.done();
}
const Lines* find(const void* frame, const Node& n) {
  const auto& s = regions::FrameContext::from(frame).description->scene3;
  if (s)
    for (const Lines& l : s->lines)
      if (l.strand && l.places && hash_of(l) == n.params[Which].hash) return &l;
  return nullptr;
}
const Lines& lines_of(const void* frame, const Node& n) {
  const Lines* l = find(frame, n);
  if (!l) throw std::invalid_argument("engine.strands.body: the frame has no such strands");
  return *l;
}
struct Size {
  U strands, each;
  Address points, pieces;
  explicit Size(const Lines& l) : strands(l.rows / l.strand), each(l.strand), points(Address(strands) * each), pieces(Address(strands) * (each - 1)) {}
};
// As many as were found, once that is known: the first try is there to count them, which takes a small part of what the rest does.
struct Room {
  U cells, entries;
  explicit Room(const SizeContext& c)
      : cells(U(std::clamp<Address>(c.learned[CellsRoom].value_or(64), 1, kCells))), entries(U(std::clamp<Address>(c.learned[EntriesRoom].value_or(64), 1, UINT32_MAX))) {}
};

// ---- the passes ----------------------------------------------------------------------------------------------------------
UseTemplate use(SlotRef s, gpu::Access a, U stage = gpu::kStageCompute) { return {s, a, stage}; }
SlotRef out(U component) { return SlotRef::output(graph::Port::Main, component); }
SlotRef own(U slot) { return SlotRef::own(slot); }
// Prices are provisional: the study's times on an L4.
PassTemplate compute(std::string name, std::vector<UseTemplate> uses, U dispatches = 1, const char* count = nullptr, Address fs = 0) {
  PassTemplate p{std::move(name), gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
  p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {}, dispatches};
  if (count) p.cost->counts = {{count, Cost::Fs::fs(fs)}};
  return p;
}
// How many threads a dispatch takes, so that none takes long. Of light a cell and a way of it is a thread.
constexpr U kPieces = 1 << 20, kGrounds = 1 << 19, kNears = 3 << 14, kLit = 1 << 19;
constexpr U kMostPoints = 1 << 22;  // near.slang's Filed has 22 bits for a row
constexpr U lit_at_once(U level) { return kLit / kBatches[level] / 64 * 64; }

Fragment plan(const NodeShape& node) {
  Fragment f;
  f.cpu = true, f.node_capacities = true;
  f.slots = {{"ask", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"parts"}, {"sums"}, {"roots"}, {"marks"}, {"coarse"}, {"counts"}, {"bins"}, {"entries"}, {"seats"}, {"order"},
             {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}, {"aims"}};
  for (U level = 0; level < abi::kLevels; ++level)
    for (const char* which : {".a", ".b"}) {
      SlotTemplate t;
      t.role = "light." + std::to_string(level) + which, t.kind = gpu::SlotKind::Texture, t.format = gpu::Format::RGBA16Float, t.usage = gpu::kTexSampled | gpu::kTexStorage;
      f.slots.push_back(std::move(t));
    }
  const UseTemplate ask = use(own(AskOf), Read), head = use(out(BodyHeadOf), Read);
  const auto rows = [&](std::vector<UseTemplate> uses) {
    uses.push_back(ask);
    for (U k = 0; k < node.inputs[RowsPort].size(); ++k) uses.push_back(use(SlotRef::input(RowsPort, std::int32_t(k)), Read));
    return uses;
  };
  const auto fill = [](const char* name, SlotRef s) { return PassTemplate{name, gpu::PassKind::Fill, 0, Axis::None, {use(s, Write, gpu::kStageCopy)}, {}, {}}; };
  constexpr U each_level = abi::kLevels, slices = kMostPoints / kPieces;
  f.passes = {compute("strands.look", {ask, use(out(BodyLook), Write)}),
              compute("strands.look.smooth", {ask, use(out(BodyLook), ReadWrite)}, 3),
              compute("strands.box", rows({use(own(Parts), Write)}), 1, "points", 40'000),
              compute("strands.head", rows({use(own(Parts), Read), use(out(BodyHeadOf), Write)})),
              fill("strands.clear.sums", own(Sums)),
              fill("strands.clear.roots", own(Roots)),
              fill("strands.clear.bins", own(Bins)),
              fill("strands.clear.seats", own(Seats)),
              fill("strands.clear.counts", own(CountsOf)),
              compute("strands.pieces", rows({head, use(own(Sums), ReadWrite)}), slices, "points", 8'000'000),
              compute("strands.roots", rows({head, use(own(Roots), ReadWrite)}), slices, "strands", 200'000),
              compute("strands.ground", rows({head, use(own(Sums), ReadWrite), use(own(Roots), Read)}), kMostPoints / kGrounds, "strands", 8'000'000),
              compute("strands.volumes", {use(own(Sums), Read), use(out(BodyCells), Write)}, each_level),
              compute("strands.mark", {use(out(BodyCells), Read), use(own(Marks), Write)}, each_level),
              compute("strands.marks.up", {use(own(Marks), ReadWrite)}, each_level),
              compute("strands.marks.top", {use(own(Marks), ReadWrite)}, each_level),
              compute("strands.marks.down", {use(own(Marks), ReadWrite)}, each_level),
              compute("strands.list", {use(out(BodyCells), Read), use(own(Marks), Read), use(out(BodyList), Write), use(own(Coarse), Write)}, each_level),
              compute("strands.bins", rows({head, use(own(Bins), ReadWrite)}), slices, "points", 2'000'000),
              compute("strands.bins.up", {use(own(Bins), ReadWrite)}),
              compute("strands.bins.next", {use(own(Bins), ReadWrite)}),
              compute("strands.bins.top", {use(own(Bins), ReadWrite), use(own(CountsOf), ReadWrite)}),
              compute("strands.bins.down", {use(own(Bins), ReadWrite)}),
              compute("strands.counts", {ask, use(own(Marks), Read), use(own(CountsOf), ReadWrite), use(out(BodyHeadOf), ReadWrite)}),
              {"strands.report", gpu::PassKind::Copy, 0, Axis::None, {use(own(CountsOf), Read, gpu::kStageCopy), use(own(Report), Write, gpu::kStageCopy)}, {}, {}},
              compute("strands.file", rows({head, use(own(CountsOf), Read), use(own(Bins), ReadWrite), use(own(Entries), Write)}), slices, "points", 2'000'000),
              compute("strands.seats", rows({head, use(own(Seats), ReadWrite)}), slices, "points", 400'000),
              compute("strands.seats.up", {use(own(Seats), ReadWrite)}),
              compute("strands.seats.next", {use(own(Seats), ReadWrite)}),
              compute("strands.seats.top", {use(own(Seats), ReadWrite)}),
              compute("strands.seats.down", {use(own(Seats), ReadWrite)}),
              compute("strands.seat", rows({head, use(own(Seats), ReadWrite), use(own(Order), Write)}), slices, "points", 400'000),
              compute("strands.near", rows({head, use(own(CountsOf), Read), use(own(Bins), Read), use(own(Entries), Read), use(own(Order), Read), use(out(BodyCells), Read), use(out(BodyNear), Write)}), over(kMostPoints, kNears), "points", 300'000'000)};
  std::vector<UseTemplate> pictures;
  for (U k = Held; k < kSlots; ++k) pictures.push_back(use(own(k), Write));
  f.passes.push_back(compute("strands.light.clear", std::move(pictures), 2 * abi::kLevels));

  const U all = node.param("rounds")->u;
  bool aimed = false, kept = false;
  for (const Round& r : rounds(all)) {
    std::vector<UseTemplate> uses{ask, head, use(out(BodyLook), Read), use(own(CountsOf), Read), use(r.level ? own(Coarse) : out(BodyList), Read), use(out(BodyCells), Read)};
    const char* name = "";
    const auto light = [&](U level) { uses.push_back(use(own(held(level, stood(all, level))), Read)); };
    if (r.kernel != CsFirst && r.kernel != CsBegin) uses.push_back(use(own(held(r.level, r.from)), Read));
    switch (r.kernel) {
      case CsFirst: name = "strands.light.first"; break;
      case CsBegin: name = "strands.light.begin", light(r.level + 1); break;
      case CsWhole: name = "strands.light.whole"; break;
      case CsFar:
        name = "strands.light.far";
        for (U k = r.level + 1; k < abi::kLevels; ++k) light(k);
        uses.push_back(use(own(Aims), aimed ? ReadWrite : Write)), aimed = true;
        break;
      case CsRound: name = "strands.light.round", uses.push_back(use(own(Aims), Read)); break;
      default: name = "strands.light.keep", uses.push_back(use(out(BodyAnswers), kept ? ReadWrite : Write)), kept = true; break;
    }
    if (r.kernel != CsFar && r.kernel != CsKeep) uses.push_back(use(own(held(r.level, r.from ^ 1)), ReadWrite));
    static constexpr const char* kCounted[] = {"cells", "cells.1", "cells.2"};
    f.passes.push_back(compute(std::string(name) + "." + std::to_string(r.level), std::move(uses), over(cells_of(r.level), lit_at_once(r.level)), kCounted[r.level], 30'000'000ull * kBatches[r.level]));
  }
  f.judged = {{"strands", {Report}}};
  f.capacities = {"cells", "entries"};
  return f;
}

// `marks`: the totals of the levels, then of each level its blocks and their blocks. `bins`: each, then their blocks, and theirs.
constexpr U blocks_of(U level) { return over(side_of(level), 8) * over(side_of(level), 8) * over(side_of(level), 4); }
constexpr Address marks_at(U level) {
  Address at = 4;
  for (U k = 0; k < level; ++k) at += blocks_of(k) + over(blocks_of(k), kBlock);
  return at;
}
constexpr U kBinBlocks = over(kBins, kBlock), kBinTops = over(kBinBlocks, kBlock);
constexpr U kSeatBlocks = over(kCells, kBlock), kSeatTops = over(kSeatBlocks, kBlock);
static_assert(kBinTops <= kBlock && over(blocks_of(0), kBlock) <= kBlock);
constexpr Address coarse_at(U level) { return level < 2 ? 0 : cells_of(1); }

Sizes sizes(const SizeContext& c) {
  Sizes s;
  const Lines* l = find(c.frame, *c.nodes.front());
  if (!l) {
    s.error = "engine.strands.body: the frame has no such strands";
    return s;
  }
  if (l->strand < 2 || l->rows > kMostPoints) {
    s.error = "engine.strands.body: strands of 2 points or more, and 2^22 points at most";
    return s;
  }
  const Size n(*l);
  const Room room(c);
  s.slots.assign(kSlots, 0);
  s.slots[AskOf] = sizeof(Ask), s.slots[Parts] = kPartBytes * std::max(over(n.points, kPart), 1u), s.slots[Sums] = 4ull * kKept * kCells, s.slots[Roots] = 4ull * kCells;
  s.slots[Marks] = 4 * marks_at(abi::kLevels), s.slots[Coarse] = 4 * (coarse_at(2) + cells_of(2)), s.slots[CountsOf] = s.slots[Report] = sizeof(Counts);
  s.slots[Bins] = 4ull * (Address(kBins) + kBinBlocks + kBinTops), s.slots[Entries] = kFiledBytes * room.entries;
  s.slots[Seats] = 4ull * (kCells + kSeatBlocks + kSeatTops + 1), s.slots[Order] = 4 * std::max<Address>(n.points, 1);
  s.slots[Aims] = kAimBytes * std::max<Address>(Address(room.cells) * kBatches[0], Address(cells_of(1)) * kBatches[1]);
  s.extents.assign(kSlots, {0, 0});
  for (U level = 0; level < abi::kLevels; ++level)
    for (U k = 0; k < 2; ++k) s.extents[held(level, k)] = {abi::kVolumeWidth >> level, 2 * kBatches[level] * (abi::kVolumeHeight >> (2 * level))};
  if (l->values[Lines::Ground] == Lines::kNone) s.absent = {Roots};
  s.counts = {{"points", n.points, std::nullopt}, {"strands", n.strands, std::nullopt}, {"cells", room.cells, std::nullopt}, {"cells.1", cells_of(1), std::nullopt}, {"cells.2", cells_of(2), std::nullopt}};
  if (const Address most = std::max({s.slots[Entries], s.slots[Aims], kAnswerBytes * abi::kWays * room.cells}); c.slot_bytes_limit && most > c.slot_bytes_limit)
    s.error = "engine.strands.body: " + std::to_string(most) + " bytes as one buffer; the device binds at most " + std::to_string(c.slot_bytes_limit);
  return s;
}
std::vector<std::vector<Address>> outputs(const SizeContext& c) {
  const Lines* l = find(c.frame, *c.nodes.front());
  const Room room(c);
  return {{sizeof(abi::BodyHead), 4ull * room.cells, kNearBytes * (l ? Size(*l).points : 1), kAnswerBytes * abi::kWays * room.cells, abi::kLookBytes, 0}};
}
void upload(const CpuContext& c) {
  const Lines& l = lines_of(c.frame, *c.nodes.front());
  const Size n(l);
  Ask a{{}, l.width, l.roughness, l.specular, l.scale_tilt, l.color_encoded, n.strands, n.each, U(c.sizes.output_bytes[0][BodyList] / 4), U(c.sizes.slots[Entries] / kFiledBytes)};
  for (int k = 0; k < 3; ++k) a.base[k] = l.base_color[k];
  std::memcpy(c.stream[AskOf].data(), &a, sizeof a);
}
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  Counts n;
  if (!words.empty() && words[0].size() >= sizeof n) std::memcpy(&n, words[0].data(), sizeof n);
  if (std::getenv("PLD_SAY")) { std::fprintf(stderr, "SAY body:"); for (std::size_t k = 0; k < sizeof n / 4; ++k) { U w; std::memcpy(&w, (const char*)&n + 4 * k, 4); std::fprintf(stderr, " %u", w); } std::fprintf(stderr, "\n"); }  // TRIAL
  if (!n.room) j.exceeded("invalid report of a body of strands", 0, 1);
  const auto say = [&](U capacity, U room, U need) { need > room ? j.overflowed(capacity, need) : j.needed(capacity, std::max(need, 1u)); };
  say(CellsRoom, n.room, n.active), say(EntriesRoom, n.entries_room, n.entries);
  return j;
}

void record(RecordContext& c) {
  const U pass = c.template_index;
  switch (pass) {
    case ClearSums: c.list.fill(c.pass, 0, c.sizes.slots[Sums], 0); return;
    case ClearRoots: c.list.fill(c.pass, 0, c.sizes.slots[Roots], 0); return;
    case ClearBins: c.list.fill(c.pass, 0, c.sizes.slots[Bins], 0); return;
    case ClearSeats: c.list.fill(c.pass, 0, c.sizes.slots[Seats], 0); return;
    case ClearCounts: c.list.fill(c.pass, 0, sizeof(Counts), 0); return;
    case Tell: c.list.copy(c.pass, 0, 0, sizeof(Counts)); return;
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  const Node& node = *c.nodes.front();
  const Lines& l = lines_of(c.frame, node);
  const Size n(l);
  const SlotAsk maybe{.may_be_missing = true};
  const auto address = [&](SlotRef s) { return c.names(s) ? c.address(*e, s, maybe) : 0; };
  const auto handle = [&](SlotRef s) { return c.handle(*e, s); };
  const auto run = [&](Pipeline k, const auto& push, U x, U y = 1, U z = 1) { e->dispatch(c.pipelines[k], &push, sizeof push, x, y, z); };
  // So many threads at a time.
  const auto slices = [&](Pipeline k, auto push, Address threads, U each, U y = 1) {
    for (Address at = 0; at < threads; at += each) push.first = U(at), run(k, push, over(std::min<Address>(each, threads - at), 64), y);
  };
  RowsAt rows;
  if (c.names(SlotRef::input(RowsPort, 0))) {
    const rows::Layout places = rows::layout_of(*l.places), looks = l.looks ? rows::layout_of(*l.looks) : rows::Layout{};
    const Address a = address(SlotRef::input(RowsPort, 0)), b = l.looks ? address(SlotRef::input(RowsPort, 1)) : 0;
    const auto at = [&](Lines::Of of) {
      const U v = l.values[of];
      return v == Lines::kNone ? 0 : of < Lines::Line ? a + 4 * places.kept[v] : b + 4 * looks.kept[v];
    };
    rows = {at(Lines::Place), at(Lines::Shown), at(Lines::Width), at(Lines::Color), at(Lines::Ground)};
  }
  const Address ask = address(own(AskOf)), head = address(out(BodyHeadOf)), counts = address(own(CountsOf)), marks = address(own(Marks)), bins = address(own(Bins));
  const U room = U(c.sizes.output_bytes[0][BodyList] / 4);
  CellsPush cells{ask, rows, head, address(own(pass == Box || pass == Head ? Parts : Sums)), address(own(Roots)), 0, 0, 0};
  const Address seats = address(own(Seats)), seat_blocks = seats + 4ull * kCells, seat_tops = seat_blocks + 4ull * kSeatBlocks;
  NearPush near{ask, rows, head, pass == SeatsOf || pass == Seat ? seats : bins, address(own(Entries)), address(out(BodyNear)), counts, address(own(Order)), 0, 0, 0, 0};
  const Address bin_blocks = bins + 4ull * kBins, bin_tops = bin_blocks + 4ull * kBinBlocks;
  switch (pass) {
    case Look: run(CsLook, LookPush{ask, address(out(BodyLook))}, over(129, 8), 33); break;
    case Smooth: run(CsSmooth, LookPush{ask, address(out(BodyLook))}, over(129, 8), 33, 4), run(CsRows, LookPush{ask, address(out(BodyLook))}, 33), run(CsSides, LookPush{ask, address(out(BodyLook))}, over(129, 8), 33); break;
    case Box: run(CsParts, cells, std::max(over(n.points, kPart), 1u)); break;
    case Head: run(CsHead, cells, 1); break;
    case Pieces: slices(CsStrands, cells, n.pieces, kPieces); break;
    case RootsOf: if (rows.ground) slices(CsRoots, cells, n.strands, kPieces); break;
    case Ground: if (rows.ground) slices(CsGround, cells, n.strands, kGrounds); break;
    case Volumes:
      cells.cells = handle(out(BodyCells));
      for (cells.level = 0; cells.level < abi::kLevels; ++cells.level) {
        const U side = over(side_of(cells.level), 4);
        run(CsVolumes, cells, side, side, side);
      }
      break;
    case Mark: case List:
      for (U level = 0; level < abi::kLevels; ++level) {
        ListPush p{0, marks + 4 * marks_at(level), 0, 0, 0, level, level ? cells_of(level) : room, handle(out(BodyCells))};
        if (pass == List) p.list = level ? address(own(Coarse)) + 4 * coarse_at(level) : address(out(BodyList));
        const U side = over(side_of(level), 8);
        run(pass == Mark ? CsMark : CsList, p, side, side, over(side_of(level), 4));
      }
      break;
    case MarksUp: case MarksTop: case MarksDown:
      for (U level = 0; level < abi::kLevels; ++level) {
        const Address at = marks + 4 * marks_at(level), above = at + 4 * blocks_of(level);
        const U up = over(blocks_of(level), kBlock);
        if (pass == MarksUp) run(CsScan, SumsPush{at, above, blocks_of(level)}, up);
        else if (pass == MarksTop) run(CsScan, SumsPush{above, marks + 4 * level, up}, 1);
        else run(CsFinish, SumsPush{at, above, blocks_of(level)}, up);
      }
      break;
    case BinsOf: slices(CsCount, near, n.pieces, kPieces); break;
    case BinsUp: run(CsScan, SumsPush{bins, bin_blocks, kBins}, kBinBlocks); break;
    case BinsNext: run(CsScan, SumsPush{bin_blocks, bin_tops, kBinBlocks}, kBinTops); break;
    case BinsTop: run(CsScan, SumsPush{bin_tops, counts + offsetof(Counts, entries), kBinTops}, 1); break;
    case BinsDown: run(CsFinish, SumsPush{bins, bin_blocks, kBins, kBinBlocks}, kBinBlocks); break;
    case Fits: run(CsCounts, ListPush{head, marks, 0, counts, ask}, 1); break;
    case File: slices(CsFile, near, n.pieces, kPieces); break;
    case SeatsOf: slices(CsSeats, near, n.points, kPieces); break;
    case SeatsUp: run(CsScan, SumsPush{seats, seat_blocks, kCells}, kSeatBlocks); break;
    case SeatsNext: run(CsScan, SumsPush{seat_blocks, seat_tops, kSeatBlocks}, kSeatTops); break;
    case SeatsTop: run(CsScan, SumsPush{seat_tops, seat_tops + 4ull * kSeatTops, kSeatTops}, 1); break;
    case SeatsDown: run(CsFinish, SumsPush{seats, seat_blocks, kCells, kSeatBlocks}, kSeatBlocks); break;
    case Seat: slices(CsSeat, near, n.points, kPieces); break;
    case Near:
      near.cells = handle(out(BodyCells)), near.smooth = c.device.samplerHandle({});
      slices(CsNear, near, n.points, kNears);
      break;
    case ClearHeld:
      for (U k = Held; k < kSlots; ++k) {
        AnswersPush p;
        p.to = handle(own(k));
        run(CsClear, p, over(c.sizes.extents[k][0], 8), over(c.sizes.extents[k][1], 8));
      }
      break;
    default: {
      const U all = node.params[RoundsParam].u;
      const Round r = rounds(all)[pass - Rounds];
      const auto light = [&](U level) { return handle(own(held(level, stood(all, level)))); };
      AnswersPush p{ask, head, address(out(BodyLook)), counts, r.level ? address(own(Coarse)) + 4 * coarse_at(r.level) : address(out(BodyList)), address(own(Aims)), address(out(BodyAnswers))};
      // The next coarser level's batch: the coarsest has all.
      p.which = r.level | r.batch << 8 | (r.level ? 0 : r.batch / kBatches[1] * kBatches[1]) << 16, p.room = r.level ? cells_of(r.level) : room;
      if (r.kernel == CsWhole || r.kernel == CsRound) {
        const Pace pace = pace_of(r.level, r.n);
        p.fast = pace.fast, p.on = pace.on;
      }
      p.cells = handle(out(BodyCells)), p.smooth = c.device.samplerHandle({});
      if (r.kernel != CsFirst && r.kernel != CsBegin) p.held = handle(own(held(r.level, r.from)));
      if (r.kernel == CsBegin) p.held1 = light(r.level + 1);
      if (r.kernel == CsFar) p.held2 = light(2), p.held1 = light(r.level + 1);
      if (r.kernel != CsFar && r.kernel != CsKeep) p.to = handle(own(held(r.level, r.from ^ 1)));
      slices(r.kernel, p, p.room, lit_at_once(r.level), kBatches[r.level]);
      break;
    }
  }
  e->end();
}
}  // namespace

NodeRef add_body(GraphBuilder& b, const Lines& l, std::uint32_t rounds) {
  std::vector<Input> rows;
  for (const auto& w : {l.places, l.looks})
    if (w) rows.push_back(Input::of(b.add(rows::kKind, {Value::of(w->hash)})));
  return b.add(kBody, {Value::of(hash_of(l)), Value::u32(rounds ? rounds : kRounds)}, {rows});
}

void register_body(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_body: " + error); };
  rows::ensure_form(r);
  const auto bytes = [](const char* name, U record) { return Component{name, gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, record}; };
  require(r.add_form({kBodyForm, {bytes("head", sizeof(abi::BodyHead)), bytes("list", 4), bytes("near", kNearBytes), bytes("answers", kAnswerBytes), bytes("look", 4),
                                  Component{"cells", gpu::SlotKind::Texture, gpu::Format::RGBA16Float, gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc}}, ""}, &error));
  NodeKind k;
  k.id = kBody, k.stage = Stage::Data, k.reuse = Reuse::Shared;
  PortDecl rows;
  rows.name = "rows", rows.domain = Domain::Data, rows.structure = Structure::Records, rows.list = true;
  k.inputs = {rows};
  ParamDecl which, how;
  which.name = "strands", which.type = ParamType::Hash, how.name = "rounds", how.type = ParamType::U32, how.shape = true;
  k.params = {which, how};
  ProductType t{Domain::Data, Structure::PerPixel, graph::Coverage::None, {}};
  t.raster.grid = Grid::extent(abi::kVolumeWidth, abi::kCellVolumes * abi::kLevelsHeight);
  k.output = fixed(t);
  require(r.add_kind(std::move(k), &error));

  Implementation i;
  i.kind = i.id = i.group = kBody;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kBodyForm, "", {{rows::kForm}}};
  const auto look = shaders::look(), cells = shaders::cells(), sums = shaders::sums(), near = shaders::near(), answers = shaders::answers();
  i.exec.modules = {look, cells, sums, near, answers};
  const auto add = [&](const auto& module, std::initializer_list<const char*> entries) {
    for (const char* entry : entries) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("strands.") + entry});
  };
  add(look, {"csLook", "csSmooth", "csRows", "csSides"});  // in Pipeline's order
  add(cells, {"csParts", "csHead", "csStrands", "csRoots", "csGround", "csVolumes", "csMark", "csList", "csCounts"});
  add(sums, {"csScan", "csFinish"});
  add(near, {"csCount", "csFile", "csSeats", "csSeat", "csNear"});
  add(answers, {"csClear", "csFirst", "csBegin", "csWhole", "csFar", "csRound", "csKeep"});
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes.front()); };
  i.exec.sizes = sizes, i.exec.outputs = outputs, i.exec.cpu = upload, i.exec.record = record, i.exec.judge = judge;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kBody, gpu::DeviceClass::VulkanCore, {kBody}, &error));
}

}  // namespace palladion::render::strands
