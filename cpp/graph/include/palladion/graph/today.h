// Today's graph (C12 N3, the plan's "NX6 — The hash, and the frame key"), built from N1's frame description so the key
// can be tested before any pass is ported. N4 and N5 may refine these kinds when they port; a change here moves frame
// keys and nothing else.
//
//   engine.overlay2d  per distinct overlay step with draws: the step's section hash; the view's frame_size by value, so
//                     that an overlay under a moving 3D camera keeps its hash. Its inputs are two lists, empty for most: the
//                     parts of kept layers that the step reads (engine.layer2d, cpp/render/coverage2d's kind); and, of a step
//                     that is laid of layers and of runs of its other draws, those runs' own engine.overlay2d nodes.
//                     And a third, of what shaders of the package paint its draws with (package.paint).
//   engine.view3d     when the 3D section is not empty: the view section's hash, the 3D section's hash, and a step
//                     selector (0 when scene3_steps is 1, else the step's index; under two_views also scene3_steps
//                     itself, the mean of the steps' light). Its one input is a list of the products that hold the
//                     surfaces given as a formula, one element per group of them (cpp/render/exprnodes' groups.h).
//   engine.expr_surface
//                     per group: what its evaluation reads, over all shutter steps, so every step's view reads one node,
//                     and surfaces that only move keep their product. The kind is cpp/render/exprnodes'; a registry
//                     without it refuses a frame that has such a surface.
//   engine.composite  always: the background, frame_size and look by value (two blank frames under a 2D zoom keep two
//                     keys), and per shutter step the 3D view's node and the overlay's node, each optional; a list of
//                     one holds for every step. The picture node. It reads the ids of each port's first element only:
//                     the entity buffer is composited at the shutter's first step.
//   engine.out.rgba8, engine.out.nv12, engine.out.surface, engine.out.surface10
//                     the output kinds, each a root reading the picture and nothing else, with no parameter; one fixed
//                     form each (N4's): RGBA8 sRGB-encoded, NV12, an encoder's NV12 surface, an encoder's surface of
//                     10-bit samples. engine.out.rgba8's product
//                     is the frame cache's stored layout, so a cache write roots it (NodeKind::frame_cache). Which
//                     outputs are asked for is outside the frame key and the render key.
//
// None has an identity condition: the description already leaves out what cannot show and gives an empty section one
// form, so on today's content the frame key's equal classes match ir::frame_key's in both directions.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/scene/description.h"

