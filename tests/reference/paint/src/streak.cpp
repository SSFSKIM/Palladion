#include "streak.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <unordered_map>

#include "area.h"

namespace palladion::reference::soft {
namespace {

using area::Edge;
using area::operator+;
using area::operator*;

constexpr double kReach = 6;   // sigmas; past them lies 2e-9 of the Gaussian
constexpr int kFine = 3;       // the level past which the source's own paints come no nearer (area.h kFineInside)
constexpr std::size_t kMost = 60;       // seams in a box, of those that aren't level,
constexpr std::size_t kMostLevel = 400;  // and of those that are

double below(double z) { return 0.5 * std::erfc(-z / std::numbers::sqrt2); }  // of the Gaussian

}  // namespace

// All of it is said in u, along the blur, and v, across it.
struct Streak::Impl {
  std::shared_ptr<const area::Ready> ready;
  int axis;
  double sigma, near;
  bool light, plain;
  std::uint64_t serial;

  P2 turned(P2 p) const { return axis == 0 ? p : P2{p.y, p.x}; }  // from the source's coordinates and back
  Rgba mean_of(const Rgba& c) const { return light ? area::as_light(c) : c; }

  // A height across which it jumps or bends: a level part of an outline, where one turns back, or a corner of it.
  struct Flat {
    double u0, u1, v;
    double slope = 0;  // of the more nearly level side of a corner, dv / du
  };
  struct Level {
    std::once_flag once;
    std::vector<std::pair<std::uint32_t, Edge>> edges;  // with their region
    std::vector<Flat> flats;                            // by v
    double first = 0, high = 1;
    std::vector<std::vector<std::uint32_t>> strips;     // of equal height, which edges run through each
    P2 low{INFINITY, INFINITY}, top{-INFINITY, -INFINITY};
    int strip(double v) const { return int(std::clamp(std::floor((v - first) / high), 0.0, double(strips.size()) - 1)); }
    template <class F>
    void between(double v0, double v1, F&& fn) const {  // once each; some beside them too
      if (strips.empty()) return;
      const int a = strip(v0), b = strip(v1);
      for (int k = a; k <= b; ++k)
        for (const std::uint32_t e : strips[std::size_t(k)])
          if (k == a || strip(edges[e].second.ya) == k) fn(edges[e].first, edges[e].second);
    }
  };
  mutable std::array<Level, 12> levels;

  const Level& made(int k) const {
    Level& l = levels[std::size_t(std::min(k, 11))];
    std::call_once(l.once, [&] {
      const auto& regions = ready->picture.regions;
      for (std::uint32_t r = 0; r < regions.size(); ++r) {
        const auto edges = outline::edges(regions[r], near * std::pow(0.25, k), std::nullopt, [&](std::vector<P2>& q) {
          for (P2& p : q) p = turned(p);
          for (std::size_t i = 0; i < q.size(); ++i)
            if (const P2 a = q[i], b = q[(i + 1) % q.size()]; a.y == b.y && a.x != b.x) l.flats.push_back({std::min(a.x, b.x), std::max(a.x, b.x), a.y});
        });
        // Where no edge goes on from another in the same direction the outline turns back.
        struct Hash {
          std::size_t operator()(const std::array<double, 2>& p) const { return std::hash<double>{}(p[0]) * 1099511628211ull ^ std::hash<double>{}(p[1]); }
        };
        struct End {
          std::array<int, 2> open{};
          std::array<P2, 2> way{};  // of the last edge that begins there, and that ends
          int edges = 0;
        };
        std::unordered_map<std::array<double, 2>, End, Hash> ends;
        for (const Edge& e : edges) {
          const std::size_t way = e.dir > 0 ? 0 : 1;
          End &from = ends[{e.xa, e.ya}], &to = ends[{e.xb, e.yb}];
          const P2 along{e.xb - e.xa, e.yb - e.ya};
          from.open[way] += e.dir, from.way[0] = along, ++from.edges;
          to.open[way] -= e.dir, to.way[1] = along, ++to.edges;
          l.edges.emplace_back(r, e);
          l.low = {std::min({l.low.x, e.xa, e.xb}), std::min(l.low.y, e.ya)};
          l.top = {std::max({l.top.x, e.xa, e.xb}), std::max(l.top.y, e.yb)};
        }
        for (const auto& [p, n] : ends)
          if (n.open[0] != 0 || n.open[1] != 0 || n.edges != 2)
            l.flats.push_back({p[0], p[0], p[1]});
          else if (const P2 a = n.way[0], b = n.way[1]; std::fabs(cross(a, b)) > 0.1 * std::hypot(a.x, a.y) * std::hypot(b.x, b.y))
            l.flats.push_back({p[0], p[0], p[1], std::min(a.y / std::max(std::fabs(a.x), 1e-300), b.y / std::max(std::fabs(b.x), 1e-300))});
      }
      std::sort(l.flats.begin(), l.flats.end(), [](const Flat& a, const Flat& b) { return a.v < b.v; });
      if (l.edges.empty()) return;
      l.first = l.low.y;
      const double count = std::clamp(double(l.edges.size()) / 8, 1.0, 4096.0);
      l.high = std::max((l.top.y - l.low.y) / count, 1e-300);
      l.strips.resize(std::size_t(count) + 1);
      for (std::uint32_t e = 0; e < l.edges.size(); ++e)
        for (int s = l.strip(l.edges[e].second.ya), last = l.strip(l.edges[e].second.yb); s <= last; ++s) l.strips[std::size_t(s)].push_back(e);
    });
    return l;
  }

