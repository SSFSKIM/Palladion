#include "outline.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

namespace palladion::reference::outline {
namespace {

using Polygon = std::vector<P2>;

double length(P2 a) { return std::hypot(a.x, a.y); }
P2 unit(P2 a) { return (1 / length(a)) * a; }
P2 left(P2 d) { return {-d.y, d.x}; }  // the normal

using Box = std::optional<std::array<double, 4>>;
constexpr double kLarge = 1e4;        // a curve larger than this is halved until its parts aren't, or lie outside
constexpr int kMostChords = 1 << 22;  // of a curve

// Whether the control points lie all on one side of the box: so does the curve.
bool outside(const P2* q, int degree, const Box& box, double grow) {
  if (!box) return false;
  bool left = true, right = true, above = true, below = true;
  for (int i = 0; i <= degree; ++i) {
    left &= q[i].x < (*box)[0] - grow;
    right &= q[i].x > (*box)[2] + grow;
    above &= q[i].y < (*box)[1] - grow;
    below &= q[i].y > (*box)[3] + grow;
  }
  return left || right || above || below;
}
double extent(const P2* q, int degree) {
  double e = 0;
  for (int i = 1; i <= degree; ++i) e = std::max({e, std::fabs(q[i].x - q[0].x), std::fabs(q[i].y - q[0].y)});
  return e;
}
void halve(const P2* q, int degree, P2* a, P2* b) {
  P2 row[4];
  std::copy(q, q + degree + 1, row);
  a[0] = row[0];
  b[degree] = row[degree];
  for (int k = 1; k <= degree; ++k) {
    for (int i = 0; i + k <= degree; ++i) row[i] = 0.5 * (row[i] + row[i + 1]);
    a[k] = row[0];
    b[degree - k] = row[degree - k];
  }
}

// ---- chords of a fill --------------------------------------------------------------------------
void chords_of(std::vector<P2>& out, const P2* q, int degree, double tolerance, const Box& box, int depth) {
  if (outside(q, degree, box, 0)) {
    out.push_back(q[degree]);
    return;
  }
  double bend = 0;  // the largest |second difference|: |B''| is at most degree (degree - 1) of it
  for (int i = 0; i + 2 <= degree; ++i) bend = std::max(bend, length(q[i] - 2.0 * q[i + 1] + q[i + 2]));
  const double count = std::ceil(std::sqrt(degree * (degree - 1) * bend / (8 * tolerance)));
  if (box && extent(q, degree) > kLarge && depth < 100) {
    P2 a[4], b[4];
    halve(q, degree, a, b);
    chords_of(out, a, degree, tolerance, box, depth + 1);
    chords_of(out, b, degree, tolerance, box, depth + 1);
    return;
  }
  if (!(count <= kMostChords)) throw Refused("a curve too large for its size to be drawn closely");
  const int n = std::max(1, int(count));
  const Segment r{degree, {q[1], q[2], q[3]}};
  for (int k = 1; k < n; ++k) out.push_back(point(q[0], r, double(k) / n));
  out.push_back(q[degree]);
}
// Steps of equal parameter, taken from the end that comes first (by x, then y), so that a curve two shapes share in
// opposite directions has the same points in both.
void chords(std::vector<P2>& out, P2 start, const Segment& s, double tolerance, const Box& box) {
  const P2 end = s.end();
  if (s.degree == 1) {
    out.push_back(end);
    return;
  }
  const bool back = end.x < start.x || (end.x == start.x && end.y < start.y);
  P2 q[4] = {start, s.p[0], s.p[1], s.p[2]};
  if (back) std::reverse(q, q + s.degree + 1);
  std::vector<P2> made{q[0]};
  chords_of(made, q, s.degree, tolerance, box, 0);
  if (back) std::reverse(made.begin(), made.end());
  out.insert(out.end(), made.begin() + 1, made.end());
}

// ---- a stroke's pieces ----------------------------------------------------------------------------
double area(const Polygon& p) {
  double a = 0;
  for (std::size_t i = 0; i < p.size(); ++i) a += cross(p[i] - p[0], p[(i + 1) % p.size()] - p[0]);
  return a;
}

struct Pieces {
  double h, tolerance;
  Box box;
  std::vector<Polygon> all;

