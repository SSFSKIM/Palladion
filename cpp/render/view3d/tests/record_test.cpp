#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <set>

#include "palladion/gpu/trace.h"
#include "pressure_graph.h"
#include "forecast.h"
#include "cold.h"
#include "../src/pool_bounds.h"
#include "scratch.h"
#include "store.h"
#include "placed.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/view.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/regions/worker.h"
#include "palladion/scene/bridge.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;

// Per judged view of a frame's unit, whether its report is written before the pick's last write. graph's L4: no
// segment ends after a Readback root's last write, and the pick is one, so a view whose report is written after it is
// judged in the unit's last segment. Read from the passes' uses alone, not from the segments. Without a pick, all.
std::vector<bool> judged_before_pick(const Instance& inst, const Plan& plan) {
  const auto& u = inst.units.front();
  std::vector<std::int64_t> last(u.graph.slots.size(), -1);
  for (std::size_t p = 0; p < u.graph.passes.size(); ++p)
    for (std::uint32_t k = 0; k < u.graph.passes[p].useCount; ++k) {
      const auto& use = u.graph.uses[u.graph.passes[p].firstUse + k];
      if (use.access != gpu::Access::Read) last[use.slot] = std::int64_t(p);
    }
  std::int64_t pick = -1;
  const auto ids = plan.nodes[plan.picture].ids;
  bool asked = false;
  for (const auto& r : plan.roots) asked |= r.kind == RootKind::Ids && r.node == plan.picture;
  for (std::size_t s = 0; s < u.slots.size() && asked && ids; ++s)
    if (u.slots[s].role == SlotSite::Role::Product && !u.slots[s].shadow && u.slots[s].index == *ids)
      pick = std::max(pick, last[s]);
  std::vector<bool> out;
  for (const auto& j : u.judged) {
    std::int64_t at = -1;
    for (const auto r : j.readbacks) at = std::max(at, last[r]);
    out.push_back(pick < 0 || at < pick);
  }
  return out;
}
/// How many of the frame's views are judged before the pick's last write (judged_before_pick): a stored retry cut at
/// view k carries min(k, this) views.
U views_before_pick(const Instance& inst, const Plan& plan) {
  const auto before = judged_before_pick(inst, plan);
  return U(std::ranges::count(before, true));
}

// The prefix survives as complete Y10 inputs, not as the previous accumulator.
// Check what each pass actually reads, not just the logical graph's wiring.
void check_fold(const Instance& instance, const Plan& plan, U carried_views) {
  const auto& u = instance.units.front();
  const auto& views = plan.nodes[plan.picture].wiring.front();
  ASSERT_EQ(views.size(), 8u);
  U next = 0, row = 0;
  Region band{};
  for (U i = 0; i < u.passes.size(); ++i) {
    const auto& pass = u.passes[i];
    if (pass.kind != PassSite::Kind::Work || instance.works[pass.work].node != plan.picture) continue;
    if (next == 0) {
      band = pass.region;
      EXPECT_EQ(band.y, row);
      EXPECT_EQ(band.x, 0u);
      EXPECT_EQ(band.width, instance.works[pass.work].width);
      ASSERT_GT(band.height, 0u);
    }
    EXPECT_EQ(pass.region, band);
    ASSERT_LT(next, views.size());
    EXPECT_EQ(pass.tmpl, next);
    U mask = 0;
    const auto& desc = u.graph.passes[i];
    for (U j = 0; j < desc.useCount; ++j) {
      const auto& use = u.graph.uses[desc.firstUse + j];
      const auto& slot = u.slots[use.slot];
      if (slot.role != SlotSite::Role::Product || plan.products[slot.index].form != kStoredView) continue;
      EXPECT_EQ(use.access, gpu::Access::Read);
      EXPECT_EQ(slot.node, views[next].node) << "step " << next;
      EXPECT_EQ(u.graph.slots[use.slot].carried, next < carried_views);
      mask |= 1u << slot.component;
    }
    EXPECT_EQ(mask, 0b1111u);  // all of it
    if (++next == views.size()) {
      row += band.height;
      next = 0;
    }
  }
  EXPECT_EQ(next, 0u);
  ASSERT_FALSE(u.judged.empty());
  EXPECT_EQ(row, instance.works[u.judged.front().work].height);
}

// Track the last writer of each physical component, not the slot's
// first logical name. A newer write before an older read must fail.
::testing::AssertionResult ordered_views(const Instance& instance, const Plan& plan) {
  const auto& u = instance.units.front();
  const auto& views = plan.nodes[plan.picture].wiring.front();
  std::vector<U> producer(u.slots.size(), UINT32_MAX);
  std::vector<U> rows(views.size());
  U step = 0;
  for (U p = 0; p < u.passes.size(); ++p) {
    const auto& site = u.passes[p];
    if (site.kind != PassSite::Kind::Work) continue;
    const auto& work = instance.works.at(site.work);
    const bool fold = work.node == plan.picture;
    const auto& pass = u.graph.passes.at(p);
    U mask = 0;
    for (U i = 0; i < pass.useCount; ++i) {
      const auto& use = u.graph.uses.at(pass.firstUse + i);
      const auto& slot = u.slots.at(use.slot);
      if (slot.role != SlotSite::Role::Product || plan.products.at(slot.index).form != kStoredView) continue;
      if (fold) {
        if (step >= views.size() || site.tmpl != step || use.access != gpu::Access::Read ||
            producer[use.slot] != views.at(step).node)
          return ::testing::AssertionFailure() << "stale Y10 at fold " << step << " pass " << p;
        mask |= 1u << slot.component;
      } else if (use.access != gpu::Access::Read) {
        producer[use.slot] = work.node;
      }
    }
    if (!fold) continue;
    if (mask != 0b1111u || site.region.y != rows.at(step))
      return ::testing::AssertionFailure() << "missing component or band at fold " << step;
    rows[step] += site.region.height;
    if (rows[step] == work.height) ++step;
  }
  if (step != views.size()) return ::testing::AssertionFailure() << "incomplete fold: " << step;
  return ::testing::AssertionSuccess();
}

void check_recycled(const Instance& instance, const Plan& plan) {
  const auto& u = instance.units.front();
  ASSERT_TRUE(u.recycling.declined.empty()) << u.recycling.declined;
  ASSERT_EQ(u.recycling.groups, 1u);
  ASSERT_EQ(u.recycling.views, 8u);
  U mask = 0, pieces = 0;
  for (U i = 0; i < u.slots.size(); ++i) {
    const auto& slot = u.slots[i];
    if (slot.role != SlotSite::Role::Product || plan.products.at(slot.index).form != kStoredView) continue;
    EXPECT_FALSE(u.graph.slots[i].kept || u.graph.slots[i].carried);
    mask |= 1u << slot.component;
    ++pieces;
  }
  ASSERT_EQ(pieces, 4u);
  ASSERT_EQ(mask, 15u);
  ASSERT_TRUE(ordered_views(instance, plan));
}

// Negative control: insert the next view's first resolve immediately
// before the last band of step zero in a copy of the pass trace. Never
// record this mutated trace.
void check_early_overwrite(Instance copy, const Plan& plan) {
  auto& u = copy.units.front();
  const auto second = plan.nodes[plan.picture].wiring.front().at(1).node;
  U last = UINT32_MAX;
  for (U i = 0; i < u.passes.size(); ++i) {
    const auto& site = u.passes[i];
    if (site.kind != PassSite::Kind::Work) continue;
    const auto& work = copy.works[site.work];
    if (work.node == plan.picture && !site.tmpl) last = i;
    if (work.node != second || work.fragment->passes[site.tmpl].name != "resolve") continue;
    ASSERT_LT(last, i);
    std::swap(u.passes[i], u.passes[last]);
    std::swap(u.graph.passes[i], u.graph.passes[last]);
    auto result = ordered_views(copy, plan);
    ASSERT_FALSE(result);
    EXPECT_NE(std::string(result.message()).find("stale Y10"), std::string::npos);
    return;
  }
  FAIL() << "no second resolve";
}

// A separate opening pick reads the fourth view through a second
// composite. That input is no longer private to the shutter fold.
void check_other_reader(InstanceContext ctx, const scene::FrameDescription& desc, bool repeat = false) {
  GraphBuilder b(*ctx.registry);
  std::vector<Input> views;
  for (U i = 0; i < 8; ++i)
    views.push_back(Input::of(b.add("engine.view3d", {Value::of(desc.view->hash),
        Value::of(desc.scene3->hash), Value::u32(i)}, {{}})));
  const auto params = ctx.graph->picture().params;
  // Either share with another reader or repeat within this very list.
  // In both cases, other distinct inputs do not make the fourth private.
  if (repeat) views[7] = views[3];
  b.picture(b.add("engine.composite", params, {views, {Input::absent()}}));
  if (!repeat) b.root(RootKind::Ids, b.add("engine.composite", params, {{views[3]}, {Input::absent()}}));
  const auto built = b.build();
  ASSERT_TRUE(built.graph) << built.errors.front().to_string();
  const auto canon = canonical(*built.graph);
  const auto plan = lower(canon.shape, *ctx.preset, *ctx.registry);
  ASSERT_TRUE(plan.plan) << plan.error;
  ctx.graph = &*built.graph;
  ctx.canonical = &canon;
  ctx.plan = plan.plan.get();
  const auto fourth = ctx.plan->nodes[ctx.plan->picture].wiring.front().at(3).node;
  const auto q = *ctx.plan->nodes[fourth].main;
  ASSERT_EQ(ctx.plan->products[q].reads, 2u);
  const auto inst = instantiate(ctx);
  ASSERT_TRUE(inst.instance) << inst.error;
  const auto& u = inst.instance->units.front();
  ASSERT_EQ(u.recycling.views, 0u);
  ASSERT_NE(u.recycling.declined.find("2 readers"), std::string::npos) << u.recycling.declined;
  ASSERT_FALSE(u.needed.empty());
  for (const auto& in : u.needed) EXPECT_NE(in.verdict, NeededInput::Verdict::Granted);
  U pieces = 0;
  for (U i = 0; i < u.slots.size(); ++i) {
    const auto& slot = u.slots[i];
    if (slot.role != SlotSite::Role::Product || slot.index != q) continue;
    ++pieces;
    EXPECT_TRUE(u.graph.slots[i].kept);
  }
  EXPECT_EQ(pieces, 4u);
}

enum class Fault { NodeAndEdge, Edge, Queue, Deferred };
struct Pools {
  Fault fault;
  U fail_step = 3;
  bool restart = false;
  U failed = UINT32_MAX, nodes = 0, edges = 0, tickets = 0;
  U carried = 3;  // the views a stored retry carries (check_replay's carried_views)
  U after = 0;    // bytes, after the records
  U chunks = 0, copied = 0;  // the last of them

  void inject(gpu::trace::TraceDevice& trace, gpu::Recording& rec, const Instance& instance,
              const PreparedView& view, bool replay) {
    const auto& u = instance.units.front();
    // Trace does not execute shaders. Start each report with the actual uploaded headers.
    // Overflow different pools in two segments of the same submission. Both demands
    // must reach the retry, which must use them in the GPU's units (words).
    std::array<bool, 8> rendered{};
    for (const auto& j : u.judged) {
      const auto& work = instance.works[j.work];
      const U k = work.nodes.front()->params[2].u;
      ASSERT_LT(k, rendered.size());
      EXPECT_FALSE(rendered[k]);
      rendered[k] = true;
      ASSERT_EQ(j.readbacks.size(), 1u);
      auto b = trace.bytes(rec, j.readbacks.front());
      std::array<U, 30> report{};
      ASSERT_GE(b.size(), sizeof report);
      // A correct dependency on view k is insufficient if the upload always
      // uses the first pose. Check the actual bytes the draw will consume.
      U uploads = 0;
      for (U i = 0; i < u.slots.size(); ++i) {
        const auto& slot = u.slots[i];
        if (slot.role != SlotSite::Role::Own || slot.index != j.work) continue;
        const auto& role = work.fragment->slots[slot.component].role;
        if (role == "initial") {
          auto initial = trace.bytes(rec, i);
          ASSERT_EQ(initial.size(), sizeof report);
          std::memcpy(report.data(), initial.data(), sizeof report);
        } else if (role == "step" || role == "draws") {
          StepUniforms uniforms = view.steps[k];
          uniforms.chunks = chunks, uniforms.copied = copied, uniforms.more = U((view.record_count * sizeof(DrawRecord) + after) / sizeof(U));
          const auto expected = role == "step"
              ? std::as_bytes(std::span(&uniforms, 1))
              : std::as_bytes(std::span(view.records).subspan(std::size_t(k) * view.record_count, view.record_count));
          const auto actual = trace.bytes(rec, i);
          ASSERT_EQ(actual.size(), expected.size() + (role == "draws" ? after : 0));
          EXPECT_EQ(std::memcmp(actual.data(), expected.data(), expected.size()), 0) << role << " of step " << k;
          ++uploads;
        }
      }
      EXPECT_EQ(uploads, 2u);
      if (fault == Fault::Queue && !replay && k == fail_step) {
        ASSERT_GT(report[11], 0u);
        report[10] = report[11];
        report[12] = 42;  // 21 more tickets in the first deep queue
        tickets = report[11] + report[12];
      }
      if (fault == Fault::Queue && replay) EXPECT_EQ(report[11], tickets);
      if (fault == Fault::Deferred) {
        // Both large queues start at zero under 30 us. Only tail4096
        // gets a request. Read the headers uploaded for every reissued view.
        EXPECT_EQ(report[19], 0u);
        EXPECT_EQ(report[23], replay ? 6u : 0u);
        if (!replay && k == fail_step) report[24] = 6;  // three refused tickets
      }
      ASSERT_GT(report[1], 0u);
      ASSERT_GT(report[5], 0u);
      // The initial counter consumed by the GPU must describe the actual
      // output allocation even when no private slot changes on a retry.
      U stores = 0;
      for (U i = 0; i < u.slots.size(); ++i) {
        const auto& slot = u.slots[i];
        if (slot.role == SlotSite::Role::Product && (restart || slot.node == work.node) && slot.component == 3) {
          ++stores;
          EXPECT_EQ(u.graph.slots[i].bytes, std::uint64_t(report[5]) * sizeof(U)) << "edge store, step " << k;
        }
      }
      ASSERT_EQ(stores, 1u);
      if (!replay && k == fail_step) {
        failed = j.segment;
        if (fault == Fault::NodeAndEdge) {
          report[0] = report[1];
          report[2] = 24;  // three more fragments
          // Queue demand from the incomplete build is not a valid class.
          report[24] = 2;
          tickets = report[23];
        }
        nodes = report[1] + report[2];
      }
      if (!replay && k == (fault == Fault::NodeAndEdge ? 6u : fail_step)) {
        if (fault == Fault::NodeAndEdge || fault == Fault::Edge) {
          report[4] = report[5];
          report[6] = 32;  // two more unresolved pixels
        }
        edges = report[5] + report[6];
      }
      if (replay) {
        EXPECT_EQ(report[1], nodes);
        EXPECT_EQ(report[5], edges);
        if (fault == Fault::NodeAndEdge) EXPECT_EQ(report[23], tickets);
      }
      std::memcpy(b.data(), report.data(), sizeof report);
    }
    for (U k = 0; k < rendered.size(); ++k) EXPECT_EQ(rendered[k], !replay || restart || k >= carried) << k;
  }
};

