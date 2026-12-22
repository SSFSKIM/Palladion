#pragma once
#include <algorithm>
#include <stdexcept>
#include <variant>
#include "../src/record.h"
#include "palladion/graph/registry.h"
#include "palladion/render/view3d/view.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"

namespace palladion::render::view3d::build_trial {

// No arm shares an identity with a renderer. C–J supply no readable lists:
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
    case 'G': shaders(check::trial_adjacent_mesh(), check::trial_adjacent_card()); break;
    case 'H': shaders(check::trial_quad_mesh(), check::trial_quad_card()); break;
    case 'I': shaders(check::trial_image_mesh(), check::trial_image_card()); break;
    case 'J': shaders(check::trial_exchange_mesh(), check::trial_exchange_card()); break;
    default: throw std::logic_error("unknown build trial");
  }
  if (arm >= 'C') swap("::view_shallow", check::trial_empty());
  // Same allocation, clear and pass boundary for every layout. Only I
  // uses the image. Clear it outside the measured build, at 1x not 4x.
  if (arm == 'A' || arm >= 'F') {
    x.plan = [plan = x.plan](auto nodes, const auto& pc) {
      auto f = plan(nodes, pc);
      const auto slot = graph::SlotRef::own(std::uint32_t(f.slots.size()));
      f.slots.push_back({"head image", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::R32Uint,
                         gpu::kTexStorage | gpu::kTexColorTarget, 1});
      auto build = std::ranges::find(f.passes, "build", &graph::PassTemplate::name);
      if (build == f.passes.end() || build->uses.size() != 11) throw std::logic_error("unexpected build");
      build->uses.push_back({slot, gpu::Access::ReadWrite, gpu::kStageFragment});
      f.passes.insert(f.passes.begin(), graph::PassTemplate{"clear head image", gpu::PassKind::Render, 0,
          graph::Axis::None, {{slot, gpu::Access::Write, gpu::kStageColorTarget}}, {}, {}});
      return f;
    };
    x.sizes = [sizes = x.sizes](const graph::SizeContext& c) {
      auto s = sizes(c);
      s.slots.push_back(0);
      return s;
    };
    x.record = [arm](graph::RecordContext& c) {
      if (!c.template_index) {
        if (auto* e = c.open()) e->end();
        return;
      }
      auto original = c;
      --original.template_index;
      record_view(original, false, 8, arm == 'I');
    };
  }
  std::string why;
  if (!target.add_implementation(impl, &why) || !target.prefer(impl.kind, cls, {impl.id}, &why))
    throw std::logic_error(why);
}

}  // namespace palladion::render::view3d::build_trial
