#include "lobe.h"

#include <array>
#include <atomic>
#include <bit>
#include <optional>
#include <thread>

namespace palladion::reference::scene {

Lobe::Lobe(double roughness, int places, int rings, int sectors) : alpha_(std::max(roughness * roughness, 0.002)), a2_(alpha_ * alpha_), along_(alpha_), roughness_(roughness) {
  table_.resize(std::size_t(places));
  for (int i = 0; i < places; ++i) {
    const double x = double(i) / (places - 1);
    table_[std::size_t(i)] = integrate(kLeastFacing + (1 - kLeastFacing) * x * x, rings, sectors);
  }
}

Lobe::Lobe(double roughness, const Widths& widths)
    : alpha_(std::max(roughness * roughness, 0.002)), a2_(alpha_ * alpha_), along_(alpha_), roughness_(roughness), among_(&widths) {}

Lobe Lobe::drawn(double roughness, double anisotropy, const DrawnOut* all) {
  Lobe out;
  out.anisotropy_ = anisotropy, out.drawn_ = all;
  out.roughness_ = roughness, out.alpha_ = std::max(roughness * roughness, 0.002), out.a2_ = out.alpha_ * out.alpha_;
  out.along_ = out.alpha_ + (1 - out.alpha_) * anisotropy * anisotropy;
  return out;
}

namespace {
/// The definition's root for a direction, of a lobe of two widths; `z` stands for the direction's own.
double root(const Vec& d, double z, double along, double across) { return std::sqrt(d.x * d.x * along * along + d.y * d.y * across * across + z * z); }
/// D of two widths, at a slope's normal of any length.
double slopes(const Vec& h, double along, double across) {
  const double hh = dot(h, h), q = (h.x * h.x / (along * along) + h.y * h.y / (across * across) + h.z * h.z) / hh;
  return 1 / (kPi * along * across * q * q);
}
}  // namespace

double Lobe::shape(const Vec& v, double nv, const Vec& l) const {
  if (!(l.z > 0)) return 0;
  const Vec h = v + l;
  const double hh = dot(h, h);
  if (!(hh > 0)) return 0;
  if (along_ != alpha_) return slopes(h, along_, alpha_) * 0.5 / (l.z * root(v, nv, along_, alpha_) + nv * root(l, l.z, along_, alpha_)) * l.z;
  // D = a2 / (pi ((n·h)² (a2 − 1) + 1)²), with 1 − (n·h)² taken from h's sides so that nothing cancels.
  const double c2 = h.z * h.z / hh, s2 = (h.x * h.x + h.y * h.y) / hh, q = c2 * a2_ + s2;
  const double d = a2_ / (kPi * q * q);
  const double visible = 0.5 / (l.z * std::sqrt(nv * nv * (1 - a2_) + a2_) + nv * std::sqrt(l.z * l.z * (1 - a2_) + a2_));
  return d * visible * l.z;
}

namespace {
/// The slopes that are seen from `v`, by their places on the unit disc.
struct Seen {
  double along, across, s;
  Vec vh, x, y;
  Seen(const Vec& v, double along, double across) : along(along), across(across), vh(unit({along * v.x, across * v.y, v.z})) {
    const double side = vh.x * vh.x + vh.y * vh.y;
    x = side > 0 ? Vec{-vh.y, vh.x, 0} / std::sqrt(side) : Vec{1, 0, 0}, y = cross(vh, x), s = 0.5 * (1 + vh.z);
  }
  /// The slope's normal.
  Vec operator()(double t1, double t2) const {
    const double left = std::max(0.0, 1 - t1 * t1);
    t2 = (1 - s) * std::sqrt(left) + s * t2;
    const Vec n = x * t1 + y * t2 + vh * std::sqrt(std::max(0.0, left - t2 * t2));
    return unit({along * n.x, across * n.y, std::max(1e-12, n.z)});
  }
};
/// Over the unit disc, `sectors` even turns from `from` to `to`: calls back with a place and its share, the disc's being 1.
template <class F>
void over_disc(int rings, int sectors, double from, double to, F&& at) {
  std::vector<std::array<double, 2>> turns;
  for (int j = 0; j < sectors; ++j) {
    const double turn = from + (j + 0.5) / sectors * (to - from);
    turns.push_back({std::cos(turn), std::sin(turn)});
  }
  // Its radius is a sine, so that its rim is smooth; and closer together towards the rim, where a narrow lobe's steepest slopes send light under the surface.
  const auto radius = [&](double k) { return std::sin((1 - std::pow(1 - k / rings, 3)) * kPi / 2); };
  double within = 0;
  for (int i = 0; i < rings; ++i) {
    const double r = radius(i + 0.5), rim = radius(i + 1), weight = (rim * rim - within) / sectors;
    within = rim * rim;
    for (const auto& [c, s] : turns) at(r * c, r * s, weight);
  }
}
}  // namespace

Vec Lobe::direction(const Vec& v, Pair p) const {
  const double r = std::sqrt(p.a), turn = 2 * kPi * p.b;
  const Vec h = Seen(v, along_, alpha_)(r * std::cos(turn), r * std::sin(turn));
  return h * (2 * dot(v, h)) - v;
}

double Lobe::density(const Vec& v, const Vec& l) const {
  const Vec h = v + l;
  const double hh = dot(h, h);
  if (!(h.z > 0)) return 0;  // no slope faces so
  if (along_ != alpha_) return slopes(h, along_, alpha_) * 0.5 / (v.z + root(v, v.z, along_, alpha_));
  const double q = (h.z * h.z * a2_ + h.x * h.x + h.y * h.y) / hh;
  // D G1(v) / (4 n·v), G1 = 2 n·v / (n·v + sqrt(a2 + (1 − a2) n·v²))
  return a2_ / (kPi * q * q) * 0.5 / (v.z + std::sqrt(a2_ + (1 - a2_) * v.z * v.z));
}

Lobe::Sent Lobe::integrate(double nv, int rings, int sectors) const {
  // Over the slopes seen from v: the integrand is what the density leaves, G2 / G1. The disc's two halves in t1 are alike.
  const Vec v{std::sqrt(std::max(0.0, 1 - nv * nv)), 0, nv};
  const Seen seen(v, along_, alpha_);
  const double from = std::sqrt(nv * nv * (1 - a2_) + a2_);
  Sent out;
  over_disc(rings, sectors, -kPi / 2, kPi / 2, [&](double t1, double t2, double weight) {
    const Vec h = seen(t1, t2);
    const double vh = dot(v, h), lz = 2 * vh * h.z - nv;
    if (!(lz > 0)) return;
    const double g = lz * (nv + from) / (lz * from + nv * std::sqrt(lz * lz * (1 - a2_) + a2_)), e = 1 - vh, e2 = e * e;
    out.all += weight * g, out.edge += weight * g * e2 * e2 * e;
  });
  return out;
}

Lobe::Sent Lobe::integrate(const Vec& towards, double nv, int rings, int sectors) const {
  const double flat = std::hypot(towards.x, towards.y), side = std::sqrt(std::max(0.0, 1 - nv * nv));
  const Vec v = flat > 0 ? Vec{towards.x / flat * side, towards.y / flat * side, nv} : Vec{side, 0, nv};
  const Seen seen(v, along_, alpha_);
  const double from = root(v, nv, along_, alpha_);
  Sent out;
  over_disc(rings, sectors, 0, 2 * kPi, [&](double t1, double t2, double weight) {
    const Vec h = seen(t1, t2);
    const double vh = dot(v, h);
    const Vec l = h * (2 * vh) - v;
    if (!(l.z > 0)) return;
    const double g = l.z * (nv + from) / (l.z * from + nv * root(l, l.z, along_, alpha_)), e = 1 - vh, e2 = e * e;
    out.all += weight * g, out.edge += weight * g * e2 * e2 * e;
  });
  return out;
}

namespace {
/// The cubic through four of `n` places even over 0 to n - 1, at x: the first of them, and their weights.
struct Cubic {
  std::ptrdiff_t first;
  double w[4];
  Cubic(double x, std::size_t n) : first(n == 1 ? 0 : std::clamp<std::ptrdiff_t>(std::ptrdiff_t(x) - 1, 0, std::ptrdiff_t(n) - 4)) {
    const double t = n == 1 ? 0 : x - double(first);
    w[0] = -(t - 1) * (t - 2) * (t - 3) / 6, w[1] = t * (t - 2) * (t - 3) / 2, w[2] = -t * (t - 1) * (t - 3) / 2, w[3] = t * (t - 1) * (t - 2) / 6;
  }
  template <class F>
  Lobe::Sent operator()(F&& at) const {
    Lobe::Sent out;
    for (int k = 0; k < 4; ++k) {
      if (w[k] == 0) continue;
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

Lobe::Sent Lobe::sent(const Vec& v, double nv) const {
  if (drawn_) return drawn_->sent(roughness_, anisotropy_, v, nv);
  return among_ || !table_.empty() ? sent(nv) : integrate(v, nv, 128, 256);
}

namespace {
// Evenly over the cube root of the slant, since a lobe is as narrow as 0.002; and from side to side by the logarithm of the
// width that the lobe has towards the viewer, over that of its narrow side: the share x^2 of the squared sides that lie
// along the drawing out gives log(1 + k x^2) / log(1 + k).
double slant_at(double x) { return kLeastFacing + (1 - kLeastFacing) * x * x * x; }
double wider(double roughness, double anisotropy) {
  const double a = std::max(roughness * roughness, 0.002), ratio = 1 + (1 - a) / a * anisotropy * anisotropy;
  return std::max(ratio * ratio - 1, 1e-9);
}
std::vector<double> squares(int n, double from) {
  std::vector<double> out;
  for (int k = 0; k < n; ++k) out.push_back(from + (1 - from) * std::pow(double(k) / (n - 1), 2));
  return out;
}
}  // namespace

DrawnOut::DrawnOut(int threads) : DrawnOut(squares(33, kNarrowest), squares(21, 0), 49, 17, 64, 128, threads) {}

DrawnOut::DrawnOut(std::vector<double> roughness, std::vector<double> anisotropy, int slants, int sides, int rings, int sectors, int threads)
    : widths_(roughness.size()), shares_(anisotropy.size()), slants_(std::size_t(slants)), sides_(std::size_t(sides)), at_(widths_ * shares_ * slants_ * sides_) {
  std::atomic<std::size_t> next = 0;
  std::vector<std::jthread> pool;
  for (int i = 0; i < std::max(1, threads); ++i)
    pool.emplace_back([&] {
      for (std::size_t row; (row = next++) < widths_ * shares_ * slants_;) {
        const double r = roughness[row / slants_ / shares_], a = anisotropy[row / slants_ % shares_], nv = slant_at(double(row % slants_) / double(slants_ - 1));
        const Lobe lobe = Lobe::drawn(r, a);
        const double k = wider(r, a);
        for (std::size_t j = 0; j < sides_; ++j) {
          const double c2 = std::clamp(std::expm1(double(j) / double(sides_ - 1) * std::log1p(k)) / k, 0.0, 1.0);
          at_[row * sides_ + j] = lobe.integrate({std::sqrt(c2), std::sqrt(1 - c2), 0}, nv, rings, sectors);
        }
      }
    });
}

Lobe::Sent DrawnOut::sent(double roughness, double anisotropy, const Vec& v, double nv) const {
  const double flat = v.x * v.x + v.y * v.y, c2 = flat > 0 ? v.x * v.x / flat : 1, k = wider(roughness, anisotropy);
  const Cubic r(std::sqrt(std::clamp((roughness - kNarrowest) / (1 - kNarrowest), 0.0, 1.0)) * double(widths_ - 1), widths_);
  const Cubic a(std::sqrt(std::clamp(anisotropy, 0.0, 1.0)) * double(shares_ - 1), shares_);
  const Cubic slant(std::cbrt(std::clamp((nv - kLeastFacing) / (1 - kLeastFacing), 0.0, 1.0)) * double(slants_ - 1), slants_);
  const Cubic side(std::log1p(k * c2) / std::log1p(k) * double(sides_ - 1), sides_);
  return r([&](std::size_t i) {
    return a([&](std::size_t j) {
      return slant([&](std::size_t m) { return side([&](std::size_t n) { return at_[((i * shares_ + j) * slants_ + m) * sides_ + n]; }); });
    });
  });
}

Cloth::Cloth(double roughness, const Vec& v) {
  const double r = std::clamp(roughness, 0.01, 1.0), x = std::clamp(v.z, 0.0, 1.0);
  const double s = r * (0.0206607 + 1.58491 * r) / (0.0379424 + r * (1.32227 + r));
  const double m = r * (-0.193854 + r * (-1.14885 + r * (1.7932 - 0.95943 * r * r))) / (0.046391 + r);
  const double o = r * (0.000654023 + r * (-0.0207818 + 0.119681 * r)) / (1.26264 + r * (-1.92021 + r));
  sent_ = std::clamp(std::exp(-0.5 * ((x - m) / s) * ((x - m) / s)) / (s * std::sqrt(2 * kPi)) + o, 0.0, 1.0);
  a_ = r * (2.58126 * x + 0.813703 * r) / (1 + 0.310327 * x * x + 2.60994 * x * r);
  b_ = std::sqrt(1 - x) * (r - 1) * r * r * r / (0.0000254053 + 1.71228 * x - 1.71506 * x * r + 1.34174 * r * r);
  const double flat = std::hypot(v.x, v.y);
  x_ = flat > 0 ? v.x / flat : 1, y_ = flat > 0 ? v.y / flat : 0;
}

double Cloth::density(const Vec& l) const {
  if (!(l.z > 0)) return 0;
  const double wx = l.x * x_ + l.y * y_, wy = l.y * x_ - l.x * y_;
  const Vec u{a_ * wx + b_ * l.z, a_ * wy, l.z};
  const double much = a_ / dot(u, u);
  return u.z / kPi * much * much;
}

Vec Cloth::direction(Pair p) const {
  const double r = std::sqrt(p.a), turn = 2 * kPi * p.b;
  const Vec u{r * std::cos(turn), r * std::sin(turn), std::sqrt(1 - p.a)};
  const Vec w = unit({(u.x - b_ * u.z) / a_, u.y / a_, u.z});
  return {w.x * x_ - w.y * y_, w.x * y_ + w.y * x_, w.z};
}

double bessel_i0e(double x) {
  if (x < 18) {
    double sum = 1, term = 1;
    for (int k = 1; term > sum * 1e-17; ++k) term *= x * x / (4.0 * k * k), sum += term;
    return sum * std::exp(-x);
  }
  // Hankel's series far out: its terms fall until about the 2x-th.
  double sum = 1, term = 1;
  for (int k = 1; k < 32 && term > 1e-17; ++k) term *= (2.0 * k - 1) * (2.0 * k - 1) / (8 * x * k), sum += term;
  return sum / std::sqrt(2 * kPi * x);
}

namespace {
double logistic(double x, double s) {
  const double e = std::exp(-std::fabs(x) / s);
  return e / (s * (1 + e) * (1 + e));
}
double logistic_below(double x, double s) { return 1 / (1 + std::exp(-x / s)); }
/// Of light that meets glass of index `eta` from the air, at an angle of cosine `cos`, what is thrown back.
double fresnel(double cos, double eta) {
  const double c = std::clamp(cos, 0.0, 1.0), t = std::sqrt(1 - (1 - c * c) / (eta * eta));
  const double a = (eta * c - t) / (eta * c + t), b = (c - eta * t) / (c + eta * t);
  return (a * a + b * b) / 2;
}
}  // namespace

Hair::Hair(const Made& made, const Vec& v) {
  constexpr double kIndex = 1.55;
  const double b = std::clamp(made.roughness, kNarrowest, 1.0), b2 = b * b;
  const double least = 0.726 * b + 0.812 * b2 + 3.7 * std::pow(b, 20);
  wide_[0] = least * least, wide_[1] = 0.25 * wide_[0], wide_[2] = wide_[3] = 4 * wide_[0];
  round_ = std::sqrt(kPi / 8) * (0.265 * b + 1.194 * b2 + 5.372 * std::pow(b, 22));
  trim_ = logistic_below(kPi, round_) - logistic_below(-kPi, round_);

  const double sin_o = std::clamp(v.x, -1.0, 1.0), cos_o = std::hypot(v.y, v.z);
  const double h = cos_o > 0 ? std::clamp(-v.y / cos_o, -1.0, 1.0) : 0;  // n · (e × t)
  const double lean[4] = {-2 * made.tilt, made.tilt, 4 * made.tilt, 0};
  for (int p = 0; p < 4; ++p) {
    sin_[p] = sin_o * std::cos(lean[p]) + cos_o * std::sin(lean[p]);
    cos_[p] = std::fabs(cos_o * std::cos(lean[p]) - sin_o * std::sin(lean[p]));
  }
  const double sin_t = sin_o / kIndex, cos_t = std::sqrt(1 - sin_t * sin_t);
  const double sin_gt = h * cos_o / std::sqrt(kIndex * kIndex - sin_o * sin_o), cos_gt = std::sqrt(1 - sin_gt * sin_gt);
  const double gamma_o = std::asin(h), gamma_t = std::asin(sin_gt), phi = cos_o > 0 ? std::atan2(v.z, v.y) : 0;
  for (int p = 0; p < 3; ++p) from_[p] = phi + 2 * p * gamma_t - 2 * gamma_o + p * kPi;

  // What a channel loses on one way through, and what is thrown back where it goes in, and at each wall within.
  const double q = 5.969 + b * (-0.215 + b * (2.532 + b * (-10.73 + b * (5.574 + b * 0.245))));
  const double back = std::min(std::max(made.specular, 0.0) * fresnel(cos_o * std::sqrt(1 - h * h), kIndex), 1.0);
  const auto pass = [&](double c) {
    const double root = std::log(std::clamp(c, 0.001, 1.0)) / q;
    return std::exp(-root * root * 2 * cos_gt / cos_t);
  };
  const Vec t{pass(made.color.x), pass(made.color.y), pass(made.color.z)};
  shares_[0] = Vec{1, 1, 1} * back, shares_[1] = t * ((1 - back) * (1 - back)), shares_[2] = shares_[1] * t * back;
  const auto rest = [&](double second, double through) { return through * back < 1 ? second * back * through / (1 - through * back) : 0; };
  shares_[3] = {rest(shares_[2].x, t.x), rest(shares_[2].y, t.y), rest(shares_[2].z, t.z)};
  for (int p = 0; p < 4; ++p) chance_[p] = (shares_[p].x + shares_[p].y + shares_[p].z) / 3;
}

double Hair::along(int p, const Vec& l) const {
  // e^(-sin sin / v) I0(cos cos / v) / (2 v sinh(1 / v)), its large powers taken together.
  const double cos_i = std::hypot(l.y, l.z), v = wide_[p], a = cos_i * cos_[p] / v;
  return std::exp(a - (l.x * sin_[p] + 1) / v) * bessel_i0e(a) / (v * -std::expm1(-2 / v));
}

double Hair::about(int p, const Vec& l) const {
  if (p == 3) return 1 / (2 * kPi);
  return logistic(std::remainder(std::atan2(l.z, l.y) - from_[p], 2 * kPi), round_) / trim_;
}

Vec Hair::inside(const Vec& l) const { return shares_[1] * (along(1, l) * about(1, l)) + shares_[2] * (along(2, l) * about(2, l)) + shares_[3] * (along(3, l) * about(3, l)); }

double Hair::density_inside(const Vec& l) const {
  const double all = inside_share();
  if (!(all > 0)) return 0;
  double out = 0;
  for (int p = 1; p < 4; ++p)
    if (chance_[p] > 0) out += chance_[p] * along(p, l) * about(p, l);
  return out / all;
}

Vec Hair::toward_inside(Pair p) const {
  double u = p.a * inside_share();
  int k = 1;
  for (; k < 3 && u >= chance_[k]; ++k) u -= chance_[k];
  return toward(k, {chance_[k] > 0 ? std::clamp(u / chance_[k], 1e-15, 1 - 1e-15) : 0.5, p.b});
}

Vec Hair::toward(int p, Pair pair) const {
  // Three numbers are asked for: the last is a hash of the two.
  const double third = (double(mix(std::bit_cast<std::uint64_t>(pair.a) ^ mix(std::bit_cast<std::uint64_t>(pair.b))) >> 12) + 0.5) * 0x1p-52;
  const double v = wide_[p], cos = std::clamp(1 + v * std::log(pair.b + (1 - pair.b) * std::exp(-2 / v)), -1.0, 1.0), sin = std::sqrt(1 - cos * cos);
  const double sin_i = std::clamp(-cos * sin_[p] + sin * std::cos(2 * kPi * third) * cos_[p], -1.0, 1.0), cos_i = std::sqrt(1 - sin_i * sin_i);
  double turn = 2 * kPi * pair.a;
  if (p < 3) {
    const double low = logistic_below(-kPi, round_), u = low + pair.a * trim_;
    turn = from_[p] + std::clamp(-round_ * std::log(1 / u - 1), -kPi, kPi);
  }
  return {sin_i, cos_i * std::cos(turn), cos_i * std::sin(turn)};
}

}  // namespace palladion::reference::scene
