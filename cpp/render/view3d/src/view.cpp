#include "palladion/render/view3d/view.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <optional>
#include <stdexcept>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/regions/worker.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "tail_pages.h"
#include "static.h"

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
  return [data = std::move(data)](std::size_t draw, std::uint32_t step) {
    const auto& view = data->view3d;
    const auto& record = view.records.at(std::size_t(step) * view.record_count + draw);
    scene::Mat4 clip;
    std::copy_n(record.mvp, clip.size(), clip.begin());
    return regions::project({&data->mesh(draw).bounds, 1}, clip, data->width, data->height);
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
struct TrialReport {
  Report pools;
  std::array<U, 8> tail32;
};
static_assert(sizeof(TrialReport) == 136);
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
using PairedBlock = shaders::push::view_paired_shallow::gScene;
static_assert(sizeof(abi::Resolve) == PairedBlock::size);
static_assert(offsetof(abi::Resolve, draws) == PairedBlock::offset::retained);
static_assert(offsetof(abi::Resolve, depth) == PairedBlock::offset::outDepth);
using ResolveBlock = shaders::push::view_shallow::gScene;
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

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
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
  const auto fixed = tail::rates(apple).fixed;
  const U pixel = apple ? 2'400 : 600;
  const U visit = apple ? 3'000 : 600;
  auto& resolve = f.passes[Resolve];
  resolve.cut = CutAxis{"rows", 1, std::nullopt};
  resolve.cost = Cost{fixed, 0, {{"pixels", pixel + 8 * visit}}};
  f.passes[Arguments].cut = CutAxis{"pages", 1, std::nullopt};
  // Provisional: the M2 Pro 4K × 64 pressure run (984a28be2) took
  // 9.959 us for 22 pages, above the generic dispatch overhead.
  f.passes[Arguments].cost = Cost{apple ? 16'000'000u : fixed, pixel, {}};
  f.passes[Tail].cost = Cost{fixed, 0, {{"peak page work ps", 1}}};
  // Raster is reported, never divided. Charge the same pixel envelope
  // plus the rounded whole Step3D per triangle (~1M triangles per step).
  const U triangle = apple ? 20'000 : 9'000;
  f.passes[Opaque].cost = Cost{fixed, 0, {{"pixels", pixel}, {"opaque", triangle}}};
  f.passes[Build].cost = Cost{fixed, 0, {{"pixels", pixel}, {"transparent", triangle}}};
  f.judged = {{"view pools", {Slot::Readback}}};
  f.capacities = {"nodes", "edges", "tail32", "tail128", "tail512", "tail4096"};
  return f;
}

