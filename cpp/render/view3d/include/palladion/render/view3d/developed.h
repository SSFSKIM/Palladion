// What a look (a view transform of cpp/render/frame's table) makes of light, for the few colours that are needed before the
// composite develops the picture: the light in the air before a bare background is developed with it, in the view. The same
// formulas stand in shaders/view3d/developed.slang.
#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace palladion::render::view3d {

enum class Developer : std::uint32_t { None = 0, Neutral = 1, Agx = 2, AgxFilm = 3 };  // developed.slang's
/// None for a transform that has no formula here.
Developer developer(std::string_view view_transform);
/// Pre-exposed light, linear, to the display-linear colour that shows it, 0 to 1.
std::array<double, 3> developed(Developer, std::array<double, 3> light);
/// The light that is developed to this display-linear colour, or to the nearest that the look can give, by its parts.
std::array<double, 3> light_of(Developer, std::array<double, 3> colour);

}  // namespace palladion::render::view3d
