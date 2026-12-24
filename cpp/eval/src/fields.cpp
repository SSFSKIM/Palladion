#include "palladion/eval/fields.h"

#include <algorithm>
#include <cmath>

namespace palladion::eval {

namespace S = schema;

namespace {
double between(double x, double y, double w) { return x + (y - x) * w; }
}  // namespace

GridField::GridField(const S::SampledField& f, const PackageResources& resources) : rows_(f, resources), flow_(f.flow()) {
  for (const S::FieldAxis* a : *f.axes()) axes_.push_back({a->count(), a->past(), a->first(), a->step()});
  for (const S::Column* c : *f.columns()) columns_.push_back({c->kind(), c->width(), c->rate()});
}

std::uint32_t GridField::Axis::within(double i) const {
  const double n = count;
  if (past == S::Spread::Pad) return std::uint32_t(std::clamp(i, 0.0, n - 1));
  const double round = past == S::Spread::Repeat ? n : std::max(2 * (n - 1), 1.0);
  double r = std::fmod(i, round);
  if (r < 0) r += round;
  return std::uint32_t(past == S::Spread::Repeat ? r : std::min(r, round - r));
}

GridField::Four GridField::mixed(std::uint32_t column, std::uint32_t k, const std::array<double, 3>& q) const {
  const Column& c = columns_[column];
  const auto load = [&](std::array<std::uint32_t, 3> at) {
    std::uint32_t row = 0;
    for (std::size_t a = axes_.size(); a-- > 0;) row = row * axes_[a].count + at[a];
    Four v{};
    rows_.value(column, row, {k, 0}, {v.data(), c.width});
    if (c.kind == S::ColumnKind::Light && c.width == 4)
      for (std::size_t j = 0; j < 3; ++j) v[j] *= v[3];
    return v;
  };
  std::array<std::uint32_t, 3> low{}, high{};
  Four way{};
  for (std::size_t a = 0; a < axes_.size(); ++a) {
    if (c.kind == S::ColumnKind::Whole) {
      low[a] = axes_[a].within(std::floor(q[a] + 0.5));
      continue;
    }
    const double at = std::floor(q[a]);
    way[a] = q[a] - at, low[a] = axes_[a].within(at), high[a] = axes_[a].within(at + 1);
  }
  if (c.kind == S::ColumnKind::Whole) return load(low);
  std::array<Four, 8> corner;
  const std::uint32_t corners = 1u << axes_.size();
  for (std::uint32_t n = 0; n < corners; ++n) corner[n] = load({n & 1 ? high[0] : low[0], n & 2 ? high[1] : low[1], n & 4 ? high[2] : low[2]});
  for (std::size_t a = 0; a < axes_.size(); ++a)
    for (std::uint32_t n = 0; n < corners >> (a + 1); ++n)
      for (std::size_t j = 0; j < 4; ++j) corner[n][j] = between(corner[2 * n][j], corner[2 * n + 1][j], way[a]);
  return corner[0];
}

void GridField::value(std::uint32_t column, std::span<const double> place, RowTable::Moment m, std::span<double> out) const {
  const Column& c = columns_[column];
  std::array<double, 3> q{};
  for (std::size_t a = 0; a < axes_.size(); ++a) {
    q[a] = (place[a] - axes_[a].first) / axes_[a].step;
    if (std::isnan(q[a])) return std::fill(out.begin(), out.end(), NAN);
    q[a] = std::clamp(q[a], -1e15, 1e15);  // still a whole number and its neighbour
  }
  Four v;
  if (!rows_.sampled(column) || m.share == 0 || c.kind == S::ColumnKind::Whole) {
    v = mixed(column, m.k, q);
  } else if (flow_ != 0xFFFFFFFFu) {
    const Four was = mixed(flow_, m.k, q), is = mixed(flow_, m.k + 1, q);
    std::array<double, 3> x = q, y = q;
    for (std::size_t a = 0; a < axes_.size(); ++a) {
      x[a] -= was[a] * m.share * rows_.seconds() / axes_[a].step;
      y[a] += is[a] * (1 - m.share) * rows_.seconds() / axes_[a].step;
    }
    v = mixed(column, m.k, x);
    const Four to = mixed(column, m.k + 1, y);
    for (std::size_t j = 0; j < 4; ++j) v[j] = between(v[j], to[j], m.share);
  } else {
    v = mixed(column, m.k, q);
    const Four to = mixed(column, m.k + 1, q);
    const double w = m.share, h = rows_.seconds();
    if (c.rate == 0xFFFFFFFFu) {
      for (std::size_t j = 0; j < 4; ++j) v[j] = between(v[j], to[j], w);
    } else {
      const Four a = mixed(c.rate, m.k, q), b = mixed(c.rate, m.k + 1, q);
      for (std::size_t j = 0; j < 4; ++j) v[j] += (to[j] - v[j]) * (w * w * (3 - 2 * w)) + w * (1 - w) * h * (a[j] * (1 - w) - b[j] * w);
    }
  }
  if (c.kind == S::ColumnKind::Light && c.width == 4)
    for (std::size_t j = 0; j < 3; ++j) v[j] = v[3] != 0 ? v[j] / v[3] : 0;
  std::copy_n(v.data(), c.width, out.data());
}

}  // namespace palladion::eval