namespace palladion::render::shapes {
struct Group;  // groups.h
}
namespace palladion::graph {

/// The output kinds: engine.out.rgba8, engine.out.nv12, engine.out.surface, engine.out.surface10.
enum class OutputKind : std::uint8_t { Rgba8, Nv12, Surface, Surface10 };
/// The output kind's id.
const char* output_kind_id(OutputKind k);

/// Registers the logical half of today's four kinds (their implementations are N4's and N5's).
void register_today_kinds(Registry& r);

/// Which of a shutter's `steps`, a multiple of four, each of a pair's two views stands at: the first the one after the middle
/// of its half, which lies between two of them, and the second the one before its own.
constexpr std::uint32_t view_step(std::uint32_t view, std::uint32_t steps) { return view ? steps - 1 - steps / 4 : steps / 4; }
/// The roots asked of today's graph: an output node per kind in `outputs`, each reading the picture under an Output
/// root; a cache write on the engine.out.rgba8 node (added when `outputs` lacks it, else the same node); the ids root on
/// the picture. Any set, the empty one included, is a legal ask.
struct TodayRoots {
  std::set<OutputKind> outputs;
  bool cache_write = false;
  bool ids = false;
  /// A shutter whose 3D view moves is looked up in two views of the scene (engine.shutter, cpp/render/view3d/shutter.h)
  /// instead of adding one for each step, where the description is one that takes it: four steps or a multiple of it, one
  /// overlay at most or eight steps at most with one for each, and no ids asked for. What the node can draw beside is the
  /// caller's to ask first (view3d::shutter_draws). Where only the light changes, under an overlay that holds still, one
  /// engine.view3d is enough: under the steps' mean light, or the middle step's where a lamp turns or moves. Under one that
  /// changes too, each step's light has its own view, as without two views.
  bool two_views = false;
  /// The 3D views are engine.lit3d's, which can be in shadow (cpp/render/view3d/lit.h), each over an engine.surfaces of its
  /// own; not those of engine.shutter, for which such a frame takes `wide`, or a view for each step.
  /// Where a surface wears a package's shader they have to be: engine.lit3d.materials' then, over engine.materials (lit.h).
  bool lit = false;
  /// The width and height of the two views that `two_views` takes, margin and all, where they are nodes of their own
  /// (view3d::ShutterData, made with `wide`): engine.shutter.lookup draws the frame then, `lit` or not, over
  /// engine.lit3d.wide's views. Zeros: engine.shutter draws them itself, but no frame that has lines.
  std::array<std::uint32_t, 2> wide{};
  std::uint32_t margin = 0;  // how much of that lies past each side of the picture, for a frame that has lines
  /// Where `lit`: adds, for the view over `surfaces`, an engine.surfaces, the nodes that say how much of each lamp arrives
  /// there (cpp/render/shadows), in the order engine.lit3d reads them. The view is that of a step of the 3D section, and
  /// what arrives is of that step alone or, `whole`, the mean over all of them: where only lamps change, and for `wide`,
  /// whose surfaces move with their things meanwhile. None: everything arrives.
  /// `opacity`: the most of any of these surfaces, 1 but for what is seen through.
  ///
  /// Of the two views of `wide` the second is asked for with what it can take from: the first one's surfaces, what `shares`
  /// said of them, and its step. The same step comes again for the layer under the first view's surfaces, without.
  struct FirstView {
    NodeRef surfaces;
    std::vector<NodeRef> shares;
    std::uint32_t step = 0;
  };
  std::function<std::vector<NodeRef>(GraphBuilder&, NodeRef surfaces, std::uint32_t step, bool whole, float opacity, const FirstView* first)> shares{};
  /// What those shares, asked `whole`, go through within the shutter at the surfaces that answer light by colours of their own: a node for
  /// each, or none where nothing goes past (cpp/render/shadows, engine.lamp_changes).
  std::function<std::vector<NodeRef>(GraphBuilder&, NodeRef surfaces, std::uint32_t step, std::span<const Input> shares)> changes{};
  /// And where `lit`: adds the node that says how much of the light from all round arrives there (cpp/render/sky), of the
  /// same view. None, or none added: all of it. `nearest`: of the view's nearest transparent surfaces. `first`: as `shares` has it.
  std::function<std::optional<NodeRef>(GraphBuilder&, NodeRef surfaces, std::uint32_t step, bool whole, float opacity, bool nearest, const FirstView* first)> around{};
  /// And where painted surfaces' shaders state places for their light: how those are asked, for the last parameters of the nodes that
  /// make their looks (view3d::PlacedBits), and the nodes of what casts, for those nodes' port. Nothing where no shader does.
  struct Placed {
    std::uint32_t how = 0, opaque = ~0u, sheer = ~0u;
    std::vector<Input> casts;
    bool once = false;  // ask only at places not already seen by another view of this shutter
  };
  std::function<Placed(GraphBuilder&, std::uint32_t step, bool whole)> placed{};
  /// Of the light that `around` said it of, what a surface mirrors, by rays along its lobe (cpp/render/sky/mirror.h), for the
  /// opaque surfaces of a view alone. `formulas`: the scene's surfaces given as a formula; `shares`: what `shares` gave; `light`: the step whose light it is, and `sent` what
  /// `sent` below made of that.
  std::function<std::optional<NodeRef>(GraphBuilder&, const std::vector<Input>& formulas, NodeRef surfaces, const std::vector<Input>& shares, NodeRef around, const std::vector<Input>& sent, const std::vector<Input>& materials, const std::vector<Input>& hidden, std::uint32_t step, std::uint32_t light, bool whole)> mirrored{};
  /// Of a scene that says what its surfaces send on: adds what those that light its surfaces read that by, of the light of a step or, past
  /// them, of their mean (view3d::kSentGrid). It is the last of every port `around` of theirs, whatever else is in that.
  std::function<NodeRef(GraphBuilder&, std::uint32_t light)> sent{};
  /// Where `shares` or `around` is: they are asked again for the view's nearest transparent surfaces that are lit, an engine.surfaces.front
  /// of those that fade and one of those of glass, where the step has them.
  /// The edges of a sharp frame's 3D, which is one view, are cleaned: by the kinds of cpp/render/view3d that have .clean at
  /// their end, where the registry has them.
  bool edges = false;

