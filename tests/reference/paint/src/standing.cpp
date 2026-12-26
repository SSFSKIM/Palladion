#include "standing.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "leaning.h"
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

// What an entry says of a plane.
struct OnPlane {
  Drawn drawn = Drawn::Upright;
  std::optional<std::uint32_t> on;
  bool lies = false;
};
OnPlane on_plane_of(const S::WorldLayer& e) {
  OnPlane out;
  switch (e.plane()) {
    case S::LayerPlane::Upright: break;
    case S::LayerPlane::AsSeen: out.drawn = Drawn::AsSeen; break;
    case S::LayerPlane::InPlan: out.drawn = Drawn::InPlan; break;
  }
  if (e.on() != 0xFFFFFFFFu) out.on = e.on(), out.lies = e.on_as() == S::OnLayer::Lies;
  return out;
}
Turn turn_of(const eval::EvaluatedNode& n) {
  const auto& q = n[S::PropertyId::PlaneTurn];
  return {q[0], q[1], q[2], q[3]};
}

Nine nine(const Affine& m) { return {m[0], m[2], m[4], m[1], m[3], m[5], 0, 0, 1}; }
Nine whole(const Seen& l) { return l.beyond ? product(nine(l.map), *l.beyond) : nine(l.map); }
PlaneLayout for_plane(const Layers::Layout& l) { return {l.eye, l.anchor, whole(l.seen), l.distance, l.turn}; }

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
    return Seen{after(move, l.seen.map), l.seen.stroke * (l.seen.beyond ? 1 : now.stroke / then.stroke), 0, l.seen.beyond};
  }
  // The anchor's place in the world, by the layout's camera, and where it is seen now.
  const P2 a = l.seen.beyond ? on(whole(l.seen), l.anchor) : on(l.seen.map, l.anchor), c0 = then.across(), flat = unturned(then.turn, a);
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
  return Seen{after(about(turn, scale, a, turned(now.turn, shown)), l.seen.map), l.seen.stroke * (l.seen.beyond ? 1 : scale), z, l.seen.beyond};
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
    const std::uint32_t choice = chosen(i, scene);
    entry_[i] = scene.nodes[i].visible ? choice : 0;
    if (!scene.nodes[i].visible) hidden_[i] = choice;
  }
}

std::uint32_t Layers::now(std::uint32_t node) const {
  if (const auto h = hidden_.find(node); h != hidden_.end()) return h->second;
  const auto e = entry_.find(node);
  return e == entry_.end() ? 0 : e->second;
}
Layers::Choice Layers::choice_at(const eval::EvaluatedScene& at) const {
  return [this, &at](std::uint32_t node) { return chosen(node, at); };
}
std::uint32_t Layers::chosen(std::uint32_t node, const eval::EvaluatedScene& at) const {
  const auto* entries = c_.nodes()->Get(node)->world();
  const double choice = at.nodes[node][S::PropertyId::WorldChoice][0];
  if (!(choice >= 0 && choice <= (entries ? entries->size() : 0) && choice == std::floor(choice)))
    throw Refused(name(node) + ": a way to stand that it doesn't have");
  return std::uint32_t(choice);
}

