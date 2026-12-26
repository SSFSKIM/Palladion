#include "palladion/reference/world.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <optional>

#include "area.h"
#include "cells.h"
#include "order.h"
#include "rays.h"
#include "slant.h"

namespace palladion::reference {
namespace {

using area::Ready;
using area::Window;
using area::operator+;
using area::operator*;
using Affine = std::array<double, 6>;

Affine after(const Affine& p, const Affine& q) {
  return {p[0] * q[0] + p[2] * q[1], p[1] * q[0] + p[3] * q[1], p[0] * q[2] + p[2] * q[3],
          p[1] * q[2] + p[3] * q[3], p[0] * q[4] + p[2] * q[5] + p[4], p[1] * q[4] + p[3] * q[5] + p[5]};
}
P2 on(const Affine& m, P2 p) { return {m[0] * p.x + m[2] * p.y + m[4], m[1] * p.x + m[3] * p.y + m[5]}; }
std::optional<Affine> inverse(const Affine& m) {
  const double det = m[0] * m[3] - m[1] * m[2];
  if (!(std::fabs(det) > 0) || !std::isfinite(det)) return std::nullopt;
  const Affine l{m[3] / det, -m[1] / det, -m[2] / det, m[0] / det, 0, 0};
  const P2 o = on(l, {m[4], m[5]});
  return Affine{l[0], l[1], l[2], l[3], -o.x, -o.y};
}
using mix::stretch;

// ---- a blurred layer: means over a disc -----------------------------------------------------------------------

constexpr int kTile = 32;  // cells along a side of a tile: small, as few pixels need the finer levels

// A tile of cells, each row as its sums from the left: 0, the first cell, the first two and so on.
struct Sums {
  static constexpr std::size_t kBytes = std::size_t(kTile) * (kTile + 1) * 4 * sizeof(double);
  std::once_flag once;
  std::vector<double> v;  // kTile rows of kTile + 1 by four; empty where all are `same`
  Rgba same;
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

  // The mean over the disc about each of n by n points of the frame's pixel (i, j), and over those.
  Rgba mean(const Affine& back, double radius, int i, int j, int level, int n) const {
    const double cell = cells_.cell(level).x;
    const Disc d(back, radius, cell);
    P2 low{INFINITY, INFINITY}, high{-INFINITY, -INFINITY};
    for (int k = 0; k < 4; ++k) {
      const P2 q = on(back, {double(i + (k & 1)), double(j + (k >> 1))});
      low = {std::min(low.x, q.x / cell), std::min(low.y, q.y / cell)};
      high = {std::max(high.x, q.x / cell), std::max(high.y, q.y / cell)};
    }
    const auto tile_of = [](double v) { return std::int64_t(std::floor(v / kTile)); };
    if (!(std::max({std::fabs(low.x), std::fabs(low.y), std::fabs(high.x), std::fabs(high.y), d.high, d.side()}) < 1e12)) return {};
    const std::int64_t x0 = tile_of(low.x - d.side()), x1 = tile_of(high.x + d.side());
    const std::int64_t y0 = tile_of(low.y - d.high), y1 = tile_of(high.y + d.high);
    const std::size_t across = std::size_t(x1 - x0 + 1);
    // The tiles about it, most often those about the pixel before it: threads don't meet at the lock for each.
    struct Around {
      std::array<std::int64_t, 6> key{};
      std::vector<std::shared_ptr<Sums>> held;
      bool alike = true;
    };
    thread_local Around around;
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
    const std::vector<std::shared_ptr<Sums>>& held = around.held;
    if (around.alike) return held.front()->same;

    double sum[4] = {}, area = 0;
    const auto quarter = [](double s) {  // the integral of sqrt(1 - s^2) from 0
      s = std::clamp(s, -1.0, 1.0);
      return 0.5 * (s * std::sqrt(1 - s * s) + std::asin(s));
    };
    for (int b = 0; b < n; ++b)
      for (int a = 0; a < n; ++a) {
        const P2 q = on(back, {i + (a + 0.5) / n, j + (b + 0.5) / n});
        const double cx = q.x / cell, cy = q.y / cell;
        double top = cy - d.high, before = quarter(-1);
        const double end = cy + d.high;
        while (top < end) {
          const double row = std::floor(top), bottom = std::min(row + 1, end);
          const double upto = bottom == end ? quarter(1) : quarter((bottom - cy) / d.high);
          const double half = d.wide * d.high * (upto - before) / (bottom - top);  // on average in this row
          const double middle = cx + d.lean * (0.5 * (top + bottom) - cy);
          const std::int64_t ty = tile_of(row);
          add(sum, &held[std::size_t(ty - y0) * across], x0, int(row - double(ty) * kTile), middle - half, middle + half, bottom - top);
          area += 2 * half * (bottom - top);
          top = bottom;
          before = upto;
        }
      }
    return {sum[0] / area, sum[1] / area, sum[2] / area, sum[3] / area};
  }

