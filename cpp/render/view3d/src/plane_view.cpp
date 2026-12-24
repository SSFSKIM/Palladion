#include "palladion/render/view3d/plane_view.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

#include "palladion/render/coverage2d/layer_layout.h"

namespace palladion::render::view3d {
namespace {
using U = std::uint32_t;
using Box = std::array<double, 4>;  // from x, y up to x, y
constexpr double kPart = double(LAYER_TILE) * LAYER_PART;
constexpr double kGrid = 128, kSmall = 4;  // px: how large the pieces of the picture are that are asked, first and last
constexpr double kLoose = 1.2;             // how far a pixel within a piece may be from what its corners say
constexpr std::size_t kMostParts = 1024;   // of one drawing
constexpr int kFinest = 40;                // 2^40 cells a unit; the grid ends before that

// The parts that the pieces of a picture ask for, by the cells' two steps.
struct Asked {
  Box box;
  std::array<int, 2> coarsest;  // all of the drawing is one cell there: nothing is lost if a pixel takes no larger ones
  std::map<std::array<int, 2>, std::set<std::array<std::int32_t, 2>>> parts;  // y before x, as a grid of rows has them
  std::size_t count = 0;
  Box reach{INFINITY, INFINITY, -INFINITY, -INFINITY};  // px

  void ask(const PlanePlace& p, double x0, double y0, double x1, double y1) {
    const std::array<std::array<double, 2>, 5> at{{{x0, y0}, {x1, y0}, {x0, y1}, {x1, y1}, {.5 * (x0 + x1), .5 * (y0 + y1)}}};
    // Linear over the picture, and all of them above 0 where the drawing is seen: that it shows there, and is within its box.
    const double side = p.det < 0 ? -1 : 1;
    std::array<bool, 6> any{};
    std::array<double, 5> w{};
    for (std::size_t c = 0; c < at.size(); ++c) {
      const auto row = [&](std::size_t r) { return side * (p.to[r] * at[c][0] + p.to[3 + r] * at[c][1] + p.to[6 + r]); };
      const double x = row(0), y = row(1);
      w[c] = row(2);
      const std::array<double, 6> f{w[c], side * (p.away[0] * at[c][0] + p.away[1] * at[c][1] + p.away[2]), x - box[0] * w[c], box[2] * w[c] - x, y - box[1] * w[c], box[3] * w[c] - y};
      for (std::size_t k = 0; k < f.size(); ++k) any[k] = any[k] || f[k] > 0;
    }
    if (!std::ranges::all_of(any, std::identity{})) return;
    const auto [low, high] = std::ranges::minmax(w);
    if (!(low > 0 && high < 2 * low) && std::max(x1 - x0, y1 - y0) > kSmall) {
      const double mx = .5 * (x0 + x1), my = .5 * (y0 + y1);
      ask(p, x0, y0, mx, my), ask(p, mx, y0, x1, my), ask(p, x0, my, mx, y1), ask(p, mx, my, x1, y1);
      return;
    }
    Box seen{INFINITY, INFINITY, -INFINITY, -INFINITY};
    std::array<double, 2> least{INFINITY, INFINITY}, most{-INFINITY, -INFINITY}, wide{};
    for (std::size_t c = 0; c < at.size(); ++c) {
      if (!(w[c] > 0)) continue;
      const PlaneSpot s = plane_spot(p, at[c][0], at[c][1]);
      const std::array<double, 2> q{s.x, s.y};
      for (std::size_t a = 0; a < 2; ++a) {
        seen[a] = std::min(seen[a], q[a]), seen[2 + a] = std::max(seen[2 + a], q[a]);
        wide[a] = std::max(wide[a], std::fabs(s.slopes[a]) + std::fabs(s.slopes[2 + a]));
      }
      for (const double lost : {1 / kLoose, 1., kLoose}) {
        const PlaneRead r = plane_read(s.slopes, lost);
        for (std::size_t a = 0; a < 2; ++a) least[a] = std::min(least[a], r.cells[a]), most[a] = std::max(most[a], r.cells[a]);
      }
    }
    if (!(least[0] < INFINITY)) return;
    reach = {std::min(reach[0], x0), std::min(reach[1], y0), std::max(reach[2], x1), std::max(reach[3], y1)};
    // Beyond a horizon all of the drawing may lie on that side; it is asked in its coarsest cells.
    if (!(low > 0)) seen = box, least = {double(coarsest[0]), double(coarsest[1])};
    std::array<int, 2> first, last;
    for (std::size_t a = 0; a < 2; ++a) {
      const auto step = [&](double k) { return int(std::ceil(std::clamp(k, double(coarsest[a]), double(kFinest)))); };
      first[a] = step(least[a] - std::log2(kLoose)), last[a] = step(most[a] + std::log2(kLoose));
      seen[a] = std::max(seen[a] - wide[a], box[a]), seen[2 + a] = std::min(seen[2 + a] + wide[a], box[2 + a]);
    }
    if (!(seen[0] <= seen[2] && seen[1] <= seen[3])) return;
    for (int v = first[1]; v <= last[1]; ++v)
      for (int u = first[0]; u <= last[0]; ++u) {
        const double ku = std::ldexp(1., u), kv = std::ldexp(1., v);
        const auto part = [](double cell) { return std::int64_t(std::floor(cell / kPart)); };
        // A cell's border more: what is read at a place lies in the tile of its middle.
        const coverage2d::PartRange range{part(seen[0] * ku - LAYER_BORDER), part(-seen[3] * kv - LAYER_BORDER), part(seen[2] * ku + LAYER_BORDER), part(-seen[1] * kv + LAYER_BORDER)};
        if (std::size_t(range[2] - range[0] + 1) > kMostParts || std::size_t(range[3] - range[1] + 1) > kMostParts) throw std::length_error("too many parts");
        auto& known = parts[{v, u}];
        for (const auto& [x, y] : coverage2d::layer_parts(box, {float(ku), float(kv)}, range)) count += known.insert({y, x}).second;
        if (count > kMostParts) throw std::length_error("too many parts");
      }
  }
};
}  // namespace

PlaneRead plane_read(const std::array<double, 4>& s, double more) {
  const double lx = std::hypot(s[0], s[1]), ly = std::hypot(s[2], s[3]);
  // Its cells are 2 to 4 to each of the two sums. Where a pixel's sides lie along the drawing's axes that is all that it
  // covers; else it is so much more, and shorter places along the longer side have smaller ones.
  const double lost = std::hypot(s[0], s[2]) * std::hypot(s[1], s[3]) / std::max(std::fabs(s[0] * s[3] - s[1] * s[2]), 1e-300);
  PlaneRead r;
  r.along_x = lx > ly;
  r.places = U(std::clamp(std::ceil(lost * more / kPlaceLost), 1., double(kMostPlaces)));
  const double x = r.along_x ? 1. / r.places : 1, y = r.along_x ? 1 : 1. / r.places;
  for (std::size_t a = 0; a < 2; ++a) r.cells[a] = 1 - std::log2(std::hypot(s[a] * x, s[2 + a] * y));
  return r;
}

const PlaneView::Level& PlaneView::level(const std::array<double, 2>& cells) const {
  std::array<U, 2> at;
  for (std::size_t a = 0; a < 2; ++a) at[a] = U(std::clamp(std::ceil(cells[a]) - least[a], 0., double(steps[a] - 1)));
  return levels[of[at[1] * steps[0] + at[0]]];
}

std::vector<std::uint32_t> PlaneView::words() const {
  constexpr std::size_t kHead = 8, kLevel = 12;
  const auto real = [](double v) { return std::bit_cast<U>(float(v)); };
  std::vector<U> out{U(moments.size()), U(least[0]), U(least[1]), steps[0], steps[1], 0, 0, 0};
  for (const PlanePlace& p : moments) {
    // Its rows, counted from `from`, over a number that all sixteen can be divided by.
    std::array<std::array<double, 3>, 5> row;
    for (std::size_t c = 0; c < 3; ++c) {
      row[2][c] = p.to[3 * c + 2], row[0][c] = p.to[3 * c] - from[0] * row[2][c], row[1][c] = p.to[3 * c + 1] - from[1] * row[2][c];
      row[3][c] = p.away[c], row[4][c] = p.depth[c];
    }
    double all = std::fabs(p.det);
    for (const auto& r : row) for (const double v : r) all = std::max(all, std::fabs(v));
    const double by = all > 0 ? 1 / all : 0;
    for (std::size_t r = 0; r < 3; ++r) {
      for (std::size_t c = 0; c < 3; ++c) out.push_back(real(by * row[r][c]));
      out.push_back(real(by * row[3][r]));
    }
    for (std::size_t c = 0; c < 3; ++c) out.push_back(real(by * row[4][c]));
    out.push_back(real(by * p.det));
  }
  const std::size_t table = out.size();
  if (table != kHead + 16 * moments.size()) throw std::logic_error("plane_view: the head's words");
  out.resize((table + of.size() + 3) & ~std::size_t(3));
  std::vector<U> at;
  for (const Level& l : levels) {
    at.push_back(U(out.size()));
    const std::array<double, 2> k{std::ldexp(1., l.cells[0]), -std::ldexp(1., l.cells[1])};
    out.insert(out.end(), {real(k[0]), real(k[1]), real(from[0] * k[0] - l.first[0] * kPart), real(from[1] * k[1] - l.first[1] * kPart), l.across, l.down, 0, 0,
                           U(l.cells[0]), U(l.cells[1]), 0, 0});
    if (out.size() != at.back() + kLevel) throw std::logic_error("plane_view: a level's words");
    for (std::size_t i = 0; i < l.parts.size(); ++i) {
      const Level::Part& p = l.parts[i];
      out.insert(out.end(), {U(p.at.x - l.first[0] * LAYER_PART), U(p.at.y - l.first[1] * LAYER_PART), p.at.across, p.at.down, p.product, 0, 0, 0});
    }
  }
  for (std::size_t i = 0; i < of.size(); ++i) out[table + i] = at[of[i]];
  return out;
}

std::shared_ptr<const PlaneView> plane_view(const ir::Hash& content, const std::array<double, 4>& box, std::vector<PlanePlace> moments, U width, U height,
                                            std::vector<coverage2d::LayerName>& names) {
  auto out = std::make_shared<PlaneView>();
  const auto coarsest = [](double size) { return int(std::floor(-std::log2(std::max(size, 0x1p-30)))); };
  Asked asked{box, {coarsest(box[2] - box[0]), coarsest(box[3] - box[1])}, {}};
  try {
    for (const PlanePlace& p : moments) {
      if (!(std::fabs(p.det) > 0)) continue;  // seen from its edge
      for (double y = 0; y < height; y += kGrid)
        for (double x = 0; x < width; x += kGrid) asked.ask(p, x, y, std::min(x + kGrid, double(width)), std::min(y + kGrid, double(height)));
    }
  } catch (const std::length_error&) {
    return nullptr;
  } catch (const std::invalid_argument&) {
    return nullptr;  // past a layer's grid
  }
  out->moments = std::move(moments);
  std::erase_if(asked.parts, [](const auto& p) { return p.second.empty(); });
  if (asked.parts.empty()) return out;
  std::array<int, 2> least{INT32_MAX, INT32_MAX}, most{INT32_MIN, INT32_MIN};
  for (const auto& [cells, parts] : asked.parts) {
    PlaneView::Level& l = out->levels.emplace_back();
    l.cells = {cells[1], cells[0]};
    for (std::size_t a = 0; a < 2; ++a) least[a] = std::min(least[a], l.cells[a]), most[a] = std::max(most[a], l.cells[a]);
    std::array<std::int32_t, 2> lo{INT32_MAX, INT32_MAX}, hi{INT32_MIN, INT32_MIN};
    for (const auto& [y, x] : parts) lo = {std::min(lo[0], x), std::min(lo[1], y)}, hi = {std::max(hi[0], x), std::max(hi[1], y)};
    l.first = lo, l.across = U(hi[0] - lo[0] + 1), l.down = U(hi[1] - lo[1] + 1);
    if (std::size_t(l.across) * l.down > 16 * kMostParts) return nullptr;
    l.parts.resize(std::size_t(l.across) * l.down);
    const std::array<float, 2> k{float(std::ldexp(1., l.cells[0])), float(std::ldexp(1., l.cells[1]))};
    for (const auto& [y, x] : parts) {
      const coverage2d::LayerName name{content, k, x, y};
      const auto at = std::ranges::find(names, name);
      l.parts[std::size_t(y - lo[1]) * l.across + std::size_t(x - lo[0])] = {*coverage2d::layer_place(box, k, x, y), U(at - names.begin())};
      if (at == names.end()) names.push_back(name);
    }
  }
  out->least = least;
  for (std::size_t k = 0; k < 4; ++k) out->reach[k] = U(k < 2 ? std::floor(asked.reach[k] / 8) : std::ceil(asked.reach[k] / 8));
  for (std::size_t a = 0; a < 2; ++a) out->steps[a] = U(most[a] - least[a] + 1);
  // Of a step that no pixel should ask for, that of the nearest coarser cells, or the nearest.
  for (int v = least[1]; v <= most[1]; ++v)
    for (int u = least[0]; u <= most[0]; ++u) {
      int best = INT32_MAX;
      U which = 0;
      for (U i = 0; i < out->levels.size(); ++i) {
        const int du = u - out->levels[i].cells[0], dv = v - out->levels[i].cells[1];
        const int far = (du < 0 ? -1000 * du : du) + (dv < 0 ? -1000 * dv : dv);
        if (far < best) best = far, which = i;
      }
      out->of.push_back(which);
    }
  // They count from the middle of what the finest cells show, whose places have to be the most exact.
  const PlaneView::Level& fine = *std::ranges::max_element(out->levels, {}, [](const PlaneView::Level& l) { return l.cells[0] + l.cells[1]; });
  for (std::size_t a = 0; a < 2; ++a) {
    const double k = std::ldexp(a ? -1. : 1., fine.cells[a]);
    out->from[a] = std::clamp((fine.first[a] + .5 * (a ? fine.down : fine.across)) * kPart / k, box[a], box[2 + a]);
  }
  return out;
}

}  // namespace palladion::render::view3d
