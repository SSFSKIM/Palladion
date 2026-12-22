#include "palladion/render/coverage2d/rows.h"

#include <bit>
#include <stdexcept>

#include "palladion/render/coverage2d/key.h"

namespace palladion::render::coverage2d {
namespace {

std::array<uint64_t, 2> hash(std::span<const uint32_t> words) {
  const Key k = key_detail::murmur128(words, uint32_t(words.size_bytes()), 0);
  return {uint64_t(k[1]) << 32 | k[0], uint64_t(k[3]) << 32 | k[2]};
}

}  // namespace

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
