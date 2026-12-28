#include "through.h"

#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <tuple>
#include <unordered_map>

#include "sweep.h"

namespace palladion::daemon::lint {

namespace {

using eval::Mat4;

// Lengths in the picture are parts of its height.
constexpr double kSeen = .015;        // a shorter line is not looked at
constexpr double kLine = kThroughLine, kDeep = .02;
constexpr double kRound = .65, kOpposite = .15;  // of the line: along faces of each solid that have so much of it opposite them
constexpr double kAgainst = .6;       // of the motion, square to the faces of one of them
constexpr double kMoves = .03;        // that they move against each other within a second while they are seen to cross
constexpr double kLasts = 4;          // seconds
constexpr double kApart = .01;        // of the smaller one's size
constexpr double kAtRest = .1;        // of the greatest speed they had against each other
constexpr double kStill = 2e-4;       // less against each other in a fifteenth of a second is no motion
constexpr double kNews = .01;         // so far they move against each other between two looks
constexpr std::size_t kCrowd = 1000;  // copies in the picture

/// Calls `f(triangle of a, triangle of b)` for those whose boxes are no further apart than `within`, until it returns true.
template <class F>
bool near_triangles(const Solid& a, const Solid& b, double within, F&& f) {
  const Shape::Tree &x = a.shape->tree(), &y = b.shape->tree();
  const auto back = inverse_of(a.world);
  if (x.nodes.empty() || y.nodes.empty() || !back) return false;
  const Mat4 into_a = times(*back, b.world);
  const Mat4& m = *back;
  // and what rounding may take from a box that only touches
  const double grow = 1e-12 * (x.nodes[0].box.across() + length(x.nodes[0].box.lo)) + within * std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2] + m[4] * m[4] + m[5] * m[5] + m[6] * m[6] + m[8] * m[8] + m[9] * m[9] + m[10] * m[10]);
  const double scale_a = std::cbrt(std::fabs(volume_of(a.world))), scale_b = std::cbrt(std::fabs(volume_of(b.world)));
  std::vector<std::pair<std::uint32_t, std::uint32_t>> stack{{0, 0}};
  while (!stack.empty()) {
    const auto [i, j] = stack.back();
    stack.pop_back();
    const Shape::Node &p = x.nodes[i], &q = y.nodes[j];
    if (!p.box.meets(q.box.by(into_a), grow)) continue;
    if (p.count && q.count) {
      std::array<Box3, 4> others;  // of a leaf's triangles
      for (std::uint32_t l = 0; l < q.count; ++l)
        for (const V3 v : b.shape->triangle(y.order[q.first + l])) others[l].add(point_by(into_a, v));
      for (std::uint32_t k = 0; k < p.count; ++k) {
        Box3 own;
        for (const V3 v : a.shape->triangle(x.order[p.first + k])) own.add(v);
        for (std::uint32_t l = 0; l < q.count; ++l)
          if (own.meets(others[l], grow) && f(x.order[p.first + k], y.order[q.first + l])) return true;
      }
    } else if (q.count || (!p.count && p.box.across() * scale_a >= q.box.across() * scale_b)) {
      stack.emplace_back(p.second, j), stack.emplace_back(i + 1, j);
    } else {
      stack.emplace_back(i, q.second), stack.emplace_back(i, j + 1);
    }
  }
  return false;
}

/// The piece of line in which two triangles cross; false where they do not, or lie in one plane.
bool cross_line(const std::array<V3, 3>& s, const std::array<V3, 3>& t, V3& from, V3& to) {
  const auto one_side = [](const std::array<V3, 3>& of, const std::array<V3, 3>& p) {
    const V3 n = cross(of[1] - of[0], of[2] - of[0]);
    int above = 0, below = 0;
    for (const V3 v : p) {
      const double d = dot(n, v - of[0]);
      above += d > 0, below += d < 0;
    }
    return above == 3 || below == 3;
  };
  if (one_side(t, s) || one_side(s, t)) return false;
  std::array<V3, 6> hit;
  std::size_t hits = 0;
  const auto pierce = [&](V3 p, V3 q, const std::array<V3, 3>& t) {
    const V3 n = cross(t[1] - t[0], t[2] - t[0]);
    const double a = dot(n, p - t[0]), b = dot(n, q - t[0]);
    if ((a > 0) == (b > 0) || a == b) return;
    const V3 at = p + (q - p) * (a / (a - b));
    for (std::size_t k = 0; k < 3; ++k)
      if (dot(n, cross(t[(k + 1) % 3] - t[k], at - t[k])) < 0) return;
    hit[hits++] = at;
  };
  for (std::size_t k = 0; k < 3; ++k) pierce(s[k], s[(k + 1) % 3], t), pierce(t[k], t[(k + 1) % 3], s);
  double best = 0;
  for (std::size_t i = 0; i < hits; ++i)
    for (std::size_t j = i + 1; j < hits; ++j)
      if (const double l = length(hit[i] - hit[j]); l > best) best = l, from = hit[i], to = hit[j];
  return best > 0;
}

