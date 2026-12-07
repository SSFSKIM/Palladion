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
/// leaf_count * n values under the same rule, per step slice. Checks too that every
/// required field is present (the three sections; every struct, sub-table and union
/// field but Draw2D.stroke) and that a Tier-1 section with no draws and no cards has
/// no lights, a zero environment and a zero view.exposure_ev100; that a camera's
/// unused projection parameter is zero, a non-Miter stroke's miter_limit its
/// default, and no domain Inherit (snapshot.fbs header).
/// Returns one SNAPSHOT_INVALID error per offending field, its message starting
/// with the field's path ("tier1.draws[2].model: ..."); empty when the form is valid.
Diagnostics validate_snapshot(const schema::FrameSnapshot& snapshot, std::uint32_t shutter_steps);

/// The same over a serialized snapshot (root FrameSnapshot), which is verified as a
/// FlatBuffer first: a buffer that does not verify is one SNAPSHOT_INVALID error.
Diagnostics validate_snapshot(std::span<const std::uint8_t> buffer, std::uint32_t shutter_steps);

}  // namespace palladion::ir
