// The place at rest: a draw's net under a camera, as words that every executor reads alike (paint_layout.h).
#include <algorithm>
#include <bit>
#include <cmath>
#include <queue>
#include <stdexcept>

#include "maps.h"
#include "palladion/render/coverage2d/paint.h"

namespace palladion::render::coverage2d {
namespace {
using maps::Box;

struct Triangle {
  std::array<double, 3> l1, l2;  // shares as forms of a place in pixels
  std::array<std::array<double, 2>, 3> at, rest;  // its corners, in pixels and at rest
};

// Can a place inside, up to the slack, lie in the box?
bool meets(const Triangle& t, const Box& b) {
  for (size_t k = 0; k < 2; ++k)
    if (std::max({t.at[0][k], t.at[1][k], t.at[2][k]}) < b[k] || std::min({t.at[0][k], t.at[1][k], t.at[2][k]}) > b[k + 2]) return false;
  constexpr double kSlack = -.001;
  const auto most = [&](const std::array<double, 3>& l) { return l[0] * (l[0] > 0 ? b[2] : b[0]) + l[1] * (l[1] > 0 ? b[3] : b[1]) + l[2]; };
  const std::array<double, 3> l0{-t.l1[0] - t.l2[0], -t.l1[1] - t.l2[1], 1 - t.l1[2] - t.l2[2]};
  return most(t.l1) >= kSlack && most(t.l2) >= kSlack && most(l0) >= kSlack;
}
double distance(const Triangle& t, double x, double y) {  // of its middle
  return std::hypot((t.at[0][0] + t.at[1][0] + t.at[2][0]) / 3 - x, (t.at[0][1] + t.at[1][1] + t.at[2][1]) / 3 - y);
}
}  // namespace

uint32_t Nets::add(const scene::Rest& rest, const scene::Affine2d& px, int width, int height) {
  for (const auto& [hash, map, at] : known_)
    if (hash == rest.hash && map == px) return at;
  const auto known = [&](uint32_t at) {
    known_.emplace_back(rest.hash, px, at);
    return at;
  };
  if (!rest.net || rest.corners.size() != rest.net->places.size()) throw std::invalid_argument("coverage2d: a net without its corners");
  const scene::Affine2d to = maps::after(px, rest.place);
  std::vector<std::array<double, 2>> corners(rest.corners.size());
  for (size_t i = 0; i < corners.size(); ++i) {
    const double x = double(rest.corners[i][0]), y = double(rest.corners[i][1]);
    corners[i] = {to[0] * x + to[2] * y + to[4], to[1] * x + to[3] * y + to[5]};
  }
  std::vector<Triangle> all;
  all.reserve(rest.net->triangles.size() / 3);
  double now = 0, then = 0;
  Box own{INFINITY, INFINITY, -INFINITY, -INFINITY}, seen = own;
  for (size_t i = 0; i + 2 < rest.net->triangles.size(); i += 3) {
    Triangle t;
    for (size_t k = 0; k < 3; ++k) {
      const uint32_t c = rest.net->triangles[i + k];
      if (c >= corners.size()) throw std::invalid_argument("coverage2d: a net's triangle without a corner");
      t.at[k] = corners[c], t.rest[k] = {double(rest.net->places[c][0]), double(rest.net->places[c][1])};
    }
    const auto twice = [](const auto& p) { return (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0]); };
    const double area = twice(t.at), before = twice(t.rest);
    if (!(std::fabs(area) >= 1e-9 && std::fabs(area) <= 1e18)) continue;  // without an area, or without a place
    const double ax = t.at[0][0], ay = t.at[0][1];
    const double bx = (t.at[2][1] - ay) / area, by = (ax - t.at[2][0]) / area, cx = (ay - t.at[1][1]) / area, cy = (t.at[1][0] - ax) / area;
    t.l1 = {bx, by, -(bx * ax + by * ay)}, t.l2 = {cx, cy, -(cx * ax + cy * ay)};
    now += std::fabs(area), then += std::fabs(before);
    for (size_t k = 0; k < 3; ++k) {
      own = {std::min(own[0], t.at[k][0]), std::min(own[1], t.at[k][1]), std::max(own[2], t.at[k][0]), std::max(own[3], t.at[k][1])};
      seen = {std::min(seen[0], t.rest[k][0]), std::min(seen[1], t.rest[k][1]), std::max(seen[2], t.rest[k][0]), std::max(seen[3], t.rest[k][1])};
    }
    all.push_back(t);
  }
  const double scale = std::sqrt(now / then);
  if (all.empty() || !std::isfinite(scale) || !(scale > 0)) return known(0);

