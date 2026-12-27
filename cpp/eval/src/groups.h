// The groups of a frame's draws (C2; package.fbs Node.part, isolate, blend, LayerOpacity), worked out from a finished
// list: what a node's place holds lies together in the paint order, so each node that shows as one is a run of the draws.
// frame_snapshot.cpp and C12 N1's writer both make them here.
//
// A node that stands beside another (paint_order.h) is in the groups that one's place is in, and in none of those it
// leaves. What fades the pictures of the groups above it that no longer hold it (their LayerOpacity, and the Opacity of
// one that fades as one, NodePrep::fades, and of all above it) then fades what it and its subtree draw as one: their part
// in its picture, as Opacity's is in EvaluatedNode::within. Each fades it once: not again where it fades a picture its
// place lies in too (paint_order.h layers_over, opacities_around). Where one of them isolates, so does it: what it holds
// goes on blending among itself, while they fade and once they have. A node that may be so ordered is always one of
// Impl::grouped, so the ways up from it are found here alone.
#pragma once
#include <algorithm>
#include <cstdint>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include "palladion/eval/paint_order.h"
#include "palladion/ir/draw_groups.h"
#include "scene_impl.h"

namespace palladion::eval {

/// What fades the picture of node `n`, prepared as `p`, as a group of its own; `within`: its EvaluatedNode::within there.
inline double picture_fade(const NodePrep& p, const EvaluatedNode& n, double within) {
  const auto unit = [](double v) { return v > 0 ? (v < 1 ? v : 1) : 0; };
  return unit(n[schema::PropertyId::LayerOpacity][0]) * (p.fades ? unit(within) : 1);
}

class GroupRuns {
 public:
  /// Where every node is at its own place.
  explicit GroupRuns(const SceneEvaluator::Impl& e) : e_(e), runs_(e.grouped.size()), up_(e.group_up) {}
  /// `beside`: who stands beside whom at the instant.
  GroupRuns(const SceneEvaluator::Impl& e, const Beside& beside) : GroupRuns(e) {
    if (beside.empty() || e.grouped.empty()) return;
    away_.assign(beside.all().begin(), beside.all().end());
    up_now_ = e.group_up;
    for (const auto& [node, host] : beside.all()) {
      const std::size_t g = std::size_t(e.group_of[node]);
      up_now_[g] = around(beside, host);
      placed_.push_back(std::uint32_t(g));
    }
    up_ = up_now_;
  }
  /// The groups of the picture of node `source` alone (package.fbs SoftPicture): those of what its place holds, itself
  /// without its fade and its blend mode, which are no part of its picture.
  GroupRuns(const SceneEvaluator::Impl& e, const Beside& beside, std::uint32_t source) : GroupRuns(e, beside) {
    source_ = source;
    if (!e.group_of.empty()) stop_ = around(beside, source);
  }
  /// The groups of a picture that lies in group `group` (Impl::grouped), which is none of its own, nor are those above.
  void below(std::int32_t group) { stop_ = group; }
  GroupRuns(const GroupRuns&) = delete;  // up_ may point into it
  GroupRuns& operator=(const GroupRuns&) = delete;

  /// The next `count` draws of the list are of nodes whose innermost group is `group` (Impl::group_of).
  void add(std::int32_t group, std::uint32_t count) {
    if (count == 0) return;
    const std::uint32_t last = at_ + count;
    for (std::int32_t g = group; g >= 0 && g != stop_; g = up_[std::size_t(g)]) {
      Run& r = runs_[std::size_t(g)];
      if (r.last == 0) r.first = at_;
      r.last = last;
    }
    at_ = last;
  }

