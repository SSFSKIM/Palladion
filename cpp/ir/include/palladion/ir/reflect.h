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

}  // namespace palladion::ir
