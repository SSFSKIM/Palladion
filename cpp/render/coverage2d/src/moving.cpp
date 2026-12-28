// The passes of engine.overlay2d.moving (moving.h); sweep.h has what the CPU lays out for them, bin_layout.h's "Sweeps" how they go.
//
// The parts of the shutter go through each pass side by side, each in its own part of the buffers. What they find goes to sums that they
// share, and the last pass leaves the mean.
#include <algorithm>
#include <cstring>
#include <map>

#include "node_parts.h"
#include "palladion/ir/hash.h"
#include "palladion/render/coverage2d/moving.h"
#include "palladion/graph/forms.h"
#include "palladion/render/coverage2d/fine.h"
#include "palladion/render/coverage2d/sweep.h"
#include "palladion/shaders/pld_coverage2d_bin_shaders.h"
#include "palladion/shaders/pld_coverage2d_shaders.h"

namespace palladion::render::coverage2d::parts {
namespace {

using namespace graph;
using U = uint32_t;

struct LooksPush {
  uint64_t constants = 0, work = 0, paints = 0, pixels = 0, records = 0, places = 0, cover = 0, looks = 0, sums = 0, report = 0, products = 0;
  U width = 0, height = 0, points = 0, base = 0, ends = 0, list = 0, parts = 0, zero = 0;
};
using LooksLayout = shaders::push::coverage2d_looks::g;
static_assert(sizeof(LooksPush) == LooksLayout::size && offsetof(LooksPush, zero) == LooksLayout::offset::zero && offsetof(LooksPush, products) == LooksLayout::offset::products);

enum Slot : U { Constants, Draws, Paths, Work, Report, Found, Cover, Places, Looks, Sums, kSlots };
enum Kernel : U {
  BinDraws, BinPrep, BinCurves, BinCount, BinRows, BinScan, BinPlace, FoldTiles, FoldDeep, NearDraws, LookTimes,
  Clear, ClearPixels, Plain, Drawn, Values, PlainMany, DrawnMany, Mean, PicturePlaces, kKernels
};
constexpr const char* kNames[] = {"coverage2d.moving.draws", "coverage2d.moving.bases", "coverage2d.moving.chords", "coverage2d.moving.count", "coverage2d.moving.rows",
                                  "coverage2d.moving.offsets", "coverage2d.moving.place", "coverage2d.moving.fold", "coverage2d.moving.fold_deep", "coverage2d.moving.near",
                                  "coverage2d.moving.times", "", "coverage2d.moving.clear", "coverage2d.moving.looks", "", "", "coverage2d.moving.many", "", "coverage2d.moving.mean"};
constexpr char kReport[] = "coverage2d.moving.report";

const bin::Swept& swept_of(const void* frame, std::span<const Node* const> nodes) {
  const auto& data = frame_data(regions::FrameContext::from(frame));
  const Moving* moving = data.moving();
  if (!moving || !moving->swept || moving->hash != step_of(nodes)) throw std::invalid_argument("the frame's data has no such sweep (coverage2d::FrameData::sweep)");
  return moving->swept;
}

Fragment plan(std::span<const NodeShape> shapes, const PlanContext& pc) {
  using enum gpu::Memory;
  using enum gpu::Access;
  constexpr auto Bytes = gpu::SlotKind::Bytes;
  constexpr U compute = gpu::kStageCompute, both = gpu::kStageCompute | gpu::kStageIndirect;
  Fragment f;
  f.cpu = true;
  f.slots = {{"constants", Bytes, Stream}, {"draws", Bytes, Stream}, {"paths", Bytes, Stream}, {"work"}, {"report"}, {"found", Bytes, Readback}, {"cover"}, {"places"}, {"looks"}, {"sums"}};
  for (const U s : {Work, Report, Cover, Places, Looks, Sums}) f.slots[s].lifetime_local = true;
  const SlotRef pixels = SlotRef::output(Port::Main, regions::OverlayPixels), tiles = SlotRef::output(Port::Main, regions::OverlayTiles);
  using Uses = std::vector<UseTemplate>;
  const auto own = [](Slot s, gpu::Access a, U stages = gpu::kStageCompute) { return UseTemplate{SlotRef::own(s), a, stages}; };
  const auto pass = [&](Kernel k, Uses uses, uint64_t us, U dispatches = 1) {
    PassTemplate p;
    p.name = kNames[k];
    Cost cost;
    cost.fixed = Cost::Fs::fs(us * 1'000'000'000);
    cost.dispatches = dispatches * 8;
    p.cost = cost;
    p.uses = std::move(uses);
    f.passes.push_back(std::move(p));
  };
  f.passes.push_back(places_pass(pc.device_class, Draws, Places, shapes.front()));
  // Prices are guesses: about twice what a page of 2,300 letters that a camera comes nearer to took on the L4.
  pass(BinDraws, {own(Constants, Read), own(Draws, Read), own(Paths, Read), own(Work, Write), own(Report, Write)}, 100);
  pass(BinPrep, {own(Constants, Read), own(Work, ReadWrite), own(Report, ReadWrite)}, 100);
  pass(BinCurves, {own(Constants, Read), own(Draws, Read), own(Paths, Read), own(Work, ReadWrite), own(Report, ReadWrite)}, 300);
  pass(BinCount, {own(Constants, Read), own(Draws, Read), own(Paths, Read), own(Work, ReadWrite), own(Report, ReadWrite)}, 1000);
  pass(BinRows, {own(Constants, Read), own(Draws, Read), own(Work, ReadWrite), own(Report, ReadWrite)}, 300);
  pass(BinScan, {own(Constants, Read), own(Draws, Read), own(Work, ReadWrite), own(Report, ReadWrite)}, 200);
  pass(BinPlace, {own(Constants, Read), own(Draws, Read), own(Paths, Read), own(Work, ReadWrite), own(Report, ReadWrite)}, 1000);
  pass(FoldTiles, {own(Constants, Read), own(Draws, Read), own(Work, ReadWrite), own(Report, ReadWrite), own(Cover, Write)}, 1000);
  pass(FoldDeep, {own(Constants, Read), own(Draws, Read), own(Work, ReadWrite), own(Report, ReadWrite), own(Cover, ReadWrite)}, 1000);
  pass(NearDraws, {own(Constants, Read), own(Work, Read, both), own(Report, ReadWrite), own(Cover, ReadWrite), own(Sums, Write)}, 3000, 2);
  pass(LookTimes, {own(Constants, Read), own(Work, Read, both), own(Report, ReadWrite), own(Cover, ReadWrite), own(Looks, Write), own(Sums, ReadWrite)}, 5000);
  pass(ClearPixels, {own(Constants, Read), own(Sums, ReadWrite)}, 500);
  const auto looks = [&](gpu::Access to) {
    return Uses{own(Constants, Read), own(Work, Read), own(Draws, Read), own(Places, Read), own(Cover, Read, to == Write ? both : compute), own(Looks, ReadWrite), own(Sums, ReadWrite),
                own(Report, to == Write ? ReadWrite : Read, to == Write ? compute : both), {pixels, to, compute}, {tiles, to, compute}};
  };
  pass(Plain, looks(Write), 20000, 3);  // what nobody finds written by it, the mean writes
  read_placed(f.passes.back(), shapes.front());
  pass(PlainMany, looks(ReadWrite), 10000, 2);
  read_placed(f.passes.back(), shapes.front());
  pass(Mean, {own(Constants, Read), own(Report, Read), own(Sums, Read), {pixels, ReadWrite, compute}, {tiles, ReadWrite, compute}}, 1000);
  PassTemplate p;
  p.name = kReport;
  p.kind = gpu::PassKind::Copy;
  p.uses = {{SlotRef::own(Report), Read, gpu::kStageCopy}, {SlotRef::own(Found), Write, gpu::kStageCopy}};
  f.passes.push_back(std::move(p));
  f.judged = {{"front passes", {Found}}};
  f.capacities.assign(kMovingRooms.begin(), kMovingRooms.end());
  return f;
}

constexpr uint64_t even(uint64_t n) { return (n + 255) & ~uint64_t(255); }
constexpr uint64_t kReportStride = even(4 * std::max(K_HARD + 3, SW_MANY_ARGS + 8));  // from one part's report to the next (sweep.cpp)

// Where each part's bytes begin in the slots, and at the end what they come to.
using Places_ = std::array<uint64_t, kSlots>;
struct Laid {
  std::vector<Places_> at;
  std::vector<std::array<U, C_WORDS>> constants;
  std::vector<bin::SweptSize> sizes;
  std::vector<std::array<uint64_t, 2>> ends;  // the bytes of the draws at a part's begin and end; 0: its own
  std::vector<std::pair<uint64_t, const std::vector<bin::Draw>*>> poses;
};
Laid lay(const bin::Swept& swept, const bin::Rooms& rooms) {
  Laid out;
  out.at.resize(swept.parts.size() + 1);
  for (size_t i = 0; i < swept.parts.size(); ++i) {
    const bin::Upload& u = swept.parts[i].upload;
    out.constants.push_back(u.constants);
    const bin::SweptSize& s = out.sizes.emplace_back(bin::lay_sweep(out.constants.back(), u, rooms));
    Places_ own{};
    own[Constants] = 4 * C_WORDS;
    own[Draws] = u.draws.size() * sizeof(bin::Draw) + 4 * u.table_words();
    own[Work] = 4ull * s.work, own[Report] = own[Found] = 4ull * u.bounds.report_words;
    own[Cover] = 4ull * s.cover, own[Places] = places_bytes(u.paints), own[Looks] = 4ull * SW_LOOK_WORDS * s.looks;
    for (U k = 0; k < kSlots; ++k) out.at[i + 1][k] = out.at[i][k] + even(own[k]);
  }
  uint64_t& draws = out.at.back()[Draws];
  std::map<const void*, uint64_t> known;
  for (const auto& part : swept.parts) {
    auto& to = out.ends.emplace_back();
    for (const size_t e : {0, 1}) {
      if (!part.ends[e]) continue;
      const auto [it, fresh] = known.try_emplace(part.ends[e].get(), draws);
      if (fresh) out.poses.push_back({draws, part.ends[e].get()}), draws += even(part.ends[e]->size() * sizeof(bin::Draw));
      to[e] = it->second;
    }
  }
  const U nt = out.constants[0][C_TX] * out.constants[0][C_TY];
  out.at.back()[Paths] = std::max<uint64_t>(4ull * swept.path_words, 4);
  out.at.back()[Sums] = 4ull * nt * (SW_TILE_SUMS + 256 * SW_PIXEL_SUMS);
  return out;
}
// A frame's looks, and the pixels that its pieces come near, are about as many whether its shutter is in one part or in eight, so what one
// frame says of them to the next is for all its parts together. Of the others each part has as many.
bool by_frame(size_t room) { return room <= size_t(bin::Room::DrawnLooks); }
static_assert(size_t(bin::Room::Near) == 0 && size_t(bin::Room::Looks) == 1 && size_t(bin::Room::DrawnLooks) == 2);
// What a part has.
bin::Rooms rooms_of(const Sizes& s, size_t parts) {
  bin::Rooms r{};
  for (size_t k = 0; k < r.size(); ++k) {
    const uint64_t total = std::ranges::find(s.counts, std::string_view(kMovingRooms[k]), &Count::name)->total;
    r[k] = U(by_frame(k) ? (total + parts - 1) / parts : total);
  }
  return r;
}
// Whether the frame has to do with fewer looks than its pixels ask for.
bool few_of(const Sizes& s) {
  return std::ranges::any_of(s.counts, [](const Count& n) { return (n.name == kMovingRooms[size_t(bin::Room::Looks)] || n.name == kMovingRooms[size_t(bin::Room::DrawnLooks)]) && n.total > bin::kMostFrameLooks; });
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const auto& ctx = regions::FrameContext::from(c.frame);
    if (ctx.settings.output_width != c.width || ctx.settings.output_height != c.height) throw std::invalid_argument("coverage2d: the step was not laid out at the node's size");
    const bin::Swept& swept = swept_of(c.frame, c.nodes);
    // Room for what was asked, else for what frames before took and some more, else for what such parts take.
    const size_t parts = swept.parts.size();
    for (size_t k = 0; k < bin::kRooms.size(); ++k) {
      uint64_t room = 0;
      const bool looks = k == size_t(bin::Room::Looks) || k == size_t(bin::Room::DrawnLooks);
      for (const auto& part : swept.parts) room = std::max<uint64_t>(room, part.first[k]);
      if (by_frame(k)) room *= parts;
      if (k < c.learned.size() && c.learned[k]) {
        // One pass after the other says what it lacks, so a frame that needs more than those before it would be drawn again for each: it
        // has what such parts take at the least, but for the looks, which are the most of it.
        const uint64_t before = c.demanded(U(k)) ? *c.learned[k] : *c.learned[k] + *c.learned[k] / 4 + 256 * parts;
        room = looks || c.demanded(U(k)) ? before : std::max(room, before);
      }
      // A demand past the most says that this very frame lacks looks (few_of), as it would if it were drawn alone.
      const uint64_t most = looks ? bin::kMostFrameLooks : k == size_t(bin::Room::Near) ? bin::kMostNear : UINT32_MAX / 32;
      s.counts.push_back({kMovingRooms[k], room > most && looks && c.demanded(U(k)) ? most + parts : std::min(most, room), std::nullopt});
    }
    const Laid laid = lay(swept, rooms_of(s, parts));
    s.slots.assign(laid.at.back().begin(), laid.at.back().end());
    size_t places = 0;
    for (const auto& part : swept.parts) places += part.upload.paints.places.size();
    if (places > kMostPlaces) s.error = "coverage2d: more than " + std::to_string(kMostPlaces) + " pictures in a sweep";
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    if (const uint64_t largest = std::ranges::max(s.slots); largest > limit)
      s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "coverage2d: the sweep could not be laid out";
  }
  return s;
}

void cpu(const CpuContext& c) {
  const bin::Swept& swept = swept_of(c.frame, c.nodes);
  Laid laid = lay(swept, rooms_of(c.sizes, swept.parts.size()));
  const bool few = few_of(c.sizes);
  for (size_t i = 0; i < swept.parts.size(); ++i) {
    const bin::Upload& u = swept.parts[i].upload;
    auto& constants = laid.constants[i];
    if (few) constants[C_MOST_LOOKS] = std::min(constants[C_MOST_LOOKS], bin::few_looks(constants[C_TX] * constants[C_TY], U(swept.parts.size())));
    for (const size_t e : {0, 1})
      constants[C_POSES + e] = U(laid.ends[i][e] ? (int64_t(laid.ends[i][e]) - int64_t(laid.at[i][Draws])) / 4 : 0);
    std::memcpy(c.stream[Constants].data() + laid.at[i][Constants], constants.data(), sizeof constants);
    std::byte* draws = c.stream[Draws].data() + laid.at[i][Draws];
    if (!u.draws.empty()) std::memcpy(draws, u.draws.data(), u.draws.size() * sizeof(bin::Draw));
    if (!u.tables.empty()) std::memcpy(draws + u.draws.size() * sizeof(bin::Draw), u.tables.data(), 4 * u.tables.size());
    u.paints.put_pictures(draws + u.places_at());
  }
  for (const auto& [at, draws] : laid.poses) std::memcpy(c.stream[Draws].data() + at, draws->data(), draws->size() * sizeof(bin::Draw));
  for (const bin::Path& p : swept.paths) std::memcpy(c.stream[Paths].data() + 4 * size_t(p.offset), p.words->words.data(), 4 * p.words->words.size());
  count_stream(laid.at.back()[Constants] + laid.at.back()[Draws] + laid.at.back()[Paths]);
}

void record(RecordContext& c) {
  const bin::Swept& swept = swept_of(c.frame, c.nodes);
  const bin::Rooms rooms = rooms_of(c.sizes, swept.parts.size());
  const Laid laid = lay(swept, rooms);
  const size_t n = swept.parts.size();
  if (c.tmpl.name == kReport) {
    c.list.copy(c.pass, 0, 0, laid.at.back()[Found]);
    return;
  }
  if (c.tmpl.name == kPlacesPass) {
    std::vector<PlacesOf> places;
    for (size_t i = 0; i < n; ++i) places.push_back({&swept.parts[i].upload.paints, laid.at[i][Draws] + swept.parts[i].upload.places_at(), laid.at[i][Places]});
    return record_places(c, places, c.pipelines[PicturePlaces], frame_data(regions::FrameContext::from(c.frame)).residents().get());
  }
  const U kernel = U(std::ranges::find(kNames, std::string_view(c.tmpl.name), [](const char* s) { return std::string_view(s); }) - std::begin(kNames));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  uint64_t base[kSlots] = {}, pixels = 0, records = 0;
  U use[kSlots] = {};
  for (U k = 0; k < c.uses.size(); ++k) {
    if (c.uses[k].empty()) continue;
    const SlotRef& of = c.tmpl.uses[k].slot;
    if (of == SlotRef::output(Port::Main, regions::OverlayPixels)) pixels = e->address(c.uses[k][0]);
    else if (of == SlotRef::output(Port::Main, regions::OverlayTiles)) records = e->address(c.uses[k][0]);
    else
      for (U s = 0; s < kSlots; ++s)
        if (of == SlotRef::own(s)) use[s] = c.uses[k][0], base[s] = e->address(c.uses[k][0]);
  }
  const bin::Upload& first = swept.parts[0].upload;
  const U nt = first.constants[C_TX] * first.constants[C_TY];
  const auto looks_push = [&](size_t i) {
    const auto& own = laid.at[i];
    const auto& k = laid.constants[i];
    LooksPush p;
    p.constants = base[Constants] + own[Constants], p.work = base[Work] + own[Work], p.paints = base[Draws] + own[Draws], p.places = base[Places] + own[Places];
    p.cover = base[Cover] + own[Cover], p.looks = base[Looks] + own[Looks], p.sums = base[Sums], p.report = base[Report] + own[Report];
    p.pixels = pixels, p.records = records;
    p.width = c.width, p.height = c.height, p.points = point_samples(), p.parts = U(n);
    p.base = (k[C_BASE + 3] ? k[C_ROWS] + swept.parts[i].upload.rows + 1 : 0) | (k[C_ABOVE] ? COMPOSE_ABOVE : 0);
    p.ends = k[C_ENDS];
    return p;
  };
  if (kernel == ClearPixels) {
    const LooksPush p = looks_push(0);
    e->dispatch(c.pipelines[ClearPixels], &p, sizeof p, nt);
    return e->end();
  }
  if (kernel == Mean) {
    LooksPush p = looks_push(0);
    p.list = U((n > 1 ? laid.at[1][Report] : 0) / 4);
    e->dispatch(c.pipelines[Mean], &p, sizeof p, nt);
    return e->end();
  }
  if (kernel == NearDraws) {
    const LooksPush p = looks_push(0);
    e->dispatch(c.pipelines[Clear], &p, sizeof p, (nt + 63) / 64);
  }
  for (size_t i = 0; i < n; ++i) {
    const bin::Upload& u = swept.parts[i].upload;
    const auto& own = laid.at[i];
    const auto& constants = laid.constants[i];
    const uint64_t args = own[Work] + 4ull * constants[C_REG + 2 * R_ARGS];
    if (kernel <= BinPlace) {
      bin::Push p{base[Constants] + own[Constants], base[Draws] + own[Draws], base[Paths], base[Work] + own[Work], base[Report] + own[Report]};
      const auto& g = u.bounds.groups;
      const U chords = rooms[size_t(bin::Room::Chords)], place = (u.bounds.path_tiles + G2_PLACE_TILES - 1) / G2_PLACE_TILES + rooms[size_t(bin::Room::Pieces)];
      const U lanes[] = {64 * g[0], 64, 64 * g[2], chords, 64 * g[4], 64, place};
      const U all = std::max(1u, (lanes[kernel] + 63) / 64);
      for (U at = 0; at < all; at += 65535) {
        const U groups = std::min(all - at, 65535u);
        p.first = 64 * at, p.count = 64 * groups;
        if (kernel == BinPrep || kernel == BinScan) p.first = 0;
        e->dispatch(c.pipelines[kernel], &p, sizeof p, groups);
      }
    } else if (kernel <= LookTimes) {
      bin::FinePush p{};
      p.constants = base[Constants] + own[Constants], p.draws = base[Draws] + own[Draws], p.work = base[Work] + own[Work], p.report = base[Report] + own[Report];
      p.pixels = base[Looks] + own[Looks], p.tiles = base[Sums], p.pattern = p.constants, p.cover = base[Cover] + own[Cover];
      p.width = c.width, p.height = c.height;
      if (kernel == FoldTiles) e->dispatch(c.pipelines[kernel], &p, sizeof p, nt);
      else if (kernel == FoldDeep) e->dispatch(c.pipelines[kernel], &p, sizeof p, (nt + 7) / 8);
      else e->dispatchIndirect(c.pipelines[kernel], &p, sizeof p, use[Work], args + (kernel == NearDraws ? 0 : 12));
    } else {
      const LooksPush p = looks_push(i);
      const auto list = [&](Kernel k, U kind) { e->dispatchIndirect(c.pipelines[k], &p, sizeof p, use[Cover], own[Cover] + 12ull * kind); };
      const auto many = [&](Kernel k, U kind) { e->dispatchIndirect(c.pipelines[k], &p, sizeof p, use[Report], own[Report] + 4ull * (SW_MANY_ARGS + 4 * kind)); };
      if (kernel == Plain) {
        list(Plain, 0), list(Drawn, SW_DRAWN);
        e->dispatch(c.pipelines[Values], &p, sizeof p, (nt + 63) / 64);
      } else {
        many(PlainMany, 0), many(DrawnMany, SW_DRAWN);
      }
    }
  }
  e->end();
}

// A part's report each. What a part had too little room for is one capacity for all of them, by the part that needs the most.
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, K_WORDS> r{};
  if (words.empty() || words[0].size() < sizeof r) {
    j.exceeded("coverage2d: words of the report missing", 0, K_WORDS);
    return j;
  }
  std::array<U, bin::kRooms.size()> took{};
  std::array<bool, bin::kRooms.size()> past{};
  bool any = false;
  U errors = 0;
  uint64_t parts = 0;
  for (size_t at = 0; at + sizeof r <= words[0].size(); at += kReportStride, ++parts) {
    std::memcpy(r.data(), words[0].data() + at, sizeof r);
    for (size_t k = 0; k < bin::kRooms.size(); ++k) {
      const U room = r[K_PAIRS + 2 * bin::kRooms[k]], n = r[K_PAIRS + 2 * bin::kRooms[k] + 1];
      took[k] = std::max(took[k], n), past[k] = past[k] || n > room, any = any || n > room;
    }
    for (U k = 0; k < K_PAIRS - K_ERROR; ++k) errors |= r[K_ERROR + k] ? 1u << k : 0;
  }
  for (size_t k = 0; k < took.size(); ++k)
    if (past[k]) j.overflowed(U(k), took[k] * (by_frame(k) ? parts : 1));
    else if (!any) j.needed(U(k), took[k] * (by_frame(k) ? parts : 1));
  if (!any && errors) j.exceeded("coverage2d: errors of a front pass", 0, errors);
  return j;
}
}  // namespace

