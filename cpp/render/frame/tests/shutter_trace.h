// CPU-only size comparison. Instantiate, never admit, record or execute.
// Actual W-3d view sizes and motion composite. The sizing fixture for
// screen ink accounts for two streams from the stock width-64 builder.
#include <iostream>
#include <map>

#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/render/view3d/view.h"
#include "../../view3d/tests/store.h"
#include "shutter_order.h"
#include "shutter_sink.h"

namespace {

TEST(ShutterSeam, DISABLED_TraceCharge) {
  using namespace palladion;
  using namespace graph;
  namespace rg = render::regions;
  namespace v3 = render::view3d;
  namespace t0 = render::tier0;
  constexpr uint32_t w = 3840, h = 2160;
  const perf::w3d::Workload shot;
  const auto bytes = shot.snapshot(17);
  ir::Diagnostics diagnostics;
  const auto desc = sc::describe_snapshot(bytes, diagnostics);
  ASSERT_TRUE(desc);
  const auto rows = exception_rows(*desc, w, h);
  const auto first = std::find(rows.begin(), rows.end(), true);
  const auto end = std::find(first, rows.end(), false);
  ASSERT_EQ(std::find(end, rows.end(), true), rows.end());
  const rg::OverlayRows band{rg::U(first - rows.begin()), rg::U(end - rows.begin())};
  ASSERT_EQ(band.end - band.first, 24u);
  const rg::ResourceFn lookup = [&](const ir::Hash& hash) -> std::span<const uint8_t> {
    return shot.resources().at(hash);
  };
  t0::OverlayLists lists;
  t0::overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()), w, h,
                    [&](const schema::Hash256& s) {
                      ir::Hash hash;
                      std::memcpy(hash.bytes.data(), s.bytes()->data(), 32);
                      return lookup(hash);
                    }, t0::kFlattenTolerance, lists);
  t0::ThreadPool pool(1);
  t0::StripBuilder builder(pool);
  std::map<ir::Hash, std::vector<uint64_t>> sizes;
  std::map<ir::Hash, uint64_t> groups;
  ASSERT_EQ(lists.steps.size(), desc->overlay.size());
  for (size_t i = 0; i < lists.steps.size(); ++i) {
    t0::StripBuffer b;
    builder.build(lists.steps[i], {}, b);
    const auto words = b.tiles.size() + b.commands.size() + b.data.size() + b.simple.size() + b.complex.size();
    ASSERT_EQ(b.wide_w, 64);  // one wide tile per group
    groups[desc->overlay[i]->hash] = b.simple.size() + b.complex.size();
    sizes[desc->overlay[i]->hash] = {4 * words, sizeof(t0::Paint) * b.paints.size()};
  }
  ASSERT_EQ(sizes.size(), 8u);
  for (auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    auto& d = trace->device();
    v3::TestStore store(d);
    std::array<std::array<gpu::Reservation, 2>, 2> baseline{};
    for (bool cycle_ink : {false, true}) for (bool recycle : {false, true}) {
      Registry r;
      register_today_kinds(r);
      register_engine_forms(r);
      register_graph_tuning(r);
      rg::register_composite(r);
      v3::register_view3d(r, recycle ? v3::ViewStorage::Recyclable : v3::ViewStorage::Stored);
      Implementation ink;
      ink.id = "fixture.shutter.strips";
      ink.kind = "engine.overlay2d";
      ink.forms = {rg::kOverlay, kIds, {}};
      ink.classes = {cls};
      ink.exec.plan = [cycle_ink](std::span<const NodeShape> shape, const PlanContext&) {
        Fragment part;
        part.recyclable = cycle_ink;
        part.slots = {{"words", gpu::SlotKind::Bytes, gpu::Memory::Stream},
                      {"paints", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
        PassTemplate pass;
        pass.name = "overlay size only";
        // Provisional 0.2 ms + 5 us/group as in daceae61d's cut model;
        // this graph revision takes ps, not the new fs representation.
        pass.cut = CutAxis{"groups", 1, std::nullopt};
        pass.cost.emplace();
        pass.cost->fixed_ps = 200'000'000;
        pass.cost->unit_ps = 5'000'000;
        for (unsigned k : {0u, 1u}) pass.uses.push_back({SlotRef::own(k), gpu::Access::Read, gpu::kStageCompute});
        pass.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
        if (shape[0].ids) pass.uses.push_back({SlotRef::output(Port::Ids), gpu::Access::Write, gpu::kStageCompute});
        part.passes.push_back(pass);
        return part;
      };
      ink.exec.sizes = [&](const SizeContext& c) {
        Sizes s;
        const auto hash = c.nodes[0]->params[0].hash;
        s.slots = sizes.at(hash);
        s.counts = {{"groups", groups.at(hash), std::nullopt}};
        return s;
      };
      std::string why;
      ASSERT_TRUE(r.add_implementation(ink, &why)) << why;
      ASSERT_TRUE(r.prefer(ink.kind, cls, {ink.id}, &why)) << why;
      for (bool video : {false, true}) ASSERT_NO_FATAL_FAILURE(shutter_sink::add(r, cls, video));
      const auto reg = r.freeze();
      auto preset = builtin_preset("preview", *reg);
      ASSERT_TRUE(preset);
      auto& s = *preset->settings;
      s.output_width = w;
      s.output_height = h;
      s.samples_3d = 4;
      s.shutter_steps = 8;
      s.view_transform = "AgX";
      const auto resolved = resolve_preset(*preset, *reg, cls, d.facts(), &why);
      ASSERT_TRUE(resolved) << why;
      const auto built = build_today(*desc, *reg, {.outputs = {}, .cache_write = false, .ids = true});
      ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
      const auto canon = canonical(*built.graph);
      const auto plan = graph::lower(canon.shape, *resolved, *reg);
      ASSERT_TRUE(plan.plan) << plan.error;
      rg::Producers producers;
      producers.view = std::make_shared<const v3::FrameData>(desc, s, lookup, store);
      gpu::Reservation original;
      for (bool mixed : {false, true}) {
        const rg::FrameContext frame(desc, s, lookup, producers, {}, true,
                                     mixed ? std::optional{band} : std::nullopt);
        LocalResolver resolver(d, d.derivedBudget());
        resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
        InstanceContext ctx;
        ctx.graph = &*built.graph;
        ctx.canonical = &canon;
        ctx.plan = plan.plan.get();
        ctx.registry = reg;
        ctx.preset = &*resolved;
        ctx.resolver = &resolver;
        ctx.device = &d;
        ctx.frame = frame.context();
        const auto made = instantiate(ctx);
        ASSERT_TRUE(made.instance) << made.error;
        ASSERT_EQ(made.instance->units.size(), 1u);
        const auto& unit = made.instance->units.front();
        ASSERT_EQ(unit.judged.size(), 8u);
        EXPECT_EQ(unit.recycling.views, 8u * (unsigned(recycle) + unsigned(cycle_ink))) << unit.recycling.declined;
        EXPECT_EQ(unit.recycling.groups, unsigned(recycle) + unsigned(cycle_ink));
        const auto impl = [&](auto i) -> const auto& { return made.instance->works.at(i).implementation; };
        ASSERT_EQ(std::ranges::count(unit.works, ink.id, impl), 8);
        shutter_order::Counts seen;
        ASSERT_TRUE(shutter_order::verify(*made.instance, *ctx.plan, cycle_ink, recycle, seen));
        EXPECT_EQ(seen.chunks, cls == gpu::DeviceClass::AppleTile ? 168u : 8u);
        EXPECT_EQ(seen.screen, cycle_ink ? 1u : 8u);
        EXPECT_EQ(seen.scene, recycle ? 5u : 40u);
        if (cycle_ink && mixed) ASSERT_NO_FATAL_FAILURE(shutter_order::poison(*made.instance, *ctx.plan, recycle));
        const auto& q = unit.reservation;
        auto& ref = baseline[recycle][mixed];
        if (!cycle_ink) ref = q;
        else {
          EXPECT_EQ(q.scratch + 7ull * w * h * 16, ref.scratch);
          EXPECT_EQ(q.textures, ref.textures);
          EXPECT_EQ(q.stream, ref.stream);
          EXPECT_EQ(q.readback, ref.readback);
        }
        std::cout << gpu::className(cls) << " ink=" << cycle_ink << " recycle=" << recycle << " mixed=" << mixed
                  << " scratch=" << q.scratch << " stream=" << q.stream << " textures=" << q.textures
                  << " readback=" << q.readback << " total=" << q.total() << " charge=" << d.frameCharge(q) << '\n';
        if (!mixed) original = q;
        else {
          EXPECT_EQ(q.scratch + 32ull * w * (h - (band.end - band.first)), original.scratch);
          EXPECT_EQ(q.textures, original.textures);
          EXPECT_EQ(q.readback, original.readback);
          EXPECT_EQ(q.stream, original.stream);
          EXPECT_LE(d.frameCharge(q), d.frameCharge(original));
          ASSERT_NO_FATAL_FAILURE(shutter_sink::probe(ctx, *desc, cycle_ink, recycle));
          ASSERT_NO_FATAL_FAILURE(shutter_order::replay(*made.instance, ctx, cycle_ink, recycle));
          if (!cycle_ink || !recycle) continue;
          // A repeated screen element is two reads of one product, not
          // a second private lifetime. Y10 is independent of that proof.
          auto repeated = std::make_shared<sc::FrameDescription>(*desc);
          repeated->overlay.at(7) = repeated->overlay.at(3);
          std::vector<ir::Hash> hashes;
          for (const auto& step : repeated->overlay) hashes.push_back(step->hash);
          repeated->digest = sc::sections_digest(repeated->view->hash, repeated->scene3->hash, hashes);
          const auto other = build_today(*repeated, *reg, {.outputs = {}, .cache_write = false, .ids = true});
          ASSERT_TRUE(other.graph);
          const auto canonical_other = canonical(*other.graph);
          const auto lower_other = graph::lower(canonical_other.shape, *resolved, *reg);
          ASSERT_TRUE(lower_other.plan) << lower_other.error;
          rg::Producers altered;
          altered.view = std::make_shared<const v3::FrameData>(repeated, s, lookup, store);
          const rg::FrameContext control(repeated, s, lookup, altered, {}, true, band);
          auto other_ctx = ctx;
          other_ctx.graph = &*other.graph;
          other_ctx.canonical = &canonical_other;
          other_ctx.plan = lower_other.plan.get();
          other_ctx.frame = control.context();
          const auto refused = instantiate(other_ctx);
          ASSERT_TRUE(refused.instance) << refused.error;
          const auto& placed = refused.instance->units.at(0);
          EXPECT_EQ(placed.recycling.groups, 1u);
          EXPECT_EQ(placed.recycling.views, 8u);
          EXPECT_NE(placed.recycling.declined.find("2 readers"), std::string::npos) << placed.recycling.declined;
          shutter_order::Counts check;
          ASSERT_TRUE(shutter_order::verify(*refused.instance, *other_ctx.plan, false, true, check));
          EXPECT_EQ(check.screen, 7u);
          EXPECT_EQ(check.scene, 5u);
          EXPECT_EQ(placed.reservation.scratch, q.scratch + 6ull * w * h * 16);
        }
      }
    }
  }
}

}  // namespace
