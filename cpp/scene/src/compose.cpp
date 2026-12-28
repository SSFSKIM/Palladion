#include "palladion/scene/compose.h"

#include <algorithm>
#include <cmath>
#include <ranges>
#include <span>
#include <utility>

#include "palladion/eval/scene.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/planes.h"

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

namespace {

/// Layers in the world as the draws of one overlay, added from back to front.
class Flat {
 public:
  /// `entity`: whose its draws are said to be, 0 for their own.
  void add(std::span<const Draw2* const> draws, const std::vector<DrawGroup>& groups, const Affine2d& map, double scale, std::uint32_t entity = 0) {
    add(groups, std::uint32_t(laid_->size()));
    for (const Draw2* c : draws) {
      Draw2& out = laid_->emplace_back(*c);
      const Affine2& t = c->transform;
      const Affine2d m = composed_affine(map, {t[0], t[1], t[2], t[3], t[4], t[5]});
      for (std::size_t k = 0; k < 6; ++k) out.transform[k] = static_cast<float>(m[k]);
      if (out.stroke) out.stroke->width = static_cast<float>(scale * c->stroke->width);
      if (entity) out.entity = entity;
    }
  }
  /// `d` with them for its layers in the world: under the overlay's own draws, or `alone`. The last call.
  std::shared_ptr<const FrameDescription> in(FrameDescription d, bool alone = false) {
    const std::shared_ptr<const OverlayStep> over = d.overlay.at(0);
    std::vector<const Draw2*> order;
    for (const Draw2& c : *laid_) order.push_back(&c);
    if (!alone) {
      add(over->groups, std::uint32_t(order.size()));
      order.insert(order.end(), over->draws.begin(), over->draws.end());
    }
    std::vector<std::shared_ptr<const void>> blocks{std::move(laid_), over};  // the step holds its own
    d.world.clear();
    d.overlay = {make_overlay_step(std::move(order), std::move(blocks), over->header)};
    d.keeps_none = false;  // a layer's own content may be a kept picture
    if (!groups_.empty()) d.overlay[0] = with_groups(std::move(d.overlay[0]), std::move(groups_));
    if (needs_base(d)) d.overlay[0] = with_base(std::move(d.overlay[0]), d.view->background);
    seal(d);
    return std::make_shared<const FrameDescription>(std::move(d));
  }

 private:
  void add(const std::vector<DrawGroup>& of, std::uint32_t first) {
    for (DrawGroup g : of) {
      g.first += first, g.last += first;
      if (g.mask != MaskKind::None) g.mask_first += first;
      groups_.push_back(g);
    }
  }
  std::shared_ptr<std::vector<Draw2>> laid_ = std::make_shared<std::vector<Draw2>>();
  std::vector<DrawGroup> groups_;
};

/// The frame's layers in the world where they are seen at one place of the picture, in the middle of the shutter.
struct LayersAt {
  struct Layer {
    std::vector<const Draw2*> draws;
    const std::vector<DrawGroup>* groups = nullptr;
    Affine2d map{};
    double scale = 0;
    bool there = true;  // not of a plane that isn't seen there
  };
  std::vector<Layer> layers;
  std::vector<LayerShare> shares;
  std::vector<std::uint32_t> order;  // from back to front

  LayersAt(const FrameDescription& d, const std::array<double, 2>& at) {
    for (const SeenLayer& l : d.world) {
      shares.push_back({.blend = l.blend, .nearness = 1 / double(l.z), .rank = l.rank, .stands = l.ground});
      Layer& out = layers.emplace_back();
      if (l.leans) {
        for (const Card& c : d.scene3->cards)
          if (c.layer && !c.layer->ground && c.layer->rank == l.rank) lay(out, c, d, at);
        continue;
      }
      const OverlayHeader& seen = l.seen[l.seen.size() / 2];
      out.draws.assign(l.content->draws.begin(), l.content->draws.end()), out.groups = &l.content->groups;
      out.map = seen.transform, out.scale = seen.stroke_scale;
    }
    if (d.scene3)
      for (const Card& c : d.scene3->cards)
        if (c.layer && c.layer->ground) {
          shares.push_back({.blend = c.layer->blend, .rank = c.layer->rank, .plane = c.layer->ground});
          shares.back().nearness = lay(layers.emplace_back(), c, d, at);
        }
    order = order_along(shares);
  }
  bool behind_its_ground(std::size_t in_order) const {
    const std::uint32_t ground = shares[order[in_order]].stands;
    return ground && std::ranges::any_of(order.begin() + std::ptrdiff_t(in_order), order.end(), [&](std::uint32_t k) { return shares[k].plane == ground && layers[k].there; });
  }

