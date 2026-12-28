#include "palladion/eval/world_layers.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace palladion::eval {

namespace {

double dot(const Vec3d& a, const Vec3d& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
/// `v` turned by the angle whose cosine and sine `r` holds; and back.
Vec2d turned(const Vec2d& r, const Vec2d& v) { return {r[0] * v[0] - r[1] * v[1], r[1] * v[0] + r[0] * v[1]}; }
Vec2d unturned(const Vec2d& r, const Vec2d& v) { return {r[0] * v[0] + r[1] * v[1], r[0] * v[1] - r[1] * v[0]}; }
Vec2d unit(const Vec2d& v) {
  const double n = std::hypot(v[0], v[1]);
  return n > 1e-12 ? Vec2d{v[0] / n, v[1] / n} : Vec2d{1, 0};
}
bool finite(std::span<const double> v) {
  return std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); });
}

/// `l`'s turn in the picture since its layout: that of the world's vertical, in the picture's own axes.
Vec2d upright(const LaidOut& l, const SeeingCamera& now) {
  const SeeingCamera& then = l.camera;
  if (now.right == then.right && now.up == then.up) return {1, 0};
  constexpr double kSteep = 0.99619469809174553;  // cos 5 degrees: the layout looked straight up or down
  const Vec3d vertical = std::fabs(then.ahead[2]) > kSteep ? then.up : Vec3d{0, 0, 1};
  // Seen exactly along itself it points nowhere; the picture's own up then, as atan2(0, 0) is no turn.
  const auto seen = [&](const SeeingCamera& c) {
    const Vec2d v{dot(vertical, c.right), dot(vertical, c.up)};
    return std::hypot(v[0], v[1]) > 1e-12 ? v : Vec2d{0, 1};
  };
  return unturned(unit(seen(then)), unit(seen(now)));
}

/// Where its layout's camera has the anchor: across and ahead of the pose, at the distance it stands now.
struct Place {
  Vec2d across{};
  double ahead = 0;
};
Place place_of(const LaidOut& l, double distance) {
  const SeeingCamera& c = l.camera;
  const Vec2d eye = c.across(), at = unturned(c.turn, l.seen(l.anchor));
  const double unit = l.distance / c.lens;  // of the frame, on the layer's plane
  return {{eye[0] + (at[0] - c.shift[0]) * unit, eye[1] + (at[1] - c.shift[1]) * unit}, c.ahead_by() + distance};
}

/// The world's vector `v` of a camera's axes: right, up and back.
Vec3d of_axes(const SeeingCamera& c, const Vec3d& v) {
  Vec3d out;
  for (std::size_t k = 0; k < 3; ++k) out[k] = c.right[k] * v[0] + c.up[k] * v[1] - c.ahead[k] * v[2];
  return out;
}
Vec3d turned(const std::array<double, 4>& q, const Vec3d& v) {
  const double x = q[0], y = q[1], z = q[2], w = q[3];
  return {(1 - 2 * (y * y + z * z)) * v[0] + 2 * (x * y - z * w) * v[1] + 2 * (x * z + y * w) * v[2],
          2 * (x * y + z * w) * v[0] + (1 - 2 * (x * x + z * z)) * v[1] + 2 * (y * z - x * w) * v[2],
          2 * (x * z - y * w) * v[0] + 2 * (y * z + x * w) * v[1] + (1 - 2 * (x * x + y * y)) * v[2]};
}
/// The place of an anchor that is seen at `at`, across in the axes of its layout's camera.
Vec2d across_of(const SeeingCamera& c, const Vec2d& at, double distance) {
  const Vec2d eye = c.across(), s = unturned(c.turn, at);
  const double unit = distance / c.lens;
  return {eye[0] + (s[0] - c.shift[0]) * unit, eye[1] + (s[1] - c.shift[1]) * unit};
}
Drawn drawn_by(const std::optional<Drawn>& before, const SeeingCamera& camera) { return before ? *before : drawn_flat(camera.frame); }

}  // namespace