double distance(V3 p, const std::array<V3, 3>& t) {
  const V3 ab = t[1] - t[0], ac = t[2] - t[0], ap = p - t[0], bp = p - t[1], cp = p - t[2];
  const double d1 = dot(ab, ap), d2 = dot(ac, ap), d3 = dot(ab, bp), d4 = dot(ac, bp), d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d1 <= 0 && d2 <= 0) return length(ap);
  if (d3 >= 0 && d4 <= d3) return length(bp);
  if (d6 >= 0 && d5 <= d6) return length(cp);
  const double vc = d1 * d4 - d3 * d2, vb = d5 * d2 - d1 * d6, va = d3 * d6 - d5 * d4;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) return length(ap - ab * (d1 / (d1 - d3)));
  if (vb <= 0 && d2 >= 0 && d6 <= 0) return length(ap - ac * (d2 / (d2 - d6)));
  if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return length(bp - (t[2] - t[1]) * ((d4 - d3) / ((d4 - d3) + (d5 - d6))));
  const V3 n = cross(ab, ac);
  const double l = length(n);
  return l > 0 ? std::fabs(dot(n, ap)) / l : std::numeric_limits<double>::infinity();
}
double distance(V3 p, V3 q, V3 r, V3 s) {  // between two pieces of line
  const V3 d1 = q - p, d2 = s - r, w = p - r;
  const double a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, w), c = dot(d1, w), b = dot(d1, d2), den = a * e - b * b;
  double u = den > 1e-18 * a * e && den > 0 ? std::clamp((b * f - c * e) / den, 0., 1.) : 0, v = e > 0 ? (b * u + f) / e : 0;
  if (v < 0) v = 0, u = a > 0 ? std::clamp(-c / a, 0., 1.) : 0;
  else if (v > 1) v = 1, u = a > 0 ? std::clamp((b - c) / a, 0., 1.) : 0;
  return length(w + d1 * u - d2 * v);
}
double distance(const std::array<V3, 3>& s, const std::array<V3, 3>& t) {
  double d = std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i < 3; ++i) {
    d = std::min({d, distance(s[i], t), distance(t[i], s)});
    for (std::size_t j = 0; j < 3; ++j) d = std::min(d, distance(s[i], s[(i + 1) % 3], t[j], t[(j + 1) % 3]));
  }
  return d;
}

bool cross_at_all(const Solid& a, const Solid& b) {
  V3 from, to;
  return near_triangles(a, b, 0, [&](std::uint32_t i, std::uint32_t j) { return cross_line(a.triangle(i), b.triangle(j), from, to); });
}
bool stand_apart(const Solid& a, const Solid& b) {
  const Box3 x = a.shape->box().by(a.world), y = b.shape->box().by(b.world);
  const double gap = kApart * std::min(x.across(), y.across());
  if (!x.meets(y, gap)) return true;
  if (a.shape->tree().nodes.empty() || b.shape->tree().nodes.empty()) return false;  // one is not there yet
  return !near_triangles(a, b, gap, [&](std::uint32_t i, std::uint32_t j) {
    const auto s = a.triangle(i), t = b.triangle(j);
    V3 from, to;
    return distance(s, t) <= gap || cross_line(s, t, from, to);  // the latter through the middle of a large one
  });
}

/// The three directions that the squares of some vectors make, any one first.
struct Spread {
  std::array<double, 6> sum{};  // xx yy zz xy xz yz
  void add(V3 n, double weight) {
    sum[0] += weight * n.x * n.x, sum[1] += weight * n.y * n.y, sum[2] += weight * n.z * n.z;
    sum[3] += weight * n.x * n.y, sum[4] += weight * n.x * n.z, sum[5] += weight * n.y * n.z;
  }
  std::array<V3, 3> axes() const {  // Jacobi's
    double a[3][3] = {{sum[0], sum[3], sum[4]}, {sum[3], sum[1], sum[5]}, {sum[4], sum[5], sum[2]}}, v[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const double small = 1e-14 * (sum[0] + sum[1] + sum[2]);
    for (int sweep = 0; sweep < 16; ++sweep)
      for (int p = 0; p < 2; ++p)
        for (int q = p + 1; q < 3; ++q) {
          if (!(std::fabs(a[p][q]) > small)) continue;
          const double h = (a[q][q] - a[p][p]) / (2 * a[p][q]), t = (h < 0 ? -1 : 1) / (std::fabs(h) + std::sqrt(h * h + 1)), c = 1 / std::sqrt(t * t + 1), s = t * c;
          const auto turn = [&](double& x, double& y) { std::tie(x, y) = std::pair(c * x - s * y, s * x + c * y); };
          for (int k = 0; k < 3; ++k) turn(a[k][p], a[k][q]);
          for (int k = 0; k < 3; ++k) turn(a[p][k], a[q][k]);
          for (int k = 0; k < 3; ++k) turn(v[k][p], v[k][q]);
        }
    return {V3{v[0][0], v[1][0], v[2][0]}, V3{v[0][1], v[1][1], v[2][1]}, V3{v[0][2], v[1][2], v[2][2]}};
  }
};

/// Where two solids meet at an instant.
struct Meeting {
  struct Piece {
    V3 from, to;
    std::uint32_t in_a, in_b;  // the triangles
    V3 out_a, out_b;           // the ways they face
  };
  std::vector<Piece> pieces;

  Meeting(const Solid& a, const Solid& b) {
    near_triangles(a, b, 0, [&](std::uint32_t i, std::uint32_t j) {
      const auto s = a.triangle(i), t = b.triangle(j);
      Piece p{{}, {}, i, j, {}, {}};
      if (!cross_line(s, t, p.from, p.to)) return false;
      p.out_a = unit(cross(s[1] - s[0], s[2] - s[0])), p.out_b = unit(cross(t[1] - t[0], t[2] - t[0]));
      pieces.push_back(p);
      return pieces.size() >= 200000;
    });
  }

