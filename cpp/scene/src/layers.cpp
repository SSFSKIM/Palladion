#include "layers.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <system_error>

#include "palladion/ir/soft_reach.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/pictures.h"
#include "writer.h"

namespace palladion::scene::detail {
namespace {

using P = S::PropertyId;

constexpr eval::Mat4 kIdentity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
constexpr std::int64_t kFar = std::int64_t(1) << 26;  // frames: past every video's end

Affine2 narrowed(const Affine2d& m) {
  Affine2 out;
  std::ranges::transform(m, out.begin(), [](double v) { return float(v); });
  return out;
}

/// Of a map that keeps right angles and gives both axes one size: that size.
std::optional<double> even_size(const Affine2d& m) {
  const double a = std::hypot(m[0], m[1]), b = std::hypot(m[2], m[3]);
  if (!(a > 0) || !std::isfinite(a) || std::fabs(a - b) > 1e-9 * a || std::fabs(m[0] * m[2] + m[1] * m[3]) > 1e-9 * a * b) return {};
  return a;
}

/// Whether what lies off the plane of a space so turned shows elsewhere in the plane than what lies in it does; and whether
/// a node in one lies off it. Such a layer is no picture of its space.
bool leans(const eval::Mat4& m) { return std::fabs(m[8]) + std::fabs(m[9]) > 1e-9 * (std::fabs(m[0]) + std::fabs(m[1]) + std::fabs(m[4]) + std::fabs(m[5])); }
bool deep(const eval::Mat4& m) { return m[2] != 0 || m[6] != 0 || m[14] != 0; }

// The box of `b` through `m`.
std::array<double, 4> box_of(const eval::Bounds& b, const Affine2d& m, double grown) {
  std::array<double, 4> out{INFINITY, INFINITY, -INFINITY, -INFINITY};
  if (b.empty()) return out;
  for (const double x : {b.min[0], b.max[0]})
    for (const double y : {b.min[1], b.max[1]}) {
      const double u = m[0] * x + m[2] * y + m[4], v = m[1] * x + m[3] * y + m[5];
      out = {std::min(out[0], u - grown), std::min(out[1], v - grown), std::max(out[2], u + grown), std::max(out[3], v + grown)};
    }
  return out;
}

template <class T>
void own(std::shared_ptr<const T>& p) {  // what lies in a frame's block is that frame's
  if (p && p.use_count() == 0) p = std::make_shared<const T>(*p);
}

/// Measured on an L4 at 1080p, where reading a layer that covers the frame takes 0.057 ms: 216 forms of each kind of paint in
/// a pan, the overlay's passes and what the processor's 13 threads take for them (2026-12-23-n5-kept-layers-design.md, "What
/// is worth keeping"). `scale`: of its geometry's own units.
LayerPictures::Draw cost_of(const Draw2& d, const std::array<double, 4>& box, double area, std::size_t verbs, double scale) {
  LayerPictures::Draw out;
  if (!std::isfinite(area)) return out;
  out.area = float(area), out.each = d.geometry.kind == GeometryRef::Kind::Whole ? .9f : d.form ? 4.f : d.field || d.picture ? 1.f : .6f;
  out.work = float(verbs) * (d.stroke ? .3e-3f : .15e-3f) + (d.form ? .07f : 0);
  if (d.picture && d.picture->soft && !(d.picture->kept > 0)) {
    const auto [x, y] = d.picture->soft->sigma;
    const auto& m = d.picture->place;
    const bool even = x > 0 && y > 0 && std::max(x, y) <= 16 * std::min(x, y);  // soft.h's kUneven
    out.blur = even ? float(std::max(x, y) * std::sqrt(std::fabs(m[0] * m[3] - m[1] * m[2])) * scale) : 0.f;
  }
  if (d.edge) {
    double widest = d.edge->places.empty() ? 1 : 0;
    for (const EdgePlace& p : d.edge->places) widest = std::max(widest, p.softness);
    const double band = 2 * ((box[2] - box[0]) + (box[3] - box[1])) * std::max(d.edge->softness, 0.) * widest * scale;
    out.soft = float(std::min(band, area)), out.soft_each = d.edge->grain.strength > 0 ? 11 : 7;
    out.work += .14f;
  }
  return out;
}

Stretch both(const Stretch& a, const Stretch& b) { return {std::max(a.first, b.first), std::min(a.end, b.end)}; }
/// A stretch as a key has it: a side that no change bounds lies kFar from whichever frame a worker asked first, and is one
/// number here, or no worker would find what another made.
Stretch keyed(const Stretch& s) { return {std::max<std::int64_t>(s.first, -1), std::min(s.end, kFar)}; }
constexpr Stretch kAlways{std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::max()};

}  // namespace

double LayerPictures::worth(std::span<const Draw> draws, double grown) {
  // A blur less than 1.25 pixels wide (soft.h, kKeptAlone) has its picture drawn and blurred on every frame's own pixels: 12 ms
  // of a thread for a million of them. A wider one's is made once, and counted as it was when it was last that narrow, so that
  // what draws take never falls where they grow. Pixels as at 1080 rows, for a scene knows no others.
  constexpr double kNarrow = 1.25 * 1.25 / (1080. * 1920.), kAnew = 34;
  double out = 0;
  for (const Draw& d : draws)
    if (d.blur >= 0) out += kAnew * std::min(1., double(d.area) * (d.blur > 0 ? std::min(grown, kNarrow / (double(d.blur) * d.blur)) : grown));
  for (const Draw& d : draws) out += std::min(1., double(d.area) * grown) * d.each + std::min(1., double(d.soft) * grown) * d.soft_each + d.work;
  return out;
}

double LayerPictures::share(std::span<const Draw> draws, double grown) {
  double out = 0;
  for (const Draw& d : draws) out += double(d.area) * grown;
  return std::min(1., out);
}

LayerTimes::LayerTimes(const OpenedScene::Impl& o) {
  const EvalImpl& e = *o.e;
  StillFinder finder(e, *o.varies);
  links.reserve(e.nodes.size()), sizes.reserve(e.nodes.size());
  for (std::uint32_t n = 0; n < e.nodes.size(); ++n) links.push_back(finder.find_link(n, e.view_group)), sizes.push_back(finder.size(n));
  const auto costly = [](const eval::NodePrep& p) { return p.edge || p.any_paint([](const eval::PaintPrep& use) { return use.soft || use.form != eval::kNone; }); };
  own_of.assign(e.nodes.size(), -1);
  for (std::uint32_t n = 0; n < e.nodes.size(); ++n)
    if (const eval::NodePrep& p = e.nodes[n]; p.draws_2d() && costly(p) && !links[n].never_changes()) own_of[n] = std::int32_t(own.size()), own.push_back(finder.find_own(n, e.view_group));
  for (const std::uint32_t n : e.grouped) masks.push_back(finder.find_mask(n));
  for (const eval::LayerPrep& l : e.layers) {
    std::vector<std::uint32_t> drawn;
    const auto below = [&](const auto& self, std::uint32_t n) -> void {
      if (e.nodes[n].draws_2d()) drawn.push_back(n);
      for (const std::uint32_t c : e.nodes[n].children)
        if (e.nodes[c].part != S::Part::Source) self(self, c);
    };
    below(below, l.node);
    world.push_back({finder.find_layer(drawn, l.node), finder.size_of_layer(l.node)});
  }
}

std::size_t SharedLayers::Hasher::operator()(const Key& k) const {
  std::uint64_t h = 0x9e3779b97f4a7c15;
  for (const std::uint64_t v : k) h = std::rotl((h ^ v) * 0xbf58476d1ce4e5b9, 31);
  return std::size_t(h);
}

std::shared_ptr<const LayerPictures> SharedLayers::find(const Key& key) {
  std::lock_guard lock(mutex_);
  const auto it = kept_.find(key);
  if (it == kept_.end()) return nullptr;
  it->second.used = ++clock_;
  return it->second.made;
}

std::shared_ptr<const LayerPictures> SharedLayers::put(const Key& key, std::shared_ptr<const LayerPictures> made) {
  std::lock_guard lock(mutex_);
  if (kept_.size() >= kMost) {  // the half not used lately
    std::vector<std::uint64_t> used;
    for (const auto& [k, entry] : kept_) used.push_back(entry.used);
    const auto middle = used.begin() + std::ptrdiff_t(used.size() / 2);
    std::ranges::nth_element(used, middle);
    std::erase_if(kept_, [&](const auto& x) { return x.second.used < *middle; });
  }
  Entry& entry = kept_[key];
  if (!entry.made) entry.made = std::move(made);
  entry.used = ++clock_;
  return entry.made;
}

LayerRule::LayerRule(const OpenedScene::Impl& o, double least)
    : o_(o), e_(*o.e), least_(least) {}

std::int32_t LayerRule::outermost(std::uint32_t node, std::int32_t stop) const {
  std::int32_t g = e_.grouped.empty() ? -1 : e_.group_of[node];
  if (g == stop) return -1;
  while (g >= 0 && e_.group_up[std::size_t(g)] >= 0 && e_.group_up[std::size_t(g)] != stop) g = e_.group_up[std::size_t(g)];
  return g;
}

std::int32_t LayerRule::outside(std::uint32_t node) const {
  if (e_.grouped.empty()) return -1;
  const eval::NodePrep& p = e_.nodes[node];
  const std::int32_t own = e_.group_of[node];
  if (own >= 0 && e_.grouped[std::size_t(own)] == node && !p.isolate && p.clip < 0 && p.mask < 0) return own;
  return p.parent < 0 ? -1 : e_.group_of[std::size_t(p.parent)];
}

bool LayerRule::blends(std::span<const Listed> nodes, const OverlayStep& step, std::int32_t stop) const {
  return std::ranges::any_of(nodes, [&](const Listed& l) {
    bool normal = std::ranges::all_of(step.draws.subspan(l.first, l.count), [](const Draw2* d) { return d->blend == S::BlendMode::Normal; });
    for (std::int32_t h = e_.grouped.empty() ? -1 : e_.group_of[l.node]; h >= 0 && h != stop; h = e_.group_up[std::size_t(h)]) {
      const eval::NodePrep& p = e_.nodes[e_.grouped[std::size_t(h)]];
      normal = (normal || p.isolate) && p.blend == S::BlendMode::Normal;
    }
    return !normal;
  });
}

S::BlendMode LayerRule::shades(std::span<const Listed> nodes, const OverlayStep& step, std::int32_t top) const {
  if (top < 0 && (nodes.size() != 1 || nodes[0].count != 1)) return S::BlendMode::Normal;
  const S::BlendMode by = top < 0 ? step.draws[nodes[0].first]->blend : e_.nodes[std::size_t(top)].blend;
  return by == S::BlendMode::Multiply || by == S::BlendMode::Screen ? by : S::BlendMode::Normal;
}

bool LayerRule::adds(std::span<const Listed> nodes, const OverlayStep& step, std::int32_t stop) const {
  return std::ranges::any_of(nodes, [&](const Listed& l) {
    if (std::ranges::any_of(step.draws.subspan(l.first, l.count), [](const Draw2* d) { return d->blend == S::BlendMode::Plus; })) return true;
    for (std::int32_t h = e_.grouped.empty() ? -1 : e_.group_of[l.node]; h >= 0 && h != stop; h = e_.group_up[std::size_t(h)])
      if (e_.nodes[e_.grouped[std::size_t(h)]].blend == S::BlendMode::Plus) return true;
    return false;
  });
}

LayerRule::Does LayerRule::does(std::int32_t group, const Scene& sc, std::int64_t frame) const {
  const std::uint32_t i = e_.grouped[std::size_t(group)];
  const eval::NodePrep& p = e_.nodes[i];
  const bool clipped = p.clip >= 0, masked = p.mask >= 0 && o_.varies->present_at(std::uint32_t(p.mask), frame) && sc.node(std::uint32_t(p.mask)).visible;
  const float fade = float(eval::picture_fade(p, sc.node(i), sc.node(i).within));
  const bool apart = ir::isolates(p.isolate && (p.mixes || clipped), fade, p.blend, masked ? p.mask_kind : S::MaskKind::None);
  if (!apart && !clipped) return Does::Nothing;  // it is no group in this frame (GroupRuns::made)
  return apart && !p.mixes && p.blend == S::BlendMode::Normal && fade > 0 ? Does::Lays : Does::Blends;
}

std::vector<DrawGroup> LayerRule::groups(const eval::GroupRuns& runs, const Scene& sc, std::int64_t frame, std::int32_t alone) const {
  // What fades a group's picture: in the frame as the node has it; in a content of its own from below `alone` down.
  const auto within = [&](std::uint32_t i) {
    if (alone < 0) return sc.node(i).within;
    double v = 1;
    for (std::int32_t a = std::int32_t(i); a >= 0 && a != alone && (a == std::int32_t(i) || !e_.nodes[std::size_t(a)].fades); a = e_.nodes[std::size_t(a)].parent) {
      v = sc.node(std::uint32_t(a))[P::Opacity][0] * v;
      if (!eval::takes_room(e_.nodes[std::size_t(a)].part)) break;
    }
    return v;
  };
  return listed(runs.made([&](std::uint32_t i) -> const EvaluatedNode& { return sc.node(i); },
                          [&](std::uint32_t i) { return o_.varies->present_at(i, frame) && sc.node(i).visible; },
                          within));
}

const Stretch& Held::about(const StillTimes& times, const eval::Shutter& shutter, std::int64_t frame) {
  if (asked <= frame && frame < moves_to) return frames = moving(frame, shutter);
  if (!(frames.first <= frame && frame < frames.end)) asked = moves_to = frame, frames = times.about(frame, shutter, kFar, &moves_to);
  return frames;
}

void StillCards::under(const eval::Shutter& shutter) {
  if (!held_.empty() && shutter == shutter_) return;
  shutter_ = shutter, held_.assign(o_.card_roots.size(), {});
}

bool StillCards::still(std::size_t k, std::int64_t frame) { return held_[k].about((*o_.card_times)[k], shutter_, frame).length() > LayerRule::kReach; }

bool LayerRule::inside(std::int32_t node, std::uint32_t above) const {
  while (node >= 0 && std::uint32_t(node) != above) node = e_.nodes[std::size_t(node)].parent;
  return node >= 0;
}

void LayerRule::under(const eval::Shutter& shutter) {
  if (!links_.empty() && shutter == shutter_) return;
  shutter_ = shutter;
  links_.assign(e_.nodes.size(), {}), sizes_.assign(e_.nodes.size(), {});
  masks_.assign(e_.grouped.size(), {}), owns_.clear();
  above_.assign(e_.nodes.size(), {}), widens_.assign(e_.nodes.size(), {}), memo_ = {};
  world_.assign(e_.layers.size(), {});
}

std::size_t LayerRule::bytes() const {
  std::size_t out = sizeof *this + (links_.capacity() + sizes_.capacity() + masks_.capacity() + owns_.capacity() + 2 * world_.capacity()) * sizeof(Held) +
                    above_.capacity() * sizeof(Above) + widens_.capacity() * sizeof(Widens) +
                    memo_.listed.capacity() * sizeof(Listed) + resident_kinds_.capacity() * sizeof(resident_kinds_[0]) + memo_.runs.capacity() * sizeof(Found) + memo_.steps.capacity() * sizeof(Step) + keep_.capacity() + stands_.capacity() * sizeof(Standing) +
                    memo_.moving.capacity() * sizeof(memo_.moving[0]) + memo_.widened.capacity() * sizeof(Memo::Widened);
  for (const auto* runs : {&last_, &now_})
    for (const Run& r : *runs) out += sizeof(Run) + r.key.capacity() * sizeof(std::uint64_t);
  for (const Found& r : memo_.runs) out += r.draws.capacity() * sizeof(LayerPictures::Draw);
  return out;
}

eval::Mat4 LayerRule::relative(const Scene& sc, std::uint32_t node, std::uint32_t space) const {
  const auto local = [&](std::int32_t m) { return e_.local_in(sc, std::uint32_t(m)); };
  if (node == space) return kIdentity;
  eval::Mat4 out = local(std::int32_t(node));
  for (std::int32_t m = e_.nodes[node].parent; m >= 0 && std::uint32_t(m) != space; m = e_.nodes[std::size_t(m)].parent)
    out = eval::multiply(local(m), out);
  return out;
}

Affine2d LayerRule::own_place(const Scene& sc, std::int32_t node) const {
  return eval::affine2(e_.local_in(sc, std::uint32_t(node)));
}

bool LayerRule::beside(std::uint32_t node, const Scene& sc) const {
  if (e_.ordered.empty()) return false;
  for (std::int32_t a = std::int32_t(node); a >= 0; a = e_.nodes[std::size_t(a)].parent)
    if (const eval::Ordered* by = e_.nodes[std::size_t(a)].ordered; by && by->pick(sc.node(std::uint32_t(a))[P::Order][0])) return true;
  return false;
}

const Stretch& LayerRule::noted(const StillTimes& times, Held& held, std::int64_t frame) {
  const Stretch& out = about(times, held, frame);
  if (out.length() > kReach) memo_.frames = both(memo_.frames, out);
  else memo_.moving.push_back({&times, &held});
  return out;
}

const LayerRule::Above& LayerRule::above(std::int32_t m, std::int64_t frame) {
  static const Above none{0, {-1, kAlways}, true};
  if (m < 0) return none;
  Above& out = above_[std::size_t(m)];
  if (out.instant == instant_) return out;
  const Stretch& still = noted(times().links[std::size_t(m)], links_[std::size_t(m)], frame);
  if (still.length() <= kReach) return out = {instant_, {m, kAlways}, true};
  const Above& up = above(e_.nodes[std::size_t(m)].parent, frame);
  const Stretch frames = both(still, up.at.frames);
  return out = {instant_, {up.at.space, frames}, up.whole && frames.length() > kReach};
}

const Stretch& LayerRule::widens(std::uint32_t space, bool in_view, const OverlayStep& step, const Scene& sc, std::int64_t frame) {
  Widens& out = widens_[space];
  if (out.instant == instant_) return out.frames;
  out = {instant_, {}};
  const auto grown = in_view && step.header ? even_size(step.header->transform) : std::nullopt;
  if (in_view && !(grown && std::fabs(*grown / step.header->stroke_scale - 1) <= 1e-9)) return out.frames;
  Stretch frames = kAlways;
  for (std::int32_t a = std::int32_t(space); a >= 0 && std::uint32_t(a) != (in_view ? e_.view_group : eval::kWorldFrame); a = e_.nodes[std::size_t(a)].parent) {
    frames = both(frames, about(times().sizes[std::size_t(a)], sizes_[std::size_t(a)], frame));
    if (frames.length() <= kReach || !even_size(own_place(sc, a))) return out.frames;
  }
  out.frames = frames;
  return out.frames;
}

LayerRule::Standing LayerRule::standing(const Listed& l, const OverlayStep& step, const Scene& sc, std::int64_t frame) {
  const eval::NodePrep& p = e_.nodes[l.node];
  if (p.lattice || p.clipped_curve || p.copies || l.apart || e_.fixed(p.entity)) return {};  // fixed: it may lie over a finish
  bool strokes = false;
  for (const Draw2* d : step.draws.subspan(l.first, l.count)) {
    if (d->place == Place::Own || d->brightness > 1 || shader_of(*d) || (d->picture && d->picture->view)) return {};  // a kept part ends at white, and a shader is told how large a pixel is
    strokes = strokes || d->stroke;
  }
  Standing out{-1, noted(times().links[l.node], links_[l.node], frame)};
  std::int32_t m = p.parent;
  if (out.frames.length() <= kReach) {
    const std::int32_t own = times().own_of[l.node];
    if (own < 0) return {};
    if (owns_.empty()) owns_.resize(times().own.size());
    out.frames = noted(times().own[std::size_t(own)], owns_[std::size_t(own)], frame);
    if (out.frames.length() <= kReach) return {};
    m = std::int32_t(l.node);
  } else if (const Above& up = above(m, frame); up.whole && both(out.frames, up.at.frames).length() > kReach) {
    out.frames = both(out.frames, up.at.frames), m = up.at.space;
  } else {
    for (; m >= 0; m = e_.nodes[std::size_t(m)].parent) {
      const Stretch& still = noted(times().links[std::size_t(m)], links_[std::size_t(m)], frame);
      const Stretch all = both(out.frames, still);
      if (still.length() <= kReach || all.length() <= kReach) break;
      out.frames = all;
    }
  }
  if (m < 0) return {};
  // The view group's own size is in its step's header, which has a stroke's width too.
  const bool in_view = std::uint32_t(m) == e_.view_group || e_.nodes[std::size_t(m)].in_view;
  if (p.in_view != in_view) return {};
  if (strokes) {
    const bool fresh = widens_[std::size_t(m)].instant != instant_;
    const Stretch& wide = widens(std::uint32_t(m), in_view, step, sc, frame);
    if (fresh) memo_.widened.push_back({std::uint32_t(m), in_view, wide});
    out.frames = both(out.frames, wide);
    if (out.frames.length() <= kReach) return {};
  }
  out.space = m;
  return out;
}

std::array<double, 4> LayerRule::covered(std::uint32_t node, const Affine2d& m, const Scene& sc, double grown) const {
  const EvaluatedNode& n = sc.node(node);
  if (!e_.nodes[node].whole || !n.paints || !n.paints->fill) return box_of(n.local_bounds, m, grown);
  const eval::EvaluatedPaint& blurred = *n.paints->fill;
  eval::Bounds all;
  bool copies = false;  // how far they reach is known where their rows are worked out alone
  const auto below = [&](const auto& self, std::uint32_t x) -> void {
    const eval::NodePrep& p = e_.nodes[x];
    if (x != blurred.source && p.part != S::Part::Content) return;
    if (copies = copies || p.flat_copies(); copies) return;
    if (p.draws_2d()) {
      const auto own = covered(x, eval::affine2(relative(sc, x, blurred.source)), sc, sc.node(x)[P::StrokeWidth][0] / 2);
      for (std::size_t k = 0; k < 2; ++k) all.min[k] = std::min(all.min[k], own[k]), all.max[k] = std::max(all.max[k], own[k + 2]);
    }
    for (const std::uint32_t c : p.children) self(self, c);
  };
  below(below, blurred.source);
  if (copies) return {-INFINITY, -INFINITY, INFINITY, INFINITY};
  if (const std::array<double, 4> shown = ir::soft_box({all.min[0], all.min[1], all.max[0], all.max[1]}, blurred.sigma, blurred.growth); all.min[0] <= all.max[0])
    for (std::size_t k = 0; k < 2; ++k) all.min[k] = shown[k], all.max[k] = shown[k + 2];
  return box_of(all, composed_affine(m, blurred.place), 0);
}

LayerRule::Laid LayerRule::lay(std::span<const Listed> nodes, std::uint32_t space, Widths widths, const OverlayStep& step, const Scene& sc, bool alone) const {
  Laid out;
  for (const Listed& l : nodes) {
    const Affine2d& m = out.places.emplace_back(space == e_.view_group && !alone ? step.draws[l.first]->placement : eval::affine2(relative(sc, l.node, space)));
    for (const Draw2* d : step.draws.subspan(l.first, l.count)) {
      const double width = d->stroke ? (widths.in_view ? d->width_in_view : double(d->stroke->width)) / widths.size : 0;
      const auto box = out.boxes.emplace_back(covered(l.node, m, sc, width / 2));
      const double area = std::max(0., box[2] - box[0]) * std::max(0., box[3] - box[1]);
      const auto& path = d->geometry.path;
      const auto* data = e_.nodes[l.node].path_data;
      const std::size_t verbs = path ? path->verbs.size() : data && data->verbs() ? data->verbs()->size() : 32;
      out.draws.push_back(cost_of(*d, box, area, verbs, std::sqrt(std::fabs(m[0] * m[3] - m[1] * m[2]))));
    }
  }
  return out;
}

std::shared_ptr<const LayerPictures> LayerRule::pictures(std::span<const Listed> nodes, std::uint32_t space, Widths widths, const OverlayStep& step, const Scene& sc, std::int64_t frame, Of of) const {
  const auto [in_view, size] = widths;
  auto made = std::make_shared<LayerPictures>();
  std::vector<Draw2> draws;
  std::array<double, 4> all{INFINITY, INFINITY, -INFINITY, -INFINITY};
  std::size_t from = 0;  // the picture's first node
  // Whose blend is the layer's draw's: of a group that is the layer itself nothing here has it.
  const bool lifts = of.blend != S::BlendMode::Normal && of.source < 0, lifts_draw = lifts && outermost(nodes[0].node, of.around) < 0;
  const auto close = [&](std::size_t to) {
    std::vector<DrawGroup> groups;
    if (!e_.grouped.empty()) {
      eval::GroupRuns runs = of.source >= 0 ? eval::GroupRuns(e_, eval::Beside({}, [&](std::uint32_t i) -> const eval::EvaluatedNode& { return sc.node(i); }), std::uint32_t(of.source)) : eval::GroupRuns(e_);
      if (of.source < 0) runs.below(of.around);
      for (const Listed& l : nodes.subspan(from, to - from)) runs.add(e_.group_of[l.node], l.count);
      groups = this->groups(runs, sc, frame, of.alone ? of.source : -1);
      if (lifts && !lifts_draw && !groups.empty() && groups[0].first == 0 && groups[0].last == draws.size()) groups[0].blend = S::BlendMode::Normal, groups[0].isolate = true;
    }
    made->contents.push_back(make_picture_content(std::move(draws), std::move(groups)));
    made->paints.push_back(make_soft_picture(made->contents.back(), {}, S::Interpolation::Encoded, false));
    draws.clear();
    from = to;
  };
  Laid laid = lay(nodes, space, widths, step, sc, of.alone);
  made->draws = std::move(laid.draws);
  const auto& places = laid.places;
  // How much of the layer each draw covers, so that no picture lies deeper than whoever draws it takes.
  const auto& boxes = laid.boxes;
  for (const auto& box : boxes) all = {std::min(all[0], box[0]), std::min(all[1], box[1]), std::max(all[2], box[2]), std::max(all[3], box[3])};
  // By cells of the layer, how many draws of the picture lie over each.
  constexpr std::size_t kCells = 32;
  std::array<double, kCells * kCells> lie{}, with{};
  const auto cover = [&](const std::array<double, 4>& box) {
    std::array<std::array<double, kCells>, 2> over{};
    for (std::size_t axis = 0; axis < 2; ++axis) {
      const double size = (all[axis + 2] - all[axis]) / double(kCells);
      for (std::size_t c = 0; c < kCells; ++c) {
        const double at = all[axis] + double(c) * size;
        over[axis][c] = std::isfinite(size) && size > 0 ? std::clamp((std::min(box[axis + 2], at + size) - std::max(box[axis], at)) / size, 0., 1.) : 1;
      }
    }
    for (std::size_t y = 0; y < kCells; ++y)
      for (std::size_t x = 0; x < kCells; ++x) with[y * kCells + x] += over[0][x] * over[1][y];
  };
  std::size_t at = 0;
  for (std::size_t n = 0; n < nodes.size();) {
    // A group stays whole.
    std::size_t end = n + 1;
    if (const std::int32_t g = outermost(nodes[n].node, of.around); g >= 0)
      while (end < nodes.size() && outermost(nodes[end].node, of.around) == g) ++end;
    std::size_t count = 0;
    for (std::size_t x = n; x < end; ++x) count += nodes[x].count;
    with = lie;
    for (std::size_t x = 0; x < count; ++x) cover(boxes[at + x]);
    if (n > from && *std::ranges::max_element(with) > kDeepest) {
      close(n);
      with = {};
      for (std::size_t x = 0; x < count; ++x) cover(boxes[at + x]);
    }
    lie = with;
    at += count;
    for (; n < end; ++n) {
      const Listed& l = nodes[n];
      const Affine2 m = narrowed(places[n]);
      for (const Draw2* d : step.draws.subspan(l.first, l.count)) {
        Draw2 c = *d;
        c.place = Place::Direct;
        c.transform = m;
        c.placement = {};
        c.scene_map.reset();
        c.width_in_view = 0;
        c.entity = 0;
        if (lifts_draw) c.blend = S::BlendMode::Normal;
        if (c.stroke) c.stroke->width = float((in_view ? d->width_in_view : double(d->stroke->width)) / size);
        own(c.geometry.path), own(c.gradient), own(c.picture), own(c.field), own(c.form), own(c.edge);
        draws.push_back(std::move(c));
      }
    }
  }
  close(nodes.size());
  return made;
}

std::shared_ptr<const LayerPictures> LayerRule::made_for(const SharedLayers::Key& key, std::span<const Listed> nodes, std::uint32_t space, Widths widths,
                                                         const OverlayStep& step, const Scene& sc, std::int64_t frame, Of of, bool check) {
  std::shared_ptr<const LayerPictures> held;
  if (const auto it = std::ranges::find(last_, key, &Run::key); it != last_.end()) held = it->made;
  o_.make_layers();
  if (!held) held = o_.shared_layers_made->find(key);
  if (held && !check) return held;
  auto again = pictures(nodes, space, widths, step, sc, frame, of);
  if (!held) return o_.shared_layers_made->put(key, std::move(again));
  if (!std::ranges::equal(held->contents, again->contents, {}, [](const auto& c) { return c->hash; }, [](const auto& c) { return c->hash; })) {
    std::fprintf(stderr, "palladion: N1 frame %lld: the kept picture of node %u's space changed while it was held still\n",
                 static_cast<long long>(frame), space);
    std::abort();
  }
  return held;
}

std::shared_ptr<const OverlayStep> LayerRule::kept_content(std::uint32_t node, const eval::LayerMap& laid, const SeenLayer& seen,
                                                           std::span<const Listed> all, const Scene& sc, std::int64_t frame, bool check) {
  const std::uint32_t l = std::uint32_t(e_.clip_graph->layer_of(node));
  const OverlayStep& step = *seen.content;
  Stretch still = about(times().world[l].content, world_[l][0], frame);
  if (still.length() <= kReach || all.empty() || !std::ranges::all_of(seen.seen, [](const OverlayHeader& m) { return reads_kept(m.transform); })) return nullptr;
  if (std::ranges::any_of(all, [&](const Listed& x) { return e_.nodes[x.node].copies || beside(x.node, sc); })) return nullptr;
  if (may_pass_white(step)) return nullptr;  // light past white is more than a kept part's words hold
  bool strokes = false;
  for (const Draw2* d : step.draws) {
    if (shader_of(*d) || (d->picture && d->picture->view)) return nullptr;  // a shader is told how large a pixel is, and a view is read at the frame's
    strokes = strokes || d->stroke;
  }
  // How large its space is in the frame as it was laid out, so in numbers that no movement of the camera is in.
  const auto laid_size = even_size(laid.affine);
  if (!laid_size) return nullptr;
  double places = 1, scales = 1;
  bool even = true;
  for (std::int32_t a = std::int32_t(node); a >= 0 && std::uint32_t(a) != e_.view_group; a = e_.nodes[std::size_t(a)].parent) {
    const auto size = even_size(own_place(sc, a));
    even = even && size;
    places *= size.value_or(1);
    if (std::uint32_t(a) != node) scales *= sc.node(std::uint32_t(a))[P::StrokeScale][0];
  }
  const Stretch& sized = about(times().world[l].size, world_[l][1], frame);
  if (strokes) {  // a picture's strokes grow with it, and a frame's by the scales alone
    still = both(still, sized);
    if (!even || still.length() <= kReach) return nullptr;
  }
  const Widths widths{false, *laid_size * places / (laid.stroke * scales)};
  if (strokes && !(widths.size > 0 && std::isfinite(widths.size))) return nullptr;
  // What it rests at, for as long as it holds still: with its own place where that gives one size all the while.
  const bool rests = even && sized.first <= still.first && still.end <= sized.end;
  const float rest = float(rests ? *laid_size * places : *laid_size);

  SharedLayers::Key key{std::uint64_t(1) << 63 | node, std::uint64_t(keyed(still).first), std::uint64_t(keyed(still).end), strokes ? std::bit_cast<std::uint64_t>(widths.size) : 0};
  for (const Listed& x : all) key.push_back(std::uint64_t(x.node) << 32 | std::uint64_t(step.draws[x.first]->geometry.kind) << 28 | x.count);
  const auto pictures = made_for(key, all, node, widths, step, sc, frame, {outside(node), std::int32_t(node), true}, check);
  // Several lie over one another as pictures do, by Normal alone.
  if (pictures->paints.size() > 1 && blends(all, step, outside(node))) return nullptr;
  const Affine2d& m = seen.seen[seen.seen.size() / 2].transform;
  const double worth = LayerPictures::worth(pictures->draws, std::fabs(m[0] * m[3] - m[1] * m[2]) / (e_.frame_size[0] * e_.frame_size[1]));
  if (!(seen.blur > 0) && seen.seen.size() == 1 && worth < kLeastSeen * double(pictures->paints.size())) return nullptr;
  auto made = std::make_shared<std::vector<Draw2>>();
  for (const SoftPaint& paint : pictures->paints) {
    Draw2 d;
    d.geometry = GeometryRef::whole();
    d.transform = {1, 0, 0, 1, 0, 0};
    d.opacity = 1;
    paint_with(d, paint, {1, 0, 0, 1, 0, 0}, std::nullopt, 1, false, rest);
    made->push_back(std::move(d));
  }
  std::vector<const Draw2*> draws;
  for (const Draw2& d : *made) draws.push_back(&d);
  return make_overlay_step(std::move(draws), {made}, std::nullopt);
}

std::uint16_t LayerRule::kind_of(std::span<const Draw2* const> draws) {
  std::uint32_t is = draws.empty() ? 0 : std::uint32_t(draws[0]->geometry.kind) << 5;
  for (const Draw2* d : draws)
    is |= (d->place == Place::Own) | (d->stroke ? 2u : 0) | (d->blend != S::BlendMode::Normal ? 4u : 0) | (d->blend == S::BlendMode::Plus ? 8u : 0) | (d->brightness > 1 ? 16u : 0);
  return std::uint16_t(is);
}

std::uint16_t LayerRule::kind_of_resident(std::size_t k, std::span<const Draw2* const> draws) {
  if (resident_kinds_.empty()) resident_kinds_.resize(o_.run_nodes.size());
  std::uint16_t& out = resident_kinds_[k];
  if (!out) out = std::uint16_t(kind_of(draws) + 1);
  return std::uint16_t(out - 1);
}

bool LayerRule::all_move(std::int64_t frame) {
  if (memo_.moves.first <= frame && frame < memo_.moves.end) return true;
  Stretch moves{frame, std::numeric_limits<std::int64_t>::max()};
  for (const auto& [times, held] : memo_.moving) {
    if (about(*times, *held, frame).length() > kReach) return false;
    moves.end = std::min(moves.end, held->until());
  }
  memo_.moves = moves;
  return true;
}

bool LayerRule::holds(std::span<const Listed> all, const OverlayStep& step, const Scene& sc, std::int64_t frame) {
  const bool same = memo_.known && std::ranges::equal(memo_.listed, all);
  if (!same) memo_.listed.assign(all.begin(), all.end());
  ++instant_;
  return same && memo_.frames.first <= frame && frame < memo_.frames.end && all_move(frame) &&
         std::ranges::all_of(memo_.widened, [&](const Memo::Widened& w) { return widens(w.space, w.in_view, step, sc, frame) == w.frames; });
}

void LayerRule::find_runs(std::span<const Listed> all, const OverlayStep& step, const Scene& sc, std::int64_t frame) {
  ++instant_;
  memo_.known = true, memo_.frames = kAlways, memo_.moves = {}, memo_.moving.clear(), memo_.widened.clear(), memo_.runs.clear(), memo_.steps.clear();
  stands_.clear();
  for (const Listed& l : all) stands_.push_back(standing(l, step, sc, frame));
  find_among(all, 0, all.size(), -1, step, frame);
}

void LayerRule::find_among(std::span<const Listed> all, std::size_t first, std::size_t last, std::int32_t around, const OverlayStep& step, std::int64_t frame) {
  // Groups are taken by the nodes above each: its caller leaves out a step in which one stands beside another (Writer::layer).
  std::vector<Found>& runs = memo_.runs;
  std::vector<Step>& steps = memo_.steps;
  const auto drawn = [&] {
    if (steps.empty() || steps.back().kind != Step::Drawn) steps.push_back({Step::Drawn});
  };
  bool open = false;  // the last run may go on
  for (std::size_t n = first; n < last;) {
    std::size_t end = n + 1;
    const std::int32_t g = outermost(all[n].node, around);
    if (g >= 0)
      while (end < last && outermost(all[end].node, around) == g) ++end;
    const std::int32_t top = g < 0 ? -1 : std::int32_t(e_.grouped[std::size_t(g)]);
    if (const S::Part part = top < 0 ? S::Part::Content : e_.nodes[std::size_t(top)].part; part != S::Part::Content) {
      steps.push_back({Step::Matte});  // what cuts the group around, or masks it, is no part of what it holds
      open = false, n = end;
      continue;
    }
    Standing at = stands_[n];
    S::BlendMode shade = S::BlendMode::Normal;
    for (std::size_t x = n + 1; x < end && at.space >= 0; ++x) {
      const Standing& also = stands_[x];
      at.frames = both(at.frames, also.frames);
      if (also.space != at.space || at.frames.length() <= kReach) at.space = -1;
    }
    if (at.space >= 0) {
      if (at.space == top) {
        // The layer itself moves or fades, and its cut and its mask with it. What fades it is said beside its picture.
        at.frames = both(at.frames, noted(times().masks[std::size_t(g)], masks_[std::size_t(g)], frame));
        if (at.frames.length() <= kReach) at.space = -1;
      } else if (top >= 0 && inside(at.space, std::uint32_t(top))) {
        at.space = -1;  // the group is more than what moves
      }
      // Any but a normal blend stays in a group that is always apart. Of the frame's own one may be the layer's.
      if (at.space >= 0 && blends(all.subspan(n, end - n), step, around)) {
        shade = around < 0 ? shades(all.subspan(n, end - n), step, top) : shade;
        if (shade == S::BlendMode::Normal) at.space = -1;
      }
      // Nor does a kept part hold the light above white that sums make where the overlay may have it.
      if (at.space >= 0 && e_.shines && adds(all.subspan(n, end - n), step, around)) at.space = -1;
    }
    if (at.space < 0) {
      open = false;
      if (g < 0) {
        drawn();
      } else {  // of what it holds some may be kept, in the group
        const std::size_t before = steps.size(), found = runs.size();
        steps.push_back({Step::Start, g});
        find_among(all, n, end, g, step, frame);
        if (runs.size() > found) steps.push_back({Step::End});
        else steps.resize(before), drawn();
      }
    } else if (shade != S::BlendMode::Normal) {
      runs.push_back({n, end, at, around, at.space == top ? top : -1, shade, {}, nullptr});
      steps.push_back({Step::Run});
      open = false;
    } else if (const Stretch together = open ? both(runs.back().at.frames, at.frames) : Stretch{};
               open && runs.back().at.space == at.space && together.length() > kReach) {
      runs.back().end = end;
      runs.back().at.frames = together;
    } else {
      runs.push_back({n, end, at, around, at.space == top ? top : -1, S::BlendMode::Normal, {}, nullptr});
      steps.push_back({Step::Run});
      open = true;
    }
    n = end;
  }
}

double LayerRule::choose(std::size_t& at, std::size_t& run, const Scene& sc, std::int64_t frame, std::size_t deep) {
  constexpr double kNever = std::numeric_limits<double>::infinity();
  const double stretch = run_costs();
  struct Item {
    double drawn, kept;
    std::size_t first, end;  // of the runs
    std::array<std::array<double, 2>, 2> all{};  // by whether it is kept: what all up to it takes, and whether the one before was
  };
  std::vector<Item> items;
  double mattes = 0;
  std::size_t open = 0;  // of the groups that do nothing in this frame, whose steps are as of the one around
  for (; at < memo_.steps.size(); ++at) {
    const Step& s = memo_.steps[at];
    if (s.kind == Step::End) {
      if (open == 0) break;
      --open;
      continue;
    }
    const std::size_t first = run;
    if (s.kind == Step::Matte) {
      mattes += stretch;
    } else if (s.kind == Step::Drawn) {
      items.push_back({0, kNever, run, run});
    } else if (s.kind == Step::Run) {
      const Found& r = memo_.runs[run++];
      items.push_back({r.worth, keep_[first] ? least_ / 9 * (double(many_[first]) + 2 * r.share) : kNever, first, run});
    } else if (const Does what = does(s.group, sc, frame); what == Does::Nothing) {
      ++open;
    } else {
      const double inside = choose(++at, run, sc, frame, deep + 1);
      double drawn = 0;
      for (std::size_t k = first; k < run; ++k) drawn += memo_.runs[k].worth;
      const bool any = std::any_of(keep_.begin() + std::ptrdiff_t(first), keep_.begin() + std::ptrdiff_t(run), [](char k) { return k; });
      items.push_back({drawn, any && what == Does::Lays && deep < kMostLaid ? inside : kNever, first, run});
    }
  }
  std::array<double, 2> before{kNever, 0};
  for (Item& i : items) {
    const double after_layer = before[1] + stretch;
    i.all[0] = {i.drawn + std::min(before[0], after_layer), double(after_layer < before[0])};
    i.all[1] = {i.kept + std::min(before[0], before[1]), double(before[1] < before[0])};
    before = {i.all[0][0], i.all[1][0]};
  }
  bool kept = before[1] < before[0];
  for (std::size_t n = items.size(); n-- > 0;) {
    if (!kept) std::fill(keep_.begin() + std::ptrdiff_t(items[n].first), keep_.begin() + std::ptrdiff_t(items[n].end), char(0));
    kept = items[n].all[kept][1] != 0;
  }
  return mattes + std::min(before[0], before[1]);
}

std::shared_ptr<const OverlayStep> LayerRule::layered(const std::shared_ptr<const OverlayStep>& step, std::span<const Listed> all,
                                                      const Scene& sc, std::int64_t frame, bool check) {
  std::vector<Found>& runs = memo_.runs;
  if (const bool held = holds(all, *step, sc, frame); !held || check) {
    const std::vector<Found> before = held ? runs : std::vector<Found>{};
    find_runs(all, *step, sc, frame);
    const auto same = [](const Found& a, const Found& b) { return a.first == b.first && a.end == b.end && a.at.space == b.at.space && a.at.frames == b.at.frames && a.around == b.around && a.whole == b.whole && a.blend == b.blend; };
    if (held && !std::ranges::equal(before, runs, same)) {
      std::fprintf(stderr, "palladion: N1 frame %lld: the runs of kept layers changed while nothing did that they follow from\n", static_cast<long long>(frame));
      std::abort();
    }
  }
  if (runs.empty()) return nullptr;

  std::shared_ptr<std::vector<Draw2>> made;
  struct Instead {
    std::size_t first, end;  // in `all`
    std::size_t at, count;   // in `made`
    std::int32_t around;
  };
  std::vector<Instead> instead;
  now_.clear();
  const double frame_area = std::max(1e-300, e_.frame_size[0] * e_.frame_size[1]);
  // What a stroke's width in the frame is divided by, where the space's size is not the header's.
  const auto widths = [&](std::uint32_t space, bool in_view) {
    double size = 1;
    for (std::int32_t a = std::int32_t(space); a >= 0 && std::uint32_t(a) != (in_view ? e_.view_group : eval::kWorldFrame); a = e_.nodes[std::size_t(a)].parent)
      size *= even_size(own_place(sc, a)).value_or(1);  // of an uneven one no stroke is taken
    return Widths{in_view, double(float(size))};  // a space that turns gives one size, but for its last bits
  };
  std::vector<Affine2d> places(runs.size());
  std::vector<char> may(runs.size());
  for (std::size_t k = 0; k < runs.size(); ++k) {
    Found& r = runs[k];
    const std::uint32_t space = std::uint32_t(r.at.space);
    const std::span<const Listed> nodes = all.subspan(r.first, r.end - r.first);
    const bool in_view = space == e_.view_group || e_.nodes[space].in_view;
    const eval::Mat4 turned = relative(sc, space, in_view ? e_.view_group : eval::kWorldFrame);
    places[k] = eval::affine2(turned);
    const Affine2d shown = in_view ? composed_affine(step->header->transform, places[k]) : places[k];
    if (!reads_kept(shown) || (leans(turned) && std::ranges::any_of(nodes, [&](const Listed& l) { return deep(relative(sc, l.node, space)); }))) {
      r.grown = r.worth = r.share = 0;  // whatever a frame before asked
      continue;
    }
    may[k] = 1;
    // In steps, so that a slow zoom sums what they take in few of its frames, and each frame the same alone.
    const double part = std::fabs(shown[0] * shown[3] - shown[1] * shown[2]) / frame_area, grown = std::exp2(std::ceil(8 * std::log2(part)) / 8);
    if (r.draws.empty()) r.draws = lay(nodes, space, widths(space, in_view), *step, sc, false).draws;
    if (r.grown != grown) r.grown = grown, r.worth = LayerPictures::worth(r.draws, grown), r.share = LayerPictures::share(r.draws, grown);
  }
  // One that can't be kept after all is known once its pictures are made, as is how many it is: then all are chosen again.
  // What a frame before knew of that isn't used, though it would choose the same.
  const auto keeps = [&](std::size_t k) {
    Found& r = runs[k];
    if (!r.pictures) {
      const std::uint32_t space = std::uint32_t(r.at.space);
      const std::span<const Listed> nodes = all.subspan(r.first, r.end - r.first);
      SharedLayers::Key key{std::uint64_t(r.around + 1) << 32 | space, std::uint64_t(keyed(r.at.frames).first), std::uint64_t(keyed(r.at.frames).end)};
      // How its geometry goes out too: at several shutter steps a frame is written first as the one before it was, and a
      // picture made then may name as a path what the frame itself names as a resource.
      for (const Listed& l : nodes)
        key.push_back(std::uint64_t(l.node) << 32 | std::uint64_t(step->draws[l.first]->geometry.kind) << 28 | l.count);
      r.pictures = made_for(key, nodes, space, widths(space, space == e_.view_group || e_.nodes[space].in_view), *step, sc, frame, {r.around, r.whole, false, r.blend}, check);
      now_.push_back({key, r.pictures});
    }
    if (r.blend != S::BlendMode::Normal && r.pictures->contents.size() > 1) return false;  // one after another they multiply what is one's
    // By what the frame's draw shows, which of one colour is its alpha's (make_soft_picture).
    return drawn_.empty() || std::ranges::none_of(r.pictures->paints, [&](const SoftPaint& p) { return std::ranges::find(drawn_, p.picture->content->hash) != drawn_.end(); });
  };
  many_.assign(runs.size(), 1);
  for (bool again = true; again;) {
    again = false;
    keep_ = may;
    std::size_t at = 0, next = 0;
    const double takes = choose(at, next, sc, frame, 0) + least_ / 3;
    double worth = 0, drawn = run_costs();
    for (std::size_t k = 0; k < runs.size(); ++k) drawn += runs[k].worth, worth += keep_[k] ? runs[k].worth : 0;
    if (worth < least_ || drawn <= takes) return nullptr;  // a frame that takes little is drawn as exactly as it can be
    for (std::size_t k = 0; k < runs.size(); ++k)
      if (keep_[k] && !keeps(k)) may[k] = 0, again = true;
      else if (keep_[k] && runs[k].pictures->contents.size() > many_[k]) many_[k] = runs[k].pictures->contents.size(), again = true;
  }
  for (std::size_t k = 0; k < runs.size(); ++k) {
    if (!keep_[k]) continue;
    const Found& r = runs[k];
    const std::uint32_t space = std::uint32_t(r.at.space);
    const bool in_view = space == e_.view_group || e_.nodes[space].in_view;
    const Affine2d& place = places[k];
    const std::shared_ptr<const LayerPictures>& pictures = r.pictures;
    if (!made) made = std::make_shared<std::vector<Draw2>>();
    instead.push_back({r.first, r.end, made->size(), pictures->paints.size(), r.around});
    const float fade = r.whole < 0 ? 1.0f : float(eval::picture_fade(e_.nodes[space], sc.node(space), sc.node(space).within));  // then it is one picture
    for (const SoftPaint& paint : pictures->paints) {
      Draw2 d;
      d.geometry = GeometryRef::whole();
      d.opacity = fade, d.blend = r.blend;
      if (in_view) d.place = Place::InView, d.placement = {1, 0, 0, 1, 0, 0};
      else d.transform = {1, 0, 0, 1, 0, 0};
      paint_with(d, paint, place, std::nullopt, 1, false, 1);
      made->push_back(std::move(d));
    }
  }
  if (!now_.empty()) std::swap(last_, now_);
  if (!made) return nullptr;

  std::vector<const Draw2*> draws;
  eval::GroupRuns groups(e_);
  std::size_t n = 0;
  const auto as_before = [&](std::size_t to) {
    for (; n < to; ++n) {
      const auto some = step->draws.subspan(all[n].first, all[n].count);
      draws.insert(draws.end(), some.begin(), some.end());
      if (!e_.grouped.empty()) groups.add(e_.group_of[all[n].node], all[n].count);
    }
  };
  for (const Instead& i : instead) {
    as_before(i.first);
    for (std::size_t k = 0; k < i.count; ++k) draws.push_back(made->data() + i.at + k);
    groups.add(i.around, std::uint32_t(i.count));
    n = i.end;
  }
  as_before(all.size());
  auto out = make_overlay_step(std::move(draws), {step, made}, step->header);
  if (!e_.grouped.empty())
    if (auto g = this->groups(groups, sc, frame); !g.empty()) out = with_groups(std::move(out), std::move(g));
  return out;
}

}  // namespace palladion::scene::detail

namespace palladion::scene {

void OpenedScene::Impl::make_layers() const {
  std::call_once(layers_once, [&] {
    shared_layers_made = std::make_shared<detail::SharedLayers>();
    layer_times_made = std::make_shared<const detail::LayerTimes>(*this);
  });
}

void OpenedScene::Impl::begin_layers() const {
  std::call_once(layers_begun, [&] {
    try {
      layers_making = std::async(std::launch::async, [this] { make_layers(); });
    } catch (const std::system_error&) {  // no thread is to be had: the first to ask makes them
    }
  });
}

}  // namespace palladion::scene
