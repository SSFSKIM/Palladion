// Many copies of flat pictures that let light through (snow, leaves, sparks, puffs of smoke, strokes of paint): what they
// show of a frame, without a list a pixel (docs/doperpowers/ledgers/2026-12-25-3d-picture-study-13-soft-copies.md has the
// study). Which draws are such is FlatPictures' to say, and scene::with_crowds takes them out of the views.
//
//   engine.crowd.list  the copies that the frame shows, each once, in the order of their distances, with their places at the
//                      opening and the close of every slice of the shutter and with their colours.
//                      Input `rows`: the products of engine.rows (rows.v1), in rows::works_of's order.
//                      Parameters, values: `view`, `scene3`, their hashes; and of the view that they are laid over `margin`, its own, and
//                      `step`, the one of the description that it shows.
//                      Output, form crowd_list.v1: `head`, crowd.h.slang's CrowdHead, CrowdFound and a CrowdWear for each
//                      draw; `copies`, crowdStride words each, a large one's once for each piece that it is drawn in; `seen`, of each copy
//                      a place there that has it; `taken`, see engine.crowd.cards. Its handles are the frame's, so it is never kept for another.
//   engine.crowd.light what light each copy that is seen sends, at each of its poses (crowdLightAt): it is lit at its middle, by the
//                      lamps' own functions, as it stands at both ends of the slice. Inputs: the list; `shares`, how much of each lamp
//                      arrives at them (shadows.h's placed_light.v1, in the order in which they are seen), or none: all of it.
//                      An opaque one is lit at up to eight moments of a slice (crowdCardLight).
//   engine.crowd.low   the coarse layer: copies with nothing finer than its texels, which stay about where they are, in one
//                      slice, a quarter of the size, by depths (crowdLow in crowd_over.slang reads it).
//   engine.crowd       the others: a slab for each slice of the shutter, laid beside one another, with their light in linear
//                      light times what they cover, and in a what comes through them. Four slices, or one where nothing moves.
//                      Inputs: the list; the light; the coarse layer or none; what stands at the picture's pixels (solids.h),
//                      engine.solids.tiles' product and engine.solids', or neither; engine.crowd.cards' or none.
//   engine.crowd.more  the same with a second slab each, for the look (place_picture.slang), which takes what stands somewhere for a
//                      part of the time otherwise than what is seen through: the light times the opacity of the copy that sent it.
//                      Where nothing moves, in a how much of the pixel is not stood on: a spark that is white on a third of a
//                      pixel is no grey pixel. And where copies of both kinds of light are, in place of both what is shown as it is.
//
//   ....parted         either with a slab, or two, more: `under`, of the copies that stand behind a pane of glass, a card or
//                      whatever else lets them through at a pixel (engine.solids' veil), of several the nearest.
//   engine.crowd.cards in a frame where something moves, opaque copies that are small in it, each seen where and when it is the nearest:
//                      four places of a pixel by eight moments of a slice (crowd_cards.slang). Opaque draws have copies of any size, so the
//                      list says which it takes (`taken`), and engine.copies leaves those out of the views. Inputs: the list; the light; the
//                      coarse layer or none; what stands at the pixels, as engine.crowd's. Output: `then`, laid as the slabs are, how near they are in the middles of each slice's
//                      halves, 0 where they aren't; `about`, the least and the most of that in each 8 x 8 pixels; and a slab for each
//                      slice, laid as engine.crowd's: `light`, and with things that part them `under`; each with a second one of those that
//                      are shown as they are, in a frame with both kinds. engine.crowd lays them behind its own copies.
//   ....marks          either with a second slab, for frames with copies whose author's shader says what they show: with two inputs more,
//                      engine.crowd.marks' and the answers to it.
//   engine.crowd.marks what texels of those copies are to be worked out, once a frame: a tile for each that is seen, about a texel for each
//                      pixel that it takes in the middle of the shutter, or fewer where all of them wouldn't fit. Input: the list. Output, form
//                      crowd_tiles.v1 (crowd_tiles.h); CrowdTile::at[0] is which of the copies seen a tile is of. engine.materials.tiles answers.
//   engine.crowd.asks  in which of the picture's tiles the copies ask engine.solids for its pixels, as one of its readers. Inputs: the list;
//                      engine.solids.tiles'. Output, form crowd_asks.v1: `asks`, a word for each tile.
//
// Whoever lays them over a pixel lays each slice's slab over what stood behind it in that slice, the coarse layer first:
//   b' = b low.a + low.rgb, low = crowdLow(.., the solid's distance);  out = b' slab.a + slab.rgb
// (shaders/regions/shutter_crowd.slang, with what the look asks for).
// With a pane, first crowdLowBetween(.., the pane's, the solid's) and `under`, then the pane, then the coarse copies before it
// and the slab.
//
// Copies are drawn from the front, each as one quad over its whole way through a slice, blended by the raster. Drawn first is
// the depth of the nearest copy that covers more than half, and what lies behind it is laid under what lies before it: of
// copies that lean and cross the order of their middles alone is wrong. Where they cover the picture many times those behind
// are drawn in parts, between which full pixels are closed.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "palladion/eval/tables.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d {