  /// Which unbroken line each piece is part of.
  std::vector<std::uint32_t> lines() const {
    std::vector<std::uint32_t> up(pieces.size());
    for (std::uint32_t i = 0; i < up.size(); ++i) up[i] = i;
    const auto root = [&](std::uint32_t i) {
      while (up[i] != i) i = up[i] = up[up[i]];
      return i;
    };
    Box3 all;
    for (const Piece& p : pieces) all.add(p.from), all.add(p.to);
    // Ends meet that are in one cell of a fine grid, or beside its wall a sixteenth of a cell from each other.
    const double cell = std::max(all.across() * 3e-5, 1e-300);
    const auto name = [](std::int64_t x, std::int64_t y, std::int64_t z) { return (std::uint64_t(x) * 0x9E3779B97F4A7C15u ^ std::uint64_t(y)) * 0xBF58476D1CE4E5B9u ^ std::uint64_t(z) * 0x94D049BB133111EBu; };
    std::unordered_map<std::uint64_t, std::uint32_t> ends;
    ends.reserve(2 * pieces.size());
    for (std::uint32_t i = 0; i < pieces.size(); ++i)
      for (const V3 end : {pieces[i].from, pieces[i].to}) {
        const V3 at = (end - all.lo) * (1 / cell);
        const std::array<double, 3> own{std::floor(at.x), std::floor(at.y), std::floor(at.z)}, in{at.x - own[0], at.y - own[1], at.z - own[2]};
        const auto beside = [&](std::size_t k) { return in[k] < 1. / 16 ? -1 : in[k] > 15. / 16 ? 1 : 0; };
        for (int k = 0; k < 8; ++k) {
          if ((k & 1 && !beside(0)) || (k & 2 && !beside(1)) || (k & 4 && !beside(2))) continue;
          const auto w = ends.find(name(std::int64_t(own[0]) + (k & 1 ? beside(0) : 0), std::int64_t(own[1]) + (k & 2 ? beside(1) : 0), std::int64_t(own[2]) + (k & 4 ? beside(2) : 0)));
          if (w != ends.end()) up[root(i)] = root(w->second);
        }
        ends[name(std::int64_t(own[0]), std::int64_t(own[1]), std::int64_t(own[2]))] = i;
      }
    for (std::uint32_t i = 0; i < up.size(); ++i) up[i] = root(i);
    return up;
  }

  /// How much of the line runs along faces that have some opposite them along it: all of it round a bar or through a wall,
  /// none where one only dips into the other. All of it too on a solid that has no other side of its own behind the places.
  double round(const Solid& solid, bool first) const {
    const auto back = inverse_of(solid.world);
    double total = 0;
    for (const Piece& p : pieces) total += length(p.to - p.from);
    if (!back || !(total > 0)) return 0;
    constexpr std::size_t kLooks = 48;  // evenly along it
    std::vector<V3> ways;
    std::size_t bare = 0;
    const double off = 1e-4 * solid.shape->box().by(solid.world).across();
    double along = 0;
    for (const Piece& p : pieces) {
      along += length(p.to - p.from);
      const V3 n = first ? p.out_a : p.out_b, at = (p.from + p.to) * .5;
      for (; ways.size() < kLooks && along >= (double(ways.size()) + .5) / kLooks * total; ways.push_back(n))
        if (ways.size() % 4 == 0)
          bare += !solid.shape->ahead(point_by(*back, at + n * off), way_by(*back, n)) && !solid.shape->ahead(point_by(*back, at - n * off), way_by(*back, n * -1));
    }
    if (bare * 8 > ways.size()) return 1;
    std::size_t opposed = 0;
    for (const V3 a : ways) {
      std::size_t facing = 0;
      for (const V3 b : ways) facing += dot(a, b) < -.5;
      opposed += double(facing) >= kOpposite * double(ways.size());
    }
    return ways.empty() ? 0 : double(opposed) / double(ways.size());
  }

  /// The height of the picture where they meet.
  double tall(const View& view) const { return view.tall(view.see((pieces[0].from + pieces[0].to) * .5).depth); }

  /// Whether moving `a` by `far`, one way or another, would free it.
  bool freed(const Solid& a, const Solid& b, double far) const {
    Spread of_a, of_b;
    for (const Piece& p : pieces) of_a.add(p.out_a, length(p.to - p.from)), of_b.add(p.out_b, length(p.to - p.from));
    for (const Spread& s : {of_a, of_b})
      for (const V3 way : s.axes())
        for (const double sign : {1., -1.}) {
          Solid moved = a;
          moved.world[12] += sign * far * way.x, moved.world[13] += sign * far * way.y, moved.world[14] += sign * far * way.z;
          if (!cross_at_all(moved, b)) return true;
        }
    return false;
  }
};

/// Where a place of a solid's triangle is when the solid stands as `then`.
std::optional<V3> carried(const Solid& now, const Solid& then, std::uint32_t triangle, V3 place) {
  if (now.shape->triangles() != then.shape->triangles()) return std::nullopt;
  const auto p = now.triangle(triangle), q = then.triangle(triangle);
  const V3 n = cross(p[1] - p[0], p[2] - p[0]);
  const double nn = dot(n, n);
  if (!(nn > 0)) return std::nullopt;
  const double v = dot(cross(place - p[0], p[2] - p[0]), n) / nn, w = dot(cross(p[1] - p[0], place - p[0]), n) / nn;
  return q[0] + (q[1] - q[0]) * v + (q[2] - q[0]) * w;
}

/// Two solids at an instant, and a step later, as the camera sees them.
struct Fact {
  std::int64_t frame = 0;
  double line = 0;   // the longest unbroken one that is seen
  double moved = -1;  // against each other, to the next step; below 0 where there is none
  bool enough = false;
  double x = 0, y = 0;
};

/// How far two solids move against each other where they meet, and how much of that is square to the faces of one of them:
/// a plate that goes through a wall moves along its own faces, an axle in its bearing along both.
std::pair<double, double> motion(const Meeting& m, const View& view, const Solid& a, const Solid& b, const Solid* a_then, const Solid* b_then) {
  if (!a_then || !b_then || m.pieces.empty()) return {-1, 0};
  a_then->shape->whole(), b_then->shape->whole();
  double far = 0, square_a = 0, square_b = 0, steps = 0, all = 0;
  constexpr std::size_t kLooks = 24;
  for (std::size_t i = 0; i < kLooks; ++i) {
    const Meeting::Piece& p = m.pieces[i * m.pieces.size() / kLooks];
    const V3 at = (p.from + p.to) * .5;
    const auto x = carried(a, *a_then, p.in_a, at), y = carried(b, *b_then, p.in_b, at);
    if (!x || !y) continue;
    const V3 d = *x - *y;
    far += length(d) / view.tall(view.see(at).depth), ++steps;
    square_a += std::fabs(dot(d, p.out_a)), square_b += std::fabs(dot(d, p.out_b)), all += length(d);
  }
  return {steps > 0 ? far / steps : -1, all > 0 ? std::max(square_a, square_b) / all : 0};
}

/// The solids that hide something at an instant, by where they are in the picture.
class Before {
 public:
  Before(const View& view, std::function<Standing()> solids) : view_(&view), solids_(std::move(solids)) {}  // asked for once it is needed
  /// Whether one sees a place that is on solids: nothing is nearer by a fiftieth.
  bool shows(V3 place) const {
    if (solids_) {
      standing_ = std::exchange(solids_, nullptr)();
      for (const Solid& s : standing_.solids)
        if (!s.clear)
          if (const auto back = inverse_of(s.world)) all_.push_back({&s, *back, view_->cover(s.shape->box().by(s.world))});
    }
    const View::Seen at = view_->see(place);
    if (!(at.depth > view_->near_clip) || at.depth > view_->far_clip || std::fabs(at.x) > view_->aspect / 2 || std::fabs(at.y) > .5) return false;
    const V3 way = view_->perspective ? view_->eye - place : view_->back * at.depth;
    const double most = 1 - view_->near_clip / at.depth;
    return std::none_of(all_.begin(), all_.end(), [&](const One& o) {
      return o.cover.nearest < at.depth && at.x >= o.cover.x0 && at.x <= o.cover.x1 && at.y >= o.cover.y0 && at.y <= o.cover.y1 &&
             o.solid->shape->ahead(point_by(o.back, place), way_by(o.back, way), .02, most, !o.solid->two_sided);
    });
  }

