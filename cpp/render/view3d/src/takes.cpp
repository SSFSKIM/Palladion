#include "palladion/render/view3d/takes.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "palladion/render/shapes/faces.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/cutting.h"
#include "palladion/scene/encoder.h"

namespace palladion::render::view3d {
namespace {
using U = std::uint32_t;
constexpr U kImaged = 1u << 31, kOpened = 1u << 30, kAll = 1u << 30;  // kOpened beside kImaged alone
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
    return (run.opaque < run.draws.size() || run.images || run.cut || run.unseen) && std::ranges::any_of(run.draws, open);
  };
  if (std::ranges::none_of(s.runs, some)) return out;
  out.words.reserve(s.draw_count);
  scene::Encoder images("palladion.rays.images.v1"), cutters("palladion.rays.cutters.v1");
  s.each_draw([&](U, const scene::Draw3& d) {
    U first = out.images;
    if (open(d))
      for (const scene::SurfaceMap& m : d.maps) {
        if (!lets(d, m)) continue;
        ++out.images;
        images.hash(m.image).u32(U(m.kind)).raw(m.to_image.data(), sizeof m.to_image).u32(U(m.wrap_u)).u32(U(m.wrap_v));
        images.u32(m.pixelated).u32(m.uv_set).f32(d.cut).f32(d.translucent ? d.material.base_color[3] : 1).f32(d.shape ? d.shape->uv_area : 0);
        if (m.view) images.u32(m.view->width).u32(m.view->height);  // of an unseen draw's: a reader of its map has no other word of how fine that is
      }
    const U word = !open(d) ? 0 : out.images > first ? kImaged | first : d.translucent ? takes(d.material.base_color[3]) : kAll;
    if (!open(d) || d.cut_by.empty()) return out.words.push_back(word);
    out.words.push_back(kImaged | kOpened | U(out.cuts.size()));
    out.cuts.push_back({U(out.words.size()) - 1, word});
    for (const U c : d.cut_by) {
      const scene::Cutter& cutter = s.cutters.at(c);
      cutters.u32(U(cutter.shape)).u32(word);
      for (std::size_t k = 0; k < std::max(cutter.place.size(), d.model.size()); ++k) {
        const auto into = scene::into_cutter(cutter, d, k);
        cutters.present(into.has_value()).raw(into ? into->data() : nullptr, into ? sizeof *into : 0);
      }
    }
  });
  const auto of = [](const void* data, std::size_t bytes) { return ir::blake3({static_cast<const std::uint8_t*>(data), bytes}); };
  out.hash = of(out.words.data(), out.words.size() * 4);
  if (out.images) out.hash = images.hash(out.hash).done();
  if (!out.cuts.empty()) out.hash = cutters.hash(out.hash).done();
  return out;
}

bool Takes::at_most(U most) const {
  return std::ranges::all_of(words, [&](U w) { return w <= most; });
}

std::size_t Takes::bytes() const { return aligned(words.size() * 4) + images * sizeof(abi::RayImage) + cuts.size() * sizeof(abi::RayCuts); }

void Takes::put(const FrameData* f, U step, std::byte* base, std::size_t at, std::span<const std::uint64_t> covers) const {
  if ((images || !cuts.empty()) && !f) throw std::invalid_argument("view3d: surfaces that let light through in part, of no frame's data");
  const std::size_t records = at + aligned(words.size() * 4), opened = records + images * sizeof(abi::RayImage);
  static_assert(sizeof(abi::RayImage) % 16 == 0 && sizeof(abi::RayCuts) % 16 == 0);
  // A word as the kernel has it, the images of its draw written.
  const auto told = [&](U w, U draw) {
    if (!(w & kImaged)) return w;
    const std::size_t to = records + (w & ~kImaged) * sizeof(abi::RayImage);
    f->put_ray_images(draw, base + to, covers);
    return kImaged | U(to / 16);
  };
  for (std::size_t i = 0; i < words.size(); ++i) {
    U w = words[i];
    if ((w & (kImaged | kOpened)) == (kImaged | kOpened)) {
      const U n = w & ~(kImaged | kOpened);
      const std::size_t to = opened + n * sizeof(abi::RayCuts);
      const scene::Scene3& s = *f->source->scene3;
      const scene::Draw3& d = s.draw(U(i));
      abi::RayCuts r{};
      for (const U c : d.cut_by) {
        const scene::Cutter& cutter = s.cutters.at(c);
        const auto into = scene::into_cutter(cutter, d, step);
        if (!into || r.count == 4) continue;
        r.shape[r.count] = U(cutter.shape);
        for (std::size_t col = 0; col < 4; ++col)
          for (std::size_t row = 0; row < 3; ++row) r.places[r.count].rows[row][col] = float((*into)[3 * col + row]);
        ++r.count;
      }
      r.next = told(cuts[n].next, U(i));
      std::memcpy(base + to, &r, sizeof r);
      w = kImaged | kOpened | U(to / 16);
    } else {
      w = told(w, U(i));
    }
    std::memcpy(base + at + 4 * i, &w, 4);
  }
}

void FrameData::put_ray_images(U draw, std::byte* to, std::span<const std::uint64_t> covers) const {
  const scene::Draw3& d = source->scene3->draw(draw);
  if (d.unseen) {  // a flat sheet with a drawing on it, of which no view has a record
    const scene::SurfaceMap& m = d.maps.at(0);
    const auto map = std::ranges::find(source->covers, m.image, &scene::ViewMap::image);
    if (map == source->covers.end() || covers.size() < source->covers.size()) throw std::logic_error("view3d: a drawing that rays ask for, and nobody has made");
    const Mesh mesh = this->mesh(draw);
    const auto& t = m.to_image;
    abi::RayImage r{};
    r.image = {{t[0], t[2], t[4]}, m.strength, {t[1], t[3], t[5]}, abi::kRaySheet | 2u | (map->width - 1) << 2 | (map->height - 1) << 16,
               covers[std::size_t(map - source->covers.begin())], smooth()};
    r.mesh = residents()->address(mesh.place), r.uv = mesh.skin.uv, r.indices = U(mesh.index_offset / 4), r.opacity = d.material.base_color[3];
    std::memcpy(to, &r, sizeof r);
    return;
  }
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