  // A part of a line that the same draws cover.
  struct Part {
    double u0, u1;
    std::vector<std::uint32_t> draws;
    bool constant;
    Rgba color;  // what is averaged, of a constant one
  };
  struct Line {
    std::uint64_t serial = 0;
    int level = 0;
    double v = 0;
    std::shared_ptr<const std::vector<Part>> parts;
  };
  std::shared_ptr<const std::vector<Part>> line(double v, int level) const {
    thread_local std::array<Line, 12> last;
    thread_local std::size_t next = 0;
    for (const Line& l : last)
      if (l.serial == serial && l.level == level && l.v == v) return l.parts;
    std::vector<Part> parts;
    struct Crossing {
      double u;
      std::uint32_t region;
      int dir;
    };
    std::vector<Crossing> all;
    this->made(level).between(v, v, [&](std::uint32_t r, const Edge& e) {
      if (e.ya <= v && v < e.yb) all.push_back({area::x_at(e, v), r, e.dir});
    });
    std::sort(all.begin(), all.end(), [](const Crossing& a, const Crossing& b) { return a.u < b.u; });
    const Picture& picture = ready->picture;
    std::vector<std::pair<std::uint32_t, int>> wind;
    const auto in = [&](std::uint32_t r) {
      const auto it = std::find_if(wind.begin(), wind.end(), [&](const auto& w) { return w.first == r; });
      if (it == wind.end()) return false;
      return picture.regions[r].even_odd && !picture.regions[r].stroke ? it->second % 2 != 0 : it->second != 0;
    };
    mix::Mixer mixer(picture, ready->shaders, false);
    for (std::size_t k = 0; k + 1 < all.size(); ++k) {
      const auto it = std::find_if(wind.begin(), wind.end(), [&](const auto& w) { return w.first == all[k].region; });
      if (it == wind.end())
        wind.emplace_back(all[k].region, all[k].dir);
      else
        it->second += all[k].dir;
      if (!(all[k].u < all[k + 1].u)) continue;
      Part part{all[k].u, all[k + 1].u, {}, true, {}};
      for (const auto& [r, n] : wind)
        if (n != 0)
          for (std::uint32_t d : ready->draws_of[r])
            if (const Draw& draw = picture.draws[d]; in(draw.region) && std::all_of(draw.clips.begin(), draw.clips.end(), in)) part.draws.push_back(d);
      if (part.draws.empty()) continue;
      std::sort(part.draws.begin(), part.draws.end());
      if (!parts.empty() && parts.back().u1 == part.u0 && parts.back().draws == part.draws) {
        parts.back().u1 = part.u1;
        continue;
      }
      part.constant = std::all_of(part.draws.begin(), part.draws.end(), [&](std::uint32_t d) { return ready->shaders[d].constant(); });
      if (part.constant) part.color = mean_of(mixer(part.draws, 0, 0, false, 0));
      parts.push_back(std::move(part));
    }
    const auto made = std::make_shared<const std::vector<Part>>(std::move(parts));
    last[next++ % last.size()] = {serial, level, v, made};
    return made;
  }

