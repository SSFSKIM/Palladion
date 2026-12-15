// The generated schema types (cpp/ir/schema/*.fbs) and the binary schema that
// drives the canonical hash and every reflection walk.
#pragma once
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include <flatbuffers/reflection.h>

#include "palladion/schema/palladion_generated.h"  // generated

namespace palladion::ir {

/// The schema version (cpp/ir/schema/version.toml), stored in every package. Defined in
/// src/schema_version.cpp, the only file that receives the number, so a bump recompiles
/// nothing else; it is not a constant expression.
extern const std::uint32_t kSchemaVersion;

/// The binary schema flatc built from the schema files.
std::span<const std::uint8_t> binary_schema();
const reflection::Schema& schema();
/// A table or struct of the schema by fully qualified name, e.g.
/// "palladion.schema.ScenePackage"; aborts on an unknown name (a programming error).
const reflection::Object& object(std::string_view fully_qualified_name);
template <class T>
const reflection::Object& object_of() {
  return object(T::GetFullyQualifiedName());
}

/// Whether a field carries the schema attribute `name` ("non_semantic", "baked_sink").
bool has_attribute(const reflection::Field& field, std::string_view name);
/// An object's fields in id order (reflection lists them by name).
const std::vector<const reflection::Field*>& fields_by_id(const reflection::Object& object);

}  // namespace palladion::ir
