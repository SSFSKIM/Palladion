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

#include "palladion/ir/light.h"
#include "palladion/render/view3d/sent_places.h"
#include "palladion/render/exprnodes/groups.h"
#include "palladion/render/shapes/groups.h"
#include "palladion/render/regions/regions.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/air.h"
#include "palladion/render/view3d/resources.h"
#include "palladion/render/view3d/turning.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr std::uint32_t kMaxLights = 8;  // of the lamps in a step's own record, which engine.view3d draws by; engine.lit3d has all
inline constexpr std::uint32_t kFlagTranslucent = 1, kFlagDisplay = 2, kFlagGlass = 256, kFlagDoubleSided = 512;  // kFlagGlass alone: a clear solid
// Of a draw's flags beside a chunk's run (abi::kRunFrom), which has no first entry.
inline constexpr std::uint32_t kFlagColoured = 1u << 10;
// Whether its entries say more than its images of the flags' kinds: lines, a colour at each corner, a number there that its colour
// follows, a scale that its colour comes from, or an image of a further kind (ImageHead).
inline constexpr std::uint32_t kFlagMore = 1u << 11;
// Whether cutters take part of it away, which its entries tell too.
inline constexpr std::uint32_t kFlagOpened = 1u << 12;
// Between the first two and the others, a bit for each kind of image on the surface (schema::SurfaceMapKind); above all, the record that its entries begin in.
// Whether a package's shader gives its material (images.slang, wearsShader): of a look alone, no chunk says it.
inline constexpr std::uint32_t kWearsShader = 1u << 13;
inline constexpr std::uint32_t kImageKindsFrom = 2, kFirstImageFrom = 14;
// Of a look's meta[1]: the surface is in light's way.
inline constexpr std::uint32_t kCasts = 2;
/// Of a draw's entries, whose first is its head: how many come before what is painted onto it (abi::MarkList).
inline std::uint32_t before_marks(const scene::Draw3& d) {
  return 1 + std::uint32_t(d.maps.size()) + (d.lines ? 1 : 0) + (d.layers ? 1 : 0) + (d.cut_by.empty() ? 0 : 1 + std::uint32_t(d.cut_by.size()));
}
inline bool says_more(const scene::Draw3& d) {
  return d.lines || d.layers || (!d.marks.empty() && !d.shader) || d.vertex_colors || (d.color_by && (d.color_by->scale || d.color_by->value > schema::SurfaceValue::Z)) ||
         (!d.maps.empty() && d.maps.back().kind > schema::SurfaceMapKind::Cut);  // in the order of their kinds
}
static_assert(LOOK_SHOWN == kFlagDisplay && LOOK_SAYS_MORE == kFlagMore && LOOK_COLOUR_IMAGE == 1u << kImageKindsFrom << std::uint32_t(schema::SurfaceMapKind::Color) &&
              LOOK_EMISSION_IMAGE == 1u << kImageKindsFrom << std::uint32_t(schema::SurfaceMapKind::Emission));
constexpr bool look_turns_at_pixel(std::uint32_t flags) { return LOOK_TURNS_AT_PIXEL(flags); }
constexpr bool emission_turns_at_pixel(std::uint32_t flags) { return EMISSION_TURNS_AT_PIXEL(flags); }
static_assert(kImageKindsFrom + std::uint32_t(schema::SurfaceMapKind::Cut) < 8);  // those after it are among ImageHead::bits

// Shader records. The band and pool fields not known until recording are zero.
struct StepUniforms {
  float camPos[4];
  float camBack[4];
  float env[4];                   // the light from all round with nothing in its way (ir::OpenLight): its level;
  float lightDir[kMaxLights][4];  // and in these' fourth numbers and the last in env's own its slope along x, y and z
  float lightE[kMaxLights][4];
  float background[4];
  std::uint32_t size[4];
  std::uint32_t band[4];
  float toClip[16];               // from the step's origin (scene::Scene3::origin) to clip
  float originHigh[3], exposure;  // the origin as a place has its translation; what an emission is times
  float originLow[3];
  std::uint32_t mirrored;  // 1 where the view turns front faces round
  std::uint32_t surfaces;  // how many draws are surfaces: a card's numbers follow them
  std::uint32_t records;   // the DrawRecords, after which there is a bit for each draw: whether it is display-referred
  // Written with the records (view.cpp): how many chunks the surfaces have, and after how many words of the records those
  // of the cards read as pictures are; and the first chunk of a copy's, after them all.
  std::uint32_t chunks, more, copied;
  std::uint32_t whole, lobes, reach;  // where a view that draws its lamps' whole light has them (lit_step.h, whole_at), or 0
};
static_assert(sizeof(StepUniforms) == 480);
// A matrix to the clip space of a frame of this size, to that of a picture of `to` in which the frame begins `margin` px in
// from the upper left.
void widen(float (&clip)[16], std::uint32_t width, std::uint32_t height, const std::array<std::uint32_t, 2>& to, std::uint32_t margin);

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
/// How long one of the camera's own units, which its near and far are in, is along its axis in the scene's.
double unit_ahead(const scene::CameraStep&);

