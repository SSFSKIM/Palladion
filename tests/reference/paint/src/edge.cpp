#include "edge.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <numbers>

#include "image.h"
#include "outline.h"
#include "trace.h"

namespace palladion::reference::edge {
namespace {

using Affine = std::array<double, 6>;
using mix::after;
using mix::held;
using mix::on;

// The outline is worked with turned by an angle that no drawing has, so that none of its lines is level.
constexpr double kCos = 0.93623468168136, kSin = 0.35137550460171747;
P2 turned(P2 p) { return {kCos * p.x - kSin * p.y, kSin * p.x + kCos * p.y}; }
P2 turned_back(P2 p) { return {kCos * p.x + kSin * p.y, kCos * p.y - kSin * p.x}; }

// The share of the kernel past a straight outline that lies h of its radius from its middle: the integral from h to 1 of
// 16 / (5 pi) (1 - x^2)^(5/2).
double straight(double h) {
  if (h <= -1) return 1;
  if (h >= 1) return 0;
  const double c = 1 - h * h, r = std::sqrt(c);
  return 0.5 - 16 / (5 * std::numbers::pi) * (h * r * (c * c / 6 + 5 * c / 24 + 5.0 / 16) + 5.0 / 16 * std::asin(h));
}
// The h whose share it is.
double depth_of(double share) {
  if (!(share < 1)) return -1;
  if (!(share > 0)) return 1;
  if (share > 0.5) return -depth_of(1 - share);
  double lo = -1, hi = 1, h = 1 - std::pow(share / 1.646, 2.0 / 7);  // as it is near its end
  for (int k = 0; k < 80; ++k) {
    const double off = straight(h) - share;
    (off > 0 ? lo : hi) = h;
    const double c = 1 - h * h, fall = 16 / (5 * std::numbers::pi) * c * c * std::sqrt(c);
    double next = fall > 0 ? h + off / fall : 2;
    if (!(next > lo && next < hi)) next = 0.5 * (lo + hi);
    if (std::fabs(next - h) < 1e-14 || hi - lo < 1e-14) return next;
    h = next;
  }
  return h;
}

struct Piece {  // of the outline's inside: from a up to b
  P2 a, b;
  double by;  // 1: the inside lies to its right; -1: to its left
  double length = 0;
};

// The value of a reader over a box of its coordinates, by the polynomial through its values at n by n of Chebyshev's points.
struct Patch {
  static constexpr int kMost = 12;
  std::uint64_t serial = 0;
  int level = 0, n = 0;  // 0: none; 1: the same everywhere
  P2 centre, half;
  std::array<double, kMost * kMost> v;

  struct Nodes {
    std::array<double, kMost> at, weight;
  };
  static const Nodes& nodes(int n) {
    static const std::array<Nodes, kMost + 1> all = [] {
      std::array<Nodes, kMost + 1> made{};
      for (int m = 1; m <= kMost; ++m)
        for (int k = 0; k < m; ++k) {
          const double a = std::numbers::pi * (k + 0.5) / m;
          made[std::size_t(m)].at[std::size_t(k)] = std::cos(a);
          made[std::size_t(m)].weight[std::size_t(k)] = (k % 2 ? -1 : 1) * std::sin(a);
        }
      return made;
    }();
    return all[std::size_t(n)];
  }
  bool holds(P2 p) const { return std::fabs(p.x - centre.x) <= half.x && std::fabs(p.y - centre.y) <= half.y; }
  double at(P2 p) const {
    if (n == 1) return v[0];
    const Nodes& q = nodes(n);
    std::array<double, kMost> wx, wy;
    const auto weights = [&](double x, std::array<double, kMost>& w) {
      double sum = 0;
      for (std::size_t k = 0; k < std::size_t(n); ++k) {
        const double d = x - q.at[k];
        if (std::fabs(d) < 1e-14) {
          w.fill(0);
          w[k] = 1;
          return;
        }
        sum += w[k] = q.weight[k] / d;
      }
      for (std::size_t k = 0; k < std::size_t(n); ++k) w[k] /= sum;
    };
    weights((p.x - centre.x) / half.x, wx);
    weights((p.y - centre.y) / half.y, wy);
    double sum = 0;
    for (std::size_t j = 0; j < std::size_t(n); ++j) {
      double row = 0;
      for (std::size_t i = 0; i < std::size_t(n); ++i) row += wx[i] * v[j * std::size_t(n) + i];
      sum += wy[j] * row;
    }
    return sum;
  }
};
// A thread's last of each of a few readers.
Patch& patch_of(std::uint64_t serial) {
  thread_local std::array<Patch, 16> last;
  return last[std::size_t(serial % last.size())];
}

}  // namespace

struct Reader::Outline {
  std::once_flag once;
  std::vector<Piece> pieces;
  struct Node {
    P2 low, high;
    std::uint32_t first, count;  // of the pieces, where `right` is 0; else its children are the next node and `right`
    std::uint32_t right;
  };
  std::vector<Node> nodes;

