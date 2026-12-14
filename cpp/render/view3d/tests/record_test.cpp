#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <iostream>

#include "palladion/gpu/trace.h"
#include "pressure_graph.h"
#include "store.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/view3d/view.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/regions/worker.h"
#include "palladion/scene/bridge.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;

// The prefix survives as complete Y10 inputs, not as the previous accumulator.
// Check what each pass actually reads, not just the logical graph's wiring.
void check_fold(const Instance& instance, const Plan& plan, bool replay) {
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
      if (slot.role != SlotSite::Role::Product || plan.products[slot.index].form != kY10) continue;
      EXPECT_EQ(use.access, gpu::Access::Read);
      EXPECT_EQ(slot.node, views[next].node) << "step " << next;
      EXPECT_EQ(u.graph.slots[use.slot].carried, replay && next < 3);
      mask |= 1u << slot.component;
    }
    EXPECT_EQ(mask, 0b10111u);  // OW, S, edge and store, not depth
    if (++next == views.size()) {
      row += band.height;
      next = 0;
    }
  }
  EXPECT_EQ(next, 0u);
  ASSERT_FALSE(u.judged.empty());
  EXPECT_EQ(row, instance.works[u.judged.front().work].height);
}

struct Pools {
  bool edges_only;
  U failed = UINT32_MAX, nodes = 0, edges = 0;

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
      std::array<U, 10> report{};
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
          const auto expected = role == "step"
              ? std::as_bytes(std::span(view.steps).subspan(k, 1))
              : std::as_bytes(std::span(view.records).subspan(std::size_t(k) * view.record_count, view.record_count));
          const auto actual = trace.bytes(rec, i);
          ASSERT_EQ(actual.size(), expected.size());
          EXPECT_EQ(std::memcmp(actual.data(), expected.data(), actual.size()), 0) << role << " of step " << k;
          ++uploads;
        }
      }
      EXPECT_EQ(uploads, 2u);
      ASSERT_GT(report[1], 0u);
      ASSERT_GT(report[5], 0u);
      // The initial counter consumed by the GPU must describe the actual
      // output allocation even when no private slot changes on a retry.
      U stores = 0;
      for (U i = 0; i < u.slots.size(); ++i) {
        const auto& slot = u.slots[i];
        if (slot.role == SlotSite::Role::Product && slot.node == work.node && slot.component == 4) {
          ++stores;
          EXPECT_EQ(u.graph.slots[i].bytes, std::uint64_t(report[5]) * sizeof(U)) << "edge store, step " << k;
        }
      }
      ASSERT_EQ(stores, 1u);
      if (!replay && k == 3) {
        failed = j.segment;
        if (!edges_only) {
          report[0] = report[1];
          report[2] = 24;  // three more fragments
        }
        nodes = report[1] + report[2];
      }
      if (!replay && k == (edges_only ? 3u : 6u)) {
        report[4] = report[5];
        report[6] = 32;  // two more unresolved pixels
        edges = report[5] + report[6];
      }
      if (replay) {
        EXPECT_EQ(report[1], nodes);
        EXPECT_EQ(report[5], edges);
      }
      std::memcpy(b.data(), report.data(), sizeof report);
    }
    for (U k = 0; k < rendered.size(); ++k) EXPECT_EQ(rendered[k], !replay || k >= 3) << k;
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
        const std::array<U, 10> report{0, 8, 0, 0, 0, 16, 0, 0, 0, 0};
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
    draw.model[0][12] = -3.5f;
    draw.model[1][12] = -1;
    draw.model[2][12] = 2.5f;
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