Eyepoint eye_of(const SeeingCamera& c) {
  const Vec2d across = c.across();
  const Vec3d by = of_axes(c, {across[0], across[1], -c.ahead_by()});
  const auto axis = [&](const Vec2d& of) { return of_axes(c, {of[0], of[1], 0}); };
  return {{c.at[0] + by[0], c.at[1] + by[1], c.at[2] + by[2]}, axis(unturned(c.turn, {1, 0})), axis(unturned(c.turn, {0, 1})), c.ahead,
          c.lens, turned(c.turn, c.shift)};
}

Homography after(const Homography& a, const Homography& b) {
  Homography out;
  for (std::size_t c = 0; c < 3; ++c)
    for (std::size_t r = 0; r < 3; ++r) out.m[3 * c + r] = a.m[r] * b.m[3 * c] + a.m[3 + r] * b.m[3 * c + 1] + a.m[6 + r] * b.m[3 * c + 2];
  return out;
}

bool flattens(const Homography& h) {
  const Vec3d a{h.m[0], h.m[1], h.m[2]}, b{h.m[3], h.m[4], h.m[5]}, c{h.m[6], h.m[7], h.m[8]};
  const Vec3d n{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
  // What of a unit of each coordinate is left at right angles to the other, and to the origin's place.
  const double size = std::sqrt(dot(a, a) * dot(b, b) * dot(c, c));
  return !(size > 0) || !std::isfinite(size) || !(std::fabs(dot(n, c)) > 1e-12 * size);
}

Homography see(const WorldPlane& p, const SeeingCamera& c) {
  const Eyepoint eye = eye_of(c);
  Homography out;
  const auto column = [&](std::size_t k, const Vec3d& v) {
    const double z = dot(v, eye.ahead);
    out.m[k] = dot(v, eye.right) * eye.lens + eye.shift[0] * z, out.m[k + 1] = dot(v, eye.up) * eye.lens + eye.shift[1] * z, out.m[k + 2] = z;
  };
  column(0, p.u), column(3, p.v), column(6, {p.origin[0] - eye.at[0], p.origin[1] - eye.at[1], p.origin[2] - eye.at[2]});
  return out;
}

std::optional<Homography> meet(const WorldPlane& p, const SeeingCamera& c, const Homography& frame, double unit) {
  const Eyepoint eye = eye_of(c);
  const Vec3d back{eye.at[0] - p.origin[0], eye.at[1] - p.origin[1], eye.at[2] - p.origin[2]};
  const Vec3d n{p.u[1] * p.v[2] - p.u[2] * p.v[1], p.u[2] * p.v[0] - p.u[0] * p.v[2], p.u[0] * p.v[1] - p.u[1] * p.v[0]};
  const double off = -dot(n, back);  // the plane's distance from the eye, along its normal
  if (!(std::fabs(off) > 1e-9 * std::sqrt(dot(back, back)))) return std::nullopt;
  Homography out;
  for (std::size_t k = 0; k < 9; k += 3) {
    // The ray times the frame's third number, a unit ahead for each of it.
    const double w = frame.m[k + 2], x = (frame.m[k] - eye.shift[0] * w) / eye.lens, y = (frame.m[k + 1] - eye.shift[1] * w) / eye.lens;
    Vec3d ray;
    for (std::size_t j = 0; j < 3; ++j) ray[j] = eye.right[j] * x + eye.up[j] * y + eye.ahead[j] * w;
    const double third = unit * dot(n, ray) / off;
    out.m[k] = dot(p.u, back) * third + unit * dot(p.u, ray);
    out.m[k + 1] = dot(p.v, back) * third + unit * dot(p.v, ray);
    out.m[k + 2] = third;
  }
  return out;
}

WorldPlane LaidOut::stands_on(double at, const std::array<double, 4>& turn) const {
  const Vec3d by = of_axes(camera, {plane->across[0], plane->across[1], -(camera.ahead_by() + at)});
  return {{camera.at[0] + by[0], camera.at[1] + by[1], camera.at[2] + by[2]}, of_axes(camera, turned(turn, {1, 0, 0})),
          of_axes(camera, turned(turn, {0, 1, 0}))};
}

Drawn drawn_flat(const LayerMap& seen) {
  const double scale = std::hypot(seen.affine[0], seen.affine[1]);
  return {Homography::of(seen.affine), scale > 0 ? seen.stroke / scale : 1};
}

LaidOut lay_on_plane(schema::LayerPlane plane, const std::optional<Drawn>& before, const Vec2d& anchor, const SeeingCamera& camera,
                     double distance, const std::array<double, 4>& turn) {
  LaidOut l{schema::Stands::World, before.has_value(), anchor, camera, distance, {}, {}, {}};
  const Drawn d = drawn_by(before, camera);
  const Vec2d a = d.seen.at(anchor);
  l.plane = {d.seen, {}, d.width, across_of(camera, a, distance)};
  if (plane == schema::LayerPlane::InPlan) {
    const double unit = distance / camera.lens;
    const Vec2d x = unturned(camera.turn, {unit, 0}), y = unturned(camera.turn, {0, unit}), o = unturned(camera.turn, {-a[0] * unit, -a[1] * unit});
    l.plane->place = after(Homography::of({x[0], x[1], y[0], y[1], o[0], o[1]}), d.seen);
  } else {
    l.plane->place = meet(l.stands_on(distance, turn), camera, d.seen, distance);
  }
  return l;
}

LaidOut lie_on_plane(schema::LayerPlane plane, const std::optional<Homography>& plan, const std::optional<Drawn>& before, const Vec2d& anchor,
                     const SeeingCamera& camera, const WorldPlane& ground) {
  LaidOut l{schema::Stands::World, before.has_value(), anchor, camera, 0, {}, {}, {}};
  const Drawn d = drawn_by(before, camera);
  l.plane = {d.seen, {}, d.width, {}};
  if (plane == schema::LayerPlane::AsSeen) {
    l.plane->place = meet(ground, camera, d.seen, 1);
  } else if (before && plan) {  // where it is seen in the frame, as the layout has it
    const auto& f = camera.frame.affine;
    const Vec2d x = unturned(camera.turn, {1 / camera.zoom, 0}), y = unturned(camera.turn, {0, 1 / camera.zoom});
    const Vec2d o = unturned(camera.turn, {-f[4] / camera.zoom, -f[5] / camera.zoom});
    l.plane->place = after(*plan, after(Homography::of({x[0], x[1], y[0], y[1], o[0], o[1]}), d.seen));
  } else {
    l.plane->place = plan;
  }
  if (l.plane->place) l.distance = after(see(ground, camera), *l.plane->place)(anchor)[2] / (*l.plane->place)(anchor)[2];
  return l;
}

std::array<double, 6> after(const std::array<double, 6>& a, const std::array<double, 6>& b) {
  return {a[0] * b[0] + a[2] * b[1],        a[1] * b[0] + a[3] * b[1],
          a[0] * b[2] + a[2] * b[3],        a[1] * b[2] + a[3] * b[3],
          a[0] * b[4] + a[2] * b[5] + a[4], a[1] * b[4] + a[3] * b[5] + a[5]};
}

std::optional<SeeingCamera> SeeingCamera::flat(const LayerMap& frame, double frame_distance, std::string& why) {
  SeeingCamera c;
  c.frame = frame;
  c.frame_distance = frame_distance;
  const auto& m = frame.affine;
  c.zoom = std::hypot(m[0], m[1]);
  if (!finite(m) || !std::isfinite(frame.stroke) || !(c.zoom > 0) || std::hypot(m[0] - m[3], m[1] + m[2]) > 1e-9 * c.zoom) {
    why = "the view group's scale is uneven or not above 0";
    return std::nullopt;
  }
  c.turn = {m[0] / c.zoom, m[1] / c.zoom};
  return c;
}

std::optional<SeeingCamera> SeeingCamera::of(const std::array<double, 16>& pose, double fov, const Vec2d& shift,
                                             double frame_distance, double height, const LayerMap& frame, std::string& why) {
  std::optional<SeeingCamera> c = flat(frame, frame_distance, why);
  if (!c) return c;
  const auto axis = [&](std::size_t column, double sign) {
    const double* m = &pose[column * 4];
    const double n = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]) * sign;
    return Vec3d{m[0] / n, m[1] / n, m[2] / n};
  };
  c->at = {pose[12], pose[13], pose[14]};
  c->right = axis(0, 1), c->up = axis(1, 1), c->ahead = axis(2, -1);
  c->lens = height / 2 / std::tan(fov / 2);
  c->shift = shift;
  if (!finite(c->at) || !finite(c->right) || !finite(c->up) || !finite(c->ahead) || !finite(shift)) {
    why = "the camera's pose or the shift of its lens is not finite";
    return std::nullopt;
  }
  if (!(c->lens > 0) || !std::isfinite(c->lens) || !(fov > 0)) {
    why = "the camera's vertical_fov is not between 0 and a half turn";
    return std::nullopt;
  }
  return c;
}

