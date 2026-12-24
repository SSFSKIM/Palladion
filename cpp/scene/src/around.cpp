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

}  // namespace

AroundTimes::AroundTimes(const OpenedScene::Impl& o, const AroundRules& rules) : rules_(rules) {
  const eval::FrameGrid& grid = o.evaluator->grid();
  const std::int64_t frames = std::max<std::int64_t>(o.evaluator->duration(), 1);
  per_frame_ = eval::FrameGrid::seconds(grid.frame_start(1)) * 60;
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
  const std::int64_t last = grid.frame_start(frames);
  std::vector<std::vector<Changing>> of(surfaces_.size());
  std::vector<std::int64_t> cuts{0, frames};
  for (std::size_t n = 0; n < surfaces_.size(); ++n) {
    if (changes[n].always) continue;
    for (const Varies::Change& c : changes[n].at) {
      if (c.last < 0 || c.first >= last) continue;
      const std::int64_t from = c.first <= 0 ? 0 : grid.frame_at(c.first);
      std::int64_t to = frames;
      if (c.last < last) {
        to = grid.frame_at(c.last);
        if (grid.frame_start(to) < c.last) ++to;
      }
      if (to == from && (from == 0 || from == frames)) continue;
      of[n].push_back({from, std::max(from, to)});
      cuts.push_back(from), cuts.push_back(std::max(from, to));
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
      add(during[i]);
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
  const std::vector<std::uint32_t> steps = o.varies->placing(node);
  camera_steps_ = steps.size();
  if (steps.empty()) return;

  const eval::FrameGrid& grid = o.evaluator->grid();
  const bool perspective = o.e->nodes[node].projection == S::Projection::Perspective;
  EvaluatedScene scene = o.resident;
  const Scene view(scene);
  std::vector<std::uint32_t> reads;
  for (const std::uint32_t s : steps) reads.insert(reads.end(), o.e->order[s].reads.begin(), o.e->order[s].reads.end());
  const auto camera = [&](std::int64_t frame) {
    const std::int64_t t = grid.frame_start(frame);
    scene.time = t;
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
  for (Stretch& s : stretches_) {
    if (!s.any) continue;
    std::int64_t key = s.first, last_cut = s.first - rules_.least;
    Camera at_key = camera(key), before = at_key, now = at_key;
    double far = std::max(distance(boxes, at_key.at), 1e-9);
    const auto cut_between = [&](const Camera& a, const Camera& b) {
      return length(minus(a.at, b.at)) > rules_.jump * far || turned(a, b) < jump || wider(a, b) > rules_.lens;
    };
    bool jumped = false, due = false;  // from `before` to `now`; what asks for a key view came too soon after the last
    now = s.first + 1 < s.end ? camera(s.first + 1) : now;
    if (s.first + 1 < s.end && cut_between(at_key, now)) jumped = true, last_cut = s.first + 1;
    for (std::int64_t f = s.first + 1; f < s.end; ++f) {
      const bool more = f + 1 < s.end;
      const Camera next = more ? camera(f + 1) : now;
      const bool came = !(before == now), goes = !(now == next), jumps = goes && f + 1 - last_cut >= rules_.least && cut_between(now, next);
      bool here = came != goes || due;
      if (!here && goes) {
        const double gone = double(f + 1 - key) * per_frame_;
        here = gone > rules_.most || gone * length(minus(at_key.at, next.at)) > rules_.way * far || turned(at_key, next) < turn ||
               wider(at_key, next) > rules_.lens;
      }
      // The next stretch opens with a key view of its own.
      due = here && (f - key < rules_.least || (s.end - f < rules_.least && &s != &stretches_.back()));
      if (jumps) last_cut = f + 1;
      if ((here && !due) || jumped || jumps) {
        due = false;
        s.keys.push_back(f);
        key = f, at_key = now;
        far = std::max(distance(boxes, now.at), 1e-9);
      }
      before = now, now = next, jumped = jumps;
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
  for (CameraStep& c : v.steps) c.vertical_fov = float(2 * std::atan(kRim * std::tan(double(c.vertical_fov) / 2))), c.ortho_height = float(kRim * c.ortho_height);
  b.view(std::move(v));
  b.origin(d.scene3->origin);
  d.scene3->each_draw([&](std::uint32_t i, const Draw3& seen) {
    if (!still[i]) return;
    Draw3 w = seen;
    const float alpha = w.translucent ? w.material.base_color[3] : 1;  // what gets through it
    w.material = {};
    w.material.base_color[3] = alpha;
    w.color_by.reset(), w.lines.reset(), w.vertex_colors = false;
    // Of its images those that let light through, as Varies::changes_of takes them for its shape: another colour is no other key view.
    std::erase_if(w.maps, [&](const SurfaceMap& m) { return m.kind != S::SurfaceMapKind::Cut && !(w.translucent && m.alpha && m.kind == S::SurfaceMapKind::Color); });
    w.entity = 0;
    b.draw3(std::move(w));
  });
  return b.finish();
}

const AroundTimes& AroundCache::times(const OpenedScene::Impl& o) const {
  std::call_once(once_, [&] { times_ = std::make_unique<const AroundTimes>(o); });
  return *times_;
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
