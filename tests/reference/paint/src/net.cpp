#include "net.h"

#include <algorithm>
#include <map>

namespace palladion::reference {
namespace {
constexpr double kOutside = 0x1p-12;  // a share this far below 0 is inside
constexpr int kMostSquares = 128;     // along a side
}  // namespace

NetReader::NetReader(const Net& net) {
  const std::size_t count = net.triangles.size();
  if (count == 0) throw std::invalid_argument("a net without triangles");
  using Key = std::array<double, 4>;
  std::map<Key, int> sides;  // of each edge, on which sides of it a triangle lies: 1, 2, or both
  const auto key = [](P2 p, P2 q, bool& turned) {
    turned = q.x < p.x || (q.x == p.x && q.y < p.y);
    return turned ? Key{q.x, q.y, p.x, p.y} : Key{p.x, p.y, q.x, q.y};
  };
  const auto each_edge = [&](const Net::Triangle& t, auto&& fn) {
    const bool left = cross(t.now[1] - t.now[0], t.now[2] - t.now[0]) > 0;
    for (std::size_t q = 0; q < 3; ++q) {
      bool turned = false;
      const Key k = key(t.now[q], t.now[(q + 1) % 3], turned);
      fn(q, k, turned == left ? 1 : 2);
    }
  };
  for (const Net::Triangle& t : net.triangles) {
    const auto& [now, rest] = t;
    // About the first corner, for the digits.
    const P2 u = now[1] - now[0], v = now[2] - now[0], ru = rest[1] - rest[0], rv = rest[2] - rest[0];
    const double det = cross(u, v);
    if (!(det != 0) || !std::isfinite(det)) throw std::invalid_argument("a net's triangle without an area");
    std::array<double, 6> m{(ru.x * v.y - rv.x * u.y) / det, (ru.y * v.y - rv.y * u.y) / det, (rv.x * u.x - ru.x * v.x) / det,
                            (rv.y * u.x - ru.y * v.x) / det, 0, 0};
    m[4] = rest[0].x - m[0] * now[0].x - m[2] * now[0].y;
    m[5] = rest[0].y - m[1] * now[0].x - m[3] * now[0].y;
    maps_.push_back(m);
    const P2 middle = (1.0 / 3) * (now[0] + now[1] + now[2]);
    std::array<P2, 3> wide;
    for (std::size_t q = 0; q < 3; ++q) {
      wide[q] = middle + (1 + 3 * kOutside) * (now[q] - middle);
      low_ = {std::min(low_.x, wide[q].x), std::min(low_.y, wide[q].y)};
      high_ = {std::max(high_.x, wide[q].x), std::max(high_.y, wide[q].y)};
    }
    wide_.push_back(wide);
    each_edge(t, [&](std::size_t, const Key& k, int side) { sides[k] |= side; });
  }
  for (const Net::Triangle& t : net.triangles) {
    auto& outer = outer_.emplace_back();
    each_edge(t, [&](std::size_t q, const Key& k, int) { outer[q] = sides[k] != 3; });
  }
  n_ = std::clamp(int(std::sqrt(double(count))), 1, kMostSquares);
  squares_.resize(std::size_t(n_) * std::size_t(n_));
  for (std::uint32_t k = std::uint32_t(count); k-- > 0;) {
    P2 lo = wide_[k][0], hi = lo;
    for (P2 q : wide_[k]) lo = {std::min(lo.x, q.x), std::min(lo.y, q.y)}, hi = {std::max(hi.x, q.x), std::max(hi.y, q.y)};
    const auto [x0, y0] = square(lo);
    const auto [x1, y1] = square(hi);
    for (int y = y0; y <= y1; ++y)
      for (int x = x0; x <= x1; ++x) squares_[std::size_t(y * n_ + x)].push_back(k);
  }
}

std::pair<int, int> NetReader::square(P2 p) const {
  const auto one = [&](double v, double a, double b) { return int(std::clamp(std::floor((v - a) / (b - a) * n_), 0.0, n_ - 1.0)); };
  return {one(p.x, low_.x, high_.x), one(p.y, low_.y, high_.y)};
}

// The least of a point's three shares, among the corners that hold it: they put all triangles in one order as its own do.
double NetReader::least(std::uint32_t k, P2 p) const {
  const auto& c = wide_[k];
  const double area = cross(c[1] - c[0], c[2] - c[0]);
  return std::min({cross(c[1] - p, c[2] - p) / area, cross(c[2] - p, c[0] - p) / area, cross(c[0] - p, c[1] - p) / area});
}

std::uint32_t NetReader::triangle(P2 p) const {
  if (p.x >= low_.x && p.x <= high_.x && p.y >= low_.y && p.y <= high_.y) {
    const auto [x, y] = square(p);
    for (const std::uint32_t k : squares_[std::size_t(y * n_ + x)])
      if (least(k, p) >= 0) return k;
  }
  std::uint32_t best = 0;
  double most = -INFINITY;
  for (std::uint32_t k = 0; k < size(); ++k)
    if (const double s = least(k, p); s >= most - 1e-9) most = std::max(most, s), best = k;  // beside a row of a net many are alike but for the digits
  return best;
}

NetReader::Shown NetReader::shown(P2 low, P2 high, const std::array<double, 6>& m) const {
  std::array<P2, 4> box{low, P2{high.x, low.y}, high, P2{low.x, high.y}};
  P2 lo{INFINITY, INFINITY}, hi{-INFINITY, -INFINITY};
  for (P2& p : box) {
    p = {m[0] * p.x + m[2] * p.y + m[4], m[1] * p.x + m[3] * p.y + m[5]};
    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
    hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
  }
  Shown out;
  if (!(hi.x > low_.x && lo.x < high_.x && hi.y > low_.y && lo.y < high_.y)) {
    out.beyond = true;
    return out;
  }
  std::vector<std::uint32_t> near;
  const auto [x0, y0] = square(lo);
  const auto [x1, y1] = square(hi);
  for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x) near.insert(near.end(), squares_[std::size_t(y * n_ + x)].begin(), squares_[std::size_t(y * n_ + x)].end());
  std::sort(near.begin(), near.end(), std::greater<>());
  near.erase(std::unique(near.begin(), near.end()), near.end());

  out.beyond = true;
  bool open = false;  // past an outer edge of one that shows
  for (const std::uint32_t k : near) {
    const auto& t = wide_[k];
    const double area = cross(t[1] - t[0], t[2] - t[0]);
    std::array<int, 3> at{};  // by edge, where the box lies: 1 all of it on the triangle's side, -1 none, 0 on both
    bool apart = false;
    for (std::size_t q = 0; q < 3; ++q) {
      double least = INFINITY, most = -INFINITY;
      for (const P2 v : box) {
        const double s = cross(t[(q + 1) % 3] - t[q], v - t[q]) / area;
        least = std::min(least, s), most = std::max(most, s);
      }
      at[q] = most <= 0 ? -1 : least >= 0 ? 1 : 0;
      apart = apart || at[q] < 0;
    }
    if (apart) continue;
    out.triangles.push_back(k);
    for (std::size_t q = 0; q < 3; ++q)
      if (at[q] == 0) {
        out.edges.emplace_back(t[q], t[(q + 1) % 3]);
        open = open || outer_[k][q];
      }
    if (at == std::array{1, 1, 1}) {  // it hides all the others
      out.beyond = false;
      return out;
    }
  }
  out.beyond = open || out.triangles.empty();
  return out;
}

}  // namespace palladion::reference
