// A constrained Delaunay triangulation of the plane over whole numbers, whose constraints are directed edges that carry what
// changes across them. Every test is exact. Where two constraints cross, the place is rounded to whole numbers and both go
// through it, each bent by less than one.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace palladion::render::cuts {

struct Point {
  std::int64_t x = 0, y = 0;
  bool operator==(const Point&) const = default;
};

class Mosaic {
 public:
  static constexpr std::int64_t kReach = std::int64_t{1} << 25;  // no coordinate is larger
  static constexpr std::uint32_t kNone = UINT32_MAX;
  /// To the left of an edge its label counts for so much more than to the right.
  using Change = std::pair<std::uint32_t, std::int32_t>;  // a label, and by how much
  using State = std::vector<Change>;                      // of a place: the labels that count, ascending

  Mosaic();
  /// Puts these in, and gives each its number; equal ones have the same.
  std::vector<std::uint32_t> add(std::span<const Point>);
  std::uint32_t add(Point);
  void edge(std::uint32_t from, std::uint32_t to, Change);
  /// After the last edge: what each triangle's labels are. Outside of everything they are `outside`.
  void label(const State& outside);

  struct Tile {
    std::array<std::uint32_t, 3> v;     // counterclockwise
    std::array<std::uint32_t, 3> next;  // across the edge from v[k] to v[k + 1]
    std::array<std::int32_t, 3> cut;    // what changes there: 0 nothing, else a set's number + 1, negative seen from its right
    std::uint32_t state;
  };
  std::span<const Tile> tiles() const { return tiles_; }
  const State& state(const Tile& t) const { return states_[t.state]; }
  std::uint32_t state_count() const { return std::uint32_t(states_.size()); }
  const State& state(std::uint32_t k) const { return states_[k]; }
  Point point(std::uint32_t v) const { return points_[v]; }
  std::size_t point_count() const { return points_.size(); }

 private:
  struct Edge {
    std::uint32_t tile, side;
  };
  std::uint32_t put(Point);
  std::uint32_t insert_in(std::uint32_t tile, std::uint32_t v);
  void insert_on(Edge, std::uint32_t v);
  void settle(std::vector<Edge>&, std::uint32_t v);
  void flip(Edge);
  void join(std::uint32_t t, std::uint32_t side, std::uint32_t n, std::uint32_t from);
  void constrain(Edge, std::int32_t set);
  void route(std::uint32_t from, std::uint32_t to, std::int32_t set, int depth);
  std::int32_t set_of(const State&);
  std::int32_t sum(std::int32_t a, std::int32_t b);
  bool find(std::uint32_t from, std::uint32_t to, Edge& out) const;
  template <class F>
  bool around(std::uint32_t v, F&& f) const;

  std::vector<Point> points_;
  std::vector<std::uint32_t> at_;  // per point: a tile that has it
  std::vector<Tile> tiles_;
  std::vector<State> sets_, states_;
  std::unordered_map<std::uint64_t, std::uint32_t> known_;
  std::uint32_t last_ = 0;
  std::vector<Edge> todo_;
};

}  // namespace palladion::render::cuts