// Populate the real graph's cache without requesting ids. On an otherwise
// identical pick, read every cached view and produce only step zero again.
// Trace executes no shaders; this checks actual slot bindings and submissions.
void check_pick(gpu::trace::TraceDevice& trace, const InstanceContext& input, const scene::FrameDescription& desc) {
  auto& d = trace.device();
  LocalResolver resolver(d, d.derivedBudget());
  InstanceContext ctx = input;
  ctx.resolver = &resolver;
  for (bool pick : {false, true}) {
    SCOPED_TRACE(pick ? "cached pick" : "publish");
    const auto built = build_today(desc, *ctx.registry, {.outputs = {}, .cache_write = false, .ids = pick});
    ASSERT_TRUE(built.graph);
    const auto canon = canonical(*built.graph);
    const auto plan = lower(canon.shape, *ctx.preset, *ctx.registry);
    ASSERT_TRUE(plan.plan) << plan.error;
    ctx.graph = &*built.graph;
    ctx.canonical = &canon;
    ctx.plan = plan.plan.get();
    const auto inst = instantiate(ctx);
    ASSERT_TRUE(inst.instance) << inst.error;
    const auto& instance = *inst.instance;
    ASSERT_EQ(instance.units.size(), pick ? 1u : 9u);
    U answered = 0;
    for (const auto& answer : instance.answers) {
      if (!answer.asked) continue;
      EXPECT_EQ(answer.answer, pick ? Answer::Read : Answer::Publish);
      ++answered;
    }
    EXPECT_EQ(answered, 8u);
    const auto& host = instance.units.back();
    ASSERT_EQ(host.needed.size(), 8u);
    for (const auto& in : host.needed) {
      EXPECT_NE(in.verdict, NeededInput::Verdict::Granted);
      if (ctx.plan->products[in.product].recyclable)
        EXPECT_EQ(in.verdict, NeededInput::Verdict::ProducedElsewhere);
    }
    U shadow = 0;
    for (U w : host.works) {
      const auto& work = instance.works[w];
      if (work.node == ctx.plan->picture) continue;
      EXPECT_TRUE(work.shadow && work.ids);
      EXPECT_EQ(work.nodes.front()->params[2].u, 0u);
      ++shadow;
    }
    EXPECT_EQ(shadow, U(pick));
    for (U ui = 0; ui < instance.units.size(); ++ui) {
      const auto& unit = instance.units[ui];
      auto a = d.admit(d.frameBudget(), unit.reservation);
      ASSERT_TRUE(a.frame) << a.what;
      std::string why;
      ASSERT_TRUE(prepare(instance, ui, *a.frame, ctx, &why)) << why;
      auto rec = d.record(a.frame, unit.graph, unit.bindings, unit.labels);
      ASSERT_TRUE(record(instance, ui, *rec, d, ctx, &why)) << why;
      for (const auto& j : unit.judged) {
        ASSERT_EQ(j.readbacks.size(), 1u);
        const std::array<U, 30> report{0, 8, 0, 0, 0, 16, 0, 0, 0, 0};
        auto b = trace.bytes(*rec, j.readbacks.front());
        ASSERT_GE(b.size(), sizeof report);
        std::memcpy(b.data(), report.data(), sizeof report);
      }
      bool retry = false;
      rec->onSegment([&](gpu::SegmentEvent& event) {
        retry |= judge(instance, ui, event.segment(), *rec).retry;
      });
      std::vector<gpu::SegmentRef> refs;
      for (U k = 0; k < unit.graph.segments.size(); ++k) refs.push_back({rec, k});
      auto serial = d.submit(refs);
      ASSERT_NE(serial, 0u) << rec->refusal();
      trace.completeAll();
      d.wait(serial);
      a.frame->release();
      ASSERT_FALSE(retry);
    }
  }
}

// The label of the pipeline that orders 9 to 32 links.
std::string tail32_label(const RegistrySnapshot& r, const std::string& id) {
  const auto* member = r.implementation("engine.view3d", id);
  if (!member) return "no member " + id;
  for (const auto& p : member->exec.pipelines)
    if (const auto* c = std::get_if<gpu::ComputePipelineDesc>(&p); c && c->label.starts_with("view3d.tail")) return c->label;
  return "no tail";
}

// Every number leads back to its draw and triangle the way shade.slang takes it.
TEST(TriangleIds, ANumberLeadsToItsDrawAndTriangle) {
  using Draws = std::vector<std::pair<std::uint32_t, std::uint32_t>>;
  const auto check = [](const Draws& draws, std::size_t count) {
    const TriangleIds ids = number_triangles(draws, count);
    std::vector<std::pair<std::uint32_t, std::uint64_t>> chunks;  // the draw, and its first triangle there
    for (const auto& [draw, n] : draws)
      for (std::uint64_t t = 0; t < n; t += std::uint64_t(1) << ids.bits) chunks.emplace_back(draw, t);
    EXPECT_EQ(chunks.size(), ids.chunks);
    for (const auto& [draw, n] : draws) {
      if (!n) EXPECT_EQ(ids.first[draw], 0u);
      for (const std::uint64_t t : {std::uint64_t(0), std::uint64_t(n / 2), std::uint64_t(n) - 1}) {
        if (t >= n) continue;
        const std::uint64_t id = ids.first[draw] + t;
        EXPECT_GT(id, 0u);
        EXPECT_LE(id, UINT32_MAX);
        const auto [owner, first] = chunks.at((id - 1) >> ids.bits);
        EXPECT_EQ(owner, draw);
        EXPECT_EQ(first + ((id - 1) & ((1u << ids.bits) - 1)), t);
      }
    }
    return ids;
  };
  EXPECT_EQ(check({}, 0).chunks, 0u);
  EXPECT_EQ(check({{0, 1}}, 1).bits, 0u);
  EXPECT_EQ(check({{2, 12}, {0, 1}, {3, 0}, {1, 4096}}, 5).chunks, 34u) << "small draws beside a large one cost less than half of it more";
  EXPECT_EQ(check({{0, 4096}}, 1).chunks, 1u);
  // Thousands of cubes: a chunk each, and few numbers that are no triangle's.
  const auto cubes = check(Draws(5000, {0, 12}), 1);
  EXPECT_EQ(cubes.chunks << cubes.bits, 5000u * 16);
  // One draw has so many triangles that a chunk of its size for every other one would pass 32 bits: they share it out.
  Draws many{{0, 40'000'000}};
  for (std::uint32_t k = 1; k < 5000; ++k) many.emplace_back(k, 2);
  const auto ids = check(many, many.size());
  EXPECT_LT(ids.bits, 26u);
  EXPECT_GT(ids.chunks, 5000u);
  EXPECT_THROW(check({{0, 3'000'000'000u}, {1, 3'000'000'000u}}, 2), std::invalid_argument);
}

// Frames whose objects move and change their looks draw from one set; one whose meshes, order or parts differ has its own.
// The chunks say, for each number, which three words of which mesh its corners are.
TEST(View3dRecord, FramesWhoseObjectsOnlyMoveShareTheirSet) {
  const auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::VulkanCore);
  TestStore store(trace->device());
  std::map<ir::Hash, std::vector<std::uint8_t>> made;
  const auto mesh = [&](U triangles) {
    flatbuffers::FlatBufferBuilder fb;
    std::vector<double> positions;
    std::vector<U> indices;
    for (U i = 0; i < 3 * triangles; ++i) positions.insert(positions.end(), {double(i), double(i % 7), double(i % 3)}), indices.push_back(i);
    fb.Finish(schema::CreateMeshDataDirect(fb, &positions, nullptr, nullptr, &indices));
    const std::vector<std::uint8_t> bytes(fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize());
    const auto h = ir::blake3(bytes);
    made[h] = bytes;
    return h;
  };
  const ir::Hash cube = mesh(12), large = mesh(100);
  const ResourceFn resources = [&](const ir::Hash& h) { return std::span<const std::uint8_t>(made.at(h)); };
  schema::PresetSettingsT settings;
  settings.output_width = 64, settings.output_height = 32, settings.shutter_steps = 2, settings.samples_3d = 4;
  constexpr scene::Mat4 identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  struct Object {
    ir::Hash mesh;
    float x = 0, alpha = 1;
    U grid = 0;  // of a surface given as a formula instead
    float leaf = 1;
  };
  DrawSets kept;
  const auto frame = [&](const std::vector<Object>& objects, std::vector<loop::ResidentRequest> also = {}) {
    scene::DescriptionBuilder b;
    scene::View view;
    view.frame_size = {8, 4};
    auto& cam = view.steps.emplace_back();
    cam.view_from_world = identity, cam.view_from_world[14] = -5;
    cam.projection = schema::Projection::Orthographic, cam.ortho_height = 4, cam.near = 1, cam.far = 9;
    b.view(view);
    for (U i = 0; i < objects.size(); ++i) {
      const Object& o = objects[i];
      scene::Draw3 d;
      d.entity = i + 1, d.mesh = o.mesh, d.model = {identity};
      d.model[0].at[0] = o.x;
      d.material.base_color = {1, 1, 1, o.alpha}, d.translucent = o.alpha < 1;
      if (o.grid) d.kind = scene::Draw3::Kind::Kernel, d.mesh = {}, d.kernel.u_samples = d.kernel.v_samples = o.grid, d.kernel.leaf_count = 1, d.kernel.params = {o.leaf, 2};
      b.draw3(d);
    }
    b.overlay_step({});
    return std::make_shared<const FrameData>(b.finish(), settings, resources, store, std::move(also), nullptr, &kept);
  };
  const std::vector<Object> objects{{cube}, {large, 0, .5f}, {cube, 1}, {{}, 0, 1, 4}, {cube, 2}, {{}, 0, 1, 4, 3}};
  const auto first = frame(objects);
  auto other = objects;
  other[0].x = 5, other[1].x = 6, other[1].alpha = .25f;
  EXPECT_EQ(frame(other)->set, first->set);
  other = objects, other[2].mesh = large;
  const auto swapped = frame(other);
  EXPECT_NE(swapped->set, first->set);
  EXPECT_EQ(frame(objects)->set, first->set) << "the one before the last is kept too";
  EXPECT_EQ(frame(other)->set, swapped->set);
  other = objects, other[1].alpha = 1;
  EXPECT_NE(frame(other)->set, first->set) << "its place in the order changed";
  other = objects, other[3].grid = 5;
  EXPECT_NE(frame(other)->set, first->set);
  other = objects, other.pop_back();
  EXPECT_NE(frame(other)->set, first->set);
  other = objects, other[5].leaf = 4;
  EXPECT_EQ(frame(other)->set, frame(objects)->set);
  other[5].leaf = other[3].leaf;
  EXPECT_NE(frame(other)->set, first->set) << "two surfaces that are the same are evaluated once";
  struct Same final : loop::ResidentLoader {
    loop::ResidentLayout measure(const ir::Hash&) const override { return {16, {}}; }
    void write(const ir::Hash&, const loop::ResidentLayout&, std::span<std::byte>) const override {}
  };
  loop::ResidentRequest more;
  more.layout = "test.more", more.contents = {ir::blake3(std::vector<std::uint8_t>{1})}, more.loader = std::make_shared<Same>();
  const auto with = frame(objects, {more});
  EXPECT_NE(with->set, first->set);
  EXPECT_EQ(with->residents()->size(), first->residents()->size() + 1);
  EXPECT_EQ(frame(objects, {more})->set, with->set);
  more.contents[0] = ir::blake3(std::vector<std::uint8_t>{2});
  EXPECT_NE(frame(objects, {more})->set, with->set);

  const DrawSet& set = *first->set;
  EXPECT_EQ(std::vector(set.list->order), (std::vector<U>{0, 2, 3, 4, 5, 1}));
  EXPECT_EQ(first->opaque().first, 0u);
  EXPECT_EQ(first->translucent().first, first->opaque().count);
  EXPECT_EQ(first->opaque().count + first->translucent().count, set.ids.chunks);
  ASSERT_EQ(set.chunks.size(), set.ids.chunks);
  for (const U draw : set.list->order) {
    const auto* surface = set.list->surface(draw);
    const U n = set.index_count(draw) / 3, id = set.ids.first[draw];
    U seen = 0;
    for (U at = (id - 1) >> set.ids.bits; at < set.chunks.size() && set.chunks[at].draw == draw; ++at) {
      const abi::Chunk& c = set.chunks[at];
      EXPECT_EQ(c.mesh, surface ? 2u + U(surface - set.list->surfaces.data()) : set.mesh_of[draw]) << "the surfaces' come after the two meshes'";
      EXPECT_EQ(c.indices, 3 * seen);
      EXPECT_EQ(c.place, draw);
      EXPECT_EQ(c.looks & ((1u << abi::kRunFrom) - 1), set.list->flags[draw]);
      EXPECT_EQ(c.looks >> abi::kRunFrom, 0u) << "all are of one run";
      EXPECT_EQ(c.places, c.looks);
      seen += c.triangles;
    }
    EXPECT_EQ(seen, n) << "draw " << draw;
  }
}

