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

/// Where places of a drawing lie at rest, whose net has its corners `now` (package.fbs RestMesh).
class AtRestInForm {
 public:
  AtRestInForm(const schema::RestPlaces& net, std::span<const double> now) : of_(*net.triangles()), rest_(*net.places()), now_(now) {
    const std::uint32_t count = of_.size() / 3;
    std::array<double, 2> low{INFINITY, INFINITY}, high{-INFINITY, -INFINITY};
    for (std::size_t k = 0; k + 1 < now.size(); k += 2)
      for (std::size_t a = 0; a < 2; ++a)
        if (std::isfinite(now[k + a])) low[a] = std::min(low[a], now[k + a]), high[a] = std::max(high[a], now[k + a]);
    if (!(low[0] <= high[0] && low[1] <= high[1])) return;
    side_ = std::clamp(int(std::sqrt(count / 2.)), 1, 64);
    for (std::size_t a = 0; a < 2; ++a) from_[a] = low[a], per_[a] = high[a] > low[a] ? side_ / (high[a] - low[a]) : 0;
    first_.assign(std::size_t(side_) * std::size_t(side_) + 1, 0);
    std::vector<std::array<std::uint8_t, 4>> over(count);  // the cells that each lies over; none where a corner of it is nowhere
    for (std::uint32_t k = 0; k < count; ++k) {
      const double *p = now.data() + 2 * std::size_t(of_.Get(3 * k)), *q = now.data() + 2 * std::size_t(of_.Get(3 * k + 1)), *r = now.data() + 2 * std::size_t(of_.Get(3 * k + 2));
      if (!std::isfinite((p[0] - p[0]) + (p[1] - p[1]) + (q[0] - q[0]) + (q[1] - q[1]) + (r[0] - r[0]) + (r[1] - r[1]))) {
        over[k] = {1, 0, 1, 0};
        continue;
      }
      over[k] = {std::uint8_t(cell(0, std::min({p[0], q[0], r[0]}))), std::uint8_t(cell(0, std::max({p[0], q[0], r[0]}))),
                 std::uint8_t(cell(1, std::min({p[1], q[1], r[1]}))), std::uint8_t(cell(1, std::max({p[1], q[1], r[1]})))};
      each_cell(over[k], [&](std::size_t c) { ++first_[c + 1]; });
    }
    for (std::size_t c = 1; c < first_.size(); ++c) first_[c] += first_[c - 1];
    in_.resize(first_.back());
    std::vector<std::uint32_t> put(first_);
    for (std::uint32_t k = 0; k < count; ++k) each_cell(over[k], [&](std::size_t c) { in_[put[c]++] = k; });  // in the net's order
  }

  /// In the later of two triangles that lie over one another (resources.fbs RestPlaces); nullopt past all of them.
  std::optional<std::array<double, 2>> operator()(const std::array<double, 2>& p) const {
    if (in_.empty()) return std::nullopt;
    const std::size_t c = std::size_t(cell(1, p[1])) * std::size_t(side_) + std::size_t(cell(0, p[0]));
    for (std::uint32_t at = first_[c + 1]; at-- > first_[c];) {
      std::array<double, 3> x{}, y{};
      std::array<std::uint32_t, 3> corner{};
      for (std::uint32_t i = 0; i < 3; ++i) corner[i] = of_.Get(3 * in_[at] + i), x[i] = now_[2 * std::size_t(corner[i])] - p[0], y[i] = now_[2 * std::size_t(corner[i]) + 1] - p[1];
      const std::array<double, 3> share{x[1] * y[2] - y[1] * x[2], x[2] * y[0] - y[2] * x[0], x[0] * y[1] - y[0] * x[1]};
      const double all = share[0] + share[1] + share[2];
      if (!(all != 0) || !std::ranges::all_of(share, [&](double v) { return v / all >= 0; })) continue;
      std::array<double, 2> out{};
      for (std::uint32_t i = 0; i < 3; ++i)
        for (std::uint32_t a = 0; a < 2; ++a) out[a] += share[i] / all * rest_.Get(2 * corner[i] + a);
      return out;
    }
    return std::nullopt;
  }

 private:
  int cell(std::size_t axis, double v) const { return int(std::clamp((v - from_[axis]) * per_[axis], 0., side_ - 1.)); }
  template <class Use>
  void each_cell(const std::array<std::uint8_t, 4>& over, Use&& use) const {
    for (std::size_t y = over[2]; y <= over[3]; ++y)
      for (std::size_t x = over[0]; x <= over[1]; ++x) use(y * std::size_t(side_) + x);
  }

