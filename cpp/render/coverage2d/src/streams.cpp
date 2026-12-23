#include "palladion/render/coverage2d/streams.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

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
  return !c.edged && (paints.gradients.empty() || std::ranges::none_of(v.tile(tile).subspan(2, c.entries), [&](uint32_t e) {
    return paints[e & kIndexMask].kind() != PAINT_SOLID;
  }));
}

TileLists tile_lists(const CpuStep& step) {
  const auto v = step.view();
  TileLists out;
  out.width = uint32_t(v.width), out.height = uint32_t(v.height);
  out.tiles_x = uint32_t((v.width + kTile - 1) / kTile);
  require(v.index.size() == size_t(out.tiles_x) * size_t((v.height + kTile - 1) / kTile), "coverage2d: incomplete directory");

  const Paints paints = step.paints();
  out.plain = paints.plain();
  out.base = paints.base ? uint32_t(paints.size()) + 1 : 0;
  out.nothing = composite_solids({}, paints);
  out.paints = paint_table(paints.gradients, (paints.size() + (paints.base ? 1 : 0)) * PAINT_WORDS);

  std::vector<uint32_t> flat, with_edges, with_complex;
  std::vector<FlatValue> values;
  Record last;  // the entries behind the last value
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
    with_edges.insert(with_edges.end(), {uint32_t(t), ix.offset});
    add(out.edged_work, edged(c));
    if (c.complex) {
      with_complex.insert(with_complex.end(), {uint32_t(t), ix.offset});
      add(out.complex_work, complex(c));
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
  out.edged = append(with_edges, 2);
  out.complex = append(with_complex, 2);
  return out;
}

StreamBytes stream_bytes(const TileLists& lists, const CpuStep& step) {
  return {lists.tiles.size() * 4, step.view().words.size_bytes(), lists.paints.words.size() * 4 + (step.paints().size() + (lists.base ? 1 : 0)) * PAINT_WORDS * 4};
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
    const auto row = paint_row(p, from.gradients, lists.paints);
    put(row.data(), sizeof row);
  }
  if (from.base) {
    std::array<uint32_t, PAINT_WORDS> row{};
    std::ranges::copy(*from.base, row.begin());
    put(row.data(), sizeof row);
  }
  put(lists.paints.words.data(), lists.paints.words.size() * 4);
}

}  // namespace palladion::render::coverage2d
