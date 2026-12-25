#include "palladion/render/cuts/faces.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <unordered_map>

#include "mosaic.h"

namespace palladion::render::cuts {
namespace {

using U = std::uint32_t;
using Shape = schema::CutterShape;
constexpr double kPi = std::numbers::pi;
constexpr std::int64_t kGrid = std::int64_t{1} << 24;  // whole numbers from a chart's middle to its border
constexpr double kLoose = 1e-6;  // of where a corner is: more than meshes of single numbers are off by
constexpr U next(U k) { return k == 2 ? 0 : k + 1; }

Vec3 minus(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 along(const Vec3& a, const Vec3& b, double t) { return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t}; }
double dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 cross(const Vec3& a, const Vec3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

// ---------------------------------------------------------------- outlines on a surface

/// A step of an outline, with the body to its left as seen from inside the cutter.
struct Step {
  Vec3 from, to;
};

/// The convex shape without end whose surface an outline lies on: what is inside a plane, a ball, or a cylinder without ends.
struct Bound {
  enum class Kind : std::uint8_t { Plane, Ball, Cylinder } kind = Kind::Plane;
  Vec3 normal{0, 0, 1};  // of a plane: inside is normal . p > away
  double away = 0;
  double rim = 0.02;

  double height(const Vec3& p) const { return dot(normal, p) - away; }
  /// Below 0 inside, of what is round.
  double beyond(const Vec3& p) const { return p[0] * p[0] + p[1] * p[1] + (kind == Kind::Ball ? p[2] * p[2] : 0) - 0.25; }
};

struct Corner {
  Vec3 at;
  double value = 0;  // height, or beyond
  bool in = false;
};

struct Crossing {
  Vec3 at;
  bool enters = false;
};

/// Where the way between two corners crosses the bound, from the first to the second; `swapped`: the other way about, so
/// that the two triangles at an edge find the same numbers.
U crossings(const Bound& b, const Corner& a, const Corner& c, bool swapped, Crossing (&out)[2]) {
  const Corner &p = swapped ? c : a, &q = swapped ? a : c;
  if (b.kind == Bound::Kind::Plane) {
    if (p.in == q.in) return 0;
    out[0] = {along(p.at, q.at, std::clamp(p.value / (p.value - q.value), 0., 1.)), c.in};
    return 1;
  }
  if (p.in && q.in) return 0;
  const Vec3 way = minus(q.at, p.at);
  const bool ball = b.kind == Bound::Kind::Ball;
  const double aa = way[0] * way[0] + way[1] * way[1] + (ball ? way[2] * way[2] : 0);
  const double bb = way[0] * p.at[0] + way[1] * p.at[1] + (ball ? way[2] * p.at[2] : 0);
  if (!(aa > 0)) return 0;
  // Its square's distance from the middle at the nearest place, from what is across, which keeps its digits.
  double off = 0;
  if (ball) {
    const Vec3 x = cross(p.at, way);
    off = dot(x, x) / aa;
  } else {
    const double x = p.at[0] * way[1] - p.at[1] * way[0];
    off = x * x / aa;
  }
  const double middle = -bb / aa, half = std::sqrt(std::max(0.25 - off, 0.) / aa);
  if (p.in != q.in) {
    out[0] = {along(p.at, q.at, std::clamp(p.in ? middle + half : middle - half, 0., 1.)), c.in};
    return 1;
  }
  // Both ends lie outside, or on it, so that what is inside lies wholly between them or not at all.
  if (!(half > 0) || !(middle > 0) || !(middle < 1)) return 0;
  out[0] = {along(p.at, q.at, std::max(middle - half, 0.)), true}, out[1] = {along(p.at, q.at, std::min(middle + half, 1.)), false};
  if (swapped) {
    std::swap(out[0], out[1]);
    out[0].enters = true, out[1].enters = false;
  }
  return 2;
}

/// Whether `p`, in the triangle's plane, lies in the triangle.
bool within(const Corner (&t)[3], const Vec3& n, const Vec3& p) {
  for (U k = 0; k < 3; ++k)
    if (dot(cross(minus(t[next(k)].at, t[k].at), minus(p, t[k].at)), n) < 0) return false;
  return true;
}

/// The way along the bound's surface, in the triangle's plane and with what is inside to its left, from one place on it to
/// another; all the way round where they are none.
template <class Emit>
void arc(const Bound& b, const Corner (&t)[3], const Vec3& n, const Vec3* from, const Vec3* to, Emit&& emit) {
  if (b.kind == Bound::Kind::Plane) return emit(*from, *to);
  const double nn = dot(n, n);
  Vec3 middle, u, v;
  double finer = 1;
  if (b.kind == Bound::Kind::Ball) {
    const double d = dot(n, t[0].at) / nn;
    middle = {n[0] * d, n[1] * d, n[2] * d};
    const double r = std::sqrt(std::max(0.25 - dot(middle, middle), 0.));
    if (!(r > 0)) {
      if (from) emit(*from, *to);
      return;
    }
    u = from ? minus(*from, middle) : cross(n, std::abs(n[0]) * 2 < std::sqrt(nn) ? Vec3{1, 0, 0} : Vec3{0, 1, 0});
    const double by = r / std::sqrt(dot(u, u));
    u = {u[0] * by, u[1] * by, u[2] * by};
    v = cross(n, u);
    const double l = 1 / std::sqrt(nn);
    v = {v[0] * l, v[1] * l, v[2] * l};
    finer = std::sqrt(0.5 / r);
  } else {
    // An ellipse: over the angle a about the axis its height is what the plane says.
    if (!(std::abs(n[2]) > 1e-12 * std::sqrt(nn))) {
      if (from) emit(*from, *to);
      return;
    }
    const auto lifted = [&](double x, double y) { return Vec3{x, y, -(n[0] * x + n[1] * y) / n[2]}; };
    middle = {0, 0, dot(n, t[0].at) / n[2]};
    const double a = from ? std::atan2((*from)[1], (*from)[0]) : 0, s = n[2] > 0 ? 1 : -1;
    u = lifted(0.5 * std::cos(a), 0.5 * std::sin(a)), v = lifted(-0.5 * s * std::sin(a), 0.5 * s * std::cos(a));
    finer = 1 / std::sqrt(std::max(1., std::sqrt(n[0] * n[0] + n[1] * n[1]) / std::abs(n[2])));
  }
  const auto at = [&](double a) {
    const double c = std::cos(a), s = std::sin(a);
    return Vec3{middle[0] + u[0] * c + v[0] * s, middle[1] + u[1] * c + v[1] * s, middle[2] + u[2] * c + v[2] * s};
  };
  double sweep = 2 * kPi;
  if (from) {
    const Vec3 d = minus(*to, middle);
    if (b.kind == Bound::Kind::Ball) sweep = std::atan2(dot(d, v), dot(d, u));
    else {  // on the round, whatever the lift
      const double x = u[0] * d[0] + u[1] * d[1], y = v[0] * d[0] + v[1] * d[1];
      sweep = std::atan2(y, x);
    }
    if (sweep < 0) sweep += 2 * kPi;
    // As short as rounding, it may have come out as all the way round.
    if (sweep > 2 * kPi - 1e-4 && !within(t, n, at(kPi))) sweep = 0;
  }
  const double step = std::clamp(b.rim * finer, 1e-4, 0.5);
  const U pieces = std::max(1u, U(std::ceil(sweep / step - 1e-9)));
  const Vec3 first = from ? *from : at(0);
  Vec3 last = first;
  for (U k = 1; k <= pieces; ++k) {
    const Vec3 p = k < pieces ? at(sweep * k / pieces) : to ? *to : first;
    emit(last, p);
    last = p;
  }
}

/// Whether all of a box, or none of it, is inside: then nothing in it crosses.
bool apart(const Bound& b, const Solid::Group& g, const Affine& m, double loose) {
  // The box in the cutter's space, as its middle and three half sides.
  const Vec3 c = mapped(m, {(double(g.lo[0]) + g.hi[0]) / 2, (double(g.lo[1]) + g.hi[1]) / 2, (double(g.lo[2]) + g.hi[2]) / 2});
  Vec3 h[3];
  for (int k = 0; k < 3; ++k) {
    const double by = (double(g.hi[k]) - g.lo[k]) / 2;
    h[k] = {m[3 * k] * by, m[3 * k + 1] * by, m[3 * k + 2] * by};
  }
  if (b.kind == Bound::Kind::Plane) {
    double r = loose;
    for (const Vec3& v : h) r += std::abs(dot(b.normal, v));
    return std::abs(b.height(c)) > r;
  }
  const bool ball = b.kind == Bound::Kind::Ball;
  double r = loose;
  for (const Vec3& v : h) r += std::sqrt(v[0] * v[0] + v[1] * v[1] + (ball ? v[2] * v[2] : 0));
  const double d = std::sqrt(c[0] * c[0] + c[1] * c[1] + (ball ? c[2] * c[2] : 0));
  return d - r > 0.5 || d + r < 0.5;
}

/// The outlines that a solid leaves on a bound. Of a plane, `reaches` tells the plane's own points from the inside (as its
/// outlines just before it) or not (just past it); `touches` becomes true where a corner lies on it.
template <class Emit>
void outlines(const Solid& s, const Affine& m, const Bound& b, bool reaches, bool* touches, Emit&& emit) {
  const bool mirrors = determinant(m) < 0, flat = b.kind == Bound::Kind::Plane;
  // What rounding of the places leaves, by where a corner lies in its own space: nearer than that it lies on a plane, for all
  // triangles that have it.
  const auto loose_at = [&](double x, double y, double z) {
    double most = std::abs(b.away);
    for (int r = 0; r < 3; ++r)
      if (b.normal[r] != 0) most += std::abs(m[9 + r]) + std::abs(m[r]) * x + std::abs(m[3 + r]) * y + std::abs(m[6 + r]) * z;
    return kLoose * most;
  };
  for (const Solid::Group& g : s.groups()) {
    const auto far = [&](int k) { return std::max(std::abs(double(g.lo[k])), std::abs(double(g.hi[k]))); };
    const double loose = flat ? loose_at(far(0), far(1), far(2)) : 0;
    if (apart(b, g, m, loose)) continue;
    for (const Solid::Triangle& tri : s.triangles().subspan(g.begin, g.end - g.begin)) {
      U id[3] = {tri.corners[0], tri.corners[1], tri.corners[2]};
      if (mirrors) std::swap(id[1], id[2]);
      Corner t[3];
      for (U k = 0; k < 3; ++k) {
        t[k].at = mapped(m, s.point(id[k]));
        if (flat) {
          const Vec3 own = s.point(id[k]);
          double h = b.height(t[k].at);
          if (std::abs(h) <= loose_at(std::abs(own[0]), std::abs(own[1]), std::abs(own[2]))) {
            h = 0;
            if (touches) *touches = true;
          }
          t[k].value = h, t[k].in = h > 0 || (reaches && h == 0);
        } else {
          t[k].value = b.beyond(t[k].at), t[k].in = t[k].value < 0;
        }
      }
      if (t[0].in == t[1].in && t[1].in == t[2].in && (flat || t[0].in)) continue;
      Crossing all[6];
      U n = 0;
      for (U k = 0; k < 3; ++k) {
        Crossing c[2];
        const U found = crossings(b, t[k], t[next(k)], s.before(id[next(k)], id[k]), c);
        for (U j = 0; j < found; ++j) all[n++] = c[j];
      }
      const Vec3 up = flat ? Vec3{} : cross(minus(t[1].at, t[0].at), minus(t[2].at, t[0].at));
      if (!flat && !(dot(up, up) > 0)) {  // no area, but its two neighbours meet along it
        for (U k = 0; k < n; ++k)
          if (!all[k].enters) emit(all[k].at, all[(k + 1) % n].at);
        continue;
      }
      if (n) {
        for (U k = 0; k < n; ++k)
          if (!all[k].enters) arc(b, t, up, &all[k].at, &all[(k + 1) % n].at, emit);
      } else if (!flat) {  // it goes round inside the triangle, or nowhere
        const double nn = dot(up, up);
        Vec3 middle;
        if (b.kind == Bound::Kind::Ball) {
          const double d = dot(up, t[0].at) / nn;
          middle = {up[0] * d, up[1] * d, up[2] * d};
          if (!(dot(middle, middle) < 0.25)) continue;
        } else {
          if (!(std::abs(up[2]) > 1e-12 * std::sqrt(nn))) continue;
          middle = {0, 0, dot(up, t[0].at) / up[2]};
        }
        if (within(t, up, middle)) arc(b, t, up, nullptr, nullptr, emit);
      }
    }
  }
}

/// Closes what is open of the outlines of a body: from where one ends straight to the nearest place where one begins.
void close(std::vector<Step>& steps) {
  std::map<Vec3, int> at;
  for (const Step& s : steps) --at[s.from], ++at[s.to];
  std::vector<Vec3> ends, begins;
  for (const auto& [p, by] : at)
    for (int k = 0; k < std::abs(by); ++k) (by > 0 ? ends : begins).push_back(p);
  for (const Vec3& e : ends) {
    if (begins.empty()) return;
    const auto far = [&](const Vec3& b) { return dot(minus(b, e), minus(b, e)); };
    // Of a mesh that is torn all over any will do.
    const auto near = begins.size() > 4096 ? std::prev(begins.end()) : std::ranges::min_element(begins, {}, far);
    steps.push_back({e, *near});
    *near = begins.back(), begins.pop_back();
  }
}

/// How often a solid winds around a place in its own space.
int winding(const Solid& s, const Vec3& q) {
  int out = 0;
  for (const Solid::Group& g : s.groups()) {
    if (q[1] < g.lo[1] || q[1] > g.hi[1] || q[2] < g.lo[2] || q[2] > g.hi[2] || q[0] > g.hi[0]) continue;
    for (const Solid::Triangle& t : s.triangles().subspan(g.begin, g.end - g.begin)) {
      Vec3 p[3];
      for (U k = 0; k < 3; ++k) p[k] = minus(s.point(t.corners[k]), q);
      // On which side of each edge the way along x goes; one through the edge itself is put to one side for both its triangles.
      double w[3];
      bool left[3];
      for (U k = 0; k < 3; ++k) {
        const bool swap = s.before(t.corners[next(k)], t.corners[k]);
        const Vec3 &a = swap ? p[next(k)] : p[k], &b = swap ? p[k] : p[next(k)];
        const double d = a[1] * b[2] - a[2] * b[1];
        left[k] = (d > 0) != swap, w[k] = swap ? -d : d;
      }
      if (left[0] != left[1] || left[1] != left[2]) continue;
      const double sum = w[0] + w[1] + w[2];
      if (sum == 0) continue;
      const double x = (p[2][0] * w[0] + p[0][0] * w[1] + p[1][0] * w[2]) / sum;
      if (x > 0) out += left[0] ? 1 : -1;
    }
  }
  return out;
}

// ---------------------------------------------------------------- charts

/// A flat piece of a cutter's surface: the square of half side 1 about its middle, seen from inside the cutter. A place has
/// three numbers there, x and y for each z; one with |x| or |y| over z lies outside.
struct Chart {
  enum class Kind : std::uint8_t { Plane, Ball, Side } kind = Kind::Plane;
  int u = 0, v = 1, w = 2;   // which of the cutter's axes are across, up, and through it
  double sign = 1;           // of a plane at sign / 2 along w, or of a ball's face
  double level = 0;          // where the plane is
  double scale = 1, cu = 0, cv = 0;  // a plane's: units from its middle to its border, and its middle
  double turn = 0;           // of a cylinder's side: the angle at its middle

  Vec3 seen(const Vec3& p) const {
    switch (kind) {
      case Kind::Plane: return {(p[u] - cu) / scale, (p[v] - cv) / scale, 1};
      case Kind::Ball: return {p[u], p[v], sign * p[w]};
      default: return {2 * p[2], std::remainder(std::atan2(p[1], p[0]) - turn, 2 * kPi) * (4 / kPi), 1};
    }
  }
  /// A place of the chart, x and y, on the surface; and the way into the cutter there.
  std::pair<Vec3, Vec3> point(double x, double y) const {
    Vec3 p{}, n{};
    if (kind == Kind::Side) {
      const double a = turn + y * (kPi / 4);
      n = {-std::cos(a), -std::sin(a), 0};
      return {{-n[0] / 2, -n[1] / 2, x / 2}, n};
    }
    if (kind == Kind::Plane) {
      p[u] = cu + x * scale, p[v] = cv + y * scale, p[w] = level;
      n[w] = level != 0 ? -sign : 1;
      return {p, n};
    }
    const double r = 1 / std::sqrt(x * x + y * y + 1);
    n[u] = -x * r, n[v] = -y * r, n[w] = -sign * r;
    return {{-n[0] / 2, -n[1] / 2, -n[2] / 2}, n};
  }
};

/// The plane, or face, across `w` at its side `sign`: x across y is the way into the cutter.
Chart across(Chart::Kind kind, int w, double sign) {
  Chart c;
  c.kind = kind, c.w = w, c.sign = sign;
  c.u = (w + 1) % 3, c.v = (w + 2) % 3;
  if (sign > 0) std::swap(c.u, c.v);
  if (kind == Chart::Kind::Plane) c.level = sign / 2, c.scale = 0.5;
  return c;
}

/// What a chart gets drawn into it.
class Sheet {
 public:
  explicit Sheet(const Chart& chart) : chart_(chart) {}

  void step(U label, const Vec3& from, const Vec3& to) {
    Vec3 a = chart_.seen(from), b = chart_.seen(to);
    if (chart_.kind == Chart::Kind::Side && std::abs(a[1] - b[1]) > 4) {
      // Over the back of the cylinder, where the chart is cut open: to the cut, by the end where nothing is, and on.
      const double end = a[1] > 0 ? 4 : -4, t = (end - a[1]) / (b[1] + 2 * end - a[1]);
      const Vec3 p{a[0] + (b[0] - a[0]) * t, end, 1}, q{p[0], -end, 1};
      piece(label, a, p);
      const std::int64_t s0 = border(p), s1 = border(q);
      std::int64_t by = s1 - s0;
      if (end > 0 && by < 0) by += kRound;
      if (end < 0 && by > 0) by -= kRound;
      round(label, s0, by);
      piece(label, q, b);
      return;
    }
    piece(label, a, b);
  }
  void around(U label, int count) { all_round_[label] += count; }
  /// Of a ball: the place behind the chart that decides how often an outline goes round it, a little beside the far pole,
  /// where outlines of bodies that lie straight in the cutter don't pass.
  Vec3 behind() const {
    Vec3 p{};
    p[chart_.u] = kBehind[0], p[chart_.v] = kBehind[1], p[chart_.w] = -chart_.sign;
    const double by = 0.5 / std::sqrt(dot(p, p));
    return {p[0] * by, p[1] * by, p[2] * by};
  }
  void lattice(U n) { lattice_ = n; }  // so many cells across, on its border first

  /// The triangulation, with each triangle's labels. `domain` is 1 inside the square.
  Mosaic done(U domain) {
    std::vector<std::pair<std::int64_t, std::pair<U, int>>> events;
    for (const auto& [label, at] : rounds_)
      for (const auto& [s, by] : at)
        if (by) events.push_back({s, {label, by}});
    all_round_[domain] += 1;
    std::ranges::sort(events);
    std::vector<std::int64_t> stops{0, 2 * kGrid, 4 * kGrid, 6 * kGrid};
    for (U k = 1; k < lattice_; ++k)
      for (std::int64_t side = 0; side < 4; ++side) stops.push_back(side * 2 * kGrid + tick(k));
    for (const auto& e : events) stops.push_back(e.first);
    std::ranges::sort(stops);
    stops.erase(std::unique(stops.begin(), stops.end()), stops.end());

    const auto first = points_.size();
    for (const std::int64_t s : stops) points_.push_back(corner(s));
    Mosaic m;
    const std::vector<U> at = m.add(points_);
    for (std::size_t i = 0; i < steps_.size(); ++i) m.edge(at[2 * i], at[2 * i + 1], {steps_[i], 1});
    std::map<U, int> now(all_round_.begin(), all_round_.end());
    std::size_t e = 0;
    for (std::size_t i = 0; i < stops.size(); ++i) {
      for (; e < events.size() && events[e].first == stops[i]; ++e) now[events[e].second.first] += events[e].second.second;
      for (const auto& [label, by] : now)
        if (by) m.edge(at[first + i], at[first + (i + 1) % stops.size()], {label, by});
    }
    m.label({});
    return m;
  }
  std::int64_t tick(U k) const { return std::llround(2. * double(kGrid) * k / lattice_); }
  const Chart& chart() const { return chart_; }

 private:
  static constexpr double kBehind[2] = {0.0137196, 0.0071153};
  static constexpr std::int64_t kRound = 8 * kGrid;  // the border's length, from the lower left corner counterclockwise

  static Point grid(double x, double y) {
    return {std::clamp<std::int64_t>(std::llround(x * double(kGrid)), -kGrid, kGrid), std::clamp<std::int64_t>(std::llround(y * double(kGrid)), -kGrid, kGrid)};
  }
  static std::int64_t border(Point p) {
    if (p.y == -kGrid && p.x < kGrid) return p.x + kGrid;
    if (p.x == kGrid && p.y < kGrid) return 3 * kGrid + p.y;
    if (p.y == kGrid && p.x > -kGrid) return 5 * kGrid - p.x;
    return 7 * kGrid - p.y;
  }
  static Point corner(std::int64_t s) {
    const std::int64_t side = s / (2 * kGrid), t = s % (2 * kGrid) - kGrid;
    return side == 0 ? Point{t, -kGrid} : side == 1 ? Point{kGrid, t} : side == 2 ? Point{-t, kGrid} : Point{-kGrid, -t};
  }
  /// Of a place outside, the border's in the same direction from the middle.
  static std::int64_t border(const Vec3& h) {
    const double by = std::max(std::abs(h[0]), std::abs(h[1]));
    if (!(by > 0)) return 0;
    Point p = grid(h[0] / by, h[1] / by);
    (std::abs(h[0]) >= std::abs(h[1]) ? p.x : p.y) = (std::abs(h[0]) >= std::abs(h[1]) ? h[0] : h[1]) > 0 ? kGrid : -kGrid;
    return border(p);
  }
  /// Along the border from s on, `by` counterclockwise.
  void round(U label, std::int64_t s, std::int64_t by) {
    if (!by) return;
    auto& at = rounds_[label];
    std::int64_t end = s + by;
    const int turned = end >= kRound ? 1 : end < 0 ? -1 : 0;
    end -= turned * kRound;
    at[s] += 1, at[end] -= 1;
    all_round_[label] += turned;
  }
  /// A place as seen from behind(): of a ball's farther half, so that no direction is asked for at the pole.
  Vec3 beheld(const Vec3& h) const {
    if (chart_.kind != Chart::Kind::Ball || !(h[2] < 0)) return h;
    return {h[0] + kBehind[0] * h[2], h[1] + kBehind[1] * h[2], h[2]};
  }
  void outside(U label, const Vec3& from, const Vec3& to) {
    if (chart_.kind == Chart::Kind::Ball && (from[2] < 0) != (to[2] < 0)) {
      Vec3 m = along(from, to, from[2] / (from[2] - to[2]));
      m[2] = 0;
      const Vec3 a = beheld(from), b = beheld(to);
      outside(label, border(a), a, border(m), m), outside(label, border(m), m, border(b), b);
      return;
    }
    const Vec3 a = beheld(from), b = beheld(to);
    outside(label, border(a), a, border(b), b);
  }
  void outside(U label, std::int64_t s0, const Vec3& a, std::int64_t s1, const Vec3& b) {
    std::int64_t by = s1 - s0;
    const double way = a[0] * b[1] - a[1] * b[0];
    if (way > 0 && by < 0) by += kRound;
    if (way < 0 && by > 0) by -= kRound;
    if (std::abs(by) > 6 * kGrid) by += by > 0 ? -kRound : kRound;  // rounded past where it began
    round(label, s0, by);
  }
  void piece(U label, const Vec3& a, const Vec3& b) {
    double t0 = 0, t1 = 1;
    int at0 = -1, at1 = -1;
    for (int k = 0; k < 4 && t0 <= t1; ++k) {
      const double s = k & 1 ? 1 : -1;
      const double da = a[2] + s * a[k >> 1], db = b[2] + s * b[k >> 1];
      if (da < 0 && db < 0) t0 = 2;
      else if (da < 0) {
        if (const double t = da / (da - db); t > t0) t0 = t, at0 = k;
      } else if (db < 0) {
        if (const double t = da / (da - db); t < t1) t1 = t, at1 = k;
      }
    }
    if (!(t0 < t1)) return outside(label, a, b);
    const auto place = [&](double t, int side) {
      const Vec3 h = along(a, b, t);
      Point p = grid(h[0] / h[2], h[1] / h[2]);
      if (side >= 0) (side >> 1 ? p.y : p.x) = side & 1 ? -kGrid : kGrid;
      return p;
    };
    const Point p = place(t0, at0), q = place(t1, at1);
    if (at0 >= 0) outside(label, a, {double(p.x), double(p.y), double(kGrid)});
    if (p != q) steps_.push_back(label), points_.push_back(p), points_.push_back(q);
    if (at1 >= 0) outside(label, {double(q.x), double(q.y), double(kGrid)}, b);
  }

  Chart chart_;
  std::vector<U> steps_;       // the label of each inside, whose two points follow one another in
  std::vector<Point> points_;
  std::map<U, std::unordered_map<std::int64_t, int>> rounds_;
  std::map<U, int> all_round_;
  U lattice_ = 0;
};

// ---------------------------------------------------------------- where charts meet

/// The lines that two charts of a cutter share: twelve edges of a cube, a box's or the one about a ball, or a cylinder's two
/// end circles (0, 1) and the four lines its side is cut along (2 to 5). Each chart puts its own points on such a line, so
/// their triangles would share neither edges nor, by rounding, places. `join` puts near ones at one place and all of them into
/// the triangles of both sides.
class Seams {
 public:
  static constexpr int kNone = -1;
  /// A place on the lines in whole numbers: a cube's three; or eighths of a turn from the first cut, and the height.
  using Place = std::array<std::int64_t, 3>;
  struct Triangle {
    std::array<U, 3> v;
    std::array<std::int8_t, 3> line;  // that the edge from v[k] to the next lies on
  };

  Seams(Shape shape, double rim) : cube_(shape != Shape::Cylinder), ball_(shape == Shape::Ball) {
    // A cylinder's outlines are chords on its side and cross the circle where its ends' do but for a chord's height.
    if (!cube_) near_ = std::max<std::int64_t>(kNear, std::llround(std::min(rim, 0.5) * std::min(rim, 0.5) / kPi * double(kGrid)));
  }

  /// The line that a chart's border at `side` (0 and 1 at x = -1 and 1, 2 and 3 at y) is.
  int line(const Chart& c, int side) const {
    if (cube_) return cube_line(c.w, c.sign > 0, side < 2 ? c.u : c.v, side & 1);
    if (c.kind == Chart::Kind::Plane) return c.sign > 0;
    return side < 2 ? side : 2 + (turns(c) + (side & 1)) % 4;
  }
  Place place(const Chart& c, Point p) const {
    Place out{};
    if (cube_) {
      out[c.u] = p.x, out[c.v] = p.y, out[c.w] = c.sign > 0 ? kGrid : -kGrid;
    } else if (c.kind == Chart::Kind::Side) {
      out = {(turns(c) * 2 * kGrid + kGrid + p.y) % kTurn, p.x, 0};
    } else {
      const Vec3 at = c.point(double(p.x) / double(kGrid), double(p.y) / double(kGrid)).first;
      const auto s = std::llround((std::atan2(at[1], at[0]) + kPi / 4) * (4 / kPi) * double(kGrid));
      out = {(s + kTurn) % kTurn, c.sign > 0 ? kGrid : -kGrid, 0};
    }
    return out;
  }
  Vec3 point(const Place& at) const {
    const auto n = [&](int k) { return double(at[k]) / double(kGrid); };
    if (!cube_) {
      const double a = (n(0) - 1) * (kPi / 4);
      return {std::cos(a) / 2, std::sin(a) / 2, n(1) / 2};
    }
    const Vec3 p{n(0), n(1), n(2)};
    const double by = ball_ ? 0.5 / std::sqrt(dot(p, p)) : 0.5;
    return {p[0] * by, p[1] * by, p[2] * by};
  }

  void put(int line, const Place& at) { lines_[line].push_back({at[along(line)], 0}); }
  void settle() {
    for (int line = 0; line < 12; ++line) {
      auto& all = lines_[line];
      if (all.empty()) continue;
      const std::int64_t near = !cube_ && line < 2 ? near_ : kNear;
      // Where other lines meet it stays.
      std::vector<std::int64_t> ends;
      if (!cube_ && line < 2) ends = {0, 2 * kGrid, 4 * kGrid, 6 * kGrid, kTurn};
      else ends = {-kGrid, kGrid};
      std::ranges::sort(all);
      std::int64_t last = 0;
      bool any = false;
      for (Put& p : all) {
        const auto end = std::ranges::find_if(ends, [&](std::int64_t e) { return std::abs(e - p.from) <= near; });
        if (end != ends.end()) p.to = *end == kTurn ? 0 : *end;
        else if (any && p.from - last <= near) p.to = last;
        else p.to = last = p.from, any = true;
      }
      auto& used = used_[line];
      for (const Put& p : all) used.push_back(p.to);
      std::ranges::sort(used);
      used.erase(std::unique(used.begin(), used.end()), used.end());
    }
  }
  Place settled(int line, Place at) const {
    const auto& all = lines_[line];
    at[along(line)] = std::ranges::lower_bound(all, Put{at[along(line)], std::numeric_limits<std::int64_t>::min()})->to;
    return at;
  }
  /// The places between two settled ones of a line, in order.
  void between(int line, const Place& from, const Place& to, std::vector<Place>& out) const {
    out.clear();
    const auto& used = used_[line];
    const std::int64_t a = from[along(line)];
    std::int64_t by = to[along(line)] - a;
    const bool closed = !cube_ && line < 2;
    if (closed && std::abs(by) > kTurn / 2) by += by > 0 ? -kTurn : kTurn;
    const std::int64_t lo = std::min(a, a + by), hi = std::max(a, a + by);
    for (const std::int64_t round : {-kTurn, std::int64_t{0}, kTurn}) {
      if (round && !closed) continue;
      for (auto it = std::ranges::upper_bound(used, lo - round); it != used.end() && *it < hi - round; ++it) {
        Place p = from;
        p[along(line)] = *it;
        out.push_back(p);
      }
    }
    if (by < 0) std::ranges::reverse(out);
  }

 private:
  static constexpr std::int64_t kTurn = 8 * kGrid, kNear = 16;
  struct Put {
    std::int64_t from, to;
    auto operator<=>(const Put&) const = default;
  };
  static int turns(const Chart& c) { return int(std::lround(c.turn / (kPi / 2))); }
  static int cube_line(int a, bool pa, int b, bool pb) {
    if (a > b) std::swap(a, b), std::swap(pa, pb);
    return 4 * (3 - a - b) + 2 * pa + pb;
  }
  /// The number that tells where along a line a place is.
  int along(int line) const { return cube_ ? line / 4 : line < 2 ? 0 : 1; }

  bool cube_, ball_;
  std::int64_t near_ = kNear;
  std::array<std::vector<Put>, 12> lines_;
  std::array<std::vector<std::int64_t>, 12> used_;
};

/// A cutter's body, to be taken away from another's surface.
struct Taken {
  const Solid* solid;
  Affine to_cutter;
};
const Solid& unit(Shape shape) {
  const auto turned = [](U n, bool ball) {
    std::vector<float> p;
    std::vector<U> t;
    const U rows = ball ? n / 2 : 2;  // between two poles
    p.insert(p.end(), {0, 0, -0.5f});
    for (U r = ball ? 1 : 0; r < rows; ++r)
      for (U k = 0; k < n; ++k) {
        const double a = 2 * kPi * k / n, b = ball ? kPi * r / rows : kPi / 2, z = ball ? -std::cos(b) / 2 : double(r) - 0.5;
        p.insert(p.end(), {float(std::sin(b) * std::cos(a) / 2), float(std::sin(b) * std::sin(a) / 2), float(z)});
      }
    const U rings = (U(p.size()) / 3 - 1) / n, top = U(p.size()) / 3;
    p.insert(p.end(), {0, 0, 0.5f});
    for (U k = 0; k < n; ++k) {
      const U l = (k + 1) % n;
      t.insert(t.end(), {0, 1 + l, 1 + k, top, 1 + (rings - 1) * n + k, 1 + (rings - 1) * n + l});
      for (U r = 0; r + 1 < rings; ++r) {
        const U a = 1 + r * n + k, b = 1 + r * n + l;
        t.insert(t.end(), {a, b, b + n, a, b + n, a + n});
      }
    }
    return Solid(p, t);
  };
  static const auto box = [](float z0, float z1, float side) {
    std::vector<float> p;
    for (int k = 0; k < 8; ++k) p.insert(p.end(), {k & 1 ? side : -side, k & 2 ? side : -side, k & 4 ? z1 : z0});
    const std::vector<U> t{0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
    return Solid(p, t);
  };
  switch (shape) {
    case Shape::HalfSpace: {
      static const Solid s = box(0, 1, 1);
      return s;
    }
    case Shape::Box: {
      static const Solid s = box(-0.5f, 0.5f, 0.5f);
      return s;
    }
    case Shape::Ball: {
      static const Solid s = turned(256, true);
      return s;
    }
    default: {
      static const Solid s = turned(256, false);
      return s;
    }
  }
}

}  // namespace

// ---------------------------------------------------------------- places

Vec3 mapped(const Affine& m, const Vec3& p) {
  Vec3 o;
  for (int r = 0; r < 3; ++r) o[r] = m[r] * p[0] + m[3 + r] * p[1] + m[6 + r] * p[2] + m[9 + r];
  return o;
}
Affine after(const Affine& a, const Affine& b) {
  Affine o;
  for (int c = 0; c < 4; ++c)
    for (int r = 0; r < 3; ++r) o[3 * c + r] = a[r] * b[3 * c] + a[3 + r] * b[3 * c + 1] + a[6 + r] * b[3 * c + 2] + (c == 3 ? a[9 + r] : 0);
  return o;
}
double determinant(const Affine& m) { return dot(cross({m[0], m[1], m[2]}, {m[3], m[4], m[5]}), {m[6], m[7], m[8]}); }
Affine inverse(const Affine& m) {
  const Vec3 x{m[0], m[1], m[2]}, y{m[3], m[4], m[5]}, z{m[6], m[7], m[8]};
  const Vec3 rows[3] = {cross(y, z), cross(z, x), cross(x, y)};
  const double by = 1 / dot(rows[0], x);
  Affine o;
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) o[3 * c + r] = rows[r][c] * by;
    o[9 + r] = -(rows[r][0] * m[9] + rows[r][1] * m[10] + rows[r][2] * m[11]) * by;
  }
  return o;
}

bool inside(Shape shape, const Vec3& p) {
  switch (shape) {
    case Shape::HalfSpace: return p[2] > 0;
    case Shape::Box: return std::max({std::abs(p[0]), std::abs(p[1]), std::abs(p[2])}) < 0.5;
    case Shape::Ball: return dot(p, p) < 0.25;
    default: return p[0] * p[0] + p[1] * p[1] < 0.25 && std::abs(p[2]) < 0.5;
  }
}

Solid::Solid(std::span<const float> positions, std::span<const U> triangles) : points_(positions.begin(), positions.end()) {
  const std::size_t count = triangles.size() / 3;
  std::array<float, 3> lo, hi;
  lo.fill(std::numeric_limits<float>::max()), hi.fill(std::numeric_limits<float>::lowest());
  for (std::size_t i = 0; i < points_.size(); ++i) lo[i % 3] = std::min(lo[i % 3], points_[i]), hi[i % 3] = std::max(hi[i % 3], points_[i]);
  std::vector<std::pair<U, U>> order(count);
  for (U t = 0; t < count; ++t) {
    U code = 0;
    for (int k = 0; k < 3; ++k) {
      const float middle = (points_[3 * triangles[3 * t] + k] + points_[3 * triangles[3 * t + 1] + k] + points_[3 * triangles[3 * t + 2] + k]) / 3;
      U x = hi[k] > lo[k] ? U(std::clamp((middle - lo[k]) / (hi[k] - lo[k]) * 1023.f, 0.f, 1023.f)) : 0;
      x = (x | x << 16) & 0x030000ff, x = (x | x << 8) & 0x0300f00f, x = (x | x << 4) & 0x030c30c3, x = (x | x << 2) & 0x09249249;
      code |= x << k;
    }
    order[t] = {code, t};
  }
  std::ranges::sort(order);
  triangles_.resize(count);
  constexpr U kGroup = 64;
  for (U i = 0; i < count; ++i) {
    const U t = order[i].second;
    triangles_[i].corners = {triangles[3 * t], triangles[3 * t + 1], triangles[3 * t + 2]};
    if (i % kGroup == 0) {
      Group& g = groups_.emplace_back();
      g.begin = i, g.end = i;
      g.lo.fill(std::numeric_limits<float>::max()), g.hi.fill(std::numeric_limits<float>::lowest());
    }
    Group& g = groups_.back();
    ++g.end;
    for (const U c : triangles_[i].corners)
      for (int k = 0; k < 3; ++k) g.lo[k] = std::min(g.lo[k], points_[3 * c + k]), g.hi[k] = std::max(g.hi[k], points_[3 * c + k]);
    apex_ = point(triangles_[0].corners[0]);
    const Vec3 a = minus(point(triangles_[i].corners[0]), apex_), b = minus(point(triangles_[i].corners[1]), apex_), c = minus(point(triangles_[i].corners[2]), apex_);
    volume_ += dot(a, cross(b, c)) / 6;
    const Vec3 up = cross(minus(b, a), minus(c, a));
    for (std::size_t k = 0; k < 3; ++k) area_[k] += up[k] / 2;
  }
}
double volume(std::span<const Piece> pieces) {
  double sum = 0;
  Vec3 from{};
  for (std::size_t i = 0; i < pieces.size(); ++i) {
    const Affine& m = pieces[i].to_cutter;
    const Vec3 x{m[0], m[1], m[2]}, y{m[3], m[4], m[5]}, z{m[6], m[7], m[8]}, apex = mapped(m, pieces[i].solid->apex()), &a = pieces[i].solid->area();
    if (i == 0) from = apex;
    const Vec3 yz = cross(y, z), zx = cross(z, x), xy = cross(x, y);
    const Vec3 area{yz[0] * a[0] + zx[0] * a[1] + xy[0] * a[2], yz[1] * a[0] + zx[1] * a[1] + xy[1] * a[2], yz[2] * a[0] + zx[2] * a[1] + xy[2] * a[2]};
    sum += dot(yz, x) * pieces[i].solid->volume() + dot(minus(apex, from), area) / 3;
  }
  return sum;
}
std::size_t Solid::bytes() const {
  return points_.capacity() * sizeof(float) + triangles_.capacity() * sizeof(Triangle) + groups_.capacity() * sizeof(Group);
}

// ---------------------------------------------------------------- faces

Faces faces(Shape shape, std::span<const Part> parts, const Fineness& fineness) {
  Faces out;
  out.ends.assign(parts.size(), 0);
  std::vector<std::vector<Seams::Triangle>> found(parts.size());
  std::optional<Seams> seams;
  if (shape != Shape::HalfSpace) seams.emplace(shape, fineness.rim);
  std::vector<Seams::Place> places;  // of each point that lies on a line between charts

  // The labels: 0 the chart's square, 1 the round of a cylinder's end, then two a part, just past the surface and just before
  // it, and one for each other cutter, however many parts name it.
  constexpr U kSquare = 0, kDisc = 1, kParts = 2;
  std::vector<Taken> others;
  std::vector<std::vector<U>> named(parts.size());
  {
    std::map<std::vector<double>, U> known;
    for (std::size_t i = 0; i < parts.size(); ++i)
      for (const Part::Other& o : parts[i].others) {
        if (!(std::abs(determinant(o.to_other)) > 0)) continue;
        std::vector<double> key(o.to_other.begin(), o.to_other.end());
        key.push_back(double(o.shape));
        const auto [it, fresh] = known.try_emplace(std::move(key), U(others.size()));
        if (fresh) {
          Affine to = inverse(o.to_other);
          if (o.shape == Shape::HalfSpace) {
            // As far as anything here goes: the parts' boxes in its space.
            double far = 1;
            for (const Part& part : parts)
              for (const Piece& p : part.pieces)
                for (const Solid::Group& g : p.solid->groups())
                  for (int c = 0; c < 8; ++c) {
                    const Vec3 q = mapped(o.to_other, mapped(p.to_cutter, {c & 1 ? g.hi[0] : g.lo[0], c & 2 ? g.hi[1] : g.lo[1], c & 4 ? g.hi[2] : g.lo[2]}));
                    far = std::max({far, std::abs(q[0]), std::abs(q[1]), std::abs(q[2])});
                  }
            for (int k = 0; k < 9; ++k) to[k] *= 4 * far;
          }
          others.push_back({&unit(o.shape), to});
        }
        named[i].push_back(it->second);
      }
  }
  const U first_other = kParts + 2 * U(parts.size());
  std::vector<bool> valid(parts.size());
  for (std::size_t i = 0; i < parts.size(); ++i)
    valid[i] = !parts[i].pieces.empty() && std::ranges::all_of(parts[i].pieces, [](const Piece& p) { return p.solid && std::abs(determinant(p.to_cutter)) > 0; });
  const auto outlines_of = [&](const Part& part, const Bound& b, bool reaches, bool* touches) {
    std::vector<Step> steps;
    for (const Piece& p : part.pieces)
      outlines(*p.solid, p.to_cutter, b, reaches, touches, [&](const Vec3& from, const Vec3& to) { if (from != to) steps.push_back({from, to}); });
    close(steps);
    return steps;
  };

  const auto finish = [&](Sheet& sheet, bool disc, U cells, const std::vector<bool>& twice) {
    Mosaic m = sheet.done(kSquare);
    const auto count = [&](U state, U label) {
      for (const auto& [l, by] : m.state(state))
        if (l == label) return by;
      return 0;
    };
    // Of each state the part whose face shows there.
    std::vector<U> shows(m.state_count(), Mosaic::kNone);
    for (U k = 0; k < m.state_count(); ++k) {
      if (count(k, kSquare) <= 0 || (disc && count(k, kDisc) <= 0)) continue;
      for (const auto& [label, by] : m.state(k)) {
        if (label < kParts || label >= first_other || (label - kParts) % 2 || by <= 0) continue;
        const U i = (label - kParts) / 2;
        if (twice[i] && count(k, label + 1) <= 0) continue;
        if (std::ranges::any_of(named[i], [&](U o) { return count(k, first_other + o) > 0; })) continue;
        if (shows[k] == Mosaic::kNone || parts[i].volume <= parts[shows[k]].volume) shows[k] = i;
      }
    }
    if (std::ranges::all_of(shows, [](U i) { return i == Mosaic::kNone; })) return;
    if (cells) {  // what is round is bent inside the outlines too
      std::vector<Point> more;
      for (const Mosaic::Tile& t : m.tiles()) {
        if (shows[t.state] == Mosaic::kNone) continue;
        const Point p[3] = {m.point(t.v[0]), m.point(t.v[1]), m.point(t.v[2])};
        const auto cell = [&](std::int64_t x) { return double(x + kGrid) * cells / (2. * double(kGrid)); };
        const auto [x0, x1] = std::minmax({p[0].x, p[1].x, p[2].x});
        const auto [y0, y1] = std::minmax({p[0].y, p[1].y, p[2].y});
        for (U i = U(std::max(1., std::ceil(cell(x0)))); i < cells && i <= cell(x1); ++i)
          for (U j = U(std::max(1., std::ceil(cell(y0)))); j < cells && j <= cell(y1); ++j) {
            const Point q{sheet.tick(i) - kGrid, sheet.tick(j) - kGrid};
            bool in = true;
            for (U k = 0; k < 3; ++k) {
              const Point &a = p[k], &b = p[next(k)];
              in = in && (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x) >= 0;
            }
            if (in) more.push_back(q);
          }
      }
      m.add(more);
    }
    std::vector<U> numbers(m.point_count(), Mosaic::kNone);
    for (const Mosaic::Tile& t : m.tiles()) {
      const U i = shows[t.state];
      if (i == Mosaic::kNone) continue;
      Seams::Triangle put;
      for (U k = 0; k < 3; ++k) {
        const U v = t.v[k];
        if (numbers[v] == Mosaic::kNone) {
          numbers[v] = U(out.points.size());
          const Point p = m.point(v);
          const auto [at, normal] = sheet.chart().point(double(p.x) / double(kGrid), double(p.y) / double(kGrid));
          out.points.push_back({float(at[0]), float(at[1]), float(at[2])});
          out.normals.push_back({float(normal[0]), float(normal[1]), float(normal[2])});
        }
        put.v[k] = numbers[v], put.line[k] = Seams::kNone;
      }
      for (U k = 0; k < 3 && seams; ++k) {
        const Point p = m.point(t.v[k]), q = m.point(t.v[next(k)]);
        int side = -1;
        if (disc) side = t.next[k] == Mosaic::kNone || count(m.tiles()[t.next[k]].state, kDisc) <= 0 ? 0 : -1;
        else if (p.x == q.x && std::abs(p.x) == kGrid) side = p.x > 0;
        else if (p.y == q.y && std::abs(p.y) == kGrid) side = 2 + (p.y > 0);
        if (side < 0) continue;
        const int line = put.line[k] = std::int8_t(seams->line(sheet.chart(), side));
        places.resize(out.points.size());
        for (const U j : {k, next(k)}) seams->put(line, places[put.v[j]] = seams->place(sheet.chart(), m.point(t.v[j])));
      }
      found[i].push_back(put);
    }
  };

  const auto plane = [&](Chart chart, bool open, bool disc) {
    Bound b;
    b.normal = {};
    b.normal[chart.w] = open ? 1 : -chart.sign, b.away = open ? 0 : -0.5;
    std::vector<std::pair<U, Step>> steps;
    std::vector<bool> twice(parts.size(), false);
    for (U i = 0; i < parts.size(); ++i) {
      if (!valid[i]) continue;
      bool touches = false;
      for (const Step& s : outlines_of(parts[i], b, false, &touches)) steps.push_back({kParts + 2 * i, s});
      if (!touches) continue;
      for (const Step& s : outlines_of(parts[i], b, true, nullptr)) steps.push_back({kParts + 2 * i + 1, s});
      twice[i] = true;
    }
    if (steps.empty()) return;
    if (open) {
      double lo[2] = {1e300, 1e300}, hi[2] = {-1e300, -1e300};
      for (const auto& [_, s] : steps)
        for (const Vec3* p : {&s.from, &s.to})
          for (int k = 0; k < 2; ++k) lo[k] = std::min(lo[k], (*p)[k]), hi[k] = std::max(hi[k], (*p)[k]);
      chart.cu = (lo[0] + hi[0]) / 2, chart.cv = (lo[1] + hi[1]) / 2;
      chart.scale = std::max(hi[0] - lo[0], hi[1] - lo[1]) * 0.500001;
      if (!(chart.scale > 0) || !std::isfinite(chart.scale)) return;
    }
    Sheet sheet(chart);
    for (const auto& [label, s] : steps) sheet.step(label, s.from, s.to);
    for (U o = 0; o < others.size(); ++o)
      outlines(*others[o].solid, others[o].to_cutter, b, true, nullptr, [&](const Vec3& p, const Vec3& q) { if (p != q) sheet.step(first_other + o, p, q); });
    if (disc) {
      const U n = std::max(8u, U(std::ceil(2 * kPi / std::clamp(fineness.rim, 1e-4, 0.5))));
      const auto at = [&](U k) {
        Vec3 p{};
        const double a = 2 * kPi * (k % n) / n;
        p[chart.u] = std::cos(a) / 2, p[chart.v] = std::sin(a) / 2, p[chart.w] = chart.level;
        return p;
      };
      for (U k = 0; k < n; ++k) sheet.step(kDisc, at(k), at(k + 1));
    }
    finish(sheet, disc, 0, twice);
  };

  const auto round = [&](Bound::Kind kind, std::span<const Chart> charts) {
    Bound b;
    b.kind = kind, b.rim = fineness.rim;
    std::vector<Sheet> sheets(charts.begin(), charts.end());
    const U cells = std::clamp(U(std::ceil(kPi / 2 / std::max(fineness.inner, 1e-3))), 2u, 256u);
    const auto draw = [&](U label, const Part& part) {
      for (const Step& s : outlines_of(part, b, false, nullptr))
        for (Sheet& sheet : sheets) sheet.step(label, s.from, s.to);
      if (kind != Bound::Kind::Ball) return;
      for (Sheet& sheet : sheets) {  // how often it winds around what lies behind the chart
        const Vec3 far = sheet.behind();
        int n = 0;
        for (const Piece& p : part.pieces) n += winding(*p.solid, mapped(inverse(p.to_cutter), far));
        if (n) sheet.around(label, n);
      }
    };
    for (U i = 0; i < parts.size(); ++i)
      if (valid[i]) draw(kParts + 2 * i, parts[i]);
    for (U o = 0; o < others.size(); ++o) draw(first_other + o, {{{others[o].solid, others[o].to_cutter}}, 0, {}});
    for (Sheet& sheet : sheets) {
      sheet.lattice(cells);
      finish(sheet, false, cells, std::vector<bool>(parts.size(), false));
    }
  };

  using K = Chart::Kind;
  switch (shape) {
    case Shape::HalfSpace: plane(Chart{}, true, false); break;
    case Shape::Box:
      for (int w = 0; w < 3; ++w)
        for (const double s : {-1., 1.}) plane(across(K::Plane, w, s), false, false);
      break;
    case Shape::Ball: {
      std::vector<Chart> all;
      for (int w = 0; w < 3; ++w)
        for (const double s : {-1., 1.}) all.push_back(across(K::Ball, w, s));
      round(Bound::Kind::Ball, all);
      break;
    }
    default: {
      for (const double s : {-1., 1.}) plane(across(K::Plane, 2, s), false, true);
      std::vector<Chart> all;
      for (int k = 0; k < 4; ++k) {
        Chart c;
        c.kind = K::Side, c.turn = k * kPi / 2;
        all.push_back(c);
      }
      round(Bound::Kind::Cylinder, all);
    }
  }
  if (seams) seams->settle();
  places.resize(out.points.size());
  // The place of a point on a line, moved to where both sides of the line have it.
  const auto settled = [&](int line, U v) {
    const Seams::Place at = seams->settled(line, places[v]);
    const Vec3 p = seams->point(at);
    out.points[v] = {float(p[0]), float(p[1]), float(p[2])};
    return at;
  };
  std::vector<Seams::Place> between;
  std::vector<Seams::Triangle> todo;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    for (const Seams::Triangle& whole : found[i]) {
      todo.assign(1, whole);
      while (!todo.empty()) {
        Seams::Triangle t = todo.back();
        todo.pop_back();
        U k = 0;
        while (k < 3 && t.line[k] == Seams::kNone) ++k;
        if (k == 3) {
          out.triangles.insert(out.triangles.end(), t.v.begin(), t.v.end());
          continue;
        }
        // One triangle for each piece of the edge, all with the corner across from it.
        const int line = t.line[k];
        const U from = t.v[k], to = t.v[next(k)], top = t.v[next(next(k))];
        const Seams::Place a = settled(line, from), b = settled(line, to);
        if (a == b) continue;  // moved to one place: its other two edges are one
        seams->between(line, a, b, between);
        const Seams::Triangle old = t;
        U last = from;
        for (std::size_t j = 0; j <= between.size(); ++j) {
          U v = to;
          if (j < between.size()) {
            v = U(out.points.size());
            const Vec3 p = seams->point(between[j]);
            out.points.push_back({float(p[0]), float(p[1]), float(p[2])});
            out.normals.push_back(shape == Shape::Box || (shape == Shape::Cylinder && line < 2 && out.normals[from][2] != 0) ? out.normals[from]
                                  : std::array{float(-2 * p[0]), float(-2 * p[1]), shape == Shape::Ball ? float(-2 * p[2]) : 0.f});
          }
          t.v = {last, v, top};
          t.line = {std::int8_t(Seams::kNone), v == to ? old.line[next(k)] : std::int8_t(Seams::kNone), last == from ? old.line[next(next(k))] : std::int8_t(Seams::kNone)};
          todo.push_back(t);
          last = v;
        }
      }
    }
    out.ends[i] = U(out.triangles.size());
  }
  return out;
}

}  // namespace palladion::render::cuts
