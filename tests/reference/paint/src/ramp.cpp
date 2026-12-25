#include "ramp.h"

#include <algorithm>
#include <cmath>

namespace palladion::reference::mix {
namespace {

double decode(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
double encode(double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }
// Björn Ottosson's OKLab, from linear sRGB.
std::array<double, 3> to_oklab(std::array<double, 3> c) {
  const double l = std::cbrt(0.4122214708 * c[0] + 0.5363325363 * c[1] + 0.0514459929 * c[2]);
  const double m = std::cbrt(0.2119034982 * c[0] + 0.6806995451 * c[1] + 0.1073969566 * c[2]);
  const double s = std::cbrt(0.0883024619 * c[0] + 0.2817188376 * c[1] + 0.6299787005 * c[2]);
  return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
          1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
          0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}
std::array<double, 3> from_oklab(std::array<double, 3> c) {
  const double l = c[0] + 0.3963377774 * c[1] + 0.2158037573 * c[2];
  const double m = c[0] - 0.1055613458 * c[1] - 0.0638541728 * c[2];
  const double s = c[0] - 0.0894841775 * c[1] - 1.2914855480 * c[2];
  const double l3 = l * l * l, m3 = m * m * m, s3 = s * s * s;
  return {4.0767416621 * l3 - 3.3077115913 * m3 + 0.2309699292 * s3,
          -1.2684380046 * l3 + 2.6097574011 * m3 - 0.3413193965 * s3,
          -0.0041960863 * l3 - 0.7034186147 * m3 + 1.7076147010 * s3};
}

}  // namespace

Ramp::Ramp(const std::vector<Paint::Stop>& stops, Paint::Space space, bool premultiplied) : space_(space), premultiplied_(premultiplied) {
  for (const Paint::Stop& s : stops) {
    std::array<double, 3> c{held(s.color[0]), held(s.color[1]), held(s.color[2])};
    const double alpha = held(s.color[3]);
    if (space != Paint::Space::Encoded)
      for (double& v : c) v = decode(v);
    if (space == Paint::Space::OkLab) c = to_oklab(c);
    const double k = premultiplied ? alpha : 1;
    mixed_.push_back({c[0] * k, c[1] * k, c[2] * k, alpha});
    places_.push_back(s.place);
  }
}

Ramp::Color Ramp::at(double t) const {
  if (t < places_.front()) return color(mixed_.front());
  // The last stop at or before t.
  const std::size_t i = std::size_t(std::upper_bound(places_.begin(), places_.end(), t) - places_.begin()) - 1;
  return i + 1 == places_.size() ? color(mixed_.back()) : between(i, (t - places_[i]) / (places_[i + 1] - places_[i]));
}

Ramp::Color Ramp::between(std::size_t i, double f) const {
  std::array<double, 4> c;
  for (std::size_t q = 0; q < 4; ++q) c[q] = (1 - f) * mixed_[i][q] + f * mixed_[i + 1][q];
  return color(c);
}

Ramp::Color Ramp::color(std::array<double, 4> c) const {
  const double alpha = held(c[3]);
  if (alpha <= 0) return {};
  std::array<double, 3> v{c[0], c[1], c[2]};
  if (premultiplied_)
    for (double& w : v) w /= c[3];
  if (space_ == Paint::Space::OkLab) v = from_oklab(v);
  for (double& w : v) w = held(w);
  if (space_ != Paint::Space::Encoded)
    for (double& w : v) w = encode(w);
  return {v, alpha};
}

}  // namespace palladion::reference::mix
