#include "palladion/render/patches/grid.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace palladion::render::patches {
using V3 = std::array<double, 3>;
using eval::Misses;
using eval::MissTile;
namespace {
constexpr int W = Bounds::kWidths;
constexpr double kFadesFlat = .6;  // Rule::fades without perspective, in the frame's half diagonals: about the same for a usual lens
constexpr std::size_t kMostTiles = 200'000;  // of a table, which is far more than Rule::most patches need
double dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 less(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double length(const V3& a) { return std::sqrt(dot(a, a)); }
std::uint64_t key(U a, U b) { return std::uint64_t(a) << 32 | b; }
U log2_of(U n) { return U(std::bit_width(n) - 1); }
}  // namespace

// ------------------------------------------------------------------ bounds

Bounds::Bounds(std::shared_ptr<const Misses> m, Misses::Instant now, const Range& r)
    : range(r), q(6 - log2_of(std::max(r.bases[0], r.bases[1]))), misses_(std::move(m)), now_(std::move(now)) {
  for (const U n : r.bases)
    if (!std::has_single_bit(n) || n > kMostBases) throw std::invalid_argument("patches: a range has 1, 2, 4 and up to 64 bases each way");
}

void Bounds::make(U j, std::span<const At> tiles, Tile* out) const {
  const double w = std::ldexp(1., -int(q + j)), du = (range.domain[1] - range.domain[0]) / range.bases[0], dv = (range.domain[3] - range.domain[2]) / range.bases[1];
  const std::array inside{std::min(range.domain[0], range.domain[1]), std::max(range.domain[0], range.domain[1]), std::min(range.domain[2], range.domain[3]), std::max(range.domain[2], range.domain[3])};
  thread_local std::vector<MissTile> asked;
  thread_local std::vector<float> e;
  asked.clear();
  for (const At& t : tiles)
    asked.push_back({range.domain[0] + du * w * t.a, range.domain[0] + du * w * (t.a + 1), range.domain[2] + dv * w * t.b, range.domain[2] + dv * w * (t.b + 1), 4 * w * du, 4 * w * dv, inside});
  const std::size_t n = misses_->outputs();
  e.resize(Misses::place(n, asked.size(), 0, 0, 0));
  misses_->bound(now_, asked, e);
  for (std::size_t t = 0; t < tiles.size(); ++t)
    for (int k = 0; k < W; ++k) {
      float off = 0, number = 0;
      for (int way = 0; way < Misses::kWays; ++way) {
        const auto at = [&](std::size_t o) { return e[Misses::place(n, t, o, way, k)]; };
        off = std::max(off, std::sqrt(at(0) * at(0) + at(1) * at(1) + at(2) * at(2)));
        if (n >= 6) off = std::max(off, std::sqrt(at(n - 3) * at(n - 3) + at(n - 2) * at(n - 2) + at(n - 1) * at(n - 1)));
        if (n % 3) number = std::max(number, at(3));
      }
      out[t].off[std::size_t(k)] = std::log2(std::max(off, 1e-30f)), out[t].number[std::size_t(k)] = std::log2(std::max(number, 1e-30f));
    }
  for (std::size_t t = 0; t < tiles.size(); ++t)
    for (auto* const y : {&out[t].off, &out[t].number})
      for (std::size_t k = W - 1; k-- > 0;) (*y)[k] = std::max((*y)[k], (*y)[k + 1] + .5f);
}
const std::vector<Bounds::Tile>& Bounds::first() {
  std::call_once(once_, [&] {
    std::vector<At> all;
    for (U b = 0; b < range.bases[1] << q; ++b)
      for (U a = 0; a < range.bases[0] << q; ++a) all.push_back({a, b});
    first_.resize(all.size());
    make(0, all, first_.data());
  });
  return first_;
}

void Bounds::of(U j, std::span<const At> tiles, std::vector<Tile>& out) {
  out.resize(tiles.size());
  const auto name = [&](const At& t) { return std::uint64_t(j) << 58 | std::uint64_t(t.a) << 29 | t.b; };
  std::vector<At> missing;
  std::vector<std::size_t> where;
  {
    std::lock_guard lock(mutex_);
    for (std::size_t i = 0; i < tiles.size(); ++i) {
      if (const auto it = deeper_.find(name(tiles[i])); it != deeper_.end()) out[i] = it->second;
      else missing.push_back(tiles[i]), where.push_back(i);
    }
  }
  if (missing.empty()) return;
  std::vector<Tile> made(missing.size());
  make(j, missing, made.data());
  std::lock_guard lock(mutex_);
  for (std::size_t i = 0; i < missing.size(); ++i) out[where[i]] = made[i], deeper_.emplace(name(missing[i]), made[i]);
}

// ------------------------------------------------------------------ the table

namespace {
/// Makes the tables from the coarsest on.
class Maker {
 public:
  Maker(const Misses& m, const Misses::Instant& now, Bounds& bounds, const eval::Stand& stand, std::span<const eval::Eye> eyes, const Rule& rule, double numbers)
      : m_(m), now_(now), bounds_(bounds), stand_(stand), eyes_(eyes), rule_(rule), numbers_(numbers), scale_(eval::longest(stand)) {
    out_.range = bounds.range;
    out_.across = bounds.range.bases[0] << bounds.q, out_.down = bounds.range.bases[1] << bounds.q, out_.shift = kUnit - bounds.q;
    row_ = out_.across + (bounds.range.closed[0] ? 0 : 1), rows_ = out_.down + (bounds.range.closed[1] ? 0 : 1);
  }

