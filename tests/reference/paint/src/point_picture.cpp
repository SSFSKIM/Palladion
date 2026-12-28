#include "palladion/reference/point_picture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <numbers>
#include <vector>

namespace palladion::reference {
namespace {

using Poly = std::vector<double>;  // from the constant up

double value(const Poly& p, double t) {
  double v = 0;
  for (std::size_t i = p.size(); i-- > 0;) v = v * t + p[i];
  return v;
}
Poly derivative(const Poly& p) {
  Poly d;
  for (std::size_t i = 1; i < p.size(); ++i) d.push_back(double(i) * p[i]);
  return d;
}
Poly product(const Poly& a, const Poly& b) {
  Poly c(a.size() + b.size() - 1, 0.0);
  for (std::size_t i = 0; i < a.size(); ++i)
    for (std::size_t k = 0; k < b.size(); ++k) c[i + k] += a[i] * b[k];
  return c;
}
// Where p changes sign in (lo, hi): between two neighbouring zeros of its derivative it goes one way.
std::vector<double> sign_changes(const Poly& p, double lo, double hi) {
  if (p.size() < 2) return {};
  std::vector<double> ends{lo};
  if (p.size() > 2)
    for (double t : sign_changes(derivative(p), lo, hi)) ends.push_back(t);
  ends.push_back(hi);
  std::vector<double> out;
  for (std::size_t i = 0; i + 1 < ends.size(); ++i) {
    double a = ends[i], b = ends[i + 1];
    const bool rises = value(p, a) < 0;
    if (rises == (value(p, b) < 0)) continue;
    for (int k = 0; k < 60; ++k) {
      const double m = 0.5 * (a + b);
      ((value(p, m) < 0) == rises ? a : b) = m;
    }
    out.push_back(0.5 * (a + b));
  }
  return out;
}

struct Curve {
  std::vector<P2> q;  // its control points
};
std::vector<Curve> curves(const Contour& c) {
  std::vector<Curve> out;
  P2 at = c.start;
  for (const Segment& s : c.segments) {
    Curve k{{at}};
    for (int i = 0; i < s.degree; ++i) k.q.push_back(s.p[std::size_t(i)]);
    at = k.q.back();
    out.push_back(std::move(k));
  }
  return out;
}

// How often the curve passes p's height to the left of p, upwards in y less downwards.
int passes(const std::vector<P2>& q, P2 p, int depth) {
  bool above = true, below = true, left = true, right = true;
  for (const P2& v : q) {
    below &= v.y <= p.y;
    above &= v.y > p.y;
    left &= v.x <= p.x;
    right &= v.x > p.x;
  }
  if (above || below || right) return 0;
  if (left || depth > 60) return int(q.back().y > p.y) - int(q.front().y > p.y);
  std::vector<P2> a{q.front()}, b{q.back()}, row = q;
  while (row.size() > 1) {
    for (std::size_t i = 0; i + 1 < row.size(); ++i) row[i] = 0.5 * (row[i] + row[i + 1]);
    row.pop_back();
    a.push_back(row.front());
    b.insert(b.begin(), row.back());
  }
  return passes(a, p, depth + 1) + passes(b, p, depth + 1);
}

Poly coefficients(const std::vector<P2>& q, bool y) {
  const auto c = [&](std::size_t i) { return y ? q[i].y : q[i].x; };
  if (q.size() == 2) return {c(0), c(1) - c(0)};
  if (q.size() == 3) return {c(0), 2 * (c(1) - c(0)), c(0) - 2 * c(1) + c(2)};
  return {c(0), 3 * (c(1) - c(0)), 3 * (c(0) - 2 * c(1) + c(2)), c(3) - c(0) + 3 * (c(1) - c(2))};
}

// Whether a normal of the curve no longer than h goes through p.
bool on_a_normal(const Curve& k, P2 p, double h) {
  // The curve lies in its control points' box.
  P2 low = k.q[0], high = k.q[0];
  for (P2 v : k.q) low = {std::fmin(low.x, v.x), std::fmin(low.y, v.y)}, high = {std::fmax(high.x, v.x), std::fmax(high.y, v.y)};
  if (std::fmax(low.x - p.x, p.x - high.x) > h || std::fmax(low.y - p.y, p.y - high.y) > h) return false;
  Poly x = coefficients(k.q, false), y = coefficients(k.q, true);
  const Poly vx = derivative(x), vy = derivative(y);
  x[0] -= p.x;
  y[0] -= p.y;
  Poly along = product(x, vx);
  const Poly other = product(y, vy);
  for (std::size_t i = 0; i < along.size(); ++i) along[i] += other[i];
  for (double t : sign_changes(along, 1e-9, 1 - 1e-9))
    if (std::hypot(value(x, t), value(y, t)) <= h) return true;
  return false;
}

P2 heading(P2 from, P2 to) {
  const double l = std::hypot(to.x - from.x, to.y - from.y);
  return {(to.x - from.x) / l, (to.y - from.y) / l};
}
P2 leaves(const Curve& k) {
  std::size_t i = 1;
  while (k.q[i] == k.q[0]) ++i;
  return heading(k.q[0], k.q[i]);
}
P2 arrives(const Curve& k) {
  std::size_t i = k.q.size() - 2;
  while (k.q[i] == k.q.back()) --i;
  return heading(k.q[i], k.q.back());
}

bool in_join(const Region& r, P2 q, P2 d0, P2 d1) {
  const double turn = cross(d0, d1), h = r.half_width;
  if (r.join == Join::Round && std::fabs(turn) < 1e-12) return dot(d0, d1) < 0 && dot(q, d0) >= 0 && dot(q, q) <= h * h;
  if (std::fabs(turn) < 1e-12) return false;
  // The normals on the side the path turns away from, and q as a sum of them.
  const double s = turn > 0 ? 1 : -1;
  const P2 n0{s * d0.y, -s * d0.x}, n1{s * d1.y, -s * d1.x};
  const double det = cross(n0, n1), a = cross(q, n1) / det, b = cross(n0, q) / det;
  if (a < 0 || b < 0) return false;
  if (r.join == Join::Round) return dot(q, q) <= h * h;
  // Half the angle between the segments: the miter is 1 / sin of it widths long.
  const double sine = std::sqrt((1 + dot(d0, d1)) / 2);
  if (r.join == Join::Miter && sine * std::fmax(r.miter_limit, 1) >= 1) return dot(q, n0) <= h && dot(q, n1) <= h;
  return a + b <= h;
}
bool in_cap(const Region& r, P2 q, P2 out) {
  const double h = r.half_width, ahead = dot(q, out);
  if (ahead < 0 || r.cap == Cap::Butt) return false;
  return r.cap == Cap::Round ? dot(q, q) <= h * h : ahead <= h && std::fabs(cross(q, out)) <= h;
}

// ---- a stroke whose width varies --------------------------------------------------------------------
// A curve with half the stroke's width at each of its control points.
struct Fat {
  Curve k;
  std::vector<double> h;

