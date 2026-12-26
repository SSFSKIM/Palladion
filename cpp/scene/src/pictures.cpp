#include "palladion/scene/pictures.h"

#include "palladion/scene/rest.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "palladion/scene/hashes.h"

namespace palladion::scene {
namespace {

/// What of a draw can be seen in its content's picture.
enum class Seen : std::uint8_t { Shown, Alpha, Colour };  // Alpha: a clip's, or in a mask by alpha. Colour: in one by luminance

std::vector<Seen> seen_of(const PictureContent& c) {
  std::vector<Seen> seen(c.draws.size(), Seen::Shown);
  for (const DrawGroup& g : c.groups) {
    if (g.clipped && seen[g.first] == Seen::Shown) seen[g.first] = Seen::Alpha;
    if (g.mask == MaskKind::None) continue;
    // Whatever a mask by alpha holds only its alpha counts there; inside one by luminance, all of it does.
    for (std::size_t i = g.mask_first; i < g.last; ++i)
      if (seen[i] == Seen::Shown) seen[i] = g.mask == MaskKind::Luminance ? Seen::Colour : Seen::Alpha;
  }
  return seen;
}

/// The one colour of all that shows, if there is one and it stays what it is (a blend that is not Normal mixes even
/// equal colours into another).
std::optional<Vec3> one_colour(const PictureContent& c, const std::vector<Seen>& seen) {
  std::optional<Vec3> one;
  for (std::size_t i = 0; i < c.draws.size(); ++i) {
    const Draw2& d = c.draws[i];
    if (seen[i] != Seen::Shown) continue;
    if (d.blend != schema::BlendMode::Normal) return std::nullopt;
    if (d.color[3] == 0 || d.opacity == 0) continue;
    if (d.brightness != 1) return std::nullopt;  // what it shows is no colour of its own
    if ((d.paint != PaintKind::Solid && !(d.picture && d.picture->tinted)) || (d.edge && d.edge->stops)) return std::nullopt;
    const Vec3 colour{d.color[0], d.color[1], d.color[2]};
    if (one && *one != colour) return std::nullopt;
    one = colour;
  }
  for (const DrawGroup& g : c.groups)
    if (g.blend != schema::BlendMode::Normal) return std::nullopt;
  return one ? one : std::optional(Vec3{});
}

/// Whether a gradient gives every place a colour: one between two circles neither of which holds the other leaves out what
/// lies beside them.
bool fills(const Draw2& d) {
  const Gradient& g = *d.gradient;
  return d.paint != PaintKind::Radial || std::hypot(g.to[0] - g.from[0], g.to[1] - g.from[1]) < std::fabs(g.to_radius - g.from_radius);
}

/// Whether a paint is as opaque as its draw's own colour says, wherever it is: then for its alpha it is one colour, and
/// neither light nor what it lies on is worked out for each place of it. Light over what is opaque leaves it so. (A form or a
/// net that has shrunk to nothing under a shape that hasn't paints nothing, and counts as there all the same.)
bool all_there(const Draw2& d) {
  if (d.form) return d.form->surface ? d.form->surface->color[3] == 1 && all_there(surface_draw(*d.form->surface, {})) : d.form->base[3] == 1;
  if (d.gradient) return fills(d) && std::ranges::all_of(d.gradient->stops->stops, [](const GradientStop& s) { return s.color[3] == 1; });
  return d.paint == PaintKind::Solid;
}

/// What a form's lights lie on in its place, where they leave its alpha as it is: its light says nothing then for its alpha.
/// A light in colours of its own over what is clear counts there itself. An edge keeps the net that it is read on, and a field
/// at rest its light: under one it is read by how the net leans from corner to corner, and without by each triangle's own lean.
bool unlit(Draw2& d) {
  if (!d.form || !d.form->surface || (d.edge && d.rest && !d.form->surface->at_rest) || (d.form->surface->field && d.form->surface->at_rest)) return false;
  if (!std::ranges::all_of(d.form->lights, [](const FormLight& l) { return l.add || l.on_base; })) return false;
  const std::shared_ptr<const FormSurface> under = d.form->surface;
  d.paint = under->paint, d.color[3] *= under->color[3], d.gradient = under->gradient, d.picture = under->picture, d.field = under->field, d.shader = under->shader, d.form = nullptr;
  if (!under->at_rest) d.rest = nullptr;
  return true;
}

/// The content for its alpha alone. No blend mode reads a colour for it.
std::shared_ptr<const PictureContent> black(const std::shared_ptr<const PictureContent>& c, const std::vector<Seen>& seen) {
  std::vector<Draw2> draws = c->draws;
  bool same = true;
  for (std::size_t i = 0; i < draws.size(); ++i) {
    if (seen[i] == Seen::Colour) continue;
    Draw2& d = draws[i];
    same = same && d.color[0] == 0 && d.color[1] == 0 && d.color[2] == 0;
    d.color = {0, 0, 0, d.color[3]};
    same = same && d.brightness == 1;
    d.brightness = 1;
    if (d.paint != PaintKind::Solid && all_there(d)) {
      d.paint = PaintKind::Solid, d.gradient = nullptr, d.form = nullptr;
      if (!d.edge) d.rest = nullptr;
      same = false;
    }
    same = !unlit(d) && same;
    const auto without = [](const StopList& of) {
      std::vector<GradientStop> stops = of.stops;
      for (GradientStop& s : stops) s.color = {0, 0, 0, s.color[3]};
      return make_stop_list(std::move(stops), schema::Interpolation::Encoded, false);
    };
    if (d.field) {
      FieldUse f = *d.field;
      f.stops = without(*f.stops);
      same = same && f.stops->hash == d.field->stops->hash;
      d.field = make_field(std::move(f));
    }
    if (d.edge && d.edge->stops) {
      EdgeUse e = *d.edge;
      e.stops = without(*e.stops);
      same = same && e.stops->hash == d.edge->stops->hash;
      d.edge = make_edge(std::move(e));
    }
    if (d.form) {  // light that is added has no alpha
      FormUse f = *d.form;
      const auto adds = [](const FormLight& l) { return l.add; };
      same = same && f.base[0] == 0 && f.base[1] == 0 && f.base[2] == 0 && std::none_of(f.lights.begin(), f.lights.end(), adds);
      f.base = {0, 0, 0, f.base[3]};
      const auto black = [&](std::array<double, 3>& c, double& sheen) {
        same = same && c == std::array<double, 3>{} && sheen == 0;
        c = {}, sheen = 0;
      };
      if (f.surface) black(f.shade, f.shade_sheen);
      std::erase_if(f.lights, adds);
      for (FormLight& l : f.lights) {
        if (l.on_base) black(l.factor, l.sheen);
        auto stops = without(*l.stops);
        same = same && stops->hash == l.stops->hash;
        l.stops = std::move(stops);
      }
      d.form = make_form_use(std::move(f));
    }
    if (d.gradient) {
      auto g = std::make_shared<Gradient>(*d.gradient);
      g->stops = without(*g->stops);
      same = same && g->stops->hash == d.gradient->stops->hash;
      d.gradient = std::move(g);
    }
    if (d.picture && d.picture->soft && !d.picture->tinted) {
      auto u = std::make_shared<PictureUse>(*d.picture);
      u->soft = make_soft_picture(u->soft->content, u->soft->sigma, u->soft->light, true, false, false, u->soft->growth).picture;
      u->tinted = true;
      d.picture = std::move(u);
      same = false;
    } else if (d.picture && !d.picture->tinted) {
      auto u = std::make_shared<PictureUse>(*d.picture);
      u->tinted = true;
      d.picture = std::move(u);
      same = false;
    }
  }
  return same ? c : make_picture_content(std::move(draws), c->groups, c->loose);
}

/// The content `c` (its alpha alone) as an inverse takes it: what is there, however faint its paint, so that a pane of
/// glass has the same shadow inside as a card. A solid colour counts as opaque, and so does a gradient that is clear
/// nowhere; one that is, as a halo, counts by its strongest stop. An image keeps its own alpha, and what lies as light or a
/// shadow (a blurred picture, a field, a form without a base) all of it. So does what comes or goes (Draw2::opacity).
std::shared_ptr<const PictureContent> silhouette(const std::shared_ptr<const PictureContent>& c, const std::vector<Seen>& seen) {
  std::vector<Draw2> draws = c->draws;
  bool same = true;
  for (std::size_t i = 0; i < draws.size(); ++i) {
    Draw2& d = draws[i];
    if (seen[i] != Seen::Shown || d.color[3] == 0) continue;
    if (d.form && d.form->surface) {  // light leaves the alpha of what it lies on
      const std::shared_ptr<const FormSurface> under = d.form->surface;
      d.paint = under->paint, d.color = {0, 0, 0, d.color[3] * under->color[3]}, d.gradient = under->gradient, d.picture = under->picture, d.field = under->field, d.shader = under->shader, d.form = nullptr;
      if (!under->at_rest) d.rest = nullptr;
      same = false;
      if (d.color[3] == 0) continue;
    }
    if (d.form && d.form->base[3] == 0) continue;
    if (d.field || d.shader || (d.picture && d.picture->soft)) continue;
    float least = 1, most = 1;
    if (d.gradient) {
      const auto alpha = [](const GradientStop& s) { return s.color[3]; };
      least = std::ranges::min(d.gradient->stops->stops, {}, alpha).color[3], most = std::ranges::max(d.gradient->stops->stops, {}, alpha).color[3];
      if (most == 0) continue;
    }
    same = same && d.color[3] == 1 && !d.form && (!d.gradient || (least == 1 && most == 1)) && !(d.edge && d.edge->stops);
    d.color = {0, 0, 0, 1};
    if (d.gradient && (least == 0 || !fills(d))) {
      auto g = std::make_shared<Gradient>(*d.gradient);
      std::vector<GradientStop> stops = g->stops->stops;
      for (GradientStop& s : stops) s.color[3] /= most;
      g->stops = make_stop_list(std::move(stops), g->stops->interpolation, g->stops->premultiplied);
      d.gradient = std::move(g);
    } else if (!d.picture) {
      d.paint = PaintKind::Solid, d.gradient = nullptr, d.form = nullptr;
    }
    if (d.edge && d.edge->stops) {
      EdgeUse e = *d.edge;
      e.stops = nullptr, e.from = EdgeUse{}.from, e.to = EdgeUse{}.to;
      d.edge = make_edge(std::move(e));
    }
    if (d.paint == PaintKind::Solid && !d.edge) d.rest = nullptr;
  }
  return same ? c : make_picture_content(std::move(draws), c->groups, c->loose);
}

}  // namespace

std::shared_ptr<const PictureContent> make_picture_content(std::vector<Draw2> draws, std::vector<DrawGroup> groups,
                                                           std::vector<eval::IncompleteDraw> loose) {
  auto c = std::make_shared<PictureContent>();
  c->loose = std::move(loose);
  c->draws = std::move(draws);
  c->groups = std::move(groups);
  c->hash = picture_content_hash(*c);
  return c;
}

SoftPaint make_soft_picture(std::shared_ptr<const PictureContent> content, std::array<double, 2> sigma,
                            schema::Interpolation light, bool tinted, bool inverse, bool colours, const ir::Growth& growth) {
  const std::vector<Seen> seen = seen_of(*content);
  SoftPaint out;
  if (!tinted && !colours) out.colour = one_colour(*content, seen);
  SoftPicture p;
  p.alpha = tinted || out.colour;
  p.content = p.alpha ? black(content, seen) : std::move(content);
  if (inverse) p.content = silhouette(p.content, seen);
  out.picture = with_blur(std::move(p), sigma, light, growth);
  return out;
}

std::shared_ptr<const SoftPicture> with_blur(SoftPicture p, std::array<double, 2> sigma, schema::Interpolation light, const ir::Growth& growth) {
  if (growth.even() && growth.by[0] != 1)
    for (double& s : sigma) s *= growth.by[0] < 0 ? 0 : growth.by[0];
  for (double& s : sigma) s = s == 0 ? 0 : s;  // -0 is 0
  p.growth = growth.even() || sigma == std::array<double, 2>{} ? ir::Growth{} : growth;
  for (double& v : p.growth.by) v = v == 0 ? 0 : v;
  for (double& v : p.growth.horizon) v = v == 0 ? 0 : v;
  p.sigma = sigma;
  p.light = p.alpha || sigma == std::array<double, 2>{} ? schema::Interpolation::Encoded : light;
  p.hash = soft_picture_hash(p);
  return std::make_shared<const SoftPicture>(std::move(p));
}

void paint_with(Draw2& d, const SoftPaint& paint, const Affine2d& place, const std::optional<Vec4>& tint, float alpha,
                bool inverse, float kept) {
  if (paint.picture->alpha ? !tint && !paint.colour : tint.has_value())
    throw std::invalid_argument("a blurred picture made to be tinted, or not, and painted the other way");
  if (inverse && !tint) throw std::invalid_argument("the inverse of a blurred picture without a tint");
  auto u = std::make_shared<PictureUse>();
  u->soft = paint.picture;
  u->place = place;
  u->tinted = paint.picture->alpha;
  u->inverse = inverse;
  u->kept = kept;
  d.paint = PaintKind::Picture;
  if (tint) {
    d.color = {(*tint)[0], (*tint)[1], (*tint)[2], (*tint)[3] * alpha};
  } else {
    const Vec3 c = paint.colour.value_or(Vec3{});
    d.color = {c[0], c[1], c[2], alpha};
  }
  d.gradient = nullptr, d.field = nullptr, d.form = nullptr, d.shader = nullptr, d.rest = nullptr;
  d.picture = std::move(u);
}

bool reads_kept(const Affine2d& m) {
  constexpr double kEven = 1e-3;
  const double scale = std::hypot(m[0], m[1]), other = std::hypot(m[2], m[3]);
  if (!(scale > 0 && other > 0) || !std::isfinite(scale) || !std::isfinite(other)) return false;
  if (std::fabs(m[0] * m[2] + m[1] * m[3]) > kEven * scale * other) return false;
  return std::fabs(scale - other) <= kEven * scale || std::min(std::fabs(m[0]), std::fabs(m[1])) <= kEven * scale;
}

namespace {
bool passes(const Draw2& d) {
  return d.blend == schema::BlendMode::Plus || d.brightness > 1 || (d.picture && d.picture->soft && d.picture->soft->content && may_pass_white(*d.picture->soft->content));
}
bool adds(const DrawGroup& g) { return g.blend == schema::BlendMode::Plus; }
}  // namespace

bool may_pass_white(const OverlayStep& s) {
  return std::ranges::any_of(s.groups, adds) || std::ranges::any_of(s.draws, [](const Draw2* d) { return passes(*d); });
}
bool may_pass_white(const PictureContent& c) { return std::ranges::any_of(c.groups, adds) || std::ranges::any_of(c.draws, passes); }

}  // namespace palladion::scene
