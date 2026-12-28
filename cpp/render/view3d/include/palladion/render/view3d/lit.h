// engine.lit3d: engine.view3d's picture for a frame with shadows. It shades from engine.surfaces' product and from how
// much of each lamp arrives there, in the products of the nodes that make shadows; engine.view3d shades triangles, without
// shadow. Each surface of a pixel is shaded once, at its own point, by the lamps' functions (shaders/view3d/lit.slang), a
// sun with its width; so even with no shadow its pictures are not engine.view3d's to the bit, and it is a kind of its own.
//
//   inputs   the scene's surfaces given as a formula, as engine.view3d has them; engine.surfaces' product for the same view
//            and step; the products that hold lamps' shares, in order, or none; and how much of the light from all round
//            arrives (cpp/render/sky), or nothing, where nothing is in its way, and beside that, last, what the scene's surfaces
//            send on (sent_grid.h) where it has that; and what rays have found of the part that is
//            mirrored, or nothing. Then the first three of these four of the nearest transparent
//            surfaces, or nothing: engine.surfaces.front's products, those that fade before those of glass, where the frame
//            has them (FrameData::front); the products of lamps' shares made from the first, then from the second; and of
//            the light from all round, one each
//   params   engine.view3d's
//   product  engine.view3d's, in the same forms, so whatever reads a stored view reads this one
//
// Beside the pictures of cards, engine.view3d's, it has one port more, the last: of the frame's cards that stand in light and are
// read as pictures (CardPictures::sheets) the products of cpp/render/shadows' add_sheet_light, or nothing, and all light arrives.
//
// Transparent surfaces and cards lie over it as over engine.view3d's view, lit by the same functions. All the light arrives
// at a card, and at a transparent surface that the last three ports say nothing of: one behind another of its class.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr char kLit[] = "engine.lit3d";
/// And for a frame whose edges are cleaned (view.h, kClean).
inline constexpr char kLitClean[] = "engine.lit3d.clean";

/// How a node that makes shadows says how much of its lamps arrives (shaders/shadows/arrives.slang).
///   light  R32Uint  a pixel's first surface: 10 bits a lamp; all light where it shows nothing
///   rest   words    the other surfaces', by Surface::index
inline constexpr char kLampSharesForm[] = "lamp_shares.v1";
enum LampSharesComponent : std::uint32_t { LampSharesLight, LampSharesRest };
/// How much of the light from all round arrives (cpp/render/sky; shaders/sky/parts.slang): four halves a surface, of the
/// light from overhead, from the horizon and from the ground, and of a fill's; and where the surface is open (Opens there),
/// for what it mirrors.
///   light         RGBA16Float  a pixel's first surface; where it shows nothing, nothing
///   open, open 2  RGBA16Float  likewise
///   rest          16 bytes     the other surfaces', all three, by Surface::index
inline constexpr char kAroundForm[] = "around.v3";
enum AroundComponent : std::uint32_t { AroundLightPart, AroundA, AroundB, AroundRest };
/// The same where a pixel's first surface is told at a knot in 4 x 4 pixels (Knots, there), which makes a frame's: the
/// textures have it only where the last component says that the pixel is not between four of its own surface.
///   knots         16 bytes     by 8 x 8 pixels two words, a bit a pixel, and then the knots
inline constexpr char kKnottedForm[] = "around.knots.v1";
inline constexpr std::uint32_t AroundKnots = AroundRest + 1, kKnotsApart = 4;
constexpr std::uint64_t knots_bytes(std::uint64_t width, std::uint64_t height) {
  return 16 * ((((width + 7) / 8) * ((height + 7) / 8) + 1) / 2 + ((width - 1) / kKnotsApart + 1) * ((height - 1) / kKnotsApart + 1));
}
inline constexpr std::uint32_t kAroundBytes = 16;  // of a record of the last
/// What the things about a surface send to it where it mirrors them, less what they keep out of the sky and of a fill, as a light
/// equal on all sides (cpp/render/sky/mirror.h); and how much that counts beside what kAroundForm says of the place: 0 where nothing
/// asked.
///   light  RGBA16Float  a pixel's first surface
///   rest   8 bytes      the other surfaces', four halves, by Surface::index
///   near   R16Float     of a pixel's first surface, for a lens: one over how far off those things stand, a mean by how much light
///                       each sends; 0 where none does
inline constexpr char kMirrorForm[] = "mirrored.v4";
enum MirrorComponent : std::uint32_t { MirrorLight, MirrorRest, MirrorNear };
inline constexpr std::uint32_t kMirrorBytes = 8;
inline constexpr std::uint32_t kNodeLamps = 3, kMostNodes = 8;  // lamps a node, nodes a frame
/// arrives.slang's.
struct LampShares {
  std::array<std::uint32_t, 2> where{};  // eight bits a lamp of the frame's: 0, or 1 + kNodeLamps times its node + its place there
  std::uint32_t room = 0, pad = 0;       // words of every `rest`
  struct Part {
    std::uint64_t rest = 0, first = 0;  // an address, a handle
  };
  std::array<Part, kMostNodes> part;
};
static_assert(sizeof(LampShares) == 144);

