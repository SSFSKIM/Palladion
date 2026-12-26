#include "card_order.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ranges>

namespace palladion::render::view3d::card_order {
namespace {
using Depth = std::array<double, 3>;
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
// `meet` tells apart. A card whose foot is hardly in the floor that it stands on is before it.
struct Order { bool before = false, behind = false, meet = false; };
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
Order order_of(const Depth& a, Outline at, const Depth& b, const Outline& other) {
  if (apart(at, other)) return {};
  const double turn = area(other) < 0 ? -1 : 1;
  for (std::size_t i = 0; i < other.size() && !at.empty(); ++i) {
    const auto &p = other[i], &q = other[(i + 1) % other.size()];
    at = clipped(at, [&](const auto& o) { return turn * ((q[0] - p[0]) * (o[1] - p[1]) - (q[1] - p[1]) * (o[0] - p[0])); });
  }
  return shows(at) ? sides(a, b, at) : Order{};
}

// Cuts that others make needless: all that they leave lies on its side of it, in both views and by more than it goes between them.
void prune(Piece& p, const std::array<std::optional<Lying>, 2>& lying, const Views& views) {
  const auto at = [&](const CardPictures::Cut& c, std::size_t v, const std::array<double, 2>& o) {
    return (c.nearer ? 1 : -1) * std::lerp(of(c.first, o), of(c.last, o), views.times[v]);
  };
  for (std::size_t i = 0; i < p.cuts.size();) {
    bool needed = false;
    for (std::size_t v = 0; v < 2 && !needed; ++v) {
      if (!lying[v]) continue;
      Outline rest = lying[v]->at;
      for (std::size_t j = 0; j < p.cuts.size(); ++j)
        if (j != i) rest = clipped(rest, [&](const auto& o) { return at(p.cuts[j], v, o); });
      const auto& own = p.cuts[i];
      const double sign = own.nearer ? 1 : -1;
      for (const auto& o : rest) needed = needed || std::min(sign * of(own.first, o), sign * of(own.last, o)) < 1;
    }
    if (needed) ++i;
    else p.cuts.erase(p.cuts.begin() + std::ptrdiff_t(i));
  }
}

struct Arranger {
  const std::vector<std::array<std::optional<Lying>, 2>>& lying;
  const Views& views;
  std::size_t left;             // pieces that may come of cuts yet
  std::vector<std::size_t> place;  // of the upright ones, by card
  std::vector<Piece> out;

  const Depth& depth(U card, std::size_t v) const { return lying[card][v]->depth; }
  Order order(const Piece& a, const Piece& b) const {
    Order both;
    if (!a.leans && !b.leans) return (place[a.card] < place[b.card] ? both.before : both.behind) = true, both;
    if (a.card == b.card) return both;  // two of one card share no pixel at any moment
    for (std::size_t v = 0; v < 2; ++v) {
      if (a.at[v].empty() || b.at[v].empty()) continue;
      const Order one = order_of(depth(a.card, v), a.at[v], depth(b.card, v), b.at[v]);
      both.before |= one.before, both.behind |= one.behind, both.meet |= one.meet;
    }
    if (both.meet && !both.before && !both.behind) (a.card > b.card ? both.before : both.behind) = true;  // in one plane
    return both;
  }
  // On which sides of another's plane a piece is, wherever that one's outline is.
  Order sides_of(const Piece& a, U plane) const {
    Order both;
    if (a.card == plane) return both;
    for (std::size_t v = 0; v < 2; ++v) {
      if (a.at[v].empty() || !lying[plane][v]) continue;
      const Order one = sides(depth(a.card, v), depth(plane, v), a.at[v]);
      both.before |= one.before, both.behind |= one.behind;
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
        const Order o = order(set[i], set[j]);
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
      else cut(std::move(p), own.card, before, behind);
    }
    put(std::move(before));
    out.push_back(own);
    put(std::move(behind));
  }

