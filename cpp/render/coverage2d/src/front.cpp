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
#include <algorithm>
#include <cstring>
#include <iterator>
#include <tuple>

#include "node_parts.h"
#include "palladion/graph/forms.h"
#include "palladion/render/coverage2d/fine.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_coverage2d_bin_shaders.h"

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
constexpr U kPatternWords = 65, kConstantWords = C_WORDS + kPatternWords;  // P6's sample pattern behind the constants

struct Operand {
  Role role;
  gpu::Access access;
  U stages = gpu::kStageCompute;
};
enum Kernel : U { BinDraws, BinPrep, BinCurves, BinCount, BinRows, BinScan, BinPlace, Records, FineOne, FineBatch, FineAny, FlatIds, kKernels,
                  // The further ones of steps that fold.
                  FoldTiles = kKernels, FoldDeep, CoverDraws, CoverPixels, CoverDeep, LayTiles, Edged, EdgedComplex, Few, FewComplex, Many, ManyComplex, PicturePlaces, kAllKernels };
struct Stage {
  const char* name;
  Kernel kernel;
  std::vector<Operand> operands;
  const char* groups = nullptr;  // the axis it is cut on: 64 lanes a unit
};

constexpr char kDrawGroups[] = "draw_groups", kVerbGroups[] = "verb_groups", kChordGroups[] = "chord_groups",
               kRowGroups[] = "row_groups", kPlaceGroups[] = "place_groups";
constexpr char kFrontDraws[] = "draws", kPathTiles[] = "path_tiles", kSegments[] = "segments", kFrontTiles[] = "frame_tiles";

constexpr bool of_folds(Kernel k) { return k >= FoldTiles; }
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
constexpr char kReportPass[] = "coverage2d.report";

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
    case CoverDraws:
    case CoverPixels:
    case CoverDeep: return cost(8'000, 0, {{kFrontTiles, 5'000}, {kSegments, 3'000}});
    case LayTiles: return cost(8'000, 0, {{kFrontTiles, 10'000}});
    case Edged: {
      Cost c = cost(16'000, 0, {{kFrontTiles, 60'000}});
      c.dispatches = 2 * V_KINDS + 2;
      return c;
    }
    default: break;
  }
  throw std::logic_error("coverage2d: no such kernel");
}

Fragment plan(std::span<const NodeShape> shapes, const PlanContext& pc, const Options& o, bool folds) {
  using enum gpu::Memory;
  constexpr auto Bytes = gpu::SlotKind::Bytes;
  const bool ids = shapes.front().ids;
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
      f.passes.push_back(places_pass(pc.device_class, Draws, Places));
      continue;
    }
    PassTemplate p;
    p.name = s.name;
    p.cost = price(s.kernel, pc.device_class);
    for (const CostRow& row : o.costs)
      if (row.device_class == pc.device_class) p.cost = row.compose;
    if (s.groups) p.cut = CutAxis{s.groups, 1, std::nullopt};
    for (const Operand& x : s.operands) {
      if (x.role == Ids && !ids) continue;
      p.uses.push_back({x.role < kOwn       ? SlotRef::own(x.role)
                        : x.role == Pixels ? SlotRef::output(Port::Main, regions::OverlayPixels)
                        : x.role == Tiles  ? SlotRef::output(Port::Main, regions::OverlayTiles)
                                           : SlotRef::output(Port::Ids),
                        x.access, x.stages});
    }
    f.passes.push_back(std::move(p));
  }
  PassTemplate p;
  p.name = kReportPass;
  p.kind = gpu::PassKind::Copy;
  p.uses = {{SlotRef::own(Report), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::own(Found), gpu::Access::Write, gpu::kStageCopy}};
  f.passes.push_back(std::move(p));
  f.judged = {{"front passes", {Found}}};
  return f;
}

