#include "frame.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <stdexcept>
#include <string>

#include "palladion/render/rays/rays.h"

namespace palladion::render::shadows {
namespace {

#include "points.inc"

using D3 = std::array<double, 3>;
D3 cross(const D3& a, const D3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double length(const D3& a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }
D3 unit(const D3& a) {
  const double n = length(a);
  return n > 0 ? D3{a[0] / n, a[1] / n, a[2] / n} : D3{0, 0, 1};
}
void put(float (&to)[3], const D3& v) {
  for (int k = 0; k < 3; ++k) to[k] = float(v[k]);
}

// The unit square onto the disc of radius 1, area for area, neighbours staying so (Shirley and Chiu).
void onto_disc(float (&p)[2]) {
  const double x = p[0], y = p[1];
  if (x == 0 && y == 0) return;
  constexpr double kQuarter = std::numbers::pi / 4;
  const bool wide = std::abs(x) > std::abs(y);
  const double r = wide ? x : y, turn = wide ? kQuarter * (y / x) : 2 * kQuarter - kQuarter * (x / y);
  p[0] = float(r * std::cos(turn)), p[1] = float(r * std::sin(turn));
}

bool translucent_caster(const scene::Draw3& d) {
  return d.casts_shadows && d.translucent && d.domain == schema::RadiometricDomain::SceneReferred;
}

}  // namespace

bool shadowed(const scene::FrameDescription& d) {
  return d.scene3 && std::ranges::any_of(d.scene3->lamps, [](const scene::Lamp& l) { return l.casts_shadows; }) &&
         std::ranges::any_of(d.scene3->draws, [](const scene::Draw3& w) { return w.domain == schema::RadiometricDomain::SceneReferred; });
}

bool casts(const scene::FrameDescription& d) {
  return d.scene3 && !casting_lamps(*d.scene3).empty() && std::ranges::any_of(d.scene3->draws, [](const scene::Draw3& w) {
    return w.casts_shadows && w.domain == schema::RadiometricDomain::SceneReferred;
  });
}

std::string group_of(const Rays& r) { return "shared_rays." + std::to_string(r.shared) + "." + std::to_string(r.own); }

CastLamp cast_lamp(const scene::Lamp& l, std::size_t step) {
  // One that is out at a step is nowhere then: where it is at the first that it shines at.
  const auto dark = [](const scene::LampValue& v) { return ir::same_light(v, scene::LampValue{}); };
  const auto lit = std::ranges::find_if_not(l.value.values, dark);
  const scene::LampValue& v = dark(l.value.at(step)) && lit != l.value.values.end() ? *lit : l.value.at(step);
  CastLamp out{};
  D3 x, y, away;
  if (l.kind == schema::LightKind::Directional) {
    const D3 to = unit({v.direction[0], v.direction[1], v.direction[2]});
    away = {-to[0], -to[1], -to[2]};
    x = unit(cross(away, std::abs(to[2]) < .999 ? D3{0, 0, 1} : D3{1, 0, 0}));
    y = cross(x, away);
    // Not nothing: an edge without a width is one that nobody looks for.
    out.half_u = out.half_v = float(std::max(std::tan(double(l.angular_size) / 2), 1e-5));
  } else {
    const auto column = [&](int k) { return D3{v.place[4 * k], v.place[4 * k + 1], v.place[4 * k + 2]}; };
    out.kind = l.two_sided ? 2 : 1;
    x = column(0), y = column(1), away = column(2);
    out.half_u = float(l.width / 2 * length(x)), out.half_v = float(l.height / 2 * length(y));
    x = unit(x), y = unit(y);
    D3 normal = unit(cross(x, y));  // the side of its local -Z, whatever its scale
    const double side = normal[0] * away[0] + normal[1] * away[1] + normal[2] * away[2];
    for (int k = 0; k < 3; ++k) away[k] = side < 0 ? normal[k] : -normal[k];
    for (int k = 0; k < 3; ++k) out.at[k] = v.place[12 + k];
  }
  put(out.u, x), put(out.v, y), put(out.away, away);
  return out;
}

void put_lamps(const scene::FrameDescription& d, const Asked& a, Frame& f) {
  const std::uint32_t steps = std::uint32_t(scene::scene3_steps(d));
  f.lamps = std::uint32_t(a.lamps.size());
  f.mask = 0;
  for (std::uint32_t m = 0; m < kMoments; ++m) {
    const std::uint32_t shown = rays::moment_step(m, steps);
    if (a.whole || shown == a.step) f.mask |= 1u << m;
    for (std::size_t j = 0; j < a.lamps.size(); ++j) f.lamp[m][j] = cast_lamp(d.scene3->lamps[a.lamps[j]], a.whole ? shown : a.step);
  }
  // Those of the view's own middle first: what a surface faces is asked of them.
  f.turning = 0;
  for (std::uint32_t m = 1; m < kMoments; ++m) f.turning |= std::memcmp(f.lamp[m], f.lamp[0], sizeof(CastLamp) * a.lamps.size()) != 0;
}

void put_points(std::uint32_t shared, Frame& f) {
  const std::uint32_t(*from)[5] = shared == 2 ? kPoints2 : kPoints4;
  for (std::uint32_t k = 0; k < kPoints; ++k) {
    const std::uint32_t(&p)[5] = from[k % (64 * shared)];
    const auto part = [&](int i) { return float(double(p[i]) / (1 << 24)); };
    CastPoint c{};
    c.lamp[0] = 2 * part(0) - 1, c.lamp[1] = 2 * part(1) - 1;
    c.pixel[0] = part(2) - .5f, c.pixel[1] = part(3) - .5f;
    c.moment = part(4);
    f.point[1][k] = c;
    onto_disc(c.lamp);
    f.point[0][k] = c;
  }
}

void put_glass(const rays::FrameData* data, Frame& f) {
  if (!data) throw std::invalid_argument("shadows: the frame context holds no casters");
  regions::Box box = data->translucent_box();
  if (getenv("PBOX")) box.lo.fill(1e30f), box.hi.fill(-1e30f);
  std::ranges::copy(box.lo, f.glass_lo), std::ranges::copy(box.hi, f.glass_hi);
}

std::vector<float> lets_through(const scene::Scene3& s) {
  if (std::ranges::none_of(s.draws, translucent_caster)) return {};
  std::vector<float> out;
  out.reserve(s.draws.size());
  for (const scene::Draw3& d : s.draws) out.push_back(translucent_caster(d) ? 1 - std::clamp(d.material.base_color[3], 0.f, 1.f) : 1);
  return out;
}

}  // namespace palladion::render::shadows
