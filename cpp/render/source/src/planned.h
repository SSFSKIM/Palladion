// The end of describing a position, one way for a frame of one package and for a mix of a film's.
#pragma once
#include <string>
#include <utility>

#include "palladion/graph/key.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/probe.h"
#include "palladion/graph/today.h"
#include "palladion/render/loop/engine.h"

namespace palladion::render::source {

// Gives `to` the graph, its plan and the key it is recorded under; or gives back why not.
inline std::string plan_into(loop::Described& to, graph::BuildResult built, graph::PlanMemo& plans,
                             const graph::ResolvedPreset& preset, const graph::RegistrySnapshot& registry) {
  if (!built.graph) {
    std::string why = "graph construction failed";
    for (const auto& error : built.errors) why += "\n" + error.to_string();
    return why;
  }
  auto shaped = plans.get(*built.graph, preset, registry);
  to.fault = !shaped.plan;  // every refusal of the lowering is a defect (graph/plan.h, Lowered)
  if (!shaped.plan) return "graph lowering failed: " + shaped.error;
  to.graph = std::make_shared<const graph::Graph>(std::move(*built.graph));
  to.canonical = std::move(shaped.canonical);
  to.plan = std::move(shaped.plan);
  // The loop's 64-bit record join field, never used for cache identity.
  const graph::probe::Span probe("frame key");
  const auto key = graph::frame_key(*to.graph);
  to.frameKey = 0;
  for (unsigned i = 0; i < 8; ++i) to.frameKey |= std::uint64_t(key.bytes[i]) << (8 * i);
  return {};
}

}  // namespace palladion::render::source
