// The FrameSnapshot's one encoding (C1 FD6, cpp/ir/schema/snapshot.fbs header):
// the check every producer of a snapshot runs, the evaluator and a hand-built test
// snapshot alike, before the snapshot is hashed or rendered.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/light.h"
#include "palladion/ir/schema.h"

namespace palladion::ir {

/// Checks the snapshot's one encoding (snapshot.fbs header) against the preset's
/// `shutter_steps` (n >= 1): view.steps, every Tier-1 draw's model, every card's
/// plane and overlay.steps hold 1 entry or n entries that are not all bit-identical
/// (tables compared by canonical encoding, matrices by their stored bits); a
/// kernel's params hold leaf_count or leaf_count * n values under the same rule,
/// per step slice. It checks too that every required section and field is present,
/// every enum and union holds a value or member it lists, an empty Tier-1 section
/// comes with no lamps, sky or fill, a zero exposure and the sentinel camera, a lamp's,
/// the sky's and the fill's values are in the order the steps take them, each once, the values a
/// frame cannot show hold their one value, and every transform (a camera's view_from_world,
/// a model, a plane, a draw's affine) is finite.
///
/// It checks the snapshot's shape only, and reads no resource: whether leaf_count
/// matches the hash-named ExprGraph, or any resource's contents match their use, is
/// checked by whoever loads the resource (K1.d's evaluator, K8's kernels).
///
/// Returns one SNAPSHOT_INVALID error per offending field, its message starting
/// with the field's path ("tier1.draws[2].model: ..."); empty when the form is valid.
/// A message is built only for a check that fails.
///
/// `Producer` is what a snapshot's producer checks of its own output: every check
/// but two costly ones that guard only the form a correct producer builds by
/// construction. It compares no two per-step tables by canonical encoding (it
/// still checks their count), and runs the FlatBuffers verifier only on a buffer
/// with room for more tables than the verifier's limit (verifier.h), so at no real
/// size. Every check it runs gives the code and message the full check gives. That
/// holds for a tree packed without shared offsets (FrameSnapshot::Pack of an object
/// tree, as the evaluator packs it): the verifier counts every visit to a shared
/// table, so a producer that reuses offsets runs `Full`. The renderer,
/// which takes snapshots from anywhere, runs `Full`; the evaluator runs
/// producer_snapshot_checks().
enum class SnapshotChecks { Full, Producer };

Diagnostics validate_snapshot(const schema::FrameSnapshot& snapshot, std::uint32_t shutter_steps,
                              SnapshotChecks checks = SnapshotChecks::Full);

/// The same over a serialized snapshot (root FrameSnapshot), which `Full` verifies
/// as a FlatBuffer first: a buffer that does not verify is one SNAPSHOT_INVALID
/// error; `Producer` only a buffer large enough to exceed the verifier's table limit
/// (verifier.h), which no FlatBuffer is.
Diagnostics validate_snapshot(std::span<const std::uint8_t> buffer, std::uint32_t shutter_steps,
                              SnapshotChecks checks = SnapshotChecks::Full);

/// What a snapshot's producer checks of its own output: `Full` under self_check()
/// (self_check.h: debug and sanitizer builds, tests), `Producer` otherwise.
SnapshotChecks producer_snapshot_checks();

/// For a snapshot written by hand: a lamp of one value, a sun of the usual width that casts; and a sky of one
/// radiance on all sides.
std::unique_ptr<schema::LampT> still_sun(const std::array<float, 3>& direction, const std::array<float, 3>& color, float lux);
std::unique_ptr<schema::SkyLightT> even_sky(const std::array<float, 3>& radiance);
/// What surfaces send on, as a snapshot has it.
std::unique_ptr<schema::SentAroundT> sent_table(const SentAround& sent);

}  // namespace palladion::ir