  void cut(Piece p, U plane, std::vector<Piece>& before, std::vector<Piece>& behind) {
    // By how much the piece is nearer than the plane, at a pixel of each view; about in pixels from the line where they meet.
    std::array<std::optional<Depth>, 2> nearer;
    double most = 0;
    for (std::size_t v = 0; v < 2; ++v) {
      if (!lying[p.card][v] || !lying[plane][v]) continue;
      Depth d;
      for (std::size_t k = 0; k < 3; ++k) d[k] = depth(p.card, v)[k] - depth(plane, v)[k];
      const std::array<double, 2> middle{.5 * views.width, .5 * views.height};
      most = std::max({most, std::hypot(d[0], d[1]), std::fabs(of(d, middle)) / (4. * (views.width + views.height))});
      nearer[v] = d;
    }
    if (!nearer[0]) nearer[0] = nearer[1];
    if (!nearer[1]) nearer[1] = nearer[0];
    CardPictures::Cut at;
    const double between = views.times[1] - views.times[0];
    for (std::size_t k = 0; k < 3; ++k) {
      const double a = (*nearer[0])[k] / most, b = (*nearer[1])[k] / most, slope = between > 0 ? (b - a) / between : 0;
      at.first[k] = a - slope * views.times[0], at.last[k] = b + slope * (1 - views.times[1]);
    }
    std::array<Piece, 2> halves{p, p};
    double size[2] = {};
    for (std::size_t side = 0; side < 2; ++side) {
      const double sign = side ? -1 : 1;
      for (std::size_t v = 0; v < 2; ++v) {
        auto& o = halves[side].at[v];
        o = clipped(o, [&](const auto& q) { return sign * of(*nearer[v], q); });
        size[side] += std::fabs(area(o));
      }
      at.nearer = !side, halves[side].cuts.push_back(at);
      prune(halves[side], lying[p.card], views);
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

Outline outline_of(const std::array<double, 4>& box, const coverage2d::PlaneMap& map, U width, U height) {
  Outline at{{box[0], box[1]}, {box[2], box[1]}, {box[2], box[3]}, {box[0], box[3]}};
  std::vector<coverage2d::PlaneMap::Row> keep = map.keep;
  const double more = width + height;  // a card may come in within the shutter
  for (const auto& [axis, size] : {std::pair{&map.x, double(width)}, {&map.y, double(height)}}) {
    auto& low = keep.emplace_back();
    for (std::size_t k = 0; k < 3; ++k) low[k] = (*axis)[k] + more * map.w[k];
    auto& high = keep.emplace_back();
    for (std::size_t k = 0; k < 3; ++k) high[k] = (size + more) * map.w[k] - (*axis)[k];
  }
  for (const auto& row : keep) at = clipped(at, [&](const auto& p) { return of(row, p); });
  for (auto& p : at) {
    const double w = of(map.w, p);
    if (!(w > 0)) return {};
    p = {of(map.x, p) / w, of(map.y, p) / w};
  }
  return at;
}

std::vector<Piece> arrange(const std::vector<std::array<std::optional<Lying>, 2>>& lying, const std::vector<U>& upright, const std::vector<U>& leaning,
                           const Views& views, std::size_t most) {
  const std::size_t n = upright.size() + leaning.size();
  Arranger a{lying, views, most > n ? most - n : 0, std::vector<std::size_t>(lying.size()), {}};
  std::vector<Piece> set;
  for (std::size_t i = 0; i < upright.size(); ++i) a.place[upright[i]] = i;
  for (const auto* those : {&upright, &leaning})
    for (const U c : *those) {
      Piece& p = set.emplace_back(Piece{.card = c, .leans = those == &leaning});
      for (std::size_t v = 0; v < 2; ++v)
        if (lying[c][v]) p.at[v] = lying[c][v]->at;
    }
  a.put(std::move(set));
  return std::move(a.out);
}

}  // namespace palladion::render::view3d::card_order
