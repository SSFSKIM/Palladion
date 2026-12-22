#include "palladion/render/view3d/view.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <stdexcept>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/regions/worker.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/glass_step.h"
#include "palladion/render/view3d/raster_step.h"
#include "palladion/shaders/pld_view3d_exact_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "pool_bounds.h"

namespace palladion::render::view3d {

static const bool kIds = std::getenv("PQ_IDS") != nullptr;

FrameData::FrameData(std::shared_ptr<const scene::FrameDescription> d, const schema::PresetSettingsT& s,
                     const ResourceFn& resources, loop::ResidentStore& store)
    : source(std::move(d)), width(s.output_width), height(s.output_height), steps(s.shutter_steps),
      view3d([&] {
        if (!source || !source->view || !source->scene3) throw std::invalid_argument("view3d: missing frame");
        // Count CPU record preparation, even on failure. Resident writes
        // have a separate counter, and the clock is opt-in.
        using Clock = std::chrono::steady_clock;
        struct Charge {
          regions::ProducerCounts* counts = regions::CounterScope::current();
          Clock::time_point start = counts ? Clock::now() : Clock::time_point{};
          ~Charge() {
            if (!counts) return;
            ++counts->view_prepares;
            counts->view_prepare_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
          }
        } charge;
        regions::WorkerLease lease;
        if (auto* shapes = lease.shapes()) return prepare_view(*source, s, resources, *shapes);
        return prepare_view(*source, s, resources);
      }()) {
  meshes_.reserve(view3d.meshes.size());
  const auto& draws = source->scene3->draws;
  for (std::size_t i = 0; i < draws.size(); ++i)
    meshes_.push_back(draws[i].kind == scene::Draw3::Kind::Mesh ? acquire_mesh(store, view3d.meshes[i], resources) : ResidentMesh{});
}

regions::Footprint footprint(std::shared_ptr<const FrameData> data) {
  if (!data) return {};
  using F = std::numeric_limits<float>;
  const auto& view = data->view3d;
  const auto& scene = *data->source->scene3;
  // Each card's glyph quads as uploaded, margins included, on its plane z = 0. Widened for the
  // vertex shader's float map from path to plane. NaN, which project_spans refuses, where that map
  // could overflow, or lose a term to a device that flushes a subnormal operand.
  std::vector<regions::Box> cards(view.draw_count - view.meshes.size(), {{INFINITY, INFINITY, 0}, {-INFINITY, -INFINITY, 0}});
  for (const auto& g : view.glyphs) {
    auto& box = cards.at(g.meta[0] - view.meshes.size());
    auto safe = [](float v) { return v == 0 || std::isnormal(v); };
    const bool operands = std::ranges::all_of(g.xf, safe) && std::ranges::all_of(g.box, safe) && safe(g.xfe[0]) && safe(g.xfe[1]);
    for (int axis = 0; axis < 2; ++axis) for (int corner = 0; corner < 4; ++corner) {
      const double a = double(g.xf[axis]) * g.box[corner & 1 ? 2 : 0], b = double(g.xf[2 + axis]) * g.box[corner & 2 ? 3 : 1];
      const double scale = std::abs(a) + std::abs(b) + std::abs(double(g.xfe[axis]));
      if (!operands || !(scale < F::max() / 2)) {
        box.lo.fill(F::quiet_NaN());
        break;
      }
      const double error = 8 * (scale * F::epsilon() + F::min());
      box.lo[axis] = std::min(box.lo[axis], float(a + b + g.xfe[axis] - error));
      box.hi[axis] = std::max(box.hi[axis], float(a + b + g.xfe[axis] + error));
    }
  }
  // Bounds must cost far less than the few milliseconds of GPU folding they save, which scale with
  // the raster: about 3 us a tall draw against 5 ms at 4K. Allow 64 silhouettes, or one per 32768
  // pixels (253 at 4K) if that is more. Past that, moving draws under a fixed
  // camera fall back to rectangles, and a moving camera, where every draw moves, to the whole frame.
  // A count, not a clock: the same frame always folds the same tiles.
  const std::size_t limit = std::max<std::size_t>(64, std::size_t(data->width) * data->height / 32768);
  const bool camera = data->source->view->steps.size() > 1;
  if (camera && view.draw_count > limit) return [](std::size_t, regions::Region&) { return false; };
  std::size_t tight = 0;  // draws below it follow their silhouettes
  for (std::size_t moving = 0; tight < view.draw_count; ++tight) {
    const auto& poses = tight < scene.draws.size() ? scene.draws[tight].model : scene.cards[tight - scene.draws.size()].plane;
    if (poses.size() > 1 && ++moving > limit) break;
  }
  return [data = std::move(data), cards = std::move(cards), tight](std::size_t draw, regions::Region& out) {
    const auto& view = data->view3d;
    const std::size_t meshes = view.meshes.size();
    if (draw >= view.draw_count) return false;
    // Where a formula puts its surface is known on the GPU alone.
    if (draw < meshes && !data->mesh(draw).entry) return false;
    const auto& box = draw < meshes ? data->mesh(draw).bounds : cards[draw - meshes];
    if (draw >= meshes && box.lo[0] > box.hi[0]) return true;  // no glyph is drawn
    std::array<scene::Mat4, 16> clips;
    for (std::uint32_t step = 0; step < view.steps3d;) {
      std::size_t n = 0;
      for (; n < clips.size() && step < view.steps3d; ++n, ++step)
        std::copy_n(view.records[std::size_t(step) * view.record_count + draw].mvp, 16, clips[n].begin());
      if (draw < tight) {
        if (!regions::project_spans(box, {clips.data(), n}, data->width, data->height, 8, out)) return false;
        continue;
      }
      for (std::size_t k = 0; k < n; ++k) {
        const auto r = regions::project({&box, 1}, clips[k], data->width, data->height);
        if (!r) return false;
        if (!r->empty()) out.push_back(*r);
      }
    }
    return true;
  };
}

namespace {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;
using enum gpu::PassKind;

const FrameData& frame(const void* context) {
  const auto& f = regions::FrameContext::from(context);
  const auto& data = f.producers.view;
  if (!data || data->source != f.description || data->width != f.width() || data->height != f.height() ||
      data->steps != f.steps())
    throw std::invalid_argument("view3d: missing or mismatched prepared data");
  return *data;
}

// A single copy initializes node, sample and ticket counters. All seven
// are judged together, only after the final indirect dispatch.
struct Report {
  gpu::BumpCounterWords nodes, samples;
  U layers, truncated;
  std::array<gpu::BumpCounterWords, 4> queues;
  gpu::BumpCounterWords lists;  // the shaders' fifth queue
};
static_assert(sizeof(Report) == 120 && offsetof(Report, queues) == 40 && offsetof(Report, lists) == 104);
// The prefix starting at Report::samples is the shader's ResolveReport.
struct SampleReport {
  gpu::BumpCounterWords samples;
  U layers, truncated;
};
static_assert(sizeof(SampleReport) == 24);
struct alignas(16) TailArgs {
  Bytes queues, args;
  tail::Counts quantum;
  U first_page, count;
  Bytes nodes;
  U stride, list_quantum, padding[2];
};
static_assert(gpu::kBumpInFlight < UINT32_MAX - 4097u);
using ArgsBlock = shaders::push::tail_args::gArgs;
static_assert(sizeof(TailArgs) == ArgsBlock::size && offsetof(TailArgs, queues) == ArgsBlock::offset::queues);
static_assert(offsetof(TailArgs, stride) == ArgsBlock::offset::stride);
static_assert(offsetof(TailArgs, list_quantum) == ArgsBlock::offset::listQuantum);
static_assert(offsetof(TailArgs, nodes) == ArgsBlock::offset::nodes);
static_assert(offsetof(TailArgs, args) == ArgsBlock::offset::args && offsetof(TailArgs, quantum) == ArgsBlock::offset::quantum);
static_assert(offsetof(TailArgs, first_page) == ArgsBlock::offset::firstPage && offsetof(TailArgs, count) == ArgsBlock::offset::count);
static_assert(offsetof(Report, samples) == 16 && offsetof(Report, layers) == 32 && offsetof(Report, truncated) == 36);

// The shared report and per-dispatch origin must fit alongside all eight handles on both targets.
using ResolveBlock = shaders::push::view_shallow::gScene;
using OpaqueBlock = shaders::push::view_opaque_resolve::gScene;
static_assert(sizeof(abi::Resolve) == OpaqueBlock::size && offsetof(abi::Resolve, report) == OpaqueBlock::offset::report);
static_assert(sizeof(abi::Resolve) == ResolveBlock::size && sizeof(abi::Resolve) <= gpu::kPushBytes);
static_assert(offsetof(abi::Resolve, report) == ResolveBlock::offset::report);
static_assert(offsetof(abi::Resolve, store) == ResolveBlock::offset::store);
static_assert(offsetof(abi::Resolve, first_row) == ResolveBlock::offset::firstRow);
static_assert(offsetof(abi::Resolve, width) == ResolveBlock::offset::width);
static_assert(offsetof(abi::Resolve, opaque_color) == ResolveBlock::offset::opaqueColor);
static_assert(offsetof(abi::Resolve, depth) == ResolveBlock::offset::outDepth);

enum Slot : U {
  Step, Draws, Glyphs, Curves, Words, Entities, Initial, Counters, Readback,
  Color, DrawId, Depth, RasterExtent, Heads, Nodes, Indirect
};
enum Pass : U { Opaque, ClearHeads, InitCounters, Build, Resolve, Arguments, Tail, ReportPools };
constexpr std::array opaque_passes{Opaque, InitCounters, Resolve, ReportPools};

// Provisional envelopes, not measured kernel rates. W-3d at 4K, eight
// steps (motion findings, full redraw): mini ~152 ms for all Step3D,
// L4 ~34 ms for the resolve alone, i.e. 2.29 / 0.51 ns per step-pixel.
// Round up for the fixed pixel work and charge a list walk separately.
// The mini reference uses tiles, not this compute implementation: check
// both slopes with native timestamps before tuning the dispatch bound.
constexpr U pixel_fs(bool apple) { return apple ? 2'400'000 : 600'000; }
// Raster is reported, never divided. Charge the same pixel envelope
// plus the rounded whole Step3D per triangle (~1M triangles per step).
Cost raster_cost(bool apple, const char* triangles) {
  using Price = Cost::Fs;
  return {Price::fs(1'000 * tail::rates(apple).fixed), {},
          {{"pixels", Price::fs(pixel_fs(apple))}, {triangles, Price::fs(apple ? 20'000'000 : 9'000'000)}}};
}

constexpr U kGroupTickets = 64 * 2;  // the words of one group's tickets for short lists

// The products of the surfaces given as a formula follow a drawing pass's own uses, each product once.
constexpr U kSurfacePort = 0, kOpaqueUses = 5, kBuildUses = 11, kStepUses = 4;
void use_surfaces(PassTemplate& pass, const NodeShape& view) {
  const auto& surfaces = view.inputs.at(kSurfacePort);
  for (U e = 0; e < surfaces.size(); ++e)
    if (surfaces[e].first_same == e)
      pass.uses.push_back({SlotRef::input(kSurfacePort, std::int32_t(e)), Read, gpu::kStageVertex});
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc, bool lists) {
  constexpr U color = gpu::kTexColorTarget | gpu::kTexSampled;
  const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
  const U extent = gpu::kTexDepthTarget | (apple ? U(gpu::kTexTransient) : 0u);
  constexpr U vf = gpu::kStageVertex | gpu::kStageFragment, fr = gpu::kStageFragment;
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  using enum gpu::Format;
  auto own = [](Slot s, gpu::Access access, U stage) { return UseTemplate{SlotRef::own(s), access, stage}; };
  Fragment f;
  f.cpu = true;
  f.slots = {{"step", Bytes, Stream}, {"draws", Bytes, Stream}, {"glyphs", Bytes, Stream},
             {"curves", Bytes, Stream}, {"words", Bytes, Stream}, {"entities", Bytes, Stream},
             {"initial", Bytes, Stream}, {"pools"}, {"report", Bytes, Readback},
             {"color", Texture, Scratch, RGBA16Float, color, 4},
             {"draw", Texture, Scratch, R32Uint, color, 4},
             {"depth", Texture, Scratch, Depth32Float, gpu::kTexDepthTarget | gpu::kTexSampled, 4},
             // Set the 4x extent without attaching the sampled opaque depth.
             // Memoryless on Apple. Vulkan backs this with ordinary memory:
             // discard it each time and let successive views share the target.
             {"extent", Texture, Scratch, Depth32Float, extent, 4},
             {"heads"}, {"nodes"}, {"tail arguments"}};
  // Fill clears the entire plane, including counts and tickets. Build
  // starts a new list; only links it allocated and wrote can be reached.
  // The guarded allocation headers live in Counters, never in either slot.
  f.slots[Heads].lifetime_local = true;
  f.slots[Nodes].lifetime_local = true;
  f.passes = {
    {"opaque", Render, 0, Axis::None,
      {own(Step, Read, vf), own(Draws, Read, vf), own(Color, Write, gpu::kStageColorTarget),
       own(DrawId, Write, gpu::kStageColorTarget), own(Depth, Write, gpu::kStageDepthTarget)}, {}, {}},
    {"clear heads", Fill, 0, Axis::None, {own(Heads, Write, copy)}, {}, {}},
    {"initialize pools", Copy, 0, Axis::None, {own(Initial, Read, copy), own(Counters, Write, copy)}, {}, {}},
    {"build", Render, 0, Axis::None,
      {own(Step, Read, vf), own(Draws, Read, vf), own(Glyphs, Read, vf), own(Curves, Read, fr),
       own(Words, Read, fr), own(Depth, Read, fr), own(DrawId, Read, fr), own(Heads, ReadWrite, fr),
       own(Counters, ReadWrite, fr), own(Nodes, Write, fr), own(RasterExtent, Write, gpu::kStageDepthTarget)}, {}, {}},
    {"resolve", Compute, 0, Axis::None,
      {own(Step, Read, cs), own(Draws, Read, cs), own(Heads, ReadWrite, cs), own(Nodes, Read, cs),
       own(Counters, ReadWrite, cs), own(Color, Read, cs), own(DrawId, Read, cs), own(Depth, Read, cs),
       {SlotRef::output(), Write, cs}}, {}, {}},
    {"tail args", Compute, 0, Axis::None,
      {own(Counters, Read, cs), own(Indirect, Write, cs)}, {}, {}},
    {"tail", Compute, 0, Axis::Band, {}, {}, {}},
    {"report", Copy, 0, Axis::None, {own(Counters, Read, copy), own(Slot::Readback, Write, copy)}, {}, {}}};
  for (const auto pass : {Opaque, Build}) use_surfaces(f.passes[pass], nodes.front());
  if (nodes.front().ids) {
    auto& uses = f.passes[Resolve].uses;
    uses.push_back(own(Entities, Read, cs));
    uses.push_back({SlotRef::output(Port::Ids), Write, cs});
  }
  // Preserve all other pixels. Nodes stay read-only. The largest tail
  // class reuses the dead head and count planes for private depth keys.
  auto& uses = f.passes[Tail].uses;
  uses = f.passes[Resolve].uses;
  uses[8].access = ReadWrite;
  if (nodes.front().ids) uses[10].access = ReadWrite;
  uses.push_back(own(Indirect, Read, gpu::kStageIndirect));
  using Price = Cost::Fs;
  const auto fixed = Price::fs(1'000 * tail::rates(apple).fixed);
  const U pixel = pixel_fs(apple);
  auto& resolve = f.passes[Resolve];
  resolve.cut = CutAxis{"rows", 1, std::nullopt};
  resolve.cost = Cost{fixed, {}, {{"pixels", Price::fs(pixel)}}};
  f.passes[Arguments].cut = CutAxis{"pages", 1, std::nullopt};
  // Provisional: the M2 Pro 4K × 64 pressure run (984a28be2) took
  // 9.959 us for 22 pages, above the generic dispatch overhead.
  f.passes[Arguments].cost = Cost{apple ? Price::fs(16'000'000'000ull) : fixed, Price::fs(pixel), {}};
  // The reservation already priced a page in ps. Convert only its coefficient.
  f.passes[Tail].cost = Cost{fixed, {}, {{"peak page work ps", Price::fs(1'000)}}};
  f.passes[Opaque].cost = raster_cost(apple, "opaque");
  f.passes[Build].cost = raster_cost(apple, "transparent");
  f.judged = {{"view pools", {Slot::Readback}}};
  if (lists) {
    f.capacities = {"nodes", "edges", "tail32", "tail128", "tail512", "tail4096", "lists"};
  } else {
    f.capacities = {"edges"};
    f.slots.resize(RasterExtent);
    // Remove the two list bindings; every other operand stays in order.
    resolve.uses.erase(resolve.uses.begin() + 2, resolve.uses.begin() + 4);
    std::vector<PassTemplate> selected;
    for (auto index : opaque_passes) selected.push_back(std::move(f.passes[index]));
    f.passes = std::move(selected);
    if (kIds) {
      f.slots.push_back({"table"});
      f.slots[Color].usage |= gpu::kTexStorage, f.slots[Color].samples = 1, f.slots[Color].usage = gpu::kTexSampled;
      auto& draw = f.passes[0].uses;
      draw.erase(draw.begin() + 2);
      auto& shade = f.passes[2].uses;
      for (auto& u : shade) if (u.slot == SlotRef::own(Color)) u.slot = SlotRef::own(U(f.slots.size() - 1));
      PassTemplate table{"table", Compute, 0, Axis::None, {{SlotRef::own(U(f.slots.size() - 1)), Write, cs}}, {}, {}};
      table.cost = Cost{fixed, {}, {}, 1};
      f.passes.insert(f.passes.begin() + 2, table);
    }
  }
  return f;
}

// The pools' places in Fragment::capacities: the stored view's, and those of a fragment that keeps glass_step's from
// `first` on, which has no samples to store.
struct Roles {
  U nodes, tails, lists;
};
constexpr Roles kStoredRoles{0, 2, 6};
constexpr U kEdgeRole = 1;
constexpr Roles glass_roles(U first) { return {first, first + 1, first + 5}; }

// One edge record at most per pixel. The graph may ask for the layout
// before there is any view work; no CPU preparation or resident read here.
Bytes edge_records(const SizeContext& c, bool lists) {
  const Bytes pixels = Bytes(c.width) * c.height;
  return std::min(pixels, c.learned[lists ? 1 : 0].value_or(std::max<Bytes>(1, pixels / 16)));
}

const Count& count_of(const Sizes& s, std::string_view name) { return *std::ranges::find(s.counts, name, &Count::name); }

// Four counts in a row are the queue extents: total tickets, maximum
// tickets in any of that class's bands. They also key the Stream headers.
constexpr const char* kTailCounts[] = {"tail32", "tail128", "tail512", "tail4096"};
tail::Tickets pages(const Sizes& s) {
  tail::Tickets r;
  const Count* deep = &count_of(s, kTailCounts[0]);
  for (U k = 0; k < 4; ++k) {
    r.deep.tickets[k] = U(deep[k].total);
    r.deep.quantum[k] = U(*deep[k].worst);
  }
  const auto& lists = count_of(s, "lists");
  r.lists = {U(lists.total), U(*lists.worst)};
  return r;
}

// Store the resolved group bound beside the queue quanta: both CPU
// upload and recording must see the same value on every replay.
U group_limit(const Sizes& s) { return U(count_of(s, "group limit").total); }

Bytes triangles(const FrameData& f, std::span<const U> draws) {
  Bytes n = 0;
  for (auto draw : draws) n += f.index_count(draw) / 3;
  return n;
}

// The tiles that a granted view resolves, ascending; none where it resolves the box. From the frame alone, so that the
// slot's size, its bytes and the dispatch agree.
std::span<const U> listed_tiles(const void* context, TileResolve choice) {
  if (choice == TileResolve::Never) return {};
  const auto& f = regions::FrameContext::from(context);
  if (!f.local()) return {};
  const auto box = f.middle_bounds();
  const Bytes tiles = Bytes((box.x1 + 7) / 8 - box.x0 / 8) * ((box.y1 + 7) / 8 - box.y0 / 8);
  if (choice == TileResolve::PerFrame && 2 * tiles < 3 * Bytes(f.active())) return {};
  return f.tiles().last(f.active());
}
// The list ends in tiles outside every view, to a whole row of csTiles' groups.
constexpr Bytes listed_bytes(std::size_t tiles) { return tiles ? (tiles + abi::kTilesPerRow - 1) * sizeof(U) : 0; }

bool opaque_fits(const FitContext& c) {
  if (!raster_step::fits(c)) return false;
  if (!c.hard_ceiling_ps) return true;
  auto counts = raster_step::counts(c.frame, c.width, c.height);
  counts.push_back({"rows", c.height, 1});
  return c.within(counts);
}

// Why the view's node is not the one that this frame's data was prepared for, or "".
std::string mismatch(const SizeContext& c, const FrameData& f) {
  const auto& p = c.nodes.front()->params;
  if (p[0].hash == f.source->view->hash && p[1].hash == f.source->scene3->hash && p[2].u < f.view3d.steps3d &&
      f.width == c.width && f.height == c.height)
    return c.nodes.front()->inputs.at(kSurfacePort).size() == f.view3d.surfaces.size()
               ? "" : "the view's list of surfaces does not match the prepared description";
  return "view does not match the prepared description, step or preset";
}

// Capacities are in records at the graph boundary and words at the GPU boundary.
bool pool_fits(Bytes count, U words, U request = 0) {
  return count && count <= (UINT32_MAX - Bytes(gpu::kBumpInFlight) * std::max(words, request)) / words;
}

// What a view's lists take, at this many pixels: their nodes' records, the words of heads, counts and tickets by twos,
// and the counts and bands of their queues' pages, which `s` is given. `s.error` says what cannot be addressed.
struct Pools {
  Bytes nodes = 0, cells = 0;
  U limit = 0;  // groups of one dispatch
};
Pools list_pools(const SizeContext& c, bool apple, Bytes pixels, Roles roles, const FrameData& f, Sizes& s) {
  Pools out;
  out.nodes = c.learned[roles.nodes].value_or(pixels);
  if (out.nodes == kUnmeetableDemand) {
    s.error = "transparency list exceeded its walk limit";
    return out;
  }
  if (!pixels || pixels > UINT32_MAX / 2 || !pool_fits(out.nodes, 8)) {
    s.error = "view exceeds guarded pool addressing";
    return out;
  }
  const auto cost = tail::rates(apple);
  const auto limits = PoolLimits::of(c, apple, pixels, roles.tails);
  out.limit = limits.groups();
  // Start with at most one page per class. Learn actual ticket demands,
  // never a multiple of a different frame's node pool high-water mark.
  tail::Counts requested{};
  for (U k = 0; k < 4; ++k) {
    const Bytes demand = c.learned[roles.tails + k].value_or(0);
    const U initial = tail::initial(cost, c.dispatch_bound_ps, out.limit, pixels, k);
    requested[k] = U(std::min(pixels, demand && demand != kUnmeetableDemand ? demand : initial));
  }
  const auto q = limits.pages(requested);
  const auto lists_q = tail::list_pages(cost, c.dispatch_bound_ps, out.limit,
                                        std::min(pixels, c.learned[roles.lists].value_or(tail::initial_lists(pixels))));
  if (!pool_fits(lists_q.tickets, 2, kGroupTickets)) {
    s.error = "list queue exceeds guarded pool addressing";
    return out;
  }
  out.cells = tail::scratch_words(pixels) / 2 + lists_q.tickets;
  for (U k = 0; k < 4; ++k) {
    if (q.tickets[k] && !pool_fits(q.tickets[k], 2)) {
      s.error = "tail queue exceeds guarded pool addressing";
      return out;
    }
    out.cells += q.tickets[k];
    s.counts.push_back({kTailCounts[k], q.tickets[k], q.quantum[k]});
  }
  s.bands = tail::Tickets{q, lists_q}.bands();
  if (out.cells > UINT32_MAX / 2 || s.bands > UINT32_MAX / 3) {
    s.error = "tail queue or argument offset exceeds word addressing";
    return out;
  }
  s.counts.insert(s.counts.end(), {{"pages", s.bands, 1},
              {"peak page work ps", std::max(q.max_ps - cost.fixed, lists_q.work_ps(cost)), std::nullopt},
              {"transparent", triangles(f, f.view3d.translucent) + 2 * f.view3d.glyphs.size(), std::nullopt},
              {"lists", lists_q.tickets, lists_q.quantum}});
  return out;
}

Sizes sizes(const SizeContext& c, bool apple, bool lists, TileResolve choice) {
  Sizes s;
  const FrameData* data;
  try {
    data = &frame(c.frame);
  } catch (const std::invalid_argument& error) {
    s.error = error.what();
    return s;
  }
  const auto& f = *data;
  const auto& v = f.view3d;
  s.error = mismatch(c, f);
  if (!s.error.empty()) return s;
  const Bytes pixels = Bytes(c.width) * c.height;
  const Bytes edges = edge_records(c, lists);
  Pools pools;
  if (lists) {
    pools = list_pools(c, apple, pixels, kStoredRoles, f, s);
    if (!s.error.empty()) return s;
  }
  // The resolve packs its dispatch's origin into 16 bits a side.
  if (!pixels || c.width > 65535 || c.height > 65535 || !pool_fits(edges, 16)) {
    s.error = "view exceeds guarded pool addressing";
    return s;
  }
  const Bytes report = lists ? sizeof(Report) : sizeof(SampleReport);
  s.slots = {sizeof(StepUniforms) + listed_bytes(listed_tiles(c.frame, choice).size()), v.record_count * sizeof(DrawRecord), v.glyphs.size() * sizeof(CardGlyph),
             v.curves.size() * sizeof(float), v.words.size() * sizeof(U), v.entities.size() * sizeof(U),
             report, report, report, 0, 0, 0};
  auto finish = [&](U limit) {
    s.counts.insert(s.counts.end(), {{"rows", c.height, 1}, {"pixels", pixels, c.width},
        {"opaque", triangles(f, v.opaque), std::nullopt}, {"group limit", limit, std::nullopt}});
    if (c.slot_bytes_limit && std::max(std::ranges::max(s.slots), edges * 64) > c.slot_bytes_limit)
      s.error = "view requires banding: a slot exceeds the contiguous byte limit";
  };
  if (!lists && kIds) s.slots.push_back(0), s.slots.push_back(0), s.slots.push_back(0), s.slots.resize(RasterExtent), s.slots.push_back(v.draw_count * 16);
  if (!lists) {
    finish(PoolLimits{pixels, c.slot_bytes_limit, c.dispatch_bound_ps, c.dispatch_limit, apple}.groups());
    return s;
  }
  s.slots.insert(s.slots.end(), {0, pools.cells * 8, pools.nodes * 32, Bytes(s.bands) * 12});
  finish(pools.limit);
  return s;
}

// The pools' header: the words that each may give, `nodes` and `edges` in words, the queues as `s` counts them.
Report opening_report(const Sizes& s, U nodes, U edges) {
  Report report{{0, nodes}, {0, edges}, 0, 0, {}, {}};
  const auto q = pages(s);
  for (U i = 0; i < 4; ++i) report.queues[i].capacity = 2 * q.deep.tickets[i];
  report.lists.capacity = 2 * q.lists.tickets;
  return report;
}

void prepare_step(const CpuContext& c, bool lists, TileResolve choice) {
  const auto& v = frame(c.frame).view3d;
  const U k = c.nodes.front()->params[2].u;
  std::uint64_t written = 0;
  auto put = [&](Slot slot, auto data) {
    if (data.empty() || c.stream[slot].empty()) return;
    std::memcpy(c.stream[slot].data(), data.data(), data.size_bytes());
    written += data.size_bytes();
  };
  SampleReport samples{{0, U(c.sizes.output_bytes[0][4] / 4)}, 0, 0};
  if (lists) {
    const Report report = opening_report(c.sizes, U(c.sizes.slots[Nodes] / 4), samples.samples.capacity);
    put(Initial, std::span(&report, 1));
  } else {
    put(Initial, std::span(&samples, 1));
  }
  // N2 keeps both capacities in bump headers, freeing size.z. Only
  // the strided entry reads it; ordinary step records stay byte-identical.
  const auto& step = v.steps[k];
  const U limit = group_limit(c.sizes);
  if (limit < (step.size[0] + 7) / 8 || limit < step.size[1]) {
    auto limited = step;
    limited.size[2] = limit;
    put(Step, std::span(&limited, 1));
  } else {
    put(Step, std::span(&step, 1));
  }
  if (const auto tiles = listed_tiles(c.frame, choice); !tiles.empty()) {
    const auto to = c.stream[Step].subspan(sizeof(StepUniforms), listed_bytes(tiles.size()));
    std::memcpy(to.data(), tiles.data(), tiles.size_bytes());
    std::memset(to.data() + tiles.size_bytes(), 0xff, to.size() - tiles.size_bytes());
    written += to.size();
  }
  put(Draws, std::span(v.records).subspan(std::size_t(k) * v.record_count, v.record_count));
  put(Glyphs, std::span(v.glyphs));
  put(Curves, std::span(v.curves));
  put(Words, std::span(v.words));
  put(Entities, std::span(v.entities));
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += written;
}

Judgement judge_samples(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  SampleReport r{};
  if (!words.empty() && words[0].size() >= sizeof r) std::memcpy(&r, words[0].data(), sizeof r);
  if (!r.samples.capacity || r.truncated || r.layers)
    j.exceeded("invalid opaque sample report", 0, 1);
  else if (r.samples.overflowed(gpu::BumpForm::Guarded))
    j.overflowed(0, r.samples.demand(gpu::BumpForm::Guarded) / 16);
  return j;
}

void judge_report(Judgement& j, bool requested, bool apple, Roles roles, std::span<const std::byte> words) {
  Report r{};
  if (words.size() >= sizeof r) std::memcpy(&r, words.data(), sizeof r);
  if (r.truncated || !r.nodes.capacity || !r.samples.capacity) {
    // Not recoverable by growing a pool. Refuse before any output escapes,
    // and name the terminal failure at the retry's size check.
    j.overflowed(roles.nodes, kUnmeetableDemand);
    return;
  }
  constexpr auto form = gpu::BumpForm::Guarded;
  if (r.nodes.overflowed(form)) j.overflowed(roles.nodes, r.nodes.demand(form) / 8);
  // A partial list can introduce or remove sample differences in either
  // counting mode. Its edge demand is not a lower bound for a retry.
  if (!r.nodes.overflowed(form) && r.samples.overflowed(form))
    j.overflowed(kEdgeRole, r.samples.demand(form) / 16);
  // Only a request-counting raster knows the final classes on an
  // incomplete fill. A granted-only fill can misclassify any pixel.
  if (!requested && r.nodes.overflowed(form)) return;
  if (r.lists.overflowed(form)) j.overflowed(roles.lists, r.lists.demand(form) / 2);
  for (U i = 0; i < 4; ++i) {
    const auto& q = r.queues[i];
    if (!q.overflowed(form)) continue;
    // At zero grant the guarded counter still counts every requested
    // word. Only an Apple queue deferred for the target can grow from zero.
    const bool can_grow = q.capacity || (apple && tail::rates(apple).groups_within(PoolLimits::ceiling_ps(apple), i));
    j.overflowed(roles.tails + i, can_grow ? q.demand(form) / 2 : kUnmeetableDemand);
  }
}

Judgement judge_pools(bool requested, bool apple, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  judge_report(j, requested, apple, kStoredRoles, words.empty() ? std::span<const std::byte>() : words[0]);
  return j;
}

void count_draw(U vertices) {
  if (auto* counts = regions::CounterScope::current()) {
    ++counts->view_draws;
    counts->view_triangles += vertices / 3;
  }
}
// The meshes and the surfaces of `draws` at step `k`, the surfaces' products being the pass's uses from `first` on
// (use_surfaces). False where a mesh cannot be pinned: the recording is refused and the pass is not ended.
bool draw_meshes(RecordContext& c, gpu::PassEncoder& e, gpu::Pipeline* pipeline, abi::Raster push, const FrameData& f,
                 std::span<const U> draws, U first, U k) {
  const auto& v = f.view3d;
  const auto& list = c.nodes.front()->inputs.at(kSurfacePort);
  std::vector<U> use(list.size());
  for (U i = 0; i < list.size(); ++i) {
    U same = 0;
    while (list[same].node != list[i].node) ++same;
    use[i] = same == i ? first++ : use[same];
  }
  for (U draw : draws) {
    push.draw = draw;
    push.double_sided = v.double_sided[draw];
    if (const auto* s = v.surface(draw)) {
      const auto streams = e.address(c.uses[use[std::size_t(s - v.surfaces.data())]][0]);
      const U step = std::min(k, s->layout.steps - 1);
      push.vertices = streams + s->layout.draw_offset(step);
      push.indices = streams + s->layout.index_offset(step);
    } else {
      const auto& mesh = f.mesh(draw);
      const auto pin = mesh.entry->pin(c);
      if (!pin.ok()) return false;
      push.vertices = pin.address;
      push.indices = pin.address + mesh.index_offset;
    }
    const U indices = f.index_count(draw);
    e.draw(pipeline, &push, sizeof push, indices);
    count_draw(indices);
  }
  return true;
}

// What the fill's pass draws, over the uses that plan() gives it. False as draw_meshes.
bool draw_glass(RecordContext& c, gpu::PassEncoder& e, gpu::Pipeline* meshes, gpu::Pipeline* cards, const FrameData& f, U k,
                U node_words, bool empty) {
  const auto addr = [&](U i) { return e.address(c.uses[i][0]); };
  const auto& v = f.view3d;
  abi::Raster push{};
  push.step = addr(0);
  push.draws = addr(1);
  push.opaque_depth = e.handle(c.uses[5][0]);
  push.opaque_draw = e.handle(c.uses[6][0]);
  push.heads = addr(7);
  push.counter = addr(8);
  push.nodes = addr(9);
  e.bump({8, 0, node_words, 8, 0, gpu::BumpForm::Guarded});
  if (empty) return true;
  if (!draw_meshes(c, e, meshes, push, f, v.translucent, kBuildUses, k)) return false;
  if (v.glyphs.empty()) return true;
  push.glyphs = addr(2);
  push.curves = addr(3);
  push.words = addr(4);
  push.draw = 0;
  e.draw(cards, &push, sizeof push, U(v.glyphs.size() * 6));
  count_draw(U(v.glyphs.size() * 6));
  return true;
}

// The pages' indirect arguments, written over a chunk of them.
void write_arguments(RecordContext& c, gpu::PassEncoder& e, gpu::Pipeline* pipeline, U limit, bool requested) {
  const auto addr = [&](U i) { return e.address(c.uses[i][0]); };
  const U count = U(c.chunk.end - c.chunk.begin);
  const U groups = std::min((count + 31) / 32, limit);
  const auto q = pages(c.sizes);
  const TailArgs push{addr(0) + offsetof(Report, queues), addr(1), q.deep.quantum,
                      U(c.chunk.begin), count, requested ? addr(0) : 0, groups * 32, q.lists.quantum, {}};
  e.dispatch(pipeline, &push, sizeof push, groups);
}

// The queues that the pixel pass gives tickets of, in the pools' header at use `counter`.
void take_queues(gpu::PassEncoder& e, U counter, const tail::Tickets& q) {
  for (U i = 0; i < 4; ++i)
    e.bump({counter, offsetof(Report, queues) + i * sizeof(gpu::BumpCounterWords), 2 * q.deep.tickets[i], 2, 0,
            gpu::BumpForm::Guarded});
  e.bump({counter, offsetof(Report, lists), 2 * q.lists.tickets, kGroupTickets, 0, gpu::BumpForm::Guarded});
}

enum Pipeline : U { OpaqueMesh, BuildMesh, BuildCards, ResolveLists, MakeArguments, FirstTail, FoldLists = FirstTail + 4, LimitedResolve, ListedResolve };

// The threads of a view's resolve: four a pixel, one a sample, for Apple's opaque member alone, where the other has not
// been timed.
enum class Threads : U { Samples, Pixels };
constexpr Threads threads_of(bool apple, bool lists) { return apple && !lists ? Threads::Samples : Threads::Pixels; }

void record(RecordContext& c, bool requested, bool lists, TileResolve choice, Threads threads) {
  const bool ids_on = !lists && kIds;
  if (ids_on && c.template_index == 2) {
    const auto& f = frame(c.frame);
    const auto& v = f.view3d;
    auto* e = c.open();
    if (!e) return;
    struct { Bytes table; U first, count; Bytes e[6][2]; } push{e->address(c.uses[0][0]), 0, 0, {}};
    const auto send = [&] { if (push.count) e->dispatch(c.pipelines[4], &push, sizeof push, 1); push.count = 0; };
    for (const U draw : v.opaque) {
      if (push.count == 6 || (push.count && draw != push.first + push.count)) send();
      if (!push.count) push.first = draw;
      const auto& mesh = f.mesh(draw);
      const auto pin = mesh.entry->pin(c);
      if (!pin.ok()) return;
      push.e[push.count][0] = pin.address, push.e[push.count][1] = pin.address + mesh.index_offset;
      ++push.count;
    }
    send();
    e->end();
    return;
  }
  const U pass = lists ? c.template_index : opaque_passes.at(c.template_index - (ids_on && c.template_index > 2));
  const auto id_bits = [&] {
    const auto& f = frame(c.frame);
    U most = 1;
    for (const U draw : f.view3d.opaque) most = std::max(most, f.index_count(draw) / 3);
    const U bits = U(std::bit_width(most));
    if (bits + std::bit_width(f.view3d.draw_count + 1) > 32) std::abort();
    return bits;
  };
  switch (pass) {
    case ClearHeads: c.list.fill(c.pass, 0, c.sizes.slots[Heads], 0); return;
    case InitCounters:
    case ReportPools: c.list.copy(c.pass, 0, 0, c.sizes.slots[Counters]); return;
  }
  const auto& f = frame(c.frame);
  const auto& v = f.view3d;
  const bool build = pass == Build;
  const bool opaque = pass == Opaque;
  // Only graph can certify the reader set, including retry carries and
  // publication. The scissor leaves the viewport and clears whole: an
  // exterior pixel has no list, so only the resolve could write it.
  const auto& r = c.needed;
  const bool empty = !r.width || !r.height;
  const bool restricted = r.width != c.width || r.height != c.height;
  const gpu::RenderArea area = restricted && !empty ? gpu::RenderArea{r.x, r.y, r.width, r.height}
                                                   : gpu::RenderArea{};
  const gpu::Attachment extent{.use = 10, .discard = true, .store = false};
  const gpu::Attachment targets[] = {{.use = 2}, {.use = 3}, {.use = 4}};
  const gpu::Attachment id_targets[] = {{.use = 2}, {.use = 3}};
  auto* e = build ? c.list.render(c.pass, {&extent, 1}, area)
                  : opaque && ids_on ? c.list.render(c.pass, id_targets, area)
                  : opaque ? c.list.render(c.pass, targets, area) : c.open();
  if (!e) return;
  auto addr = [&](U i) { return e->address(c.uses[i][0]); };
  auto tex = [&](U i) { return e->handle(c.uses[i][0]); };
  if (pass == Arguments) {
    write_arguments(c, *e, c.pipelines[MakeArguments], group_limit(c.sizes), requested);
    e->end();
    return;
  }
  auto* counts = regions::CounterScope::current();
  if (pass == Resolve || pass == Tail) {
    const U counter = lists ? 4 : 2;
    const U output = counter + 4;
    const auto& y = c.uses[output];
    const bool deep = pass == Tail;
    const bool ids = c.uses.size() == output + (deep ? 4 : 3);
    const auto q = lists ? pages(c.sizes) : tail::Tickets{};
    const auto page = deep ? q.page(c.repetition) : tail::Page{};
    if (lists && !deep) take_queues(*e, counter, q);
    const U offset = lists ? offsetof(Report, samples) : 0;
    e->bump({counter, offset, U(c.sizes.output_bytes[0][4] / 4), 16, 0, gpu::BumpForm::Guarded});
    const U ticket = deep && page.count ? U(tail::scratch_words(Bytes(c.width) * c.height) + 2 * page.first) : 0;
    abi::Resolve push{addr(0), addr(1), lists ? addr(2) : 0, lists ? addr(3) : 0, ids ? addr(output + 1) : 0,
                            addr(counter) + offset, e->address(y[4]), deep ? page.count : U(c.chunk.begin),
                            deep ? ticket : c.width,
                            ids_on ? 0 : tex(counter + 1), tex(counter + 2), tex(counter + 3), e->handle(y[0]), e->handle(y[1]),
                            e->handle(y[2]), ids ? tex(output + 2) : 0, e->handle(y[3])};
    if (ids_on) push.opaque_color = 0, push.heads = addr(counter + 1), push.nodes = id_bits();
    if (deep)
      e->dispatchIndirect(c.pipelines[FirstTail + page.bucket], &push, sizeof push,
                          c.uses.back().front(), Bytes(c.repetition) * 12);
    else {
      // Only what is needed of this chunk; what lies outside a grant stays unwritten, and the build
      // left it no list, so no ticket or edge record either. A chunk with nothing needed still
      // dispatches one group: the number of dispatches is part of the pass's cost.
      const auto& need = c.needed;
      U x0 = need.x / 8, x1 = (need.x + need.width + 7) / 8;
      U y0 = std::max(need.y, U(c.chunk.begin)), y1 = std::min(need.y + need.height, U(c.chunk.end));
      const bool none = !need.width || y0 >= y1;
      if (none) x0 = 0, x1 = 1, y0 = U(c.chunk.begin), y1 = y0 + 1;
      const U limit = group_limit(c.sizes);
      const U high = threads == Threads::Pixels ? abi::kPixelsSide : 1;  // a group's rows
      const bool limited = (c.width + 7) / 8 > limit || (c.chunk.end - c.chunk.begin + high - 1) / high > limit;
      if (limited) {  // whole rows; the entry reads width from the step
        push.first_row = y0;
        push.width = y1;
        x0 = 0, x1 = (c.width + 7) / 8;
      } else {
        push.first_row = x0 << 16 | y0;
      }
      // The grant is the composite's box: any other reader's statement would not be about its tiles.
      const auto tiles = restricted && !none && !limited && limit >= 8 * abi::kTilesPerRow ? listed_tiles(c.frame, choice)
                                                                                          : std::span<const U>{};
      const auto box = regions::FrameContext::from(c.frame).middle_bounds();
      if (!tiles.empty() && regions::Rect{need.x, need.y, need.x + need.width, need.y + need.height} == box) {
        // Those of the chunk's rows; one that two chunks share is in both, and each resolves its own rows of it.
        const U across = (c.width + 7) / 8;
        const auto from = std::ranges::lower_bound(tiles, U(c.chunk.begin) / 8 * across);
        const auto to = std::ranges::lower_bound(tiles, (U(c.chunk.end) + 7) / 8 * across);
        const U count = std::max(1u, U(to - from));  // with none, a tile outside the chunk's rows
        push.first_row = U(from - tiles.begin());
        push.width = U(c.chunk.begin) | U(c.chunk.end) << 16;
        if (counts) counts->view_resolve_pixels += Bytes(to - from) * 64;
        e->dispatch(c.pipelines[lists ? U(ListedResolve) : 3u], &push, sizeof push,
                    (threads == Threads::Pixels ? 1 : 8) * std::min(count, abi::kTilesPerRow),
                    (count + abi::kTilesPerRow - 1) / abi::kTilesPerRow);
        e->end();
        return;
      }
      if (counts && !none) counts->view_resolve_pixels += Bytes(x1 - x0) * 8 * (y1 - y0);
      if (threads == Threads::Pixels && !limited) push.width = std::min(8 * x1, c.width) | y1 << 16;
      const U pipeline = lists ? U(limited ? LimitedResolve : ResolveLists) : (limited ? 2u : 1u);
      e->dispatch(c.pipelines[pipeline], &push, sizeof push,
                  std::min(x1 - x0, limit), std::min((y1 - y0 + high - 1) / high, limit));
    }
    e->end();
    return;
  }
  if (counts && opaque) {
    counts->view_raster_pixels += Bytes(r.width) * r.height;
    counts->restricted_views += restricted;
  }
  // Width zero means *whole* to the GPU layer. Keep the clears and
  // guarded counters, but submit no geometry for an empty grant.
  const U step = c.nodes.front()->params[2].u;
  if (build) {
    if (!draw_glass(c, *e, c.pipelines[BuildMesh], c.pipelines[BuildCards], f, step, U(c.sizes.slots[Nodes] / 4), empty)) return;
  } else if (!empty) {
    abi::Raster push{};
    push.step = addr(0);
    push.draws = addr(1);
    if (ids_on) push.heads = id_bits();
    if (!draw_meshes(c, *e, c.pipelines[OpaqueMesh], push, f, v.opaque, kOpaqueUses, step)) return;
  }
  e->end();
}

}  // namespace

namespace raster_step {

std::vector<SlotTemplate> slots() {
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  // Ordinary memory for the depth on Apple too, though nothing stores it: a tile GPU whose geometry outgrows its
  // buffer ends the pass part-way and loads the targets again, which a memoryless one cannot do (the command fails).
  return {{"step", Bytes, Stream}, {"draws", Bytes, Stream},
          {"color", Texture, Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled, 4},
          {"depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget, 4}};
}

PassTemplate pass(gpu::DeviceClass c, const NodeShape& view) {
  constexpr U vf = gpu::kStageVertex | gpu::kStageFragment;
  PassTemplate p{"opaque", Render, 0, Axis::None,
                 {{SlotRef::own(0), Read, vf}, {SlotRef::own(1), Read, vf},
                  {SlotRef::own(kColor), Write, gpu::kStageColorTarget}, {SlotRef::own(3), Write, gpu::kStageDepthTarget}}, {}, {}};
  p.cost = raster_cost(c == gpu::DeviceClass::AppleTile, "opaque");
  use_surfaces(p, view);
  return p;
}

gpu::RenderPipelineDesc pipeline(std::string label) {
  gpu::RenderPipelineDesc p;
  p.module = shaders::view_opaque();
  p.vertex = "vsMesh";
  p.fragment = "fsOpaque";
  p.label = std::move(label);
  p.samples = 4;
  p.depth = gpu::Format::Depth32Float;
  p.depthCompare = gpu::CompareOp::GreaterEqual;
  p.depthWrite = true;
  p.colors = {{gpu::Format::RGBA16Float}};
  return p;
}

gpu::RenderPipelineDesc coded_pipeline(std::string label) {
  auto p = pipeline(std::move(label));
  p.module = shaders::view_coded();
  return p;
}

bool fits(const FitContext& c) {
  const FrameData* data;
  try {
    data = &frame(c.frame);
  } catch (const std::invalid_argument&) {
    // The general member diagnoses bad input if this is not a cache hit.
    return c.within("missing or mismatched view", 1, 0);
  }
  // These are exactly the two draw ranges of Build, common to all steps.
  const auto& v = data->view3d;
  return c.within("translucent draws and card glyphs", v.translucent.size() + v.glyphs.size(), 0);
}

std::vector<Count> counts(const void* context, U width, U height) {
  const auto& f = frame(context);
  return {{"pixels", Bytes(width) * height, width}, {"opaque", triangles(f, f.view3d.opaque), std::nullopt}};
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const auto& f = frame(c.frame);
    s.error = mismatch(c, f);
    s.slots = {sizeof(StepUniforms), f.view3d.record_count * sizeof(DrawRecord), 0, 0};
  } catch (const std::invalid_argument& error) {
    s.error = error.what();
  }
  return s;
}

void upload(const CpuContext& c) {
  const auto& f = frame(c.frame);
  upload(c.frame, c.nodes.front()->params[2].u, {f.width, f.height, 0}, c.stream[0], c.stream[1]);
}

void upload(const void* context, U k, const Target& t, std::span<std::byte> uniforms, std::span<std::byte> to) {
  const auto& f = frame(context);
  const auto& v = f.view3d;
  auto step = v.steps[k];
  step.size[0] = t.width;
  step.size[1] = t.height;
  std::memcpy(uniforms.data(), &step, sizeof step);
  const auto records = std::as_bytes(std::span(v.records).subspan(std::size_t(k) * v.record_count, v.record_count));
  if (!records.empty()) std::memcpy(to.data(), records.data(), records.size());
  if (t.width != f.width || t.height != f.height) {
    // The viewport is the target's: the frame's box in it, `margin` px in from the upper left.
    const float across = float(double(f.width) / t.width), down = float(double(f.height) / t.height);
    const float right = float(double(f.width + 2 * t.margin) / t.width - 1), up = float(1 - double(f.height + 2 * t.margin) / t.height);
    for (std::size_t i = 0; i < v.record_count; ++i) {
      float mvp[16];
      std::byte* at = to.data() + i * sizeof(DrawRecord) + offsetof(DrawRecord, mvp);
      std::memcpy(mvp, &v.records[std::size_t(k) * v.record_count + i].mvp, sizeof mvp);
      if (i < v.draw_count) {
        for (int c = 0; c < 4; ++c) mvp[c * 4] = mvp[c * 4] * across + mvp[c * 4 + 3] * right, mvp[c * 4 + 1] = mvp[c * 4 + 1] * down + mvp[c * 4 + 3] * up;
      } else {
        // A card's depth plane or a glyph's map, given at offsets in px from the pixel that this word names (card.cpp).
        mvp[10] = std::bit_cast<float>(std::bit_cast<U>(mvp[10]) + (t.margin | t.margin << 16));
      }
      std::memcpy(at, mvp, sizeof mvp);
    }
  }
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += sizeof step + records.size();
}

static void draw(RecordContext& c, gpu::Pipeline* pipeline, U k, bool keep_depth, const gpu::RenderArea& area) {
  const auto& f = frame(c.frame);
  gpu::Attachment targets[] = {{.use = 2}, {.use = 3, .store = keep_depth}};
  std::ranges::copy(std::span(f.view3d.steps[k].background).first(3), targets[0].clear);
  auto* e = c.list.render(c.pass, targets, area);
  if (!e) return;
  if (auto* counts = regions::CounterScope::current())
    counts->view_raster_pixels += area.width ? Bytes(area.width) * area.height : Bytes(c.width) * c.height;
  abi::Raster push{};
  push.step = e->address(c.uses[0][0]);
  push.draws = e->address(c.uses[1][0]);
  if (draw_meshes(c, *e, pipeline, push, f, f.view3d.opaque, kStepUses, k)) e->end();
}

void record(RecordContext& c, gpu::Pipeline* pipeline) { draw(c, pipeline, c.nodes.front()->params[2].u, false, {}); }

void record(RecordContext& c, gpu::Pipeline* pipeline, U step, const Target& t) {
  const U width = c.width + 2 * t.margin, height = c.height + 2 * t.margin;
  draw(c, pipeline, step, true, width == t.width && height == t.height ? gpu::RenderArea{} : gpu::RenderArea{0, 0, width, height});
}

}  // namespace raster_step

// Opaque writes the targets that are later read per sample; build uses a
// separate depth-only extent. sampleDepthAt assumes the standard pattern.
static std::vector<graph::Need> raster_needs(bool draw_target) {
  std::vector<graph::Need> needs{
      {"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
      {"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }},
      {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }}};
  if (draw_target) needs.push_back({"4x sampled R32Uint", [](const auto& f) { return (f.msaa.sampledTargetR32Uint & 4) != 0; }});
  needs.push_back({"4x sampled Depth32Float", [](const auto& f) { return (f.msaa.sampledTargetDepth32Float & 4) != 0; }});
  needs.push_back({"standard sample locations at 4x", [](const auto& f) { return f.msaa.standardSampleLocations; }});
  return needs;
}

// The fill of meshes and of cards: no target, each fragment under a depth attachment that only sets the extent.
static std::array<gpu::RenderPipelineDesc, 2> fill_pipelines(const std::string& label, bool metal,
                                                             std::shared_ptr<const gpu::ShaderModule> meshes,
                                                             std::shared_ptr<const gpu::ShaderModule> cards) {
  std::array<gpu::RenderPipelineDesc, 2> out;
  for (const bool card : {false, true}) {
    auto p = raster_step::pipeline("");
    p.colors.clear();
    p.depthCompare = gpu::CompareOp::Always;
    p.depthWrite = false;
    p.module = card ? cards : meshes;
    p.vertex = card ? "vsCard" : "vsMesh";
    p.fragment = std::string(card ? "fsCardBuild" : "fsBuild") + (metal ? "Gated" : "");
    p.label = label + p.fragment;
    out[card] = std::move(p);
  }
  return out;
}

// Its groups take four tickets where it sorts in parallel (tail_fours.slang), which the arguments must know.
static gpu::ComputePipelineDesc arguments_pipeline(TailSort sort) {
  return {shaders::tail_args(), sort == TailSort::Parallel ? "csFoursArgs" : "csTailArgs", "view3d.arguments"};
}

static gpu::ComputePipelineDesc tail32_pipeline(TailSort sort) {
  if (sort == TailSort::Parallel) return {shaders::view_tail_parallel32(), "csTail", "view3d.tail.parallel32"};
  return {shaders::view_tail_32(), "csTail", "view3d.tail0"};
}

namespace glass_step {
namespace {

enum Pass : U { Clear, Open, Fill, Pixels, Pages, Folds, Copy };
enum Pipeline : U { FillMeshes, FillCards, CsPixels, CsArguments, CsFolds };  // four classes', then the short lists'

}  // namespace

std::vector<SlotTemplate> shared_slots() {
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  std::vector<SlotTemplate> out{{"glass.glyphs", Bytes, Stream}, {"glass.curves", Bytes, Stream}, {"glass.words", Bytes, Stream},
                                {"glass.opening", Bytes, Stream}, {"glass.heads"}, {"glass.nodes"}, {"glass.arguments"}};
  out[Heads].lifetime_local = out[Nodes].lifetime_local = true;  // as plan() says of the stored view's
  return out;
}

std::vector<SlotTemplate> own_slots(gpu::DeviceClass cls) {
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  const U extent = gpu::kTexDepthTarget | (cls == gpu::DeviceClass::AppleTile ? U(gpu::kTexTransient) : 0u);
  constexpr U stored = gpu::kTexSampled | gpu::kTexStorage;
  return {{"glass.pools"}, {"glass.report", Bytes, Readback},
          {"glass.extent", Texture, Scratch, gpu::Format::Depth32Float, extent, 4},
          {"glass.light", Texture, Scratch, gpu::Format::RGBA16Float, stored}, {"glass.display", Texture, Scratch, gpu::Format::RGBA16Float, stored},
          {"glass.draw", Texture, Scratch, gpu::Format::R32Uint, stored}, {"glass.near", Texture, Scratch, gpu::Format::R32Float, stored}};
}

std::vector<PassTemplate> passes(gpu::DeviceClass cls, const NodeShape& view, const Slots& at) {
  const bool apple = cls == gpu::DeviceClass::AppleTile;
  constexpr U vf = gpu::kStageVertex | gpu::kStageFragment, fr = gpu::kStageFragment, cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const auto use = [](U s, gpu::Access a, U stage) { return UseTemplate{SlotRef::own(s), a, stage}; };
  const auto shared = [&](Shared s, gpu::Access a, U stage) { return use(at.shared + s, a, stage); };
  const auto own = [&](Own s, gpu::Access a, U stage) { return use(at.own + s, a, stage); };
  std::vector<PassTemplate> out{
      {"glass.clear", gpu::PassKind::Fill, 0, Axis::None, {shared(Heads, Write, copy)}, {}, {}},
      {"glass.open", gpu::PassKind::Copy, 0, Axis::None, {shared(Opening, Read, copy), own(Counters, Write, copy)}, {}, {}},
      {"glass.fill", Render, 0, Axis::None,
       {use(at.step, Read, vf), use(at.records, Read, vf), shared(Glyphs, Read, vf), shared(Curves, Read, fr), shared(Words, Read, fr),
        use(at.depth, Read, fr), use(at.color, Read, fr), shared(Heads, ReadWrite, fr), own(Counters, ReadWrite, fr), shared(Nodes, Write, fr),
        own(Extent, Write, gpu::kStageDepthTarget)}, {}, {}},
      {"glass.pixels", Compute, 0, Axis::None,
       {use(at.step, Read, cs), use(at.records, Read, cs), shared(Heads, ReadWrite, cs), shared(Nodes, Read, cs), own(Counters, ReadWrite, cs),
        own(Light, Write, cs), own(Display, Write, cs), own(Draw, Write, cs), own(Near, Write, cs)}, {}, {}},
      {"glass.pages", Compute, 0, Axis::None, {own(Counters, Read, cs), shared(Arguments, Write, cs)}, {}, {}},
      {"glass.folds", Compute, 0, Axis::Band, {}, {}, {}},
      {"glass.report", gpu::PassKind::Copy, 0, Axis::None, {own(Counters, Read, copy), own(Judged, Write, copy)}, {}, {}}};
  use_surfaces(out[Fill], view);
  // A page writes its lists' pixels alone.
  auto& folds = out[Folds].uses = out[Pixels].uses;
  for (std::size_t i = 5; i < folds.size(); ++i) folds[i].access = ReadWrite;
  folds.push_back(shared(Arguments, Read, gpu::kStageIndirect));
  // The stored view's prices (plan()).
  using Price = Cost::Fs;
  const auto fixed = Price::fs(1'000 * tail::rates(apple).fixed);
  out[Fill].cost = raster_cost(apple, "transparent");
  out[Pixels].cut = CutAxis{"rows", 1, std::nullopt};
  out[Pixels].cost = Cost{fixed, {}, {{"pixels", Price::fs(pixel_fs(apple))}}};
  out[Pages].cut = CutAxis{"pages", 1, std::nullopt};
  out[Pages].cost = Cost{apple ? Price::fs(16'000'000'000ull) : fixed, Price::fs(pixel_fs(apple)), {}};
  out[Folds].cost = Cost{fixed, {}, {{"peak page work ps", Price::fs(1'000)}}};
  return out;
}

JudgedPoint judged(std::span<const Slots> views) {
  JudgedPoint out{"glass pools", {}};
  for (const Slots& v : views) out.readbacks.push_back(v.own + Judged);
  return out;
}

std::vector<std::string> capacities() { return {"nodes", "tail32", "tail128", "tail512", "tail4096", "lists"}; }

std::vector<Need> needs() { return raster_needs(false); }

std::vector<std::shared_ptr<const gpu::ShaderModule>> modules(gpu::DeviceClass cls) {
  const bool metal = cls == gpu::DeviceClass::AppleTile;
  return {metal ? shaders::view_glass_build_metal() : shaders::view_glass_build(),
          metal ? shaders::view_glass_card_build_metal() : shaders::view_glass_card_build(), shaders::view_glass_shallow(), shaders::tail_args(),
          device_tail_sort(cls) == TailSort::Parallel ? shaders::view_glass_tail_parallel32() : shaders::view_glass_tail_32(),
          shaders::view_glass_tail_128(), shaders::view_glass_tail_512(), shaders::view_glass_tail_4096()};
}

std::vector<std::variant<gpu::ComputePipelineDesc, gpu::RenderPipelineDesc>> pipelines(gpu::DeviceClass cls) {
  const auto m = modules(cls);
  std::vector<std::variant<gpu::ComputePipelineDesc, gpu::RenderPipelineDesc>> out;
  for (auto& fill : fill_pipelines("glass.", cls == gpu::DeviceClass::AppleTile, m[0], m[1])) out.emplace_back(std::move(fill));
  out.emplace_back(gpu::ComputePipelineDesc{m[2], "csPixels", "glass.pixels"});
  out.emplace_back(arguments_pipeline(device_tail_sort(cls)));
  for (U k = 0; k < 4; ++k) out.emplace_back(gpu::ComputePipelineDesc{m[4 + k], "csTail", "glass.tail" + std::to_string(k)});
  out.emplace_back(gpu::ComputePipelineDesc{m[2], "csLists", "glass.lists"});
  return out;
}

bool any(const void* context) {
  const auto& v = frame(context).view3d;
  return !v.translucent.empty() || !v.glyphs.empty();
}

bool display(const void* context) {
  const auto& v = frame(context).view3d;
  const auto linear = [&](U draw) { return (v.records[draw].meta[0] & kFlagDisplay) != 0; };
  return std::ranges::any_of(v.translucent, linear) || std::ranges::any_of(v.cards, linear, &PreparedView::Card::draw);
}

void sizes(const SizeContext& c, gpu::DeviceClass cls, std::span<const Slots> views, const raster_step::Target& t, U first, graph::Sizes& s) {
  if (!s.error.empty()) return;
  const FrameData* data;
  try {
    data = &frame(c.frame);
  } catch (const std::invalid_argument& error) {
    s.error = error.what();
    return;
  }
  const auto& v = data->view3d;
  const U width = c.width + 2 * t.margin, height = c.height + 2 * t.margin;
  if (width > t.width || height > t.height || t.width > 65535 || t.height > 65535) {
    s.error = "the glass of a view larger than its target";
    return;
  }
  const Pools pools = list_pools(c, cls == gpu::DeviceClass::AppleTile, Bytes(t.width) * t.height, glass_roles(first), *data, s);
  if (!s.error.empty()) return;
  if ((width + 7) / 8 > pools.limit || (height + 7) / 8 > pools.limit) {
    s.error = "the glass of a view of more groups than one dispatch takes";
    return;
  }
  s.counts.insert(s.counts.end(), {{"rows", height, 1}, {"group limit", pools.limit, std::nullopt}});
  const bool linear = display(c.frame);
  for (const Slots& at : views) {
    const auto bytes = [&](Shared slot, Bytes n) { s.slots.at(at.shared + slot) = n; };
    bytes(Glyphs, v.glyphs.size() * sizeof(CardGlyph));
    bytes(Curves, v.curves.size() * sizeof(float));
    bytes(Words, v.words.size() * sizeof(U));
    bytes(Opening, sizeof(Report));
    bytes(Heads, pools.cells * 8);
    bytes(Nodes, pools.nodes * 32);
    bytes(Arguments, Bytes(s.bands) * 12);
    s.slots.at(at.own + Counters) = s.slots.at(at.own + Judged) = sizeof(Report);
    for (const Own slot : {Extent, Light, Display, Draw, Near}) s.extents.at(at.own + slot) = {t.width, t.height};
    if (!linear) s.extents.at(at.own + Display) = {1, 1};
  }
  if (c.slot_bytes_limit && std::max(pools.cells * 8, pools.nodes * 32) > c.slot_bytes_limit)
    s.error = "the glass of a view exceeds the contiguous byte limit";
}

void upload(const CpuContext& c, const Slots& at) {
  const auto& v = frame(c.frame).view3d;
  std::uint64_t written = 0;
  const auto put = [&](Shared slot, auto data) {
    if (data.empty()) return;
    std::memcpy(c.stream[at.shared + slot].data(), data.data(), data.size_bytes());
    written += data.size_bytes();
  };
  const Report opening = opening_report(c.sizes, U(c.sizes.slots[at.shared + Nodes] / 4), 16);  // no sample is stored
  put(Opening, std::span(&opening, 1));
  put(Glyphs, std::span(v.glyphs));
  put(Curves, std::span(v.curves));
  put(Words, std::span(v.words));
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += written;
}

void record(RecordContext& c, U pass, U first, U step, const raster_step::Target& t, const Slots& at) {
  const U width = c.width + 2 * t.margin, height = c.height + 2 * t.margin;
  switch (Pass(pass)) {
    case Clear: c.list.fill(c.pass, 0, c.sizes.slots[at.shared + Heads], 0); return;
    case Open:
    case Copy: c.list.copy(c.pass, 0, 0, sizeof(Report)); return;
    case Fill: {
      const gpu::Attachment extent{.use = 10, .discard = true, .store = false};
      const bool whole = width == t.width && height == t.height;
      auto* e = c.list.render(c.pass, {&extent, 1}, whole ? gpu::RenderArea{} : gpu::RenderArea{0, 0, width, height});
      if (e && draw_glass(c, *e, c.pipelines[first + FillMeshes], c.pipelines[first + FillCards], frame(c.frame), step,
                          U(c.sizes.slots[at.shared + Nodes] / 4), false)) e->end();
      return;
    }
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  if (pass == Pages) {
    write_arguments(c, *e, c.pipelines[first + CsArguments], group_limit(c.sizes), false);
    e->end();
    return;
  }
  const auto q = pages(c.sizes);
  const auto addr = [&](U i) { return e->address(c.uses[i][0]); };
  const auto tex = [&](U i) { return e->handle(c.uses[i][0]); };
  abi::Resolve push{};
  push.step = addr(0);
  push.draws = addr(1);
  push.heads = addr(2);
  push.nodes = addr(3);
  push.report = addr(4) + offsetof(Report, samples);
  push.store = display(c.frame);  // resolve_glass.slang: whether `ow` is written
  push.s = tex(5);
  push.ow = push.store ? tex(6) : 0;
  push.entity = tex(7);
  push.depth = tex(8);
  if (pass == Pixels) {
    take_queues(*e, 4, q);
    const U y0 = U(c.chunk.begin), y1 = U(c.chunk.end);
    push.first_row = y0;
    push.width = width | y1 << 16;
    e->dispatch(c.pipelines[first + CsPixels], &push, sizeof push, (width + 7) / 8, (y1 - y0 + 7) / 8);
  } else {
    const auto page = q.page(c.repetition);
    push.first_row = page.count;
    push.width = page.count ? U(tail::scratch_words(Bytes(t.width) * t.height) + 2 * page.first) : 0;
    e->dispatchIndirect(c.pipelines[first + CsFolds + page.bucket], &push, sizeof push, c.uses.back().front(), Bytes(c.repetition) * 12);
  }
  e->end();
}

void judge(Judgement& j, gpu::DeviceClass cls, U first, std::span<const std::span<const std::byte>> words) {
  for (const auto& report : words) judge_report(j, false, cls == gpu::DeviceClass::AppleTile, glass_roles(first), report);
}

}  // namespace glass_step

static void register_variant(graph::Registry& r, gpu::DeviceClass cls, ViewStorage storage, CountLinks counts,
                             TileResolve tiles) {
  const bool metal = cls == gpu::DeviceClass::AppleTile;
  // Only a recyclable view is granted less than the whole of itself.
  if (storage != ViewStorage::Recyclable || (metal && tiles == TileResolve::PerFrame)) tiles = TileResolve::Never;
  graph::Implementation i;
  i.kind = "engine.view3d";
  i.id = view_implementation(cls, counts);
  i.classes = {cls};
  i.needs = raster_needs(true);
  exprnodes::ensure_streams_form(r);
  i.forms = {graph::kY10, graph::kIds, {std::vector<std::string>{exprnodes::kForm}}};
  const auto tail32 = tail32_pipeline(device_tail_sort(cls));
  auto& x = i.exec;
  x.modules = {shaders::view_opaque(), metal ? shaders::view_count_build_metal() : shaders::view_count_build(),
               metal ? shaders::view_count_card_build_metal() : shaders::view_count_card_build(), shaders::view_shallow(),
               shaders::tail_args(), tail32.module, shaders::view_tail_128(),
               shaders::view_tail_512(), shaders::view_tail_4096()};
  const bool requested = counts == CountLinks::Requested;
  if (requested) {
    x.modules[1] = metal ? shaders::view_requested_build_metal() : shaders::view_requested_build();
    x.modules[2] = metal ? shaders::view_requested_card_build_metal() : shaders::view_requested_card_build();
  }
  auto p = raster_step::pipeline("view3d.opaque");
  p.colors.push_back({gpu::Format::R32Uint});
  x.pipelines.push_back(p);
  for (auto& fill : fill_pipelines("view3d.", metal, x.modules[1], x.modules[2])) x.pipelines.push_back(std::move(fill));
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], "csPixels", "view3d.resolve"});
  x.pipelines.push_back(arguments_pipeline(device_tail_sort(cls)));
  x.pipelines.push_back(tail32);
  for (U k = 1; k < 4; ++k)
    x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[5 + k], "csTail", "view3d.tail" + std::to_string(k)});
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], "csLists", "view3d.lists"});
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], "csPixelsLimited", "view3d.resolve.limited"});
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], "csTilePixels", "view3d.resolve.tiles"});
  std::string error;
  auto add = [&](Implementation member, bool lists) {
    auto& exec = member.exec;
    exec.plan = [storage, lists](std::span<const NodeShape> nodes, const PlanContext& pc) {
      auto f = plan(nodes, pc, lists);
      // The edge bump header is separate; only this view indexes its records.
      f.recyclable = storage == ViewStorage::Recyclable;
      return f;
    };
    exec.outputs = [lists](const SizeContext& c) {
      return std::vector<std::vector<Bytes>>{{0, 0, 0, 0, edge_records(c, lists) * 64}, {0}};
    };
    exec.sizes = [metal, lists, tiles](const SizeContext& c) { return sizes(c, metal, lists, tiles); };
    exec.cpu = [lists, tiles](const CpuContext& c) { prepare_step(c, lists, tiles); };
    const auto threads = threads_of(metal, lists);
    exec.record = [requested, lists, tiles, threads](RecordContext& c) { record(c, requested, lists, tiles, threads); };
    if (lists) {
      exec.judge = [requested, metal](U, std::span<const std::span<const std::byte>> words) {
        return judge_pools(requested, metal, words);
      };
    } else {
      member.group = member.id;
      member.id += ".opaque";
      exec.fits = opaque_fits;
      exec.judge = judge_samples;
      const auto resolve = shaders::view_opaque_resolve();
      exec.modules = {x.modules[0], resolve};
      exec.pipelines = {x.pipelines[OpaqueMesh],
          gpu::ComputePipelineDesc{resolve, threads == Threads::Pixels ? "csPixels" : "csResolve", "view3d.resolve.opaque"},
          gpu::ComputePipelineDesc{resolve, threads == Threads::Pixels ? "csPixelsLimited" : "csLimited", "view3d.resolve.opaque.limited"},
          gpu::ComputePipelineDesc{resolve, threads == Threads::Pixels ? "csTilePixels" : "csTiles", "view3d.resolve.opaque.tiles"}};
    }
    if (!lists && kIds && !metal) {
      const auto shade = shaders::view_shade(), draw = shaders::view_ids(), table = shaders::table();
      exec.modules = {x.modules[0], draw, shade, table};
      auto p = raster_step::pipeline("view3d.ids");
      p.module = draw, p.vertex = "vsId", p.fragment = "fsId", p.colors = {{gpu::Format::R32Uint}};
      exec.pipelines = {p, gpu::ComputePipelineDesc{shade, "csPixels", "shade"}, gpu::ComputePipelineDesc{shade, "csPixelsLimited", "shade.limited"},
                        gpu::ComputePipelineDesc{shade, "csTilePixels", "shade.tiles"}, gpu::ComputePipelineDesc{table, "csTable", "table"}, x.pipelines[OpaqueMesh]};
    }
    if (!r.add_implementation(std::move(member), &error)) throw std::logic_error(error);
  };
  add(i, false);
  add(i, true);
  if (!r.prefer(i.kind, cls, {i.id}, &error)) throw std::logic_error(error);
}

void register_view3d(graph::Registry& r, ViewStorage storage, CountLinks counts, TileResolve tiles) {
  register_variant(r, gpu::DeviceClass::VulkanCore, storage, counts, tiles);
  register_variant(r, gpu::DeviceClass::AppleTile, storage, counts, tiles);
}

void register_other_tail32(graph::Registry& r, CountLinks counts) {
  for (auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) {
    const auto* own = r.implementation("engine.view3d", view_implementation(cls, counts));
    if (!own) throw std::logic_error("the other tail sort needs the matching view3d lists");
    auto member = *own;
    const auto sort = device_tail_sort(cls) == TailSort::Parallel ? TailSort::Serial : TailSort::Parallel;
    member.group = own->group_id();
    member.id = tail_implementation(cls, counts, sort);
    auto& pipeline = std::get<gpu::ComputePipelineDesc>(member.exec.pipelines.at(FirstTail));
    auto& modules = member.exec.modules;
    const auto it = std::ranges::find(modules, pipeline.module);
    if (it == modules.end()) throw std::logic_error("missing view3d tail module");
    pipeline = tail32_pipeline(sort);
    member.exec.pipelines.at(MakeArguments) = arguments_pipeline(sort);
    *it = pipeline.module;
    std::string error;
    if (!r.add_implementation(std::move(member), &error)) throw std::logic_error(error);
  }
}

}  // namespace palladion::render::view3d
