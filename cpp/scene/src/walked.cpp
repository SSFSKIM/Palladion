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
/// What there may be of a cloud for a ball's sake, which ends where the cloud does below.
Extent extent_of(const Cloud& c, const Cloud::Ball& b) {
  const auto [wide, high] = c.reach(b);
  const double under = double(c.floor) - .3 * c.lump, hi = b.at[2] + high;
  return {{b.at[0] - wide, b.at[1] - wide, std::min(std::max(b.at[2] - high, under), hi)}, {b.at[0] + wide, b.at[1] + wide, hi}};
}
Extent extent_of(const Cloud& c) {
  Extent out;
  for (const Cloud::Ball& b : c.balls) {
    const Extent e = extent_of(c, b);
    for (std::size_t j = 0; j < 3; ++j) out.lo[j] = std::min(out.lo[j], e.lo[j]), out.hi[j] = std::max(out.hi[j], e.hi[j]);
  }
  return out;
}

struct Clouds {
  std::vector<const Density*> all;
  std::vector<const Extent*> extents;
  std::map<Hash, Extent> shapes;
  explicit Clouds(const Scene3& s) {
    for (const Density& d : s.densities) {
      if (d.kind != Density::Kind::Cloud) continue;
      const auto [it, fresh] = shapes.try_emplace(d.cloud->hash);
      if (fresh) it->second = extent_of(*d.cloud);
      all.push_back(&d), extents.push_back(&it->second);
    }
  }
};

/// Whether these are the same clouds, walked together in the same groups: those of one domain that show as much as each other.
bool alike(const Clouds& a, const Clouds& b) {
  if (a.all.size() != b.all.size()) return false;
  std::map<std::pair<schema::RadiometricDomain, float>, float> there, back;
  for (std::size_t k = 0; k < a.all.size(); ++k) {
    const Density &x = *a.all[k], &y = *b.all[k];
    if (x.entity != y.entity || x.cloud->hash != y.cloud->hash || x.domain != y.domain || x.lit != y.lit || x.lamps != y.lamps || x.shape[0] != y.shape[0] || x.covers != y.covers) return false;
    if (there.try_emplace({x.domain, x.shape[1]}, y.shape[1]).first->second != y.shape[1] || back.try_emplace({x.domain, y.shape[1]}, x.shape[1]).first->second != x.shape[1]) return false;
  }
  return true;
}

/// How near what a step sees of each cloud comes to its eye, infinity if it sees none of it; and of all of them, how near and how far it is.
struct InSight {
  std::optional<Eye> eye;
  std::vector<double> nearest;
  double near = kInfinity, far = 0;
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
    const Cloud& c = *own.all[k]->cloud;
    const Map m = map_of(at_step(own.all[k]->pose, step));
    const auto in = inverse(m);
    if (!in) continue;
    const D3 at = (*in)(e.at);
    const double wide = std::max({length(m.column[0]), length(m.column[1]), length(m.column[2])});
    for (const Cloud::Ball& b : c.balls) {
      const auto [level, up] = c.reach(b);
      const double reach = wide * std::max(level, up);
      const D3 to = m(D3{b.at[0], b.at[1], b.at[2]}) - e.at;
      const double s = dot(e.ahead, to);
      if (s + reach <= 0) continue;
      bool beside = false;
      for (std::size_t j = 0; j < 4; ++j) beside = beside || dot(sides[j], to) - off[j] > reach;
      if (beside) continue;
      const Extent x = extent_of(c, b);
      const D3 nearest{std::clamp(at[0], x.lo[0], x.hi[0]), std::clamp(at[1], x.lo[1], x.hi[1]), std::clamp(at[2], x.lo[2], x.hi[2])};
      out.nearest[k] = std::min(out.nearest[k], length(m.turned(nearest - at))), out.far = std::max(out.far, s + reach);
    }
    out.near = std::min(out.near, out.nearest[k]);
  }
  return out;
}

