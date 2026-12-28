// What the kernels of clouds are told of each (bodies.cpp, cloud_shade.cpp).
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "palladion/render/view3d/bodies.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d::clouds {

using U = std::uint32_t;
using scene::Density;

// cloud.slang's.
struct CloudRecord {
  float own[3][4];
  float colour[3], thick;
  U cells[3], per_row, at[2];
  float billows;
  U moods;
  float seed[3], level;
  U lit[3], lit_per_row, lit_at[2], suns, lit_rows;
  float soft, floor;
  U others, others_at;  // of a walk
};
static_assert(sizeof(CloudRecord) == 160);
inline constexpr U kSuns = 2, kPanels = 4;
// A cloud that stands in others' light, for one sun: cloud.slang's CloudCast.
struct CastRecord {
  float to[3][4];
  U at[2], size[2];
};
static_assert(sizeof(CastRecord) == 64);

inline const scene::Pose& pose_at(const Density& d, U step) { return d.pose.size() == 1 ? d.pose.front() : d.pose.at(step); }
/// Whether any cloud is lit.
bool lights(const scene::Scene3&);
// The lamps that light a cloud, by how much light they give; of more than there is room for the weakest are left out.
// Suns first, and those past the second as panels very far away; a ball is one that shines every way, or within its cone.
struct Chosen {
  std::vector<const scene::Lamp*> suns, panels;
};
Chosen chosen(const scene::Scene3&, U step);
// Those of them that are told to leave a cloud out: a bit for each sun, and from kSuns on for each panel.
U not_its_own(const scene::Scene3&, const Chosen&, const Density&);
// The clouds of a frame that are the same but for their place and for their size, as one: of one form, standing alike toward everything
// far away, as thick for their size, of one colour, and lit by the same lamps. What suns make of one they make of all of these.
struct Alike {
  struct One {
    U form, density;            // of the first of them: the atlas's grid, and which of the frame's densities
    std::array<double, 10> how;  // its axes, the longest being 1, and how thick it is for its size
  };
  std::vector<One> all;
  std::vector<U> of;            // by the clouds' order in the frame
};
Alike alike(const scene::Scene3&, const CloudAtlas&, U step, bool apart = false);  // `apart`: each for itself
// `in`: its world to its own space, by rows. `lit`: null of one that no lamp lights.
CloudRecord record_of(const Density&, const CloudAtlas::Grid&, const std::array<std::array<double, 4>, 3>& in, const CloudLights& all, const CloudLights::Grid* lit);

// Its pipelines that read forms, as they are for a frame that has a gas (cloud.slang's kGas).
void with_gas(graph::Executable&);

}  // namespace palladion::render::view3d::clouds
