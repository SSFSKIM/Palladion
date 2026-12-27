#include "card_order.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ranges>

namespace palladion::render::view3d::card_order {
namespace {
constexpr std::size_t kMostCuts = 8;  // of a piece
double of(const Depth& d, const std::array<double, 2>& p) { return d[0] * p[0] + d[1] * p[1] + d[2]; }

// Its part where a linear function is not below 0.
template <typename Over>
Outline clipped(const Outline& at, const Over& over) {
  Outline in;
  for (std::size_t i = 0; i < at.size(); ++i) {
    const auto &a = at[i], &b = at[(i + 1) % at.size()];
    const double va = over(a), vb = over(b);
    if (va >= 0) in.push_back(a);
    if ((va < 0) != (vb < 0)) in.push_back({std::lerp(a[0], b[0], va / (va - vb)), std::lerp(a[1], b[1], va / (va - vb))});
  }
  return in;
}
double area(const Outline& o) {
  double sum = 0;
  for (std::size_t i = 0; i < o.size(); ++i) sum += o[i][0] * o[(i + 1) % o.size()][1] - o[(i + 1) % o.size()][0] * o[i][1];
  return sum / 2;
}
// Whether there is more to see of it than a sliver a quarter of a pixel wide.
bool shows(const Outline& o) {
  double longest = 0;
  for (const auto& a : o)
    for (const auto& b : o) longest = std::max(longest, std::hypot(a[0] - b[0], a[1] - b[1]));
  return std::fabs(area(o)) > .25 * std::max(longest, 1.);
}
// Whether the one is before the other somewhere, and behind it. Neither: nowhere over one another, or in one plane, which
// `meet` tells apart. A card whose foot is hardly in the floor that it stands on is before it. `lands`: in one plane at some
// moment, where the later card is the nearer.
struct Order { bool before = false, behind = false, meet = false, lands = false; };
// By how much one is nearer over all of `at`, and what of that is as good as one plane.
Order sides(const Depth& a, const Depth& b, const Outline& at) {
  Order out;
  double about = 0;
  for (const auto& p : at) about = std::max(about, 4 * kPlane * std::max(std::fabs(of(a, p)), std::fabs(of(b, p))));
  out.meet = true;
  out.before = shows(clipped(at, [&](const auto& p) { return of(a, p) - of(b, p) - about; }));
  out.behind = shows(clipped(at, [&](const auto& p) { return of(b, p) - of(a, p) - about; }));
  return out;
}
bool apart(const Outline& a, const Outline& b) {
  if (a.empty() || b.empty()) return true;
  for (std::size_t x = 0; x < 2; ++x) {
    const auto less = [x](const auto& p, const auto& q) { return p[x] < q[x]; };
    const auto [a0, a1] = std::ranges::minmax_element(a, less);
    const auto [b0, b1] = std::ranges::minmax_element(b, less);
    if ((*a1)[x] <= (*b0)[x] || (*b1)[x] <= (*a0)[x]) return true;
  }
  return false;
}
Outline overlap(Outline at, const Outline& other) {
  if (apart(at, other)) return {};
  const double turn = area(other) < 0 ? -1 : 1;
  for (std::size_t i = 0; i < other.size() && !at.empty(); ++i) {
    const auto &p = other[i], &q = other[(i + 1) % other.size()];
    at = clipped(at, [&](const auto& o) { return turn * ((q[0] - p[0]) * (o[1] - p[1]) - (q[1] - p[1]) * (o[0] - p[0])); });
  }
  return shows(at) ? at : Outline{};
}

// A moving half plane. Keep everywhere it can reach: its first line, moved out by the most that
// any of its other places gains on it anywhere in the polygon. For a slide this is its farthest place.
Outline kept(const Outline& at, const CardPictures::Cut& c) {
  const double sign = c.nearer ? 1 : -1;
  double more = 0;
  for (const auto& p : at) {
    const double first = of(c.first, p);
    more = std::max(more, sign * (of(c.last, p) - first));
    for (const Depth& d : c.moments) more = std::max(more, sign * (of(d, p) - first));
  }
  return clipped(at, [&](const auto& p) { return sign * of(c.first, p) + more; });
}

Depth between(const Depth& a, const Depth& b, double t) { return {std::lerp(a[0], b[0], t), std::lerp(a[1], b[1], t), std::lerp(a[2], b[2], t)}; }

// Narrows a part of the way from one moment of a sweep to the next, 0 to 1, to that in which some of a piece may be there: not where one
// of its cuts leaves nothing of it.
void when(const Piece& p, std::size_t moment, double& from, double& to) {
  for (const CardPictures::Cut& c : p.cuts) {
    const auto line = [&](std::size_t v) {
      if (v == 0) return c.first;
      if (v == CardPictures::kMoments + 1) return c.last;
      return c.moments.empty() ? between(c.first, c.last, (double(v) - .5) / CardPictures::kMoments) : c.moments[v - 1];
    };
    const Depth a = line(moment), b = line(moment + 1);
    double lo = 1, hi = 0;
    for (const auto& o : p.at) {
      const double x = c.nearer ? of(a, o) : -of(a, o), y = c.nearer ? of(b, o) : -of(b, o);
      const auto in = [&](double v) { return v > 0 || (c.nearer && v == 0); };
      if (!in(x) && !in(y)) continue;
      const double meets = x == y ? 0 : x / (x - y);
      lo = std::min(lo, in(x) ? 0 : meets), hi = std::max(hi, in(y) ? 1 : meets);
    }
    from = std::max(from, lo), to = std::min(to, hi);
  }
}

// Only drop a cut if the others imply it throughout the shutter. Their bounds too must hold throughout.
void prune(Piece& p, const Outline& whole) {
  for (std::size_t i = 0; i < p.cuts.size();) {
    Outline rest = whole;
    for (std::size_t j = 0; j < p.cuts.size(); ++j)
      if (j != i) rest = kept(rest, p.cuts[j]);
    const auto& own = p.cuts[i];
    const double sign = own.nearer ? 1 : -1;
    const auto needs = [&](const auto& o) {
      const auto close = [&](const Depth& d) { return sign * of(d, o) < 1; };
      return close(own.first) || close(own.last) || std::ranges::any_of(own.moments, close);
    };
    if (std::ranges::any_of(rest, needs)) ++i;
    else p.cuts.erase(p.cuts.begin() + std::ptrdiff_t(i));
  }
}

struct Arranger {
  const std::vector<Sweep>& lying;
  U width, height;
  std::size_t left;                // pieces that may come of cuts yet
  std::vector<std::size_t> place;  // of the upright ones, by card
  std::vector<Piece> out;

