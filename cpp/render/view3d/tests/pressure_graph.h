#pragma once
#include <gtest/gtest.h>
#include <span>
#include "pressure.h"
#include "store.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::testing {

// The maximum layer count can come from just one hot row. Also check
// the entire opening pick plane so a missed band cannot look fast.
struct PressureEvidence {
  using U = std::uint32_t;
  U layers = 0, nodes = 0;
  ::testing::AssertionResult matches(std::span<const U> ids, U w, U h, U front) const {
    if (layers != 64 || nodes < 112 * 112 * 64)
      return ::testing::AssertionFailure() << layers << " layers, " << nodes << " fragments";
    if (w < 112 || h < 112 || ids.size() != std::size_t(w) * h)
      return ::testing::AssertionFailure() << "wrong pick extent";
    for (U y = 0; y < h; ++y) {
      for (U x = 0; x < w; ++x) {
        const U id = ids[std::size_t(y) * w + x];
        const bool inside = x >= w / 2 - 56 && x < w / 2 + 56 && y >= h / 2 - 56 && y < h / 2 + 56;
        const U expected = inside ? front : 0;
        if (id != expected)
          return ::testing::AssertionFailure() << "pick (" << x << ", " << y << ") = " << id << ", expected " << expected;
      }
    }
    return ::testing::AssertionSuccess();
  }
};

template<class Inspect>
void with_pressure(gpu::Device& device, std::uint32_t width, std::uint32_t height, std::uint32_t draws,
                   std::uint32_t sheets, bool learned, std::uint32_t bound_ns, Inspect inspect, bool sparse = false) {
  using namespace graph;
  TestStore store(device);
  const auto shot = pressure(width, height, draws, sheets, sparse);
  const auto& desc = shot.frame;
  ASSERT_FALSE(scene::validate_description(*desc, 1).has_errors());
  const ResourceFn resources = [&](const ir::Hash&) { return std::span<const std::uint8_t>(shot.mesh); };
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  register_view3d(r);
  regions::register_composite(r);
  auto registry = r.freeze();
  auto preset = builtin_preset("preview", *registry);
  ASSERT_TRUE(preset);
  auto& s = *preset->settings;
  s.output_width = width;
  s.output_height = height;
  s.shutter_steps = 1;
  s.samples_3d = 4;
  if (bound_ns) {
    auto limit = std::make_unique<schema::TuningEntryT>();
    limit->name = "dispatch_ns";
    limit->value = bound_ns;
    preset->tuning->entries.push_back(std::move(limit));
  }
  std::string why;
  const auto resolved = resolve_preset(*preset, *registry, device.deviceClass(), device.facts(), &why);
  ASSERT_TRUE(resolved) << why;
  const auto built = build_today(*desc, *registry, {.outputs = {}, .cache_write = false, .ids = true});
  ASSERT_TRUE(built.graph);
  const auto canon = canonical(*built.graph);
  const auto plan = lower(canon.shape, *resolved, *registry);
  ASSERT_TRUE(plan.plan) << plan.error;
  LocalResolver resolver(device, device.derivedBudget());
  resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  LocalCapacityTable capacities;
  const auto impl = device.deviceClass() == gpu::DeviceClass::AppleTile ? "abuf_px_cs.metal" : "abuf_px_cs";
  // Each sheet has two triangles. Along their shared edge the raw list
  // may have 128 nodes but the pixel always gets just one ticket.
  if (draws * sheets == 64)
    capacities.learn({"engine.view3d", impl, "tail128", resolved->key}, 112 * 112);
  if (learned) {
    capacities.learn({"engine.view3d", impl, "nodes", resolved->key}, 16ull * width * height);
  }
  regions::Producers data;
  data.view = std::make_shared<const FrameData>(desc, s, resources, store);
  const regions::FrameContext frame(desc, s, resources, data);
  InstanceContext ctx;
  // Validation, the timed job and the CPU trace must use the same cuts
  // and encoder boundaries. Instrumentation never enters the preset key.
  ctx.time_each_dispatch = true;
  ctx.graph = &*built.graph;
  ctx.canonical = &canon;
  ctx.plan = plan.plan.get();
  ctx.registry = registry;
  ctx.preset = &*resolved;
  ctx.resolver = &resolver;
  ctx.device = &device;
  ctx.capacities = &capacities;
  ctx.frame = frame.context();
  inspect(ctx);
}

}  // namespace palladion::render::view3d::testing
