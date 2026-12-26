// A frame's light, taken a shutter step at a time from the evaluated scene: the one place that both writers of a frame
// (frame_snapshot.cpp, cpp/scene's writer) make it. A scene states colours as linear sRGB; what is made here is light, by its
// own primaries (ir/light_colour.h).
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
#include "palladion/ir/light_colour.h"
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

/// An automatic fill's colour is chosen, not only found. Its amount is what surfaces of the scene's mean colour send on
/// (Light.mean_color, which has a floor: python's lighting.surfaces). Of the hue which that light has, only so much is
/// kept: the rest is white, which reads as a cool shade under a warm sun, where
/// the lamps' and the surfaces' own hue twice over would take every shade's colour away.
inline constexpr double kFillHue = .25;

/// And how much more of it comes against the lamps' light than along it, of their mean way: a surface sends on what falls on
/// it, and light falls on those that face the lamps, so that the light that is sent on goes back. In a closed room under one
/// sun it would be some 4/3; at a half a room has its form, and no side of a thing goes black.
inline constexpr double kFillLean = .5;

/// What stands in the way of the light from all round sends some of it on: this much, of its own colour. So this much of a sky
/// or an environment that casts shadows is a fill, which near things darken and a room does not shut out, and the rest is as
/// open as the sky is. Where neither casts and the scene has no fill, all of it is the sky's and nothing darkens it: only a
/// frame with a fill is darkened (cpp/scene's lit_around).
inline constexpr double kSkySentOn = .5;

/// What surfaces of a mean colour, as a scene states one, send on of the light that falls on them, as an automatic fill has it.
inline std::array<double, 3> sent_on(const std::array<double, 3>& color, const std::array<double, 3>& falls) {
  std::array<double, 3> sent = ir::to_light(color);
  for (std::size_t k = 0; k < 3; ++k) sent[k] *= falls[k];
  const double all = ir::light_luminance(sent);
  for (double& v : sent) v = all + (v - all) * kFillHue;
  return sent;
}

/// How many lux a panel gives the surfaces on average, over all sides of them, for each of its lumens; `at` and `way` are its
/// place and the way its light goes. Within their reach all of it lands on them; from twice that on, what a thing of their
/// size has of it there: a quarter of what faces the panel at their middle gets, as of a sun. Between, the one goes over
/// into the other evenly by the distance.
/// Of a ball its cone says how much leaves it, and how much of that goes towards their middle.
inline double lands(const FillSurfaces& on, const std::array<double, 3>& at, const std::array<double, 3>& way, bool two_sided, const ir::Cone* ball = nullptr) {
  if (!(on.area > 0)) return 0;
  const std::array<double, 3> to{on.middle[0] - at[0], on.middle[1] - at[1], on.middle[2] - at[2]};
  const double square = to[0] * to[0] + to[1] * to[1] + to[2] * to[2], away = std::sqrt(square), all = (ball ? ball->share() : 1) / on.area;
  if (!(away > on.reach)) return all;
  const double facing = (way[0] * to[0] + way[1] * to[1] + way[2] * to[2]) / away;
  const double far = std::min(1 / on.area, (ball ? ball->at(facing) / 4 : two_sided ? std::fabs(facing) / 2 : std::max(facing, 0.0)) / (4 * std::numbers::pi * square));
  return away >= 2 * on.reach ? far : all + (far - all) * (away / on.reach - 1);
}

/// Whether node `i` is `of` or below it.
template <class Nodes>
bool is_under(const Nodes& nodes, std::uint32_t i, std::int32_t of) {
  std::int32_t at = std::int32_t(i);
  while (at >= 0 && at != of) at = nodes[std::size_t(at)].parent;
  return at == of;
}
/// Whether a node is hidden, by itself or by what it lies in, at every moment.
inline bool never_shown(const SceneEvaluator::Impl& e, std::uint32_t i) {
  constexpr std::size_t kVisible = std::size_t(schema::PropertyId::Visible);
  for (std::int32_t at = std::int32_t(i); at >= 0; at = e.nodes[std::size_t(at)].parent)
    if (const NodePrep& p = e.nodes[std::size_t(at)]; p.track[kVisible] < 0 && !p.base[kVisible].program && p.base[kVisible].values[0] == 0) return true;
  return false;
}
/// A sky's picture in some 500 parts, for what is wanted of all of it together.
std::vector<NodePrep::SkyImage::Part> sky_parts(const schema::ImageData&, std::span<const std::array<double, 5>> caps);
/// The picture, turned, as the three radiances of a Sky (overhead, at the horizon, from the ground) whose upper half gives as
/// much light on the whole and as much to a floor, and whose lower half as much on the whole. It is what a picture lights
/// with until its own form of matte and of mirrored light is drawn, which has its differences round the horizon too.
std::array<std::array<double, 3>, 3> as_sky(std::span<const NodePrep::SkyImage::Part>, const std::array<double, 9>& turn);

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

