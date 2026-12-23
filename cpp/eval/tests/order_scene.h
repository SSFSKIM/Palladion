// Random trees whose nodes may be drawn beside one another (package.fbs Node.order_by, Order), and the order they are
// drawn in as the schema's words say it, written without the engine's walk: each node has an address, the place of
// what it stands in and its own place there, and the drawing order is the addresses sorted.
#pragma once
#include <algorithm>
#include <memory>
#include <random>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

#include "scene_build.h"

namespace palladion::eval::test {

struct OrderScene {
  using P = S::PropertyId;
  struct Node {
    std::int32_t parent = -1;
    bool draws = false;
    std::vector<std::pair<std::uint32_t, bool>> by;         // a node, and whether behind it
    std::vector<double> z, rank, visible, order;            // at each frame
  };
  std::unique_ptr<Package> package = std::make_unique<Package>();
  std::vector<Node> nodes;
  std::int64_t frames = 0;

  void order_by(std::uint32_t i, std::vector<std::pair<std::uint32_t, bool>> by) {
    auto& out = package->pkg->composition->nodes[i]->order_by;
    out.clear();
    for (const auto& [n, behind] : by)
      out.emplace_back(n, behind ? S::OrderSide::Behind : S::OrderSide::InFront);
    nodes[i].by = std::move(by);
  }

  /// Whether node `from` leads to node `to`, each followed to its parent and to every node it lists.
  bool leads(std::uint32_t from, std::uint32_t to) const {
    std::set<std::uint32_t> seen{from};
    std::vector<std::uint32_t> todo{from};
    while (!todo.empty()) {
      const std::uint32_t i = todo.back();
      todo.pop_back();
      std::vector<std::uint32_t> next;
      if (nodes[i].parent >= 0) next.push_back(std::uint32_t(nodes[i].parent));
      for (const auto& [n, behind] : nodes[i].by) next.push_back(n);
      for (std::uint32_t n : next) {
        if (n == to) return true;
        if (seen.insert(n).second) todo.push_back(n);
      }
    }
    return false;
  }
  bool holds(std::uint32_t a, std::uint32_t b) const {
    for (std::int32_t i = std::int32_t(b); i >= 0; i = nodes[std::size_t(i)].parent)
      if (std::uint32_t(i) == a) return true;
    return false;
  }

  // -- the oracle
  /// (0 behind the node, 1 the node itself, 2 what it holds, 3 in front of it), and there by ZIndex, PaintRank, node.
  using Step = std::tuple<int, double, double, std::uint32_t>;
  using Address = std::vector<Step>;

  /// What node i is drawn beside at frame f, or none.
  const std::pair<std::uint32_t, bool>* beside(std::uint32_t i, std::size_t f) const {
    const double k = nodes[i].order[f];
    return k >= 1 && k <= double(nodes[i].by.size()) && k == double(std::int64_t(k)) ? &nodes[i].by[std::size_t(k) - 1]
                                                                                      : nullptr;
  }
  Address address(std::uint32_t i, std::size_t f) const {
    const Node& n = nodes[i];
    const auto* by = beside(i, f);
    Address a;
    if (by)
      a = address(by->first, f);
    else if (n.parent >= 0)
      a = address(std::uint32_t(n.parent), f);
    a.emplace_back(by ? (by->second ? 0 : 3) : 2, n.z[f], n.rank[f], i);
    return a;
  }
  /// Whether what holds the place node i is at shows: its parent, and that of each node it stands beside in turn.
  bool held(std::uint32_t i, std::size_t f) const {
    if (nodes[i].parent >= 0 && !shown(std::uint32_t(nodes[i].parent), f)) return false;
    const auto* by = beside(i, f);
    return !by || held(by->first, f);
  }
  bool shown(std::uint32_t i, std::size_t f) const { return nodes[i].visible[f] != 0 && held(i, f); }

