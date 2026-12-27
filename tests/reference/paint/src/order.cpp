#include "order.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

#include "area.h"

namespace palladion::reference {
namespace {

constexpr double kSame = 1e-6;  // of a distance: nearer to one another than this, two stand at one

// The integral from 0 of the density of a point of a square's shadow along (cx, cy), both not below 0 and cx + cy > 0, about
// the shadow's middle: how much of the square lies below `t`.
double below(double t, double cx, double cy) {
  const double large = std::max(cx, cy), small = std::min(cx, cy), side = std::fabs(t), end = 0.5 * (large + small), flat = 0.5 * (large - small);
  double part;  // of what lies between the middle and `side`
  if (side >= end)
    part = 0.5;
  else if (side <= flat)
    part = side / large;
  else
    part = 0.5 - 0.5 * (end - side) * (end - side) / (large * small);
  return t < 0 ? 0.5 - part : 0.5 + part;
}

// How much of the pixel about `q` and of the lens sees the plane where its nearness is less than `c`.
double farther(const Stance& s, P2 q, double c) {
  const double gx = s.nearness[0], gy = s.nearness[1], g = std::hypot(gx, gy);
  // Along the slope the source of a ray goes one way as the point does: it lies before the line where the nearness is c if
  // the point lies before that line moved by the lens's place times the disc's radius there.
  const double here = at(s.nearness, q);
  const double slope = std::hypot(s.radius[0], s.radius[1]) * (s.radius[0] * gx + s.radius[1] * gy < 0 ? -1 : 1);
  const double line = (c - here) / g, r = std::min(std::fabs(at(s.radius, q) + slope * line), s.most);
  const double cx = std::fabs(gx) / g, cy = std::fabs(gy) / g, end = 0.5 * (cx + cy), flat = 0.5 * std::fabs(cx - cy);
  if (line - r >= end) return 1;
  if (line + r <= -end) return 0;
  if (r < 1e-9) return below(line, cx, cy);
  // The lens's place along the slope is sin a, with the density 2 / pi cos^2 a.
  std::vector<double> ends{-0.5 * std::numbers::pi, 0.5 * std::numbers::pi};
  for (double e : {-end, -flat, 0.0, flat, end})
    if (const double v = (e - line) / r; v > -1 && v < 1) ends.push_back(std::asin(v));
  std::sort(ends.begin(), ends.end());
  const area::Rule& rule = area::rule(6);
  double sum = 0;
  for (std::size_t k = 0; k + 1 < ends.size(); ++k) {
    constexpr int parts = 3;
    const double wide = (ends[k + 1] - ends[k]) / parts;
    for (int part = 0; part < parts; ++part)
      for (std::size_t p = 0; p < std::size_t(rule.n); ++p) {
        const double a = ends[k] + (part + rule.x[p]) * wide, co = std::cos(a);
        sum += wide * rule.w[p] * co * co * below(line + r * std::sin(a), cx, cy);
      }
  }
  return std::clamp(2 / std::numbers::pi * sum, 0.0, 1.0);
}

// What of the pixel and the lens lies on one side of where two things change places: c + q x + w y + x m y, by the point x
// of the pixel from its middle and the lens's place y. It is linear in either while the other stays.
struct Divide {
  double c = 0;
  P2 q, w;
  double m[2][2] = {{0, 0}, {0, 0}};
  Row by_lens(P2 x) const { return {w.x + x.x * m[0][0] + x.y * m[1][0], w.y + x.x * m[0][1] + x.y * m[1][1], c + q.x * x.x + q.y * x.y}; }
  Row by_point(P2 y) const { return {q.x + m[0][0] * y.x + m[0][1] * y.y, q.y + m[1][0] * y.x + m[1][1] * y.y, c + w.x * y.x + w.y * y.y}; }
  bool there() const {  // whether it runs through them at all
    double low = INFINITY, high = -INFINITY;
    for (int k = 0; k < 4; ++k) {
      const Row r = by_lens({k & 1 ? 0.5 : -0.5, k >> 1 ? 0.5 : -0.5});
      const double wide = std::hypot(r[0], r[1]);
      low = std::min(low, r[2] - wide), high = std::max(high, r[2] + wide);
    }
    return low < 0 && high > 0;
  }
};
// Where the linear function `l` of the frame is 0 at the point that a ray takes from the plane: q - y r, r the disc's radius
// there, which is r(q) / (1 + y . its slope), held to `most`.
void dividing(std::vector<Divide>& out, const Row& l, const Stance& s, P2 middle) {
  const double l0 = at(l, middle), r0 = at(s.radius, middle), rx = s.radius[0], ry = s.radius[1], steep = s.steep();
  const auto add = [&](const Divide& d) {
    if (d.there()) out.push_back(d);
  };
  const double large = (std::fabs(r0) + 0.71 * steep) / (1 - std::min(steep, 0.95)), small = (std::fabs(r0) - 0.71 * steep) / (1 + steep);
  if (small < s.most)
    add({l0, {l[0], l[1]}, {l0 * rx - r0 * l[0], l0 * ry - r0 * l[1]}, {{0, l[0] * ry - rx * l[1]}, {l[1] * rx - ry * l[0], 0}}});
  if (large > s.most)
    for (double side : {s.most, -s.most}) {
      add({l0, {l[0], l[1]}, {-side * l[0], -side * l[1]}});
      if (small < s.most) add({r0 - side, {rx, ry}, {-side * rx, -side * ry}});
    }
}

// Of a polygon its area and middle; `round`: of what lies in the unit circle.
struct Piece {
  double area = 0;
  P2 middle;
};
Piece piece(const std::vector<P2>& polygon, bool round) {
  double area = 0;
  P2 sum{0, 0};
  const auto cross = [](P2 a, P2 b) { return a.x * b.y - a.y * b.x; };
  for (std::size_t k = 0; k < polygon.size(); ++k) {
    const P2 a = polygon[k], b = polygon[(k + 1) % polygon.size()], d = b - a;
    double ends[4] = {0, 1, 1, 1};
    int n = 1;
    if (round) {
      const double dd = d.x * d.x + d.y * d.y, ad = a.x * d.x + a.y * d.y, aa = a.x * a.x + a.y * a.y - 1, under = ad * ad - dd * aa;
      if (dd > 0 && under > 0)
        for (double t : {(-ad - std::sqrt(under)) / dd, (-ad + std::sqrt(under)) / dd})
          if (t > 0 && t < 1) ends[n++] = t;
      ends[n] = 1;
    }
    for (int e = 0; e < n; ++e) {
      const P2 from = a + ends[e] * d, to = a + ends[e + 1] * d, mid = 0.5 * (from + to);
      if (round && mid.x * mid.x + mid.y * mid.y > 1) {
        const P2 u = (1 / std::hypot(from.x, from.y)) * from, v = (1 / std::hypot(to.x, to.y)) * to;
        area += 0.5 * std::atan2(cross(u, v), u.x * v.x + u.y * v.y);
        sum = sum + (1.0 / 3) * P2{v.y - u.y, u.x - v.x};
      } else {
        const double part = 0.5 * cross(from, to);
        area += part;
        sum = sum + (part / 3) * (from + to);
      }
    }
  }
  return {area, area > 0 ? (1 / area) * sum : P2{0, 0}};
}

}  // namespace

std::vector<std::vector<std::size_t>> drawings(const World& world) {
  const auto& layers = world.layers;
  const auto root = [&](std::size_t k) {
    while (layers[k].ground) k = *layers[k].ground;
    return k;
  };
  const auto one_plane = [&](std::size_t a, std::size_t b) {
    bool seen = false;  // at a moment when they are seen from their edge there is nothing to tell by
    // At the three instants: between them a plane whose drawing slides on it goes a hair beside itself.
    for (const double s : {0.0, 0.5, 1.0}) {
      const auto x = Stance::at(*layers[a].plane, s), y = Stance::at(*layers[b].plane, s);
      if (!x && !y) continue;
      if (!x || !y) return false;
      seen = true;
      const Row &m = x->nearness, &n = y->nearness;
      const auto size = [&](const Row& v) { return std::fabs(v[0]) * world.width + std::fabs(v[1]) * world.height + std::fabs(v[2]); };
      if (!(size({m[0] - n[0], m[1] - n[1], m[2] - n[2]}) <= kSame * std::max(size(m), size(n)))) return false;
    }
    return seen;
  };
  std::vector<std::vector<std::size_t>> all;
  for (std::size_t k = 0; k < layers.size(); ++k) {
    if (!layers[k].leans() || layers[k].ground) continue;
    const auto same = std::find_if(all.begin(), all.end(), [&](const auto& d) { return one_plane(d.front(), k); });
    (same != all.end() ? *same : all.emplace_back()).push_back(k);
  }
  for (auto& drawing : all) {
    std::vector<std::size_t> left;
    for (std::size_t k = 0; k < layers.size(); ++k)
      if (layers[k].leans() && std::find(drawing.begin(), drawing.end(), root(k)) != drawing.end()) left.push_back(k);
    std::sort(left.begin(), left.end(), [&](std::size_t a, std::size_t b) { return layers[a].painted < layers[b].painted; });
    drawing.clear();
    while (!left.empty()) {
      const auto next = std::find_if(left.begin(), left.end(), [&](std::size_t k) { return !layers[k].ground || std::find(drawing.begin(), drawing.end(), *layers[k].ground) != drawing.end(); });
      drawing.push_back(*next);
      left.erase(next);
    }
  }
  return all;
}

Order::Order(const World& world, const std::vector<std::vector<std::size_t>>& drawings, const std::vector<std::optional<Stance>>& stances, double s) : world_(world) {
  const auto& layers = world.layers;
  std::vector<std::size_t> place(layers.size(), kNone);  // of a layer on a plane, its drawing's among the grounds
  for (std::size_t d = 0; d < drawings.size(); ++d) {
    const std::size_t first = drawings[d].front();  // which lies on nothing
    if (!stances[first]) continue;
    for (const std::size_t k : drawings[d]) place[k] = grounds_.size();
    const Row& n = stances[first]->nearness;
    grounds_.push_back({layers.size() + d, &*layers[first].plane, &*stances[first], layers[first].painted,
                        std::fabs(n[2]) + std::fabs(n[0]) * world.width + std::fabs(n[1]) * world.height});
  }
  for (std::size_t k = 0; k < layers.size(); ++k) {
    if (layers[k].leans()) continue;
    const auto& z = layers[k].z;
    const double at = z[0] * (1 - s) * (1 - 2 * s) + z[1] * 4 * s * (1 - s) + z[2] * s * (2 * s - 1);
    uprights_.push_back({k, 1 / at, layers[k].painted, layers[k].ground ? place[*layers[k].ground] : kNone});
  }
}

bool Order::before(const Upright& u, double nearness, const Ground& g) const {
  if (std::fabs(u.nearness - nearness) <= kSame * std::max(g.scale, u.nearness)) return u.painted > g.painted;
  return u.nearness > nearness;
}

// `there`: by place in `of`, whether it counts at all here.
std::array<double, 3> Order::laid(const Sequence& order, const std::vector<Shown>& of, const std::vector<std::uint8_t>& there,
                                  const std::array<double, 3>& behind) const {
  // Of each ground, those who stand on it, the nearest first.
  std::vector<std::vector<std::size_t>> standing(grounds_.size());
  const auto stands = [&](std::size_t u) {  // where its ground isn't here, it is as any other
    const std::size_t g = uprights_[u].ground;
    return g != kNone && std::find(order.begin(), order.end(), uprights_.size() + g) != order.end();
  };
  for (std::size_t k = order.size(); k-- > 0;)
    if (order[k] < uprights_.size() && there[uprights_[order[k]].layer] != 0 && stands(order[k])) standing[uprights_[order[k]].ground].push_back(order[k]);
  const auto alpha = [&](std::size_t u) { return 1 - of[uprights_[u].layer].through[0]; };  // of one who stands: one for all channels
  std::array<double, 3> sum{0, 0, 0};
  // Of each ground the one who is opaque, with the ground and the others who stand on it gone; or, past them all, the ground.
  std::vector<std::size_t> chosen(grounds_.size(), 0);
  while (true) {
    double weight = 1, opaque = 1;  // of this one; and what the chosen have, which their own light has in it
    for (std::size_t g = 0; g < grounds_.size(); ++g)
      for (std::size_t k = 0; k <= chosen[g] && k < standing[g].size(); ++k) {
        if (k < chosen[g])
          weight *= 1 - alpha(standing[g][k]);
        else
          opaque *= alpha(standing[g][k]);
      }
    if (weight > 0) {
      std::array<double, 3> left{1, 1, 1}, out{0, 0, 0};
      const auto lay = [&](std::size_t l, double part) {
        if (there[l] == 0) return;
        for (std::size_t q = 0; q < 3; ++q) {
          out[q] += part * left[q] * of[l].light[q];
          left[q] *= of[l].through[q];
        }
      };
      bool stopped = false;
      for (std::size_t k = order.size(); k-- > 0 && !stopped;) {
        if (order[k] >= uprights_.size()) {
          const std::size_t g = order[k] - uprights_.size();
          if (chosen[g] < standing[g].size()) continue;
          lay(grounds_[g].item, opaque);
          continue;
        }
        const Upright& u = uprights_[order[k]];
        if (there[u.layer] == 0) continue;
        if (!stands(order[k])) {
          lay(u.layer, opaque);
          continue;
        }
        if (chosen[u.ground] >= standing[u.ground].size() || standing[u.ground][chosen[u.ground]] != order[k]) continue;
        double others = 1;  // the opaque ones of the other grounds
        for (std::size_t g = 0; g < grounds_.size(); ++g)
          if (g != u.ground && chosen[g] < standing[g].size()) others *= alpha(standing[g][chosen[g]]);
        for (std::size_t q = 0; q < 3; ++q) out[q] += others * left[q] * of[u.layer].light[q];
        stopped = true;
      }
      for (std::size_t q = 0; q < 3; ++q) sum[q] += weight * (out[q] + (stopped ? 0 : left[q] * behind[q]));
    }
    std::size_t g = 0;
    while (g < grounds_.size() && chosen[g] == standing[g].size()) chosen[g++] = 0;
    if (g == grounds_.size()) return sum;
    ++chosen[g];
  }
}

bool Order::by_rays(P2 corner, double side, const std::vector<Shown>& of, const std::vector<Slant::Even>& even, std::vector<std::size_t>& passed, bool each) const {
  passed.clear();
  const P2 q = corner + 0.5 * P2{side, side};
  const auto there = [&](std::size_t l) { return !(of[l] == Shown{}); };
  struct Seen {
    const Ground* ground;
    double low, here, high;
    bool even;
  };
  std::vector<Seen> seen;
  bool changes = false, all_even = true, figures = false, moves = false;
  for (const Upright& u : uprights_) figures = figures || (there(u.layer) && u.ground != kNone);
  for (std::size_t g = 0; g < grounds_.size(); ++g) {
    const Ground& ground = grounds_[g];
    if (!there(ground.item)) continue;
    const Row& n = ground.stance->nearness;
    Seen one{&ground, INFINITY, at(n, ground.stance->source(q, {0, 0})), -INFINITY, even[ground.item].light && even[ground.item].cover};
    // The nearest and the farthest that a ray meets it are at a corner of the pixel, by the lens's rim up or down its slope.
    if (const double slope = std::hypot(n[0], n[1]); slope > 0)
      for (int k = 0; k < 8; ++k) {
        const double v = at(n, ground.stance->source(corner + side * P2{double(k & 1), double(k >> 1 & 1)}, ((k & 4 ? -1 : 1) / slope) * P2{n[0], n[1]}));
        one.low = std::min(one.low, v), one.high = std::max(one.high, v);
      }
    else
      one.low = one.high = one.here;
    all_even = all_even && one.even;
    for (std::size_t u = 0; u < uprights_.size(); ++u) {
      const double by = kSame * std::max(ground.scale, uprights_[u].nearness);
      if (!(one.low < uprights_[u].nearness - by && one.high > uprights_[u].nearness + by) || uprights_[u].ground == g || !there(uprights_[u].layer)) continue;
      if (std::find(passed.begin(), passed.end(), u) == passed.end()) passed.push_back(u);
    }
    // Its place is told by any of the upright ones, those too that show nothing here or are farther than one behind them: so
    // it can change places with one whose distance it doesn't pass.
    const auto slot = [&](double nearness) {
      std::size_t k = 0;
      while (k < uprights_.size() && !before(uprights_[k], nearness, ground)) ++k;
      return k;
    };
    for (std::size_t k = slot(one.low), last = slot(one.high); k < last; ++k) moves = moves || (there(uprights_[k].layer) && uprights_[k].ground != g);
    seen.push_back(one);
  }
  if (!passed.empty()) return true;
  if (all_even && !each) return false;
  if (moves) return true;
  for (std::size_t a = 0; a < seen.size() && !changes; ++a)
    for (std::size_t b = 0; b < a && !changes; ++b) changes = !(seen[a].high < seen[b].low || seen[b].high < seen[a].low) && !alike(*seen[a].ground, *seen[b].ground);
  if (changes) return true;
  // In one order for all, a mean of products is the product of the means but for two of which one shows more of the other here
  // and less there, where that one isn't the same all over.
  for (const Seen& front : seen) {
    if (even[front.ground->item].cover) continue;
    for (const Seen& back : seen) {
      if (&back == &front || back.even || !(back.here < front.here)) continue;
      bool hidden = false;
      const auto shuts = [&](std::size_t l) { return of[l].through == std::array<double, 3>{0, 0, 0}; };
      for (const Seen& over : seen) hidden = hidden || (over.here > back.here && even[over.ground->item].cover && shuts(over.ground->item));
      for (const Upright& u : uprights_) hidden = hidden || (before(u, back.here, *back.ground) && shuts(u.layer));
      if (!hidden || figures) return true;
    }
  }
  return false;
}

std::array<double, 3> Order::by_ray(const std::vector<Shown>& of, const std::vector<double>& near, const std::array<double, 3>& behind) const {
  std::vector<std::uint8_t> there(of.size());
  for (std::size_t k = 0; k < of.size(); ++k) there[k] = !(of[k] == Shown{});
  std::vector<std::size_t> grounds;
  for (std::size_t g = 0; g < grounds_.size(); ++g)
    if (there[grounds_[g].item] != 0) grounds.push_back(g);
  const auto distance = [&](std::size_t g) { return near[grounds_[g].item - world_.layers.size()]; };
  std::sort(grounds.begin(), grounds.end(), [&](std::size_t a, std::size_t b) {
    const Ground &x = grounds_[a], &y = grounds_[b];
    if (std::fabs(distance(a) - distance(b)) <= kSame * std::max(x.scale, y.scale)) return x.painted < y.painted;
    return distance(a) < distance(b);
  });
  Sequence order;
  std::size_t next = 0;
  const auto slot = [&](std::size_t g) {
    std::size_t k = 0;
    while (k < uprights_.size() && !before(uprights_[k], distance(g), grounds_[g])) ++k;
    return k;
  };
  for (std::size_t k = 0; k <= uprights_.size(); ++k) {
    for (; next < grounds.size() && slot(grounds[next]) <= k; ++next) order.push_back(uprights_.size() + grounds[next]);
    if (k < uprights_.size() && there[uprights_[k].layer] != 0) order.push_back(k);
  }
  return laid(order, of, there, behind);
}

std::vector<Row> Order::divides(const std::vector<std::pair<std::size_t, Row>>& near) const {
  std::vector<Row> out;
  for (std::size_t a = 0; a < near.size(); ++a) {
    const Row& m = near[a].second;
    for (const Upright& u : uprights_) out.push_back({m[0], m[1], m[2] - u.nearness});
    for (std::size_t b = 0; b < a; ++b)
      if (const Row& n = near[b].second; near[a].first != near[b].first) out.push_back({m[0] - n[0], m[1] - n[1], m[2] - n[2]});
  }
  return out;
}

bool Order::alike(const Ground& a, const Ground& b) const {
  const Row &m = a.stance->nearness, &n = b.stance->nearness;
  return std::fabs(m[0] - n[0]) * world_.width + std::fabs(m[1] - n[1]) * world_.height + std::fabs(m[2] - n[2]) <= kSame * std::max(a.scale, b.scale);
}

std::array<double, 3> Order::light(int i, int j, const std::vector<Shown>& of, const std::array<double, 3>& behind, double& off) const {
  std::vector<std::uint8_t> there(of.size());
  for (std::size_t k = 0; k < of.size(); ++k) there[k] = !(of[k] == Shown{});
  const P2 q{i + 0.5, j + 0.5};
  // The place of a ground: directly behind the first of the upright ones, from the back, that is nearer, whether that one
  // shows here or not; told by how many of those that do are behind it.
  std::vector<std::size_t> open, before_it(uprights_.size() + 1, 0);
  std::vector<double> nearest;  // by such a place, how near the ground may be at most to have it or one farther back
  double near = -INFINITY;
  for (std::size_t k = 0; k < uprights_.size(); ++k) {
    near = std::max(near, uprights_[k].nearness);
    before_it[k] = open.size();
    if (there[uprights_[k].layer] != 0) open.push_back(k), nearest.push_back(near);
  }
  before_it.back() = open.size();
  const auto slot = [&](const Ground& g, double nearness) {
    std::size_t k = 0;
    while (k < uprights_.size() && !before(uprights_[k], nearness, g)) ++k;
    return before_it[k];
  };
  struct Seen {
    std::size_t ground;
    double low, high;                                      // its nearness, over the pixel and the lens
    std::vector<std::pair<std::size_t, double>> places;    // and how much of them sees it there
  };
  std::vector<Seen> seen;
  for (std::size_t g = 0; g < grounds_.size(); ++g) {
    const Ground& ground = grounds_[g];
    if (there[ground.item] == 0) continue;
    const Stance& s = *ground.stance;
    const double here = at(s.nearness, q), slope = std::hypot(s.nearness[0], s.nearness[1]);
    const double disc = std::min((std::fabs(at(s.radius, q)) + 0.71 * s.steep()) / (1 - std::min(s.steep(), 0.95)), s.most);
    const double reach = slope * (0.71 + disc);
    Seen one{g, here - reach, here + reach, {}};
    const std::size_t a = slot(ground, one.low), b = slot(ground, one.high);
    if (a == b || reach <= 1e-9 * ground.scale) {
      one.places.push_back({slot(ground, here), 1.0});
    } else {
      // It has come so far, or less, where its nearness is under that of any upright one up to there.
      double done = 0;
      std::vector<std::pair<std::size_t, double>> parts;
      for (std::size_t k = 0; k <= open.size(); ++k) {
        const double upto = k < open.size() ? std::max(done, farther(s, q, nearest[k])) : 1;
        if (upto > done) parts.push_back({k, upto - done});
        done = upto;
      }
      double all = 0;
      for (const auto& p : parts) all += p.second;
      for (auto& p : parts)
        if (p.second > 1e-12 * all) one.places.push_back({p.first, p.second / all});
    }
    seen.push_back(std::move(one));
  }
  const auto order_of = [&](const std::vector<std::size_t>& places, const std::vector<std::size_t>& rank) {
    // `places`: by the grounds seen; `rank`: those, the farthest first.
    Sequence out;
    for (std::size_t k = 0; k <= open.size(); ++k) {
      for (std::size_t r : rank)
        if (places[r] == k) out.push_back(uprights_.size() + seen[r].ground);
      if (k < open.size()) out.push_back(open[k]);
    }
    return out;
  };
  const auto farther_ground = [&](std::size_t a, double na, std::size_t b, double nb) {
    const Ground &x = grounds_[seen[a].ground], &y = grounds_[seen[b].ground];
    if (std::fabs(na - nb) <= kSame * std::max(x.scale, y.scale)) return x.painted < y.painted;
    return na < nb;
  };
  std::size_t open_grounds = 0, one_open = 0;
  for (std::size_t r = 0; r < seen.size(); ++r)
    if (seen[r].places.size() > 1) ++open_grounds, one_open = r;
  // Whether two of them change places here.
  bool cross = open_grounds > 1;
  for (std::size_t a = 0; a < seen.size() && !cross; ++a)
    for (std::size_t b = 0; b < a && !cross; ++b) {
      const bool meet = std::any_of(seen[a].places.begin(), seen[a].places.end(), [&](const auto& p) {
        return std::any_of(seen[b].places.begin(), seen[b].places.end(), [&](const auto& o) { return o.first == p.first; });
      });
      if (!meet || seen[a].high < seen[b].low || seen[b].high < seen[a].low) continue;
      cross = !alike(grounds_[seen[a].ground], grounds_[seen[b].ground]);
    }
  std::vector<std::size_t> rank(seen.size()), places(seen.size());
  if (!cross) {
    for (std::size_t r = 0; r < seen.size(); ++r) rank[r] = r, places[r] = seen[r].places.front().first;
    std::sort(rank.begin(), rank.end(), [&](std::size_t a, std::size_t b) {
      return farther_ground(a, 0.5 * (seen[a].low + seen[a].high), b, 0.5 * (seen[b].low + seen[b].high));
    });
    if (open_grounds == 0) return laid(order_of(places, rank), of, there, behind);
    std::array<double, 3> sum{0, 0, 0};
    for (const auto& [k, part] : seen[one_open].places) {
      places[one_open] = k;
      const auto v = laid(order_of(places, rank), of, there, behind);
      for (std::size_t c = 0; c < 3; ++c) sum[c] += part * v[c];
    }
    return sum;
  }

  // Which order a ray sees, and the light that it has.
  std::map<Sequence, std::array<double, 3>> orders;
  std::vector<double> nearness(seen.size());
  const auto by_ray = [&](P2 p, P2 w) -> const std::array<double, 3>& {
    for (std::size_t k = 0; k < seen.size(); ++k) {
      const Ground& g = grounds_[seen[k].ground];
      nearness[k] = at(g.stance->nearness, g.stance->source(p, w));
      places[k] = slot(g, nearness[k]);
      rank[k] = k;
    }
    std::sort(rank.begin(), rank.end(), [&](std::size_t x, std::size_t y) { return farther_ground(x, nearness[x], y, nearness[y]); });
    const Sequence order = order_of(places, rank);
    const auto it = orders.find(order);
    return it != orders.end() ? it->second : orders.emplace(order, laid(order, of, there, behind)).first->second;
  };
  // All places where the order changes. Two planes change places where the ray meets the line on which they cross, as long
  // as the lens is as large for both.
  std::vector<Divide> all;
  bool even = true;
  double wide = 0;
  for (std::size_t a = 0; a < seen.size(); ++a) {
    const Ground& x = grounds_[seen[a].ground];
    const Stance& s = *x.stance;
    wide = std::max(wide, std::min(std::fabs(at(s.radius, q)), s.most));
    for (std::size_t k = 0; k < open.size(); ++k)
      if ((k == 0 || nearest[k] > nearest[k - 1]) && nearest[k] > seen[a].low && nearest[k] < seen[a].high)
        dividing(all, {s.nearness[0], s.nearness[1], s.nearness[2] - nearest[k]}, s, q);
    for (std::size_t b = 0; b < a; ++b) {
      if (seen[a].high < seen[b].low || seen[b].high < seen[a].low) continue;
      const Ground& y = grounds_[seen[b].ground];
      const Row &m = s.nearness, &n = y.stance->nearness;
      dividing(all, {m[0] - n[0], m[1] - n[1], m[2] - n[2]}, s, q);
      const Plane &one = *x.plane, &other = *y.plane;
      even = even && s.part == y.stance->part && one.lens == other.lens && one.focus == other.focus && one.most == other.most;
    }
  }
  const auto codes = [](const std::array<double, 3>& a, const std::array<double, 3>& b) {
    double most = 0;
    for (std::size_t c = 0; c < 3; ++c) most = std::max(most, 255 * std::fabs(area::encoded(a[c]) - area::encoded(b[c])));
    return most;
  };
  if (even) {
    // For one place of the lens they cut the pixel by lines, and for one point of it the lens: these parts are exact, and
    // their mean over the lens or over the pixel, where they change the slower, is by rule, with twice the points each time.
    const bool over_lens = wide < 0.5;
    std::array<double, 3> sum;
    const auto cut_up = [&](auto&& self, std::vector<P2> part, std::size_t from, const std::vector<Row>& lines, P2 outer, double weight) -> void {
      for (; from < lines.size(); ++from) {
        const Row& l = lines[from];
        double low = INFINITY, high = -INFINITY;
        for (P2 p : part) low = std::min(low, at(l, p)), high = std::max(high, at(l, p));
        if (low >= 0 || high <= 0) continue;
        std::vector<P2> other = part;
        cut(other, {-l[0], -l[1], -l[2]});
        cut(part, l);
        self(self, std::move(other), from + 1, lines, outer, weight);
      }
      const Piece p = piece(part, !over_lens);
      if (!(p.area > 1e-13)) return;
      const auto& v = over_lens ? by_ray(q + p.middle, outer) : by_ray(q + outer, p.middle);
      for (std::size_t c = 0; c < 3; ++c) sum[c] += weight * p.area * v[c];
    };
    const std::vector<P2> square{{-0.5, -0.5}, {0.5, -0.5}, {0.5, 0.5}, {-0.5, 0.5}}, about{{-2, -2}, {2, -2}, {2, 2}, {-2, 2}};
    const area::Rule& rule = area::rule(4);
    std::vector<Row> lines(all.size());
    std::array<double, 3> last{};
    for (int parts = 1;; parts *= 2) {
      sum = {0, 0, 0};
      double weights = 0;
      for (int a = 0; a < parts * rule.n; ++a)
        for (int b = 0; b < parts * rule.n; ++b) {
          const auto place = [&](int k) { return (k / rule.n + rule.x[std::size_t(k % rule.n)]) / parts; };
          const double weight = rule.w[std::size_t(a % rule.n)] * rule.w[std::size_t(b % rule.n)] / (parts * parts);
          const double r = std::sqrt(place(a)), turn = 2 * std::numbers::pi * place(b);
          const P2 outer = over_lens ? P2{r * std::cos(turn), r * std::sin(turn)} : P2{place(a) - 0.5, place(b) - 0.5};
          for (std::size_t k = 0; k < all.size(); ++k) lines[k] = over_lens ? all[k].by_point(outer) : all[k].by_lens(outer);
          cut_up(cut_up, over_lens ? square : about, 0, lines, outer, over_lens ? weight : weight / std::numbers::pi);
          weights += weight;
        }
      for (double& v : sum) v /= weights;
      if (all.empty() || (over_lens && wide < 1e-7)) return sum;
      const double change = codes(sum, last);
      if (parts > 1 && (change <= (parts == 2 ? 0.005 : 0.02) || parts == 16)) {
        off += change;
        return sum;
      }
      last = sum;
    }
  }

  // The eye comes so near to one of them that its lens is smaller: ray by ray, by points of the pixel and of the lens, evenly
  // spread over both together. A share may be off by what no change tells.
  std::array<double, 3> total{0, 0, 0};
  constexpr double kGolden = 1.1673039782614187;  // x^5 = x + 1: four numbers whose multiples lie evenly
  constexpr long kFirst = 1024, kMost = 1 << 16;
  long n = 0;
  for (long upto = kFirst;; upto *= 2) {
    for (; n < upto; ++n) {
      double u[4], step = 1;
      for (double& v : u) step /= kGolden, v = 0.5 + double(n + 1) * step, v -= std::floor(v);
      const double r = std::sqrt(u[2]), a = 2 * std::numbers::pi * u[3];
      const auto& v = by_ray({i + u[0], j + u[1]}, {r * std::cos(a), r * std::sin(a)});
      for (std::size_t c = 0; c < 3; ++c) total[c] += v[c];
    }
    // Any order that is seen, or that a ray from a corner sees by the lens's rim.
    for (int k = 0; k < 64; ++k) {
      const double a = 2 * std::numbers::pi * (k / 4) / 16;
      by_ray({i + double(k & 1), j + double((k >> 1) & 1)}, {std::cos(a), std::sin(a)});
    }
    std::array<double, 3> is, may;
    double worst = 0;
    for (std::size_t c = 0; c < 3; ++c) is[c] = total[c] / double(n);
    for (const auto& [order, v] : orders) {
      for (std::size_t c = 0; c < 3; ++c) may[c] = is[c] + 4 * std::pow(double(n), -0.75) * (v[c] - is[c]);
      worst = std::max(worst, codes(is, may));
    }
    if (worst <= 0.02 || n >= kMost) {
      off += worst;
      return is;
    }
  }
}

}  // namespace palladion::reference