inline constexpr char kCrowdList[] = "engine.crowd.list", kCrowdLow[] = "engine.crowd.low", kCrowd[] = "engine.crowd";
inline constexpr char kCrowdMarks[] = "engine.crowd.marks", kCrowdAsks[] = "engine.crowd.asks", kCrowdLight[] = "engine.crowd.light", kCrowdCards[] = "engine.crowd.cards";
inline constexpr char kCrowdListForm[] = "crowd_list.v1", kCrowdLowForm[] = "crowd_low.v1", kCrowdAsksForm[] = "crowd_asks.v1", kCrowdLightForm[] = "crowd_light.v1";
/// Of the slabs, one kind for each way of them: "engine.crowd", and what it has besides; the form of its product is likewise.
std::string crowd_kind(bool more, bool parted, bool marks = false);
std::string crowd_form(bool more, bool parted);
/// Likewise of engine.crowd.cards, by whether copies of both kinds of light are in the frame.
std::string cards_kind(bool both, bool parted);
std::string cards_form(bool both, bool parted);
enum CrowdListComponent : std::uint32_t { CrowdListHead, CrowdListCopies, CrowdListSeen, CrowdListTaken };
enum CrowdCardsComponent : std::uint32_t { CardsThen, CardsAbout, CardsSlabs };
constexpr std::uint32_t card_slab(bool parted, bool under, bool shown) { return CardsSlabs + under + (shown ? 1 + parted : 0); }
/// A slab's component of the product.
constexpr std::uint32_t crowd_slab(bool more, bool under, bool second) { return (under ? (more ? 2 : 1) : 0) + (second ? 1 : 0); }

