// The order 2D content is painted in at an instant (package.fbs ZIndex, PaintRank, Part, Order and Node.order_by):
// siblings by paint_key, then node order, a node before its children, and a node whose Order picks an entry beside the
// node that entry names instead of among its own siblings. One walk for all that need it: the snapshot
// (frame_snapshot.cpp), the frame description's reference order and a SoftPicture's content (cpp/scene writer.cpp, whose
// own walk of what varies is checked against the first) and the lint's.
//
// A node that shows as one is the run of what this walk emits between it and the last of its subtree, and of what stands
// beside a node inside it: so a node placed there is in that node's picture (cpp/eval/src/groups.h), and out of those of
// the layers it leaves, whose fades it takes with it.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include "palladion/eval/reads.h"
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

/// The nodes that `source`'s place may hold at some instant: it, `below` it (each node's children), and whatever may
/// stand beside one of them, with its own. Each once, a node before what it holds.
std::vector<std::uint32_t> may_hold(std::uint32_t source, std::span<const std::vector<std::uint32_t>> below,
                                    std::span<const Ordered> ordered);

/// The node that `node` stands beside by `away`, pairs of the two by the first (Beside::all), or none at its own place.
inline std::optional<std::uint32_t> host_in(std::span<const std::pair<std::uint32_t, std::uint32_t>> away, std::uint32_t node) {
  const auto x = std::partition_point(away.begin(), away.end(), [&](const auto& a) { return a.first < node; });
  return x != away.end() && x->first == node ? std::optional(x->second) : std::nullopt;
}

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
        away_.push_back({o.node, e->node});
      }
    }
    std::sort(places_.begin(), places_.end(), [](const Place& a, const Place& b) {
      return std::tie(a.host, a.behind, a.z, a.rank, a.node) < std::tie(b.host, b.behind, b.z, b.rank, b.node);
    });
  }

  /// Where a node stands among those side by side with it. What may be ordered is Content (validate.cpp check_orders).
  static std::pair<double, double> key(const EvaluatedNode& n, schema::Part part = schema::Part::Content) {
    return paint_key(part, n[schema::PropertyId::ZIndex][0], n[schema::PropertyId::PaintRank][0]);
  }

  bool empty() const { return places_.empty(); }
  /// Whether the node is not at its own place.
  bool away(std::uint32_t node) const { return host(node).has_value(); }
  /// The node it stands beside, or none at its own place.
  std::optional<std::uint32_t> host(std::uint32_t node) const { return host_in(away_, node); }
  /// Those not at their own places, each with the node it stands beside.
  std::span<const std::pair<std::uint32_t, std::uint32_t>> all() const { return away_; }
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
  std::vector<std::pair<std::uint32_t, std::uint32_t>> away_;  // by node, as `ordered` is
};

/// The nodes whose LayerOpacity fades node i, itself first and each once: those that hold its place, and those above i or
/// above one of these, whose fades a node takes along where it stands (cpp/eval/src/groups.h). `parent(n)` is -1 for a
/// root; `host(n)`, the node n stands beside, or none.
template <class Parent, class Host>
std::vector<std::uint32_t> layers_over(std::uint32_t i, const Parent& parent, const Host& host) {
  std::vector<std::uint32_t> out;
  for (std::int32_t at = std::int32_t(i); at >= 0;) {
    for (std::int32_t a = at; a >= 0 && std::find(out.begin(), out.end(), std::uint32_t(a)) == out.end(); a = parent(std::uint32_t(a)))
      out.push_back(std::uint32_t(a));
    while (const std::optional<std::uint32_t> by = host(std::uint32_t(at))) at = std::int32_t(*by);
    at = parent(std::uint32_t(at));
  }
  return out;
}

