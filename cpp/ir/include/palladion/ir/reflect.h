// Generic walks over a buffer by the binary schema: a dump with exact bits, and
// the resource-reference rewrite the build applies.
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "palladion/ir/schema.h"

namespace palladion::ir {

/// JSON of a table. Floats print as their bits ("f64:8000000000000000"), so a dump
/// compares bit for bit; tables carry "_type" (the name without its namespace);
/// unions as {"type": member, "value": ...}; non-semantic
/// fields are included; absent fields, and empty strings and vectors, are omitted.
std::string dump_json(const reflection::Object& type, const flatbuffers::Table& table);

/// Calls `visit` on every ResourceRef in the table's tree (fields, vectors, nested
/// structs), in place: `visit` may rewrite the index.
void for_each_resource_ref(const reflection::Object& type, flatbuffers::Table& table,
                           const std::function<void(std::uint32_t& index)>& visit);

/// A union whose tag and value disagree, at `path` ("composition.tracks[0].clips[2].content").
struct UnionMismatch {
  std::string path;
  bool untagged;  // a value under tag NONE; else a tag naming a member with no value
};

/// The first union in the table's tree whose tag names a member but whose value is
/// absent, or whose value is present under tag NONE. FlatBuffers' verifier accepts
/// both: every reader would dereference the first, and the object API drops the
/// second's value on repack, so the member would vanish before any check reads it.
/// It does not follow vectors of unions: neither schema has one, and a schema diff
/// that adds one extends this walk in the same diff.
std::optional<UnionMismatch> first_mismatched_union(const reflection::Object& type, const flatbuffers::Table& table);

}  // namespace palladion::ir
