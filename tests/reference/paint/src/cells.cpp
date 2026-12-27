#include "cells.h"

#include <algorithm>
#include <cmath>

namespace palladion::reference::area {

constexpr std::size_t kCrowded = 32;

const Cells::Edges& Cells::made(int level) const {
  Edges& e = edges_[std::size_t(level)];
  std::call_once(e.once, [&] {
    e.of.resize(ready->picture.regions.size());
    const double near = near_ * std::pow(0.25, finer(level));
    for (std::size_t r = 0; r < e.of.size(); ++r) {
      const Stack::Sheet* sheet = stack_ ? &stack_->sheets[ready->of_region.empty() ? 0 : ready->of_region[r]] : nullptr;
      e.of[r] = sheet != nullptr ? outline::edges(ready->picture.regions[r], near / sheet->large, std::nullopt, sheet->lay) : outline::edges(ready->picture.regions[r], near, std::nullopt);
    }
    double low = INFINITY, high = -INFINITY;
    std::size_t count = 0;
    for (const auto& edges : e.of)
      for (const Edge& q : edges) low = std::min(low, q.ya), high = std::max(high, q.yb), ++count;
    if (count == 0) return;
    e.first = low;
    // As high as the smallest squares that are drawn, but not so many that the edges are held many times over.
    e.high = std::max({32 * cell(level).y, (high - low) / std::clamp(double(count) / 16, 1.0, 4096.0), 1e-300});
    e.strips.resize(std::size_t(std::min(std::floor((high - low) / e.high) + 1, 4097.0)));
    for (std::uint32_t r = 0; r < e.of.size(); ++r)
      for (std::uint32_t k = 0; k < e.of[r].size(); ++k)
        for (int s = e.strip(e.of[r][k].ya), last = e.strip(e.of[r][k].yb); s <= last; ++s) e.strips[std::size_t(s)].push_back({r, k});
  });
  return e;
}

bool Cells::alike(int level, P2 low, P2 high) const {
  if (!plain || (stack_ && (stack_->by_ray || stack_->fades(low, high)))) return false;
  std::vector<std::vector<Edge>> about(ready->picture.regions.size());
  made(level).between(low.y, high.y, [&](std::uint32_t r, const Edge& e) { about[r].push_back(e); });
  return !crossed(about, low, high);
}

void Cells::draw(Tile& tile, int level, std::int64_t cx, std::int64_t cy, int side, const std::uint8_t* wanted) const {
  const Edges& source = made(level);
  OverlayOptions options;
  options.threads = 1;
  Window window(ready, options);
  window.width = window.height = side;
  window.cell_size = cell(level);
  window.corner = {double(cx) * window.cell_size.x, double(cy) * window.cell_size.y};
  window.means = means_;
  window.enough = enough_at(this->finer(level));
  window.pixels = false;
  window.stack = stack_.get();
  if (stack_) window.crowded = kCrowded;
  auto made = std::make_unique<Window::Level>();
  made->outlines.resize(source.of.size());
  source.between(window.corner.y, window.corner.y + side * window.cell_size.y, [&](std::uint32_t r, Edge q) {
    q.xa = (q.xa - window.corner.x) / window.cell_size.x;
    q.xb = (q.xb - window.corner.x) / window.cell_size.x;
    q.ya = (q.ya - window.corner.y) / window.cell_size.y;
    q.yb = (q.yb - window.corner.y) / window.cell_size.y;
    if (q.yb <= 0 || q.ya >= side || std::min(q.xa, q.xb) >= side || !(q.ya < q.yb)) return;
    made->outlines[r].edges.push_back(q);
  });
  for (Outline& o : made->outlines) o.index(side);
  const int finer = this->finer(level);
  window.levels[finer] = std::move(made);
  Window::Work work(window);
  if (alike(level, window.corner, window.corner + P2{side * window.cell_size.x, side * window.cell_size.y})) {
    window.width = 1;
    window.row(work, finer, 0, false, nullptr, &tile.same);
    return;
  }
  tile.v.resize(std::size_t(side) * std::size_t(side));
  std::vector<std::pair<int, int>> unsure;
  for (int j = 0; j < side; ++j)
    window.row(work, finer, j, false, wanted == nullptr ? nullptr : wanted + std::size_t(j) * std::size_t(side), &tile.v[std::size_t(j) * std::size_t(side)], [&](int i) { unsure.push_back({i, j}); });
  for (const auto& [i, j] : unsure) {
    double left = 0;  // of it, what is still not sure
    tile.v[std::size_t(j) * std::size_t(side) + std::size_t(i)] = split(window, finer, i, j, 1, left);
    if (left > 0.002) throw Refused("stripes or a blur too fine to be sure of, in a blurred picture");
  }
  if (std::all_of(tile.v.begin(), tile.v.end(), [&](const Rgba& c) { return c == tile.v.front(); })) {
    tile.same = tile.v.front();
    tile.v = {};
  }
}

// A cell with too many edges, or in which there is detail too fine for a few points, as the mean of 16 smaller ones, and so on for those.
Rgba Cells::split(const Window& of, int finer, int i, int j, int depth, double& left) const {
  constexpr int parts = 4, most = 4;
  OverlayOptions options;
  options.threads = 1;
  Window window(ready, options);
  window.width = window.height = parts;
  window.cell_size = {of.cell_size.x / parts, of.cell_size.y / parts};
  window.corner = of.corner + P2{i * of.cell_size.x, j * of.cell_size.y};
  window.means = means_;
  window.enough = enough_at(finer) * (1 << (2 * std::min(depth, 3)));
  window.pixels = false;
  window.stack = stack_.get();
  if (depth < most) window.crowded = kCrowded;
  auto made = std::make_unique<Window::Level>();
  const auto& outlines = of.level(finer).outlines;
  made->outlines.resize(outlines.size());
  for (std::size_t r = 0; r < outlines.size(); ++r) {
    for (const std::uint32_t k : outlines[r].row(j)) {
      Edge q = outlines[r].edges[k];
      q = {(q.xa - i) * parts, (q.ya - j) * parts, (q.xb - i) * parts, (q.yb - j) * parts, q.dir};
      if (q.yb <= 0 || q.ya >= parts || std::min(q.xa, q.xb) >= parts || !(q.ya < q.yb)) continue;
      made->outlines[r].edges.push_back(q);
    }
    made->outlines[r].index(parts);
  }
  window.levels[finer] = std::move(made);
  std::array<Rgba, parts * parts> v;
  std::vector<std::pair<int, int>> unsure;
  Window::Work work(window);
  for (int y = 0; y < parts; ++y) window.row(work, finer, y, false, nullptr, &v[std::size_t(y * parts)], [&](int x) { unsure.push_back({x, y}); });
  for (const auto& [x, y] : unsure) {
    if (depth == most) {
      left += 1.0 / (parts * parts);
      continue;
    }
    double under = 0;
    v[std::size_t(y * parts + x)] = split(window, finer, x, y, depth + 1, under);
    left += under / (parts * parts);
  }
  Rgba sum;
  for (const Rgba& c : v) sum = sum + (1.0 / (parts * parts)) * c;
  return sum;
}

std::pair<P2, P2> Cells::bounds() const {
  std::call_once(bounded_, [&] {
    for (const auto& region : edges_at(0))
      for (const Edge& e : region) {
        low_ = {std::min({low_.x, e.xa, e.xb}), std::min(low_.y, e.ya)};
        high_ = {std::max({high_.x, e.xa, e.xb}), std::max(high_.y, e.yb)};
      }
  });
  return {low_, high_};
}

}  // namespace palladion::reference::area
