#include "palladion/eval/properties.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <type_traits>

namespace palladion::eval {

namespace {

using P = schema::PropertyId;

// Unset values: the identity transform, fully opaque and visible, white 2D paint
// with no fill (Manim's VMobject), a mid-grey dielectric, a white light of unit
// strength, a 45-degree perspective camera and an orthographic one 8 units high
// (Manim's frame), clip planes at 0.1 and 1000 m, exposure 0 EV; a tracker at 0, no
// stroke scaling, a path's whole visible range, no dash offset. Geometry has no
// components: only a warp clip writes it (C3 AD8). A glyph
// draws its own item, choice 0 (C3 AD9). A paint rank of 0: node order decides. A lamp of one
// lumen, a sky white at the horizon and below it. No skew, and the node's own place in the paint order. A layer plain
// flat, of no distance, as bright as drawn; a lens with no aperture, sharp at 20 units. Visible, Choice, Order and
// WorldChoice are discrete (C3 AD13).
constexpr PropertyInfo kRows[] = {
    {P::Translation, "translation", 3, {0, 0, 0, 0}},
    {P::Rotation, "rotation", 4, {0, 0, 0, 1}},
    {P::Angle, "angle", 1, {0}},
    {P::Scale, "scale", 3, {1, 1, 1}},
    {P::Opacity, "opacity", 1, {1}},
    {P::Visible, "visible", 1, {1}, true},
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
    {P::Value, "value", 2, {0, 0}},
    {P::StrokeScale, "stroke_scale", 1, {1}},
    {P::TrimStart, "trim_start", 1, {0}},
    {P::TrimEnd, "trim_end", 1, {1}},
    {P::DashOffset, "dash_offset", 1, {0}},
    {P::Geometry, "geometry", 0, {}},
    {P::Choice, "choice", 1, {0}, true},
    {P::PaintRank, "paint_rank", 1, {0}},
    {P::StopOffset, "stop_offset", 1, {0}},
    {P::GradientFrom, "gradient_from", 3, {0, 0, 0}},
    {P::GradientTo, "gradient_to", 3, {1, 0, 0}},
    {P::ColorByShare, "color_by_share", 1, {1}},
    {P::Power, "power", 1, {1}},
    {P::HorizonColor, "horizon_color", 3, {1, 1, 1}},
    {P::GroundColor, "ground_color", 3, {1, 1, 1}},
    {P::LayerOpacity, "layer_opacity", 1, {1}},
    {P::BlurSigma, "blur_sigma", 2, {0, 0}},
    {P::ShaderElement, "shader_element", 4, {0, 0, 0, 0}},
    {P::ShaderReach, "shader_reach", 1, {0}},
    {P::Skew, "skew", 3, {0, 0, 0}},
    {P::Order, "order", 1, {0}, true},
    {P::FieldOffset, "field_offset", 1, {0}},
    {P::FieldSoftness, "field_softness", 1, {0}},
    {P::FieldWeight, "field_weight", 1, {1}},
    {P::FormMelt, "form_melt", 1, {0}},
    {P::LampReach, "lamp_reach", 1, {0}},
    {P::LightGain, "light_gain", 1, {1}},
    {P::LightAt, "light_at", 1, {0}},
    {P::LightSoftness, "light_softness", 1, {0}},
    {P::WorldChoice, "world_choice", 1, {0}, true},
    {P::Distance, "distance", 1, {0}},
    {P::Brightness, "brightness", 1, {1}},
    {P::FocusDistance, "focus_distance", 1, {20}},
    {P::Aperture, "aperture", 1, {0}},
    {P::LensShift, "lens_shift", 2, {0, 0}},
    {P::EdgeSoftness, "edge_softness", 1, {0}},
    {P::Grain, "grain", 1, {0}},
    {P::SampleTime, "sample_time", 1, {0}},
    {P::Strength, "strength", 1, {1}},
    {P::Shade, "shade", 3, {1, 1, 1}},
    {P::Bloom, "bloom", 1, {0}},
    {P::BloomFrom, "bloom_from", 1, {1}},
    {P::Halation, "halation", 1, {0}},
    {P::Contrast, "contrast", 1, {1}},
    {P::ContrastAround, "contrast_around", 1, {0.18}},
    {P::Saturation, "saturation", 1, {1}},
    {P::TintDarks, "tint_darks", 3, {0, 0, 0}},
    {P::TintLights, "tint_lights", 3, {0, 0, 0}},
    {P::FilmGrain, "film_grain", 1, {0}},
    {P::Exposure, "exposure", 1, {0}},
    {P::LampRadius, "lamp_radius", 1, {0}},
    {P::ConeAngle, "cone_angle", 1, {6.283185307179586}},
    {P::ConeSoftness, "cone_softness", 1, {0}},
    {P::LightSpecular, "light_specular", 1, {1}},
    {P::LightDiffuse, "light_diffuse", 1, {1}},
    {P::Specular, "specular", 1, {1}},
    {P::Coat, "coat", 1, {0}},
    {P::CoatRoughness, "coat_roughness", 1, {0}},
    {P::Anisotropy, "anisotropy", 1, {0}},
    {P::AnisotropyTurn, "anisotropy_turn", 1, {0}},
    {P::Sheen, "sheen", 3, {0, 0, 0}},
    {P::SheenRoughness, "sheen_roughness", 1, {0.3}},
    {P::CutColor, "cut_color", 3, {0, 0, 0}},
    {P::LightShadowed, "light_shadowed", 1, {0}},
    {P::PlaneTurn, "plane_turn", 4, {0, 0, 0, 1}},
    {P::Glare, "glare", 1, {0}},
    {P::Vignette, "vignette", 1, {0}},
    {P::MotionBlur, "motion_blur", 1, {1}},
    {P::ScaleRange, "scale_range", 2, {0, 1}},
    {P::Age, "age", 1, {1}},
    {P::RestSize, "rest_size", 3, {1, 1, 1}},
    {P::InsideShare, "inside_share", 1, {1}},
    {P::Velocity, "velocity", 3, {0, 0, 0}},
    {P::Gusts, "gusts", 1, {0}},
    {P::Slack, "slack", 1, {0}},
    {P::Heat, "heat", 1, {0}},
    {P::Outward, "outward", 1, {0}},
    {P::Translucency, "translucency", 1, {0}},
    {P::TranslucentColor, "translucent_color", 3, {1, 1, 1}},
    {P::TranslucentStraight, "translucent_straight", 1, {0}},
    {P::TranslucentRoughness, "translucent_roughness", 1, {0}},
};

// Its place in kRows plus one, or 0: some ids have no property (package.fbs PropertyId).
constexpr auto kRowOf = [] {
  std::array<std::uint8_t, std::size_t(P::MAX) + 1> at{};
  for (std::size_t i = 0; i < std::size(kRows); ++i) at[std::size_t(kRows[i].id)] = std::uint8_t(i + 1);
  return at;
}();
static_assert(std::ranges::is_sorted(kRows, std::less{}, &PropertyInfo::id) && std::ranges::count_if(kRowOf, [](auto at) { return at != 0; }) == std::ssize(kRows),
              "one row per PropertyId, in id order");
static_assert(std::size(kRows) == std::extent_v<std::remove_reference_t<decltype(schema::EnumValuesPropertyId())>>, "every PropertyId has a row");

}  // namespace

const PropertyInfo* property_info(schema::PropertyId id) {
  const auto i = std::size_t(id);
  return i >= std::size(kRowOf) || !kRowOf[i] ? nullptr : &kRows[kRowOf[i] - 1];
}

std::span<const PropertyInfo> properties() { return kRows; }

namespace {
// Separate calls, so that the two are never fused into a sincos (expr_ops.cpp's lsin, lcos).
[[gnu::noinline]] double turn_sin(double x) { return std::sin(x); }
[[gnu::noinline]] double turn_cos(double x) { return std::cos(x); }
}  // namespace

Turn turn_of(double angle) { return {turn_cos(angle), turn_sin(angle)}; }

Linear linear_part(const std::array<double, 4>& rotation, double angle, const std::array<double, 4>& skew,
                   const std::array<double, 4>& scale) {
  const double x = rotation[0], y = rotation[1], z = rotation[2], w = rotation[3];
  const double r[3][3] = {
      {1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)},
      {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
      {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)},
  };
  const Turn turn = turn_of(angle);
  const double c = turn.cos, sn = turn.sin;
  const double rz[3][3] = {{c, -sn, 0}, {sn, c, 0}, {0, 0, 1}};
  const bool skewed = skew[0] != 0 || skew[1] != 0 || skew[2] != 0;
  Linear out;
  for (int row = 0; row < 3; ++row) {
    double v[3];
    for (int col = 0; col < 3; ++col) {
      v[col] = 0;
      for (int k = 0; k < 3; ++k) v[col] = v[col] + (r[row][k] * rz[k][col]);
    }
    if (skewed) {  // its columns under K, the last first: each takes those before it as they were
      v[2] = ((v[0] * skew[1]) + (v[1] * skew[2])) + v[2];
      v[1] = (v[0] * skew[0]) + v[1];
    }
    for (int col = 0; col < 3; ++col) out[row][col] = v[col] * scale[col];
  }
  return out;
}

