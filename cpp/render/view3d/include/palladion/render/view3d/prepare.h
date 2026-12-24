// engine.view3d's CPU output. No recording, mesh lookup or device lifetime is involved.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/render/exprnodes/groups.h"
#include "palladion/render/regions/regions.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/resources.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr std::uint32_t kMaxLights = 8;
inline constexpr std::uint32_t kFlagTranslucent = 1, kFlagDisplay = 2, kFlagGlass = 256, kFlagDoubleSided = 512;
// Between the first two and the others, a bit for each kind of image on the surface (schema::SurfaceMapKind); above all, the first entry of its images.
inline constexpr std::uint32_t kImageKindsFrom = 2, kFirstImageFrom = 10;

// Shader records. The band and pool fields not known until recording are zero.
struct StepUniforms {
  float camPos[4];
  float camBack[4];
  float env[4];                   // the light from all round with nothing in its way (ir::OpenLight): its level
  float lightDir[kMaxLights][4];  // and, in the first three's fourth numbers, its slope
  float lightE[kMaxLights][4];
  float background[4];
  std::uint32_t size[4];
  std::uint32_t band[4];
};
static_assert(sizeof(StepUniforms) == 352);

// Where a pixel's lines of sight run in the scene's space: surfaces.slang's. Depths are distances along the view's axis in
// the scene's units, also where the camera has a scale.
struct SurfaceCamera {
  float origin[3], perspective;
  float ahead[3];
  std::uint32_t width;
  float across[3];
  std::uint32_t height;
  float down[3], pixel;
};
static_assert(sizeof(SurfaceCamera) == 64);
// `width`, `height`: the frame's; with `margin` px more on each side, from whose corner pixels then count (surfaces.h's
// kWideSurfaces).
SurfaceCamera surface_camera(const scene::CameraStep&, std::uint32_t width, std::uint32_t height, std::uint32_t margin = 0);
// The raster's depth at such a depth d: x + y / d in perspective, x + y * d else.
std::array<float, 2> raster_depth(const scene::CameraStep&);

// The light from all round at a step, pre-exposed: lit.slang's. The fourth of each is 0.
struct AroundLight {
  float overhead[4], horizon[4], ground[4], fill[4];
};
static_assert(sizeof(AroundLight) == 64);

struct DrawRecord {
  float mvp[16];
  float model[16];
  float normal[12];
  float base[4];
  float emission[4];
  float params[4];
  std::uint32_t meta[4];  // flags (kFlag...), the kinds of images from kImageKindsFrom on and from kFirstImageFrom on their first entry; mirrored, first entity slot, depth plane record (cards)
};
static_assert(sizeof(DrawRecord) == 240);
inline constexpr std::uint32_t kImagesARecord = 5;
/// The least alpha, 1 to 255, that is no hole where one under `cut` is.
inline std::uint8_t least_alpha(float cut) { return std::uint8_t(std::clamp(std::ceil(double(cut) * 255 - 1e-4), 1.0, 255.0)); }

struct CardGlyph {
  float xf[4];    // path to plane: a, b, c, d
  float xfe[4];   // e, f, 0, 0
  float box[4];   // padded quad in path coordinates
  float band[4];  // index scale, offset, first y, band height
  float color[4];
  std::uint32_t loc[4];   // first curve, first word, band count, pixel map record
  std::uint32_t meta[4];  // card draw, original sub-element, even-odd, 0
};
static_assert(sizeof(CardGlyph) == 112);

