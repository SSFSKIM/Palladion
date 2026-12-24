#include "standing.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "palladion/eval/time.h"

namespace palladion::reference::standing {
namespace {

namespace S = schema;

double dot3(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
P2 turned(P2 r, P2 v) { return {r.x * v.x - r.y * v.y, r.y * v.x + r.x * v.y}; }
P2 unturned(P2 r, P2 v) { return {r.x * v.x + r.y * v.y, r.x * v.y - r.y * v.x}; }
P2 on(const Affine& m, P2 p) { return {m[0] * p.x + m[2] * p.y + m[4], m[1] * p.x + m[3] * p.y + m[5]}; }
Affine after(const Affine& p, const Affine& q) {
  const P2 o = on(p, {q[4], q[5]});
  return {p[0] * q[0] + p[2] * q[1], p[1] * q[0] + p[3] * q[1], p[0] * q[2] + p[2] * q[3], p[1] * q[2] + p[3] * q[3], o.x, o.y};
}
// Turned by `r` and scaled about `from`, which goes to `to`.
Affine about(P2 r, double scale, P2 from, P2 to) {
  const P2 back = scale * turned(r, from);
  return {scale * r.x, scale * r.y, -scale * r.y, scale * r.x, to.x - back.x, to.y - back.y};
}

// The direction of the world's vertical in the picture's own axes; its up where the camera looks exactly along it.
P2 vertical_in(const Eye& e, const V3& vertical) {
  const P2 v{dot3(vertical, e.right), dot3(vertical, e.up)};
  const double l = std::hypot(v.x, v.y);
  return l < 1e-12 ? P2{0, 1} : P2{v.x / l, v.y / l};
}

}  // namespace

P2 Eye::across() const { return (-1 / zoom) * unturned(turn, {frame[4], frame[5]}); }

std::optional<Seen> Layers::seen_by(const Layout& l, const Eye& now, double distance) {
  const Eye& then = l.eye;
  if (l.stands == S::Stands::Fixed) return l.seen;
  if (l.stands == S::Stands::Flat) {
    // The frame's transform now, after that of the layout undone.
    const double scale = now.zoom / then.zoom;
    const Affine move = about(unturned(then.turn, now.turn), scale, {then.frame[4], then.frame[5]}, {now.frame[4], now.frame[5]});
    return Seen{after(move, l.seen.map), l.seen.stroke * now.stroke / then.stroke, 0};
  }
  // The anchor's place in the world, by the layout's camera, and where it is seen now.
  const P2 a = on(l.seen.map, l.anchor), c0 = then.across(), flat = unturned(then.turn, a);
  const double x = c0.x + (flat.x - then.shift.x) * l.distance / then.lens, y = c0.y + (flat.y - then.shift.y) * l.distance / then.lens;
  const double d = then.forward() + distance;
  V3 to{};
  for (std::size_t k = 0; k < 3; ++k) to[k] = then.at[k] + x * then.right[k] + y * then.up[k] + d * then.ahead[k] - now.at[k];
  const double z = dot3(to, now.ahead) - now.forward();
  if (!(z > 0)) return std::nullopt;
  const P2 c = now.across(), shown{now.lens * (dot3(to, now.right) - c.x) / z + now.shift.x, now.lens * (dot3(to, now.up) - c.y) / z + now.shift.y};
  // About it the layer faces the camera at the size that its distance gives, and stands as upright as it did.
  P2 turn = unturned(then.turn, now.turn);
  if (now.right != then.right || now.up != then.up) {
    const V3 vertical = std::fabs(then.ahead[2]) > std::cos(5 * M_PI / 180) ? then.up : V3{0, 0, 1};
    turn = turned(turn, unturned(vertical_in(then, vertical), vertical_in(now, vertical)));
  }
  const double scale = (now.lens / z) * (l.distance / then.lens);
  return Seen{after(about(turn, scale, a, turned(now.turn, shown)), l.seen.map), l.seen.stroke * scale, z};
}

std::vector<std::size_t> back_to_front(const std::vector<Place>& places) {
  const auto together = [](const Place& a, const Place& b) {
    const double size = std::max({1.0, std::fabs(a.along), std::fabs(b.along)});
    return std::fabs(a.along - b.along) <= 1e-9 * size && std::fabs(a.ahead[0] - b.ahead[0]) <= 1e-9 &&
           std::fabs(a.ahead[1] - b.ahead[1]) <= 1e-9 && std::fabs(a.ahead[2] - b.ahead[2]) <= 1e-9;
  };
  // Each stands where the farthest of its plane does.
  std::vector<std::size_t> plane(places.size()), order(places.size());
  std::vector<double> z(places.size());
  for (std::size_t i = 0; i < places.size(); ++i) {
    plane[i] = i;
    for (std::size_t k = 0; k < i && plane[i] == i; ++k)
      if (plane[k] == k && together(places[k], places[i])) plane[i] = k;
    z[plane[i]] = plane[i] == i ? places[i].z : std::max(z[plane[i]], places[i].z);
  }
  std::iota(order.begin(), order.end(), std::size_t(0));
  std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
    const std::size_t p = plane[a], q = plane[b];
    return p != q && (z[p] != z[q] ? z[p] > z[q] : p < q);
  });
  return order;
}

