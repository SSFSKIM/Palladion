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
         std::ranges::any_of(d.scene3->runs, [](const scene::Scene3::Placed& p) { return p.run->lit; });
}

bool casts(const scene::FrameDescription& d) {
  return d.scene3 && !casting_lamps(*d.scene3).empty() && std::ranges::any_of(d.scene3->runs, [](const scene::Scene3::Placed& p) {
    return p.run->casts && std::ranges::any_of(p.run->draws, [](const scene::Draw3& w) { return w.casts_shadows && w.domain == schema::RadiometricDomain::SceneReferred; });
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
  const regions::Box& box = data->translucent_box();
  std::ranges::copy(box.lo, f.glass_lo), std::ranges::copy(box.hi, f.glass_hi);
}

std::vector<float> lets_through(const scene::Scene3& s) {
  bool some = false;
  std::vector<float> out;
  out.reserve(s.draw_count);
  s.each_draw([&](std::uint32_t, const scene::Draw3& d) {
    some |= translucent_caster(d);
    out.push_back(translucent_caster(d) ? 1 - std::clamp(d.material.base_color[3], 0.f, 1.f) : 1);
  });
  if (!some) out.clear();
  return out;
}

namespace {

// The inverse of the matrix whose columns these are, by rows; false where it has none.
bool inverted(const D3 (&c)[3], D3 (&rows)[3]) {
  const D3 n = cross(c[1], c[2]);
  const double volume = c[0][0] * n[0] + c[0][1] * n[1] + c[0][2] * n[2];
  if (!(std::abs(volume) > 0) || !std::isfinite(1 / volume)) return false;
  for (int k = 0; k < 3; ++k) {
    rows[k] = cross(c[(k + 1) % 3], c[(k + 2) % 3]);
    for (double& x : rows[k]) x /= volume;
  }
  return true;
}
const scene::Pose& at_step(const scene::Draw3& d, std::uint32_t step) { return d.model[std::min<std::size_t>(step, d.model.size() - 1)]; }
bool moves(const scene::Draw3& d, std::uint32_t step, std::uint32_t from) {
  return d.model.size() > 1 && !(at_step(d, step) == at_step(d, from));
}

}  // namespace

bool moved(const scene::Scene3& s, std::uint32_t step, std::uint32_t from) {
  return std::ranges::any_of(s.runs, [&](const scene::Scene3::Placed& p) {
    return p.run->steps > 1 && std::ranges::any_of(p.run->draws, [&](const scene::Draw3& d) { return moves(d, step, from); });
  });
}

void put_was(const view3d::SurfaceCamera& first, const scene::Scene3& s, std::uint32_t step, std::uint32_t from,
             std::span<const std::uint32_t> chunks, std::byte* to) {
  Was w{};
  w.camera = first;
  const auto three = [](const float (&v)[3]) { return D3{v[0], v[1], v[2]}; };
  const D3 columns[3]{three(first.across), three(first.down), three(first.ahead)};
  D3 rows[3];
  if (!inverted(columns, rows)) throw std::invalid_argument("shadows: a view without a volume");
  for (int r = 0; r < 3; ++r) {
    double less = 0;
    for (int k = 0; k < 3; ++k) w.place[r][k] = float(rows[r][k]), less += rows[r][k] * first.origin[k];
    w.place[r][3] = float(-less);
  }
  w.moves = moved(s, step, from), w.draws = w.moves ? s.draw_count : 0;
  std::memcpy(to, &w, sizeof w), to += sizeof w;
  if (!w.moves) return;
  s.each_draw([&](std::uint32_t, const scene::Draw3& d) {
    float carry[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};  // one that has no way back asks for itself
    if (moves(d, step, from)) {
      const scene::Mat4 now = seen_from(at_step(d, step), s.origin), was = seen_from(at_step(d, from), s.origin);
      const D3 of[3]{{now[0], now[1], now[2]}, {now[4], now[5], now[6]}, {now[8], now[9], now[10]}};
      if (D3 back[3]; inverted(of, back))
        for (int r = 0; r < 3; ++r) {
          double less = was[12 + r];
          for (int k = 0; k < 3; ++k) {
            const double x = double(was[r]) * back[0][k] + double(was[4 + r]) * back[1][k] + double(was[8 + r]) * back[2][k];
            carry[r][k] = float(x), less -= x * now[12 + k];
          }
          carry[r][3] = float(less);
        }
    }
    std::memcpy(to, carry, sizeof carry), to += sizeof carry;
  });
  std::memcpy(to, chunks.data(), chunks.size_bytes());
}

}  // namespace palladion::render::shadows