// What holds still from one frame to the next is written to the device once, for both, and no frame writes it again.
TEST(View3dRecord, RunsThatHoldStillAreKeptFromTheSecondFrameOn) {
  const auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::VulkanCore);
  TestStore store(trace->device());
  flatbuffers::FlatBufferBuilder fb;
  const std::vector<double> positions{0, 0, 0, 1, 0, 0, 0, 1, 0};
  const std::vector<U> indices{0, 1, 2};
  fb.Finish(schema::CreateMeshDataDirect(fb, &positions, nullptr, nullptr, &indices));
  const std::vector<std::uint8_t> bytes(fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize());
  const auto mesh = ir::blake3(bytes);
  const ResourceFn resources = [&](const ir::Hash&) { return std::span<const std::uint8_t>(bytes); };
  schema::PresetSettingsT settings;
  settings.output_width = 64, settings.output_height = 32, settings.shutter_steps = 2, settings.samples_3d = 4;
  constexpr scene::Mat4 identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  // Objects of one mesh, at x on: enough to be worth keeping (DrawSets::kWorthKeeping).
  constexpr U kMany = 200;
  const auto run = [&](std::uint64_t serial, double x, bool moves = false, bool coloured = false, U count = kMany) {
    scene::BlockArray<scene::Draw3> draws(count);
    for (U i = 0; i < count; ++i) {
      draws[i].entity = i + 1, draws[i].mesh = mesh, draws[i].model = {identity}, draws[i].model[0].at = {x + i, 1.0 / 3, 0};
      draws[i].material.base_color = {float(x), 0, 0, 1};
      if (moves) draws[i].model.push_back(draws[i].model[0]), draws[i].model[1].at[1] = 1;
      if (coloured) draws[i].color_by = scene::ValueColor{schema::SurfaceValue::X, 0, 1, scene::make_stop_list({{0, {1, 0, 0, 1}}, {1, {0, 1, 0, 1}}}, schema::Interpolation::Linear, false)};
    }
    return scene::make_run3(std::move(draws), {}, nullptr, serial);
  };
  DrawSets kept;
  const auto frame = [&](std::vector<std::shared_ptr<const scene::Run3>> runs) {
    scene::DescriptionBuilder b;
    scene::View view;
    view.frame_size = {8, 4};
    auto& cam = view.steps.emplace_back();
    cam.view_from_world = identity, cam.view_from_world[14] = -5;
    cam.projection = schema::Projection::Orthographic, cam.ortho_height = 4, cam.near = 1, cam.far = 9;
    b.view(view);
    for (auto& r : runs) b.run3(std::move(r));
    b.overlay_step({});
    return std::make_shared<const FrameData>(b.finish(), settings, resources, store, std::vector<loop::ResidentRequest>{}, nullptr, &kept);
  };
  const auto still = run(1, 0), other = run(2, 1000.1), colours = run(3, 5, false, true);
  constexpr std::uint8_t all = kKeptPlaces | kKeptLooks;
  using Kept = std::vector<std::uint8_t>;
  const auto first = frame({still, other, colours});
  EXPECT_TRUE(first->kept.empty()) << "a scene that is drawn once keeps nothing";
  EXPECT_EQ(first->view3d.places.size(), 3 * kMany);
  const auto second = frame({still, other, colours});
  EXPECT_EQ(second->set, first->set);
  EXPECT_EQ(second->kept, (Kept{all, all, kKeptPlaces})) << "the table of a colour by value is in the frame";
  EXPECT_TRUE(second->view3d.places.empty());
  EXPECT_EQ(second->view3d.looks.size(), kMany);
  EXPECT_EQ(second->residents()->size(), 1u + 1 + 3) << "the mesh, the chunks and the runs";
  EXPECT_EQ(frame({still, other, colours})->residence, second->residence);

  // One starts to move: nothing is asked for, and only its places are written.
  const auto moving = frame({still, run(0, 1000.1, true), colours});
  EXPECT_EQ(moving->residence, second->residence);
  EXPECT_EQ(moving->kept, (Kept{all, 0, kKeptPlaces}));
  EXPECT_EQ(moving->view3d.step_places, kMany);
  EXPECT_EQ(moving->view3d.places.size(), 2 * kMany);
  EXPECT_EQ(frame({still, run(7, 1000.1, true), colours})->kept, (Kept{all, 0, kKeptPlaces})) << "one that moves in the same way in each frame moves too";
  // It comes to rest elsewhere, and is kept as soon as two frames have it.
  const auto rest = run(8, 2000);
  EXPECT_EQ(frame({still, rest, colours})->residence, second->residence);
  const auto rested = frame({still, rest, colours});
  EXPECT_NE(rested->residence, second->residence);
  EXPECT_EQ(rested->set, first->set);
  EXPECT_EQ(rested->kept, (Kept{all, all, kKeptPlaces}));

  // A few objects are written in every frame, whether the scene has no more or others are kept already.
  const auto few = run(9, 0, false, false, 2), later = run(10, 7, false, false, 2);
  for (int k = 0; k < 3; ++k) EXPECT_TRUE(frame({few})->kept.empty());
  std::shared_ptr<const FrameData> beside;
  for (int k = 0; k < 3; ++k) beside = frame({still, few});
  EXPECT_EQ(beside->kept, (Kept{all, all})) << "with what is worth keeping, all of it is kept";
  const auto residence = beside->residence;
  for (int k = 0; k < 3; ++k) beside = frame({still, later});
  EXPECT_EQ(beside->residence, residence);
  EXPECT_EQ(beside->kept, (Kept{all, 0}));

  // What a kept run's bytes on the device say is what a frame would have written, to the bit.
  for (U r = 0; r < 2; ++r) {
    const auto& at = TestStore::range(*rested->residents(), rested->residence->runs[r].place);
    const auto& draws = rested->source->scene3->runs[r].run->draws;
    ASSERT_EQ(at->bytes(), kMany * (sizeof(abi::Look) + sizeof(abi::Place)));
    ASSERT_NE(at->cpu(), nullptr);
    for (U i = 0; i < kMany; ++i) {
      const abi::Look look = look_of(draws[i]);
      const abi::Place place = place_of(draws[i].model[0]);
      EXPECT_EQ(std::memcmp(at->cpu() + i * sizeof look, &look, sizeof look), 0);
      EXPECT_EQ(std::memcmp(at->cpu() + kMany * sizeof look + i * sizeof place, &place, sizeof place), 0);
    }
  }
}

TEST(View3dRecord, TailSortFollowsTheDeviceWithinTheSamePreset) {
  for (auto count : {CountLinks::Granted, CountLinks::Requested}) {
    Registry r;
    register_today_kinds(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    register_view3d(r, ViewStorage::Recyclable, count);
    const auto base = r.freeze();
    register_other_tail_sort(r, count);
    const auto expanded = r.freeze();
    for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
      const bool vulkan = cls == gpu::DeviceClass::VulkanCore;
      const std::string id = view_implementation(cls, count);
      const std::string other = vulkan ? ".serial" : ".parallel";
      const auto facts = gpu::trace::factsFor(cls);
      const auto p = builtin_preset("preview", *base);
      ASSERT_TRUE(p);
      std::string why;
      const auto before = resolve_preset(*p, *base, cls, facts, &why);
      ASSERT_TRUE(before) << why;
      const auto after = resolve_preset(*p, *expanded, cls, facts, &why);
      ASSERT_TRUE(after) << why;
      EXPECT_EQ(before->key, after->key);
      ASSERT_EQ(before->runnable.size(), 1u);
      ASSERT_EQ(after->runnable.size(), 1u);
      const std::string opaque = id + ".opaque";
      const auto members = [&](std::vector<std::string> last) {
        std::vector<std::string> all{opaque};
        if (vulkan) all.insert(all.end(), {opaque + ".air", id + ".air"});
        return all.insert(all.end(), last.begin(), last.end()), all;
      };
      EXPECT_EQ(before->runnable.front().second, members({id}));
      EXPECT_EQ(after->runnable.front().second, members({id, id + other}));
      // One list member by default, so one set of its pipelines is warmed: parallel on Vulkan, serial on Apple.
      const auto serial = "view3d.tail0", parallel = "view3d.tail.parallel32";
      EXPECT_EQ(tail32_label(*base, id), vulkan ? parallel : serial);
      EXPECT_EQ(tail32_label(*expanded, id), vulkan ? parallel : serial);
      EXPECT_EQ(tail32_label(*expanded, id + other), vulkan ? serial : parallel);
      EXPECT_EQ(tail_implementation(cls, count, TailSort::Serial), vulkan ? id + other : id);
      EXPECT_EQ(tail_implementation(cls, count, TailSort::Parallel), vulkan ? id : id + other);
      const auto* lean = base->implementation("engine.view3d", opaque);
      ASSERT_TRUE(lean && lean->exec.fits && lean->exec.judge);
      // A sample pool overrun grows only its own record count.
      std::array<U, 6> data{16, 16, 32};
      const std::span<const std::byte> words[]{std::as_bytes(std::span(data))};
      const auto verdict = lean->exec.judge(0, words);
      ASSERT_EQ(verdict.count, 1u);
      EXPECT_EQ(verdict.overflows[0].capacity, 0u);
      EXPECT_EQ(verdict.overflows[0].demand, 3u);
    }
  }
}

// A thread a pixel on Vulkan and one a sample on Apple, and the groups that record counts are the kernels' own.
TEST(View3dRecord, TheOpaqueResolveStartsAThreadAPixelOnVulkanAlone) {
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_view3d(r);
  const auto built = r.freeze();
  using Group = std::array<U, 3>;
  const std::tuple<gpu::DeviceClass, Group, Group> cases[] = {
      {gpu::DeviceClass::VulkanCore, {abi::kPixelsSide, abi::kPixelsSide, 1}, {abi::kPixelsSide, abi::kPixelsSide, 1}},
      {gpu::DeviceClass::AppleTile, {32, 1, 1}, {32, 1, 1}}};
  for (const auto& [cls, whole, tiles] : cases) {
    const std::string id = view_implementation(cls, CountLinks::Granted);
    const auto* member = built->implementation("engine.view3d", id + ".opaque");
    ASSERT_TRUE(member);
    std::map<std::string, Group> got;
    for (const auto& p : member->exec.pipelines)
      if (const auto* c = std::get_if<gpu::ComputePipelineDesc>(&p)) {
        const auto e = std::ranges::find(c->module->entries, c->entry, &gpu::ShaderEntry::name);
        ASSERT_NE(e, c->module->entries.end()) << c->entry;
        got[c->label] = {e->threads[0], e->threads[1], e->threads[2]};
      }
    EXPECT_EQ(got["view3d.resolve.opaque"], whole) << gpu::className(cls);
    EXPECT_EQ(got["view3d.resolve.opaque.tiles"], tiles) << gpu::className(cls);
  }
}

TEST(View3dRecord, EachViewNeedsTheExactSampledTargetsAndStandardPositions) {
  using M = gpu::MsaaFacts;
  struct Target {
    U M::*mask;
    const char* name;
  };
  constexpr Target targets[] = {
      {&M::targetDepth32Float, "depth-only Depth32Float"},
      {&M::sampledTargetRGBA16Float, "sampled RGBA16Float"},
      {&M::sampledTargetR32Uint, "sampled R32Uint"},
      {&M::sampledTargetDepth32Float, "sampled Depth32Float"},
  };
  for (auto count : {CountLinks::Granted, CountLinks::Requested}) {
    Registry r;
    register_today_kinds(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    register_view3d(r, ViewStorage::Stored, count);
    const auto registry = r.freeze();
    const auto preset = builtin_preset("preview", *registry);
    ASSERT_TRUE(preset);
    for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
      SCOPED_TRACE(view_implementation(cls, count));
      const auto full = gpu::trace::factsFor(cls);
      std::string why;
      ASSERT_TRUE(resolve_preset(*preset, *registry, cls, full, &why)) << why;
      const auto refused = [&](const M& msaa, const char* need) {
        SCOPED_TRACE(need);
        auto facts = full;
        facts.msaa = msaa;
        ASSERT_NE(facts.sampleCounts & 4, 0u);
        std::string error;
        EXPECT_FALSE(resolve_preset(*preset, *registry, cls, facts, &error));
        EXPECT_NE(error.find("engine.view3d"), std::string::npos) << error;
        EXPECT_NE(error.find(need), std::string::npos) << error;
      };
      for (const auto& target : targets) {
        auto msaa = full.msaa;
        msaa.*target.mask &= ~4u;  // keep the other sample counts
        refused(msaa, target.name);
      }
      auto nonstandard = full.msaa;
      nonstandard.standardSampleLocations = false;
      refused(nonstandard, "standard sample locations");
      M colour_only{};
      colour_only.standardSampleLocations = true;
      refused(colour_only, "sampled R32Uint");
    }
  }
}

TEST(View3dRecord, SweptFoldUsesPackedVerticesAndEveryProjectedPoseOnCacheHits) {
  // An orthographic 8 x 4 view at 32 pixels per unit. The camera translation
  // cancels the mesh's local x offset and lifts its triangle above mid-frame.
  constexpr scene::Mat4 identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
  scene::View view;
  view.frame_size = {8, 4};
  auto& cam = view.steps.emplace_back();
  cam.view_from_world = identity;
  cam.view_from_world[12] = -.5f;
  cam.view_from_world[13] = .5f;
  cam.view_from_world[14] = -5;
  cam.projection = schema::Projection::Orthographic;
  cam.ortho_height = 4;
  cam.near = 1;
  cam.far = 9;
  schema::PresetSettingsT settings;
  settings.output_width = 256;
  settings.output_height = 128;
  settings.shutter_steps = 3;
  settings.samples_3d = 4;
  auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::VulkanCore);
  TestStore cache(trace->device());
  ShapeCache shapes;
  for (bool smooth : {false, true}) {
    SCOPED_TRACE(smooth);
    flatbuffers::FlatBufferBuilder fb;
    const std::vector<double> positions{.5,0,0, 1.5,0,0, .5,.5,0};
    const std::vector<double> normals{0,0,1, 0,0,1, 0,0,1};
    const std::vector<U> indices{0,1,2};
    fb.Finish(schema::CreateMeshDataDirect(fb, &positions, smooth ? &normals : nullptr, nullptr, &indices));
    const std::span<const std::uint8_t> bytes(fb.GetBufferPointer(), fb.GetSize());
    scene::DescriptionBuilder b;
    b.view(view);
    scene::Draw3 draw;
    draw.mesh = ir::blake3(bytes);
    draw.model = {identity};
    b.draw3(draw);  // same mesh, different draw: not part of the change
    draw.model.assign(3, identity);
    draw.model[0].at[0] = -3.5f;
    draw.model[1].at[0] = -1;
    draw.model[2].at[0] = 2.5f;
    b.draw3(draw);
    b.overlay_step({});
    const auto desc = b.finish();
    ASSERT_FALSE(scene::validate_description(*desc, 3).has_errors());
    const ResourceFn resources = [&](const ir::Hash&) { return std::span<const std::uint8_t>(bytes); };
    // The first preparation has no worker. The second sees cached meshes,
    // uses this worker's shape cache, and needs no lookup of the packed bytes.
    regions::Producers a, bdata;
    a.view = std::make_shared<const FrameData>(desc, settings, resources, cache);
    {
      regions::WorkerScope scope(nullptr, &shapes);
      bdata.view = std::make_shared<const FrameData>(desc, settings, ResourceFn{}, cache);
    }
    const regions::FrameContext whole(desc, settings, resources, a);
    const regions::FrameContext swept(desc, settings, resources, bdata, footprint(bdata.view), true);
    ASSERT_FALSE(whole.local());
    ASSERT_TRUE(swept.local());
    EXPECT_LT(swept.run_bytes(), whole.run_bytes() / 4);
    auto active = [&](U x, U y) { return swept.tiles()[y / 8 * 32 + x / 8] != 0; };
    for (U left : {16u, 96u, 208u}) {
      EXPECT_TRUE(active(left + 2, 34));
      EXPECT_TRUE(active(left + 26, 47));
      EXPECT_FALSE(active(left + 2, 90));
    }
    EXPECT_FALSE(active(72, 40));
    EXPECT_FALSE(active(152, 40));
  }
}