namespace abi {
// crowd.h.slang's.
inline constexpr std::uint32_t kCrowdPoses = 5, kCrowdBatches = 4, kCrowdLevels = 16, kCrowdBins = 256, kCrowdLook = 12, kCrowdGrids = 5, kCrowdLightHead = 4, kCrowdLightEach = 3;
inline constexpr std::uint32_t kCrowdMirrored = 1u << 25, kCrowdPainted = 1u << 26, kCrowdOpaque = 1u << 27, kCrowdPicture = 1u << 28, kCrowdGlow = 1u << 29, kCrowdSame = 1u << 30, kCrowdOneSided = 1u << 31;
inline constexpr std::uint32_t kHoldsLight = 1, kHoldsShown = 2, kHoldsSecond = 4;
struct CrowdHead {
  std::uint32_t draws, rows, slices, poses;
  std::uint32_t size[2], beside[2];
  float focal, near, middle[2];
  float depth[2];
  std::uint32_t tiles[2];
  std::uint32_t coarse, units;
  std::uint32_t low[2], low_beside[2];
  float dense;
  std::uint32_t holds;
  float own, own_shown;
  std::uint32_t room;
  float exposure;
  float scene[3][4];
  float largest;
  std::uint32_t card_light;
  std::uint64_t between;
};
static_assert(sizeof(CrowdHead) == 176);
struct CrowdFound {
  std::uint32_t all[4], behind[kCrowdBatches][4], shut[kCrowdBatches][4], low[4];
  std::uint32_t fine, coarse, heavy, seen;
  std::uint32_t first[kCrowdBatches];
  float levels[kCrowdLevels][2];
  std::uint32_t area[kCrowdBins];
  std::uint32_t cells[kCrowdGrids], pieces, cards, nothing;
  std::uint32_t drawn[4], lit[4], asks[4];
};
static_assert(sizeof(CrowdFound) == 1424);
struct CrowdWear {
  float u[4], v[4], u2[4], v2[4];
  float most, soft;
  std::uint32_t flags, draw;
  float specular;
  std::uint32_t pad[3];
  std::uint64_t picture, glow, read, read_glow;
};
static_assert(sizeof(CrowdWear) == 128);
struct CrowdDraw {
  std::uint64_t which, matrices, values;
  std::uint32_t which_stride, matrix_stride;
  std::uint32_t rows, child, row_steps;
  std::uint32_t first_unit, units, first_pose;
  std::uint32_t own[5];
  std::uint32_t fourths;
  float base[4], emission[4], params[4];
};
static_assert(sizeof(CrowdDraw) == 128);
struct CrowdPose {
  float over[3][4];
  float corner[4], across[4], up[4];
};
static_assert(sizeof(CrowdPose) == 96);
}  // namespace abi

/// Which draws engine.crowd takes: copies of a flat parallelogram, of a constant or an image's colour and opacity, with the light
/// that they give off, and no more; or, see-through, with a painted surface's shader; of opaque ones those copies that are small (CrowdHead::largest). Kept by the meshes and images, for the frames of a job.
/// Thread-safe.
class FlatPictures {
 public:
  /// Null: it stays with the views. For scene::with_crowds.
  std::shared_ptr<const scene::FlatPicture> of(const scene::Draw3&, const ResourceFn&);

 private:
  struct Facts {
    float most = 1, soft = 0, own = 1;
  };
  std::mutex m_;
  std::map<ir::Hash, std::optional<scene::FlatPicture>> meshes_;
  std::map<ir::Hash, std::optional<Facts>> images_;  // none: an image that a texture is not made of
};

/// The view that the copies are laid over: how far the frame begins in it, and which step of the description it shows.
struct CrowdView {
  std::uint32_t margin = 0, step = 0;
};

struct Crowd {
  /// What the nodes work out for this frame. Null where nothing is drawn so.
  static std::shared_ptr<const Crowd> of(std::shared_ptr<const FrameData> view, const CrowdView& hides);
  /// The one that a recording's frame holds.
  static const Crowd& of_frame(const void* frame);

  std::shared_ptr<const FrameData> view;
  CrowdView hides;
  std::vector<std::shared_ptr<const eval::RowWork>> works;  // the list's inputs
  struct Draw {
    abi::CrowdDraw draw;  // without its addresses
    std::uint32_t scene = 0;  // its number there
    std::uint32_t work = 0, values = UINT32_MAX;
  };
  std::vector<Draw> draws;
  std::vector<abi::CrowdPose> poses;  // draw after draw
  abi::CrowdHead head{};
  bool light = false, shown = false, cards = false;  // whether some are light, some are shown as they are, and some opaque
  std::uint32_t marks = 0;                           // the most copies that a shader paints
  std::uint32_t stride() const { return 9 * head.poses + abi::kCrowdLook; }  // words
  std::uint64_t head_bytes() const { return sizeof(abi::CrowdHead) + sizeof(abi::CrowdFound) + draws.size() * sizeof(abi::CrowdWear); }
  std::uint32_t records() const { return head.rows + head.room; }  // the most copies and pieces that there may be
  std::uint64_t copy_bytes() const { return std::uint64_t(records()) * stride() * 4; }
  std::uint64_t light_bytes() const {  // crowdCardWords
    const std::uint64_t card = cards ? 1 + abi::kCrowdLightEach * (head.slices * head.card_light + 1) : 0;
    return 4 * (abi::kCrowdLightHead + (std::uint64_t(abi::kCrowdLightEach) * head.poses + card) * head.rows);
  }
};