// The light from all round at a step, pre-exposed, and what the surfaces send on (sent_places.h): sent_light.slang's. All floats: add_mean_light.
// The fourth of `overhead`: how many places there are; and of `fill` how far off, in metres, things take from it (scene::Around::reach).
struct AroundLight {
  float overhead[4], horizon[4], ground[4], fill[4];
  float middle[4], finer[4], first[4], knots[4];  // the grid's (SentPlaces); the fourth of `middle`: what 1 in it stands for, pre-exposed
};
// What is mirrored of it, where that is another light than the matte parts get: around_light.slang's. `sent` and `along`, by axis: of
// what the surfaces send on, for who darkens nothing (ir::OpenLight).
struct GlintLight {
  float overhead[4], horizon[4], ground[4], fill[4], sent[4], along[3][4];
  struct Picture {  // a sky's that is one (pictures.h, sky): SkyPicture there
    std::uint64_t image, sampler;  // handles, which lit_step::put writes
    float color[4], turn[3][4];
  } picture;
};
static_assert(sizeof(GlintLight) == 208);
static_assert(sizeof(AroundLight) == 128);

// A card's, its depth plane or a glyph's map (card.h); and what holds the colours and the images of surfaces.
struct DrawRecord {
  float mvp[16];
  float model[16];
  float normal[12];
  float base[4];
  float emission[4];
  float params[4];
  std::uint32_t meta[4];  // flags (kFlag...), the kinds of images from kImageKindsFrom on and from kFirstImageFrom on the record that their entries begin in; mirrored, first entity slot, depth plane record (cards)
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
  // that fade, then those of glass (scene::Draw3::glass), then the clear solids (scene::Clear). Films (see_through.slang), which may be
  // drawn by themselves, end the first of these parts and the last, and begin that of glass.
  std::vector<std::uint32_t> order;
  std::uint32_t fading = 0, glass = 0, clear = 0, others = 0;  // where in it each part after the opaque ones begins
  std::uint32_t films = 0, films_end = 0, other_films = 0;  // where the films begin and end, and where those of the last part do
  // Whether a draw has images, and whether one, or a cutter, cuts holes into it, which take other pipelines. It keeps its place among the
  // others: of two surfaces at one depth the later one is in front.
  enum class Images : std::uint8_t { None, Some, Holes };
  Images images(std::uint32_t draw) const;
  std::vector<std::uint32_t> flags;    // per draw: kFlag..., and the kinds of its images
  std::vector<std::uint32_t> display;  // a bit for each: whether it is display-referred
  std::vector<std::uint32_t> runs;     // the first draw of each of the scene's runs
  std::span<const std::uint32_t> opaque() const { return std::span(order).first(fading); }
  std::span<const std::uint32_t> translucent() const { return std::span(order).subspan(fading); }
  // The draws whose vertices a node of the graph writes for this frame: surfaces given as a formula, but not those with an
  // empty grid, and meshes whose points are data over time. Element `group` of the view's list of products, those of
  // engine.expr_surface and then of engine.shapes and engine.bend, holds its streams from `offset` on. Ascending by draw.
  struct Surface {
    std::uint32_t draw;
    exprnodes::StreamsLayout layout;  // a formula's
    std::uint32_t group = 0;
    std::uint64_t offset = 0;
    shapes::PosedLayout posed{};      // a mesh's; its triangles lie beside it, in its faces
    ir::Hash faces{};                 // zero: a formula's
    std::uint32_t corners = 0;        // the mesh's indices
    bool is_mesh() const { return posed.steps != 0; }
    std::uint32_t steps() const { return is_mesh() ? posed.steps : layout.steps; }
    std::uint64_t vertices(std::uint32_t step) const { return offset + (is_mesh() ? posed.vertices_at(step) : layout.draw_offset(step)); }
    std::uint64_t triangles(std::uint32_t step) const { return offset + layout.index_offset(step); }  // a formula's
    std::uint32_t indices() const { return is_mesh() ? corners : layout.cells * expr::abi::kCellIndices; }  // of one step
    bool operator==(const Surface&) const = default;
  };
  std::vector<Surface> surfaces;
  std::uint32_t surface_groups = 0;  // the elements of that list
  // The draws of things that are copied (scene::Copied), which are none of `order`'s: engine.copies finds their triangles
  // (copies.h). By their kind and then by their indices.
  struct Copied {
    enum class Kind : std::uint32_t { Opaque, Holes, Fading, Glass };
    std::uint32_t draw, rows;  // of its table
    Kind kind;
    bool operator==(const Copied&) const = default;
  };
  std::vector<Copied> copied;
  static std::uint32_t rows_of(const scene::Draw3&);  // 0: it is no copied thing's
  bool lines = false;  // the frame has some (lines.h)
  const Surface* surface(std::uint32_t draw) const;  // null for a mesh that keeps its points and for an empty grid

