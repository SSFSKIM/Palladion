#pragma once
#include <gtest/gtest.h>
#include <algorithm>
#include <bit>
#include <span>
#include "pressure.h"
#include "store.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::testing {

// A held 14x14 stack. Scramble draw order relative to depth, including
// the nearest draw (17 * 15 == 63 mod 64), and keep the back visible.
inline PressureShot deep_colour(std::uint32_t w, std::uint32_t h) {
  auto shot = pressure(w, h, 64, 1);
  scene::DescriptionBuilder b;
  b.view(*shot.frame->view);
  for (auto draw : shot.frame->scene3->draws) {
    const auto z = (draw.entity - 1) * 17 % 64;
    auto& m = draw.model.front();
    m[0] = m[5] = .125f;
    m[14] = z / 1024.f;
    auto& c = draw.material.base_color;
    c = {0, 0, 0, 1.f / 32};
    c[z < 32 ? 0 : z < 56 ? 1 : 2] = 1;
    b.draw3(draw);
  }
  b.overlay_step({});
  shot.frame = b.finish();
  return shot;
}

inline ::testing::AssertionResult check_deep_colour(std::uint32_t w, std::uint32_t h,
    std::span<const std::uint32_t> linear, std::span<const std::uint8_t> rgba,
    std::span<const std::uint32_t> ids) {
  using U = std::uint32_t;
  if (w < 14 || h < 14 || ids.size() != std::size_t(w) * h ||
      linear.size() != 4 * ids.size() || rgba.size() != linear.size())
    return ::testing::AssertionFailure() << "wrong deep colour extent";
  // With r=31/32, front to back: B=1-r^8, G=r^8-r^32, R=r^32-r^64.
  // Binary16 at Y10, then eight equal terms summed and divided exactly.
  constexpr float value[] = {1892.f / 8192, 1694.f / 4096, 1837.f / 8192};
  constexpr U code[] = {132, 172, 130};
  for (U y = 0; y < h; ++y) {
    for (U x = 0; x < w; ++x) {
      const auto i = std::size_t(y) * w + x;
      const bool hot = x >= w / 2 - 7 && x < w / 2 + 7 && y >= h / 2 - 7 && y < h / 2 + 7;
      if (ids[i] != (hot ? 16u : 0u))
        return ::testing::AssertionFailure() << "wrong ID at (" << x << ", " << y << "): " << ids[i];
      for (U k = 0; k < 4; ++k) {
        const auto j = 4 * i + k;
        const float want = k == 3 ? 1.f : hot ? value[k] : 0.f;
        const U packed = k == 3 ? 255 : hot ? code[k] : 0;
        if (linear[j] != std::bit_cast<U>(want) || rgba[j] != packed)
          return ::testing::AssertionFailure() << "colour (" << x << ", " << y << ") channel " << k
              << ": linear bits " << linear[j] << " vs " << std::bit_cast<U>(want)
              << ", code " << U(rgba[j]) << " vs " << packed;
      }
    }
  }
  return ::testing::AssertionSuccess();
}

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
                   std::uint32_t sheets, bool learned, std::uint32_t bound_ns, Inspect inspect, bool sparse = false,
                   std::uint32_t scale = 0, std::uint32_t empty_pages = 0) {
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
  if (empty_pages) {
    ASSERT_EQ(scale, 1u);
    ASSERT_TRUE(empty_pages == 8 || empty_pages == 128 || empty_pages == 512);
  }
  if (!scale) {
    register_view3d(r);
  } else {
    // The same preset, program and resources in every arm. Make only
    // resolve's row charge steeper to force smaller (never larger) cuts.
    // Changing dispatch_ns instead would also resize the ticket pages.
    ASSERT_TRUE(scale == 1 || scale == 2 || scale == 4);
    Registry source = r;
    register_view3d(source);
    for (const auto& impl : source.implementations()) {
      if (impl->kind != "engine.view3d") continue;
      auto copy = *impl;
      copy.exec.plan = [make = impl->exec.plan, scale](auto shapes, const auto& pc) {
        auto f = make(shapes, pc);
        for (auto& pass : f.passes)
          if (pass.name == "resolve") pass.cost.value().counts.at(0).second *= scale;
        return f;
      };
      if (empty_pages) {
        // Split only the empty first queue. The real size calculation
        // still sets every capacity, live quantum and dispatch bound.
        // Leave its peak charge intact even if the smaller pages cost less.
        copy.exec.sizes = [size = impl->exec.sizes, empty_pages](const SizeContext& c) {
          auto s = size(c);
          if (!s.error.empty()) return s;
          auto& idle = s.counts.at(0);
          auto pages = std::ranges::find(s.counts, "pages", &Count::name);
          auto args = std::ranges::find(c.fragment.slots, "tail arguments", &SlotTemplate::role);
          const auto quantum = idle.total / empty_pages;
          if (idle.name != "tail32" || idle.total != 32768 || !idle.worst || quantum > *idle.worst ||
              pages == s.counts.end() || args == c.fragment.slots.end()) {
            s.error = "cannot split the idle queue within its dispatch limit";
            return s;
          }
          const auto old = 1 + (idle.total - 1) / *idle.worst;
          idle.worst = quantum;
          s.bands = s.bands - std::uint32_t(old) + empty_pages;
          pages->total = s.bands;
          s.slots.at(args - c.fragment.slots.begin()) = 12ull * s.bands;
          return s;
        };
      }
      std::string error;
      ASSERT_TRUE(r.add_implementation(copy, &error)) << error;
      for (auto cls : copy.classes) ASSERT_TRUE(r.prefer(copy.kind, cls, {copy.id}, &error)) << error;
    }
  }
  regions::register_composite(r);
  auto registry = r.freeze();
  auto preset = builtin_preset("preview", *registry);
  ASSERT_TRUE(preset);
  auto& s = *preset->settings;
  s.output_width = width;
  s.output_height = height;
  s.shutter_steps = 1;
  s.samples_3d = 4;
  if (scale) {
    auto timed = std::make_unique<schema::TuningEntryT>();
    timed->name = "timed";
    timed->value = 1;
    preset->tuning->entries.push_back(std::move(timed));
  }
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
  if (empty_pages) capacities.learn({"engine.view3d", impl, "tail32", resolved->key}, 32768);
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
  ctx.time_each_dispatch = !scale;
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
