// The tiles of a blurred frame, sorted before its picture is looked up, for the nodes that make one (engine.shutter, and
// engine.shutter.need, .motion and .lookup): shaders/regions/shutter_tiles.slang has the kernels and tile_class.slang the rule.
// A node says where it keeps what they read and write, in slots of its own or in products, adds their passes where it wants
// them and draws from the lists. Private to those nodes, like shutter_step.h.
//
// Which tiles of a second view are wanted is Need's second part: without a place for them it opens none. Which pixels want
// what lies under the nearest surfaces is found while the picture is looked up, and is not here.
#pragma once
#include <optional>
#include <vector>

#include "palladion/render/regions/tile_list.h"
#include "shutter_step.h"

namespace palladion::render::view3d::tile_step {
using U = std::uint32_t;
using Address = std::uint64_t;

/// tile_class.slang's kinds; listOf's lists, twice as many: again for the tiles that no overlay has anything in.
inline constexpr U kStill = 0, kAlong = 1, kAlongGlass = 2, kPlain = 3, kGeneral = 4, kGlass = 5, kKinds = 6, kTileLists = 2 * kKinds;
/// The picture's kernel of each kind.
inline constexpr const char* kPictures[] = {"csStill", "csAlong", "csAlongGlass", "csPlain", "csGeneral", "csGlass"};
static_assert(std::size(kPictures) == kKinds);
constexpr bool with_glass(U kind) { return kind == kAlongGlass || kind == kGlass; }

/// In the order in which a view's are run, Need of the first view alone and Kinds after the last; and of the pipelines.
enum class Pass : U { Sweep, Clear, Again, Lists, Need, Kinds, File };
inline constexpr U kPipelines = 7;
std::vector<gpu::ComputePipelineDesc> pipelines();
std::shared_ptr<const gpu::ShaderModule> module();

/// What a node keeps where. `own` and `lists` may be one product, in which the first begins at Run::own.
struct Where {
  graph::SlotRef values, own, lists, counts, given, over, kinds, queue;
  std::optional<graph::SlotRef> second;    // Need's list of the second view's tiles
  std::optional<graph::SlotRef> finished;  // and of the first one's whose finished picture some tile reads: a tile_list of one class
  std::optional<graph::SlotRef> overlays;  // Kinds' and File's OverlayRefs, one a moment, with their tiles' records among the uses
};
struct Run {
  U tiles = 0, layers = 1, view = 0, moments = 0;
  Address own = 0, over = 0, overlays = 0;  // where these begin in their slots
};
/// A pass's uses. `kept`: an earlier view has written into the slots that a later one adds to.
graph::PassTemplate uses(Pass, const Where&, U layers, bool kept);
void record(const Named&, std::span<gpu::Pipeline* const>, Pass, const Where&, const Run&);
/// The bytes in front of the lists that are zero before Kinds or File, and all of them.
inline constexpr Address kHead = regions::tile_list::arguments(kTileLists);
constexpr Address queue_bytes(Address tiles) { return regions::tile_list::bytes(kTileLists, U(tiles)); }

}  // namespace palladion::render::view3d::tile_step
