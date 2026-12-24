// A frame's light, taken a shutter step at a time from the evaluated scene: the one place that both writers of a frame
// (frame_snapshot.cpp, cpp/scene's writer) make it.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

#include "palladion/ir/light.h"
#include "scene_impl.h"

namespace palladion::eval {

/// Whether a panel's sides, the first two columns of its transform, are at right angles as float32 can tell.
inline bool square_sides(const Mat4& m) {
  const double along = m[0] * m[4] + m[1] * m[5] + m[2] * m[6];
  const double x = m[0] * m[0] + m[1] * m[1] + m[2] * m[2], y = m[4] * m[4] + m[5] * m[5] + m[6] * m[6];
  return along * along <= 1e-12 * x * y;
}

/// The turn that a transform is but for a scale alike along every axis, column-major, or none where it is more than that:
/// a shear, a mirror or a scale of 0.
inline std::optional<std::array<double, 9>> turn_of(const Mat4& m) {
  std::array<double, 9> out{};
  std::array<double, 3> length{};
  for (std::size_t c = 0; c < 3; ++c) {
    length[c] = std::hypot(m[4 * c], m[4 * c + 1], m[4 * c + 2]);
    if (!(length[c] > 0) || !std::isfinite(length[c])) return std::nullopt;
    for (std::size_t r = 0; r < 3; ++r) out[3 * c + r] = m[4 * c + r] / length[c];
  }
  const auto dot = [&](std::size_t a, std::size_t b) { return out[3 * a] * out[3 * b] + out[3 * a + 1] * out[3 * b + 1] + out[3 * a + 2] * out[3 * b + 2]; };
  const double det = out[0] * (out[4] * out[8] - out[5] * out[7]) - out[3] * (out[1] * out[8] - out[2] * out[7]) + out[6] * (out[1] * out[5] - out[2] * out[4]);
  constexpr double kNear = 1e-6;
  if (det < 0 || std::fabs(dot(0, 1)) > kNear || std::fabs(dot(1, 2)) > kNear || std::fabs(dot(2, 0)) > kNear) return std::nullopt;
  return out;
}

/// An automatic fill's colour is chosen, not only found. Its amount is what surfaces of the scene's mean colour send on, but
/// of at least this luminance: among dark things what no lamp reaches would be black.
inline constexpr double kFillLeast = .35;
/// And of the hue which that light has, only so much: the rest is white, which reads as a cool shade under a warm sun, where
/// the lamps' and the surfaces' own hue twice over would take every shade's colour away.
inline constexpr double kFillHue = .25;

/// And how much more of it comes against the lamps' light than along it, of their mean way: a surface sends on what falls on
/// it, and light falls on those that face the lamps, so that the light that is sent on goes back. In a closed room under one
/// sun it would be some 4/3; at a half a room has its form, and no side of a thing goes black.
inline constexpr double kFillLean = .5;

/// What stands in the way of the light from all round sends some of it on: this much, of its own colour. So this much of a sky
/// or an environment is a fill, which near things darken and a room does not shut out, and the rest is as open as the sky is.
inline constexpr double kSkySentOn = .5;

inline double luminance(const std::array<double, 3>& v) { return .2126 * v[0] + .7152 * v[1] + .0722 * v[2]; }

/// What surfaces of a mean colour send on of the light that falls on them, as an automatic fill has it.
inline std::array<double, 3> sent_on(std::array<double, 3> color, const std::array<double, 3>& falls) {
  const double bright = luminance(color);
  std::array<double, 3> sent{};
  for (std::size_t k = 0; k < 3; ++k) sent[k] = (bright <= 0 ? kFillLeast : bright < kFillLeast ? color[k] * (kFillLeast / bright) : color[k]) * falls[k];
  const double all = luminance(sent);
  for (double& v : sent) v = all + (v - all) * kFillHue;
  return sent;
}

struct FrameLight {
  struct Lamp {
    std::uint32_t node = 0;
    ir::Within<ir::LampValue> value;
  };
  std::vector<Lamp> lamps;  // in node order, those that give light at a step
  ir::Within<ir::SkyValue> sky;
  ir::Within<ir::FillValue> fill;
  ir::Within<ir::PictureValue> picture;  // of the scene's sky_picture
};

class LightSteps {
 public:
  /// `lights`: the scene's Light nodes in node order.
  LightSteps(const SceneEvaluator::Impl& e, std::span<const std::uint32_t> lights) : e_(e) {
    for (const std::uint32_t i : lights)
      if (const auto kind = e.nodes[i].light; kind == Kind::Directional || kind == Kind::Rectangle)
        lamps_.push_back({i, {}});
      else
        around_.push_back(i);
  }

