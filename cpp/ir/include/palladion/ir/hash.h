// Engine hashes (C1 FD4): BLAKE3-256, printed as 64 lowercase hex digits.
#pragma once
#include <array>
#include <compare>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/ir/schema.h"

namespace palladion::ir {

struct Hash {
  std::array<std::uint8_t, 32> bytes{};
  std::string hex() const;
  static std::optional<Hash> from_hex(std::string_view hex);
  bool is_zero() const;
  auto operator<=>(const Hash&) const = default;
};

/// BLAKE3-256 of bytes.
Hash blake3(std::span<const std::uint8_t> bytes);

/// The canonical encoding of a table, from the binary schema: tables tagged by type
/// name and fields by id in id order, non_semantic fields skipped, scalars as their
/// exact little-endian bits (an absent scalar as its default), strings and vectors
/// length-prefixed, and a presence byte before every sub-table, struct and union
/// value, so an absent sub-table differs from an empty one. An absent string or
/// vector encodes as an empty one: FlatBuffers' object APIs do not keep that
/// distinction, so no field may give it meaning. Exposed for tests.
std::vector<std::uint8_t> canonical_encoding(const reflection::Object& type, const flatbuffers::Table& table);

/// The canonical hash: BLAKE3-256 of "palladion.canonical.v1" and the encoding.
/// The same value however a buffer was laid out (field order, vtable sharing).
Hash canonical_hash(const reflection::Object& type, const flatbuffers::Table& table);

template <class T>
Hash canonical_hash(const T& table) {
  return canonical_hash(object_of<T>(), reinterpret_cast<const flatbuffers::Table&>(table));
}

}  // namespace palladion::ir