  void add(Polygon p) {
    const double a = area(p);
    if (a == 0 || !std::isfinite(a)) return;
    if (a < 0) std::reverse(p.begin(), p.end());
    all.push_back(std::move(p));
  }
  // The points at `h` from `c`, turning from `from` by `angle`, both ends included.
  void arc(Polygon& p, P2 c, P2 from, double angle) const {
    const double step = 2 * std::acos(std::max(0.0, 1 - tolerance / std::max(h, tolerance)));
    const int n = std::max(2, int(std::ceil(std::fabs(angle) / step)));
    for (int k = 0; k <= n; ++k) {
      const double a = angle * k / n, co = std::cos(a), si = std::sin(a);
      p.push_back(c + h * P2{co * from.x - si * from.y, si * from.x + co * from.y});
    }
  }
  void sector(P2 c, P2 from, double angle) {
    Polygon p{c};
    arc(p, c, from, angle);
    add(std::move(p));
  }
  void disc(P2 c) {
    Polygon p;
    arc(p, c, {1, 0}, 2 * std::numbers::pi);
    p.pop_back();
    add(std::move(p));
  }

  // What the normal sweeps from (p, direction d) to (q, e), as if it went straight: a quadrilateral, or
  // two triangles where the two normals cross, one side going backwards.
  struct Station {
    P2 p, d;
  };
  Polygon right_side, left_side;  // of the strip being made
  void strip_end() {
    if (right_side.size() > 1) {
      Polygon p = right_side;
      p.insert(p.end(), left_side.rbegin(), left_side.rend());
      add(std::move(p));
    }
    right_side.clear();
    left_side.clear();
  }
  void sweep(const Station& s, const Station& e) {
    const P2 a0 = s.p - h * left(s.d), b0 = s.p + h * left(s.d), a1 = e.p - h * left(e.d), b1 = e.p + h * left(e.d);
    // Along the first normal, where the second crosses it.
    const P2 u = b0 - a0, v = b1 - a1, w = a1 - a0;
    const double den = cross(u, v);
    if (den != 0) {
      const double k = cross(w, v) / den, m = cross(w, u) / den;
      if (k > 0 && k < 1 && m > 0 && m < 1) {
        strip_end();
        const P2 x = a0 + k * u;
        add({a0, a1, x});
        add({b0, b1, x});
        return;
      }
    }
    // One strip goes on while its pieces all turn the same way.
    if (right_side.empty()) {
      right_side.push_back(a0);
      left_side.push_back(b0);
    }
    right_side.push_back(a1);
    left_side.push_back(b1);
  }

  // Where a curve is slowest: its direction turns fastest there. Zeros of v . v', a cubic in t at most.
  static std::vector<double> slowest(P2 start, const Segment& s) {
    if (s.degree < 3) return {};  // a parabola turns nowhere within less than its flatness shows, but where it folds
    const P2 v0 = velocity(start, s, 0), vm = velocity(start, s, 0.5), v1 = velocity(start, s, 1);
    // v = a + b t + c t^2
    const P2 a = v0, c = 2.0 * (v0 + v1) - 4.0 * vm, b = v1 - v0 - c;
    const double k0 = dot(a, b), k1 = dot(b, b) + 2 * dot(a, c), k2 = 3 * dot(b, c), k3 = 2 * dot(c, c);
    const auto f = [&](double t) { return k0 + t * (k1 + t * (k2 + t * k3)); };
    std::vector<double> ends{0};
    const double d = k2 * k2 - 3 * k3 * k1;
    if (k3 != 0 && d > 0)
      for (double t : {(-k2 - std::sqrt(d)) / (3 * k3), (-k2 + std::sqrt(d)) / (3 * k3)})
        if (t > 0 && t < 1) ends.push_back(t);
    ends.push_back(1);
    std::vector<double> out;
    for (std::size_t i = 0; i + 1 < ends.size(); ++i) {
      double lo = ends[i], hi = ends[i + 1];
      const bool rises = f(lo) < 0;
      if (rises == (f(hi) < 0)) continue;
      for (int k = 0; k < 60; ++k) {
        const double m = 0.5 * (lo + hi);
        ((f(m) < 0) == rises ? lo : hi) = m;
      }
      out.push_back(0.5 * (lo + hi));
    }
    return out;
  }

