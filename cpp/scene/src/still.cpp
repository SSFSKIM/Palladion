// What a content is computed from is varies.cpp's step_varies, followed from a step to what it asks of others instead of
// from the sources of change to what they reach; what varies by itself is own_changes'.
#include "still.h"

#include <algorithm>
#include <limits>
#include <map>
#include <unordered_map>

namespace palladion::scene::detail {
namespace {

using Kind = EvalStep::Kind;
using P = S::PropertyId;
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min(), kMax = std::numeric_limits<std::int64_t>::max();
/// What places a draw in its content's order, and fades its group as a whole.
constexpr P kOrderProps[] = {P::ZIndex, P::PaintRank, P::LayerOpacity};
// What of a layer's own node is said beside its picture, and not in it.
constexpr P kOfTheLayer[] = {P::Visible, P::Opacity, P::Brightness, P::ZIndex, P::PaintRank, P::LayerOpacity, P::WorldChoice, P::Distance, P::PlaneTurn};
/// What the linear part of a node's place is made of: a curve is sampled by the scale it stands at in the scene
/// (run_geometry), and its other places do not reach it.
constexpr P kLinearProps[] = {P::Rotation, P::Angle, P::Skew, P::Scale, P::Choice};

/// 64 MB of them.
constexpr std::size_t kMostChanges = std::size_t(1) << 22;

bool among(P p, std::span<const P> ids) { return std::find(ids.begin(), ids.end(), p) != ids.end(); }

}  // namespace

StillFinder::StillFinder(const EvalImpl& e, const Varies& varies) : e_(e), v_(varies), found_(varies.times_.found()) {
  at_node_.assign(e.nodes.size() + 1, 0);
  for (std::uint32_t s : v_.ever_) ++at_node_[e.order[s].node + 1];
  for (std::size_t n = 0; n < e.nodes.size(); ++n) at_node_[n + 1] += at_node_[n];
  of_node_.resize(v_.ever_.size());
  std::vector<std::uint32_t> next(at_node_.begin(), at_node_.end() - 1);
  for (std::uint32_t slot = 0; slot < v_.ever_.size(); ++slot) of_node_[next[e.order[v_.ever_[slot]].node]++] = slot;
  seen_.assign(v_.ever_.size(), 0);
  visits_ = 64 * seen_.size() + (std::size_t(1) << 20);
}

void StillFinder::take(std::uint32_t slot) {
  if (seen_[slot] == search_) return;
  seen_[slot] = search_;
  stack_.push_back(slot);
}

void StillFinder::take_step(std::uint32_t step) {
  const EvalStep& s = e_.order[step];
  if (s.kind == Kind::Transform) return take_place(s.node, true);
  if (s.kind == Kind::Paint) return take_paint(s.node);
  if (const auto it = std::lower_bound(v_.ever_.begin(), v_.ever_.end(), step); it != v_.ever_.end() && *it == step)
    take(std::uint32_t(it - v_.ever_.begin()));
}

template <class Of>
void StillFinder::take_of(std::uint32_t node, Of&& of) {
  for (std::uint32_t k = at_node_[node]; k < at_node_[node + 1]; ++k)
    if (of(e_.order[v_.ever_[of_node_[k]]])) take(of_node_[k]);
}

void StillFinder::take_properties(std::uint32_t node, std::span<const P> ids) {
  take_of(node, [&](const EvalStep& s) { return s.kind == Kind::Property && among(s.property, ids); });
}

void StillFinder::take_place(std::uint32_t node, bool scene) {
  for (std::int32_t m = std::int32_t(node); m >= 0 && (scene || std::uint32_t(m) != space_); m = e_.nodes[std::size_t(m)].parent)
    take_of(std::uint32_t(m), [](const EvalStep& s) {
      return s.kind == Kind::Transform || (s.kind == Kind::Property && (among(s.property, kTransformProps) || s.property == P::Choice));
    });
}

void StillFinder::take_paint(std::uint32_t node, bool own) {
  bool fades = true;  // whether the Opacity there reaches what the node draws (EvaluatedNode::within)
  for (std::int32_t m = std::int32_t(node); m >= 0; m = e_.nodes[std::size_t(m)].parent) {
    if (alone_ && std::uint32_t(m) == space_) return take_properties(space_, std::span<const P>({P::StrokeScale}));
    take_of(std::uint32_t(m), [&](const EvalStep& s) {
      return s.kind == Kind::Paint ||
             (s.kind == Kind::Property && among(s.property, kPaintProps) && !(s.property == P::StrokeScale && s.node == scaled_) && (fades || s.property != P::Opacity));
    });
    const eval::NodePrep& p = e_.nodes[std::size_t(m)];
    if (own && (!eval::takes_room(p.part) || (p.parent >= 0 && e_.nodes[std::size_t(p.parent)].fades))) fades = false;
  }
}

void StillFinder::take_size(std::uint32_t node) {
  const eval::NodePrep& p = e_.nodes[node];
  const bool laid = !p.layout.empty() || !p.travels.empty();
  take_of(node, [&](const EvalStep& s) {
    return (s.kind == Kind::Transform && laid) || (s.kind == Kind::Property && (s.property == P::Scale || s.property == P::Skew || s.property == P::Choice));
  });
}

void StillFinder::follow(std::uint32_t slot) {
  const EvalStep& step = e_.order[v_.ever_[slot]];
  const std::uint32_t n = step.node;
  const eval::NodePrep& p = e_.nodes[n];
  // A read's value is what it is wherever its reader stands: what it is taken from is followed into the scene.
  // One that its node's own time has of what lies outside changes with that time alone (own_changes).
  for (std::uint32_t r : step.reads)
    if (!e_.seen_outside(e_.domains.empty() ? 0 : e_.domain_of[n], r))
      for (std::uint32_t s : v_.reads_[r].steps) take_step(s);
  if (const eval::PictureWaits* w = e_.waits_for_picture(v_.ever_[slot]))
    for (std::uint32_t s : w->steps) take_step(s);
  switch (step.kind) {
    case Kind::Property: break;
    case Kind::Transform: break;  // what else places it: take_place, whoever takes it
    case Kind::Paint: break;      // likewise
    case Kind::Geometry:
      take_properties(n, kGeometryProps);
      take_properties(n, std::span<const P>({P::Choice}));
      if (p.samples_curve())
        for (std::int32_t m = std::int32_t(n); m >= 0; m = e_.nodes[std::size_t(m)].parent)
          take_properties(std::uint32_t(m), kLinearProps);
      break;
    case Kind::Gradient:
      if (p.in_paint_box() || p.repaints()) take_of(n, [](const EvalStep& s) { return s.kind == Kind::Geometry; });
      p.each_paint([&](const eval::PaintPrep& use) {
        if (use.seen_from != eval::kHere) return;
        take_properties(use.node, use.image || use.soft ? std::span<const P>(eval::kImageProps) : std::span<const P>(eval::kGradientProps));
        if (use.field) take_properties(use.node, eval::kFieldProps);
        if (use.footage != eval::kNone) take_properties(use.footage, eval::kFootageProps);
        for (std::uint32_t set : use.sets) take_properties(set, eval::kSetProps);
        for (std::uint32_t stop : use.stops) take_properties(stop, eval::kStopProps);
      });
      if (p.edge && p.edge->seen_from == eval::kHere)
        p.edge->each_value([&](std::uint32_t of, std::span<const P> ids) { take_properties(of, ids); });
      break;
    case Kind::Content: break;
  }
}

void StillFinder::walk() {
  always_ = v_.every_step_ && !v_.ever_.empty();
  while (!stack_.empty() && !always_) {
    const std::uint32_t slot = stack_.back();
    stack_.pop_back();
    always_ = v_.own_changes(slot, found_, placed_) || visits_ == 0 || kept_ + found_.scene.size() > kMostChanges;
    visits_ -= visits_ > 0;
    if (!always_) follow(slot);
  }
  stack_.clear();
  v_.times_.into_scene(found_);
  if (always_) found_.scene.assign(1, {kMin, kMax});
}

void StillFinder::changes_of(std::span<const std::uint32_t> nodes, const Varies::Frames* present) {
  ++search_;
  found_.clear();
  for (std::uint32_t n : nodes) {
    const eval::NodePrep& p = e_.nodes[n];
    // Everything of its own but its place, and that by itself.
    take_of(n, [&](const EvalStep& s) {
      if (alone_ && s.node == space_ && (s.kind == Kind::Paint || (s.kind == Kind::Property && among(s.property, kOfTheLayer)))) return false;
      return s.kind != Kind::Transform && !(s.kind == Kind::Property && among(s.property, kTransformProps));
    });
    // One that a frame may cut to the view and a lattice are made for where they stand in the scene.
    take_place(n, p.clipped_curve || p.lattice);
    take_paint(n, link_);
    for (std::int32_t m = std::int32_t(n); m >= 0 && (alone_ || std::uint32_t(m) != space_); m = e_.nodes[std::size_t(m)].parent) {
      if (std::uint32_t(m) != space_) take_properties(std::uint32_t(m), kOrderProps);
      if (const std::int32_t mask = e_.nodes[std::size_t(m)].mask; mask >= 0) take_paint(std::uint32_t(mask));
      if (std::uint32_t(m) == space_) break;
    }
  }
  walk();

  // While they are hidden nothing of them changes; where they come and go, they do.
  if (!present) {
    out_.insert(out_.end(), found_.scene.begin(), found_.scene.end());
    return;
  }
  for (const auto& [from, to] : *present) {
    const std::int64_t a = from == kMin ? kMin : e_.grid.frame_start(from), b = to == kMax ? kMax : e_.grid.frame_start(to);
    if (from != kMin) out_.push_back({a, a});
    if (to != kMax) out_.push_back({b, b});
    for (const TimeChange& c : found_.scene)
      if (c.last > a && c.first < b) out_.push_back({std::max(c.first, a), std::min(c.last, b)});
  }
}

StillTimes StillFinder::find(std::span<const std::uint32_t> nodes, std::uint32_t space, std::uint32_t scaled) {
  space_ = space, scaled_ = scaled, alone_ = false;
  return found(nodes);
}

StillTimes StillFinder::find_link(std::uint32_t node, std::uint32_t scaled) {
  link_ = true;
  const std::int32_t up = e_.nodes[node].parent;
  StillTimes out = find({&node, 1}, up < 0 ? eval::kWorldFrame : std::uint32_t(up), scaled);
  link_ = false;
  return out;
}

StillTimes StillFinder::find_layer(std::span<const std::uint32_t> nodes, std::uint32_t layer) {
  space_ = layer, scaled_ = eval::kWorldFrame, alone_ = true;
  return found(nodes);
}

StillTimes StillFinder::find_card(std::span<const std::uint32_t> nodes, std::uint32_t card) {
  space_ = card, scaled_ = eval::kWorldFrame, alone_ = false;
  gather(nodes);
  add_mask(card, true);
  return joined();
}

StillTimes StillFinder::found(std::span<const std::uint32_t> nodes) {
  gather(nodes);
  return joined();
}

void StillFinder::gather(std::span<const std::uint32_t> nodes) {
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
}

StillTimes StillFinder::size(std::uint32_t node) {
  ++search_;
  found_.clear();
  scaled_ = eval::kWorldFrame, alone_ = false;
  take_size(node);
  walk();
  out_ = found_.scene;
  return joined();
}

StillTimes StillFinder::find_mask(std::uint32_t node) {
  out_.clear();
  add_mask(node, false);
  return joined();
}

void StillFinder::add_mask(std::uint32_t node, bool fades) {
  ++search_;
  found_.clear();
  space_ = scaled_ = eval::kWorldFrame, alone_ = false;
  if (fades) take_properties(node, std::span<const P>({P::LayerOpacity}));
  for (std::int32_t m = e_.nodes[node].mask; m >= 0; m = e_.nodes[std::size_t(m)].parent) take_properties(std::uint32_t(m), std::span<const P>({P::Visible}));
  walk();
  out_.insert(out_.end(), found_.scene.begin(), found_.scene.end());
}

StillTimes StillFinder::size_of_layer(std::uint32_t layer) {
  ++search_;
  found_.clear();
  scaled_ = eval::kWorldFrame, alone_ = false;
  for (std::int32_t m = std::int32_t(layer); m >= 0 && std::uint32_t(m) != e_.view_group; m = e_.nodes[std::size_t(m)].parent) {
    take_size(std::uint32_t(m));
    if (std::uint32_t(m) != layer) take_properties(std::uint32_t(m), std::span<const P>({P::StrokeScale}));
  }
  walk();
  out_ = found_.scene;
  return joined();
}

StillTimes StillFinder::stand_of_layer(std::uint32_t layer) {
  ++search_;
  found_.clear();
  space_ = e_.view_group, scaled_ = eval::kWorldFrame, alone_ = false;
  std::vector<std::uint32_t> of{std::uint32_t(e_.clip_graph->layer_of(layer))};
  for (std::size_t k = 0; k < of.size(); ++k) {
    const eval::LayerPrep& l = e_.layers[of[k]];
    take_place(l.node, false);
    take_properties(l.node, std::span<const P>({P::WorldChoice, P::Distance, P::PlaneTurn}));
    for (const auto& entry : l.entries)
      if (entry.on >= 0 && std::ranges::find(of, std::uint32_t(entry.on)) == of.end()) of.push_back(std::uint32_t(entry.on));
  }
  walk();
  out_ = found_.scene;
  return joined();
}

StillTimes StillFinder::joined() {
  std::sort(out_.begin(), out_.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  StillTimes made(e_.grid);
  for (const TimeChange& c : out_)
    if (!made.changes_.empty() && c.first <= made.changes_.back().last)
      made.changes_.back().last = std::max(made.changes_.back().last, c.last);
    else
      made.changes_.push_back(c);
  made.changes_.shrink_to_fit();
  kept_ += made.changes_.size();
  return made;
}

std::vector<StillTimes> card_times(const OpenedScene::Impl& o) {
  std::vector<StillTimes> out;
  if (o.card_roots.empty()) return out;
  const EvalImpl& e = *o.e;
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> shows;
  for (std::uint32_t n = 0; n < e.nodes.size(); ++n)
    if (e.nodes[n].card >= 0 && e.nodes[n].draws_2d()) shows[std::uint32_t(e.nodes[n].card)].push_back(n);
  StillFinder finder(e, *o.varies);
  out.reserve(o.card_roots.size());
  for (const std::uint32_t root : o.card_roots) out.push_back(finder.find_card(shows[root], root));
  return out;
}

Stretch StillTimes::about(std::int64_t frame, const eval::Shutter& shutter, std::int64_t reach, std::int64_t* moves_to) const {
  const auto closes = [&](std::int64_t f) { return eval::step_time(grid_, f, shutter, shutter.steps - 1); };
  const std::int64_t opens = grid_.frame_start(frame);
  // The first change that is not over as the frame opens.
  const auto next = std::partition_point(changes_.begin(), changes_.end(), [&](const TimeChange& c) { return c.last <= opens; });
  Stretch out{frame - reach, frame + reach + 1};
  if (next != changes_.end() && next->first <= closes(out.end - 1)) {
    if (next->first <= closes(frame)) {
      if (moves_to) {  // the change goes on in every frame that opens before it is over
        const std::int64_t last = std::min(next->last, grid_.frame_start(frame + reach)), at = grid_.frame_at(last);
        *moves_to = std::max(frame + 1, grid_.frame_start(at) < last ? at + 1 : at);
      }
      return moving(frame, shutter);
    }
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
