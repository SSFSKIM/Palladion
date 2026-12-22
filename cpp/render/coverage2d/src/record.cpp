#include "palladion/render/coverage2d/record.h"

#include <algorithm>
#include <stdexcept>

namespace palladion::render::coverage2d {
namespace {
void require(bool valid) {
  if (!valid) throw std::invalid_argument("invalid coverage2d record");
}

size_t prefix(Record r) {
  require(r.size() >= 2 && r[0] && !(r[1] & ~(kHasComplex | kExtensions | kSampled)));
  const size_t n = 2 + (r[1] & kHasComplex ? 8 : 0);
  require(n + size_t(r[0]) * (r[1] & kExtensions ? 2 : 1) <= r.size());
  return n;
}
}  // namespace

Record Coverage::tile(size_t i) const {
  require(i < index.size());
  auto& t = index[i];
  require(t.offset <= words.size() && t.length <= words.size() - t.offset);
  return words.subspan(t.offset, t.length);
}

std::vector<uint32_t> canonical(Record r) {
  if (r.empty()) return {};
  const size_t start = prefix(r), n = r[0];
  size_t ne = 0;
  for (auto entry : r.subspan(start, n)) {
    if (entry >= kBorder) require((entry & ~kBorder) >> kBorderShift <= 2);
    else ne += entry >> 31;
  }
  const bool block = r[1] & kHasComplex;
  require(block == (ne >= (r[1] & kSampled ? 1 : 2)));
  const size_t tables = start + n * (r[1] & kExtensions ? 2 : 1);
  require(ne <= (r.size() - tables) / 8);
  std::vector<uint32_t> out(r.begin(), r.begin() + tables);
  for (size_t e = 0; e < ne; ++e) {
    size_t rows = out.size();
    out.resize(rows + 16);
    for (size_t c = 0; c < 8; ++c) {
      size_t ch = r[tables + 8 * e + c];
      if (!ch) continue;
      require(ch >= tables + ne * 8 && ch + 2 <= r.size());
      const uint32_t x = r[ch], y = r[ch + 1];
      require(!((x & (x >> 16)) | (y & (y >> 16))));
      out[rows + 2 * c] = x;
      out[rows + 2 * c + 1] = y;
      size_t p = ch + 2;
      const uint32_t met = (x >> 16) | (y & 0xffff0000u);
      for (unsigned q = 0; q < 32; ++q) {
        if (!((met >> q) & 1)) continue;
        bool complex = block && ((r[2 + c] >> q) & 1);
        require(p + 1 + complex <= r.size());
        if (!complex) require((r[p] >> 17) <= 15 && (r[p] & 0x1ffffu) <= 65536);
        out.push_back(r[p++]);
        if (complex) out.push_back(r[p++]);
      }
    }
  }
  return out;
}

std::optional<std::vector<uint32_t>> rebase(Coverage reference, Coverage current, size_t tile) {
  if (reference.width != current.width || reference.height != current.height ||
      tile >= reference.index.size() || tile >= current.index.size() ||
      reference.index[tile].key != current.index[tile].key ||
      reference.index[tile].key == Key{}) return std::nullopt;  // zero: written without keys, proves nothing
  auto old = reference.tile(tile), now = current.tile(tile);
  if (old.empty() || now.empty()) return std::nullopt;
  const size_t start = prefix(old);
  if (prefix(now) != start || now[0] != old[0] || now[1] != old[1]) return std::nullopt;
  std::vector<uint32_t> copy(old.begin(), old.end());
  for (size_t j = start; j < start + old[0]; ++j) {
    if ((old[j] ^ now[j]) & ~(now[j] >= kBorder ? kGroupMask : kIndexMask)) return std::nullopt;
    copy[j] = now[j];
  }
  if (old[1] & kExtensions)
    for (size_t j = start + old[0]; j < start + 2 * size_t(old[0]); ++j) {
      if (!old[j] != !now[j]) return std::nullopt;
      copy[j] = now[j];
    }
  return copy;
}

}  // namespace palladion::render::coverage2d