  PlacedNet net;
  net.frame = {scale, 0, 0, -scale, -scale * .5 * (seen[0] + seen[2]), scale * .5 * (seen[1] + seen[3])};
  // What lies outside of the net goes on for a while past it.
  net.box = maps::widened(maps::mapped(net.frame, seen), 64, 64);

  constexpr int kCell = NET_CELL;
  const auto cells = [&](double from, double to, int end) {  // the cells over a stretch, of those of the frame
    const int most = (end + kCell - 1) / kCell - 1;
    const int a = int(std::clamp(std::floor(from / kCell), 0., double(most))), b = int(std::clamp(std::floor(to / kCell), 0., double(most)));
    return std::array{a, b};
  };
  const auto [x0, x1] = cells(own[0], own[2], width);
  const auto [y0, y1] = cells(own[1], own[3], height);
  const uint32_t columns = uint32_t(x1 - x0 + 1), rows = uint32_t(y1 - y0 + 1);
  std::vector<std::vector<uint32_t>> in(size_t(columns) * rows);
  for (uint32_t i = 0; i < all.size(); ++i) {
    const Triangle& t = all[i];
    // A pixel's middle is what is looked for, so a cell ends half a pixel inside its square.
    const auto along = [&](size_t k, int from, int to) {
      const double lo = std::min({t.at[0][k], t.at[1][k], t.at[2][k]}), hi = std::max({t.at[0][k], t.at[1][k], t.at[2][k]});
      return std::array{int(std::clamp(std::floor((lo - 1) / kCell), double(from), double(to) + 1)), int(std::clamp(std::floor((hi + 1) / kCell), double(from) - 1, double(to)))};
    };
    const auto [cx0, cx1] = along(0, x0, x1);
    const auto [cy0, cy1] = along(1, y0, y1);
    for (int cy = cy0; cy <= cy1; ++cy)
      for (int cx = cx0; cx <= cx1; ++cx)
        if (meets(t, {kCell * cx + .5 - .01, kCell * cy + .5 - .01, kCell * cx + kCell - .5 + .01, kCell * cy + kCell - .5 + .01}))
          in[size_t(cy - y0) * columns + size_t(cx - x0)].push_back(i);
  }
  // A cell without one has those of the nearest that has some, going from cell to cell.
  std::vector<uint32_t> of(in.size(), UINT32_MAX);
  std::queue<uint32_t> next;
  for (uint32_t c = 0; c < in.size(); ++c)
    if (!in[c].empty()) of[c] = c, next.push(c);
  if (next.empty()) {  // the net is out of the frame: the triangle nearest to its middle
    uint32_t best = 0;
    const double x = .5 * width, y = .5 * height;
    for (uint32_t i = 1; i < all.size(); ++i)
      if (distance(all[i], x, y) < distance(all[best], x, y)) best = i;
    in[0] = {best}, of[0] = 0, next.push(0);
  }
  while (!next.empty()) {
    const uint32_t c = next.front(), x = c % columns, y = c / columns;
    next.pop();
    const auto give = [&](uint32_t to) {
      if (of[to] == UINT32_MAX) of[to] = of[c], next.push(to);
    };
    if (x) give(c - 1);
    if (x + 1 < columns) give(c + 1);
    if (y) give(c - columns);
    if (y + 1 < rows) give(c + columns);
  }