/// Which of a frame's lamps have to do with each of its draws and cards, as the frame holds it (snapshot.fbs DrawLamps).
struct FrameReach {
  std::vector<ir::DrawLamps> rows;
  std::vector<std::uint16_t> of;  // one for each thing told of: 0, all the lamps, or 1 + its row; empty where all are 0

  /// `lamps`: the frame's, by their nodes. Then every draw and after them every card, in order: whose it is, whether lamps
  /// show on it, and whether it throws a shadow.
  FrameReach() = default;
  FrameReach(const SceneEvaluator::Impl& e, std::span<const FrameLight::Lamp> lamps) : reach_(e.lamp_reach), all_(ir::all_lamps(lamps.size())) {
    if (reach_.sort.empty()) return;
    for (std::size_t k = 0; k < lamps.size(); ++k)
      shadowless_ |= std::uint64_t(!e.nodes[lamps[k].node].casts_shadows) << k;
    sorts_.reserve(reach_.first.size());
    for (std::uint32_t s = 0; s < reach_.first.size(); ++s) {
      ir::DrawLamps r;
      for (std::size_t k = 0; k < lamps.size(); ++k)
        r.lights |= std::uint64_t(reach_.lights(lamps[k].node, s)) << k, r.casts |= std::uint64_t(reach_.casts(lamps[k].node, s)) << k;
      r.casts |= shadowless_;
      apart_ = apart_ || r != ir::DrawLamps{all_, all_};
      sorts_.push_back(r);
    }
  }
  /// Whether it has to be told anything.
  bool asks() const { return apart_; }
  void add(std::uint32_t node, bool lit, bool casts) {
    ir::DrawLamps r = sorts_[reach_.sort[node]];
    if (!lit) r.lights = all_;
    if (!casts) r.casts = all_;
    std::size_t row = 0;
    if (r != ir::DrawLamps{all_, all_}) {
      while (row < rows.size() && rows[row] != r) ++row;
      if (row == rows.size()) rows.push_back(r);
      ++row;
    }
    of.push_back(std::uint16_t(row));
  }
  void done() {
    if (rows.empty()) of.clear();
  }

 private:
  static const LampReach& none() {
    static const LampReach r;
    return r;
  }
  const LampReach& reach_ = none();
  std::uint64_t all_ = 0, shadowless_ = 0;
  std::vector<ir::DrawLamps> sorts_;
  bool apart_ = false;
};

class LightSteps {
 public:
  /// `lights`: the scene's Light nodes in node order.
  LightSteps(const SceneEvaluator::Impl& e, std::span<const std::uint32_t> lights) : e_(e) {
    for (const std::uint32_t i : lights)
      if (never_shown(e, i)) continue;  // a light that a view leaves out: it is there for whoever reads it, and lights nothing
      else if (const auto kind = e.nodes[i].light; ir::is_lamp(kind))
        lamps_.push_back({i, {}});
      else
        around_.push_back(i), darkened_ = darkened_ || kind == Kind::Fill || e.nodes[i].casts_shadows, parted_ = parted_ || e.nodes[i].parted || e.nodes[i].track[std::size_t(P::LightSpecular)] >= 0 || e.nodes[i].track[std::size_t(P::LightDiffuse)] >= 0;
  }

