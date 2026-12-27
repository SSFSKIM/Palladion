#include "solid.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <numbers>
#include <numeric>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>

namespace palladion::sim::stiff {
namespace {

using V = std::array<double, 3>;
using Face = std::array<std::uint32_t, 3>;
constexpr double kPi = std::numbers::pi;
constexpr double kSoft = .02;       // of a body's longest side: the radius of the balls at its corners and edges, so how round those are to others
constexpr double kOfWall = .45;     // of a wall's thickness at most
constexpr double kCrease = .94;     // two faces that turn by more than the angle of this cosine meet in an edge
constexpr double kSmooth = .99998;  // and by less than this one's, in none at all
constexpr double kApart = .25;      // of the longest side: how long a piece of an edge is
constexpr std::size_t kRound = 16;  // corners from which on a closed even line is taken to be a circle
constexpr int kArcs = 8;            // pieces of a circle

V sub(const V& a, const V& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V add(const V& a, const V& b, double k = 1) { return {a[0] + k * b[0], a[1] + k * b[1], a[2] + k * b[2]}; }
double dot(const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V cross(const V& a, const V& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double len(const V& a) { return std::sqrt(dot(a, a)); }
V unit(const V& a) {
  const double n = len(a);
  return n > 0 ? V{a[0] / n, a[1] / n, a[2] / n} : V{0, 0, 1};
}
V3 f3(const V& a) { return {float(a[0]), float(a[1]), float(a[2])}; }

// ---- Shapes that are told by a few numbers ---------------------------------------------------------------------------

Part ball(const V& c, double r, double much) { return {f3(c), {}, {}, float(r), 0, float(much)}; }
void line(std::vector<Part>& out, const V& a, const V& b, double r, double apart) {
  const int n = std::clamp(int(std::ceil(len(sub(b, a)) / apart)), 1, 16);
  const V way = sub(b, a);
  for (int k = 0; k < n; ++k) out.push_back({f3(add(a, way, double(k) / n)), f3({way[0] / n, way[1] / n, way[2] / n}), {}, float(r), 0, 1});
}
void circle(std::vector<Part>& out, const V& middle, const V& x, const V& y, double radius, double r) {
  for (int k = 0; k < kArcs; ++k) {
    const double a = 2 * kPi * k / kArcs;
    const auto at = [&](double t) { return add({radius * std::cos(t) * x[0], radius * std::cos(t) * x[1], radius * std::cos(t) * x[2]}, y, radius * std::sin(t)); };
    out.push_back({f3(middle), f3(at(a)), f3(at(a + kPi / 2)), float(r), float(2 * kPi / kArcs), 1});
  }
}
/// So that a body stands on six of them as stiffly as on one: as many as a side has, or so.
void share(std::vector<Part>& parts, std::size_t edges) {
  for (std::size_t i = 0; i < parts.size(); ++i) parts[i].much = i < edges ? float(std::min(1., 6. / double(edges))) : parts.size() == 1 ? 1.f : .5f;
}

Solid round_ball(double r) {
  Solid s;
  s.size = {float(r), 0, 0}, s.soft = float(kSoft * 2 * r);
  s.parts = {ball({}, r, 1)};
  s.volume = 4 / 3. * kPi * r * r * r;
  s.inertia.fill(.4 * r * r * s.volume);
  s.low.fill(float(-r)), s.high.fill(float(r)), s.reach = float(r);
  return s;
}
Solid box(const V& h) {
  Solid s;
  s.kind = StiffShape::Kind::Box, s.size = f3(h);
  const double longest = 2 * std::max({h[0], h[1], h[2]}), r = std::min(kSoft * longest, kOfWall * 2 * std::min({h[0], h[1], h[2]})), apart = kApart * longest;
  s.soft = float(r);
  const V q{h[0] - r, h[1] - r, h[2] - r};
  for (int i = 0; i < 8; ++i) s.parts.push_back(ball({i & 1 ? q[0] : -q[0], i & 2 ? q[1] : -q[1], i & 4 ? q[2] : -q[2]}, r, 1));
  for (std::size_t a = 0; a < 3; ++a)
    for (int i = 0; i < 4; ++i) {
      V from{}, to{};
      from[a] = -q[a], to[a] = q[a];
      const std::size_t b = (a + 1) % 3, c = (a + 2) % 3;
      from[b] = to[b] = i & 1 ? q[b] : -q[b], from[c] = to[c] = i & 2 ? q[c] : -q[c];
      line(s.parts, from, to, r, apart);
    }
  share(s.parts, s.parts.size());
  s.volume = 8 * h[0] * h[1] * h[2];
  s.inertia = {s.volume * (h[1] * h[1] + h[2] * h[2]) / 3, s.volume * (h[0] * h[0] + h[2] * h[2]) / 3, s.volume * (h[0] * h[0] + h[1] * h[1]) / 3};
  s.low = f3({-h[0], -h[1], -h[2]}), s.high = f3(h), s.reach = float(len(h));
  return s;
}
Solid can(double R, double h) {
  Solid s;
  s.kind = StiffShape::Kind::Can, s.size = {float(R), float(h), 0};
  const double longest = 2 * std::max(R, h), r = std::min(kSoft * longest, kOfWall * 2 * std::min(R, h));
  s.soft = float(r);
  for (const double z : {-h + r, h - r}) circle(s.parts, {0, 0, z}, {1, 0, 0}, {0, 1, 0}, R - r, r);
  const std::size_t edges = s.parts.size();
  // Its side: balls as large as it holds, along its axis or round it.
  if (h > R) line(s.parts, {0, 0, -(h - R)}, {0, 0, h - R}, R, kApart * longest);
  else if (h < R) circle(s.parts, {}, {1, 0, 0}, {0, 1, 0}, R - h, h);
  else s.parts.push_back(ball({}, R, 1));
  share(s.parts, edges);
  s.volume = 2 * kPi * R * R * h;
  const double across = s.volume * (R * R / 4 + h * h / 3);
  s.inertia = {across, across, s.volume * R * R / 2};
  s.low = f3({-R, -R, -h}), s.high = f3({R, R, h}), s.reach = float(std::hypot(R, h));
  return s;
}

/// A ball that is drawn along z.
Solid rod(double R, double h) {
  Solid s;
  s.kind = StiffShape::Kind::Rod, s.size = {float(R), float(h), 0};
  s.soft = float(kSoft * 2 * std::max(R, .5 * (R + h)));
  line(s.parts, {0, 0, -h}, {0, 0, h}, R, std::max(kApart * 2 * (h + R), 2 * R));
  for (const double z : {-h, h}) s.parts.push_back(ball({0, 0, z}, R, 1));  // lying flat it stands on both ends, and a line touches at one place alone
  share(s.parts, 0);
  const double side = 2 * kPi * R * R * h, ends = 4 / 3. * kPi * R * R * R;
  s.volume = side + ends;
  const double across = side * (R * R / 4 + h * h / 3) + ends * (.4 * R * R + h * h + .75 * R * h);
  s.inertia = {across, across, side * R * R / 2 + ends * .4 * R * R};
  s.low = f3({-R, -R, -h - R}), s.high = f3({R, R, h + R}), s.reach = float(h + R);
  return s;
}

// ---- A mesh ----------------------------------------------------------------------------------------------------------

/// Its volume, its middle and how it resists turning, by the pyramids from 0 to each face. False: it has no inside.
bool weigh(Solid& s, const std::vector<V>& p, std::span<const Face> faces) {
  double volume = 0;
  V mid{}, open{};
  std::array<std::array<double, 3>, 3> xx{};
  double skin = 0;
  for (const Face& f : faces) {
    const V &a = p[f[0]], &b = p[f[1]], &c = p[f[2]];
    const double d = dot(a, cross(b, c)) / 6;
    const V n = cross(sub(b, a), sub(c, a)), sum = add(add(a, b), c);
    volume += d, open = add(open, n), skin += len(n);
    for (std::size_t i = 0; i < 3; ++i) {
      mid[i] += d * sum[i] / 4;
      for (std::size_t j = 0; j < 3; ++j) xx[i][j] += d / 20 * (a[i] * a[j] + b[i] * b[j] + c[i] * c[j] + sum[i] * sum[j]);
    }
  }
  if (len(open) > 2e-3 * skin || !(volume > 1e-6 * std::pow(skin / 2, 1.5))) return false;
  for (double& m : mid) m /= volume;
  for (std::size_t i = 0; i < 3; ++i)
    for (std::size_t j = 0; j < 3; ++j) xx[i][j] -= volume * mid[i] * mid[j];
  // Its main axes. What lies along its own already, as far as numbers tell, stays so.
  std::array<std::array<double, 3>, 3> q{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
  const double all = xx[0][0] + xx[1][1] + xx[2][2];
  for (int round = 0; round < 30; ++round) {
    std::size_t a = 0, b = 1;
    for (const auto& [i, j] : {std::pair<std::size_t, std::size_t>{0, 2}, {1, 2}})
      if (std::abs(xx[i][j]) > std::abs(xx[a][b])) a = i, b = j;
    if (std::abs(xx[a][b]) < 1e-6 * all) break;
    const double t = std::atan2(2 * xx[a][b], xx[a][a] - xx[b][b]) / 2, c = std::cos(t), k = std::sin(t);
    auto y = xx;
    for (std::size_t i = 0; i < 3; ++i) y[a][i] = c * xx[a][i] + k * xx[b][i], y[b][i] = -k * xx[a][i] + c * xx[b][i];
    xx = y;
    for (std::size_t i = 0; i < 3; ++i) y[i][a] = c * xx[i][a] + k * xx[i][b], y[i][b] = -k * xx[i][a] + c * xx[i][b];
    xx = y;
    auto w = q;
    for (std::size_t i = 0; i < 3; ++i) w[a][i] = c * q[a][i] + k * q[b][i], w[b][i] = -k * q[a][i] + c * q[b][i];
    q = w;
  }
  s.volume = volume, s.middle = mid, s.axes = q;
  s.inertia = {xx[1][1] + xx[2][2], xx[0][0] + xx[2][2], xx[0][0] + xx[1][1]};
  return true;
}

struct Skin {
  const std::vector<V>& p;
  std::span<const Face> faces;
  const std::function<double(const V&)>& far;
  double longest;
  std::vector<V> out;  // of each face
  double soft = 0;

  /// The largest ball that lies inside and touches the skin at a place that faces n.
  double held(const V& at, const V& n, double most) const {
    const auto fits = [&](double r) { return -far(add(at, n, -r)) >= r * (1 - 2e-3); };
    if (fits(most)) return most;
    double low = 0, high = most;
    for (int k = 0; k < 18; ++k) {
      const double r = (low + high) / 2;
      (fits(r) ? low : high) = r;
    }
    return low;
  }
  /// The ball at a corner or an edge: moved inward until it only touches.
  struct Ball {
    V c;
    double r;
  };
  std::optional<Ball> put(const V& at, const V& n) const {
    for (double r = soft; r > soft / 20; r /= 2)
      for (double t = 0; t < 4 * r; t += r * .05)
        if (const V q = add(at, n, -t); far(q) <= -r * .999) return Ball{q, r};
    return std::nullopt;  // as thin as nothing
  }
};

/// Its wall, where it is thinnest, as far as most of its skin goes.
double wall_of(const Skin& s) {
  std::vector<std::pair<double, double>> walls;  // how thick, and how much of the skin
  double all = 0;
  const std::size_t every = std::max<std::size_t>(1, s.faces.size() / 1500);
  for (std::size_t f = 0; f < s.faces.size(); f += every) {
    const V &a = s.p[s.faces[f][0]], &b = s.p[s.faces[f][1]], &c = s.p[s.faces[f][2]];
    const double area = len(cross(sub(b, a), sub(c, a)));
    if (!(area > 0)) continue;
    const V sum = add(add(a, b), c);
    walls.emplace_back(2 * s.held({sum[0] / 3, sum[1] / 3, sum[2] / 3}, s.out[f], s.longest / 2), area), all += area;
  }
  std::ranges::sort(walls);
  double to = 0;
  for (const auto& [thick, area] : walls)
    if ((to += area) > .1 * all) return thick;
  return s.longest;
}

void edges_of(Skin& s, std::vector<Part>& out, std::vector<double>& bends) {
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<std::uint32_t>> edges;
  for (std::uint32_t i = 0; i < s.faces.size(); ++i)
    for (std::size_t k = 0; k < 3; ++k) edges[std::minmax(s.faces[i][k], s.faces[i][(k + 1) % 3])].push_back(i);
  std::vector<V> way(s.p.size(), V{});  // of each corner
  for (std::size_t i = 0; i < s.faces.size(); ++i)
    for (std::size_t k = 0; k < 3; ++k) {
      const V &a = s.p[s.faces[i][k]], &b = s.p[s.faces[i][(k + 1) % 3]], &c = s.p[s.faces[i][(k + 2) % 3]];
      way[s.faces[i][k]] = add(way[s.faces[i][k]], s.out[i], std::acos(std::clamp(dot(unit(sub(b, a)), unit(sub(c, a))), -1., 1.)));
    }
  bends.assign(s.faces.size(), 0);
  std::map<std::pair<std::uint32_t, std::uint32_t>, V> crease;  // which way it looks
  std::map<std::uint32_t, std::vector<std::uint32_t>> next;
  for (const auto& [e, f] : edges) {
    V n{};
    double least = 1;
    bool convex = false;
    for (const std::uint32_t i : f) {
      n = add(n, s.out[i]);
      for (const std::uint32_t j : f) {
        if (i == j) continue;
        double c = dot(s.out[i], s.out[j]);
        for (const std::uint32_t v : s.faces[j])
          if (v != e.first && v != e.second && dot(s.out[i], unit(sub(s.p[v], s.p[e.first]))) < -1e-4) convex = true, least = std::min(least, c);
      }
    }
    if (convex && least < kCrease) {
      crease[e] = unit(n), next[e.first].push_back(e.second), next[e.second].push_back(e.first);
    } else if (convex && least < kSmooth) {
      for (const std::uint32_t i : f) {  // how far a corner stands out over a ball that touches the faces beside it
        const auto& q = s.faces[i];
        const double wide = std::sqrt(len(cross(sub(s.p[q[1]], s.p[q[0]]), sub(s.p[q[2]], s.p[q[0]]))));
        bends[i] = std::max(bends[i], wide * std::acos(std::clamp(least, -1., 1.)) / 8);
      }
    }
  }
  std::map<std::uint32_t, std::optional<Skin::Ball>> corners;
  const auto corner = [&](std::uint32_t v) {
    const auto& n = next[v];
    return n.size() != 2 || dot(unit(sub(s.p[n[0]], s.p[v])), unit(sub(s.p[n[1]], s.p[v]))) > -.8;
  };
  const auto at_corner = [&](std::uint32_t v) -> const std::optional<Skin::Ball>& {
    const auto [at, fresh] = corners.try_emplace(v);
    if (fresh && (at->second = s.put(s.p[v], unit(way[v])))) out.push_back(ball(at->second->c, at->second->r, 1));
    return at->second;
  };
  std::set<std::pair<std::uint32_t, std::uint32_t>> gone;
  const double apart = kApart * s.longest;
  const auto walk = [&](std::uint32_t from, std::uint32_t to) {
    std::vector<std::uint32_t> along{from};
    for (std::uint32_t a = from, b = to; gone.insert(std::minmax(a, b)).second;) {
      along.push_back(b);
      if (corner(b)) break;
      const std::uint32_t c = next[b][0] == a ? next[b][1] : next[b][0];
      a = b, b = c;
    }
    if (along.size() < 2) return;
    const bool closed = along.front() == along.back() && !corner(from);
    if (closed && along.size() > kRound) {  // a circle, where it is one
      V mid{}, n{};
      const std::size_t m = along.size() - 1;
      for (std::size_t i = 0; i < m; ++i) mid = add(mid, s.p[along[i]], 1. / double(m));
      for (std::size_t i = 0; i < m; ++i) n = add(n, cross(sub(s.p[along[i]], mid), sub(s.p[along[i + 1]], mid)));
      n = unit(n);
      double low = 1e300, high = 0, off = 0, r = 1e300, wide = 0, up = 0;
      std::vector<V> places;
      bool all = true;
      for (std::size_t i = 0; i < m; ++i) {
        const V d = sub(s.p[along[i]], mid);
        const double h = dot(d, n), q = len(add(d, n, -h));
        low = std::min(low, q), high = std::max(high, q), off = std::max(off, std::abs(h));
      }
      if (high - low < .015 * high && off < .01 * high) {
        for (std::size_t i = 0; i < 16 && all; ++i) {
          const std::uint32_t v = along[i * m / 16];
          if (const auto b = s.put(s.p[v], unit(way[v]))) places.push_back(b->c), r = std::min(r, b->r);
          else all = false;
        }
        for (const V& q : places) {
          const V d = sub(q, mid);
          up += dot(d, n) / double(places.size()), wide += len(add(d, n, -dot(d, n))) / double(places.size());
        }
        for (const V& q : places) all = all && std::abs(len(add(sub(q, mid), n, -dot(sub(q, mid), n))) - wide) < .3 * s.soft + .01 * wide;
        if (all) {
          const V x = unit(add(sub(places[0], mid), n, -dot(sub(places[0], mid), n)));
          circle(out, add(mid, n, up), x, cross(n, x), wide, r);
          return;
        }
      }
    }
    std::vector<double> passed{0};  // until each of its corners
    for (std::size_t i = 0; i + 1 < along.size(); ++i) passed.push_back(passed.back() + len(sub(s.p[along[i + 1]], s.p[along[i]])));
    const double whole = passed.back();
    const int pieces = std::clamp(int(std::ceil(whole / apart)), closed ? 6 : 1, 64);
    struct Stop {
      double want;
      V at;
      std::optional<Skin::Ball> ball;
    };
    const auto stop = [&](double want, bool end) {
      const std::size_t i = std::min<std::size_t>(std::size_t(std::max<std::ptrdiff_t>(std::ranges::lower_bound(passed, want - 1e-6 * whole) - passed.begin(), 1)) - 1, along.size() - 2);
      const V &a = s.p[along[i]], &b = s.p[along[i + 1]];
      const double t = std::clamp((want - passed[i]) / std::max(passed[i + 1] - passed[i], 1e-300), 0., 1.);
      V n = crease[std::minmax(along[i], along[i + 1])];
      if (t > 1 - 1e-6 && i + 2 < along.size()) n = unit(add(n, crease[std::minmax(along[i + 1], along[i + 2])]));
      const V at = add(a, sub(b, a), t);
      return Stop{want, at, !closed && end ? at_corner(want > 0 ? along.back() : along.front()) : s.put(at, n)};
    };
    // Straight from stop to stop, unless the edge goes another way than that: then by where it is furthest off, or what stands for a
    // crooked edge would reach out of the body.
    const std::function<void(const Stop&, const Stop&, int)> join = [&](const Stop& from, const Stop& to, int deep) {
      const V way = sub(to.at, from.at);
      double most = .5 * s.soft, where = 0;
      for (std::size_t i = 0; i < along.size() && deep < 6; ++i) {
        if (passed[i] < from.want + 1e-3 * apart || passed[i] > to.want - 1e-3 * apart) continue;
        const V d = sub(s.p[along[i]], from.at);
        const double off = len(add(d, way, -std::clamp(dot(d, way) / std::max(dot(way, way), 1e-300), 0., 1.)));
        if (off > most) most = off, where = passed[i];
      }
      if (where > 0) {
        const Stop mid = stop(where, false);
        join(from, mid, deep + 1), join(mid, to, deep + 1);
      } else if (from.ball && to.ball) {
        line(out, from.ball->c, to.ball->c, std::min(from.ball->r, to.ball->r), 1e300);
      }
    };
    Stop last = stop(0, true);
    for (int k = 1; k <= pieces; ++k) {
      Stop me = stop(whole * k / pieces, k == pieces);
      join(last, me, 0), last = std::move(me);
    }
  };
  for (const auto& [v, to] : next)
    if (corner(v))
      for (const std::uint32_t u : std::vector(to)) walk(v, u);
  for (const auto& [v, to] : next)
    for (const std::uint32_t u : std::vector(to))
      if (!gone.contains(std::minmax(v, u))) walk(v, u);
}

/// Which of them touch what is flat together, and so share how stiffly they push: as many as lie in one plane, as edges do.
void share_planes(std::vector<Part>& balls, const std::vector<std::pair<V, V>>& where, double off) {
  for (std::size_t i = 0; i < balls.size(); ++i) {
    std::size_t many = 0;
    for (const auto& [at, n] : where) many += dot(n, where[i].second) > .999 && std::abs(dot(sub(at, where[i].first), where[i].second)) < off;
    balls[i].much = float(.5 * std::min(1., 6. / double(many)));
  }
}

/// Balls as large as it holds until none of its rounded skin stands out over them by more than is seen.
void rounded(const Skin& s, const std::vector<double>& bends, std::vector<Part>& out) {
  struct Place {
    V at;
    V n;
    double r, off;
  };
  std::vector<Place> places;
  double spacing = .03 * s.longest, all = 0;
  for (std::size_t f = 0; f < s.faces.size(); ++f)
    if (bends[f] > 0) all += len(cross(sub(s.p[s.faces[f][1]], s.p[s.faces[f][0]]), sub(s.p[s.faces[f][2]], s.p[s.faces[f][0]]))) / 2;
  spacing = std::max(spacing, std::sqrt(all / 6000));
  double due = .5;
  for (std::size_t f = 0; f < s.faces.size(); ++f) {
    if (!(bends[f] > 0)) continue;
    const V &a = s.p[s.faces[f][0]], &b = s.p[s.faces[f][1]], &c = s.p[s.faces[f][2]];
    due += len(cross(sub(b, a), sub(c, a))) / 2 / (spacing * spacing);
    const int n = int(due);
    due -= n;
    for (int k = 0; k < n; ++k) {  // evenly over it
      double u = std::fmod(.5 + .7548776662 * (k + .5 * double(f)), 1.), v = std::fmod(.5 + .5698402910 * (k + .5 * double(f)), 1.);
      if (u + v > 1) u = 1 - u, v = 1 - v;
      const V q = add(add(a, sub(b, a), u), sub(c, a), v);
      places.push_back({q, s.out[f], s.held(q, s.out[f], s.longest), std::max(.15 * s.soft, 2.5 * bends[f])});
    }
  }
  std::ranges::stable_sort(places, [](const Place& a, const Place& b) { return a.r > b.r; });
  std::vector<std::pair<V, double>> kept;
  std::vector<std::pair<V, V>> where;
  const auto over = [](const Part& p, const V& at) {  // how far a place is outside of a part
    double best = 1e300;
    const int n = p.bend > 0 ? 16 : 1;
    for (int k = 0; k <= n; ++k) {
      double t = double(k) / n;
      V c{p.c[0], p.c[1], p.c[2]};
      const V u{p.u[0], p.u[1], p.u[2]}, v{p.v[0], p.v[1], p.v[2]};
      if (p.bend > 0) c = add(add(c, u, std::cos(p.bend * t)), v, std::sin(p.bend * t));
      else if (const double uu = dot(u, u); uu > 0) c = add(c, u, std::clamp(dot(sub(at, c), u) / uu, 0., 1.));
      best = std::min(best, len(sub(at, c)) - p.r);
    }
    return best;
  };
  for (const Place& q : places) {
    if (kept.size() >= 400) break;
    if (q.r < .5 * s.soft) break;  // an edge is near, whose business it is
    if (std::ranges::any_of(kept, [&](const auto& b) { return len(sub(q.at, b.first)) - b.second < q.off; })) continue;
    if (std::ranges::any_of(out, [&](const Part& p) { return over(p, q.at) < q.off; })) continue;
    kept.emplace_back(add(q.at, q.n, -q.r), q.r), where.emplace_back(q.at, q.n);
  }
  std::vector<Part> balls;
  for (const auto& [c, r] : kept) balls.push_back(ball(c, r, .5));
  if (balls.size() == 1 && out.empty()) balls[0].much = 1;
  else share_planes(balls, where, .02 * s.soft);
  out.insert(out.end(), balls.begin(), balls.end());
}

/// The pieces that hang together by no point: a chair's legs and its seat, a hollow thing's outside and its inside. What is inside of any
/// of them is inside, but for hollows, which are pieces that look inward.
struct Pieces {
  struct Piece {
    std::vector<Face> faces;
    std::unique_ptr<gas::SkinFar> far;
    bool hollow = false;
  };
  std::vector<Piece> all;

  Pieces(const std::vector<V>& p, std::span<const V3> points, const std::vector<Face>& faces, std::vector<Face>& closed) {
    std::vector<std::uint32_t> top(p.size());
    std::iota(top.begin(), top.end(), 0u);
    const auto find = [&](std::uint32_t v) {
      while (top[v] != v) v = top[v] = top[top[v]];
      return v;
    };
    for (const Face& f : faces) top[find(f[1])] = find(f[0]), top[find(f[2])] = find(f[0]);
    std::map<std::uint32_t, std::vector<Face>> by;
    for (const Face& f : faces) by[find(f[0])].push_back(f);
    for (auto& [v, q] : by) {
      double volume = 0, skin = 0;
      V open{};
      for (const Face& f : q) {
        const V &a = p[f[0]], n = cross(sub(p[f[1]], a), sub(p[f[2]], a));
        volume += dot(sub(a, p[q[0][0]]), n) / 6, open = add(open, n), skin += len(n);
      }
      if (len(open) > 2e-3 * skin || !(std::abs(volume) > 1e-6 * std::pow(skin / 2, 1.5))) continue;  // a label on it, a sheet: no inside
      closed.insert(closed.end(), q.begin(), q.end());
      all.push_back({std::move(q), nullptr, volume < 0});
    }
    for (Piece& q : all) q.far = std::make_unique<gas::SkinFar>(points, q.faces, false);
  }
  double operator()(const V& at) const {
    double in = 1e300, out = -1e300;
    for (const Piece& q : all) q.hollow ? out = std::max(out, (*q.far)(at)) : in = std::min(in, (*q.far)(at));
    return std::max(in, out);
  }
};

/// A sheet with a back: a slab whose one side it is.
StiffShape backed(const StiffShape& s, double thick) {
  StiffShape out = s;
  out.open = false;
  const std::uint32_t n = std::uint32_t(s.points.size());
  std::vector<V> way(n, V{});
  std::map<std::pair<std::uint32_t, std::uint32_t>, int> edges;
  const auto at = [&](std::uint32_t v) { return V{s.points[v][0], s.points[v][1], s.points[v][2]}; };
  for (const Face& f : s.faces) {
    const V w = cross(sub(at(f[1]), at(f[0])), sub(at(f[2]), at(f[0])));
    for (std::size_t k = 0; k < 3; ++k) way[f[k]] = add(way[f[k]], w), ++edges[{f[k], f[(k + 1) % 3]}];
    out.faces.push_back({f[0] + n, f[2] + n, f[1] + n});
  }
  for (std::uint32_t v = 0; v < n; ++v) out.points.push_back(f3(add(at(v), unit(way[v]), -thick)));
  for (const auto& [e, many] : edges)
    if (!edges.contains({e.second, e.first})) out.faces.push_back({e.second, e.first, e.first + n}), out.faces.push_back({e.second, e.first + n, e.second + n});
  return out;
}

Solid mesh(const StiffShape& shape, double cells, bool weight = false) {
  Solid s;
  s.kind = StiffShape::Kind::Mesh;
  if (shape.points.empty() || shape.faces.empty()) throw std::runtime_error("it has no faces");
  std::vector<V> p;
  for (const V3& q : shape.points) {
    if (!std::isfinite(q[0]) || !std::isfinite(q[1]) || !std::isfinite(q[2])) throw std::runtime_error("one of its points is no place");
    p.push_back({q[0], q[1], q[2]});
  }
  for (const Face& f : shape.faces)
    for (const std::uint32_t v : f)
      if (v >= p.size()) throw std::runtime_error("one of its faces names a point that there is not");
  std::vector<Face> faces;
  Pieces(p, shape.points, shape.faces, faces);
  if (faces.empty() || !weigh(s, p, faces)) throw std::runtime_error("it has no inside: its faces close no space, or look inward");
  if (weight) return s;
  std::vector<V3> own;
  double longest = 0;
  s.low.fill(1e30f), s.high.fill(-1e30f);
  for (V& q : p) {
    const V d = sub(q, s.middle);
    q = {dot(s.axes[0], d), dot(s.axes[1], d), dot(s.axes[2], d)};
    own.push_back(f3(q));
    s.reach = std::max(s.reach, float(len(q)));
    for (std::size_t k = 0; k < 3; ++k) s.low[k] = std::min(s.low[k], own.back()[k]), s.high[k] = std::max(s.high[k], own.back()[k]);
  }
  for (std::size_t k = 0; k < 3; ++k) longest = std::max(longest, double(s.high[k]) - s.low[k]);
  if (!(longest > 0)) throw std::runtime_error("it has no extent");
  std::vector<Face> again;
  const Pieces pieces(p, own, faces, again);
  const std::function<double(const V&)> far = [&](const V& at) { return pieces(at); };
  Skin skin{p, faces, far, longest, {}};
  for (const Face& f : faces) skin.out.push_back(unit(cross(sub(p[f[1]], p[f[0]]), sub(p[f[2]], p[f[0]]))));
  skin.soft = kSoft * longest;
  const double wall = wall_of(skin);
  skin.soft = std::clamp(kOfWall * wall, .1 * skin.soft, skin.soft);
  s.soft = float(skin.soft);
  std::vector<double> bends;
  edges_of(skin, s.parts, bends);
  // Where pieces reach into each other, what lies inside of them touches nothing.
  std::erase_if(s.parts, [&](const Part& q) {
    const auto at = [&](double t) { return add(add({q.c[0], q.c[1], q.c[2]}, {q.u[0], q.u[1], q.u[2]}, q.bend > 0 ? std::cos(q.bend * t) : t), {q.v[0], q.v[1], q.v[2]}, q.bend > 0 ? std::sin(q.bend * t) : 0); };
    return far(at(0)) < -1.5 * q.r && far(at(.5)) < -1.5 * q.r && far(at(1)) < -1.5 * q.r;
  });
  share(s.parts, s.parts.size());
  rounded(skin, bends, s.parts);
  // A wall is seen by the grid where some of its places lie inside of it: they lie closer for a thin one, and one that is thinner still
  // is felt as thick as they show, by a five hundredth of the whole at most.
  cells = std::clamp(2.5 * longest / std::max(wall, 1e-9 * longest), cells, 256.);
  const double grown = std::max(0., .75 * longest / cells - .5 * wall);
  const std::function<double(const V&)> felt = [&](const V& at) { return pieces(at) - grown; };
  s.far = gas::distances_of(felt, {s.low[0], s.low[1], s.low[2]}, {s.high[0], s.high[1], s.high[2]}, float(longest / cells));
  return s;
}

}  // namespace

Solid solid_of(const StiffShape& shape, bool turned_over, bool weight) {
  const auto real = [](double v) {
    if (!(v > 0) || !std::isfinite(v)) throw std::runtime_error("it has no extent");
    return v;
  };
  Solid s;
  switch (shape.kind) {
    case StiffShape::Kind::Ball: s = round_ball(real(shape.size[0])); break;
    case StiffShape::Kind::Can: s = can(real(shape.size[0]), real(shape.size[1])); break;
    case StiffShape::Kind::Rod: s = rod(real(shape.size[0]), real(shape.size[1])); break;
    case StiffShape::Kind::Box: s = box({real(shape.size[0]), real(shape.size[1]), real(shape.size[2])}); break;
    case StiffShape::Kind::Mesh: {
      if (!shape.open) return mesh(shape, shape.cells ? shape.cells : 64, weight);
      for (const Face& f : shape.faces)
        for (const std::uint32_t v : f)
          if (v >= shape.points.size()) throw std::runtime_error("one of its faces names a point that there is not");
      V low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
      for (const V3& q : shape.points)
        for (std::size_t k = 0; k < 3; ++k) low[k] = std::min(low[k], double(q[k])), high[k] = std::max(high[k], double(q[k]));
      StiffShape sheet = shape;
      if (turned_over)
        for (Face& f : sheet.faces) std::swap(f[1], f[2]);
      Solid q = mesh(backed(sheet, shape.back > 0 ? double(shape.back) : .015 * std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]})), 256);
      q.volume = 0;  // nobody weighs it
      return q;
    }
  }
  s.axes = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
  return s;
}

}  // namespace palladion::sim::stiff
