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
constexpr std::size_t kMost = 60;  // seams in a box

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

  // A place across which it jumps: a level part of an outline, or where one turns back.
  struct Flat {
    double u0, u1, v;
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
        std::unordered_map<std::array<double, 2>, std::array<int, 2>, Hash> ends;
        for (const Edge& e : edges) {
          const std::size_t way = e.dir > 0 ? 0 : 1;
          ends[{e.xa, e.ya}][way] += e.dir;
          ends[{e.xb, e.yb}][way] -= e.dir;
          l.edges.emplace_back(r, e);
          l.low = {std::min({l.low.x, e.xa, e.xb}), std::min(l.low.y, e.ya)};
          l.top = {std::max({l.top.x, e.xa, e.xb}), std::max(l.top.y, e.yb)};
        }
        for (const auto& [p, n] : ends)
          if (n[0] != 0 || n[1] != 0) l.flats.push_back({p[0], p[0], p[1]});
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
    std::vector<Part> parts;
  };
  const std::vector<Part>& line(double v, int level) const {
    thread_local std::array<Line, 12> last;
    thread_local std::size_t next = 0;
    for (const Line& l : last)
      if (l.serial == serial && l.level == level && l.v == v) return l.parts;
    Line made{serial, level, v, {}};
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
      if (!made.parts.empty() && made.parts.back().u1 == part.u0 && made.parts.back().draws == part.draws) {
        made.parts.back().u1 = part.u1;
        continue;
      }
      part.constant = std::all_of(part.draws.begin(), part.draws.end(), [&](std::uint32_t d) { return ready->shaders[d].constant(); });
      if (part.constant) part.color = mean_of(mixer(part.draws, 0, 0, false, 0));
      made.parts.push_back(std::move(part));
    }
    Line& mine = last[next++ % last.size()];
    mine = std::move(made);
    return mine.parts;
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
    const auto& parts = line(here.y, level);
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
        const int n = std::max(1, int(std::ceil((ends[e + 1] - ends[e]) / length)));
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

bool Streak::seams(P2 low, P2 high, int level, std::vector<std::pair<P2, P2>>& out) const {
  const Impl& m = *impl_;
  const auto& l = m.made(std::min(level, 11));
  const P2 lo = m.turned(low), hi = m.turned(high);
  const double by = kReach * m.sigma, height = hi.y - lo.y;
  const std::size_t before = out.size();
  const auto put = [&](P2 a, P2 b) { out.emplace_back(m.turned(a), m.turned(b)); };
  double last = NAN;
  for (auto f = std::lower_bound(l.flats.begin(), l.flats.end(), lo.y, [](const Impl::Flat& a, double v) { return a.v < v; }); f != l.flats.end() && f->v <= hi.y; ++f) {
    if (f->v == last || f->u1 < lo.x - by || f->u0 > hi.x + by) continue;
    put({lo.x, f->v}, {hi.x, f->v});
    last = f->v;
  }
  // It goes over across an outline within some sigmas along: within less than the box where that is nearly level.
  l.between(lo.y, hi.y, [&](std::uint32_t, const Edge& e) {
    if (out.size() - before > kMost || e.yb < lo.y || e.ya > hi.y || !(m.sigma * (e.yb - e.ya) < height * std::fabs(e.xb - e.xa))) return;
    for (const double k : {-3.0, -1.5, 0.0, 1.5, 3.0}) {
      const P2 a{e.xa + k * m.sigma, e.ya}, b{e.xb + k * m.sigma, e.yb};
      if (std::max(a.x, b.x) >= lo.x && std::min(a.x, b.x) <= hi.x) put(a, b);
    }
  });
  if (out.size() - before <= kMost) return true;
  out.resize(before);
  return false;
}

}  // namespace palladion::reference::soft
