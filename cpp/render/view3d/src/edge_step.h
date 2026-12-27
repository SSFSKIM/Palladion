// The passes that clean the edges of a sharp view's opaque surfaces after it is lit, for the kinds of view.h with edges
// (shaders/view3d/edges.slang and its passes).
//
// The raster keeps its four samples. Where the picture that a viewer sees differs visibly from one pixel to the next, a
// pixel gets the light of every surface in it by its area, as shares of 64 places, in the place of what four samples see:
//
//   1. "apart" takes the pixels whose samples show colours that a viewer tells apart, "open" the tiles of 8 x 8 pixels with
//      such ones or beside them; and those that show another colour than the pixel to the right or below, for what is
//      narrower than the way between their samples may lie there;
//   2. "name" lists each tile's triangles, those that its samples see and their neighbours in the mesh, with their sides,
//      and which of them touch each pixel; "name many" does so for the few tiles with more of them than its memory holds;
//   3. "areas" finds which of them is nearest at each place, and of whom each surface has its light: of the pixel's own
//      samples that see it, or of the nearest that does;
//   4. "shade" shades the surfaces that are narrower than a pixel at their own places, for the samples meet such a one at one
//      height or pass it by;
//   5. "store" stores the mean of the areas as the pixel's, and leaves its samples what they see (edges_store.slang).
//
// Nothing else is lit or shaded again, but what no sample near sees, so the passes are the same for every kind of view: they
// read its triangles, and which of them its samples see at which depth, and work on what it has stored. What a later pass folds
// over the samples, glass and cards, lets the areas' mean through as it does the samples, unless it ends in the pixel: then the pixel is as
// four samples have it (resolve_pixel.slang, areasBehind). For a lens (lens.h), which looks a view's pixels up one by one, a cleaned
// pixel's record goes on with its surfaces, each with its light, its share and its depth (shaders/view3d/edge_surfaces.slang).
//
// A frame that differs nowhere pays the first two alone. The pools are sized as a view's others are: a frame that needs more is
// drawn again, and never drawn otherwise. What a pixel gets follows from the frame alone, whatever order the threads work in.
#pragma once
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::edge_step {
using U = std::uint32_t;

/// Own slots after all of the node's, of which the first is `first`; and capacities after the node's.
enum Slot : U { Tiles, Open, Many, Picked, Triangles, Parts, Anew, kSlots };
std::vector<graph::SlotTemplate> slots();
std::vector<std::string> capacities();
inline constexpr U kCapacities = 3;

/// Where the node keeps what the passes read. `counts`: the bytes before the passes' own part of the node's counters, which
/// is sent to the GPU and read back with them; `report`: how many of them lie before the shaders' report.
struct Own {
  U first, step, records, shaded, counters, counts, report;
  graph::SlotRef ids{}, depth{};  // the triangle that each sample sees, and the raster's depth there
  bool lit = false;
};
/// How many follow the resolve in the fragment, one after another.
inline constexpr U kPasses = 12;
/// `resolve`: the uses that read surfaces, light and pictures are the resolve's own.
std::vector<graph::PassTemplate> passes(const graph::NodeShape&, const Own&);

/// Whether a lens looks through a view of this kind, of a frame of this height: a cleaned pixel's record then goes on with its surfaces, and
/// is one of kLensRecord words beside the one of kRecord that its samples may have had.
bool for_lens(std::string_view kind, const scene::FrameDescription&, U height);
inline constexpr U kRecord = 16, kLensRecord = 32;

/// What the counters have more.
inline constexpr U kCountsBytes = 32;
/// The slots' bytes, and the pools' rooms as counts; `first`: which capacity is the first of these.
void sizes(const graph::SizeContext&, U first, graph::Sizes&);
/// abi::EdgeFrame and what follows it, after the step's records: for a frame shown by this view transform
/// (regions::CompositeFrame::view).
std::uint64_t frame_bytes(const FrameData&, U look);
/// `shades`: the view is shaded by its triangles alone, so that one that no sample sees can be too.
void put_frame(const graph::CpuContext&, const FrameData&, float contrast, bool shades, std::byte* to);
void put_counts(const graph::Sizes&, std::byte* to);
void judge(graph::Judgement&, std::span<const std::byte> counts, U first);

/// The pipelines, one after another in the executable. The modules are of a library of their own.
inline constexpr U kPipelines = 7;
void add_pipelines(graph::Executable&, bool lit);
/// Of those the modules that shade, each with the one for surfaces with images: for images_step::with_images.
std::span<const std::array<std::shared_ptr<const gpu::ShaderModule>, 2>> image_modules();
/// `frame`: the bytes of the records before abi::EdgeFrame. The pipelines are kPipelines of them.
void record(graph::RecordContext&, U pass, const Own&, std::uint64_t frame, std::span<gpu::Pipeline* const>);

}  // namespace palladion::render::view3d::edge_step
