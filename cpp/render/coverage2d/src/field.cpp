// The paint by the distance from a border that several pictures give together (scene/description.h FieldUse), placed.
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

#include "maps.h"
#include "palladion/ir/resources_generated.h"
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

std::shared_ptr<const Later<FieldCells>> cells_of_set(const scene::FieldSet& s, const CpuResources& resources) {
  const auto* data = numbers_of(s.picture, resources);
  const uint32_t w = data->width(), h = data->height();
  const uint8_t distance = s.distance, softness = s.softness;
  if (distance >= data->channels() || (softness != scene::FieldSet::kNone && softness >= data->channels()))
    throw std::invalid_argument("coverage2d: a field's channel that its picture does not have, " + s.picture.hex());
  const ir::Hash name = scene::Encoder("palladion.coverage2d.field.v1").hash(s.picture).u8(distance).u8(softness).done();
  return std::make_shared<Later<FieldCells>>(name, w, h, size_t(w) * h, [picture = s.picture, distance, softness, resources] {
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

Paint paint_field(const scene::Draw2& d, const Affine2d& px, const CpuResources& resources, SoftStore& store,
                  std::vector<PlacedPicture>& pictures) {
  if (!d.field || d.paint != scene::PaintKind::Field) throw std::invalid_argument("coverage2d: a field's draw without one");
  if (!(d.color[3] >= 0 && d.color[3] <= 1 && d.opacity >= 0 && d.opacity <= 1)) throw std::invalid_argument("coverage2d: color or opacity outside [0, 1]");
  if (d.blend > schema::BlendMode::MAX) throw std::invalid_argument("coverage2d: an unknown blend mode");
  const scene::FieldUse& f = *d.field;
  if (!f.stops || !(f.from < f.to)) throw std::invalid_argument("coverage2d: a field without stops, or with ends out of order");
  const float a = d.color[3] * d.opacity;
  Paint p{{0, 0, 0, a}, d.entity, uint32_t(d.blend) << 4};
  const auto nothing = [&] {  // it stays in the records, and paints nothing
    p.color = {}, p.what = BLEND_PLUS << 4;
    return p;
  };
  const auto list = colour_list(*f.stops, schema::Spread::Pad);
  const double per = 1 / (f.to - f.from);
  if (a == 0 || !std::isfinite(f.offset) || !std::isfinite(f.softness) || !std::isfinite(per)) return nothing();
  if (f.sets.empty()) {  // the same everywhere
    const double t = f.softness > 0 ? f.offset / f.softness : f.offset == 0 ? 0 : std::copysign(INFINITY, f.offset);
    const C4 c = list_colour(*list, float(std::clamp((t - f.from) * per, 0., 1.)));
    for (size_t k = 0; k < 4; ++k) p.color[k] = float(c[k]) * 0x1p-24f * a;
    return p.color[3] == 0 ? nothing() : p;
  }
  const Affine2d m = after(px, f.place);
  const auto back = inverse(m);
  // Lengths of the space its place goes to, in pixels of the frame it lies in.
  const double unit = std::sqrt(std::fabs(px[0] * px[3] - px[1] * px[2]));
  if (!back || !(unit > 0) || !std::isfinite(unit)) return nothing();
  const Affine2d& t = *back;
  const auto real = [](double v) { return std::bit_cast<uint32_t>(float(v)); };
  const size_t first = pictures.size();
  double offset = f.offset * unit;
  for (const scene::FieldSet& s : f.sets) {
    if (!std::isfinite(s.weight)) {
      pictures.resize(first);
      return nothing();
    }
    PlacedPicture at;
    at.cells = cells_of_set(s, resources);
    auto& w = at.place;
    // From the unit square, y up, to cells, y down, less the cell that a read begins before its own.
    const double W = at.cells->width, H = at.cells->height;
    const Affine2d to = after({W, 0, 0, -H, 0, H}, t);
    for (size_t k = 0; k < 2; ++k) {
      const double from = .5 * (to[k] + to[k + 2]) + to[k + 4] - 1;
      if (!(std::fabs(from) < 0x1p29)) throw std::invalid_argument("coverage2d: a field placed too far away");
      w[PICTURE_TURN + k] = real(to[k]), w[PICTURE_TURN + 2 + k] = real(to[k + 2]), w[PICTURE_FROM + k] = real(from);
      const double spread = (to[k] * to[k] + to[k + 2] * to[k + 2]) / 24;
      w[PICTURE_SPREAD + k] = real(spread < 1e-6 ? 0 : std::min(spread, .5));
    }
    w[PICTURE_SIZE] = at.cells->width | at.cells->height << 16;
    offset += s.weight * s.low * unit;
    constexpr double kWhole = 65536. / 65535;
    w[FIELD_DISTANCE] = real(s.weight * (s.high - s.low) * unit * kWhole);
    w[FIELD_SOFT] = real(s.softness == scene::FieldSet::kNone ? 0 : std::fabs(s.weight) * s.softness_high * unit * kWhole);
    pictures.push_back(std::move(at));
  }
  uint32_t grain = 0;
  if (!f.grain.is_zero())
    if (auto of = place_image(f.grain, false, after(px, f.grain_place), resources, store.images())) {
      grain = uint32_t(pictures.size() * (PICTURE_WORDS / 4));
      pictures.push_back(std::move(*of));
    }
  auto& w = pictures[first].place;
  w[FIELD_OFFSET] = real(offset), w[FIELD_SOFTNESS] = real(std::max(0., f.softness * unit));
  w[FIELD_PER] = real(per), w[FIELD_START] = real(-f.from * per);
  w[FIELD_SETS] = uint32_t(f.sets.size()), w[FIELD_GRAIN] = grain, w[FIELD_STRENGTH] = real(f.grain_strength);
  w[FIELD_PLAIN] = real(std::min(2. * double(list->fine), std::ldexp(1, -int(list->bits))));
  pictures[first].list = list;
  p.gradient = uint32_t(first);
  p.what |= PAINT_FIELD | list->bits << 12 | PAINT_RARE;
  return p;
}

Paint paint_draw(const scene::Draw2& d, const Affine2d& px, int width, int height, const CpuResources& resources,
                 SoftStore& store, Placed& to, bool points) {
  const PlacedNet* net = nullptr;
  uint32_t at = 0;
  if (d.rest && d.paint != scene::PaintKind::Solid && d.color[3] * d.opacity != 0) {
    at = to.nets.add(*d.rest, px, width, height);
    if (!at) return {{}, d.entity, BLEND_PLUS << 4};  // it stays in the records, and paints nothing
    net = &to.nets.placed[at - 1];
  }
  const Affine2d& map = net ? net->frame : px;
  Paint p = d.field     ? paint_field(d, map, resources, store, to.pictures)
            : d.picture ? paint_picture(d, map, width, height, resources, store, to.pictures, points, net)
                        : paint_of(d, map, width, height, to.gradients, net);
  if (!net || p.kind() == PAINT_SOLID) return p;
  p.what |= PAINT_BENT | PAINT_RARE, p.net = at;
  if (p.kind() == PAINT_LINEAR || p.kind() == PAINT_RADIAL) to.gradients[p.gradient].net = at;
  else to.pictures[p.gradient].net = at;
  return p;
}

}  // namespace palladion::render::coverage2d