Vec2d SeeingCamera::across() const {
  const Vec2d e = unturned(turn, {frame.affine[4], frame.affine[5]});
  return {-e[0] / zoom, -e[1] / zoom};
}

LaidOut lay_out(schema::Stands stands, const std::optional<LayerMap>& before, const Vec2d& anchor, const SeeingCamera& camera,
                double distance) {
  LaidOut l{stands, before.has_value(), anchor, camera, distance, {}, {}, {}};
  if (before)
    l.seen = *before;
  else if (stands != schema::Stands::Fixed)
    l.seen = camera.frame;
  return l;
}

std::optional<LaidOut> lay_out(const Drawn& before, const Vec2d& anchor, const SeeingCamera& camera, double distance) {
  const Vec3d a = before.seen(anchor);
  if (!(a[2] > 0) || flattens(before.seen)) return std::nullopt;
  const auto& h = before.seen.m;
  std::array<double, 6> near{};  // by its slope there
  for (std::size_t c = 0; c < 2; ++c)
    for (std::size_t k = 0; k < 2; ++k) near[2 * c + k] = (h[3 * c + k] - a[k] / a[2] * h[3 * c + 2]) / a[2];
  for (std::size_t k = 0; k < 2; ++k) near[4 + k] = a[k] / a[2] - near[k] * anchor[0] - near[2 + k] * anchor[1];
  const double area = near[0] * near[3] - near[1] * near[2];
  if (!(std::fabs(area) > 1e-12 * std::hypot(near[0], near[1]) * std::hypot(near[2], near[3]))) return std::nullopt;
  const std::array<double, 6> back{near[3] / area, -near[1] / area, -near[2] / area, near[0] / area,
                                   (near[2] * near[5] - near[3] * near[4]) / area, (near[1] * near[4] - near[0] * near[5]) / area};
  LaidOut l{schema::Stands::World, true, anchor, camera, distance, {near, before.width}, {}, {}};
  l.leans = {after(Homography::of(back), before.seen), before.width};
  return l;
}