 private:
  struct One {
    const Solid* solid;
    Mat4 back;
    View::Cover cover;
  };
  const View* view_;
  mutable std::function<Standing()> solids_;
  mutable Standing standing_;
  mutable std::vector<One> all_;
};

Fact look(std::int64_t frame, const View& view, const Before& before, const Solid& a, const Solid& b, const Solid* a_then, const Solid* b_then) {
  Fact f;
  f.frame = frame;
  const Meeting m(a, b);
  if (m.pieces.empty()) return f;
  double against = 0;
  std::tie(f.moved, against) = motion(m, view, a, b, a_then, b_then);
  struct Line {
    double long_ = 0, next = 0, x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;  // in the picture; and of what is seen
  };
  const std::vector<std::uint32_t> lines = m.lines();
  std::map<std::uint32_t, Line> by_line;
  const auto in_picture = [&](const Meeting::Piece& p) {
    const View::Seen from = view.see(p.from), to = view.see(p.to);
    return from.depth > view.near_clip && to.depth > view.near_clip ? std::hypot(to.x - from.x, to.y - from.y) : 0;
  };
  for (std::size_t i = 0; i < m.pieces.size(); ++i) by_line[lines[i]].long_ += in_picture(m.pieces[i]);
  for (std::size_t i = 0; i < m.pieces.size(); ++i) {
    Line& line = by_line[lines[i]];
    if (line.long_ < kSeen) continue;
    const double step = std::max(.003, line.long_ / 256), here = in_picture(m.pieces[i]);
    for (; line.next < here; line.next += step) {
      const V3 at = m.pieces[i].from + (m.pieces[i].to - m.pieces[i].from) * (line.next / here);
      if (!before.shows(at)) continue;
      const View::Seen s = view.see(at);
      line.x0 = std::min(line.x0, s.x), line.x1 = std::max(line.x1, s.x), line.y0 = std::min(line.y0, s.y), line.y1 = std::max(line.y1, s.y);
    }
    line.next -= here;
  }
  for (const auto& [_, l] : by_line)
    if (l.x1 >= l.x0)
      if (const double far = std::hypot(l.x1 - l.x0, l.y1 - l.y0); far > f.line) f.line = far, f.x = (l.x0 + l.x1) / 2, f.y = (l.y0 + l.y1) / 2;
  f.enough = f.line >= kLine && against >= kAgainst && m.round(a, true) >= kRound && m.round(b, false) >= kRound && !m.freed(a, b, kDeep * m.tall(view));
  return f;
}

/// Whether nearly all of it faces up, or all of it down, and it is not steep: ground, a sea, a sheet of either.
bool lies(const Solid& s) {
  s.shape->whole();
  double up = 0, down = 0, flat = 0;
  for (std::uint32_t t = 0; t < s.shape->triangles(); ++t) {
    const auto p = s.triangle(t);
    const V3 n = cross(p[1] - p[0], p[2] - p[0]);
    const double area = length(n);
    flat += std::fabs(n.z);
    if (std::fabs(n.z) <= .05 * area) up += area / 2, down += area / 2;
    else (n.z > 0 ? up : down) += area;
  }
  return std::max(up, down) > .98 * (up + down) && flat > .5 * (up + down);
}

/// The box of a solid as it stands: its middle, and half of its sides.
struct Boxed {
  V3 middle;
  std::array<V3, 3> side;
  explicit Boxed(const Solid& s) {
    const Box3& b = s.shape->box();
    const V3 half = (b.hi - b.lo) * .5;
    middle = point_by(s.world, (b.lo + b.hi) * .5);
    side = {way_by(s.world, {half.x, 0, 0}), way_by(s.world, {0, half.y, 0}), way_by(s.world, {0, 0, half.z})};
  }
};
/// How far one of two boxes has to be moved to be out of the other, one way or another; 0 where it is.
double out_of(const Boxed& a, const Boxed& b) {
  const V3 between = b.middle - a.middle;
  double least = std::numeric_limits<double>::infinity();
  const auto along = [&](V3 way) {
    const double l = length(way);
    if (!(l > 1e-12 * (std::fabs(way.x) + std::fabs(way.y) + std::fabs(way.z))) || !(l > 0)) return true;
    double reach = -std::fabs(dot(way, between));
    for (const V3 s : a.side) reach += std::fabs(dot(way, s));
    for (const V3 s : b.side) reach += std::fabs(dot(way, s));
    least = std::min(least, reach / l);
    return reach > 0;
  };
  for (const Boxed* o : {&a, &b})
    for (std::size_t i = 0; i < 3; ++i)
      if (!along(cross(o->side[i], o->side[(i + 1) % 3]))) return 0;
  for (const V3 s : a.side)
    for (const V3 t : b.side) {
      const V3 way = cross(s, t);
      if (dot(way, way) > 1e-12 * dot(s, s) * dot(t, t) && !along(way)) return 0;
    }
  return least;
}

using Pair = std::pair<SolidKey, SolidKey>;

struct Near {      // an instant at which two solids may be deep in each other
  std::size_t k;
  double moved;    // against each other since the instant before, at most; of the picture's height
};

struct Open {      // a pair that is still in question
  Pair pair;
  std::vector<Near> when;
  std::vector<std::size_t> cross;       // instants at which they were found to
  std::size_t apart = std::size_t(-1);  // the first instant at which they were
  std::set<std::int64_t> looked;        // frames
  std::vector<Fact> facts;              // of those at which one sees them cross, in order
};

/// The search, from what is cheap to what is dear: each step leaves far fewer pairs to the next.
class Search {
 public:
  Search(const Solids& solids, const eval::SceneEvaluator& evaluator)
      : solids_(solids), evaluator_(evaluator), frames_(evaluator.duration()),
        second_(double(evaluator.grid().num()) / double(evaluator.grid().den())), step_(std::max<std::int64_t>(1, std::llround(second_ / 30))),
        count_(std::size_t((frames_ + 2 * step_ - 1) / (2 * step_))) {}

