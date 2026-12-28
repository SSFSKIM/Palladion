#include "palladion/scene/compose.h"

#include <cmath>

#include <utility>

#include "palladion/eval/scene.h"
#include "palladion/scene/hashes.h"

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

std::shared_ptr<const FrameDescription> laid_flat(std::shared_ptr<const FrameDescription> d) {
  if (!d || d->world.empty()) return d;
  auto laid = std::make_shared<std::vector<Draw2>>();
  std::vector<DrawGroup> groups;
  const auto add = [&](const std::vector<DrawGroup>& of, std::uint32_t first) {
    for (DrawGroup g : of) {
      g.first += first, g.last += first;
      if (g.mask != MaskKind::None) g.mask_first += first;
      groups.push_back(g);
    }
  };
  for (const SeenLayer& l : d->world) {
    const OverlayHeader& seen = l.seen[l.seen.size() / 2];
    add(l.content->groups, std::uint32_t(laid->size()));
    for (const Draw2* c : l.content->draws) {
      Draw2& out = laid->emplace_back(*c);
      const Affine2& t = c->transform;
      const Affine2d m = composed_affine(seen.transform, {t[0], t[1], t[2], t[3], t[4], t[5]});
      for (std::size_t k = 0; k < 6; ++k) out.transform[k] = static_cast<float>(m[k]);
      if (out.stroke) out.stroke->width = static_cast<float>(seen.stroke_scale * c->stroke->width);
    }
  }
  std::vector<const Draw2*> order;
  for (const Draw2& c : *laid) order.push_back(&c);
  const OverlayStep& over = *d->overlay.at(0);
  add(over.groups, std::uint32_t(order.size()));
  order.insert(order.end(), over.draws.begin(), over.draws.end());
  std::vector<std::shared_ptr<const void>> blocks{std::move(laid), d->overlay[0]};  // the step holds its own
  auto out = std::make_shared<FrameDescription>(*d);
  out->world.clear();
  out->overlay = {make_overlay_step(std::move(order), std::move(blocks), over.header)};
  out->keeps_none = false;  // a layer's own content may be a kept picture
  if (!groups.empty()) out->overlay[0] = with_groups(std::move(out->overlay[0]), std::move(groups));
  if (needs_base(*out)) out->overlay[0] = with_base(std::move(out->overlay[0]), out->view->background);
  seal(*out);
  return out;
}

namespace {

bool shaded(const Scene3::Placed& p) { return p.run->shaded; }

/// Each surface that wears a shader, and each body and cut face that is made of one inside, gets one material instead: what stands for
/// it, or its own.
void make_plain(Scene3& scene) {
  for (Scene3::Placed& p : scene.runs)
    if (shaded(p)) {
      BlockArray<Draw3> plain = p.run->draws;
      for (Draw3& draw : plain) {
        if (!draw.shader && !draw.cut_shader) continue;
        draw.shader = draw.cut_shader = nullptr, draw.inside_of.reset(), draw.skin = {};
        if (const auto as = std::exchange(draw.stands, std::nullopt)) {
          std::copy_n(as->color.begin(), 3, draw.material.base_color.begin());
          draw.material.metalness = as->metalness, draw.material.roughness = as->roughness, draw.material.emission = as->light;
        }
        if (!draw.copied || draw.copied->params.empty()) continue;
        auto copied = std::make_shared<Copied>(*draw.copied);
        copied->params.clear();
        draw.copied = std::move(copied);
      }
      p.run = make_run3(std::move(plain));
    }
}

}  // namespace

std::shared_ptr<const FrameDescription> without_materials(std::shared_ptr<const FrameDescription> d) {
  if (!d || !d->scene3 || std::ranges::none_of(d->scene3->runs, shaded)) return d;
  auto out = std::make_shared<FrameDescription>(*d);
  auto plain = std::make_shared<Scene3>(*d->scene3);
  make_plain(*plain);
  plain->hash = scene3_hash(*plain);
  out->scene3 = std::move(plain);
  seal(*out);
  return out;
}

std::shared_ptr<const FrameDescription> without_light(std::shared_ptr<const FrameDescription> d) {
  if (!d || (!d->around && !(d->scene3 && (lit(*d->scene3) || std::ranges::any_of(d->scene3->runs, shaded))))) return d;
  auto out = std::make_shared<FrameDescription>(*d);
  out->around = nullptr;
  auto dark = std::make_shared<Scene3>(*d->scene3);  // its draws' runs are shared
  dark->lamps.clear();
  dark->sky = {}, dark->fill = {};
  make_plain(*dark);
  dark->hash = scene3_hash(*dark);
  out->scene3 = std::move(dark);
  seal(*out);
  return out;
}

}  // namespace palladion::scene
