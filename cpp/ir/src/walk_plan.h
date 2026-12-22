// The two walks of reflect.h by plan: which values of a table's tree a walk visits,
// and the way to them, compiled once from the binary schema. The reflective walks of
// reflect.cpp stay their definition: encode_plan_test and the self-check compare them.
// Private to cpp/ir.
#pragma once
#include <cstdint>
#include <functional>

#include <flatbuffers/reflection.h>

namespace palladion::ir::detail {

/// Whether the table's tree holds a value first_invalid_enum_or_union would name.
bool planned_has_invalid_enum_or_union(const reflection::Object& type, const flatbuffers::Table& table);

/// Calls `visit` with the address of every ResourceRef of the table's tree, in the
/// reflective walk's order, a shared one each time it is reached.
void planned_resource_refs(const reflection::Object& type, flatbuffers::Table& table,
                           const std::function<void(std::uint8_t*)>& visit);

}  // namespace palladion::ir::detail
