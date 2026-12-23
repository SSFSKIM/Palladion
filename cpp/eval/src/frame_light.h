// A frame's light, taken a shutter step at a time from the evaluated scene: the one place that both writers of a frame
// (frame_snapshot.cpp, cpp/scene's writer) make it.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <numbers>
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

/// An automatic fill's colour is chosen, not only found. Its amount is what surfaces of the scene's mean colour send on, but
/// of at least this luminance: among dark things what no lamp reaches would be black.
inline constexpr double kFillLeast = .18;
/// And of the hue which that light has, only so much: the rest is white, which reads as a cool shade under a warm sun, where
/// the lamps' and the surfaces' own hue twice over would take every shade's colour away.
inline constexpr double kFillHue = .25;

/// What surfaces of a mean colour send on of the light that falls on them, as an automatic fill has it.
inline std::array<double, 3> sent_on(std::array<double, 3> color, const std::array<double, 3>& falls) {
  const auto luminance = [](const std::array<double, 3>& v) { return .2126 * v[0] + .7152 * v[1] + .0722 * v[2]; };
  static const double hue = std::getenv("PLD_FILL_HUE") ? std::atof(std::getenv("PLD_FILL_HUE")) : kFillHue;
  static const double least = std::getenv("PLD_FILL_LEAST") ? std::atof(std::getenv("PLD_FILL_LEAST")) : kFillLeast;
  const double bright = luminance(color);
  std::array<double, 3> sent{};
  for (std::size_t k = 0; k < 3; ++k) sent[k] = (bright <= 0 ? least : bright < least ? color[k] * (least / bright) : color[k]) * falls[k];
  const double all = luminance(sent);
  for (double& v : sent) v = all + (v - all) * hue;
  return sent;
}

struct FrameLight {
  struct Lamp {
    std::uint32_t node = 0;
    ir::Within<ir::LampValue> value;
  };
  std::vector<Lamp> lamps;  // in node order, those that give light at a step
  ir::Within<ir::SkyValue> sky;
  ir::Within<std::array<float, 3>> fill;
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
      steps.push_back(v);
    }
    std::array<double, 3> even{}, horizon{}, ground{}, fill{};  // even: all round, or overhead under a Sky
    for (const std::uint32_t i : around_) {
      const EvaluatedNode& n = node(i);
      if (!n.visible) continue;
      const NodePrep& p = e_.nodes[i];
      const double scale = n[P::Illuminance][0];
      const auto add = [&](std::array<double, 3>& to, P property) {
        for (std::size_t k = 0; k < 3; ++k) to[k] = to[k] + n[property][k] * scale;
      };
      if (p.light == Kind::Fill && p.surfaces.automatic) {
        // What the surfaces send on: a sun gives its lux to what faces it and a quarter of it to all sides evenly, a
        // panel's lumens land on the surfaces' whole area.
        std::array<double, 3> falls{};
        for (std::size_t k = 0; k < 3; ++k) falls[k] = suns[k] / 4 + (p.surfaces.area > 0 ? panels[k] / p.surfaces.area : 0);
        const auto sent = sent_on(p.surfaces.color, falls);
        for (std::size_t k = 0; k < 3; ++k) fill[k] = fill[k] + sent[k] * scale / std::numbers::pi;
      } else if (p.light == Kind::Fill) {
        add(fill, P::LightColor);
      } else {
        add(even, P::LightColor);
        if (p.light == Kind::Sky) add(horizon, P::HorizonColor), add(ground, P::GroundColor);
        else add(horizon, P::LightColor), add(ground, P::LightColor);
      }
    }
    const auto f32 = [](const std::array<double, 3>& v) { return std::array<float, 3>{float(v[0]), float(v[1]), float(v[2])}; };
    sky_.push_back({f32(even), f32(horizon), f32(ground)});
    fill_.push_back(f32(fill));
  }

  FrameLight done() const {
    FrameLight out;
    for (const auto& [i, steps] : lamps_) {
      auto value = ir::Within<ir::LampValue>::of(steps);
      if (!value.dark()) out.lamps.push_back({i, std::move(value)});
    }
    out.sky = ir::Within<ir::SkyValue>::of(sky_);
    out.fill = ir::Within<std::array<float, 3>>::of(fill_);
    return out;
  }

  void clear() {
    for (auto& [i, steps] : lamps_) steps.clear();
    sky_.clear(), fill_.clear();
  }

 private:
  using Kind = schema::LightKind;
  using P = schema::PropertyId;
  const SceneEvaluator::Impl& e_;
  std::vector<std::pair<std::uint32_t, std::vector<ir::LampValue>>> lamps_;
  std::vector<std::uint32_t> around_;  // skies, environments and fills
  std::vector<ir::SkyValue> sky_;
  std::vector<std::array<float, 3>> fill_;
};

}  // namespace palladion::eval
