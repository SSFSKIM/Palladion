// The FrameSnapshot's one encoding (C1 FD6, cpp/ir/schema/snapshot.fbs header):
// the check every producer of a snapshot runs, the evaluator and a hand-built test
// snapshot alike, before the snapshot is hashed or rendered.
#pragma once
#include <cstdint>
#include <span>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::ir {

/// Checks the per-step form against the preset's `shutter_steps` (n >= 1): view.steps,
/// every Tier-1 draw's model, every card's plane and overlay.steps hold 1 entry or
/// n entries that are not all bit-identical (tables compared by canonical encoding,
/// matrices by their stored bits); a kernel's params hold leaf_count or
/// leaf_count * n values under the same rule, per step slice. An absent view counts
/// as zero camera steps; absent Tier-1 and overlay sections hold no vectors.
/// Returns one SNAPSHOT_INVALID error per offending field, its message starting
/// with the field's path ("tier1.draws[2].model: ..."); empty when the form is valid.
Diagnostics validate_snapshot(const schema::FrameSnapshot& snapshot, std::uint32_t shutter_steps);

/// The same over a serialized snapshot (root FrameSnapshot), which is verified as a
/// FlatBuffer first: a buffer that does not verify is one SNAPSHOT_INVALID error.
Diagnostics validate_snapshot(std::span<const std::uint8_t> buffer, std::uint32_t shutter_steps);

}  // namespace palladion::ir