  void make(const Region& region, double tolerance) {
    std::vector<Piece> lines;  // `by`: 1, or -1 where the outline runs down it
    outline::edges(region, tolerance, std::nullopt, [&](std::vector<P2>& q) {
      for (P2& p : q) p = turned(p);
      for (std::size_t k = 0; k < q.size(); ++k) {
        const P2 a = q[k], b = q[(k + 1) % q.size()];
        if (a.y < b.y) lines.push_back({a, b, 1});
        if (a.y > b.y) lines.push_back({b, a, -1});
      }
    });
    std::sort(lines.begin(), lines.end(), [](const Piece& p, const Piece& q) { return p.a.y < q.a.y; });
    const auto x_at = [](const Piece& p, double y) {
      return y <= p.a.y ? p.a.x : y >= p.b.y ? p.b.x : p.a.x + (y - p.a.y) * ((p.b.x - p.a.x) / (p.b.y - p.a.y));
    };
    // Between two heights at which something begins, ends or crosses the lines keep one order.
    std::vector<double> ys;
    for (std::size_t i = 0; i < lines.size(); ++i) {
      const Piece& p = lines[i];
      ys.push_back(p.a.y), ys.push_back(p.b.y);
      const double low = std::min(p.a.x, p.b.x), high = std::max(p.a.x, p.b.x);
      for (std::size_t j = i + 1; j < lines.size() && lines[j].a.y < p.b.y; ++j) {
        const Piece& q = lines[j];
        if (std::min(q.a.x, q.b.x) > high || std::max(q.a.x, q.b.x) < low) continue;
        const double y0 = q.a.y, y1 = std::min(p.b.y, q.b.y), d0 = x_at(p, y0) - x_at(q, y0), d1 = x_at(p, y1) - x_at(q, y1);
        if (d0 * d1 < 0) ys.push_back(y0 + (y1 - y0) * (d0 / (d0 - d1)));
      }
    }
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    struct Open {
      std::size_t line;
      double x = 0, since = 0;
      int by = 0;
    };
    std::vector<Open> open;
    const auto finish = [&](const Open& o, double y) {
      if (o.by == 0) return;
      const Piece& p = lines[o.line];
      const P2 a = o.since <= p.a.y ? p.a : P2{x_at(p, o.since), o.since}, b = y >= p.b.y ? p.b : P2{x_at(p, y), y};
      if (a.y < b.y) pieces.push_back({a, b, double(o.by)});
    };
    std::size_t next = 0;
    for (std::size_t k = 0; k + 1 < ys.size(); ++k) {
      const double y0 = ys[k], y1 = ys[k + 1], middle = 0.5 * (y0 + y1);
      std::erase_if(open, [&](const Open& o) {
        if (lines[o.line].b.y > y0) return false;
        finish(o, y0);
        return true;
      });
      for (; next < lines.size() && lines[next].a.y <= y0; ++next) open.push_back({next, 0, y0, 0});
      for (Open& o : open) o.x = x_at(lines[o.line], middle);
      std::stable_sort(open.begin(), open.end(), [](const Open& p, const Open& q) { return p.x < q.x; });
      int wind = 0;
      const auto in = [&] { return region.even_odd ? wind % 2 != 0 : wind != 0; };
      for (Open& o : open) {
        const bool before = in();
        wind += int(lines[o.line].by);
        const int by = int(in()) - int(before);
        if (by == o.by) continue;
        finish(o, y0);
        o.by = by;
        o.since = y0;
      }
    }
    if (!ys.empty())
      for (const Open& o : open) finish(o, ys.back());
    for (Piece& p : pieces) p.length = std::sqrt(dot(p.b - p.a, p.b - p.a));
    if (!pieces.empty()) split(0, std::uint32_t(pieces.size()));
  }