  // Throws std::invalid_argument on a surface whose leaves disagree with the shutter.
  static DrawList of(const scene::Scene3&, std::uint32_t steps3d);
  // Whether films are drawn by themselves in this scene, as `films_taken` says of the list's.
  static bool takes_films(const scene::Scene3&);
  bool films_taken = true;
  // Whether of() gives this for a frame of a scene of which takes_films says the same, as far as these of its draws tell, which are its draws from `first` on: but for
  // `runs` and for `surfaces`, whose places in the products follow from the values of all of them.
  bool holds(std::uint32_t first, std::span<const scene::Draw3>) const;
  static std::vector<Surface> surfaces_of(const scene::Scene3&, std::uint32_t steps3d);  // as of()

 private:
  enum class Part : std::uint8_t { Opaque, Fading, FadingFilm, GlassFilm, Glass, Clear, Others, OtherFilm };
  Part part(const scene::Draw3&) const;
  std::vector<Part> parts_;  // per draw
  std::vector<std::uint32_t> rows_;  // likewise: rows_of; empty where nothing is copied
};

// Of a run of draws, what lies on the device already and is not prepared: bits of what prepare_view is given for each.
inline constexpr std::uint8_t kKeptPlaces = 1, kKeptLooks = 2;
abi::Place place_of(const scene::Pose&);
/// Whether a sky's horizon or ground differs from its top.
bool sky_by_side(const scene::Scene3&);
/// Of what is painted onto a draw: the way to it at a step from the draw's own space, or from where the view's places are counted.
abi::CutterPlace mark_place(const scene::DrawMark&, const scene::Vec3d& origin, std::size_t step);
abi::MarkShape mark_shape(const scene::Mark&);
/// Whether what surfaces mirror of the light from all round is another than what their matte parts get (ir::SkyValue::apart).
bool lit_apart(const scene::Scene3&);
/// Whether a picture is its sky that polished things mirror.
bool mirrors_picture(const scene::Scene3&);
/// Whether a surface has something over it or its gloss drawn out; and whether one has the latter.
bool has_layers(const scene::Scene3&);
bool drawn_out(const scene::Scene3&);
abi::Look look_of(const scene::Draw3&);  // but for a surface's colours by value and its images, which a step's records have

