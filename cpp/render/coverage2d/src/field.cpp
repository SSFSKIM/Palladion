// The paint by the distance from a border that several pictures give together (scene/description.h FieldUse), placed.
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

#include "edge.h"
#include "form.h"
#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/image.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/scene/encoder.h"

namespace palladion::render::coverage2d {
namespace {
using namespace maps;

const schema::ImageData* numbers_of(const ir::Hash& image, const CpuResources& resources) {
  const auto bytes = resources ? resources(image) : std::span<const uint8_t>{};
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  if (bytes.empty() || !verifier.VerifyBuffer<schema::ImageData>(nullptr)) throw std::invalid_argument("coverage2d: missing or invalid ImageData " + image.hex());
  const auto* data = flatbuffers::GetRoot<schema::ImageData>(bytes.data());
  const uint64_t w = data->width(), h = data->height(), n = data->channels();
  if (w < 3 || h < 3 || w > 65535 || h > 65535 || !n || n > 4 || data->pixels() || !data->numbers() || data->numbers()->size() != w * h * n)
    throw std::invalid_argument("coverage2d: a field's picture that does not hold numbers, 3 by 3 at least, " + image.hex());
  return data;
}

std::shared_ptr<const Later<FieldCells>> cells_of(const ir::Hash& image, uint8_t distance, uint8_t softness, const CpuResources& resources) {
  const auto* data = numbers_of(image, resources);
  const uint32_t w = data->width(), h = data->height();
  if (distance >= data->channels() || (softness != scene::FieldSet::kNone && softness >= data->channels()))
    throw std::invalid_argument("coverage2d: a field's channel that its picture does not have, " + image.hex());
  const ir::Hash name = scene::Encoder("palladion.coverage2d.field.v1").hash(image).u8(distance).u8(softness).done();
  return std::make_shared<Later<FieldCells>>(name, w, h, size_t(w) * h, [picture = image, distance, softness, resources] {
    const auto* from = numbers_of(picture, resources);
    auto out = std::make_shared<FieldCells>();
    out->width = from->width(), out->height = from->height();
    out->words.resize(size_t(out->width) * out->height);
    const uint16_t* n = from->numbers()->data();
    const size_t each = from->channels();
    for (size_t i = 0; i < out->words.size(); ++i)
      out->words[i] = uint32_t(n[i * each + distance]) | (softness == scene::FieldSet::kNone ? 0u : uint32_t(n[i * each + softness]) << 16);
    return out;
  });
}
}  // namespace

std::optional<PlacedPicture> place_numbers(const ir::Hash& picture, uint8_t channel, uint8_t second, double width, double height,
                                           const Affine2d& to_px, const CpuResources& resources) {
  const auto back = inverse(to_px);
  if (!back || !(width > 0 && height > 0)) return std::nullopt;
  PlacedPicture at;
  at.cells = cells_of(picture, channel, second, resources);
  auto& w = at.place;
  // From the space, y up, to cells, y down, less the cell that a read begins before its own.
  const double W = at.cells->width, H = at.cells->height;
  const Affine2d to = after({W / width, 0, 0, -H / height, 0, H}, *back);
  const auto real = [](double v) { return std::bit_cast<uint32_t>(float(v)); };
  for (size_t k = 0; k < 2; ++k) {
    const double from = .5 * (to[k] + to[k + 2]) + to[k + 4] - 1;
    if (!(std::fabs(from) < 0x1p30 && std::fabs(to[k]) < 0x1p30 && std::fabs(to[k + 2]) < 0x1p30)) return std::nullopt;
    w[PICTURE_TURN + k] = real(to[k]), w[PICTURE_TURN + 2 + k] = real(to[k + 2]), w[PICTURE_FROM + k] = real(from);
  }
  w[PICTURE_SIZE] = at.cells->width | at.cells->height << 16;
  return at;
}

Paint paint_field(const scene::Draw2& d, const Affine2d& px, int width, int height, const CpuResources& resources,
                  SoftStore& store, std::vector<PlacedPicture>& pictures, const PlacedNet* net) {
  if (!d.field || d.paint != scene::PaintKind::Field) throw std::invalid_argument("coverage2d: a field's draw without one");
  if (!(d.color[3] >= 0 && d.color[3] <= 1 && d.opacity >= 0 && d.opacity <= 1)) throw std::invalid_argument("coverage2d: color or opacity outside [0, 1]");
  if (d.blend > schema::BlendMode::MAX) throw std::invalid_argument("coverage2d: an unknown blend mode");
  const scene::FieldUse& f = *d.field;
  if (!f.stops || !(f.from < f.to)) throw std::invalid_argument("coverage2d: a field without stops, or with ends out of order");
  const float a = d.color[3] * d.opacity;
  Paint p{{a, a, a, a}, d.entity, PAINT_BLENDS(uint32_t(d.blend))};
  const auto nothing = [&] {  // it stays in the records, and paints nothing
    p.color = {}, p.what = BLEND_PLUS << 4;
    return p;
  };
  const auto list = colour_list(*f.stops, schema::Spread::Pad);
  const double per = 1 / (f.to - f.from);
  if (a == 0 || !std::isfinite(f.offset) || !std::isfinite(f.softness) || !std::isfinite(per)) return nothing();
  if (f.sets.empty()) {  // the same everywhere
    const double t = f.offset / std::max(f.softness, 0x1p-20);
    const C4 c = list_colour(*list, float(std::clamp((t - f.from) * per, 0., 1.)));
    for (size_t k = 0; k < 4; ++k) p.color[k] = float(c[k]) * 0x1p-24f * a;
    return p.color[3] == 0 ? nothing() : p;
  }
  const auto back = inverse(after(px, f.place));  // pixels to the paint's space
  if (!back || !(f.width > 0 && f.height > 0) || (!net && !shown_box(d, px, width, height, resources))) return nothing();
  const Affine2d& t = *back;
  bool fits = true;  // or its numbers are too large to be read with, as where it is almost edge-on
  const auto real = [&](double v) {
    fits = fits && std::fabs(v) < 0x1p30;
    return std::bit_cast<uint32_t>(float(v));
  };
  const size_t first = pictures.size();
  double offset = f.offset;
  for (const scene::FieldSet& s : f.sets) {
    auto at = place_numbers(s.picture, s.distance, s.softness, f.width, f.height, after(px, f.place), resources);
    if (!at) {
      pictures.resize(first);
      return nothing();
    }
    auto& w = at->place;
    const double W = at->cells->width, H = at->cells->height;
    offset += s.weight * s.low;
    constexpr double kWhole = 65536. / 65535;
    const double one = s.weight * (s.high - s.low) * kWhole;
    w[FIELD_DISTANCE] = real(one), w[FIELD_SLOPE] = real(one * W / f.width), w[FIELD_SLOPE + 1] = real(-one * H / f.height);
    w[FIELD_SOFT] = real(s.softness == scene::FieldSet::kNone ? 0 : std::fabs(s.weight) * s.softness_high * kWhole);
    pictures.push_back(std::move(*at));
  }
  uint32_t grain = 0;
  if (!f.grain.is_zero()) {
    const ImageSides sides{f.grain, f.grain_u, f.grain_v};
    if (!store.images().extent(sides, resources).opaque) throw std::invalid_argument("coverage2d: a grain's numbers in an image with alpha");
    if (auto of = place_image(sides, false, after(px, f.grain_place), resources, store.images(), net && net->leans)) {
      grain = uint32_t(pictures.size() * (PICTURE_WORDS / 4));
      pictures.push_back(std::move(*of));
    }
  }
  auto& w = pictures[first].place;
  w[FIELD_OFFSET] = real(offset), w[FIELD_SOFTNESS] = real(f.softness);
  for (size_t k = 0; k < 4; ++k) w[FIELD_TURN + k] = real(t[k]);
  w[FIELD_PER] = real(per), w[FIELD_START] = real(-f.from * per);
  w[FIELD_SETS] = uint32_t(f.sets.size()), w[FIELD_GRAIN] = grain, w[FIELD_STRENGTH] = real(f.grain_strength);
  w[FIELD_LEAST] = real(f.keeps_width && f.sets.size() > 1 ? .125 : 1);
  w[FIELD_PLAIN] = real(std::min(2. * double(list->fine), std::ldexp(1, -int(list->bits))));
  if (!fits) {
    pictures.resize(first);
    return nothing();
  }
  pictures[first].list = list;
  p.gradient = uint32_t(first);
  p.what |= PAINT_FIELD | list->bits << 12 | PAINT_RARE;
  return p;
}

Paint paint_draw(const scene::Draw2& draw, const Affine2d& picture, int wide, int high, const CpuResources& resources,
                 SoftStore& store, Placed& to, bool points, std::shared_ptr<const LayerView> layer, bool under_a_form) {
  // One on a plane is painted as it lies there, in its frame at rest.
  const scene::OnPlane* const plane = draw.rest ? draw.rest->plane.get() : nullptr;
  const scene::Draw2& d = plane ? *plane->of : draw;
  const Affine2d px = plane ? after(plane->frame, widen(d.transform)) : picture;
  const int width = plane ? plane->width : wide, height = plane ? plane->height : high;
  PlacedNet flat;
  const PlacedNet* net = nullptr;
  uint32_t at = 0;
  if (d.rest && d.shader) throw std::invalid_argument("coverage2d: a shader's paint at rest");
  if (d.rest && (d.paint != scene::PaintKind::Solid || d.edge) && d.color[3] * d.opacity != 0) {
    at = to.nets.add(*d.rest, px, width, height, d.form || under_a_form, &store.nets());
    if (!at) return {{}, d.entity, BLEND_PLUS << 4};  // it stays in the records, and paints nothing
    net = &to.nets.placed[at - 1];
    if (plane) flat.frame = net->frame, flat.box = net->box;
  }
  if (plane) {
    if (!at) flat.frame = px, flat.box = {0, 0, double(width), double(height)};
    flat.leans = true, flat.within = at, flat.fine = plane->fine, flat.covers = plane->covers / std::fabs(picture[0] * picture[3] - picture[1] * picture[2]), net = &flat, points = false;
  }
  const Affine2d& map = net ? net->frame : px;
  if (d.edge) points = false;  // its share is the same at the four
  // What lies under a form's lights is painted as a draw of its own: on the plane too, by its own net or none.
  const auto under = [&](scene::Draw2 surface) {
    if (!plane) return paint_draw(surface, px, width, height, resources, store, to, false, nullptr, true);
    auto on = std::make_shared<scene::OnPlane>(*plane);
    on->of = std::make_shared<const scene::Draw2>(std::move(surface));
    auto rest = std::make_shared<scene::Rest>(*draw.rest);
    rest->plane = std::move(on);
    scene::Draw2 there = draw;
    there.rest = std::move(rest);
    return paint_draw(there, picture, wide, high, resources, store, to, false, nullptr, true);
  };
  Paint p = d.shader ? paint_shader(d, *d.shader, px, width, height, resources, to.pictures)
            : d.form    ? paint_form(d, px, width, height, resources, store, to, net, under)
            : d.field       ? paint_field(d, map, width, height, resources, store, to.pictures, net)
            : d.picture ? paint_picture(d, map, width, height, resources, store, to.pictures, points, net, std::move(layer))
                        : paint_of(d, map, width, height, to.gradients, net);
  if (d.gradient && (p.kind() == PAINT_LINEAR || p.kind() == PAINT_RADIAL))
    if (const auto [image, strength] = place_grain(d.gradient->grain, map, resources, store, to.pictures, plane); strength > 0) {
      PlacedGradient& g = to.gradients[p.gradient];
      g.grain = image, g.strength = strength;
      for (const scene::GradientStop& s : d.gradient->stops->stops) g.stops.push_back(s.place);
      p.what |= PAINT_PLACED | PAINT_RARE;
    }
  if (d.edge && !(p.color[3] > 0 && paint_edge(d, px, width, height, resources, store, to, p, net))) return {{}, d.entity, BLEND_PLUS << 4};
  if (plane && p.kind() != PAINT_SOLID) {
    at = to.nets.lean(*plane, picture, at);
    if (!at) return {{}, d.entity, BLEND_PLUS << 4};
    if (p.whole()) {  // where the picture shows it, and not where it lies at rest
      const Box on = widened(mapped(picture, plane->shown), 1, 1);
      const auto cut = [](double v, int most) { return int(std::clamp(v, 0., double(most))); };
      (p.edge ? to.edges[p.edge - 1].reach : to.pictures[p.gradient].reach) = {cut(std::floor(on[0]), wide), cut(std::floor(on[1]), high), cut(std::ceil(on[2]), wide), cut(std::ceil(on[3]), high)};
    }
  }
  if (net && p.kind() != PAINT_SOLID) p.what |= PAINT_BENT | PAINT_RARE, p.net = at;
  if (p.edge) to.edges.back().kind = p.kind(), to.edges.back().gradient = p.gradient, to.edges.back().net = p.net;
  if (!p.net || p.kind() == PAINT_SOFT) return p;
  if (p.kind() == PAINT_FORM) to.forms[p.gradient].net = at;
  else if (p.kind() == PAINT_LINEAR || p.kind() == PAINT_RADIAL) to.gradients[p.gradient].net = at;
  else to.pictures[p.gradient].net = at;
  return p;
}

}  // namespace palladion::render::coverage2d