  Grid grid(double smallest) {
    smallest_ = smallest, out_.smallest = smallest;
    out_.tiles.clear(), out_.points.clear(), out_.patches.clear();
    const U na = out_.across, nb = out_.down;
    std::vector<At> tiles;
    for (U b = 0; b < nb; ++b)
      for (U a = 0; a < na; ++a) tiles.push_back({a, b});
    level(0, tiles);
    out_.tiles.resize(tiles.size());
    for (std::size_t i = 0; i < tiles.size(); ++i) corners(0, tiles[i], out_.tiles[i]);
    std::vector<U> at(tiles.size());
    for (U i = 0; i < at.size(); ++i) at[i] = i;
    for (U j = 0; !tiles.empty(); ++j) {
      std::vector<At> parts;
      std::vector<U> places;
      for (std::size_t i = 0; i < tiles.size(); ++i) {
        const std::array<U, 4> c = out_.tiles[at[i]].corner;
        if (std::ranges::none_of(c, [&](U p) { return out_.points[p].more > 0; })) continue;
        out_.tiles[at[i]].parts = U(out_.tiles.size());
        for (U k = 0; k < 4; ++k) parts.push_back({2 * tiles[i].a + (k & 1), 2 * tiles[i].b + (k >> 1)}), places.push_back(U(out_.tiles.size())), out_.tiles.emplace_back();
      }
      if (out_.tiles.size() > kMostTiles) {
        asked_ = 4 * std::size_t(rule_.most);
        return {};
      }
      if (!parts.empty()) level(j + 1, parts);
      for (std::size_t i = 0; i < parts.size(); ++i) corners(j + 1, parts[i], out_.tiles[places[i]]);
      tiles = std::move(parts), at = std::move(places);
    }
    choose();
    return out_;
  }

  std::size_t asked() const { return asked_; }  // patches, whether they were kept or not

 private:
  using At = Bounds::At;
  U across(U j) const { return out_.across << j; }
  U down(U j) const { return out_.down << j; }
  /// The name of a table point: an end that is the other one again has that one's.
  At held(U j, At p) const {
    if (bounds_.range.closed[0] && p.a == across(j)) p.a = 0;
    if (bounds_.range.closed[1] && p.b == down(j)) p.b = 0;
    return p;
  }
  /// Among the points: of the first table in rows.
  U name(U j, At p) const { return j ? names_.at(key(p.a, p.b)) : p.b * row_ + p.a; }
  /// The place or tile `by` further on, past an end that closes from the other one; false where there is none. `n`: how many.
  static bool step(U& x, int by, U n, bool closed, bool points) {
    const std::int64_t to = std::int64_t(x) + by, last = std::int64_t(n) - (points ? 0 : 1);
    if (to >= 0 && to <= last) return x = U(to), true;
    if (!closed) return false;
    x = U(((to % n) + n) % n);
    return true;
  }
  void corners(U j, At t, Grid::Tile& to) const {
    for (U k = 0; k < 4; ++k) {
      const At p = held(j, {t.a + (k & 1), t.b + (k >> 1)});
      to.corner[k] = name(j, p);
    }
  }

