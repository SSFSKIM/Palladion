#include "palladion/render/cells/cells.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "palladion/shaders/pld_cells_shaders.h"

namespace palladion::render::cells {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;

constexpr U kBlock = 1024, kRuns = kGrowths + 4;  // work.slang's
constexpr U kArgsLevels = 4;
enum Kernel : U { Given, Count, Before, Place, Runs, Room_, Leaves, Ends, Pairs, Levels, LeafSums, CellSums, PairSums };
static_assert(PairSums + 1 == kKernels);

struct Work {
  Bytes items, args, keys, keys_other, order, order_other, counts;
  Bytes head, leaves, cells, pairs, cell_keys, runs;
  Bytes levels, level_order, level_starts;
  Bytes things, sums, packed;
  U bits, room, leaf_room, blocks;
};
static_assert(sizeof(Work) == 168 && sizeof(Work) <= kRowBytes);
struct Push {
  Bytes work;
  U pass, swapped;
};
static_assert(sizeof(Push) == shaders::push::order::g::size && sizeof(Push) == shaders::push::tree::g::size);
static_assert(offsetof(Push, pass) == shaders::push::order::g::offset::pass_ && offsetof(Push, swapped) == shaders::push::tree::g::offset::swapped);

constexpr U up_to(Bytes many, U of) { return U((many + of - 1) / of); }
constexpr U passes_of(const Shape& s) { return std::max(1u, up_to(s.key_bits, 8)); }
// The most levels that pairs can lie in: the keys of cells are those of their items without the three lowest bits, so all share as many
// more above.
constexpr U levels_of(const Shape& s) { return kLevels - std::min(kLevels - 1, (67 - std::min(64u, s.key_bits)) / kSharedSteps); }
constexpr U blocks_of(const Room& r) { return std::max(1u, up_to(std::max(r.items, r.cells), kBlock)); }

}  // namespace

Scratch scratch_of(const Shape& shape, const Room& r) {
  Scratch s;
  const auto take = [&](Bytes bytes) {
    const Bytes at = s.bytes;
    s.bytes += (bytes + 255) / 256 * 256;
    return at;
  };
  const Bytes most = std::max(r.items, r.cells);
  s.keys = take(8 * most), s.keys_other = take(8 * most);
  s.order = take(4 * most), s.order_other = take(4 * most);
  s.counts = take(4 * (256ull * blocks_of(r) + 256)), s.runs = take(4ull * kRuns * blocks_of(r));
  s.cell_keys = take(8ull * r.cells), s.levels = take(8ull * r.cells), s.level_order = take(4ull * r.cells), s.level_starts = take(4 * kLevels);
  s.sums = take(shape.sum_bytes * numbers(r));
  return s;
}
Kept kept_of(const Room& r) {
  Kept k;
  k.leaves = 256;
  const auto after = [](Bytes at) { return (at + 255) / 256 * 256; };
  k.cells = after(k.leaves + sizeof(abi::Leaf) * r.leaves), k.pairs = after(k.cells + sizeof(abi::Cell) * r.cells);
  k.bytes = after(k.pairs + sizeof(abi::Pair) * r.cells);
  return k;
}
std::uint64_t order_at(const Shape& shape, const Scratch& s) { return passes_of(shape) % 2 ? s.order_other : s.order; }

Passes::Passes(const Shape& shape, const Slots& slots) : shape_(shape), slots_(slots) {
  Part* to = &order_;
  const auto add = [&](U pipeline, U groups, U by, U pass = 0, U swapped = 0, bool levels = false) { to->steps.push_back({pipeline, pass, swapped, groups, by, levels}); };
  const auto order = [&](U passes, bool levels) {
    add(Given, 1, 0, 0, 0, levels);
    for (U k = 0; k < passes; ++k) add(Count, 0, U(Args::Blocks), k, k % 2, levels), add(Before, 256, 0, k, k % 2, levels), add(Place, 0, U(Args::Blocks), k, k % 2, levels);
  };
  order(passes_of(shape), false);
  const U swapped = passes_of(shape) % 2;
  add(Runs, 0, U(Args::Blocks), 0, swapped), add(Room_, 1, 0, 0, swapped), add(Leaves, 0, U(Args::Blocks), 0, swapped), add(Ends, 0, U(Args::Leaves)), add(Pairs, 0, U(Args::Cells));
  if (!shape.sum_bytes) return;
  to = &sums_;
  order(1, true);  // of fewer than 256 levels
  add(Levels, 1, 0);
  add(LeafSums, 0, U(Args::Leaves)), add(CellSums, 0, U(Args::Cells));
  for (U l = 0; l < levels_of(shape); ++l) add(PairSums, 0, kArgsLevels + l, l);
}