// Under an orbiting camera every draw moves on screen, cards included. Each vertex the GPU will
// place, at every pose, must land on an active tile; the background beyond them must not be one.
TEST(View3dRecord, OrbitKeepsTheBackgroundHeldAndEveryDrawAndCardActive) {
  const perf::w3d::Workload workload({.frames = 417});
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  schema::PresetSettingsT settings;
  constexpr U width = 3840, height = 2160, cols = width / 8;
  const auto preset = workload.preset(width, height);
  flatbuffers::GetRoot<schema::Preset>(preset.data())->settings()->UnPackTo(&settings);
  const auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::VulkanCore);
  TestStore cache(trace->device());
  std::unique_ptr<schema::FrameSnapshotT> snap(flatbuffers::GetRoot<schema::FrameSnapshot>(workload.snapshot(317).data())->UnPack());
  snap->overlay->steps.resize(1);
  snap->overlay->steps.front()->draws.clear();
  flatbuffers::FlatBufferBuilder fb;
  fb.ForceDefaults(true);
  fb.Finish(schema::FrameSnapshot::Pack(fb, snap.get()));
  ir::Diagnostics diagnostics;
  const auto desc = scene::describe_snapshot(std::span(fb.GetBufferPointer(), fb.GetSize()), diagnostics);
  ASSERT_TRUE(desc);
  ASSERT_EQ(desc->view->steps.size(), 8u);
  regions::Producers data;
  data.view = std::make_shared<const FrameData>(desc, settings, resources, cache);
  const auto bounds = footprint(data.view);
  const regions::FrameContext frame(desc, settings, resources, data, bounds, true);
  ASSERT_TRUE(frame.local());
  const double share = double(frame.active()) / (cols * (height / 8));
  EXPECT_GT(share, .55);  // 59.1% of the tiles hold some triangle
  EXPECT_LT(share, .67);  // the draws' rectangles cover all of them
  const auto& v = data.view->view3d;
  for (U k = 0; k < 8; ++k) {
    std::vector<DrawRecord> drawn;
    for (U draw = 0; draw < v.draw_count; ++draw) drawn.push_back(record_of(v, k, draw));
    auto place = [&](U draw, float x, float y, float z) {
      const float* m = drawn[draw].mvp;
      const float w = m[3] * x + m[7] * y + m[11] * z + m[15];
      const float px = (.5f + .5f * (m[0] * x + m[4] * y + m[8] * z + m[12]) / w) * width;
      const float py = (.5f - .5f * (m[1] * x + m[5] * y + m[9] * z + m[13]) / w) * height;
      return !(px >= 0 && py >= 0 && px < width && py < height) || frame.tiles()[U(py) / 8 * cols + U(px) / 8] != 0;
    };
    for (U draw = 0; draw < v.list->meshes.size(); ++draw) {
      const auto& p = *flatbuffers::GetRoot<schema::MeshData>(resources(v.list->meshes[draw]).data())->positions();
      U missed = 0;
      for (U i = 0; i < p.size(); i += 3) missed += !place(draw, float(p[i]), float(p[i + 1]), float(p[i + 2]));
      ASSERT_EQ(missed, 0u) << "draw " << draw << " step " << k;
    }
    for (const auto& g : v.glyphs) for (U corner = 0; corner < 4; ++corner) {
      const float a = g.box[corner & 1 ? 2 : 0], b = g.box[corner & 2 ? 3 : 1];
      ASSERT_TRUE(place(g.meta[0], g.xf[0] * a + g.xf[2] * b + g.xfe[0], g.xf[1] * a + g.xf[3] * b + g.xfe[1], 0)) << "step " << k;
    }
  }
  regions::Region out;
  EXPECT_TRUE(bounds(v.list->meshes.size(), out));
  EXPECT_FALSE(out.empty());                      // the first card has glyphs
  EXPECT_FALSE(bounds(v.draw_count, out));     // no such draw: unbounded, not empty
  // A device may flush the shear and lose what it adds to the quad. No bound then, not a narrow one.
  auto copy = std::make_shared<scene::FrameDescription>(*desc);
  auto scene3 = std::make_shared<scene::Scene3>(*desc->scene3);
  auto content = std::make_shared<scene::CardContent>(*scene3->cards.front().content);
  content->draws.front().transform[2] = 0x1p-127f;
  scene3->cards.front().content = content;
  copy->scene3 = scene3;
  const auto sheared = std::make_shared<const FrameData>(copy, settings, resources, cache);
  ASSERT_EQ(sheared->view3d.glyphs.front().xf[2], 0x1p-127f);
  EXPECT_FALSE(footprint(sheared)(v.list->meshes.size(), out));
}

// Bounding draws must stay cheap next to the fold it shortens: this raster allows 64 silhouettes.
TEST(View3dRecord, CrowdsFallBackToRectanglesOrUnderAMovingCameraToTheWholeFrame) {
  constexpr scene::Mat4 identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
  schema::PresetSettingsT settings;
  settings.output_width = 256;
  settings.output_height = 128;
  settings.shutter_steps = 3;
  settings.samples_3d = 4;
  flatbuffers::FlatBufferBuilder fb;
  const std::vector<double> positions{-1.5,-.01,0, 1.5,-.01,0, 1.5,.01,0};
  const std::vector<U> indices{0,1,2};
  fb.Finish(schema::CreateMeshDataDirect(fb, &positions, nullptr, nullptr, &indices));
  const std::span<const std::uint8_t> bytes(fb.GetBufferPointer(), fb.GetSize());
  const ResourceFn resources = [&](const ir::Hash&) { return bytes; };
  const auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::VulkanCore);
  TestStore cache(trace->device());
  auto covered = [&](U movers, U still, bool orbit) {
    scene::View view;
    view.frame_size = {8, 4};
    auto& cam = view.steps.emplace_back();
    cam.view_from_world = identity;
    cam.view_from_world[14] = -5;
    cam.projection = schema::Projection::Orthographic;
    cam.ortho_height = 4;
    cam.near = 1;
    cam.far = 9;
    if (orbit) {
      const auto held = cam;  // assign must not be given an element of the vector it fills
      view.steps.assign(3, held);
      view.steps[2].view_from_world[12] = .01f;
    }
    scene::DescriptionBuilder b;
    b.view(view);
    scene::Draw3 draw;
    draw.mesh = ir::blake3(bytes);
    scene::Mat4 slant = identity;  // a thin diagonal: its rectangle is mostly empty
    slant[0] = slant[1] = slant[5] = std::sqrt(.5f);
    slant[4] = -slant[0];
    draw.model = {slant};
    for (U i = 0; i < still; ++i) b.draw3(draw);
    draw.model.assign(3, slant);
    draw.model[1].at[0] = .01f;
    for (U i = 0; i < movers; ++i) b.draw3(draw);
    b.overlay_step({});
    regions::Producers data;
    const auto desc = b.finish();
    data.view = std::make_shared<const FrameData>(desc, settings, resources, cache);
    return regions::FrameContext(desc, settings, resources, data, footprint(data.view), true).active();
  };
  const U silhouette = covered(1, 0, false), rectangle = covered(65, 0, false);
  EXPECT_LT(2 * silhouette, rectangle);
  EXPECT_LT(rectangle, 32u * 16);
  EXPECT_EQ(covered(64, 0, false), silhouette);
  EXPECT_EQ(covered(64, 5, false), silhouette);  // held draws are never projected
  EXPECT_EQ(covered(0, 64, true), silhouette);
  EXPECT_EQ(covered(0, 65, true), 0u);           // no tile list: dense
}

// No estimate of mesh density decides a frame. CPU only: even a packed
// 512-layer stack with an offscreen outlier follows the same bounded
// schedule, with actual work assigned by the GPU after the list build.
void check_pressure(U draws, U sheets, bool learned, bool sparse = false) {
  const bool deep = draws * sheets > 1;
  const U width = deep ? 3840 : 320, height = deep ? 2160 : 180;
  const auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::AppleTile);
  testing::with_pressure(trace->device(), width, height, draws, sheets, learned, deep ? 0 : 100'000,
                         [&](InstanceContext& ctx) {
    const auto inst = instantiate(ctx);
    ASSERT_TRUE(inst.instance) << inst.error;
    const auto& unit = inst.instance->units.front();
    ASSERT_EQ(unit.judged.size(), 1u);
    const auto id = unit.judged.front().work;
    const auto& work = inst.instance->works.at(id);
    U row = 0, args = 0, pages = 0;
    for (const auto& site : unit.passes) {
      if (site.kind != PassSite::Kind::Work || site.work != id) continue;
      const auto& pass = work.fragment->passes.at(site.tmpl);
      if (pass.kind != gpu::PassKind::Compute) continue;
      ASSERT_TRUE(site.estimated);
      EXPECT_LE(site.estimate_ps, deep ? 8'000'000'000ull : 100'000'000ull);
      if (pass.name == "resolve") {
        EXPECT_EQ(site.chunk.begin, row);
        row = site.chunk.end;
      } else if (pass.name == "tail args") {
        EXPECT_EQ(row, height);
        EXPECT_EQ(site.chunk.begin, args);
        args = site.chunk.end;
      } else {
        ASSERT_EQ(pass.name, "tail");
        EXPECT_EQ(args, work.sizes.bands);
        EXPECT_EQ(site.repetition, pages++);
        EXPECT_EQ(site.count, args);
        EXPECT_EQ(pass.uses.back().stages, gpu::kStageIndirect);
        EXPECT_EQ(pass.uses.back().access, gpu::Access::Read);
      }
    }
    EXPECT_EQ(row, height);
    EXPECT_GT(pages, 0u);
    EXPECT_EQ(pages, work.sizes.bands);
    EXPECT_TRUE(trace->submitted().empty());
  }, sparse);
}

TEST(View3dRecord, AppleTailMayExceedTheTargetWithoutReplayingStalePages) {
  auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::AppleTile);
  testing::with_pressure(trace->device(), 320, 180, 1, 1, false, 100'000, [&](InstanceContext& ctx) {
    ctx.time_each_dispatch = false;
    const CapacityId id{"engine.view3d", "abuf_px_cs.metal", "tail4096", ctx.preset->key};
    ctx.capacities->learn(id, 97);
    const auto check = [](const Instance& instance, U tickets) {
      const auto& unit = instance.units.at(0);
      const auto target = unit.judged.at(0).work;
      const auto& work = instance.works.at(target);
      ASSERT_EQ(work.sizes.counts.at(3).total, tickets);
      EXPECT_EQ(work.sizes.counts.at(3).worst, tickets ? 1u : 0u);
      U pages = 0;
      for (const auto& site : unit.passes) {
        if (site.kind != PassSite::Kind::Work || site.work != target ||
            work.fragment->passes.at(site.tmpl).name != "tail") continue;
        // The current pass charges its peak page to every repetition.
        EXPECT_EQ(work.cuts.at(site.tmpl).over, tickets != 0);
        if (tickets) {
          ASSERT_EQ(site.estimate_ps, 989'540'000u);
        } else {
          EXPECT_LE(site.estimate_ps, 100'000'000u);
        }
        ++pages;
      }
      // One page for each smaller class; the short lists' own pages follow.
      const auto& lists = *std::ranges::find(work.sizes.counts, "lists", &Count::name);
      EXPECT_EQ(pages, 3 + tickets + (lists.total + *lists.worst - 1) / *lists.worst);
      if (tickets) {
        EXPECT_GE(instance.over_bound_chunks, pages);
      }
    };
    const auto cold = instantiate(ctx);
    ASSERT_TRUE(cold.instance) << cold.error;
    check(*cold.instance, 0);  // even one speculative ticket would raise every page's estimate

    // A different frame raises the high water before our retry.
    // The current 97, not that larger hint, must size both routes.
    ctx.capacities->learn(id, 109);
    ASSERT_EQ(ctx.capacities->get(id), 109u);
    const auto& old = cold.instance->units.at(0);
    const auto& point = old.judged.at(0);
    const auto& work = cold.instance->works.at(point.work);
    // Synthetic guarded report for 97 stacks of 513 links; no shader
    // ran. Feed the actual ticket grant to the production judge.
    std::array<U, 30> data{97 * 513 * 8, 320 * 180 * 8, 0, 0, 0, 3600 * 16};
    for (U i = 0; i < 4; ++i) data[11 + i * 4] = 2 * U(work.sizes.counts.at(i).total);
    data[27] = 2 * 7200;  // the short lists' queue, empty
    ASSERT_LT(data[23], 2 * 97u);
    data[22] = data[23];
    data[24] = 2 * 97u - data[23];
    const std::span<const std::byte> words[]{std::as_bytes(std::span(data))};
    const auto demand = work.exec->judge(0, words);
    ASSERT_EQ(demand.count, 1u);
    const auto overflow = demand.overflows[0];
    ASSERT_EQ(overflow.capacity, 5u);
    EXPECT_EQ(overflow.demand, 97u);
    UnitOutcome outcomes(old.graph.segments.size());
    auto& v = outcomes.at(point.segment).verdict;
    v.retry = true;
    v.demands.push_back({work.capacities.at(overflow.capacity), overflow.demand});
    const auto grown = retry(*cold.instance, std::span(&outcomes, 1), ctx);
    ASSERT_TRUE(grown.instance) << grown.error;
    check(*grown.instance, 97);
    ctx.demands = grown.instance->demands;
    ASSERT_EQ(ctx.demands.at(id), 97u);
    const auto fresh = instantiate(ctx);
    ASSERT_TRUE(fresh.instance) << fresh.error;
    check(*fresh.instance, 97);
    EXPECT_TRUE(trace->submitted().empty());
  });
}