/// Beside a node's shares, what each goes through within the shutter, in two words (shaders/shadows/goes_by.slang): the least share, the
/// greatest, and for how much of the time it goes from the one to the other. 0 where it does not change, or by what the shares themselves
/// do not tell of.
///   first  RG32Uint  a pixel's first surface
///   rest   8 bytes   the others', by Surface::index
inline constexpr char kLampChangesForm[] = "lamp_changes.v1";
enum LampChangesComponent : std::uint32_t { LampChangesFirst, LampChangesRest };
/// How much of each of up to ir::kMostLamps lamps arrives, as one product, whatever their number (shaders/shadows/many_arrives.slang):
/// of a frame that has many_lamps, in the place of all of the others.
///   light   RG32Uint  a pixel's first surface: ten bits for each of six lamps that its tile names; nothing where it shows none
///   rest    8 bytes   the other surfaces', by Surface::index
///   tables  words     by tile of 8 x 8 its lamps, by block of 4 x 4 the weak ones, and the records of surfaces with their own
inline constexpr char kManySharesForm[] = "many_shares.v1";
enum ManySharesComponent : std::uint32_t { ManyLight, ManyRest, ManyTables };
inline constexpr std::uint32_t kManyTileBytes = 32, kManyBlockBytes = 40, kManyAloneBytes = 24;
/// many_arrives.slang's.
struct ManyShares {
  std::uint64_t tables = 0, rest = 0, first = 0;  // addresses, a handle
  std::uint32_t room = 0, blocks = 0, alone = 0, alone_room = 0, across = 0, down = 0;
};
static_assert(sizeof(ManyShares) == 48);
/// Where a picture's tables have their parts, in bytes, after its tiles.
struct ManyPlaces {
  std::uint32_t across = 0, down = 0;  // tiles
  std::uint64_t blocks = 0, alone = 0;
  static ManyPlaces of(std::uint32_t width, std::uint32_t height);
};
/// Whether a frame's lamps are asked that way: some of them is a ball, whose shadow in what a surface mirrors lies elsewhere than in what
/// it scatters, so that a surface needs two shares of it; or there are more, or they meet more different things, than the other can hold.
/// Not on a Mac, whose lit view asks lamps by nodes of three alone (kManyDrawn): eight there, a ball as any other.
bool many_lamps(const scene::Scene3&);
/// Whether share_nodes holds all of a frame's lamps, so that places can be asked for theirs (cpp/render/shadows/src/placed.cpp), whoever
/// asks for the pixels'. Where it doesn't, a place is told what its pixel is.
bool nodes_hold(const scene::Scene3&);
#ifdef __APPLE__
inline constexpr bool kManyDrawn = false;
#else
inline constexpr bool kManyDrawn = true;
#endif