  std::vector<Through> run() {
    near();
    leave_out_ground();
    cross();
    leave_out_never_apart();
    see();
    return judged();
  }

 private:
  // A step is a thirtieth of a second. The whole film is looked at every other step, those are its instants, and closer where
  // two solids are seen to cross.
  std::int64_t frame_of(std::size_t k) const { return std::int64_t(k) * 2 * step_; }
  eval::EvaluatedScene scene_at(std::int64_t frame) const { return evaluator_.evaluate(evaluator_.grid().frame_start(frame)); }
  double seconds(std::size_t instants) const { return double(instants) * 2 * double(step_) / second_; }

  template <class F>
  static void parallel(std::size_t count, std::size_t share, const F& f) {
    in_parallel(count, [] { return 0; }, [&](std::size_t k, int&) { f(k); }, share);
  }

  /// Calls `f(k, open pair, one, other)` for each of the open pairs that `at` has for the instants from `first` on, if both
  /// are there.
  template <class F>
  void each(const std::vector<std::vector<std::uint32_t>>& at, const F& f, std::size_t first = 0) {
    parallel(at.size(), 4, [&](std::size_t n) {
      if (at[n].empty()) return;
      const std::size_t k = first + n;
      std::set<SolidKey> named;
      for (const std::uint32_t i : at[n]) named.insert({open_[i].pair.first, open_[i].pair.second});
      const Standing now = solids_.at(scene_at(frame_of(k)), named);
      for (const std::uint32_t i : at[n])
        if (const Solid *a = now.find(open_[i].pair.first), *b = now.find(open_[i].pair.second); a && b) f(k, open_[i], *a, *b);
    });
  }

  /// `lies`, worked out once for a solid that stands still.
  bool lying(const Solid& s) {
    {
      const std::lock_guard lock(mutex_);
      if (const auto at = lying_.find(s.key); at != lying_.end() && std::get<0>(at->second) == s.world && std::get<1>(at->second) == s.shape->serial())
        return std::get<2>(at->second);
    }
    const bool is = lies(s);
    const std::lock_guard lock(mutex_);
    lying_.insert_or_assign(s.key, std::tuple(s.world, s.shape->serial(), is));
    return is;
  }

  /// Whether two solids can move far enough against each other within a second. Some of it may be while they are not deep in
  /// each other, which `when` does not have.
  bool moves_enough(const std::vector<Near>& when) const {
    double sum = 0;
    for (std::size_t from = 0, to = 0; to < when.size(); ++to) {
      sum += when[to].moved;
      while (seconds(when[to].k - when[from].k) >= 1) sum -= when[from++].moved;
      if (sum >= kMoves / 3) return true;
    }
    return false;
  }

  // 1. By their boxes: pairs that may be deep enough in each other, over enough of the picture, while they move against each other.

  struct Placed : Boxed {
    const Solid* solid;
    const Solid* was;    // the instant before
    Box3 box;            // along the axes of the world
    bool moves, crowd;
    Mat4 moved{};        // from where it stood then to where it stands
    double strays = 0;   // of another shape than then: the most that one of its points has moved
    int lies = -1;       // not known
    Placed(const Solid& s, const Solid* before, bool of_crowd)
        : Boxed(s), solid(&s), was(before), box(s.shape->box().by(s.world)), moves(was->world != s.world || was->shape != s.shape), crowd(of_crowd) {
      if (moves)
        if (const auto back = inverse_of(was->world)) moved = times(s.world, *back);
      if (was->shape == s.shape) return;
      const auto then = was->shape->few(), now = s.shape->few();
      if (then.size() != now.size()) strays = std::numeric_limits<double>::infinity();
      else
        for (std::size_t i = 0; i < now.size(); ++i)
          if (const double far = length(point_by(s.world, now[i]) - point_by(was->world, then[i])); far > strays) strays = far;
    }
  };

