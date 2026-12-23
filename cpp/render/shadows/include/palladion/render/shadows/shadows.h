// How much of each lamp arrives at what a view shows: soft shadows, as products of the frame's graph that the shading
// multiplies each lamp by (shaders/shadows/arrives.slang).
//
//   engine.lamp_shares   reads the view's surfaces (engine.surfaces) and the scene for rays (engine.scene_rays). Of up to
//                        three lamps that cast, in ten bits each, the share of their light that reaches each surface of
//                        each pixel, averaged over the pixel and over the moments the view shows. A frame with more has more
//                        of these nodes. Lamps' colours and amounts are not in it: one that dims asks nothing again.
//
// What casts: scene-referred surfaces with casts_shadows, translucent ones by what they take. Ink neither casts nor
// receives. What stands in this way of a lamp is in the graph only where a lamp and a surface cast (casts), so any other
// frame has nothing of it.
//
// One group of implementations, by rays that neighbours share (shaders/shadows/shared_rays.slang), for devices with rays:
// a registry for one without holds none (register_shadows is not called), and whoever builds its graphs refuses such a frame
// by name. Its place is kept for maps where rays are slow.
//
// The product is the same bytes wherever and beside whatever it is made: it reads this frame alone, and no answer hangs on
// the order of threads. The records of `rest` lie where the surfaces' own do, which is any order; read them by the index.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/scene/description.h"

namespace palladion::render::shadows {

inline constexpr char kLampSharesKind[] = "engine.lamp_shares";
/// light  R32Uint  a pixel's first surface: 10 bits a lamp; all light where it shows nothing
/// rest   words    the other surfaces', by Surface::index
inline constexpr char kLampSharesForm[] = "lamp_shares.v1";
inline constexpr std::uint32_t kNodeLamps = 3, kMostNodes = 3;

/// The lamps of a frame that cast and give light, by their places in Scene3::lamps, ascending.
std::vector<std::uint32_t> casting_lamps(const scene::Scene3&);
/// Whether anything of a frame is in shadow: a lamp casts and a surface does.
bool casts(const scene::FrameDescription&);

/// What a preset says of the rays: of each surface for each lamp, that it shares with neighbours (2 or 4), and where it
/// has none to share with (1 to 64).
struct Rays {
  std::uint32_t shared = 4, own = 16;
  bool operator==(const Rays&) const = default;
};
/// Why these cannot be drawn with, or "".
std::string refusal(const Rays&);

/// Adds the nodes of a frame that casts(), for the view at 3D step `step`; or, where nothing but lamps changes in the
/// shutter and one view shows all of it, with `whole`: each lamp then casts from where it is at each moment. In order,
/// kNodeLamps casting lamps each.
std::vector<graph::NodeRef> add_shares(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef surfaces,
                                       graph::NodeRef scene, std::uint32_t step, bool whole, const Rays&);

/// arrives.slang's LampShares, for the shading: `where` from the frame, the rest from its pass.
struct LampShares {
  std::uint32_t where = 0, room = 0;
  struct Part {
    std::uint64_t rest = 0, first = 0;  // an address, a handle
  };
  std::array<Part, kMostNodes> part;
};
static_assert(sizeof(LampShares) == 56);
std::uint32_t where(const scene::Scene3&);

/// The kind, its form and its implementations. After view3d::register_surfaces_kind and rays::register_rays.
void register_shadows(graph::Registry&);

}  // namespace palladion::render::shadows
