#include "images_step.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <variant>

#include "palladion/shaders/pld_view3d_exact_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d::images_step {
namespace {

using Module = std::shared_ptr<const gpu::ShaderModule>;

// bind.py's SHADES.
Module of(const Module& plain) {
  using namespace shaders;
  static const auto pairs = std::to_array<std::array<Module, 2>>({
      {view_opaque(), view_opaque_images()}, {view_opaque_lamps(), view_opaque_lamps_images()}, {view_coded(), view_coded_images()}, {view_under(), view_under_images()},
      {view_see(), view_see_images()}, {view_glass_see(), view_glass_see_images()}, {view_lit_see(), view_lit_see_images()},
      {view_lit_materials_see(), view_lit_materials_see_images()}, {view_lit_materials_see_air(), view_lit_materials_see_air_images()},
      {view_lit_see_metal(), view_lit_see_metal_images()}, {view_lit_materials_see_metal(), view_lit_materials_see_metal_images()}, {view_lit_materials_see_metal_air(), view_lit_materials_see_metal_air_images()}, {view_see_metal(), view_see_metal_images()},
      {view_shade_cards_metal(), view_shade_cards_metal_images()},
      {view_tile_draw(), view_tile_draw_images()}, {view_tile_draw_lamps(), view_tile_draw_lamps_images()},
      {view_lit_materials(), view_lit_materials_images()}, {view_opaque_lit_materials(), view_opaque_lit_materials_images()},
      {view_lit_materials_around(), view_lit_materials_around_images()}, {view_opaque_lit_materials_around(), view_opaque_lit_materials_around_images()},
      {view_count_build_metal(), view_count_build_metal_images()}, {view_requested_build_metal(), view_requested_build_metal_images()},
      {view_shade(), view_shade_images()}, {view_shade_cards(), view_shade_cards_images()}, {view_opaque_shade(), view_opaque_shade_images()},
      {view_shaded_lists(), view_shaded_lists_images()},
      {view_lit(), view_lit_images()}, {view_lit_suns(), view_lit_suns_images()}, {view_lit_around(), view_lit_around_images()}, {view_lit_around_suns(), view_lit_around_suns_images()},
      {view_opaque_lit(), view_opaque_lit_images()}, {view_opaque_lit_suns(), view_opaque_lit_suns_images()},
      {view_opaque_lit_around(), view_opaque_lit_around_images()}, {view_opaque_lit_around_suns(), view_opaque_lit_around_suns_images()},
      {view_lit_left(), view_lit_left_images()}, {view_lit_left_around(), view_lit_left_around_images()},
      {view_lit_left_materials(), view_lit_left_materials_images()}, {view_lit_left_materials_around(), view_lit_left_materials_around_images()},
      {view_see_air(), view_see_air_images()}, {view_shade_air(), view_shade_air_images()}, {view_shade_cards_air(), view_shade_cards_air_images()}, {view_shade_cards_metal_air(), view_shade_cards_metal_air_images()},
      {view_lit_air(), view_lit_air_images()}, {view_opaque_lit_air(), view_opaque_lit_air_images()}, {view_lit_see_air(), view_lit_see_air_images()}, {view_lit_see_metal_air(), view_lit_see_metal_air_images()},
      {view_lit_around_air(), view_lit_around_air_images()}, {view_opaque_lit_around_air(), view_opaque_lit_around_air_images()},
      {view_opaque_shade_air(), view_opaque_shade_air_images()},
      {view_lit_materials_air(), view_lit_materials_air_images()}, {view_opaque_lit_materials_air(), view_opaque_lit_materials_air_images()},
      {view_lit_materials_around_air(), view_lit_materials_around_air_images()},
      {view_opaque_lit_materials_around_air(), view_opaque_lit_materials_around_air_images()},
      {view_shaded_tail_32(), view_shaded_tail_32_images()}, {view_shaded_tail_128(), view_shaded_tail_128_images()},
      {view_shaded_tail_512(), view_shaded_tail_512_images()}, {view_shaded_tail_4096(), view_shaded_tail_4096_images()},
      {view_shaded_tail_parallel32(), view_shaded_tail_parallel32_images()}, {view_shaded_tail_parallel128(), view_shaded_tail_parallel128_images()},
  });
  const auto it = std::ranges::find(pairs, plain, [](const auto& p) { return p[0]; });
  return it == pairs.end() ? nullptr : (*it)[1];
}
Module with_whole_lamps(const Module& plain) {
  using namespace shaders;
  return plain == view_opaque() ? view_opaque_lamps() : plain == view_tile_draw() ? view_tile_draw_lamps() : nullptr;
}
Module in_air(const Module& plain) {
  using namespace shaders;
  static const auto pairs = std::to_array<std::array<Module, 2>>({
      {view_see(), view_see_air()}, {view_cards(), view_cards_air()}, {view_shade(), view_shade_air()}, {view_shade_cards(), view_shade_cards_air()},
      {view_shade_cards_metal(), view_shade_cards_metal_air()}, {view_opaque_shade(), view_opaque_shade_air()}, {view_lit(), view_lit_air()}, {view_opaque_lit(), view_opaque_lit_air()},
      {view_lit_see(), view_lit_see_air()}, {view_lit_materials_see(), view_lit_materials_see_air()}, {view_lit_cards(), view_lit_cards_air()}, {view_lit_sheets(), view_lit_sheets_air()},
      {view_lit_see_metal(), view_lit_see_metal_air()}, {view_lit_materials_see_metal(), view_lit_materials_see_metal_air()}, {view_lit_cards_metal(), view_lit_cards_metal_air()}, {view_lit_around(), view_lit_around_air()},
      {view_opaque_lit_around(), view_opaque_lit_around_air()}, {view_lit_materials(), view_lit_materials_air()},
      {view_opaque_lit_materials(), view_opaque_lit_materials_air()}, {view_lit_materials_around(), view_lit_materials_around_air()},
      {view_opaque_lit_materials_around(), view_opaque_lit_materials_around_air()}, {view_shaded_lists(), view_shaded_lists_air()},
      {view_shaded_tail_32(), view_shaded_tail_32_air()}, {view_shaded_tail_128(), view_shaded_tail_128_air()},
      {view_shaded_tail_512(), view_shaded_tail_512_air()}, {view_shaded_tail_4096(), view_shaded_tail_4096_air()},
      {view_shaded_tail_parallel32(), view_shaded_tail_parallel32_air()}, {view_shaded_tail_parallel128(), view_shaded_tail_parallel128_air()},
      {view_given_lists(), view_given_lists_air()}, {view_given_tail_32(), view_given_tail_32_air()}, {view_given_tail_128(), view_given_tail_128_air()},
      {view_given_tail_512(), view_given_tail_512_air()}, {view_given_tail_4096(), view_given_tail_4096_air()},
      // The air is asked by one kernel for any lamps, which leaves no pixel to another.
      {view_lit_suns(), view_lit_air()}, {view_opaque_lit_suns(), view_opaque_lit_air()}, {view_lit_around_suns(), view_lit_around_air()},
      {view_opaque_lit_around_suns(), view_opaque_lit_around_air()},
  });
  const auto it = std::ranges::find(pairs, plain, [](const auto& p) { return p[0]; });
  return it == pairs.end() ? nullptr : (*it)[1];
}

/// Of a module that shades and has no form that asks the air: whether nothing is missing for that.
bool plain_there_too(const Module& m) {
  using namespace shaders;
  return m == view_lit_left() || m == view_lit_left_around() || m == view_lit_left_materials() || m == view_lit_left_materials_around();  // the air's kernels leave no pixel to these
}

template <class Twin>
void doubled(graph::Executable& x, Twin&& own, std::span<const std::array<Module, 2>> more, const char* name) {
  const auto twin = [&](const Module& m) {
    const auto it = std::ranges::find(more, m, [](const auto& p) { return p[0]; });
    return it == more.end() ? own(m) : (*it)[1];
  };
  const std::size_t modules = x.modules.size(), pipelines = x.pipelines.size();
  for (std::size_t i = 0; i < modules; ++i)
    if (auto m = twin(x.modules[i]))
      if (std::ranges::find(x.modules, m) == x.modules.end()) x.modules.push_back(std::move(m));
  for (std::size_t i = 0; i < pipelines; ++i) {
    auto p = x.pipelines[i];
    std::visit([&](auto& d) {
      if (auto m = twin(d.module)) d.module = std::move(m), d.label += name;
    }, p);
    x.pipelines.push_back(std::move(p));
  }
}
}  // namespace