/// How far a frame's step is from a moment, of as far as it may be: up to 1. And whether the moment's walk sees each of the places along the
/// picture's edges.
struct Apart {
  double by = 0;
  std::array<bool, 16> sees{};
};
Apart apart(const Clouds& own, const InSight& seen, std::size_t step, const FrameDescription& key, const Clouds& others, const WalkRules& r) {
  Apart out;
  const auto &a = seen.eye, b = eye_of(key, 0);
  const Apart never{kInfinity, {}};
  if (!a || !b || a->perspective != b->perspective || !(a->half > 0) || !(b->half > 0)) return never;
  out.by = std::fabs(std::log(a->half / b->half)) / std::log(r.lens);
  std::map<std::pair<schema::RadiometricDomain, float>, Map> ways;  // of each group's first cloud, which the walk is read by
  std::optional<Map> back;
  for (std::size_t k = 0; k < own.all.size(); ++k) {
    const Density &x = *own.all[k], &y = *others.all[k];
    const Map now = map_of(at_step(x.pose, step)), then = map_of(at_step(y.pose, 0));
    const auto in = inverse(now), out_of = inverse(then);
    if (!in || !out_of) return never;
    const Map way = after(then, *in);  // of what is there now, to where it is then
    const auto [group, alone] = ways.try_emplace({x.domain, x.shape[1]}, way);
    const double distance = seen.nearest[k];
    if (distance == kInfinity) continue;
    const D3 there = after(now, *out_of)(b->at);  // where the moment's eye is for the cloud as it stands now
    if (a->perspective) out.by = std::max(out.by, distance > 0 ? length(there - a->at) / (distance * r.way) : kInfinity);
    // How it is turned toward the two: the clouds' own turn counts as the camera's.
    const D3 looks = way.turned(a->ahead), rises = way.turned(a->up);
    const auto angle = [](const D3& u, const D3& v) { return std::acos(std::clamp(dot(u, v) / std::max(length(u) * length(v), 1e-300), -1., 1.)) / kDegree; };
    out.by = std::max(out.by, std::max(angle(looks, b->ahead), angle(rises, b->up)) / r.turn);
    if (!alone)
      for (int c = 0; c < 8; ++c) {
        const D3 p = now(own.extents[k]->corner(c));
        const double w = a->perspective ? std::max(length(p - a->at), distance) : 1;
        out.by = std::max(out.by, length(way(p) - group->second(p)) / (2 * a->half * w * r.beside));
      }
    if (!back) back = way;
  }
  if (!back) return out;  // nothing in sight: whatever it is read from shows none
  // Along the picture's edges, at the least and at the greatest distance of what is in sight.
  for (std::size_t n = 0; n < out.sees.size(); ++n) {
    const double t = double(n % 4) / 4, x = n < 4 ? -1 + 2 * t : n < 8 ? 1 : n < 12 ? 1 - 2 * t : -1, y = n < 4 ? -1 : n < 8 ? -1 + 2 * t : n < 12 ? 1 : 1 - 2 * t;
    out.sees[n] = true;
    const double deep = a->perspective ? 1 / length(a->place(x, y, 1) - a->at) : 1;  // how far along the view something this near is there
    for (const double s : {std::max(seen.near * deep, 1e-6), std::max(seen.far, 1e-6)}) {
      const D3 q = b->shows((*back)(a->place(x, y, s)));
      out.sees[n] = out.sees[n] && q[2] > 0 && std::fabs(q[0]) <= 1 + 2 * r.rim / b->wide && std::fabs(q[1]) <= 1 + 2 * r.rim;
    }
  }
  return out;
}