  // The points of some tiles of table j: names_, and their entries of points.
  void level(U j, std::span<const At> tiles) {
    names_.clear();
    std::vector<At> points;
    const U before = U(out_.points.size());
    for (const At& t : tiles)
      for (U k = 0; j && k < 4; ++k) {
        const At p = held(j, {t.a + (k & 1), t.b + (k >> 1)});
        if (names_.try_emplace(key(p.a, p.b), before + U(points.size())).second) points.push_back(p);
      }
    if (!j)
      for (U b = 0; b < rows_; ++b)
        for (U a = 0; a < row_; ++a) points.push_back({a, b});
    // Where they and the ones beside them are.
    std::unordered_map<std::uint64_t, U> placed;
    std::vector<double> uv;
    const double w = std::ldexp(1., -int(bounds_.q + j));
    const Range& r = bounds_.range;
    const auto ask = [&](const At& p) { uv.push_back(std::lerp(r.domain[0], r.domain[1], w * p.a / r.bases[0])), uv.push_back(std::lerp(r.domain[2], r.domain[3], w * p.b / r.bases[1])); };
    if (!j)
      for (const At& p : points) ask(p);  // all that there are, by their own numbers
    const auto place = [&](const At& p) {
      if (!j) return name(j, p);
      const auto [it, fresh] = placed.try_emplace(key(p.a, p.b), U(placed.size()));
      if (fresh) ask(p);
      return it->second;
    };
    constexpr U kNo = ~0u;
    std::vector<std::array<U, 5>> beside(points.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
      beside[i][0] = place(points[i]);
      for (int k = 0; k < 4; ++k) {
        At p = points[i];
        const bool there = k < 2 ? step(p.a, k ? 1 : -1, across(j), r.closed[0], true) : step(p.b, k == 3 ? 1 : -1, down(j), r.closed[1], true);
        beside[i][std::size_t(k) + 1] = there ? place(held(j, p)) : kNo;
      }
    }
    std::vector<double> all(m_.outputs() * uv.size() / 2);
    m_.places(now_, uv, all);
    std::vector<V3> at(uv.size() / 2);
    for (std::size_t i = 0; i < at.size(); ++i) at[i] = stood(&all[i * m_.outputs()]);

    // The tiles round each point: what they miss, the nearest four at once, and those a tile further off by the grade.
    const int ring = j ? 2 : 1;
    std::unordered_map<std::uint64_t, U> asked;
    std::vector<At> wanted;
    std::vector<U> of(points.size() * std::size_t(4 * ring * ring), kNo);
    for (std::size_t i = 0; i < points.size(); ++i)
      for (int k = 0; k < 4 * ring * ring; ++k) {
        At t = points[i];
        if (!step(t.a, k % (2 * ring) - ring, across(j), r.closed[0], false) || !step(t.b, k / (2 * ring) - ring, down(j), r.closed[1], false)) continue;
        U& to = of[i * std::size_t(4 * ring * ring) + std::size_t(k)];
        if (!j) {
          to = t.b * out_.across + t.a;
          continue;
        }
        const auto [it, fresh] = asked.try_emplace(key(t.a, t.b), U(wanted.size()));
        if (fresh) wanted.push_back(t);
        to = it->second;
      }
    if (j) bounds_.of(j, wanted, curves_);
    const std::vector<Bounds::Tile>& curves = j ? curves_ : bounds_.first();

    lengths(j, points, beside, at, of, ring, curves);

    const double number = numbers_ > 0 ? std::log2(rule_.number * numbers_) : 0;
    const double widest4 = 2 - double(bounds_.q + j);  // the logarithm of the widest edge that the curves know, of four tiles
    std::vector<double> width(points.size());  // the widest cell, in bases
    std::vector<float> wide(points.size());    // how much too wide the tiles are for their distance
    for (std::size_t i = 0; i < points.size(); ++i) {
      double side[2] = {INFINITY, INFINITY}, size = 0;
      for (std::size_t k = 0; k < 4; ++k) {
        if (beside[i][k + 1] == kNo) continue;
        const double l = lengths_[4 * i + k];
        if (!std::isfinite(l)) continue;
        size = std::max(size, l), side[k / 2] = std::min(side[k / 2], l);
      }
      for (double& s : side)
        if (!std::isfinite(s)) s = 0;
      const double small = std::min(size, std::max(side[0], side[1]));  // without a jump beside it, or a wall would count as width
      // Of several cameras the one to which a pixel there is the smallest, and the one it is nearest to.
      double pixel = INFINITY, over = INFINITY;
      bool fades = false;
      for (const eval::Eye& eye : eyes_) {
        const V3 way = less(at[beside[i][0]], eye.at);
        const double from = length(way), far = std::isfinite(from) ? std::max(from, 1e-6) : 1e30;
        double grown = 1, away = far;  // and how far the place is from where the picture is made, beside which a tile is wide
        if (eye.perspective && rule_.outside > 0) {
          const double angle = std::acos(std::clamp(dot(way, eye.ahead) / far, -1., 1.)) - eye.corner - std::min(size / far, 1.);
          grown = std::exp2(rule_.outside * std::clamp(angle / rule_.fades, 0., 1.));
        } else if (!eye.perspective && rule_.outside > 0 && eye.corner > 0) {
          // The same beside a frame that is as large at every distance; and as distance would make it, for as far as it goes.
          const double along = dot(way, eye.ahead), aside = std::sqrt(std::max(far * far - along * along, 0.)), past = (aside - size) / eye.corner - 1;
          away = aside + eye.corner;
          grown = std::exp2(rule_.outside * std::clamp(past / kFadesFlat, 0., 1.)) * std::max(1., past / kFadesFlat);
        }
        pixel = std::min(pixel, eye.pixel * (eye.perspective ? far : 1) * grown), over = std::min(over, away);
        fades = fades || eye.perspective || eye.corner > 0;
      }
      const double tolerance = rule_.tolerance * pixel, least = smallest_ * pixel / std::max(small, 1e-30) * w;
      const double may = std::log2(std::max(tolerance / scale_, 1e-30));
      double h = INFINITY, narrow = INFINITY;  // the logarithm of h
      for (const bool near : {true, false})
        for (int k = 0; k < 4 * ring * ring; ++k) {
          const U t = of[i * std::size_t(4 * ring * ring) + std::size_t(k)];
          const int x = k % (2 * ring) - ring, y = k / (2 * ring) - ring;
          if (t == kNo || near != (x >= -1 && x <= 0 && y >= -1 && y <= 0)) continue;
          double cell = widest(curves[t].off, may, widest4);
          if (numbers_ > 0) cell = std::min(cell, widest(curves[t].number, number, widest4));
          if (cell >= narrow) continue;  // the way there makes it no narrower
          h = std::min(h, std::exp2(cell) + (near ? 0 : rule_.grade * w)), narrow = near ? cell : std::log2(h);
        }
      width[i] = std::max(h, least);
      wide[i] = fades && j < rule_.deepest && kUnit - bounds_.q - j > 2 ? float(std::clamp(size / (rule_.tile * over) - 1, 0., 1.)) : 0;
    }
    if (j == 0) graded(width, w);
    for (std::size_t i = 0; i < points.size(); ++i) {
      const float l = float(std::clamp(-4 - std::log2(width[i]), 0., double(kTop)));
      const bool may = j < rule_.deepest && kUnit - bounds_.q - j > 2;
      const float busy = may ? float(std::clamp(l + 4 - double(bounds_.q + j) - std::log2(rule_.busy), 0., 1.)) : 0;
      out_.points.push_back({l, std::max(wide[i], busy)});
    }
  }