struct PreparedView {
  std::uint32_t draw_count = 0, steps3d = 1, lights = 0;
  // One a step; and one more, with the mean of the steps' light, where nothing but light changes and it only dims
  // (scene::only_dims): engine.view3d's step selector then takes steps3d as well.
  std::vector<StepUniforms> steps;
  std::vector<std::array<float, 3>> lamp_light;  // of each lamp at each of them: its colour times its strength, pre-exposed
  // As many where the frame says how much light arrives from all round (scene::Around), else none.
  std::vector<AroundLight> around;
  std::vector<SentPlaces> sent;  // what engine.sent_grid makes for them: one, or one for each of those, where it changes in the shutter
  std::vector<GlintLight> glints;  // as many: what is mirrored, where that is another light than the matte parts get; else none
  // The surfaces: of the scene's runs, in their order, the places and the looks that are not kept. The places are `steps3d`
  // times so many, or once where nothing moves.
  struct Run {
    static constexpr std::uint32_t kKept = UINT32_MAX;
    std::uint32_t places = kKept, looks = kKept;  // the first of each: of a step's, and of `looks`
  };
  std::vector<Run> runs;
  std::uint32_t step_places = 0;
  std::vector<abi::Place> places;
  std::vector<abi::Look> looks;
  std::span<const abi::Place> places_at(std::uint32_t step) const {
    return step_places ? std::span(places).subspan(std::min<std::size_t>(step, places.size() / step_places - 1) * step_places, step_places) : std::span<const abi::Place>{};
  }
  abi::Look look(const scene::Scene3&, std::uint32_t draw) const;  // wherever it lies
  // Where the air holds light or mist: the number after those of all draws, which stands for its shown light among a pixel's
  // see-through things (air.slang), else 0; and air_look (air.h).
  std::uint32_t air_draw = 0, air_look = 0;
  std::vector<std::uint32_t> display;  // a bit for each draw, the cards' too, and for the air's

  // Per entry of `steps`: one that is nobody's, so that 0 names none; every card's, and the air's; every card's depth plane, each visible
  // glyph's map, the colours of the surfaces coloured by value, each list once and after them the scales' likewise, and the images on surfaces (abi.h,
  // SurfaceImage), kImagesARecord to a record, each draw's from a record's start.
  std::uint32_t record_count = 0;
  std::vector<DrawRecord> records;
  std::uint32_t planes() const { return 1 + draw_count - std::uint32_t(list->meshes.size()) + (air_draw ? 1 : 0); }  // the first card's
  const DrawRecord& card(std::uint32_t step, std::uint32_t draw) const { return records[std::size_t(step) * record_count + 1 + draw - list->meshes.size()]; }

  // The draws with images on them, and the first entry of each. What an entry holds of the image itself, and of where the
  // corners' coordinates lie, only what reads the frame's content on the device knows: FrameData::put_images.
  struct Images {
    std::uint32_t draw, first;
    std::uint32_t scale;  // the first record of its scale's colours (scene::scale_list, four entries to a record), or 0
  };
  std::vector<Images> images;

