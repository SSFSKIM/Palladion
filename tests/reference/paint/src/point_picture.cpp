#include "palladion/reference/point_picture.h"

#include <cmath>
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
// The gradient's coordinate at p, or false.
bool coordinate(const Paint& g, P2 p, double& t) {
  const auto& m = g.to_gradient;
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
// An image's colour at a point, or of the picture's pixel that holds it.
Rgba imaged(const Paint& g, P2 p, const std::function<double()>* random, bool pixels) {
  const auto& m = g.to_gradient;
  const auto in = [&](P2 v) { return P2{m[0] * v.x + m[2] * v.y + m[4], m[1] * v.x + m[3] * v.y + m[5]}; };
  if (g.pixelated) return own(g, long(std::floor(in(p).x)), long(std::floor(in(p).y)));
  if (!pixels || g.pointwise) return smoothed(g, in(p));
  const P2 middle = in({std::floor(p.x) + 0.5, std::floor(p.y) + 0.5});
  // The mean over a box that stands as the image does, where the picture's pixel is wider than one of the image's.
  const auto side = [](double c, double s) { return c * c + s * s > 1 ? std::sqrt(c * c + s * s - 1) : 0; };
  const P2 a{side(m[0], m[2]), 0}, b{0, side(m[1], m[3])};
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
Straight colour(const Paint& g, P2 p) {
  if (g.kind == Paint::Kind::Solid) return {{clip(g.color[0]), clip(g.color[1]), clip(g.color[2])}, clip(g.color[3])};
  double t = 0;
  if (!coordinate(g, p, t)) return {{0, 0, 0}, 0};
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

// ---- mixing -----------------------------------------------------------------------------------------
double product_of(Blend mode, double cs, double as, double cb, double ab) {  // the page's T
  if (mode == Blend::Multiply) return cs * cb;
  if (mode == Blend::Screen) return cs * ab + cb * as - (cs > as ? cb * as : cb * cs);
  if (mode == Blend::Darken) return cs * ab < cb * as ? cs * ab : cb * as;
  if (mode == Blend::Lighten) return cs * ab > cb * as ? cs * ab : cb * as;
  if (as == 0 || ab == 0) return 0;
  const double s = clip(cs / as), b = clip(cb / ab), all = as * ab;
  // HardLight with its two pictures exchanged.
  if (mode == Blend::Overlay) return all * (b > 0.5 ? s + (2 * b - 1) - s * (2 * b - 1) : s * (2 * b));
  if (s <= 0.5) return all * (b - (1 - 2 * s) * b * (1 - b));
  return all * (b + (2 * s - 1) * ((b > 0.25 ? std::sqrt(b) : 16 * b * b * b - 12 * b * b + 4 * b) - b));
}
// The same in a layer in the world, whose colours may be above white: the modes that the 2D page gives a held quotient
// take the part of each colour that its alpha covers, and what is beyond counts by itself.
double product_above_white(Blend mode, double cs, double as, double cb, double ab) {
  const bool screens = mode == Blend::Screen;
  if (!screens && mode != Blend::Overlay && mode != Blend::SoftLight) return product_of(mode, cs, as, cb, ab);
  const double beyond_s = std::fmax(cs - as, 0), beyond_b = std::fmax(cb - ab, 0), s = cs - beyond_s, b = cb - beyond_b;
  return product_of(mode, s, as, b, ab) + beyond_s * ab + beyond_b * (screens ? as : s);
}
Rgba laid(Rgba on, Rgba s, Blend mode, double white) {
  if (mode == Blend::Plus)
    return {std::fmin(on.r + s.r, white), std::fmin(on.g + s.g, white), std::fmin(on.b + s.b, white), on.a};
  if (mode == Blend::Atop) {  // where there is something it lies on it, and nowhere else
    const auto there = [&](double b, double c) { return std::fmin(b - b * s.a + c * on.a, white); };
    return {there(on.r, s.r), there(on.g, s.g), there(on.b, s.b), on.a};
  }
  const auto one = [&](double b, double c) {
    if (mode == Blend::Normal) return std::fmin(c + b * (1 - s.a), white);
    return std::fmin(c * (1 - on.a) + b * (1 - s.a) + (white == 1 ? product_of : product_above_white)(mode, c, s.a, b, on.a), white);
  };
  return {one(on.r, s.r), one(on.g, s.g), one(on.b, s.b), std::fmin(s.a + on.a * (1 - s.a), 1)};
}

struct Painter {
  const Picture& f;
  P2 p;
  const std::function<double()>* random;
  bool pixels;
  int draws;
  std::vector<signed char> known;  // by region: covered, not, or not asked yet (-1)
  const double white = f.above_white ? INFINITY : 1;

  bool in(std::uint32_t r) {
    if (known[r] < 0) known[r] = covers(f.regions[r], p) ? 1 : 0;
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
        const Straight s = d.paint.kind == Paint::Kind::Soft    ? drawn_from(d.paint, p, random, draws)
                           : d.paint.kind == Paint::Kind::Image ? straight(d.paint, imaged(d.paint, p, random, pixels))
                                                                : colour(d.paint, p);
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

Rgba at_point(const Picture& f, P2 p, bool on_background, const std::function<double()>* random, bool pixels, int draws) {
  Painter w{f, p, random, pixels, draws, std::vector<signed char>(f.regions.size(), -1)};
  const auto& b = f.background;
  return w.picture(0, 0, f.draws.size(), on_background ? Rgba{b[0], b[1], b[2], 1} : Rgba{});
}

}  // namespace palladion::reference