  bool still() const {
    for (const P2& v : k.q)
      if (!(v == k.q[0])) return false;
    return true;
  }
  bool even() const {
    for (double v : h)
      if (v != h[0]) return false;
    return true;
  }
  Poly half() const {
    std::vector<P2> as;
    for (double v : h) as.push_back({v, 0});
    return coefficients(as, false);
  }
  double widest() const {
    const Poly w = half();
    double most = std::fmax(h.front(), h.back());
    for (double t : sign_changes(derivative(w), 0, 1)) most = std::fmax(most, value(w, t));
    return most;
  }
  // How much half the width grows with each pixel of the way out of the curve's end, or of its start.
  double grows(bool end) const {
    const std::size_t n = k.q.size() - 1;
    for (std::size_t i = 1; i <= n; ++i) {
      const std::size_t e = end ? n : 0, o = end ? n - i : i;
      const double way = std::hypot(k.q[o].x - k.q[e].x, k.q[o].y - k.q[e].y), less = h[o] - h[e];
      if (way > 0) return -less / way;
      if (less != 0) return less > 0 ? -INFINITY : INFINITY;
    }
    return 0;
  }
};
void add(Poly& to, const Poly& a, const Poly& b, double by) {
  const Poly c = product(a, b);
  if (to.size() < c.size()) to.resize(c.size(), 0.0);
  for (std::size_t i = 0; i < c.size(); ++i) to[i] += by * c[i];
}
// Whether p is on a radius to where one of the curve's circles touches their outline, or in a circle that lies whole in
// the next. A radius that leans back by the growth g = h' / |c'| holds p at the distance d from c where the way from c
// to p goes -g d along the curve: (p - c) . c' + h' d = 0, which is also where d - h has no slope.
bool in_body(const Fat& f, P2 p) {
  double most = 0;
  for (double v : f.h) most = std::fmax(most, v);
  P2 low = f.k.q[0], high = f.k.q[0];
  for (P2 v : f.k.q) low = {std::fmin(low.x, v.x), std::fmin(low.y, v.y)}, high = {std::fmax(high.x, v.x), std::fmax(high.y, v.y)};
  if (std::fmax(low.x - p.x, p.x - high.x) > most || std::fmax(low.y - p.y, p.y - high.y) > most) return false;
  if (f.still()) return !f.even() && dot(p - f.k.q[0], p - f.k.q[0]) <= std::pow(f.widest(), 2);
  Poly x = coefficients(f.k.q, false), y = coefficients(f.k.q, true);
  const Poly h = f.half(), vx = derivative(x), vy = derivative(y), dh = derivative(h);
  x[0] -= p.x;
  y[0] -= p.y;
  const auto from = [&](double t) { return std::hypot(value(x, t), value(y, t)); };
  Poly room;  // |c'|^2 - h'^2: below 0 the circles lie in one another
  add(room, vx, vx, 1), add(room, vy, vy, 1), add(room, dh, dh, -1);
  std::vector<double> ends{0};
  for (double t : sign_changes(room, 0, 1)) ends.push_back(t);
  ends.push_back(1);
  const auto nested = [&](double t) {
    std::vector<std::array<double, 3>> d;  // the control points' differences: where they are zeros near an end, room is all but one
    for (std::size_t i = 1; i < f.h.size(); ++i) d.push_back({f.k.q[i].x - f.k.q[i - 1].x, f.k.q[i].y - f.k.q[i - 1].y, f.h[i] - f.h[i - 1]});
    for (; d.size() > 1; d.pop_back())
      for (std::size_t i = 0; i + 1 < d.size(); ++i)
        for (std::size_t c = 0; c < 3; ++c) d[i][c] = (1 - t) * d[i][c] + t * d[i + 1][c];
    return std::hypot(d[0][0], d[0][1]) < std::fabs(d[0][2]);
  };
  for (std::size_t i = 0; i + 1 < ends.size(); ++i)
    if (nested(0.5 * (ends[i] + ends[i + 1])))
      for (double t : {ends[i], ends[i + 1]})
        if (from(t) <= value(h, t)) return true;
  Poly along, square, both;  // (c - p) . c', |c - p|^2, and where along^2 is h'^2 |c - p|^2
  add(along, x, vx, 1), add(along, y, vy, 1);
  add(square, x, x, 1), add(square, y, y, 1);
  add(both, along, along, 1), add(both, product(dh, dh), square, -1);
  constexpr double in = 1e-9;
  std::vector<double> parts{in};
  for (const Poly* one : std::initializer_list<const Poly*>{&along, &dh, &both})
    for (double t : sign_changes(*one, in, 1 - in)) parts.push_back(t);
  parts.push_back(1 - in);
  std::sort(parts.begin(), parts.end());
  const auto slope = [&](double t) { return value(along, t) - value(dh, t) * from(t); };
  for (std::size_t i = 1; i + 1 < parts.size(); ++i) {
    const double before = slope(0.5 * (parts[i - 1] + parts[i])), after = slope(0.5 * (parts[i] + parts[i + 1]));
    if ((before < 0) != (after < 0) && from(parts[i]) <= value(h, parts[i])) return true;
  }
  return false;
}
// What stands between two parts at a point that q goes out from, h wide: `g0` and `g1` are the growths there.
bool in_join_of(const Region& r, P2 q, double h, P2 d0, double g0, P2 d1, double g1) {
  const double far = std::hypot(q.x, q.y);
  if (std::fabs(g0) >= 1 || std::fabs(g1) >= 1) return far <= h;
  if (far > h * std::fmax(r.miter_limit, 1)) return false;
  if (dot(d0, d1) < 0 && std::fabs(cross(d0, d1)) < 1e-9) {
    // Straight back: the places ahead of the radii that lead there and of those that lead away.
    const double ahead = dot(q, d0), cosine = std::fmax(-g0, g1);
    if (far > h || ahead < cosine * far) return false;
    return r.join == Join::Round || (cosine > 0 && ahead <= cosine * h);
  }
  for (const double side : {1.0, -1.0}) {
    // Seen so that the side is on the left of the line, y up: the angles of the radii, the second as far on as the line turns.
    const auto seen = [&](P2 v) { return P2{dot(v, d0), side * cross(d0, v)}; };
    const P2 on = seen(d1), at = seen(q);
    const double a0 = std::acos(-g0), a1 = std::atan2(on.y, on.x) + std::acos(-g1), wide = a0 - a1;
    if (!(wide > 1e-12)) continue;
    // The place in half the opening's own frame: ahead along its middle, and across.
    const double middle = 0.5 * (a0 + a1), half = 0.5 * wide;
    const double ahead = at.x * std::cos(middle) + at.y * std::sin(middle), across = std::fabs(at.y * std::cos(middle) - at.x * std::sin(middle));
    const bool between = std::atan2(across, ahead) <= half;
    if (r.join == Join::Round) {
      if (between && far <= h) return true;
    } else if (r.join == Join::Miter && wide < std::numbers::pi && std::cos(half) * std::fmax(r.miter_limit, 1) >= 1) {
      if (between && ahead * std::cos(half) + across * std::sin(half) <= h) return true;
    } else {
      // The triangle whose far side is h cos(half) along the middle, on the other side of the point past half a turn.
      const double up = h * std::cos(half), on_way = ahead * up;
      if (on_way >= 0 && std::fabs(ahead) <= std::fabs(up) && across * std::fabs(up) <= std::fabs(ahead) * h * std::sin(half)) return true;
    }
  }
  return false;
}
// What an end adds ahead of its radii; `out` and the growth g go out of the line.
bool in_cap_of(const Region& r, P2 q, double h, P2 out, double g) {
  const double ahead = dot(q, out), far = std::hypot(q.x, q.y);
  if (r.cap == Cap::Square && ahead >= 0 && ahead <= h && std::fabs(cross(q, out)) <= h) return true;
  if (far > h) return false;
  if (std::fabs(g) >= 1) return true;
  return ahead >= -g * far && (r.cap == Cap::Round || ahead <= std::fmax(0, -g * h));
}
bool in_uneven(const Region& r, const Contour& c, P2 p) {
  std::vector<Fat> all;
  std::size_t from = 0;
  double widest = r.half_width * c.widths[0];
  const double first = widest, last = r.half_width * c.widths.back();
  for (const Curve& k : curves(c)) {
    Fat f{k, {}};
    for (std::size_t i = 0; i < k.q.size(); ++i) f.h.push_back(r.half_width * c.widths[from + i]);
    from += k.q.size() - 1;
    widest = std::fmax(widest, f.widest());
    all.push_back(std::move(f));
  }
  // The parts that go somewhere, each with whether the width changes on the spot before the next.
  std::vector<Fat> way;
  std::vector<bool> spot;
  bool before = false;
  for (const Fat& f : all) {
    if (!f.still())
      way.push_back(f), spot.push_back(false);
    else if (!f.even()) {
      if (way.empty()) before = true;
      else spot.back() = true;
    }
  }
  if (way.empty()) {
    const P2 q = p - c.start;
    if (r.cap == Cap::Round) return dot(q, q) <= widest * widest;
    return r.cap == Cap::Square && !c.closed && std::fabs(q.x) <= widest && std::fabs(q.y) <= widest;
  }
  for (const Fat& f : all)
    if (in_body(f, p)) return true;
  if (c.closed && before) spot.back() = true;
  for (std::size_t i = 0; i < way.size(); ++i) {
    if (spot[i] || (i + 1 == way.size() && !c.closed)) continue;
    const Fat &a = way[i], &b = way[(i + 1) % way.size()];
    if (in_join_of(r, p - b.k.q[0], b.h[0], arrives(a.k), a.grows(true), leaves(b.k), -b.grows(false))) return true;
  }
  if (c.closed) return false;
  return in_cap_of(r, p - way.front().k.q[0], first, -1.0 * leaves(way.front().k), way.front().grows(false)) ||
         in_cap_of(r, p - way.back().k.q.back(), last, arrives(way.back().k), way.back().grows(true));
}

// ---- colour ---------------------------------------------------------------------------------------
double clip(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
double linear_of(double e) { return e > 0.04045 ? std::exp(2.4 * std::log((e + 0.055) / 1.055)) : e / 12.92; }
double encoded_of(double l) { return l > 0.0031308 ? 1.055 * std::exp(std::log(l) / 2.4) - 0.055 : l * 12.92; }

struct M3 {
  double v[3][3];
};
constexpr M3 kLms{{{0.4122214708, 0.5363325363, 0.0514459929},
                   {0.2119034982, 0.6806995451, 0.1073969566},
                   {0.0883024619, 0.2817188376, 0.6299787005}}};
constexpr M3 kLab{{{0.2104542553, 0.7936177850, -0.0040720468},
                   {1.9779984951, -2.4285922050, 0.4505937099},
                   {0.0259040371, 0.7827717662, -0.8086757660}}};
void times(const M3& m, double c[3]) {
  double r[3];
  for (int i = 0; i < 3; ++i) r[i] = m.v[i][0] * c[0] + m.v[i][1] * c[1] + m.v[i][2] * c[2];
  for (int i = 0; i < 3; ++i) c[i] = r[i];
}
void solve(const M3& m, double c[3]) {  // m^-1 c, by Cramer's rule
  const auto det = [](const M3& a) {
    return a.v[0][0] * (a.v[1][1] * a.v[2][2] - a.v[1][2] * a.v[2][1]) -
           a.v[0][1] * (a.v[1][0] * a.v[2][2] - a.v[1][2] * a.v[2][0]) +
           a.v[0][2] * (a.v[1][0] * a.v[2][1] - a.v[1][1] * a.v[2][0]);
  };
  double r[3];
  for (int k = 0; k < 3; ++k) {
    M3 a = m;
    for (int i = 0; i < 3; ++i) a.v[i][k] = c[i];
    r[k] = det(a) / det(m);
  }
  for (int i = 0; i < 3; ++i) c[i] = r[i];
}

struct Straight {
  double c[3], a;
};
using Map = std::array<double, 6>;
P2 through(const Map& m, P2 p) { return {m[0] * p.x + m[2] * p.y + m[4], m[1] * p.x + m[3] * p.y + m[5]}; }
// The affine map that `fn` is, by what it makes of three points.
template <class F>
Map map_of(F&& fn) {
  const P2 o = fn(P2{0, 0}), x = fn(P2{1, 0}), y = fn(P2{0, 1});
  return {x.x - o.x, x.y - o.y, y.x - o.x, y.y - o.y, o.x, o.y};
}

// ---- a drawing at rest ------------------------------------------------------------------------------
// p as t[0] + a (t[1] - t[0]) + b (t[2] - t[0]).
P2 along(const std::array<P2, 3>& t, P2 p) {
  const double ux = t[1].x - t[0].x, uy = t[1].y - t[0].y, vx = t[2].x - t[0].x, vy = t[2].y - t[0].y, px = p.x - t[0].x, py = p.y - t[0].y;
  const double det = ux * vy - vx * uy;
  return {(px * vy - vx * py) / det, (ux * py - px * uy) / det};
}
const Net::Triangle& holds(const Net& n, P2 p) {
  const Net::Triangle* best = nullptr;
  double most = 0;
  for (auto t = n.triangles.rbegin(); t != n.triangles.rend(); ++t) {
    const P2 s = along(t->now, p);
    const double least = std::fmin(std::fmin(s.x, s.y), 1 - s.x - s.y);
    if (least >= -1.0 / 4096) return *t;
    if (best == nullptr || least > most + 1e-9) best = &*t, most = least;
  }
  return *best;
}
P2 at_rest(const Net::Triangle& t, P2 p) {
  const P2 s = along(t.now, p);
  return t.rest[0] + s.x * (t.rest[1] - t.rest[0]) + s.y * (t.rest[2] - t.rest[0]);
}
// From a picture's pixels to a gradient's or an image's own coordinates, as the triangle has it in which p lies.
Map to_own(const Paint& g, P2 p) {
  if (!g.net) return g.to_gradient;
  const Net::Triangle& t = holds(*g.net, through(g.to_gradient, p));
  return map_of([&](P2 q) { return through(g.from_rest, at_rest(t, through(g.to_gradient, q))); });
}
// The gradient's coordinate at p, or false.
bool coordinate(const Paint& g, const Map& m, P2 p, double& t) {
  const long double x = m[0] * p.x + m[2] * p.y + m[4], y = m[1] * p.x + m[3] * p.y + m[5];
  const long double dx = g.to[0] - g.from[0], dy = g.to[1] - g.from[1], px = x - g.from[0], py = y - g.from[1];
  if (g.kind == Paint::Kind::Linear) {
    t = double((px * dx + py * dy) / (dx * dx + dy * dy));
    return true;
  }
  const long double r0 = g.from[2], dr = g.to[2] - g.from[2];
  const long double a = dx * dx + dy * dy - dr * dr, b = -2 * (px * dx + py * dy + r0 * dr), c = px * px + py * py - r0 * r0;
  std::vector<long double> roots;
  if (std::fabs(a) < 1e-18L) {
    if (b != 0) roots.push_back(-c / b);
  } else if (const long double d = b * b - 4 * a * c; d >= 0) {
    roots.push_back((-b + std::sqrt(d)) / (2 * a));
    roots.push_back((-b - std::sqrt(d)) / (2 * a));
  }
  bool any = false;
  for (long double r : roots)
    if (r0 + r * dr >= 0 && (!any || r > t)) {
      t = double(r);
      any = true;
    }
  return any;
}
// An image's own pixel, premultiplied.
Rgba own(const Paint& g, long i, long n_j) {
  const Pixels& m = *g.image;
  const auto inside = [](long k, long n, Paint::Spread s) {
    while (k < 0 || k >= n) {
      if (s == Paint::Spread::Pad) k = k < 0 ? 0 : n - 1;
      if (s == Paint::Spread::Repeat) k += k < 0 ? n : -n;
      if (s == Paint::Spread::Reflect) k = k < 0 ? -1 - k : 2 * n - 1 - k;
    }
    return k;
  };
  const long x = inside(i, m.width, g.wrap[0]), y = inside(n_j, m.height, g.wrap[1]);
  const auto byte = [&](int q) { return double(m.rgba[std::size_t((y * m.width + x) * 4 + q)]); };
  const double a = byte(3) / 255;
  return {byte(0) * a / 255, byte(1) * a / 255, byte(2) * a / 255, a};
}
// Between four values the cubic through the middle two with half the difference of each one's neighbours as its slope.
double between(const double v[4], double t) {
  const double s0 = (v[2] - v[0]) / 2, s1 = (v[3] - v[1]) / 2;
  const double u = 1 - t;
  return v[1] * u * u * (1 + 2 * t) + v[2] * t * t * (3 - 2 * t) + s0 * t * u * u - s1 * t * t * u;
}
Rgba smoothed(const Paint& g, P2 q) {
  const long i = long(std::floor(q.x - 0.5)), j = long(std::floor(q.y - 0.5));
  double out[4];
  for (int channel = 0; channel < 4; ++channel) {
    double column[4];
    for (int y = 0; y < 4; ++y) {
      double row[4];
      for (int x = 0; x < 4; ++x) {
        const Rgba c = own(g, i - 1 + x, j - 1 + y);
        row[x] = channel == 0 ? c.r : channel == 1 ? c.g : channel == 2 ? c.b : c.a;
      }
      column[y] = between(row, q.x - 0.5 - double(i));
    }
    out[channel] = between(column, q.y - 0.5 - double(j));
  }
  const double a = clip(out[3]);
  const auto held = [&](double v) { return v < 0 ? 0 : v > a ? a : v; };
  return {held(out[0]), held(out[1]), held(out[2]), a};
}
// The picture's pixel for which an image is read, of a drawing that a tilt lays down: its centre there, and in the drawing's own
// coordinates, and how those go about it.
struct Pixel {
  P2 centre, own;
  Map near;
};
thread_local const Pixel* tilted = nullptr;
P2 centre_of(P2 p) { return tilted != nullptr ? tilted->own : P2{std::floor(p.x) + 0.5, std::floor(p.y) + 0.5}; }
// An image's colour at a point, or of the picture's pixel that holds it.
Rgba imaged(const Paint& g, const Map& m, P2 p, const std::function<double()>* random, bool pixels) {
  const auto in = [&](P2 v) { return P2{m[0] * v.x + m[2] * v.y + m[4], m[1] * v.x + m[3] * v.y + m[5]}; };
  if (g.pixelated) return own(g, long(std::floor(in(p).x)), long(std::floor(in(p).y)));
  if (!pixels || g.pointwise) return smoothed(g, in(p));
  const P2 middle = in(centre_of(p));
  const Map k = tilted != nullptr ? tilted->near : Map{1, 0, 0, 1, 0, 0};
  // The mean over a box that stands as the image does, where the picture's pixel is wider than one of the image's.
  const auto side = [](double c, double s) { return c * c + s * s > 1 ? std::sqrt(c * c + s * s - 1) : 0; };
  const P2 a{side(m[0] * k[0] + m[2] * k[1], m[0] * k[2] + m[2] * k[3]), 0}, b{0, side(m[1] * k[0] + m[3] * k[1], m[1] * k[2] + m[3] * k[3])};
  if (random != nullptr) return smoothed(g, middle + ((*random)() - 0.5) * a + ((*random)() - 0.5) * b);
  const int n = a == P2{} && b == P2{} ? 1 : 64;
  Rgba s;
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) {
      const Rgba c = smoothed(g, middle + ((i + 0.5) / n - 0.5) * a + ((j + 0.5) / n - 0.5) * b);
      s = {s.r + c.r / (n * n), s.g + c.g / (n * n), s.b + c.b / (n * n), s.a + c.a / (n * n)};
    }
  return s;
}
// What a picture's or an image's colour becomes as a paint.
Straight straight(const Paint& g, const Rgba& c) {
  if (g.tinted) {
    return {{clip(g.color[0]), clip(g.color[1]), clip(g.color[2])}, clip(g.fade) * (g.inverse ? 1 - c.a : c.a)};
  }
  if (c.a <= 0) return {{0, 0, 0}, 0};
  return {{c.r / c.a, c.g / c.a, c.b / c.a}, c.a * clip(g.fade)};
}
// A blurred picture's colour at one point that its Gaussian draws, or the mean over some.
Straight drawn_from(const Paint& g, P2 p, const std::function<double()>* random, int draws) {
  if (random == nullptr) throw Refused("a blurred picture at a point, without random numbers");
  const bool light = g.space == Paint::Space::Linear;
  if (g.space == Paint::Space::OkLab || (light && draws < 2)) throw Refused("a blur in linear light, point by point");
  const auto& m = g.to_gradient;
  const P2 middle{m[0] * p.x + m[2] * p.y + m[4], m[1] * p.x + m[3] * p.y + m[5]};
  Rgba mean;
  for (int k = 0; k < draws; ++k) {
    const double r = std::sqrt(-2 * std::log(1 - (*random)())), turn = 2 * M_PI * (*random)();
    const Rgba c = at_point(*g.source, {middle.x + g.sigma[0] * r * std::cos(turn), middle.y + g.sigma[1] * r * std::sin(turn)},
                            false, random, false);
    const auto one = [&](double v) { return (light && c.a > 0 ? c.a * linear_of(v / c.a) : v) / draws; };
    mean = {mean.r + one(c.r), mean.g + one(c.g), mean.b + one(c.b), mean.a + c.a / draws};
  }
  if (light && mean.a > 0) {
    const auto back = [&](double v) { return mean.a * encoded_of(clip(v / mean.a)); };
    mean = {back(mean.r), back(mean.g), back(mean.b), mean.a};
  }
  return straight(g, mean);
}
Straight between_stops(const Paint& g, double t);
// How light a grain is at a place of its image.
double grain_at(const Pixels& image, const std::array<Paint::Spread, 2>& wrap, P2 q) {
  Paint g;
  g.image = std::shared_ptr<const Pixels>(&image, [](const Pixels*) {});
  g.wrap = wrap;
  const Rgba c = smoothed(g, q);
  return (c.r + c.g + c.b) / 3;
}
// A share between two colours or of an edge, 0 to 1, as a grain of strength s and light g leaves it.
double broken(double share, double s, double g) {
  s = clip(s);
  if (s == 1) return share + g - 1 < 0 ? 0 : 1;
  return clip((share - s * (1 - g)) / (1 - s));
}
Straight colour(const Paint& g, P2 p) {
  if (g.kind == Paint::Kind::Solid) return {{clip(g.color[0]), clip(g.color[1]), clip(g.color[2])}, clip(g.color[3])};
  double t = 0;
  if (!g.image) return coordinate(g, to_own(g, p), p, t) ? between_stops(g, t) : Straight{{0, 0, 0}, 0};
  P2 rest = through(g.to_gradient, p);
  if (g.net) rest = at_rest(holds(*g.net, rest), rest);
  if (!coordinate(g, {1, 0, 0, 1, 0, 0}, through(g.from_rest, rest), t)) return {{0, 0, 0}, 0};
  // The spread, and then the way between the two stops about it.
  Paint plain = g;
  plain.spread = Paint::Spread::Pad;
  if (g.spread == Paint::Spread::Repeat) t = t - std::floor(t);
  if (g.spread == Paint::Spread::Reflect) t = std::acos(std::cos(t * M_PI)) / M_PI;
  for (std::size_t k = 0; k + 1 < g.stops.size(); ++k) {
    const double a = g.stops[k].place, b = g.stops[k + 1].place;
    if (!(a <= t && t < b)) continue;
    const double f = broken((t - a) / (b - a), g.grain, grain_at(*g.image, g.wrap, through(g.to_image, rest)));
    // Its colour the whole way or none of it, however the stops beside it lie.
    plain.stops = {{0, g.stops[k].color}, {1, g.stops[k + 1].color}};
    return between_stops(plain, f);
  }
  return between_stops(plain, t);
}
Straight between_stops(const Paint& g, double t) {
  if (g.spread == Paint::Spread::Repeat) t = t - std::floor(t);
  if (g.spread == Paint::Spread::Reflect) t = std::acos(std::cos(t * M_PI)) / M_PI;
  std::size_t i = 0;  // the stops i and i + 1 are around t
  while (i + 1 < g.stops.size() && g.stops[i + 1].place <= t) ++i;
  const auto& lower = g.stops[i];
  const auto& upper = g.stops[std::min(i + 1, g.stops.size() - 1)];
  const double k = upper.place > lower.place ? clip((t - lower.place) / (upper.place - lower.place)) : 0;
  double sum[3] = {0, 0, 0}, alpha = 0, weight = 0;
  for (int side = 0; side < 2; ++side) {
    const auto& s = side ? upper : lower;
    const double part = side ? k : 1 - k, a = clip(s.color[3]), w = g.premultiplied ? part * a : part;
    double c[3] = {clip(s.color[0]), clip(s.color[1]), clip(s.color[2])};
    if (g.space != Paint::Space::Encoded)
      for (double& v : c) v = linear_of(v);
    if (g.space == Paint::Space::OkLab) {
      times(kLms, c);
      for (double& v : c) v = std::cbrt(v);
      times(kLab, c);
    }
    for (int q = 0; q < 3; ++q) sum[q] += w * c[q];
    alpha += part * a;
    weight += w;
  }
  if (weight <= 0) return {{0, 0, 0}, 0};
  for (double& v : sum) v /= weight;
  if (g.space == Paint::Space::OkLab) {
    solve(kLab, sum);
    for (double& v : sum) v = v * v * v;
    solve(kLms, sum);
  }
  for (double& v : sum) v = g.space == Paint::Space::Encoded ? clip(v) : encoded_of(clip(v));
  return {{sum[0], sum[1], sum[2]}, alpha};
}

// ---- a soft edge ------------------------------------------------------------------------------------
// The share of the kernel (1 - r^2)^2 about p, as wide as 2 `radius`, that lies inside a fill's outline: along level lines of
// its disc, from curve to curve.
// And the share outside, which near 0 tells more than what is left of 1.
std::array<double, 2> share_inside(const Region& r, P2 p, double radius) {
  std::vector<Curve> all;
  double beside = INFINITY;  // the least that p is outside the box of a curve
  for (const Contour& c : r.contours) {
    std::vector<Curve> some = curves(c);
    if (some.empty()) continue;
    some.push_back({{some.back().q.back(), c.start}});
    for (Curve& k : some) {
      P2 low = k.q[0], high = k.q[0];
      for (P2 v : k.q) low = {std::fmin(low.x, v.x), std::fmin(low.y, v.y)}, high = {std::fmax(high.x, v.x), std::fmax(high.y, v.y)};
      beside = std::fmin(beside, std::fmax(std::fmax(low.x - p.x, p.x - high.x), std::fmax(low.y - p.y, p.y - high.y)));
      if (low.x < p.x + radius && low.y < p.y + radius && high.y > p.y - radius) all.push_back(std::move(k));
    }
  }
  if (!(radius > 0) || beside >= radius) return covers(r, p) ? std::array{1.0, 0.0} : std::array{0.0, 1.0};
  std::vector<std::pair<Poly, Poly>> lines;
  for (const Curve& k : all) lines.emplace_back(coefficients(k.q, false), coefficients(k.q, true));
  // What a line holds goes evenly with its height between those at which a curve begins, ends or turns back.
  std::vector<double> turns{-1, 1};
  const auto turn = [&](double y) {
    if (const double v = (y - p.y) / radius; std::fabs(v) < 1) turns.push_back(v);
  };
  for (const auto& [px, py] : lines) {
    turn(value(py, 0)), turn(value(py, 1));
    if (py.size() > 2)
      for (double t : sign_changes(derivative(py), 0, 1)) turn(value(py, t));
  }
  std::sort(turns.begin(), turns.end());
  double in = 0, out = 0;
  std::vector<std::pair<double, int>> met;
  const auto along_line = [&](double v, double weight) {
    const double y = p.y + radius * v, c = 1 - v * v, half = std::sqrt(c);
    met.clear();
    for (const auto& [px, py] : lines) {
      Poly at = py;
      at[0] -= y;
      bool below = value(at, 0) < 0;
      for (double t : sign_changes(at, 0, 1)) {
        met.emplace_back((value(px, t) - p.x) / radius, below ? 1 : -1);
        below = !below;
      }
    }
    std::sort(met.begin(), met.end());
    const auto until = [&](double x) {  // the kernel along the line up to x
      x = std::fmin(std::fmax(x, -half), half);
      return x * (c * c - x * x * (2 * c / 3 - x * x / 5));
    };
    int wind = 0;
    double from = until(-1);
    for (std::size_t q = 0; q <= met.size(); ++q) {
      const double to = until(q < met.size() ? met[q].first : 1);
      ((r.even_odd ? wind % 2 != 0 : wind != 0) ? in : out) += weight * (to - from);
      from = to;
      if (q < met.size()) wind += met[q].second;
    }
  };
  for (std::size_t k = 0; k + 1 < turns.size(); ++k) {
    const double a = turns[k], b = turns[k + 1];
    if (!(b - a > 1e-12)) continue;
    const int n = 16 + int(40 * (b - a));  // Chebyshev's points, which crowd to the ends, with Fejer's weights
    for (int q = 0; q < n; ++q) {
      const double turn = M_PI * (q + 0.5) / n;
      double weight = 1;
      for (int j = 1; j <= n / 2; ++j) weight -= 2 * std::cos(2 * j * turn) / (4 * j * j - 1);
      along_line((a + b) / 2 + (b - a) / 2 * std::cos(turn), (b - a) * weight / n);
    }
  }
  // What is less than this is the digits' own.
  if (in < 1e-13) return {0, 1};
  if (out < 1e-13) return {1, 0};
  return {in / (in + out), out / (in + out)};
}
// The share past a straight outline that lies sin(a) of the radius from the middle: cos^6 from a to a right angle.
double straight_share(double a) {
  return 0.5 - 16 / (5 * M_PI) * (5 * a / 16 + 15 * std::sin(2 * a) / 64 + 3 * std::sin(4 * a) / 64 + std::sin(6 * a) / 192);
}
// What an edge leaves of a fill's colour at a point.
Straight ends(const SoftEdge& e, P2 p, Straight fill) {
  double wide = e.softness;
  if (!e.places.empty()) {
    // Each place by the product of the others' squared distances.
    double sum = 0, all = 0;
    for (std::size_t i = 0; i < e.places.size(); ++i) {
      double w = 1;
      for (std::size_t k = 0; k < e.places.size(); ++k)
        if (k != i) w *= std::pow(p.x - e.places[k].at.x, 2) + std::pow(p.y - e.places[k].at.y, 2);
      sum += w * e.places[i].share, all += w;
    }
    wide *= sum / all;
  }
  const auto [share, rest] = share_inside(e.outline, p, wide / 2);
  const bool grained = e.image && e.grain > 0;
  if (share <= 0) return {{0, 0, 0}, 0};
  if (!grained && e.stops.empty()) return {{fill.c[0], fill.c[1], fill.c[2]}, fill.a * share};
  double t = -0.5;
  if (rest > 0) {
    double lo = 0, hi = M_PI / 2;  // by the lesser of the two
    for (int k = 0; k < 50; ++k) {
      const double m = (lo + hi) / 2;
      (straight_share(m) > std::fmin(share, rest) ? lo : hi) = m;
    }
    t = (share < rest ? 1 : -1) * std::sin((lo + hi) / 2) / 2;
    if (grained) {
      P2 q = p;
      if (e.net) q = at_rest(holds(*e.net, q), q);
      t = broken(t + 0.5, e.grain, grain_at(*e.image, e.wrap, through(e.to_image, q))) - 0.5;
    }
  }
  if (t >= 0.5) return {{0, 0, 0}, 0};
  if (e.stops.empty()) {
    fill.a *= straight_share(std::asin(2 * t));
    return fill;
  }
  Paint g;
  g.stops = e.stops;
  g.space = e.space;
  g.premultiplied = e.premultiplied;
  const Straight by = between_stops(g, (t - e.from) / (e.to - e.from));
  return {{fill.c[0] * by.c[0], fill.c[1] * by.c[1], fill.c[2] * by.c[2]}, fill.a * by.a};
}

// ---- light as a paint -------------------------------------------------------------------------------
// What an image that `m` leads to gives the picture's pixel with this centre, the whole mean.
Rgba of_pixel(const Paint& g, const Map& m, P2 centre) {
  struct Last {
    const Pixels* image = nullptr;
    P2 centre;
    Map m{};
    Rgba c;
  };
  thread_local std::array<Last, 8> known;  // of a pixel's draws, each asked for at every point
  thread_local std::size_t next = 0;
  for (const Last& l : known)
    if (l.image == g.image.get() && l.centre == centre && l.m == m) return l.c;
  Last& last = known[next++ % known.size()];
  last = {g.image.get(), centre, m, imaged(g, m, centre, nullptr, true)};
  return last.c;
}
// The image beside a Field's or a Form's numbers, at a point or for the picture's pixel that holds it.
Rgba beside(const Paint& g, P2 p, bool pixels) {
  const P2 centre = pixels ? centre_of(p) : p;
  Map m;
  if (g.form && g.net) {
    const Net::Triangle& t = holds(*g.net, through(g.to_gradient, centre));
    m = map_of([&](P2 q) { return through(g.to_image, at_rest(t, through(g.to_gradient, q))); });
  } else {
    m = map_of([&](P2 q) { return through(g.to_image, through(g.to_gradient, q)); });
  }
  return pixels ? of_pixel(g, m, centre) : imaged(g, m, centre, nullptr, false);
}
// A picture's number at (x, y) of its cells, by the spline's own function, a bell three cells wide.
double number(const Numbers& n, int channel, double x, double y) {
  const auto bell = [](double u) {
    u = std::fabs(u);
    return u < 0.5 ? 0.75 - u * u : u < 1.5 ? (1.5 - u) * (1.5 - u) / 2 : 0;
  };
  x = std::fmin(std::fmax(x, 1), n.width - 1), y = std::fmin(std::fmax(y, 1), n.height - 1);
  double sum = 0;
  for (int j = std::max(0, int(y) - 2); j < std::min(n.height, int(y) + 3); ++j)
    for (int i = std::max(0, int(x) - 2); i < std::min(n.width, int(x) + 3); ++i)
      sum += bell(x - i - 0.5) * bell(y - j - 0.5) * n.v[std::size_t((j * n.width + i) * n.channels + channel)] / 65535;
  return sum;
}
double grained(double t, double strength, double g) { return t > -0.5 && t < 0.5 ? t + strength * (g - 0.5) * (1 - 2 * t) * (1 + 2 * t) : t; }

Straight fielded(const Paint& g, P2 p, bool pixels) {
  const Paint::Field& f = *g.field;
  P2 q = through(g.to_gradient, p);
  if (g.net) q = at_rest(holds(*g.net, q), q);
  q = through(g.from_rest, q);
  double d = f.offset, s = f.softness, sx = 0, sy = 0, slopes = 0;
  for (const auto& set : f.sets) {
    const Numbers& n = *set.picture;
    const double x = q.x / f.width * n.width, y = (1 - q.y / f.height) * n.height;
    d += set.weight * (set.low + (set.high - set.low) * number(n, set.distance, x, y));
    if (set.softness >= 0) s += std::fabs(set.weight) * set.softness_high * number(n, set.softness, x, y);
    // The slope by differences, from places within those that are read; between two cells' borders it goes straight.
    const double hx = std::fmin(std::fmax(x, 1), n.width - 1), hy = std::fmin(std::fmax(y, 1), n.height - 1), e = 1e-4;
    const double x0 = std::fmax(hx - e, 1), x1 = std::fmin(hx + e, n.width - 1), y0 = std::fmax(hy - e, 1), y1 = std::fmin(hy + e, n.height - 1);
    const double k = set.weight * (set.high - set.low);
    const double gx = k * (number(n, set.distance, x1, hy) - number(n, set.distance, x0, hy)) / (x1 - x0) * n.width / f.width;
    const double gy = k * (number(n, set.distance, hx, y1) - number(n, set.distance, hx, y0)) / (y1 - y0) * n.height / f.height;
    sx += gx, sy += gy, slopes += std::sqrt(gx * gx + gy * gy);
  }
  if (s < 0) s = 0;
  if (f.sets.size() > 1 && f.keeps_width) s *= std::fmax(std::fmin((std::sqrt(sx * sx + sy * sy) + 1.0 / 1024) / (slopes + 1.0 / 1024), 1), 1.0 / 8);
  double t = d / std::fmax(s, std::pow(2, -20));
  if (g.image) {
    const Rgba c = beside(g, p, pixels);
    t = grained(t, f.grain, (c.r + c.g + c.b) / 3);
  }
  return between_stops(g, (t - f.from) / (f.to - f.from));
}

// A form's height at a place of its space, whose pictures lie at `rest`.
double height(const Paint::Form& f, P2 p, P2 rest) {
  using Shape = Paint::Form::Piece::Shape;
  double h = 0;
  bool first = true;
  for (const auto& c : f.pieces) {
    double v = 0;
    if (c.shape == Shape::Swell) {
      const double d2 = (p.x - c.from[0]) * (p.x - c.from[0]) + (p.y - c.from[1]) * (p.y - c.from[1]), r2 = c.from[3] * c.from[3];
      if (!first && d2 < r2) h += c.from[2] * std::pow(1 - d2 / r2, 3);
      continue;
    }
    if (c.shape == Shape::Picture) {
      const P2 q = through(c.to_picture, rest);
      v = c.from[2] + c.low + (c.high - c.low) * number(*c.picture, c.channel, q.x, q.y);
    } else {
      const double ex = c.to[0] - c.from[0], ey = c.to[1] - c.from[1], l2 = ex * ex + ey * ey, l = std::sqrt(l2), widest = std::fmax(c.from[3], c.to[3]);
      double along = 0, share = 0;  // of the line: where its nearest point is, and where the height and radius are read
      if (l <= widest * 1e-6) {
        along = share = c.to[2] + c.flat * c.to[3] > c.from[2] + c.flat * c.from[3] ? 1 : 0;
      } else {
        const double u = ((p.x - c.from[0]) * ex + (p.y - c.from[1]) * ey) / l, w = std::fmax(std::fmin(widest, l / 2), l / 1000);
        along = clip(u / l);
        const auto near_end = [&](double v) { return v < -w ? 0 : v > w ? v : (v + w) * (v + w) / (4 * w); };
        share = (u < l / 2 ? near_end(u) : l - near_end(l - u)) / l;
      }
      const double d = std::hypot(p.x - c.from[0] - along * ex, p.y - c.from[1] - along * ey);
      const double z = c.from[2] * (1 - share) + c.to[2] * share, r = c.from[3] * (1 - share) + c.to[3] * share;
      // The circle to where it falls with 9/4, and its tangent there.
      const double turn = std::atan(9.0 / 4), at = r * std::sin(turn);
      v = z + c.flat * (d < at ? std::sqrt(r * r - d * d) : r * std::cos(turn) - 9.0 / 4 * (d - at));
    }
    if (first) {
      h = v;
      first = false;
      continue;
    }
    const double in = std::fmax(f.melt - std::fabs(h - v), 0);
    h = std::fmax(h, v) + (in > 0 ? in * in / (4 * f.melt) : 0);
  }
  return h;
}

// What a form's casters take of a light at a place `from` with a height, by capsule, each with how much of it is there: the way
// to its lamp is from + s way, s from 0 to 1, or without an end.
struct Takes {
  double share, there;
};
std::vector<Takes> shadowed(const Paint::Form& f, const Paint::Form::Light& light, const std::array<double, 3>& from) {
  std::array<double, 3> way = light.lamp;
  if (!light.far)
    for (std::size_t k = 0; k < 3; ++k) way[k] -= from[k];
  std::vector<Takes> all;
  if (way[0] == 0 && way[1] == 0 && way[2] == 0) return all;
  const double across = std::hypot(way[0], way[1]), hard = std::pow(2, -20);
  for (const auto& c : f.casters) {
    const double det = c.place[0] * c.place[3] - c.place[1] * c.place[2], scale = std::sqrt(std::fabs(det));
    for (const auto& q : c.capsules) {
      // A place of the form seen from a point of the capsule's axis, where the capsule is round and as large as in the form.
      const auto seen = [&](double s, double u, double out[3]) {
        const double x = from[0] + s * way[0] - c.place[4], y = from[1] + s * way[1] - c.place[5], z = from[2] + s * way[2] - c.rise;
        const auto mark = [&](std::size_t k) { return q.from[k] * (1 - u) + q.to[k] * u; };
        out[0] = scale * ((c.place[3] * x - c.place[2] * y) / det - mark(0));
        out[1] = scale * ((c.place[0] * y - c.place[1] * x) / det - mark(1));
        out[2] = (z - scale * mark(2)) / q.flat;
      };
      // The square of that distance along the way, |o|^2 + 2 s (o v) + s^2 |v|^2.
      struct Along {
        double o2, ov, v2;
      };
      const auto along = [&](double u) {
        double o[3], v[3];
        seen(0, u, o), seen(1, u, v);
        Along a{0, 0, 0};
        for (int k = 0; k < 3; ++k) v[k] -= o[k], a.o2 += o[k] * o[k], a.ov += o[k] * v[k], a.v2 += v[k] * v[k];
        return a;
      };
      double most = 0;
      const auto ball = [&](double u) {
        const Along a = along(u);
        double s = std::fmax(-a.ov / a.v2, 0);
        if (!light.far) s = std::fmin(s, 1);
        double at[3];
        seen(s, u, at);
        const double r = scale * (q.from[3] * (1 - u) + q.to[3] * u), d = std::hypot(at[0], at[1], at[2]), unit = std::sqrt(a.v2);
        const double inside = r > d ? std::sqrt((r - d) * (r + d)) : 0;
        const double w = std::fmax(f.shadow_softness + f.shadow_spread * s * across, hard);
        double much = clip((r - d) / w + 0.5) * clip(2 * r / w) * clip(s * unit / std::fmax(f.shadow_softness, hard));
        if (!light.far && much > 0) {
          double lamp[3];
          seen(1, u, lamp);
          much *= clip((std::pow(std::hypot(lamp[0], lamp[1], lamp[2]) / r, 2) - 1) / 8);
        }
        if (f.shadow_reach != 0) much *= clip((f.shadow_reach - (s - inside / unit) * across) / (0.6 * f.shadow_reach));
        most = std::fmax(most, much);
      };
      ball(0), ball(1);
      // The least distance to the whole line goes as a parabola of u, known by three of its values.
      const auto least = [&](double u) {
        const Along a = along(u);
        return a.o2 - a.ov * a.ov / a.v2;
      };
      const double l0 = least(0), l1 = least(0.5), l2 = least(1), bend = 2 * (l0 - 2 * l1 + l2), fall = 4 * l1 - 3 * l0 - l2;
      if (bend > 0) ball(clip(-fall / (2 * bend)));
      all.push_back({most, c.alpha});
    }
  }
  return all;
}
// How much of the light that is, where the strokes have the borders or not; h is the stroke's blue less a half.
double taken(const Paint::Form& f, double grain, double h, const std::vector<Takes>& all) {
  double left = 1, weight = 0, there = 0;
  for (const Takes& t : all) {
    left -= left * t.there * t.share;
    weight += t.there * t.share;
    there += t.there * (t.there * t.share);
  }
  const double much = 1 - left;
  if (f.torn == 0 || weight == 0) return much;
  there = std::fmax(there / weight, much);
  const double v = std::fmin(much / there - 0.5, 0.5);
  return there * clip((v + f.torn * grain * h * (1 - 4 * v * v)) / (1 - 0.9 * f.torn) + 0.5);
}

Straight drawn_by(const Paint& g, P2 p, const std::function<double()>* random, bool pixels, int draws);
Straight formed(const Paint& g, P2 p, const std::function<double()>* random, bool pixels, int draws) {
  const Paint::Form& f = *g.form;
  const bool all = pixels;
  pixels = pixels && !g.pointwise;
  const P2 user = through(g.to_gradient, p);
  const auto* plane = !f.pieces.empty() && f.pieces.front().shape == Paint::Form::Piece::Shape::Plane ? &f.pieces.front() : nullptr;
  // The normal at a place of the drawing, `t` being the triangle that says how it is bent, `lies` its place at rest: from
  // the heights beside it.
  double size = 1;
  for (const auto& c : f.pieces)
    if (c.shape != Paint::Form::Piece::Shape::Picture) size = std::fmax(size, std::fmax(c.from[3], c.to[3]));
  const Map back = map_of([&](P2 q) {
    const auto& m = g.from_rest;
    const double det = m[0] * m[3] - m[1] * m[2], x = q.x - m[4], y = q.y - m[5];
    return P2{(m[3] * x - m[2] * y) / det, (m[0] * y - m[1] * x) / det};
  });
  struct Place {
    P2 now, rest;
    const Net::Triangle* t;
  };
  const auto place = [&](P2 q) {
    const Net::Triangle* t = g.net ? &holds(*g.net, q) : nullptr;
    return Place{q, t ? at_rest(*t, q) : q, t};
  };
  const auto high = [&](const Place& a, P2 by) {  // `by`: in the form's space, from it
    const P2 s = through(g.from_rest, a.now) + by, moved = through(back, s) - a.now;
    const P2 rest = a.t ? a.rest + at_rest(*a.t, a.now + moved) - at_rest(*a.t, a.now) : a.rest + moved;
    return height(f, s, through(g.from_rest, rest));
  };
  const auto normal = [&](const Place& a, double n[3]) {
    if (plane) {
      std::copy_n(plane->from.begin(), 3, n);
      return;
    }
    const double e = 1e-6 * size;
    const double x = (high(a, {e, 0}) - high(a, {-e, 0})) / (2 * e), y = (high(a, {0, e}) - high(a, {0, -e})) / (2 * e), l = std::sqrt(x * x + y * y + 1);
    n[0] = -x / l, n[1] = -y / l, n[2] = 1 / l;
  };
  const Place own = place(user);
  double n[3], blue = 0.5;
  const double stroke_share = f.stroke_share * (1 - f.torn) + f.torn;
  normal(own, n);
  P2 here = through(g.from_rest, user);
  double z;
  if (plane) {
    const auto& e = plane->to;
    const double x = here.x - e[0], y = here.y - e[1];
    const double d = n[2] - e[2] * (n[0] * x + n[1] * y);
    z = -(n[0] * here.x + n[1] * here.y + plane->from[3]) / std::fmax(d, 1e-6);
    here = here - (z * e[2]) * P2{x, y};
  } else {
    z = high(own, {0, 0});
  }
  std::array<double, 3> lies{here.x, here.y, z};  // where the shadows are read, which the form's lift raises
  if (g.image) {
    Rgba c;
    if (f.torn > 0) {  // the image's own pixel in which this place lies
      pixels = false;
      const P2 there = through(g.to_image, own.rest);
      c = reference::own(g, long(std::floor(there.x)), long(std::floor(there.y)));
    } else {
      c = beside(g, p, pixels);
    }
    blue = c.b;
    const Place centre = place(pixels ? through(g.to_gradient, centre_of(p)) : user);
    const P2 way{(c.r * 255 - 128) / 127 * f.stroke_reach, (c.g * 255 - 128) / 127 * f.stroke_reach};
    P2 now = centre.now + way;
    if (centre.t) {  // by the triangle's own sides, now and at rest
      const P2 s = along(centre.t->rest, centre.t->rest[0] + way);
      now = centre.now + s.x * (centre.t->now[1] - centre.t->now[0]) + s.y * (centre.t->now[2] - centre.t->now[0]);
    }
    double middle[3];
    const Place there{now, centre.rest + way, centre.t};
    normal(there, middle);
    const P2 m = through(g.from_rest, now);
    const std::array<double, 3> at = plane ? lies : std::array<double, 3>{m.x, m.y, high(there, {0, 0})};
    for (std::size_t q = 0; q < 3; ++q) {
      lies[q] = (1 - stroke_share) * lies[q] + stroke_share * at[q];
      n[q] = (1 - stroke_share) * n[q] + stroke_share * middle[q];
    }
  }
  lies[2] += f.shadow_lift;
  double alpha = clip(g.color[3]), c[3];
  for (int q = 0; q < 3; ++q) c[q] = clip(g.color[std::size_t(q)]) * alpha;
  // Of a paint under the lights: its colour as light, and what gleams on it.
  double b[3] = {0, 0, 0}, gleam = 0;
  const auto of_base = [&](const std::array<double, 3>& by, double sheen, int k) { return encoded_of(clip(by[std::size_t(k)] * (b[k] + sheen * gleam))); };
  if (g.base) {
    // Its colour isn't mixed evenly here, so an image's that counts once for the pixel is needed whole.
    const P2 centre = centre_of(p);
    Paint on = *g.base;
    on.to_gradient = map_of([&](P2 q) { return through(g.base->to_gradient, through(g.to_gradient, q)); });
    on.pointwise = on.pointwise || g.pointwise;
    const bool once = all && on.kind == Paint::Kind::Image && !on.pixelated && !on.pointwise;
    const Straight under = once ? straight(on, of_pixel(on, to_own(on, centre), centre)) : drawn_by(on, p, random, all, draws);
    for (int q = 0; q < 3 && under.a > 0; ++q) b[q] = linear_of(clip(under.c[q]));
    gleam = std::pow(clip((b[0] * 0.2126 + b[1] * 0.7152 + b[2] * 0.0722) / 0.05), 2);
    alpha *= under.a;
    for (int q = 0; q < 3; ++q) c[q] = of_base(f.shade, f.shade_sheen, q) * alpha;
  }
  for (const auto& l : f.lights) {
    double q = 0, strength = l.gain;
    if (l.far) {
      q = n[0] * l.lamp[0] + n[1] * l.lamp[1] + n[2] * l.lamp[2];
    } else {
      const double x = l.lamp[0] - here.x, y = l.lamp[1] - here.y, up = l.lamp[2] - z, far = std::hypot(x, y, up);
      if (far > 0) q = (n[0] * x + n[1] * y + n[2] * up) / far;
      if (l.reach > 0) strength *= l.reach * l.reach / (l.reach * l.reach + far * far);
    }
    double share = clip(strength - l.cut);
    if (l.shadowed != 0 && share > 0) share *= 1 - l.shadowed * taken(f, l.grain, blue - 0.5, shadowed(f, l, lies));
    if (l.rim_from != 0 || l.rim_to != 0) share *= clip((1 - n[2] - l.rim_from) / (l.rim_to - l.rim_from));
    double t = (l.at - q) / std::fmax(l.softness, std::pow(2, -20));
    if (f.torn > 0) {
      if (std::fabs(t) < 0.5) t += l.grain * (blue - 0.5) * (1 - 4 * t * t);
      t /= 1 - 0.9 * f.torn;
    } else {
      t = grained(t, l.grain, blue);
    }
    Paint stops;
    stops.stops = l.stops;
    stops.space = l.space;
    stops.premultiplied = l.premultiplied;
    const Straight s = between_stops(stops, (t - l.from) / (l.to - l.from));
    const double a = s.a * share;
    for (int k = 0; k < 3; ++k) {
      const double now = l.on_base ? of_base(l.factor, l.sheen, k) * alpha : s.c[k];
      c[k] += (l.add ? now : now - c[k]) * a;
    }
    if (!l.add && !l.on_base) alpha += (1 - alpha) * a;
  }
  if (alpha <= 0) return {{0, 0, 0}, 0};
  return {{clip(c[0] / alpha), clip(c[1] / alpha), clip(c[2] / alpha)}, alpha};
}

// Any paint at a point of a picture, whose pixels are its own or not.
Straight drawn_by(const Paint& g, P2 p, const std::function<double()>* random, bool pixels, int draws) {
  const bool once = pixels && !g.pointwise;
  if (g.kind == Paint::Kind::Soft) return drawn_from(g, p, random, draws);
  if (g.kind == Paint::Kind::Image) return straight(g, imaged(g, to_own(g, once && !g.pixelated ? centre_of(p) : p), p, random, pixels));
  if (g.kind == Paint::Kind::Field) return fielded(g, p, once);
  if (g.kind == Paint::Kind::Form) return formed(g, p, random, pixels, draws);
  if (g.kind == Paint::Kind::View) {  // drawn before: what is judged is where it shows and what lies on it
    if (!g.seen || !pixels) throw Refused("a view in what isn't the frame's own pixels");
    const std::size_t at = 3 * (std::size_t(p.y) * std::size_t(g.seen->width) + std::size_t(p.x));
    return {{g.seen->rgb[at], g.seen->rgb[at + 1], g.seen->rgb[at + 2]}, clip(g.fade)};
  }
  if (g.kind == Paint::Kind::Code) return straight(g, g.code->at(through(g.to_gradient, p), {g.to_gradient[0], g.to_gradient[1]}, {g.to_gradient[2], g.to_gradient[3]}, g.box));
  return colour(g, p);
}

// ---- mixing -----------------------------------------------------------------------------------------
double product_of(Blend mode, double cs, double as, double cb, double ab) {  // the page's T
  if (mode == Blend::Multiply) return cs * cb;
  if (mode == Blend::Screen) return cs * ab + cb * as - (cs > as ? cb * as : cb * cs);
  if (mode == Blend::Darken) return cs * ab < cb * as ? cs * ab : cb * as;
  if (mode == Blend::Lighten) return cs * ab > cb * as ? cs * ab : cb * as;
  if (mode == Blend::Difference) return cs * ab > cb * as ? cs * ab - cb * as : cb * as - cs * ab;
  if (mode == Blend::Exclusion) return cs * ab + cb * as - 2 * cs * cb;
  if (as == 0 || ab == 0) return 0;
  const double s = clip(cs / as), b = clip(cb / ab), all = as * ab;
  if (mode == Blend::HardLight) return all * (s > 0.5 ? b + (2 * s - 1) - b * (2 * s - 1) : b * (2 * s));
  if (mode == Blend::ColorDodge) return b == 0 ? 0 : b >= 1 - s ? all : all * b / (1 - s);
  if (mode == Blend::ColorBurn) return b == 1 ? all : 1 - b >= s ? 0 : all * (1 - (1 - b) / s);
  // HardLight with its two pictures exchanged.
  if (mode == Blend::Overlay) return all * (b > 0.5 ? s + (2 * b - 1) - s * (2 * b - 1) : s * (2 * b));
  if (s <= 0.5) return all * (b - (1 - 2 * s) * b * (1 - b));
  return all * (b + (2 * s - 1) * ((b > 0.25 ? std::sqrt(b) : 16 * b * b * b - 12 * b * b + 4 * b) - b));
}
// T for the modes that aren't of each channel alone, W3C's as it writes them, `s` and `b` straight.
struct Three {
  double c[3];
  double lum() const { return 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2]; }
  double low() const { return std::fmin(c[0], std::fmin(c[1], c[2])); }
  double high() const { return std::fmax(c[0], std::fmax(c[1], c[2])); }
  Three lit(double l) const {
    const double d = l - lum();
    Three r{{c[0] + d, c[1] + d, c[2] + d}};
    const double n = r.low(), x = r.high();
    for (double& v : r.c) {
      if (n < 0) v = l + (v - l) * l / (l - n);
      if (x > 1) v = l + (v - l) * (1 - l) / (x - l);
    }
    return r;
  }
  Three spread(double s) const {
    const double n = low(), x = high();
    if (x == n) return {{0, 0, 0}};
    return {{(c[0] - n) / (x - n) * s, (c[1] - n) / (x - n) * s, (c[2] - n) / (x - n) * s}};
  }
};
bool of_three(Blend mode) { return mode == Blend::Hue || mode == Blend::Saturation || mode == Blend::Color || mode == Blend::Luminosity; }
Three three_of(Blend mode, const Three& s, const Three& b) {
  if (mode == Blend::Hue) return s.spread(b.high() - b.low()).lit(b.lum());
  if (mode == Blend::Saturation) return b.spread(s.high() - s.low()).lit(b.lum());
  return mode == Blend::Color ? s.lit(b.lum()) : b.lit(s.lum());
}
// The same in a layer in the world, whose colours may be above white: the modes that the 2D page gives a held quotient
// take the part of each colour that its alpha covers, and what is beyond counts by itself.
double product_above_white(Blend mode, double cs, double as, double cb, double ab) {
  const bool screens = mode == Blend::Screen;
  if (mode == Blend::Multiply || mode == Blend::Darken || mode == Blend::Lighten || mode == Blend::Difference) return product_of(mode, cs, as, cb, ab);
  const double beyond_s = std::fmax(cs - as, 0), beyond_b = std::fmax(cb - ab, 0), s = cs - beyond_s, b = cb - beyond_b;
  return product_of(mode, s, as, b, ab) + beyond_s * ab + beyond_b * (screens ? as : s);
}
Rgba laid(Rgba on, Rgba s, Blend mode, double white) {
  if (mode == Blend::Plus)
    return {std::fmin(on.r + s.r, white), std::fmin(on.g + s.g, white), std::fmin(on.b + s.b, white), on.a};
  if (mode == Blend::PlusLighter) {
    // Two veils that together cover: what of each its alpha covers, up to white, and the light beyond as it is.
    const auto both = [&](double b, double c) {
      if (white == 1) return std::fmin(b + c, 1);
      const double of_b = std::fmin(b, on.a), of_c = std::fmin(c, s.a);
      return std::fmin(of_b + of_c, 1) + (b - of_b) + (c - of_c);
    };
    return {both(on.r, s.r), both(on.g, s.g), both(on.b, s.b), std::fmin(on.a + s.a, 1)};
  }
  if (mode == Blend::Atop) {  // where there is something it lies on it, and nowhere else
    const auto there = [&](double b, double c) { return std::fmin(b - b * s.a + c * on.a, white); };
    return {there(on.r, s.r), there(on.g, s.g), there(on.b, s.b), on.a};
  }
  if (of_three(mode)) {
    const double c[3] = {s.r, s.g, s.b}, b[3] = {on.r, on.g, on.b};
    Three t{{0, 0, 0}}, straight_s, straight_b;
    if (s.a > 0 && on.a > 0) {
      for (int k = 0; k < 3; ++k) straight_s.c[k] = clip(c[k] / s.a), straight_b.c[k] = clip(b[k] / on.a);
      t = three_of(mode, straight_s, straight_b);
    }
    double r[3];
    for (int k = 0; k < 3; ++k) {
      r[k] = c[k] * (1 - on.a) + b[k] * (1 - s.a) + s.a * on.a * t.c[k];
      if (white != 1) r[k] += std::fmax(c[k] - s.a, 0) * on.a + std::fmax(b[k] - on.a, 0) * std::fmin(c[k], s.a);
      r[k] = std::fmin(r[k], white);
    }
    return {r[0], r[1], r[2], std::fmin(s.a + on.a * (1 - s.a), 1)};
  }
  const auto one = [&](double b, double c) {
    if (mode == Blend::Normal) return std::fmin(c + b * (1 - s.a), white);
    return std::fmin(c * (1 - on.a) + b * (1 - s.a) + (white == 1 ? product_of : product_above_white)(mode, c, s.a, b, on.a), white);
  };
  return {one(on.r, s.r), one(on.g, s.g), one(on.b, s.b), std::fmin(s.a + on.a * (1 - s.a), 1)};
}

// Where a tilt has the point `q` that goes to `p`: q = T^-1 (p, 1) up to its size, by Cramer's rule. `ahead`: its third number.
P2 untilted(const std::array<double, 9>& t, P2 p, double& ahead) {
  // t0 x + t1 y + t2 = p.x (t6 x + t7 y + t8), and the same of p.y.
  const double a = t[0] - p.x * t[6], b = t[1] - p.x * t[7], c = p.x * t[8] - t[2];
  const double d = t[3] - p.y * t[6], e = t[4] - p.y * t[7], g = p.y * t[8] - t[5];
  const double det = a * e - b * d;
  const P2 q{(c * e - b * g) / det, (a * g - c * d) / det};
  ahead = t[6] * q.x + t[7] * q.y + t[8];
  return q;
}
// While it lives, what is drawn is seen through a tilt.
struct Tilted {
  P2 own;
  Pixel pixel;
  const Pixel* before = tilted;
  Tilted(const Picture& f, int tilt, P2 p) : own(p) {
    if (tilt < 0) return;
    const auto& t = f.tilts[std::size_t(tilt)];
    double ahead = 0;
    own = untilted(t, p, ahead);
    pixel.centre = {std::floor(p.x) + 0.5, std::floor(p.y) + 0.5};
    pixel.own = untilted(t, pixel.centre, ahead);
    // The slopes there, by differences of the map's own: d(own)/d(p) is the inverse of d(p)/d(own).
    const P2 c = pixel.centre;
    const double a = (t[0] - c.x * t[6]) / ahead, b = (t[3] - c.y * t[6]) / ahead, u = (t[1] - c.x * t[7]) / ahead, v = (t[4] - c.y * t[7]) / ahead;
    const double det = a * v - u * b;
    pixel.near = {v / det, -b / det, -u / det, a / det, 0, 0};
    tilted = &pixel;
  }
  ~Tilted() { tilted = before; }
  Tilted(const Tilted&) = delete;
  Tilted& operator=(const Tilted&) = delete;
};

struct Painter {
  const Picture& f;
  P2 p;
  const std::function<double()>* random;
  bool pixels;
  int draws;
  std::vector<signed char> known;  // by region: covered, not, or not asked yet (-1)
  const double white = f.above_white ? INFINITY : 1;

