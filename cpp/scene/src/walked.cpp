#include "walked.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <optional>

#include "palladion/scene/hashes.h"

namespace palladion::scene::detail {
namespace {

using D3 = std::array<double, 3>;
D3 operator+(const D3& a, const D3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
D3 operator-(const D3& a, const D3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
D3 operator*(double s, const D3& a) { return {s * a[0], s * a[1], s * a[2]}; }
double dot(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
D3 cross(const D3& a, const D3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double length(const D3& a) { return std::sqrt(dot(a, a)); }
constexpr double kInfinity = std::numeric_limits<double>::infinity(), kDegree = std::numbers::pi / 180;

/// x column[0] + y column[1] + z column[2] + at.
struct Map {
  std::array<D3, 3> column;
  D3 at;
  D3 turned(const D3& v) const { return v[0] * column[0] + v[1] * column[1] + v[2] * column[2]; }
  D3 operator()(const D3& p) const { return turned(p) + at; }
};
Map map_of(const Pose& p) {
  const auto c = [&](std::size_t k) { return D3{p.turn[4 * k], p.turn[4 * k + 1], p.turn[4 * k + 2]}; };
  return {{c(0), c(1), c(2)}, {p.at[0], p.at[1], p.at[2]}};
}
std::optional<Map> inverse(const Map& m) {
  const D3 &a = m.column[0], &b = m.column[1], &c = m.column[2];
  const double volume = dot(a, cross(b, c));
  if (!(std::fabs(volume) > 1e-30 * length(a) * length(b) * length(c)) || !std::isfinite(volume)) return {};
  const D3 rows[3] = {1 / volume * cross(b, c), 1 / volume * cross(c, a), 1 / volume * cross(a, b)};
  Map out;
  for (std::size_t k = 0; k < 3; ++k) out.column[k] = {rows[0][k], rows[1][k], rows[2][k]};
  out.at = {-dot(rows[0], m.at), -dot(rows[1], m.at), -dot(rows[2], m.at)};
  return out;
}
Map after(const Map& last, const Map& first) {
  return {{last.turned(first.column[0]), last.turned(first.column[1]), last.turned(first.column[2])}, last(first.at)};
}

template <class T>
const T& at_step(const std::vector<T>& all, std::size_t k) { return all.size() == 1 ? all.front() : all.at(k); }

struct Eye {
  D3 at{}, right{}, up{}, ahead{};
  double half = 1, wide = 1;  // the half of the picture's height at the distance 1, or everywhere; and how much wider it is
  std::array<double, 2> shift{};
  bool perspective = true;
  /// Where a place is in the picture, 1 at its edges, and how far along the view.
  D3 shows(const D3& p) const {
    const D3 v = p - at;
    const double s = dot(ahead, v), w = perspective ? s : 1;
    return {(dot(right, v) / (w * half) + 2 * shift[0]) / wide, dot(up, v) / (w * half) + 2 * shift[1], s};
  }
  D3 place(double x, double y, double s) const {
    const double w = (perspective ? s : 1) * half;
    return at + s * ahead + ((x * wide - 2 * shift[0]) * w) * right + ((y - 2 * shift[1]) * w) * up;
  }
};
std::optional<Eye> eye_of(const FrameDescription& d, std::size_t step) {
  const CameraStep& c = at_step(d.view->steps, step);
  const Mat4& v = c.view_from_world;
  const auto column = [&](std::size_t k) { return D3{v[4 * k], v[4 * k + 1], v[4 * k + 2]}; };
  const auto in = inverse(Map{{column(0), column(1), column(2)}, column(3)});
  if (!in) return {};
  const Vec3d& o = d.scene3->origin;
  Eye out;
  const double unit = length(in->column[2]);
  out.at = in->at + D3{o[0], o[1], o[2]};
  out.right = 1 / length(in->column[0]) * in->column[0], out.up = 1 / length(in->column[1]) * in->column[1], out.ahead = -1 / unit * in->column[2];
  out.perspective = c.projection == schema::Projection::Perspective;
  out.half = out.perspective ? std::tan(double(c.vertical_fov) / 2) : double(c.ortho_height) / 2;
  out.wide = double(d.view->frame_size[0]) / d.view->frame_size[1], out.shift = {c.shift[0], c.shift[1]};
  return out;
}

struct Extent {
  D3 lo{kInfinity, kInfinity, kInfinity}, hi{-kInfinity, -kInfinity, -kInfinity};
  D3 corner(int k) const { return {k & 1 ? hi[0] : lo[0], k & 2 ? hi[1] : lo[1], k & 4 ? hi[2] : lo[2]}; }
};
/// The nearest that there may be of something to a place.
D3 nearest(const Extent& e, const D3& p) { return {std::clamp(p[0], e.lo[0], e.hi[0]), std::clamp(p[1], e.lo[1], e.hi[1]), std::clamp(p[2], e.lo[2], e.hi[2])}; }
/// What there may be of a cloud for a ball's sake, which ends where the cloud does below.
Extent extent_of(const Cloud& c, const Cloud::Ball& b) {
  const auto [wide, high] = c.reach(b);
  const double under = double(c.floor) - .3 * c.lump, hi = b.at[2] + high;
  return {{b.at[0] - wide, b.at[1] - wide, std::min(std::max(b.at[2] - high, under), hi)}, {b.at[0] + wide, b.at[1] + wide, hi}};
}
}  // namespace

/// What a cloud's form may fill, once for all clouds of that form.
struct Shape {
  struct Ball {
    D3 at;
    double reach;
    Extent fills;
  };
  std::vector<Ball> balls;
  Extent all;
  double round = 0;  // how far from the middle of `all` any of the balls reaches
  explicit Shape(const Cloud& c) {
    for (const Cloud::Ball& b : c.balls) {
      const auto [level, up] = c.reach(b);
      const Extent e = extent_of(c, b);
      balls.push_back({{b.at[0], b.at[1], b.at[2]}, std::max(level, up), e});
      for (std::size_t j = 0; j < 3; ++j) all.lo[j] = std::min(all.lo[j], e.lo[j]), all.hi[j] = std::max(all.hi[j], e.hi[j]);
    }
    for (const Ball& b : balls) round = std::max(round, length(b.at - middle()) + b.reach);
  }
  D3 middle() const { return .5 * (all.lo + all.hi); }
};

std::shared_ptr<const Shape> Shapes::of(const Cloud& c) const {
  const std::lock_guard lock(m_);
  if (const auto it = kept_.find(c.hash); it != kept_.end()) return it->second;
  if (kept_.size() == kKept) kept_.clear();  // a cloud that grows is another one in each frame
  return kept_.emplace(c.hash, std::make_shared<const Shape>(c)).first->second;
}

namespace {

struct Clouds {
  std::vector<const Density*> all;
  std::vector<const Shape*> shapes;
  std::map<Hash, std::shared_ptr<const Shape>> forms;
  Clouds(const Scene3& s, const Shapes& known) {
    const Cloud* last = nullptr;
    for (const Density& d : s.densities) {
      if (d.kind != Density::Kind::Cloud) continue;
      if (d.cloud.get() != last) {
        auto& form = forms[d.cloud->hash];
        if (!form) form = known.of(*d.cloud);
        last = d.cloud.get(), shapes.push_back(form.get());
      } else {
        shapes.push_back(shapes.back());
      }
      all.push_back(&d);
    }
  }
};

/// What is walked together: by its light, and by how much of it shows.
using Group = std::pair<schema::RadiometricDomain, float>;
Group group_of(const Density& d) { return {d.domain, d.shape[1]}; }

/// Whether these are the same clouds, walked together in the same groups: those of one domain that show as much as each other.
bool alike(const Clouds& a, const Clouds& b) {
  if (a.all.size() != b.all.size()) return false;
  std::map<Group, float> there, back;
  for (std::size_t k = 0; k < a.all.size(); ++k) {
    const Density &x = *a.all[k], &y = *b.all[k];
    if (x.entity != y.entity || x.cloud->hash != y.cloud->hash || x.domain != y.domain || x.lit != y.lit || x.lamps != y.lamps || x.shape[0] != y.shape[0] || x.covers != y.covers) return false;
    if (there.try_emplace(group_of(x), y.shape[1]).first->second != y.shape[1] || back.try_emplace({x.domain, y.shape[1]}, x.shape[1]).first->second != x.shape[1]) return false;
  }
  return true;
}

/// How near what a step sees of each cloud comes to its eye, infinity if it sees none of it; and of each group that it sees something of, how
/// near and how far that is.
struct InSight {
  struct Between {
    double near = kInfinity, far = 0;
  };
  std::optional<Eye> eye;
  std::vector<double> nearest;
  std::map<Group, Between> groups;
};
InSight in_sight(const FrameDescription& d, const Clouds& own, std::size_t step) {
  constexpr double kBeside = 1.1;  // of the picture
  InSight out{eye_of(d, step), std::vector<double>(own.all.size(), kInfinity)};
  if (!out.eye || !(out.eye->half > 0)) return out;
  const Eye& e = *out.eye;
  // Its four sides: what lies within goes along none of these.
  std::array<D3, 4> sides;
  std::array<double, 4> off{};  // and how far the sides are from the eye, where they are parallel
  for (std::size_t k = 0; k < 4; ++k) {
    const double sign = k & 1 ? -1 : 1, edge = k < 2 ? (kBeside * e.wide - sign * 2 * e.shift[0]) * e.half : (kBeside - sign * 2 * e.shift[1]) * e.half;
    const D3 n = sign * (k < 2 ? e.right : e.up) - (e.perspective ? edge : 0.) * e.ahead;
    sides[k] = 1 / length(n) * n, off[k] = e.perspective ? 0 : edge;
  }
  for (std::size_t k = 0; k < own.all.size(); ++k) {
    const Shape& shape = *own.shapes[k];
    const Map m = map_of(at_step(own.all[k]->pose, step));
    const D3 sizes{length(m.column[0]), length(m.column[1]), length(m.column[2])};
    const double wide = std::max({sizes[0], sizes[1], sizes[2]});
    // Many of a sky's clouds are beside the picture as a whole.
    const D3 middle = m(shape.middle()) - e.at;
    const bool square = std::max({std::fabs(dot(m.column[0], m.column[1])), std::fabs(dot(m.column[1], m.column[2])), std::fabs(dot(m.column[2], m.column[0]))}) <= 1e-9 * wide * wide;
    const double round = (1 + 1e-6) * (square ? wide : length(sizes)) * shape.round;
    bool beside = dot(e.ahead, middle) + round <= 0;
    for (std::size_t j = 0; j < 4; ++j) beside = beside || dot(sides[j], middle) - off[j] > round;
    if (beside) continue;
    const auto in = inverse(m);
    if (!in) continue;
    const D3 at = (*in)(e.at);
    // The view's directions as the cloud has them, and how far along each its own zero is from the eye.
    const auto along = [&](const D3& way) { return D3{dot(way, m.column[0]), dot(way, m.column[1]), dot(way, m.column[2])}; };
    const D3 zero = m.at - e.at, ahead = along(e.ahead);
    std::array<D3, 4> side;
    std::array<double, 4> past;
    for (std::size_t j = 0; j < 4; ++j) side[j] = along(sides[j]), past[j] = dot(sides[j], zero) - off[j];
    const double begins = dot(e.ahead, zero);
    const bool even = square && std::min({sizes[0], sizes[1], sizes[2]}) >= (1 - 1e-9) * wide;  // as large every way: so is a distance
    double near = kInfinity, far = 0;  // the square of the first
    for (const Shape::Ball& b : shape.balls) {
      const double reach = wide * b.reach, ends = dot(ahead, b.at) + begins + reach;
      if (ends <= 0 || dot(side[0], b.at) + past[0] > reach || dot(side[1], b.at) + past[1] > reach || dot(side[2], b.at) + past[2] > reach || dot(side[3], b.at) + past[3] > reach) continue;
      const D3 to = nearest(b.fills, at) - at, way = even ? to : m.turned(to);
      near = std::min(near, dot(way, way)), far = std::max(far, ends);
    }
    if (near == kInfinity) continue;
    out.nearest[k] = (even ? wide : 1) * std::sqrt(near);
    auto& group = out.groups[group_of(*own.all[k])];
    group.near = std::min(group.near, out.nearest[k]), group.far = std::max(group.far, far);
  }
  return out;
}
/// Of a step between two others: what either of them sees, from where its own eye is.
InSight between(const FrameDescription& d, std::size_t step, const InSight& a, const InSight& b) {
  InSight out = a;
  out.eye = eye_of(d, step);
  for (std::size_t k = 0; k < out.nearest.size(); ++k) out.nearest[k] = std::min(out.nearest[k], b.nearest[k]);
  for (const auto& [group, range] : b.groups) {
    auto& to = out.groups[group];
    to.near = std::min(to.near, range.near), to.far = std::max(to.far, range.far);
  }
  return out;
}

/// How far a frame's step is from a moment, of as far as it may be: up to 1. And of each group in sight, which places along the picture's edges
/// the moment's walk sees, sixteen as near as anything of it comes and sixteen as far as it goes.
constexpr std::size_t kPlaces = 32;
struct Apart {
  double by = 0;
  std::map<Group, std::array<bool, kPlaces>> sees;
  std::map<Group, Map> ways;  // of each group's first cloud, from where it stands now to where then
};
D3 edge_place(const Eye& e, const InSight::Between& range, std::size_t n) {
  const std::size_t k = n % 16;
  const double t = double(k % 4) / 4, x = k < 4 ? -1 + 2 * t : k < 8 ? 1 : k < 12 ? 1 - 2 * t : -1, y = k < 4 ? -1 : k < 8 ? -1 + 2 * t : k < 12 ? 1 : 1 - 2 * t;
  const double deep = e.perspective ? 1 / length(e.place(x, y, 1) - e.at) : 1;  // how far along the view something at the distance 1 is there
  return e.place(x, y, std::max(n < 16 ? range.near * deep : range.far, 1e-6));
}
bool shown_by(const Eye& e, const D3& place, double rim) {
  const D3 q = e.shows(place);
  return q[2] > 0 && std::fabs(q[0]) <= 1 + 2 * rim / e.wide && std::fabs(q[1]) <= 1 + 2 * rim;
}
Apart apart(const Clouds& own, const InSight& seen, std::size_t step, const FrameDescription& key, const Clouds& others, const WalkRules& r) {
  Apart out;
  const auto &a = seen.eye, b = eye_of(key, 0);
  const Apart never{kInfinity, {}, {}};
  if (!a || !b || a->perspective != b->perspective || !(a->half > 0) || !(b->half > 0)) return never;
  out.by = std::fabs(std::log(a->half / b->half)) / std::log(r.lens);
  std::map<Group, Map> ways;
  double turned = 1;  // the least cosine
  const auto turns = [&](const D3& u, const D3& v) { turned = std::min(turned, dot(u, v) / std::max(length(u) * length(v), 1e-300)); };
  for (std::size_t k = 0; k < own.all.size(); ++k) {
    const Density &x = *own.all[k], &y = *others.all[k];
    if (!seen.groups.contains(group_of(x))) continue;
    const Map now = map_of(at_step(x.pose, step)), then = map_of(at_step(y.pose, 0));
    const auto in = inverse(now), out_of = inverse(then);
    if (!in || !out_of) return never;
    const Map way = after(then, *in);  // of what is there now, to where it is then
    // One that is out of sight now may stand before another in the moment's picture.
    const double distance = seen.nearest[k];
    if (const auto [group, alone] = ways.try_emplace(group_of(x), way); !alone) {
      const Map& first = group->second;
      const Extent& e = own.shapes[k]->all;
      const D3 middle = now(own.shapes[k]->middle()), half = .5 * (e.hi - e.lo);
      const auto parts = [&](const D3& p) { return way(p) - first(p); };
      const double least = distance < kInfinity ? distance : 1e-6;
      // No corner parts by more than the middle and half of each side do together: most clouds of a sky go the same way, and need no more.
      double most = length(parts(middle)), wide = 0;
      for (std::size_t c = 0; c < 3; ++c) {
        const D3 aside = half[c] * now.column[c];
        most += length(way.turned(aside) - first.turned(aside)), wide += length(aside);
      }
      const double from = a->perspective ? std::max(length(middle - a->at) - wide, least) : 1;
      if (most / (2 * a->half * from * r.beside) > out.by)
        for (int c = 0; c < 8; ++c) {
          const D3 p = now(e.corner(c));
          const double w = a->perspective ? std::max(length(p - a->at), least) : 1;
          out.by = std::max(out.by, length(parts(p)) / (2 * a->half * w * r.beside));
        }
    }
    if (distance == kInfinity) continue;
    const D3 there = after(now, *out_of)(b->at);  // where the moment's eye is for the cloud as it stands now
    if (a->perspective) out.by = std::max(out.by, distance > 0 ? length(there - a->at) / (distance * r.way) : kInfinity);
    // How it is turned toward the two: the clouds' own turn counts as the camera's.
    turns(way.turned(a->ahead), b->ahead), turns(way.turned(a->up), b->up);
  }
  out.by = std::max(out.by, std::acos(std::clamp(turned, -1., 1.)) / kDegree / r.turn);
  for (const auto& [group, range] : seen.groups)
    for (std::size_t n = 0; n < kPlaces; ++n) out.sees[group][n] = shown_by(*b, ways.at(group)(edge_place(*a, range, n)), r.rim);
  out.ways = std::move(ways);
  return out;
}
/// Whether a camera that goes evenly from the one moment to the other sees nothing past its edges that neither of them does: or some of the frames
/// between them would be read and others walked through as they are, which are a little sharper. `on`: from the one to the other as the clouds have it.
bool goes_between(const Eye& a, const Eye& b, const Apart& on, const InSight& seen, const WalkRules& r) {
  for (const auto& [group, range] : seen.groups) {
    const Map& way = on.ways.at(group);
    const auto back = inverse(way);
    if (!back) return false;
    const D3 at = (*back)(b.at), right = back->turned(b.right), up = back->turned(b.up), ahead = back->turned(b.ahead);
    for (const double t : {.125, .375, .625, .875}) {
      Eye e = a;
      const auto mixed = [&](const D3& u, const D3& v) {
        const D3 m = (1 - t) * u + t / length(v) * v;
        return 1 / length(m) * m;
      };
      e.at = (1 - t) * a.at + t * at, e.right = mixed(a.right, right), e.up = mixed(a.up, up), e.ahead = mixed(a.ahead, ahead);
      e.half = std::lerp(a.half, b.half, t), e.shift = {std::lerp(a.shift[0], b.shift[0], t), std::lerp(a.shift[1], b.shift[1], t)};
      for (std::size_t n = 0; n < kPlaces; ++n) {
        const D3 p = edge_place(e, range, n);
        if (!shown_by(a, p, .9 * r.rim) && !shown_by(b, way(p), .9 * r.rim)) return false;
      }
    }
  }
  return true;
}

/// The light in the clouds and how thick they are, as numbers that go evenly from one moment to the next, or don't.
struct Numbers {
  std::vector<double> all;
  std::size_t lights = 0;  // the first so many; and then five of each cloud, how thick, how much of it shows, and its colour
};
template <class V>
D3 in(const V& v) { return {double(v[0]), double(v[1]), double(v[2])}; }
D3 stands_at(const Scene3& s, const Lamp& l, const LampValue& v) { return in(lamp_place(s, l.kind == schema::LightKind::Ball ? v.at.data() : v.place.data() + 12)); }
Numbers numbers_of(const Scene3& s, const Clouds& c, std::size_t step) {
  Numbers out;
  std::uint64_t lamps = 0;
  bool lit = false;
  for (const Density* d : c.all)
    if (d->lit) lamps |= d->lamps, lit = true;
  if (lit) {
    for (const auto* v : {&s.sky.at(step).overhead, &s.sky.at(step).horizon, &s.sky.at(step).ground, &s.fill.at(step).color}) out.all.insert(out.all.end(), v->begin(), v->end());
    for (std::size_t k = 0; k < s.lamps.size(); ++k) {
      if (!(lamps >> k & 1)) continue;
      const Lamp& l = s.lamps[k];
      const LampValue& v = l.value.at(step);
      D3 way = in(v.direction), axis{};
      double by = 1;
      if (l.kind != schema::LightKind::Directional) {  // how much of it comes to the nearest that it lights, from where, and how it is turned
        const D3 stands = stands_at(s, l, v);
        D3 off{kInfinity, 0, 0};
        for (std::size_t n = 0; n < c.all.size(); ++n) {
          if (!c.all[n]->lit || !(c.all[n]->lamps >> k & 1)) continue;
          const Map m = map_of(at_step(c.all[n]->pose, step));
          if (const auto back = inverse(m)) {
            const D3 p = (*back)(stands), to = m.turned(p - nearest(c.shapes[n]->all, p));
            if (length(to) < length(off)) off = to;
          }
        }
        if (off[0] == kInfinity) off = {1, 0, 0}, by = 0;  // all of them are flat
        const bool ball = l.kind == schema::LightKind::Ball;
        const double far = std::max(length(off), 1e-3), size = ball ? v.radius : std::hypot(double(l.width), double(l.height));
        axis = ball ? (1 + v.angle + v.softness) * way : D3{v.place[8], v.place[9], v.place[10]};
        way = 1 / far * off, by /= far * far + size * size;
      }
      double much = 0;
      for (std::size_t j = 0; j < 3; ++j) out.all.push_back(by * v.color[j] * v.strength), much = std::max(much, std::fabs(out.all.back()));
      for (const D3& u : {way, axis}) for (const double x : u) out.all.push_back(much * x);
    }
  }
  out.lights = out.all.size();
  for (const Density* d : c.all) {
    out.all.push_back(d->amount), out.all.push_back(d->shape[1]);
    for (const float v : d->color) out.all.push_back(v);
  }
  return out;
}
/// Whether what a frame has is what lies so far on the way from the one moment's to the other's.
bool evenly(const Numbers& now, const Numbers& a, const Numbers& b, double on, const WalkRules& r) {
  if (now.all.size() != a.all.size() || a.all.size() != b.all.size()) return false;
  double most = 0;
  for (std::size_t k = 0; k < now.lights; ++k) most = std::max(most, std::fabs(now.all[k]));
  for (std::size_t k = 0; k < now.all.size(); ++k) {
    const double by = std::fabs(std::lerp(a.all[k], b.all[k], on) - now.all[k]);
    if (!(by <= r.uneven * (k < now.lights ? most : (k - now.lights) % 5 ? 1. : std::fabs(now.all[k])))) return false;
  }
  return true;
}
/// Whether no lamp goes farther about any of the clouds that it lights than it may, as the cloud sees it: a sun by its way, what stands somewhere by
/// the angle between its ways from the nearest of the cloud, and by how it is turned. One that changes its size or its cone does.
bool lamps_near(const Scene3& a, const Clouds& x, const Scene3& b, const Clouds& y, const WalkRules& r) {
  if (a.lamps.size() != b.lamps.size()) return false;
  const double most = std::sin(r.sun * kDegree);
  for (std::size_t n = 0; n < a.lamps.size(); ++n) {
    const Lamp &p = a.lamps[n], &q = b.lamps[n];
    if (p.kind != q.kind) return false;
    const LampValue &u = p.value.at(0), &v = q.value.at(0);
    const bool sun = p.kind == schema::LightKind::Directional, ball = p.kind == schema::LightKind::Ball;
    bool asked = false;
    for (std::size_t k = 0; k < x.all.size(); ++k) {
      if (!x.all[k]->lit || !(x.all[k]->lamps >> n & 1)) continue;
      if (!asked && !sun && (ball ? u.radius != v.radius || u.angle != v.angle || u.softness != v.softness : p.width != q.width || p.height != q.height || p.two_sided != q.two_sided)) return false;
      asked = true;
      const auto now = inverse(map_of(at_step(x.all[k]->pose, 0))), then = inverse(map_of(at_step(y.all[k]->pose, 0)));
      if (!now || !then) return false;
      const auto turned = [&](const D3& one, const D3& other) {
        const D3 f = now->turned(one), t = then->turned(other);
        return length(f - t) > most * std::max(length(f), length(t));
      };
      if ((sun || ball) && turned(in(u.direction), in(v.direction))) return false;
      if (sun) continue;
      for (std::size_t c = 0; !ball && c < 12; c += 4)
        if (turned({u.place[c], u.place[c + 1], u.place[c + 2]}, {v.place[c], v.place[c + 1], v.place[c + 2]})) return false;
      const D3 from = (*now)(stands_at(a, p, u)), to = (*then)(stands_at(b, q, v));
      const Extent& e = x.shapes[k]->all;
      if (length(from - to) > most * length(from - nearest(e, from)) + 1e-4 * length(e.hi - e.lo)) return false;  // which is about what a place is rounded by
    }
  }
  return true;
}

}  // namespace

std::shared_ptr<const FrameDescription> only_clouds(const FrameDescription& d) {
  auto s = std::make_shared<Scene3>();
  s->lamps = d.scene3->lamps, s->sky = d.scene3->sky, s->fill = d.scene3->fill, s->origin = d.scene3->origin;
  std::ranges::copy_if(d.scene3->densities, std::back_inserter(s->densities), [](const Density& a) { return a.kind == Density::Kind::Cloud; });
  s->hash = scene3_hash(*s);
  auto out = std::make_shared<FrameDescription>();
  out->view = d.view, out->scene3 = std::move(s);
  seal(*out);
  return out;
}

std::shared_ptr<const Walked> walked_of(const FrameDescription& d, std::int64_t frame, std::int64_t frames, std::span<const double> times,
                                        const std::function<std::shared_ptr<const FrameDescription>(std::int64_t)>& at, const Shapes& known, const WalkRules& r) {
  const Clouds own(*d.scene3, known);
  if (own.all.empty() || times.empty()) return nullptr;
  // Of how many steps the camera and the clouds have a place of their own, and of how many those or the light.
  const std::size_t places = std::max(d.view->steps.size(), std::ranges::max(own.all, {}, [](const Density* c) { return c->pose.size(); })->pose.size());
  const std::size_t lights = light_steps(*d.scene3).value_or(1), steps = std::max(places, lights);
  if (steps != 1 && (steps != times.size() || (places != 1 && places != steps) || (lights != 1 && lights != steps))) return nullptr;  // described at other instants than its shutter's
  const auto stays = [](const Density* a, const Density* b) {  // which spares the hashes of a sky that drifts
    const Vec3d &p = a->pose.at(0).at, &q = b->pose.at(0).at;
    for (std::size_t c = 0; c < 3; ++c)
      if (std::fabs(p[c] - q[c]) > 1e-5 * (1 + std::fabs(p[c]))) return false;
    return true;
  };
  const auto rests = [&](const FrameDescription& k, const Clouds& there) {
    return steps == 1 && k.view->hash == d.view->hash && std::ranges::equal(own.all, there.all, stays) && clouds_hash(*k.scene3) == clouds_hash(*d.scene3) && clouds_light_hash(*k.scene3, 0) == clouds_light_hash(*d.scene3, 0) &&
           d.scene3->lamps.size() == k.scene3->lamps.size();
  };
  std::vector<Numbers> now;
  for (std::size_t k = 0; k < steps; ++k) now.push_back(numbers_of(*d.scene3, own, k));
  std::vector<InSight> seen;  // of each step that has a place of its own
  seen.push_back(in_sight(d, own, 0));
  if (places > 1) {
    const InSight last = in_sight(d, own, places - 1);
    for (std::size_t k = 1; k + 1 < places; ++k) seen.push_back(between(d, k, seen.front(), last));
    seen.push_back(last);
  }
  if (std::ranges::all_of(seen, [](const InSight& e) { return e.groups.empty(); })) return nullptr;  // a walk through nothing costs nothing
  for (std::int64_t apart_by = r.apart; apart_by >= r.least; apart_by /= 2) {
    // The middles of the frames `apart_by` k, from the last at or before the frame's opening on.
    const std::int64_t before = frame > 0 ? (frame - 1) / apart_by * apart_by : -1, last = std::max<std::int64_t>(frames - 1, 0);
    const std::int64_t next = before < 0 ? 0 : std::min(before + apart_by, last);
    std::vector<std::int64_t> which;
    if (before >= 0) which.push_back(before);
    if (next > before) which.push_back(next);
    Walked out;
    std::vector<Clouds> clouds;
    clouds.reserve(which.size());
    for (const std::int64_t k : which) {
      auto key = at(k);
      if (!key) return nullptr;
      clouds.emplace_back(*key->scene3, known);
      if (rests(*key, clouds.back())) return nullptr;
      out.at.push_back(std::move(key));
    }
    // Those that it can be read from.
    double most = 0;
    std::vector<std::map<Group, std::array<bool, kPlaces>>> sees(seen.size());  // from any of them
    for (std::size_t k = 0; k < out.at.size(); ++k) {
      if (!alike(own, clouds[k])) return nullptr;
      for (std::size_t e = 0; e < seen.size(); ++e) {
        const Apart how = apart(own, seen[e], e, *out.at[k], clouds[k], r);
        most = std::max(most, how.by);
        for (const auto& [group, there] : how.sees)
          for (std::size_t n = 0; n < there.size(); ++n) sees[e][group][n] |= there[n];
      }
    }
    bool good = most <= 1 && (out.at.size() < 2 || lamps_near(*out.at[0]->scene3, clouds[0], *out.at[1]->scene3, clouds[1], r));
    for (const auto& step : sees)
      for (const auto& [group, there] : step) good = good && std::ranges::all_of(there, [](bool x) { return x; });
    if (good && out.at.size() == 2) {  // and so for each frame between them
      InSight first = seen.front();
      first.eye = eye_of(*out.at[0], 0);
      const Apart whole = apart(clouds[0], first, 0, *out.at[1], clouds[1], r);
      const double between = double(which[1] - which[0]);  // and no frame is farther from either than half a frame less
      good = whole.by * (between - .5) <= between && goes_between(*first.eye, *eye_of(*out.at[1], 0), whole, first, r);
    }
    if (good) {
      for (const double t : times)
        out.on.push_back(out.at.size() < 2 ? 0.f : float(std::clamp((t - (double(which[0]) + .5)) / double(which[1] - which[0]), 0., 1.)));
      const Numbers a = numbers_of(*out.at.front()->scene3, clouds.front(), 0), b = numbers_of(*out.at.back()->scene3, clouds.back(), 0);
      for (std::size_t e = 0; good && e < steps; ++e) good = evenly(now[e], a, b, out.on[e], r);
    }
    if (good) {
      if (steps == 1) out.on.resize(1);
      out.hash = walked_hash(out);
      return std::make_shared<const Walked>(std::move(out));
    }
    // Moments that are half as far apart are about half as far from it: where that is still too much nobody needs to look.
    for (; apart_by / 2 >= r.least && most / 2 > 1.5; most /= 2) apart_by /= 2;
  }
  return nullptr;
}

std::shared_ptr<const FrameDescription> WalkCache::find(std::int64_t frame) const {
  const std::lock_guard lock(m_);
  const auto it = std::ranges::find(kept_, frame, [](const auto& e) { return e.first; });
  if (it == kept_.end()) return nullptr;
  std::rotate(it, it + 1, kept_.end());
  return kept_.back().second;
}
std::shared_ptr<const FrameDescription> WalkCache::keep(std::int64_t frame, std::shared_ptr<const FrameDescription> made) const {
  if (auto held = find(frame)) return held;
  const std::lock_guard lock(m_);
  if (kept_.size() == kKept) kept_.erase(kept_.begin());
  kept_.emplace_back(frame, made);
  return made;
}

}  // namespace palladion::scene::detail
