// A frame whose light is shared with the frames beside it (C12's plan, "A frame reads its neighbours' products"). A frame has
// a record, the node at kRecordPlace: a function of what that one frame shows in 3D, and of a small number `set` that picks
// other rays for the same content. Whoever makes a frame's graph gives the record's reader this frame's own, `set` 0, on a
// list port, and leaves its other list port, which reads other frames, empty. This lays the frames beside it to that:
//
//   This frame and those at kRecordOffsets. Each brings the record of its own content under the `set` that whoever makes the
//   graph gives it by its place in the scene (render/source's RecordSets), so that a record made for one frame is the one that
//   the others read. Records of one content are never read under one set: where another frame of this frame's content has a set
//   that is taken, as it may where an item of the timeline ends, or where there is none to read (outside the scene, without a
//   record, or with a jump of what is drawn between it and this frame), this frame's content is read under the lowest set that
//   is free; and one record of another content that two frames bring is read once.
//
// So what rests is seen with five times the rays and doesn't change from frame to frame, though something else in the frame
// moves; a still stretch gathers as many rays as a moving one, its first and last frames too, and every one of its frames reads
// the same records. What is of this frame's content stands on the first port, by its sets, and what is of another on the second,
// with its offset: a reader weighs all of them alike. "The same content" is said by the record's own hash, so by exactly what it
// reads. A frame's picture then depends on the sets of the five, unless all have its content.
#pragma once
#include <array>
#include <cstdint>
#include <span>

#include "palladion/graph/graph.h"

namespace palladion::graph {

/// The record's kind. A frame has one only where the preset has a group for it. Its u32 parameter "set" is 0 for a frame's own,
/// and its products are Shared (Reuse).
inline constexpr char kRecord[] = "engine.mirror_record";
inline constexpr char kRecordPlace[] = "mirror.record";
inline constexpr std::array<std::int32_t, 4> kRecordOffsets{-3, -1, 1, 3};
inline constexpr std::int32_t kRecordSets = 5;

/// The frames whose records frame `frame` of a scene of `duration` frames may read, in the places of kRecordOffsets; kNoFrame for
/// one outside the scene, and for one on the other side of a frame at which what is drawn jumps (`jumps`, the package's as
/// eval/watch.h has them): of there it would only bring light that isn't here. A frame's picture and its name both ask this, so
/// that the name says exactly whose records the picture has.
inline constexpr std::int64_t kNoFrame = -1;
std::array<std::int64_t, kRecordOffsets.size()> frames_beside(std::int64_t frame, std::int64_t duration, std::span<const std::int64_t> jumps);

/// Whether a frame's graph has a record: of its own 3D, not of a view's that it shows, which is drawn from its own rays alone.
bool has_record(const Graph& g);

struct Neighbour {
  std::int32_t offset = 0;
  const Graph* graph = nullptr;  // that frame's own, as it is drawn alone; null where frames_beside has none
  std::uint32_t set = 0;         // its own, under kRecordSets
};
/// `g`, a frame's graph with a record, with the frames beside it at each reader of that but a view's. `set`: the frame's own. Throws
/// std::invalid_argument where `g` has no record, or nothing reads it that also reads other frames.
BuildResult beside(const Graph& g, const RegistrySnapshot& registry, std::span<const Neighbour> beside, std::uint32_t set);

}  // namespace palladion::graph