  // Where the paints jump or bend on a line from (a, v) to (b, v); and the length that shows all else in them.
  double cuts(const Part& part, double a, double b, double v, int level, std::vector<double>& at) const {
    const P2 p = turned({a, v}), q = turned({b, v});
    double length = sigma;
    const auto take = [&](double t) {  // from p to q
      if (t > 0 && t < 1) at.push_back(a + t * (b - a));
    };
    for (std::uint32_t d : part.draws) {
      const mix::Shader& shader = ready->shaders[d];
      if (shader.constant()) continue;
      std::vector<mix::Shader::Line> lines;
      std::vector<mix::Shader::Circle> circles;
      std::vector<std::pair<P2, P2>> chords;
      const double detail = shader.seams(p, q, level, level, lines, circles, chords);
      if (detail > 0) length = std::min(length, (b - a) / (5 * std::min(detail, 1000.0)));
      if (!chords.empty()) length = std::min(length, (b - a) / 16);
      const P2 way = q - p;
      for (const auto& [g, h] : chords) {
        const double from = cross(way, g - p), to = cross(way, h - p), all = dot(way, way);
        if (from == to || std::max(std::fabs(from), std::fabs(to)) <= 1e-12 * all)
          take(dot(g - p, way) / all), take(dot(h - p, way) / all);
        else if ((from <= 0) != (to <= 0))
          take(dot(g + (from / (from - to)) * (h - g) - p, way) / all);
      }
      for (const auto& l : lines) {
        const double from = l.a * p.x + l.b * p.y - l.c, to = l.a * q.x + l.b * q.y - l.c;
        if (from != to) take(from / (from - to));
      }
      if (shader.squares())
        for (const auto& l : shader.between_squares()) {
          const double from = l.a * p.x + l.b * p.y + l.c, to = l.a * q.x + l.b * q.y + l.c;
          if (from == to) continue;
          for (double n = std::max(std::floor(std::min(from, to)) + 1, l.first); n < std::max(from, to) && n <= l.last; ++n) take((from - n) / (from - to));
        }
      for (const auto& c : circles) {
        // The line in the circle's coordinates, by the map that leads from them.
        const P2 o = c.of->to_pixels({0, 0}), x = c.of->to_pixels({1, 0}) - o, y = c.of->to_pixels({0, 1}) - o;
        const auto there = [&](P2 g) { return (1 / cross(x, y)) * P2{cross(g - o, y), cross(x, g - o)}; };
        const P2 from = there(p) - c.centre, way = there(q) - there(p);
        const double A = dot(way, way), B = dot(from, way), D = B * B - A * (dot(from, from) - c.radius * c.radius);
        if (!(A > 0) || D < 0) continue;
        take((-B - std::sqrt(D)) / A);
        take((-B + std::sqrt(D)) / A);
      }
    }
    return length;
  }

