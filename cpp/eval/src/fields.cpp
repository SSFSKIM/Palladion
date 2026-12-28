#include "palladion/eval/fields.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>

#include "field_rule.h"
#include "palladion/eval/time.h"

namespace palladion::eval {

namespace S = schema;

namespace {


/// A plain number.
struct Plain {
  double v;
  static Plain of(double x) { return {x}; }
};
Plain operator+(Plain a, Plain b) { return {a.v + b.v}; }
Plain operator+(Plain a, double b) { return {a.v + b}; }
Plain operator-(Plain a, Plain b) { return {a.v - b.v}; }
Plain operator-(Plain a, double b) { return {a.v - b}; }
Plain operator*(Plain a, Plain b) { return {a.v * b.v}; }
Plain operator*(Plain a, double b) { return {a.v * b}; }
Plain operator/(Plain a, double b) { return {a.v / b}; }
bool at_start(Plain a) { return a.v == 0; }
std::optional<double> cell(Plain a) { return std::floor(a.v); }
std::optional<Plain> over(Plain a, Plain b) { return Plain{b.v != 0 ? a.v / b.v : 0}; }

/// One with its tangents.
struct Sloped {
  double v = 0;
  std::array<double, kTangents> d{};
  static Sloped of(double x) { return {x, {}}; }
};
template <class F>
Sloped each(double v, F f) {
  Sloped r{v, {}};
  for (int i = 0; i < kTangents; ++i) r.d[std::size_t(i)] = f(std::size_t(i));
  return r;
}
Plain held(Plain a) { return {std::clamp(a.v, -kFar, kFar)}; }
Sloped held(const Sloped& a) { return {std::clamp(a.v, -kFar, kFar), a.d}; }
Sloped operator+(const Sloped& a, const Sloped& b) { return each(a.v + b.v, [&](auto i) { return a.d[i] + b.d[i]; }); }
Sloped operator+(const Sloped& a, double b) { return {a.v + b, a.d}; }
Sloped operator-(const Sloped& a, const Sloped& b) { return each(a.v - b.v, [&](auto i) { return a.d[i] - b.d[i]; }); }
Sloped operator-(const Sloped& a, double b) { return {a.v - b, a.d}; }
Sloped operator*(const Sloped& a, const Sloped& b) { return each(a.v * b.v, [&](auto i) { return a.d[i] * b.v + a.v * b.d[i]; }); }
Sloped operator*(const Sloped& a, double b) { return each(a.v * b, [&](auto i) { return a.d[i] == 0 || b == 0 ? 0 : a.d[i] * b; }); }
Sloped operator/(const Sloped& a, double b) { return each(a.v / b, [&](auto i) { return a.d[i] / b; }); }
bool at_start(const Sloped& a) { return a.v == 0; }
std::optional<double> cell(const Sloped& a) { return std::floor(a.v); }
std::optional<Sloped> over(const Sloped& a, const Sloped& b) {
  if (b.v == 0) return Sloped{};
  const double v = a.v / b.v;
  return each(v, [&](auto i) { return (a.d[i] - v * b.d[i]) / b.v; });
}

}  // namespace

GridField::GridField(const S::SampledField& f, const PackageResources& resources) : rows_(f, resources), flow_(f.flow()) {
  for (const S::FieldAxis* a : *f.axes()) axes_.push_back({a->count(), a->past(), a->first(), a->step()});
  for (const S::Column* c : *f.columns()) {
    Column& to = columns_.emplace_back(Column{c->kind(), c->between(), c->width(), c->rate(), {}, {}});
    if (c->source() == S::ColumnSource::Made) to.least.assign(c->least()->begin(), c->least()->end()), to.greatest.assign(c->greatest()->begin(), c->greatest()->end());
  }
}

std::shared_ptr<const GridField> grid_field(const S::SampledField& field, const PackageResources& resources) {
  if (!field_well_formed(field) || !field_data_problem(field, resources).empty()) return nullptr;
  return std::make_shared<const GridField>(field, resources);
}

std::uint32_t GridField::Axis::within(double i) const {
  const double n = count;
  if (past == S::Spread::Pad) return i >= 0 ? std::uint32_t(std::min(i, n - 1)) : 0;
  const double round = past == S::Spread::Repeat ? n : std::max(2 * (n - 1), 1.0);
  double r = std::fmod(i, round);
  if (!(std::fabs(r) >= 0)) return 0;  // no number: neither is what is mixed there
  if (r < 0) r += round;
  return std::uint32_t(past == S::Spread::Repeat ? r : std::min(r, round - r));
}

void GridField::corners(std::uint32_t column, std::uint32_t k, const std::array<double, 3>& low, std::span<Four, 8> out) const {
  const Column& c = columns_[column];
  if (made(column)) {
    std::ranges::fill(out, Four{NAN, NAN, NAN, NAN});
    return;
  }
  const RowTable::Numbers from = rows_.sample(column, k);
  std::array<std::array<std::uint32_t, 2>, 3> at{};
  for (std::size_t a = 0; a < axes_.size(); ++a) at[a] = {axes_[a].within(low[a]), axes_[a].within(low[a] + 1)};
  const bool times = c.kind == S::ColumnKind::Light && c.width == 4;
  for (std::uint32_t n = 0; n < 1u << axes_.size(); ++n) {
    const std::size_t first = std::size_t(row({at[0][n & 1], at[1][n >> 1 & 1], at[2][n >> 2 & 1]})) * c.width;
    Four v{};
    for (std::uint32_t j = 0; j < c.width; ++j) v[j] = from[first + j];
    if (times)
      for (std::size_t j = 0; j < 3; ++j) v[j] *= v[3];
    out[n] = v;
  }
}

void GridField::value(std::uint32_t column, std::span<const double> place, RowTable::Moment m, std::span<double> out) const {
  std::array<Plain, 3> q{};
  for (std::size_t a = 0; a < axes_.size(); ++a) {
    const double at = (place[a] - axes_[a].first) / axes_[a].step;
    if (std::isnan(at)) return std::fill(out.begin(), out.end(), NAN);
    q[a] = {std::clamp(at, -kFar, kFar)};
  }
  const Plain w{m.share};
  const auto v = FieldRule<Plain>{*this}.at(column, q, m.k, moves(column) && m.share != 0 ? &w : nullptr);
  for (std::uint32_t j = 0; j < columns_[column].width; ++j) out[j] = (*v)[j].v;
}

void GridField::value(std::uint32_t column, std::span<const Dual> place, const Dual& seconds, std::span<Dual> out) const {
  std::array<Sloped, 3> q{};
  bool none = std::isnan(seconds.v);
  for (std::size_t a = 0; a < axes_.size(); ++a) {
    q[a] = Sloped{place[a].v, place[a].d} - axes_[a].first;
    q[a] = q[a] / axes_[a].step;
    none |= std::isnan(q[a].v);
    q[a].v = std::clamp(q[a].v, -kFar, kFar);
  }
  if (none) return std::fill(out.begin(), out.end(), Dual{NAN, {}});
  const RowTable::Moment m = rows_.after(seconds.v);
  Sloped w{m.share, {}};
  const bool within = seconds.v >= 0 && m.k + 1 < rows_.samples();
  if (within)
    for (std::size_t i = 0; i < kTangents; ++i) w.d[i] = seconds.d[i] / rows_.seconds();
  const bool runs = seconds.d != std::array<double, kTangents>{};
  const auto v = FieldRule<Sloped>{*this}.at(column, q, m.k, moves(column) && (m.share != 0 || (within && runs)) ? &w : nullptr);
  for (std::uint32_t j = 0; j < columns_[column].width; ++j) out[j] = {(*v)[j].v, (*v)[j].d};
}

// ------------------------------------------------------------------ over a box

namespace {

using Span = GridField::Span;
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr Span kNothing{kInf, -kInf};
Span operator+(Span a, Span b) { return {a.lo + b.lo, a.hi + b.hi}; }
Span operator-(Span a, Span b) { return {a.lo - b.hi, a.hi - b.lo}; }
Span operator*(Span a, double k) { return k < 0 ? Span{a.hi * k, a.lo * k} : Span{a.lo * k, a.hi * k}; }
Span operator*(Span a, Span b) {
  const double p = a.lo * b.lo, q = a.lo * b.hi, r = a.hi * b.lo, s = a.hi * b.hi;
  return {std::min(std::min(p, q), std::min(r, s)), std::max(std::max(p, q), std::max(r, s))};
}
Span hull(Span a, Span b) { return {std::min(a.lo, b.lo), std::max(a.hi, b.hi)}; }
/// x to y, a share within w of the way: at each share between the two, and straight from one end of w to the other.
Span between(Span x, Span y, Span w) {
  const auto at = [](double a, double b, double s) { return a + (b - a) * s; };
  return {std::min(at(x.lo, y.lo, w.lo), at(x.lo, y.lo, w.hi)), std::max(at(x.hi, y.hi, w.lo), at(x.hi, y.hi, w.hi))};
}
/// Of places that are off by a few roundings.
Span about(Span q) {
  const double off = 8 * std::numeric_limits<double>::epsilon() * std::max({1.0, std::fabs(q.lo), std::fabs(q.hi)});
  return {q.lo - off, q.hi + off};
}

Span held(Span q) { return {std::clamp(q.lo, -kFar, kFar), std::clamp(q.hi, -kFar, kFar)}; }

struct Stretch {
  std::uint32_t lo, hi;  // samples, both of them in it
};
/// The samples along an axis that the whole numbers from `lo` to `hi` stand for: up to two stretches.
struct Stretches {
  std::array<Stretch, 2> at{};
  std::uint32_t count = 0;
  void add(double lo, double hi) { at[count++] = {std::uint32_t(lo), std::uint32_t(hi)}; }
};
Stretches samples(const GridField::Axis& x, double lo, double hi) {
  const double n = x.count;
  Stretches out;
  switch (x.past) {
    case S::Spread::Pad: out.add(std::clamp(lo, 0.0, n - 1), std::clamp(hi, 0.0, n - 1)); break;
    case S::Spread::Repeat: {
      if (hi - lo + 1 >= n) {
        out.add(0, n - 1);
        break;
      }
      double a = std::fmod(lo, n);
      if (a < 0) a += n;
      const double b = a + (hi - lo);
      if (b < n) out.add(a, b);
      else out.add(a, n - 1), out.add(0, b - n);
      break;
    }
    default: {  // Reflect: there and back over 2 (n - 1)
      const double round = 2 * (n - 1);
      if (n == 1 || hi - lo >= round) {
        out.add(0, n - 1);
        break;
      }
      double a = std::fmod(lo, round);
      if (a < 0) a += round;
      const double b = a + (hi - lo);
      const auto at = [&](double r) { return r = r >= round ? r - round : r, std::min(r, round - r); };
      const bool end = (a <= n - 1 && b >= n - 1) || b >= round + n - 1, start = a == 0 || b >= round;
      out.add(start ? 0 : std::min(at(a), at(b)), end ? n - 1 : std::max(at(a), at(b)));
    }
  }
  return out;
}

}  // namespace

/// Per block of 4 samples a side, then of 4 blocks a side and so on, the least and the greatest of several numbers a sample:
/// for each component its value and how much the next sample along each axis has more, and of a Light with an alpha the three
/// colours as they are, not times it.
struct GridField::Bounds {
  struct Level {
    std::array<std::uint32_t, 3> n{1, 1, 1};
    std::vector<Span> of;  // by block, then number
  };
  std::uint32_t numbers = 0;
  std::vector<Level> levels;
};

/// A box of samples of one component, over which the least and the greatest of one of those numbers is asked.
struct GridField::Reach {
  static constexpr std::uint32_t kMost = 64;  // samples or blocks looked at for one box