void with_images(graph::Executable& x, std::span<const std::array<Module, 2>> more) { doubled(x, of, more, ".images"); }

void with_air(graph::Executable& x, std::span<const std::array<Module, 2>> more) {
  constexpr const char* kBodies = "kAirBodies";  // air.slang
  const std::size_t own = x.pipelines.size();
  for (std::size_t i = 0; i < own; ++i)
    std::visit([](const auto& d) {
      if (of(d.module) && !in_air(d.module) && !plain_there_too(d.module)) throw std::logic_error(d.label + " shades and has no form that asks the air");
    }, x.pipelines[i]);
  doubled(x, in_air, more, ".air");
  for (std::size_t i = own; i < 2 * own; ++i) {
    auto with = x.pipelines[i];
    const auto of = [&](auto& p, bool bodies) {
      std::visit([&](auto& d) {
        if (std::ranges::find(d.module->constants, kBodies, &gpu::ShaderConstant::name) == d.module->constants.end()) return;
        d.constants = {{kBodies, bodies}};
        if (bodies) d.label += ".bodies";
      }, p);
    };
    of(x.pipelines[i], false), of(with, true);
    x.pipelines.push_back(std::move(with));
  }
}

void with_lamps(graph::Executable& x) { doubled(x, with_whole_lamps, {}, ".lamps"); }

void without_images(graph::Executable& x) {
  x.pipelines.resize(x.pipelines.size() / 2);
  std::vector<Module> kept;
  for (const auto& m : x.modules)
    if (std::ranges::none_of(x.modules, [&](const auto& plain) { return of(plain) == m; })) kept.push_back(m);
  x.modules = std::move(kept);
}

Pipelines of_frame(const graph::RecordContext& c, bool images) {
  const std::size_t own = c.pipelines.size() / 2;
  return c.pipelines.subspan(images ? own : 0, own);
}

raster_step::Pipelines of_draws(Pipelines all, std::size_t whole, std::size_t cut) {
  const std::size_t own = all.size() / 2;
  return {all[whole], all[own + cut], all[own + whole]};
}
raster_step::Pipelines of_draws(Pipelines all, bool lamps, std::size_t whole, std::size_t cut, std::size_t facing) {
  const std::size_t own = all.size() / 2, from = lamps ? own / 2 : 0;
  auto out = of_draws(all, from + whole, from + cut);
  out.facing = all[from + facing], out.facing_images = all[own + from + facing], out.leaves_out = true;
  return out;
}

}  // namespace palladion::render::view3d::images_step
