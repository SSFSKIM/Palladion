// CPU-only size comparison. Instantiate, never admit, record or execute.
// Actual W-3d view sizes and motion composite. The sizing fixture for
// screen ink accounts for two streams from the stock width-64 builder.
#include <iostream>
#include <map>
#include <limits>

#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/render/view3d/view.h"
#include "../../view3d/tests/store.h"
#include "shutter_order.h"

namespace {

// CPU-only sensitivity to the actual padded display-card proxy rather
// than its infinite depth plane. This measures exclusion, not coverage.
void display_bounds(const palladion::render::view3d::PreparedView& view, unsigned frame) {
  using namespace palladion;
  namespace rg = render::regions;
  namespace v3 = render::view3d;
  constexpr unsigned w = 3840, h = 2160, nx = w / 8, ny = h / 8;
  ASSERT_EQ(view.steps3d, 8u);
  ASSERT_FALSE(view.glyphs.empty());
  float min_w = INFINITY;
  unsigned x0 = nx, x1 = 0, y0 = ny, y1 = 0;
  std::set<unsigned> touched;
  unsigned n = 0;
  for (unsigned k = 0; k < view.steps3d; ++k) {
    const auto base = k * view.record_count;
    for (unsigned i = 0; i < view.meshes.size(); ++i)
      ASSERT_FALSE(view.records.at(base + i).meta[0] & v3::kFlagDisplay);
    for (const auto& g : view.glyphs) {
      const auto& draw = view.records.at(base + g.meta[0]);
      if (!(draw.meta[0] & v3::kFlagDisplay)) continue;
      ++n;
      scene::Mat4 m;
      std::copy_n(draw.mvp, m.size(), m.begin());
      std::array<rg::Box, 4> corners{};
      for (unsigned j = 0; j < 4; ++j) {
        const float a = g.box[2 * (j & 1)], b = g.box[1 + (j & 2)];
        auto& p = corners[j];
        float xy[2];
        for (unsigned t = 0; t < 2; ++t) {
          // tier1_card.slang:cardVertex. Account for possible contraction
          // of the affine map before project() bounds the float MVP.
          const float x = g.xf[t], y = g.xf[t + 2], d = g.xfe[t];
          xy[t] = x * a + y * b + d;
          const float err = 8 * std::numeric_limits<float>::epsilon() *
                            (std::abs(x * a) + std::abs(y * b) + std::abs(d) + 1);
          p.lo[t] = xy[t] - err;
          p.hi[t] = xy[t] + err;
        }
        const float cw = m[3] * xy[0] + m[7] * xy[1] + m[15];
        ASSERT_TRUE(std::isfinite(cw) && cw > 0);
        min_w = std::min(cw, min_w);
      }
      const auto box = rg::project(corners, m, w, h);
      ASSERT_TRUE(box);
      if (box->empty()) continue;
      const auto lo = [](unsigned x) { return x / 8 ? x / 8 - 1 : 0u; };
      const unsigned l = lo(box->x0), t = lo(box->y0);
      const unsigned r = std::min(nx, (box->x1 + 7) / 8 + 1), d = std::min(ny, (box->y1 + 7) / 8 + 1);
      x0 = std::min(l, x0); y0 = std::min(t, y0);
      x1 = std::max(r, x1); y1 = std::max(d, y1);
      for (auto y = t; y < d; ++y)
        if (y < 260 || y >= 263)
          for (auto x = l; x < r; ++x) touched.insert(y * nx + x);
    }
  }
  ASSERT_GT(n, 0u);
  ASSERT_FALSE(touched.empty());
  std::cout << "card f=" << frame << " displayGlyphPoses=" << n << " minW=" << min_w
            << " expanded=[" << x0 << "," << x1 << ")x[" << y0 << "," << y1
            << ") tiles=" << (x1 - x0) * (y1 - y0) << " unionOutsideBar=" << touched.size() << '\n';
}

void trace_charge(unsigned frame_number) {
  using namespace palladion;
  using namespace graph;
  namespace rg = render::regions;
  namespace v3 = render::view3d;
  namespace t0 = render::tier0;
  constexpr uint32_t w = 3840, h = 2160;
  const perf::w3d::Workload shot;
  const auto bytes = shot.snapshot(frame_number);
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
      if (!cycle_ink && !recycle && cls == gpu::DeviceClass::VulkanCore)
        ASSERT_NO_FATAL_FAILURE(display_bounds(producers.view->view3d, frame_number));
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
        std::cout << gpu::className(cls) << " f=" << frame_number << " ink=" << cycle_ink << " recycle=" << recycle << " mixed=" << mixed
                  << " scratch=" << q.scratch << " stream=" << q.stream << " textures=" << q.textures
                  << " readback=" << q.readback << " total=" << q.total() << " charge=" << d.frameCharge(q) << '\n';
        if (!mixed) original = q;
        else {
          EXPECT_EQ(q.scratch + 32ull * w * (h - (band.end - band.first)), original.scratch);
          EXPECT_EQ(q.textures, original.textures);
          EXPECT_EQ(q.readback, original.readback);
          EXPECT_EQ(q.stream, original.stream);
          EXPECT_LE(d.frameCharge(q), d.frameCharge(original));
          if (frame_number != 17) continue;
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

TEST(ShutterSeam, DISABLED_TraceCharge) {
  for (unsigned f : {17u, 51u, 83u}) ASSERT_NO_FATAL_FAILURE(trace_charge(f));
}

}  // namespace
