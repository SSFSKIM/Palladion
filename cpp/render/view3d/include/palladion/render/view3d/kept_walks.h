// The clouds of a frame from walks that were made for other moments of its scene (scene::Walked): frames near one another share
// those, and each reads them where its own lines of sight went then (shaders/view3d/kept_walks.slang).
//
//   engine.bodies.kept   engine.bodies of such a moment, in a picture that sees walk_margin more on each side; its nodes, and those of
//                        the light in its clouds, are made from the moment's own description and not from the frame's
//   engine.bodies.far    of that, how far away what a line of sight sees lies
//   engine.bodies.read   a step's picture from one or two of them, of the same form as a walk of its own (kBodiesForm)
#pragma once
#include <bit>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/air.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr char kBodiesKept[] = "engine.bodies.kept", kBodiesFar[] = "engine.bodies.far", kBodiesRead[] = "engine.bodies.read";
inline constexpr char kBodiesFarForm[] = "bodies.far.v2";

/// Of a frame, whose clouds add_bodies then reads from its moments' walks where the frame has a scene::Walked.
struct KeptWalks {
  std::uint32_t width = 0, height = 0;  // the frame's, px
  /// What add_bodies made for a moment, by its place in scene::Walked::at: these nodes' data is that moment's frame.
  std::vector<std::pair<graph::NodeRef, std::uint32_t>> nodes;
};
/// How much wider than the view the picture is that a step's lines of sight are read into, for others that read it too: what a node says of it.
inline std::uint32_t widened_by(const BodyArea& a) { return std::bit_cast<std::uint32_t>(float(a.wide)); }
/// Such a moment's frame, `at`: one of the scene::Walked of what `view` shows, by which its nodes are made.
std::shared_ptr<const regions::FrameContext> moment_context(std::shared_ptr<const scene::FrameDescription> at, const schema::PresetSettingsT&, const regions::ResourceFn&, const FrameData& view);
void register_kept_walks(graph::Registry&);  // register_bodies' part

}  // namespace palladion::render::view3d
