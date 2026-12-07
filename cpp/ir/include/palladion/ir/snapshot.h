// The FrameSnapshot's one encoding (C1 FD6, cpp/ir/schema/snapshot.fbs header):
// the check every producer of a snapshot runs, the evaluator and a hand-built test
// snapshot alike, before the snapshot is hashed or rendered.
#pragma once
#include <cstdint>
#include <span>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::ir {

/// Checks the snapshot's one encoding (snapshot.fbs header) against the preset's
/// `shutter_steps` (n >= 1): view.steps, every Tier-1 draw's model, every card's
/// plane and overlay.steps hold 1 entry or n entries that are not all bit-identical
/// (tables compared by canonical encoding, matrices by their stored bits); a
/// kernel's params hold leaf_count or leaf_count * n values under the same rule,
/// per step slice. It checks too that every required section and field is present,
/// every enum and union holds a value or member it lists, an empty Tier-1 section
/// comes with no lights, a zero environment, a zero exposure and the sentinel
/// camera, the values a frame cannot show hold their one value, and every
/// transform (a camera's view_from_world, a model, a plane, a draw's affine) is
/// finite.
///
/// It checks the snapshot's shape only, and reads no resource: whether leaf_count
/// matches the hash-named ExprGraph, or any resource's contents match their use, is
/// checked by whoever loads the resource (K1.d's evaluator, K8's kernels).
///
/// Returns one SNAPSHOT_INVALID error per offending field, its message starting
/// with the field's path ("tier1.draws[2].model: ..."); empty when the form is valid.
/// A message is built only for a check that fails.
///
/// `UserData` runs only the checks a built package can trip at some frame, each with
/// the code and message the full check gives it: the finiteness of every transform
/// (an overflowing scale, a camera of zero scale), and the values the evaluator
/// copies from the package (a path's fill rule, a camera's projection, a draw's or
/// card's radiometric domain, a kernel's grid). The rest checks the form a correct
/// producer gives by construction. The renderer, which takes
/// snapshots from anywhere, runs `Full`; the evaluator, its own snapshots' producer,
/// runs producer_snapshot_checks().
enum class SnapshotChecks { Full, UserData };

Diagnostics validate_snapshot(const schema::FrameSnapshot& snapshot, std::uint32_t shutter_steps,
                              SnapshotChecks checks = SnapshotChecks::Full);

/// The same over a serialized snapshot (root FrameSnapshot), which `Full` verifies
/// as a FlatBuffer first: a buffer that does not verify is one SNAPSHOT_INVALID
/// error. `UserData` takes the buffer as its producer's builder wrote it, verifying
/// only one large enough to exceed the verifier's table limit.
Diagnostics validate_snapshot(std::span<const std::uint8_t> buffer, std::uint32_t shutter_steps,
                              SnapshotChecks checks = SnapshotChecks::Full);

/// What a snapshot's producer checks of its own output: `Full` under self_check()
/// (self_check.h: debug and sanitizer builds, tests), `UserData` otherwise.
SnapshotChecks producer_snapshot_checks();

}  // namespace palladion::ir
