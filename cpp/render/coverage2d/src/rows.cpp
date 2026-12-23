#include "palladion/render/coverage2d/rows.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <numbers>
#include <stdexcept>

#include "palladion/render/coverage2d/image.h"
#include "palladion/render/coverage2d/key.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/scene/compose.h"
#include "path_input.h"

namespace palladion::render::coverage2d {
namespace {

std::array<uint64_t, 2> hash(std::span<const uint32_t> words) {
  const Key k = key_detail::murmur128(words, uint32_t(words.size_bytes()), 0);
  return {uint64_t(k[1]) << 32 | k[0], uint64_t(k[3]) << 32 | k[2]};
}

// splitmix64's: one to one.
uint64_t mixed(uint64_t v) {
  v += 0x9e3779b97f4a7c15u;
  v = (v ^ (v >> 30)) * 0xbf58476d1ce4e5b9u;
  v = (v ^ (v >> 27)) * 0x94d049bb133111ebu;
  return v ^ (v >> 31);
}

struct Words {
  std::vector<uint32_t>& to;
  void add(uint32_t v) { to.push_back(v); }
  void add(float v) { to.push_back(std::bit_cast<uint32_t>(v)); }
  void add(double v) {
    const auto b = std::bit_cast<uint64_t>(v);
    to.push_back(uint32_t(b)), to.push_back(uint32_t(b >> 32));
  }
  void add(const ir::Hash& h) {
    std::array<uint32_t, 8> w;
    static_assert(sizeof w == sizeof h.bytes);
    std::memcpy(w.data(), h.bytes.data(), sizeof w);
    to.insert(to.end(), w.begin(), w.end());
  }
  void all(const auto& values) {
    for (const auto v : values) add(v);
  }
};

// Everything a draw's pixels depend on beside the frame's size: the values it was given, not what they compose to.
std::array<uint64_t, 2> digest(const scene::Draw2& draw, const std::optional<scene::OverlayHeader>& header,
                               std::vector<uint32_t>& scratch) {
  scratch.clear();
  Words w{scratch};
  // Every field by name: one added to scene::Draw2 stops the build here. The entity is no pixel's.
  [[maybe_unused]] const auto& [geometry, place, transform, scene_map, placement, rule, stroke, width_in_view, paint, color,
                                opacity, gradient, picture, blend, entity] = draw;
  w.add(uint32_t(geometry.kind) | uint32_t(place) << 4 | uint32_t(rule) << 8 | uint32_t(paint) << 12 |
        uint32_t(scene_map.has_value()) << 16 | uint32_t(stroke.has_value()) << 17 | uint32_t(header.has_value()) << 18 |
        uint32_t(blend) << 20);
  w.add(geometry.hash);
  if (place == scene::Place::InView) {
    w.all(placement), w.add(width_in_view);
    if (header) w.all(header->transform), w.add(header->stroke_scale);
  }
  w.all(transform);
  if (scene_map) w.all(*scene_map);
  if (stroke) {
    const auto& [width, join, cap, miter] = *stroke;
    w.add(width), w.add(uint32_t(join)), w.add(uint32_t(cap)), w.add(miter);
  }
  w.all(color), w.add(opacity);
  if (gradient) {
    const auto& [stops, spread, own, from, to, from_radius, to_radius] = *gradient;
    w.add(stops->hash), w.add(uint32_t(spread));
    w.all(own), w.all(from), w.all(to), w.add(from_radius), w.add(to_radius);
  }
  if (picture) {
    const auto& [soft, image, own, tinted, inverse, pixelated] = *picture;
    w.add(soft ? soft->hash : image), w.all(own), w.add(uint32_t(tinted) | uint32_t(inverse) << 1 | uint32_t(pixelated) << 2);
  }
  return hash(scratch);
}

// The rows of pixels that a draw can reach, first and last, from its control points; everywhere where that is not finite.
std::array<double, 2> reach(const scene::Draw2& d, const std::optional<scene::OverlayHeader>& header, float px, int width, int height,
                            const CpuResources& resources) {
  scene::Affine2d m;
  if (d.place == scene::Place::InView && header) m = scene::composed_affine(header->transform, d.placement);
  else std::ranges::copy(d.transform, m.begin());
  if (d.geometry.kind == scene::GeometryRef::Kind::Whole) {
    const auto box = picture_box(d, to_pixels(d, header, px, width, height), resources);
    if (!box) return {1, 0};
    return std::isfinite((*box)[1]) && std::isfinite((*box)[3]) ? std::array{(*box)[1], (*box)[3]} : std::array<double, 2>{0, double(height)};
  }
  const double b = -px * m[1], c = -px * m[3], at = .5 * height - px * m[5];
  std::array<double, 4> lows, highs, fars{};  // four points at once
  lows.fill(INFINITY), highs.fill(-INFINITY);
  const auto over = [&](const auto* xy, size_t points) {
    const auto point = [&](size_t i, size_t lane) {
      const double u = b * double(xy[2 * i]), v = c * double(xy[2 * i + 1]), to = u + v, size = std::fabs(u) + std::fabs(v);
      lows[lane] = to < lows[lane] ? to : lows[lane];
      highs[lane] = to > highs[lane] ? to : highs[lane];
      fars[lane] = size > fars[lane] ? size : fars[lane];
    };
    size_t i = 0;
    for (; i + 4 <= points; i += 4)
      for (size_t lane = 0; lane < 4; ++lane) point(i + lane, lane);
    for (; i < points; ++i) point(i, i % 4);
  };
  if (d.geometry.path) {
    static_assert(sizeof(scene::Vec2) == 2 * sizeof(float));
    if (!d.geometry.path->points.empty()) over(d.geometry.path->points.front().data(), d.geometry.path->points.size());
  } else if (const auto* data = resource_data(resources, d.geometry.hash); data && data->points()) {
    static_assert(std::endian::native == std::endian::little);  // as the package holds them
    over(data->points()->data(), data->points()->size() / 2);
  }
  double low = std::ranges::min(lows), high = std::ranges::max(highs);
  const double far = std::ranges::max(fars);
  if (low > high) return {1, 0};  // no point: it draws nothing
  double out = .125 + 0x1p-18 * (far + std::fabs(at));  // the grid, the flattening, and binary32 on the way there
  if (d.stroke) {
    const double miter = d.stroke->join == schema::LineJoin::Miter ? std::max(1.f, d.stroke->miter_limit) : 1;
    const double cap = d.stroke->cap == schema::LineCap::Square ? std::numbers::sqrt2 : 1;
    out += .5 * px * std::fabs(scene::composed_width_d(d, header)) * std::max(miter, cap);
  }
  low += at - out, high += at + out;
  return std::isfinite(low) && std::isfinite(high) ? std::array{low, high} : std::array<double, 2>{0, double(height)};
}

}  // namespace

std::vector<std::array<uint64_t, 2>> row_hashes(const scene::FrameDescription& frame, size_t step, int width, int height,
                                                const CpuResources& resources, std::span<const uint32_t> rest) {
  const auto& s = *frame.overlay.at(step);
  const float px = float(width) / frame.view->frame_size[0];
  std::vector<uint32_t> scratch(rest.begin(), rest.end());
  if (s.base) Words{scratch}.all(base_colour(*s.base));
  scratch.push_back(2 + 2 * s.over_scene);  // the tiles' words end in 1
  std::vector<std::array<uint64_t, 2>> rows(size_t((height + kTile - 1) / kTile), hash(scratch));
  // A draw in groups has them in its hash: which they are, their values, and whether it is their picture, clip or mask.
  struct Open {
    const scene::DrawGroup* group;
    std::array<uint64_t, 2> id;
    bool masks(size_t draw) const { return group->mask != scene::MaskKind::None && draw >= group->mask_first; }
  };
  std::vector<Open> open;
  size_t next = 0;
  for (size_t i = 0; i < s.draws.size(); ++i) {
    const auto* d = s.draws[i];
    while (!open.empty() && open.back().group->last <= i) open.pop_back();
    for (; next < s.groups.size() && s.groups[next].first <= i; ++next) {
      const auto& g = s.groups[next];
      if (g.last <= i) continue;
      const auto& [first, last, mask_first, mask, clipped, isolate, blend, opacity] = g;  // each field by name
      scratch = {uint32_t(next), uint32_t(mask), clipped, isolate, uint32_t(blend), std::bit_cast<uint32_t>(opacity), !open.empty()};
      if (!open.empty()) {
        const auto& [around, id] = open.back();
        scratch.push_back(open.back().masks(i));
        for (const uint64_t v : id) scratch.insert(scratch.end(), {uint32_t(v), uint32_t(v >> 32)});
      }
      open.push_back({&g, hash(scratch)});
    }
    const bool clip = !open.empty() && open.back().group->clipped && open.back().group->first == i;
    if ((!(d->color[3] * d->opacity > 0) && !clip) || !scene::composed_shows(*d, s.header)) continue;
    const auto [low, high] = reach(*d, s.header, px, width, height, resources);
    if (low > high || high < 0 || low >= height) continue;
    auto id = digest(*d, s.header, scratch);
    if (!open.empty())
      for (size_t k = 0; k < 2; ++k) id[k] = mixed(mixed(id[k]) ^ open.back().id[k]) + 2 * open.back().masks(i) + clip;
    const size_t last = std::min(size_t(std::min(high, double(height))) / kTile, rows.size() - 1);
    for (size_t r = size_t(std::max(low, 0.)) / kTile; r <= last; ++r)
      for (size_t k = 0; k < 2; ++k) rows[r][k] = mixed(rows[r][k] ^ id[k]);  // in paint order
  }
  return rows;
}

std::vector<std::array<uint64_t, 2>> row_hashes(size_t rows, std::span<const uint32_t> rest) {
  std::vector<uint32_t> words(rest.begin(), rest.end());
  words.push_back(0);  // a drawn step's words end in 1
  return {rows, hash(words)};
}

std::vector<std::array<uint64_t, 2>> row_hashes(const TileLists& lists, const CpuStep& step, std::span<const uint32_t> rest) {
  if (!step.keyed()) throw std::logic_error("coverage2d: the rows of a step drawn without keys");
  const Coverage v = step.view();
  const auto list = [&](const TileList& l) { return std::span(lists.tiles).subspan(l.first, 2 * size_t(l.count)); };
  const auto flat = list(lists.flat);
  const std::array edged{list(lists.edged), list(lists.few), list(lists.many)};
  std::vector<std::array<uint64_t, 2>> out(v.index.size() / lists.tiles_x);
  const Paints paints = step.paints();
  std::vector<uint32_t> words;
  size_t f = 0;
  std::array<size_t, 3> e{};
  for (size_t row = 0; row < out.size(); ++row) {
    const size_t end = (row + 1) * lists.tiles_x;
    words.assign(rest.begin(), rest.end());
    if (paints.base) words.insert(words.end(), paints.base->begin(), paints.base->end());
    // An empty tile is one that neither list names. A flat one is its value: which draws made it is nobody's concern.
    const size_t flats = words.size();
    words.push_back(0);
    for (; f < flat.size() && flat[f] < end; f += 2, ++words[flats]) {
      const auto value = std::span(lists.tiles).subspan(lists.values.first + 5 * size_t(flat[f + 1]), 4);  // not its entity
      words.push_back(flat[f]);
      words.insert(words.end(), value.begin(), value.end());
    }
    // An edged tile's key holds its place.
    for (size_t k = 0; k < edged.size(); ++k)
     for (; e[k] < edged[k].size() && edged[k][e[k]] < end; e[k] += 2) {
      const size_t t = edged[k][e[k]];
      const Record r = v.tile(t);
      const auto entries = r.subspan(r[1] & kHasComplex ? 10 : 2, r[0]);
      words.insert(words.end(), v.index[t].key.begin(), v.index[t].key.end());
      words.push_back(r[0]);
      for (const uint32_t entry : entries) {
        if (entry >= kBorder) {  // what kind it is, the key holds
          if ((entry & ~kBorder) >> kBorderShift != 2) continue;
          const auto& [fixed, opacity, blend, mask] = paints.groups->ends[entry & kEndMask];
          words.insert(words.end(), {std::bit_cast<uint32_t>(opacity), blend | uint32_t(mask) << 4});
          continue;
        }
        const Paint& p = paints[entry & kIndexMask];
        for (const float c : p.color) words.push_back(std::bit_cast<uint32_t>(c));
        words.push_back(p.what);
        if (p.kind() == PAINT_SOLID) continue;
        if (p.kind() == PAINT_PICTURE || p.kind() == PAINT_IMAGE) {
          const PlacedPicture& at = paints.pictures[p.gradient];
          words.insert(words.end(), at.place.begin(), at.place.end());
          for (const auto& copy : at.copies) if (copy) Words{words}.add(copy->name);
          for (const auto& cells : {at.kept, at.narrow}) Words{words}.add(cells ? cells->name : ir::Hash{});
          continue;
        }
        const PlacedGradient& g = paints.gradients[p.gradient];
        for (const float f : g.form) words.push_back(std::bit_cast<uint32_t>(f));
        words.push_back(std::bit_cast<uint32_t>(g.reach));
        words.insert(words.end(), g.place.begin(), g.place.end());
        Words{words}.add(g.list->stops);
      }
    }
    words.push_back(1);
    out[row] = hash(words);
  }
  return out;
}

}  // namespace palladion::render::coverage2d