 private:
  /// The card's drawing about the place of it that is seen at `at`. Gives 1 over its distance there.
  static double lay(Layer& out, const Card& c, const FrameDescription& d, const std::array<double, 2>& at) {
    for (const Draw2& draw : c.content->draws) out.draws.push_back(&draw);
    out.groups = &c.content->groups;
    const auto seen = plane_seen(c, *d.view, d.view->steps.size() / 2);
    out.there = false;
    if (!seen) return 0;
    const Map3& m = seen->from_picture;
    const auto [x, y] = at;
    const double near = seen->nearness.at(x, y), third = m[6] * x + m[7] * y + m[8];
    if (!(third > 0) || !(near_share(*c.layer, near) > 0)) return near;
    const double u = (m[0] * x + m[1] * y + m[2]) / third, v = (m[3] * x + m[4] * y + m[5]) / third;
    // How the place moves over the drawing with that of the picture, and by the least of it how large the drawing is seen.
    const double a = (m[0] - u * m[6]) / third, b = (m[3] - v * m[6]) / third, e = (m[1] - u * m[7]) / third, f = (m[4] - v * m[7]) / third;
    const double sum = a * a + b * b + e * e + f * f, area = std::fabs(a * f - b * e);
    const double most = std::sqrt((sum + std::sqrt(std::max(0., sum * sum - 4 * area * area))) / 2);
    out.scale = most / area;
    if (!(out.scale > 0) || !std::isfinite(out.scale)) return near;
    out.there = true;
    out.map = {out.scale, 0, 0, out.scale, x - out.scale * u, y - out.scale * v};
    return near;
  }
};

/// `d` without its solids and what they are seen by, as every frame that has none holds it.
FrameDescription without_solids(const FrameDescription& d) {
  FrameDescription out = d;
  auto none = std::make_shared<Scene3>();
  none->hash = scene3_hash(*none);
  auto view = std::make_shared<View>();
  view->background = d.view->background, view->frame_size = d.view->frame_size, view->middle = d.view->middle;
  CameraStep step;
  step.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  view->steps = {step};
  view->hash = view_hash(*view);
  out.scene3 = std::move(none), out.view = std::move(view), out.around = nullptr;
  return out;
}

}  // namespace

std::shared_ptr<const FrameDescription> laid_flat(std::shared_ptr<const FrameDescription> d) {
  if (!d || d->world.empty()) return d;
  Flat flat;
  for (const SeenLayer& l : d->world) {
    const OverlayHeader& seen = l.seen[l.seen.size() / 2];
    flat.add(l.content->draws, l.content->groups, seen.transform, seen.stroke_scale);
  }
  return flat.in(*d);
}

std::shared_ptr<const FrameDescription> standing_at(const FrameDescription& d, const std::array<double, 2>& at) {
  const LayersAt all(d, at);
  const auto places = std::views::iota(std::size_t{0}, all.order.size());
  if (std::ranges::none_of(places, [&](std::size_t j) { return all.behind_its_ground(j); })) return nullptr;
  Flat flat;
  for (const std::uint32_t k : all.order) {
    const LayerShare& l = all.shares[k];
    const LayersAt::Layer& of = all.layers[k];
    // What only adds light hides nothing, nor does it take its ground away.
    if (of.there && l.stands && l.blend != schema::BlendMode::Plus && std::ranges::any_of(all.shares, [&](const LayerShare& g) { return g.plane == l.stands; }))
      flat.add(of.draws, *of.groups, of.map, of.scale, k + 1);
  }
  return flat.in(without_solids(d), true);
}

std::shared_ptr<const FrameDescription> laid_flat_at(const FrameDescription& d, const std::array<double, 2>& at, std::uint32_t stands) {
  const LayersAt all(d, at);
  const std::uint32_t without = stands ? all.shares.at(stands - 1).stands : 0;
  Flat flat;
  for (const std::uint32_t k : all.order) {
    const LayersAt::Layer& of = all.layers[k];
    if (of.there && !(without && all.shares[k].plane == without)) flat.add(of.draws, *of.groups, of.map, of.scale);
  }
  return flat.in(without_solids(d));
}

namespace {

bool shaded(const Scene3::Placed& p) { return p.run->shaded; }

/// Each surface that wears a shader, and each body and cut face that is made of one inside, gets its one material instead.
void make_plain(Scene3& scene) {
  for (Scene3::Placed& p : scene.runs)
    if (shaded(p)) {
      BlockArray<Draw3> plain = p.run->draws;
      for (Draw3& draw : plain) {
        if (!draw.shader && !draw.cut_shader) continue;
        draw.shader = draw.cut_shader = nullptr, draw.inside_of.reset(), draw.skin = {};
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