  // How long the ways are from each point to the four beside it: lengths_. One is as long as it is straight, as a rule. But a
  // formula may go round once or more on the way and come back to where it began, and what it can miss there says so: it is as
  // much as the way is long. Then places on the way are asked for how fast it goes. The fastest stretch doesn't
  // count, which may hold a jump. They are uneven, so that no wave fits them all.
  void lengths(U j, const std::vector<At>& points, const std::vector<std::array<U, 5>>& beside, const std::vector<V3>& at, const std::vector<U>& of, int ring, const std::vector<Bounds::Tile>& curves) {
    constexpr std::array on{0., .05, .13, .24, .38, .55, .76, 1.};
    constexpr std::size_t kInner = on.size() - 2;
    const Range& r = bounds_.range;
    const double w = std::ldexp(1., -int(bounds_.q + j));
    struct Asked {
      std::size_t to;
      U first;
      double part;
      bool back;
    };
    std::unordered_map<std::uint64_t, U> ways;
    std::vector<Asked> asked;
    std::vector<double> uv;
    lengths_.assign(4 * points.size(), INFINITY);
    for (std::size_t i = 0; i < points.size(); ++i) {
      float most = -INFINITY;  // of an edge as long as a tile, in the tiles that touch the point
      for (int k = 0; k < 4 * ring * ring; ++k) {
        const int x = k % (2 * ring) - ring, y = k / (2 * ring) - ring;
        const U t = of[i * std::size_t(4 * ring * ring) + std::size_t(k)];
        if (t != ~0u && x >= -1 && x <= 0 && y >= -1 && y <= 0) most = std::max(most, curves[t].off[2]);
      }
      for (std::size_t k = 0; k < 4; ++k) {
        if (beside[i][k + 1] == ~0u) continue;
        const double l = lengths_[4 * i + k] = length(less(at[beside[i][k + 1]], at[beside[i][0]]));
        const double part = std::clamp(std::exp2(double(most)) * scale_ / l - 1, 0., 1.);
        if (!std::isfinite(l) || !(part > 0)) continue;
        const U way = U(k / 2);
        At from = points[i];
        U& x = way ? from.b : from.a;
        if (!(k & 1)) x = (x ? x : way ? down(j) : across(j)) - 1;  // before the first there is the last, or beside is nobody
        const auto [it, fresh] = ways.try_emplace(key(2 * from.a + way, from.b), U(uv.size() / 2));
        if (fresh)
          for (std::size_t n = 1; n <= kInner; ++n)
            uv.push_back(std::lerp(r.domain[0], r.domain[1], w * (from.a + (way ? 0 : on[n])) / r.bases[0])), uv.push_back(std::lerp(r.domain[2], r.domain[3], w * (from.b + (way ? on[n] : 0)) / r.bases[1]));
        asked.push_back({4 * i + k, it->second, part, !(k & 1)});
      }
    }
    if (asked.empty()) return;
    std::vector<double> all(m_.outputs() * uv.size() / 2);
    m_.places(now_, uv, all);
    for (const Asked& a : asked) {
      V3 last = at[beside[a.to / 4][a.back ? a.to % 4 + 1 : 0]];
      double first = 0, second = 0;
      for (std::size_t n = 1; n < on.size(); ++n) {
        const V3 to = n <= kInner ? stood(&all[(a.first + n - 1) * m_.outputs()]) : at[beside[a.to / 4][a.back ? 0 : a.to % 4 + 1]];
        const double speed = length(less(to, last)) / (on[n] - on[n - 1]);
        if (speed > first) second = first, first = speed;
        else if (speed > second) second = speed;
        last = to;
      }
      double& l = lengths_[a.to];
      if (second > l && std::isfinite(second)) l = std::lerp(l, second, a.part);
    }
  }
  V3 stood(const double* p) const {
    V3 at;
    for (std::size_t k = 0; k < 3; ++k) at[k] = stand_[k] * p[0] + stand_[3 + k] * p[1] + stand_[6 + k] * p[2] + stand_[9 + k];
    return at;
  }

