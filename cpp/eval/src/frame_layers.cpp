#include "frame_layers.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace palladion::eval {

namespace {

namespace S = palladion::schema;
using P = S::PropertyId;

double held(double v) { return v > 0 ? std::min(v, 1.0) : 0; }

/// Whether the value of `track` in the state `leave` names comes of what `clip` of it captured: the clip runs there, or its
/// end holds, or one does that started from that.
bool holds_capture(const SceneEvaluator::Impl& e, const ClipGraph::Leave& leave, std::uint32_t track, std::uint32_t clip) {
  std::vector<Memo> todo;
  std::vector<std::uint32_t> reads;
  e.clip_graph->in_force(track, leave, nullptr, &todo, reads, nullptr);
  while (!todo.empty()) {
    const Memo m = todo.back();
    todo.pop_back();
    if (m.kind == Memo::Kind::Capture && m.clip == clip) return true;
    const std::vector<Memo> needs = e.clip_graph->plan(m).needs;  // of its own track: what each clip starts from
    todo.insert(todo.end(), needs.begin(), needs.end());
  }
  return false;
}

}  // namespace

FrameLayers::FrameLayers(const SceneEvaluator::Impl& e, std::int64_t frame, const Shutter& shutter, bool whole)
    : e_(e), whole_(whole) {
  for (std::uint32_t s = 0; s < shutter.steps; ++s) times_.push_back(step_time(e.grid, frame, shutter, s));
  opens_ = middle_ = closes_ = e.grid.frame_start(frame);
  if (e.layers.empty()) return;
  const EvaluatedScene& sc = at(opens_);
  for (std::uint32_t l = 0; l < e.layers.size(); ++l) {
    const EvaluatedNode& n = sc.nodes[e.layers[l].node];
    const std::optional<std::uint32_t> choice = e.choice_of(l, n);
    if (!choice && n.visible)
      fault(e.layers[l].node, "its world_choice is " + std::to_string(n[P::WorldChoice][0]) + ", which is no whole number from 0 to " +
                                  std::to_string(e.layers[l].entries.size()) + ", the number of its entries");
    choice_.push_back(choice.value_or(0));
    Way way = Way::Plain;
    if (choice_[l] > 0) {
      const LayerPrep::Entry& entry = e.layers[l].entries[choice_[l] - 1];
      way = entry.stands == S::Stands::World ? Way::World : entry.stands == S::Stands::Fixed || entry.as_seen ? Way::Flat : Way::Plain;
    }
    stands_.push_back(way);
    any_ = any_ || way != Way::Plain;
    world_ = world_ || (way == Way::World && n.visible);
  }
  for (const SceneEvaluator::Impl::PlaceUse& use : e.place_uses) {
    if (std::none_of(use.users.begin(), use.users.end(), [&](std::uint32_t n) { return sc.nodes[n].visible; })) continue;
    const EvalStep& step = e.clip_graph->steps().order[use.step];
    const S::Read& read = *e.pkg->composition()->reads()->Get(use.read);
    std::string why, when;
    if (use.track >= 0) {  // as the two stood when its clip captured it
      if (!holds_capture(e, {frame, false, false, true}, std::uint32_t(use.track), use.clip)) continue;
      const TrackEval& tr = e.tracks[std::size_t(use.track)];
      for (const auto& [r, what] : e.captures_of(tr, tr.clips[use.clip]).apart)
        if (r == use.read) why = what;
      if (why.empty()) continue;
      when = " at frame " + std::to_string(e.clip_graph->clip(std::uint32_t(use.track), use.clip).start) + ", where its clip starts";
    } else {
      (void)e.place_in(read.node(), read.frame(), StepScene(const_cast<EvaluatedScene&>(sc)), {}, &why);
      if (why.empty()) continue;
      if (const std::int32_t t = step.kind == EvalStep::Kind::Property   ? e.clip_graph->track_of(step.node, step.property)
                                 : step.kind == EvalStep::Kind::Geometry ? e.clip_graph->track_of(step.node, P::Geometry)
                                                                         : -1;
          t >= 0) {
        std::vector<std::uint32_t> taken;  // by what is in force; a ClipGraph counts in frames
        e.clip_graph->in_force(std::uint32_t(t), {frame, false, false, true}, nullptr, nullptr, taken, nullptr);
        if (std::find(taken.begin(), taken.end(), use.read) == taken.end()) continue;
      }
    }
    fault(step.node, "it asks for the place of node " + std::to_string(read.node()) + " in node " + std::to_string(read.frame()) + when + ", and of the two " + why +
                         "; two that both stand in the world, both lie flat or are both fixed have one");
  }
  if (world_ && shutter.steps > 1) {
    const std::int64_t length = e.grid.frame_start(frame + 1) - opens_;
    middle_ = opens_ + std::int64_t(__int128(shutter.angle) * length / 720);
    closes_ = last_instant(e, frame, shutter);
  }
  if (world_) times_ = {middle_};
}