  // A depth difference has its extremes at the ends of the intervals that it is linear over. For a split,
  // ask about the whole plane of the splitter, not just the part that has a drawing. Only the time counts in which both are
  // there: what has been cut where many cards change places at once has one order on each side.
  Order sides_of(const Piece& a, U plane, const Piece* other = nullptr) const {
    Order both;
    if (a.card == plane || a.at.empty()) return both;
    const Outline shared = other ? overlap(a.at, other->at) : Outline{};
    if (other && shared.empty()) return both;
    const auto &x = lying[a.card].depth, &y = lying[plane].depth;
    const auto ask = [&](const Depth& d, const Depth& e, bool ties) {
      Order one = sides(d, e, other ? shared : a.at);
      if (ties && one.meet && !one.before && !one.behind) one.lands = (a.card > plane ? one.before : one.behind) = true;
      both.before |= one.before, both.behind |= one.behind, both.meet |= one.meet, both.lands |= one.lands;
    };
    for (std::size_t v = 0; v + 1 < x.size(); ++v) {
      if (both.before && both.behind && (other || both.lands)) break;
      double from = 0, to = 1;
      when(a, v, from, to);
      if (other) when(*other, v, from, to);
      if (from > to) continue;
      const bool rests = x[v] == x[v + 1] && y[v] == y[v + 1];
      if (from > 0) ask(between(x[v], x[v + 1], from), between(y[v], y[v + 1], from), false);  // there they may just change places
      else if (!v || x[v] != x[v - 1] || y[v] != y[v - 1]) ask(x[v], y[v], true);
      if (to < 1) ask(between(x[v], x[v + 1], to), between(y[v], y[v + 1], to), false);
      else if (!rests) ask(x[v + 1], y[v + 1], true);
    }
    return both;
  }