TEST(View3dRecord, AStackThatOutgrowsTheFrameNamesTheSurfacesAndNotTheWalkLimit) {
  auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::VulkanCore);
  testing::with_pressure(trace->device(), 1920, 1080, 1, 1000, false, 0, [&](InstanceContext& ctx) {
    const CapacityId id{"engine.view3d", "abuf_px_cs", "nodes", ctx.preset->key};
    ctx.demands[id] = 1920ull * 1080 * 1000;
    const auto made = instantiate(ctx);
    ASSERT_FALSE(made.instance);
    for (const char* word : {"1920x1080", "transparency", "entity 1", "fewer"})
      EXPECT_NE(made.error.find(word), std::string::npos) << made.error;
    EXPECT_EQ(made.error.find("walk limit"), std::string::npos);
  });
}

TEST(View3dRecord, AnInjectedUnmeetableTailDemandIsATerminalMarkerOnApple) {
  auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::AppleTile);
  testing::with_pressure(trace->device(), 320, 180, 1, 1, false, 100'000, [&](InstanceContext& ctx) {
    const CapacityId id{"engine.view3d", "abuf_px_cs.metal", "tail4096", ctx.preset->key};
    auto cold = instantiate(ctx);
    ASSERT_TRUE(cold.instance) << cold.error;
    const auto& work = cold.instance->works.at(cold.instance->units.at(0).judged.at(0).work);
    ctx.demands[id] = graph::kUnmeetableDemand;
    const auto again = instantiate(ctx);
    ASSERT_FALSE(again.instance);
    ASSERT_TRUE(again.refusal);
    EXPECT_EQ(again.refusal->kind, Refusal::Kind::Unsizable);
    EXPECT_EQ(again.refusal->node, work.node);
    EXPECT_NE(again.error.find("capacity 'tail4096'"), std::string::npos) << again.error;
    EXPECT_NE(again.error.find("repeat identical work"), std::string::npos) << again.error;
    EXPECT_TRUE(trace->submitted().empty());
  });
}

// An INJECTED terminal marker on vulkan_core, which holds no hard ceiling: the demand of ~0 is set by the test, not
// observed. The 100 us bound does not give a vulkan_core queue zero capacity (reserve keeps one group there), so this
// shows only that the graph's stop is independent of class and bound: refused at sizing by name, never a replay.
TEST(View3dRecord, AnInjectedUnmeetableTailDemandIsATerminalMarkerOnVulkan) {
  auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::VulkanCore);
  testing::with_pressure(trace->device(), 320, 180, 1, 1, false, 100'000, [&](InstanceContext& ctx) {
    const CapacityId id{"engine.view3d", "abuf_px_cs", "tail4096", ctx.preset->key};
    auto cold = instantiate(ctx);
    ASSERT_TRUE(cold.instance) << cold.error;
    const auto& work = cold.instance->works.at(cold.instance->units.at(0).judged.at(0).work);
    ctx.demands[id] = graph::kUnmeetableDemand;
    const auto again = instantiate(ctx);
    ASSERT_FALSE(again.instance);
    ASSERT_TRUE(again.refusal);
    EXPECT_EQ(again.refusal->kind, Refusal::Kind::Unsizable);
    EXPECT_EQ(again.refusal->node, work.node);
    EXPECT_NE(again.error.find("capacity 'tail4096'"), std::string::npos) << again.error;
    EXPECT_TRUE(trace->submitted().empty());
  });
}

TEST(View3dRecord, DirectPassesRespectTheSameGroupLimitAsTheIndirectPages) {
  // Composite fits 40 x 23. The shallow grid would need 40 x 180;
  // a full small-ticket pool needs 1440 argument triples (> 40 x 32).
  constexpr U limit = 40;
  for (auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) {
    auto facts = gpu::trace::factsFor(cls);
    facts.limits.maxDispatch[0] = facts.limits.maxDispatch[1] = limit;
    auto trace = gpu::trace::TraceDevice::create(cls, facts, {});
    auto& d = trace->device();
    testing::with_pressure(d, 320, 180, 1, 1, false, 0, [&](InstanceContext& ctx) {
      ctx.time_each_dispatch = false;
      ctx.count_dispatches = true;
      ctx.demands[{"engine.view3d", view_implementation(cls, CountLinks::Granted), "tail32", ctx.preset->key}] = 57600;
      std::string why;
      ctx.pipelines = Pipelines::warm(*ctx.registry, d, nullptr, &why);
      ASSERT_TRUE(ctx.pipelines) << why;
      auto made = instantiate(ctx);
      ASSERT_TRUE(made.instance) << made.error;
      const auto& unit = made.instance->units.at(0);
      const auto& view = made.instance->works.at(unit.judged.at(0).work);
      ASSERT_GT(view.sizes.bands, 32 * limit);
      auto a = d.admit(d.frameBudget(), unit.reservation);
      ASSERT_TRUE(a.frame) << a.what;
      ASSERT_TRUE(prepare(*made.instance, 0, *a.frame, ctx, &why)) << why;
      auto rec = d.record(a.frame, unit.graph, unit.bindings, unit.labels);
      EXPECT_TRUE(record(*made.instance, 0, *rec, d, ctx, &why)) << why << rec->refusal();
      rec->drop();
      a.frame->release();
    });
  }
}

TEST(View3dRecord, VulkanReportsButRunsTheSmallestIndivisibleTailPage) {
  auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::VulkanCore);
  testing::with_pressure(trace->device(), 320, 180, 1, 1, false, 100'000, [&](InstanceContext& ctx) {
    ctx.demands[{"engine.view3d", "abuf_px_cs", "tail4096", ctx.preset->key}] = 3;
    const auto built = instantiate(ctx);
    ASSERT_TRUE(built.instance) << built.error;
    const auto& unit = built.instance->units.front();
    const auto& work = built.instance->works.at(unit.judged.at(0).work);
    EXPECT_EQ(work.sizes.counts.at(3).total, 3u);
    EXPECT_EQ(work.sizes.counts.at(3).worst, 1u);
    EXPECT_TRUE(std::ranges::any_of(built.instance->reports, [](const auto& r) {
      return r.find("tail") != std::string::npos;
    }));
  });
}

TEST(CapacityForecast, AcceptedFrameCoversTheLagWithoutLendingBetweenQueues) {
  using testing::forecast_records;
  // Metal W-3d 317 -> 321 at lag four (5dcb597e2). At 320 the
  // 128-class rises from 148 to 510. At 4K it was absent at 317.
  EXPECT_EQ(forecast_records(195664, 0, 4, UINT32_MAX), 207893u);
  EXPECT_EQ(forecast_records(13244, 0, 4, 57600), 14072u);
  EXPECT_EQ(forecast_records(7798, 0, 4, 57600, 4897), 9748u);
  EXPECT_EQ(forecast_records(148, 0, 4, 57600, 693), 693u);
  EXPECT_EQ(forecast_records(536800, 0, 4, 8294400, 4897), 671000u);
  EXPECT_EQ(forecast_records(0, 9, 4, 8294400, 693), 0u);
  // Small rise, slope-dominated rise and a discontinuity; no
  // extrapolation from a falling or missing observation.
  EXPECT_EQ(forecast_records(1600, 1599, 4, 5000), 1700u);
  EXPECT_EQ(forecast_records(1600, 1550, 4, 5000), 2000u);
  EXPECT_EQ(forecast_records(1600, 1, 4, 5000), 3200u);
  EXPECT_EQ(forecast_records(1600, 1601, 4, 5000), 1700u);
}

TEST(CapacityForecast, InvalidOrUnrepresentableHintsNeverOverrideRealDemand) {
  using testing::forecast_records;
  EXPECT_EQ(forecast_records(17, 16, 0, 100), 0u);
  EXPECT_EQ(forecast_records(17, 16, 1, 16), 0u);
  EXPECT_EQ(forecast_records(17, 16, 1, 17), 17u);
  EXPECT_EQ(forecast_records(17, 16, 1, 18, 693), 18u);
  EXPECT_EQ(forecast_records(100, 99, UINT64_MAX / 2 + 1, 5000), 5000u);
  EXPECT_EQ(forecast_records(UINT64_MAX - 1, 1, UINT64_MAX, UINT64_MAX, 1), UINT64_MAX);
}

TEST(CapacityForecast, ColdEdgesDoNotPayTwiceForTheSameDeepStack) {
  // 317 measured on Metal and L4 at 156804e53. Keep the small
  // recovery witness and spend no more at 4K than granted-only.
  for (auto n : {195664u, 195663u})
    EXPECT_GE(testing::cold_edges(57600, n, 7798 + 148), 13251u);
  for (auto n : {12047488u, 12047457u}) {
    const auto edges = testing::cold_edges(8294400, n, 536800);
    EXPECT_GE(edges, 536800u);
    EXPECT_LE(edges, 800029u);
  }
  // A tiny miss cannot shrink below the cold edge pool; a huge
  // list confined to one pixel need not grow to a full edge plane.
  EXPECT_GE(testing::cold_edges(57600, 57601, 0), 3600u);
  EXPECT_LE(testing::cold_edges(57600, 576000, 1), 38252u);
  EXPECT_EQ(testing::cold_edges(57600, 576000, 57600), 57600u);
}

TEST(CapacityForecast, OnlyCurrentOverTargetTicketsConsumeSlotBudget) {
  // At 100 us the smaller queues get 57, 8 and 1 cold tickets. There
  // is room for those and the short lists' 14400 after the two pixel
  // planes but no large ticket.
  PoolLimits limits{57600, (57600 + 66 + 14400) * 8, 100'000'000, 65535, true};
  const PoolLimits::Records counts{100, 3600, 0, 0, 0, 97};
  EXPECT_EQ(limits.active_pages()[3], 0u);
  EXPECT_TRUE(limits.fit(counts));  // the old 97 is ignored
  limits.demanded[3] = true;
  EXPECT_FALSE(limits.fit(counts));
  limits.slot_bytes += 97 * 8;
  EXPECT_TRUE(limits.fit(counts));
}

TEST(CapacityForecast, OnePageComesFromTheActualDispatchAndTheSlotsAreJointlyBounded) {
  // The ticket classes share the heads/count slot. Independent role
  // clamps alone would allow BOTH queues even when only one would fit.
  PoolLimits bounds{320 * 180, 1u << 20, 8'000'000'000, 65535, true};
  const auto caps = bounds.ceilings();
  EXPECT_EQ(caps[0], 32768u);
  EXPECT_EQ(caps[1], 16384u);
  EXPECT_EQ(bounds.active_pages()[1], 693u);
  EXPECT_TRUE(bounds.fit({32768, 16384, 32800, 26000, 1, 1}));
  EXPECT_FALSE(bounds.fit({32769, 16384}));
  EXPECT_FALSE(bounds.fit({32768, 16385}));
  EXPECT_FALSE(bounds.fit({32768, 16384, 32800, 35000, 1, 1}));
  // Unspecified roles still use space: 1800 + 113 + 8 + 1 cold tickets, and the short lists' 14400.
  bounds.slot_bytes = (57600 + 1922 + 14400) * 8;
  EXPECT_TRUE(bounds.fit({100}));
  --bounds.slot_bytes;
  EXPECT_FALSE(bounds.fit({100}));
  bounds.slot_bytes = 0;
  bounds.apple = false;
  bounds.bound_ps = 0;
  EXPECT_EQ(bounds.active_pages()[0], 1024u);
  bounds.dispatch_limit = 64;
  EXPECT_EQ(bounds.active_pages()[0], 64u);
  // One ticket per page: the indirect arguments can exceed the
  // limit even when all tickets and both pixel planes fit.
  bounds.dispatch_limit = 1;
  bounds.slot_bytes = (57600 + 7200 + 4 * 40000) * 8;
  EXPECT_TRUE(bounds.fit({100, 0, 40000, 40000, 40000, 20000}));
  EXPECT_FALSE(bounds.fit({100, 0, 40000, 40000, 40000, 40000}));
}

TEST(View3dRecord, RequestSlopeKeepsTheWholeViewAndTheSameTicketBudget) {
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    for (U sheets : {34u, 49u, 64u}) {
      std::optional<std::uint64_t> bytes;
      for (auto count : {CountLinks::Granted, CountLinks::Requested}) {
        testing::with_pressure(trace->device(), 3840, 2160, 1, sheets, false, 8'000'000, [&](InstanceContext& ctx) {
          const auto built = instantiate(ctx);
          ASSERT_TRUE(built.instance) << built.error;
          const auto& unit = built.instance->units.at(0);
          const auto& work = built.instance->works.at(unit.judged.at(0).work);
          EXPECT_EQ(work.implementation, view_implementation(cls, count));
          EXPECT_EQ(work.sizes.counts.at(1).total, 112u * 112);
          EXPECT_EQ(std::ranges::count(unit.passes, PassSite::Kind::Timestamp, &PassSite::kind), 4);
          if (bytes) EXPECT_EQ(*bytes, unit.reservation.total());
          bytes = unit.reservation.total();
        }, false, count);
      }
    }
  }
}

TEST(View3dRecord, NativePressureFitsTimestampStorageIncludingTheComposite) {
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    for (U draws : {1u, 64u}) {
      testing::with_pressure(trace->device(), 3840, 2160, draws, 64 / draws, false, 0, [&](InstanceContext& ctx) {
        const auto built = instantiate(ctx);
        ASSERT_TRUE(built.instance) << built.error;
        const auto& unit = built.instance->units.at(0);
        U dispatches = 0, stamps = 0, renders = 0, writers = 0;
        for (const auto& site : unit.passes) {
          if (site.kind != PassSite::Kind::Work) continue;
          const auto& pass = built.instance->works[site.work].fragment->passes.at(site.tmpl);
          if (pass.kind == gpu::PassKind::Render) ++renders;
          if (pass.name != "tail args") continue;
          ++writers;
          // A measured lower limit on a provisional estimate, not a
          // duration target or a substitute for the native envelope sweep.
          if (cls == gpu::DeviceClass::AppleTile && draws == 64)
            EXPECT_GE(site.estimate_ps, 9'959'000u) << "M2 Pro 64-sheet argument writer";
        }
        EXPECT_EQ(renders, cls == gpu::DeviceClass::VulkanCore ? 3u : 2u) << "beside the films, a render split can spill attachments between encoders";
        EXPECT_EQ(writers, 1u);
        for (const auto& p : unit.graph.passes) {
          if (p.kind == gpu::PassKind::Compute || p.kind == gpu::PassKind::Render) ++dispatches;
          if (p.kind == gpu::PassKind::Timestamp) ++stamps;
        }
        EXPECT_GE(dispatches, 4u);  // the rasters, resolve and opening pick
        EXPECT_EQ(stamps, 2 * dispatches);
        // Native Vulkan answers 64 per list; check even the one-list case.
        EXPECT_LE(stamps, cls == gpu::DeviceClass::AppleTile ? 256u : 64u);
        std::cout << "4K pressure " << gpu::className(cls) << ": " << stamps << " stamps, "
                  << unit.reservation.total() << " frame bytes (trace layout)\n";
      });
    }
  }
}