const EvaluatedScene& FrameLayers::at(std::int64_t t) {
  auto it = std::find_if(instants_.begin(), instants_.end(), [&](const Instant& x) { return x.t == t; });
  if (it == instants_.end()) {
    instants_.push_back({t, whole_ ? std::make_shared<const EvaluatedScene>(e_.evaluate(t)) : e_.steps_at(t, {}, e_.layer_steps), {}});
    it = instants_.end() - 1;
  }
  return *it->scene;
}

const std::optional<SeeingCamera>& FrameLayers::camera(std::int64_t t) {
  const EvaluatedScene& sc = at(t);
  Instant& i = *std::find_if(instants_.begin(), instants_.end(), [&](const Instant& x) { return x.t == t; });
  if (!i.camera) {
    std::string why;
    // The products it reads are kept by scenes, but none is asked for: the scene is only read.
    i.camera = e_.seeing(StepScene(const_cast<EvaluatedScene&>(sc)), why);
    if (!*i.camera) fault(e_.in_world ? std::uint32_t(e_.camera) : e_.view_group, why);
  }
  return *i.camera;
}

void FrameLayers::fault(std::uint32_t node, std::string what) {
  std::pair<std::uint32_t, std::string> f{node, std::move(what)};
  if (std::find(faults_.begin(), faults_.end(), f) == faults_.end()) faults_.push_back(std::move(f));
}

std::optional<SeenAt> FrameLayers::seen(std::uint32_t l, std::int64_t t) {
  const std::uint32_t node = e_.layers[l].node;
  const std::optional<SeeingCamera>& now = camera(t);
  if (!now) return std::nullopt;
  const LayoutMemo& memo = e_.layout_of(l, choice_[l] - 1);
  if (!memo.fault.empty()) {
    fault(node, "its entry " + std::to_string(choice_[l]) + " is laid out nowhere: " + memo.fault);
    return std::nullopt;
  }
  const EvaluatedScene& sc = at(t);
  const double distance = sc.nodes[node][P::Distance][0];
  if (memo.laid.stands == S::Stands::World && !(distance > 0 && std::isfinite(distance))) {
    fault(node, "its distance is " + std::to_string(distance) + "; what stands in the world stands above 0 from the camera");
    return std::nullopt;
  }
  SeenAt out = seen_by(memo.laid, *now, distance);
  // The node's own place, and what lies between it and the view group, under the camera's map.
  Mat4 own = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (std::int32_t m = std::int32_t(node); m >= 0 && std::uint32_t(m) != e_.view_group; m = e_.nodes[std::size_t(m)].parent) {
    const EvaluatedNode& n = sc.nodes[std::size_t(m)];
    own = multiply(n.local, own);
    if (std::uint32_t(m) != node) out.map.stroke *= n[P::StrokeScale][0];
  }
  out.map.affine = after(out.map.affine, affine2(own));
  const auto finite = [](double v) { return std::isfinite(v); };
  if (!std::all_of(out.map.affine.begin(), out.map.affine.end(), finite) || !finite(out.map.stroke) || !finite(out.z)) {
    fault(node, "its place before the camera is not finite");
    return std::nullopt;
  }
  return out;
}

std::optional<FrameLayers::Flat> FrameLayers::flat(std::uint32_t node, std::int64_t t) {
  const std::uint32_t l = layer(node);
  const EvaluatedNode& n = at(t).nodes[node];
  if (stands_[l] != Way::Flat || !n.visible) return std::nullopt;
  const std::optional<SeenAt> s = seen(l, t);
  if (!s) return std::nullopt;
  return Flat{s->map.affine, s->map.stroke, n.opacity, n.brightness};
}