/// The nodes whose Opacity fades the pictures that node i's place lies in, each once: of each group there that fades as
/// one (`fades(n)`; package.fbs Opacity), it and all above it; of a node there that is out of its own place, the nearest
/// of these above it and all above that, which its part in their pictures takes along (cpp/eval/src/groups.h). `parent`
/// and `host` as layers_over takes them; `above(n)`: the node whose Opacity reaches n, its parent, or -1 (a mask's:
/// package.fbs Part). `out` may hold some already, each with all above it.
template <class Parent, class Host, class Fades, class Above>
void opacities_around(std::uint32_t i, const Parent& parent, const Host& host, const Fades& fades, const Above& above,
                      std::vector<std::uint32_t>& out) {
  const auto known = [&](std::int32_t a) { return std::find(out.begin(), out.end(), std::uint32_t(a)) != out.end(); };
  for (std::int32_t at = std::int32_t(i);;) {
    while (const std::optional<std::uint32_t> by = host(std::uint32_t(at))) at = std::int32_t(*by);
    if ((at = parent(std::uint32_t(at))) < 0) return;
    std::int32_t a = at;
    if (host(std::uint32_t(at))) {
      while (a >= 0 && !fades(std::uint32_t(a))) a = above(std::uint32_t(a));
    } else if (!fades(std::uint32_t(at))) {
      a = -1;
    }
    for (; a >= 0 && !known(a); a = above(std::uint32_t(a))) out.push_back(std::uint32_t(a));
  }
}
/// Those whose Opacity fades what node i draws, each once: it and all above it, and those that act on its place.
template <class Parent, class Host, class Fades, class Above>
std::vector<std::uint32_t> opacities_over(std::uint32_t i, const Parent& parent, const Host& host, const Fades& fades,
                                          const Above& above) {
  std::vector<std::uint32_t> out;
  for (std::int32_t a = std::int32_t(i); a >= 0; a = above(std::uint32_t(a))) out.push_back(std::uint32_t(a));
  opacities_around(i, parent, host, fades, above, out);
  return out;
}
/// What fades node i's own part of a picture that others hold it in: the Opacity of it and of those above it, but for
/// those in `around`, which fade that picture. `within`: only as far as the nearest that fades as one, for each draw it
/// has; else only from that one on, for its part as a whole (cpp/eval/src/groups.h).
template <class Fades, class Above, class Opacity>
double opacity_apart(std::uint32_t i, std::span<const std::uint32_t> around, bool within, const Fades& fades, const Above& above,
                     const Opacity& opacity) {
  double out = 1;
  bool past = false;
  for (std::int32_t a = std::int32_t(i); a >= 0; a = above(std::uint32_t(a))) {
    past = past || (a != std::int32_t(i) && fades(std::uint32_t(a)));
    if (past == within) {
      if (within) break;
      continue;
    }
    if (a == std::int32_t(i) || std::find(around.begin(), around.end(), std::uint32_t(a)) == around.end()) out *= opacity(std::uint32_t(a));
  }
  return out;
}

/// What is left of `opacity`, which reached the node `top`, for the draws of node i, which stands beside another below it:
/// all of it where i's own fades go up to `top`, and 1 where a group that fades as one has it: `top` itself, one above i,
/// or one that holds i's place.
template <class Parent, class Host, class Fades, class Above>
double opacity_from(std::uint32_t top, std::uint32_t i, double opacity, const Parent& parent, const Host& host, const Fades& fades,
                    const Above& above) {
  std::int32_t a = std::int32_t(i);
  while (a >= 0 && a != std::int32_t(top) && (a == std::int32_t(i) || !fades(std::uint32_t(a)))) a = above(std::uint32_t(a));
  if (a != std::int32_t(top) || fades(top)) return 1;
  std::vector<std::uint32_t> around;
  opacities_around(i, parent, host, fades, above, around);
  return std::find(around.begin(), around.end(), top) == around.end() ? opacity : 1;
}

/// Calls `emit` on the nodes under `siblings` that `shows` holds of, in paint order. `at(i)` is node i's EvaluatedNode,
/// `children(i)` its children in node order, `part(i)` what it is to its parent. No Source is painted. A hidden node's
/// subtree is hidden with it, and what stands beside the node is not: its own visibility says whether it shows
/// (scene.cpp's paint step).
template <class NodeAt, class Children, class PartOf, class Shows, class Emit>
void paint_in_order(std::span<const std::uint32_t> siblings, const Beside& beside, const NodeAt& at,
                    const Children& children, const PartOf& part, const Shows& shows, Emit&& emit) {
  std::vector<std::uint32_t> order(siblings.begin(), siblings.end());
  std::erase_if(order, [&](std::uint32_t i) { return part(i) == schema::Part::Source || beside.away(i); });
  const auto key = [&](std::uint32_t i) { return Beside::key(at(i), part(i)); };
  std::stable_sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) { return key(a) < key(b); });
  const auto whole = [&](auto&& self, std::uint32_t i) -> void {
    if (!beside.empty())
      for (const Beside::Place& p : beside.of(i, true)) self(self, p.node);
    if (shows(i)) {
      emit(i);
      paint_in_order(children(i), beside, at, children, part, shows, emit);
    }
    if (!beside.empty())
      for (const Beside::Place& p : beside.of(i, false)) self(self, p.node);
  };
  for (std::uint32_t i : order) whole(whole, i);
}

}  // namespace palladion::eval
