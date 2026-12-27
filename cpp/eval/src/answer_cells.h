// What a shader answered over the surfaces that wear it, kept by cells of the space that they lie in: each is asked about once, and
// there are more of them where more light is asked for.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "palladion/eval/surface_answers.h"
#include "rays.h"

namespace palladion::eval::rays {

class AnswerCells {
 public:
  /// A place on the surfaces where light was asked for, the way that the side it met faces, and whether that is their front.
  struct Place {
    V3 x, n;
    bool front = true;
  };
  struct Cell {
    std::uint32_t place = 0;  // the one of the places it was made of that lies nearest to their middle
    float wide = 0;           // about how far they reach, as the side of a square
  };
  std::vector<Cell> cells;
  std::vector<SurfaceAnswer> answers;  // by cell

  bool empty() const { return answers.empty(); }

  /// `most` cells or so, each of about as many of the places as any other, and all of one side.
  void divide(const std::vector<Place>& places, std::size_t most) {
    cells.clear(), answers.clear(), nodes_.clear();
    if (places.empty()) return;
    Extent all;
    for (const Place& p : places) all.grow(p.x);
    const V3 size = all.hi - all.lo;
    // Two sides of a wall, and two ways that a ball faces, are as far apart as a part of all of it.
    turned_ = .2f * std::sqrt(dot(size, size));
    std::vector<std::uint32_t> of;
    for (const bool front : {false, true}) {
      const std::size_t from = of.size();
      for (std::uint32_t i = 0; i < places.size(); ++i)
        if (places[i].front == front) of.push_back(i);
      const std::size_t many = of.size() - from;
      sides_[front] = many ? split(places, of, from, of.size(), std::max<std::size_t>(most * many / places.size(), 1), 0) : kNoSide;
    }
  }
  /// What was said near there on that side, or on the other one where nobody met it.
  const SurfaceAnswer& at(const Place& p) const {
    std::uint32_t i = sides_[p.front] != kNoSide ? sides_[p.front] : sides_[!p.front];
    while (nodes_[i].axis >= 0) i = along(p.x, p.n, nodes_[i].axis) < nodes_[i].at ? nodes_[i].low : nodes_[i].high;
    return answers[nodes_[i].low];
  }

 private:
  struct Node {
    int axis = -1;  // below 0: a cell, `low`
    float at = 0;
    std::uint32_t low = 0, high = 0;
  };
  float along(V3 x, V3 n, int axis) const { return axis < 3 ? x[axis] : turned_ * n[axis - 3]; }

  /// `wide`: how far they reach, by how many of a larger part's they are; so many places tell it themselves.
  static constexpr std::size_t kTold = 8;
  std::uint32_t split(const std::vector<Place>& places, std::vector<std::uint32_t>& of, std::size_t from, std::size_t to, std::size_t most, float wide) {
    const std::uint32_t me = std::uint32_t(nodes_.size());
    nodes_.emplace_back();
    std::array<float, 6> low, high, sum{};
    low.fill(Extent::kFar), high.fill(-Extent::kFar);
    for (std::size_t i = from; i < to; ++i)
      for (int a = 0; a < 6; ++a) {
        const float v = along(places[of[i]].x, places[of[i]].n, a);
        low[std::size_t(a)] = std::min(low[std::size_t(a)], v), high[std::size_t(a)] = std::max(high[std::size_t(a)], v), sum[std::size_t(a)] += v;
      }
    std::size_t axis = 0;
    for (std::size_t a = 1; a < 6; ++a)
      if (high[a] - low[a] > high[axis] - low[axis]) axis = a;
    const std::size_t many = to - from;
    if (many >= kTold) {
      float square = 0;
      for (std::size_t i = from; i < to; ++i)
        for (int a = 0; a < 3; ++a) {
          const float d = places[of[i]].x[a] - sum[std::size_t(a)] / float(many);
          square += d * d;
        }
      wide = std::sqrt(6 * square / float(many));  // evenly over a square of side s two ways have s^2 / 12 each
    }
    std::size_t half = from;
    if (most > 1 && many > 1 && high[axis] > low[axis]) {
      half = from + many / 2;
      const auto before = [&](std::uint32_t a, std::uint32_t b) {
        const float x = along(places[a].x, places[a].n, int(axis)), y = along(places[b].x, places[b].n, int(axis));
        return x != y ? x < y : a < b;
      };
      std::sort(of.begin() + std::ptrdiff_t(from), of.begin() + std::ptrdiff_t(to), before);
      const auto value = [&](std::size_t i) { return along(places[of[i]].x, places[of[i]].n, int(axis)); };
      while (half < to && value(half) == value(from)) ++half;  // no two that are alike are told apart
      while (half > from + 1 && value(half - 1) == value(half)) --half;
      const float at = value(half);
      const auto part = [&](std::size_t n) { return wide * std::sqrt(float(n) / float(many)); };
      const std::uint32_t a = split(places, of, from, half, most / 2, part(half - from)), b = split(places, of, half, to, most - most / 2, part(to - half));
      nodes_[me] = {int(axis), at, a, b};
      return me;
    }
    float best = Extent::kFar;
    Cell cell;
    for (std::size_t i = from; i < to; ++i) {
      float off = 0;
      for (int a = 0; a < 6; ++a) {
        const float d = along(places[of[i]].x, places[of[i]].n, a) - sum[std::size_t(a)] / float(many);
        off += d * d;
      }
      if (off < best) best = off, cell.place = of[i];
    }
    cell.wide = wide;
    nodes_[me].low = std::uint32_t(cells.size());
    cells.push_back(cell);
    return me;
  }

  static constexpr std::uint32_t kNoSide = ~0u;
  std::vector<Node> nodes_;
  std::array<std::uint32_t, 2> sides_{kNoSide, kNoSide};  // where the back's and the front's begin
  float turned_ = 0;
};

}  // namespace palladion::eval::rays
