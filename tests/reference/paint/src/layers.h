// The layers of a world made ready to be drawn (world.h): what each needs that is the same at every moment. Of world.cpp, which
// draws their light, and spread.cpp, which draws what they give a finish.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "area.h"
#include "cells.h"
#include "palladion/reference/world.h"
#include "slant.h"

namespace palladion::reference::layers {

using area::Ready;
using area::operator+;
using area::operator*;
using Affine = std::array<double, 6>;

inline Affine after(const Affine& p, const Affine& q) {
  return {p[0] * q[0] + p[2] * q[1], p[1] * q[0] + p[3] * q[1], p[0] * q[2] + p[2] * q[3],
          p[1] * q[2] + p[3] * q[3], p[0] * q[4] + p[2] * q[5] + p[4], p[1] * q[4] + p[3] * q[5] + p[5]};
}
inline P2 on(const Affine& m, P2 p) { return {m[0] * p.x + m[2] * p.y + m[4], m[1] * p.x + m[3] * p.y + m[5]}; }
inline std::optional<Affine> inverse(const Affine& m) {
  const double det = m[0] * m[3] - m[1] * m[2];
  if (!(std::fabs(det) > 0) || !std::isfinite(det)) return std::nullopt;
  const Affine l{m[3] / det, -m[1] / det, -m[2] / det, m[0] / det, 0, 0};
  const P2 o = on(l, {m[4], m[5]});
  return Affine{l[0], l[1], l[2], l[3], -o.x, -o.y};
}

/// The same map by nine numbers.
inline Nine nine(const Affine& m) { return {m[0], m[2], m[4], m[1], m[3], m[5], 0, 0, 1}; }

// ---- a blurred layer: means over a disc -----------------------------------------------------------------------

constexpr int kSide = 32;  // cells along a side of a tile: small, as few pixels need the finer levels

// A tile of cells, each row as its sums from the left: 0, the first cell, the first two and so on.
struct Sums {
  static constexpr std::size_t kBytes = std::size_t(kSide) * (kSide + 1) * 4 * sizeof(double);
  std::once_flag once;
  std::vector<double> v;  // kSide rows of kSide + 1 by four; empty where all are `same`
  Rgba same;
  double most = 0, over = 0;  // the largest channel of any cell, and that over its cover
  std::atomic<std::uint64_t> used = 0;
};

class Lit {  // a layer's picture as light
 public:
  Lit(std::shared_ptr<const Ready> picture, double cell, double near, bool plus)
      : cells_(std::move(picture), {cell, cell}, near, plus ? area::Means::LayerWithPlus : area::Means::Layer, 0.25) {
    static std::atomic<std::int64_t> serial{0};
    serial_ = ++serial;
  }

  // The ellipse of the picture that a disc of the frame covers; lengths in cells of a level.
  struct Disc {
    double high, wide, lean;  // half its height, half its width at the middle, and how far that middle goes along x with y
    Disc(const Affine& back, double radius, double cell) {
      const double l = std::hypot(back[1], back[3]);
      high = l * radius / cell;
      wide = std::fabs(back[0] * back[3] - back[1] * back[2]) / l * radius / cell;
      lean = (back[0] * back[1] + back[2] * back[3]) / (l * l);
    }
    double side() const { return std::fabs(lean) * high + wide; }
  };