  std::optional<double> may_cross(const View& view, Placed& a, Placed& b) {
    if (!a.box.meets(b.box)) return std::nullopt;
    const Box3 both{{std::max(a.box.lo.x, b.box.lo.x), std::max(a.box.lo.y, b.box.lo.y), std::max(a.box.lo.z, b.box.lo.z)},
                    {std::min(a.box.hi.x, b.box.hi.x), std::min(a.box.hi.y, b.box.hi.y), std::min(a.box.hi.z, b.box.hi.z)}};
    const View::Cover cover = view.cover(both);
    if (cover.across() < kLine) return std::nullopt;
    double far = 0;
    if (a.strays > 0 || b.strays > 0) {
      for (const Placed* p : {&a, &b}) {
        double own = p->strays;
        if (p->moves && !(own > 0))
          for (int c = 0; c < 8; ++c) own = std::max(own, length(point_by(p->moved, both.corner(c)) - both.corner(c)));
        far += own;
      }
    } else
      for (int c = 0; c < 8; ++c) {
        const V3 at = both.corner(c);
        far = std::max(far, length((a.moves ? point_by(a.moved, at) - at : V3{}) - (b.moves ? point_by(b.moved, at) - at : V3{})));
      }
    far = std::min(far / view.tall(cover.nearest), 1.);
    if (far < kStill || out_of(a, b) < kDeep * view.tall(cover.nearest)) return std::nullopt;
    for (Placed* p : {&a, &b}) {
      if (p->moves) continue;
      if (p->lies < 0) p->lies = lying(*p->solid);
      if (p->lies) return std::nullopt;
    }
    return far;
  }

  void near() {
    std::map<Pair, std::vector<Near>> pairs;
    constexpr std::size_t kBlock = 16;  // instants in a row, for one thread
    parallel((count_ + kBlock - 1) / kBlock, 1, [&](std::size_t block) {
      Standing before;
      std::vector<std::pair<Pair, Near>> found;
      const std::size_t start = std::max<std::size_t>(1, block * kBlock);
      for (std::size_t k = start - 1; k < std::min(count_, (block + 1) * kBlock); ++k) {
        const eval::EvaluatedScene scene = scene_at(frame_of(k));
        const View view = solids_.view(scene);
        Standing now = solids_.at(scene, view, kSeen);
        if (k >= start) {
          std::map<std::uint32_t, std::size_t> copies;
          for (const Solid& s : now.solids) ++copies[s.key.node];
          std::vector<Placed> all;
          for (const Solid& s : now.solids)
            if (const Solid* was = before.find(s.key); was && !s.clear) all.emplace_back(s, was, copies[s.key.node] > kCrowd);
          std::sort(all.begin(), all.end(), [](const Placed& a, const Placed& b) { return std::pair(a.box.lo.x, a.solid->key) < std::pair(b.box.lo.x, b.solid->key); });
          // Which others one is held against: one of the two moves, and not both are of a crowd.
          std::array<std::vector<std::uint32_t>, 4> others;  // 1: those that move; 2: those of no crowd; 3: both
          std::array<std::size_t, 4> next{};                 // of each the first behind i
          for (std::uint32_t i = 0; i < all.size(); ++i)
            for (std::size_t kind = 0; kind < 4; ++kind)
              if ((!(kind & 1) || all[i].moves) && (!(kind & 2) || !all[i].crowd)) others[kind].push_back(i);
          for (std::uint32_t i = 0; i < all.size(); ++i) {
            const std::size_t kind = (all[i].moves ? 0 : 1) + (all[i].crowd ? 2 : 0);
            for (std::size_t& n = next[kind]; n < others[kind].size() && others[kind][n] <= i;) ++n;
            for (std::size_t n = next[kind]; n < others[kind].size() && all[others[kind][n]].box.lo.x <= all[i].box.hi.x; ++n)
              if (const auto moved = may_cross(view, all[i], all[others[kind][n]]))
                found.emplace_back(std::minmax(all[i].solid->key, all[others[kind][n]].solid->key), Near{k, *moved});
          }
        }
        before = std::move(now);
      }
      const std::lock_guard lock(mutex_);
      for (const auto& [pair, near] : found) pairs[pair].push_back(near);
    });
    for (auto& [pair, when] : pairs) {
      std::sort(when.begin(), when.end(), [](const Near& a, const Near& b) { return a.k < b.k; });
      if (moves_enough(when)) open_.push_back({pair, std::move(when), {}, std::size_t(-1), {}, {}});
    }
  }

  // 2. Not what lies about like ground, though it moves as a sea does: at the first and at the last of its instants.

  void leave_out_ground() {
    std::map<SolidKey, std::pair<std::size_t, std::size_t>> when;
    for (const Open& o : open_)
      for (const SolidKey key : {o.pair.first, o.pair.second}) {
        auto& [first, last] = when.try_emplace(key, o.when.front().k, o.when.back().k).first->second;
        first = std::min(first, o.when.front().k), last = std::max(last, o.when.back().k);
      }
    std::map<std::size_t, std::set<SolidKey>> at;
    for (const auto& [key, w] : when) at[w.first].insert(key), at[w.second].insert(key);
    const std::vector<std::pair<std::size_t, std::set<SolidKey>>> order(at.begin(), at.end());
    std::set<SolidKey> stands;
    parallel(order.size(), 1, [&](std::size_t n) {
      const Standing now = solids_.at(scene_at(frame_of(order[n].first)), order[n].second);
      for (const Solid& s : now.solids)
        if (!lying(s)) {
          const std::lock_guard lock(mutex_);
          stands.insert(s.key);
        }
    });
    std::erase_if(open_, [&](const Open& o) { return !stands.contains(o.pair.first) || !stands.contains(o.pair.second); });
  }