// One edge record at most per pixel. The graph may ask for the layout
// before there is any view work; no CPU preparation or resident read here.
Bytes edge_records(const SizeContext& c) {
  const Bytes pixels = Bytes(c.width) * c.height;
  return std::min(pixels, c.learned[1].value_or(std::max<Bytes>(1, pixels / 16)));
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
U group_limit(const Sizes& s) { return U(s.counts.at(4).total); }

Sizes sizes(const SizeContext& c, bool apple) {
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
  const Bytes nodes = c.learned[0].value_or(pixels);
  const Bytes edges = edge_records(c);
  // Capacities are in records at the graph boundary and words at the GPU boundary.
  auto fits = [](Bytes count, U words) {
    return count && count <= (UINT32_MAX - gpu::kBumpInFlight * words) / words;
  };
  if (nodes == UINT64_MAX) {
    s.error = "transparency list exceeded its walk limit";
    return s;
  }
  if (!pixels || pixels > UINT32_MAX / 2 || !fits(nodes, 8) || !fits(edges, 16)) {
    s.error = "view exceeds guarded pool addressing";
    return s;
  }
  const auto cost = tail::rates(apple);
  const U limit = U(std::min<Bytes>(65535, c.dispatch_limit ? c.dispatch_limit : 65535));
  // Start with at most one page per class. Learn actual ticket demands,
  // never a multiple of a different frame's node pool high-water mark.
  tail::Counts requested{};
  Bytes impossible = 0;
  for (U k = 0; k < 4; ++k) {
    const Bytes demand = c.learned[2 + k].value_or(0);
    if (demand == UINT64_MAX) {
      // A real request of a zero-capacity class. Trigger the graph's
      // typed finest-unit refusal, not another replay of identical work.
      impossible = std::max(impossible, cost.group[k]);
    }
    const U initial = tail::initial(cost, c.dispatch_bound_ps, limit, pixels, k);
    requested[k] = U(std::min(pixels, demand && demand != UINT64_MAX ? demand : initial));
  }
  const Bytes scratch = tail::scratch_words(pixels);
  const auto q = tail::reserve(cost, c.dispatch_bound_ps, limit, requested, apple, U(scratch / tail::key_words));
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
  auto triangles = [&](const auto& draws) {
    Bytes n = 0;
    for (auto draw : draws) n += f.mesh(draw).index_count / 3;
    return n;
  };
  s.counts.insert(s.counts.end(), {{"group limit", limit, std::nullopt}, {"rows", c.height, 1}, {"pixels", pixels, c.width},
              {"pages", s.bands, 1},
              {"peak page work ps", std::max<Bytes>({1, impossible, q.max_ps - cost.fixed}), std::nullopt},
              {"opaque", triangles(v.opaque), std::nullopt},
              {"transparent", triangles(v.translucent) + 2 * v.glyphs.size(), std::nullopt}});
  s.slots = {sizeof(StepUniforms), v.record_count * sizeof(DrawRecord), v.glyphs.size() * sizeof(CardGlyph),
             v.curves.size() * sizeof(float), v.words.size() * sizeof(U), v.entities.size() * sizeof(U),
             sizeof(Report), sizeof(Report), sizeof(Report), 0, 0, 0, 0, cells * 8, nodes * 32, Bytes(s.bands) * 12};
  if (c.slot_bytes_limit && std::max(std::ranges::max(s.slots), edges * 64) > c.slot_bytes_limit)
    s.error = "view requires banding: a slot exceeds the contiguous byte limit";
  return s;
}

void prepare_step(const CpuContext& c) {
  const auto& kind = c.nodes.front()->kind->id;
  const bool capture = kind == trial::source, paired = kind == trial::paired;
  const auto& v = frame(c.frame).view3d;
  const U k = c.nodes.front()->params[2].u;
  const auto capacity = capture ? c.sizes.output_bytes[0][1] : c.sizes.slots[Nodes];
  Report report{{0, U(capacity / 4)}, {0, capture ? 0u : U(c.sizes.output_bytes[0][4] / 4)}, 0, 0, {}};
  if (!capture) {
    const auto q = pages(c.sizes);
    for (U i = 0; i < 4; ++i) report.queues[i].capacity = 2 * q.tickets[i];
  }
  std::uint64_t written = 0;
  auto put = [&](Slot slot, auto data) {
    // N3 pads zero-length byte slots to four bytes. Those placeholders
    // must not receive any of the card batch retained by the other pass.
    if (data.empty() || !c.sizes.slots[slot] || c.stream[slot].empty()) return;
    if (data.size_bytes() > c.stream[slot].size()) throw std::logic_error("undersized raster upload");
    std::memcpy(c.stream[slot].data(), data.data(), data.size_bytes());
    written += data.size_bytes();
  };
  if (paired) {
    TrialReport measured{report, {}};
    put(Initial, std::span(&measured, 1));
  } else put(Initial, std::span(&report, 1));
  // N2 keeps both capacities in bump headers, freeing size.z. Only
  // the strided entry reads it; ordinary step records stay byte-identical.
  const auto& step = v.steps[k];
  const U limit = capture ? UINT32_MAX : group_limit(c.sizes);
  if (limit < (step.size[0] + 7) / 8 || limit < step.size[1]) {
    auto limited = step;
    limited.size[2] = limit;
    put(Step, std::span(&limited, 1));
  } else {
    put(Step, std::span(&step, 1));
  }
  const auto draws = std::span(v.records).subspan(std::size_t(k) * v.record_count, v.record_count);
  if (paired) {
    // Keep the resolve push at 128 bytes. Raster keeps its original ABI.
    auto dst = c.stream[Draws];
    if (c.stream[Step].size() < sizeof step || dst.size() < sizeof step + draws.size_bytes())
      throw std::logic_error("undersized paired uniforms");
    std::memcpy(dst.data(), c.stream[Step].data(), sizeof step);
    std::memcpy(dst.data() + sizeof step, draws.data(), draws.size_bytes());
    written += sizeof step + draws.size_bytes();
  } else put(Draws, draws);
  put(Glyphs, std::span(v.glyphs));
  put(Curves, std::span(v.curves));
  put(Words, std::span(v.words));
  if (!capture) put(Entities, std::span(v.entities));
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += written;
}

Judgement judge_pools(bool requested, U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  Report r{};
  if (!words.empty() && words[0].size() >= sizeof r) std::memcpy(&r, words[0].data(), sizeof r);
  if (r.truncated || !r.nodes.capacity || !r.samples.capacity) {
    // Not recoverable by growing a pool. Refuse before any output escapes,
    // and name the terminal failure at the retry's size check.
    j.overflowed(0, UINT64_MAX);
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
    if (q.overflowed(form)) j.overflowed(2 + i, q.capacity ? q.demand(form) / 2 : UINT64_MAX);
  }
  return j;
}

enum Pipeline : U { OpaqueMesh, BuildMesh, BuildCards, ResolveLists, MakeArguments, FirstTail, LimitedResolve = FirstTail + 4 };

void record(RecordContext& c, bool requested) {
  const bool capture = c.nodes.front()->kind->id == trial::source;
  const bool paired = c.nodes.front()->kind->id == trial::paired;
  constexpr U capture_passes[] = {ClearHeads, InitCounters, Build, ReportPools};
  const U pass = capture ? capture_passes[c.template_index] : c.template_index;
  switch (pass) {
    case ClearHeads:
      if (paired) c.list.copy(c.pass, 0, 0, Bytes(c.width) * c.height * 8);
      else c.list.fill(c.pass, 0, capture ? c.sizes.output_bytes[0][0] : c.sizes.slots[Heads], 0);
      return;
    case InitCounters:
    case ReportPools: c.list.copy(c.pass, 0, 0, c.sizes.slots[Initial]); return;
  }
  const auto& f = frame(c.frame);
  const auto& v = f.view3d;
  const bool build = pass == Build;
  const gpu::Attachment extent{.use = capture ? 8u : 10u, .discard = true, .store = false};
  auto* e = build ? c.list.render(c.pass, {&extent, 1}) : c.open();
  if (!e) return;
  auto addr = [&](U i) { return e->address(c.uses[i][0]); };
  auto tex = [&](U i) { return e->handle(c.uses[i][0]); };
  if (c.template_index == Arguments) {
    const U count = U(c.chunk.end - c.chunk.begin);
    const U groups = std::min((count + 31) / 32, group_limit(c.sizes));
    const TailArgs push{addr(0) + offsetof(Report, queues), addr(1), pages(c.sizes).quantum,
                        U(c.chunk.begin), count, requested ? addr(0) : 0, groups * 32, {}};
    e->dispatch(c.pipelines[MakeArguments], &push, sizeof push, groups);
    e->end();
    return;
  }
  if (c.template_index == Resolve || c.template_index == Tail) {
    const auto& y = c.uses[8];
    const bool deep = c.template_index == Tail;
    const bool ids = c.uses.size() == (deep ? 12 : 11);
    const auto q = pages(c.sizes);
    const auto page = q.page(c.repetition);
    if (!deep) {
      for (U i = 0; i < 4; ++i)
        e->bump({4, offsetof(Report, queues) + i * sizeof(gpu::BumpCounterWords), 2 * q.tickets[i], 2, 0,
                 gpu::BumpForm::Guarded});
    }
    e->bump({4, offsetof(Report, samples), U(c.sizes.output_bytes[0][4] / 4), 16, 0, gpu::BumpForm::Guarded});
    const U ticket = deep && page.count ? U(tail::scratch_words(Bytes(c.width) * c.height) + 2 * page.first) : 0;
    abi::Resolve push{addr(0), addr(1), addr(2), addr(3), ids ? addr(9) : 0,
                            addr(4) + offsetof(Report, samples), e->address(y[4]), deep ? page.count : U(c.chunk.begin),
                            deep ? ticket : c.width,
                            tex(5), tex(6), tex(7), e->handle(y[0]), e->handle(y[1]), e->handle(y[2]),
                            ids ? tex(10) : 0, e->handle(y[3])};
    if (paired) {
      push.step = addr(1);
      push.draws = addr(0);  // retained nodes in paired shaders
    }
    if (deep)
      e->dispatchIndirect(c.pipelines[FirstTail + page.bucket], &push, sizeof push,
                          c.uses.back().front(), Bytes(c.repetition) * 12);
    else {
      const U x = (c.width + 7) / 8, y = U(c.chunk.end - c.chunk.begin), limit = group_limit(c.sizes);
      const bool limited = x > limit || y > limit;
      if (limited) push.width = U(c.chunk.end);  // the entry reads width from the step
      e->dispatch(c.pipelines[limited ? LimitedResolve : ResolveLists], &push, sizeof push,
                  std::min(x, limit), std::min(y, limit));
    }
    e->end();
    return;
  }
  abi::Raster push{};
  push.step = addr(0);
  push.draws = addr(1) + (paired ? sizeof(StepUniforms) : 0);
  if (capture) {
    push.heads = addr(5);
    push.counter = addr(6);
    push.nodes = addr(7);
    e->bump({6, 0, U(c.sizes.output_bytes[0][1] / 4), 8, 0, gpu::BumpForm::Guarded});
  } else if (build) {
    push.opaque_depth = tex(5);
    push.opaque_draw = tex(6);
    push.heads = addr(7);
    push.counter = addr(8);
    push.nodes = addr(9);
    e->bump({8, 0, U(c.sizes.slots[Nodes] / 4), 8, 0, gpu::BumpForm::Guarded});
  }
  auto* counts = regions::CounterScope::current();
  auto emit = [&](Pipeline pipeline, U vertices) {
    e->draw(c.pipelines[pipeline], &push, sizeof push, vertices);
    if (counts) {
      ++counts->view_draws;
      counts->view_triangles += vertices / 3;
    }
  };
  for (U draw : build ? v.translucent : v.opaque) {
    if (build && (capture || paired) && capture != trial::fixed(v, draw)) continue;
    const auto& mesh = f.mesh(draw);
    const auto pin = mesh.entry->pin(c);
    if (!pin.ok()) return;
    push.vertices = pin.address;
    push.indices = pin.address + mesh.index_offset;
    push.draw = draw;
    push.double_sided = v.double_sided[draw];
    emit(build ? BuildMesh : OpaqueMesh, mesh.index_count);
  }
  if (build && !v.glyphs.empty() && (!(capture || paired) || capture == trial::cards(v))) {
    push.glyphs = addr(2);
    push.curves = addr(3);
    push.words = addr(4);
    push.draw = 0;
    emit(BuildCards, U(v.glyphs.size() * 6));
  }
  e->end();
}

// Private two-node trial. Only initialized heads and counts are copied.
// Dynamic build prepends its own links, and both resolvers follow the
// tagged terminator into the same immutable fragment pool.
void setup_pair(Executable& x, bool capture) {
  x.plan = [normal = x.plan, capture](auto nodes, const auto& pc) {
    auto f = normal(nodes, pc);
    auto& init = f.passes[ClearHeads];
    if (capture) {
      f.recyclable = false;
      f.capacities = {"nodes"};
      auto target = f.slots[RasterExtent];
      f.slots.resize(Slot::Readback + 1);
      f.slots.push_back(target);
      init.uses[0].slot = SlotRef::output(Port::Main, 0);
      auto& uses = f.passes[Build].uses;
      uses.erase(uses.begin() + 5, uses.begin() + 7);  // no opaque reads
      uses[5].slot = SlotRef::output(Port::Main, 0);
      uses[7].slot = SlotRef::output(Port::Main, 1);
      uses[8].slot = SlotRef::own(U(f.slots.size() - 1));
      f.passes = {init, f.passes[InitCounters], f.passes[Build], f.passes[ReportPools]};
    } else {
      init.name = "seed heads and counts";
      init.kind = Copy;
      init.uses.insert(init.uses.begin(), UseTemplate{SlotRef::input(0, 0, 0), Read, gpu::kStageCopy});
      for (auto pass : {Resolve, Tail})
        f.passes[pass].uses[0].slot = SlotRef::input(0, 0, 1);
    }
    return f;
  };
  if (capture) {
    x.outputs = [](const SizeContext& c) {
      const Bytes pixels = Bytes(c.width) * c.height;
      auto count = c.learned.front().value_or(pixels);
      if (count > UINT32_MAX / 8 - gpu::kBumpInFlight) count = 1;  // refused by sizes
      return std::vector<std::vector<Bytes>>{{pixels * 8, count * 32}};
    };
    x.judge = [](U, std::span<const std::span<const std::byte>> words) {
      Report r{};
      if (words.size() && words[0].size() == sizeof r) std::memcpy(&r, words[0].data(), sizeof r);
      Judgement j;
      if (!r.nodes.capacity) j.overflowed(0, UINT64_MAX);
      else if (r.nodes.overflowed(gpu::BumpForm::Guarded))
        j.overflowed(0, r.nodes.demand(gpu::BumpForm::Guarded) / 8);
      return j;
    };
  }
  x.sizes = [normal = x.sizes, capture](const SizeContext& c) {
    Sizes s;
    if (!capture) s = normal(c);
    if (!s.error.empty()) return s;
    const auto& f = frame(c.frame);
    const auto& v = f.view3d;
    const Bytes pixels = Bytes(c.width) * c.height;
    if (capture) {
      const auto& p = c.nodes.front()->params;
      const Bytes n = c.learned.front().value_or(pixels);
      if (p[0].hash != f.source->view->hash || p[1].hash != f.source->scene3->hash ||
          p[2].u != 0 || c.width != f.width || c.height != f.height || !pixels || pixels > UINT32_MAX / 2 ||
          !n || n > UINT32_MAX / 8 - gpu::kBumpInFlight ||
          (c.slot_bytes_limit && std::max(n * 32, pixels * 8) > c.slot_bytes_limit)) {
        s.error = "static list requires matching frame and contiguous guarded pools";
        return s;
      }
      s.slots = {sizeof(StepUniforms), v.record_count * sizeof(DrawRecord), v.glyphs.size() * sizeof(CardGlyph),
                 v.curves.size() * sizeof(float), v.words.size() * sizeof(U), 0,
                 sizeof(Report), sizeof(Report), sizeof(Report), 0};
      s.counts = {{"pixels", pixels, c.width}, {"transparent", 0, std::nullopt}};
    } else {
      s.slots[Draws] += sizeof(StepUniforms);
      s.slots[Initial] = s.slots[Counters] = s.slots[Slot::Readback] = sizeof(TrialReport);
    }
    if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit)
      s.error = "static pair needs contiguous streams";
    const bool glyphs = capture == trial::cards(v);
    if (!glyphs) s.slots[Glyphs] = s.slots[Curves] = s.slots[Words] = 0;
    Bytes tris = glyphs ? v.glyphs.size() * 2 : 0;
    for (U i : v.translucent)
      if (capture == trial::fixed(v, i)) tris += f.mesh(i).index_count / 3;
    s.counts.back().total = tris;
    return s;
  };
}

}  // namespace