  std::uint32_t split(std::uint32_t first, std::uint32_t count) {
    Node n{{INFINITY, INFINITY}, {-INFINITY, -INFINITY}, first, count, 0};
    for (std::uint32_t k = first; k < first + count; ++k)
      for (P2 p : {pieces[k].a, pieces[k].b})
        n.low = {std::min(n.low.x, p.x), std::min(n.low.y, p.y)}, n.high = {std::max(n.high.x, p.x), std::max(n.high.y, p.y)};
    const std::uint32_t me = std::uint32_t(nodes.size());
    nodes.push_back(n);
    if (count <= 4) return me;
    const bool wide = n.high.x - n.low.x > n.high.y - n.low.y;
    const auto from = pieces.begin() + std::ptrdiff_t(first);
    std::nth_element(from, from + count / 2, from + count, [&](const Piece& p, const Piece& q) {
      return wide ? p.a.x + p.b.x < q.a.x + q.b.x : p.a.y + p.b.y < q.a.y + q.b.y;
    });
    split(first, count / 2);
    const std::uint32_t right = split(first + count / 2, count - count / 2);
    nodes[me].right = right;
    return me;
  }
  // fn of each piece in the nodes that `want` takes, until it says false.
  template <class Want, class F>
  void each(Want&& want, F&& fn) const {
    if (nodes.empty()) return;
    std::array<std::uint32_t, 64> stack;
    std::size_t n = 0;
    stack[n++] = 0;
    while (n > 0) {
      const std::uint32_t k = stack[--n];
      const Node& q = nodes[k];
      if (!want(q)) continue;
      if (q.right != 0) {
        stack[n++] = k + 1;
        stack[n++] = q.right;
        continue;
      }
      for (std::uint32_t i = q.first; i < q.first + q.count; ++i)
        if (!fn(pieces[i])) return;
    }
  }
  static double apart2(const Node& n, P2 p) {
    const double x = std::max({n.low.x - p.x, p.x - n.high.x, 0.0}), y = std::max({n.low.y - p.y, p.y - n.high.y, 0.0});
    return x * x + y * y;
  }
  static double apart2(const Piece& e, P2 p) {
    const P2 d = e.b - e.a, q = p - e.a;
    const double l2 = dot(d, d), k = l2 > 0 ? std::clamp(dot(q, d) / l2, 0.0, 1.0) : 0;
    const P2 off = q - k * d;
    return dot(off, off);
  }
  // How far p lies to the right of a piece's line, times the piece's length: also what says on which side it is.
  static double right_of(const Piece& e, P2 p) { return cross(p - e.a, e.b - e.a); }

