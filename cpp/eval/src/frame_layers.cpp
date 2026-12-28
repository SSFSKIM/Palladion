#include "frame_layers.h"

#include <algorithm>
#include <functional>
#include <queue>
#include <cmath>
#include <cstdio>
#include <tuple>
#include <utility>

namespace palladion::eval {

namespace {

namespace S = palladion::schema;
using P = S::PropertyId;

double held(double v) { return v > 0 ? std::min(v, 1.0) : 0; }
constexpr std::size_t kMostPlanes = 1024;  // the cards that a frame reads as pictures (scene/description.h)

/// The middle of an open shutter.
std::int64_t middle(const SceneEvaluator::Impl& e, std::int64_t frame, const Shutter& shutter) {
  const std::int64_t opens = e.grid.frame_start(frame), length = e.grid.frame_start(frame + 1) - opens;
  return opens + std::int64_t(__int128(shutter.angle) * length / 720);
}

}  // namespace

FrameLayers::FrameLayers(const SceneEvaluator::Impl& e, std::int64_t frame, const Shutter& shutter, bool whole, LayerScenes* kept)
    : e_(e), whole_(whole), kept_(whole ? nullptr : kept) {
  for (std::uint32_t s = 0; s < shutter.steps; ++s) times_.push_back(step_time(e.grid, frame, shutter, s));
  opens_ = middle_ = closes_ = e.grid.frame_start(frame);
  if (e.layers.empty()) return;
  if (kept_) kept_->release();
  const StepScene& sc = at(opens_);
  for (std::uint32_t l = 0; l < e.layers.size(); ++l) {
    const EvaluatedNode& n = sc.node(e.layers[l].node);
    const std::optional<std::uint32_t> choice = e.choice_of(l, n);
    if (!choice && n.visible)
      fault(e.layers[l].node, "its world_choice is " + std::to_string(n[P::WorldChoice][0]) + ", which is no whole number from 0 to " +
                                  std::to_string(e.layers[l].entries.size()) + ", the number of its entries");
    choice_.push_back(choice.value_or(0));
    Way way = Way::Plain;
    if (choice_[l] > 0) {
      const LayerPrep::Entry& entry = e.layers[l].entries[choice_[l] - 1];
      way = entry.plane != S::LayerPlane::Upright ? Way::Plane : entry.stands == S::Stands::World ? Way::World : entry.stands == S::Stands::Fixed || entry.as_seen ? Way::Flat : Way::Plain;
    }
    stands_.push_back(way);
    any_ = any_ || way != Way::Plain;
    world_ = world_ || ((way == Way::World || way == Way::Plane) && n.visible);
    planes_ = planes_ || ((way == Way::Plane || leans(l)) && n.visible);
  }
  if (world_ && shutter.steps > 1) {
    middle_ = middle(e, frame, shutter);
    closes_ = last_instant(e, frame, shutter);
  }
  if (!world_) return;
  moments_ = {middle_};
  if (planes_ && shutter.steps > 1)
    for (std::uint32_t l = 0; l < e.layers.size(); ++l)
      if (sc.node(e.layers[l].node).visible && (smeared(l) || (leans(l) && e.layers[l].entries[choice_[l] - 1].blurred))) moments_ = times_;
  times_ = {middle_};
}

std::optional<std::uint32_t> FrameLayers::ground_of(std::uint32_t l) const {
  while (stands_[l] == Way::Plane) {
    const LayerPrep::Entry& entry = e_.layers[l].entries[choice_[l] - 1];
    if (!entry.lies) return l;
    l = std::uint32_t(entry.on);
  }
  return std::nullopt;
}

std::optional<std::uint32_t> FrameLayers::ground_under(std::uint32_t l) const {
  if (stands_[l] == Way::Plane) return ground_of(l);
  const LayerPrep::Entry& entry = e_.layers[l].entries[choice_[l] - 1];
  return entry.on < 0 ? std::nullopt : ground_of(std::uint32_t(entry.on));
}

bool FrameLayers::smeared(std::uint32_t l) const {
  const std::optional<std::uint32_t> g = ground_of(l);
  return g && e_.layers[*g].entries[choice_[*g] - 1].blurred;
}

bool FrameLayers::leans(std::uint32_t l) const {
  if (stands_[l] != Way::World) return false;
  const std::vector<LayerPrep::Entry>& entries = e_.layers[l].entries;
  std::uint32_t k = choice_[l] - 1;
  while (k > 0 && entries[k].as_seen && entries[k].plane == S::LayerPlane::Upright) --k;
  return entries[k].plane != S::LayerPlane::Upright;
}

const StepScene& FrameLayers::at(std::int64_t t) {
  auto it = std::find_if(instants_.begin(), instants_.end(), [&](const Instant& x) { return x.t == t; });
  if (it == instants_.end()) {
    it = instants_.insert(it, {t, nullptr, nullptr, {}});
    if (kept_) {
      it->scene = {std::shared_ptr<void>(), &kept_->at(t)};
    } else {
      it->made = whole_ ? std::make_shared<const EvaluatedScene>(e_.evaluate(t)) : e_.run_at(t, {}, e_.layer_run);
      // This frame's alone, so what is worked out from it may be kept in it.
      it->scene = std::make_shared<const StepScene>(const_cast<EvaluatedScene&>(*it->made));
    }
  }
  return *it->scene;
}

const std::optional<SeeingCamera>& FrameLayers::camera(std::int64_t t) {
  const StepScene& sc = at(t);
  Instant& i = *std::find_if(instants_.begin(), instants_.end(), [&](const Instant& x) { return x.t == t; });
  if (!i.camera) {
    std::string why;
    i.camera = e_.seeing(sc, e_.eye, why);
    if (!*i.camera) fault(e_.in_world ? std::uint32_t(e_.camera) : e_.view_group, why);
  }
  return *i.camera;
}

void FrameLayers::fault(std::uint32_t node, std::string what) {
  std::pair<std::uint32_t, std::string> f{node, std::move(what)};
  if (std::find(faults_.begin(), faults_.end(), f) == faults_.end()) faults_.push_back(std::move(f));
}

FrameLayers::Own FrameLayers::own(std::uint32_t node, const StepScene& sc) const {
  Own out;
  Mat4 map = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (std::int32_t m = std::int32_t(node); m >= 0 && std::uint32_t(m) != e_.view_group; m = e_.nodes[std::size_t(m)].parent) {
    const EvaluatedNode& n = sc.node(std::uint32_t(m));
    map = multiply(n.local, map);
    if (std::uint32_t(m) != node) out.stroke *= n[P::StrokeScale][0];
  }
  out.map = affine2(map);
  return out;
}

std::optional<FrameLayers::Placed> FrameLayers::seen(std::uint32_t l, std::int64_t t) {
  const std::uint32_t node = e_.layers[l].node;
  const std::optional<SeeingCamera>& now = camera(t);
  if (!now) return std::nullopt;
  const LayoutMemo& memo = e_.layout_of(l, choice_[l] - 1);
  if (!memo.fault.empty()) {
    fault(node, "its entry " + std::to_string(choice_[l]) + " is laid out nowhere: " + memo.fault);
    return std::nullopt;
  }
  const StepScene& sc = at(t);
  const double distance = sc.node(node)[P::Distance][0];
  if (memo.laid.stands == S::Stands::World && !(distance > 0 && std::isfinite(distance))) {
    fault(node, distance_fault(distance));
    return std::nullopt;
  }
  Placed out{seen_by(memo.laid, *now, distance), {}};
  // The node's own place, and what lies between it and the view group, under the camera's map.
  const Own o = own(node, sc);
  if (memo.laid.leans) out.whole = after(after(Homography::of(out.map.affine), memo.laid.leans->seen), Homography::of(o.map));
  out.map.stroke *= o.stroke;
  out.map.affine = after(out.map.affine, o.map);
  const auto finite = [](double v) { return std::isfinite(v); };
  if (!std::all_of(out.map.affine.begin(), out.map.affine.end(), finite) || !finite(out.map.stroke) || !finite(out.z)) {
    fault(node, "its place before the camera is not finite");
    return std::nullopt;
  }
  return out;
}

std::optional<FrameLayers::Flat> FrameLayers::flat(std::uint32_t node, std::int64_t t) {
  const std::uint32_t l = layer(node);
  const EvaluatedNode& n = at(t).node(node);
  if (stands_[l] != Way::Flat || !n.visible) return std::nullopt;
  const std::optional<SeenAt> s = seen(l, t);
  if (!s) return std::nullopt;
  return Flat{s->map.affine, s->map.stroke, n.within, n.brightness};  // in no picture but one that an order puts it in
}

const Ordered::Entry* FrameLayers::beside(std::uint32_t node) {
  const Ordered* o = e_.nodes[node].ordered;
  return o ? o->at(at(middle_).node(node)[P::Order][0]) : nullptr;
}

std::vector<std::uint32_t> FrameLayers::shown() {
  const StepScene& sc = at(middle_);
  const auto visible = [&](std::uint32_t l) { return sc.node(e_.layers[l].node).visible; };
  std::vector<std::uint32_t> shown;  // layers; and at first the hidden ones that are under them
  for (std::uint32_t l = 0; l < e_.layers.size(); ++l)
    if ((stands_[l] == Way::World || stands_[l] == Way::Plane) && visible(l)) shown.push_back(l);
  const auto under = [&](std::uint32_t l) -> std::optional<std::uint32_t> {  // what it lies on, or stands on, if that is on a plane
    const LayerPrep::Entry& entry = e_.layers[l].entries[choice_[l] - 1];
    return entry.on >= 0 && stands_[std::size_t(entry.on)] == Way::Plane ? std::optional(std::uint32_t(entry.on)) : std::nullopt;
  };
  if (planes_) {
    std::vector<bool> have(e_.layers.size());
    for (std::uint32_t l : shown) have[l] = true;
    for (std::size_t k = 0; k < shown.size(); ++k)
      if (const auto g = under(shown[k]); g && !have[*g]) have[*g] = true, shown.push_back(*g);
  }
  // In paint order (paint_order.h): each by its way down from a root, a step for each node that holds it, or that it or
  // one of these stands beside.
  using Step = std::tuple<int, std::pair<double, double>, std::uint32_t>;  // behind the one before it, in it, or before it
  const auto way = [&](std::uint32_t l) {
    std::vector<Step> up;
    bool holds = false;  // m holds the place, and is not only what it is beside
    for (std::int32_t m = std::int32_t(e_.layers[l].node); m >= 0;) {
      const Ordered::Entry* by = beside(std::uint32_t(m));
      const EvaluatedNode& n = sc.node(std::uint32_t(m));
      up.emplace_back(by ? by->behind ? -1 : 1 : 0, paint_key(e_.nodes[std::size_t(m)].part, n[P::ZIndex][0], n[P::PaintRank][0]), m);
      if (holds && visible(l) && (e_.nodes[std::size_t(m)].part != S::Part::Content || e_.nodes[std::size_t(m)].picture))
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
  if (planes_) {
    // Of all whose ground is there already, or that lie on none, the one painted first comes next.
    std::vector<std::vector<std::uint32_t>> on(e_.layers.size());  // places of what lies on each
    std::priority_queue<std::uint32_t, std::vector<std::uint32_t>, std::greater<>> next;
    for (std::uint32_t k = 0; k < shown.size(); ++k) {
      const auto g = stands_[shown[k]] == Way::Plane ? under(shown[k]) : std::nullopt;
      g ? on[*g].push_back(k) : next.push(k);
    }
    std::vector<std::uint32_t> laid;
    while (!next.empty()) {
      const std::uint32_t l = shown[next.top()];
      next.pop(), laid.push_back(l);
      for (std::uint32_t k : on[l]) next.push(k);
    }
    shown = std::move(laid);
    ranks_.assign(e_.layers.size(), 0);
    for (std::uint32_t k = 0; k < shown.size(); ++k) ranks_[shown[k]] = k + 1;
  }
  std::erase_if(shown, [&](std::uint32_t l) { return !visible(l); });
  return shown;
}

bool FrameLayers::lens_is_finite() {
  // Said by the values: the disc's width is held to a number whatever they are.
  const EvaluatedNode& eye = at(middle_).node(std::uint32_t(e_.camera));
  if (const double open = eye[P::Aperture][0]; std::isfinite(open) && (open <= 0 || std::isfinite(eye[P::FocusDistance][0]))) return true;
  fault(std::uint32_t(e_.camera), "its aperture or its focus_distance is not finite");
  return false;
}

CopiedRows FrameLayers::copied(std::uint32_t node, std::int64_t t) {
  const NodePrep::CopiesPrep& c = *e_.nodes[node].copies;
  const auto [it, fresh] = rows_.try_emplace({node, t});
  if (fresh) {
    const StepScene its = e_.seen_by(at(t), node);
    const auto& along = its.node(node).along;
    c.rows->at({its.time, its.reads, along ? std::span<const double>(*along) : std::span<const double>{}}, it->second);
  }
  return CopiedRows(c, it->second);
}

std::array<double, 6> FrameLayers::together(std::uint32_t l, std::int64_t t) {
  constexpr std::array<double, 6> kStays{1, 0, 0, 1, 0, 0};
  const std::uint32_t node = e_.layers[l].node;
  const StepScene &then = at(t), &now = at(middle_);
  struct Part {
    std::uint32_t node;
    Mat4 then, now;  // of what is above it, in the layer's space
  };
  constexpr Mat4 kHere{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  // A hundredth of a pixel, or so, for a part as large as the frame.
  const double close = 1e-5;
  const LayerMap& seen = e_.layout_of(l, choice_[l] - 1).laid.seen;
  const double shift = close * e_.frame_size[1] / std::max(1e-9, std::hypot(seen.affine[0], seen.affine[1]));
  std::optional<std::array<double, 6>> one;
  if (e_.nodes[node].draws_2d()) one = kStays;  // with it what it shows itself moves, and here nothing does
  // Whether these go by the one move, with all below them: of a Copies, each copy.
  std::function<bool(std::vector<Part>)> go;
  const auto copies = [&](const Part& p) {
    const CopiedRows was = copied(p.node, t), is = copied(p.node, middle_);
    for (std::uint32_t r = 0; r < is.rows(); ++r) {
      const std::uint32_t child = is.child(r);
      if (child == kNone) continue;
      const Mat4 a = multiply(p.then, was.map(r).whole()), b = multiply(p.now, is.map(r).whole());
      for (std::uint32_t c : e_.nodes[p.node].children)
        if (e_.nodes[c].child == child && !go({{c, a, b}})) return false;
    }
    return true;
  };
  go = [&](std::vector<Part> parts) {
    for (std::size_t k = 0; k < parts.size(); ++k) {
      Part p = parts[k];
      const NodePrep& prep = e_.nodes[p.node];
      if (!now.node(p.node).visible) continue;
      p.then = multiply(p.then, then.node(p.node).local), p.now = multiply(p.now, now.node(p.node).local);
      if (prep.flat_copies()) {
        if (!copies(p)) return false;
        continue;
      }
      for (std::uint32_t c : prep.children) parts.push_back({c, p.then, p.now});
      if (!prep.draws_2d()) continue;
      if (prep.whole && prep.fill_paint && prep.fill_paint->soft) {  // a shadow or a glow: it goes with what casts it, a part too
        std::int32_t up = std::int32_t(prep.fill_paint->source);
        while (up >= 0 && std::uint32_t(up) != node) up = e_.nodes[std::size_t(up)].parent;
        if (up < 0) return false;
        continue;
      }
      const std::array<double, 6> a = affine2(p.now), b = affine2(p.then);
      const double area = a[0] * a[3] - a[1] * a[2];
      if (!(std::abs(area) > 0) || !std::isfinite(area)) return false;
      const std::array<double, 6> back{a[3] / area, -a[1] / area, -a[2] / area, a[0] / area,
                                       (a[2] * a[5] - a[3] * a[4]) / area, (a[1] * a[4] - a[0] * a[5]) / area};
      const std::array<double, 6> by = a == b ? kStays : after(b, back);
      if (!std::ranges::all_of(by, [](double v) { return std::isfinite(v); })) return false;
      if (!one) one = by;
      for (int i = 0; i < 4; ++i)
        if (std::abs(by[i] - (*one)[i]) > close) return false;
      const std::array<double, 6>& o = *one;
      if (std::hypot(o[0] * a[4] + o[2] * a[5] + o[4] - b[4], o[1] * a[4] + o[3] * a[5] + o[5] - b[5]) > shift) return false;
    }
    return true;
  };
  std::vector<Part> parts;
  for (std::uint32_t c : e_.nodes[node].children) parts.push_back({c, kHere, kHere});
  const bool all = e_.nodes[node].flat_copies() ? copies({node, kHere, kHere}) : go(std::move(parts));
  return all ? one.value_or(kStays) : kStays;
}

std::vector<FrameLayers::Picture> FrameLayers::pictures() {
  std::vector<Picture> out;
  if (!world_) return out;
  const StepScene& sc = at(middle_);
  const std::vector<std::uint32_t> shown = this->shown();
  std::vector<StandingLayer> places;
  std::vector<std::optional<StandingLayer>> stands(e_.layers.size());
  for (const std::uint32_t l : shown) {
    if (stands_[l] != Way::World) continue;
    const LayerPrep::Entry& entry = e_.layers[l].entries[choice_[l] - 1];
    const std::uint32_t node = e_.layers[l].node;
    const EvaluatedNode& n = sc.node(node);
    const std::optional<Placed> now = seen(l, middle_);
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
    if (!lens_is_finite()) continue;
    const EvaluatedNode& eye = sc.node(std::uint32_t(e_.camera));
    p.blur = float(lens_disc(*camera(middle_), eye[P::Aperture][0], eye[P::FocusDistance][0], eye[P::NearClip][0], now->z,
                             e_.frame_size[1]));
    if (planes_) {
      p.rank = ranks_[l], p.ends = {p.z, p.z};
      if (const std::optional<std::uint32_t> g = ground_under(l)) p.ground = plane_of(*g);
    }
    if (now->whole) {
      p.opacity = float(held(n.opacity) * held(n[P::LayerOpacity][0]));
      const std::optional<Drawing> drawn = drawing(l, e_.layout_of(l, choice_[l] - 1).laid.leans->width);
      if (!drawn) continue;
      Plane on;
      on.node = node, on.stretch = drawn->stretch, on.width = drawn->width, on.rank = p.rank;
      on.map = over_the_shutter(!entry.blurred, [&](std::int64_t t) -> std::optional<Mat4> {
        const std::optional<Placed> then = seen(l, t);
        if (!then) return std::nullopt;
        const auto columns = facing(after(*then->whole, Homography::of(after(together(l, t), drawn->back))), *camera(t), then->z);
        const Eyepoint eye = eye_of(*camera(t));
        Mat4 m{};
        for (std::size_t k = 0; k < 4; ++k) m[k] = columns[0][k], m[4 + k] = columns[1][k], m[12 + k] = columns[2][k];
        for (std::size_t k = 0; k < 3; ++k) m[8 + k] = -eye.ahead[k];
        return std::ranges::all_of(m, [](double v) { return std::isfinite(v); }) ? std::optional(m) : (fault(node, "its place before the camera is not finite"), std::nullopt);
      });
      if (on.map.empty()) continue;
      p.leans = std::move(on);
    } else p.seen = {now->map};
    std::uint32_t first = choice_[l] - 1;
    const std::vector<LayerPrep::Entry>& entries = e_.layers[l].entries;
    // Not through a flat one: how large its strokes are to its size goes with the view group's stroke scale.
    while (first > 0 && entries[first].as_seen && entries[first - 1].stands != S::Stands::Flat) --first;
    p.laid = e_.layout_of(l, first).laid.seen;
    if (entry.blurred && closes_ > opens_) {
      std::optional<Placed> first = seen(l, opens_), last = seen(l, closes_);
      if (!first || !last) continue;
      first->map.affine = after(first->map.affine, together(l, opens_));
      last->map.affine = after(last->map.affine, together(l, closes_));
      if (!p.leans && !(first->map == now->map && now->map == last->map)) p.seen = {first->map, now->map, last->map};
      if (planes_) p.ends = {float(first->z), float(last->z)};
    }
    places.push_back(*stands[l]);
    out.push_back(std::move(p));
  }
  // What stands beside another lies where that one does, and of two at different distances the nearer covers the other.
  // Of two in one plane the later covers the earlier, which the order has said.
  const auto lies = [&](std::uint32_t i) { return e_.nodes[i].layered && stands_[layer(i)] == Way::Plane; };
  const auto in_world = [&](std::uint32_t i) { return lies(i) || (e_.nodes[i].layered && stands_[layer(i)] == Way::World); };
  for (const Ordered& o : e_.ordered) {
    if (!e_.nodes[o.node].layered && std::ranges::none_of(o.by, [&](const Ordered::Entry& e) { return e_.nodes[e.node].layered; })) continue;
    const Ordered::Entry* by = beside(o.node);
    if (!by || !(in_world(o.node) || in_world(by->node)) || !sc.node(o.node).visible || !sc.node(by->node).visible) continue;
    if (lies(o.node) && lies(by->node)) continue;
    const auto at = [&](std::uint32_t i) { return in_world(i) ? stands[layer(i)] : std::nullopt; };
    const std::optional<StandingLayer> a = at(o.node), b = at(by->node);
    if (a && b && on_one_plane(*a, *b)) continue;
    const auto said = [&](std::uint32_t i, const std::optional<StandingLayer>& s) {
      return s ? "stands " + std::to_string(s->z) + " from the camera" : std::string(lies(i) ? "lies on a plane" : "is flat");
    };
    const auto nowhere = [&](std::uint32_t i, const std::optional<StandingLayer>& s) { return in_world(i) && !lies(i) && !s; };
    if (nowhere(o.node, a) || nowhere(by->node, b)) continue;  // why it stands nowhere is said already
    fault(o.node, std::string("it is to be painted directly ") + (by->behind ? "behind" : "in front of") + " node " + std::to_string(by->node) +
                      " (order_by), and it " + said(o.node, a) + " while that one " + said(by->node, b) + ", where the nearer covers the farther");
  }
  std::vector<Picture> ordered;
  for (std::uint32_t k : back_to_front(places)) ordered.push_back(std::move(out[k]));
  return ordered;
}

std::optional<FrameLayers::Lamps> FrameLayers::lamps() {
  if (!world_ || e_.lit_of.empty()) return std::nullopt;
  const StepScene& sc = at(middle_);
  const auto colour = [&](std::uint32_t node) {
    const EvaluatedNode& n = sc.node(node);
    const double gain = std::max(n[P::LightGain][0], 0.) * (n.visible ? held(n.opacity) : 0);
    std::array<double, 3> c;
    for (std::size_t k = 0; k < 3; ++k) {
      const double v = std::clamp(n[P::FillColor][k], 0., 1.);
      c[k] = gain * (v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4));
    }
    if (!std::ranges::all_of(c, [](double v) { return std::isfinite(v); })) fault(node, "how much it shines is not finite"), c = {};
    return c;
  };
  Lamps out;
  if (e_.world_fill >= 0) out.fill = colour(std::uint32_t(e_.world_fill));
  for (const std::uint32_t node : e_.world_lamps) {
    Lamps::One& l = out.lamps.emplace_back();
    l.far = e_.pkg->composition()->nodes()->Get(node)->kind_as_FormLamp()->kind() == S::FormLampKind::Far;
    if (l.far) l.at = {0, 0, 1};
    l.colour = colour(node);
    if (l.colour == std::array<double, 3>{}) continue;  // it is out, wherever it is
    const auto stands = e_.lamp_stands(node, sc);
    const double reach = stands ? sc.node(node)[P::LampReach][0] * stands->unit : 0;
    if (!stands || !std::ranges::all_of(stands->at, [](double v) { return std::isfinite(v); }) || !std::isfinite(reach)) {
      fault(node, "a lamp of the drawn world that stands nowhere in it");
      continue;
    }
    l.at = stands->at;
    const double wide = std::max(sc.node(node)[P::LightSoftness][0], 0.);
    if (const auto* all = e_.pkg->composition()->world_light()->shadows(); all && all->size() > out.lamps.size() - 1) l.shadows = all->Get(std::uint32_t(out.lamps.size() - 1));
    l.radius = l.far ? wide : wide * stands->unit;
    if (!std::isfinite(l.radius)) fault(node, "how large it is is not finite"), l.radius = 0;
    if (!l.far) {
      l.reach = std::max(reach, 0.);
      continue;
    }
    const double long_ = std::sqrt(l.at[0] * l.at[0] + l.at[1] * l.at[1] + l.at[2] * l.at[2]);
    if (!(long_ > 0)) l.at = {0, 0, 1};
    for (std::size_t k = 0; k < 3; ++k) l.at[k] = long_ > 0 ? l.at[k] / long_ : l.at[k], l.colour[k] *= long_;
  }
  return out;
}

std::vector<std::uint32_t> FrameLayers::passed(const std::vector<Picture>& pictures) {
  std::vector<std::uint32_t> out;
  if (!world_) return out;
  for (const std::uint32_t l : shown())
    if (const std::uint32_t node = e_.layers[l].node; stands_[l] == Way::World && !leans(l) && std::ranges::none_of(pictures, [&](const Picture& p) { return p.node == node; }) && stops(node) > 0) out.push_back(node);
  return out;
}

float FrameLayers::stops(std::uint32_t node) {
  const EvaluatedNode& n = at(middle_).node(node);
  return float(held(n.opacity) * held(n[P::LayerOpacity][0]));
}

LaidPlane FrameLayers::laid(std::uint32_t node) {
  const std::uint32_t l = layer(node);
  const LaidPlane p = laid_plane(e_.layout_of(l, choice_[l] - 1).laid, at(middle_).node(node)[P::Distance][0]);
  const std::array<double, 6> m = own(node, at(middle_)).map;
  LaidPlane out = p;
  for (std::size_t k = 0; k < 3; ++k) {
    out.u[k] = p.u[k] * m[0] + p.v[k] * m[1], out.v[k] = p.u[k] * m[2] + p.v[k] * m[3];
    out.origin[k] = p.origin[k] + p.u[k] * m[4] + p.v[k] * m[5];
  }
  return out;
}

float FrameLayers::laid_stroke(std::uint32_t node) {
  const std::uint32_t l = layer(node);
  const LayerMap& seen = e_.layout_of(l, choice_[l] - 1).laid.seen;
  const Own stands = own(node, at(middle_));
  const auto size = [](const std::array<double, 6>& m) { return std::sqrt(std::fabs(m[0] * m[3] - m[1] * m[2])); };
  const double by = size(seen.affine) * size(stands.map), wide = seen.stroke * stands.stroke;
  return by > 0 && std::isfinite(wide / by) ? float(wide / by) : 1;
}

std::optional<FrameLayers::Drawing> FrameLayers::drawing(std::uint32_t l, double width) {
  // Stretched as it is in the middle, where it is unevenly: the outlines of its strokes stay as wide all round.
  const std::uint32_t node = e_.layers[l].node;
  const Own stands = own(node, at(middle_));
  const auto& a = stands.map;
  const double size = std::hypot(a[0], a[1]), area = std::fabs(a[0] * a[3] - a[1] * a[2]);
  const bool even = std::min(std::hypot(a[0] - a[3], a[1] + a[2]), std::hypot(a[0] + a[3], a[1] - a[2])) <= 1e-9 * size;
  if (!std::ranges::all_of(a, [](double v) { return std::isfinite(v); }) || !std::isfinite(stands.stroke)) {
    fault(node, "its own transform is not finite");
    return std::nullopt;
  }
  if (!(area > 0)) return std::nullopt;
  Drawing out;
  if (!even) {
    const double by = 1 / (a[0] * a[3] - a[1] * a[2]);
    out.back = {a[3] * by, -a[1] * by, -a[2] * by, a[0] * by, (a[2] * a[5] - a[3] * a[4]) * by, (a[1] * a[4] - a[0] * a[5]) * by};
    out.stretch = a;
  }
  out.width = width * stands.stroke / (even ? size : 1);
  return out;
}

std::vector<Mat4> FrameLayers::over_the_shutter(bool sharp, const std::function<std::optional<Mat4>(std::int64_t)>& map_at) {
  sharp = sharp && moments_.size() > 1;
  std::vector<Mat4> out;
  const std::optional<Mat4> held = sharp ? map_at(middle_) : std::nullopt;
  if (sharp && !held) return {};
  for (std::int64_t t : moments_) {
    const std::optional<Mat4> m = sharp ? held : map_at(t);
    if (!m) return {};
    out.push_back(*m);
    if (!sharp) continue;
    for (std::size_t c = 0; c < 16; c += 4) {
      const auto x = as_in_the_middle({(*m)[c], (*m)[c + 1], (*m)[c + 2], (*m)[c + 3]}, t);
      if (!x) return {};
      std::copy(x->begin(), x->end(), out.back().begin() + std::ptrdiff_t(c));
    }
  }
  return out;
}

std::vector<FrameLayers::Plane> FrameLayers::planes() {
  std::vector<Plane> out;
  if (!planes_) return out;
  const StepScene& mid = at(middle_);
  const std::vector<std::uint32_t> shown = this->shown();
  const auto finite = [](const auto& m) { return std::all_of(m.begin(), m.end(), [](double v) { return std::isfinite(v); }); };
  std::size_t count = 0;
  for (const std::uint32_t l : shown) {
    const std::uint32_t node = e_.layers[l].node;
    if (stands_[l] != Way::Plane && !leans(l)) continue;
    if (++count > kMostPlanes) {
      fault(node, "it is the first of the layers on planes that this frame has no room for; it shows " + std::to_string(kMostPlanes));
      break;
    }
    if (stands_[l] != Way::Plane) continue;
    const EvaluatedNode& n = mid.node(node);
    Plane p;
    p.node = node, p.rank = ranks_[l];
    p.opacity = float(held(n.opacity) * held(n[P::LayerOpacity][0]));
    p.brightness = float(n.brightness);
    if (!std::isfinite(p.brightness)) {
      fault(node, "its brightness is not finite");
      continue;
    }
    if (!(p.opacity > 0) || !lens_is_finite()) continue;
    const std::optional<Drawing> drawn = drawing(l, e_.layout_of(l, choice_[l] - 1).laid.plane->width);
    if (!drawn) continue;
    p.stretch = drawn->stretch, p.width = drawn->width;
    const auto map_at = [&](std::int64_t t) -> std::optional<Mat4> {
      const StepScene& sc = at(t);
      std::string why;
      const std::optional<OnPlane> on = e_.on_plane(l, choice_[l] - 1, sc, why);
      if (!on) return fault(node, why), std::nullopt;
      if (!on->place) return std::nullopt;
      Homography h = after(*on->place, Homography::of(after(own(node, sc).map, together(l, t))));
      if (p.stretch) h = after(h, Homography::of(drawn->back));
      if (!finite(h.m) || !finite(on->plane.origin) || !finite(on->plane.u) || !finite(on->plane.v))
        return fault(node, "its place on its plane is not finite"), std::nullopt;
      if (flattens(h)) return std::nullopt;
      const auto& [o, u, v] = on->plane;
      Mat4 m{};
      for (std::size_t c = 0; c < 3; ++c) {
        const std::size_t to = c == 2 ? 12 : 4 * c;
        for (std::size_t k = 0; k < 3; ++k) m[to + k] = u[k] * h.m[3 * c] + v[k] * h.m[3 * c + 1] + o[k] * h.m[3 * c + 2];
        m[to + 3] = h.m[3 * c + 2];
      }
      m[8] = u[1] * v[2] - u[2] * v[1], m[9] = u[2] * v[0] - u[0] * v[2], m[10] = u[0] * v[1] - u[1] * v[0];
      return m;
    };
    p.map = over_the_shutter(!smeared(l), map_at);
    if (p.map.empty()) continue;
    p.ground = plane_of(*ground_of(l));  // it has one, being there
    out.push_back(std::move(p));
  }
  return out;
}

std::optional<std::array<double, 4>> FrameLayers::as_in_the_middle(const std::array<double, 4>& at, std::int64_t t) {
  if (!camera(middle_) || !camera(t)) return std::nullopt;
  const Eyepoint from = eye_of(*camera(middle_)), to = eye_of(*camera(t));
  const auto along = [&](const Vec3d& axis) {
    double s = 0;
    for (std::size_t k = 0; k < 3; ++k) s += axis[k] * (at[k] - from.at[k] * at[3]);
    return s;
  };
  const double z = along(from.ahead);
  const double x = (from.lens * along(from.right) + (from.shift[0] - to.shift[0]) * z) / to.lens;
  const double y = (from.lens * along(from.up) + (from.shift[1] - to.shift[1]) * z) / to.lens;
  std::array<double, 4> out{0, 0, 0, at[3]};
  for (std::size_t k = 0; k < 3; ++k) out[k] = to.at[k] * at[3] + to.right[k] * x + to.up[k] * y + to.ahead[k] * z;
  return out;
}

std::uint32_t FrameLayers::plane_of(std::uint32_t g) {
  if (planes_of_.empty()) {
    // Each by the normal n of length 1 and by n . x from the eye, at every moment.
    struct At {
      Vec3d normal;
      double off = 0, far = 0;
    };
    struct Found {
      std::uint32_t rank = 0;
      std::vector<At> at;
    };
    planes_of_.assign(e_.layers.size(), 0);
    std::vector<std::uint32_t> grounds;
    for (std::uint32_t l = 0; l < e_.layers.size(); ++l)
      if (ranks_[l] && ground_of(l) == l) grounds.push_back(l);
    std::ranges::sort(grounds, {}, [&](std::uint32_t l) { return ranks_[l]; });
    const auto dot = [](const Vec3d& a, const Vec3d& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    std::vector<Found> found;
    for (const std::uint32_t l : grounds) {
      Found f{ranks_[l], {}};
      const bool sharp = moments_.size() > 1 && !smeared(l);
      for (const std::int64_t t : moments_) {
        std::string why;  // those that lie on it say it
        const std::optional<OnPlane> on = e_.on_plane(l, choice_[l] - 1, at(sharp ? middle_ : t), why);
        if (!on || !camera(t) || !camera(middle_)) break;
        const Vec3d eye = eye_of(*camera(t)).at;
        std::array<Vec3d, 3> p;  // three places of the plane from the eye, as far apart as they are off
        const Vec3d& o = on->plane.origin;
        const double size = std::hypot(o[0] - eye[0], o[1] - eye[1], o[2] - eye[2]);
        for (std::size_t c = 0; c < 3; ++c) {
          std::array<double, 4> x{0, 0, 0, 1};
          for (std::size_t k = 0; k < 3; ++k) x[k] = o[k] + (c == 0 ? 0 : size * (c == 1 ? on->plane.u : on->plane.v)[k]);
          if (sharp) x = *as_in_the_middle(x, t);
          for (std::size_t k = 0; k < 3; ++k) p[c][k] = x[k] - eye[k];
        }
        Vec3d a, b;
        for (std::size_t k = 0; k < 3; ++k) a[k] = p[1][k] - p[0][k], b[k] = p[2][k] - p[0][k];
        Vec3d n = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        const double length = std::sqrt(dot(n, n));
        if (!(length > 0) || !std::isfinite(length)) break;
        for (double& v : n) v /= length;
        f.at.push_back({n, dot(n, p[0]), size});
      }
      if (f.at.size() != moments_.size()) continue;
      const auto same = [&](const Found& x) {
        return std::ranges::equal(x.at, f.at, [&](const At& a, const At& b) {
          const double by = dot(a.normal, b.normal) < 0 ? -1 : 1;
          double apart = 0;
          for (std::size_t k = 0; k < 3; ++k) apart = std::max(apart, std::fabs(a.normal[k] - by * b.normal[k]));
          return apart <= 1e-6 && std::fabs(a.off - by * b.off) <= 1e-6 * std::max(a.far, b.far);
        });
      };
      const auto had = std::ranges::find_if(found, same);
      planes_of_[l] = had == found.end() ? f.rank : had->rank;
      if (had == found.end()) found.push_back(std::move(f));
    }
  }
  return planes_of_[g];
}

std::vector<FrameLayers::Seer> FrameLayers::eyes() {
  std::vector<Seer> out;
  for (std::int64_t t : moments_) {
    const std::optional<SeeingCamera>& c = camera(t);
    if (!c) return {};
    const Eyepoint eye = eye_of(*c);
    const EvaluatedNode& n = at(t).node(std::uint32_t(e_.camera));
    Seer s;
    for (std::size_t k = 0; k < 3; ++k) s.pose[k] = eye.right[k], s.pose[4 + k] = eye.up[k], s.pose[8 + k] = -eye.ahead[k], s.pose[12 + k] = eye.at[k];
    s.pose[15] = 1;
    s.fov = n[P::VerticalFov][0], s.near = n[P::NearClip][0], s.far = n[P::FarClip][0];
    s.lens = lens_of(S::Projection::Perspective, at(middle_).node(std::uint32_t(e_.camera)), e_.frame_size[1]);  // but for its shift
    for (std::size_t k = 0; k < 2; ++k) s.lens.shift[k] = float(eye.shift[k] / e_.frame_size[1]) + 0.f;
    out.push_back(s);
  }
  return out;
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
