// Today's graph (C12 N3, the plan's "NX6 — The hash, and the frame key"), built from N1's frame description so the key
// can be tested before any pass is ported. N4 and N5 may refine these kinds when they port; a change here moves frame
// keys and nothing else.
//
//   engine.overlay2d  per distinct overlay step with draws: the step's section hash; the view's frame_size by value, so
//                     that an overlay under a moving 3D camera keeps its hash.
//   engine.view3d     when the 3D section is not empty: the view section's hash, the 3D section's hash, and a step
//                     selector (0 when scene3_steps is 1, else the step's index).
//   engine.composite  always: the background and frame_size by value (two blank frames under a 2D zoom keep two
//                     keys), and per shutter step the 3D view's node and the overlay's node, each optional; a list of
//                     one holds for every step. The picture node. It reads the ids of each port's first element only:
//                     the entity buffer is composited at the shutter's first step.
//   engine.encode     a root: the sink's kind as a parameter.
//
// None has an identity condition: the description already leaves out what cannot show and gives an empty section one
// form, so on today's content the frame key's equal classes match ir::frame_key's in both directions.
#pragma once
#include <cstdint>
#include <optional>

#include "palladion/graph/graph.h"
#include "palladion/scene/description.h"

namespace palladion::graph {

/// engine.encode's `sink` parameter.
enum class SinkKind : std::uint32_t { Frames = 0, Video = 1, Readback = 2 };

/// Registers the logical half of today's four kinds (their implementations are N4's and N5's).
void register_today_kinds(Registry& r);

struct TodayRoots {
  std::optional<SinkKind> encode;
  bool cache_write = false;
  bool ids = false;
};

/// Today's graph of a description, with the roots asked for.
BuildResult build_today(const scene::FrameDescription& d, const RegistrySnapshot& registry, const TodayRoots& roots = {});

}  // namespace palladion::graph
