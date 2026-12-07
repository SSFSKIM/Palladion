// Generic walks over a buffer by the binary schema: a dump with exact bits, and
// the resource-reference rewrite the build applies.
#pragma once
#include <cstdint>
#include <functional>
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

/// The path of the first union in the table's tree whose tag names a member but whose
/// value is absent ("composition.tracks[0].clips[2].content"), or empty when there is
/// none. FlatBuffers' verifier accepts such a union; every reader would dereference it.
std::string first_union_without_value(const reflection::Object& type, const flatbuffers::Table& table);

/// The first stored enum value in the table's tree that its enum does not declare
/// ("composition.nodes[3].kind.fill_rule: 7, not a member of FillRule"), or empty
/// when there is none: in table fields, vectors of enums and struct fields, a
/// bit_flags enum checked against the union of its members, and a union's tag that
/// names no member. The verifier accepts any such value; the evaluator would carry
/// it into a snapshot the renderer refuses. An absent field is its schema default.
std::string first_unlisted_enum_value(const reflection::Object& type, const flatbuffers::Table& table);

}  // namespace palladion::ir