  bool in(std::uint32_t r) {
    if (known[r] < 0) known[r] = covers(f, r, p) ? 1 : 0;
    return known[r] > 0;
  }
  // The child of `group` that holds `g`, or `group` itself.
  std::uint32_t child(std::uint32_t group, std::uint32_t g) const {
    while (g != group && f.groups[g].parent != group) g = f.groups[g].parent;
    return g;
  }
  // Draws [first, last) are `group`'s.
  Rgba picture(std::uint32_t group, std::size_t first, std::size_t last, Rgba on) {
    double mask = 0;
    while (first < last) {
      const std::uint32_t g = child(group, f.draws[first].group);
      if (g == group) {
        const Draw& d = f.draws[first++];
        bool shows = in(d.region);
        for (std::uint32_t c : d.clips) shows = shows && in(c);
        if (!shows) continue;
        const Tilted there(f, d.tilt, this->p);
        const P2 p = there.own;
        if (d.paint.kind == Paint::Kind::Code) {  // whose colour may be above its alpha
          const auto& m = d.paint.to_gradient;
          Rgba c = d.paint.code->at(through(m, p), {m[0], m[1]}, {m[2], m[3]}, d.paint.box);
          double k = clip(d.alpha);
          std::array<double, 3> of{1, 1, 1};
          if (d.edge) {
            const Straight e = ends(*d.edge, through(d.to_edge, p), {{1, 1, 1}, 1});
            k *= e.a, of = {e.c[0], e.c[1], e.c[2]};
          }
          const double b = k * d.paint.bright;
          on = laid(on, {c.r * of[0] * b, c.g * of[1] * b, c.b * of[2] * b, c.a * k}, Blend::Normal, white);
          continue;
        }
        Straight s = drawn_by(d.paint, p, random, pixels, draws);
        if (d.edge) s = ends(*d.edge, through(d.to_edge, p), s);
        const double a = s.a * clip(d.alpha);
        const double c = a * d.paint.bright;
        on = laid(on, {s.c[0] * c, s.c[1] * c, s.c[2] * c, a}, Blend::Normal, white);
        continue;
      }
      std::size_t next = first;
      while (next < last && child(group, f.draws[next].group) == g) ++next;
      const Rgba s = picture(g, first, next, {});
      first = next;
      if (f.groups[g].is_mask)
        mask = f.groups[g].luminance ? clip(s.r * 0.2126 + s.g * 0.7152 + s.b * 0.0722) : s.a;
      else
        on = laid(on, s, f.groups[g].blend, white);
    }
    if (f.groups[group].unmasked) mask = 1 - mask;
    const double k = clip(f.groups[group].opacity) * (f.groups[group].masked ? mask : 1), kb = k * f.groups[group].bright;
    if (f.groups[group].tinted) {
      const auto& t = f.groups[group].tint;
      return {clip(t[0]) * on.a * kb, clip(t[1]) * on.a * kb, clip(t[2]) * on.a * kb, on.a * k};
    }
    return {on.r * kb, on.g * kb, on.b * kb, on.a * k};
  }
};

}  // namespace