  /// The groups in paint order, an outer one before those inside it. `node(i)`: node i at the step's instant;
  /// `shown(i)`: whether it and every node above it are visible there; `within(i)`: node i's EvaluatedNode::within, in
  /// the picture that is drawn. None that has no draw, or no effect there.
  template <class Node, class Shown, class Within>
  std::vector<schema::DrawGroup> made(Node&& node, Shown&& shown, Within&& within) const {
    std::vector<schema::DrawGroup> out;
    std::vector<std::uint32_t> order;
    const std::vector<Left> left = leaves(node);
    for (std::uint32_t g = 0; g < runs_.size(); ++g)  // a clip, or a mask that is no group itself, is none
      if (runs_[g].last != 0 && (e_.nodes[e_.grouped[g]].picture || (!left.empty() && left[g].isolate))) order.push_back(g);
    // Of two over the same draws the outer one is the earlier node; with a node out of its own place, the one that has
    // fewer above it.
    std::vector<std::uint32_t> depth(up_now_.size());
    for (std::uint32_t g : placed_.empty() ? std::span<const std::uint32_t>{} : std::span<const std::uint32_t>(order))
      for (std::int32_t a = up_[g]; a >= 0; a = up_[std::size_t(a)]) ++depth[g];
    std::sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) {
      const Run &x = runs_[a], &y = runs_[b];
      const auto deep = [&](std::uint32_t g) { return depth.empty() ? g : depth[g]; };
      return std::tuple(x.first, ~x.last, deep(a)) < std::tuple(y.first, ~y.last, deep(b));
    });
    for (std::uint32_t g : order) {
      const NodePrep& p = e_.nodes[e_.grouped[g]];
      const Run& r = runs_[g];
      const Run* clip = p.clip >= 0 ? &runs_[std::size_t(e_.group_of[std::size_t(p.clip)])] : nullptr;
      const bool masked = p.mask >= 0 && shown(std::uint32_t(p.mask));
      std::uint32_t mask_first = 0;
      if (masked) {
        const Run& m = runs_[std::size_t(e_.group_of[std::size_t(p.mask)])];
        mask_first = m.last ? m.first : r.last;  // one that draws nothing hides the group
      }
      const bool source = e_.grouped[g] == source_;
      const Left out_of = left.empty() ? Left{} : left[g];  // never of the source
      const float opacity = source ? 1.0f : float(picture_fade(p, node(e_.grouped[g]), within(e_.grouped[g])) * out_of.opacity);
      const schema::BlendMode blend = source ? schema::BlendMode::Normal : p.blend;
      const schema::MaskKind mask = masked ? p.mask_kind : schema::MaskKind::None;
      const bool clipped = clip && clip->last != 0;
      const bool isolate = (p.isolate || out_of.isolate) && (p.mixes || clipped);  // a clip then cuts the picture and not each draw
      if (!clipped && !ir::isolates(isolate, opacity, blend, mask)) continue;
      out.emplace_back(r.first, r.last, mask_first, mask, clipped, isolate, blend, opacity);
    }
    return out;
  }

 private:
  struct Run {
    std::uint32_t first = 0, last = 0;  // no draw: last 0
  };
  /// What a node out of its own place takes from the nodes above it that do not hold it there: whether one isolates, as
  /// each that may fade does, and what fades it as a whole for having left them.
  struct Left {
    bool isolate = false;
    double opacity = 1;
  };

  static double unit(double v) { return v > 0 ? (v < 1 ? v : 1) : 0; }
  /// The innermost group that `node`'s place lies in, itself left out.
  std::int32_t around(const Beside& beside, std::uint32_t node) const {
    while (const auto host = beside.host(node)) node = *host;
    const std::int32_t g = e_.group_of[node];
    return g >= 0 && e_.grouped[std::size_t(g)] == node ? e_.group_up[std::size_t(g)] : g;
  }

  /// By group; empty where every node is at its own place.
  template <class Node>
  std::vector<Left> leaves(Node&& node) const {
    if (placed_.empty()) return {};
    std::vector<Left> out(runs_.size());
    const auto parent = [&](std::uint32_t i) { return e_.nodes[i].parent; };
    const auto host = [&](std::uint32_t i) { return host_in(away_, i); };
    const auto fades = [&](std::uint32_t i) { return e_.nodes[i].fades; };
    const auto up = [&](std::uint32_t i) { return faded_by(e_.nodes, i); };
    std::vector<std::uint32_t> of_source;  // whoever paints with the picture has these
    if (source_ != kNone) of_source = opacities_over(source_, parent, host, fades, up);
    std::vector<char> there(runs_.size(), 0);  // the groups that hold its place, and those above each of them
    std::vector<std::size_t> marked;
    for (std::uint32_t g : placed_) {
      if (runs_[g].last == 0 || e_.grouped[g] == source_) continue;
      for (std::int32_t h = up_[g]; h >= 0; h = up_[std::size_t(h)])
        for (std::int32_t a = h; a >= 0 && !there[std::size_t(a)]; a = e_.group_up[std::size_t(a)])
          there[std::size_t(a)] = 1, marked.push_back(std::size_t(a));
      for (std::int32_t a = e_.group_up[g]; a >= 0 && !there[std::size_t(a)]; a = e_.group_up[std::size_t(a)]) {
        const std::uint32_t above = e_.grouped[std::size_t(a)];
        if (!e_.nodes[above].isolate) continue;
        out[g].isolate = true;
        out[g].opacity *= unit(node(above)[schema::PropertyId::LayerOpacity][0]);
      }
      if (out[g].isolate) {
        std::vector<std::uint32_t> around = of_source;
        opacities_around(e_.grouped[g], parent, host, fades, up, around);
        out[g].opacity *= unit(opacity_apart(e_.grouped[g], around, false, fades, up,
                                             [&](std::uint32_t i) { return node(i)[schema::PropertyId::Opacity][0]; }));
      }
      for (std::size_t a : marked) there[a] = 0;
      marked.clear();
    }
    return out;
  }

  static constexpr std::uint32_t kNone = 0xFFFFFFFFu;
  const SceneEvaluator::Impl& e_;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> away_;  // the nodes out of their own places (Beside::all)
  std::vector<Run> runs_;
  std::span<const std::int32_t> up_;   // per group the next one around it at the instant
  std::vector<std::int32_t> up_now_;   // that, where a node is out of its own place
  std::vector<std::uint32_t> placed_;  // the groups of the nodes that are
  std::uint32_t at_ = 0;
  std::uint32_t source_ = kNone;
  std::int32_t stop_ = -1;
};

}  // namespace palladion::eval