static void register_variant(graph::Registry& r, gpu::DeviceClass cls, ViewStorage storage, CountLinks counts,
                             std::string kind = "engine.view3d") {
  const bool capture = kind == trial::source, paired = kind == trial::paired;
  const bool metal = cls == gpu::DeviceClass::AppleTile;
  graph::Implementation i;
  i.kind = kind;
  i.id = view_implementation(cls, counts);
  i.classes = {cls};
  i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }}};
  i.forms = {graph::kY10, graph::kIds, {}};
  auto& x = i.exec;
  x.modules = {shaders::view_opaque(), metal ? shaders::view_count_build_metal() : shaders::view_count_build(),
               metal ? shaders::view_count_card_build_metal() : shaders::view_count_card_build(), shaders::view_shallow(),
               shaders::tail_args(), shaders::view_tail_32(), shaders::view_tail_128(),
               shaders::view_tail_512(), shaders::view_tail_4096()};
  const bool requested = counts == CountLinks::Requested;
  if (requested) {
    x.modules[1] = metal ? shaders::view_requested_build_metal() : shaders::view_requested_build();
    x.modules[2] = metal ? shaders::view_requested_card_build_metal() : shaders::view_requested_card_build();
  }
  if (capture) {
    i.forms = {trial::form, "", {}};
    x.modules[1] = metal ? shaders::view_static_build_metal() : shaders::view_static_build();
    x.modules[2] = metal ? shaders::view_static_card_build_metal() : shaders::view_static_card_build();
  } else if (paired) {
    i.forms.inputs = {{trial::form}};
    x.modules[3] = shaders::view_paired_shallow();
    x.modules[5] = shaders::view_paired_tail_32();
    x.modules[6] = shaders::view_paired_tail_128();
    x.modules[7] = shaders::view_paired_tail_512();
    x.modules[8] = shaders::view_paired_tail_4096();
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
  for (U k = 0; k < 4; ++k)
    x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[5 + k], "csTail", "view3d.tail" + std::to_string(k)});
  x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[3], "csLimited", "view3d.resolve.limited"});
  x.plan = [storage](std::span<const NodeShape> nodes, const PlanContext& pc) {
    auto f = plan(nodes, pc);
    // Each view writes the full raster before its tail corrections.
    // The edge bump header is separate; only this view indexes its records.
    f.recyclable = storage == ViewStorage::Recyclable;
    return f;
  };
  x.outputs = [](const SizeContext& c) {
    return std::vector<std::vector<Bytes>>{{0, 0, 0, 0, edge_records(c) * 64}, {0}};
  };
  x.sizes = [metal](const SizeContext& c) { return sizes(c, metal); };
  x.cpu = prepare_step;
  x.record = [requested](RecordContext& c) { record(c, requested); };
  x.judge = [requested](U point, std::span<const std::span<const std::byte>> words) {
    return judge_pools(requested, point, words);
  };
  if (capture || paired) setup_pair(x, capture);
  std::string error;
  if (!r.add_implementation(i, &error)) throw std::logic_error(error);
  if (!r.prefer(i.kind, cls, {i.id}, &error)) throw std::logic_error(error);
}

