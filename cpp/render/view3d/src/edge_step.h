// The passes that clean the edges of a sharp view's opaque surfaces after it is lit, for the kinds of view.h with edges
// (shaders/view3d/edges.slang and its passes).
//
// The raster keeps its four samples. Where the picture that a viewer sees differs visibly from one pixel to the next, a
// pixel gets the light of every surface in it by its area, as shares of 64 places, in the place of what four samples see:
//
//   1. "range" finds of each tile of 8 x 8 pixels between which colours it lies;
//   2. "near" takes the tiles that differ from what is round them, "apart" the pixels there that do;
//   3. "name" lists each tile's triangles, those that its samples see and their neighbours in the mesh, with their sides;
//   4. "areas" finds which of them is nearest at each place, "crowd" the same for a pixel with many;
//   5. of a lit view "lend" finds the light of each surface, in the pixel's own samples or in the nearest that show it:
//      it is dear, and there already;
//   6. "shade" stores the pixel as the resolve does: four parts, each first of the surface that its sample sees, which add
//      up to the areas. It lights the surfaces of any other view, each once. What is transparent, the cards and the
//      overlay lie over the parts as over any pixel's samples.
//
// A frame that differs nowhere pays the first two alone. The pools are sized as a view's others are: a frame that
// needs more is drawn again, and never drawn otherwise. What a pixel gets follows from the frame alone, whatever order the
// threads work in.
#pragma once
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::edge_step {
using U = std::uint32_t;

/// Own slots after all of the node's, of which the first is `first`; and capacities after the node's.
enum Slot : U { Ranges, Tiles, Open, Picked, Triangles, Parts, kSlots };
std::vector<graph::SlotTemplate> slots();
std::vector<std::string> capacities();
inline constexpr U kCapacities = 3;

/// Where the node keeps what the passes read. `counts`: the bytes before the passes' own part of the node's counters, which
/// is sent to the GPU and read back with them; `report`: how many of them lie before the shaders' report.
struct Own {
  U first, step, records, shaded, counters, counts, report;
  static constexpr U kNot = ~0u;
  graph::SlotRef ids{};                      // the triangle that each sample sees
  U depth = kNot, heads = kNot;              // for a view with cards
  U films = kNot;                            // a texture of one place where the frame has none
  bool lit = false, cards = false;
};
/// How many follow the resolve in the fragment, one after another.
constexpr U passes_of(bool lit) { return lit ? 12 : 11; }
/// `resolve`: the uses that read surfaces, light and pictures are the resolve's own.
std::vector<graph::PassTemplate> passes(const graph::NodeShape&, const Own&);

/// What the counters have more.
inline constexpr U kCountsBytes = 48;
/// The slots' bytes, and the pools' rooms as counts; `first`: which capacity is the first of these.
void sizes(const graph::SizeContext&, U first, graph::Sizes&);
/// abi::EdgeFrame and what follows it, after the step's records: for a frame shown by this view transform
/// (regions::CompositeFrame::view).
std::uint64_t frame_bytes(const FrameData&, U look);
void put_frame(const graph::CpuContext&, const FrameData&, const Own&, float contrast, std::byte* to);
void put_counts(const graph::Sizes&, std::byte* to);
void judge(graph::Judgement&, std::span<const std::byte> counts, U first);

/// The pipelines, one after another in the executable: range, near, apart, name, areas, crowd, shade and, of a lit view,
/// lend, of another shade again, for a frame with cards. The modules are of a library of their own.
inline constexpr U kPipelines = 8;
void add_pipelines(graph::Executable&, bool lit);
/// `frame`: the bytes of the records before abi::EdgeFrame. The pipelines are kPipelines of them.
void record(graph::RecordContext&, U pass, const Own&, std::uint64_t frame, std::span<gpu::Pipeline* const>);

}  // namespace palladion::render::view3d::edge_step
