// When a node shows, as far as the clips on what shows it say: for the bakes that look at some of the frames that show one.
#pragma once
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "scene_impl.h"

namespace palladion::eval {

using Frames = std::vector<std::pair<std::int64_t, std::int64_t>>;  // [first, end) each, ascending

inline constexpr std::int64_t kShownCuts = 61;  // of the scene, where what shows a node moves or is a formula

/// The stretches of the scene's frames over each of which node `i` is shown throughout or not at all, as far as the clips
/// on what shows it and its ancestors say. Where a value there moves, or is a formula, it is looked at on an even grid.
inline Frames stretches(const SceneEvaluator::Impl& e, const FrameGrid& grid, std::int32_t i, std::int64_t frames) {
  std::vector<std::int64_t> cuts{0, frames};
  const auto finer = [&](std::int64_t from, std::int64_t until) {
    for (std::int64_t n = 1; n < kShownCuts; ++n)
      if (const std::int64_t at = n * frames / kShownCuts; at > from && at < until) cuts.push_back(at);
  };
  // The clips of a node with time of its own are not at the scene's instants.
  if (!e.domains.empty() && e.domain_of[std::size_t(i)] != 0) finer(0, frames);
  while (!e.domains.empty() && e.domain_of[std::size_t(i)] != 0) i = e.nodes[std::size_t(e.domains[e.domain_of[std::size_t(i)]].node)].parent;
  for (; i >= 0; i = e.nodes[std::size_t(i)].parent)
    for (const auto property : {schema::PropertyId::Visible, schema::PropertyId::Opacity}) {
      const NodePrep& p = e.nodes[std::size_t(i)];
      if (p.base[std::size_t(property)].program) finer(0, frames);
      const std::int32_t track = p.track[std::size_t(property)];
      if (track < 0) continue;
      const auto& plan = e.static_plan.tracks[std::size_t(track)];
      for (const std::int64_t t : plan.bounds) cuts.push_back(std::clamp<std::int64_t>(grid.frames_ceil(t), 0, frames));
      for (const auto& [from, until] : plan.moving) finer(grid.frame_at(from), grid.frame_at(until));
    }
  std::sort(cuts.begin(), cuts.end());
  cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
  Frames out;
  for (std::size_t n = 0; n + 1 < cuts.size(); ++n) out.push_back({cuts[n], cuts[n + 1]});
  return out;
}

}  // namespace palladion::eval
