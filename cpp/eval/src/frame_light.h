// A frame's light, taken a shutter step at a time from the evaluated scene: the one place that both writers of a frame
// (frame_snapshot.cpp, cpp/scene's writer) make it. A scene states colours as linear sRGB; what is made here is light, by its
// own primaries (ir/light_colour.h).
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

#include "palladion/ir/light.h"
#include "palladion/eval/sent_light.h"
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

/// Where a scene states suns and nothing that comes from all round, not even a fill of its own, an automatic fill has a little
/// daylight from far off, all round alike, which things darken and send on as they do a sky's: this much of what its suns give what faces them. What
/// they alone light would be black in every shadow that nothing stands near.
inline constexpr double kDaylight = .125;
/// Its colour as a scene would state it, of a luminance of 1: a clear sky's.
inline constexpr std::array<double, 3> kDaylightColor{.70, 1.036, 1.53};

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
/// with: the one overhead can be below 0, and then no surface that faces up or aside in the open gets less than nothing.
std::array<std::array<double, 3>, 3> as_sky(std::span<const NodePrep::SkyImage::Part>, const std::array<double, 9>& turn);

struct FrameLight {
  struct Lamp {
    std::uint32_t node = 0;
    ir::Within<ir::LampValue> value;
  };
  std::vector<Lamp> lamps;  // in node order, those that give light at a step
  ir::Within<ir::SkyValue> sky;
  ir::Within<ir::FillValue> fill;
  ir::SentAround sent;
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
  /// The lamps that light a node which is neither draw nor card.
  std::uint64_t lights(std::uint32_t node) const { return sorts_[reach_.sort[node]].lights; }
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

/// Whether a light is there for what is polished to mirror, and nothing else: a picture that no camera sees and that lights
/// nothing matte at any time. It has no say in what surfaces send on.
inline bool mirrored_alone(const NodePrep& p) {
  constexpr std::size_t kDiffuse = std::size_t(schema::PropertyId::LightDiffuse);
  return p.sky_image && !p.sky_image->seen && p.track[kDiffuse] < 0 && !p.base[kDiffuse].program && p.base[kDiffuse].values[0] <= 0;
}

class LightSteps {
 public:
  /// `lights`: the scene's Light nodes in node order. `all`: for what follows all the light from thing to thing: a sky gives
  /// all of its own, and there is no fill. The daylight that an automatic one has beside suns alone is then a sky, even all round.
  LightSteps(const SceneEvaluator::Impl& e, std::span<const std::uint32_t> lights, bool all = false) : e_(e), sent_on_(e.sent && !all) {
    for (const std::uint32_t i : lights) {
      if (never_shown(e, i)) continue;  // a light that a view leaves out: it is there for whoever reads it, and lights nothing
      else if (const auto kind = e.nodes[i].light; all && kind == Kind::Fill) {
        if (e.nodes[i].automatic) day_ = i, automatic_ = true;
        else alone_ = false;
      }
      else if (ir::is_lamp(kind))
        lamps_.push_back({i, {}});
      else
        around_.push_back(i), alone_ = alone_ && (mirrored_alone(e.nodes[i]) || (kind == Kind::Fill && e.nodes[i].automatic)), automatic_ = automatic_ || (kind == Kind::Fill && e.nodes[i].automatic),
        sky_sends_ = sky_sends_ || (kind != Kind::Fill && e.nodes[i].casts_shadows && !mirrored_alone(e.nodes[i])),
        parted_ = parted_ || e.nodes[i].parted || e.nodes[i].track[std::size_t(P::LightSpecular)] >= 0 || e.nodes[i].track[std::size_t(P::LightDiffuse)] >= 0;
    }
    if (!e.sent || all) return;  // what surfaces send on is among all the light that is followed
    for (const SentLight::Light& l : e.sent->lights)
      if (l.of == SentLight::Of::Lamp) {
        const auto at = std::ranges::find(lamps_, l.node, &Lamp::node);
        from_.push_back(at == lamps_.end() ? kNoLight : std::size_t(at - lamps_.begin()));  // none: a view leaves it out
      }
      else if (l.of == SentLight::Of::Shine) from_.push_back(lamps_.size() + 6 + shines_.size()), shines_.push_back(l.node);
      else if (l.of == SentLight::Of::GlowOn || l.of == SentLight::Of::GlowStraight) from_.push_back(lamps_.size() + 3);
      else if (l.of == SentLight::Of::ShineOn || l.of == SentLight::Of::ShineStraight) from_.push_back(lamps_.size() + 6 + std::size_t(std::ranges::find(shines_, l.node) - shines_.begin()));  // after the Shines
      else if (l.of == SentLight::Of::Around) from_.push_back(lamps_.size() + 5), measured_ = true;
      else from_.push_back(lamps_.size() + std::size_t(l.of) - 1);
    shining_.resize(shines_.size());
  }

