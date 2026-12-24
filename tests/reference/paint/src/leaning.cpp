#include "leaning.h"

#include <cmath>

namespace palladion::reference::standing {
namespace {

double dot3(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 turned(const Turn& q, V3 v) {  // v + 2 u x (u x v + w v), u the quaternion's first three
  const double n = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
  const auto cross3 = [&](const V3& b) { return V3{q[1] * b[2] - q[2] * b[1], q[2] * b[0] - q[0] * b[2], q[0] * b[1] - q[1] * b[0]}; };
  V3 t = cross3(v);
  for (std::size_t k = 0; k < 3; ++k) t[k] += q[3] * v[k];
  t = cross3(t);
  for (std::size_t k = 0; k < 3; ++k) v[k] += 2 * t[k] / n;
  return v;
}
// The frame's turn undone, of the first two rows.
Nine unturned(P2 r, const Nine& m) {
  Nine out = m;
  for (std::size_t k = 0; k < 3; ++k) out[k] = r.x * m[k] + r.y * m[3 + k], out[3 + k] = r.x * m[3 + k] - r.y * m[k];
  return out;
}

// The anchor's place in the axes of the layout's camera: right, up, back.
V3 anchored(const PlaneLayout& g, double distance) {
  const P2 c = g.eye.across(), a = on(unturned(g.eye.turn, g.seen), g.anchor);
  return {c.x + (a.x - g.eye.shift.x) * g.distance / g.eye.lens, c.y + (a.y - g.eye.shift.y) * g.distance / g.eye.lens, -(g.eye.forward() + distance)};
}

}  // namespace

std::optional<Nine> onto_plane(const PlaneLayout& l, Drawn drawn, const PlaneLayout& ground) {
  const Nine flat = unturned(l.eye.turn, l.seen);
  if (drawn == Drawn::InPlan) {
    const P2 o = on(unturned(ground.eye.turn, ground.seen), ground.anchor);
    const double k = ground.distance / ground.eye.lens;
    Nine out;
    for (std::size_t c = 0; c < 3; ++c) {
      out[c] = k * (flat[c] - o.x * flat[6 + c]);
      out[3 + c] = k * (flat[3 + c] - o.y * flat[6 + c]);
      out[6 + c] = flat[6 + c];
    }
    return out;
  }
  // The layout's eye, in the axes of the ground's own layout's camera, and the rays from it.
  const Eye &e = l.eye, &g = ground.eye;
  const auto in_ground = [&](const V3& v) { return V3{dot3(v, g.right), dot3(v, g.up), -dot3(v, g.ahead)}; };
  const P2 c = e.across();
  V3 from{};
  for (std::size_t k = 0; k < 3; ++k) from[k] = e.at[k] + c.x * e.right[k] + c.y * e.up[k] + e.forward() * e.ahead[k] - g.at[k];
  from = in_ground(from);
  const V3 right = in_ground(e.right), up = in_ground(e.up), ahead = in_ground(e.ahead);
  std::array<V3, 3> ray{};  // by the layout's x, y and 1
  for (std::size_t n = 0; n < 3; ++n)
    for (std::size_t k = 0; k < 3; ++k)
      ray[n][k] = (flat[n] - e.shift.x * flat[6 + n]) / e.lens * right[k] + (flat[3 + n] - e.shift.y * flat[6 + n]) / e.lens * up[k] + flat[6 + n] * ahead[k];
  const V3 u = turned(ground.turn, {1, 0, 0}), v = turned(ground.turn, {0, 1, 0}), normal = turned(ground.turn, {0, 0, 1}), a = anchored(ground, ground.distance);
  const V3 to{a[0] - from[0], a[1] - from[1], a[2] - from[2]};
  const double height = dot3(normal, to);
  if (!(std::fabs(height) > 1e-12 * std::sqrt(dot3(to, to)))) return std::nullopt;  // the eye lies in the plane
  Nine out;
  for (std::size_t n = 0; n < 3; ++n) {
    const double facing = dot3(normal, ray[n]) / height;  // one over how far along the ray, in its own length
    out[n] = dot3(u, ray[n]) - dot3(u, to) * facing;
    out[3 + n] = dot3(v, ray[n]) - dot3(v, to) * facing;
    out[6 + n] = facing;
  }
  return out;
}

Nine plane_seen(const PlaneLayout& ground, const Eye& now, double distance, const Turn& turn) {
  const Eye& g = ground.eye;
  const auto to_world = [&](const V3& v) {
    V3 out;
    for (std::size_t k = 0; k < 3; ++k) out[k] = v[0] * g.right[k] + v[1] * g.up[k] - v[2] * g.ahead[k];
    return out;
  };
  const V3 u = to_world(turned(turn, {1, 0, 0})), v = to_world(turned(turn, {0, 1, 0}));
  V3 o = to_world(anchored(ground, distance));
  for (std::size_t k = 0; k < 3; ++k) o[k] += g.at[k] - now.at[k];
  const P2 c = now.across();
  Nine out;
  const auto column = [&](std::size_t n, const V3& w, double point) {
    const double z = dot3(w, now.ahead) - point * now.forward();
    const double x = now.lens * (dot3(w, now.right) - point * c.x) + now.shift.x * z, y = now.lens * (dot3(w, now.up) - point * c.y) + now.shift.y * z;
    out[n] = now.turn.x * x - now.turn.y * y;
    out[3 + n] = now.turn.y * x + now.turn.x * y;
    out[6 + n] = z;
  };
  column(0, u, 0);
  column(1, v, 0);
  column(2, o, 1);
  return out;
}

}  // namespace palladion::reference::standing
