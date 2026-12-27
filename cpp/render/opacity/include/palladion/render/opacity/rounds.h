// A node whose kernels follow rays, made one that asks the authors' shaders how much of what its rays go through is there.
//
// The node's own passes stay as they are, but for those that follow rays, whose kernels are compiled with SHADED
// (shaders/rays/asks.slang). Each of those runs twice, round the kernels that ask the shaders (opacity.h):
//
//   its askers' places cleared; itself, writing what its rays go through and nothing else; how much there is; the shaders'
//   opacities; and itself again, reading what each ray loses there
//
// In place of the node's own values (Of::values, a slot whose address it pushes first) such a pass is handed RayAsks, which name
// them. All else that the node's callbacks are given is what they had, so they know nothing of this.
//
// The words are 8 bytes a ray, for every ray of an asker one of whose rays met such a surface, and learned as the lists are.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/opacity/opacity.h"

namespace palladion::render::opacity {

struct RoundsOf {
  std::vector<std::string> passes;  // by their names in the node's fragment, those that follow rays
  std::uint32_t values = 0;         // its own slot that they read first
  std::uint32_t scenes = 0;         // its port of structures: what is opaque and what isn't, or that alone
  std::uint32_t step = 0;           // which of its parameters is the shutter's step
  /// The most askers that any of the passes has, by the node's own sizes.
  std::function<std::uint64_t(const graph::SizeContext&, const graph::Sizes&)> askers;
};

inline constexpr char kShaded[] = ".shaded";
/// The kind `kind` + kShaded, the same but for add_inputs' three ports after its own.
void register_shaded_kind(graph::Registry&, const std::string& kind);
/// An implementation of it from one of the kind's own, whose kernels in RoundsOf::passes are SHADED's.
graph::Implementation shaded(graph::Implementation, std::shared_ptr<const package::Package>, gpu::DeviceClass, RoundsOf);

/// Whether something that casts wears such a shader: then the frame's nodes are the shaded kinds.
bool asked(const scene::FrameDescription&);

}  // namespace palladion::render::opacity
