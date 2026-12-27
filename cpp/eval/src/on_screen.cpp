#include "palladion/eval/on_screen.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "scene_impl.h"
#include "sight.h"

namespace palladion::eval {

namespace {
constexpr double kFar = 1e5;  // units: how long a ray is
constexpr double kNear = 1e-6;
}  // namespace

struct OnScreen::Frame {
  Seeing::Now now;
  Mat4 frame{};                             // from the eye's space to the world
  std::vector<std::optional<Flat>> layers;  // of each of SceneEvaluator::Impl::layers
};

struct OnScreen::Impl {
  Impl(const SceneEvaluator& evaluator, const Each& each) : e(impl_of(evaluator)), seeing(evaluator, Takes(e, true), each), layer(e.nodes.size(), -1) {
    if (e.layers.empty()) return;
    for (std::uint32_t i = 0; i < e.nodes.size(); ++i)
      if (const std::int32_t holds = layer_holding(*e.pkg->composition(), i); holds >= 0) layer[i] = e.clip_graph->layer_of(std::uint32_t(holds));
  }
  const SceneEvaluator::Impl& e;
  Seeing seeing;
  std::vector<std::int32_t> layer;  // that a node is in, or -1
};

OnScreen::OnScreen(const SceneEvaluator& evaluator, const Each& each) : impl_(std::make_unique<const Impl>(evaluator, each)) {}
OnScreen::~OnScreen() = default;

const EvaluatedScene& OnScreen::scene(const Frame& f) { return *f.now.scene; }

std::shared_ptr<const OnScreen::Frame> OnScreen::frame(std::int64_t frame) const {
  auto out = std::make_shared<Frame>(Frame{impl_->seeing.now(frame), {}, {}});
  const SceneEvaluator::Impl& e = impl_->e;
  const EvaluatedScene& scene = *out->now.scene;
  if (e.camera >= 0) out->frame = scene.nodes[std::size_t(e.camera)].world;
  for (const LayerPrep& l : e.layers) {
    const std::array<double, 10> at = e.seen(l.node, kNone, StepScene(const_cast<EvaluatedScene&>(scene)));  // which only reads it
    const std::optional<std::uint32_t> choice = e.choice_of(std::uint32_t(&l - e.layers.data()), scene.nodes[l.node]);
    std::optional<Flat>& flat = out->layers.emplace_back();
    if (!choice || !std::isfinite(at[0] + at[1] + at[2] + at[3] + at[4] + at[5])) continue;
    flat.emplace();
    if (*choice == 0) continue;
    std::copy_n(at.begin(), 6, flat->map.begin());
    if (at[7] != 0 || at[8] != 0 || at[9] != 1) {  // it leans to the picture: it goes as it does at its anchor
      const auto& p = l.entries[*choice - 1].anchor;
      const double w = at[7] * p[0] + at[8] * p[1] + at[9];
      if (!(w > 0)) {
        flat.reset();
        continue;
      }
      const double x = (at[0] * p[0] + at[2] * p[1] + at[4]) / w, y = (at[1] * p[0] + at[3] * p[1] + at[5]) / w;
      const double a = (at[0] - x * at[7]) / w, b = (at[1] - y * at[7]) / w, c = (at[2] - x * at[8]) / w, d = (at[3] - y * at[8]) / w;
      flat->map = {a, b, c, d, x - a * p[0] - c * p[1], y - b * p[0] - d * p[1]};
    }
    if (e.view_group != kWorldFrame) flat->map = after(flat->map, affine2(inverse(scene.nodes[e.view_group].world)));  // from the layout's coordinates
    if (l.entries[*choice - 1].stands != schema::Stands::World) continue;
    flat->ahead = at[6];
    flat->shows = near_fade(at[6], e.frame_distance);
    if (!(flat->shows > 0)) flat.reset();  // at the eye, or behind it
  }
  return out;
}

std::optional<OnScreen::Flat> OnScreen::flat(const Frame& f, std::uint32_t node) const {
  const std::int32_t l = impl_->layer[node];
  return l < 0 ? Flat{} : f.layers[std::size_t(l)];
}

namespace {
/// The ray at (x, y) of the picture, in the world.
std::pair<Vec3, Vec3> ray(const Eye& eye, const Mat4& frame, double x, double y) {
  const double k = eye.flat ? 1 / eye.lens : kFar / eye.lens;
  const Vec3 to = through(frame, {(x - eye.shift[0]) * k, (y - eye.shift[1]) * k, -kFar});
  return {eye.from(to), to};
}
}  // namespace

std::optional<OnScreen::Seen> OnScreen::card_at(const Frame& f, const Mat4& world, double x, double y) const {
  if (impl_->e.camera < 0) return std::nullopt;
  const auto [from, to] = ray(f.now.eye, f.frame, x, y);
  const Mat4 own = inverse(world);
  const Vec3 a = through(own, from), b = through(own, to);
  const double t = a[2] / (a[2] - b[2]);
  if (!(t > 0 && t < 1)) return std::nullopt;
  return Seen{a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]), f.now.eye.sees(between(from, to, t))[2]};
}

bool OnScreen::copied(std::uint32_t node) const { return impl_->e.nodes[node].copied >= 0; }

std::optional<OnScreen::Point> OnScreen::solid_at(const Frame& f, double x, double y) const {
  if (impl_->e.camera < 0 || f.now.walls.empty()) return std::nullopt;
  const Eye& eye = f.now.eye;
  const auto [from, to] = ray(eye, f.frame, x, y);
  const std::optional<Seeing::Hit> hit = impl_->seeing.first(f.now, from, to);
  if (!hit) return std::nullopt;
  return Point{hit->spot.node, hit->spot.at, hit->spot.copied, hit->spot.row, eye.sees(between(from, to, hit->share))[2]};
}

std::optional<OnScreen::Seen> OnScreen::seen(const Frame& f, const Point& p) const {
  return seen(f, impl_->seeing.where(f.now, Spot{p.node, p.at, 0, p.surface, p.row}));
}

std::optional<OnScreen::Seen> OnScreen::seen(const Frame& f, const std::array<double, 3>& world) const {
  if (impl_->e.camera < 0) return std::nullopt;
  const Seen s = f.now.eye.sees(world);
  if (!(s[2] > kNear) || !std::isfinite(s[0] + s[1])) return std::nullopt;
  return s;
}

bool OnScreen::eye_in(const Frame& f, const Bounds& box) const {
  for (std::size_t k = 0; k < 3; ++k)
    if (f.now.eye.at[k] < box.min[k] || f.now.eye.at[k] > box.max[k]) return false;
  return impl_->e.camera >= 0;
}

}  // namespace palladion::eval