Layers::Layers(const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene)
    : package_(package), evaluator_(evaluator), c_(*package.package()->composition()) {
  for (std::uint32_t i = 0; i < c_.nodes()->size(); ++i) {
    const S::Node& n = *c_.nodes()->Get(i);
    if (camera_ < 0 && n.kind_type() == S::NodeKind::Camera) camera_ = i;
    if (!n.world() || n.world()->size() == 0) continue;
    const double choice = scene.nodes[i][S::PropertyId::WorldChoice][0];
    if (!(choice >= 0 && choice <= n.world()->size() && choice == std::floor(choice)))
      throw Refused(name(i) + ": a way to stand that it doesn't have");
    entry_[i] = scene.nodes[i].visible ? std::uint32_t(choice) : 0;
  }
}

Layers::Way Layers::way(std::uint32_t node) const {
  const auto it = entry_.find(node);
  if (it == entry_.end() || it->second == 0) return Way::Plain;
  const S::WorldLayer& e = *c_.nodes()->Get(node)->world()->Get(it->second - 1);
  if (e.stands() == S::Stands::World) return Way::World;
  return e.stands() == S::Stands::Fixed || e.as_seen() ? Way::Flat : Way::Plain;
}
bool Layers::any_in_world() const {
  return std::any_of(entry_.begin(), entry_.end(), [&](const auto& e) { return way(e.first) == Way::World; });
}
bool Layers::smeared(std::uint32_t node) const {
  return c_.nodes()->Get(node)->world()->Get(entry_.at(node) - 1)->shutter() == S::LayerShutter::Blurred;
}

Eye Layers::eye(const eval::EvaluatedScene& at, bool world) const {
  Eye e;
  if (const std::uint32_t v = c_.view_group(); v != 0xFFFFFFFFu) {
    const eval::Mat4& m = at.nodes[v].world;
    e.frame = {m[0], m[1], m[4], m[5], m[12], m[13]};
    e.stroke = at.nodes[v].stroke_scale;
    e.zoom = std::hypot(m[0], m[1]);
    const bool even = std::hypot(m[0] - m[5], m[1] + m[4]) <= 1e-9 * e.zoom;
    if (!(e.zoom > 0) || !std::isfinite(e.zoom) || !even) throw Refused("layers before a camera whose frame has an uneven scale, or none");
    e.turn = {m[0] / e.zoom, m[1] / e.zoom};
  }
  if (!world) return e;
  if (camera_ < 0) throw Refused("a layer in the world without a camera");
  const S::Camera& kind = *c_.nodes()->Get(std::uint32_t(camera_))->kind_as_Camera();
  if (kind.projection() != S::Projection::Perspective) throw Refused("a layer in the world before a camera without perspective");
  const eval::EvaluatedNode& n = at.nodes[std::size_t(camera_)];
  const auto axis = [&](std::size_t column, double sign) {
    const V3 v{n.world[column * 4], n.world[column * 4 + 1], n.world[column * 4 + 2]};
    const double l = sign * std::sqrt(dot3(v, v));
    return V3{v[0] / l, v[1] / l, v[2] / l};
  };
  e.right = axis(0, 1);
  e.up = axis(1, 1);
  e.ahead = axis(2, -1);
  e.at = {n.world[12], n.world[13], n.world[14]};
  e.plane = kind.frame_distance();
  e.lens = 0.5 * c_.frame_size()->y() / std::tan(0.5 * n[S::PropertyId::VerticalFov][0]);
  e.shift = {n[S::PropertyId::LensShift][0], n[S::PropertyId::LensShift][1]};
  if (!(e.lens > 0) || !std::isfinite(e.lens + dot3(e.at, e.at) + dot3(e.right, e.up) + dot3(e.ahead, e.ahead) + e.shift.x + e.shift.y))
    throw Refused("a layer in the world before a camera whose pose or lens is none");
  return e;
}