// A full view and an allocation high-water mark are different evidence.
// 512 layers on 112 x 112 pixels fit the initial 4K pool but the resolve
// walks each list once per eight layers. Check both instancing and one mesh.
void check_pressure(U draws, U sheets, bool learned) {
  const bool deep = draws * sheets > 1;
  const U width = deep ? 3840 : 320, height = deep ? 2160 : 180;
  const auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::AppleTile);
  auto& device = trace->device();
  testing::with_pressure(device, width, height, draws, sheets, learned, deep ? 0 : 100'000,
                         [&](InstanceContext& ctx) {
    const auto inst = instantiate(ctx);
    if (draws * sheets == 512) {
      // Even ONE full row costs 112 * 512 * 64 node visits at 3000 ps each.
      // The current row-only implementation cannot dispatch it under 8 ms.
      ASSERT_FALSE(inst.instance);
      ASSERT_TRUE(inst.refusal) << inst.error;
      const auto& why = *inst.refusal;
      ASSERT_EQ(why.kind, Refusal::Kind::DispatchBound);
      const auto& views = ctx.plan->nodes.at(ctx.plan->picture).wiring.at(0);
      ASSERT_EQ(views.size(), 1u);
      ASSERT_EQ(why.node, views.front().node);
      const auto& view = ctx.plan->nodes.at(why.node);
      ASSERT_EQ(view.shape.kind, "engine.view3d");
      ASSERT_EQ(view.ids_fragments.size(), 1u);
      EXPECT_EQ(view.ids_fragments.front().passes.at(why.pass).name, "resolve");
      EXPECT_EQ(why.bound_ps, 8'000'000'000ull);
      EXPECT_GT(why.estimate_ps, why.bound_ps);
      EXPECT_NE(inst.error.find("resolve"), std::string::npos) << inst.error;
      EXPECT_TRUE(trace->submitted().empty());
    } else {
      ASSERT_TRUE(inst.instance) << inst.error;
      const auto& unit = inst.instance->units.front();
      ASSERT_EQ(unit.judged.size(), 1u);
      const auto& work = inst.instance->works[unit.judged.front().work];
      U parts = 0;
      for (const auto& site : unit.passes) {
        if (site.kind != PassSite::Kind::Work || site.work != unit.judged.front().work) continue;
        if (work.fragment->passes.at(site.tmpl).name != "resolve") continue;
        EXPECT_LE(site.estimate_ps, deep ? 8'000'000'000ull : 100'000'000ull);
        ++parts;
      }
      EXPECT_GT(parts, 0u);
      if (deep) {
        // One full row of the 64-sheet patch: at least 112 * 64 * 8 visits.
        const auto& counts = work.sizes.counts;
        const auto visits = std::ranges::find(counts, "visits", &Count::name);
        ASSERT_NE(visits, counts.end());
        ASSERT_TRUE(visits->worst);
        EXPECT_GE(*visits->worst, 112u * 64 * 8);
        EXPECT_GT(parts, 1u);
        std::cout << "64 sheets: chunks=" << parts << ", worst visits=" << *visits->worst << "\n";
      }
    }
  });
}

TEST(View3dRecord, NativePressureFitsTimestampStorageIncludingTheComposite) {
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    for (U draws : {1u, 64u}) {
      testing::with_pressure(trace->device(), 3840, 2160, draws, 64 / draws, false, 0, [&](InstanceContext& ctx) {
        const auto built = instantiate(ctx);
        ASSERT_TRUE(built.instance) << built.error;
        const auto& unit = built.instance->units.at(0);
        U dispatches = 0, stamps = 0;
        for (const auto& p : unit.graph.passes) {
          if (p.kind == gpu::PassKind::Compute || p.kind == gpu::PassKind::Render) ++dispatches;
          if (p.kind == gpu::PassKind::Timestamp) ++stamps;
        }
        EXPECT_GE(dispatches, 4u);  // two rasters, resolve and opening pick
        EXPECT_EQ(stamps, 2 * dispatches);
        // Native Vulkan answers 64 per list; check even the one-list case.
        EXPECT_LE(stamps, cls == gpu::DeviceClass::AppleTile ? 256u : 64u);
        std::cout << "4K pressure " << gpu::className(cls) << ": " << stamps << " stamps, "
                  << unit.reservation.total() << " frame bytes (trace layout)\n";
      });
    }
  }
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

TEST(View3dRecord, ConcentratedOverlapCostsPageWalksEvenInTheInitialPool) {
  check_pressure(64, 1, false);
  check_pressure(1, 64, false);
  check_pressure(512, 1, false);
  check_pressure(1, 512, false);
}

// A cut keeps one raster build, one shared pool and one verdict per step.
// Check full-width row coverage in pass order; no 4K device allocation.
void check_rows(const Instance& instance, std::uint64_t bound_ps, bool split) {
  const auto& unit = instance.units.front();
  ASSERT_FALSE(unit.judged.empty());
  for (const auto& judge : unit.judged) {
    const auto& work = instance.works[judge.work];
    ASSERT_EQ(work.sizes.link_output_bytes.size(), 1u);
    EXPECT_EQ(work.sizes.link_output_bytes.front(), work.sizes.output_bytes);
    ASSERT_EQ(work.sizes.output_bytes.at(0).size(), 5u);
    EXPECT_GT(work.sizes.output_bytes[0][4], 0u);
    U rasters = 0, reports = 0, chunks = 0;
    std::uint64_t row = 0, longest = 0, most = 0;
    for (const auto& site : unit.passes) {
      if (site.kind != PassSite::Kind::Work || site.work != judge.work) continue;
      const auto& pass = work.fragment->passes.at(site.tmpl);
      if (pass.kind == gpu::PassKind::Render) {
        EXPECT_TRUE(site.estimated);
        EXPECT_EQ(row, 0u);
        ++rasters;
      } else if (pass.kind == gpu::PassKind::Compute) {
        ASSERT_TRUE(site.estimated);
        if (bound_ps) EXPECT_LE(site.estimate_ps, bound_ps);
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
    EXPECT_EQ(rasters, 2u);
    EXPECT_EQ(reports, 1u);
    EXPECT_EQ(row, work.height);
    EXPECT_EQ(chunks > 1, split);
    if (&judge == &unit.judged.front())
      std::cout << "resolve: " << work.width << "x" << work.height << ", bound_ps=" << bound_ps
                << ", chunks=" << chunks << ", longest=" << longest << ", max_ps=" << most << "\n";
  }
}

enum class Schedule { Default, Tight, Large };
void check_replay(bool edges_only, Schedule schedule = Schedule::Default) {
  const bool large = schedule == Schedule::Large;
  const bool tight = schedule == Schedule::Tight;
  // Drop only the screen overlay (N5); keep the actual 3D cards and glyphs.
  const perf::w3d::Workload workload;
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
  ASSERT_FALSE(scene::validate_description(*desc, 8).has_errors());
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> {
    return workload.resources().at(h);
  };
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  register_view3d(r);
  regions::register_composite(r);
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
  preset->tuning->entries.push_back(std::move(stream));
  if (tight) {
    auto limit = std::make_unique<schema::TuningEntryT>();
    limit->name = "dispatch_ns";
    limit->value = 50'000;
    preset->tuning->entries.push_back(std::move(limit));
  }
  const auto built = build_today(*desc, *registry, {.outputs = {}, .cache_write = false, .ids = !edges_only});
  ASSERT_TRUE(built.graph) << built.errors.front().to_string();
  const auto canon = canonical(*built.graph);
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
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
      ++scene3->draws.at(0).entity;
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
      ASSERT_NO_FATAL_FAILURE(check_rows(*inst.instance, apple ? 8'000'000'000ull : 0, apple));
      continue;
    }
    ASSERT_NO_FATAL_FAILURE(check_pick(*trace, ctx, *desc));
    auto inst = instantiate(ctx);
    ASSERT_TRUE(inst.instance) << inst.error;
    ASSERT_EQ(inst.instance->units.size(), 1u);
    auto a = d.admit(d.frameBudget(), inst.instance->units.front().reservation);
    ASSERT_TRUE(a.frame) << a.what;
    Pools pools{edges_only};
    for (bool replay : {false, true}) {
      SCOPED_TRACE(replay ? "replay" : "original");
      const auto& instance = *inst.instance;
      const auto& u = instance.units.front();
      ASSERT_EQ(u.judged.size(), replay ? 5u : 8u);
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
      // The retry regenerates five steps, not the full eight. It doesn't
      // upload the opening step's entity table or repeat the CPU view.
      const auto each = sizeof(StepUniforms) + sizeof(DrawRecord) * view.record_count +
                        sizeof(CardGlyph) * view.glyphs.size() + sizeof(float) * view.curves.size() +
                        sizeof(U) * view.words.size() + 10 * sizeof(U);  // two guarded counters and diagnostics
      EXPECT_EQ(attempt.view_stream_bytes, each * (replay ? 5 : 8) + (replay || edges_only ? 0 : sizeof(U) * view.entities.size()));
      EXPECT_EQ(attempt.view_prepares, 0u);
      EXPECT_EQ(attempt.mesh_upload_bytes, 0u);
      // With IDs, the retry can carry the opening pick and lose its IDs
      // demand. Without IDs the composite's stream signature is unchanged.
      if (edges_only) EXPECT_EQ(attempt.composite_stream_bytes == 0, replay);
      auto rec = d.record(a.frame, u.graph, u.bindings, u.labels);
      ASSERT_TRUE(record(instance, 0, *rec, d, ctx, &why)) << why;

      if (tight) ASSERT_NO_FATAL_FAILURE(check_rows(instance, 50'000'000, true));
      ASSERT_NO_FATAL_FAILURE(check_fold(instance, *ctx.plan, replay));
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
  check_replay(false);
}

TEST(View3dRecord, EdgeOnlyGrowthRewritesTheGuardWithoutResizingPrivateSlots) {
  check_replay(true);
}

TEST(View3dRecord, DefaultBoundCutsOnlyTheResolveAt4KOnApple) {
  check_replay(false, Schedule::Large);
}

TEST(View3dRecord, SplitResolveKeepsOneVerdictAndReplaysOnlyFiveViews) {
  check_replay(false, Schedule::Tight);
  check_replay(true, Schedule::Tight);
}

TEST(View3dRecord, GuardedDemandsAreReportedInRecordsNotWords) {
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_view3d(r);
  const auto* impl = r.implementation("engine.view3d", "abuf_px_cs");
  ASSERT_TRUE(impl && impl->exec.judge);
  std::array<U, 10> data{80,80,24,0, 160,160,16,0, 5,0};
  const std::span<const std::byte> words[]{std::as_bytes(std::span(data))};
  auto v = impl->exec.judge(0, words);
  ASSERT_EQ(v.count, 2u);
  EXPECT_EQ(v.overflows[0].demand, 13u);
  EXPECT_EQ(v.overflows[1].demand, 11u);
  data[2] = data[6] = 0;
  EXPECT_TRUE(impl->exec.judge(0, words).fits());
  data[9] = 1;
  EXPECT_FALSE(impl->exec.judge(0, words).fits());  // never accept a truncated list
}

}  // namespace
}  // namespace palladion::render::view3d
