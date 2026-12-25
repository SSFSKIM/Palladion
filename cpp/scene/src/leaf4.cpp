#include "palladion/scene/leaf4.h"

#include <algorithm>
#include <cstring>

#include "blake3_many.h"
#include "palladion/scene/encoder.h"

namespace palladion::scene {

namespace {

struct Key {
  std::uint8_t bytes[32];
  std::uint32_t words[8];
  Key() {
    blake3_hasher h;
    blake3_hasher_init(&h);
    blake3_hasher_update(&h, kDraw2Leaf4Domain.data(), kDraw2Leaf4Domain.size());
    blake3_hasher_finalize(&h, bytes, 32);
    for (int k = 0; k < 8; ++k)
      words[k] = std::uint32_t(bytes[4 * k]) | std::uint32_t(bytes[4 * k + 1]) << 8 |
                 std::uint32_t(bytes[4 * k + 2]) << 16 | std::uint32_t(bytes[4 * k + 3]) << 24;
  }
};

const Key& key() {
  static const Key k;
  return k;
}

void put_u32(std::uint8_t* p, std::uint32_t v) {
  const std::uint8_t le[4] = {std::uint8_t(v), std::uint8_t(v >> 8), std::uint8_t(v >> 16), std::uint8_t(v >> 24)};
  std::memcpy(p, le, 4);
}

/// Leaf `leaf`'s padded bytes at `p` (room for the largest leaf: 4 + 4 * (4 + kRecordMax), rounded
/// up to a block); their length.
std::size_t stage_leaf(std::size_t records, std::size_t leaf, const RecordEncoder& encode, std::uint8_t* p) {
  const std::size_t first = leaf * kLeafRecords, count = std::min(kLeafRecords, records - first);
  std::size_t o = 4;
  put_u32(p, std::uint32_t(count));
  for (std::size_t r = first; r < first + count; ++r) {
    const std::size_t len = encode(r, p + o + 4);
    put_u32(p + o, std::uint32_t(len));
    o += 4 + len;
  }
  const std::size_t padded = (o + 63) / 64 * 64;
  std::memset(p + o, 0, padded - o);
  return padded;
}

constexpr std::size_t kLeafMax = (4 + kLeafRecords * (4 + kRecordMax) + 63) / 64 * 64;

Hash public_keyed(const std::uint8_t* p, std::size_t bytes) {
  blake3_hasher h;
  blake3_hasher_init_keyed(&h, key().bytes);
  blake3_hasher_update(&h, p, bytes);
  Hash r;
  blake3_hasher_finalize(&h, r.bytes.data(), 32);
  return r;
}

}  // namespace

std::size_t encode_draw2(const Draw2& d, std::uint8_t* out) {
  std::uint8_t* q = out;
  const auto put = [&q](const void* s, std::size_t k) {
    std::memcpy(q, s, k);
    q += k;
  };
  *q++ = std::uint8_t(d.geometry.kind);
  put(d.geometry.hash.bytes.data(), 32);
  *q++ = std::uint8_t(d.place);
  if (d.place == Place::InView) {
    put(d.placement.data(), 48);
  } else {
    put(d.transform.data(), 24);
    if (d.place == Place::Own) {
      const Affine2 m = d.scene_map ? *d.scene_map : Affine2{};
      put(m.data(), 24);
    }
  }
  *q++ = rule_byte(d);
  *q++ = d.stroke ? 1 : 0;
  if (d.stroke) {
    if (d.place == Place::InView)
      put(&d.width_in_view, 8);
    else
      put(&d.stroke->width, 4);
    *q++ = std::uint8_t(d.stroke->join);
    *q++ = std::uint8_t(d.stroke->cap);
    put(&d.stroke->miter_limit, 4);
  }
  *q++ = paint_byte(d);
  put(d.color.data(), 16);
  put(&d.opacity, 4);
  if (d.brightness != 1) put(&d.brightness, 4);
  if (d.gradient) {
    const Gradient& g = *d.gradient;
    const Hash stops = g.stops ? g.stops->hash : Hash{};
    put(stops.bytes.data(), 32);
    *q++ = spread_byte(g);
    put(g.place.data(), 48);
    put(g.from.data(), 16);
    put(g.to.data(), 16);
    put(&g.from_radius, 8);
    put(&g.to_radius, 8);
    if (g.grain.strength != 0) put(g.grain.hash.bytes.data(), 32);
  }
  if (d.picture) {
    put((d.picture->soft ? d.picture->soft->hash : d.picture->image).bytes.data(), 32);
    *q++ = picture_byte(*d.picture);
    put(d.picture->place.data(), 48);
    if (d.picture->kept != 0) put(&d.picture->kept, 4);
  }
  if (d.field) put(d.field->hash.bytes.data(), 32);
  if (d.form) put(d.form->hash.bytes.data(), 32);
  if (d.shader) put(d.shader->hash.bytes.data(), 32);
  if (d.edge) put(d.edge->hash.bytes.data(), 32);
  if (d.rest) put(d.rest->hash.bytes.data(), 32);
  return std::size_t(q - out);
}

Hash leaf4(std::size_t records, std::size_t leaf, const RecordEncoder& encode, Bytes* preimage) {
  std::uint8_t buf[kLeafMax];
  const std::size_t n = stage_leaf(records, leaf, encode, buf);
  if (preimage) preimage->assign(buf, buf + n);
  return public_keyed(buf, n);
}

Hash draw2_list_hash(std::string_view domain, std::size_t records, const RecordEncoder& encode, Bytes* preimage) {
  const std::size_t leaves = leaf4_count(records);
  std::vector<Hash> q(leaves);
  for (std::size_t l = 0; l < leaves; ++l) q[l] = leaf4(records, l, encode);
  std::vector<Hash> groups(leaf_groups(leaves));
  for (std::size_t g = 0; g < groups.size(); ++g)
    groups[g] = leaf_group_hash(std::span<const Hash>(q).subspan(g * kLeafGroup, std::min(kLeafGroup, leaves - g * kLeafGroup)));
  return list_root(domain, leaves, groups, preimage);
}

Leaf4Hasher::Leaf4Hasher(Route route) : route_(route), degree_(std::max<std::size_t>(1, blake3_simd_degree())) {
  scratch_.resize(kLeafMax);
}

void Leaf4Hasher::stage(std::size_t records, std::size_t leaf, std::size_t slot, const RecordEncoder& encode,
                        Hash* out) {
  ++counts_.leaves;
  const std::size_t n = stage_leaf(records, leaf, encode, scratch_.data());
  const bool short_last = (leaf + 1) * kLeafRecords > records;
  if (route_ == Route::Public || short_last || n > kChunkBytes) {
    ++(route_ == Route::Public ? counts_.public_route : short_last ? counts_.public_short : counts_.public_large);
    out[slot] = public_keyed(scratch_.data(), n);
    return;
  }
  Bucket& b = buckets_[n / 64];
  b.bytes.insert(b.bytes.end(), scratch_.begin(), scratch_.begin() + std::ptrdiff_t(n));
  b.at.push_back(slot);
}

void Leaf4Hasher::flush(std::size_t blocks, bool all, Hash* out) {
  Bucket& b = buckets_[blocks];
  const std::size_t have = b.at.size();
  std::size_t take = all ? have : have / degree_ * degree_;
  if (take == 0) return;
  const std::size_t size = 64 * blocks;
  if (take == 1) {  // alone at its block count: the public hasher, the same value
    ++counts_.public_alone;
    out[b.at[0]] = public_keyed(b.bytes.data(), size);
  } else {
    ptrs_.resize(take);
    for (std::size_t k = 0; k < take; ++k) ptrs_[k] = b.bytes.data() + size * k;
    many_out_.resize(32 * take);
    namespace F = blake3_flags;
    blake3_hash_many(ptrs_.data(), take, blocks, key().words, 0, false, F::kKeyedHash, F::kChunkStart,
                     F::kChunkEnd | F::kRoot, many_out_.data());
    for (std::size_t k = 0; k < take; ++k) std::memcpy(out[b.at[k]].bytes.data(), many_out_.data() + 32 * k, 32);
    counts_.many += take;
    ++counts_.many_calls;
  }
  // The remainder (fewer than the SIMD width) waits for the next window.
  b.bytes.erase(b.bytes.begin(), b.bytes.begin() + std::ptrdiff_t(size * take));
  b.at.erase(b.at.begin(), b.at.begin() + std::ptrdiff_t(take));
}

void Leaf4Hasher::hash(std::size_t records, std::span<const std::size_t> leaves, const RecordEncoder& encode,
                       Hash* out) {
  // Nothing staged survives a call: an encoder that threw left its leaves behind (capacity kept).
  for (Bucket& b : buckets_) {
    b.bytes.clear();
    b.at.clear();
  }
  constexpr std::size_t kWindowLeaves = kWindowRecords / kLeafRecords;
  for (std::size_t w = 0; w < leaves.size(); w += kWindowLeaves) {
    const std::size_t end = std::min(leaves.size(), w + kWindowLeaves);
    for (std::size_t x = w; x < end; ++x) stage(records, leaves[x], x, encode, out);
    for (std::size_t blocks = 1; blocks <= kChunkBytes / 64; ++blocks) flush(blocks, false, out);
  }
  for (std::size_t blocks = 1; blocks <= kChunkBytes / 64; ++blocks) flush(blocks, true, out);
}

std::size_t Leaf4Hasher::bytes() const {
  std::size_t b = sizeof(*this) + scratch_.capacity() + ptrs_.capacity() * sizeof(const std::uint8_t*) +
                  many_out_.capacity();
  for (const Bucket& k : buckets_) b += k.bytes.capacity() + k.at.capacity() * sizeof(std::size_t);
  return b;
}

void Leaf4Hasher::hash_all(std::size_t records, const RecordEncoder& encode, Hash* out) {
  std::vector<std::size_t> all(leaf4_count(records));
  for (std::size_t l = 0; l < all.size(); ++l) all[l] = l;
  hash(records, all, encode, out);
}

}  // namespace palladion::scene