  // p turned.
  bool inside(P2 p) const {
    double n = 0;
    each([&](const Node& q) { return q.low.y <= p.y && q.high.y > p.y && q.low.x <= p.x; },
         [&](const Piece& e) {
           if (e.a.y <= p.y && p.y < e.b.y && right_of(e, p) > 0) n += e.by;
           return true;
         });
    return n > 0.5;
  }
  bool near(P2 p, double reach) const {
    bool found = false;
    each([&](const Node& q) { return apart2(q, p) <= reach * reach; }, [&](const Piece& e) { return !(found = apart2(e, p) <= reach * reach); });
    return found;
  }
  // The share of the kernel about p that lies inside. With m(r) the kernel's share within r of its radius, the field
  // q (m - 1) / (2 pi r^2) has the kernel as its divergence but for p itself, and is nothing on the circle: the share is
  // whether p is inside, and the field's flow through the outline within the circle, m - 1 being -(1 - r^2)^3.
  double share(P2 p, double radius) const {
    const double in = inside(p) ? 1 : 0;
    if (!(radius > 0)) return in;
    double sum = 0;
    each([&](const Node& q) { return apart2(q, p) < radius * radius; },
         [&](const Piece& e) {
           const P2 way = e.b - e.a;
           const double length = e.length, h = right_of(e, p) / (length * radius);
           const double half2 = 1 - h * h;
           if (!(half2 > 0) || h == 0) return true;
           const double half = std::sqrt(half2);
           const double from = dot(e.a - p, way) / (length * radius);
           const double u0 = std::max(from, -half), u1 = std::min(from + length / radius, half);
           if (!(u0 < u1)) return true;
           const double angle = std::atan2(h * (u1 - u0), h * h + u0 * u1), h2 = h * h;
           const auto rest = [&](double u) {
             const double u2 = u * u;
             return u * (-3 + 3 * h2 - h2 * h2 + u2 * (1 - 2 * h2 / 3 - u2 / 5));
           };
           sum -= e.by * (angle + h * (rest(u1) - rest(u0)));
           return true;
         });
    // On an outline itself rounding may take p for inside in one place and for outside in the other.
    double share = in + sum / (2 * std::numbers::pi);
    if (share > 1.25) share -= 1;
    if (share < -0.25) share += 1;
    return held(share);
  }
};

Reader::Reader(const SoftEdge& edge, double near) : edge_(edge), near_(near), outlines_(std::make_unique<std::array<Outline, 16>>()) {
  widest_ = edge.places.empty() ? 1 : 0;
  for (const auto& p : edge.places) widest_ = std::max(widest_, p.share);
  widest_ *= std::max(edge.softness, 0.0);
  by_depth_ = !edge.stops.empty() || grained();
  static std::atomic<std::uint64_t> serial{0};
  serial_ = ++serial;
  // Beside a wide kernel the chords may lie farther off: a line that is off by a part of its radius changes the share by as much at most.
  double least = edge.places.empty() ? 1 : INFINITY;
  for (const auto& p : edge.places) least = std::min(least, p.share);
  near_ = std::max(near_, 1e-4 * least * std::max(edge.softness, 0.0));
  if (grained()) light_ = image::Light::of(edge.image, edge.wrap);
  if (edge.net) net_.emplace(*edge.net);
  if (!edge.stops.empty()) ramp_.emplace(edge.stops, edge.space, edge.premultiplied);
}
Reader::~Reader() = default;

const Reader::Outline& Reader::outline(int level) const {
  level = std::clamp(level, 0, 15);
  Outline& o = (*outlines_)[std::size_t(level)];
  std::call_once(o.once, [&] { o.make(edge_.outline, near_ * std::pow(0.25, level)); });
  return o;
}

// Half the edge's width at p: a mean over the places, each counting by 1 / its distance squared.
double Reader::radius(P2 p) const {
  const double all = 0.5 * std::max(edge_.softness, 0.0);
  if (edge_.places.empty()) return all;
  double sum = 0, weight = 0;
  for (const auto& q : edge_.places) {
    const P2 d = q.at - p;
    const double d2 = dot(d, d);
    if (d2 == 0) return all * q.share;
    sum += q.share / d2;
    weight += 1 / d2;
  }
  return all * (sum / weight);
}

double Reader::share(P2 p, int level) const { return outline(level).share(turned(p), radius(p)); }

// The share at p, or the depth, -1/2 to 1/2, where that counts.
double Reader::directly(P2 p, int level) const {
  const double v = share(p, level);
  return by_depth_ ? 0.5 * depth_of(v) : v;
}
double Reader::value(P2 p, int level) const {
  const Patch& q = patch_of(serial_);
  return q.serial == serial_ && q.level == level && q.n > 0 && q.holds(p) ? q.at(p) : directly(p, level);
}
void Reader::make_patch(P2 centre, P2 half, int level) const {
  Patch& q = patch_of(serial_);
  q.serial = serial_;
  q.level = level;
  q.centre = centre;
  q.half = (1 + 1e-9) * half;
  q.n = 0;
  if (!(half.x > 0 && half.y > 0)) return;
  const double reach = std::hypot(q.half.x, q.half.y);
  if (!outline(level).near(turned(centre), reach + 0.5 * widest_)) {
    q.v[0] = directly(centre, level);
    q.n = 1;
    return;
  }
  if (!(radius(centre) > reach)) return;
  // The depth goes as evenly as the outline is straight, but for where it stops at either end; the share everywhere.
  const double enough = 4e-6 * std::pow(0.25, std::min(level, 3));
  constexpr std::array<P2, 7> tests{{{0.97, 0.93}, {-0.95, 0.98}, {0.99, -0.94}, {-0.96, -0.97}, {0.31, -0.12}, {-0.52, 0.41}, {0.08, 0.71}}};
  std::array<double, 7> want;
  for (std::size_t k = 0; k < tests.size(); ++k) {
    want[k] = directly({q.centre.x + tests[k].x * q.half.x, q.centre.y + tests[k].y * q.half.y}, level);
    if (by_depth_ && !(std::fabs(want[k]) < 0.5)) return;
  }
  for (const int n : {4, 7, 12}) {
    const auto& at = Patch::nodes(n).at;
    for (int j = 0; j < n; ++j)
      for (int i = 0; i < n; ++i) {
        double& v = q.v[std::size_t(j * n + i)];
        v = directly({q.centre.x + at[std::size_t(i)] * q.half.x, q.centre.y + at[std::size_t(j)] * q.half.y}, level);
        if (by_depth_ && !(std::fabs(v) < 0.5)) return;
      }
    q.n = n;
    double worst = 0;
    for (std::size_t k = 0; k < tests.size(); ++k)
      worst = std::max(worst, std::fabs(q.at({q.centre.x + tests[k].x * q.half.x, q.centre.y + tests[k].y * q.half.y}) - want[k]));
    if (worst <= enough) return;
    q.n = 0;
    if (worst > 1e4 * enough) return;  // more points won't do
  }
}

// The depth at p, moved by the grain and not yet divided by 1 less its strength.
double Reader::moved(P2 p, int level) const {
  const double t = value(p, level);
  if (!grained() || !(t > -0.5 && t < 0.5)) return t;
  return t + held(edge_.grain) * (light_->at(on(to_image(p), p)) - 0.5);
}

Reader::By Reader::at(P2 p, int level) const {
  if (!by_depth_) return {{1, 1, 1}, held(value(p, level))};
  double t = value(p, level);
  if (grained() && t > -0.5 && t < 0.5) {  // what lies all inside or outside has no grain
    const double s = held(edge_.grain);
    t = moved(p, level);
    t = s < 1 ? std::clamp(t / (1 - s), -0.5, 0.5) : t < 0 ? -0.5 : 0.5;
  }
  if (t >= 0.5) return {};
  if (!ramp_) return {{1, 1, 1}, straight(2 * t)};
  const auto [v, a] = ramp_->at((t - edge_.from) / (edge_.to - edge_.from));
  return {v, a};
}

Affine Reader::to_image(P2 p) const { return net_ ? after(edge_.to_image, net_->map(net_->triangle(p))) : edge_.to_image; }

namespace {
double reach_of(P2 low, P2 high, const Affine& m) {  // the farthest corner from the middle
  const P2 h = 0.5 * (high - low);
  return std::max(std::hypot(m[0] * h.x + m[2] * h.y, m[1] * h.x + m[3] * h.y), std::hypot(m[0] * h.x - m[2] * h.y, m[1] * h.x - m[3] * h.y));
}
}  // namespace

// Half a box in the pixels of the grain's image, as the finest of the net's triangles in it has them; and the sides of those,
// where the grain may jump or bend.
double Reader::fineness(P2 low, P2 high, const Affine& m, std::vector<std::pair<P2, P2>>& lines) const {
  const auto of = [&](const Affine& to) {
    const Affine a = after(to, m);
    return 0.5 * std::max(std::fabs(a[0]) * (high.x - low.x) + std::fabs(a[2]) * (high.y - low.y), std::fabs(a[1]) * (high.x - low.x) + std::fabs(a[3]) * (high.y - low.y));
  };
  double fine = of(to_image(on(m, 0.5 * (low + high))));
  if (!net_) return fine;
  NetReader::Shown shown = net_->shown(low, high, m);
  for (const std::uint32_t k : shown.triangles) fine = std::max(fine, of(after(edge_.to_image, net_->map(k))));
  lines = std::move(shown.edges);
  return fine;
}

bool Reader::nothing(P2 low, P2 high, const Affine& m) const {
  const P2 centre = turned(on(m, 0.5 * (low + high)));
  const Outline& o = outline(0);
  return !o.near(centre, reach_of(low, high, m) + 0.5 * widest_ + near_) && !o.inside(centre);
}

double Reader::seams(P2 low, P2 high, const Affine& m, int level, std::vector<std::pair<P2, P2>>& chords) const {
  const P2 centre = on(m, 0.5 * (low + high));
  const double reach = reach_of(low, high, m);
  const Outline& o = outline(level);
  const P2 size = 0.5 * (high - low);
  make_patch(centre, {std::fabs(m[0]) * size.x + std::fabs(m[2]) * size.y, std::fabs(m[1]) * size.x + std::fabs(m[3]) * size.y}, level);
  if (!o.near(turned(centre), reach + 0.5 * widest_ + near_)) return 0;
  double many = 0;
  const auto place = [&](double u, double v) { return P2{low.x + u * (high.x - low.x), low.y + v * (high.y - low.y)}; };
  // Half the box, in the grain's pixels, of which two and a half are a period.
  std::vector<std::pair<P2, P2>> sides;
  const double fine = grained() ? fineness(low, high, m, sides) : 0;
  if (fine > 0.5) many = fine / 1.25;
  const double det = m[0] * m[3] - m[1] * m[2];
  const auto home = [&](P2 p) {  // to the box's coordinates
    const double x = p.x - m[4], y = p.y - m[5];
    return P2{(m[3] * x - m[2] * y) / det, (m[0] * y - m[1] * x) / det};
  };
  const auto back = [&](P2 p) { return home(turned_back(p)); };
  constexpr std::size_t kMostSides = 32;
  if (sides.size() > kMostSides) many = std::max(many, std::sqrt(double(sides.size())));
  else
    for (const auto& [p, q] : sides) chords.emplace_back(home(p), home(q));

  std::array<double, 9> widths;
  for (std::size_t k = 0; k < 9; ++k) widths[k] = radius(on(m, place(0.5 * double(k % 3), 0.5 * double(k / 3))));
  const auto [least, most] = std::minmax_element(widths.begin(), widths.end());
  // Where the edge is narrow against the box: the outline, and lines beside it.
  if (*least < 3 * reach) {
    constexpr std::size_t kMost = 32;
    std::vector<Piece> found;
    const double about = reach + std::min(*most, reach);
    const P2 c = turned(centre);
    o.each([&](const Outline::Node& q) { return Outline::apart2(q, c) <= about * about; },
           [&](const Piece& e) {
             if (Outline::apart2(e, c) <= about * about) found.push_back(e);
             return found.size() <= kMost;
           });
    if (found.size() > kMost) {
      many = std::max(many, std::sqrt(double(found.size())));
    } else {
      const bool beside = *least < reach && found.size() <= 6;
      for (const Piece& e : found) {
        chords.emplace_back(back(e.a), back(e.b));
        const P2 way = e.b - e.a;
        const double l = std::hypot(way.x, way.y), k = l > 0 ? std::clamp(dot(c - e.a, way) / (l * l), 0.0, 1.0) : 0;
        const double r = radius(turned_back(e.a + k * way));
        if (!beside || !(l > 0) || !(r > 0)) continue;
        const P2 along = (r / l) * way, n{-along.y, along.x};
        for (const double off : {-1.0, -0.5, 0.5, 1.0}) chords.emplace_back(back(e.a - along + off * n), back(e.b + along + off * n));
      }
    }
  }

  // Where the depth passes a stop the colour bends, or jumps.
  if (!by_depth_) return many;
  const double s = grained() ? held(edge_.grain) : 0;
  std::vector<double> levels;
  if (s == 1) {
    levels.push_back(0);
  } else {
    if (ramp_)
      for (const auto& q : edge_.stops) {
        const double t = edge_.from + q.place * (edge_.to - edge_.from);
        if (t > -0.4999 && t < 0.4999 && (levels.empty() || levels.back() != t * (1 - s))) levels.push_back(t * (1 - s));
      }
    levels.push_back(-0.4999 * (1 - s)), levels.push_back(0.4999 * (1 - s));
  }
  const auto value = [&](P2 at) { return moved(on(m, at), level); };
  const std::vector<double> nine = grid_of(low, high, 2, value);
  const auto [lo, hi] = std::minmax_element(nine.begin(), nine.end());
  // Between those nine points a grain may be anything.
  const double pad = 0.25 * (*hi - *lo) + (fine > 0.25 ? s : 0);
  std::erase_if(levels, [&](double v) { return !(v > *lo - pad && v < *hi + pad); });
  if (levels.empty() || (s < 1 && fine <= 0.25 && *hi - *lo < 0.02 * (1 - s))) return many;
  constexpr double kMostFine = 4;
  if (fine > kMostFine) return many;
  const std::size_t n = (std::size_t(8) << std::min(level, 3)) * std::size_t(std::max(1.0, std::ceil(fine)));
  std::vector<double> grid = grid_of(low, high, n, value);
  double less = 0;
  const std::size_t before = chords.size();
  for (const double v : levels) {
    for (double& g : grid) g -= v - less;
    less = v;
    trace(low, high, n, grid, [&](P2 p) { return value(p) - v; }, chords);
  }
  if (chords.size() - before > 24 * n) chords.resize(before), many = std::max(many, 2.0);
  return many;
}

}  // namespace palladion::reference::edge