  Rgba at(P2 p, int level) const {
    const P2 here = turned(p);
    const int painted = std::min(level, kFine);
    Rgba sum;
    std::optional<mix::Mixer> mixer;
    const auto held = line(here.y, level);  // a streak in the source asks for others meanwhile
    const std::vector<Part>& parts = *held;
    auto k = std::lower_bound(parts.begin(), parts.end(), here.x - kReach * sigma, [](const Part& s, double u) { return s.u1 < u; });
    for (; k != parts.end() && k->u0 < here.x + kReach * sigma; ++k) {
      if (k->constant) {
        sum = sum + (below((k->u1 - here.x) / sigma) - below((k->u0 - here.x) / sigma)) * k->color;
        continue;
      }
      if (!mixer) mixer.emplace(ready->picture, ready->shaders, false);
      const double a = std::max(k->u0, here.x - kReach * sigma), b = std::min(k->u1, here.x + kReach * sigma);
      const auto by = [&](double from, double to, int n) {
        const area::Rule& rule = area::rule(n);
        Rgba s;
        for (std::size_t q = 0; q < std::size_t(n); ++q) {
          const double u = from + rule.x[q] * (to - from), z = (u - here.x) / sigma;
          const P2 g = turned({u, here.y});
          s = s + ((to - from) * rule.w[q] * std::exp(-0.5 * z * z) / (sigma * std::sqrt(2 * std::numbers::pi))) * mean_of((*mixer)(k->draws, g.x, g.y, false, painted));
        }
        return s;
      };
      const double enough = 2e-6 * std::pow(0.25, painted);
      const auto whole = [&](const auto& self, double from, double to, int depth) -> Rgba {
        const Rgba fine = by(from, to, 6);
        if (depth >= 16 || area::apart(fine, by(from, to, 5)) <= enough) return fine;
        const double m = 0.5 * (from + to);
        return self(self, from, m, depth + 1) + self(self, m, to, depth + 1);
      };
      std::vector<double> ends{a, b};
      const double length = cuts(*k, a, b, here.y, painted, ends);
      std::sort(ends.begin(), ends.end());
      for (std::size_t e = 0; e + 1 < ends.size(); ++e) {
        if (!(ends[e] < ends[e + 1])) continue;
        const int n = std::max(1, int(std::ceil((ends[e + 1] - ends[e]) / length * (1 + 0.4 * level))));
        for (int i = 0; i < n; ++i)
          sum = sum + whole(whole, ends[e] + (ends[e + 1] - ends[e]) * i / n, ends[e] + (ends[e + 1] - ends[e]) * (i + 1) / n, 0);
      }
    }
    return light ? area::from_light(sum) : sum;
  }
};

Streak::Streak(const Picture& source, std::array<double, 2> sigma, bool light, double near) : impl_(std::make_unique<Impl>()) {
  static std::atomic<std::uint64_t> serial{0};
  Impl& m = *impl_;
  m.axis = sigma[0] > 0 ? 0 : 1;
  m.sigma = std::max(sigma[0], sigma[1]);
  m.near = near;
  m.light = light;
  m.serial = ++serial;
  m.ready = std::make_shared<const area::Ready>(source, near);
  m.plain = std::all_of(m.ready->shaders.begin(), m.ready->shaders.end(), [](const mix::Shader& s) { return s.constant(); });
}
Streak::~Streak() = default;

Rgba Streak::at(P2 p, int level) const { return impl_->at(p, std::min(level, 11)); }

double Streak::sigmas(P2 low, P2 high) const {
  const Impl& m = *impl_;
  const P2 lo = m.turned(low), hi = m.turned(high);
  const double most = (hi.x - lo.x) / m.sigma;
  if (!(most > 2) || !m.plain) return most;
  bool any = false;
  m.made(0).between(lo.y, hi.y, [&](std::uint32_t, const Edge& e) {
    any = any || (e.yb >= lo.y && e.ya <= hi.y && std::max(e.xa, e.xb) > lo.x - kReach * m.sigma && std::min(e.xa, e.xb) < hi.x + kReach * m.sigma);
  });
  return any ? most : 0;
}

bool Streak::reaches(P2 low, P2 high) const {
  const Impl& m = *impl_;
  const auto& l = m.made(0);
  const P2 lo = m.turned(low), hi = m.turned(high);
  const double by = (kReach + 1) * m.sigma + 2 * m.near;
  return hi.x > l.low.x - by && lo.x < l.top.x + by && hi.y > l.low.y - 2 * m.near && lo.y < l.top.y + 2 * m.near;
}

double Streak::seams(P2 low, P2 high, int level, std::vector<std::pair<P2, P2>>& out) const {
  const Impl& m = *impl_;
  const auto& l = m.made(std::min(level, 11));
  const P2 lo = m.turned(low), hi = m.turned(high);
  const double by = kReach * m.sigma, height = hi.y - lo.y;
  std::vector<double> flat;                   // heights that are named all across
  std::vector<std::pair<P2, P2>> others;
  double many = 0;
  // It goes over across a line of the source within some sigmas along: within less than the box where that is nearly level.
  const auto named = [&](P2 a, P2 b) {
    const double rise = std::fabs(b.y - a.y), run = std::fabs(b.x - a.x);
    if (std::max(a.y, b.y) < lo.y || std::min(a.y, b.y) > hi.y || std::max(a.x, b.x) < lo.x - by || std::min(a.x, b.x) > hi.x + by) return;
    if (!(m.sigma * rise < height * run)) return;
    if (rise <= 1e-9 * height) return flat.push_back(a.y);
    for (const double k : {-3.0, -1.5, 0.0, 1.5, 3.0}) {
      const P2 at{k * m.sigma, 0}, p = a + at, q = b + at;
      if (others.size() <= kMost && std::max(p.x, q.x) >= lo.x && std::min(p.x, q.x) <= hi.x) others.emplace_back(p, q);
    }
  };
  for (auto f = std::lower_bound(l.flats.begin(), l.flats.end(), lo.y, [](const Impl::Flat& a, double v) { return a.v < v; }); f != l.flats.end() && f->v <= hi.y; ++f)
    if (f->u1 >= lo.x - by && f->u0 <= hi.x + by && m.sigma * f->slope < height) flat.push_back(f->v);
  l.between(lo.y, hi.y, [&](std::uint32_t, const Edge& e) { named({e.xa, e.ya}, {e.xb, e.yb}); });

  // What the source's paints have across the blur stays as sharp.
  if (!m.plain) {
    const P2 from{lo.x - by, lo.y}, to{hi.x + by, hi.y};
    const auto line = [&](double a, double b, double c) {  // a u + b v = c
      if (b == 0) return;
      named({from.x, (c - a * from.x) / b}, {to.x, (c - a * to.x) / b});
    };
    for (std::uint32_t d = 0; d < m.ready->shaders.size(); ++d) {
      const mix::Shader& shader = m.ready->shaders[d];
      if (shader.constant()) continue;
      std::vector<mix::Shader::Line> lines;
      std::vector<mix::Shader::Circle> circles;
      std::vector<std::pair<P2, P2>> chords;
      const auto in = [&](P2 a, P2 b) {
        const P2 p = m.turned(a), q = m.turned(b);
        return shader.seams(p, q, level, std::min(level, kFine), lines, circles, chords);
      };
      if (in(from, to) > 0) {
        // Along the blur there is more than is named: what there is across it, at some places.
        lines.clear(), circles.clear(), chords.clear();
        constexpr int places = 5;
        for (int k = 0; k < places; ++k) {
          const double u = from.x + (to.x - from.x) * k / (places - 1);
          many = std::max(many, in({u, from.y}, {u, to.y}));
        }
        if (!chords.empty()) many = std::max(many, 2.0 + 0.7 * level);  // what is seen there goes on between them, nobody says how
      }
      for (const auto& s : lines) m.axis == 0 ? line(s.a, s.b, s.c) : line(s.b, s.a, s.c);
      for (const auto& [p, q] : chords) named(m.turned(p), m.turned(q));
      if (shader.squares())
        for (const auto& s : shader.between_squares()) {
          const double a = m.axis == 0 ? s.a : s.b, b = m.axis == 0 ? s.b : s.a;
          if (!(m.sigma * std::fabs(a) < height * std::fabs(b))) continue;
          const std::array<double, 4> at{a * from.x + b * from.y, a * to.x + b * from.y, a * from.x + b * to.y, a * to.x + b * to.y};
          const double least = *std::min_element(at.begin(), at.end()) + s.c, most = *std::max_element(at.begin(), at.end()) + s.c;
          if (most - least > double(kMostLevel)) many = std::max(many, most - least);
          else
            for (double n = std::max(std::floor(least) + 1, s.first); n < most && n <= s.last; ++n) line(a, b, n - s.c);
        }
      for (const auto& c : circles) {
        // Its chords near where it is level, with those two places.
        const auto place = [&](double turn) { return m.turned(c.of->to_pixels({c.centre.x + c.radius * std::cos(turn), c.centre.y + c.radius * std::sin(turn)})); };
        const P2 o = m.turned(c.of->to_pixels(c.centre)), x = place(0) - o, y = place(0.5 * std::numbers::pi) - o;
        const double top = std::atan2(y.y, x.y), wide = std::hypot(x.x, y.x);
        for (const double at : {top, top + std::numbers::pi}) {
          const P2 peak = place(at);
          if (peak.y >= lo.y && peak.y <= hi.y && peak.x > from.x - wide && peak.x < to.x + wide) flat.push_back(peak.y);
          const auto part = [&](const auto& self, double t0, double t1, P2 p, P2 q, int depth) -> void {
            const double t = 0.5 * (t0 + t1);
            const P2 middle = place(t), off = middle - 0.5 * (p + q);
            const double bulge = 2 * std::hypot(off.x, off.y);
            if (std::min(p.y, q.y) - bulge > hi.y || std::max(p.y, q.y) + bulge < lo.y || std::min(p.x, q.x) - bulge > to.x || std::max(p.x, q.x) + bulge < from.x) return;
            if (depth < 24 && bulge > 0.02 * height && others.size() <= kMost) {
              self(self, t0, t, p, middle, depth + 1);
              self(self, t, t1, middle, q, depth + 1);
              return;
            }
            named(p, q);
          };
          for (const double side : {-1.0, 1.0}) part(part, at, at + side * 0.5 * std::numbers::pi, peak, place(at + side * 0.5 * std::numbers::pi), 0);
        }
      }
    }
  }
  std::sort(flat.begin(), flat.end());
  flat.erase(std::unique(flat.begin(), flat.end()), flat.end());
  std::erase_if(flat, [&](double v) { return !(v >= lo.y && v <= hi.y); });
  if (flat.size() > kMostLevel) return 2 * area::kMostPeriods;  // nothing would be sure of these
  for (double v : flat) out.emplace_back(m.turned({lo.x, v}), m.turned({hi.x, v}));
  if (others.size() > kMost) return std::max(many, 2.0 + 0.7 * level);
  for (const auto& [a, b] : others) out.emplace_back(m.turned(a), m.turned(b));
  return many;
}

}  // namespace palladion::reference::soft
