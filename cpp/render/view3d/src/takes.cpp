#include "palladion/render/view3d/takes.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "palladion/render/shapes/faces.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/encoder.h"

namespace palladion::render::view3d {
namespace {
using U = std::uint32_t;
constexpr U kImaged = 1u << 31, kAll = 1u << 30;
constexpr std::size_t aligned(std::size_t bytes) { return (bytes + 15) / 16 * 16; }
// Whether light goes through a surface by what this image says.
bool lets(const scene::Draw3& d, const scene::SurfaceMap& m) {
  return m.kind == schema::SurfaceMapKind::Cut || (m.kind == schema::SurfaceMapKind::Color && m.alpha && d.translucent);
}
}  // namespace

U takes(float opacity) {
  const double by = 1 - std::clamp(double(opacity), 0., 1.);
  constexpr double kHalf = 1 << 20;
  return U(by > 0 ? std::min(std::round(-std::log2(by) * kHalf), double(kAll)) : kAll);
}

Takes takes_of(const scene::Scene3& s, const std::function<bool(const scene::Draw3&)>& asks) {
  Takes out;
  const auto open = [&](const scene::Draw3& d) { return (d.translucent || scene::has_holes(d)) && asks(d); };
  const auto some = [&](const auto& placed) {
    const scene::Run3& run = *placed.run;
    return (run.opaque < run.draws.size() || run.images) && std::ranges::any_of(run.draws, open);
  };
  if (std::ranges::none_of(s.runs, some)) return out;
  out.words.reserve(s.draw_count);
  scene::Encoder images("palladion.rays.images.v1");
  s.each_draw([&](U, const scene::Draw3& d) {
    U first = out.images;
    if (open(d))
      for (const scene::SurfaceMap& m : d.maps) {
        if (!lets(d, m)) continue;
        ++out.images;
        images.hash(m.image).u32(U(m.kind)).raw(m.to_image.data(), sizeof m.to_image).u32(U(m.wrap_u)).u32(U(m.wrap_v));
        images.u32(m.pixelated).u32(m.uv_set).f32(d.cut).f32(d.translucent ? d.material.base_color[3] : 1).f32(d.shape ? d.shape->uv_area : 0);
      }
    out.words.push_back(!open(d) ? 0 : out.images > first ? kImaged | first : takes(d.material.base_color[3]));
  });
  const auto of = [](const void* data, std::size_t bytes) { return ir::blake3({static_cast<const std::uint8_t*>(data), bytes}); };
  out.hash = of(out.words.data(), out.words.size() * 4);
  if (out.images) out.hash = images.hash(out.hash).done();
  return out;
}

bool Takes::at_most(U most) const {
  return std::ranges::all_of(words, [&](U w) { return w <= most; });
}

std::size_t Takes::bytes() const { return aligned(words.size() * 4) + images * sizeof(abi::RayImage); }

void Takes::put(const FrameData* f, std::byte* base, std::size_t at) const {
  if (images && !f) throw std::invalid_argument("view3d: images that let light through, of no frame's data");
  const std::size_t records = at + aligned(words.size() * 4);
  static_assert(sizeof(abi::RayImage) % 16 == 0);
  for (std::size_t i = 0; i < words.size(); ++i) {
    U w = words[i];
    if (w & kImaged) {
      const std::size_t to = records + (w & ~kImaged) * sizeof(abi::RayImage);
      f->put_ray_images(U(i), base + to);
      w = kImaged | U(to / 16);
    }
    std::memcpy(base + at + 4 * i, &w, 4);
  }
}

void FrameData::put_ray_images(U draw, std::byte* to) const {
  const scene::Draw3& d = source->scene3->draw(draw);
  const auto on = std::ranges::lower_bound(view3d.images, draw, {}, &PreparedView::Images::draw);
  abi::RayImage last{};
  bool some = false;
  const auto write = [&](U more) {
    last.more = more;
    std::memcpy(to, &last, sizeof last), to += sizeof last;
  };
  for (std::size_t k = 0; k < d.maps.size(); ++k) {
    const scene::SurfaceMap& m = d.maps[k];
    if (!lets(d, m)) continue;
    if (some) write(1);
    const U entry = on->first + 1 + U(k);
    const auto image = std::ranges::lower_bound(images_, entry, {}, &Image::entry);
    last = {};
    std::memcpy(&last.image, reinterpret_cast<const std::byte*>(view3d.records.data()) + std::size_t(entry) * sizeof last.image, sizeof last.image);
    last.image.bits = m.kind == schema::SurfaceMapKind::Cut ? image->bits & ~2u : image->bits;
    last.image.image = residents()->handle(image->place), last.image.sampler = image->sampler;
    if (d.kind == scene::Draw3::Kind::Mesh) {
      const Mesh mesh = this->mesh(draw);
      last.mesh = residents()->address(mesh.place);
      last.uv = m.uv_set ? mesh.skin.uv2 : mesh.skin.uv, last.indices = U(mesh.index_offset / 4);
    } else if (d.kind == scene::Draw3::Kind::Shape) {
      const std::uint32_t place = residence->faces.at(d.shape->mesh);
      last.mesh = residents()->address(place), last.uv = shapes::faces_of(residents()->layout(place)).uv;
      last.down = std::max(std::bit_cast<U>(d.shape->uv_area), U(1));  // no places there
    } else {
      const auto& domain = d.kernel.domain;
      last.across = d.kernel.u_samples, last.down = d.kernel.v_samples;
      last.indices = (domain[1] < domain[0]) != (domain[3] < domain[2]);
    }
    last.opacity = some || !d.translucent ? 1 : d.material.base_color[3];
    some = true;
  }
  if (some) write(0);
}

}  // namespace palladion::render::view3d