  // The mean over the disc about each of n by n points of a square, and over those; the square lies in the frame's pixel (i, j).
  Rgba mean(const Affine& back, double radius, int i, int j, int level, int n) const { return mean(back, radius, i, j, level, n, {double(i), double(j)}, 1); }
  Rgba mean(const Affine& back, double radius, int i, int j, int level, int n, P2 corner, double side) const {
    const double cell = cells_.cell(level).x;
    const Disc d(back, radius, cell);
    const Around* around = about(back, d, i, j, level);
    if (around == nullptr) return {};
    const std::vector<std::shared_ptr<Sums>>& held = around->held;
    if (around->alike) return held.front()->same;
    const std::int64_t x0 = around->key[2], y0 = around->key[4];
    const std::size_t across = std::size_t(around->key[3] - x0 + 1);

    double sum[4] = {}, area = 0;
    const auto quarter = [](double s) {  // the integral of sqrt(1 - s^2) from 0
      s = std::clamp(s, -1.0, 1.0);
      return 0.5 * (s * std::sqrt(1 - s * s) + std::asin(s));
    };
    for (int b = 0; b < n; ++b)
      for (int a = 0; a < n; ++a) {
        const P2 q = on(back, {corner.x + (a + 0.5) / n * side, corner.y + (b + 0.5) / n * side});
        const double cx = q.x / cell, cy = q.y / cell;
        double top = cy - d.high, before = quarter(-1);
        const double end = cy + d.high;
        while (top < end) {
          const double row = std::floor(top), bottom = std::min(row + 1, end);
          const double upto = bottom == end ? quarter(1) : quarter((bottom - cy) / d.high);
          const double half = d.wide * d.high * (upto - before) / (bottom - top);  // on average in this row
          const double middle = cx + d.lean * (0.5 * (top + bottom) - cy);
          const std::int64_t ty = tile_of(row);
          add(sum, &held[std::size_t(ty - y0) * across], x0, int(row - double(ty) * kSide), middle - half, middle + half, bottom - top);
          area += 2 * half * (bottom - top);
          top = bottom;
          before = upto;
        }
      }
    return {sum[0] / area, sum[1] / area, sum[2] / area, sum[3] / area};
  }
  // Whether it is seen that this is the same at all points of the pixel.
  bool even(const Affine& back, double radius, int i, int j, int level) const {
    const Around* around = about(back, Disc(back, radius, cells_.cell(level).x), i, j, level);
    return around == nullptr || around->alike;
  }

  // What no channel of it is above at any point of the pixel; and what none is above over its cover.
  std::array<double, 2> most(const Affine& back, double radius, int i, int j, int level) const {
    std::array<double, 2> out{0, 0};
    if (const Around* around = about(back, Disc(back, radius, cells_.cell(level).x), i, j, level); around != nullptr)
      for (const auto& of : around->held) out = {std::max(out[0], of->most), std::max(out[1], of->over)};
    return out;
  }