  void put(std::vector<Piece> set) {
    const std::size_t n = set.size();
    if (n <= 1) {
      for (Piece& p : set) out.push_back(std::move(p));
      return;
    }
    // What each lies before. The upright ones are a chain, and only the next of it is said.
    std::vector<std::vector<std::size_t>> over(n);
    std::vector<std::size_t> through(n);
    std::ranges::stable_sort(set, [&](const Piece& a, const Piece& b) { return a.leans != b.leans ? b.leans : !a.leans && place[a.card] < place[b.card]; });
    for (std::size_t i = 0; i < n; ++i) {
      if (i && !set[i].leans) over[i - 1].push_back(i);
      if (!set[i].leans) continue;
      for (std::size_t j = 0; j < i; ++j) {
        const Order o = sides_of(set[i], set[j].card, &set[j]);
        if (o.before) over[i].push_back(j);
        if (o.behind) over[j].push_back(i);
        if (o.before && o.behind) ++through[i], ++through[j];
      }
    }
    // The rings, after Tarjan; each is found after all that lie behind it.
    std::vector<std::vector<std::size_t>> rings;
    std::vector<std::size_t> number(n), low(n), stack;
    std::vector<bool> open(n);
    std::size_t next = 0;
    struct At { std::size_t of, edge; };
    for (std::size_t start = 0; start < n; ++start) {
      if (number[start]) continue;
      std::vector<At> way{{start, 0}};
      number[start] = low[start] = ++next, stack.push_back(start), open[start] = true;
      while (!way.empty()) {
        const std::size_t i = way.back().of;
        if (way.back().edge < over[i].size()) {
          const std::size_t j = over[i][way.back().edge++];
          if (!number[j]) number[j] = low[j] = ++next, stack.push_back(j), open[j] = true, way.push_back({j, 0});
          else if (open[j]) low[i] = std::min(low[i], number[j]);
          continue;
        }
        way.pop_back();
        if (!way.empty()) low[way.back().of] = std::min(low[way.back().of], low[i]);
        if (low[i] != number[i]) continue;
        auto& ring = rings.emplace_back();
        for (std::size_t j = n; j != i;) j = stack.back(), stack.pop_back(), open[j] = false, ring.push_back(j);
      }
    }
    for (auto& ring : rings | std::views::reverse) {
      std::ranges::sort(ring);
      if (ring.size() == 1) {
        out.push_back(std::move(set[ring.front()]));
        continue;
      }
      std::vector<Piece> those;
      std::vector<std::size_t> meets;
      for (const std::size_t i : ring) those.push_back(std::move(set[i])), meets.push_back(through[i]);
      split(std::move(those), meets);
    }
  }

  // By the plane of one of them: those before it, itself, those behind. One that is on both sides is cut there.
  void split(std::vector<Piece> set, const std::vector<std::size_t>& meets) {
    // The one that the most go through, so a floor and not what stands on it. The upright ones stay whole and in their order,
    // so where its plane would part them otherwise one of them splits the others.
    std::size_t by = set.size();
    std::vector<std::size_t> order(set.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    // Of upright ones that as many go through the middle one, so that a sheet through a row of them is halved again and again.
    const auto ups = std::ranges::count(set, false, &Piece::leans);
    const auto off = [&](std::size_t i) { return set[i].leans ? 0 : std::abs(2 * std::ptrdiff_t(i) + 1 - std::ptrdiff_t(ups)); };  // they come first, in their order
    std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) { return meets[a] != meets[b] ? meets[a] > meets[b] : off(a) < off(b); });
    for (const std::size_t i : order) {
      bool whole = true;
      std::size_t last = 0, first = place.size();  // of the upright ones before it, and of those behind
      for (const Piece& p : set) {
        if (p.leans || !set[i].leans || !whole) continue;
        const Order o = sides_of(p, set[i].card);
        const bool before = o.before || (!o.behind && p.card > set[i].card);
        whole = !(o.before && o.behind);
        (before ? last : first) = before ? std::max(last, place[p.card] + 1) : std::min(first, place[p.card]);
      }
      whole = whole && last <= first;
      if (whole) {
        by = i;
        break;
      }
    }
    const Piece own = std::move(set[by]);
    std::vector<Piece> before, behind;
    for (std::size_t i = 0; i < set.size(); ++i) {
      if (i == by) continue;
      Piece& p = set[i];
      if (!p.leans && !own.leans) {
        (place[p.card] < place[own.card] ? before : behind).push_back(std::move(p));
        continue;
      }
      const Order o = sides_of(p, own.card);
      if (!o.before && !o.behind) (p.card > own.card ? before : behind).push_back(std::move(p));
      else if (!o.behind) before.push_back(std::move(p));
      else if (!o.before) behind.push_back(std::move(p));
      else cut(std::move(p), own.card, o.lands, before, behind);
    }
    put(std::move(before));
    out.push_back(own);
    put(std::move(behind));
  }