  /// How the things shine that change it, as the frame opens: `node(i)` is the EvaluatedNode of i then.
  template <class NodeOf>
  void open(NodeOf&& node) {
    for (std::size_t k = 0; k < shines_.size(); ++k) {
      const EvaluatedNode& n = node(shines_[k]);
      shining_[k] = {};
      if (n.visible) shining_[k] = light_of(n, P::Emission);
    }
  }

  /// Before the steps of a frame, whose instants lie from `from` to `to`: whether what surfaces send on is another at some of them than as
  /// the frame opens. Where nothing of the scene varies among them it is not: it goes on to what is there from the next frame on.
  bool within(std::int64_t from, std::int64_t to) {
    held_.reset();
    if (!sent_on_ || from == to) return false;
    const std::int64_t opens = e_.grid.frame_start(e_.grid.frame_at(from));  // the first step is later
    const auto a = e_.sent->between(e_.grid, opens), b = e_.sent->between(e_.grid, to);
    if (a.one == b.one && a.next == b.next && a.share == b.share) return false;
    if (!e_.varying_steps(from, to).empty()) return true;
    held_ = opens;
    return false;
  }

  /// The next step, at `time`: `node(i)` is the EvaluatedNode of i at it, `world(i)` its world transform, `origin` the view's.
  template <class NodeOf, class WorldOf>
  void add(std::int64_t time, const std::array<double, 3>& origin, NodeOf&& node, WorldOf&& world) {
    // What each light gives: a lamp's lux or lumens, then what is overhead, at the horizon and below, 1, what comes evenly from far off, and the fills.
    std::vector<std::array<double, 3>> given(lamps_.size() + 6);
    given.insert(given.end(), shining_.begin(), shining_.end());
    double suns = 0, scale = automatic_ || !sky_sends_ ? 0 : 1;
    std::size_t lamp = 0;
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
      auto& mine = given[lamp++];
      const bool none = e_.colourless && std::isnan(color[0] + color[1] + color[2]);  // where a scale has no colour, no light
      if (none || !n.visible || (v.specular == 0 && v.diffuse == 0) || !(v.color[0] * v.strength != 0 || v.color[1] * v.strength != 0 || v.color[2] * v.strength != 0)) {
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
      mine = {color[0] * strength * diffuse, color[1] * strength * diffuse, color[2] * strength * diffuse};  // what a surface sends on is what its matte part got
      if (sun) suns += ir::light_luminance(mine);
      steps.push_back(v);
    }
    ir::PictureValue seen;
    // What comes from all round: `even` all round, or overhead under a Sky. The matte part's and what is mirrored, which a light's
    // own factors tell apart.
    struct Round {
      std::array<double, 3> even{}, horizon{}, ground{}, fill{};
    };
    Round matte, glints;
    for (const std::uint32_t i : around_) {
      const EvaluatedNode& n = node(i);
      if (!n.visible) continue;
      const NodePrep& p = e_.nodes[i];
      const double strength = n[P::Illuminance][0];
      const std::pair<Round*, double> parts[] = {{&matte, part(n, P::LightDiffuse)}, {&glints, part(n, P::LightSpecular)}};
      if (p.sky_image) {
        for (std::size_t k = 0; k < 3; ++k)
          seen.color[k] = float(n[P::LightColor][k] * strength), seen.mirrored[k] = float(n[P::LightColor][k] * strength * part(n, P::LightSpecular)),
          seen.matte[k] = float(n[P::LightColor][k] * strength * part(n, P::LightDiffuse));
        if (!p.sky_image->seen && seen.color == std::array<float, 3>{}) continue;  // one that is seen is black there, and no background
        const auto turn = turn_of(world(i));
        for (std::size_t k = 0; k < 9; ++k) seen.turn[k] = turn ? float((*turn)[k]) : std::numeric_limits<float>::quiet_NaN();  // refused with the frame
        const auto [overhead, level, below] = as_sky(p.sky_image->parts, turn.value_or(std::array<double, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1}));
        const auto add = [&](std::array<double, 3> Round::*to, std::array<double, 3> part) {  // the picture's by the colour, both as they are stated
          for (std::size_t k = 0; k < 3; ++k) part[k] *= n[P::LightColor][k] * strength;
          part = ir::to_light(part);
          for (const auto& [of, times] : parts)
            for (std::size_t k = 0; k < 3; ++k) (of->*to)[k] += part[k] * times;
        };
        add(&Round::even, overhead), add(&Round::horizon, level), add(&Round::ground, below);
        continue;
      }
      const auto add = [&](std::array<double, 3> Round::*to, P property) {
        const auto color = light_of(n, property);
        if (e_.colourless && std::isnan(color[0] + color[1] + color[2])) return;
        for (const auto& [of, times] : parts)
          for (std::size_t k = 0; k < 3; ++k) (of->*to)[k] += color[k] * strength * times;
      };
      if (p.light == Kind::Fill && p.automatic) {
        scale = strength;
      } else if (p.light == Kind::Fill) {
        add(&Round::fill, P::LightColor);
      } else {
        add(&Round::even, P::LightColor);
        if (p.light == Kind::Sky) add(&Round::horizon, P::HorizonColor), add(&Round::ground, P::GroundColor);
        else add(&Round::horizon, P::LightColor), add(&Round::ground, P::LightColor);
      }
    }
    if (day_ && alone_ && node(*day_).visible)
      for (std::size_t k = 0; k < 3; ++k)
        matte.even[k] = kDaylight * suns / std::numbers::pi * ir::to_light(kDaylightColor)[k] * node(*day_)[P::Illuminance][0], matte.horizon[k] = matte.ground[k] = matte.even[k];
    if (day_ && alone_) glints = matte;
    given[lamp] = matte.even, given[lamp + 1] = matte.horizon, given[lamp + 2] = matte.ground, given[lamp + 3] = {1, 1, 1};
    if (automatic_ && alone_)
      for (std::size_t k = 0; k < 3; ++k) given[lamp + 4][k] = kDaylight * suns / std::numbers::pi * ir::to_light(kDaylightColor)[k];
    const bool around = sent_on_ && measured_;  // what a surface gets of the fills is among what was measured
    if (around) given[lamp + 5] = matte.fill, matte.fill = {};
    if (sent_on_) send(held_.value_or(time), given, scale);
    else  // nothing was seen that sends any on or darkens
      for (Round* of : {&matte, &glints})
        for (std::size_t k = 0; k < 3; ++k) of->fill[k] += scale * given[lamp + 4][k];
    origin_ = origin;  // the same at every step
    const auto f32 = [](const std::array<double, 3>& v) { return std::array<float, 3>{float(v[0]), float(v[1]), float(v[2])}; };
    ir::SkyValue sky{f32(matte.even), f32(matte.horizon), f32(matte.ground), {f32(glints.even), f32(glints.horizon), f32(glints.ground)}, 1};
    ir::FillValue fill{f32(matte.fill), f32(glints.fill), 1};
    // Told apart at every step of a scene that states such a factor, and not only where it is no 1: a frame is drawn another way
    // for it, whose rounding would show where the factor starts to move.
    const auto none = [](const auto&... parts) { return ((parts == std::array<float, 3>{}) && ...); };
    if (!parted_) sky.mirrored = {}, sky.apart = 0, fill.mirrored = {}, fill.apart = 0;
    if (around) fill.mirrored = f32(glints.fill), fill.apart = 2;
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
    if (!e_.sent || sent_.empty()) return out;
    out.sent.light = ir::Within<ir::SentValue>::of(sent_);
    if (out.sent.light.dark()) return out;
    out.sent.straight = ir::Within<ir::SentValue>::of(straight_);
    out.sent.reaches = e_.sent->reaches, out.sent.near = float(e_.sent->near);
    const double step = ir::sent_step(out.sent.reaches);
    for (const auto& p : e_.sent->places) {
      auto& at = out.sent.places.emplace_back();
      for (std::size_t k = 0; k < 3; ++k) at[k] = float(std::nearbyint(p[k] / step) * step - origin_[k]);
    }
    return out;
  }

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

