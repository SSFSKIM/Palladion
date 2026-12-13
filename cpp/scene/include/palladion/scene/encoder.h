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
#include <string_view>
#include <vector>

#include <blake3.h>

#include "palladion/ir/hash.h"

namespace palladion::scene {

static_assert(std::endian::native == std::endian::little, "the parts are written as the host stores them");
static_assert(sizeof(float) == 4);

/// H(domain, parts...): the parts go into BLAKE3 in whole pieces of kPiece bytes (sixteen
/// 1 KiB chunks, the widest SIMD batch BLAKE3 hashes at once) and the rest at done(); and into
/// `tap` when one is given (every byte hashed, the domain's length and text first). The buffer
/// is allocated on the first part that does not fit the small one, so a key or a leaf costs no
/// allocation. Parts: u8; u32 and u64
/// little-endian; f32 as its four bytes, nothing normalised; a hash as its 32 bytes; `present` an
/// opt's presence byte; `count` a vec's u64 count; `raw` bytes as they are.
class Encoder {
 public:
  explicit Encoder(std::string_view domain, std::vector<std::uint8_t>* tap = nullptr) : tap_(tap) {
    if (tap_) tap_->clear();
    blake3_hasher_init(&h_);
    u64(domain.size());
    raw(domain.data(), domain.size());
  }
  Encoder& u8(std::uint8_t v) { return raw(&v, 1); }
  Encoder& u32(std::uint32_t v) { return raw(&v, 4); }
  Encoder& u64(std::uint64_t v) { return raw(&v, 8); }
  Encoder& f32(float v) { return raw(&v, 4); }
  template <std::size_t N>
  Encoder& f32s(const std::array<float, N>& v) {
    return raw(v.data(), 4 * N);
  }
  Encoder& hash(const ir::Hash& v) { return raw(v.bytes.data(), v.bytes.size()); }
  Encoder& present(bool p) { return u8(p ? 1 : 0); }
  template <class T>
  Encoder& count(const T& v) {
    return u64(std::uint64_t(v.size()));
  }
  Encoder& raw(const void* p, std::size_t n) {
    if (n == 0) return *this;  // an empty vector's data may be null
    auto* b = static_cast<const std::uint8_t*>(p);
    if (tap_) tap_->insert(tap_->end(), b, b + n);
    if (used_ + n <= sizeof small_ && big_.empty()) {
      std::memcpy(small_ + used_, b, n);
      used_ += n;
      return *this;
    }
    if (big_.empty()) {
      big_.resize(kPiece);
      std::memcpy(big_.data(), small_, used_);
    }
    // Fill the piece; hand BLAKE3 every whole piece, straight from the part when it holds one.
    while (n > 0) {
      if (used_ == 0 && n >= kPiece) {
        blake3_hasher_update(&h_, b, kPiece);
        b += kPiece;
        n -= kPiece;
        continue;
      }
      const std::size_t take = std::min(n, kPiece - used_);
      std::memcpy(big_.data() + used_, b, take);
      used_ += take;
      b += take;
      n -= take;
      if (used_ == kPiece) {
        blake3_hasher_update(&h_, big_.data(), kPiece);
        used_ = 0;
      }
    }
    return *this;
  }
  ir::Hash done() {
    blake3_hasher_update(&h_, big_.empty() ? small_ : big_.data(), used_);
    used_ = 0;
    ir::Hash out;
    blake3_hasher_finalize(&h_, out.bytes.data(), out.bytes.size());
    return out;
  }

  /// The largest update handed to BLAKE3.
  static constexpr std::size_t kPiece = 16 * 1024;

 private:
  blake3_hasher h_;
  std::uint8_t small_[256];
  std::size_t used_ = 0;
  std::vector<std::uint8_t> big_;
  std::vector<std::uint8_t>* tap_;
};


}  // namespace palladion::scene
