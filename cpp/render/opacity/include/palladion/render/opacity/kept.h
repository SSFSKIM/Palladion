// How much of what a package's shader fades is there, kept by place on its triangles: for the many rays that ask how much light
// comes from all round, of which none needs to know an edge to the hair (shaders/rays/kept.slang). A lamp's rays ask the shader
// itself (rounds.h).
//
// One node of a frame, or of another view with a description of its own, asks the shaders about every place once (opacity.h). The places
// of a triangle are squares cut in two, up to kMostCells along each side. All of a frame's are kMostPlaces: each surface has its part of
// them, and what needs less leaves the rest to the others; of what is of more triangles than its part some stand for those next to
// them, and of more copies some for others of the same table.
//
// Within a shutter that has several steps they are of its middle. A shader is asked as if seen from its front, on a slant that is
// the mean of all ways (view3d/opacity_alone.slang).
#pragma once
#include <memory>
#include <span>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/package/package.h"
#include "palladion/render/rays/rays.h"

namespace palladion::render::opacity {

inline constexpr char kKept[] = "engine.kept_opacities";
inline constexpr char kKeptForm[] = "kept_opacities.v1";
inline constexpr std::uint32_t kMostCells = 512, kMostPlaces = 1u << 20, kKeptScenes = 3;

/// For who reads it.
void ensure_kept_form(graph::Registry&);
/// Registers the kind, for a package one of whose shaders gives an opacity; of others nothing.
void add_kept(graph::Registry&, std::shared_ptr<const package::Package>, gpu::DeviceClass);

/// The node. `scenes`: the structures that its reader's rays are asked of, kKeptScenes at most, the first of which holds all that the others do;
/// its frame's data has their casters (regions::Producers::rays), its view, its package's shaders and what its surfaces are made of.
graph::NodeRef add_kept_node(graph::GraphBuilder&, const scene::FrameDescription&, std::span<const std::shared_ptr<const rays::Casters>> scenes);

/// How a surface's places are shared out: `part` of them, for a draw of so many triangles and copies.
struct Places {
  std::uint32_t cells = 1, shift = 0, triangles = 1, copies = 1;
  std::uint64_t count() const { return std::uint64_t(cells) * cells * triangles * copies; }
  static Places of(std::uint64_t part, std::uint32_t triangles, std::uint32_t copies);
};

}  // namespace palladion::render::opacity
