// Random trees whose nodes may be drawn beside one another (package.fbs Node.order_by, Order), and the order they are
// drawn in as the schema's words say it, written without the engine's walk: each node has an address, the place of
// what it stands in and its own place there, and the drawing order is the addresses sorted. With layers (Node.part,
// isolate, blend, LayerOpacity) what shows as one is worked out the same way: of each node, what its place holds.
#pragma once
#include <algorithm>
#include <array>
#include <limits>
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
    S::Part part = S::Part::Content;
    S::BlendMode blend = S::BlendMode::Normal;
    S::MaskKind mask_kind = S::MaskKind::None;
    std::int32_t clip = -1, mask = -1;                      // its child that is one
    bool isolates = false;                                  // it does, or it may fade, or it has a mask
    std::vector<double> opacity;                            // Opacity at each frame
    std::vector<double> layer;                              // LayerOpacity at each frame; empty: 1
    // A group that is one picture, by isolating or by its blend mode, fades as one by its Opacity too.
    bool fades() const { return !draws && (isolates || blend != S::BlendMode::Normal); }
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

  /// Whether an order that takes node i beside node n is one a layer refuses (validate.cpp check_orders).
  bool stays(std::uint32_t i, std::uint32_t n) const {
    if (nodes[i].part != S::Part::Content || nodes[n].part != S::Part::Content) return true;
    for (std::int32_t a = nodes[i].parent; a >= 0 && !holds(std::uint32_t(a), n); a = nodes[std::size_t(a)].parent) {
      const Node& up = nodes[std::size_t(a)];
      if (up.part != S::Part::Content || up.clip >= 0 || up.mask >= 0 || up.blend != S::BlendMode::Normal) return true;
    }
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
    const double end = std::numeric_limits<double>::infinity();  // a clip first and a mask last, whatever their z
    const double z = n.part == S::Part::Clip ? -end : n.part == S::Part::Mask ? end : n.z[f];
    a.emplace_back(by ? (by->second ? 0 : 3) : 2, z, n.rank[f], i);
    return a;
  }
  /// Whether what holds the place node i is at shows: its parent, and that of each node it stands beside in turn.
  bool held(std::uint32_t i, std::size_t f) const {
    if (nodes[i].parent >= 0 && !shown(std::uint32_t(nodes[i].parent), f)) return false;
    const auto* by = beside(i, f);
    return !by || held(by->first, f);
  }
  bool shown(std::uint32_t i, std::size_t f) const { return nodes[i].visible[f] != 0 && held(i, f); }

  /// Node i and every node that holds the place it is at, inside out.
  std::vector<std::uint32_t> place(std::uint32_t i, std::size_t f) const {
    std::vector<std::uint32_t> out{i};
    for (std::int32_t at = std::int32_t(i);;) {
      while (const auto* by = beside(std::uint32_t(at), f)) at = std::int32_t(by->first);
      if ((at = nodes[std::size_t(at)].parent) < 0) return out;
      out.push_back(std::uint32_t(at));
    }
  }
  /// Whether node i's place is in the picture of `of`, or in the frame (-1): no Source between them.
  bool in_picture(std::uint32_t i, std::size_t f, std::int64_t of = -1) const {
    for (std::uint32_t a : place(i, f)) {
      if (a == of) return true;
      if (nodes[a].part == S::Part::Source) return false;
    }
    return of < 0;
  }

  /// The nodes drawn at frame f, in order; or in the picture of node `of`.
  std::vector<std::uint32_t> drawn(std::size_t f, std::int64_t of = -1) const {
    std::vector<std::pair<Address, std::uint32_t>> all;
    for (std::uint32_t i = 0; i < nodes.size(); ++i) {
      if (!nodes[i].draws || !shown(i, f) || !in_picture(i, f, of)) continue;
      all.emplace_back(address(i, f), i);
      all.back().first.emplace_back(1, 0, 0, i);  // itself, between what stands behind it and what it holds
    }
    std::sort(all.begin(), all.end());
    std::vector<std::uint32_t> out;
    for (const auto& [a, i] : all) out.push_back(i);
    return out;
  }

  // What fades by Opacity, as sets of nodes: whatever is in one fades once.
  using Nodes = std::set<std::uint32_t>;
  /// Node i and those above it whose Opacity reaches it (none from above a mask's group), up to the nearest above it
  /// that fades as one; `far`: from that one on.
  Nodes near(std::uint32_t i, bool far = false) const {
    Nodes out;
    bool past = false;
    for (std::int32_t a = std::int32_t(i); a >= 0; a = nodes[std::size_t(a)].parent) {
      past = past || (a != std::int32_t(i) && nodes[std::size_t(a)].fades());
      if (past == far) out.insert(std::uint32_t(a));
      if (nodes[std::size_t(a)].part == S::Part::Mask) break;
    }
    return out;
  }
  /// Those that fade the pictures node i stands in: of each group that holds its place and fades as one, all that
  /// reach it; of each node there that is beside another, those that fade its part of the pictures it left.
  Nodes around(std::uint32_t i, std::size_t f) const {
    Nodes out;
    const std::vector<std::uint32_t> held = place(i, f);
    for (std::size_t k = 1; k < held.size(); ++k) {
      if (nodes[held[k]].fades()) out.merge(near(held[k]));
      if (nodes[held[k]].fades() || beside(held[k], f)) out.merge(near(held[k], true));
    }
    return out;
  }
  /// All that fade what node i draws.
  Nodes over(std::uint32_t i, std::size_t f) const {
    Nodes out = around(i, f);
    out.merge(near(i)), out.merge(near(i, true));
    return out;
  }
  /// The Opacity of those in `of` that fade node i itself: not those that fade what it stands in, nor, in the picture
  /// of node `source`, those that fade that one, which are its user's.
  double fade_of(const Nodes& of, std::uint32_t i, std::size_t f, std::int64_t source = -1) const {
    Nodes known = around(i, f);
    if (source >= 0) known.merge(over(std::uint32_t(source), f));
    double out = 1;
    for (std::uint32_t a : of)
      if (!known.count(a)) out *= nodes[a].opacity[f];
    return out;
  }
  /// What fades each draw of node i.
  double within(std::uint32_t i, std::size_t f, std::int64_t source = -1) const { return fade_of(near(i), i, f, source); }
  /// Whether something that may ever lie in node g, and in nothing in it that isolates, blends otherwise than normally:
  /// where nothing does, that g isolates changes nothing.
  bool mixes(std::uint32_t g) const {
    std::set<std::uint32_t> seen;
    std::vector<std::uint32_t> todo;
    const auto may_lie_in = [&](std::uint32_t i) {  // the parents of the places i may have, now or beside another
      std::set<std::uint32_t> at{i};
      std::vector<std::uint32_t> next{i};
      while (!next.empty()) {
        const std::uint32_t k = next.back();
        next.pop_back();
        if (nodes[k].parent >= 0 && seen.insert(std::uint32_t(nodes[k].parent)).second) todo.push_back(std::uint32_t(nodes[k].parent));
        for (const auto& [n, behind] : nodes[k].by)
          if (at.insert(n).second) next.push_back(n);
      }
    };
    for (std::uint32_t i = 0; i < nodes.size(); ++i)
      if (nodes[i].blend != S::BlendMode::Normal) may_lie_in(i);
    while (!todo.empty()) {
      const std::uint32_t i = todo.back();
      todo.pop_back();
      if (i == g) return true;
      if (!nodes[i].isolates) may_lie_in(i);
    }
    return false;
  }

  /// A run of the draws that shows as one: S::DrawGroup, with the node it is of.
  struct Group {
    std::uint32_t first = 0, last = 0, mask_first = 0;
    S::MaskKind mask = S::MaskKind::None;
    bool clipped = false, isolate = false;
    S::BlendMode blend = S::BlendMode::Normal;
    float opacity = 1;
    std::uint32_t node = 0;
    bool left = false;  // its node left a layer that isolates or fades
  };
  /// The layers over `draws` (drawn(f)), an outer one before those inside it: each node's picture is of the draws whose
  /// place it holds. A node beside another leaves those above it that do not hold it there, each with its LayerOpacity,
  /// but for those that act on it there: of what holds its place, and of whatever is above one of these. `of`: the
  /// draws are those of its picture (drawn(f, of)), which nothing above it fades.
  std::vector<Group> groups(const std::vector<std::uint32_t>& draws, std::size_t f, std::int64_t of = -1) const {
    std::vector<std::vector<std::uint32_t>> places;
    for (std::uint32_t d : draws) places.push_back(place(d, f));
    const auto has = [](const std::vector<std::uint32_t>& in, std::uint32_t x) {
      return std::find(in.begin(), in.end(), x) != in.end();
    };
    std::vector<std::pair<std::size_t, Group>> all;  // with how many hold its place
    for (std::uint32_t i = 0; i < nodes.size(); ++i) {
      const Node& n = nodes[i];
      if (n.part == S::Part::Clip) continue;
      Group g;
      g.node = i;
      std::int64_t first = -1;
      for (std::uint32_t k = 0; k < draws.size(); ++k)
        if (has(places[k], i)) first = first < 0 ? k : first, g.last = k + 1;
      if (first < 0) continue;
      g.first = std::uint32_t(first);
      g.clipped = n.clip >= 0 && shown(std::uint32_t(n.clip), f);
      if (n.mask >= 0 && shown(std::uint32_t(n.mask), f)) {
        g.mask = n.mask_kind;
        for (g.mask_first = g.first; g.mask_first < g.last && !has(places[g.mask_first], std::uint32_t(n.mask));) ++g.mask_first;
      }
      g.isolate = n.isolates;
      g.blend = n.blend;
      const auto layer = [&](std::uint32_t a) { return nodes[a].layer.empty() ? 1 : nodes[a].layer[f]; };
      double opacity = layer(i) * (n.fades() ? within(i, f, of) : 1);
      const std::vector<std::uint32_t> held = place(i, f);
      const auto acts = [&](std::uint32_t a) {
        return std::any_of(held.begin() + 1, held.end(), [&](std::uint32_t h) { return holds(a, h); });
      };
      if (beside(i, f))
        for (std::int32_t a = n.parent; a >= 0; a = nodes[std::size_t(a)].parent) {
          const Node& up = nodes[std::size_t(a)];
          if (acts(std::uint32_t(a))) continue;
          g.left = g.left || up.isolates;
          g.isolate = g.isolate || up.isolates;
          opacity *= layer(std::uint32_t(a));
        }
      if (beside(i, f)) opacity *= fade_of(near(i, true), i, f, of);
      g.isolate = g.isolate && (g.clipped || mixes(i));
      g.opacity = float(opacity);
      if (g.clipped || g.isolate || g.opacity != 1 || g.blend != S::BlendMode::Normal || g.mask != S::MaskKind::None)
        all.emplace_back(held.size(), g);
    }
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) {
      return std::tuple(a.second.first, ~a.second.last, a.first) < std::tuple(b.second.first, ~b.second.last, b.first);
    });
    std::vector<Group> out;
    for (const auto& [depth, g] : all) out.push_back(g);
    return out;
  }
};