/// The light in the clouds and how thick they are, as numbers that go evenly from one moment to the next, or don't.
struct Numbers {
  std::vector<double> all;
  std::size_t lights = 0;  // the first so many; and then five of each cloud, how thick, how much of it shows, and its colour
};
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
      double much = 0;
      for (std::size_t j = 0; j < 3; ++j) out.all.push_back(double(v.color[j]) * v.strength), much = std::max(much, std::fabs(out.all.back()));
      D3 way{v.direction[0], v.direction[1], v.direction[2]};
      if (l.kind != schema::LightKind::Directional) {  // where it stands, for the first of them, in how far that is
        const Vec3d at = lamp_place(s, l.kind == schema::LightKind::Ball ? v.at.data() : v.place.data() + 12);
        const Vec3d& stands = at_step(c.all.front()->pose, c.all.front()->pose.size() == 1 ? 0 : step).at;
        way = D3{at[0] - stands[0], at[1] - stands[1], at[2] - stands[2]};
        way = 1 / std::max(length(way), 1e-9) * way;
      }
      for (std::size_t j = 0; j < 3; ++j) out.all.push_back(much * way[j]);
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
/// Whether no sun goes farther than it may.
bool suns_near(const Scene3& a, const Scene3& b, const WalkRules& r) {
  if (a.lamps.size() != b.lamps.size()) return false;
  for (std::size_t k = 0; k < a.lamps.size(); ++k) {
    if (a.lamps[k].kind != b.lamps[k].kind) return false;
    if (a.lamps[k].kind != schema::LightKind::Directional) continue;
    const auto &u = a.lamps[k].value.at(0).direction, &v = b.lamps[k].value.at(0).direction;
    const D3 x{u[0], u[1], u[2]}, y{v[0], v[1], v[2]};
    if (length(x) > 0 && length(y) > 0 && dot(x, y) < std::cos(r.sun * kDegree) * length(x) * length(y)) return false;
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
                                        const std::function<std::shared_ptr<const FrameDescription>(std::int64_t)>& at, const WalkRules& r) {
  const Clouds own(*d.scene3);
  if (own.all.empty() || times.empty()) return nullptr;
  const std::size_t steps = std::max({d.view->steps.size(), std::ranges::max(own.all, {}, [](const Density* c) { return c->pose.size(); })->pose.size(), std::size_t(1)});
  if (steps != 1 && steps != times.size()) return nullptr;  // described at other instants than its shutter's
  const auto rests = [&](const FrameDescription& k) {
    return steps == 1 && k.view->hash == d.view->hash && clouds_hash(*k.scene3) == clouds_hash(*d.scene3) && clouds_light_hash(*k.scene3, 0) == clouds_light_hash(*d.scene3, 0) &&
           d.scene3->lamps.size() == k.scene3->lamps.size();
  };
  const std::vector<std::size_t> ends = steps == 1 ? std::vector<std::size_t>{0} : std::vector<std::size_t>{0, steps - 1};
  const Numbers now[2] = {numbers_of(*d.scene3, own, ends.front()), numbers_of(*d.scene3, own, ends.back())};
  std::vector<InSight> seen;
  for (const std::size_t step : ends) seen.push_back(in_sight(d, own, step));
  for (std::int64_t apart_by = r.apart; apart_by >= r.least; apart_by /= 2) {
    // The middles of the frames `apart_by` k, from the last at or before the frame's opening on.
    const std::int64_t before = frame > 0 ? (frame - 1) / apart_by * apart_by : -1, last = std::max<std::int64_t>(frames - 1, 0);
    const std::int64_t next = before < 0 ? 0 : std::min(before + apart_by, last);
    std::vector<std::int64_t> which;
    if (before >= 0) which.push_back(before);
    if (next > before) which.push_back(next);
    Walked out;
    std::vector<Clouds> clouds;
    for (const std::int64_t k : which) {
      auto key = at(k);
      if (!key) return nullptr;
      if (rests(*key)) return nullptr;
      clouds.emplace_back(*key->scene3), out.at.push_back(std::move(key));
    }
    // Those that it can be read from.
    double most = 0;
    std::array<bool, 16> sees{};
    std::vector<std::vector<Apart>> how;
    for (std::size_t k = 0; k < out.at.size(); ++k) {
      if (!alike(own, clouds[k])) return nullptr;
      how.emplace_back();
      for (std::size_t e = 0; e < ends.size(); ++e) how.back().push_back(apart(own, seen[e], ends[e], *out.at[k], clouds[k], r)), most = std::max(most, how.back().back().by);
    }
    bool good = most <= 1 && (out.at.size() < 2 || suns_near(*out.at[0]->scene3, *out.at[1]->scene3, r));
    for (std::size_t e = 0; good && e < ends.size(); ++e) {
      sees.fill(false);
      for (const auto& h : how)
        for (std::size_t n = 0; n < sees.size(); ++n) sees[n] = sees[n] || h[e].sees[n];
      good = std::ranges::all_of(sees, [](bool x) { return x; });
    }
    if (good) {
      for (const double t : times)
        out.on.push_back(out.at.size() < 2 ? 0.f : float(std::clamp((t - (double(which[0]) + .5)) / double(which[1] - which[0]), 0., 1.)));
      const Numbers a = numbers_of(*out.at.front()->scene3, clouds.front(), 0), b = numbers_of(*out.at.back()->scene3, clouds.back(), 0);
      for (std::size_t e = 0; good && e < ends.size(); ++e) good = evenly(now[e], a, b, out.on[steps == 1 ? 0 : ends[e]], r);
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
