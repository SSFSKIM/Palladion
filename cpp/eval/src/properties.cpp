#include "palladion/eval/properties.h"

namespace palladion::eval {

namespace {

using P = schema::PropertyId;

// Unset values: the identity transform, fully opaque and visible, white 2D paint
// with no fill (Manim's VMobject), a mid-grey dielectric, a white light of unit
// strength, a 45-degree perspective camera and an orthographic one 8 units high
// (Manim's frame), clip planes at 0.1 and 1000 m, exposure 0 EV.
constexpr PropertyInfo kRows[] = {
    {P::Translation, "translation", 3, {0, 0, 0, 0}},
    {P::Rotation, "rotation", 4, {0, 0, 0, 1}},
    {P::Angle, "angle", 1, {0}},
    {P::Scale, "scale", 3, {1, 1, 1}},
    {P::Opacity, "opacity", 1, {1}},
    {P::Visible, "visible", 1, {1}},
    {P::ZIndex, "z_index", 1, {0}},
    {P::FillColor, "fill_color", 3, {1, 1, 1}},
    {P::FillOpacity, "fill_opacity", 1, {0}},
    {P::StrokeColor, "stroke_color", 3, {1, 1, 1}},
    {P::StrokeOpacity, "stroke_opacity", 1, {1}},
    {P::StrokeWidth, "stroke_width", 1, {0.04}},
    {P::BaseColor, "base_color", 3, {0.8, 0.8, 0.8}},
    {P::Metalness, "metalness", 1, {0}},
    {P::Roughness, "roughness", 1, {0.5}},
    {P::Emission, "emission", 3, {0, 0, 0}},
    {P::LightColor, "light_color", 3, {1, 1, 1}},
    {P::Illuminance, "illuminance", 1, {1}},
    {P::VerticalFov, "vertical_fov", 1, {0.7853981633974483}},
    {P::OrthoHeight, "ortho_height", 1, {8}},
    {P::NearClip, "near_clip", 1, {0.1}},
    {P::FarClip, "far_clip", 1, {1000}},
    {P::ExposureEv100, "exposure_ev100", 1, {0}},
};

constexpr bool in_order() {
  for (std::size_t i = 0; i < std::size(kRows); ++i)
    if (std::size_t(kRows[i].id) != i) return false;
  return true;
}
static_assert(in_order(), "one row per PropertyId, in id order");
static_assert(std::size(kRows) == std::size_t(schema::PropertyId::MAX) + 1, "every PropertyId has a row");

}  // namespace

const PropertyInfo* property_info(schema::PropertyId id) {
  const auto i = std::size_t(id);
  return i < std::size(kRows) ? &kRows[i] : nullptr;
}

std::span<const PropertyInfo> properties() { return kRows; }

}  // namespace palladion::eval
