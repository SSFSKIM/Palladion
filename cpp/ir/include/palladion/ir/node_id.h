// NodeId (C1 FD5, binding): 64 bits, the hash of the parent's NodeId and a local
// key. The local key is the author's `key=` when given, otherwise the node's type
// name and its ordinal among unkeyed siblings with that type name. So an unkeyed id
// is positional among same-typed unkeyed siblings, and nothing else moves it:
// edits elsewhere in the tree, siblings of other types, keyed siblings and line
// numbers change no id. Python computes no hash (FD3): ids are assigned here, at build.
#pragma once
#include <cstdint>
#include <string_view>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::ir {

/// The parent id of a root node.
inline constexpr std::uint64_t kRootParentId = 0;

/// The first 8 bytes, little-endian, of BLAKE3("palladion.node-id.v1\0", parent id,
/// 'k', key) for a keyed node, or of (parent id, 't', type name, ordinal) for an
/// unkeyed one; lengths are prefixed.
std::uint64_t keyed_node_id(std::uint64_t parent_id, std::string_view key);
std::uint64_t unkeyed_node_id(std::uint64_t parent_id, std::string_view type_name, std::uint32_t ordinal);

/// Assigns every node's id. A duplicate key among siblings (DUPLICATE_NODE_KEY) or
/// two equal ids (NODE_ID_COLLISION) is an error naming both nodes. Expects parents
/// to precede children (checked by the build before this runs).
bool assign_node_ids(schema::CompositionT& composition, Diagnostics& diagnostics);

}  // namespace palladion::ir
