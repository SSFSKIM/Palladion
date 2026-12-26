#include "clear.h"

#include <atomic>
#include <map>
#include <mutex>
#include <thread>

#include "world.h"

namespace palladion::reference::scene {

double fresnel(double cosine, double eta) {
  cosine = std::clamp(cosine, 0.0, 1.0);
  const double under = eta * eta - (1 - cosine) * (1 + cosine);  // (eta cos t)²
  if (!(under > 0)) return 1;
  const double t = std::sqrt(under);
  const double s = (cosine - t) / (cosine + t), p = (eta * eta * cosine - t) / (eta * eta * cosine + t);
  return std::min(1.0, (s * s + p * p) / 2);
}

Vec bent_through(const Vec& v, const Vec& h, double eta) {
  const double c = dot(v, h), t = std::sqrt(std::max(0.0, 1 - (1 - c * c) / (eta * eta)));
  return unit(h * (c / eta - t) - v * (1 / eta));
}

Facets::Facets(double alpha, double eta) : alpha_(alpha), eta_(eta) {
  // Over the slopes that are seen, by a rule that is even in both numbers: what is lost is smooth in them but at its edge.
  constexpr int kWays = 48, kSlopes = 96;
  for (int k = 0; k <= kWays; ++k) {
    const double root = std::max(double(k) / kWays, 1e-3), c = std::min(root * root, 1.0);
    const Vec v{std::sqrt((1 - c) * (1 + c)), 0, c};
    const double own = 1 + smith(v);
    double all = 0;
    for (int i = 0; i < kSlopes; ++i)
      for (int j = 0; j < kSlopes; ++j) {
        const Vec h = seen_slope(v, {(i + 0.5) / kSlopes, (j + 0.5) / kSlopes});
        const double cosine = dot(v, h), f = fresnel(cosine, eta_);
        const Vec back = h * (2 * cosine) - v;
        if (back.z > 0) all += f * own / (own + smith(back));
        if (f < 1)
          if (const Vec on = bent_through(v, h, eta_); on.z < 0) all += (1 - f) * own / (own + smith(on));
      }
    sent_.push_back(all / (kSlopes * kSlopes));
  }
}

double Facets::sent(double cosine) const {
  const double at = std::sqrt(std::clamp(cosine, 0.0, 1.0)) * double(sent_.size() - 1);
  const std::size_t k = std::min(std::size_t(at), sent_.size() - 2);
  return sent_[k] + (sent_[k + 1] - sent_[k]) * (at - double(k));
}

double Facets::smith(const Vec& w) const {
  const double c2 = w.z * w.z, s2 = std::max(0.0, 1 - c2);
  return c2 > 0 ? (std::sqrt(1 + alpha_ * alpha_ * s2 / c2) - 1) / 2 : INFINITY;
}
double Facets::slopes(const Vec& h) const {
  // Told by the sine, which a narrow one is all about.
  const double a2 = alpha_ * alpha_, s2 = h.x * h.x + h.y * h.y, k = a2 * h.z * h.z + s2;
  return h.z > 0 ? a2 / (kPi * k * k) : 0;
}
/// As densely as the slopes are seen from v (Heitz 2018).
Vec Facets::seen_slope(const Vec& v, Pair p) const {
  const Vec w = unit({alpha_ * v.x, alpha_ * v.y, v.z});
  const double flat = w.x * w.x + w.y * w.y;
  const Vec x = flat > 0 ? Vec{-w.y, w.x, 0} / std::sqrt(flat) : Vec{1, 0, 0}, y = cross(w, x);
  const double r = std::sqrt(p.a), turn = 2 * kPi * p.b, a = r * std::cos(turn), s = (1 + w.z) / 2;
  const double b = (1 - s) * std::sqrt(std::max(0.0, 1 - a * a)) + s * r * std::sin(turn);
  const Vec h = x * a + y * b + w * std::sqrt(std::max(0.0, 1 - a * a - b * b));
  return unit({alpha_ * h.x, alpha_ * h.y, std::max(1e-12, h.z)});
}

Facets::Way Facets::way(const Vec& v, Pair slope, double choice) const {
  const Vec h = seen_slope(v, slope);
  const double c = dot(v, h), own = 1 + smith(v);
  const bool back = choice < fresnel(c, eta_);
  const Vec to = back ? h * (2 * c) - v : bent_through(v, h, eta_);
  if (back ? !(to.z > 0) : !(to.z < 0)) return {to, 0, 0};
  const double kept = own / (own + smith(to));
  return {to, kept / sent(v.z), kept};
}

Facets::Of Facets::of(const Vec& v, const Vec& to) const {
  if (!(v.z > 0) || to.z == 0) return {};
  const bool back = to.z > 0;
  Vec h = back ? v + to : -(v + to * eta_);
  if (!(dot(h, h) > 0)) return {};
  h = unit(h);
  if (h.z < 0) h = -h;
  const double c = dot(v, h), l = dot(to, h);
  if (!(c > 0) || (back ? !(l > 0) : !(l < 0))) return {};
  const double f = fresnel(c, eta_), own = 1 + smith(v), seen = slopes(h) / (own * v.z);
  const double density = back ? f * seen / 4 : (1 - f) * seen * c * eta_ * eta_ * -l / std::pow(c + eta_ * l, 2);
  return {density, density * own / (own + smith(to))};
}
double Facets::value(const Vec& v, const Vec& to) const {
  const Of o = of(v, to);
  return o.much > 0 ? o.much / sent(v.z) : 0;
}

const Facets& facets(double alpha, double eta) {
  thread_local std::map<std::array<double, 2>, const Facets*> known;
  const Facets*& here = known[{alpha, eta}];
  if (!here) {
    static std::mutex mutex;
    static std::map<std::array<double, 2>, std::unique_ptr<const Facets>> made;
    const std::scoped_lock lock(mutex);
    std::unique_ptr<const Facets>& one = made[{alpha, eta}];
    if (!one) one = std::make_unique<const Facets>(alpha, eta);
    here = one.get();
  }
  return *here;
}

Sheeted sheeted(double cosine, double eta, const Vec& through) {
  const double f = fresnel(cosine, eta), inner = std::sqrt(std::max(0.0, 1 - (1 - cosine * cosine) / (eta * eta)));
  Sheeted out;
  const auto channel = [&](double t, double& back, double& on) {
    const double a = inner > 0 ? std::pow(std::clamp(t, 0.0, 1.0), 1 / inner) : 0, around = 1 - f * f * a * a;
    if (!(f < 1) || !(around > 0)) back = 1, on = 0;
    else back = f + (1 - f) * (1 - f) * f * a * a / around, on = (1 - f) * (1 - f) * a / around;
  };
  channel(through.x, out.back.x, out.through.x), channel(through.y, out.back.y, out.through.y), channel(through.z, out.back.z, out.through.z);
  return out;
}

Vec taken_by(const Vec& color, double depth) {
  const auto of = [&](double c) { return c >= 1 ? 0 : c > 0 ? -std::log(c) / depth : INFINITY; };
  return {of(color.x), of(color.y), of(color.z)};
}

bool closed(const Shape& s) {
  Vec low{1e300, 1e300, 1e300}, high = low * -1;
  for (const auto& t : s.triangles)
    for (const std::uint32_t k : t) {
      const Vec& p = s.points[k];
      low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)}, high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
  if (s.triangles.empty() || !(length(high - low) > 0)) return false;
  // Corners in one cell, or in neighbouring ones and as near, are one: the first of them.
  const double close = 1e-6 * length(high - low);
  std::map<std::array<std::int64_t, 3>, std::vector<std::uint32_t>> cells;
  std::vector<std::uint32_t> first(s.points.size(), ~0u);
  const auto one = [&](std::uint32_t k) {
    if (first[k] != ~0u) return first[k];
    const Vec p = (s.points[k] - low) / close;
    const std::array<std::int64_t, 3> cell{std::int64_t(std::floor(p.x)), std::int64_t(std::floor(p.y)), std::int64_t(std::floor(p.z))};
    for (int i = 0; i < 27; ++i)
      if (const auto it = cells.find({cell[0] + i % 3 - 1, cell[1] + i / 3 % 3 - 1, cell[2] + i / 9 - 1}); it != cells.end())
        for (const std::uint32_t o : it->second)
          if (length(s.points[o] - s.points[k]) <= close) return first[k] = o;
    cells[cell].push_back(k);
    return first[k] = k;
  };
  std::map<std::array<std::uint32_t, 2>, int> edges;  // how often one goes along it its own way, less the other way
  for (const auto& t : s.triangles) {
    const std::uint32_t a[3] = {one(t[0]), one(t[1]), one(t[2])};
    if (a[0] == a[1] || a[1] == a[2] || a[2] == a[0]) continue;  // no triangle, as at a pole
    for (int k = 0; k < 3; ++k) {
      const std::uint32_t p = a[k], q = a[(k + 1) % 3];
      p < q ? ++edges[{p, q}] : --edges[{q, p}];
    }
  }
  return !edges.empty() && std::all_of(edges.begin(), edges.end(), [](const auto& e) { return e.second == 0; });
}

