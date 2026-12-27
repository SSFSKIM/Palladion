// The tiles of a blurred frame, sorted before its picture is looked up, for the nodes that make one (engine.shutter, and
// engine.shutter.need, .motion and .lookup): shaders/regions/shutter_tiles.slang has the kernels and tile_class.slang the rule.
// A node says where it keeps what they read and write, in slots of its own or in products, adds their passes where it wants
// them and draws from the lists. Private to those nodes, like shutter_step.h.
//
// One view is what the tiles are sorted for, at whatever instant of the shutter it stands (Params::time). A second one is an
// addition: which of its tiles are wanted is Need's last part, and without a place for them (Where::second) it opens none and
// no tile is kPlain. Which pixels show at some moment what no view has is found while the picture is looked up, and is not here.
#pragma once
#include <optional>
#include <vector>

#include "palladion/render/regions/tile_list.h"
#include "shutter_step.h"

namespace palladion::render::view3d::tile_sort {
using U = std::uint32_t;
using Address = std::uint64_t;

/// tile_class.slang's kinds; listOf's lists, twice as many: again for the tiles that no overlay has anything in.
inline constexpr U kStill = 0, kAlong = 1, kAlongGlass = 2, kGeneral = 3, kGlass = 4, kPlain = 5, kCovered = 6, kAmongCards = 7, kAmongStill = 8, kKinds = 9;
/// And three more behind those, of the tiles with copies of flat pictures: with nothing that moves behind them, with something, and with glass.
inline constexpr U kCrowdLists = 2 * kKinds, kCrowdKinds = 3, kTileLists = kCrowdLists + kCrowdKinds;
/// The picture's kernel of each kind. The first kBoth have one more for bare tiles, and where all of them are by the lights,
/// of which a node has `forms`: over given views, which are lit, there is none for what is shown alone.
inline constexpr U kBoth = kCovered;
constexpr U picture(U kind, U lights, bool bare, U forms) { return kind + kBoth * (lights + forms * U(bare)); }
inline constexpr const char* kPictures[] = {"csStill", "csAlong", "csAlongGlass", "csGeneral", "csGlass", "csPlain", "csCovered", "csAmong", "csAmongStill"};
static_assert(std::size(kPictures) == kKinds);
/// What a frame has beyond solid things. Which lists can have a tile then, and how many those are.
struct Has {
  bool glass = false, cards = false;  // cards that are read as pictures
  // Tiles that have something of an overlay, and tiles that have nothing: with none all are bare, and none is where one keeps
  // a record of every pixel. A kernel that no tile can need is not asked for, so that no frame waits for it to be compiled.
  bool laden = true, bare = true;
  bool crowd = false;  // copies of flat pictures (crowd.h)
  U crowds() const { return !crowd ? 0 : glass ? kCrowdKinds : kCrowdKinds - 1; }
};
constexpr bool listed(U kind, bool bare, Has has) {
  if (kind >= kBoth) return has.cards && !bare;
  if (!has.glass && (kind == kAlongGlass || kind == kGlass)) return false;
  return bare ? has.bare : has.laden || has.cards;
}
constexpr U lists(Has has) {
  U n = has.crowds();
  for (U k = 0; k < kKinds; ++k) n += listed(k, false, has) + listed(k, true, has);
  return n;
}
/// The same with the frame's overlays: by their shapes, or by what a pass that reads them is given.
Has with_overlays(Has, std::span<const graph::InputShape> overlays);
Has with_overlays(Has, const shutter_step::Named&, U port, U overlays);

/// In the order in which a view's are run, Need of the first view alone and Kinds after the last; and of the pipelines.
enum class Pass : U { Sweep, Clear, Again, Lists, Need, Kinds, File };
inline constexpr U kPipelines = 7;
/// `posed`: of one view in the middle of the shutter, by its things (Where::posed) in place of their motions.
std::vector<gpu::ComputePipelineDesc> pipelines(bool posed = false);
std::shared_ptr<const gpu::ShaderModule> module(bool posed = false);

/// What a node keeps where. `own` and `lists` may be one product, in which the first begins at Run::own.
struct Where {
  graph::SlotRef values, own, lists, counts, given, over, kinds;
  std::optional<graph::SlotRef> queue;     // File's lists, and Kinds', which without a place for them writes the tiles' words alone
  std::optional<graph::SlotRef> second;    // Need's list of the second view's tiles
  std::optional<graph::SlotRef> finished;  // and of the first one's whose finished picture some tile reads: a tile_list of one class
  std::optional<graph::SlotRef> posed;     // what put_motions() writes for a view in the middle
  std::optional<graph::SlotRef> overlays;  // Kinds' and File's OverlayRefs, one a moment, with their tiles' records among the uses
  std::optional<graph::SlotRef> cards;     // Kinds' and File's words of the cards that are read as pictures (moment_step.h's Tiles)
  std::optional<graph::SlotRef> kept;      // where File leaves the kinds with those, `kinds` being another node's
  std::optional<graph::SlotRef> crowd;     // File's marks of the tiles that have copies of flat pictures
};
struct Run {
  U tiles = 0, layers = 1, view = 0, moments = 0;
  Address own = 0, over = 0, overlays = 0;  // where these begin in their slots
};
/// A pass's uses. `kept`: an earlier view has written into the slots that a later one adds to.
graph::PassTemplate uses(Pass, const Where&, U layers, bool kept);
void record(const shutter_step::Named&, std::span<gpu::Pipeline* const>, Pass, const Where&, const Run&);
/// The bytes in front of the lists that are zero before Kinds or File, and all of them.
inline constexpr Address kHead = regions::tile_list::arguments(kTileLists);
constexpr Address queue_bytes(Address tiles) { return regions::tile_list::bytes(kTileLists, U(tiles)); }

}  // namespace palladion::render::view3d::tile_sort