void Passes::order(Fragment& f, const char* name, std::span<const UseTemplate> more) { append(f, order_, name, more); }
void Passes::sums(Fragment& f, const char* name, std::span<const UseTemplate> more) { append(f, sums_, name, more); }
void Passes::append(Fragment& f, Part& part, const char* name, std::span<const UseTemplate> more) {
  static constexpr const char* kNames[] = {"given", "count", "before", "place", "runs", "room", "leaves", "ends", "pairs", "levels", "leaf_sums", "cell_sums", "pair_sums"};
  using enum gpu::Access;
  part.first = U(f.passes.size());
  for (const Step& s : part.steps) {
    PassTemplate p;
    p.name = std::string(name) + "." + kNames[s.pipeline];
    p.uses = {{slots_.scratch, ReadWrite, gpu::kStageCompute},
              s.groups ? UseTemplate{slots_.args, ReadWrite, gpu::kStageCompute} : UseTemplate{slots_.args, Read, gpu::kStageIndirect},
              {slots_.product, ReadWrite, gpu::kStageCompute}};
    p.uses.insert(p.uses.end(), more.begin(), more.end());
    p.uses.push_back({SlotRef::own(slots_.rows), Read, gpu::kStageCompute});
    p.table = slots_.rows;
    p.cost = Cost{Cost::Fs::fs(1'000'000'000'000), {}, {}};  // a millisecond, which none has taken yet; of a Mac none is measured
    f.passes.push_back(std::move(p));
  }
}

namespace {
Work work_of(const Shape& shape, const Room& room, const At& a) {
  const Scratch in = scratch_of(shape, room);
  const Kept kept = kept_of(room);
  Work w{};
  w.items = a.items, w.args = a.args;
  w.keys = a.scratch + in.keys, w.keys_other = a.scratch + in.keys_other, w.order = a.scratch + in.order, w.order_other = a.scratch + in.order_other, w.counts = a.scratch + in.counts;
  w.head = a.product + kept.head, w.leaves = a.product + kept.leaves, w.cells = a.product + kept.cells, w.pairs = a.product + kept.pairs;
  w.cell_keys = a.scratch + in.cell_keys, w.runs = a.scratch + in.runs;
  w.levels = a.scratch + in.levels, w.level_order = a.scratch + in.level_order, w.level_starts = a.scratch + in.level_starts;
  w.things = a.things, w.sums = a.scratch + in.sums, w.packed = a.packed;
  w.bits = room.bits, w.room = room.cells, w.leaf_room = room.leaves, w.blocks = blocks_of(room);
  return w;
}
}  // namespace

void Passes::put(std::span<std::byte> row, const Room& room, const At& a) const {
  const Work w = work_of(shape_, room, a);
  std::memcpy(row.data(), &w, sizeof w);
}

bool Passes::record(RecordContext& c, const Room& room, U pipelines, const std::function<At(const gpu::PassEncoder&)>& at) const {
  const auto holds = [&](const Part& p) { return c.template_index >= p.first && c.template_index < p.first + p.steps.size(); };
  const Part* part = holds(order_) ? &order_ : holds(sums_) ? &sums_ : nullptr;
  if (!part) return false;
  gpu::PassEncoder* e = c.open();
  if (!e) return true;
  const TableRow row = c.table(*e);
  if (!row.bytes.empty()) {  // else the recording is refused
    const Step& s = part->steps[c.template_index - part->first];
    const At a = at(*e);
    Work w = work_of(shape_, room, a);
    // The pairs are ordered in one pass, where they came: what the items' keys were in is free by then.
    if (s.levels) w.items = w.head + offsetof(abi::Head, pairs), w.keys_other = w.keys, w.keys = w.levels, w.order_other = w.level_order;
    std::memcpy(row.bytes.data(), &w, sizeof w);
    const Push push{row.address, s.pass, s.swapped};
    gpu::Pipeline* pipeline = c.pipelines[pipelines + s.pipeline];
    if (s.groups) e->dispatch(pipeline, &push, sizeof push, s.groups);
    else e->dispatchIndirect(pipeline, &push, sizeof push, c.uses[1].at(0), 16ull * s.by);
  }
  e->end();
  return true;
}

std::uint32_t declare(Executable& e, std::shared_ptr<const gpu::ShaderModule> sums) {
  const U first = U(e.pipelines.size());
  const auto add = [&](std::shared_ptr<const gpu::ShaderModule> module, std::initializer_list<const char*> kernels) {
    for (const char* k : kernels) e.pipelines.push_back(gpu::ComputePipelineDesc{module, k, std::string("cells.") + k});
    e.modules.push_back(std::move(module));
  };
  add(shaders::order(), {"csGiven", "csCount", "csBefore", "csPlace"});
  add(shaders::tree(), {"csRuns", "csRoom", "csLeaves", "csEnds", "csPairs", "csLevels"});
  if (sums) add(std::move(sums), {"csLeafSums", "csCellSums", "csPairSums"});
  return first;
}

}  // namespace palladion::render::cells
