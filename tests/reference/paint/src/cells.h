// A picture's means over square tiles of small cells, each worked out once by exact area when it is first asked for.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include "area.h"

namespace palladion::reference::area {

inline constexpr int kTile = 128;  // cells along a side of a tile

struct Tile {
  static constexpr std::size_t kBytes = std::size_t(kTile) * kTile * sizeof(Rgba);
  std::once_flag once;
  std::vector<Rgba> v;  // a square; empty where all are `same`
  Rgba same;
  std::atomic<std::uint64_t> used = 0;
};
/// What is worked out by level and place, the oldest half dropped when there is too much.
template <class T>
struct Tiles {
  std::mutex mutex;
  std::map<std::array<std::int64_t, 3>, std::shared_ptr<T>> held;
  std::uint64_t clock = 0;
  static constexpr std::size_t kKept = (std::size_t(1500) << 20) / T::kBytes;
  template <class Make>
  std::shared_ptr<T> get(const std::array<std::int64_t, 3>& key, Make&& make) {
    std::shared_ptr<T> t;
    {
      std::scoped_lock lock(mutex);
      auto& at = held[key];
      if (!at) at = std::make_shared<T>();
      t = at;
      t->used = ++clock;
      if (held.size() > kKept) {
        std::vector<std::uint64_t> ages;
        for (const auto& [k, v] : held) ages.push_back(v->used);
        std::nth_element(ages.begin(), ages.begin() + std::ptrdiff_t(ages.size() / 2), ages.end());
        const std::uint64_t old = ages[ages.size() / 2];
        std::erase_if(held, [&](const auto& e) { return e.second->used < old; });
      }
    }
    std::call_once(t->once, [&] { make(*t); });
    return t;
  }
};

/// Of a picture without ends, in its own coordinates. At level 0 a cell is `size`, at each further one half that; cell
/// (x, y) lies between (x, y) and (x + 1, y + 1) times that.
class Cells {
 public:
  /// `near`: how far a chord may lie from its curve at level 0, a quarter of it at each further one.
  Cells(std::shared_ptr<const Ready> source, P2 size, double near, Means means, double enough)
      : Cells(std::move(source), size, near, means, enough, nullptr, {}, 1, 0) {}
  /// Cells of the frame, or of any plane that `through` leads to the picture from. `lay` puts a polygon of the picture's
  /// there; it is `large` times as large there, at most. Up to level `base` chords and integrals are as at level 0:
  /// larger cells serve wider discs, whose light still has to be right.
  Cells(std::shared_ptr<const Ready> source, P2 size, double near, Means means, double enough, std::shared_ptr<const Window::Through> through,
        std::function<void(std::vector<P2>&)> lay, double large, int base)
      : base_(base), ready(std::move(source)), size_(size), near_(near / large), means_(means), enough_(enough), through_(std::move(through)), lay_(std::move(lay)),
        plain(std::all_of(ready->shaders.begin(), ready->shaders.end(), [](const mix::Shader& s) { return s.constant(); })) {}
  static constexpr int kLevels = 12;
  P2 cell(int level) const { return {size_.x / (1 << level), size_.y / (1 << level)}; }
  /// By region, in the cells' plane.
  const std::vector<std::vector<Edge>>& edges_at(int level) const { return made(level).of; }
  /// A square of `side` by `side` cells, the first of them (cx, cy).
  void draw(Tile& tile, int level, std::int64_t cx, std::int64_t cy, int side) const;
  /// Whether it is seen that a box of the cells' plane has one colour.
  bool alike(int level, P2 low, P2 high) const;
  /// The box of all edges.
  std::pair<P2, P2> bounds() const;

  int finer(int level) const { return std::max(0, level - base_); }

 private:
  int base_;

 public:
  const std::shared_ptr<const Ready> ready;

 private:
  // Past what no code tells the integrals over cells on the frame come no nearer: they are many to a pixel.
  double enough_at(int finer) const { return through_ ? std::max(enough_, 5e-6 / integral_tolerance(finer)) : enough_; }
  Rgba split(const Window& of, int finer, int i, int j, int depth, double& left) const;
  P2 size_;
  double near_;
  Means means_;
  double enough_;
  std::shared_ptr<const Window::Through> through_;
  std::function<void(std::vector<P2>&)> lay_;
  struct Edges {
    std::once_flag once;
    std::vector<std::vector<Edge>> of;
    // Which run through each of some equal strips along x: region and edge, by region.
    double first = 0, high = 1;
    std::vector<std::vector<std::pair<std::uint32_t, std::uint32_t>>> strips;
    int strip(double y) const { return int(std::clamp(std::floor((y - first) / high), 0.0, double(strips.size()) - 1)); }
    // fn(region, edge) for those that reach between two heights, and some beside, once each and by region within a strip.
    template <class F>
    void between(double low, double top, F&& fn) const {
      if (strips.empty()) return;
      const int a = strip(low), b = strip(top);
      for (int k = a; k <= b; ++k)
        for (const auto& [r, e] : strips[std::size_t(k)])
          if (k == a || strip(of[r][e].ya) == k) fn(r, of[r][e]);
    }
  };
  const Edges& made(int level) const;
  mutable std::array<Edges, kLevels> edges_;
  mutable std::once_flag bounded_;
  mutable P2 low_{INFINITY, INFINITY}, high_{-INFINITY, -INFINITY};

 public:
  const bool plain;  // each of its draws has one colour
};

}  // namespace palladion::reference::area
