#include "palladion/render/view3d/view.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <stdexcept>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/regions/worker.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/shaders/pld_view3d_exact_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "pool_bounds.h"

#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/shaders/pld_loop_fused_shaders.h"

namespace palladion::render::view3d {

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
  for (const auto& hash : view3d.meshes) meshes_.push_back(acquire_mesh(store, hash, resources));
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

// A single copy initializes node, sample and ticket counters. All six
// are judged together, only after the final indirect dispatch.
struct Report {
  gpu::BumpCounterWords nodes, samples;
  U layers, truncated;
  std::array<gpu::BumpCounterWords, 4> queues;
};
static_assert(sizeof(Report) == 104 && offsetof(Report, queues) == 40);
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
  U stride, padding[3];
};
static_assert(gpu::kBumpInFlight < UINT32_MAX - 4097u);
using ArgsBlock = shaders::push::tail_args::gArgs;
static_assert(sizeof(TailArgs) == ArgsBlock::size && offsetof(TailArgs, queues) == ArgsBlock::offset::queues);
static_assert(offsetof(TailArgs, stride) == ArgsBlock::offset::stride);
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

// Prototype switches: 1 the raster read by the output's pass, 2 cull in fixed function, 4 a fragment entry for the light count.
U trial() {
  static const U bits = [] { const char* e = std::getenv("PLD_ONESTEP"); return e ? U(std::atoi(e)) : 0u; }();
  return bits;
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
  // Provisional envelopes, not measured kernel rates. W-3d at 4K, eight
  // steps (motion findings, full redraw): mini ~152 ms for all Step3D,
  // L4 ~34 ms for the resolve alone, i.e. 2.29 / 0.51 ns per step-pixel.
  // Round up for the fixed pixel work and charge a list walk separately.
  // The mini reference uses tiles, not this compute implementation: check
  // both slopes with native timestamps before tuning the dispatch bound.
  using Price = Cost::Fs;
  const auto fixed = Price::fs(1'000 * tail::rates(apple).fixed);
  const U pixel = apple ? 2'400'000 : 600'000;
  const U visit = apple ? 3'000'000 : 600'000;
  auto& resolve = f.passes[Resolve];
  resolve.cut = CutAxis{"rows", 1, std::nullopt};
  resolve.cost = Cost{fixed, {}, {{"pixels", Price::fs(lists ? pixel + 8 * visit : pixel)}}};
  f.passes[Arguments].cut = CutAxis{"pages", 1, std::nullopt};
  // Provisional: the M2 Pro 4K × 64 pressure run (984a28be2) took
  // 9.959 us for 22 pages, above the generic dispatch overhead.
  f.passes[Arguments].cost = Cost{apple ? Price::fs(16'000'000'000ull) : fixed, Price::fs(pixel), {}};
  // The reservation already priced a page in ps. Convert only its coefficient.
  f.passes[Tail].cost = Cost{fixed, {}, {{"peak page work ps", Price::fs(1'000)}}};
  // Raster is reported, never divided. Charge the same pixel envelope
  // plus the rounded whole Step3D per triangle (~1M triangles per step).
  const auto triangle = Price::fs(apple ? 20'000'000 : 9'000'000);
  f.passes[Opaque].cost = Cost{fixed, {}, {{"pixels", Price::fs(pixel)}, {"opaque", triangle}}};
  f.passes[Build].cost = Cost{fixed, {}, {{"pixels", Price::fs(pixel)}, {"transparent", triangle}}};
  f.judged = {{"view pools", {Slot::Readback}}};
  if (lists) {
    f.capacities = {"nodes", "edges", "tail32", "tail128", "tail512", "tail4096"};
  } else {
    f.capacities = {"edges"};
    f.slots.resize(RasterExtent);
    // Remove the two list bindings; every other operand stays in order.
    resolve.uses.erase(resolve.uses.begin() + 2, resolve.uses.begin() + 4);
    if (trial() & 32) std::erase_if(resolve.uses, [&](const auto& u) { return u.slot == SlotRef::own(Depth); });
    if (trial() & 64) {
      auto drawn = [&](const auto& u) { return u.slot == SlotRef::own(DrawId); };
      std::erase_if(resolve.uses, drawn), std::erase_if(f.passes[Opaque].uses, drawn);
    }
    std::vector<PassTemplate> selected;
    for (auto index : opaque_passes) selected.push_back(std::move(f.passes[index]));
    f.passes = std::move(selected);
  }
  return f;
}

// One edge record at most per pixel. The graph may ask for the layout
// before there is any view work; no CPU preparation or resident read here.
Bytes edge_records(const SizeContext& c, bool lists) {
  const Bytes pixels = Bytes(c.width) * c.height;
  return std::min(pixels, c.learned[lists ? 1 : 0].value_or(std::max<Bytes>(1, pixels / 16)));
}

// The first four counts are the queue extents: total tickets, maximum
// tickets in any of that class's bands. They also key the Stream headers.
tail::Reservation pages(const Sizes& s) {
  tail::Reservation r;
  for (U k = 0; k < 4; ++k) {
    r.tickets[k] = U(s.counts.at(k).total);
    r.quantum[k] = U(*s.counts.at(k).worst);
  }
  return r;
}

// Store the resolved group bound beside the queue quanta: both CPU
// upload and recording must see the same value on every replay.
U group_limit(const Sizes& s) { return U(s.counts.back().total); }

Bytes triangles(const FrameData& f, std::span<const U> draws) {
  Bytes n = 0;
  for (auto draw : draws) n += f.mesh(draw).index_count / 3;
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
  const FrameData* data;
  try {
    data = &frame(c.frame);
  } catch (const std::invalid_argument&) {
    // The general member diagnoses bad input if this is not a cache hit.
    return c.within("missing or mismatched view", 1, 0);
  }
  // These are exactly the two draw ranges of Build, common to all steps.
  const auto& v = data->view3d;
  if (!c.within("translucent draws and card glyphs", v.translucent.size() + v.glyphs.size(), 0)) return false;
  if (!c.hard_ceiling_ps) return true;
  const Count counts[]{{"rows", c.height, 1}, {"pixels", Bytes(c.width) * c.height, c.width},
                       {"opaque", triangles(*data, v.opaque), std::nullopt}};
  return c.within(counts);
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
  const auto& p = c.nodes.front()->params;
  if (p[0].hash != f.source->view->hash ||
      p[1].hash != f.source->scene3->hash || p[2].u >= v.steps3d ||
      f.width != c.width || f.height != c.height) {
    s.error = "view does not match the prepared description, step or preset";
    return s;
  }
  const Bytes pixels = Bytes(c.width) * c.height;
  const Bytes edges = edge_records(c, lists);
  // Capacities are in records at the graph boundary and words at the GPU boundary.
  auto fits = [](Bytes count, U words) {
    return count && count <= (UINT32_MAX - gpu::kBumpInFlight * words) / words;
  };
  const Bytes nodes = lists ? c.learned[0].value_or(pixels) : 0;
  if (lists && nodes == kUnmeetableDemand) {
    s.error = "transparency list exceeded its walk limit";
    return s;
  }
  // The resolve packs its dispatch's origin into 16 bits a side.
  if (!pixels || c.width > 65535 || c.height > 65535 || (lists && (pixels > UINT32_MAX / 2 || !fits(nodes, 8))) ||
      !fits(edges, 16)) {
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
  if (!lists) {
    finish(PoolLimits{pixels, c.slot_bytes_limit, c.dispatch_bound_ps, c.dispatch_limit, apple}.groups());
    return s;
  }
  const auto cost = tail::rates(apple);
  const auto limits = PoolLimits::for_view(c, apple);
  const U limit = limits.groups();
  // Start with at most one page per class. Learn actual ticket demands,
  // never a multiple of a different frame's node pool high-water mark.
  tail::Counts requested{};
  for (U k = 0; k < 4; ++k) {
    const Bytes demand = c.learned[2 + k].value_or(0);
    const U initial = tail::initial(cost, c.dispatch_bound_ps, limit, pixels, k);
    requested[k] = U(std::min(pixels, demand && demand != kUnmeetableDemand ? demand : initial));
  }
  const Bytes scratch = tail::scratch_words(pixels);
  const auto q = limits.pages(requested);
  Bytes cells = scratch / 2;
  for (U k = 0; k < 4; ++k) {
    if (q.tickets[k] && !fits(q.tickets[k], 2)) {
      s.error = "tail queue exceeds guarded pool addressing";
      return s;
    }
    cells += q.tickets[k];
    s.counts.push_back({c.fragment.capacities[2 + k], q.tickets[k], q.quantum[k]});
  }
  if (cells > UINT32_MAX / 2 || q.bands() > UINT32_MAX / 3) {
    s.error = "tail queue or argument offset exceeds word addressing";
    return s;
  }
  s.bands = q.bands();
  s.counts.insert(s.counts.end(), {{"pages", s.bands, 1},
              {"peak page work ps", std::max<Bytes>(1, q.max_ps - cost.fixed), std::nullopt},
              {"transparent", triangles(f, v.translucent) + 2 * v.glyphs.size(), std::nullopt}});
  s.slots.insert(s.slots.end(), {0, cells * 8, nodes * 32, Bytes(s.bands) * 12});
  finish(limit);
  return s;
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
    Report report{{0, U(c.sizes.slots[Nodes] / 4)}, samples.samples, 0, 0, {}};
    const auto q = pages(c.sizes);
    for (U i = 0; i < 4; ++i) report.queues[i].capacity = 2 * q.tickets[i];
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

Judgement judge_pools(bool requested, bool apple, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  Report r{};
  if (!words.empty() && words[0].size() >= sizeof r) std::memcpy(&r, words[0].data(), sizeof r);
  if (r.truncated || !r.nodes.capacity || !r.samples.capacity) {
    // Not recoverable by growing a pool. Refuse before any output escapes,
    // and name the terminal failure at the retry's size check.
    j.overflowed(0, kUnmeetableDemand);
    return j;
  }
  constexpr auto form = gpu::BumpForm::Guarded;
  if (r.nodes.overflowed(form)) j.overflowed(0, r.nodes.demand(form) / 8);
  // A partial list can introduce or remove sample differences in either
  // counting mode. Its edge demand is not a lower bound for a retry.
  if (!r.nodes.overflowed(form) && r.samples.overflowed(form))
    j.overflowed(1, r.samples.demand(form) / 16);
  // Only a request-counting raster knows the final classes on an
  // incomplete fill. A granted-only fill can misclassify any pixel.
  if (!requested && r.nodes.overflowed(form)) return j;
  for (U i = 0; i < 4; ++i) {
    const auto& q = r.queues[i];
    if (!q.overflowed(form)) continue;
    // At zero grant the guarded counter still counts every requested
    // word. Only an Apple queue deferred for the target can grow from zero.
    const bool can_grow = q.capacity || (apple && tail::rates(apple).groups_within(PoolLimits::ceiling_ps(apple), i));
    j.overflowed(2 + i, can_grow ? q.demand(form) / 2 : kUnmeetableDemand);
  }
  return j;
}

// The opaque raster's pipelines: for each cull (none with the shader's test, none, back, front), any lights, 0, 1, 2.
std::vector<gpu::RenderPipelineDesc> opaque_pipelines(gpu::RenderPipelineDesc p, bool ids) {
  using Cull = gpu::RenderPipelineDesc::Cull;
  std::vector<gpu::RenderPipelineDesc> out;
  if (!ids) p.colors.resize(1);
  const auto label = p.label;
  for (U cull = 0; cull < 4; ++cull)
    for (U lights = 0; lights < 4; ++lights) {
      p.module = cull ? shaders::view_opaque_culled() : shaders::view_opaque();
      p.cull = cull == 2 ? Cull::Back : cull == 3 ? Cull::Front : Cull::None;
      p.fragment = lights ? "fsOpaqueL" + std::to_string(lights - 1) : "fsOpaque";
      p.label = label + "." + std::to_string(cull) + std::to_string(lights);
      out.push_back(p);
    }
  return out;
}
U opaque_pipeline(const PreparedView& v, U step, U draw) {
  const U lights = trial() & 4 && v.steps[step].band[1] <= 2 ? v.steps[step].band[1] + 1 : 0;
  const bool mirrored = v.records[std::size_t(step) * v.record_count + draw].meta[1] != 0;
  const U cull = !(trial() & 2) ? 0 : v.double_sided[draw] ? 1 : mirrored ? 3 : 2;
  return cull * 4 + lights;
}
void draw_opaque(RecordContext& c, gpu::PassEncoder& e, U step, U first_pipeline, std::uint64_t steps, std::uint64_t draws) {
  const auto& f = frame(c.frame);
  const auto& v = f.view3d;
  auto* counts = regions::CounterScope::current();
  abi::Raster push{};
  push.step = steps;
  push.draws = draws;
  for (U draw : v.opaque) {
    const auto& mesh = f.mesh(draw);
    const auto pin = mesh.entry->pin(c);
    if (!pin.ok()) return;
    push.vertices = pin.address;
    push.indices = pin.address + mesh.index_offset;
    push.draw = draw;
    push.double_sided = v.double_sided[draw];
    e.draw(c.pipelines[first_pipeline + opaque_pipeline(v, step, draw)], &push, sizeof push, mesh.index_count);
    if (counts) ++counts->view_draws, counts->view_triangles += mesh.index_count / 3;
  }
}

enum Pipeline : U { OpaqueMesh, BuildMesh, BuildCards, ResolveLists, MakeArguments, FirstTail, LimitedResolve = FirstTail + 4, ListedResolve };

void record(RecordContext& c, bool requested, bool lists, TileResolve choice) {
  const U pass = lists ? c.template_index : opaque_passes.at(c.template_index);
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
  const bool noDraw = opaque && !lists && trial() & 64;
  gpu::Attachment fewer[] = {{.use = 2}, {.use = 3}};
  std::copy_n(v.steps[c.nodes.front()->params[2].u].background, 3, fewer[0].clear);
  auto* e = build ? c.list.render(c.pass, {&extent, 1}, area)
                  : noDraw ? c.list.render(c.pass, fewer, area) : opaque ? c.list.render(c.pass, targets, area) : c.open();
  if (!e) return;
  auto addr = [&](U i) { return e->address(c.uses[i][0]); };
  auto tex = [&](U i) { return e->handle(c.uses[i][0]); };
  if (pass == Arguments) {
    const U count = U(c.chunk.end - c.chunk.begin);
    const U groups = std::min((count + 31) / 32, group_limit(c.sizes));
    const TailArgs push{addr(0) + offsetof(Report, queues), addr(1), pages(c.sizes).quantum,
                        U(c.chunk.begin), count, requested ? addr(0) : 0, groups * 32, {}};
    e->dispatch(c.pipelines[MakeArguments], &push, sizeof push, groups);
    e->end();
    return;
  }
  auto* counts = regions::CounterScope::current();
  if (pass == Resolve || pass == Tail) {
    const U counter = lists ? 4 : 2;
    const bool noDepth = !lists && trial() & 32, noDraw = !lists && trial() & 64;
    const U output = counter + 4 - noDepth - noDraw;
    const auto& y = c.uses[output];
    const bool deep = pass == Tail;
    const bool ids = c.uses.size() == output + (deep ? 4 : 3);
    const auto q = lists ? pages(c.sizes) : tail::Reservation{};
    const auto page = deep ? q.page(c.repetition) : tail::Page{};
    if (lists && !deep) {
      for (U i = 0; i < 4; ++i)
        e->bump({counter, offsetof(Report, queues) + i * sizeof(gpu::BumpCounterWords), 2 * q.tickets[i], 2, 0,
                 gpu::BumpForm::Guarded});
    }
    const U offset = lists ? offsetof(Report, samples) : 0;
    e->bump({counter, offset, U(c.sizes.output_bytes[0][4] / 4), 16, 0, gpu::BumpForm::Guarded});
    const U ticket = deep && page.count ? U(tail::scratch_words(Bytes(c.width) * c.height) + 2 * page.first) : 0;
    abi::Resolve push{addr(0), addr(1), lists ? addr(2) : 0, lists ? addr(3) : 0, ids ? addr(output + 1) : 0,
                            addr(counter) + offset, e->address(y[4]), deep ? page.count : U(c.chunk.begin),
                            deep ? ticket : c.width,
                            tex(counter + 1), noDraw ? 0 : tex(counter + 2), noDepth ? 0 : tex(counter + 3), e->handle(y[0]), e->handle(y[1]),
                            e->handle(y[2]), ids ? tex(output + 2) : 0, e->handle(y[3])};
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
      const bool limited = (c.width + 7) / 8 > limit || c.chunk.end - c.chunk.begin > limit;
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
                    8 * std::min(count, abi::kTilesPerRow), (count + abi::kTilesPerRow - 1) / abi::kTilesPerRow);
        e->end();
        return;
      }
      if (counts && !none) counts->view_resolve_pixels += Bytes(x1 - x0) * 8 * (y1 - y0);
      const U pipeline = lists ? U(limited ? LimitedResolve : ResolveLists) : (limited ? 2u : 1u);
      e->dispatch(c.pipelines[pipeline], &push, sizeof push,
                  std::min(x1 - x0, limit), std::min(y1 - y0, limit));
    }
    e->end();
    return;
  }
  abi::Raster push{};
  push.step = addr(0);
  push.draws = addr(1);
  if (build) {
    push.opaque_depth = tex(5);
    push.opaque_draw = tex(6);
    push.heads = addr(7);
    push.counter = addr(8);
    push.nodes = addr(9);
    e->bump({8, 0, U(c.sizes.slots[Nodes] / 4), 8, 0, gpu::BumpForm::Guarded});
  }
  if (counts && opaque) {
    counts->view_raster_pixels += Bytes(r.width) * r.height;
    counts->restricted_views += restricted;
  }
  // Width zero means *whole* to the GPU layer. Keep the clears and
  // guarded counters above, but submit no geometry for an empty grant.
  if (empty) {
    e->end();
    return;
  }
  if (opaque && !lists && trial()) {
    draw_opaque(c, *e, c.nodes.front()->params[2].u, 4, addr(0), addr(1));
    e->end();
    return;
  }
  auto emit = [&](Pipeline pipeline, U vertices) {
    e->draw(c.pipelines[pipeline], &push, sizeof push, vertices);
    if (counts) {
      ++counts->view_draws;
      counts->view_triangles += vertices / 3;
    }
  };
  for (U draw : build ? v.translucent : v.opaque) {
    const auto& mesh = f.mesh(draw);
    const auto pin = mesh.entry->pin(c);
    if (!pin.ok()) return;
    push.vertices = pin.address;
    push.indices = pin.address + mesh.index_offset;
    push.draw = draw;
    push.double_sided = v.double_sided[draw];
    emit(build ? BuildMesh : OpaqueMesh, mesh.index_count);
  }
  if (build && !v.glyphs.empty()) {
    push.glyphs = addr(2);
    push.curves = addr(3);
    push.words = addr(4);
    push.draw = 0;
    emit(BuildCards, U(v.glyphs.size() * 6));
  }
  e->end();
}

}  // namespace

static gpu::ComputePipelineDesc tail32_pipeline(TailSort sort) {
  if (sort == TailSort::Parallel) return {shaders::view_tail_parallel32(), "csTail", "view3d.tail.parallel32"};
  return {shaders::view_tail_32(), "csTail", "view3d.tail0"};
}

static void register_variant(graph::Registry& r, gpu::DeviceClass cls, ViewStorage storage, CountLinks counts,
                             TileResolve tiles) {
  const bool metal = cls == gpu::DeviceClass::AppleTile;
  // Only a recyclable view is granted less than the whole of itself.
  if (storage != ViewStorage::Recyclable || (metal && tiles == TileResolve::PerFrame)) tiles = TileResolve::Never;
  graph::Implementation i;
  i.kind = "engine.view3d";
  i.id = view_implementation(cls, counts);
  i.classes = {cls};
  // Opaque writes three targets later read per sample; build uses a
  // separate depth-only extent. sampleDepthAt assumes the standard pattern.
  i.needs = {
      {"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
      {"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }},
      {"4x sampled RGBA16Float", [](const auto& f) { return (f.msaa.sampledTargetRGBA16Float & 4) != 0; }},
      {"4x sampled R32Uint", [](const auto& f) { return (f.msaa.sampledTargetR32Uint & 4) != 0; }},
      {"4x sampled Depth32Float", [](const auto& f) { return (f.msaa.sampledTargetDepth32Float & 4) != 0; }},
      {"standard sample locations at 4x", [](const auto& f) { return f.msaa.standardSampleLocations; }},
  };
  i.forms = {graph::kY10, graph::kIds, {}};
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
  gpu::RenderPipelineDesc p;
  p.module = x.modules[0];
  p.vertex = "vsMesh";
  p.fragment = "fsOpaque";
  p.label = "view3d.opaque";
  p.samples = 4;
  p.depth = gpu::Format::Depth32Float;
  p.depthCompare = gpu::CompareOp::GreaterEqual;
  p.depthWrite = true;
  p.colors = {{gpu::Format::RGBA16Float}, {gpu::Format::R32Uint}};
  x.pipelines.push_back(p);
  p.colors.clear();
  p.depthCompare = gpu::CompareOp::Always;
  p.depthWrite = false;
  for (bool card : {false, true}) {
    p.module = x.modules[card ? 2 : 1];
    p.vertex = card ? "vsCard" : "vsMesh";
    p.fragment = std::string(card ? "fsCardBuild" : "fsBuild") + (metal ? "Gated" : "");
    p.label = "view3d." + p.fragment;
    x.pipelines.push_back(p);
  }
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], "csResolve", "view3d.resolve"});
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[4], "csTailArgs", "view3d.arguments"});
  x.pipelines.push_back(tail32);
  for (U k = 1; k < 4; ++k)
    x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[5 + k], "csTail", "view3d.tail" + std::to_string(k)});
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], "csLimited", "view3d.resolve.limited"});
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], "csTiles", "view3d.resolve.tiles"});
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
    exec.record = [requested, lists, tiles](RecordContext& c) { record(c, requested, lists, tiles); };
    if (lists) {
      exec.judge = [requested, metal](U, std::span<const std::span<const std::byte>> words) {
        return judge_pools(requested, metal, words);
      };
    } else {
      member.group = member.id;
      member.id += ".opaque";
      exec.fits = opaque_fits;
      exec.judge = judge_samples;
      const auto resolve = trial() & 64 ? shaders::view_opaque_resolve_nn() : trial() & 32 ? shaders::view_opaque_resolve_nd() : shaders::view_opaque_resolve();
      exec.modules = {x.modules[0], resolve};
      exec.pipelines = {x.pipelines[OpaqueMesh],
          gpu::ComputePipelineDesc{resolve, "csResolve", "view3d.resolve.opaque"},
          gpu::ComputePipelineDesc{resolve, "csLimited", "view3d.resolve.opaque.limited"},
          gpu::ComputePipelineDesc{resolve, "csTiles", "view3d.resolve.opaque.tiles"}};
      exec.modules.push_back(shaders::view_opaque_culled());
      for (auto& one : opaque_pipelines(std::get<gpu::RenderPipelineDesc>(x.pipelines[OpaqueMesh]), !(trial() & 64))) exec.pipelines.push_back(one);
    }
    if (!r.add_implementation(std::move(member), &error)) throw std::logic_error(error);
  };
  add(i, false);
  add(i, true);
  if (!r.prefer(i.kind, cls, {i.id}, &error)) throw std::logic_error(error);
}

