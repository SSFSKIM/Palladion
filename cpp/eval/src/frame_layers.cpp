#include "frame_layers.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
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

std::array<double, 6> FrameLayers::together(std::uint32_t l, std::int64_t t) {
  constexpr std::array<double, 6> kStays{1, 0, 0, 1, 0, 0};
  const std::uint32_t node = e_.layers[l].node;
  const EvaluatedScene &then = at(t), &now = at(middle_);
  struct Part {
    std::uint32_t node;
    Mat4 then, now;  // of what is above it, in the layer's space
  };
  constexpr Mat4 kHere{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  std::vector<Part> parts;
  for (std::uint32_t c : e_.nodes[node].children) parts.push_back({c, kHere, kHere});
  // A hundredth of a pixel, or so, for a part as large as the frame.
  const double close = 1e-5;
  const LayerMap& seen = e_.layout_of(l, choice_[l] - 1).laid.seen;
  const double shift = close * e_.frame_size[1] / std::max(1e-9, std::hypot(seen.affine[0], seen.affine[1]));
  std::optional<std::array<double, 6>> one;
  if (e_.nodes[node].draws_2d()) one = kStays;  // with it what it shows itself moves, and here nothing does
  for (std::size_t k = 0; k < parts.size(); ++k) {
    Part p = parts[k];
    const NodePrep& prep = e_.nodes[p.node];
    if (!now.nodes[p.node].visible) continue;
    p.then = multiply(p.then, then.nodes[p.node].local), p.now = multiply(p.now, now.nodes[p.node].local);
    for (std::uint32_t c : prep.children) parts.push_back({c, p.then, p.now});
    if (!prep.draws_2d()) continue;
    if (prep.whole && prep.fill_paint && prep.fill_paint->soft) {  // a shadow or a glow: it goes with what casts it, a part too
      std::int32_t up = std::int32_t(prep.fill_paint->source);
      while (up >= 0 && std::uint32_t(up) != node) up = e_.nodes[std::size_t(up)].parent;
      if (up < 0) return kStays;
      continue;
    }
    const std::array<double, 6> a = affine2(p.now), b = affine2(p.then);
    const double area = a[0] * a[3] - a[1] * a[2];
    if (!(std::abs(area) > 0) || !std::isfinite(area)) return kStays;
    const std::array<double, 6> back{a[3] / area, -a[1] / area, -a[2] / area, a[0] / area,
                                     (a[2] * a[5] - a[3] * a[4]) / area, (a[1] * a[4] - a[0] * a[5]) / area};
    const std::array<double, 6> by = a == b ? kStays : after(b, back);
    if (!std::ranges::all_of(by, [](double v) { return std::isfinite(v); })) return kStays;
    if (!one) one = by;
    for (int i = 0; i < 4; ++i)
      if (std::abs(by[i] - (*one)[i]) > close) return kStays;
    const std::array<double, 6>& o = *one;
    if (std::hypot(o[0] * a[4] + o[2] * a[5] + o[4] - b[4], o[1] * a[4] + o[3] * a[5] + o[5] - b[5]) > shift) return kStays;
  }
  return one.value_or(kStays);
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
      std::optional<SeenAt> first = seen(l, opens_), last = seen(l, closes_);
      if (!first || !last) continue;
      first->map.affine = after(first->map.affine, together(l, opens_));
      last->map.affine = after(last->map.affine, together(l, closes_));
      if (!(first->map == now->map && now->map == last->map)) p.seen = {first->map, now->map, last->map};
    }
    places.push_back(standing(e_.layout_of(l, choice_[l] - 1).laid, sc.nodes[node][P::Distance][0], now->z));
    out.push_back(std::move(p));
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
