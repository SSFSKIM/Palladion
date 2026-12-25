#pragma once

/// What stands over a drawing for a caster to lie on (package.fbs FormPaint.ground, FormCaster.lies).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// A Form, for how high it stands. It is near enough for what lies on it: the pieces are not melted into one another, and between the
/// cells of a picture it is straight.
struct Ground {
  std::uint32_t form = 0;
  std::shared_ptr<const std::vector<EvaluatedPaint::FormPiece>> pieces;
  std::vector<const schema::ImageData*> heights;  // of each that is a picture

  /// How high it stands at `p`, whose place under the pictures is `rest`; 0 where it is lower or none.
  double height(std::span<const double> marks, const std::array<double, 2>& p, const std::optional<std::array<double, 2>>& rest) const {
    double h = 0;
    for (std::size_t k = 0; k < pieces->size(); ++k) {
      const EvaluatedPaint::FormPiece& q = (*pieces)[k];
      if (!q.there(marks)) continue;
      const double *a = marks.data() + 4 * std::size_t(q.from), *b = marks.data() + 4 * std::size_t(q.to);
      const double x = p[0] - a[0], y = p[1] - a[1];
      if (q.shape == schema::FormShape::Picture) {
        if (rest) h = std::max(h, a[2] + q.low + (q.high - q.low) * number(q, *heights[k], *rest));
      } else if (q.shape == schema::FormShape::Swell) {
        const double left = 1 - (x * x + y * y) / (a[3] * a[3]);
        if (left > 0) h += a[2] * left * left * left;
      } else {
        const double u = b[0] - a[0], v = b[1] - a[1], long_ = u * u + v * v, t = long_ > 0 ? std::clamp((x * u + y * v) / long_, 0., 1.) : 0;
        const double r = a[3] + t * (b[3] - a[3]), dx = x - t * u, dy = y - t * v, in = r * r - dx * dx - dy * dy;
        if (in > 0) h = std::max(h, a[2] + t * (b[2] - a[2]) + q.flat * std::sqrt(in));
      }
    }
    return std::isfinite(h) ? std::max(h, 0.) : 0;
  }

 private:
  /// The picture's number at a place of the form's space, 0 to 1, level past its edges.
  static double number(const EvaluatedPaint::FormPiece& q, const schema::ImageData& image, const std::array<double, 2>& p) {
    const auto& m = q.place;
    const double det = m[0] * m[3] - m[1] * m[2], x = p[0] - m[4], y = p[1] - m[5];
    const std::array<std::uint32_t, 2> size{image.width(), image.height()};
    const std::array<double, 2> in{(m[3] * x - m[2] * y) / (det * q.width), 1 - (m[0] * y - m[1] * x) / (det * q.height)};
    std::array<std::uint32_t, 2> cell{};
    std::array<double, 2> part{};
    for (std::size_t i = 0; i < 2; ++i) {
      const double at = std::clamp(in[i] * size[i] - .5, 0., double(size[i] - 1));
      cell[i] = std::min(std::uint32_t(at), size[i] - 2), part[i] = at - cell[i];
    }
    const auto of = [&](std::uint32_t i, std::uint32_t j) { return image.numbers()->Get((std::size_t(cell[1] + j) * size[0] + cell[0] + i) * image.channels() + q.channel) / 65535.; };
    return std::lerp(std::lerp(of(0, 0), of(1, 0), part[0]), std::lerp(of(0, 1), of(1, 1), part[0]), part[1]);
  }
};

/// Where the place `p` of a drawing lies at rest, whose net has its corners `now`: in the later of two triangles that lie over one
/// another (resources.fbs RestPlaces). Nullopt past all of them.
inline std::optional<std::array<double, 2>> at_rest(const schema::RestPlaces& net, std::span<const double> now, const std::array<double, 2>& p) {
  const auto& of = *net.triangles();
  const auto& rest = *net.places();
  for (flatbuffers::uoffset_t k = of.size(); k >= 3; k -= 3) {
    const std::array<std::uint32_t, 3> c{of.Get(k - 3), of.Get(k - 2), of.Get(k - 1)};
    std::array<double, 3> x{}, y{};
    for (std::size_t i = 0; i < 3; ++i) x[i] = now[2 * std::size_t(c[i])] - p[0], y[i] = now[2 * std::size_t(c[i]) + 1] - p[1];
    if ((x[0] > 0 && x[1] > 0 && x[2] > 0) || (x[0] < 0 && x[1] < 0 && x[2] < 0) || (y[0] > 0 && y[1] > 0 && y[2] > 0) || (y[0] < 0 && y[1] < 0 && y[2] < 0)) continue;
    const std::array<double, 3> share{x[1] * y[2] - y[1] * x[2], x[2] * y[0] - y[2] * x[0], x[0] * y[1] - y[0] * x[1]};
    const double all = share[0] + share[1] + share[2];
    if (!(all != 0) || !std::isfinite(all) || !std::ranges::all_of(share, [&](double v) { return v / all >= 0; })) continue;
    std::array<double, 2> out{};
    for (std::size_t i = 0; i < 3; ++i)
      for (std::size_t a = 0; a < 2; ++a) out[a] += share[i] / all * rest.Get(2 * c[i] + flatbuffers::uoffset_t(a));
    return out;
  }
  return std::nullopt;
}

/// Lifts the marks of a caster's capsules (x, y, z, r) onto what is `under` a place of theirs, in lengths of which one of their own is
/// `scale`. A capsule is as stiff as a rod: where the ground stands over the line between its two ends, both go up.
template <class Under>
void lift(std::span<const EvaluatedPaint::FormPiece> pieces, std::vector<double>& marks, double scale, Under&& under) {
  const std::size_t count = marks.size() / 4;
  constexpr double kNone = std::numeric_limits<double>::quiet_NaN();
  std::vector<double> ground(count, kNone), up(count, kNone);
  const auto at = [&](std::size_t m) { return std::isnan(ground[m]) ? ground[m] = under(marks[4 * m], marks[4 * m + 1]) : ground[m]; };
  for (const EvaluatedPaint::FormPiece& q : pieces) {
    if (q.shape != schema::FormShape::Capsule || !q.there(marks)) continue;
    const double from = at(q.from), to = at(q.to);
    double more = 0;
    if (q.from != q.to)
      for (const double t : {.25, .5, .75})
        more = std::max(more, under(std::lerp(marks[4 * std::size_t(q.from)], marks[4 * std::size_t(q.to)], t), std::lerp(marks[4 * std::size_t(q.from) + 1], marks[4 * std::size_t(q.to) + 1], t)) -
                                  std::lerp(from, to, t));
    for (const auto& [m, h] : {std::pair(q.from, from), std::pair(q.to, to)}) up[m] = std::isnan(up[m]) ? h + more : std::max(up[m], h + more);
  }
  for (std::size_t m = 0; m < count; ++m)
    if (!std::isnan(up[m])) marks[4 * m + 2] += up[m] / scale;
}

}  // namespace palladion::eval
