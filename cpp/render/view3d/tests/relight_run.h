#pragma once
#include <gtest/gtest.h>
#include <cstring>
#include <iostream>
#include "pressure_graph.h"
#include "palladion/perf/w3d.h"
#include "relight.h"
#include "store.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/counters.h"

namespace palladion::render::view3d::relight {
using namespace graph;
using U = std::uint32_t;
constexpr U width = 320, height = 180;
struct Image {
  regions::ProducerCounts work;
  std::vector<U> linear, ids, samples;
  std::vector<std::uint8_t> packed;
  std::array<U, 26> report{};
  std::uint64_t peak_frame_charge = 0, retained_bytes = 0;
  U captured = 0, colour_capacity = 0;
  bool failed_capture = false;
};

// One open device session. The store can answer Read only for a completed
// capture. Never publish the picture itself or use a previous ID plane.
struct Session {
  gpu::Device& device;
  gpu::trace::TraceDevice* trace;
  TestStore meshes;
  LocalResolver resolver;
  std::shared_ptr<const RegistrySnapshot> registry;
  std::shared_ptr<const Pipelines> pipelines;
  std::string output;
  Basis basis = Basis::Geometry;

  Session(gpu::Device& d, gpu::trace::TraceDevice* t)
      : device(d), trace(t), meshes(d), resolver(d, d.derivedBudget()) {
    resolver.policy = [this](const ProductRequest& req) {
      return req.label.starts_with(std::string(layout(basis)) + "@") ? Answer::Publish : Answer::Keep;
    };
  }