 private:
  // A row's integral from `from` to `to`, times `by`.
  static void add(double sum[4], const std::shared_ptr<Sums>* tiles, std::int64_t x0, int row, double from, double to, double by) {
    for (std::int64_t t = std::int64_t(std::floor(from / kTile)); double(t) * kTile < to; ++t) {
      const Sums& s = *tiles[t - x0];
      const double a = std::max(from - double(t) * kTile, 0.0), b = std::min(to - double(t) * kTile, double(kTile));
      if (s.v.empty()) {
        const double w = by * (b - a);
        sum[0] += w * s.same.r, sum[1] += w * s.same.g, sum[2] += w * s.same.b, sum[3] += w * s.same.a;
        continue;
      }
      const double* line = &s.v[std::size_t(row) * (kTile + 1) * 4];
      const auto upto = [&](double x, int q) {
        const int k = std::min(int(x), kTile - 1);
        const double* v = line + k * 4 + q;
        return v[0] + (x - k) * (v[4] - v[0]);
      };
      for (int q = 0; q < 4; ++q) sum[q] += by * (upto(b, q) - upto(a, q));
    }
  }
  std::shared_ptr<Sums> tile(int level, std::int64_t tx, std::int64_t ty) const {
    return tiles_.get({level, tx, ty}, [&](Sums& s) {
      area::Tile drawn;
      cells_.draw(drawn, level, tx * kTile, ty * kTile, kTile);
      s.same = drawn.same;
      if (drawn.v.empty()) return;
      s.v.assign(std::size_t(kTile) * (kTile + 1) * 4, 0);
      for (std::size_t y = 0; y < std::size_t(kTile); ++y)
        for (std::size_t x = 0; x < std::size_t(kTile); ++x) {
          const Rgba& c = drawn.v[y * kTile + x];
          double* v = &s.v[(y * (kTile + 1) + x) * 4];
          v[4] = v[0] + c.r, v[5] = v[1] + c.g, v[6] = v[2] + c.b, v[7] = v[3] + c.a;
        }
    });
  }
  std::int64_t serial_;  // no two share one
  area::Cells cells_;
  mutable area::Tiles<Sums> tiles_;
};

// ---- a sharp layer: the picture's pixels where a map lays it down ------------------------------------------------

class Laid {
 public:
  Laid(const std::shared_ptr<const Ready>& picture, const Affine& to, const Affine& back, int width, int height, int level) {
    Picture p;
    p.width = width;
    p.height = height;
    p.above_white = picture->picture.above_white;
    p.groups = picture->picture.groups;
    p.draws = picture->picture.draws;
    for (Draw& d : p.draws) d.paint.to_gradient = after(d.paint.to_gradient, back), d.to_edge = after(d.to_edge, back);
    const std::vector<Region>& regions = picture->picture.regions;
    p.regions.resize(regions.size());  // only what fills them is asked for
    for (std::size_t r = 0; r < regions.size(); ++r) p.regions[r].stroke = regions[r].stroke, p.regions[r].even_odd = regions[r].even_odd;
    OverlayOptions options;
    options.threads = 1;
    window_ = std::make_unique<Window>(std::make_shared<const Ready>(std::move(p), 0, picture.get()), options);
    std::array<double, 4> box{INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (int k = 0; k < 4; ++k) {
      const P2 q = on(back, {k & 1 ? width + 1.0 : -1.0, k >> 1 ? height + 1.0 : -1.0});
      box = {std::min(box[0], q.x), std::min(box[1], q.y), std::max(box[2], q.x), std::max(box[3], q.y)};
    }
    auto made = std::make_unique<Window::Level>();
    made->outlines.resize(regions.size());
    for (std::size_t r = 0; r < regions.size(); ++r) {
      made->outlines[r].edges = outline::edges(regions[r], area::chord_tolerance(level) / stretch(to), box, [&](std::vector<P2>& q) {
        for (P2& p : q) p = on(to, p);
      });
      made->outlines[r].index(height);
    }
    window_->levels[level] = std::move(made);
  }
  const Window& window() const { return *window_; }

 private:
  std::unique_ptr<Window> window_;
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
  // Of one that stands still, at this level: its pixels, and which are there.
  std::vector<Rgba> kept;
  std::vector<std::uint8_t> there;
  std::vector<Slant::Even> even;  // and of one on a plane whether all of a pixel is the same
};

}  // namespace

std::array<double, 6> seen_at(const WorldLayer& layer, double s) {
  std::array<double, 6> m;
  for (std::size_t k = 0; k < 6; ++k)
    m[k] = layer.seen[0][k] * (1 - s) * (1 - 2 * s) + layer.seen[1][k] * 4 * s * (1 - s) + layer.seen[2][k] * s * (2 * s - 1);
  return m;
}

double blurred_part(double blur) { return std::clamp(blur / 0.7 - 1, 0.0, 1.0); }

bool adds_light(const Picture& p) {
  const auto masked = [&](std::uint32_t g) {
    for (; g != 0; g = p.groups[g].parent)
      if (p.groups[g].is_mask) return true;
    return p.groups[0].is_mask;
  };
  for (std::uint32_t g = 0; g < p.groups.size(); ++g)
    if (p.groups[g].blend == Blend::Plus && !masked(g)) return true;
  return std::any_of(p.draws.begin(), p.draws.end(), [&](const Draw& d) { return !masked(d.group) && d.paint.source && adds_light(*d.paint.source); });
}

WorldImage draw_layers(const World& world, OverlayOptions options, const std::uint8_t* only) {
  const int width = world.width, height = world.height;
  const std::size_t pixels = std::size_t(width) * std::size_t(height);
  std::vector<Layer> layers;
  bool planes = false;
  // A leaning layer's plane is that of the last one down of those on which it lies.
  const auto plane_of = [&](const WorldLayer& of) {
    const WorldLayer* top = &of;
    while (of.leans() && top->ground) top = &world.layers[*top->ground];
    Plane plane = *of.plane;
    plane.seen = top->plane->seen;
    return plane;
  };
  for (const WorldLayer& of : world.layers) {
    const auto refuse = [&](const char* what) { throw Refused("node " + std::to_string(of.node) + ": " + what); };
    if (of.blend != Blend::Normal && of.blend != Blend::Plus && of.blend != Blend::Multiply)
      refuse("a layer in the world that blends otherwise than by Normal, Plus or Multiply");
    const WorldLayer* top = &of;
    for (std::size_t steps = 0; top->ground; ++steps) {
      if (*top->ground >= world.layers.size() || !world.layers[*top->ground].leans() || steps > world.layers.size()) refuse("it stands or lies on what is no plane");
      top = &world.layers[*top->ground];
    }
    if (of.ground && !of.leans() && of.blend == Blend::Multiply) refuse("it stands on a ground and blends by Multiply");
  }
  const std::vector<std::vector<std::size_t>> by_plane = drawings(world);
  const auto empty = [](const WorldLayer& of) { return of.picture->draws.empty() || !(of.opacity > 0); };
  const auto sheet = [&](const WorldLayer& of) {
    const Plane plane = plane_of(of);
    const bool ends_softly = std::any_of(of.picture->draws.begin(), of.picture->draws.end(), [](const Draw& d) { return d.edge != nullptr; });
    return Slant::Sheet{std::make_shared<const Ready>(*of.picture, area::chord_tolerance(0) / (ends_softly ? Slant::largest(plane, width, height) : 1)), plane,
                        1, 1, Blend::Normal, adds_light(*of.picture)};
  };
  const auto lean = [&](const std::vector<Slant::Sheet>& sheets, Layer l) {
    l.slant = std::make_unique<Slant>(sheets, width, height, l.through);
    if (!l.slant->seen()) return;
    l.moves = l.slant->moves();
    l.moments = l.slant->moments();
    planes = true;
    layers.push_back(std::move(l));
  };
  std::vector<std::optional<Slant::Sheet>> each(world.layers.size());  // for the rays, with all that each does by itself
  const auto alone = [&](const WorldLayer& of, Slant::Sheet sheet) {
    sheet.opacity = of.opacity, sheet.brightness = of.brightness, sheet.blend = of.blend;
    each[std::size_t(&of - world.layers.data())] = std::move(sheet);
  };
  for (std::size_t d = 0; d < by_plane.size(); ++d) {
    std::vector<Slant::Sheet> sheets;
    std::vector<const WorldLayer*> of;
    for (const std::size_t k : by_plane[d])
      if (const WorldLayer& layer = world.layers[k]; !empty(layer)) of.push_back(&layer), sheets.push_back(sheet(layer)), alone(layer, sheets.back());
    if (of.empty()) continue;
    const auto one = [&](bool through) {
      Layer l;
      l.of = of.front(), l.index = world.layers.size() + d, l.alone = of.size() == 1, l.through = through;
      return l;
    };
    for (std::size_t k = 0; of.size() > 1 && k < of.size(); ++k) sheets[k].opacity = of[k]->opacity, sheets[k].brightness = of[k]->brightness, sheets[k].blend = of[k]->blend;
    lean(sheets, one(false));
    if (of.size() > 1 && std::any_of(of.begin(), of.end(), [](const WorldLayer* l) { return l->blend == Blend::Multiply; })) lean(sheets, one(true));
  }
  for (const WorldLayer& of : world.layers) {
    if (empty(of) || of.leans()) continue;
    Layer l;
    l.of = &of;
    l.index = std::size_t(&of - world.layers.data());
    if (of.plane) {
      const Slant::Sheet on = sheet(of);
      alone(of, on);
      lean({on}, std::move(l));
      continue;
    }
    const auto back = inverse(of.seen[1]);
    if (!back) {
      if (of.seen[0] == of.seen[1] && of.seen[1] == of.seen[2]) continue;  // seen edge on
      throw Refused("node " + std::to_string(of.node) + ": a layer in the world that turns through its own edge");
    }
    l.moves = !(of.seen[0] == of.seen[1] && of.seen[1] == of.seen[2]);
    l.plus = adds_light(*of.picture);
    l.blurred = blurred_part(of.blur);
    l.ready = std::make_shared<const Ready>(*of.picture, area::chord_tolerance(0) / std::max(1.0, stretch(of.seen[1])));
    alone(of, {l.ready, {}, 1, 1, Blend::Normal, l.plus});
    if (l.moves)
      for (int k = 0; k < 4; ++k) {
        const P2 q = on(*back, {k & 1 ? double(width) : 0.0, k >> 1 ? double(height) : 0.0});
        double way = 0;
        P2 at = on(seen_at(of, 0), q);
        for (int s = 1; s <= 16; ++s) {
          const P2 next = on(seen_at(of, s / 16.0), q);
          way += std::hypot(next.x - at.x, next.y - at.y);
          at = next;
        }
        l.fast = std::max(l.fast, way);
      }
    if (l.blurred > 0) {
      const double cell = std::exp2(std::round(std::log2(std::clamp(of.blur / 4, 0.125, of.blur < 12 ? 0.5 : 1.0))));
      const double large = stretch(of.seen[1]);
      l.lit = std::make_unique<Lit>(l.ready, cell / large, area::chord_tolerance(0) / large, l.plus);
      l.points = of.blur < 2 ? 4 : of.blur < 6 ? 2 : 1;
    }
    if (l.moves) {
      const double apart = l.blurred < 1 ? 0.5 : std::max(0.5, of.blur / 6);  // pixels, between two moments
      l.moments = std::max(2, int(std::ceil(l.fast / apart)));
    }
    layers.push_back(std::move(l));
  }

  WorldImage out;
  out.width = width;
  out.height = height;
  out.light.assign(pixels * 3, 0);
  out.error.assign(pixels * 3, 0);
  out.level.assign(pixels, 0);
  std::vector<std::uint8_t> wanted(pixels, 1), unsure(pixels, 0);
  // With the pixels asked for, those beside them, whose changes count for them too.
  const auto beside = [&](std::size_t p, auto&& fn) {  // p itself and the eight about it
    const int x = int(p % std::size_t(width)), y = int(p / std::size_t(width));
    for (int j = std::max(0, y - 1); j <= std::min(height - 1, y + 1); ++j)
      for (int i = std::max(0, x - 1); i <= std::min(width - 1, x + 1); ++i) fn(std::size_t(j) * std::size_t(width) + std::size_t(i));
  };
  if (only != nullptr) {
    std::fill(wanted.begin(), wanted.end(), std::uint8_t(0));
    for (std::size_t p = 0; p < pixels; ++p)
      if (only[p] != 0) beside(p, [&](std::size_t q) { wanted[q] = 1; });
  }
  const std::array<double, 3> behind{area::decoded(world.background[0]), area::decoded(world.background[1]), area::decoded(world.background[2])};
  int first = 1;
  for (const Layer& l : layers) first = std::max(first, l.moments);
  const bool moves = std::any_of(layers.begin(), layers.end(), [](const Layer& l) { return l.moves; });
  std::optional<Rays> by_ray;
  if (planes) by_ray.emplace(world, by_plane, std::move(each));
  // The pixels that took rays of their own, at any moment.
  std::vector<std::uint8_t> took(planes ? pixels : 0, 0);
  std::vector<double> off(planes ? pixels : 0, 0);  // of a pixel's order, what no halving takes away

  // Five things are halved, each on its own: the time between moments, the cells and chords, the distance of the points of a
  // pixel that a disc is taken about, the cells and chords of Rays, and what the places of the lens stand for that it looks
  // through. The light of the pixels in `wanted`, so many times halved:
  constexpr std::size_t kThings = 5;
  using Halved = std::array<int, kThings>;
  enum { Time, Cells, Points, RayCells, Places };
  Halved kept{-1, -1, -1, -1, -1};
  struct Drawn {
    std::vector<double> light;
    std::vector<double> places;  // in codes, how far the light may be from that of all places of the lens; empty without planes
    std::vector<double> first;   // the light by the first part of those places; empty where it is `light`
  };
  const auto render = [&](const Halved& h, bool one_part = false) -> Drawn {
    const int moments = moves ? first << h[Time] : 1;
    std::vector<double> light(pixels * 3, 0);
    const bool again = kept[Cells] != h[Cells] || kept[Points] != h[Points];
    kept = h;
    for (Layer& l : layers) {
      if (l.moves || !again) continue;
      l.kept.resize(pixels);
      if (l.slant) l.even.resize(pixels);
      l.there.assign(pixels, 0);
    }
    std::vector<std::unique_ptr<Laid>> laid(layers.size());
    std::vector<Affine> backs(layers.size());
    std::vector<std::optional<Stance>> stances(world.layers.size());
    std::vector<std::optional<Slant::Now>> slants(layers.size());
    std::vector<double> rays(off.size(), 0);
    constexpr std::size_t parts = Rays::kParts;
    std::vector<double> by_part(planes ? pixels * 3 * parts : 0, 0);  // of the pixels with rays of their own, over all moments
    for (int moment = 0; moment < moments; ++moment) {
      const double s = moves ? (moment + 0.5) / moments : 0.5;
      std::optional<Order> order;
      if (planes) {
        for (std::size_t k = 0; k < world.layers.size(); ++k) {
          if (world.layers[k].leans()) stances[k] = Stance::at(plane_of(world.layers[k]), s);
        }
        order.emplace(world, by_plane, stances, s);
      }
      area::parallel_for(int(layers.size()), options.threads, [&](int k) {
        const Layer& l = layers[std::size_t(k)];
        if (moment > 0 && !l.moves) return;
        if (l.slant) {
          slants[std::size_t(k)] = l.slant->at(s);
          return;
        }
        const Affine to = l.moves ? seen_at(*l.of, s) : l.of->seen[1];
        const auto back = inverse(to);
        if (!back) throw Refused("node " + std::to_string(l.of->node) + ": a layer in the world that turns through its own edge");
        backs[std::size_t(k)] = *back;
        if (l.blurred < 1) laid[std::size_t(k)] = std::make_unique<Laid>(l.ready, to, *back, width, height, h[Cells]);
      });
      std::vector<std::vector<Rays::Pixel>> asked(planes ? std::size_t(height) : 0);  // by row
      area::parallel_for_rows(height, options.threads, [&](int j) {
        const std::size_t at = std::size_t(j) * std::size_t(width), w = std::size_t(width);
        std::vector<std::uint8_t> open(wanted.begin() + std::ptrdiff_t(at), wanted.begin() + std::ptrdiff_t(at + w));
        if (std::none_of(open.begin(), open.end(), [](std::uint8_t v) { return v != 0; })) return;
        std::vector<Rgba> line(w);
        std::vector<std::array<double, 3>> sum(w, {0, 0, 0}), left(w, {1, 1, 1});
        std::vector<std::uint8_t> need;
        std::vector<Rgba> all(planes ? layers.size() * w : 0);  // of the row, by layer
        std::vector<Slant::Even> even(all.size(), {true, true});
        for (std::size_t k = layers.size(); k-- > 0;) {
          Layer& l = layers[k];
          Rgba* v = line.data();
          need = open;
          if (!l.moves) {
            v = &l.kept[at];
            for (std::size_t i = 0; i < w; ++i) {
              need[i] = open[i] != 0 && l.there[at + i] == 0;
              l.there[at + i] |= open[i];
            }
          }
          if (std::any_of(need.begin(), need.end(), [](std::uint8_t n) { return n != 0; })) {
            std::vector<Rgba> sharp;
            if (!l.slant && l.blurred < 1) {
              sharp.resize(w);
              const Window& window = laid[k]->window();
              Window::Work work(window);
              window.row(work, h[Cells], j, false, need.data(), sharp.data(), [&](int i) { unsure[at + std::size_t(i)] = 1; });
            }
            for (std::size_t i = 0; i < w; ++i) {
              if (need[i] == 0) continue;
              Rgba c;
              if (l.slant) {
                if (slants[k]) c = l.slant->mean(*slants[k], int(i), j, h[Cells], &even[k * w + i]);
                if (!l.moves) l.even[at + i] = even[k * w + i];
              } else if (l.blurred < 1) {
                c = (1 - l.blurred) * area::layer_light(sharp[i], l.plus);
              }
              if (l.blurred > 0) c = c + l.blurred * l.lit->mean(backs[k], 0.5 * l.of->blur, int(i), j, h[Cells], l.points << h[Points]);
              const double a = l.alone ? l.of->opacity : 1, b = l.alone ? a * l.of->brightness : 1;
              v[i] = {b * c.r, b * c.g, b * c.b, a * c.a};
            }
          }
          if (planes) {
            std::copy_n(v, w, &all[k * w]);
            if (l.slant && !l.moves) std::copy_n(&l.even[at], w, &even[k * w]);
            continue;
          }
          for (std::size_t i = 0; i < w; ++i) {
            if (open[i] == 0) continue;
            const double c[3] = {v[i].r, v[i].g, v[i].b};
            bool shut = true;
            for (std::size_t q = 0; q < 3; ++q) {
              if (l.of->blend != Blend::Multiply) sum[i][q] += left[i][q] * c[q];
              if (l.of->blend != Blend::Plus) left[i][q] *= 1 - v[i].a + (l.of->blend == Blend::Multiply ? c[q] : 0);
              shut = shut && left[i][q] == 0;
            }
            if (shut) open[i] = 0;
          }
        }
        if (planes) {
          std::vector<Shown> of(world.layers.size() + by_plane.size());
          std::vector<Slant::Even> alike(of.size());
          std::vector<std::size_t> passed;
          for (std::size_t i = 0; i < w; ++i) {
            if (open[i] == 0) continue;
            for (std::size_t k = 0; k < layers.size(); ++k) {
              const Layer& l = layers[k];
              const Rgba& c = all[k * w + i];
              Shown& is = of[l.index];
              const std::array<double, 3> color{c.r, c.g, c.b};
              const Blend blend = l.alone ? l.of->blend : Blend::Normal;
              const Slant::Even& same = even[k * w + i];
              if (!l.through) alike[l.index] = same;
              if (blend == Blend::Multiply) alike[l.index].cover = same.light && same.cover;
              if (l.through) {  // it comes after the light of the same; without an alpha there is nothing of it now
                if (c.a > 0) is.through = color, alike[l.index].cover = same.light;
              } else if (blend == Blend::Multiply) {
                for (std::size_t q = 0; q < 3; ++q) is.light[q] = 0, is.through[q] = 1 - c.a + color[q];
              } else {
                is.light = color, is.through.fill(blend == Blend::Plus ? 1 : 1 - c.a);
              }
            }
            left[i] = {0, 0, 0};
            if (order->by_rays(int(i), j, of, alike, passed)) {
              asked[std::size_t(j)].push_back({at + i, of, passed});
              took[at + i] = 1;
            } else {
              sum[i] = order->light(int(i), j, of, behind, rays[at + i]);
            }
          }
        }
        for (std::size_t i = 0; i < w; ++i)
          for (std::size_t q = 0; q < 3; ++q) light[(at + i) * 3 + q] += (sum[i][q] + left[i][q] * behind[q]) / moments;
      });
      std::vector<Rays::Pixel> all;
      for (auto& row : asked) std::move(row.begin(), row.end(), std::back_inserter(all));
      if (all.empty()) continue;
      const std::vector<double> met = by_ray->light(*order, stances, s, moment, moments, all, behind, h[RayCells], h[Places], one_part, options.threads);
      for (std::size_t k = 0; k < all.size(); ++k)
        for (std::size_t v = 0; v < 3 * parts; ++v) by_part[all[k].at * 3 * parts + v] += met[k * 3 * parts + v] / moments;
    }
    for (std::size_t p = 0; p < off.size(); ++p) off[p] = std::max(off[p], rays[p] / moments);
    std::vector<double> places(off.size(), 0), first = light;
    for (std::size_t p = 0; p < places.size(); ++p)
      for (std::size_t q = 0; q < 3; ++q) {
        double mean = 0, squares = 0;
        first[p * 3 + q] += by_part[p * parts * 3 + q];
        for (std::size_t k = 0; k < parts; ++k) mean += by_part[(p * parts + k) * 3 + q] / double(parts);
        for (std::size_t k = 0; k < parts; ++k) squares += std::pow(by_part[(p * parts + k) * 3 + q] - mean, 2);
        double& v = light[p * 3 + q];
        // Twice what the mean of so many parts would be off by if each were off as it likes; evenly spread they are nearer.
        const double by = 2 * std::sqrt(squares / double(parts * (parts - 1)));
        if (by > 0) places[p] = std::max(places[p], 255 * (area::encoded(v + mean + by) - area::encoded(std::max(0.0, v + mean - by))) / 2);
        v += mean;
      }
    if (planes && one_part) return {std::move(first), {}, {}};
    if (!planes) first.clear();
    return {std::move(light), std::move(places), std::move(first)};
  };

  // A pixel's value is as if all of them were halved once more than at `at`, by what each of them alone changes; its error is
  // the sum of those changes, and of how far the places of the lens let it be, each the largest in it and the pixels beside it: a change goes from too light to too dark
  // somewhere, and is 0 there without being right. What still changes too much is halved for good, for the pixels where any does.
  const bool lens = std::any_of(layers.begin(), layers.end(), [](const Layer& l) { return l.blurred > 0; });
  const bool looks_through = std::any_of(world.layers.begin(), world.layers.end(), [](const WorldLayer& l) { return l.leans() && l.plane->lens > 0; });
  const std::array<bool, kThings> counts{moves, true, lens, planes, looks_through};
  Halved at{};
  Drawn base = render(at);
  std::array<Drawn, kThings> next;                     // with each halved once more, but for the places of the lens
  std::array<std::vector<double>, kThings> change;     // what that changes, of each pixel as it was last seen
  struct Codes {
    double most = 0;
    int halved = 0;  // so often when it was seen
  };
  std::array<std::vector<Codes>, kThings> codes;
  std::array<bool, kThings> stale = counts;
  std::vector<std::uint8_t> looked = took;
  std::fill(looked.begin(), looked.end(), std::uint8_t(0));
  while (true) {
    for (std::size_t n = 0; n < kThings; ++n) {
      if (n == RayCells && counts[n])  // those that have come to take rays since they were last looked at
        for (std::size_t p = 0; p < pixels; ++p) stale[n] = stale[n] || (wanted[p] != 0 && took[p] > looked[p]);
      if (!stale[n] || n == Places) continue;
      Halved h = at;
      ++h[n];
      // What smaller cells change is alike for all places of the lens: a part of them tells it.
      const bool one_part = (n == Cells || n == RayCells) && counts[Places];
      if (n == RayCells) {  // of those pixels alone; nothing else changes by them
        looked = took;
        std::vector<std::uint8_t> asked = wanted;
        for (std::size_t p = 0; p < pixels; ++p) asked[p] = asked[p] != 0 && took[p] != 0;
        std::swap(wanted, asked);
        if (std::any_of(wanted.begin(), wanted.end(), [](std::uint8_t v) { return v != 0; })) next[n] = render(h, one_part);
        std::swap(wanted, asked);
        next[n].light.resize(pixels * 3);
        for (std::size_t p = 0; p < pixels; ++p)
          if (took[p] == 0) std::copy_n(&(one_part ? base.first : base.light)[p * 3], 3, &next[n].light[p * 3]);
      } else {
        next[n] = render(h, one_part);
      }
      const std::vector<double>& before = one_part ? base.first : base.light;
      change[n].resize(pixels * 3);
      codes[n].resize(pixels);
      for (std::size_t p = 0; p < pixels; ++p) {
        if (wanted[p] == 0) continue;
        codes[n][p] = {0, at[n]};
        for (std::size_t v = p * 3; v < p * 3 + 3; ++v) {
          change[n][v] = next[n].light[v] - before[v];
          const double c = 255 * std::fabs(area::encoded(next[n].light[v]) - area::encoded(before[v]));
          codes[n][p].most = std::max(codes[n][p].most, c <= 255 ? c : 255);  // no NaN is
        }
      }
    }
    if (counts[Places]) {
      codes[Places].resize(pixels);
      for (std::size_t p = 0; p < pixels; ++p) {
        if (wanted[p] == 0) continue;
        codes[Places][p] = {std::min(base.places[p], 255.0), at[Places]};
        // The finer time has places of its own, and pixels in which it alone asks the rays.
        if (counts[Time]) codes[Places][p].most = std::max(codes[Places][p].most, std::min(next[Time].places[p], 255.0));
      }
    }
    if (only != nullptr)
      for (std::size_t p = 0; p < pixels; ++p) wanted[p] = wanted[p] != 0 && only[p] != 0;
    std::array<bool, kThings> halve{};
    bool more = false;
    for (std::size_t p = 0; p < pixels; ++p) {
      if (wanted[p] == 0) continue;
      std::array<double, kThings> most{};
      for (std::size_t n = 0; n < kThings; ++n)
        if (counts[n])  // one beside it that is no longer halved with it changes by half as much each time, or less
          beside(p, [&](std::size_t q) { most[n] = std::max(most[n], std::ldexp(codes[n][q].most, codes[n][q].halved - at[n])); });
      const double worst = std::min(std::accumulate(most.begin(), most.end(), 0.0), 255.0);
      for (std::size_t v = p * 3; v < p * 3 + 3; ++v) {
        double is = base.light[v];
        for (std::size_t n = 0; n < kThings; ++n)
          if (counts[n] && n != Places) is += change[n][v];
        out.light[v] = std::max(is, 0.0);
        out.error[v] = unsure[p] == 0 ? float(worst + (planes ? off[p] : 0)) : 255.0F;
      }
      out.level[p] = std::uint8_t(1 + *std::max_element(at.begin(), at.end()));
      if (worst <= options.tolerance_codes - (planes ? std::min(off[p], options.tolerance_codes / 2) : 0) || unsure[p] != 0) {
        wanted[p] = 0;
        continue;
      }
      more = true;
      for (std::size_t n = 0; n < kThings; ++n) halve[n] = halve[n] || most[n] > options.tolerance_codes / 4;
    }
    for (std::size_t n = 0; n < kThings; ++n) halve[n] = halve[n] && at[n] + 1 < std::max(1, options.max_level);
    const auto many = std::count(halve.begin(), halve.end(), true);
    if (!more || many == 0) break;
    for (std::size_t n = 0; n < kThings; ++n) at[n] += halve[n];
    if (many == 1 && !halve[Places] && !halve[RayCells] && !(halve[Cells] && counts[Places]))
      base = std::move(next[std::size_t(std::find(halve.begin(), halve.end(), true) - halve.begin())]);  // whose places are empty then
    else
      base = render(at);
    stale = halve;
    stale[Time] = counts[Time] && (halve[Time] || halve[Places]);
  }
  if (moves) out.moments = first << (at[Time] + 1);
  out.by_ray = std::move(took);
  return out;
}

}  // namespace palladion::reference