  // The widest cell, in bases, that misses no more than 2^x, as its logarithm: between two widths by even steps.
  static double widest(const std::array<float, W>& y, double x, double first) {
    if (x >= y[0]) return first + std::min(x - y[0], 60.);
    for (std::size_t k = 1; k < W; ++k)
      if (x >= y[k]) return first - double(k) + (std::isfinite(y[k - 1]) ? (x - y[k]) / (y[k - 1] - y[k]) : 0);
    return std::isfinite(y[W - 1]) ? first - (W - 1) - (y[W - 1] - x) : -100;
  }

  // Of the first table: no cell is wider than another by over the grade's part of the way between them, however far.
  void graded(std::vector<double>& h, double w) const {
    const Range& r = bounds_.range;
    const U nx = row_, ny = rows_;
    const double by = rule_.grade * w;
    // Round an end that closes a second time.
    const auto near = [&](std::int64_t a, std::int64_t b, double& to) {
      if (r.closed[0]) a = (a + nx) % nx;
      if (r.closed[1]) b = (b + ny) % ny;
      if (a >= 0 && b >= 0 && a < nx && b < ny) to = std::min(to, h[std::size_t(b) * nx + std::size_t(a)] + by);
    };
    for (int round = 0; round < (r.closed[0] || r.closed[1] ? 2 : 1); ++round) {
      for (std::int64_t b = 0; b < ny; ++b)
        for (std::int64_t a = 0; a < nx; ++a) {
          double& x = h[std::size_t(b) * nx + std::size_t(a)];
          near(a - 1, b, x), near(a - 1, b - 1, x), near(a, b - 1, x), near(a + 1, b - 1, x);
        }
      for (std::int64_t b = ny - 1; b >= 0; --b)
        for (std::int64_t a = nx - 1; a >= 0; --a) {
          double& x = h[std::size_t(b) * nx + std::size_t(a)];
          near(a + 1, b, x), near(a + 1, b + 1, x), near(a, b + 1, x), near(a - 1, b + 1, x);
        }
    }
  }