std::array<std::array<double, 4>, 3> facing(const Homography& seen, const SeeingCamera& camera, double z) {
  const Eyepoint eye = eye_of(camera);
  std::array<std::array<double, 4>, 3> out;
  for (std::size_t c = 0; c < 3; ++c) {
    const double w = seen.m[3 * c + 2], x = (seen.m[3 * c] - eye.shift[0] * w) / eye.lens, y = (seen.m[3 * c + 1] - eye.shift[1] * w) / eye.lens;
    for (std::size_t k = 0; k < 3; ++k) out[c][k] = eye.at[k] * w + z * (eye.right[k] * x + eye.up[k] * y + eye.ahead[k] * w);
    out[c][3] = w;
  }
  return out;
}

SeenAt seen_by(const LaidOut& l, const SeeingCamera& now, double distance) {
  if (l.stands != schema::Stands::World) {
    SeenAt out{l.seen, now.frame_plane()};
    if (l.stands == schema::Stands::Fixed || now.frame == l.camera.frame) return out;
    if (!l.as_seen) return {now.frame, out.z};
    // frame after the layout's frame undone.
    const SeeingCamera& then = l.camera;
    const double scale = now.zoom / then.zoom;
    const Vec2d r = unturned(then.turn, now.turn), linear = {r[0] * scale, r[1] * scale};
    const auto& e = then.frame.affine;
    const Vec2d back = turned(linear, {-e[4], -e[5]});
    const std::array<double, 6> move{linear[0], linear[1], -linear[1], linear[0], back[0] + now.frame.affine[4],
                                     back[1] + now.frame.affine[5]};
    out.map = {after(move, l.seen.affine), l.seen.stroke * (now.frame.stroke / then.frame.stroke)};
    return out;
  }
  const SeeingCamera& then = l.camera;
  if (now == then && distance == l.distance) return {l.seen, distance};
  const Place p = place_of(l, distance);
  Vec3d q;
  for (std::size_t k = 0; k < 3; ++k)
    q[k] = (then.at[k] - now.at[k]) + then.right[k] * p.across[0] + then.up[k] * p.across[1] + then.ahead[k] * p.ahead;
  const double z = dot(q, now.ahead) - now.ahead_by();
  const Vec2d eye = now.across();
  const double near = now.lens / std::max(z, nearest(now.frame_distance));  // the frame's units for one across, on the layer's plane
  const Vec2d at = turned(now.turn, {(dot(q, now.right) - eye[0]) * near + now.shift[0], (dot(q, now.up) - eye[1]) * near + now.shift[1]});
  // About the anchor: the size its distance gives, and the turn of the frame and of the world's vertical.
  const double scale = near * (l.distance / then.lens);
  const Vec2d r = turned(upright(l, now), unturned(then.turn, now.turn)), linear = {r[0] * scale, r[1] * scale};
  const Vec2d a = l.seen(l.anchor), back = turned(linear, a);
  const std::array<double, 6> move{linear[0], linear[1], -linear[1], linear[0], at[0] - back[0], at[1] - back[1]};
  return {{after(move, l.seen.affine), l.seen.stroke * scale}, z};
}