void trial::register_pair(graph::Registry& r, ViewStorage storage) {
  std::string error;
  auto view = *r.kind("engine.view3d");
  NodeKind base;
  base.id = source;
  base.params = view.params;
  base.stage = Stage::Data;
  base.output = graph::fixed(ProductType{});
  view.id = paired;
  view.reuse = Reuse::Frame;
  PortDecl data;
  data.name = "retained";
  view.inputs = {data};
  Component heads, nodes;
  heads.name = "index";
  nodes.name = "links";
  heads.kind = nodes.kind = gpu::SlotKind::Bytes;
  heads.record_bytes = 8;
  nodes.record_bytes = 32;
  if (!r.add_kind(base, &error) || !r.add_kind(view, &error) ||
      !r.add_form({form, {heads, nodes}, ""}, &error)) throw std::logic_error(error);
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    register_variant(r, cls, ViewStorage::Stored, CountLinks::Requested, source);
    register_variant(r, cls, storage, CountLinks::Requested, paired);
  }
}

void register_view3d(graph::Registry& r, ViewStorage storage, CountLinks counts) {
  register_variant(r, gpu::DeviceClass::VulkanCore, storage, counts);
  register_variant(r, gpu::DeviceClass::AppleTile, storage, counts);
}

}  // namespace palladion::render::view3d
