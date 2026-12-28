// A node whose kernels follow rays, made one that asks the authors' shaders how much of what its rays go through is there.
//
// The node's own passes stay as they are, but for those that follow rays, whose kernels are compiled with SHADED
// (shaders/rays/asks.slang). Each of those runs twice, round the kernels that ask the shaders (opacity.h):
//
//   its askers' places cleared; itself, writing what its rays go through and nothing else (named with ".writes"); how much there
//   is; the shaders' opacities; and itself again, reading what each ray loses there
//
// In place of the node's own values (Of::values, a slot whose address it pushes first) such a pass is handed RayAsks, which name
// them. All else that the node's callbacks are given is what they had, so they know nothing of this.
//
// The words are 8 bytes a ray, for every ray of an asker one of whose rays met such a surface, and learned as the lists are.
#pragma once
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/opacity/opacity.h"

namespace palladion::render::opacity {

struct RoundsOf {
  std::vector<std::string> passes;  // by their names in the node's fragment, those that follow rays
  std::uint32_t values = 0;         // its own slot that they read first
  std::uint32_t step = 0;           // which of its parameters is the shutter's step
  std::uint32_t slots = 0, capacities = 0, judged = 1;  // how many its fragment has
  std::vector<std::uint32_t> tables{};  // of those passes, in their order: the own slot that each has as its table
  std::uint32_t scenes = 1;             // structures that hold what is asked about, kMostScenes at most
  /// The most askers that any of the passes has, by the node's own sizes.
  std::function<std::uint64_t(const graph::SizeContext&, const graph::Sizes&)> askers;
};

inline constexpr char kShaded[] = ".shaded";
inline constexpr std::uint32_t kMostScenes = 8;
/// The kind `kind` + kShaded: the same but for three ports after its own, which add_inputs' inputs go to, and params_of's parameters.
void register_shaded_kind(graph::Registry&, const std::string& kind, std::uint32_t scenes = 1);
/// An implementation of it from one of the kind's own, whose kernels in RoundsOf::passes are SHADED's.
graph::Implementation shaded(graph::Implementation, std::shared_ptr<const package::Package>, gpu::DeviceClass, RoundsOf);

/// What else such a node's bytes hang on, and at last the rays::Casters::key of each structure whose things are asked about, of
/// what is translucent, or where that and the rest are one, of all: as many as the kind was registered with, null where there is none.
std::vector<graph::Value> params_of(const scene::FrameDescription&, std::span<const std::shared_ptr<const rays::Casters>>);

/// Whether something in a structure wears a shader that says its opacity: then who asks it is of the shaded kinds.
bool asked(const rays::Casters&);

}  // namespace palladion::render::opacity