// ---- One step, opaque: the output's pass reads the raster's samples ----
namespace {
namespace step1 = regions::composite_step;
struct alignas(16) RasterBytes {
  std::uint64_t bytes, tables, overlay;
  loop::abi::Rows rows;
  U extent, chunk, stride, flags;
  std::uint64_t color;
};
static_assert(sizeof(RasterBytes) == loop::shaders::push::raster_bytes::g::size);
static_assert(offsetof(RasterBytes, rows) == loop::shaders::push::raster_bytes::g::offset::rows);

FusedForm raster_output(bool linear, const std::string& member) {
  enum : U { RStep, RDraws, RColor, RDepth, RTables };
  FusedForm f;
  f.id = linear ? "view3d.raster.linear" : "view3d.raster.rgba8";
  const auto kind = linear ? OutputKind::Surface : OutputKind::Rgba8;
  f.chain = {{"engine.view3d", "abuf_px_cs", 0, 0, {}, member}, {"engine.composite", "motion.composite", 0, 1},
             {output_kind_id(kind), linear ? loop::kLinearSurfaceImplementation : loop::output_implementation(kind), 0, 0}};
  f.classes = {gpu::DeviceClass::VulkanCore};
  const auto kernel = loop::shaders::raster_bytes();
  f.exec.modules = {shaders::view_opaque(), shaders::view_opaque_culled(), kernel};
  gpu::RenderPipelineDesc p;
  p.vertex = "vsMesh";
  p.label = f.id;
  p.samples = 4;
  p.depth = gpu::Format::Depth32Float;
  p.depthCompare = gpu::CompareOp::GreaterEqual;
  p.depthWrite = true;
  p.colors = {{gpu::Format::RGBA16Float}, {gpu::Format::R32Uint}};
  f.exec.pipelines = {gpu::ComputePipelineDesc{kernel, linear ? "csRasterBlocks32" : "csRasterRgba32", f.id}};
  for (auto& one : opaque_pipelines(p, false)) f.exec.pipelines.push_back(one);
  f.exec.plan = [linear](std::span<const NodeShape>, const PlanContext& pc) {
    Fragment g;
    g.cpu = true;
    using enum gpu::SlotKind;
    using enum gpu::Memory;
    g.slots = {{"step", Bytes, Stream}, {"draws", Bytes, Stream},
               {"color", Texture, Scratch, gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled, 4},
               {"depth", Texture, Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget, 4},
               step1::tables()};
    constexpr U vf = gpu::kStageVertex | gpu::kStageFragment, cs = gpu::kStageCompute;
    PassTemplate raster{"opaque", Render, 0, Axis::None,
        {{SlotRef::own(RStep), Read, vf}, {SlotRef::own(RDraws), Read, vf},
         {SlotRef::own(RColor), Write, gpu::kStageColorTarget}, {SlotRef::own(RDepth), Write, gpu::kStageDepthTarget}}, {}, {}};
    raster.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(600'000)}, {"opaque", Cost::Fs::fs(9'000'000)}}};
    PassTemplate out;
    out.name = linear ? "raster.linear" : "raster.rgba8";
    out.uses = {{SlotRef::own(RTables), Read, cs}, {SlotRef::own(RColor), Read, cs},
                {SlotRef::input(1, 0, SlotRef::kAll, Port::Main, 1), Read, cs}, {SlotRef::output(Port::Main, SlotRef::kAll, 2), Write, cs}};
    out.cost = loop::output_cost(linear ? OutputKind::Nv12 : OutputKind::Rgba8, pc.device_class);
    out.cost->counts = {{"composed", Cost::Fs::fs(out.cost->counts.front().price.value() + step1::price(pc.device_class).value())}};
    out.cut = CutAxis{linear ? "pairs" : "rows", 1, std::nullopt};
    g.passes = {std::move(raster), std::move(out)};
    return g;
  };
  f.exec.sizes = [linear](const SizeContext& c) {
    Sizes s;
    const auto& d = frame(c.frame);
    const auto& v = d.view3d;
    SizeContext rest = c;
    rest.nodes = c.nodes.subspan(1);
    const Sizes colour = step1::sizes(rest);
    if (!colour.error.empty()) { s.error = colour.error; return s; }
    s.slots = {sizeof(StepUniforms), v.record_count * sizeof(DrawRecord), 0, 0, colour.slots.at(0)};
    const Bytes pixels = Bytes(c.width) * c.height;
    s.counts = {{"pixels", pixels, c.width}, {"opaque", triangles(d, v.opaque), std::nullopt}};
    if (linear) s.counts.insert(s.counts.end(), {{"pairs", c.height / 2, 1}, {"composed", pixels, 2 * c.width}});
    else s.counts.insert(s.counts.end(), {{"rows", c.height, 1}, {"composed", pixels, c.width}});
    return s;
  };
  f.exec.fits = opaque_fits;
  f.exec.cpu = [](const CpuContext& c) {
    const auto& v = frame(c.frame).view3d;
    const U k = c.nodes.front()->params[2].u;
    std::memcpy(c.stream[RStep].data(), &v.steps[k], sizeof(StepUniforms));
    const auto draws = std::as_bytes(std::span(v.records).subspan(std::size_t(k) * v.record_count, v.record_count));
    if (!draws.empty()) std::memcpy(c.stream[RDraws].data(), draws.data(), draws.size());
    step1::upload(CpuContext{c.nodes.subspan(1), c.sizes, c.stream, c.frame}, RTables);
  };
  f.exec.record = [linear](RecordContext& c) {
    const auto& v = frame(c.frame).view3d;
    const U k = c.nodes.front()->params[2].u;
    if (c.template_index == 0) {
      gpu::Attachment targets[] = {{.use = 2}, {.use = 3, .store = false}};
      std::copy_n(v.steps[k].background, 3, targets[0].clear);
      auto* e = c.list.render(c.pass, targets, {});
      if (!e) return;
      if (!(trial() & 16)) draw_opaque(c, *e, k, 1, e->address(c.uses[0][0]), e->address(c.uses[1][0]));
      e->end();
      return;
    }
    auto* e = c.open();
    if (!e) return;
    const U begin = U(c.chunk.begin), units = U(c.chunk.end - c.chunk.begin);
    RasterBytes push{e->address(c.uses[3][0]), e->address(c.uses[0][0]), c.uses[2].empty() ? 0 : e->address(c.uses[2][0]),
                     loop::abi::video_rows_block(), c.width | c.height << 16, begin | units << 16,
                     linear ? loop::surface_pitch(c.width) / 4 : 0,
                     (c.uses[2].empty() ? 0u : 2u) | static_cast<const regions::CompositeFrame*>(c.frame)->view() << 8,
                     e->handle(c.uses[1][0])};
    if (trial() & 8) e->dispatch(c.pipelines[0], &push, sizeof push, 1, 1);
    else if (units) e->dispatch(c.pipelines[0], &push, sizeof push, ((linear ? (c.width + 3) / 4 : c.width) + 31) / 32, (units + 1) / 2);
    e->end();
  };
  return f;
}
}  // namespace
void register_raster_outputs(graph::Registry& r) {
  if (!(trial() & 1)) return;
  std::string error;
  const auto member = std::string(view_implementation(gpu::DeviceClass::VulkanCore, CountLinks::Granted)) + ".opaque";
  for (bool linear : {false, true})
    if (!r.add_fused(raster_output(linear, member), &error)) throw std::logic_error(error);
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
    *it = pipeline.module;
    std::string error;
    if (!r.add_implementation(std::move(member), &error)) throw std::logic_error(error);
  }
}

}  // namespace palladion::render::view3d