/// A tree of up to `count` groups and squares over `frames` frames: ranks that tie often, visibility, ranks and orders
/// at rest and changed by steps, and lists of up to three nodes to be drawn beside, none of them refused.
/// `view`: some of it under the composition's view group, which pans. `still`: nothing changes but the view.
/// `layers`: some of them show as one, are cut by a clip or a mask, blend as one, or are only a source of pictures.
inline OrderScene order_scene(std::uint32_t seed, std::uint32_t count, std::int64_t frames, bool view = false,
                              bool still = false, bool layers = false) {
  using P = S::PropertyId;
  OrderScene out;
  out.frames = frames;
  Package& s = *out.package;
  std::mt19937 rng(seed);
  const auto pick = [&](std::uint32_t n) { return std::uint32_t(rng() % n); };
  const auto note = [&](std::int32_t parent, bool draws) {
    OrderScene::Node n;
    n.parent = parent, n.draws = draws;
    out.nodes.push_back(std::move(n));
    return std::uint32_t(out.nodes.size() - 1);
  };
  note(-1, false);  // node 0, the root group
  std::vector<std::uint32_t> clips;  // the intervals of the timing root
  std::uint32_t camera = 0;
  while (out.nodes.size() < count) {
    std::uint32_t parent = pick(3) ? std::uint32_t(out.nodes.size()) - 1 - pick(std::min<std::uint32_t>(out.nodes.size(), 5))
                                   : pick(std::uint32_t(out.nodes.size()));
    if (out.nodes[parent].part == S::Part::Clip) parent = std::uint32_t(out.nodes[parent].parent);  // it holds nothing
    S::Part part = S::Part::Content;
    if (layers && !out.nodes[parent].draws && parent != 0 && pick(3) == 0) {
      const OrderScene::Node& up = out.nodes[parent];
      const std::array<S::Part, 3> parts{S::Part::Clip, S::Part::Mask, S::Part::Source};
      part = parts[pick(3)];
      if ((part == S::Part::Clip && up.clip >= 0) || (part == S::Part::Mask && up.mask >= 0)) part = S::Part::Content;
    }
    const bool draws = part == S::Part::Clip || pick(3) != 0;
    const std::uint32_t i = draws ? s.path(parent, unit_square()) : s.group(parent);
    note(std::int32_t(parent), draws);
    if (draws) {
      if (layers)  // told apart by colour, where a picture's draws name no node
        s.base(i, P::FillColor, constant({double(i % 16) / 16, double(i / 16) / 16, 0.5}));
      else
        s.base(i, P::FillColor, constant({0.2, 0.4, 0.8}));
      s.base(i, P::FillOpacity, constant({1}));
      s.base(i, P::StrokeOpacity, constant({0}));
      s.base(i, P::Translation, constant({0.1 * double(pick(20)) - 1, 0.1 * double(pick(20)) - 1, 0}));
    } else if (view && camera == 0 && parent == 0) {
      camera = i;
      s.pkg->composition->view_group = i;
    }
    OrderScene::Node &n = out.nodes[i], &up = out.nodes[parent];
    S::NodeT& in = *s.pkg->composition->nodes[i];
    n.part = in.part = part;
    if (part == S::Part::Clip) up.clip = std::int32_t(i);
    if (part == S::Part::Mask) {
      up.mask = std::int32_t(i), up.isolates = true;
      up.mask_kind = s.pkg->composition->nodes[parent]->mask_kind = pick(2) ? S::MaskKind::Alpha : S::MaskKind::Luminance;
    }
    if (!layers) continue;
    if (pick(3) == 0) {
      s.base(i, P::Angle, constant({0.25 * double(pick(24))}));
      s.base(i, P::Scale, constant({0.5 + 0.25 * double(pick(4)), 0.5 + 0.25 * double(pick(4)), 1}));
    }
    if (part == S::Part::Clip) continue;
    if (pick(8) == 0) n.isolates = in.isolate = true;
    if (part != S::Part::Mask && pick(6) == 0) n.blend = in.blend = pick(2) ? S::BlendMode::Multiply : S::BlendMode::Screen;
  }
  // Who may stand beside whom.
  for (std::uint32_t i = 1; i < count; ++i) {
    if (pick(3)) continue;
    std::vector<std::pair<std::uint32_t, bool>> by;
    for (std::uint32_t k = 1 + pick(3); k-- > 0;) {
      const std::uint32_t n = 1 + pick(count - 1);
      if (n == i || out.holds(i, n) || out.holds(n, i) || out.leads(n, i) || out.stays(i, n)) continue;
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
    value(i, P::Opacity, n.opacity, 1, [&] { return pick(2) ? 0.5 : 0.75; });
    n.order.assign(std::size_t(frames), 0);
    if (!n.by.empty())
      value(i, P::Order, n.order, 0, [&] { return double(pick(std::uint32_t(n.by.size()) + 1)); });
    if (layers && n.part != S::Part::Clip && pick(3) == 0) {
      const std::size_t tracks = s.pkg->composition->tracks.size();
      value(i, P::LayerOpacity, n.layer, 1, [&] { return 0.25 * double(1 + pick(4)); });
      n.isolates = n.isolates || n.layer[0] != 1 || s.pkg->composition->tracks.size() != tracks;
    }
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
