// What the nodes share whose kernels follow rays over a view's surfaces and light what those meet (shaders/view3d/mirror.slang, and
// gather.slang, which takes that one's first half): the frame's values, the table of what a pass reads, and the ports that all of it comes by.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/exec.h"
#include "palladion/graph/registry.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/description.h"

namespace palladion::render::sky::sends {

using U = std::uint32_t;
using A = std::uint64_t;

enum Param : U { kView, kScene, kStep, kLight, kWhole, kThrough, kReach, kOpaque, kSheer, kOwnParams };  // the first three are engine.view3d's, which id_step reads
enum Port : U { Formulas, Seen, Shares, Round, Scene, Casters, Veils, Materials, Rows, kOwnPorts };
inline constexpr U kMostRecords = 6;

// mirror.slang's.
struct MirrorFrame {
  U first, own, steps;
  float least;
  U mask, room, list;
  float reach;
  U lit, lamps, glints, lights;
  U casts[2];
  U stands, takes, things;
  float seen;
  U times, set, overs, turn, records;
  float turns, found, bent, dulls, chance, far, slack;
  U patches;
  float alike;
  U alone, moves, sets, throws;
  U grid, mine, evens;
  float same, leans;
  U begins, tires, pools, pieces, mixes;
  float narrow, wide, wide_plain, little, widely, blends;
  U deep, open;
  float slides;
  U cells;
  float cell_step;
  U keeps;
  float asks, cell_least;
  float quiet;
  U stops;
  float past;
  U every;
};
static_assert(sizeof(MirrorFrame) == 256);
struct MirrorTable {
  A others, rest, round_rest, k, s, more, part, a, b, light, scene;
  std::array<A, view3d::kMostNodes> casters, veils;
  U round_room, has;
  view3d::LampShares shares;
  view3d::ManyShares many;
  A record, stands;
  std::array<A, kMostRecords> of;
  A material_rest, material_first;
  U material_room, round_size;  // the last: of the picture, for the knots, width | height << 16
  A knots;                      // the round's, or 0
  A sent, linear;               // handles
  A moved;
  A marks, news, cells, stops;
  std::array<A, 4> lit;
  std::array<U, 4> had;
  A rows;
  A hidden;                     // of pixels whose surfaces nobody sees, a bit each; 0: all are seen
};
static_assert(sizeof(MirrorTable) == 88 + 128 + 8 + sizeof(view3d::LampShares) + sizeof(view3d::ManyShares) + 216);

/// A kind with those ports and params, and an output as large as the surfaces.
graph::NodeKind kind(const graph::Registry&);
/// The forms that those ports take.
std::vector<std::vector<std::string>> forms();
/// What a node is made of: its params, and its inputs from Scene on, `casters` by view3d::share_nodes.
struct Made {
  graph::Params params;
  std::vector<std::vector<graph::Input>> inputs;  // all of them but for Shares and Round, which stand empty
};
Made made(graph::GraphBuilder&, const scene::FrameDescription&, const std::vector<graph::Input>& formulas, graph::NodeRef surfaces, const std::optional<graph::NodeRef>& scene, const std::vector<graph::Input>& materials, U step, U light, bool whole,
          std::span<const std::array<std::optional<graph::NodeRef>, 2>> casters);

const view3d::FrameData& view_of(const void* frame);
/// Where what follows a MirrorFrame begins, in bytes.
struct Places {
  std::size_t takes = 0, stands = 0, sets = 0, moves = 0, throws = 0, begins = 0, things = 0, bytes = 0;  // the first five: 0 for none
};
Places places(const graph::Node&, const view3d::FrameData&);
/// `f` and what follows it, but for what is a node's own in it. `whole`: at all of the shutter's moments, whatever the view shows.
void put(const graph::CpuContext&, MirrorFrame f, std::byte* to, bool whole);

/// The uses of a pass that shades what rays meet; `addresses`, `values`: the node's own slots.
std::vector<graph::UseTemplate> uses(const graph::NodeShape&, graph::SlotRef addresses, graph::SlotRef values);
/// Where a pass that is being recorded finds them; 0: it doesn't use that.
struct Reads {
  graph::RecordContext& c;
  gpu::PassEncoder& e;
  U find(const graph::SlotRef&) const;
  A address(const graph::SlotRef&) const, handle(const graph::SlotRef&) const, bytes(const graph::SlotRef&) const;
  const gpu::SlotDecl& slot(U use) const;
};
/// Of the ports above; the rest of it is the node's. `sent`: the last of Round is the grid of what surfaces send on (view3d/sent_grid.h).
MirrorTable table(const Reads&, bool sent);
inline A table_bytes(const graph::Node& n) { return sizeof(MirrorTable) + sizeof(A) * n.inputs[Rows].size(); }
graph::TableRow put_table(const Reads&, MirrorTable);

}  // namespace palladion::render::sky::sends
