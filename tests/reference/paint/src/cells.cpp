#include "cells.h"

#include <algorithm>
#include <cmath>

namespace palladion::reference::area {

const std::vector<std::vector<Edge>>& Cells::edges_at(int level) const {
  Edges& e = edges_[std::size_t(level)];
  std::call_once(e.once, [&] {
    e.of.resize(ready->picture.regions.size());
    const double near = near_ * std::pow(0.25, level);
    for (std::size_t r = 0; r < e.of.size(); ++r) e.of[r] = outline::edges(ready->picture.regions[r], near, std::nullopt, lay_);
  });
  return e.of;
}

void Cells::draw(Tile& tile, int level, std::int64_t cx, std::int64_t cy, int side) const {
  const auto& source = edges_at(level);
  OverlayOptions options;
  options.threads = 1;
  Window window(ready, options);
  window.width = window.height = side;
  window.cell_size = cell(level);
  window.corner = {double(cx) * window.cell_size.x, double(cy) * window.cell_size.y};
  window.means = means_;
  window.enough = enough_;
  window.pixels = false;
  window.through = through_.get();
  auto made = std::make_unique<Window::Level>();
  made->outlines.resize(source.size());
  for (std::size_t r = 0; r < source.size(); ++r) {
    for (Edge q : source[r]) {
      q.xa = (q.xa - window.corner.x) / window.cell_size.x;
      q.xb = (q.xb - window.corner.x) / window.cell_size.x;
      q.ya = (q.ya - window.corner.y) / window.cell_size.y;
      q.yb = (q.yb - window.corner.y) / window.cell_size.y;
      if (q.yb <= 0 || q.ya >= side || std::min(q.xa, q.xb) >= side || !(q.ya < q.yb)) continue;
      made->outlines[r].edges.push_back(q);
    }
    made->outlines[r].index(side);
  }
  window.levels[level] = std::move(made);
  const auto unsure = [](int) { throw Refused("stripes or a blur too fine to be sure of, in a blurred picture"); };
  Window::Work work(window);
  if (alike(level, window.corner, window.corner + P2{side * window.cell_size.x, side * window.cell_size.y})) {
    window.width = 1;
    window.row(work, level, 0, false, nullptr, &tile.same);
    return;
  }
  tile.v.resize(std::size_t(side) * std::size_t(side));
  for (int j = 0; j < side; ++j) window.row(work, level, j, false, nullptr, &tile.v[std::size_t(j) * std::size_t(side)], unsure);
  if (std::all_of(tile.v.begin(), tile.v.end(), [&](const Rgba& c) { return c == tile.v.front(); })) {
    tile.same = tile.v.front();
    tile.v = {};
  }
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