TEST(View3dRecord, DeepColourChecksTheBackOfTheStackAndEveryOpeningId) {
  constexpr U w = 320, h = 180;
  const auto shot = testing::deep_colour(w, h);
  ASSERT_FALSE(scene::validate_description(*shot.frame, 8).has_errors());
  ASSERT_EQ(scene::scene3_steps(*shot.frame), 1u);
  auto draws = shot.frame->scene3->runs.front().run->draws;
  ASSERT_EQ(draws.size(), 64u);
  std::ranges::sort(draws, std::greater{}, [](const auto& d) { return d.model.front().at[2]; });
  ASSERT_EQ(draws.front().entity, 16u);
  // Independent serial reference for the actual materials, rounded at Y10.
  float rgb[3]{}, t = 1;
  for (const auto& draw : draws) {
    const auto& color = draw.material.base_color;
    for (U k = 0; k < 3; ++k) rgb[k] += t * (color[k] * color[3]);
    t *= 1 - color[3];
  }
  std::vector<U> ids(w * h), linear(4 * w * h);
  std::vector<std::uint8_t> packed(4 * w * h);
  for (U i = 0; i < w * h; ++i) {
    linear[4 * i + 3] = std::bit_cast<U>(1.f);
    packed[4 * i + 3] = 255;
    if (i / w < 83 || i / w >= 97 || i % w < 153 || i % w >= 167) continue;
    ids[i] = draws.front().entity;
    for (U k = 0; k < 3; ++k) {
      const float scale = rgb[k] >= .25f ? 4096.f : 8192.f;
      const float v = std::round(rgb[k] * scale) / scale;
      linear[4 * i + k] = std::bit_cast<U>(v);
      packed[4 * i + k] = std::uint8_t(std::lround(255 * (1.055 * std::pow(v, 1 / 2.4) - .055)));
    }
  }
  const auto check = [&] { return testing::check_deep_colour(w, h, linear, packed, ids); };
  ASSERT_TRUE(check());
  const U i = 84 * w + 154;
  linear[4 * i] ^= 1;  // a red-channel error invisible in the packed result
  EXPECT_FALSE(check());
  linear[4 * i] ^= 1;
  packed[4 * i] = 131;  // omit just the furthest red sheet
  EXPECT_FALSE(check());
  packed[4 * i] = 132;
  ids[0] = 16;
  EXPECT_FALSE(check());
  ids[0] = 0;
  ASSERT_TRUE(check());
  linear.pop_back();
  EXPECT_FALSE(check());
}

TEST(View3dRecord, PressureRejectsAPartialResolveEvenWithTheRightPeakAndCenter) {
  constexpr U w = 320, h = 180;
  std::vector<U> ids(w * h);
  for (U y = 34; y < 146; ++y) std::fill_n(ids.begin() + y * w + 104, 112, 64);
  testing::PressureEvidence sample;
  sample.layers = 64;
  sample.nodes = 112 * 112 * 64;
  const std::span<const U> picks(ids);
  EXPECT_TRUE(sample.matches(picks, w, h, 64));
  EXPECT_FALSE(sample.matches(picks, w, h, 1));
  EXPECT_FALSE(sample.matches(picks.first(picks.size() - 1), w, h, 64));
  ids[35 * w + 105] = 0;  // hot band missing, but both corner and center correct
  EXPECT_FALSE(sample.matches(picks, w, h, 64));
  ids[35 * w + 105] = 64;
  ids[146 * w + 104] = 64;  // one extra row written outside the patch
  EXPECT_FALSE(sample.matches(picks, w, h, 64));
  ids[146 * w + 104] = 0;
  --sample.layers;
  EXPECT_FALSE(sample.matches(picks, w, h, 64));
  sample.layers = 64;
  sample.nodes = 64;
  EXPECT_FALSE(sample.matches(picks, w, h, 64));
}

TEST(View3dRecord, ColdAndLearnedPoolsBothAdmitTheSameShallowView) {
  check_pressure(1, 1, false);
  check_pressure(1, 1, true);
}

TEST(View3dRecord, ConcentratedAndHiddenStacksUseBoundedIndirectPages) {
  check_pressure(64, 1, false);
  check_pressure(1, 64, false);
  check_pressure(512, 1, false);
  check_pressure(1, 512, false);
  check_pressure(1, 512, false, true);
}

// A cut keeps one raster build, one shared pool and one verdict per step.
// Check full-width row coverage in pass order; no 4K device allocation.
void check_rows(const Instance& instance, std::uint64_t bound_ps, bool split, bool control = false) {
  const auto& unit = instance.units.front();
  ASSERT_FALSE(unit.judged.empty());
  ASSERT_NO_FATAL_FAILURE(testing::check_scratch(instance, control));
  std::set<U> extents;
  const bool vulkan = instance.works.at(unit.judged.front().work).implementation == "abuf_px_cs";
  for (const auto& judge : unit.judged) {
    const auto& work = instance.works[judge.work];
    ASSERT_EQ(work.sizes.link_output_bytes.size(), 1u);
    EXPECT_EQ(work.sizes.link_output_bytes.front(), work.sizes.output_bytes);
    ASSERT_EQ(work.sizes.output_bytes.at(0).size(), 4u);
    EXPECT_GT(work.sizes.output_bytes[0][3], 0u);
    U rasters = 0, reports = 0, chunks = 0;
    std::uint64_t row = 0, longest = 0, most = 0;
    for (const auto& site : unit.passes) {
      if (site.kind != PassSite::Kind::Work || site.work != judge.work) continue;
      const auto& pass = work.fragment->passes.at(site.tmpl);
      if (pass.kind == gpu::PassKind::Render) {
        EXPECT_TRUE(site.estimated);
        EXPECT_EQ(row, 0u);
        if (pass.name == "build") {
          // On Vulkan the depth target is the opaque depth that this same pass samples, which it therefore only reads. Apple's sets
          // the sample count and extent only, and is never that one.
          const U p = U(&site - unit.passes.data());
          const auto first = unit.graph.passes.at(p).firstUse;
          const auto& opaque = unit.graph.uses.at(first + site.uses.at(5).at(0));
          const auto& target = vulkan ? opaque : unit.graph.uses.at(first + site.uses.at(10).at(0));
          if (!vulkan) EXPECT_NE(target.slot, opaque.slot);
          EXPECT_EQ(target.access, vulkan ? gpu::Access::Read : gpu::Access::Write);
          EXPECT_EQ(target.stages, gpu::kStageDepthTarget | (vulkan ? gpu::kStageFragment : 0u));
          const auto& tex = unit.graph.slots.at(target.slot).texture;
          EXPECT_EQ(tex.samples, 4u);
          EXPECT_EQ(tex.format, gpu::Format::Depth32Float);
          if (!vulkan) EXPECT_TRUE(tex.usage & gpu::kTexTransient);
          extents.insert(target.slot);
        }
        ++rasters;
      } else if (pass.kind == gpu::PassKind::Compute) {
        ASSERT_TRUE(site.estimated);
        if (bound_ps && site.estimate_ps > bound_ps) {
          if (!vulkan) {
            EXPECT_GT(work.sizes.counts.at(3).total, 0u);
            EXPECT_EQ(work.sizes.counts.at(3).worst, 1u);
            EXPECT_LE(site.estimate_ps, 1000 * hard_dispatch_ns(gpu::DeviceClass::AppleTile));
          }
          EXPECT_TRUE(work.cuts.at(site.tmpl).over);
          EXPECT_EQ(pass.name, "tail");
          EXPECT_FALSE(instance.reports.empty());
        }
        if (pass.name == "addresses") {  // before anything that reads them
          EXPECT_TRUE(vulkan);
          EXPECT_EQ(site.tmpl, 1u);  // but for the words of the light of tiles, which are cleared first
          EXPECT_EQ(row, 0u);
          continue;
        }
        if (pass.name != "resolve") {
          EXPECT_EQ(row, work.height);
          continue;
        }
        EXPECT_EQ(site.chunk.begin, row);
        EXPECT_EQ(site.chunk.index, chunks++);
        EXPECT_GT(site.chunk.end, row);
        longest = std::max(longest, site.chunk.end - row);
        most = std::max(most, site.estimate_ps);
        row = site.chunk.end;
      } else if (pass.name == "report") {
        EXPECT_EQ(row, work.height);
        ++reports;
      }
    }
    EXPECT_EQ(rasters, vulkan ? 3u : 2u);  // opaque, see-through and, on Vulkan, films
    EXPECT_EQ(reports, 1u);
    EXPECT_EQ(row, work.height);
    EXPECT_EQ(chunks > 1, split);
    if (&judge == &unit.judged.front())
      std::cout << "resolve: " << work.width << "x" << work.height << ", bound_ps=" << bound_ps
                << ", chunks=" << chunks << ", longest=" << longest << ", max_ps=" << most << "\n";
  }
  EXPECT_EQ(extents.size(), vulkan ? 1u : unit.judged.size())
      << "on Vulkan the steps draw one after another over the same depth";
}

TEST(View3dRecord, SerialCapacityAdmitsAfterIdleScratchChangesClass) {
  // An idle chunk that is too small to reuse but small enough to
  // survive an ordinary idle trim. No other frame will make room.
  constexpr std::uint64_t mib = 1u << 20;
  gpu::DeviceOptions options;
  options.budgets.frame = 18 * mib;
  options.reclaimThread = false;
  auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::AppleTile, options);
  ASSERT_TRUE(trace);
  auto& d = trace->device();
  auto& budget = d.frameBudget();
  auto old = d.admit(budget, {.scratch = 10 * mib});
  ASSERT_TRUE(old.frame);
  old.frame->release();
  ASSERT_EQ(budget.used(), 0u);
  auto next = testing::serial_admit(d, {.scratch = 12 * mib});
  ASSERT_TRUE(next.frame) << next.what;
  EXPECT_EQ(next.frame->reserved(), 12 * mib);
  next.frame->release();
  EXPECT_TRUE(testing::serial_admit(d, {.scratch = 19 * mib}).refused.never());
  EXPECT_EQ(budget.used(), 0u);
  EXPECT_EQ(d.errorCount(), 0u);
}