  void cut(Piece p, U plane, bool lands, std::vector<Piece>& before, std::vector<Piece>& behind) {
    // By how much the piece is nearer, in about pixels from where they meet.
    CardPictures::Cut at;
    double most = 0;
    auto line = lying[p.card].depth;
    for (std::size_t v = 0; v < line.size(); ++v) {
      auto& d = line[v];
      for (std::size_t k = 0; k < 3; ++k) d[k] -= lying[plane].depth[v][k];
      most = std::max({most, std::hypot(d[0], d[1]), std::fabs(of(d, {.5 * width, .5 * height})) / (4. * (width + height))});
    }
    // The closed side owns the tie. Give it to the later card, whichever plane split the other; and where one lands on the
    // other, all that is one in a still frame: more would move the moment at which two change places.
    const bool later = p.card > plane;
    if (lands)
      for (std::size_t v = 0; v < line.size(); ++v) {
        const std::array<double, 2> middle{.5 * width, .5 * height};
        line[v][2] += (later ? 1 : -1) * kPlane * std::max(std::fabs(of(lying[p.card].depth[v], middle)), std::fabs(of(lying[plane].depth[v], middle)));
      }
    for (auto& d : line)
      for (double& x : d) x /= later ? most : -most;
    at.first = line.front(), at.last = line.back();
    for (std::size_t j = 1; j + 1 < line.size(); ++j) {
      const double t = (double(j) - .5) / CardPictures::kMoments;
      Depth off;
      for (std::size_t k = 0; k < 3; ++k) off[k] = line[j][k] - std::lerp(at.first[k], at.last[k], t);
      if (std::fabs(off[0]) * width + std::fabs(off[1]) * height + std::fabs(off[2]) > 1e-4) {
        at.moments.assign(line.begin() + 1, line.end() - 1);
        break;
      }
    }
    std::array<Piece, 2> halves{p, p};
    double size[2] = {};
    for (std::size_t side = 0; side < 2; ++side) {
      at.nearer = later == (side == 0);
      halves[side].at = kept(p.at, at);
      size[side] = std::fabs(area(halves[side].at));
      halves[side].cuts.push_back(at);
      prune(halves[side], lying[p.card].at);
    }
    if (!left || std::max(halves[0].cuts.size(), halves[1].cuts.size()) > kMostCuts) {  // whole, with what most of it is
      (size[0] >= size[1] ? before : behind).push_back(std::move(p));
      return;
    }
    --left;
    before.push_back(std::move(halves[0])), behind.push_back(std::move(halves[1]));
  }
};

}  // namespace

void Sweep::extend() {
  constexpr std::size_t n = CardPictures::kMoments;
  for (std::size_t k = 0; k < 3; ++k) {
    depth.front()[k] = 1.5 * depth[1][k] - .5 * depth[2][k];
    depth.back()[k] = 1.5 * depth[n][k] - .5 * depth[n - 1][k];
  }
}

Outline swept(const std::array<double, 4>& box, std::span<const Back, CardPictures::kMoments> maps, U width, U height) {
  Outline at{{0, 0}, {double(width), 0}, {double(width), double(height)}, {0, double(height)}};
  // A side of the box gives a line at each moment, just as a cut does.
  for (std::size_t side = 0; side < 4; ++side) {
    Sweep edge;
    for (std::size_t j = 0; j < maps.size(); ++j)
      for (std::size_t k = 0; k < 3; ++k)
        edge.depth[j + 1][k] = (side < 2 ? 1 : -1) * (maps[j][3 * k + side % 2] - box[side] * maps[j][3 * k + 2]);
    edge.extend();
    at = kept(at, {edge.depth.front(), edge.depth.back(), true, {edge.depth.begin() + 1, edge.depth.end() - 1}});
  }
  return at;
}

std::vector<Piece> arrange(const std::vector<Sweep>& lying, const std::vector<U>& upright, const std::vector<U>& leaning,
                           U width, U height, std::size_t most) {
  const std::size_t n = upright.size() + leaning.size();
  Arranger a{lying, width, height, most > n ? most - n : 0, std::vector<std::size_t>(lying.size()), {}};
  std::vector<Piece> set;
  for (std::size_t i = 0; i < upright.size(); ++i) a.place[upright[i]] = i;
  for (const auto* those : {&upright, &leaning})
    for (const U c : *those) set.push_back({.card = c, .leans = those == &leaning, .at = lying[c].at});
  a.put(std::move(set));
  return std::move(a.out);
}

}  // namespace palladion::render::view3d::card_order
