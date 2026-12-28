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
//   engine.over2d   <- that picture, the overlay; the picture with the overlay on it, as engine.composite lays one.
//
// The frame's data is regions::Producers::world (frame_world).
#pragma once
#include <cstdint>

#include "palladion/graph/registry.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/world2d/world.h"

namespace palladion::render::world2d {

inline constexpr char kGroup[] = "world2d", kQuickGroup[] = "world2d.quick";
inline constexpr char kCopyForm[] = "world2d.copy.v3";
inline constexpr char kPlaneForm[] = "world2d.plane.v1", kPlanePass[] = "planes2d.lay", kHalvePass[] = "planes2d.halve", kLensPlanePass[] = "lens2d.plane";
inline constexpr char kFindPass[] = "world2d.find", kLayPass[] = "world2d.lay", kAskPass[] = "world2d.ask", kLooksPass[] = "world2d.looks", kOverPass[] = "world2d.over";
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
  /// For the pixels in which planes meet, or their covers do, and which are laid by many looks each: how many words of the GPU's
  /// memory there are, for each pixel of the frame. From three quarters of it on the frame passes over to how its layers' means
  /// lie on one another, which costs no more than a frame where nothing meets and is blurred where things do; with no room left
  /// all of it is laid so. 0: 6 where anything is out of focus or moves, else 2, at most about 5 ms on an L4 at 1080 lines.
  double room = 0;
  /// A pixel's things that a lens or the shutter spreads are laid by 16 looks in place of 64. The member's group is kQuickGroup then,
  /// since it draws other pictures.
  bool quick = false;
};
/// The kinds, their forms and members, and the presets' lines. On a registry with the composite's forms
/// (regions::register_composite), engine.layer2d's (coverage2d::register_coverage2d) and add_package_picture's.
void register_world2d(graph::Registry& r, const Options& options = {});
/// What draws layers on planes too, on a registry with those and engine.cards2d: its kernels are as many again as those of
/// a world without, and larger.
void register_planes2d(graph::Registry& r, const Options& options = {});

graph::Implementation lens_member(const char* kind);
/// engine.planes2d and engine.lens2d.plane, their form and members; on a registry with the layers' form.
void add_planes(graph::Registry& r);
graph::Params plane_params(const PlanePicture&);

}  // namespace palladion::render::world2d