enum class Schedule { Default, Tight, Large };
struct Cut {
  bool recycle = false;
  U step = 3;
  U moving_frame = 0;
  bool check_region = false;
};
void check_replay(Fault fault, Schedule schedule = Schedule::Default, bool control = false,
                  Cut cut = {}) {
  const auto [restart, failed_step, moving, check_region] = cut;
  const bool edges_only = fault == Fault::Edge;
  // How many views a stored retry carries (set from the first instance below): with ids asked, the pick is a
  // Readback root whose last write lies in the unit's last segment (graph's L4), so the views judged after it share
  // that segment and a cut there carries only the views judged before it (views_before_pick). Without ids each view
  // keeps its own segment, and the retry carries every view before the one that overflowed.
  U carried_views = failed_step;
  const bool large = schedule == Schedule::Large;
  const bool tight = schedule == Schedule::Tight;
  // Drop only the screen overlay (N5); keep the actual 3D cards and glyphs.
  const perf::w3d::Workload workload({.frames = check_region ? 417u : 317u});
  const auto bytes = workload.snapshot(moving ? moving : 17);
  std::unique_ptr<schema::FrameSnapshotT> snap(flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data())->UnPack());
  if (moving) {
    snap->view->steps.resize(1);
    for (auto& card : snap->tier1->cards) card->plane.resize(1);
  }
  snap->overlay->steps.resize(1);
  snap->overlay->steps.front()->draws.clear();
  flatbuffers::FlatBufferBuilder fb;
  fb.ForceDefaults(true);
  fb.Finish(schema::FrameSnapshot::Pack(fb, snap.get()));
  ir::Diagnostics diagnostics;
  auto desc = scene::describe_snapshot({fb.GetBufferPointer(), fb.GetSize()}, diagnostics);
  ASSERT_TRUE(desc);
  ASSERT_FALSE(scene::validate_description(*desc, 8).has_errors());
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> {
    return workload.resources().at(h);
  };
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  if (control) {
    ASSERT_TRUE(large);
    ASSERT_NO_FATAL_FAILURE(testing::register_undeclared(r));
  } else {
    // Without a list of tiles after the step's record, whose bytes are compared.
    register_view3d(r, restart ? ViewStorage::Recyclable : ViewStorage::Stored, CountLinks::Granted, TileResolve::Never);
  }
  regions::register_composite(r, regions::ViewReads::ActiveTiles);
  const auto registry = r.freeze();
  auto preset = builtin_preset("preview", *registry);
  ASSERT_TRUE(preset);
  auto& s = *preset->settings;
  s.output_width = large ? 3840 : 320;
  s.output_height = large ? 2160 : 180;
  s.shutter_steps = 8;
  s.view_transform = "AgX";
  auto stream = std::make_unique<schema::TuningEntryT>();
  stream->name = "stream_steps";
  stream->value = 1;
  if (!moving) preset->tuning->entries.push_back(std::move(stream));
  if (tight) {
    auto limit = std::make_unique<schema::TuningEntryT>();
    limit->name = "dispatch_ns";
    limit->value = 30'000;
    preset->tuning->entries.push_back(std::move(limit));
  }
  const auto built = build_today(*desc, *registry, {.outputs = {}, .cache_write = false, .ids = !edges_only});
  ASSERT_TRUE(built.graph) << built.errors.front().to_string();
  const auto canon = canonical(*built.graph);
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    if (fault == Fault::Deferred && cls != gpu::DeviceClass::AppleTile) continue;
    auto trace = gpu::trace::TraceDevice::create(cls);
    auto& d = trace->device();
    TestStore cache(d);
    ShapeCache shapes;
    regions::ProducerCounts counts;
    regions::CounterScope scope(&counts);
    auto frame = [&] {
      regions::WorkerScope scope(nullptr, &shapes);
      regions::Producers data;
      data.view = std::make_shared<const FrameData>(desc, s, resources, cache);
      if (moving)
        return std::make_shared<const regions::FrameContext>(desc, s, resources, data, footprint(data.view), true);
      return std::make_shared<const regions::FrameContext>(desc, s, resources, std::move(data));
    }();
    EXPECT_EQ(counts.view_prepares, 1u);
    EXPECT_GT(counts.mesh_upload_bytes, 0u);
    ASSERT_EQ(frame->producers.view->view3d.cards.size(), 9u);
    ASSERT_EQ(frame->producers.view->view3d.steps3d, 8u);
    std::string why;
    auto resolved = resolve_preset(*preset, *registry, cls, d.facts(), &why);
    ASSERT_TRUE(resolved) << why;
    const auto plan = lower(canon.shape, *resolved, *registry);
    ASSERT_TRUE(plan.plan) << plan.error;
    LocalResolver resolver(d, d.derivedBudget());
    resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
    InstanceContext ctx;
    ctx.graph = &*built.graph;
    ctx.canonical = &canon;
    ctx.plan = plan.plan.get();
    ctx.registry = registry;
    ctx.preset = &*resolved;
    ctx.resolver = &resolver;
    ctx.device = &d;
    ctx.frame = frame->context();
    ctx.pipelines = Pipelines::warm(*registry, d, nullptr, &why);
    ASSERT_TRUE(ctx.pipelines) << why;
    {
      // Entity IDs are outside the colour key. Another frame's prepared
      // data must not pass as ours, even with identical colour sections.
      auto changed = std::make_shared<scene::FrameDescription>(*desc);
      auto scene3 = std::make_shared<scene::Scene3>(*desc->scene3);
      auto draws = scene3->runs.front().run->draws;
      ++draws.at(0).entity;
      scene3->runs.front().run = scene::make_run3(std::move(draws));
      changed->scene3 = scene3;
      const regions::FrameContext wrong(changed, s, resources, frame->producers);
      auto mismatched = ctx;
      mismatched.frame = wrong.context();
      auto invalid = instantiate(mismatched);
      ASSERT_FALSE(invalid.instance);
      EXPECT_NE(invalid.error.find("view3d"), std::string::npos) << invalid.error;
      const regions::FrameContext missing(desc, s, resources);
      mismatched.frame = missing.context();
      EXPECT_FALSE(instantiate(mismatched).instance);
      const regions::CompositeFrame fixture(*desc, s);
      mismatched.frame = &fixture;
      EXPECT_FALSE(instantiate(mismatched).instance);
    }
    if (large) {
      const auto inst = instantiate(ctx);
      ASSERT_TRUE(inst.instance) << inst.error;
      ASSERT_EQ(inst.instance->units.size(), 1u);
      ASSERT_EQ(inst.instance->units.front().judged.size(), 8u);
      const bool apple = cls == gpu::DeviceClass::AppleTile;
      ASSERT_NO_FATAL_FAILURE(check_rows(*inst.instance, apple ? 8'000'000'000ull : 0, apple, control));
      if (check_region) {
        const auto& u = inst.instance->units.front();
        const auto r = frame->middle_bounds();
        const auto active = std::uint64_t(r.x1 - r.x0) * (r.y1 - r.y0);
        ASSERT_GT(active, 0u);
        ASSERT_LT(active, 3840u * 2160);
        ASSERT_EQ(std::ranges::count(u.needed, NeededInput::Verdict::Granted, &NeededInput::verdict), 6);
        std::cout << "4K view frame=" << moving << " rect=" << r.x0 << "," << r.y0 << " to "
                  << r.x1 << "," << r.y1 << " active_pixels=" << active
                  << " active_tiles=" << frame->active() << "\n";
        continue;
      }
      if (moving) {
        if (!apple) continue;
        const auto& old = inst.instance->units.front();
        // Metal n4-view3d-capacity at 12fd49f40: all cold views missed
        // nodes. No successfully carried prefix at any of these cuts.
        constexpr U observed[] = {10704543, 10740596, 10781252, 10837054};
        ASSERT_GE(moving, 195u);
        ASSERT_LE(moving, 198u);
        const U n = observed[moving - 195];
        auto base = inst.instance->works.at(old.judged.front().work).capacities.at(0);
        UnitOutcome outcomes(old.graph.segments.size());
        for (const auto& j : old.judged) {
          auto& v = outcomes.at(j.segment).verdict;
          v.retry = true;
          v.demands.push_back({base, n});
        }
        // Same cold projections for both routes. Only the upstream
        // node count is a real demand.
        LocalCapacityTable projected;
        const U e = (n + 15) / 16;
        for (auto [role, value] : {std::pair{"edges", e + (e + 15) / 16}, std::pair{"tail32", n / 9}}) {
          auto id = inst.instance->capacities.at(base);
          id.role = role;
          projected.learn(id, value);
        }
        ctx.capacities = &projected;
        auto after = retry(*inst.instance, std::span(&outcomes, 1), ctx);
        ASSERT_TRUE(after.instance) << after.error;
        ctx.demands = after.instance->demands;
        ASSERT_EQ(ctx.demands.size(), 1u);
        const auto cold = instantiate(ctx);
        ASSERT_TRUE(cold.instance) << cold.error;
        const auto& next = after.instance->units.at(0);
        const auto& fresh = cold.instance->units.at(0);
        ASSERT_EQ(next.judged.size(), 8u);
        ASSERT_EQ(fresh.judged.size(), 8u);
        ASSERT_EQ(next.reservation.total(), fresh.reservation.total());
        ASSERT_EQ(next.reservation.scratch, fresh.reservation.scratch);
        ASSERT_EQ(fresh.reservation.textures, old.reservation.textures);
        ASSERT_EQ(fresh.reservation.readback, old.reservation.readback);
        ASSERT_EQ(fresh.reservation.stream, old.reservation.stream);
        ASSERT_FALSE(std::ranges::any_of(next.graph.slots, &gpu::SlotDecl::carried));
        std::cout << "cold-layout " << moving << " " << restart << " " << old.reservation.scratch
                  << " " << fresh.reservation.scratch << " " << fresh.reservation.stream << " slots";
        for (const auto& slot : next.graph.slots)
          if (slot.kind == gpu::SlotKind::Bytes && slot.memory == gpu::Memory::Scratch)
            std::cout << " " << slot.bytes;
        std::cout << "\n";
        continue;
      }
      if (restart) {
        ASSERT_NO_FATAL_FAILURE(check_recycled(*inst.instance, *ctx.plan));
        ASSERT_NO_FATAL_FAILURE(check_early_overwrite(*inst.instance, *ctx.plan));
        ASSERT_NO_FATAL_FAILURE(check_other_reader(ctx, *desc));
        ASSERT_NO_FATAL_FAILURE(check_other_reader(ctx, *desc, true));
        auto unshared = ctx;
        unshared.reuse_scratch = false;
        const auto off = instantiate(unshared);
        ASSERT_TRUE(off.instance) << off.error;
        const auto& skipped = off.instance->units.front().recycling;
        EXPECT_EQ(skipped.views, 0u);
        EXPECT_NE(skipped.declined.find("reuse is off"), std::string::npos) << skipped.declined;
      }
      std::cout << (restart ? "recycled " : "stored ") << "4K cold W3d 8 views " << gpu::className(cls) << " trace reservation "
                << inst.instance->units.front().reservation.total() << " bytes, 8GiB budget fits "
                << (8ull << 30) / inst.instance->units.front().reservation.total() << " frames\n";
      continue;
    }
    if (!failed_step || (!restart && failed_step == 3)) ASSERT_NO_FATAL_FAILURE(check_pick(*trace, ctx, *desc));
    if (moving && restart) {
      ASSERT_TRUE(frame->local());
      ASSERT_NO_FATAL_FAILURE(check_other_reader(ctx, *desc));
      ASSERT_NO_FATAL_FAILURE(check_other_reader(ctx, *desc, true));
      auto off = ctx;
      off.reuse_scratch = false;
      auto staged = instantiate(off);
      ASSERT_TRUE(staged.instance) << staged.error;
      const auto& unit = staged.instance->units.front();
      ASSERT_EQ(unit.needed.size(), 8u);
      for (const auto& in : unit.needed) EXPECT_EQ(in.verdict, NeededInput::Verdict::NotRecycled);
    }
    auto inst = instantiate(ctx);
    ASSERT_TRUE(inst.instance) << inst.error;
    ASSERT_EQ(inst.instance->units.size(), 1u);
    auto a = d.admit(d.frameBudget(), inst.instance->units.front().reservation);
    ASSERT_TRUE(a.frame) << a.what;
    const U before_pick = edges_only ? 8 : views_before_pick(*inst.instance, *ctx.plan);
    carried_views = std::min(failed_step, before_pick);
    Pools pools{fault, failed_step, restart};
    pools.carried = carried_views;
    {
      const FrameData& data = *frame->producers.view;
      const PreparedView& view = data.view3d;
      const U display = U(view.record_count * sizeof(DrawRecord) + view.display.size() * sizeof(U));
      pools.after = (display + 15) / 16 * 16 - U(view.record_count * sizeof(DrawRecord)) + view.step_places * U(sizeof(abi::Place)) +
                    U(view.looks.size() * sizeof(abi::Look) + data.triangle_ids().chunks * sizeof(abi::Chunk));
      pools.chunks = data.triangle_ids().chunks, pools.copied = data.chunk_count();
      EXPECT_TRUE(data.kept.empty());
    }
    for (bool replay : {false, true}) {
      SCOPED_TRACE(replay ? "replay" : "original");
      const auto& instance = *inst.instance;
      const auto& u = instance.units.front();
      const U prefix = replay && !restart ? carried_views : 0;
      ASSERT_EQ(u.judged.size(), 8 - prefix);
      if (replay) {
        ASSERT_EQ(u.continues, 0u);
        if (auto more = growth(u, *a.frame)) {
          ASSERT_EQ(a.frame->grow(gpu::kWholeFrame, more, nullptr), gpu::Grow::Granted);
        }
      }
      regions::ProducerCounts attempt;
      regions::CounterScope charging(&attempt);
      ASSERT_TRUE(prepare(instance, 0, *a.frame, ctx, &why)) << why;
      const auto& view = frame->producers.view->view3d;
      // The stored path retains the views before the cut that are judged
      // before the pick (carried_views). Recycled views restart at zero,
      // but carry view 0's opening IDs if their segment succeeded.
      const auto each = sizeof(StepUniforms) + sizeof(DrawRecord) * view.record_count +
                        sizeof(CardGlyph) * view.glyphs.size() + sizeof(float) * view.curves.size() +
                        sizeof(U) * view.words.size() + 30 * sizeof(U) +  // seven guarded counters and diagnostics
                        pools.after;
      EXPECT_EQ(attempt.view_stream_bytes, each * (8 - prefix) +
                (edges_only || (replay && failed_step > 0 && before_pick > 0) ? 0 : sizeof(U) * (view.list->entities.size() + view.entities.size())));
      EXPECT_EQ(attempt.view_prepares, 0u);
      EXPECT_EQ(attempt.mesh_upload_bytes, 0u);
      // With IDs the pick is never carried (a Readback root is not kept):
      // each attempt writes it again, from view 0's IDs, carried or not.
      // Without IDs the composite's stream signature is unchanged.
      if (edges_only) EXPECT_EQ(attempt.composite_stream_bytes == 0, replay);
      auto rec = d.record(a.frame, u.graph, u.bindings, u.labels);
      ASSERT_TRUE(record(instance, 0, *rec, d, ctx, &why)) << why;
      EXPECT_EQ(attempt.restricted_views, moving && restart ? 6u : 0u);

      // The retry may record the same geometry without preparing it again.
      // One draw for all that is opaque, one for what is translucent and one for the glyphs, however many meshes there
      // are; the triangles are the chunks', with those that a draw's last one lacks.
      const auto& data = *frame->producers.view;
      const std::uint64_t triangles = 2 * view.glyphs.size() + (std::uint64_t(data.triangle_ids().chunks) << data.triangle_ids().bits);
      EXPECT_EQ(attempt.view_draws, ((data.opaque().count != 0) + (data.translucent().count != 0) + !view.glyphs.empty()) * (8 - prefix));
      EXPECT_EQ(attempt.view_triangles, triangles * (8 - prefix));
      if (fault == Fault::Queue && tight)
        std::cout << gpu::className(cls) << (restart ? " recycle" : " store") << " cut=" << failed_step
                  << " replay=" << replay << " views=" << u.judged.size()
                  << " draws=" << attempt.view_draws << " triangles=" << attempt.view_triangles
                  << " stream=" << attempt.view_stream_bytes << " charge=" << a.frame->reserved() << "\n";

      if (tight) ASSERT_NO_FATAL_FAILURE(check_rows(instance, 30'000'000, true));
      if (restart) {
        ASSERT_NO_FATAL_FAILURE(check_recycled(instance, *ctx.plan));
        if (replay && !edges_only) {
          // Step zero's view IDs and the final pick are separate products.
          // The pick is written *after* the first view's verdict. A Readback
          // root is never kept, so no retry carries it: the first fold step
          // runs again and reads view 0's ids, carried once view 0's segment
          // completed (any cut after step 0).
          const auto& picture = ctx.plan->nodes[ctx.plan->picture];
          const auto view_ids = ctx.plan->nodes[picture.wiring[0][0].node].ids;
          const auto pick = picture.ids;
          ASSERT_TRUE(view_ids && pick);
          U read = 0, written = 0, carried_pick = 0;
          for (U i = 0; i < u.slots.size(); ++i) {
            const auto& slot = u.slots[i];
            if (slot.role == SlotSite::Role::Product && slot.index == *pick && u.graph.slots[i].carried)
              ++carried_pick;
          }
          for (U i = 0; i < u.passes.size(); ++i) {
            const auto& pass = u.passes[i];
            if (pass.kind != PassSite::Kind::Work || pass.tmpl ||
                instance.works[pass.work].node != ctx.plan->picture) continue;
            const auto& decl = u.graph.passes[i];
            for (U j = 0; j < decl.useCount; ++j) {
              const auto& use = u.graph.uses[decl.firstUse + j];
              const auto& slot = u.slots[use.slot];
              if (slot.role != SlotSite::Role::Product) continue;
              if (slot.index == *view_ids) {
                ++read;
                EXPECT_EQ(use.access, gpu::Access::Read);
                EXPECT_EQ(u.graph.slots[use.slot].carried, failed_step >= 1 && before_pick >= 1);
              }
              if (slot.index == *pick && use.access != gpu::Access::Read) ++written;
            }
          }
          EXPECT_EQ(carried_pick, 0u);
          EXPECT_GT(read, 0u);
          EXPECT_EQ(written, read);
        }
      } else {
        ASSERT_NO_FATAL_FAILURE(check_fold(instance, *ctx.plan, prefix));
      }
      ASSERT_NO_FATAL_FAILURE(pools.inject(*trace, *rec, instance, frame->producers.view->view3d, replay));
      std::vector<gpu::SegmentRef> refs;
      for (U k = 0; k < u.graph.segments.size(); ++k) refs.push_back({rec, k});
      UnitOutcome out(refs.size(), {false, gpu::Outcome::Completed, {}});
      rec->onSegment([&](gpu::SegmentEvent& event) {
        const auto k = event.segment();
        out[k] = {true, event.completion().outcome, judge(instance, 0, k, *rec)};
      });
      auto serial = d.submit(refs);
      ASSERT_NE(serial, 0u) << rec->refusal();
      if (replay) {
        cache.clear();
        frame.reset();
        EXPECT_GT(d.residentBudget().used(), 0u);
      }
      trace->completeAll();
      d.wait(serial);
      for (const auto& o : out) {
        ASSERT_TRUE(o.submitted);
        ASSERT_EQ(o.outcome, gpu::Outcome::Completed);
        EXPECT_FALSE(o.verdict.reject);
      }
      if (replay) {
        EXPECT_FALSE(cutoff(out));
      } else {
        ASSERT_EQ(cutoff(out), pools.failed);
        auto again = retry(instance, std::span(&out, 1), ctx);
        ASSERT_TRUE(again.instance) << again.error;
        ASSERT_EQ(again.instance->units.size(), 1u);
        rec.reset();
        refs.clear();
        inst = std::move(again);
      }
    }
    a.frame->release();
    EXPECT_EQ(d.residentBudget().used(), 0u);
    EXPECT_EQ(trace->lifetimeViolations(), 0u) << trace->lastLifetimeViolation();
    EXPECT_EQ(d.errorCount(), 0u);
  }
}

