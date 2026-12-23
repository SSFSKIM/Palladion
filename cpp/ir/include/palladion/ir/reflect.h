// Generic walks over a buffer by the binary schema: a dump with exact bits, and
// the resource-reference rewrite the build applies. The rewrite and the check of enum
// values follow a plan compiled from the schema (walk_plan.h); the reflective walks
// define what it visits, and under self_check() every call compares the two.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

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

/// The address of every ResourceRef of the table's tree in the order for_each_resource_ref
/// reaches them, a shared one each time: by the plan, and by the walk that defines it.
std::vector<const std::uint8_t*> resource_refs(const reflection::Object& type, const flatbuffers::Table& table);
std::vector<const std::uint8_t*> reflective_resource_refs(const reflection::Object& type,
                                                          const flatbuffers::Table& table);

/// The first value in the table's tree that no reader can take, as its path and
/// what is wrong ("composition.nodes[3].kind.fill_rule: 7, not a member of
/// FillRule"), or empty when there is none: a stored enum value its enum does not
/// declare (in table fields, vectors of enums and struct fields; a bit_flags enum
/// against the union of its members), a union tag that names no member, a tag
/// that names one whose value is absent, and a value under tag NONE. The verifier
/// accepts all four; the first two would reach a snapshot the renderer refuses, the
/// third every reader would dereference, and the object API drops the fourth's value
/// on repack (the build's first step), so the member would vanish before any check. An absent field is its schema default. One walk, at load.
/// Vectors of enums are walked, though no schema has one yet, so no test reaches
/// them. A vector of unions is not followed: its type vector's tags are checked as
/// enum values, but neither schema has one, and a schema diff that adds one extends
/// this walk (each value, and a tag without one) in the same diff
/// (Container.NoSchemaHasAVectorOfUnions fails until it does).
std::string first_invalid_enum_or_union(const reflection::Object& type, const flatbuffers::Table& table);
/// The same by reflection alone: what the plan is compared with.
std::string reflective_first_invalid_enum_or_union(const reflection::Object& type, const flatbuffers::Table& table);

}  // namespace palladion::ir