  // ---------------------------------------------------------------- patches

  // The most that L is in a tile, its parts counted where they count.
  float most(U t) const { return most_[t]; }
  void find_most() {
    most_.assign(out_.tiles.size(), 0);
    for (std::size_t t = out_.tiles.size(); t-- > 0;) {  // parts come after their tile
      const Grid::Tile& x = out_.tiles[t];
      float l = 0;
      for (const U c : x.corner) l = std::max(l, out_.points[c].level);
      if (x.parts)
        for (U k = 0; k < 4; ++k) l = std::max(l, most_[x.parts + k]);
      most_[t] = l;
    }
  }
  // Whether L may be above n in a part of a tile that lies at (a, b) and is 2^shift wide, its edges included.
  bool above(double n, U t, U shift, std::array<std::uint64_t, 4> box) const {
    if (most(t) <= n) return false;
    const Grid::Tile& x = out_.tiles[t];
    const auto mixed = [&](std::uint64_t i, std::uint64_t k, float Grid::Point::*of) {
      const double f = std::ldexp(double(i), -int(shift)), g = std::ldexp(double(k), -int(shift));
      const auto c = [&](U m) { return double(out_.points[x.corner[m]].*of); };
      return (c(0) * (1 - f) + c(1) * f) * (1 - g) + (c(2) * (1 - f) + c(3) * f) * g;
    };
    double l = 0, least = 1, greatest = 0;  // of even mixtures: at the corners of the box
    for (int m = 0; m < 4; ++m) {
      const std::uint64_t i = box[m & 1], k = box[2 + (m >> 1)];
      l = std::max(l, mixed(i, k, &Grid::Point::level));
      const double more = mixed(i, k, &Grid::Point::more);
      least = std::min(least, more), greatest = std::max(greatest, more);
    }
    if (least < 1 && l > n) return true;
    if (!(greatest > 0) || !x.parts) return false;
    const std::uint64_t half = std::uint64_t(1) << (shift - 1);
    for (U k = 0; k < 4; ++k) {
      const std::uint64_t i = k & 1 ? half : 0, j = k & 2 ? half : 0;
      const std::array<std::uint64_t, 4> part{std::max(box[0], i), std::min(box[1], i + half), std::max(box[2], j), std::min(box[3], j + half)};
      if (part[0] >= part[1] || part[2] >= part[3]) continue;
      if (above(n, x.parts + k, shift - 1, {part[0] - i, part[1] - i, part[2] - j, part[3] - j})) return true;
    }
    return false;
  }
  bool above(const Grid::Patch& p) const {
    const std::uint64_t w = std::uint64_t(1) << (kUnit - p.level), i0 = p.a * w, k0 = p.b * w;
    const U s = out_.shift;
    for (std::uint64_t b = k0 >> s; b << s < k0 + w; ++b)
      for (std::uint64_t a = i0 >> s; a << s < i0 + w; ++a) {
        const std::uint64_t x = a << s, y = b << s, side = std::uint64_t(1) << s;
        if (above(double(p.level), U(b * out_.across + a), s, {std::max(i0, x) - x, std::min(i0 + w, x + side) - x, std::max(k0, y) - y, std::min(k0 + w, y + side) - y})) return true;
      }
    return false;
  }
  void choose() {
    find_most();
    asked_ = 0;
    // Along Hilbert's curve, on which patches near one another in the list are so on the surface: rays' structures are laid out by
    // the list (rays.h, kSheetRays). `at`: the corner that it comes in by; it goes to the next one along v, or `along_u`.
    // `squares`: how often a square of bases is still to be parted down to one.
    struct Way {
      bool along_u;
      U a, b;
    };
    const auto walk = [&](const auto& self, const Grid::Patch& p, U squares, Way at) -> void {
      if (asked_ > 32 * std::size_t(rule_.most)) return;
      if (!squares && (p.level == kTop || !above(p))) {
        if (++asked_ <= rule_.most) out_.patches.push_back(p);
        return;
      }
      const auto part = [&](U a, U b, Way next) { self(self, {p.level + (squares ? 0 : 1), 2 * p.a + a, 2 * p.b + b}, squares ? squares - 1 : 0, next); };
      const U u = at.along_u ? 0 : 1, v = 1 - u;  // first the way that it doesn't go on
      part(at.a, at.b, {!at.along_u, at.a, at.b});
      part(at.a ^ u, at.b ^ v, at);
      part(at.a ^ 1, at.b ^ 1, at);
      part(at.a ^ v, at.b ^ u, {!at.along_u, at.a ^ 1, at.b ^ 1});
    };
    const auto [nu, nv] = bounds_.range.bases;
    for (U k = 0; k < std::max(nu, nv) / std::min(nu, nv); ++k) walk(walk, {0, nu > nv ? k : 0, nu > nv ? 0 : k}, log2_of(std::min(nu, nv)), {nu > nv, 0, 0});
  }