  const GridField& f;
  std::uint32_t column, k;
  RowTable::Numbers from = f.rows_.sample(column, k);
  std::uint32_t axes = f.axes(), width = f.columns_[column].width;
  bool light = f.columns_[column].kind == S::ColumnKind::Light && width == 4;

  static std::uint32_t numbers(std::uint32_t axes, std::uint32_t width, bool light) { return width * (1 + axes) + (light ? 3 : 0); }
  double part(const std::array<std::uint32_t, 3>& at, std::uint32_t j) const {
    const std::size_t first = std::size_t(f.row(at)) * width;
    return light && j < 3 ? from[first + j] * from[first + 3] : from[first + j];
  }
  /// Number `n` at a sample.
  Span number(const std::array<std::uint32_t, 3>& at, std::uint32_t n) const {
    if (n >= width * (1 + axes)) {  // where the alpha is 0, a colour that is mixed with nothing, or the 0 that stands for none
      const std::size_t first = std::size_t(f.row(at)) * width;
      const double v = from[first + 3] == 0 ? 0 : from[first + n - width * (1 + axes)];
      return {v, v};
    }
    const std::uint32_t j = n / (1 + axes), a = n % (1 + axes);
    double v = part(at, j);
    if (a) {
      auto next = at;
      next[a - 1] = f.axes_[a - 1].within(double(at[a - 1]) + 1);
      v = part(next, j) - v;
    }
    return {v, v};
  }

