// The transparent surfaces and the cards of one step of a view, for a node that draws several views of a frame and wants
// their layer by itself (shutter.cpp; shaders/view3d/glass_pixel.slang says what a pixel of it keeps): the stored view's
// lists per pixel, built over a raster of raster_step's, with the same pools, queues and kernels, and the same demands
// told to the graph where a pool was too small. The views share the slots, one after another; a header each says what
// its pools were asked for. The node routes the pixels into the queues itself (motion.slang's csMotionGlass).
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/raster_step.h"

namespace palladion::render::view3d::glass_step {
using U = std::uint32_t;

/// The slots, in this order, of which the node's first is `first`; and the capacities, which are all of the node's.
enum Slot : U { Glyphs, Curves, Words, Initial, Pools, Report, Heads, Nodes, Indirect, kSlots };
std::vector<graph::SlotTemplate> slots();
std::vector<std::string> capacities();
/// The bytes of a view's header in Pools and Report, and where in it are the resolve's report and the queues.
inline constexpr U kHeader = 120, kReport = 16, kQueues = 40;

/// Where the node keeps them, and the raster's own slots of the view. `lit`: the layer is lit as engine.lit3d lights what is
/// transparent, over id_step's raster, in `color`, whose addresses with lit_step's head are in this slot; and what a pixel
/// keeps is engine.shutter.glass', its samples too, over a view that is lit already. One view, then.
struct Own {
  U first, uniforms, records, color, depth, meshes;
  static constexpr U kNot = ~0u;
  U lit = kNot;
  U operator()(Slot s) const { return first + s; }
};
/// The passes of a view, each with these uses first. `resolve` runs once for every page (Axis::Band), and the node adds
/// the textures that it writes; `report` is one for all views.
graph::PassTemplate clear(const Own&), initialize(const Own&), arguments(const Own&), resolve(const Own&), report(const Own&);
graph::PassTemplate build(gpu::DeviceClass, const graph::NodeShape& view, const Own&);
/// The films, blended into the view's raster (see_through.slang).
graph::PassTemplate films(gpu::DeviceClass, const graph::NodeShape& view, const Own&);
/// The pools' sizes for a view on textures of this size, into `s`, whose counts are empty as yet; false with its error.
bool sizes(const graph::SizeContext&, U width, U height, U views, const Own&, graph::Sizes& s);
/// `samples`: the pool of the pixels that keep theirs; where none does the header's own stays empty.
void upload(const graph::CpuContext&, U views, const Own&, gpu::BumpCounterWords samples = {.capacity = 16});
graph::Judgement judge(U views, std::span<const std::byte> report, bool samples = false);

/// The pipelines: a mesh's and a card's fragments, the arguments', then a queue's each: four classes and the short lists.
inline constexpr U kPipelines = 9;  // and last the films'
using ExecPipeline = graph::PipelineDesc;
/// `materials`: of a lit layer whose surfaces may wear a package's material.
std::vector<ExecPipeline> pipelines(bool lit = false, bool materials = false);
std::vector<std::shared_ptr<const gpu::ShaderModule>> modules(bool lit = false, bool materials = false);

void record_clear(graph::RecordContext&), record_initialize(graph::RecordContext&), record_report(graph::RecordContext&);
/// Writes through_ways.slang's ThroughWays into the pass's table and says where; 0: the recording is refused.
using WaysOf = std::function<std::uint64_t(gpu::PassEncoder&)>;
/// `meshes`: of pipelines()' first, `cards` the second; `ways`: for those that keep each fragment's way.
void record_build(graph::RecordContext&, const raster_step::Pipelines& meshes, gpu::Pipeline* cards, U view, U step, const raster_step::Target&, bool blended, bool lit = false, const WaysOf& ways = {});
/// All of a view's see-through surfaces, for a node with a raster of its own: what it pushes but for the table, and the pass's use
/// that its surfaces begin at (the surfaces' products, once each). False where something cannot be pinned: the recording is refused.
bool draw(graph::RecordContext&, gpu::PassEncoder&, const raster_step::Pipelines&, const abi::Raster&, U first, U step);
/// With pipelines()' last.
void record_films(graph::RecordContext&, const raster_step::Pipelines&, U view, U step, const raster_step::Target&, bool blended);
void record_arguments(graph::RecordContext&, std::span<gpu::Pipeline* const>, U view);
/// Says to an encoder that its kernel, which routes the pixels, takes tickets of the view's queues.
void declare_queues(gpu::PassEncoder&, U use, U view, const graph::Sizes&);
/// Layer flags (glass_pixel.slang).
inline constexpr U kDisplay = 1u << 16, kSharp = 1u << 17, kOne = 1u << 18, kShown = 1u << 19;
void record_resolve(graph::RecordContext&, gpu::PassEncoder&, std::span<gpu::Pipeline* const>, U view, U width, U height, std::uint64_t layer, U sample_words = 0);

}  // namespace palladion::render::view3d::glass_step

namespace palladion::render::view3d {
/// engine.shutter.glass.materials' implementation (shutter_glass.cpp), for a registry of a package with a surface's shader; its kind
/// comes with engine.shutter.glass.
void register_shutter_material_glass(graph::Registry&);
}  // namespace palladion::render::view3d