/// How the nodes are asked for: what of them a frame has.
struct CrowdPlan {
  bool low = false, more = false, parted = false, light = false, shown = false, cards = false;  // whether some are light, shown as they are, and opaque
  bool marks = false;                                                                           // and painted by a shader, whose answers are of either kind;
  bool lamps = false;                                                                           // whether lamps light some of them here
  std::uint32_t slices = 1;
  std::array<std::uint32_t, 2> size{}, low_size{};  // of their targets
  /// Of a description that with_crowds gave.
  static CrowdPlan of(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, bool parted = false);
};
/// The first unit of 64 rows of each draw that Crowd has, by its number in the scene.
std::vector<std::pair<std::uint32_t, std::uint32_t>> crowd_units(const scene::Scene3&);
/// And CrowdHead::rows: no frame shows more copies.
std::uint32_t crowd_rows(const scene::Scene3&);
/// The nodes of a frame.
struct CrowdNodes {
  graph::NodeRef list, crowd;
  std::optional<graph::NodeRef> low, cards;
};
/// What solid stands at the picture's pixels, and what is seen through there: engine.solids.tiles' and engine.solids' (solids.h).
struct CrowdBehind {
  graph::NodeRef tiles, solids;
};
/// The most texels that a picture's painted copies are worked out at: with more to be seen their tiles are coarser.
std::uint32_t crowd_texels(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height);
/// Adds what answers engine.crowd.marks (materials::add_tiles), with room for crowd_texels.
using CrowdAnswers = std::function<graph::NodeRef(graph::GraphBuilder&, graph::NodeRef marks)>;
/// Adds what says how much of the lamps arrives at the copies of a list: the products for engine.crowd.light, by share_nodes.
using CrowdShares = std::function<std::vector<graph::NodeRef>(graph::GraphBuilder&, graph::NodeRef list)>;
/// The list alone, as add_crowd has it.
graph::NodeRef add_crowd_list(graph::GraphBuilder&, const scene::FrameDescription&, const CrowdView&);
/// What the copies ask of engine.solids, for that node's readers; `tiles`: engine.solids.tiles'.
graph::NodeRef add_crowd_asks(graph::GraphBuilder&, const scene::FrameDescription&, const CrowdView&, graph::NodeRef tiles);
/// `behind`: none where nothing else is in the frame. `parted`: some of it lets the copies through.
CrowdNodes add_crowd(graph::GraphBuilder&, const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, const CrowdView&,
                     std::optional<CrowdBehind> behind, bool parted, const CrowdShares& shares = {}, const CrowdAnswers& answers = {});
bool has_crowd(const scene::FrameDescription&);
/// Whether the camera or something in 3D moves while the shutter is open, as the crowd takes it: with it alone there are opaque copies
/// in a crowd. The light may change without that.
bool crowd_moves(const scene::FrameDescription&);

/// The list's form alone, for engine.copies, which reads it.
void ensure_crowd_list_form(graph::Registry&);
/// And all of them, for who reads what the crowd leaves.
void ensure_crowd_forms(graph::Registry&);
/// The kinds and the forms; after register_surfaces_kind.
void register_crowd_kinds(graph::Registry&);
/// Their implementations, for Vulkan alone; after shadows::register_shadows, or none reads what arrives.
void register_crowd(graph::Registry&);
/// And of the nodes for copies that a shader paints: into a registry that has register_crowd's and the form that `answers` names.
/// Nothing in one without.
void register_crowd_marks(graph::Registry&, const char* answers);

}  // namespace palladion::render::view3d