  Span ask(const std::array<Stretch, 3>& box, std::uint32_t n) const {
    const auto look = [&](std::uint32_t side, const Bounds::Level* level, std::uint32_t numbers) {
      Span r = kNothing;
      std::array<std::uint32_t, 3> at{};
      for (at[2] = box[2].lo / side; at[2] <= box[2].hi / side; ++at[2])
        for (at[1] = box[1].lo / side; at[1] <= box[1].hi / side; ++at[1])
          for (at[0] = box[0].lo / side; at[0] <= box[0].hi / side; ++at[0])
            r = hull(r, level ? level->of[(std::size_t(at[0]) + level->n[0] * (at[1] + std::size_t(level->n[1]) * at[2])) * numbers + n] : number(at, n));
      return r;
    };
    const auto count = [&](std::uint32_t side) {
      std::uint64_t c = 1;
      for (const Stretch& s : box) c *= s.hi / side - s.lo / side + 1;
      return c;
    };
    if (count(1) <= kMost) return look(1, nullptr, 0);
    const auto bounds = f.blocks(column, k);
    std::uint32_t side = 4;
    std::size_t level = 0;
    while (level + 1 < bounds->levels.size() && count(side) > kMost) side *= 4, ++level;
    return look(side, &bounds->levels[level], bounds->numbers);
  }
  /// Over the product of the stretches along each axis.
  Span ask(const std::array<Stretches, 3>& along, std::uint32_t n) const {
    Span r = kNothing;
    for (std::uint32_t z = 0; z < along[2].count; ++z)
      for (std::uint32_t y = 0; y < along[1].count; ++y)
        for (std::uint32_t x = 0; x < along[0].count; ++x) r = hull(r, ask({along[0].at[x], along[1].at[y], along[2].at[z]}, n));
    return r;
  }