  void curve(P2 start, const Segment& s, int depth = 0) {
    if (s.degree == 1) {
      const P2 d = unit(s.end() - start);
      sweep({start, d}, {s.end(), d});
      strip_end();
      return;
    }
    if (box) {
      const P2 q[4] = {start, s.p[0], s.p[1], s.p[2]};
      if (outside(q, s.degree, box, h)) return;
      if (extent(q, s.degree) > kLarge && depth < 100) {
        P2 a[4], b[4];
        halve(q, s.degree, a, b);
        for (const P2* half : {a, b}) {
          const Segment part{s.degree, {half[1], half[2], half[3]}};
          if (!no_length(half[0], part)) curve(half[0], part, depth + 1);
        }
        return;
      }
    } else if (P2 q[4] = {start, s.p[0], s.p[1], s.p[2]}; !(extent(q, s.degree) < 1e9 * std::max(tolerance, 1e-12) * 1e3)) {
      throw Refused("a curve too large for its size to be drawn closely");
    }
    std::vector<double> at = slowest(start, s);
    if (s.degree == 2) {  // where a parabola is slowest, and folds if it is flat
      const P2 v0 = velocity(start, s, 0), dv = velocity(start, s, 1) - v0;
      const double t = -dot(v0, dv) / dot(dv, dv);
      if (t > 0 && t < 1) at.push_back(t);
    }
    constexpr int parts = 8;  // so that no inflection or turn is stepped over
    for (int k = 1; k <= parts; ++k) at.push_back(double(k) / parts);
    std::sort(at.begin(), at.end());
    at.erase(std::unique(at.begin(), at.end()), at.end());
    const Station first{start, end_direction(start, s, false)}, last{s.end(), end_direction(start, s, true)};
    Station from = first;
    double before = 0;
    for (double t : at) {
      const Station to = t == 1 ? last : station(start, s, t, from);
      between(start, s, before, from, t, to, 0);
      from = to;
      before = t;
    }
    strip_end();
  }
  Station station(P2 start, const Segment& s, double t, const Station& before) const {
    const P2 v = velocity(start, s, t);
    const double l = length(v);
    return {point(start, s, t), l > 0 ? (1 / l) * v : before.d};
  }
  void between(P2 start, const Segment& s, double t0, const Station& a, double t1, const Station& b, int depth) {
    const double tm = 0.5 * (t0 + t1);
    const Station m = station(start, s, tm, a);
    if (depth >= 44 || !(tm > t0 && tm < t1)) {
      // A turn in no length: the normals sweep a sector on either side of the line.
      const double turn = std::atan2(cross(a.d, b.d), dot(a.d, b.d));
      strip_end();
      if (std::fabs(turn) > 1e-6) {
        sector(a.p, left(a.d), turn);
        sector(a.p, -1.0 * left(a.d), turn);
      }
      return;
    }
    if (flat(a, m, b)) {
      const Station q = station(start, s, 0.5 * (t0 + tm), a), r = station(start, s, 0.5 * (tm + t1), m);
      if (flat(a, q, b) && flat(a, r, b)) {
        sweep(a, b);
        return;
      }
    }
    between(start, s, t0, a, tm, m, depth + 1);
    between(start, s, tm, m, t1, b, depth + 1);
  }
  // Whether m's normal ends on the straight lines between a's and b's, and its middle too.
  bool flat(const Station& a, const Station& m, const Station& b) const {
    if (dot(a.d, b.d) < 0.9 || dot(a.d, m.d) < 0.9 || dot(m.d, b.d) < 0.9) return false;
    for (double side : {-1.0, 0.0, 1.0}) {
      const P2 p = a.p + (side * h) * left(a.d), q = b.p + (side * h) * left(b.d), x = m.p + (side * h) * left(m.d);
      const P2 along = q - p;
      const double l2 = dot(along, along);
      const double k = l2 > 0 ? std::clamp(dot(x - p, along) / l2, 0.0, 1.0) : 0;
      if (length(x - (p + k * along)) > tolerance) return false;
    }
    return true;
  }

