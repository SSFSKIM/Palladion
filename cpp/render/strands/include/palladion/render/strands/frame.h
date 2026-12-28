// engine.strands: the strands of a frame as they are drawn (strands.h). A Data-stage node, one for a picture of it: which cells of each body somebody sees and what
// light arrives there; which strands are drawn, the thin ones fewer and wider the farther off they are; and of each point of them where it is at the shutter's
// opening, middle and close, how wide it is, and what it sends to the eye.
//
//   Inputs: `rows`, the products of engine.rows (rows.v1) that the strands are said by, in FrameStrands::works' order; `bodies`, those of engine.strands.body, one
//   for each scene::Lines with strands, in the scene's order; `scene`, what opaque things throw shadows (rays.scene.v1), or none.
//   Parameters, values: the hashes of the view and of the 3D section; the picture's width and height; `drawn`, px: strands stand for others until they are so wide.
//   Output, form strands.v2: `drawn`, a StrandsDrawn; `points`, StrandPoint (shaders/strands/frame.h.slang); `light`, a picture of the light in the bodies' cells, and
//   `work`, a StrandsWork of each, which says in which of them it is known. A frame that needs more points than it was given is drawn again.
//
// Light is asked for once, in the middle of the shutter, as the surfaces beside them have it.
//
// Known: what is translucent throws no shadow on strands; a lamp past the eighth, by how much light it gives, does not light them; what surfaces send on is the
// mean about the place that a body's rows are counted from.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/tables.h"
#include <cstdlib>
#include "palladion/render/light/lamps.h"
#include "palladion/render/strands/strands.h"

namespace palladion::render::strands {

inline constexpr char kStrands[] = "engine.strands", kStrandsForm[] = "strands.v2";
enum StrandsComponent : std::uint32_t { StrandsDrawnOf, StrandsPoints, StrandsLight, StrandsWorkOf };
/// px: as fine as a coat's own grain is told from a coarser one's; the study has the pictures.
inline constexpr float kDrawnWidth = 0.2f;
inline float tried(const char* name, float as) { const char* s = std::getenv(name); return s ? std::strtof(s, nullptr) : as; }  // TRIAL

namespace abi {
inline constexpr std::uint32_t kLamps = 8, kProbes = 8, kCells = kGrid * kGrid * kGrid;
struct StrandsHead {
  std::uint32_t bodies, lamps, width, height;
  float perspective;
  float try_knee, try_bow, try_floor;  // TRIAL
  light::LampRecord lamp[kLamps];
  float ways[kWays][4];
};
static_assert(sizeof(StrandsHead) == 32 + 64 * kLamps + 16 * kWays);
struct StrandsBody {
  float picture[3][3][4];
  float scene[3][4], own[3][4];
  float eye[3], scale;
  float overhead[3], roughness;
  float horizon[3], tilt;
  float ground[3], specular;
  float sent[3], opacity;
  float sent_along[3][4];
  float color[3], width;
  std::uint64_t head, list, near, answers, look, places, looks;
  std::uint32_t place_at, width_at, color_at, encoded;
  std::uint32_t strands, each, lamps, volumes;
  std::uint32_t first, first_group;
  float pixel, drawn;
  float spread, pad1;
  std::uint64_t cells;
};
static_assert(sizeof(StrandsBody) == 504);
struct StrandsWork {
  std::uint32_t wanted, pad, groups[3], pad1;
  std::uint32_t seen[kCells / 4], beside[kCells / 32];
  std::uint32_t open[kProbes * kProbes * kProbes][2];
  std::uint32_t pad2[2];
  float body[16];
};
static_assert(offsetof(StrandsWork, body) % 16 == 0);
struct StrandsDrawn {
  std::uint32_t points, room;
  float least, most;
  std::uint32_t point_groups[3], pad0, piece_groups[3], pad1;
};
static_assert(sizeof(StrandsDrawn) == 48);
inline constexpr std::uint32_t kPointBytes = 48, kPointOfBytes = 8;  // StrandPoint, PointOf
inline constexpr std::uint32_t kShadeSide = 128, kShadeIn = 48, kShadeDeep = 56, kShadeRun = 8, kShadesDown = 18, kShadeBytes = 96;  // shade.h.slang's
inline constexpr std::uint32_t kShadeWidth = kShadeSide * 8, kShadeHeight = kShadeSide * (kShadeDeep / 8);
struct ShareBody {
  float own[3][4];
  std::uint32_t lamp[3], which[3], body, light[3];
  std::uint64_t open;
};
static_assert(sizeof(ShareBody) == 96);
}  // namespace abi

/// The strands of a frame in a picture of it, from the description alone. Its records have no address yet.
struct FrameStrands {
  /// Null where the frame has none. Throws std::invalid_argument for strands that it cannot draw, by what is wrong with them.
  static std::shared_ptr<const FrameStrands> of(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, float drawn = tried("PLD_DRAWN", kDrawnWidth));

