#include "around.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

#include "palladion/scene/hashes.h"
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
  sky_ = std::ranges::any_of(o.e->nodes, [](const eval::NodePrep& n) { return n.light == S::LightKind::Sky || n.light == S::LightKind::Environment; });
  sky_casts_ = std::ranges::any_of(o.e->nodes, [](const eval::NodePrep& n) { return (n.light == S::LightKind::Sky || n.light == S::LightKind::Environment) && n.casts_shadows; });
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

namespace {
double turned(const CameraPath::Camera& a, const CameraPath::Camera& b) { return std::min(dot(a.back, b.back), dot(a.up, b.up)); }
double wider(const CameraPath::Camera& a, const CameraPath::Camera& b) { return a.lens > 0 && b.lens > 0 ? std::max(a.lens / b.lens, b.lens / a.lens) : 1.0; }
}  // namespace

CameraPath::CameraPath(const OpenedScene::Impl& o) : o_(o), scene_(o.resident) {
  if (o.e->camera < 0) return;
  const std::uint32_t node = std::uint32_t(o.e->camera);
  steps_ = o.varies->placing(node);
  if (steps_.empty()) return;
  perspective_ = o.e->nodes[node].projection == S::Projection::Perspective;
  scene_.waited = false;  // of the rest it holds another instant
  for (const std::uint32_t s : steps_) reads_.insert(reads_.end(), o.e->order[s].reads.begin(), o.e->order[s].reads.end());
  for (const std::uint32_t i : o.parts3.nodes)
    if (const eval::Bounds& b = world_bounds(NodeRef{o.resident.nodes[i], i}, Reader::W9); !b.empty()) boxes_.push_back(b);
}

