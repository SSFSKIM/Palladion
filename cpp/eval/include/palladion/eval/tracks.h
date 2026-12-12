// Track resolution (root I3; C1 FD3 step 5): a build stage that runs on the solved
// times, since which clip precedes which, and which clips overlap, is defined by
// solved clip boundaries and cannot be decided from preferred durations.
//
// - A clip spans its interval's solved [start, end) frames, half-open; a track's
//   last clip holds its end value.
// - The writers of a property are its absolute clips; additive clips add offsets on
//   top and neither conflict nor are written over.
// - PROPERTY_CONFLICT: two absolute clips of one (node, property) share a frame (no
//   blend mode exists yet).
// - `from_current()` (a Tween's `from`), a Spring's start, a ProgressClip's current
//   value (C3 AD7) and a StepClip's start (C3 AD13) resolve to the end value of the
//   latest writer that ends
//   at or before the clip starts: the one with the latest end, and of those the
//   latest start. A released clip (Clip.release) holds nothing after its end, so it
//   is never a candidate; a zero-length one is refused (PACKAGE_INVALID).
//   AMBIGUOUS_PREDECESSOR when that is not
//   unique, which on frames that no two writers share means two zero-length writers
//   at one instant, or a zero-length clip at the instant of another (the two are
//   unordered); also when such a pair leaves the value held after them ambiguous:
//   when a frame shows their hold, which a later writer that holds its end (a
//   step after them, or a clip spanning their instant) prevents; a released clip
//   spanning it only defers it to its end. Zero-length writers at one instant that
//   write the same value (equal steps, eval/src/equal_steps.h) are one write, not a
//   pair: the predecessor is the first of them in the track's clip order. No
//   writer before the clip: the property's base value (predecessor -1).
// - Captures (captures.h): clips that need one another's captures or ends at one
//   instant are EXPR_READ_CYCLE.
// - A Spring's start is baked, so a start value that depends on a RuntimeInput,
//   through any predecessor's end value or the base value, is refused
//   (RUNTIME_INPUT_IN_BAKED_SINK). Its target is a `baked_sink` the binding-time
//   stage checks. So is a StepClip's start (C3 AD13), with binding times taken through
//   reads, since what it starts from may read the scene; its step is a `baked_sink`.
// - A StepClip that solves to zero length takes no step and is refused (PACKAGE_INVALID).
// - Structure, checked by check_tracks in the validation stage (FD3 step 2, before
//   anything typesets or solves): every reference in range, one track per (node,
//   property), a node's base properties sorted by id and unique, component counts as
//   properties.h says, `from_current()` only as an absolute Tween's `from`, springs
//   absolute with positive stiffness and mass and non-negative damping; ProgressClips
//   and StepClips absolute (a StepClip's step one output per component), and WarpClips absolute with a 2-output map, on the Geometry track,
//   which holds nothing else and has no base value, of a node with control points (a
//   Path2D, Text, Equation or Glyph; C3 AD7, AD8).
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// The clip a `from_current()` or a Spring's start reads: a clip of the same track,
/// or -1 for the property's base value. Sorted by (track, clip).
struct Predecessor {
  std::uint32_t track = 0, clip = 0;
  std::int32_t predecessor = -1;
};

/// The shape of tracks and base values (PACKAGE_INVALID); true when it holds.
bool check_tracks(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// Resolution on the solved times: conflicts, predecessors, the spring-start sink
/// check. Expects a package that passed check_tracks (and rechecks it).
std::optional<std::vector<Predecessor>> resolve_tracks(const schema::ScenePackage& package,
                                                       std::span<const schema::SolvedInterval> solved,
                                                       ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
