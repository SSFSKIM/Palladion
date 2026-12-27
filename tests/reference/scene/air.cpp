#include "air.h"

#include <array>
#include <stdexcept>

namespace palladion::reference::scene {

namespace {
double smooth(double u) {
  u = std::clamp(u, 0.0, 1.0);
  return u * u * (3 - 2 * u);
}

/// Gauss's eight points on 0 to 1, their weights, and the integrals from 0 to each of them of the polynomial through all.
struct Points {
  static constexpr int n = 8;
  std::array<double, n> x{}, w{};
  std::array<std::array<double, n>, n> upto{};
  Points() {
    for (int i = 0; i < n; ++i) {
      double z = std::cos(kPi * (i + 0.75) / (n + 0.5)), slope = 0;
      for (int turn = 0; turn < 50; ++turn) {
        double p = 1, before = 0;
        for (int k = 1; k <= n; ++k) {
          const double next = ((2 * k - 1) * z * p - (k - 1) * before) / k;
          before = p, p = next;
        }
        slope = n * (z * p - before) / (z * z - 1);
        z -= p / slope;
      }
      x[std::size_t(n - 1 - i)] = (1 + z) / 2, w[std::size_t(n - 1 - i)] = 1 / ((1 - z * z) * slope * slope);
    }
    const auto basis = [&](std::size_t j, double at) {
      double out = 1;
      for (std::size_t k = 0; k < n; ++k)
        if (k != j) out *= (at - x[k]) / (x[j] - x[k]);
      return out;
    };
    for (std::size_t i = 0; i < n; ++i)
      for (std::size_t j = 0; j < n; ++j)
        for (std::size_t q = 0; q < n; ++q) upto[i][j] += x[i] * w[q] * basis(j, x[i] * x[q]);
  }
};
const Points kPoints;
}  // namespace

double Density::much(const Vec& p) const {
  switch (kind) {
    case Kind::Ball: {
      const double left = 1 - dot(p, p);
      return left > 0 ? left * left : 0;
    }
    case Kind::Halo: {
      const double r2 = dot(p, p), left = (1 - r2) / (1 + core * core);
      return left > 0 ? left * left * left / (r2 + core * core) : 0;
    }
    case Kind::Haze: return height > 0 && p.z > 0 ? std::exp(-p.z / height) : 1;
    case Kind::Cone: {
      if (!(p.z > 0 && p.z < 1)) return 0;
      const double wide = core + (1 - core) * p.z, left = 1 - (p.x * p.x + p.y * p.y) / (wide * wide), end = 1 - p.z * p.z;
      return left > 0 ? left * left / (wide * wide) * end * end * end : 0;
    }
    case Kind::Shaft: {
      if (!(p.z > 0 && p.z < 1)) return 0;
      const double end = 1 - p.z * p.z;
      return smooth((1 - std::fabs(p.x)) / core) * smooth((1 - std::fabs(p.y)) / core) * end * end * end;
    }
  }
  return 0;
}

double Density::stated() const {
  switch (kind) {
    case Kind::Ball: return 16.0 / 15;
    case Kind::Halo: {
      const double a = 1 + core * core;
      return 2 * std::atan(1 / core) / core - (16.0 / 15 + a * 4 / 3 + 2 * a * a) / (a * a * a);
    }
    case Kind::Haze: return 1;
    case Kind::Cone: return 16.0 / 15 * 2 / (1 + core) * 27 / 64;
    case Kind::Shaft: return (2 - core) * 27 / 64;
  }
  return 1;
}

namespace {
/// A ray in a mist's own space, and by how much a place there counts for a unit of the ray's distance.
struct Within {
  Vec from, along;
  double scale = 0;
  Within(const Density& d, const Ray& ray) {
    if (d.kind == Density::Kind::Haze) {
      const double up = length(d.place.z);
      const Vec way = d.height > 0 && up > 0 ? d.place.z / up : Vec{};
      from = {0, 0, dot(ray.from - d.place.at, way)}, along = {0, 0, dot(ray.along, way)}, scale = d.height > 0 && !(up > 0) ? 0 : length(ray.along);
      return;
    }
    const Place into = d.place.inverse();
    if (!(finite(into.x) && finite(into.y) && finite(into.z) && finite(into.at))) return;
    from = into.point(ray.from), along = into.direction(ray.along), scale = length(along) / d.stated();
  }
};
}  // namespace

std::vector<double> rates(std::span<const Density> all, const Ray& ray, double at) {
  std::vector<double> out;
  for (const Density& d : all) {
    const Within w(d, ray);
    out.push_back(d.spreads() && w.scale > 0 ? d.much(w.from + w.along * at) * w.scale * d.amount : 0);
  }
  return out;
}

std::optional<Thrown> thrown(std::span<const Density> all, const Ray& ray, double end, const std::function<double()>& luck) {
  // Each mist has a first place of its own, and the nearest of these is the first of all.
  std::optional<Thrown> out;
  for (std::uint32_t k = 0; k < all.size(); ++k) {
    const Density& d = all[k];
    if (!d.spreads() || !(d.amount > 0)) continue;
    const Within w(d, ray);
    if (!(w.scale > 0)) continue;
    const auto take = [&](double at) {
      if (at < end) end = at, out = {at, k};
    };
    if (d.kind == Density::Kind::Haze) {
      // Its depth is a formula, solved for the place where it has come to -ln u.
      const double depth = -std::log(luck()), rate = d.amount * w.scale, z = w.from.z, v = w.along.z, h = d.height;
      if (!(h > 0) || (v == 0 && z <= 0)) take(depth / rate);
      else if (v == 0) take(depth / (rate * std::exp(-z / h)));
      else if (v > 0) {
        const double even = std::max(0.0, -z / v), left = depth - rate * even, top = rate * h / v * std::exp(-std::max(z, 0.0) / h);
        if (left <= 0) take(depth / rate);
        else if (left < top) take(even - h / v * std::log1p(-left / top));
      } else {
        const double down = std::max(z, 0.0) / -v, start = std::exp(-std::max(z, 0.0) / h), thick = rate * h / -v, before = thick * (1 - start);
        if (depth < before) take(h / -v * std::log1p(depth / (thick * start)));
        else take(down + (depth - before) / rate);
      }
      continue;
    }
    if (d.kind != Density::Kind::Ball && d.kind != Density::Kind::Halo) throw std::logic_error("a beam that is a mist");
    // Within its ball, where it is at most as thick as nearest to its middle: places by that, each kept by what is there of it.
    const double a = dot(w.along, w.along), nearest = -dot(w.from, w.along) / a;
    const Vec there = w.from + w.along * nearest;
    const double under = 1 - dot(there, there);
    if (!(under > 0)) continue;
    const double half = std::sqrt(under / a), stop = nearest + half;
    double at = std::max(0.0, nearest - half);
    const double most = d.much(w.from + w.along * std::max(nearest, 0.0));
    if (!(most > 0)) continue;
    while (true) {
      at -= std::log(luck()) / (most * w.scale * d.amount);
      if (!(at < stop && at < end)) break;
      if (luck() * most < d.much(w.from + w.along * at)) {
        take(at);
        break;
      }
    }
  }
  return out;
}

Air::Air(std::span<const Density> all, const Ray& ray, bool fine, bool spread_apart) : spread_apart_(spread_apart) {
  for (const Density& d : all) {
    if (!(d.amount > 0)) continue;
    using Kind = Density::Kind;
    One o{&d, {}, {}, 0};
    if (d.kind == Kind::Haze) {
      const double up = length(d.place.z);
      if (d.height > 0 && !(up > 0)) continue;
      const Vec way = d.height > 0 ? d.place.z / up : Vec{};
      o.from = {0, 0, dot(ray.from - d.place.at, way)}, o.along = {0, 0, dot(ray.along, way)}, o.scale = length(ray.along);
      if (d.height > 0 && o.along.z != 0) {
        // It thins out by height, over far less than the whole way perhaps: from the ground up, or from where the ray starts.
        edges_.push_back(-o.from.z / o.along.z);
        for (int k = 1; k <= 5; ++k)
          for (const double from : {0.0, o.from.z}) edges_.push_back((from + std::copysign(std::ldexp(d.height, k), from > 0 ? o.along.z : 1) - o.from.z) / o.along.z);
      }
    } else {
      const Place into = d.place.inverse();
      if (!(finite(into.x) && finite(into.y) && finite(into.z) && finite(into.at))) continue;  // pressed flat
      o.from = into.point(ray.from), o.along = into.direction(ray.along), o.scale = length(o.along) / d.stated();
      const Vec &p = o.from, &v = o.along;
      const auto passes = [&](double from, double along, double at) {
        if (along != 0) edges_.push_back((at - from) / along);
      };
      const auto roots = [&](double a, double half, double c) {  // of a t² + 2 half t + c, and between them
        if (a == 0) return passes(c, 2 * half, 0);
        edges_.push_back(-half / a);
        if (const double under = half * half - a * c; under > 0) {
          const double q = -half - std::copysign(std::sqrt(under), half);
          edges_.push_back(q / a);
          if (q != 0) edges_.push_back(c / q);
        }
      };
      if (d.kind == Kind::Ball || d.kind == Kind::Halo) {
        const double a = dot(v, v), nearest = -dot(p, v) / a;
        const Vec there = p + v * nearest;
        const double under = 1 - dot(there, there);
        if (!(under > 0)) continue;
        for (const double by : {-1.0, 0.0, 1.0}) edges_.push_back(nearest + by * std::sqrt(under / a));
        o.first = edges_[edges_.size() - 3], o.last = edges_.back();
      } else {
        passes(p.z, v.z, 0), passes(p.z, v.z, 1);
        if (v.z != 0) o.first = std::min(-p.z / v.z, (1 - p.z) / v.z), o.last = std::max(-p.z / v.z, (1 - p.z) / v.z);
        else if (!(p.z > 0 && p.z < 1)) continue;
        if (d.kind == Kind::Shaft) {
          for (const double side : {-1.0, 1.0})
            for (const double in : {1.0, 1 - d.core}) passes(p.x, v.x, side * in), passes(p.y, v.y, side * in);
          passes(p.x, v.x, 0), passes(p.y, v.y, 0);
        } else {
          const double wide = d.core + (1 - d.core) * p.z, wider = (1 - d.core) * v.z;
          roots(v.x * v.x + v.y * v.y - wider * wider, p.x * v.x + p.y * v.y - wide * wider, p.x * p.x + p.y * p.y - wide * wide);
          if (const double a = v.x * v.x + v.y * v.y; a > 0) edges_.push_back(-(p.x * v.x + p.y * v.y) / a);
        }
      }
    }
    all_.push_back(o);
    if (!d.covers && d.display_referred) glares_.emplace_back();
  }
  if (fine) parts_ = 4, most_ = 1.0 / 8;
  std::erase_if(edges_, [](double e) { return !(e > 0) || !std::isfinite(e); });
  std::sort(edges_.begin(), edges_.end());
}

Vec Air::glare() const {
  Vec left{1, 1, 1};
  for (const Vec& g : glares_) left = left * Vec{1 - std::min(g.x, 1.0), 1 - std::min(g.y, 1.0), 1 - std::min(g.z, 1.0)};
  return Vec{1, 1, 1} - left;
}

Air::Sum Air::sum(double from, double to, double before) const {
  constexpr std::size_t n = Points::n;
  std::array<double, n> mist{}, lit_mist{}, spreading{}, through;
  std::array<Vec, n> lit{}, shown{};
  const double span = to - from;
  Sum out{.stretch = {.from = from, .to = to}, .glares = std::vector<Vec>(glares_.size())};
  const auto rate = [&](const One& o, std::size_t i) { return o.density->much(o.from + o.along * (from + span * kPoints.x[i])) * o.scale * o.density->amount * span; };
  for (const One& o : all_) {
    const Density& d = *o.density;
    if ((!d.covers && d.display_referred) || to <= o.first || from >= o.last) continue;
    for (std::size_t i = 0; i < n; ++i) {
      const double much = rate(o, i);
      (d.display_referred ? shown : lit)[i] += d.color * much;
      if (spread_apart_ && d.spreads()) continue;
      if (d.covers) mist[i] += much;
      if (d.covers && !d.display_referred) lit_mist[i] += much;
      if (d.spreads()) spreading[i] += much;
    }
  }
  for (std::size_t i = 0; i < n; ++i) {
    double depth = before;
    for (std::size_t j = 0; j < n; ++j) depth += kPoints.upto[i][j] * mist[j];
    through[i] = std::exp(-depth);
  }
  for (std::size_t i = 0; i < n; ++i) {
    const double w = kPoints.w[i] * through[i];
    out.depth += mist[i] * kPoints.w[i];
    out.stretch.lit += lit[i] * w, out.stretch.shown += shown[i] * w, out.stretch.cover += lit_mist[i] * w, out.stretch.veil += (mist[i] - lit_mist[i]) * w, out.stretch.spread += spreading[i] * w;
  }
  std::size_t k = 0;
  for (const One& o : all_)
    if (!o.density->covers && o.density->display_referred) {
      double part = 0;
      if (!(to <= o.first || from >= o.last))
        for (std::size_t i = 0; i < n; ++i) part += rate(o, i) * through[i] * kPoints.w[i];
      out.glares[k++] = o.density->color * part;
    }
  return out;
}

void Air::halved(double from, double to, const Sum& whole, int depth) {
  if (depth_ > 60) return;  // nothing comes through
  const double middle = (from + to) / 2;
  const Sum a = sum(from, middle, depth_), b = sum(middle, to, depth_ + a.depth);
  const auto near = [](double x, double y) { return std::fabs(x - y) <= 1e-10 + 1e-7 * std::fabs(y); };
  const auto all_near = [&](const Vec& x, const Vec& y) { return near(x.x, y.x) && near(x.y, y.y) && near(x.z, y.z); };
  const Stretch &w = whole.stretch, &s = a.stretch, &t = b.stretch;
  bool enough = whole.depth < most_ && near(whole.depth, a.depth + b.depth) && all_near(w.lit, s.lit + t.lit) && all_near(w.shown, s.shown + t.shown);
  for (std::size_t k = 0; k < glares_.size(); ++k) enough = enough && largest(whole.glares[k]) < most_ && all_near(whole.glares[k], a.glares[k] + b.glares[k]);
  // Where written mist lies among light, who asks takes half of a stretch's mist to lie before its light: of thin stretches that is so.
  enough = enough && (whole.stretch.veil <= 1.0 / 16 || (!(largest(w.lit) > 0) && w.spread == 0));
  if (enough || depth >= 60) {
    depth_ += a.depth + b.depth;
    for (const Sum* part : {&a, &b}) {
      Stretch s = part->stretch;
      const Vec before = glare();
      for (std::size_t k = 0; k < glares_.size(); ++k) glares_[k] += part->glares[k];
      s.glare = glare() - before;
      if (largest(s.lit) > 0 || s.cover > 0 || s.veil > 0 || largest(s.glare) > 0) stretches_.push_back(s);
    }
    return;
  }
  halved(from, middle, a, depth + 1);
  halved(middle, to, sum(middle, to, depth_), depth + 1);
}

void Air::to(double at) {
  if (all_.empty()) return;
  at = std::min(at, 1e12);
  while (at_ < at) {
    while (next_ < edges_.size() && edges_[next_] <= at_) ++next_;
    const double from = at_, end = next_ < edges_.size() ? std::min(at, edges_[next_]) : at;
    for (int k = 0; k < parts_; ++k) {
      const double a = from + (end - from) * k / parts_, b = from + (end - from) * (k + 1) / parts_;
      halved(a, b, sum(a, b, depth_), 0);
    }
    at_ = end;
  }
}

}  // namespace palladion::reference::scene