  /// What is seen in the clear solids of a view (scene::bends), by rays through them (cpp/render/clear): `front` is an engine.surfaces.front
  /// of them alone, `seen` the view's opaque surfaces, the next three what the three above say of those, and `thrown` what that function gave. None:
  /// they are films.
  std::function<NodeRef(GraphBuilder&, const std::vector<Input>& formulas, NodeRef front, NodeRef seen, const std::vector<Input>& shares, const std::vector<Input>& around, const std::vector<Input>& mirrored, const std::vector<Input>& thrown, std::uint32_t step, std::uint32_t light, bool whole)> clear{};
  /// Whether they hide all behind them, so that what surfaces there mirror isn't worked out (view3d::kHidden).
  bool hides = false;
  /// And the light of lamps that they send on to the surfaces `seen`. None: they throw a shadow and no light.
  std::function<NodeRef(GraphBuilder&, const std::vector<Input>& formulas, NodeRef seen, std::uint32_t step, std::uint32_t light)> thrown{};
  /// Adds the node that says which copies of its things the view shows (view3d::kCopies), of a frame that has some: every
  /// reader of the frame's surfaces reads it after them.
  std::function<NodeRef(GraphBuilder&)> copies{};
  /// And the one that says where its lines are in the view (view3d::kLines), of a frame that has some.
  std::function<NodeRef(GraphBuilder&)> lines{};
  /// And the light round those that glow (view3d::kLinesHalo), of the lines that are light, `shown` 0, or of those that are shown as they are, 1; none where none
  /// of them does. `asks`: of a frame whose shutter is looked up in two views, which tiles of `solids` that asks.
  std::function<std::optional<NodeRef>(GraphBuilder&, bool shown)> halo{};
  std::function<NodeRef(GraphBuilder&, bool shown, NodeRef halo, const Input& solids)> halo_asks{};
  /// Adds what is laid over the frame's finished picture, and gives that back; `view`: its 3D, by the shutter's step. For
  /// tests of what frames share, by kinds of their own. None: nothing.
  std::function<NodeRef(GraphBuilder&, const scene::FrameDescription&, std::span<const Input> view, NodeRef picture)> over{};
  /// Adds what is walked through, clouds, as a step of the 3D section sees it (view3d::add_bodies), of a frame that has some.
  std::function<std::vector<NodeRef>(GraphBuilder&, std::uint32_t step)> bodies{};
  /// And of a frame in which something is walked through: the step whose walk serves this one (view3d::walk_of), of those by
  /// their order; each its own without.
  std::function<std::uint32_t(std::uint32_t body, std::uint32_t step)> walk_of{};
  /// One walk of each serves the whole shutter, by light that is the mean of it (view3d::one_walk): a frame with lit clouds in which only the
  /// light changes is one view then, and else one for each step.
  bool one_walk = false;
  /// The cards that can be are read by the 3D view as pictures (view3d::card_pictures), kept or drawn for the frame, and
  /// not drawn from their paths there, where the registry has the nodes for it. The caller gives build_today what they are
  /// made by.
  bool cards = true;
  /// Where `lit` and some of those cards stand in the scene's light: adds the nodes that say how much of each lamp arrives on them, as
  /// `shares` has it for surfaces, for the last port of engine.lit3d. `cards`: the pictures' nodes; `seen`: the view's opaque things,
  /// behind which nobody asks. None: all of it arrives.
  std::function<std::vector<Input>(GraphBuilder&, const std::vector<Input>& cards, NodeRef seen, std::uint32_t step, bool whole)> sheets{};
  /// The same of a frame that engine.shutter.lookup makes, for its last port: over the shutter, in the light of step `light`.
  std::function<std::vector<Input>(GraphBuilder&, const std::vector<Input>& cards, std::uint32_t light)> swept{};
  /// Whether some card is left to its paths, and so to the layer of what is transparent in a view: said with the pictures.
  bool cards_in_views = true;
  /// Where each sharp view reads its own pictures, in step order. Equal makers are one graph node.
  struct CardInputs { std::vector<Params> kept, drawn; };
  std::vector<CardInputs> card_steps{};
  /// With `ids` and no output: nobody sees the picture. The graph has the shutter's first step alone, whose ids they are, and
  /// no frame filter. Its frame key is then its own, and not the frame's.
  bool ids_alone = false;
  /// A frame that is measured, not shown: engine.meter's numbers are in the place of its picture (render/view3d/meter.h),
  /// before its effects and its finish. Asked for without two views.
  bool measured = false;
  /// Not 0: the 3D is drawn with all of its light, as the first so many of its sums have it (cpp/render/traced, source/sums.h), in one
  /// view over the whole shutter that `traced` adds. The frame is then described with all_light, and none of what stands for that light is
  /// asked for.
  std::uint32_t sums = 0;
  std::function<NodeRef(GraphBuilder&, const std::vector<Input>& formulas, const std::vector<Input>& textures)> traced{};
  /// The pictures of the views that the frame shows (scene::ViewUse), those of the overlay in the order that its paints count them: each a graph
  /// of its own frame, whose contexts follow one another from 1 on.
  struct View {
    const Graph* graph = nullptr;
    std::uint32_t contexts = 1;
    std::array<std::uint32_t, 2> extent{};  // Node::extent
    bool on_surfaces = false;               // the overlay shows it not; such come last
  };
  std::vector<View> views{};
  /// Adds the maps of those that surfaces show (FrameDescription::maps), given all of the views' pictures: every reader of the
  /// frame's surfaces reads them after the surfaces that are made for the frame.
  std::function<std::vector<NodeRef>(GraphBuilder&, std::span<const NodeRef> views)> maps{};
};
using GraftedView = TodayRoots::View;
/// Whether a draw of the step is painted by a view.
bool shows_views(const scene::OverlayStep&);

/// The roots of `roots` on `picture`: one node for each output asked for, each reading it, and the ids, of `ids` where that
/// is another: a picture that shaders of the package changed since.
void add_roots(GraphBuilder& b, NodeRef picture, const TodayRoots& roots, std::optional<NodeRef> ids = {});

/// The parameter "look" of the composite and of engine.shutter: the look, and in its upper half the exposure by which that sees
/// light (a half; 0 for 1), which it then gives back as without: a finish multiplies all of the picture by it (add_finish).
Value look_param(schema::Look look, float exposure = 1);
float look_exposure(std::uint32_t param);

/// Adds the nodes of the surfaces given as a formula: the list that every reader of them takes as its input.
std::vector<Input> formula_surfaces(GraphBuilder& b, const scene::Scene3& s);
/// And of one group of its posed meshes, the node that makes their points, as that list has it.
NodeRef posed_node(GraphBuilder& b, const scene::Scene3& s, const render::shapes::Group&);
/// The node that says the boxes of its forms.
NodeRef boxes_node(GraphBuilder& b, const scene::Scene3& s, const render::shapes::Group&);
/// And the one node that says which form each copy of the frame's has (engine.copy_forms); none where no thing has several.
std::vector<Input> forms_table(GraphBuilder& b, const scene::Scene3& s);
/// The one node that gives the words of all of the frame's copies that have some (render/shapes groups.h, copy_words): that one, or
/// engine.copy_rungs, where some may be drawn coarser than their mesh.
std::vector<Input> copy_words(GraphBuilder& b, const scene::FrameDescription& d);

/// The kinds of a package's shaders (cpp/render/package registers and runs them): what one does to the whole picture from
/// each pixel alone and from those round it, the pixels it paints a shape with, and the texture one makes, a kind for each form it
/// may be stored in.
inline constexpr char kPackageEffect[] = "package.effect", kPackageFilter[] = "package.filter", kPackagePaint[] = "package.paint";
const char* package_texel_kind(schema::TexelFormat f);
/// The kind that holds the texture a shader makes for a column of a field to what the column states, and puts smaller copies
/// beside it (scene::MadeField), by the maker's form: one of floats. Its parameters: the least and the greatest, the
/// column's kind, and the places along the grid's two axes.
const char* package_field_kind(schema::TexelFormat f);
/// One view of a frame with 3D and the overlay over it, as the frame's composite reads them, for what asks for the light
/// before a look has ended it at white. Either `view`, of the picture's size, in the middle of the shutter; or `wide`, a view
/// with a margin (engine.lit3d.wide), a quarter into it, with `motion`, how each pixel moves (engine.shutter.need), and over
/// it `glass` where the frame has something transparent. `cards`: the pictures of cards that `wide` is without.
struct Seen {
  Input view, wide, glass, overlay, motion;
  /// Of `view`: what engine.view3d is given of it, its parameters and the scene's surfaces, for who draws the same view for more.
  Params what{};
  std::vector<Input> surfaces{};
  std::vector<Input> cards{};
  /// The pictures of the frame's lines over the whole shutter, which are in none of the views (engine.lines.drawn, or engine.lines.drawn.air and engine.air.before).
  std::vector<Input> lined{};
  /// The light on those of `cards` that stand in the scene's (TodayRoots::swept).
  std::vector<Input> sheets{};
  /// What the air makes of the views' light over the whole shutter, where something is in it (engine.air.over).
  std::vector<Input> aired{};
};
/// What finishes a frame's picture (loop::add_finish over the description's): given the composite, what adds the package's
/// effects over a picture, and what the composite saw, it returns what is shown. Of a frame without 3D only
/// the overlay is seen, where one holds for all of it; nothing of one that engine.shutter draws, whose views are its own. `pictures`: those of the
/// views that the frame shows (TodayRoots::views).
using FinishBy = std::function<NodeRef(GraphBuilder&, NodeRef light, const std::function<NodeRef(NodeRef)>& effects, const std::optional<Seen>& seen,
                                       std::span<const NodeRef> pictures)>;
/// Whether a call's values are read from memory, as they and its handles are more than a pushed block has room for
/// (cpp/shaderc/src/wrapper.h block_of).
bool package_values_in_memory(const scene::ShaderCall& call, bool repeats);
/// A call's parameters, in its kind's order: its hash, then what follows from it and the output (derived): whether its
/// values are in memory, its passes, and whether those have sizes; and a texture's extent.
Params package_params(const scene::ShaderCall& call, const ShaderPasses& passes);
/// A texture the frame makes, including a field's smaller copies.
Input made_texture(GraphBuilder& b, const scene::FrameTexture& t);
/// The values of a table's rows (engine.rows), after whatever makes the fields that they read, each once, in the order of their first use.
NodeRef rows_node(GraphBuilder& b, const eval::RowWork& work);
/// The textures of a call that others make for it, in the order of its fields, one of a made field.
std::vector<Input> made_textures(GraphBuilder& b, const scene::ShaderCall& call);

/// Whether a description's shutter is one that `two_views` looks up in two views, as far as the graph tells.
bool looked_up(const scene::FrameDescription& d, const TodayRoots& roots);
/// What a shader of the package makes for a draw of the overlay (coverage2d::ShaderPicture): the call, and from pixels to the places
/// it is told, 12 numbers, for so many pixels.
struct ShaderPaint {
  std::shared_ptr<const scene::ShaderCall> call;
  std::array<float, 12> maps{};
  std::uint32_t width = 0, height = 0;
};

inline constexpr char kField2d[] = "engine.field2d";
/// What an overlay step reads: its engine.layer2d nodes, in the order that its paints name them, or the engine.parts2d that
/// make all of them for this frame alone (coverage2d::StepLayers::makers), and the runs that it is cut
/// into, each a step of draws with layers of its own (coverage2d::layered_steps).
struct LayeredStep {
  bool alone = false;  // engine.parts2d
  std::vector<Params> layers;
  std::vector<ShaderPaint> paints;  // what shaders make for its draws, in the order that its paints name them
  struct Run {
    ir::Hash step;
    std::vector<Params> layers;
    std::vector<ShaderPaint> paints;
    bool views = false;  // shows_views
    std::vector<ir::Hash> fields;
  };
  std::vector<Run> runs;
  std::vector<ir::Hash> fields;  // after the package's paints on the same port
};

/// How many of a description's 3D steps the graph draws: one where nothing varies in the shutter, or only light, for
/// `two_views`; the two that engine.shutter looks its picture up in; or each.
enum class Views { One, Two, Each };
Views views_of(const scene::FrameDescription& d, const TodayRoots& roots);

/// What the layers in the world read (cpp/render/world2d, whose kinds these are): engine.world2d lays them down as light,
/// behind all that is flat; engine.lens2d blurs a kept picture, and engine.lens2d.drawn one of those that the frame's
/// engine.layers2d draws; engine.over2d lays the overlay on the world's picture.
inline constexpr char kWorld2d[] = "engine.world2d", kLens2d[] = "engine.lens2d", kLens2dDrawn[] = "engine.lens2d.drawn", kOver2d[] = "engine.over2d";
/// All that lies in one plane, a picture on the frame's pixels, from engine.cards2d's drawings of what lies there.
/// And as the lens blurs it. What lays such pictures among the layers does what engine.world2d does besides, and is a kind of
/// its own, so that a scene without planes has nothing to compile for them.
inline constexpr char kPlanes2d[] = "engine.planes2d", kLens2dPlane[] = "engine.lens2d.plane", kWorld2dPlanes[] = "engine.world2d.planes";
struct WorldInputs {
  ir::Hash hash;               // of all the layers: where they lie, and how they are laid down
  std::vector<Params> layers;  // the parts of kept pictures that are read as they are (engine.layer2d)
  struct Copy {
    Params params;
    std::vector<Params> layers;  // what it is made from,
    bool drawn = false;          // or it is a picture drawn for the frame
  };
  std::vector<Copy> copies;
  std::optional<Params> drawn;  // of the engine.layers2d that draws those that change; and what they read
  std::vector<Params> drawn_layers;
  std::vector<ShaderPaint> drawn_paints;
  bool drawn_views = false;     // whether any of them shows a view
  struct Plane {
    Params params;  // of its engine.planes2d, and of the lens's
    bool blurred = false;
  };
  std::vector<Plane> planes;    // each made of `cards`, the engine.cards2d of all of them
  std::optional<Params> cards;
};

/// An engine.soft2d, and how many of those before it in their list it reads, from the first on.
struct BlurredNode {
  Params params;
  std::uint32_t reads = 0;
};
/// Those nodes in a graph, which has each once however often this is asked.
std::vector<Input> blurred_nodes(GraphBuilder& b, std::span<const BlurredNode> soft);

/// Today's graph of a description, with the roots asked for. What the package's shaders do to the frame comes after the
/// composite, in the description's order, and the picture is the last one's. `layered`: by overlay step; none: no kept
/// layer is read. `pictures`: the engine.layer2d nodes of the pictures of cards that the 3D view reads, or the two of
/// engine.shutter (card_steps where each step has its own), and `drawn` the parameters of the engine.cards2d that draws the rest of
/// them, which comes after. `world`: of a description with layers in the world, on planes or not, which is refused without; its frame has nothing
/// else in 3D, and one overlay for the whole shutter. Such a frame has no engine.composite: engine.world2d takes the background's
/// place, and engine.over2d the composite's, where the overlay draws anything. Without `passes` every shader runs once,
/// which changes no hash. `soft`: the engine.soft2d nodes that draw the frame's blurred pictures, which every overlay step
/// then reads (coverage2d/drawn_soft.h); they are in no hash either. `finish`: for a description that has one or may pass white.
BuildResult build_today(const scene::FrameDescription& d, const RegistrySnapshot& registry, const TodayRoots& roots = {},
                        std::span<const LayeredStep> layered = {}, std::span<const Params> pictures = {},
                        std::span<const Params> drawn = {}, const PassesOf& passes = {}, const WorldInputs* world = nullptr, const FinishBy& finish = {},
                        std::span<const BlurredNode> soft = {});

}  // namespace palladion::graph