/// Places that are told their light, whoever has them, and what they are told (cpp/render/shadows, engine.placed_light).
inline constexpr char kLightPlacesForm[] = "light_places.v1", kPlacedLightForm[] = "placed_light.v1";
/// The most that one list has: its readers count them in 24 bits and in whole groups of 64.
inline constexpr std::uint32_t kMostAsked = (1u << 24) - 64;
/// For how many a node that answers for a list has room: for as many as frames needed, and never for fewer than `expected`, so that one
/// that says exactly how long its list is always holds all of it.
std::uint64_t room_for_places(const graph::SizeContext&, std::uint64_t expected);
/// What that light makes of matte paper at places of sheets (shaders/view3d/sheet_table.slang's paperRecord), 16 bytes a place: for a
/// frame with a shutter, whose picture then asks no lamp for its cards. `shares`: the places' shares by share_nodes, or none: all of the
/// light arrives. `light`: the step whose lamps shine. `expected` as add_placed_light's.
inline constexpr char kSheetPaper[] = "engine.sheet_light.paper", kSheetPaperForm[] = "sheet_paper.v1";
graph::NodeRef add_sheet_paper(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef places, std::span<const graph::NodeRef> shares, std::uint32_t light, std::uint32_t expected);
void register_sheet_paper(graph::Registry&);
/// The three forms, for whoever names one: they are there whatever the registry has to make them with.
void ensure_place_forms(graph::Registry&);

/// The lamps of a frame that cast and give light, by their places in Scene3::lamps, ascending.
std::vector<std::uint32_t> casting_lamps(const scene::Scene3&);
/// Whether a frame has a lamp of a size, a rectangle or a ball; and whether it has any light that engine.lit3d alone draws, shadows aside: such a lamp,
/// a sun of a stated width, whose highlight is as wide, or a sky with a horizon or a ground of its own. A film's two views are always lit by
/// engine.lit3d, so whatever engine.view3d would light otherwise has to be named here, or a still differs from its film.
bool has_panel(const scene::Scene3&);
bool needs_lit(const scene::Scene3&);
/// The same without the sky: what engine.view3d draws by whole_lamps.slang on a Mac that has no engine.lit3d.
bool needs_whole(const scene::Scene3&);
/// Those lamps by the nodes that make their shares, kNodeLamps at most each: a node's rays meet one scene, so its lamps have
/// the same things in their way, but for what one stands in (scene::Lamp::stands_in). All of them in order where every
/// lamp has everything in its way.
std::vector<std::vector<std::uint32_t>> share_nodes(const scene::Scene3&, std::uint32_t most = kNodeLamps);
/// What is in the way of a node's lamps, a byte a draw; empty: all that casts.
std::vector<std::uint8_t> share_casters(const scene::Scene3&, std::span<const std::uint32_t> lamps);
/// LampShares::where, for products that hold share_nodes.
std::array<std::uint32_t, 2> shares_where(const scene::Scene3&);

/// shaders/light/reach.slang's table of which lamps light what: its bytes, a multiple of 16, and none where every lamp
/// lights everything.
std::size_t reach_bytes(const scene::Scene3&);
void put_reach(const scene::Scene3&, std::byte* to);

/// engine.lit3d's opaque part alone, of kWideSurfaces and of shares made from it, in the same form and on the
/// surfaces' raster, as data that a reader looks up where it likes. Transparent surfaces and cards are not in it. It has
/// one more parameter, last: the step whose lamps and sky light it, which may be another than the camera's.
inline constexpr char kWideLit[] = "engine.lit3d.wide";

