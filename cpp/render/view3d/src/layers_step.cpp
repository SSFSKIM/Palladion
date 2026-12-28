#include "palladion/render/view3d/layers.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <variant>

#include "palladion/shaders/pld_mirror_layers_shaders.h"
#include "palladion/shaders/pld_mirror_shaders.h"
#include "palladion/shaders/pld_view3d_layers_shaders.h"
#include "palladion/shaders/pld_traced_layers_shaders.h"
#include "palladion/shaders/pld_traced_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {
using Module = std::shared_ptr<const gpu::ShaderModule>;

// bind.py's LAYERED, by what each stands in the place of. A frame of suns alone has the one for any lamps.
Module layered(const Module& images) {
  using namespace shaders;
  static const auto pairs = std::to_array<std::array<Module, 2>>({
      {view_lit_around_images(), view_lit_around_layers()}, {view_opaque_lit_around_images(), view_opaque_lit_around_layers()},
      {view_lit_around_suns_images(), view_lit_around_layers()}, {view_opaque_lit_around_suns_images(), view_opaque_lit_around_layers()},
      {view_lit_left_around_images(), view_lit_left_around_layers()}, {view_lit_see_images(), view_lit_see_layers()},
      {view_lit_materials_around_images(), view_lit_materials_around_layers()}, {view_opaque_lit_materials_around_images(), view_opaque_lit_materials_around_layers()},
      {view_lit_left_materials_around_images(), view_lit_left_materials_around_layers()},
      {view_lit_around_air_images(), view_lit_around_air_layers()}, {view_opaque_lit_around_air_images(), view_opaque_lit_around_air_layers()},
      {view_lit_materials_around_air_images(), view_lit_materials_around_air_layers()},
      {view_opaque_lit_materials_around_air_images(), view_opaque_lit_materials_around_air_layers()}, {view_lit_see_air_images(), view_lit_see_air_layers()},
      {sky::shaders::mirror_images(), sky::shaders::mirror_layers()}, {sky::shaders::mirror_glass_images(), sky::shaders::mirror_glass_layers()},
      {sky::shaders::mirror_materials_images(), sky::shaders::mirror_materials_layers()},
      {sky::shaders::mirror_materials_glass_images(), sky::shaders::mirror_materials_glass_layers()},
      {traced::shaders::traced_images(), traced::shaders::traced_layers()}, {traced::shaders::traced_glass_images(), traced::shaders::traced_glass_layers()},
      {traced::shaders::traced_asks_images(), traced::shaders::traced_asks_layers()},
  });
  const auto it = std::ranges::find(pairs, images, [](const auto& p) { return p[0]; });
  return it == pairs.end() ? images : (*it)[1];
}
}  // namespace

void light_layers(graph::Registry& r) {
  std::vector<std::array<std::string, 2>> all;
  for (const auto& i : r.implementations())
    if (std::ranges::any_of(i->exec.modules, [](const Module& m) { return layered(m) != m; })) all.push_back({i->kind, i->id});
  std::string error;
  for (const auto& [kind, id] : all)
    if (!r.replace_modules(kind, id, layered, &error)) throw std::logic_error("light_layers: " + error);
}

}  // namespace palladion::render::view3d