double held_by(const Shape& s) {
  if (s.triangles.empty()) return 0;
  const Vec about = s.points[s.triangles[0][0]];
  double all = 0;
  for (const auto& t : s.triangles) all += dot(s.points[t[0]] - about, cross(s.points[t[1]] - about, s.points[t[2]] - about)) / 6;
  return all;
}
double mean_thickness(const Shape& s) {
  double area = 0;
  for (const auto& t : s.triangles) area += length(cross(s.points[t[1]] - s.points[t[0]], s.points[t[2]] - s.points[t[0]])) / 2;
  return area > 0 ? 4 * std::fabs(held_by(s)) / area : 0;
}

Landed::Landed(std::vector<One> ones, int threads) : ones_(std::move(ones)) {
  if (ones_.empty()) return;
  Bounds all;
  const auto take = [](Bounds& b, const std::array<float, 3>& p) {
    for (std::size_t c = 0; c < 3; ++c) b.low[c] = std::min(b.low[c], p[c]), b.high[c] = std::max(b.high[c], p[c]);
  };
  for (const One& o : ones_) take(all, o.at);
  // By the bits of the three places in turn, the highest first.
  const auto spread = [](std::uint64_t v) {
    v = (v | v << 32) & 0x1F00000000FFFFull, v = (v | v << 16) & 0x1F0000FF0000FFull, v = (v | v << 8) & 0x100F00F00F00F00Full;
    return v = (v | v << 4) & 0x10C30C30C30C30C3ull, (v | v << 2) & 0x1249249249249249ull;
  };
  const auto place = [&](const One& o) {
    std::uint64_t out = 0;
    for (std::size_t c = 0; c < 3; ++c) {
      const double size = double(all.high[c]) - double(all.low[c]);
      const double at = size > 0 ? (double(o.at[c]) - double(all.low[c])) / size : 0;
      out |= spread(std::uint64_t(std::min(at, 1.0) * 0x1FFFFF)) << c;
    }
    return out;
  };
  std::vector<std::pair<std::uint64_t, std::uint32_t>> order(ones_.size());
  const std::size_t many = std::size_t(std::max(1, threads)), each = ones_.size() / many + 1;
  const auto shared = [&](auto&& work) {
    std::vector<std::jthread> pool;
    for (std::size_t t = 0; t < many; ++t) pool.emplace_back([&, t] { work(std::min(t * each, ones_.size()), std::min((t + 1) * each, ones_.size())); });
  };
  shared([&](std::size_t from, std::size_t to) {
    for (std::size_t k = from; k < to; ++k) order[k] = {place(ones_[k]), std::uint32_t(k)};
    std::sort(order.begin() + std::ptrdiff_t(from), order.begin() + std::ptrdiff_t(to));
  });
  for (std::size_t size = each; size < order.size(); size *= 2) {
    std::vector<std::jthread> pool;
    for (std::size_t from = 0; from + size < order.size(); from += 2 * size)
      pool.emplace_back([&, from, size] { std::inplace_merge(order.begin() + std::ptrdiff_t(from), order.begin() + std::ptrdiff_t(from + size), order.begin() + std::ptrdiff_t(std::min(from + 2 * size, order.size()))); });
  }
  std::vector<One> sorted(ones_.size());
  shared([&](std::size_t from, std::size_t to) {
    for (std::size_t k = from; k < to; ++k) sorted[k] = ones_[order[k].second];
  });
  ones_ = std::move(sorted);
  leaves_ = 1;
  while (std::size_t(leaves_) * kLeaf < ones_.size()) leaves_ *= 2;
  bounds_.resize(std::size_t(leaves_) * 2);
  for (std::size_t k = 0; k < ones_.size(); ++k) take(bounds_[leaves_ + k / kLeaf], ones_[k].at);
  for (std::size_t k = leaves_; --k;)
    for (const Bounds* b : {&bounds_[2 * k], &bounds_[2 * k + 1]})
      for (std::size_t c = 0; c < 3; ++c) bounds_[k].low[c] = std::min(bounds_[k].low[c], b->low[c]), bounds_[k].high[c] = std::max(bounds_[k].high[c], b->high[c]);
}

}  // namespace palladion::reference::scene
