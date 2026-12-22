#include "palladion/render/coverage2d/rows.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <numbers>
#include <stdexcept>

#include "palladion/render/coverage2d/key.h"
#include "palladion/scene/compose.h"
#include "path_input.h"

namespace palladion::render::coverage2d {
namespace {

std::array<uint64_t, 2> hash(std::span<const uint32_t> words) {
  const Key k = key_detail::murmur128(words, uint32_t(words.size_bytes()), 0);
  return {uint64_t(k[1]) << 32 | k[0], uint64_t(k[3]) << 32 | k[2]};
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
                                opacity, entity] = draw;
  w.add(uint32_t(geometry.kind) | uint32_t(place) << 4 | uint32_t(rule) << 8 | uint32_t(paint) << 12 |
        uint32_t(scene_map.has_value()) << 16 | uint32_t(stroke.has_value()) << 17 | uint32_t(header.has_value()) << 18);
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
  return hash(scratch);
}

// The rows of pixels that a draw can reach, first and last, from its control points; everywhere where that is not finite.
std::array<double, 2> reach(const scene::Draw2& d, const std::optional<scene::OverlayHeader>& header, float px, int height,
                            const CpuResources& resources) {
  scene::Affine2d m;
  if (d.place == scene::Place::InView && header) m = scene::composed_affine(header->transform, d.placement);
  else std::ranges::copy(d.transform, m.begin());
  const double b = -px * m[1], c = -px * m[3], at = .5 * height - px * m[5];
  double low = INFINITY, high = -INFINITY, far = 0;
  const auto point = [&](double x, double y) {
    const double u = b * x, v = c * y, to = u + v;
    low = std::min(low, to), high = std::max(high, to);
    far = std::max(far, std::fabs(u) + std::fabs(v));
  };
  if (d.geometry.path) {
    for (const auto& [x, y] : d.geometry.path->points) point(x, y);
  } else if (const auto* data = resource_data(resources, d.geometry.hash); data && data->points()) {
    const auto& p = *data->points();
    for (uint32_t i = 0; i + 1 < p.size(); i += 2) point(p[i], p[i + 1]);
  }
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
  std::vector<std::vector<uint32_t>> rows(size_t((height + kTile - 1) / kTile), std::vector<uint32_t>(rest.begin(), rest.end()));
  std::vector<uint32_t> scratch;
  for (const auto* d : s.draws) {
    if (!(d->color[3] * d->opacity > 0) || !scene::composed_shows(*d, s.header)) continue;
    const auto [low, high] = reach(*d, s.header, px, height, resources);
    if (low > high || high < 0 || low >= height) continue;
    const auto id = std::bit_cast<std::array<uint32_t, 4>>(digest(*d, s.header, scratch));
    const size_t last = std::min(size_t(high) / kTile, rows.size() - 1);
    for (size_t r = size_t(std::max(low, 0.)) / kTile; r <= last; ++r) rows[r].insert(rows[r].end(), id.begin(), id.end());
  }
  std::vector<std::array<uint64_t, 2>> out;
  for (auto& words : rows) words.push_back(1), out.push_back(hash(words));
  return out;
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
  const auto flat = list(lists.flat), edged = list(lists.edged);
  std::vector<std::array<uint64_t, 2>> out(v.index.size() / lists.tiles_x);
  std::vector<uint32_t> words;
  size_t f = 0, e = 0;
  for (size_t row = 0; row < out.size(); ++row) {
    const size_t end = (row + 1) * lists.tiles_x;
    words.assign(rest.begin(), rest.end());
    // An empty tile is one that neither list names. A flat one is its value: which draws made it is nobody's concern.
    const size_t flats = words.size();
    words.push_back(0);
    for (; f < flat.size() && flat[f] < end; f += 2, ++words[flats]) {
      const auto value = std::span(lists.tiles).subspan(lists.values.first + 5 * size_t(flat[f + 1]), 4);  // not its entity
      words.push_back(flat[f]);
      words.insert(words.end(), value.begin(), value.end());
    }
    // An edged tile's key holds its place.
    for (; e < edged.size() && edged[e] < end; e += 2) {
      const size_t t = edged[e];
      const Record r = v.tile(t);
      const auto entries = r.subspan(r[1] & kHasComplex ? 10 : 2, r[0]);
      words.insert(words.end(), v.index[t].key.begin(), v.index[t].key.end());
      words.push_back(r[0]);
      for (const uint32_t entry : entries)
        for (const float c : step.paints()[entry & kIndexMask].color) words.push_back(std::bit_cast<uint32_t>(c));
    }
    words.push_back(1);
    out[row] = hash(words);
  }
  return out;
}

}  // namespace palladion::render::coverage2d
