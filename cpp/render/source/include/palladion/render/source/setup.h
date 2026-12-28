// What a job of the frame loop needs beside its source and its sinks, made one way for everything that draws: the
// daemon and the programs that measure and compare it, so that what is timed is what ships.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "palladion/gpu/device_class.h"
#include "palladion/graph/exec.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/registry.h"
#include "palladion/ir/hash.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/render/package/package.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/regions/composite.h"

namespace palladion::render::rows { class Package; }

namespace palladion::render::source {

// A program's controls. Everything that ships takes them as they are.
struct Parts {
  // ActiveTiles: the view's storage goes back tile by tile, and the folds read only what is there.
  regions::ViewReads reads = regions::ViewReads::Whole;
  // On Apple's GPUs a view's transparent layers in tile memory (view3d::Layers::TileMemory), where the frame fits it: whole
  // videos on an M2 Pro mostly took 0.2 to 0.8 of the time that they take with lists in device memory, which draw the others.
  bool tile_layers = true;
  // The nodes that a source with TodayRoots::two_views asks for (Vulkan alone).
  bool two_views = false;
  bool under = true;  // register_shutter's
  // Those that draw the strands of a scene that has some (Brought::strands; add_strands), and with them the two views.
  bool strands = false;
  // And those that one with TodayRoots::lit asks for. A source of a registry that has them draws a frame
  // with a lamp that casts through them by itself (PackageSource).
  bool lit = true;
  // Whether the device has rays (gpu::RayFacts::enabled), for the nodes of the lamps' shadows. Without, such a source
  // refuses a frame with one, by name.
  bool rays = false;
  // And whether polished surfaces mirror what stands about them (sky::kSkyMirror, Vulkan alone). Without, they show the
  // sky, the lamps and the mean of the measured light at their place, as on a Mac; and through clear solids half as many rays go.
  bool mirrors = true;
  // And those that one with TodayRoots::cards asks for (with "coverage2d").
  bool cards = true;
  // And with rays, those that one with TodayRoots::sums asks for: all of the light, followed to its end.
  bool traced = false;
  // In place of the folds, and of the output kinds with their fused forms.
  std::function<void(graph::Registry&)> folds, outputs;
  // Who draws the overlay: today's nodes, or N5's 2D function where it is asked for by name, "coverage2d". Then its group
  // is in the registry, and "preview" and the masters of that registry name it. By a member's name, "coverage2d.front" or
  // "coverage2d.records", that member alone, the first wherever it fits. Any other name throws std::runtime_error.
  std::string overlay = "tier0";
  // Whether "coverage2d" keeps pictures of what stands still in a space that moves (Vulkan alone; add_kept_layers).
  bool layers = false;
  // Whether it draws the blurred pictures that change with the frame on the device (Vulkan alone; drawn_soft.h).
  bool soft = true;
  // Of the one scene that a program draws (SceneWorkers::brought): add_rows' tables, null for none.
  std::shared_ptr<const rows::Package> rows{};
  std::shared_ptr<const package::Package> shaders{};  // and add_shaders' own, by make_job
  std::shared_ptr<const exprnodes::Package> formulas{};  // and add_kernels', by make_job: a `master` preset asks for them
};

// Every node, form and output a package's frames use on a device class, frozen. Of the surfaces given as a formula, only
// the interpreter of the `preview` presets.
std::shared_ptr<const graph::RegistrySnapshot> make_registry(gpu::DeviceClass, const Parts& = {});

// The registry with the generated kernels of one scene's formulas (SceneWorkers::formulas), which the `master` presets
// draw. A scene with none needs it too: such a preset names the kernels' group. The same registry comes of every such scene.
std::shared_ptr<const graph::RegistrySnapshot> add_kernels(const graph::RegistrySnapshot&,
                                                           std::shared_ptr<const exprnodes::Package> formulas);

// The registry with a scene's own shaders (SceneWorkers::brought), which every preset draws them by. Their pictures are of
// another render epoch (package::render_epoch).
std::shared_ptr<const graph::RegistrySnapshot> add_shaders(const graph::RegistrySnapshot&,
                                                           std::shared_ptr<const package::Package> shaders);

// The registry with what works out the rows of a scene's tables for its copies (SceneWorkers::brought).
std::shared_ptr<const graph::RegistrySnapshot> add_rows(const graph::RegistrySnapshot&, std::shared_ptr<const rows::Package> tables);
// The registry with the finish (render/loop/finish.h), for frames of scenes that have one (Brought::finish).
std::shared_ptr<const graph::RegistrySnapshot> add_finish(const graph::RegistrySnapshot&);

// The registry whose lit surfaces may have a coat, a sheen or a gloss drawn out (render/view3d/layers.h), for a scene that states
// one (Brought::layers). As it was on a machine whose surfaces are not lit from their pixels.
std::shared_ptr<const graph::RegistrySnapshot> add_layers(const graph::RegistrySnapshot&);

// The registry with engine.meter (render/view3d/meter.h), for a job that measures frames (TodayRoots::measured).
std::shared_ptr<const graph::RegistrySnapshot> add_meter(const graph::RegistrySnapshot&);

// The registry of "coverage2d" with Parts::layers' nodes. Whose frames read them is the preset's (keeps_layers): the video of
// a preset that has them is as fast as without, or faster, and takes more memory
// (docs/doperpowers/specs/2026-12-23-n5-kept-layers-design.md, "Which preset keeps layers").
std::shared_ptr<const graph::RegistrySnapshot> add_kept_layers(const graph::RegistrySnapshot&);

// The registry with the nodes that draw layers in the world (cpp/render/world2d), for a scene that may have some
// (Brought::world), and with Parts::layers' own: those are read from kept pictures. All of them are Vulkan's.
std::shared_ptr<const graph::RegistrySnapshot> add_world(const graph::RegistrySnapshot&);
// That registry with what draws those of them that lie on planes, for a scene that may have some (Brought::planes). `quick`: a
// pixel in which planes meet out of focus takes fewer looks at them (world2d::Options::quick), for pictures while one works.
std::shared_ptr<const graph::RegistrySnapshot> add_planes(const graph::RegistrySnapshot&, bool quick = false);

// The registry with the nodes that a source with TodayRoots::two_views asks for (Parts::two_views). What the two have in
// common they share, their compiled pipelines too.
std::shared_ptr<const graph::RegistrySnapshot> add_two_views(const graph::RegistrySnapshot&);
// The registry with what draws strands, for a scene that has some (Brought::strands): hair, fur, grass. Of one without the two views, or without rays: null.
std::shared_ptr<const graph::RegistrySnapshot> add_strands(const graph::RegistrySnapshot&);
// The registry with the nodes that a source with TodayRoots::sums asks for (Parts::traced). Of one without rays: null.
std::shared_ptr<const graph::RegistrySnapshot> add_all_light(const graph::RegistrySnapshot&);

// A built-in preset on a device; `change` edits it first (its size, a program's own settings). The three below throw
// std::runtime_error, by name, for what the device or the registry refuses.
std::shared_ptr<const graph::ResolvedPreset> make_preset(std::string_view name, const graph::RegistrySnapshot&,
                                                         gpu::Device&,
                                                         const std::function<void(schema::PresetT&)>& change = {});
// Every pipeline a job of the preset can use, compiled: the slow part, and the same for two presets that choose the same
// groups. `base`: a set of this device's whose pipelines are taken where it has them. On so many threads; 0 is as many as
// help on this host.
std::shared_ptr<const graph::Pipelines> warm_pipelines(const graph::RegistrySnapshot&, const graph::ResolvedPreset&,
                                                       gpu::Device&, const graph::Pipelines* base = nullptr,
                                                       std::uint32_t threads = 0);
// The same set at once, made beside the frames, each of which waits for its own; what none asks for, while `idle` says so
// (graph::Pipelines::begin).
std::shared_ptr<const graph::Pipelines> begin_pipelines(const graph::RegistrySnapshot&, const graph::ResolvedPreset&,
                                                        gpu::Device&, const graph::Pipelines* base = nullptr,
                                                        std::uint32_t threads = 0, std::function<bool()> idle = {});

// Whose frames these are. The registry's content is the shader pack, without a scene's kernels (make_registry's): a
// surface's node holds its formula, and the engine's build the generator. The colour code has no hash of its own yet, so the
// engine's build stands for it: two builds never share an epoch or a colour configuration.
ir::Hash render_epoch(const ir::Hash& engine_build, const graph::RegistrySnapshot&, gpu::Device&);

// All of it in a job with neither source nor sink.
loop::EngineJob make_job(gpu::Device&, const ir::Hash& engine_build, std::string_view preset,
                         const std::function<void(schema::PresetT&)>& change = {}, const Parts& = {});

}  // namespace palladion::render::source