  void join(P2 p, P2 d0, P2 d1, Join kind, double limit) {
    const double turn = std::atan2(cross(d0, d1), dot(d0, d1));
    if (std::fabs(turn) < 1e-12) return;
    // The outer side is the one the path turns away from.
    const double side = turn > 0 ? -1 : 1;
    const P2 n0 = side * left(d0), n1 = side * left(d1);
    if (kind == Join::Round) {
      sector(p, n0, turn);
      return;
    }
    const double half = std::cos(turn / 2);  // the miter is 1 / half widths long
    if (kind == Join::Miter && half > 1e-9 && 1 / half <= std::max(limit, 1.0))
      add({p, p + h * n0, p + (h / (1 + dot(n0, n1))) * (n0 + n1), p + h * n1});
    else
      add({p, p + h * n0, p + h * n1});
  }
  // d points out of the line.
  void cap(P2 p, P2 d, Cap kind) {
    const P2 n = left(d);
    if (kind == Cap::Round) sector(p, n, -std::numbers::pi);
    if (kind == Cap::Square) add({p + h * n, p + h * (n + d), p + h * (d - n), p - h * n});
  }
};

struct PairHash {
  std::size_t operator()(const std::array<double, 4>& k) const {
    std::size_t h = 1469598103934665603ull;
    for (double v : k) h = (h ^ std::hash<double>{}(v)) * 1099511628211ull;
    return h ^ (h >> 29);
  }
};

void stroke(const Region& region, double tolerance, const Box& box, std::vector<Polygon>& out) {
  Pieces pieces{region.half_width, tolerance, box, {}, {}, {}};
  for (const Contour& c : region.contours) {
    struct Piece {
      P2 start;
      Segment s;
    };
    std::vector<Piece> line;
    P2 at = c.start;
    for (const Segment& s : c.segments) {
      if (!no_length(at, s)) line.push_back({at, s});
      at = s.end();
    }
    if (line.empty()) {
      if (region.cap == Cap::Round) pieces.disc(c.start);
      if (region.cap == Cap::Square && !c.closed) {
        const double h = region.half_width;
        const P2 p = c.start;
        pieces.add({{p.x - h, p.y - h}, {p.x + h, p.y - h}, {p.x + h, p.y + h}, {p.x - h, p.y + h}});
      }
      continue;
    }
    for (const Piece& p : line) pieces.curve(p.start, p.s);
    for (std::size_t i = 0; i < line.size(); ++i) {
      if (i + 1 == line.size() && !c.closed) break;
      const Piece &a = line[i], &b = line[(i + 1) % line.size()];
      pieces.join(b.start, end_direction(a.start, a.s, true), end_direction(b.start, b.s, false), region.join,
                  region.miter_limit);
    }
    if (!c.closed) {
      pieces.cap(line.front().start, -1.0 * end_direction(line.front().start, line.front().s, false), region.cap);
      pieces.cap(line.back().s.end(), end_direction(line.back().start, line.back().s, true), region.cap);
    }
  }
  out = std::move(pieces.all);
}

}  // namespace

P2 point(P2 start, const Segment& s, double t) {
  const double u = 1 - t;
  if (s.degree == 1) return u * start + t * s.p[0];
  if (s.degree == 2) return (u * u) * start + (2 * u * t) * s.p[0] + (t * t) * s.p[1];
  return (u * u * u) * start + (3 * u * u * t) * s.p[0] + (3 * u * t * t) * s.p[1] + (t * t * t) * s.p[2];
}
P2 velocity(P2 start, const Segment& s, double t) {
  const double u = 1 - t;
  if (s.degree == 1) return s.p[0] - start;
  if (s.degree == 2) return (2 * u) * (s.p[0] - start) + (2 * t) * (s.p[1] - s.p[0]);
  return (3 * u * u) * (s.p[0] - start) + (6 * u * t) * (s.p[1] - s.p[0]) + (3 * t * t) * (s.p[2] - s.p[1]);
}
P2 end_direction(P2 start, const Segment& s, bool at_end) {
  P2 q[4] = {start, s.p[0], s.p[1], s.p[2]};
  if (at_end) {
    for (int i = s.degree - 1; i >= 0; --i)
      if (!(q[i] == q[s.degree])) return unit(q[s.degree] - q[i]);
  } else {
    for (int i = 1; i <= s.degree; ++i)
      if (!(q[i] == q[0])) return unit(q[i] - q[0]);
  }
  return {1, 0};
}
bool no_length(P2 start, const Segment& s) {
  for (int i = 0; i < s.degree; ++i)
    if (!(s.p[std::size_t(i)] == start)) return false;
  return true;
}

std::vector<Edge> edges(const Region& region, double tolerance, Box within, const std::array<double, 6>* to) {
  std::vector<Polygon> polygons;
  if (region.stroke) {
    if (region.half_width > 0) stroke(region, tolerance, within, polygons);
  } else {
    for (const Contour& c : region.contours) {
      Polygon p{c.start};
      P2 at = c.start;
      for (const Segment& s : c.segments) {
        chords(p, at, s, tolerance, within);
        at = s.end();
      }
      if (p.size() > 2) polygons.push_back(std::move(p));
    }
  }
  if (to != nullptr)
    for (Polygon& p : polygons)
      for (P2& q : p) q = {(*to)[0] * q.x + (*to)[2] * q.y + (*to)[4], (*to)[1] * q.x + (*to)[3] * q.y + (*to)[5]};
  // The count of each edge in the direction that runs down; what two pieces share cancels.
  std::unordered_map<std::array<double, 4>, int, PairHash> count;
  for (const Polygon& p : polygons)
    for (std::size_t i = 0; i < p.size(); ++i) {
      const P2 a = p[i], b = p[(i + 1) % p.size()];
      if (a.y == b.y) continue;
      if (a.y < b.y)
        ++count[{a.x, a.y, b.x, b.y}];
      else
        --count[{b.x, b.y, a.x, a.y}];
    }
  std::vector<Edge> out;
  out.reserve(count.size());
  for (const auto& [k, n] : count)
    if (n != 0) out.push_back({k[0], k[1], k[2], k[3], n});
  std::sort(out.begin(), out.end(), [](const Edge& a, const Edge& b) {
    return std::array{a.ya, a.xa, a.yb, a.xb} < std::array{b.ya, b.xa, b.yb, b.xb};
  });
  return out;
}

}  // namespace palladion::reference::outline
