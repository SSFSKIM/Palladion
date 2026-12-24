#include "palladion/scene/planes.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace palladion::scene {

namespace {

double lens_of(const View& view, const CameraStep& eye) { return double(view.frame_size[1]) / 2 / std::tan(double(eye.vertical_fov) / 2); }

/// Row `r` of the view's matrix by column `c` of the card's.
double seen(const Mat4& view, const Mat4& plane, std::size_t r, std::size_t c) {
  double sum = 0;
  for (std::size_t k = 0; k < 4; ++k) sum += double(view[4 * k + r]) * double(plane[4 * c + k]);
  return sum;
}

}  // namespace

LayerLens layer_lens(const View& view) {
  const auto& steps = view.steps;
  const CameraStep &a = steps[(steps.size() - 1) / 2], &b = steps[steps.size() / 2];  // the two about the middle
  LayerLens out;
  out.widest = 0.16 * double(view.frame_size[1]);
  if (!(a.aperture > 0)) return out;
  out.spread = double(a.aperture) * (lens_of(view, a) + lens_of(view, b)) / 4;
  out.focus = a.focus > 0 ? 1 / double(a.focus) : HUGE_VAL;
  return out;
}

std::optional<PlaneSeen> plane_seen(const Card& card, const View& view, std::size_t step) {
  const Mat4& plane = card.plane[std::min(step, card.plane.size() - 1)];
  const CameraStep& eye = view.steps[std::min(step, view.steps.size() - 1)];
  const double lens = lens_of(view, eye), height = view.frame_size[1];
  PlaneSeen out;
  Map3& m = out.to_picture;
  std::array<double, 3> third{};  // of the content's own map
  constexpr std::size_t kColumn[3] = {0, 1, 3};
  for (std::size_t c = 0; c < 3; ++c) {
    const double z = -seen(eye.view_from_world, plane, 2, kColumn[c]);
    m[c] = lens * seen(eye.view_from_world, plane, 0, kColumn[c]) + double(eye.shift[0]) * height * z;
    m[3 + c] = lens * seen(eye.view_from_world, plane, 1, kColumn[c]) + double(eye.shift[1]) * height * z;
    m[6 + c] = z;
    third[c] = plane[4 * kColumn[c] + 3];
  }
  const auto minor = [&](std::size_t r0, std::size_t c0, std::size_t r1, std::size_t c1) { return m[3 * r0 + c0] * m[3 * r1 + c1] - m[3 * r0 + c1] * m[3 * r1 + c0]; };
  const Map3 back = {minor(1, 1, 2, 2), -minor(0, 1, 2, 2), minor(0, 1, 1, 2), -minor(1, 0, 2, 2), minor(0, 0, 2, 2), -minor(0, 0, 1, 2),
                     minor(1, 0, 2, 1), -minor(0, 0, 2, 1), minor(0, 0, 1, 1)};
  const double area = m[0] * back[0] + m[1] * back[3] + m[2] * back[6];
  double size = 1;
  for (std::size_t c = 0; c < 3; ++c) size *= std::hypot(m[c], m[3 + c], m[6 + c]);
  if (!(std::fabs(area) > 1e-9 * size) || !std::isfinite(area)) return std::nullopt;
  for (std::size_t k = 0; k < 9; ++k) out.from_picture[k] = back[k] / area;
  const auto of = [&](std::size_t c) { return third[0] * out.from_picture[c] + third[1] * out.from_picture[3 + c] + third[2] * out.from_picture[6 + c]; };
  out.nearness = {of(0), of(1), of(2)};
  const LayerLens open = layer_lens(view);
  if (!(open.spread > 0)) return out;
  if (!std::isfinite(open.focus)) return out.blur = {0, 0, HUGE_VAL}, out;
  double by = open.spread;
  if (const double grows = by * std::hypot(out.nearness.x, out.nearness.y); grows > 0.9) by *= 0.9 / grows;
  out.blur = {-by * out.nearness.x, -by * out.nearness.y, by * (open.focus - out.nearness.one)};
  return out;
}

double near_share(const CardLayer& layer, double nearness) {
  if (!(nearness > 0)) return 0;
  return std::clamp((1 / nearness - double(layer.nearest)) / double(layer.nearest), 0., 1.);
}

