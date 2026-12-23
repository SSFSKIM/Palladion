// The order 2D content is painted in at an instant (package.fbs ZIndex, PaintRank, Order and Node.order_by): siblings
// by ZIndex, then PaintRank, then node order, a node before its children, and a node whose Order picks an entry beside
// the node that entry names instead of among its own siblings. One walk for all that need it: the snapshot
// (frame_snapshot.cpp), the frame description's reference order (cpp/scene writer.cpp, whose own walk of what varies is
// checked against it) and the lint's.
//
// Where a layer comes to be drawn as one picture (C2's groups, schema 42), the picture of the layer the named node is in
// is the run of what this walk emits between that layer's node and the last of its subtree: what stands beside a node
// inside it is in the run by its place here. Its own layers' fades are then its own to carry (EvaluatedNode::opacity
// is), and a clip, a mask or a blur of theirs can't be: that refusal belongs beside this file's others, in
// validate.cpp's check_orders.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// A node that may be ordered by others: its entries, in Order's numbers, and every node that takes to be followed from
/// it, through theirs, in any choice (what its place can depend on), ascending.
struct Ordered {
  struct Entry {
    std::uint32_t node = 0;
    bool behind = false;
  };
  std::uint32_t node = 0;
  std::vector<Entry> by;
  std::vector<std::uint32_t> reach;

  /// Which entry Order's value picks: k for by[k - 1], or 0, the node's own place.
  std::size_t pick(double order) const {
    return order >= 1 && order <= double(by.size()) && order == std::floor(order) ? std::size_t(order) : 0;
  }
  const Entry* at(double order) const {
    const std::size_t k = pick(order);
    return k ? &by[k - 1] : nullptr;
  }
};

/// The nodes of a validated composition that name others to be ordered by, ascending; empty for one that has none.
std::vector<Ordered> ordered_nodes(const schema::Composition& composition);

/// Who stands beside whom at an instant. `at(i)` is node i's EvaluatedNode then.
class Beside {
 public:
  struct Place {
    std::uint32_t host = 0;
    bool behind = false;
    double z = 0, rank = 0;
    std::uint32_t node = 0;
  };

  template <class NodeAt>
  Beside(std::span<const Ordered> ordered, const NodeAt& at) {
    for (const Ordered& o : ordered) {
      const EvaluatedNode& n = at(o.node);
      if (const Ordered::Entry* e = o.at(n[schema::PropertyId::Order][0])) {
        const auto [z, rank] = key(n);
        places_.push_back({e->node, e->behind, z, rank, o.node});
        away_.push_back(o.node);
      }
    }
    std::sort(places_.begin(), places_.end(), [](const Place& a, const Place& b) {
      return std::tie(a.host, a.behind, a.z, a.rank, a.node) < std::tie(b.host, b.behind, b.z, b.rank, b.node);
    });
  }

  /// Where a node stands among those side by side with it; a value that is not a number is 0.
  static std::pair<double, double> key(const EvaluatedNode& n) {
    const auto z = [](double v) { return std::isnan(v) ? 0.0 : v; };
    return {z(n[schema::PropertyId::ZIndex][0]), z(n[schema::PropertyId::PaintRank][0])};
  }

  bool empty() const { return places_.empty(); }
  /// Whether the node is not at its own place.
  bool away(std::uint32_t node) const { return std::binary_search(away_.begin(), away_.end(), node); }
  /// Those on one side of `host`, in the order they are painted in.
  std::span<const Place> of(std::uint32_t host, bool behind) const {
    const auto side = [&](const Place& p) { return std::pair(p.host, p.behind); };
    const auto first = std::partition_point(places_.begin(), places_.end(),
                                            [&](const Place& p) { return side(p) < std::pair(host, behind); });
    const auto last = std::partition_point(first, places_.end(),
                                           [&](const Place& p) { return side(p) == std::pair(host, behind); });
    return {first, last};
  }

 private:
  std::vector<Place> places_;
  std::vector<std::uint32_t> away_;  // ascending, as `ordered` is
};

/// Calls `emit` on the nodes under `siblings` that are visible, in paint order. `at(i)` is node i's EvaluatedNode,
/// `children(i)` its children in node order. A hidden node's subtree is hidden with it, and what stands beside the
/// node is not: its own visibility says whether it shows (scene.cpp's paint step).
template <class NodeAt, class Children, class Emit>
void paint_in_order(std::span<const std::uint32_t> siblings, const Beside& beside, const NodeAt& at,
                    const Children& children, Emit&& emit) {
  std::vector<std::uint32_t> order(siblings.begin(), siblings.end());
  if (!beside.empty()) std::erase_if(order, [&](std::uint32_t i) { return beside.away(i); });
  std::stable_sort(order.begin(), order.end(),
                   [&](std::uint32_t a, std::uint32_t b) { return Beside::key(at(a)) < Beside::key(at(b)); });
  const auto whole = [&](auto&& self, std::uint32_t i) -> void {
    if (!beside.empty())
      for (const Beside::Place& p : beside.of(i, true)) self(self, p.node);
    if (at(i).visible) {
      emit(i);
      paint_in_order(children(i), beside, at, children, emit);
    }
    if (!beside.empty())
      for (const Beside::Place& p : beside.of(i, false)) self(self, p.node);
  };
  for (std::uint32_t i : order) whole(whole, i);
}

}  // namespace palladion::eval