  /// The nodes drawn at frame f, in order.
  std::vector<std::uint32_t> drawn(std::size_t f) const {
    std::vector<std::pair<Address, std::uint32_t>> all;
    for (std::uint32_t i = 0; i < nodes.size(); ++i) {
      if (!nodes[i].draws || !shown(i, f)) continue;
      all.emplace_back(address(i, f), i);
      all.back().first.emplace_back(1, 0, 0, i);  // itself, between what stands behind it and what it holds
    }
    std::sort(all.begin(), all.end());
    std::vector<std::uint32_t> out;
    for (const auto& [a, i] : all) out.push_back(i);
    return out;
  }
};

/// A tree of up to `count` groups and squares over `frames` frames: ranks that tie often, visibility, ranks and orders
/// at rest and changed by steps, and lists of up to three nodes to be drawn beside, none of them refused.
/// `view`: some of it under the composition's view group, which pans. `still`: nothing changes but the view.
inline OrderScene order_scene(std::uint32_t seed, std::uint32_t count, std::int64_t frames, bool view = false,
                              bool still = false) {
  using P = S::PropertyId;
  OrderScene out;
  out.frames = frames;
  Package& s = *out.package;
  std::mt19937 rng(seed);
  const auto pick = [&](std::uint32_t n) { return std::uint32_t(rng() % n); };
  const auto note = [&](std::int32_t parent, bool draws) {
    out.nodes.push_back({parent, draws, {}, {}, {}, {}, {}});
    return std::uint32_t(out.nodes.size() - 1);
  };
  note(-1, false);  // node 0, the root group
  std::vector<std::uint32_t> clips;  // the intervals of the timing root
  std::uint32_t camera = 0;
  while (out.nodes.size() < count) {
    const std::uint32_t parent = pick(3) ? std::uint32_t(out.nodes.size()) - 1 - pick(std::min<std::uint32_t>(out.nodes.size(), 5))
                                         : pick(std::uint32_t(out.nodes.size()));
    const bool draws = pick(3) != 0;
    const std::uint32_t i = draws ? s.path(parent, unit_square()) : s.group(parent);
    note(std::int32_t(parent), draws);
    if (draws) {
      s.base(i, P::FillColor, constant({0.2, 0.4, 0.8}));
      s.base(i, P::FillOpacity, constant({1}));
      s.base(i, P::StrokeOpacity, constant({0}));
      s.base(i, P::Translation, constant({0.1 * double(pick(20)) - 1, 0.1 * double(pick(20)) - 1, 0}));
    } else if (view && camera == 0 && parent == 0) {
      camera = i;
      s.pkg->composition->view_group = i;
    }
  }
  // Who may stand beside whom.
  for (std::uint32_t i = 1; i < count; ++i) {
    if (pick(3)) continue;
    std::vector<std::pair<std::uint32_t, bool>> by;
    for (std::uint32_t k = 1 + pick(3); k-- > 0;) {
      const std::uint32_t n = 1 + pick(count - 1);
      if (n == i || out.holds(i, n) || out.holds(n, i) || out.leads(n, i)) continue;
      by.emplace_back(n, pick(2) == 0);
      out.order_by(i, by);
    }
  }
  // Each value at rest, and changed by steps.
  const auto value = [&](std::uint32_t i, P id, std::vector<double>& at, double unset, auto&& any) {
    double v = pick(2) ? unset : any();
    if (v != unset) s.base(i, id, constant({v}));
    at.assign(std::size_t(frames), v);
    if (still || pick(3)) return;
    std::set<std::int64_t> when;
    for (std::uint32_t k = 1 + pick(3); k-- > 0;) when.insert(1 + pick(std::uint32_t(frames - 1)));
    for (std::int64_t f : when) {
      v = any();
      const std::uint32_t iv = s.fixed(0);
      clips.push_back(s.seq({s.frames(f), iv}));
      s.tween(i, id, iv, constant({v}), constant({v}));
      std::fill(at.begin() + f, at.end(), v);
    }
  };
  for (std::uint32_t i = 0; i < count; ++i) {
    OrderScene::Node& n = out.nodes[i];
    value(i, P::ZIndex, n.z, 0, [&] { return double(pick(3)) - 1; });
    value(i, P::PaintRank, n.rank, 0, [&] { return double(pick(2)); });
    value(i, P::Visible, n.visible, 1, [&] { return pick(4) ? 1.0 : 0.0; });
    std::vector<double> faded;  // moves nothing in the order
    value(i, P::Opacity, faded, 1, [&] { return pick(2) ? 0.5 : 0.75; });
    n.order.assign(std::size_t(frames), 0);
    if (!n.by.empty())
      value(i, P::Order, n.order, 0, [&] { return double(pick(std::uint32_t(n.by.size()) + 1)); });
  }
  if (camera) {
    const std::uint32_t pan = s.frames(frames);
    clips.push_back(pan);
    s.tween(camera, P::Translation, pan, constant({0, 0, 0}), constant({0.5, -0.25, 0}));
  }
  clips.push_back(s.frames(frames));
  s.t().root = s.par(clips);
  return out;
}

}  // namespace palladion::eval::test