/// The two again for a frame where a package's shader gives surfaces their material (cpp/render/materials): kinds of their own,
/// so that no other frame's kernels have it in them. Each has one port more, `materials`, after engine.lit3d's: a product in
/// kMaterialsForm made from the same surfaces, or nothing. Of the wide one the ports of transparent surfaces are always empty.
inline constexpr char kMaterialLit[] = "engine.lit3d.materials", kWideMaterialLit[] = "engine.lit3d.materials.wide";
inline constexpr char kMaterialLitClean[] = "engine.lit3d.materials.clean";  // as kLitClean is of kLit
/// What makes it, of kSurfaces' product and of kWideSurfaces': engine.view3d's port and parameters (a wide one's), the
/// surfaces, and the textures that shaders of the package make for those materials, in the order of scene::material_calls.
inline constexpr char kMaterials[] = "engine.materials", kWideMaterials[] = "engine.materials.wide";
/// And of a frame where some of those shaders are painted surfaces' (ShaderPoint::PaintedSurface), which are told how much light
/// arrives: the same product. Its ports are kMaterialLit's, those of transparent surfaces always empty and in the place of `materials`
/// of a blurred view what each lamp's share goes through within the shutter (kLampChangesForm, a product for each of `shares`); and then
/// the textures; the wide one has one parameter more, the step whose lamps and sky light it, as kWideLit has.
inline constexpr char kLitMaterials[] = "engine.materials.lit", kWideLitMaterials[] = "engine.materials.lit.wide";
/// And of a view's see-through surfaces that wear one, fragment by fragment, whichever of the shaders' points: before the view is lit,
/// or before its layer of what is see-through (kShutterMaterialGlass), for the lists of either. Their ports are kLitMaterials', of
/// which `shares`, `around` and what they go through are always empty and those of the nearest transparent surfaces the view's own; of the
/// parameters a wide one's last is the step whose light it has. What reads it has a port `through` for it, a product or nothing.
inline constexpr char kThroughMaterials[] = "engine.materials.through", kWideThroughMaterials[] = "engine.materials.through.wide";
///   heads    words     a pixel's first entry, one more than its place; 0: none
///   entries  16 bytes  a fragment each: its pixel, triangle, samples and next (shaders/view3d/through.slang)
///   looks    16 bytes  their records, by the same places
inline constexpr char kThroughForm[] = "materials.through.v2";
enum ThroughComponent : std::uint32_t { ThroughHeads, ThroughEntries, ThroughLooks, ThroughMarks, ThroughLight };

/// The two final components of each form, marks and light, hold this step's additions to
/// the shutter's place table (PlacesOnce). The "earlier" port, before casts, lists the
/// preceding products in shutter order. PlacesMiddle uses the same sampled instant even
/// when no shadows are cast. Wide views keep their whole-shutter integration.
/// The last three parameters of all four that are told what light arrives (kLitMaterials, kThroughMaterials and their wide ones), each a
/// u32 of its shape: how the places are asked that painted surfaces' shaders state for their light (palladion.shader's ILitAtPlace),
/// zero where none states one. Where something casts, the port `casts`, before `textures`, has the scenes of shadows::CastScenes, each
/// once, and else nothing. Then of each of share_nodes, four bits each, which of these is in its lamps' way: of what is opaque, and of
/// what is translucent; kNoScene where none is.
enum PlacedBits : std::uint32_t { PlacesStated = 1, PlacesInShadow = 2, PlacesMove = 4, PlacesWhole = 8, PlacesMiddle = 16, PlacesOnce = 32 };
inline constexpr std::uint32_t kNoScene = 15;
static_assert(kMostNodes <= 8);
constexpr std::uint32_t scene_of(std::uint32_t scenes, std::uint32_t node) { return scenes >> (4 * node) & 15; }
/// The look of each surface that wears a shader, of the others nothing: palladion.shader's Material::packed or
/// Answer::packed.
///   first  RGBA32Uint  a pixel's first surface
///   rest   16 bytes    the others', by Surface::index
inline constexpr char kMaterialsForm[] = "materials.v2";
enum MaterialsComponent : std::uint32_t { MaterialsFirst, MaterialsRest, MaterialsMarks, MaterialsLight };

/// Whether nodes of a kind clean edges.
inline bool cleans(std::string_view kind) { return kind == kClean || kind == kLitClean || kind == kMaterialLitClean; }

/// The kinds and their forms; after register_surfaces_kind.
void register_lit_kind(graph::Registry&);
/// engine.lit3d's implementation that draws any frame; ".opaque" after it is the one of a frame that nothing is transparent in.
std::string lit_implementation(gpu::DeviceClass);
/// Their implementations, as register_view3d's; with `cards`, those that take cards read as pictures too.
void register_lit(graph::Registry&, ViewStorage storage = ViewStorage::Stored, TileResolve tiles = TileResolve::PerFrame, bool cards = false);
/// Those of kMaterialLit and kWideMaterialLit, and of kShutterMaterialGlass where the registry has that kind, for a registry of a package that has such a shader.
void register_material_lit(graph::Registry&, ViewStorage storage = ViewStorage::Stored, TileResolve tiles = TileResolve::PerFrame, bool cards = false);

}  // namespace palladion::render::view3d