TEST(View3dRecord, W3dReplaysTheViewSuffixAndRestartsTheWholeComposite) {
  check_replay(Fault::NodeAndEdge);
}

TEST(View3dRecord, OnlyPrivateMiddlesGetAGrantIncludingOnQueueReplay) {
  check_replay(Fault::Queue, Schedule::Default, false, {true, 0, 17});
}

TEST(View3dRecord, EdgeOnlyGrowthRewritesTheGuardWithoutResizingPrivateSlots) {
  check_replay(Fault::Edge);
}

TEST(View3dRecord, DeferredAppleQueueRewritesOnlyTheRequestedGrantOnReplay) {
  for (bool recycle : {false, true})
    ASSERT_NO_FATAL_FAILURE(check_replay(Fault::Deferred, Schedule::Tight, false, {recycle, 3}));
}

TEST(View3dRecord, QueueOverflowAloneRegrowsTheTicketStoreAndKeepsThreeViews) {
  check_replay(Fault::Queue);
  check_replay(Fault::Queue, Schedule::Tight);
}

TEST(View3dRecord, RecycleOnlyAfterTheFinalBandAndRestartEveryOverflowFromZero) {
  check_replay(Fault::Queue, Schedule::Large, false, {true, 0});
  ASSERT_NO_FATAL_FAILURE(check_replay(Fault::Edge, Schedule::Tight, false, {true, 3}));
  ASSERT_NO_FATAL_FAILURE(check_replay(Fault::NodeAndEdge, Schedule::Tight, false, {true, 3}));
  for (U k = 0; k < 8; ++k) {
    SCOPED_TRACE(k);
    ASSERT_NO_FATAL_FAILURE(check_replay(Fault::Queue, Schedule::Tight, false, {true, k}));
  }
}

TEST(View3dRecord, StoredRetryKeepsExactlyThePrefixAtEveryCut) {
  for (U k = 0; k < 8; ++k) {
    SCOPED_TRACE(k);
    // With a pick: at most view 0 is carried (check_replay's carried_views).
    ASSERT_NO_FATAL_FAILURE(check_replay(Fault::Queue, Schedule::Tight, false, {false, k}));
    // Without one (a delivery frame asks no ids): every view before the cut is carried.
    ASSERT_NO_FATAL_FAILURE(check_replay(Fault::Edge, Schedule::Tight, false, {false, k}));
  }
}

TEST(View3dRecord, ColdRetryAndReadmissionAtZeroCutHaveTheSameLayout) {
  for (U frame : {195u, 196u, 197u, 198u})
    for (bool recycle : {false, true})
      ASSERT_NO_FATAL_FAILURE(check_replay(Fault::NodeAndEdge, Schedule::Large, false, {recycle, 0, frame}));
}

TEST(View3dRecord, PairedPositionsActuallyGrantSixScissorsAtNativeExtent) {
  for (U frame : {317u, 321u})
    ASSERT_NO_FATAL_FAILURE(check_replay(Fault::NodeAndEdge, Schedule::Large, false, {true, 0, frame, true}));
}

TEST(View3dRecord, DefaultBoundCutsOnlyTheResolveAt4KOnApple) {
  check_replay(Fault::NodeAndEdge, Schedule::Large, true);
  check_replay(Fault::NodeAndEdge, Schedule::Large);
}

TEST(View3dRecord, SplitResolveKeepsOneVerdictAndReplaysOnlyFiveViews) {
  check_replay(Fault::NodeAndEdge, Schedule::Tight);
  check_replay(Fault::Edge, Schedule::Tight);
}

// A pick is a Readback root, and a Readback root's last write lies in its unit's last segment (graph's L4). The
// composite writes the pick at its first fold step, right after view 0, so views 1..n-1 are judged together in the
// last segment. Capacity ids are interned by (kind, implementation, role, preset), with no step, so the merged segment
// holds one view's capacities however many views it judges. Swept over shutter step counts (the builtin presets ask
// for 1, the W3d package for 8, and no preset field bounds it), both view storages and both classes. Pinned at 6.
TEST(View3dRecord, APicksMergedViewsReportOneViewsCapacities) {
  std::size_t most = 0, merged = 0;
  for (U steps : {1u, 2u, 4u, 8u, 16u, 64u}) {
    SCOPED_TRACE(steps);
    const perf::w3d::Workload workload({.frames = 317, .steps = steps});
    const auto bytes = workload.snapshot(17);
    std::unique_ptr<schema::FrameSnapshotT> snap(flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data())->UnPack());
    snap->overlay->steps.resize(1);
    snap->overlay->steps.front()->draws.clear();
    flatbuffers::FlatBufferBuilder fb;
    fb.ForceDefaults(true);
    fb.Finish(schema::FrameSnapshot::Pack(fb, snap.get()));
    ir::Diagnostics diagnostics;
    auto desc = scene::describe_snapshot({fb.GetBufferPointer(), fb.GetSize()}, diagnostics);
    ASSERT_TRUE(desc);
    const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> {
      return workload.resources().at(h);
    };
    for (auto storage : {ViewStorage::Stored, ViewStorage::Recyclable}) {
      Registry r;
      register_today_kinds(r);
      register_engine_forms(r);
      register_graph_tuning(r);
      register_view3d(r, storage);
      regions::register_composite(r);
      const auto registry = r.freeze();
      auto preset = builtin_preset("preview", *registry);
      ASSERT_TRUE(preset);
      auto& settings = *preset->settings;
      settings.output_width = 320;
      settings.output_height = 180;
      settings.shutter_steps = steps;
      settings.view_transform = "AgX";
      const auto built = build_today(*desc, *registry, {.outputs = {}, .cache_write = false, .ids = true});
      ASSERT_TRUE(built.graph) << built.errors.front().to_string();
      const auto canon = canonical(*built.graph);
      for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
        auto trace = gpu::trace::TraceDevice::create(cls);
        auto& d = trace->device();
        TestStore cache(d);
        ShapeCache shapes;
        regions::WorkerScope scope(nullptr, &shapes);
        regions::Producers data;
        data.view = std::make_shared<const FrameData>(desc, settings, resources, cache);
        const regions::FrameContext frame(desc, settings, resources, std::move(data));
        std::string why;
        auto resolved = resolve_preset(*preset, *registry, cls, d.facts(), &why);
        ASSERT_TRUE(resolved) << why;
        const auto plan = lower(canon.shape, *resolved, *registry);
        ASSERT_TRUE(plan.plan) << plan.error;
        LocalResolver resolver(d, d.derivedBudget());
        resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
        InstanceContext ctx;
        ctx.graph = &*built.graph;
        ctx.canonical = &canon;
        ctx.plan = plan.plan.get();
        ctx.registry = registry;
        ctx.preset = &*resolved;
        ctx.resolver = &resolver;
        ctx.device = &d;
        ctx.frame = frame.context();
        ctx.pipelines = Pipelines::warm(*registry, d, nullptr, &why);
        ASSERT_TRUE(ctx.pipelines) << why;
        const auto inst = instantiate(ctx);
        ASSERT_TRUE(inst.instance) << inst.error;
        ASSERT_EQ(inst.instance->units.size(), 1u);
        const auto& u = inst.instance->units.front();
        ASSERT_EQ(u.judged.size(), steps);
        // The rule: no segment ends after the pick's last write, so every view after view 0 is judged in the last.
        const U last = U(u.graph.segments.size() - 1);
        const auto before = judged_before_pick(*inst.instance, *ctx.plan);
        for (std::size_t i = 0; i < u.judged.size(); ++i)
          if (!before[i]) EXPECT_EQ(u.judged[i].segment, last) << "judged " << i;
        merged = std::max<std::size_t>(merged, std::ranges::count(before, false));
        for (const auto& j : u.judged) {
          std::set<U> caps;
          for (const auto& k : u.judged)
            if (k.segment == j.segment)
              caps.insert(inst.instance->works[k.work].capacities.begin(), inst.instance->works[k.work].capacities.end());
          most = std::max(most, caps.size());
        }
      }
    }
  }
  std::cout << "pick frames: at most " << most << " distinct capacities in a judged segment, with up to " << merged << " views judged in the last segment\n";
  EXPECT_GT(merged, 8u);  // the sweep reached a segment judging many views
  EXPECT_EQ(most, 7u);
}

TEST(View3dRecord, RefusedLinksStillClassifyTheRequestedStack) {
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_view3d(r, ViewStorage::Stored, CountLinks::Requested);
  const auto* impl = r.implementation("engine.view3d", "abuf_requested.metal");
  ASSERT_TRUE(impl && impl->exec.judge);
  // Only 8 links fit. Request-counting still knows a 513-link stack
  // needs a tail4096 ticket, even if the cold target reserved none.
  std::array<U, 30> data{64,64,(513 - 8) * 8,0, 0,16,0,0, 0,0};
  // Edges from partial shallow lists are not a proven lower bound.
  // Even an overflow there must not poison the next fit.
  data[4] = 16;
  data[6] = 16 * 100;
  data[24] = 2;
  const std::span<const std::byte> words[]{std::as_bytes(std::span(data))};
  const auto failed = impl->exec.judge(0, words);
  ASSERT_EQ(failed.count, 2u);
  EXPECT_EQ(failed.overflows[0].demand, 513u);
  EXPECT_EQ(failed.overflows[1].capacity, 5u);
  EXPECT_EQ(failed.overflows[1].demand, 1u);
  // Two 33-link stacks and one ticket of room.
  data[24] = 0;
  data[14] = data[15] = data[16] = 2;
  data[2] = (66 - 8) * 8;
  auto retry = impl->exec.judge(0, words);
  ASSERT_EQ(retry.count, 2u);
  EXPECT_EQ(retry.overflows[0].demand, 66u);
  EXPECT_EQ(retry.overflows[1].demand, 2u);
  data[9] = 1;
  retry = impl->exec.judge(0, words);
  ASSERT_EQ(retry.count, 1u);
  EXPECT_EQ(retry.overflows[0].demand, UINT64_MAX);
}

TEST(View3dRecord, GuardedDemandsAreReportedInRecordsNotWords) {
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_view3d(r);
  const auto* impl = r.implementation("engine.view3d", "abuf_px_cs");
  ASSERT_TRUE(impl && impl->exec.judge);
  std::array<U, 30> data{80,80,24,0, 160,160,16,0, 5,0};
  const std::span<const std::byte> words[]{std::as_bytes(std::span(data))};
  auto v = impl->exec.judge(0, words);
  // Complementary coverage can erase every edge once the missing
  // links arrive. Never carry the partial sample demand as a minimum.
  ASSERT_EQ(v.count, 1u);
  EXPECT_EQ(v.overflows[0].capacity, 0u);
  EXPECT_EQ(v.overflows[0].demand, 13u);
  data[2] = 0;
  v = impl->exec.judge(0, words);
  ASSERT_EQ(v.count, 1u);
  EXPECT_EQ(v.overflows[0].capacity, 1u);
  EXPECT_EQ(v.overflows[0].demand, 11u);
  data[6] = 0;
  EXPECT_TRUE(impl->exec.judge(0, words).fits());
  data[11] = 20;
  data[10] = 22;  // in-flight overshoot does not set demand
  data[12] = 8;
  auto q = impl->exec.judge(0, words);
  ASSERT_EQ(q.count, 1u);
  EXPECT_EQ(q.overflows[0].capacity, 2u);
  EXPECT_EQ(q.overflows[0].demand, 14u);
  data[12] = 0;
  data[27] = 32;  // the short lists' queue: sixteen tickets of room, 21 asked for
  data[28] = 10;
  q = impl->exec.judge(0, words);
  ASSERT_EQ(q.count, 1u);
  EXPECT_EQ(q.overflows[0].capacity, 6u);
  EXPECT_EQ(q.overflows[0].demand, 21u);
  data[28] = 0;
  data[24] = 2;  // injected zero grant on Vulkan: not an Apple deferral
  q = impl->exec.judge(0, words);
  ASSERT_EQ(q.count, 1u);
  EXPECT_EQ(q.overflows[0].capacity, 5u);
  EXPECT_EQ(q.overflows[0].demand, UINT64_MAX);
  // A real 4097-link stack can present as 1024 successful nodes
  // in a failed fill. Its temporary class must not poison the retry.
  data[0] = data[1] = 1024 * 8;
  data[2] = (4097 - 1024) * 8;
  q = impl->exec.judge(0, words);
  ASSERT_EQ(q.count, 1u);
  EXPECT_EQ(q.overflows[0].capacity, 0u);
  EXPECT_EQ(q.overflows[0].demand, 4097u);
  data[9] = 1;
  q = impl->exec.judge(0, words);
  ASSERT_EQ(q.count, 1u);
  EXPECT_EQ(q.overflows[0].demand, UINT64_MAX);
  EXPECT_FALSE(impl->exec.judge(0, words).fits());  // never accept a truncated list
}

}  // namespace
}  // namespace palladion::render::view3d
