#pragma once
#include <cstring>
#include <iostream>
#include <string_view>
#include "pressure_graph.h"
#include "history_run.h"
#include "palladion/graph/key.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/regions/counters.h"

namespace palladion::render::view3d::testing {

// Private comparison using the packed + linear test output. Never keep
// a surface or an entity map. Every occurrence runs output conversion.
template<class AddSink>
void picture(gpu::Device& d, gpu::trace::TraceDevice* trace, std::string_view output, AddSink sink, bool archive = false) {
  using namespace graph;
  using U = std::uint32_t;
  constexpr U width = 320, height = 180, count = width * height;
  Registry r, defaults;
  register_today_kinds(defaults);
  for (const char* id : {"engine.view3d", "engine.overlay2d", "engine.composite", "engine.out.rgba8"}) {
    auto kind = *defaults.kind(id);
    if (kind.id == "engine.composite") kind.reuse = Reuse::Shared;
    ASSERT_TRUE(r.add_kind(std::move(kind)));
  }
  register_engine_forms(r);
  register_graph_tuning(r);
  regions::register_composite(r);
  register_view3d(r);
  auto shot = testing::pressure(width, height, 2, 1);
  ASSERT_NO_FATAL_FAILURE(sink(r));
  auto registry = r.freeze();
  auto preset = builtin_preset("preview", *registry);
  ASSERT_TRUE(preset);
  auto& s = *preset->settings;
  s.output_width = width;
  s.output_height = height;
  s.shutter_steps = 1;
  s.samples_3d = 4;
  std::string why;
  const auto pr = resolve_preset(*preset, *registry, d.deviceClass(), d.facts(), &why);
  ASSERT_TRUE(pr) << why;
  auto pipelines = Pipelines::warm(*registry, d, nullptr, &why);
  ASSERT_TRUE(pipelines) << why;
  TestStore meshes(d);
  LocalResolver stored(d, d.derivedBudget()), fresh(d, d.derivedBudget());

  fresh.policy = [](const ProductRequest&) { return Answer::Keep; };
  struct Image {
    std::vector<U> encoded, ids;
    history::Product linear;
    ir::Hash key;
    regions::ProducerCounts work;
  };
  auto render = [&](const std::shared_ptr<const scene::FrameDescription>& desc, bool ids, LocalResolver& resolver,
                    Answer expected, const ir::Hash& epoch, Image& image) {
    auto built = build_today(*desc, *registry, {{OutputKind::Rgba8}, false, ids});
    ASSERT_TRUE(built.graph);
    auto canon = canonical(*built.graph);
    auto plan = lower(canon.shape, *pr, *registry);
    ASSERT_TRUE(plan.plan) << plan.error;
    const auto product = *plan.plan->nodes.at(plan.plan->picture).main;
    const auto layout = stored_layout(regions::kPicture, plan.plan->context.tuning_value("slot_bytes_limit"));
    const auto key = product_key(built.graph->picture().hash, Port::Main, pr->key, epoch, layout);
    image.key = frame_key(*built.graph);
    auto held = resolver.find(key);
    const bool hit = held && held->state() == gpu::ProductState::Complete;
    // Publishing for an ID request would duplicate the view as a
    // shadow. A hit can still supply colour; current IDs are never cached.
    stored.policy = [ids, key](const ProductRequest& req) {
      return !ids && req.key == key ? Answer::Publish : Answer::Keep;
    };
    regions::CounterScope scope(&image.work);
    const ResourceFn resources = [&](const ir::Hash&) { return std::span<const std::uint8_t>(shot.mesh); };
    regions::Producers data;
    if (!hit || ids) data.view = std::make_shared<const FrameData>(desc, s, resources, meshes);
    regions::FrameContext frame(desc, s, resources, data);
    InstanceContext ctx;
    ctx.graph = &*built.graph;
    ctx.canonical = &canon;
    ctx.plan = plan.plan.get();
    ctx.registry = registry;
    ctx.render_epoch = epoch;
    ctx.preset = &*pr;
    ctx.resolver = &resolver;
    ctx.device = &d;
    ctx.frame = frame.context();
    ctx.pipelines = pipelines;
    auto made = instantiate(ctx);
    ASSERT_TRUE(made.instance) << made.error;
    const auto& inst = *made.instance;
    const auto& a = inst.answers.at(product);
    ASSERT_TRUE(a.asked) << "the composite never reached the sharing policy";
    ASSERT_EQ(a.answer, expected);
    ASSERT_EQ(a.key, key);
    ASSERT_EQ(hit, expected == Answer::Read);
    if (hit) ASSERT_EQ(a.product, held);
    if (hit && !ids) {
      ASSERT_EQ(inst.works.size(), 1u);
      ASSERT_EQ(inst.works.front().nodes.front()->kind->id, "engine.out.rgba8");
    }
    bool bound = false, encoded = false, picked = false;
    image.encoded.resize(5 * count);
    if (ids) image.ids.resize(count);
    for (U ui = 0; ui < inst.units.size(); ++ui) {
      const auto& unit = inst.units[ui];
      for (U k = 0; k < unit.slots.size(); ++k) {
        if (!a.product || unit.bindings.slots[k].product != a.product || unit.graph.slots[k].produced) continue;
        ASSERT_EQ(a.product->state(), gpu::ProductState::Complete);
        bound = true;
      }
      auto admission = d.admit(d.frameBudget(), unit.reservation);
      ASSERT_TRUE(admission.frame) << admission.what;
      ASSERT_TRUE(prepare(inst, ui, *admission.frame, ctx, &why)) << why;
      auto rec = d.record(admission.frame, unit.graph, unit.bindings, unit.labels);
      ASSERT_TRUE(record(inst, ui, *rec, d, ctx, &why)) << why;
      for (const auto& j : unit.judged) {
        if (!trace) break;
        const U header[26] = {0, 8, 0, 0, 0, 16};
        auto bytes = trace->bytes(*rec, j.readbacks.at(0));
        ASSERT_EQ(bytes.size(), sizeof header);
        std::memcpy(bytes.data(), header, sizeof header);
      }
      bool failed = false;
      rec->onSegment([&](gpu::SegmentEvent& event) {
        if (event.completion().outcome != gpu::Outcome::Completed) { failed = true; return; }
        const U sg = event.segment();
        const auto verdict = judge(inst, ui, sg, *rec);
        if (verdict.retry || verdict.reject) {
          failed = true;
          event.reject("unexpected overflow in picture control");
          return;
        }
        for (U k = 0; k < unit.slots.size(); ++k) {
          const auto& site = unit.slots[k];
          if (site.role != SlotSite::Role::Product || site.last_segment != std::int32_t(sg)) continue;
          const auto& form = plan.plan->products[site.index].form;
          if (form != regions::kPicking && form != output) continue;
          auto& dst = form == output ? image.encoded : image.ids;
          auto b = rec->readback(k);
          auto& received = form == output ? encoded : picked;
          if (received || b.size() != dst.size() * sizeof(U)) { failed = true; return; }
          received = true;
          if (!trace) std::memcpy(dst.data(), b.data(), b.size());
        }
      });
      std::vector<gpu::SegmentRef> refs;
      for (U j = 0; j < unit.graph.segments.size(); ++j) refs.push_back({rec, j});
      auto serial = d.submit(refs);
      ASSERT_NE(serial, 0u) << rec->refusal();
      if (trace) trace->completeAll();
      auto done = d.wait(serial);
      admission.frame->release();
      ASSERT_EQ(done.outcome, gpu::Outcome::Completed) << done.what;
      ASSERT_FALSE(failed);
    }
    ASSERT_EQ(bound, expected != Answer::Keep);
    if (archive) image.linear = a.product;
    ASSERT_TRUE(encoded);
    ASSERT_EQ(picked, ids);
    ASSERT_EQ(image.work.view_prepares, hit && !ids ? 0u : 1u);
    ASSERT_EQ(image.work.view_draws, hit && !ids ? 0u : 2u);
  };

  if (archive) {
    // New pictures only: two overlapping squares with a sub-tile shift
    // on one; the stationary one's boundaries also need nonuniform tiles.
    std::vector<history::Product> inputs;
    std::vector<std::vector<U>> expected;
    for (U pos = 0; pos < history::frames; ++pos) {
      scene::DescriptionBuilder b;
      b.view(*shot.frame->view);
      for (auto draw : shot.frame->scene3->draws) {
        if (draw.entity == 1) {
          draw.model[0][12] = -33;
          draw.model[0][13] = -15;
        } else {
          draw.material.base_color = {0, .5f, 1, .75f};
          draw.model[0][12] = 13 + 3 * pos;
          draw.model[0][13] = 15 + pos;
        }
        b.draw3(draw);
      }
      b.overlay_step({});
      Image image;
      ASSERT_NO_FATAL_FAILURE(render(b.finish(), false, stored, Answer::Publish, {}, image));
      ASSERT_TRUE(image.linear);
      inputs.push_back(std::move(image.linear));
      image.encoded.resize(count);
      if (!trace) {
        for (auto& old : expected) ASSERT_NE(old, image.encoded);
        expected.push_back(std::move(image.encoded));
      }
    }
    stored.forget();
    std::vector<std::weak_ptr<gpu::Product>> refs(inputs.begin(), inputs.end());
    history::Product failed, saved;
    ASSERT_NO_FATAL_FAILURE(history::encode(d, trace, inputs, 16, failed));
    ASSERT_EQ(failed->state(), gpu::ProductState::Failed);
    ASSERT_NO_FATAL_FAILURE(history::encode(d, trace, inputs, history::budget, saved, expected));
    ASSERT_EQ(saved->state(), gpu::ProductState::Complete);
    inputs.clear();
    for (auto& p : refs) ASSERT_TRUE(p.expired());
    ASSERT_NO_FATAL_FAILURE(history::decode(d, trace, saved, expected));
    return;
  }

  // A, tint B, A with new entities (without and with picks), A.
  // Evict; cold picks, publish again, change epoch, return to it.
  Image opening, picks;
  for (U pos = 0; pos < 9; ++pos) {
    SCOPED_TRACE(pos);
    if (pos == 5) stored.forget();
    // A new shader identity misses; the previous epoch may still be resident.
    const auto epoch = pos == 7 ? render_epoch({.shader_pack = ir::blake3(shot.mesh)}) : ir::Hash{};
    scene::DescriptionBuilder b;
    b.view(*shot.frame->view);
    for (auto draw : shot.frame->scene3->draws) {
      if (pos == 2 || pos == 3) draw.entity += 50;
      if (pos == 1) draw.material.base_color[1] = .75f;
      b.draw3(draw);
    }
    b.overlay_step({});
    auto desc = b.finish();
    const bool ids = pos == 3 || pos == 5;
    Image oracle, actual;
    ASSERT_NO_FATAL_FAILURE(render(desc, ids, fresh, Answer::Keep, epoch, oracle));
    constexpr Answer route[] = {Answer::Publish, Answer::Publish, Answer::Read, Answer::Read, Answer::Read,
                                Answer::Keep, Answer::Publish, Answer::Publish, Answer::Read};
    const auto expected = route[pos];
    ASSERT_NO_FATAL_FAILURE(render(desc, ids, stored, expected, epoch, actual));
    ASSERT_EQ(actual.key, oracle.key);
    if (!pos) opening = actual;
    if (pos == 3) picks = actual;
    ASSERT_EQ(actual.key == opening.key, pos != 1);
    if (!trace) {
      ASSERT_EQ(actual.encoded, oracle.encoded);
      ASSERT_EQ(actual.ids, oracle.ids);
      ASSERT_EQ(actual.encoded == opening.encoded, pos != 1);
      if (pos == 5) {
        ASSERT_TRUE(std::ranges::any_of(actual.ids, [](U id) { return id; }));
        for (U k = 0; k < count; ++k) ASSERT_EQ(picks.ids[k], actual.ids[k] ? actual.ids[k] + 50 : 0);
      }
    }
    std::cout << "picture position=" << pos << " read=" << (expected == Answer::Read)
              << " ids=" << ids << " prepares=" << actual.work.view_prepares << " draws=" << actual.work.view_draws
              << " trace=" << bool(trace) << "\n";
  }
}

}  // namespace palladion::render::view3d::testing
