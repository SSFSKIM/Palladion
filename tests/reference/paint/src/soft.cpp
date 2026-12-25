#include "soft.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "cells.h"

namespace palladion::reference::soft {
namespace {

using area::Cells;
using area::kTile;
using area::Ready;
using area::Tile;
using area::Tiles;
using area::operator+;
using area::operator*;

constexpr int kSide = kTile + 3;   // of a spread tile, which has one or two more for the cubic
constexpr double kReach = 5;       // sigmas; past them lies 6e-7 of the Gaussian, which the rest makes up for

}  // namespace

struct Field::Impl {
  Cells source;
  std::array<double, 2> sigma;
  bool light;
  std::uint64_t serial;  // no two fields share one
  mutable Tiles<Tile> drawn, spread;  // the source's cells, and what the Gaussian makes of them

  Impl(std::shared_ptr<const Ready> ready, std::array<double, 2> s, bool l, std::uint64_t n)
      : source(std::move(ready), {s[0] / cells(0), s[1] / cells(0)}, 2e-4 * std::min(s[0], s[1]), l ? area::Means::Light : area::Means::Encoded, 1),
        sigma(s), light(l), serial(n) {}

  static int cells(int level) { return 8 << level; }  // a sigma
  // One of so many cells, along x and y, is worked out: at an eighth of a sigma apart, less from level 2 on, the cubic
  // between them is off by 0.002 codes at most, which no level tells.
  static int stride(int level) { return 1 << ((level + 1) / 2); }

  // The tile whose first value is of the cell before its first, spread.
  void make(Tile& tile, int level, std::int64_t tx, std::int64_t ty) const {
    const int per = cells(level), reach = int(std::ceil(kReach * per)), step = stride(level);
    const int side = (kSide - 1) * step + 1 + 2 * reach;
    // The drawn tiles that its cells and those within reach of them lie in.
    const int around = (reach + step + kTile - 1) / kTile, first = around * kTile - step - reach, n = (first + side - 1) / kTile + 1;
    const std::int64_t cx = (tx * step - around) * kTile, cy = (ty * step - around) * kTile;  // the first of those tiles' cells
    if (const P2 cell{sigma[0] / per, sigma[1] / per}, low{double(cx + first) * cell.x, double(cy + first) * cell.y};
        source.alike(level, low, low + P2{side * cell.x, side * cell.y})) {
      source.draw(tile, level, cx + first, cy + first, 1);  // all of it is alike
      return;
    }
    std::vector<std::shared_ptr<Tile>> around_it;
    for (int y = 0; y < n; ++y)
      for (int x = 0; x < n; ++x) {
        const std::array<std::int64_t, 3> key{level, tx * step - around + x, ty * step - around + y};
        around_it.push_back(drawn.get(key, [&](Tile& t) { source.draw(t, level, key[1] * kTile, key[2] * kTile, kTile); }));
      }
    if (std::all_of(around_it.begin(), around_it.end(), [&](const auto& t) { return t->v.empty() && t->same == around_it.front()->same; })) {
      tile.same = around_it.front()->same;
      return;
    }

    std::vector<double> weight(std::size_t(2 * reach + 1));
    double sum = 0;
    for (int k = -reach; k <= reach; ++k) {
      const double a = (k - 0.5) / per / std::sqrt(2.0), b = (k + 0.5) / per / std::sqrt(2.0);
      sum += weight[std::size_t(k + reach)] = 0.5 * (std::erf(b) - std::erf(a));
    }
    for (double& w : weight) w /= sum;

    // Row by row: along x into kSide columns, and each row's share into the rows it reaches.
    std::vector<Rgba> line(static_cast<std::size_t>(side)), across(kSide);
    tile.v.resize(std::size_t(kSide) * kSide);
    for (int j = 0; j < side; ++j) {
      const int row = (first + j) / kTile, in_row = (first + j) % kTile;
      for (int i = 0; i < side; ++i) {
        const Tile& t = *around_it[std::size_t(row * n + (first + i) / kTile)];
        line[std::size_t(i)] = t.v.empty() ? t.same : t.v[std::size_t(in_row * kTile + (first + i) % kTile)];
      }
      if (std::all_of(line.begin(), line.end(), [](const Rgba& v) { return v == Rgba{}; })) continue;
      for (int i = 0; i < kSide; ++i) {
        Rgba v;
        for (int k = 0; k <= 2 * reach; ++k) {
          const double w = weight[std::size_t(k)];
          const Rgba& c = line[std::size_t(i * step + k)];
          v.r += w * c.r;
          v.g += w * c.g;
          v.b += w * c.b;
          v.a += w * c.a;
        }
        across[std::size_t(i)] = v;
      }
      for (int y = std::max(0, (j - 2 * reach + step - 1) / step); y <= std::min(kSide - 1, j / step); ++y) {
        const double w = weight[std::size_t(j - y * step)];
        for (int i = 0; i < kSide; ++i) {
          Rgba& o = tile.v[std::size_t(y) * kSide + std::size_t(i)];
          o = o + w * across[std::size_t(i)];
        }
      }
    }
  }

