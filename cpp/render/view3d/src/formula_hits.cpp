#include "formula_hits.h"

#include <algorithm>
#include <cstring>
#include <set>

#include "id_step.h"
#include "palladion/graph/graph.h"
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/exprnodes/place.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_view3d_formula_shaders.h"

namespace palladion::render::view3d {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;

namespace {
// formula_table.slang's.
struct Range {
  float range[4];
  U across, down, asks, list, leaves, stride, moments, moment, aux, follows, shares, pad;
};
static_assert(sizeof(Range) == 64);
constexpr U kKeepsCorners = UINT32_MAX, kLists = 32, kHead = 4;
// The most that one formula may do at a place; one that does more keeps its corners' normals, and its film costs nothing for it.
// By the interpreter, and by a kernel of its own, for which a card has 255 registers a thread: what doesn't fit goes to memory
// and back, and past what the compiler can still arrange, nearly every value does. On an L4 at 1200 MHz, before a formula's
// operations were put in the order that holds the fewest numbers (expr's lightest_order), the hits of a sea at 1080p took
// 4.2 ms with 48 waves, whose place held 298 numbers at once; 6.1 with 64, which held 394; 12 with 80, which held 490; and 368
// with 96, which held 586. A sum holds some 25 now whatever its length, and costs by its instructions alone: 10 ms with 96
// waves, of 7,904.
constexpr Bytes kMostOperations = 16'384, kMostInstructions = 96;
constexpr U kMostHeld = 400, kMostCode = 16'384;
struct Table {
  Bytes all;
  U first, count;
};
struct TilesPush {
  Bytes shaded;
  view3d::Table table;
  Bytes lists, rest, moved;
  U lists_count, room, width, height;
  Bytes k, s, more;
};
static_assert(sizeof(TilesPush) == shaders::push::formula_tiles::g::size);
struct HitsPush {
  Bytes shaded;
  view3d::Table table;
  Bytes lists, rest, moved;
  U lists_count, room, asks, list;
  Bytes k, s, more;
};
static_assert(sizeof(HitsPush) == shaders::push::formula_hits::g::size && sizeof(HitsPush) <= gpu::kPushBytes);

const FrameData& data_of(const void* frame) { return *regions::FrameContext::from(frame).producers.view; }
bool follows(const scene::Draw3& d) { return d.lines || d.color_by || !d.maps.empty() || d.shader; }
U tiles_of(U width, U height) { return (width + 7) / 8 * ((height + 7) / 8); }
}  // namespace

FormulaHits FormulaHits::tape(bool whole) {
  FormulaHits h;
  h.tape_ = true;
  h.modules_ = {shaders::formula_tiles(), whole ? shaders::formula_hits_whole() : shaders::formula_hits_tape()};
  return h;
}
FormulaHits FormulaHits::kernels(const exprnodes::Package& package) {
  FormulaHits h;
  h.modules_ = {shaders::formula_tiles()};
  std::set<ir::Hash> seen;
  for (const exprnodes::Surface& s : package.surfaces()) {
    if (!s.lowered || s.lowered->params != 2 || !s.slopes || s.operations > kMostOperations || !seen.insert(s.structure).second) continue;
    auto module = exprnodes::place_module(*shaders::formula_hits(), *s.lowered);
    if (const exprnodes::PlaceCost cost = exprnodes::place_cost(*module, kMostCode); cost.held > kMostHeld || cost.instructions > kMostCode) continue;
    h.kernel_of_.emplace(s.structure, U(h.kernel_of_.size()));
    h.modules_.push_back(std::move(module));
  }
  return h;
}
std::vector<PipelineDesc> FormulaHits::pipelines() const {
  std::vector<PipelineDesc> out{gpu::ComputePipelineDesc{modules_[0], "csFormulaTiles", "surfaces.formula_tiles"}};
  for (std::size_t k = 1; k < modules_.size(); ++k) out.push_back(gpu::ComputePipelineDesc{modules_[k], "csFormulaHits", modules_[k]->id});
  return out;
}
std::optional<U> FormulaHits::answers(const exprnodes::Surface& s) const {
  if (!s.lowered || !s.slopes) return {};
  // By this surface alone: another of the same structure may have fewer, since a structure doesn't say which constants are one.
  if (!tape_ && s.operations > kMostOperations) return {};
  if (tape_) return s.tape.empty() || s.tape_operations > kMostInstructions ? std::nullopt : std::optional(0u);
  const auto it = kernel_of_.find(s.structure);
  return it == kernel_of_.end() ? std::nullopt : std::optional(it->second);
}

struct FormulaHits::Work {
  std::vector<Range> ranges;                 // of DrawList::surfaces, without the places of their inputs
  std::vector<const scene::Kernel*> kernels; // of those that are moved
  std::vector<const exprnodes::Surface*> surfaces;
  std::vector<U> asked;                      // the kernels that answer for some of them
  Bytes leaves = 0;                          // words of all of theirs
  bool follows = false;
  Bytes leaves_at() const { return ranges.size() * (sizeof(Range) / 4); }
  exprnodes::Auxiliary aux(bool tape) const { return {surfaces, tape, leaves_at() + leaves}; }
};
FormulaHits::Work FormulaHits::work(const void* frame, U step) const {
  Work w;
  const auto& all = regions::FrameContext::from(frame).producers;
  const FrameData& f = *all.view;
  const exprnodes::Package* package = all.expressions ? all.expressions->package() : nullptr;
  for (const DrawList::Surface& at : f.view3d.list->surfaces) {
    Range r{};
    r.asks = kKeepsCorners;
    const scene::Draw3& draw = f.source->scene3->draw(at.draw);
    const scene::Kernel& k = draw.kernel;
    const exprnodes::Surface* const s = package && draw.kind == scene::Draw3::Kind::Kernel ? package->find(k.kernel, k.outputs) : nullptr;
    const auto by = s ? answers(*s) : std::nullopt;
    const U moments = exprnodes::leaf_steps(k);
    if (by && s->leaf_count == k.leaf_count && k.params.size() == std::size_t(moments) * k.leaf_count) {
      for (int a = 0; a < 2; ++a) r.range[a] = k.domain[2 * a], r.range[2 + a] = k.domain[2 * a + 1];
      r.across = k.u_samples, r.down = k.v_samples, r.asks = *by;
      if (k.patches) r.across = r.down = 2, r.shares = at.layout.shares_words();
      U list = U(std::ranges::find(w.asked, *by) - w.asked.begin());
      if (list == w.asked.size()) w.asked.push_back(*by);
      r.list = list % kLists;
      r.stride = k.leaf_count, r.moments = moments, r.moment = std::min(step, moments - 1);
      r.follows = follows(draw), w.follows |= r.follows != 0;
      w.kernels.push_back(&k), w.surfaces.push_back(s), w.leaves += k.params.size();
    }
    w.ranges.push_back(r);
  }
  return w;
}

void FormulaHits::plan(Fragment& f, const NodeShape& n, U slot, bool apple) const {
  constexpr U cs = gpu::kStageCompute;
  f.slots.push_back({"formulas", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  f.slots.push_back({"formula tiles"});
  const auto own = [&](U s) { return SlotRef::own(slot + s); };
  const auto out = [](U component) { return SlotRef::output(Port::Main, component); };
  PassTemplate tiles{"formula tiles", gpu::PassKind::Compute, 0, Axis::None,
                     {{own(Lists), ReadWrite, cs}, {own(Table), Read, cs}, {out(SurfacesMoved), Write, cs}, {out(SurfacesRest), Read, cs},
                      {out(SurfacesK), Read, cs}, {out(SurfacesS), Read, cs}, {out(SurfacesMore), Read, cs}}, {}, {}};
  PassTemplate move = tiles;
  move.name = "formula hits";
  move.uses[0] = {own(Lists), Read, cs | gpu::kStageIndirect};
  for (const U k : {2u, 3u, 5u}) move.uses[k].access = ReadWrite;
  for (const auto& use : id_step::uses(n)) tiles.uses.push_back(use), move.uses.push_back(use);
  // Provisional: the tiles as engine.surfaces' own finding; the hits by what a formula of 300 operations took an L4 for each.
  // A Mac's are guesses by how much slower it finds surfaces.
  const std::uint64_t slower = apple ? 6 : 1;
  tiles.cost = Cost{Cost::Fs::fs(20'000'000), {}, {{"pixels", Cost::Fs::fs(200'000 * slower)}}};
  move.cost = Cost{Cost::Fs::fs(20'000'000), {}, {{"formula operations", Cost::Fs::fs(10'000 * slower)}}, std::max<U>(1, U(kernel_of_.size()))};
  f.passes.push_back({"clear formula tiles", gpu::PassKind::Fill, 0, Axis::None, {{own(Lists), Write, gpu::kStageCopy}}, {}, {}});
  f.passes.push_back(std::move(tiles)), f.passes.push_back(std::move(move));
}

void FormulaHits::sizes(const SizeContext& c, Sizes& s, U slot) const {
  const Work w = work(c.frame, c.nodes.front()->params[2].u);
  const U lists = std::max<U>(1, U(std::min<std::size_t>(w.asked.size(), kLists)));
  Bytes most = 0;
  for (const auto* of : w.surfaces) most = std::max(most, tape_ ? of->tape_operations : of->operations);
  s.slots.resize(slot + kSlots);
  s.slots[slot + Table] = 4 * w.aux(tape_).words;
  s.slots[slot + Lists] = 4 * (Bytes(lists) * kHead + Bytes(lists) * tiles_of(c.width, c.height));
  // Twice the pixels, each asked three times.
  s.counts.push_back({"formula operations", exprnodes::sat_mul(6 * Bytes(c.width) * c.height, std::min<Bytes>(most, 1u << 20)), std::nullopt});
}
Bytes FormulaHits::moved_bytes(const SizeContext& c, Bytes rest) const {
  return work(c.frame, 0).follows ? (Bytes(c.width) * c.height + rest) * sizeof(U) : sizeof(U);
}

void FormulaHits::upload(const CpuContext& c, U slot) const {
  Work w = work(c.frame, c.nodes.front()->params[2].u);
  std::byte* const to = c.stream[slot + Table].data();
  const exprnodes::Auxiliary aux = w.aux(tape_);
  Bytes leaves = w.leaves_at();
  std::size_t k = 0;
  for (Range& r : w.ranges) {
    if (r.asks == kKeepsCorners) continue;
    const std::vector<float>& own = w.kernels[k]->params;
    r.leaves = U(leaves), r.aux = aux.at[k++];
    if (!own.empty()) std::memcpy(to + 4 * leaves, own.data(), 4 * own.size());
    leaves += own.size();
  }
  std::memcpy(to, w.ranges.data(), w.ranges.size() * sizeof(Range));
  aux.write(to);
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += 4 * aux.words;
}

void FormulaHits::record(RecordContext& c, Pass pass, std::span<gpu::Pipeline* const> pipelines) const {
  const Work w = work(c.frame, c.nodes.front()->params[2].u);
  const U lists = std::max<U>(1, U(std::min<std::size_t>(w.asked.size(), kLists))), room = tiles_of(c.width, c.height);
  if (pass == Clear) {
    c.list.fill(c.pass, 0, Bytes(lists) * kHead * sizeof(U), 0);
    return;
  }
  auto* e = c.open();
  if (!e) return;
  if (w.asked.empty()) return e->end();  // every formula of the frame's keeps its corners' normals
  const auto address = [&](U use) { return e->address(c.uses[use][0]); };
  const auto handle = [&](U use) { return e->handle(c.uses[use][0]); };
  const FrameData& f = data_of(c.frame);
  const Bytes shaded = address(7), moved = w.follows ? address(2) : 0;
  const view3d::Table table{address(1), U(f.set->meshes.size()), U(w.ranges.size())};
  if (pass == Tiles) {
    const TilesPush push{shaded, table, address(0), address(3), moved, lists, room, c.width, c.height, handle(4), handle(5), handle(6)};
    e->dispatch(pipelines[0], &push, sizeof push, (c.width + 7) / 8, (c.height + 7) / 8);
  } else {
    for (std::size_t k = 0; k < w.asked.size(); ++k) {
      const U list = U(k % kLists);
      const HitsPush push{shaded, table, address(0), address(3), moved, lists, room, w.asked[k], list, handle(4), handle(5), handle(6)};
      e->dispatchIndirect(pipelines[1 + w.asked[k]], &push, sizeof push, c.uses[0][0], Bytes(list) * kHead * sizeof(U));
    }
  }
  e->end();
}

}  // namespace palladion::render::view3d
