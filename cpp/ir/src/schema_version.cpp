// The one translation unit that sees the schema version (cpp/ir/schema/version.toml).
// CMake gives PALLADION_SCHEMA_VERSION to this file alone, so a version bump recompiles
// it and relinks, and no other translation unit in the tree.
#include "palladion/ir/schema.h"

#ifndef PALLADION_SCHEMA_VERSION
#error "PALLADION_SCHEMA_VERSION is set by cpp/ir/CMakeLists.txt for this file"
#endif

namespace palladion::ir {

const std::uint32_t kSchemaVersion = PALLADION_SCHEMA_VERSION;

}  // namespace palladion::ir
