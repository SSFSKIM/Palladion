#include "palladion/render/regions/reference.h"

#include <stdexcept>
#include <string>
#include <variant>

#include "palladion/graph/forms.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_motion_reference_shaders.h"

namespace palladion::render::regions::testing {

void default_contraction(graph::Registry& r) {
  // Register independently of r: its overlay producer may already own Y5.
  graph::Registry source;
  graph::register_today_kinds(source);
  graph::register_engine_forms(source);
  register_composite(source);
  std::string why;
  for (auto id : {kOverlay, kOverlayTiled, kPicture, kPicking}) {
    const auto* form = source.form(id);
    if (!form) throw std::logic_error(std::string("missing composite form: ") + id);
    if (const auto* prior = r.form(id)) {
      if (*prior != *form) throw std::logic_error(std::string("incompatible composite form: ") + id);
    } else if (!r.add_form(*form, &why)) {
      throw std::logic_error(why);
    }
  }

  // Clone all entry points and recording callbacks, never a second arithmetic
  // implementation. This control cannot share a cache identity with production.
  const auto* pinned = source.implementation("engine.composite", "motion.composite");
  const auto module = reference::motion();
  if (!pinned || pinned->exec.modules.size() != 1 || !pinned->exec.modules.front()->noContract || module->noContract)
    throw std::logic_error("expected a pinned composite and its default-contraction control");
  auto control = *pinned;
  control.id = "control.default-contraction";
  control.group.clear();
  control.exec.modules = {module};
  for (auto& pipeline : control.exec.pipelines)
    std::get<gpu::ComputePipelineDesc>(pipeline).module = module;
  if (!r.add_implementation(control, &why)) throw std::logic_error(why);
  for (auto cls : control.classes)
    if (!r.prefer(control.kind, cls, {control.id}, &why)) throw std::logic_error(why);
}

}  // namespace palladion::render::regions::testing