LaidPlane laid_plane(const LaidOut& l, double distance) {
  LaidPlane out;
  std::array<double, 6> m = l.seen.affine;
  if (l.stands != schema::Stands::World) {
    if (l.stands == schema::Stands::Flat) {  // the layout's frame undone: at any camera it lies so on what is plain flat
      const SeeingCamera& then = l.camera;
      const auto back = [&](const Vec2d& v) {
        const Vec2d r = unturned(then.turn, v);
        return Vec2d{r[0] / then.zoom, r[1] / then.zoom};
      };
      if (!l.as_seen) m = then.frame.affine;
      const Vec2d u = back({m[0], m[1]}), v = back({m[2], m[3]}), o = back({m[4] - then.frame.affine[4], m[5] - then.frame.affine[5]});
      m = {u[0], u[1], v[0], v[1], o[0], o[1]};
    }
    out.origin = {m[4], m[5], 0}, out.u = {m[0], m[1], 0}, out.v = {m[2], m[3], 0};
    return out;
  }
  const SeeingCamera& c = l.camera;
  const Place p = place_of(l, distance);
  const double unit = l.distance / c.lens;
  const auto across = [&](const Vec2d& frame) {  // a step in the frame, on the plane
    const Vec2d s = unturned(c.turn, frame);
    Vec3d out;
    for (std::size_t k = 0; k < 3; ++k) out[k] = (c.right[k] * s[0] + c.up[k] * s[1]) * unit;
    return out;
  };
  const Vec2d a = l.seen(l.anchor);
  const Vec3d back = across({m[4] - a[0], m[5] - a[1]});
  for (std::size_t k = 0; k < 3; ++k) {
    out.origin[k] = c.at[k] + c.right[k] * p.across[0] + c.up[k] * p.across[1] + c.ahead[k] * p.ahead + back[k];
    out.toward[k] = -c.ahead[k];
  }
  out.u = across({m[0], m[1]}), out.v = across({m[2], m[3]});
  return out;
}

