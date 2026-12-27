#include "pieces.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <utility>

namespace palladion::daemon::jobs {
namespace {

constexpr std::uint32_t kNobody = 0xFFFFFFFF;
constexpr double kFills = 1. / 6;  // an opening that is less than this part of its skin is closed: a sleeve's end, an eye's socket. What is wider is a sheet
constexpr double kThin = .01;      // of a piece's skin, to the power of 3/2: what holds less is a patch, and gets a back
constexpr double kBack = .015;     // of the whole's longest side: how thick that is

Point sub(const Point& a, const Point& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Point add(const Point& a, const Point& b, double k = 1) { return {a[0] + k * b[0], a[1] + k * b[1], a[2] + k * b[2]}; }
double dot(const Point& a, const Point& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Point cross(const Point& a, const Point& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double len(const Point& a) { return std::sqrt(dot(a, a)); }

using Turn = std::array<Point, 3>;
Turn turn_of(const Point& v) {
  const double angle = len(v), a = angle > 1e-9 ? std::sin(angle) / angle : 1, b = angle > 1e-9 ? (1 - std::cos(angle)) / (angle * angle) : .5;
  const auto [x, y, z] = v;
  return {{{1 - b * (y * y + z * z), b * x * y - a * z, b * x * z + a * y}, {b * x * y + a * z, 1 - b * (x * x + z * z), b * y * z - a * x}, {b * x * z - a * y, b * y * z + a * x, 1 - b * (x * x + y * y)}}};
}
Turn after(const Turn& a, const Turn& b) {
  Turn out;
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 3; ++c) out[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c];
  return out;
}
/// Rows that are at right angles and one long again.
Turn squared(Turn t) {
  t[0] = add({}, t[0], 1 / len(t[0]));
  t[1] = add(t[1], t[0], -dot(t[0], t[1]));
  t[1] = add({}, t[1], 1 / len(t[1]));
  t[2] = cross(t[0], t[1]);
  return t;
}

/// The surface as a net: who is beside whom, and which points hang together at all.
struct Net {
  std::vector<std::uint32_t> from, to;  // the neighbours of point v are to[from[v]] and on
  std::vector<std::uint32_t> part;      // of each point, the first one of all that hang together with it
  Net(std::size_t points, const std::vector<Face>& faces) : from(points + 1, 0), part(points) {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> sides;
    for (const Face& f : faces)
      for (std::size_t k = 0; k < 3; ++k) sides.emplace_back(f[k], f[(k + 1) % 3]), sides.emplace_back(f[(k + 1) % 3], f[k]);
    std::ranges::sort(sides);
    sides.erase(std::ranges::unique(sides).begin(), sides.end());
    for (const auto& [a, b] : sides) ++from[a + 1], to.push_back(b);
    std::partial_sum(from.begin(), from.end(), from.begin());
    std::iota(part.begin(), part.end(), 0u);
    const auto find = [&](std::uint32_t v) {
      while (part[v] != v) v = part[v] = part[part[v]];
      return v;
    };
    for (const auto& [a, b] : sides)
      if (const std::uint32_t p = find(a), q = find(b); p != q) part[std::max(p, q)] = std::min(p, q);
    for (std::uint32_t v = 0; v < points; ++v) part[v] = find(v);
  }
  std::span<const std::uint32_t> beside(std::uint32_t v) const { return {to.data() + from[v], from[v + 1] - from[v]}; }
};

/// The sides that no other face passes the other way, each as often as it lacks one: where a skin is cut or has a rim.
std::vector<std::pair<std::uint32_t, std::uint32_t>> rim_of(std::span<const Face> faces) {
  std::map<std::pair<std::uint32_t, std::uint32_t>, int> sides;
  for (const Face& f : faces)
    for (std::size_t k = 0; k < 3; ++k) {
      const std::uint32_t p = f[k], q = f[(k + 1) % 3];
      sides[std::minmax(p, q)] += p < q ? 1 : -1;
    }
  std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
  for (const auto& [e, n] : sides)
    for (int k = 0; k < std::abs(n); ++k) out.push_back(n > 0 ? e : std::pair{e.second, e.first});
  return out;
}
/// Fans over the openings, each about its own middle: the points that they add, and the faces.
void close(const std::vector<std::pair<std::uint32_t, std::uint32_t>>& rim, std::vector<Point>& points, std::vector<Face>& faces) {
  std::map<std::uint32_t, std::uint32_t> top;
  const auto find = [&](std::uint32_t v) {
    while (top.at(v) != v) v = top[v] = top.at(top.at(v));
    return v;
  };
  for (const auto& [a, b] : rim) top.try_emplace(a, a), top.try_emplace(b, b);
  for (const auto& [a, b] : rim)
    if (const std::uint32_t p = find(a), q = find(b); p != q) top[std::max(p, q)] = std::min(p, q);
  std::map<std::uint32_t, std::pair<Point, double>> middle;
  for (const auto& [a, b] : rim) {
    auto& [m, whole] = middle[find(a)];
    const double wide = len(sub(points[b], points[a]));
    m = add(add(m, points[a], wide / 2), points[b], wide / 2), whole += wide;
  }
  std::map<std::uint32_t, std::uint32_t> tip;
  for (const auto& [v, m] : middle) tip[v] = std::uint32_t(points.size()), points.push_back(add({}, m.first, 1 / std::max(m.second, 1e-300)));
  for (const auto& [a, b] : rim) faces.push_back({b, a, tip.at(find(a))});
}
double area_of(const std::vector<Point>& p, std::span<const Face> faces) {
  double all = 0;
  for (const Face& f : faces) all += len(cross(sub(p[f[1]], p[f[0]]), sub(p[f[2]], p[f[0]]))) / 2;
  return all;
}
double volume_of(const std::vector<Point>& p, std::span<const Face> faces) {
  double all = 0;
  for (const Face& f : faces) all += dot(sub(p[f[0]], p[faces[0][0]]), cross(sub(p[f[1]], p[f[0]]), sub(p[f[2]], p[f[0]]))) / 6;
  return all;
}
/// A patch with a back behind it.
void back(std::vector<Point>& points, std::vector<Face>& faces, double thick) {
  const std::uint32_t n = std::uint32_t(points.size());
  const std::size_t front = faces.size();
  const auto rim = rim_of(faces);
  std::vector<Point> way(n, Point{});
  for (std::size_t i = 0; i < front; ++i) {
    const Face f = faces[i];
    const Point w = cross(sub(points[f[1]], points[f[0]]), sub(points[f[2]], points[f[0]]));
    for (const std::uint32_t v : f) way[v] = add(way[v], w);
    faces.push_back({f[0] + n, f[2] + n, f[1] + n});
  }
  for (std::uint32_t v = 0; v < n; ++v) points.push_back(add(points[v], way[v], -thick / std::max(len(way[v]), 1e-300)));
  for (const auto& [a, b] : rim) faces.push_back({b, a, a + n}), faces.push_back({b, a + n, b + n});
}

class Grown {
 public:
  Grown(const std::vector<std::vector<Point>>& at, const Net& net, double off) : at_(at), net_(net), off_(off), of(at[0].size(), kNobody) {
    const std::size_t n = at[0].size();
    // What is bent and stretched the least is where a piece begins, in the largest part first.
    std::vector<double> bent(n, 0);
    for (std::uint32_t v = 0; v < n; ++v) {
      const auto to = net.beside(v);
      for (const std::uint32_t w : to) {
        const double was = len(sub(at[0][v], at[0][w]));
        double most = 0;
        for (std::size_t m = 1; m < at.size(); ++m) most = std::max(most, std::abs(len(sub(at[m][v], at[m][w])) - was));
        bent[v] += most / std::max(was, 1e-300) / double(to.size());
      }
    }
    std::vector<double> round(n, 0);
    for (std::uint32_t v = 0; v < n; ++v) {
      round[v] = bent[v];
      for (const std::uint32_t w : net.beside(v)) round[v] += bent[w];
      round[v] /= double(net.beside(v).size() + 1);
    }
    std::vector<std::uint32_t> large(n, 0), seeds;
    for (std::uint32_t v = 0; v < n; ++v)
      if (!net.beside(v).empty()) ++large[net.part[v]], seeds.push_back(v), parts_[net.part[v]].push_back(v);
    std::ranges::sort(seeds, {}, [&](std::uint32_t v) { return std::tuple{~large[net.part[v]], net.part[v], std::nearbyint(round[v] * 1e4), v}; });
    for (const std::uint32_t v : seeds)
      if (of[v] == kNobody) grow(v);
    dissolve();
  }

  std::vector<std::vector<std::uint32_t>> members;
  std::vector<std::vector<Motion>> motions;  // of each piece at each moment

 private:
  double misses(const std::vector<Motion>& way, std::uint32_t v, double most) const {
    double worst = 0;
    for (std::size_t m = 1; m < at_.size() && worst <= most; ++m) worst = std::max(worst, len(sub(way[m](at_[0][v]), at_[m][v])));
    return worst;
  }
  void fit(std::vector<Motion>& way, const std::vector<std::uint32_t>& by) const {
    std::vector<std::uint32_t> some;  // a few hundred say it as well as all
    const std::size_t every = by.size() / 400 + 1;
    for (std::size_t i = 0; i < by.size(); i += every) some.push_back(by[i]);
    const bool fresh = way.empty();
    way.resize(at_.size());
    for (std::size_t m = 1; m < at_.size(); ++m) way[m] = motion_of(at_[0], at_[m], some, fresh ? way[m - 1] : way[m]);
  }
  void grow(std::uint32_t seed) {
    const std::uint32_t me = std::uint32_t(members.size());
    std::vector<std::uint32_t> in{seed}, by{seed}, next, left;
    of[seed] = me;
    for (const std::uint32_t w : net_.beside(seed)) by.push_back(w);
    std::vector<Motion> way;
    fit(way, by);
    for (const std::uint32_t w : net_.beside(seed)) next.push_back(w);
    std::size_t fitted = 1;
    for (bool more = true; more;) {
      more = false;
      while (!next.empty()) {
        std::vector<std::uint32_t> then;
        for (const std::uint32_t v : next) {
          if (of[v] != kNobody) continue;
          if (misses(way, v, off_) > off_) {
            left.push_back(v);
            continue;
          }
          of[v] = me, in.push_back(v), more = true;
          for (const std::uint32_t w : net_.beside(v))
            if (of[w] == kNobody) then.push_back(w);
        }
        next = std::move(then);
        if (in.size() > 1.5 * double(fitted) + 3) break;
      }
      if (more) {
        fitted = in.size();
        if (in.size() >= 6) fit(way, in);
        next.insert(next.end(), left.begin(), left.end()), left.clear();
        std::ranges::sort(next);
        next.erase(std::ranges::unique(next).begin(), next.end());
      }
    }
    if (in.size() >= 6) {  // as it grew it may have gone from some of the first
      std::vector<std::uint32_t> stay;
      for (const std::uint32_t v : in)
        if (v == seed || misses(way, v, 1.5 * off_) <= 1.5 * off_) stay.push_back(v);
        else of[v] = kNobody;
      if (stay.size() < in.size() && stay.size() >= 6) fit(way, stay);
      in = std::move(stay);
    }
    // What hangs together with it by nothing and goes with it all the same: teeth, buttons, the other shoe.
    for (auto& [first, all] : parts_) {
      if (first == net_.part[seed] || of[all[0]] != kNobody) continue;
      if (!std::ranges::all_of(all, [&](std::uint32_t v) { return of[v] == kNobody && misses(way, v, off_) <= off_; })) continue;
      for (const std::uint32_t v : all) of[v] = me, in.push_back(v);
    }
    members.push_back(std::move(in)), motions.push_back(std::move(way));
  }
  /// The scraps between two that have grown go to these, where that is nearly as good.
  void dissolve() {
    std::vector<std::uint32_t> order(members.size());
    std::iota(order.begin(), order.end(), 0u);
    std::ranges::stable_sort(order, {}, [&](std::uint32_t k) { return members[k].size(); });
    for (const std::uint32_t k : order) {
      std::vector<std::uint32_t> left = members[k];
      std::vector<std::pair<std::uint32_t, std::uint32_t>> moved;
      for (bool more = true; more && !left.empty();) {  // from its rim inward
        more = false;
        std::vector<std::uint32_t> still;
        for (const std::uint32_t v : left) {
          double best = 1.5 * off_;
          std::uint32_t to = kNobody;
          for (const std::uint32_t w : net_.beside(v))
            if (of[w] != k && of[w] != kNobody)
              if (const double d = misses(motions[of[w]], v, best); d < best) best = d, to = of[w];
          if (to == kNobody) still.push_back(v);
          else moved.emplace_back(v, to), of[v] = to, more = true;
        }
        left = std::move(still);
      }
      if (!left.empty()) {
        for (const auto& [v, to] : moved) of[v] = k;
        continue;
      }
      for (const auto& [v, to] : moved) members[to].push_back(v);
      members[k].clear();
    }
  }

  const std::vector<std::vector<Point>>& at_;
  const Net& net_;
  const double off_;
  std::map<std::uint32_t, std::vector<std::uint32_t>> parts_;

 public:
  std::vector<std::uint32_t> of;  // of each point, the piece whose way it goes
};

}  // namespace

Point Motion::operator()(const Point& p) const { return {dot(turn[0], p) + at[0], dot(turn[1], p) + at[1], dot(turn[2], p) + at[2]}; }

Motion motion_of(const std::vector<Point>& first, const std::vector<Point>& now, std::span<const std::uint32_t> of, const Motion& near) {
  Motion out = near;
  if (of.empty()) return out;
  Point a{}, b{};
  for (const std::uint32_t v : of) a = add(a, first[v], 1 / double(of.size())), b = add(b, now[v], 1 / double(of.size()));
  Turn all{};  // of each place now by what it was
  double size = 0;
  for (const std::uint32_t v : of) {
    const Point p = sub(first[v], a), q = sub(now[v], b);
    for (std::size_t r = 0; r < 3; ++r) all[r] = add(all[r], p, q[r]);
    size += len(p) * len(q);
  }
  if (size > 0) {
    for (int round = 0; round < 200; ++round) {
      Turn s;  // now, by the turned: alike on both sides of its diagonal once the turn is right
      for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 3; ++c) s[r][c] = dot(all[r], out.turn[c]) / size;
      const Point t{s[2][1] - s[1][2], s[0][2] - s[2][0], s[1][0] - s[0][1]};
      const double sum = s[0][0] + s[1][1] + s[2][2];
      // Newton's step where the way there is down hill in all directions, and else a plain one.
      const double xx = sum - s[0][0] + 1e-9, yy = sum - s[1][1] + 1e-9, zz = sum - s[2][2] + 1e-9;
      const double xy = -(s[0][1] + s[1][0]) / 2, xz = -(s[0][2] + s[2][0]) / 2, yz = -(s[1][2] + s[2][1]) / 2;
      const double det = xx * (yy * zz - yz * yz) - xy * (xy * zz - yz * xz) + xz * (xy * yz - yy * xz);
      Point w;
      if (xx > 0 && xx * yy - xy * xy > 0 && det > 0) {
        w = {((yy * zz - yz * yz) * t[0] + (xz * yz - xy * zz) * t[1] + (xy * yz - xz * yy) * t[2]) / det,
             ((xz * yz - xy * zz) * t[0] + (xx * zz - xz * xz) * t[1] + (xy * xz - xx * yz) * t[2]) / det,
             ((xy * yz - xz * yy) * t[0] + (xy * xz - xx * yz) * t[1] + (xx * yy - xy * xy) * t[2]) / det};
        if (const double l = len(w); l > 1) w = add({}, w, 1 / l);
      } else {  // about each way as far as it is steep there: a long thin one that is turned about itself is as soon there
        w = {t[0] / (std::abs(xx) + 1e-9), t[1] / (std::abs(yy) + 1e-9), t[2] / (std::abs(zz) + 1e-9)};
        if (const double l = len(w); l > 1) w = add({}, w, 1 / l);
        if (len(w) < 1e-9) w = {1e-3, 2e-3, 3e-3};  // turned right about: any way is as good
      }
      if (len(w) < 1e-13) break;
      out.turn = squared(after(turn_of(w), out.turn));
    }
  }
  out.at = {};
  out.at = sub(b, out(a));
  return out;
}

Pieces pieces_of(const std::vector<std::vector<Point>>& at, const std::vector<Face>& faces, double off, std::size_t most) {
  const Net net(at[0].size(), faces);
  Pieces out;
  out.off = off;
  double least = 0;  // what is asked for anew is no less, or nothing would never grow
  for (const std::vector<Point>& all : at)
    for (const Point& p : all)
      for (const double x : p) least = std::max(least, 1e-9 * std::abs(x));
  std::optional<Grown> by;
  for (;;) {
    by.emplace(at, net, out.off);
    const std::ptrdiff_t many = std::ranges::count_if(by->members, [](const auto& m) { return !m.empty(); });
    if (std::size_t(many) <= most) break;
    out.off = std::max(out.off * std::clamp(std::sqrt(double(many) / double(most)), 1.25, 4.), least);
  }
  const Grown& grown = *by;
  // Which parts are bodies, and which are sheets.
  std::map<std::uint32_t, std::vector<Face>> parts;
  for (const Face& f : faces) parts[net.part[f[0]]].push_back(f);
  double inside = 0;
  std::set<std::uint32_t> sheets;
  Point low = at[0][0], high = low;
  for (const Point& p : at[0])
    for (std::size_t k = 0; k < 3; ++k) low[k] = std::min(low[k], p[k]), high[k] = std::max(high[k], p[k]);
  const double thick = kBack * std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]});
  for (const auto& [first, its] : parts) {
    const auto rim = rim_of(its);
    std::vector<Point> points = at[0];
    std::vector<Face> over;
    close(rim, points, over);
    if (area_of(points, over) > kFills * area_of(at[0], its)) {
      sheets.insert(first);
      continue;
    }
    over.insert(over.end(), its.begin(), its.end());
    inside += volume_of(points, over);
  }
  std::vector<std::array<std::vector<Face>, 2>> its(grown.members.size());  // of each piece, the faces of bodies and those of sheets
  for (Face f : faces) {
    const std::size_t sheet = sheets.contains(net.part[f[0]]);
    if (inside < 0 && !sheet) std::swap(f[1], f[2]);  // it is inside out
    for (std::size_t k = 0; k < 3; ++k) {
      const std::uint32_t p = grown.of[f[k]];
      if ((k > 0 && grown.of[f[0]] == p) || (k > 1 && grown.of[f[1]] == p)) continue;
      its[p][sheet].push_back(f);
    }
  }
  out.motions.resize(at.size());
  for (std::size_t p = 0; p < its.size(); ++p)
    for (const bool sheet : {false, true}) {
      if (its[p][sheet].empty()) continue;
      Piece piece;
      piece.open = sheet;
      std::map<std::uint32_t, std::uint32_t> as;
      for (const Face& f : its[p][sheet]) {
        Face to;
        for (std::size_t k = 0; k < 3; ++k) {
          const auto [found, fresh] = as.try_emplace(f[k], std::uint32_t(piece.points.size()));
          if (fresh) piece.points.push_back(at[0][f[k]]);
          to[k] = found->second;
        }
        piece.faces.push_back(to);
      }
      if (!sheet) {  // each of what hangs together in it by itself, as a hand and a shoe may go one way
        const Net own(piece.points.size(), piece.faces);
        std::map<std::uint32_t, std::vector<Face>> lots;
        for (const Face& f : piece.faces) lots[own.part[f[0]]].push_back(f);
        Piece whole;
        for (auto& [first, lot] : lots) {
          std::map<std::uint32_t, std::uint32_t> names;
          std::vector<Point> points;
          for (Face& f : lot)
            for (std::uint32_t& v : f) {
              const auto [found, fresh] = names.try_emplace(v, std::uint32_t(points.size()));
              if (fresh) points.push_back(piece.points[v]);
              v = found->second;
            }
          if (const auto rim = rim_of(lot); !rim.empty()) {
            std::vector<Point> more = points;
            std::vector<Face> all = lot;
            close(rim, more, all);
            if (volume_of(more, all) > kThin * std::pow(area_of(more, all), 1.5)) points = std::move(more), lot = std::move(all);
            else back(points, lot, thick);
          }
          const std::uint32_t from = std::uint32_t(whole.points.size());
          whole.points.insert(whole.points.end(), points.begin(), points.end());
          for (const Face& f : lot) whole.faces.push_back({f[0] + from, f[1] + from, f[2] + from});
        }
        piece = std::move(whole);
      }
      piece.of = grown.members[p];
      std::ranges::sort(piece.of);
      piece.by = piece.of;
      if (piece.of.size() < 6) {  // so few may lie on a line: what is beside them says how it turns
        std::set<std::uint32_t> more(piece.of.begin(), piece.of.end());
        for (const std::uint32_t v : grown.members[p])
          for (const std::uint32_t w : net.beside(v)) more.insert(w);
        piece.by.assign(more.begin(), more.end());
      }
      for (std::size_t m = 0; m < at.size(); ++m) out.motions[m].push_back(m ? motion_of(at[0], at[m], piece.by, grown.motions[p][m]) : Motion{});
      out.all.push_back(std::move(piece));
    }
  return out;
}

}  // namespace palladion::daemon::jobs
