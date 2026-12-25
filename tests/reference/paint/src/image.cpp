#include "image.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <tuple>

namespace palladion::reference::image {
namespace {

// The image's pixel in place `k` of a row of n, past its ends as the image goes on.
std::size_t wrapped(double k, double n, Paint::Spread spread) {
  if (spread == Paint::Spread::Pad) return std::size_t(std::clamp(k, 0.0, n - 1));
  if (spread == Paint::Spread::Repeat) return std::size_t(k - n * std::floor(k / n));
  k -= 2 * n * std::floor(k / (2 * n));
  return std::size_t(k < n ? k : 2 * n - 1 - k);
}
// Catmull and Rom's cubic: the weights of the pixels -1, 0, 1 and 2 at t between 0 and 1.
std::array<double, 4> cubic(double t) {
  return {((-0.5 * t + 1) * t - 0.5) * t, (1.5 * t - 2.5) * t * t + 1, ((-1.5 * t + 2) * t + 0.5) * t, (0.5 * t - 0.5) * t * t};
}

}  // namespace

Reader::Reader(const Pixels& image, const std::array<Paint::Spread, 2>& wrap, bool pixelated, const std::array<double, 6>& m)
    : image_(image), wrap_u_(wrap[0]), wrap_v_(wrap[1]), pixelated_(pixelated) {
  // How wide the frame's pixel, as a circle of width 1, is here along the rows and along the columns, less a pixel's own.
  side_ = {std::sqrt(std::max(0.0, m[0] * m[0] + m[2] * m[2] - 1)), std::sqrt(std::max(0.0, m[1] * m[1] + m[3] * m[3] - 1))};
}

Rgba Reader::at(P2 p) const {
  const double width = image_.width, height = image_.height;
  const auto row = [&](double y) { return &image_.rgba[4 * wrapped(y, height, wrap_v_) * std::size_t(image_.width)]; };
  constexpr double part = 1.0 / (255 * 255);
  if (pixelated_) {
    const std::uint8_t* c = row(std::floor(p.y)) + 4 * wrapped(std::floor(p.x), width, wrap_u_);
    return {part * c[0] * c[3], part * c[1] * c[3], part * c[2] * c[3], c[3] / 255.0};
  }
  const double x = std::floor(p.x - 0.5), y = std::floor(p.y - 0.5);
  const auto wx = cubic(p.x - 0.5 - x), wy = cubic(p.y - 0.5 - y);
  std::array<std::size_t, 4> column;
  for (std::size_t i = 0; i < 4; ++i)
    column[i] = 4 * (x >= 1 && x < width - 2 ? std::size_t(x) + i - 1 : wrapped(x + double(i) - 1, width, wrap_u_));
  Rgba s;
  for (std::size_t j = 0; j < 4; ++j) {
    const std::uint8_t* line = row(y + double(j) - 1);
    for (std::size_t i = 0; i < 4; ++i) {
      const std::uint8_t* c = line + column[i];
      const double w = wx[i] * wy[j] * c[3];
      s = {s.r + w * c[0], s.g + w * c[1], s.b + w * c[2], s.a + w};
    }
  }
  s.a = std::clamp(s.a / 255, 0.0, 1.0);
  return {std::clamp(part * s.r, 0.0, s.a), std::clamp(part * s.g, 0.0, s.a), std::clamp(part * s.b, 0.0, s.a), s.a};
}

bool Reader::known() const { return std::max(side_.x, side_.y) <= 200; }

Rgba Reader::of_pixel(P2 p, int level) const {
  if (!known()) return at(p);
  // Two points, Gauss's, in each part of a quarter of a pixel's length at most, and twice the parts at each further
  // level: fewer can agree on a colour that is held to 1 between them and not beside them.
  const auto parts = [&](double side) { return 4 * int(std::ceil(side)) << level; };
  const int n = parts(side_.x), m = parts(side_.y);
  const auto place = [](int k, int of) {  // the k-th of 2 `of` points, from -0.5 to 0.5
    return of == 0 ? 0.0 : (k / 2 + 0.5 + (k % 2 == 0 ? -0.5 : 0.5) / std::sqrt(3.0)) / of - 0.5;
  };
  const int across = std::max(1, 2 * n), down = std::max(1, 2 * m);
  Rgba s;
  for (int j = 0; j < down; ++j)
    for (int i = 0; i < across; ++i) {
      const Rgba c = at({p.x + place(i, n) * side_.x, p.y + place(j, m) * side_.y});
      s = {s.r + c.r, s.g + c.g, s.b + c.b, s.a + c.a};
    }
  const double w = 1.0 / (double(across) * down);
  return {w * s.r, w * s.g, w * s.b, w * s.a};
}

Light::Light(std::shared_ptr<const Pixels> image, const std::array<Paint::Spread, 2>& wrap) : image_(std::move(image)), wrap_(wrap) {
  const std::vector<std::uint8_t>& c = image_->rgba;
  grey_.reserve(c.size() / 4);
  for (std::size_t k = 0; k < c.size(); k += 4) {
    if (c[k] != c[k + 1] || c[k] != c[k + 2] || c[k + 3] != 255) {
      grey_.clear();
      return;
    }
    grey_.push_back(c[k] / 255.0);
  }
}
std::shared_ptr<const Light> Light::of(const std::shared_ptr<const Pixels>& image, const std::array<Paint::Spread, 2>& wrap) {
  static std::mutex mutex;
  static std::map<std::tuple<const Pixels*, Paint::Spread, Paint::Spread>, std::weak_ptr<const Light>> known;  // each holds its image
  std::scoped_lock lock(mutex);
  std::erase_if(known, [](const auto& k) { return k.second.expired(); });
  auto& at = known[{image.get(), wrap[0], wrap[1]}];
  auto light = at.lock();
  if (!light) at = light = std::shared_ptr<const Light>(new Light(image, wrap));
  return light;
}
double Light::at(P2 p) const {
  if (grey_.empty()) {
    const Rgba c = Reader(*image_, wrap_, false, {1, 0, 0, 1, 0, 0}).at(p);
    return (c.r + c.g + c.b) / 3;
  }
  const double width = image_->width, height = image_->height, x = std::floor(p.x - 0.5), y = std::floor(p.y - 0.5);
  const auto wx = cubic(p.x - 0.5 - x), wy = cubic(p.y - 0.5 - y);
  std::array<std::size_t, 4> column, row;
  for (std::size_t k = 0; k < 4; ++k) {
    column[k] = x >= 1 && x < width - 2 ? std::size_t(x) + k - 1 : wrapped(x + double(k) - 1, width, wrap_[0]);
    row[k] = y >= 1 && y < height - 2 ? std::size_t(y) + k - 1 : wrapped(y + double(k) - 1, height, wrap_[1]);
  }
  double sum = 0;
  for (std::size_t j = 0; j < 4; ++j) {
    const double* line = &grey_[row[j] * std::size_t(image_->width)];
    sum += wy[j] * (wx[0] * line[column[0]] + wx[1] * line[column[1]] + wx[2] * line[column[2]] + wx[3] * line[column[3]]);
  }
  return std::clamp(sum, 0.0, 1.0);
}

}  // namespace palladion::reference::image