  std::array<Stretches, 3> touched(const std::array<Span, 3>& q) const {
    std::array<Stretches, 3> out;
    const bool whole = f.columns_[column].kind == S::ColumnKind::Whole;
    for (std::uint32_t a = 0; a < 3; ++a)
      out[a] = a >= axes ? samples({1, S::Spread::Pad, 0, 1}, 0, 0)
                         : samples(f.axes_[a], std::floor(whole ? q[a].lo + 0.5 : q[a].lo), whole ? std::floor(q[a].hi + 0.5) : std::ceil(q[a].hi));
    return out;
  }
  /// Up to two cells along each axis: restrict each cell to the box. Bound the straight mix by its corners,
  /// the curve by its controls. With `along` below the axes, bound its slope along that axis instead.
  std::optional<Span> cells(const std::array<Span, 3>& q, std::uint32_t j, std::uint32_t along = 3) const {
    struct Piece {
      double low, from, to;  // the cell, and the box's part of it as shares of the way through
    };
    std::array<std::array<Piece, 2>, 3> pieces{};
    std::array<std::uint32_t, 3> count{1, 1, 1};
    for (std::uint32_t a = 0; a < axes; ++a) {
      const double low = std::floor(q[a].lo), last = std::max(low, std::ceil(q[a].hi) - 1);
      if (last > low + 1) return {};
      pieces[a][0] = {low, q[a].lo - low, std::min(q[a].hi - low, 1.0)};
      if (last > low) pieces[a][1] = {last, 0, q[a].hi - last}, count[a] = 2;
    }
    Span r = kNothing;
    double most = 0;
    for (std::uint32_t z = 0; z < count[2]; ++z)
      for (std::uint32_t y = 0; y < count[1]; ++y)
        for (std::uint32_t x = 0; x < count[0]; ++x) {
          const std::array<const Piece*, 3> in{&pieces[0][x], &pieces[1][y], &pieces[2][z]};
          if (f.curved(column)) {
            const CurveCell patch(f, column, k, {in[0]->low, in[1]->low, in[2]->low});
            const auto sample = [&](const auto& at) {
              const double v = patch.get(at, j);
              return Span{v, v};
            };
            const auto mix = [&](std::uint32_t a, const std::array<Span, 4>& v) {
              if (patch.axis[a].held) return a == along ? Span{} : v[0];
              return curve_span(v[0], v[1], v[2], v[3], in[a]->from, in[a]->to, a == along);
            };
            r = hull(r, across_axes<Span>(axes, sample, mix));
            continue;
          }
          std::array<Four, 8> corner;
          f.corners(column, k, {in[0]->low, in[1]->low, in[2]->low}, corner);
          for (std::uint32_t n = 0; n < 1u << axes; ++n) most = std::max(most, std::fabs(corner[n][j]));
          for (std::uint32_t n = 0; n < 1u << axes; ++n) {
            std::array<double, 8> v;
            for (std::uint32_t c = 0; c < 1u << axes; ++c) v[c] = corner[c][j];
            for (std::uint32_t a = axes; a-- > 0;) {
              const double w = n >> a & 1 ? in[a]->to : in[a]->from;
              for (std::uint32_t c = 0; c < 1u << a; ++c) {
                const double by = v[c + (1u << a)] - v[c];
                v[c] = a == along ? by : v[c] + by * w;
              }
            }
            r = hull(r, {v[0], v[0]});
          }
        }
    const double off = 32 * std::numeric_limits<double>::epsilon() * most;  // each mix rounds
    return Span{r.lo - off, r.hi + off};
  }
  /// Many cells: reach one sample farther each way. The Hermite basis for the two values is a convex mix,
  /// and the absolute weights of the two slopes add to u(1-u) <= 1/4. The limiter can only shorten the
  /// central average (or single step), so one neighbour on each side bounds a slope by the span W, even
  /// though the limiter looks two away. Each further axis can double that bound, for every permutation
  /// and hence their mean. Thus each reduction grows the span by at most 1/2 of itself: expanding
  /// (1 + 2/4)^axes counts every mixed term with its absolute weight and both signs.
  /// For a derivative take the first reduction along its axis: 6u(1-u) <= 1.5, each slope's weight <= 1.
  /// (The reductions commute in exact arithmetic; pad at the inputs' size for all their roundings.)
  Span broad(const std::array<Span, 3>& q, std::uint32_t j, bool derivative) const {
    auto wider = q;
    // Count from whole cells. Adding one to the upper endpoint first can round away its fraction and lose a slope.
    for (std::uint32_t a = 0; a < axes; ++a) wider[a] = {std::floor(q[a].lo) - 1, std::floor(q[a].hi) + 2};
    Span v = ask(touched(wider), j * (1 + axes));
    const double size = std::max(std::fabs(v.lo), std::fabs(v.hi));
    if (!(size < std::numeric_limits<double>::max() / 512)) return {-kInf, kInf};
    if (derivative) {
      const double most = 3.5 * (v.hi - v.lo);
      v = {-most, most};
    }
    for (std::uint32_t a = derivative; a < axes; ++a) {
      const double extra = 0.25 * (v.hi - v.lo);
      v = {v.lo - extra, v.hi + extra};
    }
    const double pad = 8192 * (std::numeric_limits<double>::epsilon() * size + std::numeric_limits<double>::denorm_min());
    return {v.lo - pad, v.hi + pad};
  }
  /// What the component can be over the places q; `straight`: of a Light's colour, not times its alpha, and of its alpha what
  /// the samples there have.
  Span value(const std::array<Span, 3>& q, std::uint32_t j, bool straight = false) const {
    if (!straight && f.columns_[column].kind != S::ColumnKind::Whole)
      if (const auto v = cells(q, j)) return *v;
    if (f.curved(column)) return broad(q, j, false);
    return ask(touched(q), straight && j < 3 ? width * (1 + axes) + j : j * (1 + axes));
  }
  /// How much it can change along axis `a` from one sample to the next.
  Span slope(const std::array<Span, 3>& q, std::uint32_t j, std::uint32_t a) const {
    const Axis& x = f.axes_[a];
    if (x.count == 1) return {0, 0};
    std::array<Span, 3> near = q;  // a border at an end of the box is a corner: both sides of it
    for (std::uint32_t b = 0; b < axes; ++b) near[b] = about(q[b]);
    if (const auto d = cells(near, j, a)) return *d;
    if (f.curved(column)) return broad(near, j, true);
    // A value's mixes round by its own size, and a slope is a difference of two.
    const Span v = ask(touched(near), j * (1 + axes)), s = steps(near, j, a);
    const double off = s.lo == 0 && s.hi == 0 ? 0 : 32 * std::numeric_limits<double>::epsilon() * std::max(std::fabs(v.lo), std::fabs(v.hi));
    return {s.lo - off, s.hi + off};
  }
  /// The same over more cells, from what is known of every two neighbours.
  Span steps(const std::array<Span, 3>& near, std::uint32_t j, std::uint32_t a) const {
    const Axis& x = f.axes_[a];
    const Span by = near[a];
    double lo = std::floor(by.lo), hi = std::floor(by.hi);  // cells
    auto along = touched(near);
    const std::uint32_t n = j * (1 + axes) + 1 + a;
    const double last = double(x.count) - 2;
    if (x.past == S::Spread::Repeat) {
      along[a] = samples(x, lo, hi);
      return ask(along, n);
    }
    if (lo >= 0 && hi <= last) {
      along[a] = {}, along[a].add(lo, hi);
      return ask(along, n);
    }
    Span r{0, 0};
    if (x.past == S::Spread::Pad) {
      if (hi < 0 || lo > last) return r;
      along[a] = {}, along[a].add(std::max(lo, 0.0), std::min(hi, last));
      return hull(r, ask(along, n));
    }
    const Stretch s = samples(x, lo, hi + 1).at[0];  // there and back: either way
    along[a] = {}, along[a].add(std::min(double(s.lo), last), std::max(double(s.hi) - 1, std::min(double(s.lo), last)));
    r = ask(along, n);
    return hull(r, r * -1);
  }
};

std::shared_ptr<const GridField::Bounds> GridField::blocks(std::uint32_t column, std::uint32_t k) const {
  constexpr std::size_t kSamples = 16;
  const std::array key{column, rows_.sampled(column) ? k : 0};
  {
    std::lock_guard hold(kept_->lock);
    for (auto at = kept_->blocks.begin(); at != kept_->blocks.end(); ++at)
      if (at->first == key) {
        kept_->blocks.splice(kept_->blocks.begin(), kept_->blocks, at);
        return at->second;
      }
  }
  const Reach reach{*this, column, k};
  auto out = std::make_shared<Bounds>();
  out->numbers = Reach::numbers(reach.axes, reach.width, reach.light);
  std::array<std::uint32_t, 3> under{1, 1, 1};
  for (std::size_t a = 0; a < axes_.size(); ++a) under[a] = axes_[a].count;
  do {
    Bounds::Level level;
    for (std::size_t a = 0; a < 3; ++a) level.n[a] = (under[a] + 3) / 4;
    level.of.assign(std::size_t(level.n[0]) * level.n[1] * level.n[2] * out->numbers, kNothing);
    const Bounds::Level* below = out->levels.empty() ? nullptr : &out->levels.back();
    std::array<std::uint32_t, 3> at{};
    std::size_t i = 0;
    for (at[2] = 0; at[2] < under[2]; ++at[2])
      for (at[1] = 0; at[1] < under[1]; ++at[1])
        for (at[0] = 0; at[0] < under[0]; ++at[0]) {
          Span* to = &level.of[(at[0] / 4 + std::size_t(level.n[0]) * (at[1] / 4 + std::size_t(level.n[1]) * (at[2] / 4))) * out->numbers];
          for (std::uint32_t n = 0; n < out->numbers; ++n) to[n] = hull(to[n], below ? below->of[i++] : reach.number(at, n));
        }
    under = level.n;
    out->levels.push_back(std::move(level));
  } while (under != std::array<std::uint32_t, 3>{1, 1, 1});
  std::lock_guard hold(kept_->lock);
  kept_->blocks.emplace_front(key, out);
  if (kept_->blocks.size() > kSamples) kept_->blocks.pop_back();
  return out;
}

Interval GridField::over(std::uint32_t column, std::uint32_t j, std::span<const Interval> place, const Interval& seconds,
                         std::span<Interval> slopes) const {
  const Column& c = columns_[column];
  const std::uint32_t axes = this->axes();
  if (made(column)) {  // two places beside one another may have the two ends, and those before and after them, whose slopes a surface takes, too
    for (std::uint32_t a = 0; a < slopes.size(); ++a) {
      const double most = a < axes && c.kind != S::ColumnKind::Whole ? (c.greatest[j] - c.least[j]) / std::fabs(axes_[a].step) : 0;
      slopes[a] = {-most, most};
    }
    return {c.least[j], c.greatest[j]};
  }
  std::array<Span, 3> q{};
  for (std::uint32_t a = 0; a < axes; ++a) {
    const auto at = [&](double x) { return std::clamp((x - axes_[a].first) / axes_[a].step, -kFar, kFar); };
    q[a] = {at(place[a].lo), at(place[a].hi)};
    if (axes_[a].step < 0) std::swap(q[a].lo, q[a].hi);
  }
  const bool light = c.kind == S::ColumnKind::Light && c.width == 4, over_alpha = light && j < 3, moving = moves(column);
  const double h = rows_.seconds();

  /// Of one component from sample k on, a share within w of the way to the next.
  struct Part {
    Span v = kNothing;
    std::array<Span, 4> d{kNothing, kNothing, kNothing, kNothing};  // a step along each axis, and a second
    void add(const Part& p) {
      v = hull(v, p.v);
      for (std::size_t i = 0; i < 4; ++i) d[i] = hull(d[i], p.d[i]);
    }
  };
  const auto part = [&](std::uint32_t j, std::uint32_t k, const Span* w, bool straight, bool sloped) {
    Part r;
    const Reach here{*this, column, k};
    if (!w) {
      r.v = here.value(q, j, straight);
      for (std::uint32_t a = 0; sloped && a < axes; ++a) r.d[a] = c.kind == S::ColumnKind::Whole ? Span{0, 0} : here.slope(q, j, a);
      r.d[3] = {0, 0};
      return r;
    }
    const Reach next{*this, column, k + 1};
    const Span left = Span{1, 1} - *w;
    if (flow_ != kNone) {
      const Reach was{*this, flow_, k}, is{*this, flow_, k + 1};
      std::array<Span, 3> x{}, y{}, gone{}, to_come{};
      for (std::uint32_t a = 0; a < axes; ++a) {
        gone[a] = was.value(q, a) * (h / axes_[a].step), to_come[a] = is.value(q, a) * (h / axes_[a].step);  // in all of the step
        x[a] = held(about(q[a] - gone[a] * *w)), y[a] = held(about(q[a] + to_come[a] * left));
      }
      const Span A = here.value(x, j, straight), B = next.value(y, j, straight);
      r.v = straight ? hull(A, B) : between(A, B, *w);  // a colour's weight in the mix is its alpha's too
      if (!sloped) return r;
      std::array<Span, 3> along{}, on{};
      for (std::uint32_t a = 0; a < axes; ++a) along[a] = here.slope(x, j, a), on[a] = next.slope(y, j, a);
      Span turn{0, 0};
      for (std::uint32_t a = 0; a < axes; ++a) turn = turn + left * along[a] * gone[a] + *w * on[a] * to_come[a];
      r.d[3] = (B - A - turn) * (1 / h);
      for (std::uint32_t b = 0; b < axes; ++b) {
        Span d{0, 0}, e{0, 0};
        for (std::uint32_t a = 0; a < axes; ++a) {
          const double own = a == b ? 1 : 0, by = h / axes_[a].step;
          d = d + along[a] * (Span{own, own} - was.slope(q, a, b) * by * *w), e = e + on[a] * (Span{own, own} + is.slope(q, a, b) * by * left);
        }
        r.d[b] = left * d + *w * e;
      }
      return r;
    }
    const Span A = here.value(q, j, straight), B = next.value(q, j, straight);
    if (c.rate == kNone) {
      r.v = straight ? hull(A, B) : between(A, B, *w);
      for (std::uint32_t a = 0; sloped && a < axes; ++a) r.d[a] = between(here.slope(q, j, a), next.slope(q, j, a), *w);
      r.d[3] = (B - A) * (1 / h);
      return r;
    }
    const Reach was{*this, c.rate, k}, is{*this, c.rate, k + 1};
    const auto over = [&](const std::function<double(double)>& f, std::initializer_list<double> turns) {
      Span s = hull({f(w->lo), f(w->lo)}, {f(w->hi), f(w->hi)});
      for (const double t : turns)
        if (t > w->lo && t < w->hi) s = hull(s, {f(t), f(t)});
      return s;
    };
    const Span ease = over([](double s) { return s * s * (3 - 2 * s); }, {}), from = over([](double s) { return s * (1 - s) * (1 - s); }, {1.0 / 3}) * h,
               to = over([](double s) { return s * s * (1 - s); }, {2.0 / 3}) * h;
    const Span a = was.value(q, j), b = is.value(q, j);
    r.v = between(A, B, ease) + from * a - to * b;
    if (!sloped) return r;
    for (std::uint32_t x = 0; x < axes; ++x)
      r.d[x] = between(here.slope(q, j, x), next.slope(q, j, x), ease) + from * was.slope(q, j, x) - to * is.slope(q, j, x);
    r.d[3] = (B - A) * (over([](double s) { return 6 * s * (1 - s); }, {0.5}) * (1 / h)) + over([](double s) { return (1 - s) * (1 - 3 * s); }, {2.0 / 3}) * a -
             over([](double s) { return s * (2 - 3 * s); }, {1.0 / 3}) * b;
    return r;
  };
  /// Over all the moments from one to another.
  const auto all = [&](std::uint32_t j, RowTable::Moment from, RowTable::Moment to, bool straight, bool sloped) {
    Part r;
    if (!rows_.sampled(column)) return part(j, 0, nullptr, straight, sloped);
    for (std::uint32_t k = from.k; k <= to.k; ++k) {
      const Span w{k == from.k ? from.share : 0, k == to.k ? to.share : 1};
      const bool on = moving && w.hi > 0;
      if (k > from.k && k == to.k && !on && moving) break;  // where the step before it ends
      r.add(part(j, k, on ? &w : nullptr, straight, sloped));
    }
    return r;
  };

  const RowTable::Moment from = rows_.after(seconds.lo), to = rows_.after(seconds.hi);
  const Span v = all(j, from, to, over_alpha, false).v;
  const Span alpha = over_alpha ? all(3, from, to, false, false).v : Span{};
  Interval r = Interval::of(v.lo, v.hi);
  if (c.kind == S::ColumnKind::Whole) {
    r.may_jump = v.lo != v.hi;
  } else if (v.lo < v.hi || light || (c.rate != kNone && (from.share > 0 || to.share > 0 || from.k != to.k))) {
    double off = 64 * std::numeric_limits<double>::epsilon() * std::max(std::fabs(v.lo), std::fabs(v.hi));  // each mix rounds
    // and of a colour by the largest alpha in it, to be divided by the mixed one
    if (over_alpha && alpha.lo > 0) off *= std::max(1.0, all(3, from, to, true, false).v.hi / alpha.lo);
    r.lo -= off, r.hi += off;
  }
  if (over_alpha) {
    if (alpha.lo > 0) {
      const Span mixed = all(j, from, to, false, false).v * Span{1 / alpha.hi, 1 / alpha.lo};
      const double off = 16 * std::numeric_limits<double>::epsilon() * std::max(std::fabs(mixed.lo), std::fabs(mixed.hi));
      r.lo = std::max(r.lo, mixed.lo - off), r.hi = std::min(r.hi, mixed.hi + off);
    } else {  // a place where nothing is there, the colour being 0 of any that comes near it, where little of its alpha is left to divide by
      const double off = 1e-9 * std::max(std::fabs(v.lo), std::fabs(v.hi));
      r.may_jump = true, r.lo = std::min(r.lo - off, 0.0), r.hi = std::max(r.hi + off, 0.0);
    }
  }
  if (slopes.empty()) return r;

  // A sample at an end of the box is a corner: both sides of it.
  constexpr double kNear = 2.0 / double(kFlicksPerSecond);
  const RowTable::Moment before = rows_.after(seconds.lo - kNear), after = rows_.after(seconds.hi + kNear);
  Part p = all(j, before, after, false, true);
  if (over_alpha) {
    const Part alpha = all(3, before, after, false, true);
    if (!(alpha.v.lo > 0)) {
      std::ranges::fill(slopes, Interval{-kInf, kInf, true, true});
      return r;
    }
    const Span once{1 / alpha.v.hi, 1 / alpha.v.lo};
    for (std::size_t i = 0; i < 4; ++i) p.d[i] = (p.d[i] - Span{r.lo, r.hi} * alpha.d[i]) * once;
  }
  const double end = rows_.samples() ? double(rows_.samples() - 1) * h : 0;
  if (!moving || seconds.lo <= kNear || seconds.hi >= end - kNear) p.d[3] = moving ? hull(p.d[3], {0, 0}) : Span{0, 0};
  for (std::uint32_t a = 0; a < axes; ++a) {
    const Span d = p.d[a] * (1 / axes_[a].step);
    slopes[a] = Interval::of(d.lo, d.hi);
  }
  slopes[axes] = Interval::of(p.d[3].lo, p.d[3].hi);
  for (Interval& s : slopes) {
    const double off = 256 * std::numeric_limits<double>::epsilon() * std::max(std::fabs(s.lo), std::fabs(s.hi));
    if (off > 0) s.lo -= off, s.hi += off;
  }
  return r;
}

// ------------------------------------------------------------------ a leaf's

double FieldReading::value(const double* x) const {
  const std::uint32_t axes = field->axes();
  if (std::isnan(x[axes])) return NAN;
  std::array<double, 4> v{};
  field->value(column, {x, axes}, field->rows().after(x[axes]), {v.data(), field->width(column)});
  return v[component];
}
Dual FieldReading::value(const Dual* x) const {
  const std::uint32_t axes = field->axes();
  std::array<Dual, 4> v{};
  field->value(column, {x, axes}, x[axes], {v.data(), field->width(column)});
  return v[component];
}
Interval FieldReading::over(const Interval* x, std::span<Interval> slopes) const {
  const std::uint32_t axes = field->axes();
  return field->over(column, component, {x, axes}, x[axes], slopes);
}

ir::Hash FieldReading::key() const {
  std::vector<std::uint8_t> bytes;
  const auto put = [&](const auto& v) {
    const auto* b = reinterpret_cast<const std::uint8_t*>(&v);
    bytes.insert(bytes.end(), b, b + sizeof v);
  };
  put(field->axes()), put(component), put(field->rows().samples()), put(field->rows().seconds());
  for (std::uint32_t a = 0; a < field->axes(); ++a) {
    const auto& x = field->axis(a);
    put(x.count), put(std::uint32_t(x.past)), put(x.first), put(x.step);
  }
  const auto add = [&](std::uint32_t c) {
    put(c != kNone);
    if (c == kNone) return;
    put(std::uint32_t(field->kind(c))), put(field->width(c)), put(field->curved(c));
    if (field->curved(c)) put(std::uint32_t{2});  // the limited curve, including mixed slopes
    for (std::uint32_t k = 0; k < (field->rows().sampled(c) ? field->rows().samples() : 1); ++k) put(field->rows().part(c, k).hash);
  };
  if (field->made(column)) return {};  // no one's: nothing is worked out from it
  add(column), add(field->rate(column)), add(field->moves(column) ? field->flow() : kNone);
  return ir::blake3(bytes);
}

}  // namespace palladion::eval