  void clear() {
    for (auto& [i, steps] : lamps_) steps.clear();
    sky_.clear(), fill_.clear(), sent_.clear(), straight_.clear(), picture_.clear();
  }

 private:
  using Kind = schema::LightKind;
  using P = schema::PropertyId;
  /// LightDiffuse or LightSpecular as it counts: below 0 as 0.
  static double part(const EvaluatedNode& n, P id) { return std::max(n[id][0], 0.0); }
  /// What a light's colour is as light.
  static std::array<double, 3> light_of(const EvaluatedNode& n, P property) { return ir::to_light(std::array<double, 3>{n[property][0], n[property][1], n[property][2]}); }
  /// The measured numbers (package.fbs SentLight) at `time`, of all lights together.
  void send(std::int64_t time, const std::vector<std::array<double, 3>>& given, double scale) {
    const SentLight& s = *e_.sent;
    const std::size_t places = s.places.size(), lights = s.lights.size();
    const auto [one, next, share] = s.between(e_.grid, time);
    std::array<std::array<std::array<double, SentLight::kNumbers>, 3>, ir::kMostSentPlaces> sum{}, direct{};
    bool any = false;
    for (std::size_t l = 0; l < lights; ++l)
      for (std::size_t c = 0; from_[l] != kNoLight && c < 3; ++c) {
        const bool straight = s.lights[l].of == SentLight::Of::GlowStraight || s.lights[l].of == SentLight::Of::ShineStraight;
        const bool shines = straight || s.lights[l].of == SentLight::Of::Glow || s.lights[l].of == SentLight::Of::Shine || s.lights[l].of == SentLight::Of::Around;  // whatever automatic fill there is
        const double much = given[from_[l]][c] * (shines ? 1 : scale);
        if (much == 0) continue;
        for (std::size_t k = 0; k < places; ++k) {
          const auto &a = s.at(one, l, k)[c], &b = s.at(next, l, k)[c];
          for (std::size_t x = 0; x < SentLight::kNumbers; ++x) {
            const double here = much * (double(a[x]) + (double(b[x]) - double(a[x])) * share);
            sum[k][c][x] += here;
            if (straight) direct[k][c][x] += here, any = any || here != 0;
          }
        }
      }
    const auto narrow = [&](const auto& of) {
      ir::SentValue v;
      for (std::size_t k = 0; k < places; ++k)
        for (std::size_t c = 0; c < 3; ++c)
          for (std::size_t x = 0; x < SentLight::kNumbers; ++x) v.at[k][c][x] = float(of[k][c][x]);
      return v;
    };
    sent_.push_back(narrow(sum)), straight_.push_back(any ? narrow(direct) : ir::SentValue{});
  }