const Layers::Layout& Layers::layout(std::uint32_t node, std::uint32_t entry) const {
  const auto key = std::pair(node, entry);
  if (const auto it = laid_.find(key); it != laid_.end()) return it->second;
  const S::WorldLayer& e = *c_.nodes()->Get(node)->world()->Get(entry);
  const S::TimeAnchor& at = *e.laid_out_at();
  std::int64_t moment = 0;
  const auto* solved = package_.package()->baked()->solved();
  switch (at.kind()) {
    case S::TimeAnchorKind::SceneStart: break;
    case S::TimeAnchorKind::Cue: moment = evaluator_.grid().nearest_frame(c_.cues()->Get(at.index())->time()); break;
    case S::TimeAnchorKind::IntervalStart: moment = solved->Get(at.index())->start(); break;
    case S::TimeAnchorKind::IntervalEnd: moment = solved->Get(at.index())->end(); break;
  }
  const std::int64_t t = evaluator_.grid().frame_start(moment);
  auto& scene = moments_[t];
  if (!scene) scene = std::make_shared<const eval::EvaluatedScene>(evaluator_.evaluate(t));
  Layout l;
  l.stands = e.stands();
  l.as_seen = e.as_seen();
  if (e.anchor()) l.anchor = {e.anchor()->x(), e.anchor()->y()};
  const auto distance = [&](const eval::EvaluatedScene& s) { return s.nodes[node][S::PropertyId::Distance][0]; };
  const auto positive = [&](double d) {
    if (!(d > 0) || !std::isfinite(d)) throw Refused(name(node) + ": in the world at a distance that is not above 0");
    return d;
  };
  l.eye = eye(*scene, l.stands == S::Stands::World);
  if (l.stands == S::Stands::World) l.distance = positive(distance(*scene));
  const Seen plain{l.eye.frame, l.eye.stroke, 0};
  if (l.as_seen && entry > 0) {
    const Layout& before = layout(node, entry - 1);
    if (before.stands == S::Stands::World) {
      ir::Diagnostics said;  // the Distance just before the moment, at which a new one may take effect
      const double d = positive(distance(evaluator_.evaluate_in(t, eval::InstantState::LeftLimit, said)));
      const auto seen = seen_by(before, eye(*scene, true), d);
      if (!seen) throw Refused(name(node) + ": laid out as it is seen where it is behind the camera");
      l.seen = *seen;
    } else {
      l.seen = *seen_by(before, l.eye, 0);
    }
  } else if (l.as_seen || l.stands != S::Stands::Fixed) {
    l.seen = plain;
  }
  l.seen.z = 0;
  return laid_.emplace(key, l).first->second;
}

std::optional<Seen> Layers::seen(std::uint32_t node, const eval::EvaluatedScene& at) const {
  const Layout& l = layout(node, entry_.at(node) - 1);
  const double d = at.nodes[node][S::PropertyId::Distance][0];
  const bool world = l.stands == S::Stands::World;
  if (world && (!(d > 0) || !std::isfinite(d))) throw Refused(name(node) + ": in the world at a distance that is not above 0");
  return seen_by(l, eye(at, world), d);
}
Seen Layers::laid(std::uint32_t node) const { return layout(node, entry_.at(node) - 1).seen; }

Place Layers::place(std::uint32_t node, double z, const eval::EvaluatedScene& at) const {
  const Layout& l = layout(node, entry_.at(node) - 1);
  return {z, l.eye.ahead, dot3(l.eye.at, l.eye.ahead) + l.eye.forward() + at.nodes[node][S::PropertyId::Distance][0]};
}

double Layers::disc(double z, const eval::EvaluatedScene& at) const {
  const eval::EvaluatedNode& n = at.nodes[std::size_t(camera_)];
  const double aperture = n[S::PropertyId::Aperture][0], focus = std::max(n[S::PropertyId::FocusDistance][0], n[S::PropertyId::NearClip][0]);
  if (!std::isfinite(aperture) || !std::isfinite(n[S::PropertyId::FocusDistance][0]) || !std::isfinite(n[S::PropertyId::NearClip][0]))
    throw Refused("a layer in the world before a camera whose aperture, focus or near clip is not finite");
  if (!(aperture > 0)) return 0;
  const double most = 0.32 * c_.frame_size()->y();
  if (!(focus > 0)) return most;
  return std::min(most, aperture * eye(at, true).lens * std::fabs(z - focus) / (z * focus));
}
double Layers::fade(double z) const {
  const double plane = c_.nodes()->Get(std::uint32_t(camera_))->kind_as_Camera()->frame_distance();
  return std::clamp((z - plane / 40) / (plane / 20 - plane / 40), 0.0, 1.0);
}

}  // namespace palladion::reference::standing
