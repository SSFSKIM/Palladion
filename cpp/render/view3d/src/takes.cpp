#include "palladion/render/view3d/takes.h"

#include "palladion/render/view3d/mark_tree.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "palladion/render/rows/form.h"
#include "palladion/render/shapes/faces.h"
#include "palladion/render/shapes/field.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/cutting.h"
#include "palladion/scene/encoder.h"

namespace palladion::render::view3d {
namespace {
using U = std::uint32_t;
constexpr U kImaged = 1u << 31, kOpened = 1u << 30, kAll = 1u << 30;  // kOpened beside kImaged alone
constexpr std::size_t aligned(std::size_t bytes) { return (bytes + 15) / 16 * 16; }
// What of what is painted onto a pane stops light: paint, not what is sheer or multiplies. What only fades takes its paint along.
std::vector<const scene::DrawMark*> stops(const scene::Draw3& d) {
  std::vector<const scene::DrawMark*> out;
  for (const scene::DrawMark& m : d.marks)
    if (scene::stops_light(d, m)) out.push_back(&m);
  return out;
}
float pane_of(const scene::Draw3& d) { return d.shared_fade > 0 ? std::min(d.material.base_color[3] / d.shared_fade, 1.F) : 0; }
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
    return (run.opaque < run.draws.size() || run.images || run.cut) && std::ranges::any_of(run.draws, open);
  };
  if (std::ranges::none_of(s.runs, some)) return out;
  out.words.reserve(s.draw_count);
  scene::Encoder images("palladion.rays.images.v1"), cutters("palladion.rays.cutters.v1"), painted("palladion.rays.marks.v1");
  s.each_draw([&](U, const scene::Draw3& d) {
    U first = out.images;
    if (open(d))
      for (const scene::SurfaceMap& m : d.maps) {
        if (!scene::lets_light(d, m)) continue;
        ++out.images;
        images.hash(m.image).u32(U(m.kind)).raw(m.to_image.data(), sizeof m.to_image).u32(U(m.wrap_u)).u32(U(m.wrap_v));
        images.u32(m.pixelated).u32(m.uv_set).f32(d.cut).f32(d.translucent ? d.material.base_color[3] : 1).f32(d.shape ? d.shape->uv_area : 0);
      }
    const U word = !open(d) ? 0 : out.images > first ? kImaged | first : d.translucent ? takes(d.material.base_color[3]) : kAll;
    const auto stopping = open(d) ? stops(d) : std::vector<const scene::DrawMark*>{};
    if (!open(d) || (d.cut_by.empty() && stopping.empty())) return out.words.push_back(word);
    out.words.push_back(kImaged | kOpened | U(out.cuts.size()));
    out.cuts.push_back({U(out.words.size()) - 1, word});
    out.tree_bytes += mark_tree_bytes(stopping);
    for (const scene::DrawMark* m : stopping) {
      const scene::Mark& of = *m->mark;
      ++out.marks;
      painted.u32(U(out.words.size())).u32(word).f32(of.opacity).f32(pane_of(d)).f32s(of.size).f32(of.near).f32(of.far).f32(of.soft).f32(of.full).f32(of.none).u32(U(d.sheet) | U(m->from_scene) << 1 | U(of.sides) << 2);
      painted.count(m->into).raw(m->into.data(), sizeof(scene::CutterPlace) * m->into.size()).present(of.image.has_value());
      if (m->from_scene) painted.raw(s.origin.data(), sizeof s.origin);
      if (of.image) painted.hash(of.image->image).raw(of.image->to_image.data(), sizeof of.image->to_image).u32(U(of.image->wrap_u)).u32(U(of.image->wrap_v)).u32(U(of.image->pixelated) | U(of.image->alpha) << 1);
    }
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
  if (out.marks) out.hash = painted.hash(out.hash).done();
  return out;
}

bool Takes::at_most(U most) const {
  return std::ranges::all_of(words, [&](U w) { return w <= most; });
}

std::size_t Takes::bytes() const { return aligned(words.size() * 4) + images * sizeof(abi::RayImage) + cuts.size() * sizeof(abi::RayCuts) + marks * sizeof(abi::RayMark) + tree_bytes; }

void Takes::put(const FrameData* f, U step, std::byte* base, std::size_t at) const {
  if ((images || !cuts.empty()) && !f) throw std::invalid_argument("view3d: surfaces that let light through in part, of no frame's data");
  const std::size_t records = at + aligned(words.size() * 4), opened = records + images * sizeof(abi::RayImage);
  std::size_t mark_at = opened + cuts.size() * sizeof(abi::RayCuts), tree_at = mark_at + marks * sizeof(abi::RayMark);
  static_assert(sizeof(abi::RayImage) % 16 == 0 && sizeof(abi::RayCuts) % 16 == 0 && sizeof(abi::RayMark) % 16 == 0 && sizeof(abi::MarkTree) % 16 == 0 && sizeof(abi::MarkNode) % 16 == 0);
  // A word as the kernel has it, the images of its draw written.
  const auto told = [&](U w, U draw) {
    if (!(w & kImaged)) return w;
    const std::size_t to = records + (w & ~kImaged) * sizeof(abi::RayImage);
    f->put_ray_images(draw, base + to);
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
      r.first = U(mark_at - to), r.pane = pane_of(d);
      const auto stopping = stops(d);
      for (const scene::DrawMark* m : stopping) f->put_ray_mark(U(i), U(m - d.marks.data()), step, base + mark_at), mark_at += sizeof(abi::RayMark), ++r.marks;
      if (const std::size_t tree = mark_tree_bytes(stopping)) {
        put_mark_tree(stopping, d.marks_room ? d.marks_room->data() : nullptr, s.origin, step, base + tree_at);
        r.tree = U(tree_at - to), tree_at += tree;
      }
      std::memcpy(base + to, &r, sizeof r);
      w = kImaged | kOpened | U(to / 16);
    } else {
      w = told(w, U(i));
    }
    std::memcpy(base + at + 4 * i, &w, 4);
  }
}

void FrameData::put_ray_mark(U draw, U which, U step, std::byte* to) const {
  const scene::Draw3& d = source->scene3->draw(draw);
  const scene::DrawMark& m = d.marks[which];
  abi::RayMark r{};
  r.to = mark_place(m, source->scene3->origin, step), r.shape = mark_shape(*m.mark), r.opacity = m.mark->opacity;
  r.bits = (m.mark->image && m.mark->image->alpha ? 1u : 0u) | (d.sheet ? 2u : 0u) | (m.from_scene ? 4u : 0u) | (m.mark->sides != schema::MarkSides::Back ? 8u : 0u) | (m.mark->sides != schema::MarkSides::Front ? 16u : 0u);
  if (r.bits & 1u) {
    const auto on = std::ranges::lower_bound(view3d.images, draw, {}, &PreparedView::Images::draw);
    const U entry = on->first + before_marks(d) + 4 * which + 4;
    const auto image = std::ranges::lower_bound(images_, entry, {}, &Image::entry);
    const auto& t = m.mark->image->to_image;
    r.image = {{t[0], t[2], t[4]}, 1, {t[1], t[3], t[5]}, image->bits, residents()->handle(image->place), image->sampler};
  }
  if (d.kind == scene::Draw3::Kind::Mesh) {
    const Mesh mesh = this->mesh(draw);
    r.mesh = residents()->address(mesh.place), r.indices = U(mesh.index_offset / 4);
  }
  std::memcpy(to, &r, sizeof r);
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
    if (!scene::lets_light(d, m)) continue;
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
      if (d.copied && ray_fields_.at(draw)) {
        last.across = d.shape->triangles;
        const auto& b = d.copied->below.front();
        last.volume = std::abs(b[0] * (b[5] * b[10] - b[6] * b[9]) + b[1] * (b[6] * b[8] - b[4] * b[10]) + b[2] * (b[4] * b[9] - b[5] * b[8]));
        const auto& w = *d.copied->places;
        if (const U size = w.ask->placing->size; size != eval::kNone) {
          const auto& v = w.ask->plan.values.at(size);
          const auto address = [&](const ir::Hash& key) {
            for (U i = 0; i < residents()->size(); ++i)
              if (const auto& of = residents()->key(i); of.layout == rows::kWordsLayout && of.content == key) return residents()->address(i);
            throw std::logic_error("view3d: no resident row column for a field's image");
          };
          last.width = v.width;
          last.sizes = address(w.tables->table(v.table)->part_key(v.column, 0));
          if (const auto* selected = shapes::selection(*d.copied)) last.selected = address(selected->hash);
        }
      }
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