std::vector<Count> counts(const Upload& u) {
  const auto& b = u.bounds;
  const auto axis = [](const char* name, U n) { return Count{name, n, 1}; };
  return {axis(kDrawGroups, b.groups[0]), axis(kVerbGroups, b.groups[2]), axis(kChordGroups, b.groups[3]),
          axis(kRowGroups, b.groups[4]), axis(kPlaceGroups, b.groups[6]),
          {kFrontDraws, u.draws.size(), std::nullopt},
          {kPathTiles, b.path_tiles, std::min<uint64_t>(b.path_tiles, 64ull * b.max_width)},
          {kSegments, b.incidences, std::nullopt},
          {kFrontTiles, uint64_t(u.constants[C_TX]) * u.constants[C_TY], std::nullopt}};
}

bool fits(const FitContext& c, uint64_t from, bool folds) {
  try {
    const regions::FrameContext& ctx = regions::FrameContext::from(c.frame);
    const ir::Hash step = step_of(c.nodes);
    if (from && frame_data(ctx).light_steps() == LightSteps::Gpu) from = 1;
    // Before the input is laid out, which a step left to the CPU does without.
    if (const uint64_t points = from ? frame_data(ctx).points(step, ctx) : 0; points < from)
      return c.within("path points short of what the front passes are for", from - points, 0);
    const FrontData* front = frame_data(ctx).front(step, ctx);
    if (!front) return c.within("a step the frame does not have", 1, 0);
    const Upload& u = front->upload;
    if (!u) return c.within(u.refusal, 1, 0);
    if (u.paints.places.size() > kMostPlaces) return c.within("pictures", u.paints.places.size(), kMostPlaces);
    if (u.folds != folds) return c.within(folds ? "a step of solid draws without groups" : "a step with groups or paints", 1, 0);
    return c.within(counts(u));
  } catch (const std::exception&) {
    return c.within("invalid frame data", 1, 0);  // the other member says of what kind
  }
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
    if (!s.error.empty()) return s;
    const Upload& u = front->upload;
    s.slots = {4 * kConstantWords, std::max<uint64_t>(u.draws.size() * sizeof(bin::Draw) + 4 * u.table_words(), 4), std::max<uint64_t>(4ull * u.path_words, 4),
               4ull * u.bounds.work_words, 4ull * u.bounds.report_words, 4 * K_WORDS};
    if (u.folds) s.slots.insert(s.slots.end(), {4ull * u.bounds.cover_words, places_bytes(u.paints)});
    s.counts = counts(u);
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    const uint64_t largest = std::max(std::ranges::max(s.slots), regions::overlay_pixel_bytes(c.width, c.height));
    if (largest > limit)
      s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "coverage2d: the step could not be laid out";
  }
  return s;
}

void cpu(const CpuContext& c) {
  static const auto pattern = bin::fine_pattern();
  static_assert(sizeof pattern == 4 * kPatternWords);
  const Upload& u = upload(c.frame, c.nodes);
  std::memcpy(c.stream[Constants].data(), u.constants.data(), sizeof u.constants);
  std::memcpy(c.stream[Constants].data() + sizeof u.constants, pattern.data(), sizeof pattern);
  if (!u.draws.empty()) std::memcpy(c.stream[Draws].data(), u.draws.data(), u.draws.size() * sizeof(bin::Draw));
  if (!u.tables.empty())
    std::memcpy(c.stream[Draws].data() + u.draws.size() * sizeof(bin::Draw), u.tables.data(), 4 * u.tables.size());
  if (u.folds) u.paints.put_pictures(c.stream[Draws].data() + u.places_at());
  bin::write_paths(u, c.stream[Paths]);
  count_stream(4 * kConstantWords + u.draws.size() * sizeof(bin::Draw) + 4 * u.table_words() + 4ull * u.path_words);
}

