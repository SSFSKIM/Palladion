// The Draw2 list's leaf of four records (C12 N1, D18; the composite's 4.4 at 4f6728559, the plan's
// Contracts section): a Draw2 list (an overlay step's, a card's content) has no hash per record.
//
// Q(records) is the list of leaves made from the records taken four at a time by position (the
// last leaf may hold one to three; an empty list has no leaf). A leaf is
//   K("palladion.scene.draw2-leaf4.v1", u32 record count, then per record a u32 byte length and
//     its encoding, then zero bytes to a whole number of 64-byte blocks),
// K(domain, bytes) being BLAKE3's keyed hash of `bytes` under the key BLAKE3(domain), by the
// public hasher's definition. A list's hash is L2(its domain, Q(records)): M3's two levels above
// the leaves, so a group is 2,048 records.
//
// The leaf is defined over records' encodings, whatever the record: the functions take an
// encoder, `std::size_t encode(std::size_t record, std::uint8_t* out)`, which writes at most
// kRecordMax bytes and returns their count. encode_draw2 is a Draw2's (hashes.h draw2_encoding's
// bytes) by direct stores.
//
// Leaf4Hasher makes many leaves at once with BLAKE3's many-input routine (internal to the pinned
// library; N1 owns its prototype, src/blake3_many.h, and a known-answer test against the public
// hash that fails when the pin moves). Leaves are staged a window of kWindowRecords records at a
// time into one accumulator per block count, kept across windows and flushed in whole multiples
// of the routine's SIMD width; what remains is flushed at the end. The public hasher takes a leaf
// alone at its block count, the short last leaf, and any leaf larger than one 1,024-byte chunk,
// with the same value.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

#include "palladion/scene/description.h"
#include "palladion/scene/hashes.h"

namespace palladion::scene {

inline constexpr std::string_view kDraw2Leaf4Domain = "palladion.scene.draw2-leaf4.v1";
inline constexpr std::size_t kLeafRecords = 4;
/// The most bytes an encoder may write for one record.
inline constexpr std::size_t kRecordMax = 352;
/// The records staged at once (the measured window: a whole list staged at once cost 1.13 to 1.45
/// times more, from cache misses).
inline constexpr std::size_t kWindowRecords = 512;
/// One BLAKE3 chunk: a leaf of more bytes goes through the public hasher.
inline constexpr std::size_t kChunkBytes = 1024;

/// One record's encoding at `out`; its length (at most kRecordMax).
using RecordEncoder = std::function<std::size_t(std::size_t record, std::uint8_t* out)>;

/// A record's paint kind, 8 where a brightness follows its opacity, and its blend mode's low four bits (none for
/// Normal) in the high ones; what is above them lies in rule_byte.
inline std::uint8_t paint_byte(const Draw2& d) {
  return std::uint8_t(unsigned(d.paint) | unsigned(d.brightness != 1) << 3 | unsigned(d.blend) << 4);
}

/// Its fill rule, in bits 5 and 6 its blend mode's fifth and sixth, and in the highest whether its paint lies at rest.
inline std::uint8_t rule_byte(const Draw2& d) {
  static_assert(unsigned(schema::BlendMode::MAX) < 64);
  return std::uint8_t(unsigned(d.fill_rule) | unsigned(d.blend) >> 4 << 5 | unsigned(bool(d.rest)) << 7);
}

/// How a gradient goes on, and in the highest bit whether it has a grain.
inline std::uint8_t spread_byte(const Gradient& g) { return std::uint8_t(unsigned(g.spread) | unsigned(g.grain.strength != 0) << 7); }

/// What a picture's use is, its place apart.
inline std::uint8_t picture_byte(const PictureUse& u) {
  // Only an image has something past its edges, and only a blurred picture is kept, so the two share a bit.
  return std::uint8_t(unsigned(bool(u.soft)) | unsigned(u.tinted) << 1 | unsigned(u.inverse) << 2 | unsigned(u.pixelated) << 3 |
                      unsigned(u.wrap_u) << 4 | unsigned(u.soft && u.kept != 0) << 4 | unsigned(u.wrap_v) << 6);
}

/// A Draw2's encoding (hashes.h draw2_encoding's bytes) by direct stores at `out`, which holds
/// kRecordMax bytes; its length (at most 334).
std::size_t encode_draw2(const Draw2& d, std::uint8_t* out);

/// The number of leaves of a list of `records`.
constexpr std::size_t leaf4_count(std::size_t records) { return (records + kLeafRecords - 1) / kLeafRecords; }

/// Leaf `leaf` of a list of `records`, by the public keyed hasher. `preimage`, when given, gets
/// the padded bytes hashed (the key is BLAKE3 of the domain).
Hash leaf4(std::size_t records, std::size_t leaf, const RecordEncoder& encode, Bytes* preimage = nullptr);

/// L2(domain, Q(records)) from scratch, by the public hasher. `preimage` gets the root's.
Hash draw2_list_hash(std::string_view domain, std::size_t records, const RecordEncoder& encode,
                     Bytes* preimage = nullptr);

/// Where a Leaf4Hasher's leaves went, counted.
struct Leaf4Counts {
  std::uint64_t leaves = 0;
  std::uint64_t many = 0;            // through the many-input routine
  std::uint64_t many_calls = 0;
  std::uint64_t public_alone = 0;    // alone at its block count when flushed
  std::uint64_t public_short = 0;    // the short last leaf
  std::uint64_t public_large = 0;    // larger than one chunk
  std::uint64_t public_route = 0;    // every leaf, the routine turned off
};

class Leaf4Hasher {
 public:
  enum class Route { Many, Public };
  explicit Leaf4Hasher(Route route = Route::Many);

  /// Leaves `leaves` of a list of `records`, leaf leaves[x] into out[x].
  void hash(std::size_t records, std::span<const std::size_t> leaves, const RecordEncoder& encode, Hash* out);
  /// Every leaf of the list, into out[0, leaf4_count(records)).
  void hash_all(std::size_t records, const RecordEncoder& encode, Hash* out);

  const Leaf4Counts& counts() const { return counts_; }
  /// The bytes its buffers hold (its accumulators keep their capacity across calls).
  std::size_t bytes() const;
  /// The routine's SIMD width (blake3_simd_degree), the flush unit.
  std::size_t degree() const { return degree_; }

 private:
  struct Bucket {
    std::vector<std::uint8_t> bytes;  // leaves of one block count, padded, back to back
    std::vector<std::size_t> at;      // their slots in `out`
  };
  void stage(std::size_t records, std::size_t leaf, std::size_t slot, const RecordEncoder& encode, Hash* out);
  void flush(std::size_t blocks, bool all, Hash* out);
  Route route_;
  std::size_t degree_;
  std::vector<std::uint8_t> scratch_;
  Bucket buckets_[kChunkBytes / 64 + 1];  // by block count, 1 to 16
  std::vector<const std::uint8_t*> ptrs_;
  std::vector<std::uint8_t> many_out_;
  Leaf4Counts counts_;
};

}  // namespace palladion::scene
