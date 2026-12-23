// What a content is computed from is varies.cpp's step_varies, followed from a step to what it asks of others instead of
// from the sources of change to what they reach; what varies by itself is own_changes'.
#include "still.h"

#include <algorithm>
#include <limits>
#include <map>

namespace palladion::scene::detail {
namespace {

using Kind = EvalStep::Kind;
using P = S::PropertyId;
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min(), kMax = std::numeric_limits<std::int64_t>::max();
/// What places a draw in its content's order, and fades its group as a whole.
constexpr P kOrderProps[] = {P::ZIndex, P::PaintRank, P::LayerOpacity};
/// What the linear part of a node's place is made of: a curve is sampled by the scale it stands at in the scene
/// (run_geometry), and its other places do not reach it.
constexpr P kLinearProps[] = {P::Rotation, P::Angle, P::Scale, P::Choice};

bool among(P p, std::span<const P> ids) { return std::find(ids.begin(), ids.end(), p) != ids.end(); }

}  // namespace

StillFinder::StillFinder(const EvalImpl& e, const Varies& varies) : e_(e), v_(varies) {
  at_node_.assign(e.nodes.size() + 1, 0);
  for (std::uint32_t s : v_.ever_) ++at_node_[e.order[s].node + 1];
  for (std::size_t n = 0; n < e.nodes.size(); ++n) at_node_[n + 1] += at_node_[n];
  of_node_.resize(v_.ever_.size());
  std::vector<std::uint32_t> next(at_node_.begin(), at_node_.end() - 1);
  for (std::uint32_t slot = 0; slot < v_.ever_.size(); ++slot) of_node_[next[e.order[v_.ever_[slot]].node]++] = slot;
  seen_.assign(2 * v_.ever_.size(), 0);
}

void StillFinder::take(std::uint32_t slot, bool scene) {
  const Item item = 2 * slot + (scene ? 1 : 0);
  if (seen_[item] == search_) return;
  seen_[item] = search_;
  stack_.push_back(item);
}

void StillFinder::take_step(std::int32_t step, bool scene) {
  const auto it = std::lower_bound(v_.ever_.begin(), v_.ever_.end(), std::uint32_t(step));
  if (step >= 0 && it != v_.ever_.end() && *it == std::uint32_t(step)) take(std::uint32_t(it - v_.ever_.begin()), scene);
}

template <class Of>
void StillFinder::take_of(std::uint32_t node, Of&& of) {
  for (std::uint32_t k = at_node_[node]; k < at_node_[node + 1]; ++k)
    if (of(e_.order[v_.ever_[of_node_[k]]])) take(of_node_[k]);
}

void StillFinder::take_properties(std::uint32_t node, std::span<const P> ids) {
  take_of(node, [&](const EvalStep& s) { return s.kind == Kind::Property && among(s.property, ids); });
}

void StillFinder::follow(std::uint32_t slot, bool scene) {
  const EvalStep& step = e_.order[v_.ever_[slot]];
  const std::uint32_t n = step.node;
  const eval::NodePrep& p = e_.nodes[n];
  const auto kind = [](Kind k) { return [k](const EvalStep& s) { return s.kind == k; }; };
  // A read's value is what it is wherever its reader stands: what it is taken from is followed into the scene.
  for (std::uint32_t r : step.reads)
    for (std::uint32_t s : v_.reads_[r].steps) take_step(std::int32_t(s));
  if (const auto* f = v_.follows(slot))
    for (std::uint32_t s : f->slots) take(s);
  switch (step.kind) {
    case Kind::Property:
      if (p.morph && eval::is_morph_style(step.property)) take_properties(n, std::span<const P>({P::MorphProgress}));
      break;
    case Kind::Transform:
      take_properties(n, kTransformProps);
      if (p.parent < 0 || (!scene && std::uint32_t(p.parent) == space_)) break;
      for (std::uint32_t k = at_node_[std::size_t(p.parent)]; k < at_node_[std::size_t(p.parent) + 1]; ++k)
        if (e_.order[v_.ever_[of_node_[k]]].kind == Kind::Transform) take(of_node_[k], scene);
      break;
    case Kind::Paint:
      take_properties(n, kPaintProps);
      if (p.parent >= 0) take_of(std::uint32_t(p.parent), kind(Kind::Paint));
      break;
    case Kind::Geometry:
      take_properties(n, kGeometryProps);
      if (p.curve)
        for (std::int32_t m = std::int32_t(n); m >= 0; m = e_.nodes[std::size_t(m)].parent)
          take_properties(std::uint32_t(m), kLinearProps);
      break;
    case Kind::Gradient:
      for (const auto& use : {p.fill_paint, p.stroke_paint}) {
        if (!use) continue;
        if (use->box) take_of(n, kind(Kind::Geometry));
        take_properties(use->node, eval::kGradientProps);
        for (std::uint32_t stop : use->stops) take_properties(stop, eval::kStopProps);
      }
      break;
    case Kind::Content: break;
  }
}

void StillFinder::changes_of(std::span<const std::uint32_t> nodes, const Varies::Frames* present) {
  ++search_;
  found_.clear();
  always_ = v_.every_step_ && !v_.ever_.empty();
  for (std::uint32_t n : nodes) {
    const eval::NodePrep& p = e_.nodes[n];
    // A curve cut to the view and a lattice are made for where they stand in the scene.
    const bool scene = p.clipped_curve || p.lattice;
    for (std::uint32_t k = at_node_[n]; k < at_node_[n + 1]; ++k) {
      const EvalStep& s = e_.order[v_.ever_[of_node_[k]]];
      const bool placed = s.kind == Kind::Transform || (s.kind == Kind::Property && among(s.property, kTransformProps));
      if (scene || !placed) take(of_node_[k]);
      else if (s.kind == Kind::Transform && n != space_) take(of_node_[k], false);
    }
    for (std::int32_t m = std::int32_t(n); m >= 0 && std::uint32_t(m) != space_; m = e_.nodes[std::size_t(m)].parent)
      take_properties(std::uint32_t(m), kOrderProps);
  }
  while (!stack_.empty() && !always_) {
    const Item item = stack_.back();
    stack_.pop_back();
    placed_.clear();
    always_ = v_.own_changes(item / 2, found_, placed_);
    if (!always_) follow(item / 2, item & 1);
  }
  stack_.clear();
  if (always_) found_.assign(1, {kMin, kMax});

  // While they are hidden nothing of them changes; where they come and go, they do.
  if (!present) {
    out_.insert(out_.end(), found_.begin(), found_.end());
    return;
  }
  for (const auto& [from, to] : *present) {
    const std::int64_t a = from == kMin ? kMin : e_.grid.frame_start(from), b = to == kMax ? kMax : e_.grid.frame_start(to);
    if (from != kMin) out_.push_back({a, a});
    if (to != kMax) out_.push_back({b, b});
    for (const TimeChange& c : found_)
      if (c.last > a && c.first < b) out_.push_back({std::max(c.first, a), std::min(c.last, b)});
  }
}

StillTimes StillFinder::find(std::span<const std::uint32_t> nodes, std::uint32_t space) {
  space_ = space;
  out_.clear();
  if (!v_.presence_) {
    changes_of(nodes, nullptr);
  } else {
    // Those shown over the same frames are followed together, so that what they share is walked once.
    std::map<Varies::Frames, std::vector<std::uint32_t>> together;
    for (std::uint32_t n : nodes) together[v_.present_[n]].push_back(n);
    for (const auto& [frames, some] : together)
      if (!frames.empty()) changes_of(some, &frames);
  }
  std::sort(out_.begin(), out_.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  StillTimes made(e_.grid);
  for (const TimeChange& c : out_)
    if (!made.changes_.empty() && c.first <= made.changes_.back().last)
      made.changes_.back().last = std::max(made.changes_.back().last, c.last);
    else
      made.changes_.push_back(c);
  made.changes_.shrink_to_fit();
  return made;
}

Stretch StillTimes::about(std::int64_t frame, const eval::Shutter& shutter, std::int64_t reach) const {
  const auto closes = [&](std::int64_t f) { return eval::step_time(grid_, f, shutter, shutter.steps - 1); };
  const std::int64_t opens = grid_.frame_start(frame);
  // The first change that is not over as the frame opens.
  const auto next = std::partition_point(changes_.begin(), changes_.end(), [&](const TimeChange& c) { return c.last <= opens; });
  Stretch out{frame - reach, frame + reach + 1};
  if (next != changes_.end() && next->first <= closes(out.end - 1)) {
    if (next->first <= closes(frame)) return shutter.steps > 1 ? Stretch{frame, frame} : Stretch{frame, frame + 1};
    const std::int64_t at = grid_.frame_at(next->first);
    out.end = closes(at) < next->first ? at + 1 : at;
  }
  if (next != changes_.begin() && std::prev(next)->last > grid_.frame_start(out.first)) {
    const std::int64_t last = std::prev(next)->last, at = grid_.frame_at(last);
    out.first = grid_.frame_start(at) < last ? at + 1 : at;
  }
  return out;
}

}  // namespace palladion::scene::detail