bool covers(const Region& r, P2 p) {
  if (!r.stroke) {
    int n = 0;
    for (const Contour& c : r.contours) {
      std::vector<Curve> all = curves(c);
      if (all.empty()) continue;
      all.push_back({{all.back().q.back(), c.start}});
      for (const Curve& k : all) n += passes(k.q, p, 0);
    }
    return r.even_odd ? n % 2 != 0 : n != 0;
  }
  const double h = r.half_width;
  if (!(h > 0)) return false;
  for (const Contour& c : r.contours) {
    if (!c.widths.empty()) {
      if (in_uneven(r, c, p)) return true;
      continue;
    }
    std::vector<Curve> all = curves(c);
    std::erase_if(all, [](const Curve& k) {
      for (const P2& q : k.q)
        if (!(q == k.q[0])) return false;
      return true;
    });
    if (all.empty()) {
      const P2 q = p - c.start;
      if (r.cap == Cap::Round && dot(q, q) <= h * h) return true;
      if (r.cap == Cap::Square && !c.closed && std::fabs(q.x) <= h && std::fabs(q.y) <= h) return true;
      continue;
    }
    for (std::size_t i = 0; i < all.size(); ++i) {
      if (on_a_normal(all[i], p, h)) return true;
      if (i + 1 < all.size() || c.closed) {
        const Curve& n = all[(i + 1) % all.size()];
        if (in_join(r, p - n.q[0], arrives(all[i]), leaves(n))) return true;
      }
    }
    if (c.closed) continue;
    if (in_cap(r, p - all.front().q[0], -1.0 * leaves(all.front()))) return true;
    if (in_cap(r, p - all.back().q.back(), arrives(all.back()))) return true;
  }
  return false;
}

bool covers(const Picture& f, std::uint32_t region, P2 p) {
  const Region& r = f.regions[region];
  if (r.tilt < 0) return covers(r, p);
  double ahead = 0;
  const P2 q = untilted(f.tilts[std::size_t(r.tilt)], p, ahead);
  return ahead > 0 && covers(r, q);
}

Rgba at_point(const Picture& f, P2 p, bool on_background, const std::function<double()>* random, bool pixels, int draws) {
  Painter w{f, p, random, pixels, draws, std::vector<signed char>(f.regions.size(), -1)};
  const auto& b = f.background;
  return w.picture(0, 0, f.draws.size(), on_background ? Rgba{b[0], b[1], b[2], 1} : Rgba{});
}

}  // namespace palladion::reference
