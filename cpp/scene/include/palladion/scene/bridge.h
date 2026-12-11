// The snapshot bridge (C12 N1; the plan's D10, the composite's 4.10): a FrameSnapshot becomes a
// frame description with no package and no evaluator, and a description becomes the snapshot
// it is, byte for byte. K4's closed-form fixtures stay hand-built snapshots in K4's registry and
// reach the new path through describe_snapshot; the self-check compares to_snapshot of a
// description with the oracle's bytes.
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/scene/description.h"

namespace palladion::scene {

/// The description of a serialized snapshot (root FrameSnapshot): every draw a record held by
/// the description, an inline path a generated Path32, a path resource referenced by its hash.
/// It carries every value as stored, so to_snapshot gives the same bytes back for a snapshot
/// packed as the evaluator packs one; it does not judge the snapshot's one encoding
/// (validate_description does). Null, with one SNAPSHOT_INVALID error, when the buffer is not a
/// FrameSnapshot FlatBuffer or holds no value where a record has no absence to give it (a
/// required section, struct or union value absent, or a union member a description does not
/// know), or a bool stored as a byte other than 0 or 1, which a record could not give back; the
/// message starts with the field's path.
std::shared_ptr<const FrameDescription> describe_snapshot(std::span<const std::uint8_t> snapshot,
                                                          ir::Diagnostics& diagnostics);

/// The same over a snapshot already verified as a FlatBuffer.
std::shared_ptr<const FrameDescription> describe_snapshot(const schema::FrameSnapshot& snapshot,
                                                          ir::Diagnostics& diagnostics);

/// The snapshot a description is: packed as SceneEvaluator::snapshot packs one (the object
/// tree, every default forced), so it equals the oracle's bytes exactly when the values do.
/// A section a description lacks is absent from the snapshot.
std::vector<std::uint8_t> to_snapshot(const FrameDescription& d);

}  // namespace palladion::scene