  const Misses& m_;
  const Misses::Instant& now_;
  Bounds& bounds_;
  const eval::Stand& stand_;
  const std::span<const eval::Eye> eyes_;
  const Rule& rule_;
  const double numbers_, scale_;
  double smallest_ = 0;
  std::size_t asked_ = 0;
  U row_ = 0, rows_ = 0;  // points of the first table in a row, and rows
  Grid out_;
  std::unordered_map<std::uint64_t, U> names_;  // of a table's points, their entries
  std::vector<Bounds::Tile> curves_;
  std::vector<float> most_;
  std::vector<double> lengths_;  // four a point, as `beside` has them
};
}  // namespace

Grid grid_of(const Misses& m, const Misses::Instant& now, Bounds& bounds, const eval::Stand& stand, std::span<const eval::Eye> eyes, const Rule& rule, double numbers) {
  Maker maker(m, now, bounds, stand, eyes, rule, numbers);
  // A picture that asks for more patches than a frame should hold gets wider cells, by how many more it asked for, so that they
  // grow as evenly as the camera moves.
  for (double smallest = rule.smallest;;) {
    Grid g = maker.grid(smallest);
    if (maker.asked() <= rule.most) return g;
    smallest *= 1.02 * std::sqrt(double(maker.asked()) / rule.most);
  }
}

std::array<bool, 2> closes(const Misses& m, const Misses::Instant& now, const std::array<double, 4>& domain) {
  constexpr std::size_t n = 65;
  std::array<bool, 2> out{};
  for (int way = 0; way < 2; ++way) {
    // The two ends, and the places next to them, whose way there says how large the surface is.
    std::vector<double> uv;
    for (const double end : {0., 1., 1 / 64., 63 / 64.})
      for (std::size_t i = 0; i < n; ++i) {
        const double along = std::lerp(domain[way ? 0 : 2], domain[way ? 1 : 3], double(i) / (n - 1)), at = std::lerp(domain[way ? 2 : 0], domain[way ? 3 : 1], end);
        uv.push_back(way ? along : at), uv.push_back(way ? at : along);
      }
    std::vector<double> p(m.outputs() * uv.size() / 2);
    m.places(now, uv, p);
    const auto at = [&](std::size_t end, std::size_t i) {
      const double* const q = &p[(end * n + i) * m.outputs()];
      return V3{q[0], q[1], q[2]};
    };
    bool meets = true, moves = false;
    for (std::size_t i = 0; i < n && meets; ++i) {
      const V3 a = at(0, i), b = at(1, i);
      const double step = std::max(length(less(at(2, i), a)), length(less(at(3, i), b)));
      moves |= step > 0;
      for (std::size_t k = 0; k < 3; ++k) meets &= std::fabs(a[k] - b[k]) <= std::ldexp(64 * step, -14) + std::ldexp(std::max(std::fabs(a[k]), std::fabs(b[k])), -18);
    }
    out[std::size_t(way)] = meets && moves;
  }
  return out;
}

// ------------------------------------------------------------------ the slide

std::array<float, 2> Grid::level_at(U i, U k) const {
  const U a = std::min(i >> shift, across - 1), b = std::min(k >> shift, down - 1);
  U t = b * across + a, side = shift;
  i -= a << shift, k -= b << shift;
  float sum = 0, rest = 1, asked = 0;
  for (;;) {
    const Tile& x = tiles[t];
    const float f = float(i) * std::ldexp(1.f, -int(side)), g = float(k) * std::ldexp(1.f, -int(side));
    const auto mixed = [&](float Point::*of) {
      const auto c = [&](U m) { return points[x.corner[m]].*of; };
      const float low = c(0) + (c(1) - c(0)) * f, high = c(2) + (c(3) - c(2)) * f;
      return low + (high - low) * g;
    };
    ++asked;
    const float more = x.parts ? std::clamp(mixed(&Point::more), 0.f, 1.f) : 0.f;
    if (more < 1) sum += rest * (1 - more) * mixed(&Point::level);
    rest *= more;
    if (!(rest > 0)) return {sum, asked};
    --side;
    const U right = i >> side ? 1u : 0u, up = k >> side ? 1u : 0u;  // the far edge belongs to the last part
    const U r = std::min(right, 1u), h = std::min(up, 1u);
    t = x.parts + 2 * h + r, i -= r << side, k -= h << side;
  }
}

std::array<float, 2> slide(const Grid& g, U i, U k) {
  const float ku = 1.f / (float(g.range.bases[0]) * std::ldexp(1.f, kUnit)), kv = 1.f / (float(g.range.bases[1]) * std::ldexp(1.f, kUnit));
  const auto held = [&](U x, int way) { return g.range.closed[std::size_t(way)] && x == g.range.bases[std::size_t(way)] << kUnit ? 0u : x; };
  float part = 1, u = float(i) * ku, v = float(k) * kv;
  for (;;) {
    const U bit = std::min(U(std::countr_zero(i | k)), kUnit);  // both nought, or a corner of a base: of level 0
    const int own = int(kTop) - int(bit);
    if (own <= 0) return {u, v};
    const float w = std::clamp(float(own) - (g.level_at(held(i, 0), held(k, 1))[0] - kMargin), 0.f, 1.f);
    if (!(w > 0)) return {u, v};
    const U ni = i & ~(1u << bit), nk = k & ~(1u << bit);
    const float nu = float(ni) * ku, nv = float(nk) * kv;
    // One that has slid all the way is the coarser one, and not a sum that comes near it.
    if (part == 1 && w == 1) u = nu, v = nv;
    else part *= w, u += part * (nu - float(i) * ku), v += part * (nv - float(k) * kv);
    i = ni, k = nk;
  }
}

scene::Patches packed(const Grid& g) {
  scene::Patches out;
  out.count = U(g.patches.size());
  constexpr U kHead = 10;
  // Which sides lie at an end that is the other one again: the patch's number, twice, and 1 for the end of v.
  std::vector<U> edges;
  for (U n = 0; n < out.count; ++n)
    for (U way = 0; way < 2; ++way) {
      const Grid::Patch& p = g.patches[n];
      if (g.range.closed[way] && (way ? p.b : p.a) + 1 == g.range.bases[way] << p.level) edges.push_back(2 * n + way);
    }
  out.edges = U(edges.size());
  std::vector<U>& w = out.words;
  const U tiles = kHead + 3 * out.count + out.edges, points = tiles + 5 * U(g.tiles.size());
  w = {out.count, g.range.bases[0], g.range.bases[1], (g.range.closed[0] ? 1u : 0u) | (g.range.closed[1] ? 2u : 0u), g.shift, g.across, tiles, points, out.edges, kHead + 3 * out.count};
  w.reserve(points + 2 * g.points.size());
  for (const Grid::Patch& p : g.patches) w.insert(w.end(), {p.level, p.a, p.b});
  w.insert(w.end(), edges.begin(), edges.end());
  for (const Grid::Tile& t : g.tiles) {
    // Each by its place in the words, so that nothing is multiplied to find it.
    for (const U c : t.corner) w.push_back(points + 2 * c);
    w.push_back(t.parts ? tiles + 5 * t.parts : 0);
  }
  for (const Grid::Point& p : g.points) w.push_back(std::bit_cast<U>(p.level)), w.push_back(std::bit_cast<U>(p.more));
  out.hash = ir::blake3({reinterpret_cast<const std::uint8_t*>(w.data()), w.size() * sizeof(U)});
  return out;
}

}  // namespace palladion::render::patches