  /// The next step: `node(i)` is the EvaluatedNode of i at it, `world(i)` its world transform, `origin` the view's.
  template <class NodeOf, class WorldOf>
  void add(const std::array<double, 3>& origin, NodeOf&& node, WorldOf&& world) {
    std::array<double, 3> suns{}, panels{};  // lux on what faces them, and lumens
    struct Way {
      std::array<double, 3> to;  // unit, the way that a lamp's light goes; 0 of a panel that shines on both sides
      double much;
      bool sun;
    };
    std::vector<Way> ways;
    for (auto& [i, steps] : lamps_) {
      const EvaluatedNode& n = node(i);
      const NodePrep& p = e_.nodes[i];
      const bool sun = p.light == Kind::Directional;
      const auto& color = n[P::LightColor];
      const double strength = n[sun ? P::Illuminance : P::Power][0];
      ir::LampValue v;
      for (std::size_t k = 0; k < 3; ++k) v.color[k] = float(color[k]);
      v.strength = float(strength);
      if (!n.visible || !(v.color[0] * v.strength != 0 || v.color[1] * v.strength != 0 || v.color[2] * v.strength != 0)) {
        steps.push_back({});
        continue;
      }
      const Mat4& m = world(i);
      if (sun) {  // it shines along its local -Z
        const double length = std::sqrt(m[8] * m[8] + m[9] * m[9] + m[10] * m[10]);
        for (std::size_t k = 0; k < 3; ++k) v.direction[k] = float(length > 0 ? m[8 + k] / length : m[8 + k]);
      } else {
        for (std::size_t k = 0; k < 16; ++k) v.place[k] = float(k >= 12 && k < 15 ? m[k] - origin[k - 12] : m[k]);
      }
      for (std::size_t k = 0; k < 3; ++k) (sun ? suns : panels)[k] += color[k] * strength;
      if (const double length = std::sqrt(m[8] * m[8] + m[9] * m[9] + m[10] * m[10]); length > 0) {  // both shine along their local -Z
        const double one = p.two_sided ? 0 : -1 / length;
        ways.push_back({{m[8] * one, m[9] * one, m[10] * one}, luminance({color[0] * strength, color[1] * strength, color[2] * strength}), sun});
      }
      steps.push_back(v);
    }
    ir::PictureValue seen;
    std::array<double, 3> even{}, horizon{}, ground{}, fill{}, lean{}, automatic{};  // even: all round, or overhead under a Sky
    for (const std::uint32_t i : around_) {
      const EvaluatedNode& n = node(i);
      if (!n.visible) continue;
      const NodePrep& p = e_.nodes[i];
      const double scale = n[P::Illuminance][0];
      if (p.sky_image) {
        for (std::size_t k = 0; k < 3; ++k) seen.color[k] = float(n[P::LightColor][k] * scale);
        if (!p.sky_image->seen && seen.color == std::array<float, 3>{}) continue;  // one that is seen is black there, and no background
        const auto turn = turn_of(world(i));
        for (std::size_t k = 0; k < 9; ++k) seen.turn[k] = turn ? float((*turn)[k]) : std::numeric_limits<float>::quiet_NaN();  // refused with the frame
        continue;
      }
      const auto add = [&](std::array<double, 3>& to, P property) {
        for (std::size_t k = 0; k < 3; ++k) to[k] = to[k] + n[property][k] * scale;
      };
      if (p.light == Kind::Fill && p.surfaces.automatic) {
        // What the surfaces send on: a sun gives its lux to what faces it and a quarter of it to all sides evenly, a
        // panel's lumens land on the surfaces' whole area.
        std::array<double, 3> falls{};
        for (std::size_t k = 0; k < 3; ++k) falls[k] = suns[k] / 4 + (p.surfaces.area > 0 ? panels[k] / p.surfaces.area : 0);
        const auto sent = sent_on(p.surfaces.color, falls);
        for (std::size_t k = 0; k < 3; ++k) automatic[k] = sent[k] * scale / std::numbers::pi, fill[k] = fill[k] + automatic[k];
        // The lamps' mean way, each by the light that it gives; shorter where they disagree.
        double all = 0;
        std::array<double, 3> way{};
        for (const Way& w : ways) {
          const double part = w.sun ? w.much / 4 : p.surfaces.area > 0 ? w.much / p.surfaces.area : 0;
          all += part;
          for (std::size_t k = 0; k < 3; ++k) way[k] += w.to[k] * part;
        }
        for (std::size_t k = 0; all > 0 && fill != std::array<double, 3>{} && k < 3; ++k) lean[k] = kFillLean * way[k] / all;
      } else if (p.light == Kind::Fill) {
        add(fill, P::LightColor);
      } else {
        add(even, P::LightColor);
        if (p.light == Kind::Sky) add(horizon, P::HorizonColor), add(ground, P::GroundColor);
        else add(horizon, P::LightColor), add(ground, P::LightColor);
      }
    }
    // Its mean over all ways: the upper half's is halfway between the horizon and overhead.
    std::array<double, 3> sent{};
    for (std::size_t k = 0; k < 3; ++k) {
      sent[k] = kSkySentOn * ((even[k] + horizon[k]) / 2 + ground[k]) / 2;
      for (auto* part : {&even, &horizon, &ground}) (*part)[k] = std::max((*part)[k] - sent[k], 0.0);
      fill[k] = fill[k] + sent[k];
    }
    // Only an automatic fill leans.
    if (const double all = luminance(fill), of = luminance(automatic); of > 0 && of < all)
      for (double& v : lean) v *= of / all;
    const auto f32 = [](const std::array<double, 3>& v) { return std::array<float, 3>{float(v[0]), float(v[1]), float(v[2])}; };
    sky_.push_back({f32(even), f32(horizon), f32(ground)});
    fill_.push_back({f32(fill), f32(lean)});
    picture_.push_back(seen);
  }

  FrameLight done() const {
    FrameLight out;
    for (const auto& [i, steps] : lamps_) {
      auto value = ir::Within<ir::LampValue>::of(steps);
      if (!value.dark()) out.lamps.push_back({i, std::move(value)});
    }
    out.sky = ir::Within<ir::SkyValue>::of(sky_);
    out.fill = ir::Within<ir::FillValue>::of(fill_);
    out.picture = ir::Within<ir::PictureValue>::of(picture_);
    return out;
  }

  void clear() {
    for (auto& [i, steps] : lamps_) steps.clear();
    sky_.clear(), fill_.clear(), picture_.clear();
  }

 private:
  using Kind = schema::LightKind;
  using P = schema::PropertyId;
  const SceneEvaluator::Impl& e_;
  std::vector<std::pair<std::uint32_t, std::vector<ir::LampValue>>> lamps_;
  std::vector<std::uint32_t> around_;  // skies, environments and fills
  std::vector<ir::SkyValue> sky_;
  std::vector<ir::FillValue> fill_;
  std::vector<ir::PictureValue> picture_;
};

}  // namespace palladion::eval