// What the 3D draws of a frame are, apart from where they stand and how they look: which mesh or grid each is, and in which
// of the orders below it comes. Frames whose objects only move or change their looks share one (view.h's DrawSets).
struct DrawList {
  // Geometry and entity indices never depend on sorting, batching or skipping empty outlines.
  std::vector<ir::Hash> meshes;         // one per 3D draw, including repeated hashes; none (zero) for a surface
  std::vector<std::uint32_t> entities;  // the draws'
  // The draws with triangles, by their original indices, each part ascending: the opaque ones, then the transparent ones.
  // Of these, those whose nearest surfaces engine.surfaces.front finds, which are visible and lit, come first: the ones
  // that fade, then those of glass (scene::Draw3::glass).
  std::vector<std::uint32_t> order;
  std::uint32_t fading = 0, glass = 0, others = 0;  // where in it each part after the opaque ones begins
  // Whether a draw has images, and whether one cuts holes into it, which take other pipelines. It keeps its place among the
  // others: of two surfaces at one depth the later one is in front.
  enum class Images : std::uint8_t { None, Some, Holes };
  Images images(std::uint32_t draw) const { return images_[draw]; }
  std::span<const std::uint32_t> opaque() const { return std::span(order).first(fading); }
  std::span<const std::uint32_t> translucent() const { return std::span(order).subspan(fading); }
  // The draws of surfaces given as a formula, but not those with an empty grid: element `group` of the view's list of
  // engine.expr_surface products holds its streams, from `offset` on, as this layout describes. Ascending by draw.
  struct Surface {
    std::uint32_t draw;
    exprnodes::StreamsLayout layout;
    std::uint32_t group = 0;
    std::uint64_t offset = 0;
    std::uint64_t vertices(std::uint32_t step) const { return offset + layout.draw_offset(step); }
    std::uint64_t triangles(std::uint32_t step) const { return offset + layout.index_offset(step); }
    std::uint32_t indices() const { return layout.cells * expr::abi::kCellIndices; }  // of one step
    bool operator==(const Surface&) const = default;
  };
  std::vector<Surface> surfaces;
  std::uint32_t surface_groups = 0;  // the elements of that list
  // The draws of things that are copied (scene::Copied), which are none of `order`'s: engine.copies finds their triangles
  // (copies.h). By their kind and then by their indices.
  struct Copied {
    enum class Kind : std::uint32_t { Opaque, Holes, SeenThrough };
    std::uint32_t draw, rows;  // of its table
    Kind kind;
    bool operator==(const Copied&) const = default;
  };
  std::vector<Copied> copied;
  static std::uint32_t rows_of(const scene::Draw3&);  // 0: it is no copied thing's
  // The products that a view's list of surfaces has: the groups', and after them engine.copies' where something is copied.
  std::uint32_t products() const { return surface_groups + !copied.empty(); }
  const Surface* surface(std::uint32_t draw) const;  // null for a mesh or an empty grid

  // Throws std::invalid_argument on a surface whose leaves disagree with the shutter.
  static DrawList of(const scene::Scene3&, std::uint32_t steps3d);
  // Whether of() gives this for a frame, as far as these of its draws tell, which are its draws from `first` on: but for
  // `surfaces`, whose places in the products follow from the values of all of them.
  bool holds(std::uint32_t first, std::span<const scene::Draw3>) const;
  static std::vector<Surface> surfaces_of(const scene::Scene3&, std::uint32_t steps3d);  // as of()

 private:
  enum class Part : std::uint8_t { Opaque, Fading, Glass, Others };
  static Part part(const scene::Draw3&);
  std::vector<Part> parts_;          // per draw
  std::vector<Images> images_;  // likewise
  std::vector<std::uint32_t> rows_;  // likewise: rows_of; empty where nothing is copied
};

struct PreparedView {
  std::uint32_t draw_count = 0, steps3d = 1, lights = 0;
  // One a step; and one more, with the mean of the steps' light, where nothing but light changes and it only dims
  // (scene::only_dims): engine.view3d's step selector then takes steps3d as well.
  std::vector<StepUniforms> steps;
  // As many where the frame says how much light arrives from all round (scene::Around), else none.
  std::vector<AroundLight> around;
  // Per entry of `steps`: every mesh and card draw, every card's depth plane, each visible glyph's map, the colours of the
  // surfaces coloured by value, each list once, and the images on surfaces (abi.h, SurfaceImage), kImagesARecord to a record.
  std::uint32_t record_count = 0;
  std::vector<std::uint32_t> colours;  // per 3D draw, its list's first record, or 0
  std::vector<DrawRecord> records;

