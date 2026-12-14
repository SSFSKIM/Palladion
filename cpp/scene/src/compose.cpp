#include "palladion/scene/compose.h"

#include <cmath>

#include "palladion/eval/scene.h"

namespace palladion::scene {

Affine2d composed_affine(const Affine2d& h, const Affine2d& p) {
  return {h[0] * p[0] + h[2] * p[1],         h[1] * p[0] + h[3] * p[1],
          h[0] * p[2] + h[2] * p[3],         h[1] * p[2] + h[3] * p[3],
          h[0] * p[4] + h[2] * p[5] + h[4], h[1] * p[4] + h[3] * p[5] + h[5]};
}

Affine2 composed_transform(const Draw2& d, const std::optional<OverlayHeader>& header) {
  if (d.place != Place::InView || !header) return d.transform;
  const Affine2d m = composed_affine(header->transform, d.placement);
  Affine2 out;
  for (std::size_t k = 0; k < 6; ++k) out[k] = static_cast<float>(m[k]);
  return out;
}

double composed_width_d(const Draw2& d, const std::optional<OverlayHeader>& header) {
  if (!d.stroke) return 0;
  if (d.place != Place::InView || !header) return d.stroke->width;
  return header->stroke_scale * d.width_in_view;
}

float composed_width(const Draw2& d, const std::optional<OverlayHeader>& header) {
  return static_cast<float>(composed_width_d(d, header));
}

bool composed_shows(const Draw2& d, const std::optional<OverlayHeader>& header) {
  if (!d.stroke || d.place != Place::InView) return true;
  return eval::stroke_shows(composed_width_d(d, header), 1.0);
}

Affine2 scene_units_map(const Draw2& d) {
  switch (d.place) {
    case Place::InView: {
      Affine2 out;
      for (std::size_t k = 0; k < 6; ++k) out[k] = static_cast<float>(d.placement[k]);
      return out;
    }
    case Place::Own:
      return d.scene_map ? *d.scene_map : d.transform;
    case Place::Direct:
      break;
  }
  return d.transform;
}

Anchored anchored(const Affine2d& m, const Vec2& a) {
  Anchored out;
  for (std::size_t k = 0; k < 4; ++k) out.linear[k] = static_cast<float>(m[k]);
  const double x = a[0], y = a[1];
  out.b = {m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]};
  return out;
}

std::optional<Draw2> composed_draw(const Draw2& d, const std::optional<OverlayHeader>& header) {
  if (d.place != Place::InView) return d;
  if (!composed_shows(d, header)) return std::nullopt;
  Draw2 out = d;
  out.place = Place::Own;
  out.transform = composed_transform(d, header);
  out.scene_map = scene_units_map(d);
  out.placement = {};
  if (out.stroke) out.stroke->width = composed_width(d, header);
  out.width_in_view = 0;
  return out;
}

}  // namespace palladion::scene