Implementation moving_member() {
  Implementation i;
  i.kind = kMovingKind;
  i.id = kMoving;
  i.group = kGroup;
  i.forms = {regions::kOverlayTiled, "", {{kLayerForm}}};
  i.exec.outputs = [](const SizeContext& c) {
    return std::vector<std::vector<uint64_t>>{{regions::overlay_pixel_bytes(c.width, c.height), regions::overlay_tile_bytes(c.width, c.height)}};
  };
  i.classes = {gpu::DeviceClass::VulkanCore};
  using namespace bin::shaders;
  const auto bins = coverage2d_bin_sweep(), looks = shaders::coverage2d_looks();
  const std::pair<std::shared_ptr<const gpu::ShaderModule>, const char*> kernels[] = {
      {bins, "binDraws"}, {bins, "binPrep"}, {bins, "binCurves"}, {bins, "binCount"}, {bins, "binRows"}, {bins, "binScan"}, {bins, "binPlace"},
      {coverage2d_fold_sweep(), "foldTiles"}, {coverage2d_fold_sweep_deep(), "foldDeep"}, {coverage2d_near(), "nearDraws"}, {coverage2d_times(), "lookTimes"},
      {looks, "looks_clear"}, {looks, "looks_clear_pixels"}, {looks, "looks_plain"}, {looks, "looks_drawn"}, {looks, "looks_values"}, {looks, "looks_plain_many"}, {looks, "looks_drawn_many"},
      {looks, "looks_mean"}};
  static_assert(std::size(kernels) == PicturePlaces);
  for (const auto& [module, entry] : kernels) {
    if (std::ranges::find(i.exec.modules, module) == i.exec.modules.end()) i.exec.modules.push_back(module);
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, "coverage2d.moving." + std::string(entry)});
  }
  i.exec.pipelines.push_back(places_kernel(i.exec.modules));
  i.exec.plan = plan;
  i.exec.sizes = sizes;
  i.exec.cpu = cpu;
  i.exec.record = record;
  i.exec.judge = judge;
  return i;
}

}  // namespace palladion::render::coverage2d::parts