std::array<double, 4> unit_quaternion(std::array<double, 4> q) {
  const double length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
  if (!(length > 0) || !std::isfinite(length)) return {0, 0, 0, 1};
  for (double& v : q) v = v / length;
  return q;
}

std::array<double, 4> compose_rotations(const std::array<double, 4>& base, const std::array<double, 4>& offset) {
  const std::array<double, 4> q = unit_quaternion(offset);
  // The identity (either sign) changes nothing, not even the base's last bits.
  if (q[0] == 0 && q[1] == 0 && q[2] == 0 && std::abs(q[3]) == 1) return base;
  const std::array<double, 4> p = unit_quaternion(base);
  return unit_quaternion({p[3] * q[0] + p[0] * q[3] + p[1] * q[2] - p[2] * q[1],
                          p[3] * q[1] - p[0] * q[2] + p[1] * q[3] + p[2] * q[0],
                          p[3] * q[2] + p[0] * q[1] - p[1] * q[0] + p[2] * q[3],
                          p[3] * q[3] - p[0] * q[0] - p[1] * q[1] - p[2] * q[2]});
}

void tween_value(schema::PropertyId id, std::span<const double> from, std::span<const double> to, double r,
                 std::span<double> out) {
  if (!is_turn(id)) {
    for (std::size_t j = 0; j < out.size(); ++j) out[j] = from[j] + ((to[j] - from[j]) * r);
    return;
  }
  const std::array<double, 4> a = unit_quaternion({from[0], from[1], from[2], from[3]});
  std::array<double, 4> b = unit_quaternion({to[0], to[1], to[2], to[3]});
  double d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
  if (d < 0) {  // q and -q are one rotation: take the shorter way round
    for (double& v : b) v = -v;
    d = -d;
  }
  double wa = 1 - r, wb = r;  // nearly parallel: lerp, then normalize
  if (d < 0.9995) {
    const double theta = std::acos(d), s = std::sin(theta);
    wa = std::sin((1 - r) * theta) / s;
    wb = std::sin(r * theta) / s;
  }
  const std::array<double, 4> q =
      unit_quaternion({wa * a[0] + wb * b[0], wa * a[1] + wb * b[1], wa * a[2] + wb * b[2], wa * a[3] + wb * b[3]});
  std::copy(q.begin(), q.end(), out.begin());
}

}  // namespace palladion::eval
