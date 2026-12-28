// What the node's two members share.
#pragma once
#include <algorithm>
#include <array>
#include <stdexcept>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"

namespace palladion::render::coverage2d::parts {

inline ir::Hash step_of(std::span<const graph::Node* const> nodes) { return nodes.front()->params[0].hash; }

inline const FrameData& frame_data(const regions::FrameContext& ctx) {
  if (!ctx.producers.coverage)
    throw std::invalid_argument("the frame context holds no coverage data (coverage2d::FrameData::make)");
  return *ctx.producers.coverage;
}

// The four 3D positions among a pixel's samples, a byte each.
uint32_t point_samples();
// The pass that writes the pictures' places with their addresses: the paints' stream, then the places. `at`: their byte in
// the stream. A step without any dispatches nothing.
struct PlacesPush {
  uint64_t from = 0, to = 0;
  uint32_t first = 0, count = 0;
  std::array<uint64_t, 4 * PLACE_ADDRESSES> at{};
};
static_assert(sizeof(PlacesPush) == 120);
void gather_counts(std::vector<graph::Count>&, const PaintTable&);
graph::Sizes size_gathers(const graph::SizeContext&, graph::Sizes);
constexpr uint32_t kMostPlaces = 1 << 14;  // one pass writes: as many as thousands of blurred draws have
// It names the pictures that the package's shaders make for the node too, whose addresses it writes, and then those that draw the
// frame's blurred pictures (drawn_soft.h), each kind's last port. A kind that draws such pictures itself has that one port alone.
graph::PassTemplate places_pass(gpu::DeviceClass, uint32_t paints, uint32_t places, const graph::NodeShape& shape);
// The uses of those pictures: of the places pass, and of every pass that reads the places, for it reads the pictures at the addresses
// in them. One that says nothing of them reads what another slot has written there since: their memory is given on after their last use.
void read_placed(graph::PassTemplate&, const graph::NodeShape&);
std::string shaded_error(const regions::FrameContext&, std::span<const graph::Node* const>);  // empty: the graph and the frame's data agree on them
std::vector<uint64_t> front_slots(const bin::Upload&);  // the bytes that the front passes take for it, by buffer
gpu::ComputePipelineDesc places_kernel(std::vector<std::shared_ptr<const gpu::ShaderModule>>& modules);
inline uint64_t places_bytes(const PaintTable& t) { return std::max<uint64_t>(t.places.size() * sizeof t.places[0] + t.probe_words*4, 16); }
void record_places(graph::RecordContext& c, const PaintTable& table, uint64_t at, gpu::Pipeline* pipeline, const loop::ResidentSet* residents);  // `residents`: what of them lies in resident memory; or null
// The same of several tables, each from its byte `at` of the stream to its byte `to` of the places.
struct PlacesOf {
  const PaintTable* table;
  uint64_t at = 0, to = 0;
};
void record_places(graph::RecordContext& c, std::span<const PlacesOf> all, gpu::Pipeline* pipeline, const loop::ResidentSet* residents);
// coverage2d_compose_paint, whose kernels composite records with gradients, blends and levels.
std::shared_ptr<const gpu::ShaderModule> paint_kernels(const Options&);

inline void count_stream(uint64_t bytes) {
  if (auto* counts = regions::CounterScope::current()) counts->overlay_stream_bytes += bytes;
}

// The group's forms and the overlay's layout, the same for every member.
inline graph::Implementation member(const char* id) {
  graph::Implementation i;
  i.kind = kKind;
  i.id = id;
  i.group = kGroup;
  i.forms = {regions::kOverlayTiled, graph::kIds, {{kLayerForm}, {regions::kOverlayTiled}, {regions::kShaderPaint, kFieldForm}, regions::picture_forms(), {kLayerForm}}};
  i.exec.outputs = [](const graph::SizeContext& c) {
    return std::vector<std::vector<uint64_t>>{
        {regions::overlay_pixel_bytes(c.width, c.height), regions::overlay_tile_bytes(c.width, c.height)}, {}};
  };
  return i;
}

// A pass that reads its node's runs and kept layers finds their addresses in its table (PassTemplate::table), the last slot:
// two of each run, its pixels and its tiles, then the layers'. `read_products` adds the slot and the uses.
uint32_t layers_of(const graph::NodeShape&);
uint32_t views_of(const graph::NodeShape&);
uint32_t view_port(std::string_view kind);  // which of the inputs they are
// Before all of them stand the handles of its views, the first one last: the table's address is that of what follows.
void read_products(graph::Fragment&, graph::PassTemplate&, uint32_t runs, uint32_t layers, uint32_t views = 0, uint32_t view_port = 0);
uint64_t product_table_bytes(size_t runs, size_t layers, size_t views = 0);
// Its address; 0: the pass has none. `reads`: the layers that the node reads, whose parts may lie in nodes of many (StepLayers::made).
uint64_t write_products(const graph::RecordContext&, const gpu::PassEncoder&, const StepLayers* reads);
const StepLayers* step_layers(const graph::RecordContext&);  // the node's; null: it reads none
size_t view_count(std::span<const graph::Node* const>);
size_t product_count(const graph::SizeContext&);  // how many layers the table of an uncut step names
// Of a node that draws several pictures (engine.layers2d), whose layers are held once each: by picture, where in the table
// its own addresses begin, one for each of its reads.
uint64_t picture_table_bytes(const DrawnLayers&, size_t views);  // before each picture's stand the views' handles, as above
std::vector<uint64_t> write_picture_products(const graph::RecordContext&, const gpu::PassEncoder&, const DrawnLayers&);
// The bytes of a stored tile's pixels, and of a tile's record.
constexpr uint64_t kTilePixels = uint64_t(regions::kOverlayTile) * regions::kOverlayTile * 16, kTileRecord = 16;
const DrawnLayers& drawn_layers(const regions::FrameContext&);
inline std::vector<std::vector<uint64_t>> layers2d_outputs(const graph::SizeContext& c) {
  const uint64_t tiles = std::max<uint64_t>(drawn_layers(regions::FrameContext::from(c.frame)).tiles(), 1);
  return {{tiles * kTilePixels, tiles * kTileRecord}};
}
// Whether a drawing has groups or paints and so is one for the passes that fold. More than their own rule
// (bin::Upload::folds) would be no harm, and less a refusal.
template <typename Draws>
bool folds_of(const Draws& draws, std::span<const scene::DrawGroup> groups) {
  return std::ranges::any_of(groups, [](const scene::DrawGroup& g) { return g.clipped || g.isolated(); }) ||
         std::ranges::any_of(draws, [](const auto& each) {
           const scene::Draw2& d = [&]() -> const scene::Draw2& { if constexpr (requires { each->paint; }) return *each; else return each; }();
           return d.paint != scene::PaintKind::Solid || d.edge || d.blend != schema::BlendMode::Normal;
         });
}

// `folds`: the one for steps with groups or paints, else for steps of solid draws.
graph::Implementation front_member(const Options&, bool folds);
// The member for a step that is cut into runs and the kept layers about them (stack.cpp).
graph::Implementation stack_member();
// What the front passes work on, and the first of them, if any, that would draw it for longer at once than the graph lets a
// dispatch last on apple_tile (front_cost.h).
std::vector<graph::Count> front_counts(const bin::Upload&);
const char* too_long(const bin::Upload&);
// The same of engine.layer2d.
graph::Implementation layer_member(const Options&, bool folds);
graph::Implementation packed_layer_member();
// And of engine.cards2d (drawn_cards.h).
graph::Implementation cards_member(const Options&, bool folds);
// And of engine.parts2d (frame_parts.h).
graph::Implementation parts_member(const Options&, bool folds);
// Of engine.layers2d: by the front passes, and by the CPU's records.
graph::Implementation layers2d_member(const Options&, bool folds);
graph::Implementation layers2d_records(const Options&);
// Of engine.soft2d.
graph::Implementation soft_member(const Options&);
// Of engine.soften2d (soften.cpp).
graph::Implementation soften_member();
// The scratch between a picture's two passes.
inline uint64_t half_blurred_bytes(const CellsJob& job) { return (uint64_t(job.width) * job.height * (job.mean.colour ? 8 : 4) + 255) & ~uint64_t(255); }

}  // namespace palladion::render::coverage2d::parts
