#include "exposure.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "palladion/eval/reads.h"
#include "palladion/eval/world_layers.h"
#include "palladion/render/source/package.h"
#include "palladion/render/view3d/meter.h"

namespace palladion::daemon::jobs::detail {
namespace {

using render::view3d::Metered;

constexpr double kLeastNamed = .0004, kLeastFocus = .01;  // of the frame, for a number
constexpr double kSharp = 2. / 1080;                      // of the frame's height: how wide a point in focus may be
constexpr std::size_t kMostBoxes = 256;                   // one round them all stands for more

struct Pixels {
  const MeterAsk& ask;
  std::vector<Metered> of;
  std::size_t at(std::uint32_t x, std::uint32_t y) const { return std::size_t(y) * ask.width + x; }
};

// Which pixels, of those that `shows` takes, show what stands in a box. With `through`, also those that look through it at
// what is behind: glass, smoke and a flame are not in the distances, which are of what is solid.
template <class Shows>
std::vector<char> in_boxes(const Pixels& p, std::vector<WorldBox> boxes, bool through, Shows shows) {
  const auto& eye = p.ask.eye;
  if (boxes.size() > kMostBoxes) {
    for (const WorldBox& b : boxes)
      for (int a = 0; a < 3; ++a) boxes[0].min[a] = std::min(boxes[0].min[a], b.min[a]), boxes[0].max[a] = std::max(boxes[0].max[a], b.max[a]);
    boxes.resize(1);
  }
  std::vector<char> out(p.of.size());
  for (std::uint32_t y = 0; y < p.ask.height; ++y)
    for (std::uint32_t x = 0; x < p.ask.width; ++x) {
      const double d = p.of[p.at(x, y)].distance;
      if ((!(d > 0) && !through) || !shows(p.of[p.at(x, y)])) continue;
      std::array<double, 3> from{}, way{};
      for (int a = 0; a < 3; ++a) {
        const double aside = (x + .5) * eye.across[a] + (y + .5) * eye.down[a];
        from[a] = eye.origin[a] + (eye.perspective != 0 ? 0 : aside), way[a] = eye.ahead[a] + (eye.perspective != 0 ? aside : 0);
      }
      for (const WorldBox& b : boxes) {
        double in = 0, past = std::numeric_limits<double>::infinity();
        for (int a = 0; a < 3 && in <= past; ++a) {
          if (way[a] == 0) {
            if (from[a] < b.min[a] || from[a] > b.max[a]) past = -1;
            continue;
          }
          const double s = (b.min[a] - from[a]) / way[a], t = (b.max[a] - from[a]) / way[a];
          in = std::max(in, std::min(s, t)), past = std::min(past, std::max(s, t));
        }
        if (in > past) continue;
        // The distances are to 0.3%, and what lies on a floor shares its box's bottom with it.
        if (!(d > 0) || (d >= in * .996 && (through || d <= past * 1.004))) {
          out[p.at(x, y)] = 1;
          break;
        }
      }
    }
  return out;
}

std::vector<char> in_boxes(const Pixels& p, bool through) {
  return in_boxes(p, p.ask.solid, through, [](const Metered&) { return true; });
}

// Takes out of `counts` what shows a thing's own light more than any that falls on it; nothing, where little else is left.
void without_what_shines(const Pixels& p, std::vector<char>& counts, double least) {
  std::vector<char> left = counts;
  for (const MeterAsk::Shining& s : p.ask.shining) {
    const std::vector<char> of = in_boxes(p, {s.box}, s.through, [&](const Metered& m) { return m.light >= .5 * s.light; });
    for (std::size_t i = 0; i < of.size(); ++i) left[i] &= char(!of[i]);
  }
  if (std::ranges::count(left, char(1)) >= std::ptrdiff_t(std::ceil(least * double(left.size())))) counts = std::move(left);
}

std::vector<char> on_frame(const Pixels& p) {
  std::vector<char> out(p.of.size());
  for (const FlatBox& b : p.ask.flat) {
    const auto held = [](double v, std::uint32_t most) { return std::uint32_t(std::clamp(v, 0., double(most))); };
    const std::uint32_t x0 = held(std::floor(b.min[0]), p.ask.width), x1 = held(std::ceil(b.max[0]), p.ask.width);
    for (std::uint32_t y = held(std::floor(b.min[1]), p.ask.height); y < held(std::ceil(b.max[1]), p.ask.height); ++y)
      std::fill_n(out.begin() + std::ptrdiff_t(p.at(x0, y)), x1 - x0, char(1));
  }
  return out;
}

std::vector<char> in_focus(const Pixels& p) {
  std::vector<char> out(p.of.size());
  for (std::size_t i = 0; i < out.size(); ++i)
    if (const double d = p.of[i].distance; d > 0) out[i] = p.ask.lens * std::fabs(1 / d - 1 / p.ask.focus) <= kSharp;
  return out;
}

double share_of(const std::vector<char>& m) { return double(std::ranges::count(m, char(1))) / double(m.size()); }

// The boxes of `named`, and of all below them.
void add_boxes(MeterAsk& ask, std::span<const std::uint32_t> named, const schema::Composition& of, const eval::SceneEvaluator& evaluator,
               const eval::EvaluatedScene& now, const scene::FrameDescription& d) {
  const auto& nodes = *of.nodes();
  std::vector<char> in(nodes.size());
  for (const std::uint32_t n : named) in.at(n) = 1;
  const double wide = d.view->frame_size[0], high = d.view->frame_size[1];
  std::vector<std::int32_t> layer(nodes.size(), -1);  // which of the frame's layers in the world each lies on
  std::vector<std::uint32_t> stands(d.world.size());  // and the node that each layer is
  const auto flat = [](const eval::Mat4& m) { return std::array<double, 6>{m[0], m[1], m[4], m[5], m[12], m[13]}; };
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {  // parents come first
    if (const std::int32_t up = nodes[i]->parent(); up >= 0) in[i] |= in[std::size_t(up)], layer[i] = layer[std::size_t(up)];
    for (std::size_t l = 0; l < d.world.size(); ++l)
      if (const std::uint32_t e = evaluator.entity(i); e && e == d.world[l].entity) layer[i] = std::int32_t(l), stands[l] = i;
    const eval::EvaluatedNode& n = now.nodes[i];
    if (!in[i] || !n.visible || n.geometry.kind == eval::NodeGeometry::Kind::None || n.bounds.empty()) continue;
    // A surface is in the scene whatever it is said to be.
    const bool surface = n.geometry.kind == eval::NodeGeometry::Kind::Mesh || n.geometry.kind == eval::NodeGeometry::Kind::Kernel ||
                         n.geometry.kind == eval::NodeGeometry::Kind::Shape;
    if (surface || n.embedding != schema::Embedding::Screen) {
      WorldBox b;
      for (int a = 0; a < 3; ++a) b.min[a] = n.bounds.min[a] - d.scene3->origin[a], b.max[a] = n.bounds.max[a] - d.scene3->origin[a];
      ask.solid.push_back(b);
      continue;
    }
    // To the frame's units: as it is, or, of what lies on a layer in the world, by how the camera sees that.
    std::array<double, 6> to = flat(n.world);
    if (layer[i] >= 0) {
      const scene::SeenLayer& l = d.world[std::size_t(layer[i])];
      const std::array<double, 6> w = flat(now.nodes[stands[std::size_t(layer[i])]].world);
      const double area = w[0] * w[3] - w[1] * w[2];
      if (area == 0) continue;
      const std::array<double, 6> back{w[3] / area, -w[1] / area, -w[2] / area, w[0] / area, (w[2] * w[5] - w[3] * w[4]) / area,
                                       (w[1] * w[4] - w[0] * w[5]) / area};
      to = eval::after(l.seen[l.seen.size() / 2].transform, eval::after(back, to));
    }
    const double inf = std::numeric_limits<double>::infinity();
    FlatBox b{{inf, inf}, {-inf, -inf}};
    for (const double x : {n.local_bounds.min[0], n.local_bounds.max[0]})
      for (const double y : {n.local_bounds.min[1], n.local_bounds.max[1]}) {
        const double fx = to[0] * x + to[2] * y + to[4], fy = to[1] * x + to[3] * y + to[5];
        const std::array<double, 2> px{(fx / wide + .5) * ask.width, (.5 - fy / high) * ask.height};
        for (int a = 0; a < 2; ++a) b.min[a] = std::min(b.min[a], px[a]), b.max[a] = std::max(b.max[a], px[a]);
      }
    ask.flat.push_back(b);
  }
}

// What shines by itself: a surface with an emission, and a glow round a place, as a lamp or a flame has. A beam (a Cone, a Shaft)
// is light that things are seen in: it counts with them.
void add_shining(MeterAsk& ask, const schema::Composition& of, const eval::EvaluatedScene& now, const scene::FrameDescription& d) {
  using P = schema::PropertyId;
  const double exposure = 1 / (1.2 * std::exp2(double(d.view->exposure_ev100)));  // what makes light of a radiance (view3d prepare.cpp)
  for (std::uint32_t i = 0; i < of.nodes()->size(); ++i) {
    const eval::EvaluatedNode& n = now.nodes[i];
    const auto* air = of.nodes()->Get(i)->kind_as_Density();
    const bool beam = air && (air->kind() == schema::DensityKind::Cone || air->kind() == schema::DensityKind::Shaft);
    if (!n.visible || beam || (air ? air->covers() : of.nodes()->Get(i)->kind_type() != schema::NodeKind::Surface || n.bounds.empty())) continue;
    const auto& c = n[air ? P::LightColor : P::Emission];
    const double light = (.2126 * c[0] + .7152 * c[1] + .0722 * c[2]) * exposure * (air ? n[P::Strength][0] * n.opacity : 1);
    if (!(light > 0)) continue;
    MeterAsk::Shining s{{}, light, air || n.opacity < 1};
    for (int a = 0; a < 3; ++a) {
      double low = n.bounds.min[a], high = n.bounds.max[a];
      if (air) {  // its shape is that of its own space: a ball round the middle
        const double wide = std::abs(n.world[std::size_t(a)]) + std::abs(n.world[4 + std::size_t(a)]) + std::abs(n.world[8 + std::size_t(a)]);
        low = n.world[12 + std::size_t(a)] - wide, high = n.world[12 + std::size_t(a)] + wide;
      }
      s.box.min[a] = low - d.scene3->origin[a], s.box.max[a] = high - d.scene3->origin[a];
    }
    ask.shining.push_back(s);
  }
}

}  // namespace

void see_by(MeterAsk& ask, std::span<const std::uint32_t> named, const schema::Composition& of, const eval::SceneEvaluator& evaluator,
            const eval::EvaluatedScene& now, const scene::FrameDescription& d) {
  using P = schema::PropertyId;
  ask.has_3d = render::source::has_3d(d), ask.named = !named.empty();
  if (ask.named) add_boxes(ask, named, of, evaluator, now, d);
  if (!ask.has_3d) {
    const auto sharp = [&](const scene::SeenLayer& l) { return l.blur <= kSharp * d.view->frame_size[1]; };
    if (ask.named || std::ranges::all_of(d.world, sharp)) return;
    std::vector<std::uint32_t> in;
    for (std::uint32_t i = 0; i < of.nodes()->size(); ++i)
      for (const std::uint32_t e = evaluator.entity(i); const scene::SeenLayer& l : d.world)
        if (e && e == l.entity && sharp(l)) in.push_back(i);
    return add_boxes(ask, in, of, evaluator, now, d);
  }
  if (!ask.named) add_shining(ask, of, now, d);
  const scene::CameraStep& step = d.view->steps[0];
  ask.eye = render::view3d::surface_camera(step, ask.width, ask.height);
  const std::int32_t camera = eval::scene_camera(of);
  if (camera < 0 || step.projection != schema::Projection::Perspective) return;
  const eval::EvaluatedNode& lens = now.nodes[std::size_t(camera)];
  ask.focus = std::max(lens[P::FocusDistance][0], lens[P::NearClip][0]);
  if (const double open = lens[P::Aperture][0]; open > 0 && ask.focus > 0 && std::isfinite(open) && std::isfinite(ask.focus))
    ask.lens = open / (2 * std::tan(double(step.vertical_fov) / 2));
}

// Of a grey under each look, as shaders/loop/meter.slang's light is (the looks' own curves; spikes/c4-camera/film.py, shown()).
Ends ends_of(std::string_view shown) {
  if (shown == "film 2") return {7.54, .0044};
  if (shown == "AgX") return {9.99, .0032};
  if (shown == "Khronos PBR Neutral") return {3.08, .0111};
  return {1, .00077};
}

Metering meter(const MeterAsk& ask, const Ends& ends) {
  Metering out;
  Pixels p{ask, std::vector<Metered>(std::size_t(ask.width) * ask.height)};
  for (std::size_t i = 0; i < p.of.size(); ++i) p.of[i] = render::view3d::unpack(ask.numbers.data() + 4 * i);
  const auto none = [&](Metering::None why) {
    out.none = why;
    return out;
  };

  std::vector<char> counts;
  if (ask.named) {
    out.of = Metering::Of::Named;
    if (ask.has_3d && ask.solid.empty() && !ask.flat.empty()) return none(Metering::None::Flat);
    counts = ask.has_3d ? in_boxes(p, false) : on_frame(p);
    if (ask.has_3d && share_of(counts) < kLeastNamed) counts = in_boxes(p, true);
    if ((out.share = share_of(counts)) < kLeastNamed) return none(Metering::None::Hidden);
  } else {
    if (ask.has_3d && ask.lens > 0) {
      out.of = Metering::Of::Focus;
      counts = in_focus(p);
      without_what_shines(p, counts, kLeastFocus);
    }
    if (!ask.has_3d && !ask.flat.empty()) {
      out.of = Metering::Of::Focus;
      counts = on_frame(p);
    }
    if (counts.empty() || share_of(counts) < kLeastFocus) {
      out.of = Metering::Of::Middle;
      counts.assign(p.of.size(), 1);
      // Where nothing stands there is no light to expose for, and a drawing over the frame has none.
      for (std::size_t i = 0; ask.has_3d && i < p.of.size(); ++i) counts[i] = p.of[i].distance > 0;
      without_what_shines(p, counts, kLeastFocus);
    }
    if ((out.share = share_of(counts)) < kLeastNamed) return none(Metering::None::Empty);
  }

  std::uint32_t x0 = 0, y0 = 0, x1 = ask.width, y1 = ask.height;
  if (out.of == Metering::Of::Named) {
    x0 = ask.width, y0 = ask.height, x1 = y1 = 0;
    for (std::uint32_t y = 0; y < ask.height; ++y)
      for (std::uint32_t x = 0; x < ask.width; ++x)
        if (counts[p.at(x, y)]) x0 = std::min(x0, x), x1 = std::max(x1, x + 1), y0 = std::min(y0, y), y1 = std::max(y1, y + 1);
  }
  double sum = 0, weights = 0;
  std::vector<float> away;
  for (std::uint32_t y = y0; y < y1; ++y)
    for (std::uint32_t x = x0; x < x1; ++x) {
      const std::size_t i = p.at(x, y);
      if (!counts[i]) continue;
      const double u = (2 * (x + .5) - x0 - x1) / (x1 - x0), v = (2 * (y + .5) - y0 - y1) / (y1 - y0);
      const double w = std::exp(-2 * (u * u + v * v));
      sum += w * std::cbrt(double(p.of[i].light)), weights += w;
      if (p.of[i].distance > 0) away.push_back(p.of[i].distance);
    }
  if (away.size() > 1) {
    const auto at = [&](double share) {
      const auto n = away.begin() + std::ptrdiff_t(share * double(away.size() - 1));
      std::nth_element(away.begin(), n, away.end());
      return double(*n);
    };
    out.nearest = at(.05), out.farthest = at(.95);
  }
  out.light = std::pow(sum / weights, 3);
  if (!(out.light > 1e-4)) return none(Metering::None::Dark);
  out.stops = std::round(10 * std::log2(kMiddleGrey / out.light)) / 10 + 0.;  // no -0
  const double gain = std::exp2(out.stops);
  for (const Metered& m : p.of) out.above += m.light * gain > ends.white * 1.01, out.below += m.light * gain < ends.black;
  out.above /= double(p.of.size()), out.below /= double(p.of.size());
  return out;
}

}  // namespace palladion::daemon::jobs::detail