  // The draws with images on them, and the first entry of each. What an entry holds of the image itself, and of where the
  // corners' coordinates lie, only what reads the frame's content on the device knows: FrameData::put_images.
  struct Images {
    std::uint32_t draw, first;
  };
  std::vector<Images> images;

  std::shared_ptr<const DrawList> list;
  std::vector<std::uint32_t> entities;  // 3D draws, then one slot per card Draw2
  bool double_sided(std::uint32_t draw) const { return records[draw].meta[0] & kFlagDoubleSided; }  // always of a card
  bool mirrored(std::uint32_t step, std::uint32_t draw) const {
    return records[std::size_t(step) * record_count + draw].meta[1] != 0;
  }

  struct Card {
    std::uint32_t draw, first_glyph, glyphs;
  };
  std::vector<Card> cards;  // drawable cards only; draw = list->meshes.size() + original card ordinal
  std::vector<CardGlyph> glyphs;
  std::vector<float> curves;
  std::vector<std::uint32_t> words;
};

// Where a mesh draw's surface is at the two ends of a part of the shutter, from where step `at` shows it:
// motion.slang's DrawMotion. Rows of what is added to x, y and 1 (its End); all zero for one that stands still.
struct DrawMotion {
  float end[2][3][4]{};
};
static_assert(sizeof(DrawMotion) == 96);
// One for each of the scene's draws and then of its cards, in px of the frame. `from` and `to` are steps.
/// What copies.slang reads of each copied draw at every step, draw after draw: `draws` with their meshes' boxes.
std::vector<abi::CopyStep> prepare_copies(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, std::uint32_t steps,
                                          std::span<const std::pair<std::uint32_t, regions::Box>> draws);
std::vector<DrawMotion> prepare_motion(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height,
                                       std::uint32_t at, std::uint32_t from, std::uint32_t to);

// Where the points of a draw are at the two ends, for one whose points themselves change: shape.slang's Ends, rows of
// (x px, y px, 1) times w.
struct DrawEnds {
  float end[2][3][4]{};
};
static_assert(sizeof(DrawEnds) == 96);
std::vector<DrawEnds> prepare_ends(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, std::span<const std::uint32_t> draws,
                                   std::uint32_t from, std::uint32_t to);

// A validated N1 description and its preset. Resources are read only for card paths.
// Throws std::invalid_argument on a surface whose leaves disagree with the shutter, a bad path,
// or a view exceeding the shader's limits. `list`: what DrawList::of gives for the frame, by who has it.
// `pictured`: whether a card is read as a picture (card_pictures.h); it then has no glyph, and one entity.
struct CardRead {
  bool pictured = false;  // and not drawn from its paths
  double nearer = 1;      // times its depth
};
using Pictured = std::function<CardRead(std::uint32_t card)>;
PreparedView prepare_view(const scene::FrameDescription&, const schema::PresetSettingsT&, const ResourceFn&,
                          std::shared_ptr<const DrawList> list = nullptr, const Pictured& = {});
// A card's plane to clip, column-major, at the first step.
std::array<double, 16> card_clip(const scene::FrameDescription&, std::size_t card, std::uint32_t width, std::uint32_t height);

// Optional, per preparation worker. Remembers decoded outlines by content hash across calls.
// A PreparedView owns its data independently of the cache, description and resource bytes.
class ShapeCache {
 public:
  explicit ShapeCache(std::uint64_t keep_frames = 2);
  ~ShapeCache();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
  friend PreparedView prepare_view(const scene::FrameDescription&, const schema::PresetSettingsT&, const ResourceFn&, ShapeCache&,
                                   std::shared_ptr<const DrawList>, const Pictured&);
};

PreparedView prepare_view(const scene::FrameDescription&, const schema::PresetSettingsT&, const ResourceFn&, ShapeCache&,
                          std::shared_ptr<const DrawList> list = nullptr, const Pictured& = {});

}  // namespace palladion::render::view3d