Layers::Way Layers::way(std::uint32_t node) const {
  const auto it = entry_.find(node);
  if (it == entry_.end() || it->second == 0) return Way::Plain;
  const S::WorldLayer& e = record(node, it->second - 1);
  if (e.stands() == S::Stands::World) return Way::World;
  return e.stands() == S::Stands::Fixed || e.as_seen() ? Way::Flat : Way::Plain;
}
bool Layers::fixed(std::uint32_t node) const {
  const auto it = entry_.find(node);
  return it != entry_.end() && it->second != 0 && record(node, it->second - 1).stands() == S::Stands::Fixed;
}
bool Layers::any_in_world() const {
  return std::any_of(entry_.begin(), entry_.end(), [&](const auto& e) { return way(e.first) == Way::World; });
}
bool Layers::smeared(std::uint32_t node) const {
  return record(node, now(node) - 1).shutter() == S::LayerShutter::Blurred;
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

const eval::EvaluatedScene& Layers::moment(std::int64_t t) const {
  auto& scene = moments_[t];
  if (!scene) scene = std::make_shared<const eval::EvaluatedScene>(evaluator_.evaluate(t));
  return *scene;
}

const Layers::Layout& Layers::layout(std::uint32_t node, std::uint32_t entry) const {
  const auto key = std::pair(node, entry);
  if (const auto it = laid_.find(key); it != laid_.end()) return it->second;
  const S::WorldLayer& e = record(node, entry);
  const S::TimeAnchor& at = *e.laid_out_at();
  std::int64_t frame = 0;
  const auto* solved = package_.package()->baked()->solved();
  switch (at.kind()) {
    case S::TimeAnchorKind::SceneStart: break;
    case S::TimeAnchorKind::Cue: frame = evaluator_.grid().nearest_frame(c_.cues()->Get(at.index())->time()); break;
    case S::TimeAnchorKind::IntervalStart: frame = solved->Get(at.index())->start(); break;
    case S::TimeAnchorKind::IntervalEnd: frame = solved->Get(at.index())->end(); break;
  }
  const std::int64_t t = evaluator_.grid().frame_start(frame);
  const eval::EvaluatedScene& scene = moment(t);
  Layout l;
  l.moment = t;
  l.stands = e.stands();
  l.as_seen = e.as_seen();
  if (e.anchor()) l.anchor = {e.anchor()->x(), e.anchor()->y()};
  const auto distance = [&](const eval::EvaluatedScene& s) { return s.nodes[node][S::PropertyId::Distance][0]; };
  const auto positive = [&](double d) {
    if (!(d > 0) || !std::isfinite(d)) throw Refused(name(node) + ": in the world at a distance that is not above 0");
    return d;
  };
  l.drawn = on_plane_of(e).drawn;
  l.turn = turn_of(scene.nodes[node]);
  if (l.drawn != Drawn::Upright && l.stands != S::Stands::World) throw Refused(name(node) + ": on a plane, and not in the world");
  l.eye = eye(scene, l.stands == S::Stands::World);
  if (l.stands == S::Stands::World && !on_plane_of(e).lies) l.distance = positive(distance(scene));  // what lies has no own
  const Seen plain{l.eye.frame, l.eye.stroke, 0};
  if (l.as_seen && entry > 0) {
    const Layout& before = layout(node, entry - 1);
    if (before.stands == S::Stands::World) {
      ir::Diagnostics said;  // the Distance just before the moment, at which a new one may take effect
      const eval::EvaluatedScene until = evaluator_.evaluate_in(t, eval::InstantState::LeftLimit, said);
      const Eye here = eye(scene, true);
      std::optional<Seen> seen;
      if (before.drawn == Drawn::Upright) {
        seen = seen_by(before, here, positive(distance(until)));
      } else {
        const auto onto = onto_plane(node, entry - 1, choice_at(until));
        if (!onto) throw Refused(name(node) + ": laid out as it was seen on a plane from its edge");
        const auto [top, its] = plane_of(node, entry - 1, choice_at(until));
        const double width = before.seen.beyond ? before.seen.stroke : before.seen.stroke / std::hypot(before.seen.map[0], before.seen.map[1]);
        seen = Seen{{1, 0, 0, 1, 0, 0}, width, 0, product(plane_seen(top, its, here, until), *onto)};
      }
      if (!seen) throw Refused(name(node) + ": laid out as it is seen where it is behind the camera");
      l.seen = *seen;
    } else {
      l.seen = *seen_by(before, l.eye, 0);
    }
    if (l.seen.beyond) l.seen.beyond = whole(l.seen), l.seen.map = {1, 0, 0, 1, 0, 0};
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

bool Layers::on_plane(std::uint32_t node) const { return on_plane_of(record(node, now(node) - 1)).drawn != Drawn::Upright; }
std::optional<std::uint32_t> Layers::ground(std::uint32_t node) const {
  const OnPlane says = on_plane_of(record(node, now(node) - 1));
  if (!says.on) return std::nullopt;
  if (says.drawn != Drawn::Upright) {
    if (!says.lies) throw Refused(name(node) + ": on a plane, and stands on another");
    return plane_of(node, now(node) - 1, [this](std::uint32_t n) { return now(n); }).first;
  }
  if (says.lies) throw Refused(name(node) + ": upright, and lies on another");
  if (now(*says.on) == 0 || on_plane_of(record(*says.on, now(*says.on) - 1)).drawn == Drawn::Upright) return std::nullopt;
  return plane_of(*says.on, now(*says.on) - 1, [this](std::uint32_t n) { return now(n); }).first;
}

std::optional<std::uint32_t> Layers::lies_on(std::uint32_t node) const {
  const OnPlane says = on_plane_of(record(node, now(node) - 1));
  return says.lies ? says.on : std::nullopt;
}

std::pair<std::uint32_t, std::uint32_t> Layers::plane_of(std::uint32_t node, std::uint32_t entry, const Choice& choice) const {
  const std::uint32_t first = node;
  for (std::uint32_t steps = 0;; ++steps) {
    const OnPlane says = on_plane_of(record(node, entry));
    if (says.drawn == Drawn::Upright || steps > c_.nodes()->size()) throw Refused(name(first) + ": lies on what isn't on a plane");
    if (!says.lies || !says.on) return {node, entry};
    node = *says.on;
    if (choice(node) == 0) throw Refused(name(first) + ": lies on what isn't on a plane");
    entry = choice(node) - 1;
  }
}

std::optional<Nine> Layers::onto_plane(std::uint32_t node, std::uint32_t entry, const Choice& choice) const {
  const Layout& l = layout(node, entry);
  if (plane_of(node, entry, choice).first == node) return standing::onto_plane(for_plane(l), l.drawn, for_plane(l), l.distance, l.turn);
  // On its ground's plane as it stood when this was laid out,
  const eval::EvaluatedScene& then = moment(l.moment);
  const Choice had = choice_at(then);
  const auto [top, its] = plane_of(node, entry, had);
  const std::uint32_t under = *on_plane_of(record(node, entry)).on, first = had(under) - 1, last = choice(under) - 1;
  std::optional<Nine> m;
  if (l.drawn == Drawn::InPlan) {
    // Where it is seen in the frame then, as the layout has that place, and there where the ground's own plan has it.
    if (on_plane_of(record(under, first)).drawn != Drawn::InPlan) throw Refused(name(node) + ": lies in plan on what is drawn as seen");
    const auto plan = onto_plane(under, first, had), back = inverse(nine(l.eye.frame));
    if (plan && back) m = product(product(*plan, *back), whole(l.seen));
  } else {
    m = standing::onto_plane(for_plane(l), l.drawn, for_plane(layout(top, its)), then.nodes[top][S::PropertyId::Distance][0], turn_of(then.nodes[top]));
  }
  bool same = first == last;
  for (auto g = on_plane_of(record(under, first)); same && g.lies && g.on; g = on_plane_of(record(*g.on, had(*g.on) - 1))) same = had(*g.on) == choice(*g.on);
  if (!m || same) return m;
  // and from there on where the ground has it: its place in the ground's own layout. Where the ground is laid out again, its
  // places go where they are seen on the new plane at that moment.
  if (first > last) throw Refused(name(node) + ": lies on what is back at a way to stand from before it was laid there");
  const auto held = [&](std::uint32_t e, const Choice& chosen) {
    const auto to = onto_plane(under, e, chosen);
    if (!to) throw Refused(name(node) + ": lies on what was laid out from its plane's edge, and again");
    return *to;
  };
  const auto undone = [&](const Nine& of) {
    const auto back = inverse(of);
    if (!back) throw Refused(name(node) + ": lies on what was laid out again as seen from its edge");
    return *back;
  };
  Nine place = product(undone(held(first, had)), *m);
  for (std::uint32_t e = first + 1; e <= last; ++e) {
    if (on_plane_of(record(under, e)).drawn == Drawn::Upright) throw Refused(name(node) + ": lies on what wasn't on a plane all the time");
    const Layout& next = layout(under, e);
    ir::Diagnostics said;
    const eval::EvaluatedScene until = evaluator_.evaluate_in(next.moment, eval::InstantState::LeftLimit, said);
    const eval::EvaluatedScene& from = moment(next.moment);
    const auto [old_top, old_entry] = plane_of(under, e - 1, choice_at(until));
    const auto [new_top, new_entry] = plane_of(under, e, choice_at(from));
    place = product(product(plane_seen(old_top, old_entry, next.eye, until), held(e - 1, choice_at(until))), place);
    place = product(undone(product(plane_seen(new_top, new_entry, next.eye, from), held(e, choice_at(from)))), place);
  }
  return product(held(last, choice), place);
}
std::optional<Nine> Layers::onto_plane(std::uint32_t node) const {
  return onto_plane(node, now(node) - 1, [this](std::uint32_t n) { return now(n); });
}

Nine Layers::plane_seen(std::uint32_t node, std::uint32_t entry, const Eye& eye, const eval::EvaluatedScene& at) const {
  const double distance = at.nodes[node][S::PropertyId::Distance][0];
  const Turn turn = turn_of(at.nodes[node]);
  if (!(distance > 0) || !std::isfinite(distance)) throw Refused(name(node) + ": in the world at a distance that is not above 0");
  const double length = std::sqrt(turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2] + turn[3] * turn[3]);
  if (!(length > 0) || !std::isfinite(length)) throw Refused(name(node) + ": a plane whose turn is none");
  return standing::plane_seen(for_plane(layout(node, entry)), eye, distance, turn);
}
Nine Layers::plane_seen(std::uint32_t node, const eval::EvaluatedScene& at) const {
  const auto [top, entry] = plane_of(node, now(node) - 1, [this](std::uint32_t n) { return now(n); });
  return plane_seen(top, entry, eye(at, true), at);
}

Layers::Lens Layers::lens(const eval::EvaluatedScene& at) const {
  const eval::EvaluatedNode& n = at.nodes[std::size_t(camera_)];
  const double aperture = n[S::PropertyId::Aperture][0], focus = std::max(n[S::PropertyId::FocusDistance][0], n[S::PropertyId::NearClip][0]);
  const double plane = c_.nodes()->Get(std::uint32_t(camera_))->kind_as_Camera()->frame_distance();
  Lens out{0, 1, 0.32 * c_.frame_size()->y(), {plane / 40, plane / 20}};
  if (!std::isfinite(aperture) || !std::isfinite(n[S::PropertyId::FocusDistance][0]) || !std::isfinite(n[S::PropertyId::NearClip][0]))
    throw Refused("a layer in the world before a camera whose aperture, focus or near clip is not finite");
  if (!(aperture > 0)) return out;
  if (!(focus > 0)) throw Refused("a layer on a plane before a camera that is focused on its own eye");
  out.lens = aperture * eye(at, true).lens;
  out.focus = focus;
  return out;
}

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
