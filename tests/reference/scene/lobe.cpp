#include "lobe.h"

#include <atomic>
#include <optional>
#include <thread>

namespace palladion::reference::scene {

Lobe::Lobe(double roughness, int places, int rings, int sectors) : alpha_(std::max(roughness * roughness, 0.002)), a2_(alpha_ * alpha_), roughness_(roughness) {
  table_.resize(std::size_t(places));
  for (int i = 0; i < places; ++i) {
    const double x = double(i) / (places - 1);
    table_[std::size_t(i)] = integrate(kLeastFacing + (1 - kLeastFacing) * x * x, rings, sectors);
  }
}

Lobe::Lobe(double roughness, const Widths& widths)
    : alpha_(std::max(roughness * roughness, 0.002)), a2_(alpha_ * alpha_), roughness_(roughness), among_(&widths) {}

double Lobe::shape(const Vec& v, double nv, const Vec& l) const {
  if (!(l.z > 0)) return 0;
  const Vec h = v + l;
  const double hh = dot(h, h);
  if (!(hh > 0)) return 0;
  // D = a2 / (pi ((n·h)² (a2 − 1) + 1)²), with 1 − (n·h)² taken from h's sides so that nothing cancels.
  const double c2 = h.z * h.z / hh, s2 = (h.x * h.x + h.y * h.y) / hh, q = c2 * a2_ + s2;
  const double d = a2_ / (kPi * q * q);
  const double visible = 0.5 / (l.z * std::sqrt(nv * nv * (1 - a2_) + a2_) + nv * std::sqrt(l.z * l.z * (1 - a2_) + a2_));
  return d * visible * l.z;
}

namespace {
/// The slope's normal for a place on the unit disc.
Vec normal_at(const Vec& v, double alpha, double t1, double t2) {
  const Vec vh = unit({alpha * v.x, alpha * v.y, v.z});
  const double side = vh.x * vh.x + vh.y * vh.y;
  const Vec x = side > 0 ? Vec{-vh.y, vh.x, 0} / std::sqrt(side) : Vec{1, 0, 0}, y = cross(vh, x);
  const double s = 0.5 * (1 + vh.z);
  t2 = (1 - s) * std::sqrt(std::max(0.0, 1 - t1 * t1)) + s * t2;
  const Vec n = x * t1 + y * t2 + vh * std::sqrt(std::max(0.0, 1 - t1 * t1 - t2 * t2));
  return unit({alpha * n.x, alpha * n.y, std::max(1e-12, n.z)});
}
}  // namespace

Vec Lobe::direction(const Vec& v, Pair p) const {
  const double r = std::sqrt(p.a), turn = 2 * kPi * p.b;
  const Vec h = normal_at(v, alpha_, r * std::cos(turn), r * std::sin(turn));
  return h * (2 * dot(v, h)) - v;
}

double Lobe::density(const Vec& v, const Vec& l) const {
  const Vec h = v + l;
  const double hh = dot(h, h);
  if (!(hh > 0)) return 0;
  const double q = (h.z * h.z * a2_ + h.x * h.x + h.y * h.y) / hh;
  // D G1(v) / (4 n·v), G1 = 2 n·v / (n·v + sqrt(a2 + (1 − a2) n·v²))
  return a2_ / (kPi * q * q) * 0.5 / (v.z + std::sqrt(a2_ + (1 - a2_) * v.z * v.z));
}

Lobe::Sent Lobe::integrate(double nv, int rings, int sectors) const {
  // Over the slopes seen from v: the integrand is what the density leaves, G2 / G1. The disc's radius is a sine, so that
  // its rim is smooth, and its two halves in t1 are alike.
  const Vec v{std::sqrt(std::max(0.0, 1 - nv * nv)), 0, nv};
  Sent out;
  for (int i = 0; i < rings; ++i) {
    // Closer together towards the rim, where a narrow lobe's steepest slopes send light under the surface.
    const auto radius = [&](double k) { return std::sin((1 - std::pow(1 - k / rings, 3)) * kPi / 2); };
    const auto inside = [&](int k) { return radius(k) * radius(k); };
    const double r = radius(i + 0.5), weight = (inside(i + 1) - inside(i)) / sectors;
    for (int j = 0; j < sectors; ++j) {
      const double turn = ((j + 0.5) / sectors - 0.5) * kPi;
      const Vec h = normal_at(v, alpha_, r * std::cos(turn), r * std::sin(turn));
      const double vh = dot(v, h);
      const Vec l = h * (2 * vh) - v;
      if (!(l.z > 0)) continue;
      const double g = 2 * l.z * (nv + std::sqrt(a2_ + (1 - a2_) * nv * nv)) /
                       (2 * (l.z * std::sqrt(nv * nv * (1 - a2_) + a2_) + nv * std::sqrt(l.z * l.z * (1 - a2_) + a2_)));
      const double e = 1 - vh, e2 = e * e;
      out.all += weight * g, out.edge += weight * g * e2 * e2 * e;
    }
  }
  return out;
}

namespace {
/// The cubic through four of `n` places even over 0 to n - 1, at x: the first of them, and their weights.
struct Cubic {
  std::ptrdiff_t first;
  double w[4];
  Cubic(double x, std::size_t n) : first(std::clamp<std::ptrdiff_t>(std::ptrdiff_t(x) - 1, 0, std::ptrdiff_t(n) - 4)) {
    const double t = x - double(first);
    w[0] = -(t - 1) * (t - 2) * (t - 3) / 6, w[1] = t * (t - 2) * (t - 3) / 2, w[2] = -t * (t - 1) * (t - 3) / 2, w[3] = t * (t - 1) * (t - 2) / 6;
  }
  template <class F>
  Lobe::Sent operator()(F&& at) const {
    Lobe::Sent out;
    for (int k = 0; k < 4; ++k) {
      const Lobe::Sent s = at(std::size_t(first + k));
      out.all += w[k] * s.all, out.edge += w[k] * s.edge;
    }
    return out;
  }
};
const double kNarrowest = std::sqrt(0.002);  // the roughness under which no lobe is narrower
}  // namespace

Lobe::Sent Lobe::sent(double nv) const {
  if (among_) return among_->sent(roughness_, nv);
  const double x = std::sqrt(std::clamp((nv - kLeastFacing) / (1 - kLeastFacing), 0.0, 1.0)) * double(table_.size() - 1);
  return Cubic(x, table_.size())([&](std::size_t k) { return table_[k]; });
}

Widths::Widths(int threads, int widths) {
  std::vector<std::optional<Lobe>> made(static_cast<std::size_t>(widths));
  std::atomic<std::size_t> next = 0;
  {
    std::vector<std::jthread> pool;
    for (int i = 0; i < std::max(1, threads); ++i)
      pool.emplace_back([&] {
        for (std::size_t k; (k = next++) < made.size();) made[k].emplace(kNarrowest + (1 - kNarrowest) * std::pow(double(k) / double(widths - 1), 2));
      });
  }
  for (auto& l : made) at_.push_back(std::move(*l));
}

Lobe::Sent Widths::sent(double roughness, double nv) const {
  const double x = std::sqrt(std::clamp((roughness - kNarrowest) / (1 - kNarrowest), 0.0, 1.0)) * double(at_.size() - 1);
  return Cubic(x, at_.size())([&](std::size_t k) { return at_[k].sent(nv); });
}

}  // namespace palladion::reference::scene