 private:
  static std::int64_t tile_of(double v) { return std::int64_t(std::floor(v / kSide)); }
  // The tiles about a pixel's discs, most often those about the pixel before it: threads don't meet at the lock for each.
  struct Around {
    std::array<std::int64_t, 6> key{};  // whose, level, and the first and last by x and by y
    std::vector<std::shared_ptr<Sums>> held;
    bool alike = true;
  };
  const Around* about(const Affine& back, const Disc& d, int i, int j, int level) const {
    const double cell = cells_.cell(level).x;
    P2 low{INFINITY, INFINITY}, high{-INFINITY, -INFINITY};
    for (int k = 0; k < 4; ++k) {
      const P2 q = on(back, {double(i + (k & 1)), double(j + (k >> 1))});
      low = {std::min(low.x, q.x / cell), std::min(low.y, q.y / cell)};
      high = {std::max(high.x, q.x / cell), std::max(high.y, q.y / cell)};
    }
    if (!(std::max({std::fabs(low.x), std::fabs(low.y), std::fabs(high.x), std::fabs(high.y), d.high, d.side()}) < 1e12)) return nullptr;
    const std::int64_t x0 = tile_of(low.x - d.side()), x1 = tile_of(high.x + d.side());
    const std::int64_t y0 = tile_of(low.y - d.high), y1 = tile_of(high.y + d.high);
    thread_local std::array<Around, 8> last;  // of so many layers in turn
    Around& around = last[std::size_t(serial_) % last.size()];
    if (const std::array<std::int64_t, 6> key{serial_, level, x0, x1, y0, y1}; around.key != key) {
      around.key = {};
      around.held.clear();
      around.alike = true;
      for (std::int64_t y = y0; y <= y1; ++y)
        for (std::int64_t x = x0; x <= x1; ++x) {
          around.held.push_back(tile(level, x, y));
          around.alike = around.alike && around.held.back()->v.empty() && around.held.back()->same == around.held.front()->same;
        }
      around.key = key;
    }
    return &around;
  }
  // A row's integral from `from` to `to`, times `by`.
  static void add(double sum[4], const std::shared_ptr<Sums>* tiles, std::int64_t x0, int row, double from, double to, double by) {
    for (std::int64_t t = std::int64_t(std::floor(from / kSide)); double(t) * kSide < to; ++t) {
      const Sums& s = *tiles[t - x0];
      const double a = std::max(from - double(t) * kSide, 0.0), b = std::min(to - double(t) * kSide, double(kSide));
      if (s.v.empty()) {
        const double w = by * (b - a);
        sum[0] += w * s.same.r, sum[1] += w * s.same.g, sum[2] += w * s.same.b, sum[3] += w * s.same.a;
        continue;
      }
      const double* line = &s.v[std::size_t(row) * (kSide + 1) * 4];
      const auto upto = [&](double x, int q) {
        const int k = std::min(int(x), kSide - 1);
        const double* v = line + k * 4 + q;
        return v[0] + (x - k) * (v[4] - v[0]);
      };
      for (int q = 0; q < 4; ++q) sum[q] += by * (upto(b, q) - upto(a, q));
    }
  }
  std::shared_ptr<Sums> tile(int level, std::int64_t tx, std::int64_t ty) const {
    return tiles_.get({level, tx, ty}, [&](Sums& s) {
      area::Tile drawn;
      cells_.draw(drawn, level, tx * kSide, ty * kSide, kSide);
      s.same = drawn.same;
      const auto told = [&](const Rgba& c) {
        const double large = std::max({c.r, c.g, c.b});
        s.most = std::max(s.most, large);
        if (large > 0) s.over = std::max(s.over, c.a > 0 ? large / c.a : INFINITY);
      };
      if (drawn.v.empty()) return told(drawn.same);
      std::for_each(drawn.v.begin(), drawn.v.end(), told);
      s.v.assign(std::size_t(kSide) * (kSide + 1) * 4, 0);
      for (std::size_t y = 0; y < std::size_t(kSide); ++y)
        for (std::size_t x = 0; x < std::size_t(kSide); ++x) {
          const Rgba& c = drawn.v[y * kSide + x];
          double* v = &s.v[(y * (kSide + 1) + x) * 4];
          v[4] = v[0] + c.r, v[5] = v[1] + c.g, v[6] = v[2] + c.b, v[7] = v[3] + c.a;
        }
    });
  }
  std::int64_t serial_;  // no two share one
  area::Cells cells_;
  mutable area::Tiles<Sums> tiles_;
};

// ---- all of them ---------------------------------------------------------------------------------------------

struct Layer {
  const WorldLayer* of;   // of a drawing of several, the first
  std::size_t index = 0;  // in the world, or after all of its layers a drawing's
  bool alone = true;      // it is one layer, whose opacity, brightness and blend are laid on it here
  bool through = false;   // of a drawing: it is how much of each channel that lets through
  std::shared_ptr<const Ready> ready;
  std::unique_ptr<Lit> lit;
  std::unique_ptr<Slant> slant;  // of one on a plane
  bool plus = false, moves = false;
  double blurred = 0;   // blurred_part
  double fast = 0;      // the pixels it moves by at most, over the shutter
  int points = 2;       // of a pixel, along each side, at level 0
  int moments = 1;      // at level 0
};

/// What is drawn of a world: refuses what isn't.
struct Set {
  std::vector<Layer> layers;                       // the drawings on planes, then the upright ones from the back
  std::vector<std::vector<std::size_t>> by_plane;  // as `drawings` has them
  std::vector<std::optional<Slant::Sheet>> each;   // by layer of the world, with all that it does by itself; nothing of one that shows nothing
  bool planes = false;                             // whether any is seen on one
  bool moves = false;
  int moments = 1;                                 // so many of the shutter are looked at first
  explicit Set(const World& world);
};
/// A picture's draws where a map from the frame, `back`, finds them, by the frame's pixels; its regions are there without their contours,
Ready laid(const Ready& picture, const Affine& back, int width, int height);
/// each of which that map's inverse `to` lays down so.
std::vector<area::Edge> laid(const Region& region, const Affine& to, const Affine& back, int width, int height, int level);
/// A leaning layer's plane: that of the last one down of those on which it lies.
Plane plane_of(const World& world, const WorldLayer& of);

}  // namespace palladion::reference::layers