LaidPlane laid_plane(const LaidOut& l, const WorldPlane& plane, const Homography& place, bool plan, const Vec2d& at) {
  // A step of the layout about `of`, by the map's slope there.
  const auto slope = [](const Homography& h, const Vec2d& of, std::size_t axis) {
    const Vec3d v = h(of);
    return Vec2d{(h.m[3 * axis] - v[0] / v[2] * h.m[3 * axis + 2]) / v[2], (h.m[3 * axis + 1] - v[1] / v[2] * h.m[3 * axis + 2]) / v[2]};
  };
  LaidPlane out;
  const auto along = [&](std::size_t axis) {
    Vec3d v;
    const SeeingCamera& c = l.camera;
    const Vec2d s = plan ? slope(place, at, axis) : unturned(c.turn, slope(l.plane->seen, l.anchor, axis));
    const double unit = plan ? 1 : l.distance / c.lens;
    for (std::size_t k = 0; k < 3; ++k) v[k] = ((plan ? plane.u : c.right)[k] * s[0] + (plan ? plane.v : c.up)[k] * s[1]) * unit;
    return v;
  };
  out.u = along(0), out.v = along(1);
  const Vec2d on = place.at(at);
  for (std::size_t k = 0; k < 3; ++k) {
    out.origin[k] = plane.origin[k] + plane.u[k] * on[0] + plane.v[k] * on[1] - out.u[k] * at[0] - out.v[k] * at[1];
    out.toward[k] = plan ? plane.u[(k + 1) % 3] * plane.v[(k + 2) % 3] - plane.u[(k + 2) % 3] * plane.v[(k + 1) % 3] : -l.camera.ahead[k];
  }
  if (!plan) return out;
  const Eyepoint eye = eye_of(l.camera);
  double before = 0;
  for (std::size_t k = 0; k < 3; ++k) before += (eye.at[k] - plane.origin[k]) * out.toward[k];
  if (before < 0)  // it shows that eye its back, a ceiling or a door that has opened past its edge
    for (double& v : out.toward) v = -v;
  return out;
}

LaidPlane picture_of(const LaidOut& l) {
  const Eyepoint eye = eye_of(l.camera);
  return {{}, eye.right, eye.up, {-eye.ahead[0], -eye.ahead[1], -eye.ahead[2]}};
}

