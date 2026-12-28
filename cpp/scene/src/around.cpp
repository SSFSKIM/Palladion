#include "around.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

#include "frame_light.h"
#include "readers.h"

namespace palladion::scene::detail {
namespace {

using D3 = std::array<double, 3>;
using P = S::PropertyId;

D3 minus(const D3& a, const D3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double dot(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
double length(const D3& a) { return std::sqrt(dot(a, a)); }

/// Frames [first, end) within which a thing changes; with none, that it is another from `first` on.
struct Changing {
  std::int64_t first = 0, end = 0;
};

/// How far from `at` the boxes stand, those that could cover more of all round counting for more; none: 0.
double distance(const std::vector<eval::Bounds>& boxes, const D3& at) {
  double sum = 0, all = 0;
  for (const eval::Bounds& b : boxes) {
    double outside = 0, inside = std::numeric_limits<double>::infinity();
    D3 s;
    for (int k = 0; k < 3; ++k) {
      const double under = b.min[k] - at[k], over = at[k] - b.max[k], out = std::max({under, over, 0.0});
      outside += out * out;
      inside = std::min(inside, std::max(-std::max(under, over), 0.0));
      s[k] = b.max[k] - b.min[k];
    }
    const double d = outside > 0 ? std::sqrt(outside) : inside;
    const double area = (s[0] * s[1] + s[1] * s[2] + s[2] * s[0]) / 2;  // of its picture, over the ways it can be seen
    if (!(area > 0) || !std::isfinite(d)) continue;
    const double part = std::isfinite(area) ? area / (area + std::numbers::pi * d * d) : 1;
    sum += part * d, all += part;
  }
  return all > 0 ? sum / all : 0;
}

// The frames of a scene of `frames` that a change from `first` to `last` touches, [first, end), and equal where all of it lies at
// the opening of one; the end before the beginning where it touches none.
std::pair<std::int64_t, std::int64_t> frames_of(const eval::FrameGrid& grid, std::int64_t first, std::int64_t last, std::int64_t frames) {
  const std::int64_t over = grid.frame_start(frames);
  if (last < 0 || first >= over) return {0, -1};
  const std::int64_t from = first <= 0 ? 0 : grid.frame_at(first);
  std::int64_t to = frames;
  if (last < over) {
    to = grid.frame_at(last);
    if (grid.frame_start(to) < last) ++to;
  }
  return {from, std::max(from, to)};
}

}  // namespace

CameraPath::CameraPath(const OpenedScene::Impl& o, std::uint32_t node)
    : o_(o), node_(node), perspective_(o.e->nodes[node].projection == S::Projection::Perspective), steps_(o.varies->placing(node)), scene_(o.resident) {
  scene_.waited = false;  // of the rest it holds another instant
  for (const std::uint32_t s : steps_) reads_.insert(reads_.end(), o.e->order[s].reads.begin(), o.e->order[s].reads.end());
}
Camera CameraPath::at(std::int64_t frame) {
  const std::int64_t t = o_.evaluator->grid().frame_start(frame);
  o_.e->stand_at(scene_, t);
  for (const std::uint32_t r : reads_)
    if (r < scene_.has_read.size()) scene_.has_read[r] = 0;
  scene_.in_frame.clear();
  const Scene view(scene_);
  for (const std::uint32_t s : steps_) o_.e->run_step(view, s, t, {});
  const eval::EvaluatedNode& n = scene_.nodes[node_];
  const eval::Mat4& m = world(NodeRef{n, node_}, Reader::W9);
  Camera c;
  const auto axis = [&](int k) {
    const D3 v{m[4 * k], m[4 * k + 1], m[4 * k + 2]};
    const double l = length(v);
    return l > 0 ? D3{v[0] / l, v[1] / l, v[2] / l} : v;
  };
  c.at = {m[12], m[13], m[14]};
  c.right = axis(0), c.up = axis(1), c.back = axis(2);
  c.lens = perspective_ ? std::tan(n[P::VerticalFov][0] / 2) : n[P::OrthoHeight][0];
  return c;
}

RestTimes::RestTimes(const OpenedScene::Impl& o) {
  const eval::FrameGrid& grid = o.evaluator->grid();
  const std::int64_t frames = std::max<std::int64_t>(o.evaluator->duration(), 1);
  if (o.e->camera >= 0) {
    const std::uint32_t node = std::uint32_t(o.e->camera);
    CameraPath camera(o, node);
    for (std::int64_t f = 0; f < frames; ++f) {
      if (f && !camera.steps()) {
        at_.push_back(at_.front());
        continue;
      }
      const Camera c = camera.at(f);
      at_.push_back({c.at, {-c.back[0], -c.back[1], -c.back[2]}, c.lens, o.e->nodes[node].projection == S::Projection::Perspective});
    }
  }
  place_.assign(o.e->nodes.size(), -1);
  for (std::size_t k = 0; k < o.parts3.nodes.size(); ++k) place_[o.parts3.nodes[k]] = std::int32_t(k);
  for (const Varies::Changes& c : o.varies->changes_of(o.parts3.nodes)) {
    Of& of = of_.emplace_back();
    of.always = c.always;
    for (const Varies::Change& x : c.at)
      if (const auto [from, to] = frames_of(grid, x.first, x.last, frames); to >= from) of.at.push_back({from, to});
  }
}

OpenedScene::Frames RestTimes::rests(std::uint32_t node, std::int64_t frame, std::int64_t first, std::int64_t end) const {
  first = std::max<std::int64_t>(first, 0), end = std::min(end, std::int64_t(at_.size()));
  if (node >= place_.size() || place_[node] < 0 || frame < first || frame >= end) return {frame, frame};
  const Of& of = of_[std::size_t(place_[node])];
  if (of.always) return {frame, frame};
  for (const Changing& c : of.at) {
    if (frame < c.first) end = std::min(end, c.first);
    else if (frame >= c.end) first = std::max(first, c.end);
    else return {frame, frame};
  }
  return {first, end};
}

AroundTimes::AroundTimes(const OpenedScene::Impl& o, const AroundRules& rules) : rules_(rules) {
  const eval::FrameGrid& grid = o.evaluator->grid();
  const std::int64_t frames = std::max<std::int64_t>(o.evaluator->duration(), 1);
  per_frame_ = eval::FrameGrid::seconds(grid.frame_start(1)) * 60;
  bool none = false, casts = false;
  for (const std::uint32_t i : o.lights) {
    const eval::NodePrep& n = o.e->nodes[i];
    constexpr std::size_t kMuch = std::size_t(S::PropertyId::Illuminance);
    if (n.light == S::LightKind::Fill) {
      none = none || (n.automatic && n.track[kMuch] < 0 && !n.base[kMuch].program && n.base[kMuch].values[0] == 0);
      continue;
    }
    casts = casts || n.casts_shadows;
    sky_ = sky_ || (!ir::is_lamp(n.light) && n.casts_shadows && !eval::mirrored_alone(n));
  }
  flat_ = none && !casts;
  place_.assign(o.e->nodes.size(), -1);
  for (const std::uint32_t i : o.parts3.nodes) {
    place_[i] = std::int32_t(surfaces_.size());
    surfaces_.push_back(i);
  }
  cut(o, frames);
  place_keys(o);
}

void AroundTimes::cut(const OpenedScene::Impl& o, std::int64_t frames) {
  const eval::FrameGrid& grid = o.evaluator->grid();
  const std::vector<Varies::Changes> changes = o.varies->changes_of(surfaces_);
  std::vector<std::vector<Changing>> of(surfaces_.size());
  std::vector<std::int64_t> cuts{0, frames};
  for (std::size_t n = 0; n < surfaces_.size(); ++n) {
    if (changes[n].always) continue;
    for (const Varies::Change& c : changes[n].at) {
      const auto [from, to] = frames_of(grid, c.first, c.last, frames);
      if (to < from) continue;
      if (to == from && (from == 0 || from == frames)) continue;
      of[n].push_back({from, to});
      cuts.push_back(from), cuts.push_back(to);
    }
  }
  std::ranges::sort(cuts);
  cuts.erase(std::ranges::unique(cuts).begin(), cuts.end());
  const auto index = [&](std::int64_t f) { return std::size_t(std::ranges::lower_bound(cuts, f) - cuts.begin()); };

  // What changes between two neighbouring cuts, and what does so all at once at one.
  std::vector<std::vector<std::uint32_t>> during(cuts.size()), at(cuts.size());
  for (std::uint32_t n = 0; n < of.size(); ++n)
    for (const Changing& s : of[n]) {
      if (s.first == s.end) at[index(s.first)].push_back(n);
      for (std::size_t k = index(s.first); cuts[k] < s.end; ++k) during[k].push_back(n);
    }
  // Of what changes in each, what does not in the next. Going back from a cut the others are counted already: a scene of a thousand
  // surfaces, most of which change for long, has hundreds of thousands to go through, and a handful that are new.
  std::vector<std::vector<std::uint32_t>> ends(cuts.size());
  std::vector<std::size_t> next(of.size(), cuts.size());
  for (std::size_t i = cuts.size(); i-- > 0;) {
    for (const std::uint32_t n : during[i])
      if (next[n] != i + 1 && next[n] != i) ends[i].push_back(n), next[n] = i;
    for (const std::uint32_t n : during[i]) next[n] = i;
  }
  // The cheapest way to cut up to each: a stretch costs `rest` and, for each thing that changes in it, its frames.
  std::vector<double> best(cuts.size(), std::numeric_limits<double>::infinity());
  std::vector<std::size_t> from(cuts.size(), 0);
  std::vector<std::size_t> seen(of.size(), 0);
  best[0] = 0;
  for (std::size_t j = 1; j < cuts.size(); ++j) {
    std::size_t things = 0;
    const auto add = [&](const std::vector<std::uint32_t>& which) {
      for (const std::uint32_t n : which)
        if (std::exchange(seen[n], j) != j) ++things;
    };
    for (std::size_t i = j; i-- > 0;) {
      add(i + 1 == j ? during[i] : ends[i]);
      if (i + 1 < j) add(at[i + 1]);
      // What changes in a shorter one moves in a longer. The ends of the scene may be short, so that there is a way.
      if (cuts[j] - cuts[i] < rules_.least && i > 0 && j + 1 < cuts.size()) continue;
      const double cost = rules_.rest + double(things) * double(cuts[j] - cuts[i]) * per_frame_;
      if (cost >= best[j]) break;
      if (best[i] + cost < best[j]) best[j] = best[i] + cost, from[j] = i;
    }
  }
  for (std::size_t j = cuts.size() - 1; j > 0; j = from[j]) stretches_.push_back({cuts[from[j]], cuts[j], {}, {}, false});
  std::ranges::reverse(stretches_);
  for (Stretch& s : stretches_) {
    s.still.assign(surfaces_.size(), 0);
    for (std::size_t n = 0; n < surfaces_.size(); ++n)
      s.still[n] = !changes[n].always && std::ranges::none_of(of[n], [&](const Changing& c) {
        return c.first == c.end ? s.first < c.first && c.first < s.end : c.first < s.end && c.end > s.first;
      });
    s.any = std::ranges::any_of(s.still, [](char x) { return x != 0; });
  }
}

void AroundTimes::place_keys(const OpenedScene::Impl& o) {
  for (Stretch& s : stretches_) s.keys = {s.first};
  if (o.e->camera < 0) return;
  const std::uint32_t node = std::uint32_t(o.e->camera);
  CameraPath camera(o, node);
  camera_steps_ = camera.steps();
  if (!camera.steps()) return;

  std::vector<eval::Bounds> boxes;
  for (const std::uint32_t i : surfaces_)
    if (const eval::Bounds& b = world_bounds(NodeRef{o.resident.nodes[i], i}, Reader::W9); !b.empty()) boxes.push_back(b);

  const double turn = std::cos(rules_.turn * std::numbers::pi / 180), jump = std::cos(rules_.turn / 2 * std::numbers::pi / 180);
  const auto turned = [](const Camera& a, const Camera& b) { return std::min(dot(a.back, b.back), dot(a.up, b.up)); };
  const auto wider = [](const Camera& a, const Camera& b) { return a.lens > 0 && b.lens > 0 ? std::max(a.lens / b.lens, b.lens / a.lens) : 1.0; };
  std::vector<Camera> at;
  for (Stretch& s : stretches_) {
    if (!s.any) continue;
    at.clear();
    for (std::int64_t f = s.first; f < s.end; ++f) at.push_back(camera.at(f));
    const auto of = [&](std::int64_t f) -> const Camera& { return at[std::size_t(f - s.first)]; };
    const auto goes = [&](std::int64_t f) { return f >= s.first && f + 1 < s.end && !(of(f) == of(f + 1)); };
    const bool last = &s == &stretches_.back();
    std::int64_t key = s.first, last_cut = s.first - rules_.least;
    double far = std::max(distance(boxes, of(key).at), 1e-9);
    bool held = true;  // the last key view stays, however near the next is
    const auto put = [&](std::int64_t f, bool stays) {
      if (f == key) return void(held = held || stays);
      if (stays && !held && f - key < rules_.least) s.keys.pop_back();
      s.keys.push_back(key = f), held = stays;
      far = std::max(distance(boxes, of(f).at), 1e-9);
    };
    const auto rests = [&](std::int64_t f) {  // from f on, for as long as is worth a key view, or for good
      std::int64_t to = f;
      while (to < s.end - 1 && to - f < rules_.least && !goes(to)) ++to;
      return to - f >= rules_.least || (last && to == s.end - 1);
    };
    for (std::int64_t f = s.first; f < s.end; ++f) {
      if (goes(f) && f + 1 - last_cut >= rules_.least) {
        const Camera &a = of(f), &b = of(f + 1);
        if (length(minus(a.at, b.at)) > rules_.jump * far || turned(a, b) < jump || wider(a, b) > rules_.lens) {
          put(f, true), put(f + 1, true);
          last_cut = f + 1;
          continue;
        }
      }
      if (f == s.first || f == key) continue;
      // The frames of a rest are one picture, its first frame's: that has the key view. Where it ends the same view is one again.
      if (goes(f - 1) && !goes(f) && rests(f)) {
        put(f, true);
      } else if (goes(f) && !goes(f - 1) && of(f) == of(key)) {
        put(f, true);
      } else if (goes(f) && f - key >= rules_.least && (last || s.end - f >= rules_.least)) {
        const Camera &next = of(f + 1), &from = of(key);
        const double gone = double(f + 1 - key) * per_frame_;
        if (gone > rules_.most || gone * length(minus(from.at, next.at)) > rules_.way * far || turned(from, next) < turn || wider(from, next) > rules_.lens)
          put(f, false);
      }
    }
  }
}

std::size_t AroundTimes::stretch_at(std::int64_t frame) const {
  const auto it = std::ranges::upper_bound(stretches_, frame, {}, &Stretch::first);
  return it == stretches_.begin() ? 0 : std::size_t(it - stretches_.begin()) - 1;
}

AroundTimes::Between AroundTimes::between(const Stretch& s, std::int64_t frame) const {
  const auto after = std::ranges::upper_bound(s.keys, frame);
  if (after == s.keys.begin()) return {s.keys.front(), s.keys.front(), 0};
  const std::int64_t a = *(after - 1);
  if (after == s.keys.end() || a == frame) return {a, a, 0};
  return {a, *after, float(double(frame - a) / double(*after - a))};
}

float AroundTimes::loose(std::size_t stretch, std::int64_t frame, std::uint32_t node) const {
  const Stretch& s = stretches_[stretch];
  std::int64_t near = std::numeric_limits<std::int64_t>::max();
  if (stretch > 0 && still(stretches_[stretch - 1], node)) near = frame - s.first + 1;
  if (stretch + 1 < stretches_.size() && still(stretches_[stretch + 1], node)) near = std::min(near, s.end - frame);
  return float(std::clamp(double(near) * per_frame_ / rules_.loose, 0.0, 1.0));
}

std::shared_ptr<const FrameDescription> only_still(const FrameDescription& d, std::span<const std::uint8_t> still) {
  DescriptionBuilder b;
  View v;
  v.frame_size = d.view->frame_size;
  v.steps = d.view->steps;
  for (CameraStep& c : v.steps) c.vertical_fov = float(2 * std::atan(kRim * std::tan(double(c.vertical_fov) / 2))), c.ortho_height = float(kRim * c.ortho_height),
    c.shift = {float(c.shift[0] / kRim), float(c.shift[1] / kRim)}, c.aperture = c.focus = 0;
  b.view(std::move(v));
  b.origin(d.scene3->origin);
  b.cutters(d.scene3->cutters);
  d.scene3->each_draw([&](std::uint32_t i, const Draw3& seen) {
    if (!still[i]) return;
    Draw3 w = seen;
    // What gets through it. A clear solid is a veil to the light from all round: what its faces send back.
    const float alpha = !w.translucent ? 1 : w.clear ? clear_takes(w) : w.material.base_color[3];
    w.clear.reset();
    w.material = {};
    w.material.base_color[3] = alpha;
    w.color_by.reset(), w.lines.reset(), w.layers.reset(), w.vertex_colors = false, w.shader = {}, w.cut_color.reset(), w.cut_shader = {}, w.cut_light.reset(), w.in_body.reset(), w.inside_of.reset(), w.skin = {};
    // Of its images those that let light through, as Varies::changes_of takes them for its shape: another colour is no other key view.
    std::erase_if(w.maps, [&](const SurfaceMap& m) { return m.kind != S::SurfaceMapKind::Cut && !(w.translucent && m.alpha && m.kind == S::SurfaceMapKind::Color); });
    if (!w.translucent) w.marks.clear();
    if (w.copied && w.copied->looks) {
      auto alike = std::make_shared<Copied>(*w.copied);
      alike->looks = nullptr, alike->own.fill(eval::kNone), alike->params.clear();
      w.copied = std::move(alike);
    }
    w.entity = 0;
    b.draw3(std::move(w));
  });
  return b.finish();
}

const AroundTimes& AroundCache::times(const OpenedScene::Impl& o) const {
  std::call_once(once_, [&] { times_ = std::make_unique<const AroundTimes>(o); });
  return *times_;
}

const RestTimes& AroundCache::rests(const OpenedScene::Impl& o) const {
  std::call_once(rests_once_, [&] { rests_ = std::make_unique<const RestTimes>(o); });
  return *rests_;
}

std::shared_ptr<const KeyScene> AroundCache::find(std::size_t stretch, std::int64_t frame) const {
  const std::lock_guard lock(m_);
  const auto it = std::ranges::find_if(kept_, [&](const Entry& e) { return e.stretch == stretch && e.frame == frame; });
  if (it == kept_.end()) return nullptr;
  std::rotate(it, it + 1, kept_.end());
  return kept_.back().scene;
}

std::shared_ptr<const KeyScene> AroundCache::keep(std::size_t stretch, std::int64_t frame, std::shared_ptr<const KeyScene> made) const {
  if (auto held = find(stretch, frame)) return held;
  const std::lock_guard lock(m_);
  if (kept_.size() == kKept) kept_.erase(kept_.begin());
  kept_.push_back({stretch, frame, made});
  return made;
}

}  // namespace palladion::scene::detail