  std::shared_ptr<const DrawList> list;
  // The products that a view's list of surfaces has: the groups', then engine.lines' where there are lines, then the maps of the
  // views that surfaces show (FrameDescription::maps), and last engine.copies' where something is copied.
  std::uint32_t maps = 0;
  std::uint32_t products() const { return list->surface_groups + list->lines + maps + !list->copied.empty(); }
  std::vector<std::uint32_t> entities;  // one slot per card Draw2, whose numbers follow those of the 3D draws, list->entities; and one for the air
  bool double_sided(std::uint32_t draw) const { return draw >= list->flags.size() || (list->flags[draw] & kFlagDoubleSided); }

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
/// What copies.slang reads of each copied draw at every step, draw after draw: `draws` with their meshes' boxes.
std::vector<abi::CopyStep> prepare_copies(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, std::uint32_t steps,
                                          std::span<const std::pair<std::uint32_t, regions::Box>> draws);
// A view's part of the shutter: `from` and `to` are steps, of the part that step `at` stands for, or in a frame described at
// two steps the part's ends themselves (scene/moments.h).
struct ViewPart {
  std::uint32_t at, from, to;
};
// For each view one for each of the scene's draws and then of its cards, in px of the frame.
std::vector<std::vector<DrawMotion>> prepare_motions(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height,
                                                     std::span<const ViewPart> views);

// Of a cut moving through a surface: where its edge runs on the surface (moved.slang).
std::vector<std::uint32_t> prepare_rims(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, std::uint32_t margin, ViewPart);

// The poses of a frame described at two instants (scene/moments.h), for one view in the middle of its shutter: where a draw
// has what that view shows of it, at instants evenly spaced over the shutter from its opening to its close, the middle among
// them. Between two neighbours the rows go straight. A draw that turns, or whose camera does, has as many as keep each step
// of its turn under kPoseTurn, an odd number; one that does not has the two ends, which say it exactly; one that holds still
// before a camera that does has none.
inline constexpr double kPoseTurn = 4.5 * 3.14159265358979 / 180;
struct PoseRows {
  float x[4]{}, y[4]{}, w[4]{}, depth[4]{};  // what is added to (x px, y px, 1, depth), times w, of p = (x px, y px, depth, 1)
};
static_assert(sizeof(PoseRows) == 64);
struct Poses {
  struct Draw {
    std::uint32_t first = 0, count = 0;  // draws that share their poses name the same ones
  };
  std::vector<Draw> draws;  // the scene's, then its cards
  std::vector<PoseRows> rows;
};
Poses prepare_poses(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height);

// Where the points of a draw are at the two ends, for one whose points themselves change: shape.slang's Ends, rows of
// (x px, y px, 1, depth) times w.
struct DrawEnds {
  float clip[16]{};  // and where step `at` has them: the draw's matrix to clip, column after column
  float end[2][4][4]{};
  // Of copies, whose own places have the rest of the way: the space all of this is from begins here, as a place has its
  // translation, and whether the view turns front faces round.
  float origin_high[3]{};
  std::uint32_t mirrored = 0;
  float origin_low[3]{};
  std::uint32_t extent = 0;  // set when clip is widened: width | height << 16 of the raster target, not the scissor
};
static_assert(sizeof(DrawEnds) == 224);
std::vector<DrawEnds> prepare_ends(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, std::span<const std::uint32_t> draws, ViewPart);

// The draws' matrices to clip at a step, for work on the CPU.
class ClipOf {
 public:
  ClipOf(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, std::uint32_t step);
  std::array<float, 16> operator()(const scene::Pose&) const;
  bool mirrors(const scene::Pose&) const;  // whether its front faces wind clockwise there

 private:
  std::array<double, 16> clip_;
  scene::Vec3d origin_;
  bool mirrored_;
};

// A validated N1 description and its preset. Resources are read only for card paths.
// Throws std::invalid_argument on a surface whose leaves disagree with the shutter, a bad path,
// or a view exceeding the shader's limits. `list`: what DrawList::of gives for the frame, by who has it.
// `pictured`: whether a card is read as a picture (card_pictures.h); where it is at every step it has no glyph, and one entity.
struct CardRead {
  bool pictured = false;  // and not drawn from its paths
  double nearer = 1;      // times its depth
};
using Pictured = std::function<CardRead(std::uint32_t card, std::uint32_t step)>;
// Whether a card's drawing has anything that its paths don't: a gradient, an image or another paint, a soft edge, a blend
// mode, or a group that shows as one.
bool only_as_picture(std::span<const scene::Draw2>, std::span<const scene::DrawGroup>);
bool card_as_picture(const scene::Card&);
// `kept`: for each of the scene's runs, kKeptPlaces and kKeptLooks; none: neither of any.
PreparedView prepare_view(const scene::FrameDescription&, const schema::PresetSettingsT&, const ResourceFn&,
                          std::shared_ptr<const DrawList> list = nullptr, const Pictured& = {}, std::span<const std::uint8_t> kept = {});
// To clip, column-major, at a step: a card's plane, and what a draw's points are given in.
std::array<double, 16> card_clip(const scene::FrameDescription&, std::size_t card, std::uint32_t width, std::uint32_t height, std::uint32_t step);
// Of a frame described at two moments, at any other: `sixteenths` of the shutter after its start (scene::Between).
std::array<double, 16> card_clip_at(const scene::FrameDescription&, std::size_t card, std::uint32_t width, std::uint32_t height, double sixteenths);
std::array<double, 16> draw_clip(const scene::FrameDescription&, std::uint32_t draw, std::uint32_t width, std::uint32_t height, std::uint32_t step);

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
                                   std::shared_ptr<const DrawList>, const Pictured&, std::span<const std::uint8_t>);
};

PreparedView prepare_view(const scene::FrameDescription&, const schema::PresetSettingsT&, const ResourceFn&, ShapeCache&,
                          std::shared_ptr<const DrawList> list = nullptr, const Pictured& = {}, std::span<const std::uint8_t> kept = {});

}  // namespace palladion::render::view3d