namespace {
double size_of(const Vec3d& u, const Vec3d& v) {
  const Vec3d n{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
  return std::sqrt(std::sqrt(dot(n, n)));
}
/// What `own`'s x and y gain a unit by, where its layout lies.
std::array<Vec3d, 2> sides_of(const LaidPlane& p, const std::array<double, 6>& own) {
  Vec3d u, v;
  for (std::size_t k = 0; k < 3; ++k) u[k] = p.u[k] * own[0] + p.v[k] * own[1], v[k] = p.u[k] * own[2] + p.v[k] * own[3];
  return {u, v};
}
Vec3d step_in(const Vec3d& d, const LaidPlane& part, const std::array<double, 6>& own) {
  const auto [u, v] = sides_of(part, own);
  const double uu = dot(u, u), uv = dot(u, v), vv = dot(v, v), area = uu * vv - uv * uv, ud = dot(u, d), vd = dot(v, d);
  if (!(area > 0)) return {std::nan(""), std::nan(""), std::nan("")};
  return {(vv * ud - uv * vd) / area, (uu * vd - uv * ud) / area, dot(d, part.toward) / size_of(u, v)};
}
}  // namespace

Vec3d place_between(const LaidPlane& lamp, const Vec2d& at, double height, const LaidPlane& part, const std::array<double, 6>& own) {
  const double rise = height * size_of(lamp.u, lamp.v);
  Vec3d d;
  for (std::size_t k = 0; k < 3; ++k)
    d[k] = (lamp.origin[k] - part.origin[k]) + lamp.u[k] * at[0] + lamp.v[k] * at[1] + lamp.toward[k] * rise - part.u[k] * own[4] - part.v[k] * own[5];
  return step_in(d, part, own);
}

double size_between(const LaidPlane& lamp, const std::array<double, 6>& of, const LaidPlane& part, const std::array<double, 6>& own) {
  const auto a = sides_of(lamp, of), b = sides_of(part, own);
  return size_of(a[0], a[1]) / size_of(b[0], b[1]);
}

std::array<Vec3d, 4> space_between(const LaidPlane& part, const std::array<double, 6>& own, const LaidPlane& sheet, const std::array<double, 6>& its) {
  const double high = std::sqrt(std::fabs(own[0] * own[3] - own[1] * own[2]));
  const Vec3d zero = place_between(part, {own[4], own[5]}, 0, sheet, its);
  std::array<Vec3d, 4> out{place_between(part, {own[0] + own[4], own[1] + own[5]}, 0, sheet, its), place_between(part, {own[2] + own[4], own[3] + own[5]}, 0, sheet, its),
                           place_between(part, {own[4], own[5]}, high, sheet, its), zero};
  for (std::size_t j = 0; j < 3; ++j)
    for (std::size_t k = 0; k < 3; ++k) out[j][k] -= zero[k];
  return out;
}

Vec3d direction_between(const LaidPlane& lamp, const std::array<double, 6>& of, const Vec3d& step, const LaidPlane& part, const std::array<double, 6>& own) {
  const auto [u, v] = sides_of(lamp, of);
  const double rise = step[2] * size_of(u, v), unit = size_between(lamp, of, part, own);
  Vec3d d;
  for (std::size_t k = 0; k < 3; ++k) d[k] = u[k] * step[0] + v[k] * step[1] + lamp.toward[k] * rise;
  d = step_in(d, part, own);
  for (double& x : d) x /= unit;
  return d;
}

double lens_disc(const SeeingCamera& now, double aperture, double focus, double nearest, double z, double height) {
  const double least = nearest > 0 ? nearest : 0, s = focus > least ? focus : least;  // of 0, the cap below
  const double disc = aperture > 0 ? aperture * now.lens * std::fabs(z - s) / (z * s) : 0;
  return std::min(disc, 0.32 * height);
}

double near_fade(double z, double frame_distance) {
  const double none = nearest(frame_distance);
  return z >= 2 * none ? 1 : z > none ? (z - none) / none : 0;
}

StandingLayer standing(const LaidOut& l, double distance, double z) {
  const SeeingCamera& c = l.camera;
  return {z, c.ahead, dot(c.at, c.ahead) + c.ahead_by() + distance};
}

bool on_one_plane(const StandingLayer& a, const StandingLayer& b) {
  constexpr double kSame = 1e-9;
  return std::fabs(a.along - b.along) <= kSame * std::max({1.0, std::fabs(a.along), std::fabs(b.along)}) &&
         std::fabs(a.ahead[0] - b.ahead[0]) <= kSame && std::fabs(a.ahead[1] - b.ahead[1]) <= kSame &&
         std::fabs(a.ahead[2] - b.ahead[2]) <= kSame;
}

std::vector<std::uint32_t> back_to_front(std::span<const StandingLayer> layers) {
  struct Plane {
    double z = 0;
    std::vector<std::uint32_t> layers;
  };
  std::vector<Plane> planes;
  for (std::uint32_t i = 0; i < layers.size(); ++i) {
    const StandingLayer& l = layers[i];
    auto it = std::find_if(planes.begin(), planes.end(), [&](const Plane& p) { return on_one_plane(l, layers[p.layers[0]]); });
    if (it == planes.end()) it = planes.insert(planes.end(), {l.z, {}});
    it->z = std::max(it->z, l.z);
    it->layers.push_back(i);
  }
  std::stable_sort(planes.begin(), planes.end(), [](const Plane& a, const Plane& b) { return a.z > b.z; });
  std::vector<std::uint32_t> out;
  for (const Plane& p : planes) out.insert(out.end(), p.layers.begin(), p.layers.end());
  return out;
}

}  // namespace palladion::eval