  std::shared_ptr<Tile> tile(int level, std::int64_t tx, std::int64_t ty) const {
    // The last few that this thread read.
    struct Last {
      std::uint64_t serial = 0;
      std::array<std::int64_t, 3> key{};
      std::shared_ptr<Tile> tile;
    };
    thread_local std::array<Last, 4> last;
    const std::array<std::int64_t, 3> key{level, tx, ty};
    Last& mine = last[std::size_t((tx & 1) + 2 * (ty & 1))];
    if (mine.serial == serial && mine.key == key) return mine.tile;
    auto t = spread.get(key, [&](Tile& made) { make(made, level, tx, ty); });
    mine = {serial, key, t};
    return t;
  }
};

Field::Field(std::shared_ptr<const Picture> source, std::array<double, 2> sigma, bool light) {
  static std::atomic<std::uint64_t> serial{0};
  impl_ = std::make_unique<Impl>(std::make_shared<const Ready>(*source, 2e-4 * std::min(sigma[0], sigma[1])), sigma, light, ++serial);
}
Field::~Field() = default;

double Field::sigmas(P2 low, P2 high) const {
  const auto& s = impl_->sigma;
  const double most = std::max((high.x - low.x) / s[0], (high.y - low.y) / s[1]);
  if (!(most > 2)) return most;
  // Farther than this from every edge the blurred picture is as its source.
  const P2 reach{(kReach + 1) * s[0], (kReach + 1) * s[1]};
  return impl_->source.alike(0, low - reach, high + reach) ? 0 : most;
}

bool Field::reaches(P2 low, P2 high) const {
  const Impl& m = *impl_;
  const auto [first, last] = m.source.bounds();
  // A cell or two more for the cubic and for the chords.
  const P2 reach{(kReach + 1) * m.sigma[0], (kReach + 1) * m.sigma[1]};
  return high.x > first.x - reach.x && low.x < last.x + reach.x && high.y > first.y - reach.y && low.y < last.y + reach.y;
}

Rgba Field::at(P2 p, int level) const {
  const Impl& m = *impl_;
  level = std::min(level, 8);
  const int per = Impl::cells(level), step = Impl::stride(level);
  // From the centre of cell 0, in units of the cells that are worked out.
  const double u = (p.x / m.sigma[0] * per - 0.5) / step, v = (p.y / m.sigma[1] * per - 0.5) / step;
  if (!(std::fabs(u) < 1e15 && std::fabs(v) < 1e15)) return {};
  const std::int64_t i = std::int64_t(std::floor(u)), j = std::int64_t(std::floor(v));
  const auto down = [](std::int64_t a) { return a >= 0 ? a / kTile : -((-a + kTile - 1) / kTile); };
  const std::int64_t tx = down(i), ty = down(j);
  const auto tile = m.tile(level, tx, ty);
  if (tile->v.empty()) return m.light ? area::from_light(tile->same) : tile->same;
  // Lagrange's cubic through cells -1, 0, 1 and 2.
  const auto cubic = [](double t) {
    return std::array<double, 4>{-t * (t - 1) * (t - 2) / 6, (t + 1) * (t - 1) * (t - 2) / 2, -(t + 1) * t * (t - 2) / 2,
                                 (t + 1) * t * (t - 1) / 6};
  };
  const auto wx = cubic(u - double(i)), wy = cubic(v - double(j));
  const std::size_t x0 = std::size_t(i - tx * kTile), y0 = std::size_t(j - ty * kTile);
  Rgba sum;
  for (std::size_t b = 0; b < 4; ++b)
    for (std::size_t a = 0; a < 4; ++a) sum = sum + (wx[a] * wy[b]) * tile->v[(y0 + b) * kSide + x0 + a];
  return m.light ? area::from_light(sum) : sum;
}

}  // namespace palladion::reference::soft