// The lists of layTiles, by the records member's kernels. Each writes tiles or pixels that no other does.
void composite(gpu::PassEncoder& e, const RecordContext& c, const Upload& u, const std::array<U, Ids + 1>& use) {
  ComposePush p;
  p.tiles = p.words = e.address(use[Cover]);
  p.paints = e.address(use[Draws]), p.pixels = e.address(use[Pixels]), p.records = e.address(use[Tiles]);
  p.places = e.address(use[Places]);
  const bool ids = c.uses.size() > 5;
  if (ids) p.ids = e.handle(use[Ids]);
  p.width = c.width, p.height = c.height;
  p.count = UINT32_MAX, p.columns = 1;
  p.points = point_samples();
  p.base = (u.constants[C_BASE + 3] ? u.constants[C_ROWS] + u.rows + 1 : 0) | U(ids) << 31;
  p.ends = u.constants[C_ENDS];
  const U tiles = u.constants[C_TX] * u.constants[C_TY];
  const auto draw = [&](Kernel k, U args, U list) {
    p.list = u.constants[C_COVER + V_LISTS] + 2 * list * tiles;
    e.dispatchIndirect(c.pipelines[k], &p, sizeof p, use[Cover], 12ull * args);
  };
  constexpr Kernel kinds[2 * V_KINDS] = {Edged, Few, Many, EdgedComplex, FewComplex, ManyComplex};
  for (U k = 0; k < 2 * V_KINDS; ++k) draw(kinds[k], k, k);
  if (ids) draw(Many, V_VALUES + 1, V_VALUES);  // their ids; no reader takes the pixels
  p.one = V_FIRST - 1;
  draw(Many, V_VALUES, V_VALUES);
}

void record(RecordContext& c, const Options& o) {
  if (c.tmpl.name == kReportPass) {
    c.list.copy(c.pass, 0, 0, 4 * K_WORDS);
    return;
  }
  const Upload& u = upload(c.frame, c.nodes);
  const Stage& s = stages(u.folds)[c.template_index];
  if (s.kernel == PicturePlaces) return record_places(c, u.paints, u.places_at(), c.pipelines[PicturePlaces]);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  std::array<U, Ids + 1> use{};
  uint64_t at[Ids + 1] = {};
  for (U k = 0; k < c.uses.size(); ++k) {
    const Role role = s.operands[k].role;
    use[role] = c.uses[k][0];
    at[role] = role == Ids ? e->handle(use[role]) : e->address(use[role]);
  }
  if (s.kernel == Edged) {
    composite(*e, c, u, use);
    e->end();
    return;
  }
  gpu::Pipeline* pipeline = c.pipelines[s.kernel];
  if (s.kernel < Records) {
    bin::Push p{at[Constants], at[Draws], at[Paths], at[Work], at[Report]};
    U groups = 1;
    if (s.groups) {
      groups = U(c.chunk.end - c.chunk.begin);
      p.first = 64 * U(c.chunk.begin), p.count = 64 * groups;
    }
    e->dispatch(pipeline, &p, sizeof p, groups);
  } else {
    const bin::FinePush p{at[Constants], at[Draws], at[Work], at[Report], at[Pixels], at[Tiles], at[Constants] + sizeof u.constants, at[Cover],
                          c.width, c.height, U(s.kernel == FineAny), o.front_fault, U(at[Ids] != 0), 0, at[Ids]};
    const U tiles = u.constants[C_TX] * u.constants[C_TY];
    switch (s.kernel) {
      case FineOne: e->dispatchIndirect(pipeline, &p, sizeof p, use[Report], 4 * K_ARGS); break;
      case FineBatch: e->dispatchIndirect(pipeline, &p, sizeof p, use[Work], 4ull * u.constants[C_REG + 2 * R_DENSE]); break;
      case FineAny: e->dispatchIndirect(pipeline, &p, sizeof p, use[Report], 4 * K_HARD); break;
      case FoldTiles:
      case FlatIds: e->dispatch(pipeline, &p, sizeof p, tiles); break;
      case FoldDeep: e->dispatch(pipeline, &p, sizeof p, (tiles + 7) / 8); break;
      case CoverDraws: e->dispatchIndirect(pipeline, &p, sizeof p, use[Work], 4ull * u.constants[C_REG + 2 * R_ARGS]); break;
      case CoverPixels: e->dispatchIndirect(pipeline, &p, sizeof p, use[Report], 4 * K_PIXELS); break;
      case CoverDeep: e->dispatchIndirect(pipeline, &p, sizeof p, use[Work], 4ull * u.constants[C_REG + 2 * R_ARGS] + 24); break;
      case LayTiles: e->dispatchIndirect(pipeline, &p, sizeof p, use[Work], 4ull * u.constants[C_REG + 2 * R_ARGS] + 12); break;
      default: e->dispatch(pipeline, &p, sizeof p, (tiles + 63) / 64);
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
    "coverage2d: words of the records' chunks"};

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, K_WORDS> r{};
  if (words.empty() || words[0].size() < sizeof r) {
    j.exceeded("coverage2d: words of the report missing", 0, K_WORDS);
    return j;
  }
  std::memcpy(r.data(), words[0].data(), sizeof r);
  for (U k = 0; k < B_COUNT; ++k)
    if (r[K_PAIRS + 2 * k + 1] > r[K_PAIRS + 2 * k]) j.exceeded(kFigures[k], r[K_PAIRS + 2 * k], r[K_PAIRS + 2 * k + 1]);
  for (U k = 0; k < K_PAIRS - K_ERROR; ++k)
    if (r[K_ERROR + k]) j.exceeded("coverage2d: errors of a front pass", 0, r[K_ERROR + k]);
  return j;
}

}  // namespace