  struct Lamp {
    std::uint32_t node;
    std::vector<ir::LampValue> steps;
  };
  const SceneEvaluator::Impl& e_;
  const bool sent_on_;      // what surfaces send on is asked of what was measured
  std::optional<std::int64_t> held_;  // and when, for all of the frame's steps
  std::vector<Lamp> lamps_;
  std::vector<std::uint32_t> around_;  // skies, environments and fills
  bool alone_ = true;       // they are all automatic fills
  bool automatic_ = false;  // one of them is
  std::optional<std::uint32_t> day_;  // of all the light: the automatic fill, of which nothing counts but its daylight
  bool sky_sends_ = false;  // a sky or an environment, whose light things keep off and send on
  std::vector<std::uint32_t> shines_;             // the surfaces that change how they shine
  std::vector<std::array<double, 3>> shining_;    // and how each does in the frame
  static constexpr std::size_t kNoLight = ~std::size_t(0);
  std::vector<std::size_t> from_;  // of each measured light, which of a step's lights it is of
  std::array<double, 3> origin_{};
  bool measured_ = false;   // the numbers have what a surface gets of the fills
  bool parted_ = false;     // one has factors of its own for the matte and the mirrored part
  std::vector<ir::SkyValue> sky_;
  std::vector<ir::FillValue> fill_;
  std::vector<ir::SentValue> sent_, straight_;  // the latter: what of it comes straight of glows (GlowStraight)
  std::vector<ir::PictureValue> picture_;
};

}  // namespace palladion::eval
