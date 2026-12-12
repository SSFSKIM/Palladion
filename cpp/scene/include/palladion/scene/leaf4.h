// The Draw2 list's leaf of four records (C12 N1, D18; the composite's 4.4 at 4f6728559, the plan's
// Contracts section): built and exported, not yet in a description. It enters the description's
// hashes with D18's record (draw2.v2), so that a Draw2 list's hash changes once.
//
// Q(records) is the list of leaves made from the records taken four at a time by position (the
// last leaf may hold one to three; an empty list has no leaf). A leaf is
//   K("palladion.scene.draw2-leaf4.v1", u32 record count, then per record a u32 byte length and
//     its encoding, then zero bytes to a whole number of 64-byte blocks),
// K(domain, bytes) being BLAKE3's keyed hash of `bytes` under the key BLAKE3(domain), by the
// public hasher's definition. The list's hash is L2("palladion.scene.draw2-list.v1", Q(records)):
// M3's two levels above the leaves, so a group is 2,048 records.
//
// The leaf is defined over records' encodings, whatever the record: the functions take an
// encoder, `std::size_t encode(std::size_t record, std::uint8_t* out)`, which writes at most
// kRecordMax bytes and returns their count. encode_draw2 is the present record's (draw2.v1's
// parts, no domain) by direct stores.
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
inline constexpr std::string_view kDraw2ListDomain = "palladion.scene.draw2-list.v1";
inline constexpr std::size_t kLeafRecords = 4;
/// The most bytes an encoder may write for one record.
inline constexpr std::size_t kRecordMax = 256;
/// The records staged at once (the measured window: a whole list staged at once cost 1.13 to 1.45
/// times more, from cache misses).
inline constexpr std::size_t kWindowRecords = 512;
/// One BLAKE3 chunk: a leaf of more bytes goes through the public hasher.
inline constexpr std::size_t kChunkBytes = 1024;

/// One record's encoding at `out`; its length (at most kRecordMax).
using RecordEncoder = std::function<std::size_t(std::size_t record, std::uint8_t* out)>;

/// The present Draw2 record's encoding (draw2_leaf's parts after the domain: u8 kind, hash, f32x6
/// transform, opt(f32x6 scene_map), u8 fill_rule, opt(f32 width, u8 join, u8 cap, f32
/// miter_limit), u8 paint kind, f32x4 color, f32 opacity) by direct stores at `out`, which holds
/// kRecordMax bytes; its length (at most 115).
std::size_t encode_draw2(const Draw2& d, std::uint8_t* out);
/// The same bytes by the public Encoder (encoder.h), part by part: the reference the direct-store
/// encoder is held to.
Bytes draw2_encoding(const Draw2& d);

/// The number of leaves of a list of `records`.
constexpr std::size_t leaf4_count(std::size_t records) { return (records + kLeafRecords - 1) / kLeafRecords; }

/// Leaf `leaf` of a list of `records`, by the public keyed hasher. `preimage`, when given, gets
/// the padded bytes hashed (the key is BLAKE3 of the domain).
Hash leaf4(std::size_t records, std::size_t leaf, const RecordEncoder& encode, Bytes* preimage = nullptr);

/// L2("palladion.scene.draw2-list.v1", Q(records)) from scratch, by the public hasher.
Hash draw2_list_hash(std::size_t records, const RecordEncoder& encode, Bytes* preimage = nullptr);
Hash draw2_list_hash(std::span<const Draw2* const> records, Bytes* preimage = nullptr);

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

  /// Leaves `leaves` (ascending) of a list of `records`, into out[leaf] for each.
  void hash(std::size_t records, std::span<const std::size_t> leaves, const RecordEncoder& encode, Hash* out);
  /// Every leaf of the list, into out[0, leaf4_count(records)).
  void hash_all(std::size_t records, const RecordEncoder& encode, Hash* out);

  const Leaf4Counts& counts() const { return counts_; }
  /// The routine's SIMD width (blake3_simd_degree), the flush unit.
  std::size_t degree() const { return degree_; }

 private:
  struct Bucket {
    std::vector<std::uint8_t> bytes;  // leaves of one block count, padded, back to back
    std::vector<std::size_t> at;      // their places in `out`
  };
  void stage(std::size_t records, std::size_t leaf, const RecordEncoder& encode, Hash* out);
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