std::array<double, 2> place_behind(const PlaneSeen& plane, const LayerLens& lens, const std::array<double, 2>& from, const std::array<double, 2>& at) {
  // The radius of the place sought: by its own linear function, `from` times itself nearer than `at`.
  const double own = plane.blur.at(at[0], at[1]) / (1 + from[0] * plane.blur.x + from[1] * plane.blur.y);
  const double radius = std::clamp(own, -lens.widest, lens.widest);
  return {at[0] - from[0] * radius, at[1] - from[1] * radius};
}

std::vector<std::uint32_t> order_along(std::span<const LayerShare> layers) {
  const auto place = [&](std::uint32_t k) { return layers[k].plane ? layers[k].plane : layers[k].rank; };
  // Below 0: a is farther than b.
  const auto nearer = [&](std::uint32_t a, std::uint32_t b) {
    const double x = layers[a].nearness, y = layers[b].nearness;
    if (std::fabs(x - y) > 1e-9 * std::max(std::fabs(x), std::fabs(y))) return x < y ? -1 : 1;
    return place(a) < place(b) ? -1 : 1;
  };
  std::vector<std::uint32_t> upright;
  struct Plane {
    std::vector<std::uint32_t> layers;  // the ground, where it shows, and what lies on it in paint order
    std::size_t before = 0;             // of the upright ones
  };
  std::vector<Plane> planes;
  for (std::uint32_t k = 0; k < layers.size(); ++k) {
    if (!layers[k].plane) {
      upright.push_back(k);
      continue;
    }
    auto at = std::ranges::find_if(planes, [&](const Plane& p) { return layers[p.layers[0]].plane == layers[k].plane; });
    if (at == planes.end()) at = planes.insert(planes.end(), Plane{});
    at->layers.push_back(k);
  }
  for (Plane& p : planes) {
    std::ranges::sort(p.layers, {}, [&](std::uint32_t k) { return std::pair(layers[k].rank != layers[k].plane, layers[k].rank); });
    while (p.before < upright.size() && nearer(upright[p.before], p.layers[0]) < 0) ++p.before;
  }
  // Those that go to one place among the upright ones: by insertion, since what counts as one distance is no order.
  for (std::size_t k = 1; k < planes.size(); ++k)
    for (std::size_t j = k; j > 0; --j) {
      const Plane &a = planes[j - 1], &b = planes[j];
      if (a.before < b.before || (a.before == b.before && nearer(a.layers[0], b.layers[0]) < 0)) break;
      std::swap(planes[j - 1], planes[j]);
    }
  std::vector<std::uint32_t> out;
  std::size_t next = 0;
  for (std::size_t u = 0; u <= upright.size(); ++u) {
    for (; next < planes.size() && planes[next].before == u; ++next) out.insert(out.end(), planes[next].layers.begin(), planes[next].layers.end());
    if (u < upright.size()) out.push_back(upright[u]);
  }
  return out;
}

Laid lay_down(std::span<const LayerShare> layers, std::span<const std::uint32_t> order) {
  const auto on_shown_ground = [&](std::uint32_t k) {
    return layers[k].stands && std::ranges::any_of(order, [&](std::uint32_t g) { return layers[g].plane == layers[k].stands; });
  };
  Laid out;
  for (std::size_t j = order.size(); j-- > 0;) {
    const LayerShare& l = layers[order[j]];
    if (!on_shown_ground(order[j])) {
      for (std::size_t c = 0; c < 3; ++c) {
        if (l.blend != schema::BlendMode::Multiply) out.light[c] += out.left[c] * l.light[c];
        if (l.blend != schema::BlendMode::Plus) out.left[c] *= 1 - l.alpha + (l.blend == schema::BlendMode::Multiply ? l.light[c] : 0);
      }
      continue;
    }
    // The nearest that stands on something: with it, without its ground; and without it.
    std::vector<std::uint32_t> before, rest;
    for (std::size_t i = 0; i < order.size(); ++i) {
      if (i > j && layers[order[i]].plane != l.stands) before.push_back(order[i]);
      if (i != j) rest.push_back(order[i]);
    }
    const double alpha = l.blend == schema::BlendMode::Plus ? 0 : l.alpha;
    const Laid with = lay_down(layers, before), without = lay_down(layers, rest);
    for (std::size_t c = 0; c < 3; ++c) {
      out.light[c] = alpha * with.light[c] + with.left[c] * l.light[c] + (1 - alpha) * without.light[c];
      out.left[c] = (1 - alpha) * without.left[c];
    }
    return out;
  }
  return out;
}

}  // namespace palladion::scene
