// What arrives at a view's surfaces, told at half the view's size and read by the pixels between (shaders/view3d/coarse_light.slang).
#pragma once
#include "palladion/graph/registry.h"

namespace palladion::render::view3d {

/// Of a view's surfaces at half its size (shadows::kCoarser): what each sends back of the light that arrives, without its own
/// colour. Ports: engine.lit3d's of the view itself, those of transparent surfaces empty, but that its lamps' shares are those of
/// the coarser surfaces; what a package's shaders make of the view's surfaces; and the coarser surfaces. Parameters:
/// engine.view3d's, and the step whose lamps and sky light it.
///   first  RGBA32Uint  a pixel's first surface
///   rest   16 bytes    the others', by Surface::index
inline constexpr char kLightPlaces[] = "engine.light.places", kLightPlacesForm[] = "light_places.v1";
/// And the finished light of the view's own surfaces from it, in their own colours; an alpha of -1 where a surface asks for
/// itself. The same ports, its shares not read, and then the joins (shadows::kJoins) and the last one's product.
///   first  RGBA16Float  a pixel's first surface: radiance and 1, or as a screen shows it and 0
///   rest   8 bytes      the others', by Surface::index
inline constexpr char kLightAnswers[] = "engine.light.answers", kLightAnswersForm[] = "light_answers.v1";

/// After register_lit_kind and register_shadows.
void register_coarse_light(graph::Registry&);

}  // namespace palladion::render::view3d
