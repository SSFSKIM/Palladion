#include "through.h"

#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <tuple>

#include "sweep.h"

namespace palladion::daemon::lint {

namespace {

using eval::Mat4;

constexpr double kSeen = .015;    // a line shorter than this, of the picture's height, is not looked at
constexpr double kLine = .03, kDeep = .02;
constexpr double kRound = .65, kOpposite = .15;  // of the line: along faces of each solid that have so much of it opposite them
constexpr double kAgainst = .38;  // of the motion, square to the faces
constexpr double kMoves = .03;    // that they move against each other in all while they are seen to cross
constexpr double kApart = .01;    // of the smaller one's size
constexpr double kAtRest = .1;    // of the greatest speed they had against each other


/// Calls `f(triangle of a, triangle of b)` for those whose boxes are no further apart than `within`, until it returns true.
template <class F>
bool near_triangles(const Solid& a, const Solid& b, double within, F&& f) {
  const Shape::Tree &x = a.shape->tree(), &y = b.shape->tree();
  const auto back = inverse_of(a.world);
  if (x.nodes.empty() || y.nodes.empty() || !back) return false;
  const Mat4 into_a = times(*back, b.world);
  const Mat4& m = *back;
  const double grow = within > 0 ? within * std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2] + m[4] * m[4] + m[5] * m[5] + m[6] * m[6] + m[8] * m[8] + m[9] * m[9] + m[10] * m[10]) : 0;
  const double scale_a = std::cbrt(std::fabs(volume_of(a.world))), scale_b = std::cbrt(std::fabs(volume_of(b.world)));
  std::vector<std::pair<std::uint32_t, std::uint32_t>> stack{{0, 0}};
  while (!stack.empty()) {
    const auto [i, j] = stack.back();
    stack.pop_back();
    const Shape::Node &p = x.nodes[i], &q = y.nodes[j];
    if (!p.box.meets(q.box.by(into_a), grow)) continue;
    if (p.count && q.count) {
      for (std::uint32_t k = 0; k < p.count; ++k)
        for (std::uint32_t l = 0; l < q.count; ++l)
          if (f(x.order[p.first + k], y.order[q.first + l])) return true;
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
  return !x.meets(y, gap) || !near_triangles(a, b, gap, [&](std::uint32_t i, std::uint32_t j) { return distance(a.triangle(i), b.triangle(j)) <= gap; });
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
    const double cell = std::max(all.across() * 2e-6, 1e-300);
    std::map<std::array<std::int64_t, 3>, std::uint32_t> ends;
    for (std::uint32_t i = 0; i < pieces.size(); ++i)
      for (const V3 end : {pieces[i].from, pieces[i].to}) {
        const V3 at = (end - all.lo) * (1 / cell);
        const std::array<std::int64_t, 3> own{std::int64_t(at.x), std::int64_t(at.y), std::int64_t(at.z)};
        for (int k = 0; k < 27; ++k)
          if (const auto w = ends.find({own[0] + k % 3 - 1, own[1] + k / 3 % 3 - 1, own[2] + k / 9 - 1}); w != ends.end()) up[root(i)] = root(w->second);
        ends[own] = i;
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

/// How far two solids move against each other where they meet, and how much of that square to their faces.
std::pair<double, double> motion(const Meeting& m, const View& view, const Solid& a, const Solid& b, const Solid* a_then, const Solid* b_then) {
  if (!a_then || !b_then || m.pieces.empty()) return {-1, 0};
  double far = 0, square = 0, steps = 0, all = 0;
  constexpr std::size_t kLooks = 24;
  for (std::size_t i = 0; i < kLooks; ++i) {
    const Meeting::Piece& p = m.pieces[i * m.pieces.size() / kLooks];
    const V3 at = (p.from + p.to) * .5;
    const auto x = carried(a, *a_then, p.in_a, at), y = carried(b, *b_then, p.in_b, at);
    if (!x || !y) continue;
    const V3 d = *x - *y, way = unit(d);
    far += length(d) / view.tall(view.see(at).depth), ++steps;
    square += length(d) * (std::fabs(dot(way, p.out_a)) + std::fabs(dot(way, p.out_b))) / 2, all += length(d);
  }
  return {steps > 0 ? far / steps : -1, all > 0 ? square / all : 0};
}

Fact look(std::int64_t frame, const View& view, const Glance& glance, const Solid& a, std::uint32_t ia, const Solid& b, std::uint32_t ib,
          const Solid* a_then, const Solid* b_then) {
  Fact f;
  f.frame = frame;
  const Meeting m(a, b);
  if (m.pieces.empty()) return f;
  const std::vector<std::uint32_t> lines = m.lines();
  std::map<std::uint32_t, std::array<double, 4>> seen;  // by line: its least and greatest x and y
  for (std::size_t i = 0; i < m.pieces.size(); ++i) {
    const Meeting::Piece& p = m.pieces[i];
    const View::Seen from = view.see(p.from), to = view.see(p.to);
    if (!(from.depth > view.near_clip && to.depth > view.near_clip)) continue;
    const int n = std::clamp(int(std::ceil(std::hypot(to.x - from.x, to.y - from.y) / .004)), 1, 64);
    for (int k = 0; k < n; ++k) {
      const V3 at = p.from + (p.to - p.from) * ((k + .5) / n);
      if (!glance.shows(at, ia, ib)) continue;
      const View::Seen s = view.see(at);
      auto& box = seen.try_emplace(lines[i], std::array<double, 4>{1e9, -1e9, 1e9, -1e9}).first->second;
      box = {std::min(box[0], s.x), std::max(box[1], s.x), std::min(box[2], s.y), std::max(box[3], s.y)};
    }
  }
  for (const auto& [line, box] : seen)
    if (const double l = std::hypot(box[1] - box[0], box[3] - box[2]); l > f.line) f.line = l, f.x = (box[0] + box[1]) / 2, f.y = (box[2] + box[3]) / 2;
  if (f.line < kSeen) return f;
  double against = 0;
  std::tie(f.moved, against) = motion(m, view, a, b, a_then, b_then);
  f.enough = f.line >= kLine && against >= kAgainst && m.round(a, true) >= kRound && m.round(b, false) >= kRound &&
             !m.freed(a, b, kDeep * view.tall(view.see((m.pieces[0].from + m.pieces[0].to) * .5).depth));
  return f;
}

using Pair = std::pair<SolidKey, SolidKey>;

/// The solid `key` among `solids`, which stand in the order of nodes and rows.
const Solid* find(const std::vector<Solid>& solids, SolidKey key) {
  const auto at = std::lower_bound(solids.begin(), solids.end(), key, [](const Solid& s, SolidKey k) { return s.key < k; });
  return at != solids.end() && at->key == key ? &*at : nullptr;
}

/// Whether nearly all of it faces up, or all of it down, and it is not steep: ground, a sea, a sheet of either.
bool lies(const Solid& s) {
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

struct Unit {};

}  // namespace

std::vector<Through> through(const ir::Container& package, const eval::SceneEvaluator& evaluator) {
  const auto solids = Solids::open(package, evaluator);
  if (!solids) return {};
  const eval::FrameGrid& grid = evaluator.grid();
  const std::int64_t frames = evaluator.duration();
  // A step is a thirtieth of a second; the whole film is looked at every other step.
  const std::int64_t step = std::max<std::int64_t>(1, grid.num() / (30 * std::int64_t(grid.den())));
  const auto count = std::size_t((frames + 2 * step - 1) / (2 * step));
  const auto frame_of = [&](std::size_t k) { return std::int64_t(k) * 2 * step; };
  const auto scene_at = [&](std::int64_t frame) { return evaluator.evaluate(grid.frame_start(frame)); };
  const auto nothing = [] { return Unit{}; };
  std::mutex mutex;

  // What is large enough in the picture for a line of kSeen across it.
  const auto large = [](const View& view, const Solid& s) {
    double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
    int behind = 0;
    for (int k = 0; k < 8; ++k) {
      const View::Seen at = view.see(point_by(s.world, s.shape->box().corner(k)));
      if (!(at.depth > view.near_clip)) {
        ++behind;
        continue;
      }
      x0 = std::min(x0, at.x), x1 = std::max(x1, at.x), y0 = std::min(y0, at.y), y1 = std::max(y1, at.y);
    }
    if (behind) return behind < 8;
    return x0 < view.aspect / 2 && x1 > -view.aspect / 2 && y0 < .5 && y1 > -.5 && std::hypot(x1 - x0, y1 - y0) >= kSeen;
  };
  const auto draw = [&](const View& view, const std::vector<Solid>& all) {
    Glance glance(view);
    for (std::uint32_t i = 0; i < all.size(); ++i)
      if (!all[i].clear && large(view, all[i])) glance.draw(all[i], i);
    return glance;
  };

  // 1. Pairs that seem to cross in the picture, and when.
  std::map<Pair, std::vector<std::size_t>> pairs;
  in_parallel(count, nothing, [&](std::size_t k, Unit&) {
    const eval::EvaluatedScene scene = scene_at(frame_of(k));
    const View view = solids->view(scene);
    const std::vector<Solid> all = solids->at(scene);
    if (all.size() < 2) return;
    std::vector<Pair> found;
    for (const auto& [pair, places] : draw(view, all).crossings(all))
      if (places >= 3) found.emplace_back(all[pair.first].key, all[pair.second].key);
    const std::lock_guard lock(mutex);
    for (const Pair& p : found) pairs[p].push_back(k);
  }, 4);
  for (auto& [pair, when] : pairs) std::sort(when.begin(), when.end());

  // 2. Not those that never move against each other; and since when they were apart.
  struct Pose {
    Mat4 world;
    Box3 box;  // in the world
    std::shared_ptr<const Shape> shape;  // to tell one from another
  };
  std::map<SolidKey, std::vector<std::optional<Pose>>> poses;
  for (const auto& [pair, when] : pairs)
    for (const SolidKey key : {pair.first, pair.second}) poses.try_emplace(key, count);
  std::set<SolidKey> all_named;
  for (const auto& [key, _] : poses) all_named.insert(key);
  if (poses.empty()) return {};
  in_parallel(count, nothing, [&](std::size_t k, Unit&) {
    for (const Solid& s : solids->at(scene_at(frame_of(k)), &all_named)) poses.at(s.key)[k] = Pose{s.world, s.shape->box().by(s.world), s.shape};
  }, 4);
  struct Open {
    Pair pair;
    std::vector<std::size_t> when;
    bool apart = false;  // known to have stood apart before; else to be looked at
  };
  std::vector<Open> open;
  for (auto& [pair, when] : pairs) {
    const auto &a = poses.at(pair.first), &b = poses.at(pair.second);
    std::optional<std::size_t> met;  // the first instant that has both
    std::optional<Mat4> stood;
    bool moves = false;
    std::optional<std::size_t> apart;
    for (std::size_t k = 0; k < count && !(moves && apart); ++k) {
      if (!a[k] || !b[k]) continue;
      if (!met) met = k, stood = inverse_of(a[k]->world), stood = stood ? std::optional(times(*stood, b[k]->world)) : std::nullopt;
      else if (!moves) {
        const auto back = inverse_of(a[k]->world);
        const Mat4 now = back ? times(*back, b[k]->world) : Mat4{};
        moves = a[k]->shape != a[*met]->shape || b[k]->shape != b[*met]->shape || !stood;
        for (std::size_t i = 0; i < 16 && !moves; ++i) moves = std::fabs(now[i] - (*stood)[i]) > 1e-6 * (1 + std::fabs(now[i]));
      }
      if (!apart && k < when.back() && !a[k]->box.meets(b[k]->box, kApart * std::min(a[k]->box.across(), b[k]->box.across()))) apart = k;
    }
    if (!moves || !met || *met >= when.back()) continue;
    if (apart) std::erase_if(when, [&](std::size_t k) { return k <= *apart; });
    open.push_back({pair, std::move(when), apart.has_value()});
  }

  // 3. How they meet, at those instants and a step before and after.
  std::map<std::int64_t, std::vector<std::size_t>> looks;  // frame -> open pairs
  for (std::size_t i = 0; i < open.size(); ++i) {
    std::set<std::int64_t> at;
    for (const std::size_t k : open[i].when)
      for (const std::int64_t f : {frame_of(k) - step, frame_of(k), frame_of(k) + step})
        if (f >= 0 && f < frames) at.insert(f);
    for (const std::int64_t f : at) looks[f].push_back(i);
  }
  const std::vector<std::pair<std::int64_t, std::vector<std::size_t>>> order(looks.begin(), looks.end());
  std::vector<std::vector<Fact>> facts(open.size());
  in_parallel(order.size(), nothing, [&](std::size_t n, Unit&) {
    const auto& [frame, which] = order[n];
    std::set<SolidKey> named;
    for (const std::size_t i : which) named.insert(open[i].pair.first), named.insert(open[i].pair.second);
    const eval::EvaluatedScene scene = scene_at(frame);
    const View view = solids->view(scene);
    const std::vector<Solid> all = solids->at(scene);
    std::vector<Solid> then;
    if (frame + step < frames) then = solids->at(scene_at(frame + step), &named);
    const Glance glance = draw(view, all);
    std::vector<std::pair<std::size_t, Fact>> found;
    for (const std::size_t i : which) {
      const Solid *a = find(all, open[i].pair.first), *b = find(all, open[i].pair.second);
      if (!a || !b) continue;
      const Fact f = look(frame, view, glance, *a, std::uint32_t(a - all.data()), *b, std::uint32_t(b - all.data()),
                          find(then, a->key), find(then, b->key));
      if (f.line >= kSeen) found.emplace_back(i, f);
    }
    const std::lock_guard lock(mutex);
    for (const auto& [i, f] : found) facts[i].push_back(f);
  }, 4);

  // 4. Of those that are left: whether they did stand apart before, and how it ends.
  std::vector<Through> out;
  in_parallel(open.size(), nothing, [&](std::size_t i, Unit&) {
    const auto& [pair, when, known] = open[i];
    std::vector<Fact>& all = facts[i];
    std::sort(all.begin(), all.end(), [](const Fact& p, const Fact& q) { return p.frame < q.frame; });
    double moved = 0;
    for (const Fact& f : all) moved += std::max(f.moved, 0.);
    std::vector<Fact> kept;  // of the runs of two steps or more that hold one with everything
    for (std::size_t from = 0, to; from < all.size(); from = to) {
      to = from + 1;
      while (to < all.size() && all[to].frame - all[to - 1].frame <= step) ++to;
      if (to - from >= 2 && std::any_of(all.begin() + std::ptrdiff_t(from), all.begin() + std::ptrdiff_t(to), [](const Fact& f) { return f.enough; }))
        kept.insert(kept.end(), all.begin() + std::ptrdiff_t(from), all.begin() + std::ptrdiff_t(to));
    }
    if (kept.empty() || moved < kMoves) return;
    const std::set<SolidKey> named{pair.first, pair.second};
    const auto both = [&](std::int64_t frame) {
      std::vector<Solid> s = solids->at(scene_at(frame), &named);
      if (s.size() != 2) s.clear();
      return s;
    };
    const auto peak = std::find_if(kept.begin(), kept.end(), [](const Fact& f) { return f.enough; });
    bool apart = known;
    for (std::int64_t f = 0; f < peak->frame && !apart; f += 2 * step)
      if (const auto s = both(f); !s.empty()) apart = stand_apart(s[0], s[1]);
    if (!apart) return;
    for (const Solid& s : both(peak->frame))
      if (lies(s)) return;
    // To the end of the scene, or until they come free of each other: how fast do they move at last?
    double fastest = 0;
    for (const Fact& f : all) fastest = std::max(fastest, f.moved);
    std::vector<double> last;
    for (const Fact& f : kept)
      if (f.moved >= 0) last.push_back(f.moved);
    bool out_again = false;
    for (std::int64_t f = kept.back().frame + 2 * step; f + step < frames && !out_again; f += 2 * step) {
      const auto s = both(f), then = both(f + step);
      if (s.empty() || then.empty()) break;
      const Meeting m(s[0], s[1]);
      out_again = m.pieces.empty();
      if (const double far = motion(m, solids->view(scene_at(f)), s[0], s[1], &then[0], &then[1]).first; far >= 0) last.push_back(far);
    }
    if (!out_again && !last.empty()) {
      const std::size_t n = std::min<std::size_t>(5, last.size());
      double sum = 0;
      for (std::size_t k = last.size() - n; k < last.size(); ++k) sum += last[k];
      if (sum / double(n) < kAtRest * fastest) return;
    }
    Through t{pair.first, pair.second, kept.front().frame, kept.back().frame + step - 1};
    t.last = std::min(t.last, frames - 1);
    for (const Fact& f : kept)
      if (f.enough && f.line > t.line) t.worst = f.frame, t.line = f.line, t.x = f.x, t.y = f.y;
    const auto s = both(t.worst);
    if (s.empty()) return;
    const Meeting m(s[0], s[1]);
    if (m.pieces.empty()) return;
    const View view = solids->view(scene_at(t.worst));
    const double tall = view.tall(view.see((m.pieces[0].from + m.pieces[0].to) * .5).depth);
    t.deep = kDeep;
    while (t.deep < .32 && !m.freed(s[0], s[1], t.deep * tall)) t.deep *= std::sqrt(2.);
    if (s[0].shape->box().by(s[0].world).across() > s[1].shape->box().by(s[1].world).across()) std::swap(t.a, t.b);
    const std::lock_guard lock(mutex);
    out.push_back(t);
  }, 1);
  std::sort(out.begin(), out.end(), [](const Through& p, const Through& q) {
    return std::pair(-std::min(p.line, p.deep), std::pair(p.a, p.b)) < std::pair(-std::min(q.line, q.deep), std::pair(q.a, q.b));
  });
  return out;
}

}  // namespace palladion::daemon::lint
