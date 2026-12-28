// The passes that clean the edges of a sharp view's opaque surfaces after it is lit, for the kinds of view.h with edges
// (shaders/view3d/edges.slang and its passes).
//
// The raster keeps its four samples. Where the picture that a viewer sees differs visibly from one pixel to the next, a
// pixel gets the light of every surface in it by its area, as shares of 64 places, in the place of what four samples see:
//
//   1. "apart" takes the pixels whose samples show colours that a viewer tells apart, "open" the tiles of 8 x 8 pixels with
//      such ones or beside them, "pick" of their pixels those round which more than one triangle is seen;
//   2. "each" finds in one thread which places of a pixel each surface has (edges_pixel.slang): it goes through the triangles there, those
//      that the samples see and their neighbours in the mesh, and finds which of them is nearest at each place. "crowded" does so with a
//      group for each of the few pixels with more triangles than a thread keeps;
//   3. "lend" finds the light of a surface that no sample of its pixel sees: that of the nearest sample round it that does;
//   4. "shade", in a view that a lens looks through, shades anew those surfaces that are narrower than a pixel, at their own places: the
//      samples meet such a one at one height or another, and a lens would make a string of discs of that;
//   5. "keep" puts it together. With the pixel's samples lies then which places each one's surface has, and what no sample sees: five lights
//      with their places, for whoever reads the pixel (regions/area_record.slang).
//
// Nothing is lit again, and shaded only what no sample near sees and, for a lens, what is narrow, so the passes are the same for every kind of view: they
// read its triangles, and which of them its samples see, and work on what it has stored. Glass and cards are folded over
// the pixel's lights after these passes (resolve_store.slang), and films, which lie on the samples already, are taken off what is lent.
//
// A frame that differs nowhere pays the first two alone. The pools are sized as a view's others are: a frame that needs more is
// drawn again, and never drawn otherwise. What a pixel gets follows from the frame alone, whatever order the threads work in.
#pragma once
#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::edge_step {
using U = std::uint32_t;

/// Half planes over the 64 places, which "areas" reads (edge_requests).
inline constexpr char kHalfLayout[] = "view3d.edges.half";

/// Own slots after all of the node's, of which the first is `first`; and capacities after the node's.
enum Slot : U { Tiles, Open, Pixels, Crowded, Kept, Borrows, Anew, kSlots };
std::vector<graph::SlotTemplate> slots();
std::vector<std::string> capacities();
inline constexpr U kCapacities = 1;

/// Where the node keeps what the passes read. `counts`: the bytes before the passes' own part of the node's counters, which
/// is sent to the GPU and read back with them; `report`: how many of them lie before the shaders' report.
struct Own {
  U first, step, records, shaded, counters, counts, report;
  graph::SlotRef ids{};  // the triangle that each sample sees
  std::optional<graph::SlotRef> left{};   // of a lit view, which pixels its resolve has left to a second kernel (left_over.slang)
  std::optional<graph::SlotRef> films{};  // what is blended over each (see_through.slang), in a view that has room for films
  bool lit = false;
  graph::SlotRef depth{};  // of the samples, for a view that a lens may look through
};
/// How many follow the resolve in the fragment, one after another.
inline constexpr U kPasses = 15;
/// `resolve`: the uses that read surfaces, light and pictures are the resolve's own.
std::vector<graph::PassTemplate> passes(const graph::NodeShape&, const Own&);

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

/// Whether a lens looks through a view of this kind, of a frame of this height.
bool for_lens(std::string_view kind, const scene::FrameDescription&, U height);

/// The pipelines, one after another in the executable. The modules are of a library of their own. `shades`: as put_frame's.
inline constexpr U kPipelines = 10;
/// The modules that have another where a frame has images, and that one (images_step::with_images).
std::span<const std::array<std::shared_ptr<const gpu::ShaderModule>, 2>> image_modules();
void add_pipelines(graph::Executable&, bool shades);
/// Of a frame: the bytes of the records before abi::EdgeFrame; whether it has films, and whether its resolve leaves pixels to Own::left.
/// And whether a lens looks through the view (lens.h): then every edge is by area that is in focus or nearly so.
struct Now { std::uint64_t frame; bool films, left, lens; };
/// The pipelines are kPipelines of them.
void record(graph::RecordContext&, U pass, const Own&, const Now&, std::span<gpu::Pipeline* const>);

}  // namespace palladion::render::view3d::edge_step