  void open(const std::function<void(Registry&)>& sink = {}) {
    Registry r;
    register_today_kinds(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    regions::register_composite(r);
    install(r, basis);
    if (sink) sink(r);
    registry = r.freeze();
    std::string why;
    pipelines = Pipelines::warm(*registry, device, nullptr, &why);
    ASSERT_TRUE(pipelines) << why;
  }

  void render(std::shared_ptr<const scene::FrameDescription> desc, ResourceFn resources,
              Answer expect, Image& image, bool refuse = false) {
    if (refuse) { ASSERT_TRUE(trace && expect == Answer::Publish); }
    const bool reuse = expect != Answer::Keep;
    ASSERT_FALSE(scene::validate_description(*desc, 1).has_errors());
    auto preset = builtin_preset("preview", *registry);
    ASSERT_TRUE(preset);
    auto& s = *preset->settings;
    s.output_width = width;
    s.output_height = height;
    s.shutter_steps = 1;
    s.samples_3d = 4;
    s.view_transform = "AgX";
    s.output_transform = "sRGB";
    std::string why;
    const auto cls = device.deviceClass();
    auto resolved = resolve_preset(*preset, *registry, cls, device.facts(), &why);
    ASSERT_TRUE(resolved) << why;
    TodayRoots roots{{}, false, true};
    if (!output.empty()) roots.outputs.insert(OutputKind::Rgba8);
    auto built = reuse ? build(*desc, *registry, roots, basis) : build_today(*desc, *registry, roots);
    ASSERT_TRUE(built.graph) << built.errors.front().to_string();
    auto canon = canonical(*built.graph);
    auto plan = lower(canon.shape, *resolved, *registry);
    ASSERT_TRUE(plan.plan) << plan.error;
    LocalCapacityTable capacities;
    const char* impl = view_implementation(cls, CountLinks::Granted);
    const char* node = reuse ? kind : "engine.view3d";
    capacities.learn({node, impl, "nodes", resolved->key}, hits);
    capacities.learn({node, impl, "edges", resolved->key}, width * height);
    capacities.learn({node, impl, "tail32", resolved->key}, 16384);
    capacities.learn({node, impl, "tail128", resolved->key}, 2048);
    capacities.learn({node, impl, "tail512", resolved->key}, 64);
    capacities.learn({node, impl, "tail4096", resolved->key}, 8);
    regions::Producers data;
    regions::CounterScope charging(&image.work);
    data.view = std::make_shared<const FrameData>(desc, s, resources, meshes);
    regions::FrameContext frame(desc, s, resources, data);
    InstanceContext ctx;
    ctx.graph = &*built.graph;
    ctx.canonical = &canon;
    ctx.plan = plan.plan.get();
    ctx.registry = registry;
    ctx.preset = &*resolved;
    ctx.resolver = &resolver;
    ctx.device = &device;
    ctx.capacities = &capacities;
    ctx.frame = frame.context();
    ctx.pipelines = pipelines;
    auto made = instantiate(ctx);
    ASSERT_TRUE(made.instance) << made.error;
    auto& inst = *made.instance;
    ASSERT_EQ(inst.units.size(), expect == Answer::Publish ? 2u : 1u);
    std::shared_ptr<gpu::Product> kept;
    for (U p = 0; p < inst.answers.size(); ++p) {
      const auto& a = inst.answers[p];
      if (plan.plan->products[p].form != layout(basis)) continue;
      ASSERT_TRUE(reuse && a.asked);
      ASSERT_EQ(a.answer, expect);
      kept = a.product;
      ASSERT_TRUE(kept);
      ASSERT_EQ(kept->components(), 4u) << "headers, hits, frozen head/count planes, indirect commands";
      ASSERT_EQ(kept->component(2).bytes, 8 * width * height);
      ASSERT_EQ(kept->component(3).bytes, 4 * 12);
      for (U k = 0; k < kept->components(); ++k) image.retained_bytes += kept->component(k).bytes;
    }
    ASSERT_EQ(bool(kept), reuse);
    for (U ui = 0; ui < inst.units.size(); ++ui) {
      const Unit& u = inst.units[ui];
      const bool producer = u.kind == Unit::Kind::Producer;
      if (reuse && !producer) {
        ASSERT_EQ(kept->state(), gpu::ProductState::Complete);
        // Replaying transparent meshes needs neither an empty opaque
        // render pass nor another private copy of the linked lists.
        U commands = 0, colours = 0, frozen = 0;
        const auto& view = inst.works.at(u.judged.at(0).work);
        for (const auto& site : u.slots) {
          if (site.role != SlotSite::Role::Own || site.index != u.judged.at(0).work) continue;
          if (view.fragment->slots.at(site.component).role == "nodes") {
            ++colours;
            image.colour_capacity = U(kept->component(1).bytes / (4 * stride(basis)));
            ASSERT_EQ(view.sizes.slots.at(site.component), kept->component(1).bytes / (4 * stride(basis)) * 8)
                << "one half4 per retained record, not a second node pool";
          }
        }
        ASSERT_EQ(colours, 1u);
        for (const auto& pass : u.graph.passes) {
          EXPECT_NE(pass.kind, gpu::PassKind::Render);
          for (U n = 0; n < pass.useCount; ++n) {
            const auto& use = u.graph.uses.at(pass.firstUse + n);
            const auto& bind = u.bindings.slots.at(use.slot);
            if (bind.product != kept) continue;
            EXPECT_EQ(use.access, gpu::Access::Read);
            if (bind.component == 2) {
              ++frozen;
              EXPECT_EQ(use.stages, gpu::kStageCompute);
            }
            if (bind.component != 3) continue;
            ASSERT_EQ(use.stages, gpu::kStageIndirect);
            ++commands;
          }
        }
        ASSERT_GT(frozen, 0u);
        ASSERT_EQ(commands, 4u);
      }
      ASSERT_EQ(u.judged.size(), 1u);
      const auto& j = u.judged.front();
      auto a = device.admit(device.frameBudget(), u.reservation);
      ASSERT_TRUE(a.frame) << a.what;
      image.peak_frame_charge = std::max(image.peak_frame_charge, a.frame->reserved());
      ASSERT_TRUE(prepare(inst, ui, *a.frame, ctx, &why)) << why;
      auto rec = device.record(a.frame, u.graph, u.bindings, u.labels);
      ASSERT_TRUE(record(inst, ui, *rec, device, ctx, &why)) << why;
      if (producer) ASSERT_EQ(j.readbacks.size(), 2u) << "require the actual indirect commands beside the GPU count";
      if (trace) {
        const U cap = producer ? U(kept->component(1).bytes / 4) : reuse ? 2 * image.colour_capacity : 8 * hits;
        const U header[26] = {refuse ? cap : 0, cap, refuse ? stride(basis) : 0u, 0, 0, 16};
        auto bytes = trace->bytes(*rec, j.readbacks.front());
        ASSERT_EQ(bytes.size(), producer ? 16u : sizeof header);
        std::memcpy(bytes.data(), header, bytes.size());
        if (producer) {
          const U empty[] = {0,1,1, 0,1,1, 0,1,1, 0,1,1};
          auto args = trace->bytes(*rec, j.readbacks[1]);
          ASSERT_EQ(args.size(), sizeof empty);
          std::memcpy(args.data(), empty, sizeof empty);
        }
      }
      ASSERT_EQ(j.readbacks.size(), 2u);
      bool judged = false, rejected = false;
      rec->onSegment([&](gpu::SegmentEvent& event) {
        if (event.completion().outcome != gpu::Outcome::Completed) return;
        const U k = event.segment();
        if (k == j.segment) {
          auto v = judge(inst, ui, k, *rec);
          if (v.retry || v.reject) {
            rejected = true;
            event.reject("probe overflow");
            return;
          }
          const auto b = rec->readback(j.readbacks.front());
          if (b.size() != (producer ? 16 : sizeof image.report)) return;
          if (producer) {
            gpu::BumpCounterWords header;
            std::memcpy(&header, b.data(), sizeof header);
            image.captured = header.used / stride(basis);
          } else {
            std::memcpy(image.report.data(), b.data(), b.size());
            const auto samples = rec->readback(j.readbacks[1]);
            if (samples.size() != width * height * 64) return;
            image.samples.resize(samples.size() / 4);
            std::memcpy(image.samples.data(), samples.data(), samples.size());
          }
          judged = true;
        }
        if (producer) return;
        constexpr U pixels = width * height;
        for (U i = 0; i < u.slots.size(); ++i) {
          const auto& slot = u.slots[i];
          if (slot.role != SlotSite::Role::Product || slot.last_segment != std::int32_t(k)) continue;
          auto& layout = plan.plan->products[slot.index].form;
          if (layout != regions::kPicking && layout != output) continue;
          auto bytes = rec->readback(i);
          if (layout == regions::kPicking && bytes.size() == pixels * 4) {
            image.ids.resize(pixels);
            std::memcpy(image.ids.data(), bytes.data(), bytes.size());
          } else if (layout == output && bytes.size() == pixels * 20) {
            image.packed.resize(pixels * 4);
            image.linear.resize(pixels * 4);
            std::memcpy(image.packed.data(), bytes.data(), pixels * 4);
            std::memcpy(image.linear.data(), bytes.data() + pixels * 4, pixels * 16);
          }
        }
      });
      std::vector<gpu::SegmentRef> refs;
      for (U k = 0; k < u.graph.segments.size(); ++k) refs.push_back({rec, k});
      auto serial = device.submit(refs);
      ASSERT_NE(serial, 0u) << rec->refusal();
      if (trace) trace->completeAll();
      if (refuse && producer) {
        EXPECT_THROW(device.wait(serial), gpu::SubmissionFailed);
        a.frame->release();
        ASSERT_TRUE(rejected);
        ASSERT_EQ(kept->state(), gpu::ProductState::Failed);
        image.failed_capture = true;
        return;  // no rendering from failed products
      }
      const auto done = device.wait(serial);
      a.frame->release();
      ASSERT_EQ(done.outcome, gpu::Outcome::Completed) << done.what;
      ASSERT_TRUE(judged);
    }
    ASSERT_EQ(image.samples.size(), width * height * 16);
    ASSERT_EQ(image.ids.size(), width * height);
    if (!output.empty()) ASSERT_EQ(image.linear.size(), width * height * 4);
    ASSERT_EQ(image.work.view_draws, expect == Answer::Read ? 0u : desc->scene3->draws.size());
    ASSERT_EQ(device.errorCount(), 0u);
  }
};

// The first pool now counts half4s, not eight-word raster nodes.
// Check both physical capacities and the exact number of complete
// records, then compare every overflow, edge, depth and ticket word.
inline void check_reports(const Image& fresh, const Image& replay) {
  ASSERT_EQ(fresh.report[1], 8 * hits);
  ASSERT_EQ(replay.report[1], 2 * replay.colour_capacity);
  ASSERT_LE(replay.report[0], replay.report[1]);
  ASSERT_EQ(replay.report[0] % 2, 0u);
  ASSERT_EQ(fresh.report[0], 4 * replay.report[0]);
  for (U i = 2; i < fresh.report.size(); ++i) ASSERT_EQ(fresh.report[i], replay.report[i]) << i;
}

// Two independent workloads: the meshes from W-3D (turn the opaque
// meshes translucent too), and a small but deep stack with shuffled depth.
inline void edits(Session& session, const scene::FrameDescription& base, const ResourceFn& resource, bool deep) {
  U captured = 0;
  Image previous;
  for (U edit = 0; edit < 6; ++edit) {
    SCOPED_TRACE(edit);
    auto view = *base.view;
    view.steps.resize(1);
    scene::DescriptionBuilder b;
    if (edit == 5) view.steps[0].view_from_world[12] += .5f;
    b.view(view);
    const scene::Vec3 direction = edit < 3 ? scene::Vec3{0, 0, 1} : scene::Vec3{.6f, 0, .8f};
    const bool recolour = session.basis == Basis::FixedLight && edit >= 2;
    b.light({direction, {1, .4f, recolour ? .75f : .25f}, edit ? 7.25f : .25f});
    if (edit >= 3 && session.basis == Basis::Geometry) b.light({{0, .8f, .6f}, {.3f, .5f, 1}, 3});
    b.environment({.1f, edit >= 2 ? .85f : .1f, .1f});
    for (auto draw : base.scene3->draws) {
      draw.model.resize(1);
      draw.domain = schema::RadiometricDomain::SceneReferred;
      if (!draw.translucent) draw.material.base_color[3] = .625f;
      draw.translucent = true;
      if (deep) draw.material.roughness = .65f;
      // Edit four changes ONLY the current entity mapping.
      if (edit >= 4) draw.entity += 500;
      b.draw3(draw);
    }
    b.overlay_step({});
    auto desc = b.finish();
    Image fresh, next;
    const bool cold = !edit || edit == 5 || (session.basis == Basis::FixedLight && edit == 3);
    ASSERT_NO_FATAL_FAILURE(session.render(desc, resource, Answer::Keep, fresh));
    ASSERT_NO_FATAL_FAILURE(session.render(desc, resource, cold ? Answer::Publish : Answer::Read, next));
    ASSERT_EQ(next.work.view_triangles, cold ? fresh.work.view_triangles : 0u);
    ASSERT_GT(fresh.work.view_triangles, 0u);
    if (session.basis == Basis::FixedLight)
      EXPECT_EQ(next.retained_bytes, 64u + width * height * 8 + next.colour_capacity * 36u);
    if (cold) captured = next.captured;
    if (deep) EXPECT_LT(next.retained_bytes, 3 * 1024 * 1024u) << "small stack should not pay a full-screen hit array";
    if (!session.trace) {
      ASSERT_GT(captured, 0u);
      ASSERT_EQ(fresh.report[0], 8 * captured);
      ASSERT_NO_FATAL_FAILURE(check_reports(fresh, next));
      ASSERT_EQ(next.samples, fresh.samples);
      ASSERT_EQ(next.linear, fresh.linear);
      ASSERT_EQ(next.packed, fresh.packed);
      ASSERT_EQ(next.ids, fresh.ids);
      ASSERT_TRUE(std::ranges::any_of(next.ids, [](U x) { return x != 0; }));
      if (deep) ASSERT_EQ(next.report[8], 64u);
      if (edit >= 1 && edit <= 3) ASSERT_NE(next.packed, previous.packed);
      if (edit == 4) {
        ASSERT_EQ(next.linear, previous.linear);
        for (size_t k = 0; k < next.ids.size(); ++k)
          ASSERT_EQ(next.ids[k], previous.ids[k] ? previous.ids[k] + 500 : 0);
      }
      if (edit == 5) ASSERT_NE(next.packed, previous.packed);
    }
    std::cout << (session.basis == Basis::FixedLight ? "factors " : "relight ") << (deep ? "stack" : "meshes")
              << " edit=" << edit << " publish=" << cold
              << " fresh_triangles=" << fresh.work.view_triangles << " triangles=" << next.work.view_triangles
              << " draws=" << next.work.view_draws << " capture_records=" << captured
              << " colour_bytes=" << 8 * next.colour_capacity << " retained_payload=" << next.retained_bytes
              << " fresh_charge=" << fresh.peak_frame_charge
              << " frame_charge=" << next.peak_frame_charge << " trace=" << bool(session.trace) << "\n";
    previous = std::move(next);
  }
  // The camera edit must miss even while the old result is still present.
  session.resolver.forget();
}

// Same draw and depth. Each singleton is its own visibility oracle. The
// combined draw must agree with a different singleton after a light flip,
// independent of the device's winding convention or append order.
inline void tie(Session& session) {
  const auto base = testing::pressure(width, height, 1, 1);
  const bool factors = session.basis == Basis::FixedLight;
  int old_winner = -1;
  std::vector<std::uint8_t> old_colour;
  for (U edit : {0u, 1u}) {
    std::array<Image, 3> fresh;
    Image replayed;
    for (U mask : {1u, 2u, 3u}) {
      std::vector<double> xyz, normals;
      std::vector<U> indices;
      for (U side : {1u, 2u}) {
        if (!(mask & side)) continue;
        // At fixed +X light, +Z view, a red diffuse material favours
        // the near-light normal under red and the half-vector under blue
        // (specular only). Pair opposite normals so this remains true
        // for either winding: one of each pair sees the light.
        auto triangle = [&](double x, double z) {
          xyz.insert(xyz.end(), {-32,-32,0, 32,-32,0, 0,32,0});
          for (U j = 0; j < 3; ++j) {
            normals.insert(normals.end(), {x, 0, z});
            indices.push_back(U(indices.size()));
          }
        };
        if (factors) {
          for (double sign : {-1., 1.}) {
            if (side == 1) triangle(sign * .7071067811865476, sign * .7071067811865476);
            else triangle(sign * .96, sign * .28);
          }
        } else triangle(side == 1 ? .6 : -.6, .8);
      }
      flatbuffers::FlatBufferBuilder fb;
      fb.Finish(schema::CreateMeshDataDirect(fb, &xyz, &normals, nullptr, &indices));
      const std::span<const std::uint8_t> mesh(fb.GetBufferPointer(), fb.GetSize());
      scene::DescriptionBuilder b;
      b.view(*base.frame->view);
      if (factors)
        b.light({{1, 0, 0}, edit ? scene::Vec3{0, 0, 1} : scene::Vec3{1, 0, 0}, 4.f});
      else
        b.light({{edit ? -1.f : 1.f, 0, 0}, {1, .5f, .75f}, edit ? 6.f : 2.f});
      auto draw = base.frame->scene3->draws.front();
      draw.mesh = ir::blake3(mesh);
      draw.domain = schema::RadiometricDomain::SceneReferred;
      draw.material.base_color = factors ? scene::Vec4{1, 0, 0, .5f} : scene::Vec4{.5f, .5f, .5f, .5f};
      draw.material.roughness = factors ? .6f : .7f;
      b.draw3(draw);
      b.overlay_step({});
      auto desc = b.finish();
      const ResourceFn lookup = [&](const ir::Hash&) { return mesh; };
      ASSERT_NO_FATAL_FAILURE(session.render(desc, lookup, Answer::Keep, fresh[mask-1]));
      if (mask == 3)
        ASSERT_NO_FATAL_FAILURE(session.render(desc, lookup, edit ? Answer::Read : Answer::Publish, replayed));
    }
    if (session.trace) continue;
    const auto& both = fresh[2];
    ASSERT_NE(fresh[0].samples, fresh[1].samples);
    const int winner = both.samples == fresh[0].samples ? 0 : 1;
    ASSERT_EQ(both.samples, fresh[winner].samples);
    ASSERT_NE(winner, old_winner);
    if (factors) ASSERT_EQ(winner, edit ? 0 : 1);
    ASSERT_EQ(both.report[8], 1u);
    ASSERT_EQ(both.report[0], fresh[0].report[0] + fresh[1].report[0]);
    ASSERT_NO_FATAL_FAILURE(check_reports(both, replayed));
    ASSERT_EQ(both.samples, replayed.samples);
    ASSERT_EQ(both.ids, replayed.ids);
    ASSERT_EQ(both.linear, replayed.linear);
    ASSERT_EQ(both.packed, replayed.packed);
    ASSERT_NE(old_colour, replayed.packed);
    old_colour = replayed.packed;
    old_winner = winner;
    std::cout << (factors ? "factors" : "relight") << " same-draw tie edit=" << edit
              << " winner=" << winner << " draws=" << replayed.work.view_draws << "\n";
  }
  session.resolver.forget();
}

inline void exercise(Session& session) {
  const perf::w3d::Workload w;
  ir::Diagnostics diag;
  auto frame = scene::describe_snapshot(w.snapshot(0), diag);
  ASSERT_TRUE(frame);
  const ResourceFn lookup = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return w.resources().at(h); };
  ASSERT_NO_FATAL_FAILURE(edits(session, *frame, lookup, false));
  auto shot = testing::deep_colour(width, height);
  const ResourceFn sheet = [&](const ir::Hash&) -> std::span<const std::uint8_t> { return shot.mesh; };
  ASSERT_NO_FATAL_FAILURE(edits(session, *shot.frame, sheet, true));
  ASSERT_NO_FATAL_FAILURE(tie(session));
}
}  // namespace palladion::render::view3d::relight
