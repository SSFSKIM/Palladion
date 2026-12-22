#pragma once
#include <algorithm>
#include <stdexcept>
#include <variant>
#include "../src/record.h"
#include "palladion/graph/registry.h"
#include "palladion/render/view3d/view.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"

namespace palladion::render::view3d::build_trial {

// No arm shares an identity with a renderer. C–F write no valid lists:
// their own reader starts at null and cannot create a tail ticket.
inline std::string id(char arm) {
  return std::string(view_implementation(gpu::DeviceClass::VulkanCore, CountLinks::Granted)) + ".build" + arm;
}

inline void install(graph::Registry& target, graph::Registry& source, char arm) {
  const auto cls = gpu::DeviceClass::VulkanCore;
  register_parallel_tail32(source);
  const auto base = std::string(view_implementation(cls, CountLinks::Granted));
  auto impl = *source.implementation("engine.view3d", base + ".parallel32");
  impl.id = id(arm);
  impl.group.clear();
  auto& x = impl.exec;
  auto swap = [&](std::string_view suffix, const auto& replacement) {
    const auto old = std::ranges::find_if(x.modules, [&](const auto& m) { return m->id.ends_with(suffix); });
    if (old == x.modules.end()) throw std::logic_error("missing trial pipeline");
    for (auto& pipeline : x.pipelines)
      std::visit([&](auto& p) { if (p.module == *old) p.module = replacement; }, pipeline);
    *old = replacement;
  };
  auto shaders = [&](const auto& mesh, const auto& cards) {
    swap("::view_count_build", mesh);
    swap("::view_count_card_build", cards);
  };
  switch (arm) {
    case 'A': break;
    case 'B':
      shaders(check::trial_batch_mesh(), check::trial_batch_card());
      x.record = [](graph::RecordContext& c) { record_view(c, false, 16 * 8); };
      break;
    case 'C': shaders(check::trial_floor_mesh(), check::trial_floor_card()); break;
    case 'D': shaders(check::trial_counter_mesh(), check::trial_counter_card()); break;
    case 'E': shaders(check::trial_compact_mesh(), check::trial_compact_card()); break;
    case 'F': shaders(check::trial_unlinked_mesh(), check::trial_unlinked_card()); break;
    default: throw std::logic_error("unknown build trial");
  }
  if (arm >= 'C') swap("::view_shallow", check::trial_empty());
  std::string why;
  if (!target.add_implementation(impl, &why) || !target.prefer(impl.kind, cls, {impl.id}, &why))
    throw std::logic_error(why);
}

}  // namespace palladion::render::view3d::build_trial
