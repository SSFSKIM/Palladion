// The nodes of the layers in the world (C4; docs/doperpowers/specs/2026-12-24-c4-world-layers-engine-design.md, "The graph";
// their logical halves are named in palladion/graph/today.h):
//
//   engine.lens2d   (content, cells, cell, disc, part)  <- the parts of the kept picture; a part of its copy as the lens
//                   blurs it. Shared: nothing of a frame is in its name.
//   engine.lens2d.drawn  the same of a picture of engine.layers2d. Its frame's alone.
//   engine.planes2d (its picture's name)  <- engine.cards2d; all that lies in one plane, laid on one another as light
//                   (planes.h), and halved for the lens.
//   engine.lens2d.plane (that name)  <- it; the same as the lens blurs it, another width at every place.
//   engine.world2d  (the layers' hash, the background, the frame's size)  <- kept parts, copies, pictures drawn for the
//                   frame; the picture in light, opaque, not cut at white: kWorldPicture, halves.
//   engine.world2d.planes  the same, and planes among them.
//   engine.world_light (a hash of all that it is made of)  the light of the frame's lamps on each layer and sheet that is lit
//                   (light.h). It is read by engine.world2d.lit, .planes.lit, engine.lens2d.lit, .drawn.lit and engine.planes2d.lit,
//                   which do what those without do, with a port more; their modules are the same sources with WORLD_LIT.
//   engine.cover2d  (a hash of all that it is made of)  <- the parts of a kept picture; how much light a drawing stops at each place of it, which engine.world_light
//                   reads for its shadows. Shared. engine.cover2d.drawn is the same of a picture of engine.layers2d, its frame's alone.
//   engine.over2d   <- that picture, the overlay; the picture with the overlay on it, as engine.composite lays one.
//
// The frame's data is regions::Producers::world (frame_world).
#pragma once
#include <cstdint>

#include "palladion/graph/registry.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/world2d/world.h"

namespace palladion::render::world2d {

inline constexpr char kGroup[] = "world2d";
inline constexpr char kCopyForm[] = "world2d.copy.v1";
inline constexpr char kPlaneForm[] = "world2d.plane.v1", kPlanePass[] = "planes2d.lay", kHalvePass[] = "planes2d.halve", kLensPlanePass[] = "lens2d.plane";
inline constexpr char kFindPass[] = "world2d.find", kLayPass[] = "world2d.lay", kOverPass[] = "world2d.over";
inline constexpr char kLightForm[] = "world2d.light.v1", kLightPasses[][20] = {"world_light.corners", "world_light.tiles", "world_light.fine", "world_light.inside"};
inline constexpr char kCoverForm[] = "world2d.cover.v1", kCoverPasses[][16] = {"cover2d.lay", "cover2d.halve"};
inline constexpr char kLensPasses[][16] = {"lens2d.light", "lens2d.gather", "lens2d.tiles"};

/// What the frame's graph reads (graph::build_today).
graph::WorldInputs world_inputs(const FrameWorld&);
/// frame_world, whose kept pictures and their lens copies take at most `most` bytes. Where they would take more, the copies'
/// cells get coarser, down to two fifths of that for all; then the largest pictures are drawn for the frame, as
/// coverage2d::read_layers has it. With what it laid out of them on the way.
struct WorldReads {
  std::shared_ptr<const FrameWorld> world;  // null: no layer is in the world
  std::shared_ptr<const coverage2d::LayerData> data;
  std::uint64_t bytes = 0;  // of what frames share: the parts by their first sizes, and the copies of them
};
WorldReads read_world(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources,
                      const std::shared_ptr<coverage2d::LayerStore>& store, std::shared_ptr<coverage2d::bin::PathStore> paths = nullptr,
                      std::shared_ptr<coverage2d::SoftStore> soft = nullptr, std::uint64_t most = coverage2d::kMostLayerBytes);

struct Options {
  /// Test-only: every pixel by itself, all layers at each of this many instants. 0: as the tiles share it.
  std::uint32_t exact = 0;
  /// Test-only, for the time it saves: each layer's mean over the shutter by itself, and then one on another.
  bool alone = false;
};
/// The kinds, their forms and members, and the presets' lines. On a registry with the composite's forms
/// (regions::register_composite), engine.layer2d's (coverage2d::register_coverage2d) and add_package_picture's.
void register_world2d(graph::Registry& r, const Options& options = {});
/// What draws layers on planes too, on a registry with those and engine.cards2d: its kernels are as many again as those of
/// a world without, and larger.
void register_planes2d(graph::Registry& r, const Options& options = {});

/// What lights the layers of a scene with lamps, on a registry with those, and with the planes' where it has them.
void register_world_light(graph::Registry& r, const Options& options = {});

/// A member of one of the lens's four kinds; and that kind.
graph::Implementation lens_member(const char* kind);
graph::NodeKind lens_kind(const char* kind);
/// engine.planes2d and engine.lens2d.plane, their form and members; on a registry with the layers' form.
void add_planes(graph::Registry& r);
/// engine.planes2d.lit, on a registry with those and the light's form.
void add_lit_planes(graph::Registry& r);
/// engine.world_light, its form and its member.
void add_light(graph::Registry& r);
graph::Params light_params(const FrameLight&);
/// engine.cover2d and engine.cover2d.drawn, which that reads.
graph::Params cover_params(const Cover&);
graph::NodeKind cover_kind(const char* kind);
graph::Implementation cover_member(const char* kind);
/// The port by which the kinds that are lit read it.
graph::PortDecl light_port();
graph::Params plane_params(const PlanePicture&);

}  // namespace palladion::render::world2d
