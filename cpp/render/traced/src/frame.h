// What a kernel that follows paths reads of a frame beside its triangles (shaders/view3d/traced_walk.slang), and what its node has for it:
// ports, parameters, slots and uses, which every kind here has first and in this order.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/graph/registry.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/render/view3d/takes.h"
#include "palladion/scene/description.h"

namespace palladion::render::traced::frame {

enum Param : std::uint32_t { kViewHash, kScene, kStep, kThrough, kParams };  // the first three are engine.view3d's, which id_step reads
enum Port : std::uint32_t { Formulas, Seen, Casters, Veils, Rows, kPorts };  // likewise the first
enum Slot : std::uint32_t { StepRecord, Records, Addresses, Meshes, Values, RowsAt, kSlots };

/// A see-through thing's share of light, by its place among the frame's draws.
view3d::Takes taken_by(const scene::Scene3&);
/// A frame's background, which it states as sRGB encodes it, as a view shows it.
std::array<float, 3> background_of(const scene::View&);
const view3d::FrameData& view_of(const void* frame);
/// The instants of the shutter that paths take turns at.
std::vector<std::uint32_t> steps_of(const scene::FrameDescription&);

std::vector<graph::SlotTemplate> slots();
/// The pass before all others, which writes the addresses.
graph::PassTemplate addresses_pass(const graph::NodeShape&);
/// A pass that follows paths, with its uses.
graph::PassTemplate follows(const char* name, const graph::NodeShape&);
/// How large the slots are, by their order; or why the frame can't be drawn.
graph::Sizes sizes(const graph::SizeContext&);
/// Fills them.
void put(const graph::CpuContext&, bool shown = false);

/// Of one of the pass's uses: where it lies, or its handle; 0: it has no such use.
std::uint64_t address_of(const graph::RecordContext&, const gpu::PassEncoder&, const graph::SlotRef&, bool handle = false);
/// What stands first in the constants of a kernel that follows paths, after the table of the rows' addresses is written.
struct Reads {
  std::uint64_t frame = 0, shaded = 0, seen = 0, casters = 0, veils = 0, rows = 0;
};
Reads reads(graph::RecordContext&, const gpu::PassEncoder&);

/// The kind's parameters and ports, and the forms of what they take.
std::vector<graph::ParamDecl> params(const graph::NodeKind& view);
std::vector<graph::PortDecl> ports(const graph::NodeKind& view);
std::vector<std::vector<std::string>> forms();

}  // namespace palladion::render::traced::frame
