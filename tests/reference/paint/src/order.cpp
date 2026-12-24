#include "order.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

#include "area.h"

namespace palladion::reference {
namespace {

constexpr double kSame = 1e-9;  // of a distance: nearer to one another than this, two stand at one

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

}  // namespace

Order::Order(const World& world, const std::vector<std::optional<Stance>>& stances, double s) : world_(world) {
  const auto& layers = world.layers;
  const auto name = [&](std::size_t k) { return "node " + std::to_string(layers[k].node); };
  std::vector<std::size_t> ground_of(layers.size(), kNone);  // the plane that it lies or stands on, at last
  for (std::size_t k = 0; k < layers.size(); ++k) {
    std::size_t g = k;
    for (std::size_t steps = 0; layers[g].ground; ++steps) {
      g = *layers[g].ground;
      if (g >= layers.size() || !layers[g].plane || steps > layers.size()) throw Refused(name(k) + ": it stands or lies on what is no plane");
    }
    if (g != k || layers[k].plane) ground_of[k] = g;
  }
  std::vector<std::size_t> place(layers.size(), kNone);
  for (std::size_t k = 0; k < layers.size(); ++k) {
    if (!layers[k].plane || layers[k].ground || !stances[k]) continue;
    place[k] = grounds_.size();
    Ground g{{}, &*stances[k], layers[k].painted, 0};
    for (std::size_t l = 0; l < layers.size(); ++l)
      if (l != k && layers[l].plane && ground_of[l] == k) g.layers.push_back(l);
    std::sort(g.layers.begin(), g.layers.end(), [&](std::size_t a, std::size_t b) { return layers[a].painted < layers[b].painted; });
    g.layers.insert(g.layers.begin(), k);
    g.scale = std::fabs(g.stance->nearness[2]) + std::fabs(g.stance->nearness[0]) * world.width + std::fabs(g.stance->nearness[1]) * world.height;
    grounds_.push_back(std::move(g));
  }
  for (std::size_t k = 0; k < layers.size(); ++k) {
    if (layers[k].plane) continue;
    const auto& z = layers[k].z;
    if (layers[k].ground && layers[k].blend == Blend::Multiply) throw Refused(name(k) + ": it stands on a ground and blends by Multiply");
    const double at = z[0] * (1 - s) * (1 - 2 * s) + z[1] * 4 * s * (1 - s) + z[2] * s * (2 * s - 1);
    uprights_.push_back({k, 1 / at, layers[k].painted, layers[k].ground ? place[ground_of[k]] : kNone});
  }
}

bool Order::before(const Upright& u, double nearness, const Ground& g) const {
  if (std::fabs(u.nearness - nearness) <= kSame * std::max(g.scale, u.nearness)) return u.painted > g.painted;
  return u.nearness > nearness;
}

// `there`: by layer, whether it counts at all here.
std::array<double, 3> Order::laid(const Sequence& order, const std::vector<Rgba>& of, const std::vector<std::uint8_t>& there,
                                  const std::array<double, 3>& behind) const {
  // Of each ground, those who stand on it, the nearest first.
  std::vector<std::vector<std::size_t>> standing(grounds_.size());
  const auto stands = [&](std::size_t u) {  // where its ground isn't here, it is as any other
    const std::size_t g = uprights_[u].ground;
    return g != kNone && std::find(order.begin(), order.end(), uprights_.size() + g) != order.end();
  };
  for (std::size_t k = order.size(); k-- > 0;)
    if (order[k] < uprights_.size() && there[uprights_[order[k]].layer] != 0 && stands(order[k])) standing[uprights_[order[k]].ground].push_back(order[k]);
  const auto alpha = [&](std::size_t u) {
    const std::size_t l = uprights_[u].layer;
    return world_.layers[l].blend == Blend::Plus ? 0.0 : of[l].a;
  };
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
        const double c[3] = {of[l].r, of[l].g, of[l].b};
        const Blend blend = world_.layers[l].blend;
        for (std::size_t q = 0; q < 3; ++q) {
          if (blend != Blend::Multiply) out[q] += part * left[q] * c[q];
          if (blend != Blend::Plus) left[q] *= 1 - of[l].a + (blend == Blend::Multiply ? c[q] : 0);
        }
      };
      bool stopped = false;
      for (std::size_t k = order.size(); k-- > 0 && !stopped;) {
        if (order[k] >= uprights_.size()) {
          const std::size_t g = order[k] - uprights_.size();
          if (chosen[g] < standing[g].size()) continue;
          for (std::size_t l = grounds_[g].layers.size(); l-- > 0;) lay(grounds_[g].layers[l], opaque);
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
        const double c[3] = {of[u.layer].r, of[u.layer].g, of[u.layer].b};
        for (std::size_t q = 0; q < 3; ++q) out[q] += others * left[q] * c[q];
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

std::array<double, 3> Order::light(int i, int j, const std::vector<Rgba>& of, const std::array<double, 3>& behind, double& off) const {
  std::vector<std::uint8_t> there(of.size());
  for (std::size_t k = 0; k < of.size(); ++k) there[k] = !(of[k] == Rgba{});
  const P2 q{i + 0.5, j + 0.5};
  // The place of a ground: directly behind the first of the upright ones, from the back, that is nearer.
  std::vector<std::size_t> open;  // the uprights that count, from the back
  for (std::size_t k = 0; k < uprights_.size(); ++k)
    if (there[uprights_[k].layer] != 0) open.push_back(k);
  const auto slot = [&](const Ground& g, double nearness) {
    std::size_t k = 0;
    while (k < open.size() && !before(uprights_[open[k]], nearness, g)) ++k;
    return k;
  };
  struct Seen {
    std::size_t ground;
    double low, high;                                      // its nearness, over the pixel and the lens
    std::vector<std::pair<std::size_t, double>> places;    // and how much of them sees it there
  };
  std::vector<Seen> seen;
  for (std::size_t g = 0; g < grounds_.size(); ++g) {
    const Ground& ground = grounds_[g];
    if (std::none_of(ground.layers.begin(), ground.layers.end(), [&](std::size_t l) { return there[l] != 0; })) continue;
    const Stance& s = *ground.stance;
    const double here = at(s.nearness, q), slope = std::hypot(s.nearness[0], s.nearness[1]);
    const double disc = std::min((std::fabs(at(s.radius, q)) + 0.71 * s.steep()) / (1 - std::min(s.steep(), 0.95)), s.most);
    const double reach = slope * (0.71 + disc);
    Seen one{g, here - reach, here + reach, {}};
    const std::size_t a = slot(ground, one.low), b = slot(ground, one.high);
    if (a == b || reach <= kSame * ground.scale) {
      one.places.push_back({slot(ground, here), 1.0});
    } else {
      // It has come so far, or less, where its nearness is under that of any upright one up to there.
      double done = 0;
      std::vector<std::pair<std::size_t, double>> parts;
      for (std::size_t k = 0; k <= open.size(); ++k) {
        const double upto = k < open.size() ? std::max(done, farther(s, q, uprights_[open[k]].nearness)) : 1;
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
      const Row &m = grounds_[seen[a].ground].stance->nearness, &n = grounds_[seen[b].ground].stance->nearness;
      const double scale = std::max(grounds_[seen[a].ground].scale, grounds_[seen[b].ground].scale);
      const bool same = std::fabs(m[0] - n[0]) * world_.width + std::fabs(m[1] - n[1]) * world_.height + std::fabs(m[2] - n[2]) <= kSame * scale;
      cross = !same;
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

  // Ray by ray: points of the pixel and of the lens, evenly spread over both together.
  std::map<Sequence, std::pair<long, std::array<double, 3>>> orders;
  std::array<double, 3> last{0, 0, 0};
  std::vector<double> nearness(seen.size());
  constexpr double kGolden = 1.1673039782614187;  // x^5 = x + 1: four numbers whose multiples lie evenly
  constexpr long kFirst = 256, kMost = 1 << 16;
  long n = 0;
  for (long upto = kFirst;; upto *= 2) {
    for (; n < upto; ++n) {
      double u[4], step = 1;
      for (double& v : u) step /= kGolden, v = 0.5 + double(n + 1) * step, v -= std::floor(v);
      const P2 p{i + u[0], j + u[1]};
      const double r = std::sqrt(u[2]), a = 2 * std::numbers::pi * u[3];
      const P2 w{r * std::cos(a), r * std::sin(a)};
      for (std::size_t k = 0; k < seen.size(); ++k) {
        const Ground& g = grounds_[seen[k].ground];
        nearness[k] = at(g.stance->nearness, g.stance->source(p, w));
        places[k] = slot(g, nearness[k]);
        rank[k] = k;
      }
      std::sort(rank.begin(), rank.end(), [&](std::size_t x, std::size_t y) { return farther_ground(x, nearness[x], y, nearness[y]); });
      const Sequence order = order_of(places, rank);
      auto it = orders.find(order);
      if (it == orders.end()) it = orders.emplace(order, std::pair(0L, laid(order, of, there, behind))).first;
      ++it->second.first;
    }
    std::array<double, 3> sum{0, 0, 0};
    for (const auto& [order, v] : orders)
      for (std::size_t c = 0; c < 3; ++c) sum[c] += double(v.first) / double(n) * v.second[c];
    double change = 0;
    for (std::size_t c = 0; c < 3; ++c) change = std::max(change, 255 * std::fabs(area::encoded(sum[c]) - area::encoded(last[c])));
    if (n > kFirst && (change <= 0.02 || n >= kMost)) {
      off += change;
      return sum;
    }
    last = sum;
  }
}

}  // namespace palladion::reference