CameraPath::Camera CameraPath::at(std::int64_t frame) {
  const std::uint32_t node = std::uint32_t(o_.e->camera);
  const std::int64_t t = o_.evaluator->grid().frame_start(frame);
  o_.e->stand_at(scene_, t);
  for (const std::uint32_t r : reads_)
    if (r < scene_.has_read.size()) scene_.has_read[r] = 0;
  scene_.in_frame.clear();
  const Scene view(scene_);
  for (const std::uint32_t s : steps_) o_.e->run_step(view, s, t, {});
  const eval::EvaluatedNode& n = scene_.nodes[node];
  const eval::Mat4& m = world(NodeRef{n, node}, Reader::W9);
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

double CameraPath::far(const Camera& c) const { return std::max(distance(boxes_, c.at), 1e-9); }

bool CameraPath::jumps(const Camera& a, const Camera& b, double far, const AroundRules& rules) {
  return length(minus(a.at, b.at)) > rules.jump * far || turned(a, b) < std::cos(rules.turn / 2 * std::numbers::pi / 180) || wider(a, b) > rules.lens;
}

void AroundTimes::place_keys(const OpenedScene::Impl& o) {
  for (Stretch& s : stretches_) s.keys = {s.first};
  CameraPath path(o);
  camera_steps_ = path.steps();
  if (!path.goes()) return;
  using Camera = CameraPath::Camera;
  const double turn = std::cos(rules_.turn * std::numbers::pi / 180);
  std::vector<Camera> at;
  for (Stretch& s : stretches_) {
    if (!s.any) continue;
    at.clear();
    for (std::int64_t f = s.first; f < s.end; ++f) at.push_back(path.at(f));
    const auto of = [&](std::int64_t f) -> const Camera& { return at[std::size_t(f - s.first)]; };
    const auto goes = [&](std::int64_t f) { return f >= s.first && f + 1 < s.end && !(of(f) == of(f + 1)); };
    const bool last = &s == &stretches_.back();
    std::int64_t key = s.first, last_cut = s.first - rules_.least;
    double far = path.far(of(key));
    bool held = true;  // the last key view stays, however near the next is
    const auto put = [&](std::int64_t f, bool stays) {
      if (f == key) return void(held = held || stays);
      if (stays && !held && f - key < rules_.least) s.keys.pop_back();
      s.keys.push_back(key = f), held = stays;
      far = path.far(of(f));
    };
    const auto rests = [&](std::int64_t f) {  // from f on, for as long as is worth a key view, or for good
      std::int64_t to = f;
      while (to < s.end - 1 && to - f < rules_.least && !goes(to)) ++to;
      return to - f >= rules_.least || (last && to == s.end - 1);
    };
    for (std::int64_t f = s.first; f < s.end; ++f) {
      if (goes(f) && f + 1 - last_cut >= rules_.least) {
        const Camera &a = of(f), &b = of(f + 1);
        if (CameraPath::jumps(a, b, far, rules_)) {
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

namespace {
/// A draw as rays and shadows meet it, whatever it looks like: another colour is no other key.
Draw3 as_met(const Draw3& seen) {
  Draw3 w = seen;
  const float alpha = w.translucent ? w.material.base_color[3] : 1;  // what gets through it
  w.material = {};
  w.material.base_color[3] = alpha;
  w.color_by.reset(), w.lines.reset(), w.layers.reset(), w.vertex_colors = false, w.shader = {}, w.cut_color.reset(), w.cut_shader = {}, w.cut_light.reset(), w.in_body.reset(), w.inside_of.reset(), w.skin = {};
  // Of its images those that let light through, as Varies::changes_of takes them for its shape.
  std::erase_if(w.maps, [&](const SurfaceMap& m) { return m.kind != S::SurfaceMapKind::Cut && !(w.translucent && m.alpha && m.kind == S::SurfaceMapKind::Color); });
  if (w.copied && w.copied->looks) {
    auto alike = std::make_shared<Copied>(*w.copied);
    alike->looks = nullptr, alike->own.fill(eval::kNone), alike->params.clear();
    w.copied = std::move(alike);
  }
  return w;
}
}  // namespace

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
    Draw3 w = as_met(seen);
    w.entity = 0;
    b.draw3(std::move(w));
  });
  return b.finish();
}

std::shared_ptr<const FrameDescription> for_light(const FrameDescription& d) {
  const Scene3& from = *d.scene3;
  DescriptionBuilder b;
  View v;
  v.frame_size = d.view->frame_size, v.middle = d.view->middle;
  v.steps = d.view->steps;
  for (CameraStep& c : v.steps) c.aperture = c.focus = 0;
  b.view(std::move(v));
  b.origin(from.origin);
  b.cutters(from.cutters);
  constexpr std::uint32_t kGone = ~0u;
  std::vector<std::uint32_t> now(from.draw_count, kGone), was;
  for (const Scene3::Placed& p : from.runs) {
    bool any = false;
    for (std::uint32_t k = 0; k < p.run->draws.size(); ++k) {
      const Draw3& seen = p.run->draws[k];
      if (seen.domain != S::RadiometricDomain::SceneReferred || shows_sky(seen)) continue;
      now[p.first + k] = std::uint32_t(was.size()), was.push_back(p.first + k);
      b.draw3(as_met(seen)), any = true;
    }
    if (any) b.close_run();
  }
  std::vector<std::uint32_t> lamps;
  for (std::uint32_t k = 0; k < from.lamps.size(); ++k) {
    if (!from.lamps[k].casts_shadows) continue;
    lamps.push_back(k);
    Lamp l = from.lamps[k];
    for (LampValue& v : l.value.values) v.color = {1, 1, 1}, v.strength = v.specular = v.diffuse = 1;
    l.named = 0;
    std::vector<std::uint32_t> in;
    for (const std::uint32_t at : l.stands_in)
      if (now[at] != kGone) in.push_back(now[at]);
    l.stands_in = std::move(in);
    b.lamp(std::move(l));
  }
  if (!from.lamps_of.empty()) {
    const std::uint64_t all = ir::all_lamps(lamps.size());
    std::vector<ir::DrawLamps> rows;
    std::vector<std::uint16_t> of;
    for (const std::uint32_t at : was) {
      const ir::DrawLamps had = from.lamps_at(at);
      ir::DrawLamps r;
      for (std::size_t k = 0; k < std::min(lamps.size(), ir::kMostLampBits); ++k)
        r.lights |= (had.lights >> lamps[k] & 1) << k, r.casts |= (had.casts >> lamps[k] & 1) << k;
      if (r == ir::DrawLamps{all, all}) {
        of.push_back(0);
        continue;
      }
      const auto row = std::ranges::find(rows, r);
      of.push_back(std::uint16_t(row - rows.begin() + 1));
      if (row == rows.end()) rows.push_back(r);
    }
    if (rows.empty()) of.clear();
    b.draw_lamps(std::move(rows), std::move(of));
  }
  auto out = std::make_shared<FrameDescription>(*b.finish());
  if (d.around && !was.empty()) {
    auto a = std::make_shared<Around>(*d.around);
    a->still.clear();
    for (const std::uint32_t at : was) a->still.push_back(d.around->still[at]);
    std::erase_if(a->moving, [&](const Around::Box& x) { return now[x.draw] == kGone; });
    for (Around::Box& x : a->moving) x.draw = now[x.draw];
    a->hash = around_hash(*a);
    out->digest = digest_with(out->digest, *a);
    out->around = std::move(a);
  }
  return out;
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
