// The groups of a frame's draws (C2; package.fbs Node.part, isolate, blend, LayerOpacity), worked out from a finished
// list: a node's descendants lie together in the paint order, so each node that shows as one is a run of the draws.
// frame_snapshot.cpp and C12 N1's writer both make them here.
#pragma once
#include <algorithm>
#include <cstdint>
#include <tuple>
#include <vector>

#include "palladion/ir/draw_groups.h"
#include "scene_impl.h"

namespace palladion::eval {

class GroupRuns {
 public:
  explicit GroupRuns(const SceneEvaluator::Impl& e) : e_(e), runs_(e.grouped.size()) {}
  /// The groups of the picture of node `source` alone (package.fbs SoftPicture): those from the source down, itself
  /// without its fade and its blend mode, which are no part of its picture.
  GroupRuns(const SceneEvaluator::Impl& e, std::uint32_t source) : GroupRuns(e) {
    source_ = source;
    const std::int32_t up = e.nodes[source].parent;
    if (!e.group_of.empty()) stop_ = up < 0 ? -1 : e.group_of[std::size_t(up)];
  }

  /// The next `count` draws of the list are of nodes whose innermost group is `group` (Impl::group_of).
  void add(std::int32_t group, std::uint32_t count) {
    if (count == 0) return;
    const std::uint32_t last = at_ + count;
    for (std::int32_t g = group; g >= 0 && g != stop_; g = e_.group_up[std::size_t(g)]) {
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
    for (std::uint32_t g = 0; g < runs_.size(); ++g)  // a clip, or a mask that is no group itself, is none
      if (runs_[g].last != 0 && e_.nodes[e_.grouped[g]].picture) order.push_back(g);
    // Of two over the same draws the outer one is the earlier node.
    std::sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) {
      const Run &x = runs_[a], &y = runs_[b];
      return std::tuple(x.first, ~x.last, a) < std::tuple(y.first, ~y.last, b);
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
      const auto unit = [](double v) { return v > 0 ? (v < 1 ? v : 1) : 0; };
      const bool source = e_.grouped[g] == source_;
      const float opacity = source ? 1.0f
                                   : float(unit(node(e_.grouped[g])[schema::PropertyId::LayerOpacity][0]) *
                                           (p.fades ? unit(within(e_.grouped[g])) : 1));
      const schema::BlendMode blend = source ? schema::BlendMode::Normal : p.blend;
      const schema::MaskKind mask = masked ? p.mask_kind : schema::MaskKind::None;
      const bool clipped = clip && clip->last != 0;
      const bool isolate = p.isolate && (p.mixes || clipped);  // a clip then cuts the picture and not each draw
      if (!clipped && !ir::isolates(isolate, opacity, blend, mask)) continue;
      out.emplace_back(r.first, r.last, mask_first, mask, clipped, isolate, blend, opacity);
    }
    return out;
  }

 private:
  struct Run {
    std::uint32_t first = 0, last = 0;  // no draw: last 0
  };
  const SceneEvaluator::Impl& e_;
  std::vector<Run> runs_;
  std::uint32_t at_ = 0;
  std::uint32_t source_ = 0xFFFFFFFFu;
  std::int32_t stop_ = -1;
};

}  // namespace palladion::eval
