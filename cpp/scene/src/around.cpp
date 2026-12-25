#include "around.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

#include "readers.h"

namespace palladion::scene::detail {
namespace {

using D3 = std::array<double, 3>;
using P = S::PropertyId;

D3 minus(const D3& a, const D3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double dot(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
double length(const D3& a) { return std::sqrt(dot(a, a)); }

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

}  // namespace

AroundTimes::AroundTimes(const OpenedScene::Impl& o, const AroundRules& rules) : rules_(rules) {
  const std::int64_t frames = std::max<std::int64_t>(o.evaluator->duration(), 1);
  per_frame_ = eval::FrameGrid::seconds(o.evaluator->grid().frame_start(1)) * 60;
  surfaces_.assign(o.parts3.nodes.begin(), o.parts3.nodes.end());
  changes(o, frames);
  place_keys(o, frames);
}

void AroundTimes::changes(const OpenedScene::Impl& o, std::int64_t frames) {
  const eval::FrameGrid& grid = o.evaluator->grid();
  goes_.assign(std::size_t(frames), 0), leaps_.assign(std::size_t(frames), 0);
  std::vector<std::int32_t> more(std::size_t(frames) + 1, 0), one_by_one(std::size_t(frames), 0), at_once(std::size_t(frames), 0);
  std::vector<std::int64_t> goes, leaps;  // of one thing: where it sets off and stops, and where it is another from one frame to the next
  for (const Varies::Changes& c : o.varies->changes_of(surfaces_)) {
    if (c.always) {
      ++more[0];
      continue;
    }
    goes.clear(), leaps.clear();
    for (const Varies::Change& x : c.at) {
      if (x.last < 0 || x.first >= grid.frame_start(frames)) continue;
      const std::int64_t from = x.first <= 0 ? 0 : grid.frame_at(x.first);
      std::int64_t to = frames;
      if (x.last < grid.frame_start(frames)) {
        to = grid.frame_at(x.last);
        if (grid.frame_start(to) < x.last) ++to;
      }
      if (to > from) ++more[std::size_t(from)], --more[std::size_t(to)], goes.push_back(from), goes.push_back(to);
      else if (from > 0 && from < frames) leaps.push_back(from);
    }
    for (const std::int64_t f : leaps) {
      ++one_by_one[std::size_t(f) - 1];
      // Where a move begins or ends the thing is said to change too, and goes on from where it is.
      if (std::ranges::find(goes, f) == goes.end()) ++at_once[std::size_t(f) - 1];
    }
  }
  std::int32_t now = 0;
  for (std::size_t f = 0; f < goes_.size(); ++f) {
    now += more[f];
    goes_[f] = f + 1 < goes_.size() && (now > 0 || one_by_one[f] > 0);
    leaps_[f] = double(at_once[f]) > rules_.jump * double(surfaces_.size());
  }
}

void AroundTimes::place_keys(const OpenedScene::Impl& o, std::int64_t frames) {
  keys_ = {0};
  if (surfaces_.empty()) return;
  const bool has_camera = o.e->camera >= 0;
  const std::uint32_t node = has_camera ? std::uint32_t(o.e->camera) : 0;
  const std::vector<std::uint32_t> steps = has_camera ? o.varies->placing(node) : std::vector<std::uint32_t>{};
  camera_steps_ = steps.size();

  const eval::FrameGrid& grid = o.evaluator->grid();
  const bool perspective = has_camera && o.e->nodes[node].projection == S::Projection::Perspective;
  EvaluatedScene scene = o.resident;
  scene.waited = false;  // of the rest it holds another instant
  const Scene view(scene);
  std::vector<std::uint32_t> reads;
  for (const std::uint32_t s : steps) reads.insert(reads.end(), o.e->order[s].reads.begin(), o.e->order[s].reads.end());
  const auto camera = [&](std::int64_t frame) {
    const std::int64_t t = grid.frame_start(frame);
    o.e->stand_at(scene, t);
    for (const std::uint32_t r : reads)
      if (r < scene.has_read.size()) scene.has_read[r] = 0;
    scene.in_frame.clear();
    for (const std::uint32_t s : steps) o.e->run_step(view, s, t, {});
    const eval::EvaluatedNode& n = scene.nodes[node];
    const eval::Mat4& m = world(NodeRef{n, node}, Reader::W9);
    Camera c;
    const auto axis = [&](int k) {
      const D3 v{m[4 * k], m[4 * k + 1], m[4 * k + 2]};
      const double l = length(v);
      return l > 0 ? D3{v[0] / l, v[1] / l, v[2] / l} : v;
    };
    c.at = {m[12], m[13], m[14]};
    c.right = axis(0), c.up = axis(1), c.back = axis(2);
    c.lens = perspective ? std::tan(n[P::VerticalFov][0] / 2) : n[P::OrthoHeight][0];
    return c;
  };
  std::vector<eval::Bounds> boxes;
  for (const std::uint32_t i : surfaces_)
    if (const eval::Bounds& b = world_bounds(NodeRef{o.resident.nodes[i], i}, Reader::W9); !b.empty()) boxes.push_back(b);

  const double turn = std::cos(rules_.turn * std::numbers::pi / 180), jump = std::cos(rules_.turn / 2 * std::numbers::pi / 180);
  const auto turned = [](const Camera& a, const Camera& b) { return std::min(dot(a.back, b.back), dot(a.up, b.up)); };
  const auto wider = [](const Camera& a, const Camera& b) { return a.lens > 0 && b.lens > 0 ? std::max(a.lens / b.lens, b.lens / a.lens) : 1.0; };
  std::vector<Camera> at(1);
  if (!steps.empty()) {
    at.resize(std::size_t(frames));
    for (std::int64_t f = 0; f < frames; ++f) at[std::size_t(f)] = camera(f);
  } else if (has_camera) {
    at[0] = camera(0);
  }
  const auto of = [&](std::int64_t f) -> const Camera& { return at[steps.empty() ? 0 : std::size_t(f)]; };
  const auto goes = [&](std::int64_t f) { return f >= 0 && f + 1 < frames && (goes_[std::size_t(f)] || !(of(f) == of(f + 1))); };
  const std::int64_t moved = std::min(rules_.least, std::max<std::int64_t>(std::int64_t(std::floor(rules_.moved / per_frame_ + .5)), 4));
  std::int64_t key = 0, last_cut = -rules_.least, last_moved = -1;  // the last frame up to which a thing has moved
  double far = std::max(distance(boxes, of(key).at), 1e-9);
  bool held = true;  // the last key view stays, however near the next is
  const auto put = [&](std::int64_t f, bool stays) {
    if (f == key) return void(held = held || stays);
    if (stays && !held && f - key < rules_.least) keys_.pop_back();
    keys_.push_back(key = f), held = stays;
    far = std::max(distance(boxes, of(f).at), 1e-9);
  };
  const auto rests = [&](std::int64_t f) {  // from f on, for as long as is worth a key view, or for good
    std::int64_t to = f;
    while (to < frames - 1 && to - f < rules_.least && !goes(to)) ++to;
    return to - f >= rules_.least || to == frames - 1;
  };
  for (std::int64_t f = 0; f < frames; ++f) {
    if (f > 0 && goes_[std::size_t(f) - 1]) last_moved = f;
    if (goes(f) && f + 1 - last_cut >= rules_.least) {
      const Camera &a = of(f), &b = of(f + 1);
      if (leaps_[std::size_t(f)] || length(minus(a.at, b.at)) > rules_.jump * far || turned(a, b) < jump || wider(a, b) > rules_.lens) {
        put(f, true), put(f + 1, true);
        last_cut = f + 1;
        continue;
      }
    }
    if (f == 0 || f == key) continue;
    // The frames of a rest are one picture, its first frame's: that has the key view. Where it ends the same view is one again.
    if (goes(f - 1) && !goes(f) && rests(f)) {
      put(f, true);
    } else if (goes(f) && !goes(f - 1) && last_moved <= key && of(f) == of(key)) {
      put(f, true);
    } else if (last_moved > key && f - key >= moved) {
      put(f, false);
    } else if (goes(f) && f - key >= rules_.least) {
      const Camera &next = of(f + 1), &from = of(key);
      const double gone = double(f + 1 - key) * per_frame_;
      if (gone > rules_.most || gone * length(minus(from.at, next.at)) > rules_.way * far || turned(from, next) < turn || wider(from, next) > rules_.lens)
        put(f, false);
    }
  }
  if (last_moved > key) put(frames - 1, true);  // the last frames too stand between two
}

AroundTimes::Between AroundTimes::between(std::int64_t frame) const {
  const auto after = std::ranges::upper_bound(keys_, frame);
  if (after == keys_.begin()) return {keys_.front(), keys_.front(), 0};
  const std::int64_t a = *(after - 1);
  if (after == keys_.end() || a == frame) return {a, a, 0};
  return {a, *after, float(double(frame - a) / double(*after - a))};
}

std::shared_ptr<const FrameDescription> only_lit(const FrameDescription& d, std::span<const std::uint8_t> keep) {
  DescriptionBuilder b;
  View v;
  v.frame_size = d.view->frame_size;
  v.steps = d.view->steps;
  for (CameraStep& c : v.steps) c.vertical_fov = float(2 * std::atan(kRim * std::tan(double(c.vertical_fov) / 2))), c.ortho_height = float(kRim * c.ortho_height);
  b.view(std::move(v));
  b.origin(d.scene3->origin);
  d.scene3->each_draw([&](std::uint32_t i, const Draw3& seen) {
    if (!keep[i]) return;
    Draw3 w = seen;
    const float alpha = w.translucent ? w.material.base_color[3] : 1;  // what gets through it
    w.material = {};
    w.material.base_color[3] = alpha;
    w.color_by.reset(), w.lines.reset(), w.vertex_colors = false;
    // Of its images those that let light through, as Varies::changes_of takes them for its shape: another colour is no other key view.
    std::erase_if(w.maps, [&](const SurfaceMap& m) { return m.kind != S::SurfaceMapKind::Cut && !(w.translucent && m.alpha && m.kind == S::SurfaceMapKind::Color); });
    if (w.copied && w.copied->looks) {
      auto alike = std::make_shared<Copied>(*w.copied);
      alike->looks = nullptr, alike->own.fill(eval::kNone);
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

std::shared_ptr<const KeyScene> AroundCache::find(std::int64_t frame) const {
  const std::lock_guard lock(m_);
  const auto it = std::ranges::find_if(kept_, [&](const Entry& e) { return e.frame == frame; });
  if (it == kept_.end()) return nullptr;
  std::rotate(it, it + 1, kept_.end());
  return kept_.back().scene;
}

std::shared_ptr<const KeyScene> AroundCache::keep(std::int64_t frame, std::shared_ptr<const KeyScene> made) const {
  if (auto held = find(frame)) return held;
  const std::lock_guard lock(m_);
  if (kept_.size() == kKept) kept_.erase(kept_.begin());
  kept_.push_back({frame, made});
  return made;
}

}  // namespace palladion::scene::detail
