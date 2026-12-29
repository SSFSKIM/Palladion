#include "palladion/render/coverage2d/streams.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/render/tier0/fixed.h"

namespace palladion::render::coverage2d {
namespace {

void require(bool ok, const char* what) {
  if (!ok) throw std::logic_error(what);
}

TileWork edged(const TileCounts& c) { return {c.entries, c.simple, c.simple ? 1u : 0u, 0, 0}; }
TileWork complex(const TileCounts& c) {
  const uint32_t batches = (c.complex + 31u) / 32;
  return {c.entries, 2 * c.masks, 2 * c.deepest, batches, uint64_t(batches) * c.entries};
}

void add(ListWork& sum, const TileWork& t) {
  sum.entries += t.entries, sum.payload += t.payload, sum.batches += t.batches, sum.batch_entries += t.batch_entries;
  auto& w = sum.worst;
  w.entries = std::max(w.entries, t.entries);
  w.payload = std::max(w.payload, t.payload);
  w.pixel_payload = std::max(w.pixel_payload, t.pixel_payload);
  w.batches = std::max(w.batches, t.batches);
  w.batch_entries = std::max(w.batch_entries, t.batch_entries);
}

}  // namespace

TileWork edged_work(const CpuStep& step, size_t tile) {
  return step.view().index[tile].length ? edged(step.counts()[tile]) : TileWork{};
}

TileWork complex_work(const CpuStep& step, size_t tile) {
  return step.view().index[tile].length ? complex(step.counts()[tile]) : TileWork{};
}

bool one_value(const CpuStep& step, size_t tile) {
  const auto v = step.view();
  if (!v.index[tile].length) return true;
  const TileCounts& c = step.counts()[tile];
  const Paints paints = step.paints();
  return !c.edged && ((paints.gradients.empty() && paints.pictures.empty() && paints.forms.empty() && paints.edges.empty()) || std::ranges::none_of(v.tile(tile).subspan(2, c.entries), [&](uint32_t e) {
    return e < kBorder && !EVEN_PAINT(paints[e & kIndexMask].what);
  }));
}

TileLists tile_lists(const CpuStep& step, const ResidentPlaces* resident) {
  const auto v = step.view();
  TileLists out;
  out.width = uint32_t(v.width), out.height = uint32_t(v.height);
  out.tiles_x = uint32_t((v.width + kTile - 1) / kTile);
  require(v.index.size() == size_t(out.tiles_x) * size_t((v.height + kTile - 1) / kTile), "coverage2d: incomplete directory");

  const Paints paints = step.paints();
  // Levels are drawn by the paints' kernels, which pack an opaque tile as only the paints' records say. Whether some are left
  // is not asked, so that a step with groups has the same records from the front passes.
  // So are colours that are held lower than their alphas: the plain kernels don't know of it.
  out.plain = paints.plain() && !paints.groups && !paints.above;
  out.above = paints.above;
  out.base = paints.base ? uint32_t(paints.size()) + 1 : 0;
  out.nothing = composite_solids({}, paints);
  out.paints = paint_table(paints, (paints.size() + (paints.base ? 1 : 0)) * PAINT_WORDS, resident);

  out.ends = uint32_t((paints.size() + (paints.base ? 1 : 0)) * PAINT_WORDS + out.paints.words.size());
  out.places = out.ends + (paints.groups ? uint64_t(paints.groups->ends.size()) * kEndWords : 0);

  require(out.ends % kEndWords == 0, "coverage2d: the ends lie across the table's words");
  std::vector<uint32_t> flat;
  std::array<std::vector<uint32_t>, 7> with_edges;
  std::array<std::vector<uint32_t>, 5> with_complex;  // edged, few, many, drawn, creased
  std::vector<FlatValue> values;
  Record last;  // the entries behind the last value
  const auto kind_of = [&](uint32_t entry, size_t tile) -> size_t {
    if (entry >= kBorder)
      return ((entry & ~kBorder) >> kBorderShift) == 2 && BLEND_FURTHER(paints.groups->ends[entry & kEndMask].blend) ? 3 : 0;
    const Paint& p = paints[entry & kIndexMask];
    if (PAINT_GROWS(p.what)) return 1;
    if (PAINT_DRAWN(p.what)) return 3;
    if (!(p.what & PAINT_RARE)) return 0;
    const bool gradient = p.kind() == PAINT_LINEAR || p.kind() == PAINT_RADIAL;
    return PAINT_LEAN(p.what) || (gradient && even_gradient(p.what, paints.gradients[p.gradient], uint32_t(tile) % out.tiles_x, uint32_t(tile) / out.tiles_x)) ? 1 : 2;
  };
  const bool some = std::ranges::any_of(paints.draws, [](const Paint& p) { return p.what & PAINT_RARE || PAINT_DRAWN(p.what); }) ||
                    (paints.groups && std::ranges::any_of(paints.groups->ends, [](const LevelEnd& e) { return BLEND_FURTHER(e.blend); }));
  const bool creases = std::ranges::any_of(paints.nets, [](const PlacedNet& n) { return n.creases != 0; });
  out.tiles.reserve(v.index.size() + 64);
  for (size_t t = 0; t < v.index.size(); ++t) {
    const Index& ix = v.index[t];
    if (!ix.length) {
      out.tiles.push_back(uint32_t(t));
      continue;
    }
    const TileCounts& c = step.counts()[t];
    if (one_value(step, t)) {
      const Record entries = v.tile(t).subspan(2, c.entries);
      if (values.empty() || !std::ranges::equal(entries, last)) {
        values.push_back(composite_solids(entries, paints));
        last = entries;
      }
      flat.insert(flat.end(), {uint32_t(t), uint32_t(values.size() - 1)});
      continue;
    }
    if (c.levels > kMostLevels)
      throw std::invalid_argument("coverage2d: " + std::to_string(c.levels) + " levels of groups at one place; at most " +
                                  std::to_string(kMostLevels) + " can be drawn");
    const Record r = v.tile(t);
    size_t kind = paints.above ? 3 : c.levels > 1;
    const Record entries = r.subspan(r[1] & kHasComplex ? 10 : 2, r[0]);
    bool grows = false;
    if (some)
      for (const uint32_t entry : entries) kind = std::max(kind, kind_of(entry, t)), grows |= entry < kBorder && PAINT_GROWS(paints[entry & kIndexMask].what);
    if (kind == 2 && grows) kind = 3;
    const bool creased = creases && std::ranges::any_of(entries, [&](uint32_t e) {
      if (e >= kBorder || !paints[e & kIndexMask].net) return false;
      const Paint& p = paints[e & kIndexMask];
      const PlacedNet& net = paints.nets[p.net - 1];
      const uint32_t x = uint32_t(t) % out.tiles_x, y = uint32_t(t) / out.tiles_x;
      return net.creased_in(net.shared(p.what), x, y, x, y);
    });
    const uint32_t lit = !creased && kind == 3 && c.entries == 1 && !c.edged && r[2] < kBorder ? DIRECT_FORM(paints[r[2] & kIndexMask].what) : 0;
    auto& list = with_edges[creased ? 6 : lit == FORM_SIMPLE ? 4 : lit == FORM_BRUSH ? 5 : kind];
    list.insert(list.end(), {uint32_t(t), ix.offset});
    add(out.edged_work, edged(c));
    if (c.complex) {
      auto& also = with_complex[creased ? 4 : kind];
      also.insert(also.end(), {uint32_t(t), ix.offset});
      add(out.complex_work, complex(c));
    }
    if (kind) {
      const uint64_t n = std::max(uint32_t(c.levels), kFewLevels) * (c.entries + (c.complex ? complex(c).batch_entries : 0));
      out.level_entries += n, out.most_level_entries = std::max(out.most_level_entries, n);
    }
  }
  out.empty = {0, uint32_t(out.tiles.size())};
  const auto append = [&](std::span<const uint32_t> words, size_t each) {
    const TileList list{uint32_t(out.tiles.size()), uint32_t(words.size() / each)};
    out.tiles.insert(out.tiles.end(), words.begin(), words.end());
    return list;
  };
  out.flat = append(flat, 2);
  std::vector<uint32_t> value_words(values.size() * 5);
  if (!values.empty()) std::memcpy(value_words.data(), values.data(), values.size() * sizeof(FlatValue));
  out.values = append(value_words, 5);
  std::vector<uint32_t> stored((v.index.size() + 31) / 32 * 2);
  for (const auto& list : with_edges)
    for (size_t k = 0; k < list.size(); k += 2) stored[list[k] / 32 * 2] |= 1u << (list[k] % 32);
  for (size_t k = 2; k < stored.size(); k += 2) stored[k + 1] = stored[k - 1] + uint32_t(std::popcount(stored[k - 2]));
  out.stored = append(stored, 2);
  out.edged = append(with_edges[0], 2), out.few = append(with_edges[1], 2), out.many = append(with_edges[2], 2), out.drawn = append(with_edges[3], 2);
  out.lit = append(with_edges[4], 2), out.brush = append(with_edges[5], 2), out.creased = append(with_edges[6], 2);
  out.complex = append(with_complex[0], 2), out.few_complex = append(with_complex[1], 2), out.many_complex = append(with_complex[2], 2), out.drawn_complex = append(with_complex[3], 2), out.creased_complex = append(with_complex[4], 2);
  return out;
}

StreamBytes stream_bytes(const TileLists& lists, const CpuStep& step) {
  return {lists.tiles.size() * 4, step.view().words.size_bytes(), (size_t(lists.places) + lists.paints.picture_words()) * 4};
}

void write_streams(const TileLists& lists, const CpuStep& step, std::span<std::byte> tiles, std::span<std::byte> words,
                   std::span<std::byte> paints) {
  const auto n = stream_bytes(lists, step);
  if (tiles.size() < n.tiles || words.size() < n.words || paints.size() < n.paints)
    throw std::invalid_argument("coverage2d: short stream");
  if (n.tiles) std::memcpy(tiles.data(), lists.tiles.data(), n.tiles);
  if (n.words) std::memcpy(words.data(), step.view().words.data(), n.words);
  std::byte* at = paints.data();
  const Paints from = step.paints();
  const auto put = [&](const void* row, size_t bytes) {
    if (bytes) std::memcpy(at, row, bytes);
    at += bytes;
  };
  for (const Paint& p : from.draws) {
    const auto row = paint_row(p, from, lists.paints);
    put(row.data(), sizeof row);
  }
  if (from.base) {
    std::array<uint32_t, PAINT_WORDS> row{};
    std::ranges::copy(*from.base, row.begin());
    put(row.data(), sizeof row);
  }
  put(lists.paints.words.data(), lists.paints.words.size() * 4);
  if (from.groups)
    for (const LevelEnd& e : from.groups->ends) {
      const std::array<uint32_t, kEndWords> row{e.fixed, std::bit_cast<uint32_t>(e.opacity), e.blend | uint32_t(e.mask) << 8, e.above ? 1u : 0u};
      put(row.data(), sizeof row);
    }
  lists.paints.put_pictures(at);
}

}  // namespace palladion::render::coverage2d