uint64_t front_from(const Options& o) {
  if (o.members == Options::Members::Front) return 0;
  if (o.front_from) return *o.front_from;
  for (const CostRow& row : o.costs.empty() ? cost_rows() : std::span<const CostRow>(o.costs))
    if (row.device_class == gpu::DeviceClass::VulkanCore) return row.front_from;  // its one class
  return 0;
}

namespace {
// The kernels that steps that fold have more.
void add_folds(Implementation& i, const Options& o) {
  using namespace bin::shaders;
  const auto levels = paint_kernels(o);
  const std::tuple<std::shared_ptr<const gpu::ShaderModule>, const char*, const char*> kernels[] = {
      {coverage2d_fold(), "foldTiles", "fold"}, {coverage2d_fold_deep(), "foldDeep", "fold_deep"}, {coverage2d_cover(), "coverDraws", "cover"},
      {coverage2d_pixels(), "coverPixels", "pixels"}, {coverage2d_cover_deep(), "coverDraws", "cover_deep"}, {coverage2d_lay(), "layTiles", "lay"}};
  for (const auto& [module, entry, name] : kernels) {
    i.exec.modules.push_back(module);
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, "coverage2d." + std::string(name)});
  }
  i.exec.modules.push_back(levels);
  // As the records member names them, which has them made already.
  for (const std::string e : {"coverage_edged_ids.paint", "coverage_complex_ids.paint", "coverage_few", "coverage_few_complex", "coverage_many", "coverage_many_complex"})
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{levels, e.substr(0, e.find('.')), "coverage2d." + e});
  i.exec.pipelines.push_back(places_kernel(i.exec.modules));
  if (i.exec.pipelines.size() != kAllKernels) throw std::logic_error("coverage2d: the front member's kernels");
}
}  // namespace

Implementation front_member(const Options& o, bool folds) {
  Implementation i = member(folds ? kFrontGroups : kFront);
  // Not on apple_tile yet: P6 cannot be cut, and its time there is unknown.
  i.classes = {gpu::DeviceClass::VulkanCore};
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
  i.exec.plan = [o, folds](auto shapes, const PlanContext& pc) { return plan(shapes, pc, o, folds); };
  i.exec.fits = [from = front_from(o), folds](const FitContext& c) { return fits(c, from, folds); };
  i.exec.sizes = sizes;
  i.exec.cpu = cpu;
  i.exec.record = [o](RecordContext& c) { record(c, o); };
  i.exec.judge = judge;
  return i;
}

}  // namespace palladion::render::coverage2d::parts