  /// The next step: `node(i)` is the EvaluatedNode of i at it, `world(i)` its world transform, `origin` the view's.
  template <class NodeOf, class WorldOf>
  void add(const std::array<double, 3>& origin, NodeOf&& node, WorldOf&& world) {
    struct Way {
      std::array<double, 3> to, at;  // unit, the way that a lamp's light goes, and where it stands
      std::array<double, 3> much;    // lux on what faces a sun; a panel's lumens; of what its matte part gets
      bool sun, two_sided;
      std::optional<ir::Cone> ball;
    };
    std::vector<Way> ways;
    for (auto& [i, steps] : lamps_) {
      const EvaluatedNode& n = node(i);
      const NodePrep& p = e_.nodes[i];
      const bool sun = p.light == Kind::Directional;
      const auto color = light_of(n, P::LightColor);
      const double strength = n[sun ? P::Illuminance : P::Power][0];
      ir::LampValue v;
      for (std::size_t k = 0; k < 3; ++k) v.color[k] = float(color[k]);
      const double diffuse = part(n, P::LightDiffuse);
      v.strength = float(strength), v.specular = float(part(n, P::LightSpecular)), v.diffuse = float(diffuse);
      if (!n.visible || (v.specular == 0 && v.diffuse == 0) || !(v.color[0] * v.strength != 0 || v.color[1] * v.strength != 0 || v.color[2] * v.strength != 0)) {
        steps.push_back({});
        continue;
      }
      const Mat4& m = world(i);
      if (sun) {  // it shines along its local -Z
        const double length = std::sqrt(m[8] * m[8] + m[9] * m[9] + m[10] * m[10]);
        for (std::size_t k = 0; k < 3; ++k) v.direction[k] = float(length > 0 ? m[8 + k] / length : m[8 + k]);
      } else if (p.light == Kind::Ball) {
        if (!ball(n, m, origin, v)) {
          steps.push_back({});
          continue;
        }
      } else {
        for (std::size_t k = 0; k < 16; ++k) v.place[k] = float(k >= 12 && k < 15 ? m[k] - origin[k - 12] : m[k]);
      }
      if (const double length = std::sqrt(m[8] * m[8] + m[9] * m[9] + m[10] * m[10]); length > 0) {  // both shine along their local -Z
        ways.push_back({{m[8] / -length, m[9] / -length, m[10] / -length}, {m[12], m[13], m[14]}, {color[0] * strength * diffuse, color[1] * strength * diffuse, color[2] * strength * diffuse}, sun, p.two_sided,
                        p.light == Kind::Ball ? std::optional(ir::Cone::of(v.angle, v.softness)) : std::nullopt});
      }
      steps.push_back(v);
    }
    ir::PictureValue seen;
    // What comes from all round: `even` all round, or overhead under a Sky. The matte part's and what is mirrored, which a light's
    // own factors tell apart.
    struct Round {
      std::array<double, 3> even{}, horizon{}, ground{}, fill{}, automatic{};
    };
    Round matte, glints;
    std::array<double, 3> lean{};
    for (const std::uint32_t i : around_) {
      const EvaluatedNode& n = node(i);
      if (!n.visible) continue;
      const NodePrep& p = e_.nodes[i];
      const double scale = n[P::Illuminance][0];
      const std::pair<Round*, double> parts[] = {{&matte, part(n, P::LightDiffuse)}, {&glints, part(n, P::LightSpecular)}};
      if (p.sky_image) {
        for (std::size_t k = 0; k < 3; ++k) seen.color[k] = float(n[P::LightColor][k] * scale);
        if (!p.sky_image->seen && seen.color == std::array<float, 3>{}) continue;  // one that is seen is black there, and no background
        const auto turn = turn_of(world(i));
        for (std::size_t k = 0; k < 9; ++k) seen.turn[k] = turn ? float((*turn)[k]) : std::numeric_limits<float>::quiet_NaN();  // refused with the frame
        const auto [overhead, level, below] = as_sky(p.sky_image->parts, turn.value_or(std::array<double, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1}));
        const auto add = [&](std::array<double, 3> Round::*to, std::array<double, 3> part) {  // the picture's by the colour, both as they are stated
          for (std::size_t k = 0; k < 3; ++k) part[k] *= n[P::LightColor][k] * scale;
          part = ir::to_light(part);
          for (const auto& [of, times] : parts)
            for (std::size_t k = 0; k < 3; ++k) (of->*to)[k] += part[k] * times;
        };
        add(&Round::even, overhead), add(&Round::horizon, level), add(&Round::ground, below);
        continue;
      }
      const auto add = [&](std::array<double, 3> Round::*to, P property) {
        const auto color = light_of(n, property);
        for (const auto& [of, times] : parts)
          for (std::size_t k = 0; k < 3; ++k) (of->*to)[k] += color[k] * scale * times;
      };
      if (p.light == Kind::Fill && p.surfaces.automatic) {
        // What the surfaces send on. A sun gives its lux to what faces it and a quarter of it to all sides evenly.
        std::array<double, 3> falls{}, way{};  // and the lamps' mean way, each by the light that it gives; shorter where they disagree
        double all = 0;
        for (const Way& w : ways) {
          const double part = w.sun ? .25 : lands(p.surfaces, w.at, w.to, w.two_sided, w.ball ? &*w.ball : nullptr), much = ir::light_luminance(w.much) * part;
          for (std::size_t k = 0; k < 3; ++k) falls[k] += w.much[k] * part, way[k] += w.two_sided || w.ball ? 0 : w.to[k] * much;
          all += much;
        }
        const auto sent = sent_on(p.surfaces.color, falls);
        for (const auto& [to, times] : parts)
          for (std::size_t k = 0; k < 3; ++k) to->automatic[k] = sent[k] * scale / std::numbers::pi * times, to->fill[k] += to->automatic[k];
        for (std::size_t k = 0; all > 0 && k < 3; ++k) lean[k] = kFillLean * way[k] / all;
      } else if (p.light == Kind::Fill) {
        add(&Round::fill, P::LightColor);
      } else {
        add(&Round::even, P::LightColor);
        if (p.light == Kind::Sky) add(&Round::horizon, P::HorizonColor), add(&Round::ground, P::GroundColor);
        else add(&Round::horizon, P::LightColor), add(&Round::ground, P::LightColor);
      }
    }
    // Its mean over all ways: the upper half's is halfway between the horizon and overhead. What the room sends on is what its
    // matte parts got, and what is then sent on is light as any, which both parts get.
    for (std::size_t k = 0; k < 3; ++k) {
      const double sent = !darkened_ ? 0 : kSkySentOn * ((matte.even[k] + matte.horizon[k]) / 2 + matte.ground[k]) / 2;
      for (Round* of : {&matte, &glints}) {
        for (auto* part : {&of->even, &of->horizon, &of->ground}) (*part)[k] = std::max((*part)[k] - sent, 0.0);
        of->fill[k] = of->fill[k] + sent;
      }
    }
    // Only an automatic fill leans: by the matte part's share of it, or where the matte part gets none by the mirrored one's.
    const Round& told = ir::light_luminance(matte.fill) > 0 ? matte : glints;
    if (told.automatic == std::array<double, 3>{}) lean = {};
    if (const double all = ir::light_luminance(told.fill), of = ir::light_luminance(told.automatic); of > 0 && of < all)
      for (double& v : lean) v *= of / all;
    const auto f32 = [](const std::array<double, 3>& v) { return std::array<float, 3>{float(v[0]), float(v[1]), float(v[2])}; };
    ir::SkyValue sky{f32(matte.even), f32(matte.horizon), f32(matte.ground), {f32(glints.even), f32(glints.horizon), f32(glints.ground)}, 1};
    ir::FillValue fill{f32(matte.fill), f32(lean), f32(glints.fill), 1};
    // Told apart at every step of a scene that states such a factor, and not only where it is no 1: a frame is drawn another way
    // for it, whose rounding would show where the factor starts to move.
    const auto none = [](const auto&... parts) { return ((parts == std::array<float, 3>{}) && ...); };
    if (!parted_) sky.mirrored = {}, sky.apart = 0, fill.mirrored = {}, fill.apart = 0;
    if (none(sky.overhead, sky.horizon, sky.ground, sky.mirrored[0], sky.mirrored[1], sky.mirrored[2])) sky = {};
    if (none(fill.color, fill.mirrored)) fill = {};
    sky_.push_back(sky), fill_.push_back(fill);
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
  /// LightDiffuse or LightSpecular as it counts: below 0 as 0.
  static double part(const EvaluatedNode& n, P id) { return std::max(n[id][0], 0.0); }
  /// What a light's colour is as light.
  static std::array<double, 3> light_of(const EvaluatedNode& n, P property) { return ir::to_light(std::array<double, 3>{n[property][0], n[property][1], n[property][2]}); }
  /// A Ball's place, size and cone; false where that lets no light out.
  static bool ball(const EvaluatedNode& n, const Mat4& m, const std::array<double, 3>& origin, ir::LampValue& v) {
    for (std::size_t k = 0; k < 3; ++k) v.at[k] = float(m[12 + k] - origin[k]);
    // As large as its transform makes a ball on average.
    const double volume = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
    v.radius = float(std::max(n[P::LampRadius][0], 0.0) * std::pow(std::fabs(volume), 1 / 3.0));
    const double angle = std::clamp(n[P::ConeAngle][0], 0.0, 2 * std::numbers::pi);
    v.softness = float(std::clamp(n[P::ConeSoftness][0], 0.0, 1.0));
    v.angle = float(angle);
    if (v.angle <= 0) return false;
    if (angle < 2 * std::numbers::pi || v.softness > 0) {
      const double length = std::sqrt(m[8] * m[8] + m[9] * m[9] + m[10] * m[10]);
      if (!(length > 0)) return false;  // a cone about no way
      for (std::size_t k = 0; k < 3; ++k) v.direction[k] = float(m[8 + k] / length);
    }
    return true;
  }
  const SceneEvaluator::Impl& e_;
  std::vector<std::pair<std::uint32_t, std::vector<ir::LampValue>>> lamps_;
  std::vector<std::uint32_t> around_;  // skies, environments and fills
  bool darkened_ = false;              // by what stands in its way
  bool parted_ = false;                // one has factors of its own for the matte and the mirrored part
  std::vector<ir::SkyValue> sky_;
  std::vector<ir::FillValue> fill_;
  std::vector<ir::PictureValue> picture_;
};

}  // namespace palladion::eval
