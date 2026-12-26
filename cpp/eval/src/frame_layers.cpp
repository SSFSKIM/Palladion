#include "frame_layers.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <tuple>
#include <utility>

namespace palladion::eval {

namespace {

namespace S = palladion::schema;
using P = S::PropertyId;

double held(double v) { return v > 0 ? std::min(v, 1.0) : 0; }

/// The middle of an open shutter.
std::int64_t middle(const SceneEvaluator::Impl& e, std::int64_t frame, const Shutter& shutter) {
  const std::int64_t opens = e.grid.frame_start(frame), length = e.grid.frame_start(frame + 1) - opens;
  return opens + std::int64_t(__int128(shutter.angle) * length / 720);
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
  if (world_ && shutter.steps > 1) {
    middle_ = middle(e, frame, shutter);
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
    i.camera = e_.seeing(StepScene(const_cast<EvaluatedScene&>(sc)), e_.eye, why);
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
  return Flat{s->map.affine, s->map.stroke, n.within, n.brightness};  // in no picture but one that an order puts it in
}

std::vector<FrameLayers::Picture> FrameLayers::pictures() {
  std::vector<Picture> out;
  if (!world_) return out;
  const EvaluatedScene& sc = at(middle_);
  std::vector<std::uint32_t> shown;  // layers
  for (std::uint32_t l = 0; l < e_.layers.size(); ++l)
    if (stands_[l] == Way::World && sc.nodes[e_.layers[l].node].visible) shown.push_back(l);
  // In paint order (paint_order.h): each by its way down from a root, a step for each node that holds it, or that it or
  // one of these stands beside.
  const auto beside = [&](std::uint32_t i) {
    const Ordered* o = e_.nodes[i].ordered;
    return o ? o->at(sc.nodes[i][P::Order][0]) : nullptr;
  };
  using Step = std::tuple<int, std::pair<double, double>, std::uint32_t>;  // behind the one before it, in it, or before it
  const auto way = [&](std::uint32_t l) {
    std::vector<Step> up;
    bool holds = false;  // m holds the place, and is not only what it is beside
    for (std::int32_t m = std::int32_t(e_.layers[l].node); m >= 0;) {
      const Ordered::Entry* by = beside(std::uint32_t(m));
      const EvaluatedNode& n = sc.nodes[std::size_t(m)];
      up.emplace_back(by ? by->behind ? -1 : 1 : 0, paint_key(e_.nodes[std::size_t(m)].part, n[P::ZIndex][0], n[P::PaintRank][0]), m);
      if (holds && (e_.nodes[std::size_t(m)].part != S::Part::Content || e_.nodes[std::size_t(m)].picture))
        fault(e_.layers[l].node, "it stands in the world, and by an order (order_by) in the picture that node " + std::to_string(m) + " makes of what it holds");
      m = by ? std::int32_t(by->node) : e_.nodes[std::size_t(m)].parent;
      holds = !by;
    }
    std::reverse(up.begin(), up.end());
    return up;
  };
  std::vector<std::vector<Step>> ways(e_.layers.size());
  for (std::uint32_t l : shown) ways[l] = way(l);
  std::sort(shown.begin(), shown.end(), [&](std::uint32_t a, std::uint32_t b) {
    const auto [x, y] = std::mismatch(ways[a].begin(), ways[a].end(), ways[b].begin(), ways[b].end());
    if (x == ways[a].end()) return y != ways[b].end() && std::get<0>(*y) >= 0;
    return y == ways[b].end() ? std::get<0>(*x) < 0 : *x < *y;
  });
  std::vector<StandingLayer> places;
  std::vector<std::optional<StandingLayer>> stands(e_.layers.size());
  for (std::uint32_t l : shown) {
    const LayerPrep::Entry& entry = e_.layers[l].entries[choice_[l] - 1];
    const std::uint32_t node = e_.layers[l].node;
    const EvaluatedNode& n = sc.nodes[node];
    const std::optional<SeenAt> now = seen(l, middle_);
    if (!now) continue;
    stands[l] = standing(e_.layout_of(l, choice_[l] - 1).laid, n[P::Distance][0], now->z);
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
    places.push_back(*stands[l]);
    out.push_back(std::move(p));
  }
  // What stands beside another lies where that one does, and of two at different distances the nearer covers the other.
  const auto in_world = [&](std::uint32_t i) { return e_.nodes[i].layered && stands_[layer(i)] == Way::World; };
  for (const Ordered& o : e_.ordered) {
    if (!e_.nodes[o.node].layered && std::ranges::none_of(o.by, [&](const Ordered::Entry& e) { return e_.nodes[e.node].layered; })) continue;
    const Ordered::Entry* by = beside(o.node);
    if (!by || !(in_world(o.node) || in_world(by->node)) || !sc.nodes[o.node].visible || !sc.nodes[by->node].visible) continue;
    const auto at = [&](std::uint32_t i) { return in_world(i) ? stands[layer(i)] : std::nullopt; };
    const std::optional<StandingLayer> a = at(o.node), b = at(by->node);
    if (a && b && on_one_plane(*a, *b)) continue;
    const auto said = [](const std::optional<StandingLayer>& s) { return s ? "stands " + std::to_string(s->z) + " from the camera" : std::string("is flat"); };
    if ((in_world(o.node) && !a) || (in_world(by->node) && !b)) continue;  // why it stands nowhere is said already
    fault(o.node, std::string("it is to be painted directly ") + (by->behind ? "behind" : "in front of") + " node " + std::to_string(by->node) +
                      " (order_by), and it " + said(a) + " while that one " + said(b) + ", where the nearer covers the farther");
  }
  std::vector<Picture> ordered;
  for (std::uint32_t k : back_to_front(places)) ordered.push_back(std::move(out[k]));
  return ordered;
}

std::vector<std::int64_t> frame_instants(const SceneEvaluator::Impl& e, std::int64_t frame, const Shutter& shutter) {
  std::vector<std::int64_t> out{e.grid.frame_start(frame)};
  for (std::uint32_t s = 0; s < shutter.steps; ++s) out.push_back(step_time(e.grid, frame, shutter, s));
  if (e.in_world && shutter.steps > 1) out.push_back(middle(e, frame, shutter)), out.push_back(last_instant(e, frame, shutter));
  return out;
}

std::int64_t last_instant(const SceneEvaluator::Impl& e, std::int64_t frame, const Shutter& shutter) {
  if (!e.in_world || shutter.steps < 2) return step_time(e.grid, frame, shutter, shutter.steps - 1);
  const std::int64_t opens = e.grid.frame_start(frame);
  return opens + std::int64_t(__int128(shutter.angle) * (e.grid.frame_start(frame + 1) - opens) / 360) - 1;
}

std::string frame_size_fault(const SceneEvaluator::Impl& e, double scale) {
  if (scale > 0 && std::isfinite(scale)) return "";
  if (std::isnan(scale)) return "has no number for its width and height";
  char text[96];
  const double height = e.frame_size[1] / scale;
  std::snprintf(text, sizeof text, "is %g wide and %g high", std::isinf(scale) ? 0 : height * e.frame_size[0] / e.frame_size[1], std::isinf(scale) ? 0 : height);
  return text;
}

void frame_size_refused(const SceneEvaluator::Impl& e, std::int64_t frame, const std::string& what, ir::Diagnostics& d) {
  char at[32];
  std::snprintf(at, sizeof at, "%.3f", FrameGrid::seconds(e.grid.frame_start(frame)));
  d.add(ir::code("FRAME_SIZE_INVALID"), "frame " + std::to_string(frame) + ", at " + at + " s: the camera's frame " + what +
                                            " there, and a frame has a width and a height above 0. They follow a value of the scene (scene.camera.frame)");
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