  struct Body {
    abi::StrandsBody body{};
    std::uint32_t line = 0;               // of Scene3::lines
    std::uint32_t places = 0, looks = 0;  // of `works`; looks: UINT32_MAX for none
    std::vector<std::array<float, 12>> own;  // the body's `own` at each step of the shutter
    float still[2][3][4]{};                  // its `scene` and `own`, counted from where the first of them stands
    std::array<std::uint32_t, abi::kLamps> shade{};  // of each lamp 1 + the shade's part of its picture, or 0: it casts none
  };
  std::vector<Body> bodies;
  std::vector<std::shared_ptr<const eval::RowWork>> works;  // each once
  abi::StrandsHead head{};
  std::uint32_t strands = 0, groups = 0, volumes = 0;       // of all bodies; groups of 64 strands
  std::uint64_t points = 0;
  std::vector<std::uint32_t> lamps;  // which of the frame's head.lamp are
  std::array<light::LampRecord, abi::kLamps> still{};  // and those, counted from there too and without their light: the same wherever the camera is
  std::uint32_t shades = 0;          // how many there are of all bodies and lamps
};

/// The frame as one that a shutter is looked up in two views of, which strands are laid over: where nothing in it moves, with its camera at two moments.
std::shared_ptr<const scene::FrameDescription> as_moving(std::shared_ptr<const scene::FrameDescription>);
/// And without them.
std::shared_ptr<const scene::FrameDescription> left_out(std::shared_ptr<const scene::FrameDescription>);
/// `scene`: the node of what opaque things throw shadows, where there are some.
graph::NodeRef add_strands(graph::GraphBuilder&, const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, std::optional<graph::NodeRef> scene);
/// The kind, its form and what makes it, for Vulkan. After register_body.
void register_strands(graph::Registry&);

// ---- the shade that they throw ----
/// What is left of each lamp's light, where the lamp casts shadows, at each depth in each body and behind it (shaders/strands/shade.h.slang). Inputs: `bodies`, as
/// engine.strands has them.
/// picture  RG16Float: after the strands before it; and after what is solid under them too
/// shades   StrandShade, of each body and each of kLamps
inline constexpr char kStrandShade[] = "engine.strands.shade", kStrandShadeForm[] = "strands_shade.v1";
enum StrandShadeComponent : std::uint32_t { StrandShadePicture, StrandShades };
/// A view's engine.lamp_shares with that shade in them, in the same form. Inputs: the view's surfaces, the shares of the same lamps or none, where nothing else
/// stands in their way, and engine.strands.shade.
inline constexpr char kStrandShares[] = "engine.strands.shares";
/// Whether some strands throw shade, in a frame whose lamps' shares are told by view3d::share_nodes.
bool throws_shade(const scene::FrameDescription&);
graph::NodeRef add_shade(graph::GraphBuilder&, const scene::FrameDescription&, std::uint32_t width, std::uint32_t height);
/// `shares`: of view3d::share_nodes, or empty; so are what this gives. `step`: the view's.
std::vector<graph::NodeRef> add_shares(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef surfaces, std::span<const graph::NodeRef> shares, graph::NodeRef shade, graph::NodeRef strands, std::uint32_t step);
void register_strands_shade(graph::Registry&);  // after register_strands and view3d::register_lit_kind

/// How open it is about a body: `open`, of open.h.slang's places, the mean of what its strands let through of all ways, and by which way more. Input: the body.
inline constexpr char kStrandsOpen[] = "engine.strands.open", kStrandsOpenForm[] = "strands_open.v1";
/// A view's engine.sky_light with the bodies that cast shadows in the way of it, in the form that has. Inputs: the view's surfaces, that product, and of each
/// such body its product and engine.strands.open.
inline constexpr char kStrandsAround[] = "engine.strands.around";
bool shuts_sky(const scene::FrameDescription&);
/// `round` itself where no body is in the way.
graph::NodeRef add_around(graph::GraphBuilder&, const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, graph::NodeRef surfaces, graph::NodeRef round, graph::NodeRef strands, std::uint32_t step);
void register_strands_around(graph::Registry&);  // after register_strands and register_sky

// ---- the picture ----
/// Which pieces come into which tile of 8 px of the picture, the nearest first (shaders/strands/tiles.slang). Inputs: engine.strands and engine.solids.tiles.
/// asked   words: what they ask of each tile of engine.solids
/// tiles   StrandsTiles
/// ranges  of each tile, from where to where its pairs are; then which tiles have any
/// pairs   in order
inline constexpr char kStrandTiles[] = "engine.strands.tiles";
/// What they cover of each pixel in each quarter of the shutter, and send to it: view3d's lines_drawn.v1. Inputs: engine.strands, its tiles, and engine.solids.
inline constexpr char kStrandsDrawn[] = "engine.strands.drawn";
/// Its parameter `rounds`: eight bits of the order each.
std::uint32_t rounds_for(std::uint32_t width, std::uint32_t height);
enum StrandTilesComponent : std::uint32_t { StrandsAsked, StrandsTilesOf, StrandsRanges, StrandsPairs };
void register_strands_tiles(graph::Registry&);  // after register_strands and view3d's ensure_strand_tiles_form

}  // namespace palladion::render::strands