  // 3. By their triangles: which do cross. Not at every instant: until they have moved kNews against each other since the last
  // look there is little new. And not those that stay in each other for longer than kLasts.

  void cross() {
    std::vector<std::vector<std::uint32_t>> now(count_), rest(count_);
    const auto look = [&](std::size_t k, Open& o, const Solid& a, const Solid& b) {
      if (!cross_at_all(a, b)) return;
      const std::lock_guard lock(mutex_);
      o.cross.push_back(k);
    };
    const auto sorted = [&](std::size_t gap) {
      std::erase_if(open_, [&](Open& o) {
        std::sort(o.cross.begin(), o.cross.end());
        for (std::size_t i = 0, from = 0; i < o.cross.size(); ++i) {
          if (i && o.cross[i] - o.cross[i - 1] > gap) from = i;
          if (seconds(o.cross[i] - o.cross[from]) > kLasts) return true;
        }
        return false;
      });
    };
    // First here and there, which finds those that stay.
    const std::size_t half = std::max<std::size_t>(1, std::size_t(second_ / double(4 * step_)));  // a second
    for (std::uint32_t i = 0; i < open_.size(); ++i)
      if (const auto& when = open_[i].when; seconds(when.back().k - when.front().k) > kLasts)
        for (std::size_t n = 0, last = 0; n < when.size(); ++n)
          if (!n || when[n].k >= last + half) now[last = when[n].k].push_back(i);
    each(now, look);
    sorted(half + half / 2);
    for (std::uint32_t i = 0; i < open_.size(); ++i) {
      double since = kNews;
      open_[i].cross.clear();
      for (const Near& n : open_[i].when)
        if (since += n.moved; since >= kNews) rest[n.k].push_back(i), since = 0;
    }
    each(rest, look);
    sorted(half);
    std::erase_if(open_, [](const Open& o) { return o.cross.empty(); });
  }

  // 4. Only those that were apart before.

  void leave_out_never_apart() {
    const auto look = [&](std::size_t k, Open& o, const Solid& a, const Solid& b) {
      {
        const std::lock_guard lock(mutex_);
        if (o.apart < k) return;
      }
      const auto crosses = [&](std::size_t k) { return std::binary_search(o.cross.begin(), o.cross.end(), k); };
      const Box3 x = a.shape->box().by(a.world), y = b.shape->box().by(b.world);
      if (x.meets(y, kApart * std::min(x.across(), y.across())))  // else here and there will do, and right before they meet
        if (crosses(k) || (k % 8 && !crosses(k + 1)) || !stand_apart(a, b)) return;
      const std::lock_guard lock(mutex_);
      o.apart = std::min(o.apart, k);
    };
    constexpr std::size_t kSome = 64;  // instants at once: most were apart from the first
    std::size_t last = 0;
    for (const Open& o : open_) last = std::max(last, o.cross.back());
    for (std::size_t from = 0; from < last; from += kSome) {
      std::vector<std::vector<std::uint32_t>> at(std::min(kSome, count_ - from));
      bool any = false;
      for (std::uint32_t i = 0; i < open_.size(); ++i)
        if (open_[i].apart == std::size_t(-1))
          for (std::size_t k = from; k < std::min(from + kSome, open_[i].cross.back()); ++k) at[k - from].push_back(i), any = true;
      if (any) each(at, look, from);
    }
    std::erase_if(open_, [&](Open& o) {
      std::erase_if(o.cross, [&](std::size_t k) { return o.apart == std::size_t(-1) || k < o.apart; });
      std::erase_if(o.when, [&](const Near& n) { return n.k < o.apart; });
      return o.cross.empty() || !moves_enough(o.when);
    });
  }

  // 5. What one sees of it.

  /// `wanted(open pair)`: the frames.
  template <class F>
  void look_at(const F& wanted) {
    std::map<std::int64_t, std::vector<std::uint32_t>> looks;  // by frame
    for (std::uint32_t i = 0; i < open_.size(); ++i)
      for (const std::int64_t f : wanted(open_[i]))
        if (f >= 0 && f < frames_ && open_[i].looked.insert(f).second) looks[f].push_back(i);
    const std::vector<std::pair<std::int64_t, std::vector<std::uint32_t>>> order(looks.begin(), looks.end());
    parallel(order.size(), 4, [&](std::size_t n) {
      const auto& [frame, which] = order[n];
      std::set<SolidKey> named;
      for (const std::uint32_t i : which) named.insert({open_[i].pair.first, open_[i].pair.second});
      const eval::EvaluatedScene scene = scene_at(frame);
      const View view = solids_.view(scene);
      const Standing now = solids_.at(scene, named);
      const Standing then = frame + step_ < frames_ ? solids_.at(scene_at(frame + step_), named) : Standing{};
      const Before before(view, [&] { return solids_.at(scene, view, kSeen); });
      std::vector<std::pair<std::uint32_t, Fact>> found;
      for (const std::uint32_t i : which)
        if (const Solid *a = now.find(open_[i].pair.first), *b = now.find(open_[i].pair.second); a && b)
          if (const Fact f = look(frame, view, before, *a, *b, then.find(a->key), then.find(b->key)); f.line >= kSeen) found.emplace_back(i, f);
      const std::lock_guard lock(mutex_);
      for (const auto& [i, f] : found) open_[i].facts.push_back(f);
    });
    for (Open& o : open_) std::sort(o.facts.begin(), o.facts.end(), [](const Fact& p, const Fact& q) { return p.frame < q.frame; });
  }

