// The encoder of every hash of the description (C12 N1, contract NX2; hashes.h states the parts):
// H(domain, parts...) is BLAKE3-256 over the domain string behind its length as 8 little-endian
// bytes, then the parts in order. Public so that a consumer hashing over N1's hashes (N3's frame
// graph) writes the same bytes with no second encoder.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

#include <blake3.h>

#include "palladion/ir/hash.h"

namespace palladion::scene {

static_assert(std::endian::native == std::endian::little, "the parts are written as the host stores them");
static_assert(sizeof(float) == 4);

/// H(domain, parts...): the parts go into BLAKE3 through a buffer of one BLAKE3 chunk (kBuffer
/// bytes, kept in the object), and a part longer than the buffer's room goes to BLAKE3 straight
/// from where it lies, its whole buffers at once, so a part of several chunks (a span of leaf
/// hashes, a path's points) is hashed in BLAKE3's widest SIMD batches. An Encoder never allocates
/// (`tap` aside: when one is given, every byte hashed goes into it too, the domain's length and
/// text first). The hash does not depend on how the parts are cut. Parts: u8; u32 and u64
/// little-endian; f32 as its four bytes, nothing normalised; a hash as its 32 bytes; `hashes` a
/// span of them, one part; `present` an opt's presence byte; `count` a vec's u64 count; `raw`
/// bytes as they are.
class Encoder {
 public:
  explicit Encoder(std::string_view domain, std::vector<std::uint8_t>* tap = nullptr) : tap_(tap) {
    if (tap_) tap_->clear();
    blake3_hasher_init(&h_);
    u64(domain.size());
    raw(domain.data(), domain.size());
  }
  Encoder(const Encoder&) = delete;
  Encoder& operator=(const Encoder&) = delete;
  Encoder& u8(std::uint8_t v) { return raw(&v, 1); }
  Encoder& u32(std::uint32_t v) { return raw(&v, 4); }
  Encoder& u64(std::uint64_t v) { return raw(&v, 8); }
  Encoder& f32(float v) { return raw(&v, 4); }
  template <std::size_t N>
  Encoder& f32s(const std::array<float, N>& v) {
    return raw(v.data(), 4 * N);
  }
  Encoder& hash(const ir::Hash& v) { return raw(v.bytes.data(), v.bytes.size()); }
  /// The hashes in order, each as hash() writes it, as one part.
  Encoder& hashes(std::span<const ir::Hash> v) { return raw(v.data(), v.size() * sizeof(ir::Hash)); }
  Encoder& present(bool p) { return u8(p ? 1 : 0); }
  template <class T>
  Encoder& count(const T& v) {
    return u64(std::uint64_t(v.size()));
  }
  Encoder& raw(const void* p, std::size_t n) {
    if (n == 0) return *this;  // an empty vector's data may be null
    auto* b = static_cast<const std::uint8_t*>(p);
    if (tap_) tap_->insert(tap_->end(), b, b + n);
    if (used_ + n <= kBuffer) {
      std::memcpy(buf_ + used_, b, n);
      used_ += n;
      return *this;
    }
    // The buffer filled and handed over, then the part's whole buffers straight from the part,
    // and its rest into the buffer.
    const std::size_t take = kBuffer - used_;
    std::memcpy(buf_ + used_, b, take);
    blake3_hasher_update(&h_, buf_, kBuffer);
    b += take;
    n -= take;
    const std::size_t whole = n - n % kBuffer;
    if (whole > 0) blake3_hasher_update(&h_, b, whole);
    used_ = n - whole;
    std::memcpy(buf_, b + whole, used_);
    return *this;
  }
  ir::Hash done() {
    blake3_hasher_update(&h_, buf_, used_);
    used_ = 0;
    ir::Hash out;
    blake3_hasher_finalize(&h_, out.bytes.data(), out.bytes.size());
    return out;
  }

  /// The buffer: one BLAKE3 chunk.
  static constexpr std::size_t kBuffer = BLAKE3_CHUNK_LEN;

 private:
  blake3_hasher h_;
  std::uint8_t buf_[kBuffer];
  std::size_t used_ = 0;
  std::vector<std::uint8_t>* tap_;
};

static_assert(sizeof(ir::Hash) == 32, "a span of hashes is its hashes' bytes in order");

}  // namespace palladion::scene