  const flatbuffers::Vector<std::uint32_t>& of_;
  const flatbuffers::Vector<float>& rest_;
  std::span<const double> now_;
  int side_ = 1;
  std::array<double, 2> from_{}, per_{};
  std::vector<std::uint32_t> first_, in_;  // of each cell, where its triangles begin among `in_`
};

/// What is known of the ground on a net whose corners now are `corners`, or on none: where its places lie at rest, and what was lifted onto
/// it. A coat is some twenty shapes on one net and of one ground, and an arm before it is the same to them all.
struct OnNet {
  /// The marks of a caster's form lifted onto a ground, both as they stood: `place` takes the one to the other, and `use` that to the
  /// user's own coordinates.
  struct Lifted {
    std::shared_ptr<const EvaluatedPath> of, onto;
    std::uint32_t form = 0, ground = 0;
    std::array<double, 6> place{}, use{};
    std::shared_ptr<const EvaluatedPath> marks;
    bool operator==(const Lifted& o) const { return of == o.of && onto == o.onto && form == o.form && ground == o.ground && place == o.place && use == o.use; }
  };
  std::shared_ptr<const EvaluatedPath> corners;
  std::optional<AtRestInForm> rest;
  std::vector<Lifted> lifted;
};

/// The same of one of the nets that this thread asked for last, which it keeps with their corners, so that no others come to have the
/// address of these.
inline OnNet& on_net(const schema::RestPlaces* net, const std::shared_ptr<const EvaluatedPath>& corners) {
  thread_local std::array<OnNet, 8> kept;
  thread_local std::size_t next = 0;
  for (OnNet& k : kept)
    if (k.corners == corners && k.rest.has_value() == (net != nullptr)) return k;
  OnNet& k = kept[next++ % kept.size()];
  k.rest.reset(), k.lifted.clear(), k.corners = corners;
  if (net) k.rest.emplace(*net, corners->points);
  return k;
}

/// Lifts the marks of a caster's capsules (x, y, z, r) onto what is `under` a place of theirs, in lengths of which one of their own is
/// `scale`: onto the highest there is within their radius, for a neck goes over the collar and not down to where the coat ends. A
/// capsule is as stiff as a rod: where the ground stands over the line between its two ends, both go up.
template <class Under>
void lift(std::span<const EvaluatedPaint::FormPiece> pieces, std::vector<double>& marks, double scale, Under&& under) {
  const std::size_t count = marks.size() / 4;
  constexpr double kNone = std::numeric_limits<double>::quiet_NaN();
  std::vector<double> ground(count, kNone), up(count, kNone);
  const auto within = [&](double x, double y, double r) {
    double h = under(x, y);
    constexpr double c = .7071067811865476;
    for (const auto& [u, v] : {std::pair(1., 0.), std::pair(c, c), std::pair(0., 1.), std::pair(-c, c), std::pair(-1., 0.), std::pair(-c, -c), std::pair(0., -1.), std::pair(c, -c)})
      h = std::max(h, under(x + r * u, y + r * v));
    return h;
  };
  const auto at = [&](std::size_t m) { return std::isnan(ground[m]) ? ground[m] = within(marks[4 * m], marks[4 * m + 1], marks[4 * m + 3]) : ground[m]; };
  for (const EvaluatedPaint::FormPiece& q : pieces) {
    if (q.shape != schema::FormShape::Capsule || !q.there(marks)) continue;
    const double from = at(q.from), to = at(q.to);
    double more = 0;
    if (q.from != q.to)
      for (const double t : {.25, .5, .75}) {
        const auto mid = [&](std::size_t k) { return std::lerp(marks[4 * std::size_t(q.from) + k], marks[4 * std::size_t(q.to) + k], t); };
        more = std::max(more, within(mid(0), mid(1), mid(3)) - std::lerp(from, to, t));
      }
    for (const auto& [m, h] : {std::pair(q.from, from), std::pair(q.to, to)}) up[m] = std::isnan(up[m]) ? h + more : std::max(up[m], h + more);
  }
  for (std::size_t m = 0; m < count; ++m)
    if (!std::isnan(up[m])) marks[4 * m + 2] += up[m] / scale;
}

}  // namespace palladion::eval