  void see() {
    look_at([&](const Open& o) {
      std::vector<std::int64_t> at;
      for (const std::size_t k : o.cross) at.push_back(frame_of(k));
      return at;
    });
    look_at([&](const Open& o) {
      std::vector<std::int64_t> at;
      for (const Fact& f : o.facts) at.push_back(f.frame - step_), at.push_back(f.frame + step_);
      return at;
    });
    std::erase_if(open_, [](const Open& o) { return std::none_of(o.facts.begin(), o.facts.end(), [](const Fact& f) { return f.enough; }); });
    look_at([&](const Open& o) {  // and on both sides of what was seen, as far as the next look
      std::vector<std::int64_t> at;
      const auto seen = [&](std::int64_t frame) { return std::any_of(o.facts.begin(), o.facts.end(), [&](const Fact& f) { return f.frame == frame; }); };
      for (const Near& n : o.when) {
        const std::int64_t f = frame_of(n.k);
        const auto next = o.looked.lower_bound(f);
        if ((next != o.looked.end() && seen(*next)) || (next != o.looked.begin() && seen(*std::prev(next)))) at.push_back(f), at.push_back(f + step_);
      }
      return at;
    });
  }

  // 6. Whether it is one crossing with everything, and how it ends.

  std::vector<Through> judged() {
    std::vector<Through> out;
    parallel(open_.size(), 1, [&](std::size_t i) {
      if (const auto t = judge(open_[i])) {
        const std::lock_guard lock(mutex_);
        out.push_back(*t);
      }
    });
    std::sort(out.begin(), out.end(), [](const Through& p, const Through& q) {
      return std::pair(-std::min(p.line, p.deep), std::pair(p.a, p.b)) < std::pair(-std::min(q.line, q.deep), std::pair(q.a, q.b));
    });
    return out;
  }

  /// The looks in a row of one crossing, of two steps or more: the one with the longest line of those that hold a look with everything.
  std::span<const Fact> crossing(std::span<const Fact> all) const {
    std::span<const Fact> best;
    double longest = 0;
    for (std::size_t from = 0, to; from < all.size(); from = to) {
      double line = 0, sum = 0, moved = 0;  // within a second, at most
      std::size_t first = from;
      for (to = from; to < all.size() && (to == from || all[to].frame - all[to - 1].frame <= step_); ++to) {
        if (all[to].enough) line = std::max(line, all[to].line);
        sum += std::max(all[to].moved, 0.);
        while (double(all[to].frame - all[first].frame) >= second_) sum -= std::max(all[first++].moved, 0.);
        moved = std::max(moved, sum);
      }
      if (to - from >= 2 && moved >= kMoves && line > longest) longest = line, best = all.subspan(from, to - from);
    }
    return best;
  }

  std::optional<Through> judge(const Open& o) {
    const std::span<const Fact> kept = crossing(o.facts);
    if (kept.empty()) return std::nullopt;
    const std::set<SolidKey> named{o.pair.first, o.pair.second};
    const auto both = [&](std::int64_t frame) {
      Standing s = solids_.at(scene_at(frame), named);
      if (s.solids.size() != 2) s.solids.clear();
      return s;
    };
    Through t{o.pair.first, o.pair.second, kept.front().frame, std::min(kept.back().frame + step_, frames_) - 1};
    for (const Fact& f : kept)
      if (f.enough && f.line > t.line) t.worst = f.frame, t.line = f.line, t.x = f.x, t.y = f.y;
    const Standing worst = both(t.worst);
    if (worst.solids.empty() || lying(worst.solids[0]) || lying(worst.solids[1])) return std::nullopt;

    // To the end of the scene, or until they come free of each other: how fast do they move at last?
    double fastest = 0;
    for (const Fact& f : o.facts) fastest = std::max(fastest, f.moved);
    std::vector<double> last;
    for (const Fact& f : kept)
      if (f.moved >= 0) last.push_back(f.moved);
    bool out_again = false;
    for (std::int64_t f = kept.back().frame + 2 * step_; f + step_ < frames_ && !out_again; f += 2 * step_) {
      const Standing now = both(f), then = both(f + step_);
      if (now.solids.empty() || then.solids.empty()) break;
      const Meeting m(now.solids[0], now.solids[1]);
      out_again = m.pieces.empty();
      if (const double far = motion(m, solids_.view(scene_at(f)), now.solids[0], now.solids[1], &then.solids[0], &then.solids[1]).first; far >= 0) last.push_back(far);
    }
    if (!out_again && !last.empty()) {
      const std::size_t n = std::min<std::size_t>(5, last.size());
      double sum = 0;
      for (std::size_t k = last.size() - n; k < last.size(); ++k) sum += last[k];
      if (sum / double(n) < kAtRest * fastest) return std::nullopt;
    }

    const Solid &a = worst.solids[0], &b = worst.solids[1];
    const Meeting m(a, b);
    if (m.pieces.empty()) return std::nullopt;
    const View view = solids_.view(scene_at(t.worst));
    t.deep = kDeep;
    while (t.deep < .32 && !m.freed(a, b, t.deep * m.tall(view))) t.deep *= std::sqrt(2.);
    if (a.shape->box().by(a.world).across() > b.shape->box().by(b.world).across()) std::swap(t.a, t.b);
    return t;
  }

  const Solids& solids_;
  const eval::SceneEvaluator& evaluator_;
  const std::int64_t frames_;
  const double second_;  // frames
  const std::int64_t step_;
  const std::size_t count_;  // of instants
  std::mutex mutex_;
  std::map<SolidKey, std::tuple<Mat4, std::uint64_t, bool>> lying_;
  std::vector<Open> open_;
};

}  // namespace

std::vector<Through> through(const ir::Container& package, const eval::SceneEvaluator& evaluator) {
  const auto solids = Solids::open(package, evaluator);
  return solids ? Search(*solids, evaluator).run() : std::vector<Through>{};
}

}  // namespace palladion::daemon::lint
