// The canonical encoding by plan (hash.h): the same bytes as the reflective encoder,
// from a plan compiled once from the binary schema for every table reachable from a
// FrameSnapshot or a ScenePackage. Private to cpp/ir; hash.cpp routes canonical_encoding and
// canonical_hash through it for the tables it covers.
#pragma once
#include <cstdint>
#include <vector>

#include <flatbuffers/reflection.h>

#include "palladion/ir/hash.h"

namespace palladion::ir::detail {

struct TablePlan;

/// The plan of a table the plan covers (reachable from FrameSnapshot or ScenePackage), or null.
const TablePlan* table_plan(const reflection::Object& type);

void plan_encode(const TablePlan& plan, const flatbuffers::Table& table, std::vector<std::uint8_t>& out);
/// BLAKE3 over `domain` and the encoding, streamed: the encoding is never held whole.
Hash plan_hash(const TablePlan& plan, const flatbuffers::Table& table, std::span<const std::uint8_t> domain);

/// The ids of the fields the plan encodes for a covered table, in the order it
/// encodes them (tests compare them with the schema's).
std::vector<std::uint16_t> plan_field_ids(const TablePlan& plan);

}  // namespace palladion::ir::detail