namespace palladion::render::coverage2d {

bool overlay_moves(const scene::FrameDescription& frame) {
  return std::ranges::any_of(frame.overlay, [&](const auto& s) { return s->hash != frame.overlay[0]->hash; });
}

std::shared_ptr<Moving> Moving::of(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources, bin::PathStore* paths, SoftStore* soft) {
  if (frame.overlay.size() < 2 || !overlay_moves(frame)) return nullptr;
  auto out = std::make_shared<Moving>();
  std::vector<uint8_t> named;
  const auto put = [&](const void* at, size_t n) { named.insert(named.end(), static_cast<const uint8_t*>(at), static_cast<const uint8_t*>(at) + n); };
  put("sweep", 5), put(&frame.view->background, sizeof frame.view->background);
  for (const auto& s : frame.overlay) put(s->hash.bytes.data(), s->hash.bytes.size());
  out->hash = ir::blake3({named.data(), named.size()});
  std::map<ir::Hash, std::optional<std::array<float, 4>>> extents;
  out->parts = scene::overlay_parts(frame.overlay, double(height) / frame.view->frame_size[1], frame.view->frame_size, [&](const ir::Hash& path) {
    const auto [at, fresh] = extents.try_emplace(path);
    if (fresh) at->second = scene::path_extent(resources(path));
    return at->second;
  });
  if (out->parts.empty()) return nullptr;
  out->swept = bin::sweep(frame, out->parts, width, height, resources, kCurveTolerance, paths, soft);
  return out->swept || !out->swept.refusal.empty() ? out : nullptr;
}

void register_moving2d(graph::Registry& r) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("coverage2d: " + error);
  };
  const NodeKind* steps = r.kind(kKind);
  if (!steps || !r.form(regions::kOverlayTiled)) throw std::logic_error("coverage2d: register the composite and the overlay's kinds first");
  NodeKind k;
  k.id = kMovingKind;
  k.stage = steps->stage, k.params = steps->params, k.output = steps->output;
  k.inputs = {steps->inputs.back()};  // the pictures that are blurred for the frame
  k.reuse = Reuse::Shared;
  require(r.add_kind(std::move(k), &error));
  ensure_layer_form(r);
  require(r.add_implementation(parts::moving_member(), &error));
}

}  // namespace palladion::render::coverage2d