  auto& w = net.words;
  w.assign(NET_HEADER + 2 * in.size(), 0);
  w[NET_CORNER] = uint32_t(x0 * kCell), w[NET_CORNER + 1] = uint32_t(y0 * kCell), w[NET_COLUMNS] = columns, w[NET_ROWS] = rows;
  w[NET_LIST] = uint32_t(w.size());
  std::vector<uint32_t> first(in.size());
  for (size_t c = 0; c < in.size(); ++c) first[c] = uint32_t(w.size()) - w[NET_LIST], w.insert(w.end(), in[c].begin(), in[c].end());
  for (size_t c = 0; c < in.size(); ++c) w[NET_HEADER + 2 * c] = first[of[c]], w[NET_HEADER + 2 * c + 1] = uint32_t(in[of[c]].size());
  w.resize((w.size() + 3) / 4 * 4);
  w[NET_TRIANGLES] = uint32_t(w.size());
  w.reserve(w.size() + all.size() * TRIANGLE_WORDS);
  for (const Triangle& t : all) {
    const auto real = [&](double v) { w.push_back(std::bit_cast<uint32_t>(float(v))); };
    for (const auto& l : {t.l1, t.l2}) real(l[0]), real(l[1]), real(.5 * (l[0] + l[1]) + l[2]);  // of a pixel's number
    std::array<std::array<double, 2>, 3> r;
    for (size_t k = 0; k < 3; ++k) r[k] = {net.frame[0] * t.rest[k][0] + net.frame[4] - .5, net.frame[3] * t.rest[k][1] + net.frame[5] - .5};
    real(r[0][0]), real(r[0][1]);
    real(r[1][0] - r[0][0]), real(r[1][1] - r[0][1]), real(r[2][0] - r[0][0]), real(r[2][1] - r[0][1]);
  }
  placed.push_back(std::move(net));
  return known(uint32_t(placed.size()));
}

// coverage2d_rest.slang.
std::array<float, 2> rest_at(std::span<const uint32_t> net, int px, int py) {
  const float x = float(px), y = float(py);
  const auto cell = [&](int at, uint32_t corner, uint32_t count) { return uint32_t(std::clamp((at - int32_t(corner)) >> 4, 0, int32_t(count) - 1)); };
  static_assert(NET_CELL == 16);
  const uint32_t c = NET_HEADER + 2 * (cell(py, net[NET_CORNER + 1], net[NET_ROWS]) * net[NET_COLUMNS] + cell(px, net[NET_CORNER], net[NET_COLUMNS]));
  const uint32_t first = net[NET_LIST] + net[c], count = net[c + 1];
  const uint32_t* best = nullptr;
  float most = -0x1p100f, l1 = 0, l2 = 0;
  for (uint32_t k = count; k-- > 0 && most < -NET_SLACK;) {
    const uint32_t* t = net.data() + net[NET_TRIANGLES] + size_t(TRIANGLE_WORDS) * net[first + k];
    const auto real = [&](size_t i) { return std::bit_cast<float>(t[i]); };
    const float a = (real(0) * x + real(1) * y) + real(2), b = (real(3) * x + real(4) * y) + real(5);
    const float least = std::min(std::min(a, b), (1.f - a) - b);
    if (least > most || !best) most = least, l1 = a, l2 = b, best = t;
  }
  const auto real = [&](size_t i) { return std::bit_cast<float>(best[i]); };
  std::array<float, 2> out;
  for (size_t i = 0; i < 2; ++i) out[i] = std::clamp((real(6 + i) + l1 * real(8 + i)) + l2 * real(10 + i), -NET_FAR, NET_FAR);
  return out;
}

}  // namespace palladion::render::coverage2d