std::vector<FrameLayers::Picture> FrameLayers::pictures() {
  std::vector<Picture> out;
  if (!world_) return out;
  const EvaluatedScene& sc = at(middle_);
  std::vector<std::uint32_t> shown;  // layers
  for (std::uint32_t l = 0; l < e_.layers.size(); ++l)
    if (stands_[l] == Way::World && sc.nodes[e_.layers[l].node].visible) shown.push_back(l);
  // In paint order: by the keys of the two nodes that are siblings, each the one or the other or above it.
  const auto above = [&](std::uint32_t l) {
    std::vector<std::uint32_t> up;
    for (std::int32_t m = std::int32_t(e_.layers[l].node); m >= 0; m = e_.nodes[std::size_t(m)].parent) up.push_back(std::uint32_t(m));
    std::reverse(up.begin(), up.end());
    return up;
  };
  std::vector<std::vector<std::uint32_t>> chains(e_.layers.size());
  for (std::uint32_t l : shown) chains[l] = above(l);
  const auto key = [&](std::uint32_t i) {
    const EvaluatedNode& n = sc.nodes[i];
    return std::pair(paint_key(e_.nodes[i].part, n[P::ZIndex][0], n[P::PaintRank][0]), i);
  };
  std::sort(shown.begin(), shown.end(), [&](std::uint32_t a, std::uint32_t b) {
    const auto [x, y] = std::mismatch(chains[a].begin(), chains[a].end(), chains[b].begin(), chains[b].end());
    return x != chains[a].end() && y != chains[b].end() && key(*x) < key(*y);  // no layer lies above another
  });
  std::vector<StandingLayer> places;
  for (std::uint32_t l : shown) {
    const LayerPrep::Entry& entry = e_.layers[l].entries[choice_[l] - 1];
    const std::uint32_t node = e_.layers[l].node;
    const EvaluatedNode& n = sc.nodes[node];
    const std::optional<SeenAt> now = seen(l, middle_);
    if (!now) continue;
    Picture p;
    p.node = node;
    p.opacity = float(held(n.opacity) * held(n[P::LayerOpacity][0]) * near_fade(now->z, e_.frame_distance));
    p.brightness = float(n.brightness);
    if (!std::isfinite(p.brightness)) {
      fault(node, "its brightness is not finite");
      continue;
    }
    if (!(p.opacity > 0)) continue;  // of what is too near too
    p.z = float(now->z);
    const EvaluatedNode& eye = sc.nodes[std::size_t(e_.camera)];
    // Said by the values: the disc's width is held to a number whatever they are.
    if (const double open = eye[P::Aperture][0]; !std::isfinite(open) || (open > 0 && !std::isfinite(eye[P::FocusDistance][0]))) {
      fault(std::uint32_t(e_.camera), "its aperture or its focus_distance is not finite");
      continue;
    }
    p.blur = float(lens_disc(*camera(middle_), eye[P::Aperture][0], eye[P::FocusDistance][0], eye[P::NearClip][0], now->z,
                             e_.frame_size[1]));
    p.seen = {now->map};
    std::uint32_t first = choice_[l] - 1;
    const std::vector<LayerPrep::Entry>& entries = e_.layers[l].entries;
    // Not through a flat one: how large its strokes are to its size goes with the view group's stroke scale.
    while (first > 0 && entries[first].as_seen && entries[first - 1].stands != S::Stands::Flat) --first;
    p.laid = e_.layout_of(l, first).laid.seen;
    if (entry.blurred && closes_ > opens_) {
      const std::optional<SeenAt> first = seen(l, opens_), last = seen(l, closes_);
      if (!first || !last) continue;
      if (!(first->map == now->map && now->map == last->map)) p.seen = {first->map, now->map, last->map};
    }
    places.push_back(standing(e_.layout_of(l, choice_[l] - 1).laid, sc.nodes[node][P::Distance][0], now->z));
    out.push_back(std::move(p));
  }
  std::vector<Picture> ordered;
  for (std::uint32_t k : back_to_front(places)) ordered.push_back(std::move(out[k]));
  return ordered;
}

std::int64_t last_instant(const SceneEvaluator::Impl& e, std::int64_t frame, const Shutter& shutter) {
  if (!e.in_world || shutter.steps < 2) return step_time(e.grid, frame, shutter, shutter.steps - 1);
  const std::int64_t opens = e.grid.frame_start(frame);
  return opens + std::int64_t(__int128(shutter.angle) * (e.grid.frame_start(frame + 1) - opens) / 360) - 1;
}

void layer_faults(std::int64_t frame, const std::vector<std::pair<std::uint32_t, std::string>>& faults, bool blends, ir::Diagnostics& d) {
  const std::string at = "frame " + std::to_string(frame);
  for (const auto& [node, what] : faults) d.add(ir::code("LAYER_INVALID"), at + ", node " + std::to_string(node) + ": " + what);
  if (blends)
    d.add(ir::code("BLEND_UNSUPPORTED"),
          at + ": a flat drawing blends otherwise than by Normal or Plus with a layer in the world, which lies behind it as light; "
               "isolate a group around it and what it is to blend with, or give it a distance too");
}

}  // namespace palladion::eval
