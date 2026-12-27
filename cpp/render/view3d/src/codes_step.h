// The ending of a blurred frame that nobody reads but an encoder: its picture and engine.out.surface's linear plane in one
// form, for engine.shutter and engine.shutter.lookup (shaders/regions/shutter.slang, CODES). The tiles that need one read at
// a time and have no overlay are written as the encoder's samples by the kernels that look them up; the others are drawn into
// a picture of the form's own as ever, and one pass more turns their tiles into samples, with those of the first that have to
// wait for a pixel whose places are looked at one by one. The samples are the chain's,
// but for a code here and there where a driver rounds a last place otherwise in a kernel of its own.
//
// A node that takes the ending has two more own slots, from `first` on, and this file's pipelines behind its others.
#pragma once
#include <vector>

#include "shutter_step.h"
#include "tile_sort.h"

namespace palladion::render::view3d::codes_step {
using U = std::uint32_t;
using Address = std::uint64_t;

inline constexpr U kPicture = 0, kCells = 1, kSlots = 2;
/// The sample sizes that there is a form for.
inline constexpr U kBits[] = {8, 10};
/// Whether a list's tiles are written as samples at once.
constexpr bool at_once(U kind, bool bare) { return bare && (kind == tile_sort::kStill || kind == tile_sort::kAlong || kind == tile_sort::kAlongGlass); }

void add_slots(graph::Fragment&);  // at its end; and what the host reads of them
/// Their sizes, or why there is no such plane of this extent.
void sizes(const graph::SizeContext&, U bits, U first, graph::Sizes&);
/// What the kernels find behind the values' Params.
inline constexpr Address kCoding = 64;
void put(U width, U height, U bits, std::span<std::byte> after_params);

/// What a pass that writes samples uses more: for the first, `Write`.
void add_uses(graph::PassTemplate&, U first, gpu::Access);
/// The last pass, which reads the picture; its record. It reads no overlay, so `laden` here is whether the node has any input
/// for one, which may be absent: a list that then has no tile costs an empty dispatch.
/// `varied`: the pixels that are drawn after the others, with the tiles that wait for them.
graph::PassTemplate pass(U first, graph::SlotRef values, graph::SlotRef queue, graph::SlotRef varied, tile_sort::Has);
void record(const shutter_step::Named&, gpu::Pipeline*, U first, graph::SlotRef values, graph::SlotRef queue, graph::SlotRef varied, tile_sort::Has);
/// The push of a kernel that writes samples at once, from the one that writes a picture.
shutter_step::Push at_once(const shutter_step::Named&, U first, shutter_step::Push);

/// For each of the node's `forms` by the lights: a kernel for each kind that is written at once; and last the one that reads the picture.
constexpr U pipelines(U forms) { return 3 * forms + 1; }
constexpr U pipeline(U kind, U lights) { return kind + 3 * lights; }
static_assert(tile_sort::kStill == 0 && tile_sort::kAlong == 1 && tile_sort::kAlongGlass == 2);
/// `given`: over views that other nodes draw; `posed`: from one view in the middle of the shutter; `aired`: of a frame with something in its air, whose views are given.
void add_pipelines(graph::Executable&, U bits, bool given, bool posed = false, bool aired = false);

/// The form of `kind`'s member `member` with that ending.
graph::FusedForm form(const char* kind, const char* group, const char* member, U bits, graph::Executable);

}  // namespace palladion::render::view3d::codes_step
