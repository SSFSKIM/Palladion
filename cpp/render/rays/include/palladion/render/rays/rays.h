// The scene for rays: what throws a shadow in a frame, as nodes of its graph that give one structure to ask rays of, or
// two (Scenes).
//
//   const auto casters = rays::Casters::of(*description, shutter_steps);       // null: nothing throws a shadow
//   if (casters) inputs = {{Input::of(rays::add_scene(builder, *casters))}};   // a port of Data, Records
//
// A kernel's implementation reads the port in form kSceneForm, by one use, a Read at kStageCompute. That use alone also
// covers the structures the scene names (graph::Form::names_inputs), and PassEncoder::handle gives what the kernel
// takes. A frame that adds no scene has none of this in its graph.
//
// Which. Every scene-referred draw that casts (scene::Draw3::casts_shadows), a translucent one too. Ink never does. A
// translucent hit's instance and its geometry added up (Slang: InstanceID, GeometryIndex) are the draw's index in
// scene::Scene3::draws, so whatever the kernel needs of the draw, its alpha first (material.base_color[3]), it reads from
// its own stream by that index: no value of a draw's look is in a structure or in a key here. A translucent draw's
// triangles are not opaque, and are each offered once a ray. So are those of an opaque one with holes (scene::has_holes),
// which here counts as translucent: what it takes, all or nothing, hangs on where the ray meets it (view3d/takes.h).
//
// Opaque meshes that lie under one transform through the whole shutter (what stands in the world as it was made, the parts
// of one moving thing) are one structure, or a ray would go down into each whose box it crosses: such an instance is the
// first of its draws, and a hit's geometry says which of them it met (Casters::Part::draw_of). When a thing leaves such a
// group or joins it, the group is built again, so none is without bounds: a large mesh stays alone, and many are cut into
// groups of about kTogether by what the meshes are, so that the cuts stay where they are as things come and go. No hit
// changes with the grouping: a mesh is met through the same corners and the same transform. Small formula surfaces that one
// node evaluates (exprnodes/groups.h) are together too, and built together as they are evaluated: the opaque ones, and of
// those that are translucent such as follow one another in the draws, for whose hits the sum above holds. What a lamp stands in
// (scene::Lamp::stands_in) is with no other.
//
// Copies (scene::Copied) are ordinarily instances too, one for each row of their table at each step of theirs, made on the GPU from what
// engine.rows works out: a row that shows another thing there is one that no ray meets. All of a draw's have its index. A mesh
// that has several forms (scene::Shape::forms) is a structure for each, and each copy's instance is of its form's.
//
// For a field of small, planted copies (shapes/field.h), kFieldLayout keeps each row's matrix and the mesh's indices repeated
// with their vertices numbered from the start of the field. kFieldRays takes every form's points through those matrices into
// the Copies' space, building one structure there at rest and refitting one per moment from it; only the movement of that space
// is left to the instance. A primitive is row * mesh triangles + triangle, even for a field with hidden rows.
//
// Both sides of every triangle are hit. In-world cards are not here: a card's shape is a curve's coverage, which only a
// kernel that draws it knows.
//
// When. The shutter has kMoments moments, and a ray belongs to one: its mask is 1 << moment. Moment m shows the scene
// as the frame's step moment_step(m, steps) does; or, of a frame described at two steps, where the two tell that things
// are at the moment's own middle (`Choice::between`, scene/moments.h), but for what changes its shape, whose shapes there
// are two of. What stands still in the shutter is there once, for every ray; what moves is there once for each place it
// takes. Without blur a ray may use any mask but 0.
//
// Nodes, all of data and all Shared, so that a frame or a worker reads what another built:
//   kMeshRays     a mesh's structure, by the mesh's hash: compacted where it is published and large enough. The first
//                 time its compacted size isn't known, so it is stored as built, and the store is told what it would
//                 take (graph::Verdict::smaller). Or that of several, by all of theirs: as built,
//                 since which meshes stand together can change as things come and go.
//   kSurfaceRays  a formula surface's structures or those of several, one for each step that a moment shows, from their
//                 places in the product of the node that evaluates them. Small ones that have to be structures of their own
//                 are still one node: the device builds many at once in the time of one.
//   kSheetRays    a flat grid's structure of so many points, from which a large formula surface's are refitted in every
//                 frame: about a tenth of what a build takes, and the same whatever frame was drawn before. Or, for those
//                 that are cut by the picture, that of so many patches (Sheet::room) laid out along the curve that their list
//                 follows. Never refitted from a frame's own, so it is as good at the end of a flight as at its beginning.
//   kPosedRays    what kSurfaceRays is, of meshes whose points are data over time (engine.shapes): built from the posed points
//                 and the mesh's own indices as they lie. Those that rest (shapes::rests) are refitted, in about a tenth of what
//                 a build takes, from
//   kRestRays     their structures at rest, each distinct one once, built and kept: of no frame, so that what is refitted from
//                 them is the same whichever was drawn before.
//   kSceneRays    the structure over both, by where each caster is, so a camera, a lamp or a colour builds nothing.
// Every implementation needs the device's rays (gpu::RayFacts): a preset without them is refused by that name.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/shapes/groups.h"
#include "palladion/render/view3d/mesh.h"
#include "palladion/scene/description.h"
#include "palladion/scene/moments.h"

namespace palladion::render::rays {

inline constexpr char kMeshRays[] = "engine.mesh_rays";
inline constexpr char kSurfaceRays[] = "engine.surface_rays";
inline constexpr char kSheetRays[] = "engine.sheet_rays";
inline constexpr char kPosedRays[] = "engine.posed_rays";
inline constexpr char kRestRays[] = "engine.rest_rays";
inline constexpr char kFieldLayout[] = "engine.field_layout";
inline constexpr char kFieldForm[] = "rays.field.v1";  // matrices, optional row numbers and visibility masks, indices (Field)
inline constexpr char kFieldRays[] = "engine.field_rays";
inline constexpr char kSceneRays[] = "engine.scene_rays";
inline constexpr char kPartForm[] = "rays.parts.v1";    // bottom-level structures, one after another
inline constexpr char kSceneForm[] = "rays.scene.v1";   // a top-level structure

inline constexpr std::uint32_t kMoments = 8;
/// The step, of `steps` in the shutter, that shows moment `m`: the one its middle falls in. Where only `moments` of them
/// are told apart (1, 2, 4 or all), that of the middle of the moments it is one with.
constexpr std::uint32_t moment_step(std::uint32_t m, std::uint32_t steps, std::uint32_t moments = kMoments) {
  return (2 * (m * moments / kMoments) + 1) * steps / (2 * moments);
}
/// The steps that moments show, ascending, each once.
std::vector<std::uint32_t> moment_steps(std::uint32_t steps, std::uint32_t moments = kMoments);

/// Where a draw is at every moment, as `Choice::between` has it.
class Places {
 public:
  /// `middle`: the draw is of a scene that has its Scene3::middle.
  Places(const scene::Draw3&, bool middle, std::uint32_t moments = kMoments);
  /// Moments of one number show the same place.
  std::uint32_t number(std::uint32_t moment) const;
  scene::Pose at(std::uint32_t moment) const;

 private:
  const scene::Draw3& draw_;
  std::uint32_t moments_;
  std::optional<scene::Between> way_;
};

/// One instance as the frame's stream holds it, for scene.slang's csPlace.
struct Placed {
  float transform[12];  // object to world: three rows of four
  std::uint32_t index;  // the draw's, and the moments' mask in the upper 8 bits
  std::uint32_t what;   // its structure's place in Casters::structures, and gpu::instanceFlags in the upper 8 bits
};
static_assert(sizeof(Placed) == 56);

/// The copies of one draw at one of their steps, as the same stream holds them after those, for csCopies.
struct CopiesOf {
  float space[12], below[12];     // from where the rows' matrices lead to the scene; from the mesh to where they begin
  std::uint32_t matrices, which;  // words in the product of engine.rows, of that step (rows::Layout)
  std::uint32_t rows, child;
  std::uint32_t first;            // its first instance, which others may have with it: of a row, at most one of them shows
  std::uint32_t index, what;      // Placed's
  std::uint32_t work;             // of Casters::works
  std::uint32_t forms;            // of a mesh with several forms, where in the frame's table (shapes/form.h) its rows' begin
  std::uint32_t apart;            // the structures from one form's to the next one's; 0: it has one
  std::uint32_t coarser;          // where its words may say that a copy is coarser than its mesh, the structure of the first such one; else 0
  // Of a frame of two moments (Choice::between), those are of the nearer step, and these of the other one; with how much of the way
  // from the first to the last has gone by, under 0 before that and over 1 after it. A row that both show is there as scene::Between
  // has it, and one that the nearer one alone shows stays (view3d/between.slang).
  std::uint32_t alone;            // 1: nothing of it is in between
  std::uint32_t other, other_which;
  float gone;
  std::uint32_t pad;
  float other_space[12], other_below[12];
};
static_assert(sizeof(CopiesOf) == 256);

/// A formula surface's points in the product that has them.
struct Sheet {
  std::uint32_t u = 0, v = 0;
  std::uint32_t patches = 0, edges = 0;  // of one that is cut by the picture (scene::Patches)
  std::uint64_t offset = 0;  // the bytes before its streams, which other surfaces share the product with
  std::uint32_t folds = 0;   // exprnodes::StreamsLayout's
  /// For how many patches its structure is made: past how many there are by a quarter at most, as few sizes as serve a flight.
  /// The patches that a frame has not lie in one point.
  std::uint32_t room() const {
    const std::uint32_t step = std::max(4u, std::bit_floor(patches) / 4);
    return (patches + step - 1) / step * step;
  }
};

/// A mesh whose points are data over time, likewise.
struct Posed {
  shapes::PosedLayout layout;
  std::uint64_t offset = 0;
  ir::Hash faces{};  // of its triangles (shapes/faces.h)
  std::uint32_t corners = 0;  // three times how many there are
  std::uint32_t forms = 1;    // each of `layout`, one after another
};

/// One joined draw, at rest and posed. Its layout holds the matrix from the thing's space to the field's
/// (including the draw's own transform inside the copied group). A hidden row has zero axes.
struct Field {
  ir::Hash layout{}, hash{};  // what makes the layout, and what else the refits ask for
  ir::Hash mesh{};
  std::shared_ptr<const eval::RowWork> rows;
  float below[12]{};
  std::uint32_t count = 0, child = 0, vertices = 0, triangles = 0, forms = 0;  // forms: first word, if any
  bool rigid = false;
  Posed posed;
  // The matrices are followed by the original row numbers for a selection, then visibility masks for several steps.
  std::uint32_t row_steps = 1, table_rows = 0;
  ir::Hash selected{};
  std::uint32_t steps() const { return std::max(row_steps, posed.layout.steps); }
  bool changes() const { return !rigid || row_steps > 1; }
  std::uint32_t row_numbers() const { return table_rows == count ? 0u : 12u * count; }
  std::uint32_t masks() const { return (row_numbers() ? 13u : 12u) * count; }
  std::uint64_t indices() const { return (masks() + (row_steps > 1 ? count : 0u)) * 4ull; }
};

/// What casts in a frame, from its description alone.
struct Casters {
  struct Part {  // a bottom-level structure, or one for each step
    std::uint32_t draw = 0;       // the first caster that it is the shape of
    std::vector<std::uint32_t> more{};  // the others that are in the structure with that one, in order
    ir::Hash meshes{};            // the one's hash, or that of all of theirs; or of `sheets` or `posed`
    std::vector<Sheet> sheets{};  // of formula surfaces, one each
    std::vector<Posed> posed{};   // of meshes whose points are data over time
    std::vector<ir::Hash> rests{};  // of `posed`, their shapes at rest by name (shapes::RestNames), where each has one
    std::uint32_t evaluated = 0;  // which of graph::formula_surfaces has either
    bool mesh = true;             // else one of those two, by which list is not empty
    bool opaque = true;
    std::shared_ptr<const Field> field{};
    std::uint8_t rung = 0;        // of a mesh: all of it, or which of its coarser lists (shapes/coarser.h), from 1 on
    std::uint32_t structures = 1;  // of a mesh with several forms, form after form
    std::uint32_t node = 0, before = 0;  // which of `nodes` builds them, and how many of others lie in its product first
    std::uint32_t draw_of(std::uint32_t geometry) const { return geometry ? more.at(geometry - 1) : draw; }
  };
  struct Structure {
    std::uint32_t part = 0, ordinal = 0;
  };
  /// What the structures of a node of posed meshes are refitted from: one for each distinct part.
  struct Rest {
    std::vector<std::vector<Posed>> sets{};  // of each its meshes, the points of each from the start of `offset`'s of `points`
    std::vector<ir::Hash> points{};          // the shapes at rest, each once
    std::vector<std::uint32_t> of{};         // by part of the node, which of `sets`
    ir::Hash hash{};                         // of the first two
  };
  struct Node {
    std::vector<std::uint32_t> parts{};
    std::uint32_t structures = 0;
    ir::Hash hash{};  // the part's, or of all of theirs
    Rest rest{};      // of no sets where each frame builds them
  };
  std::uint32_t moments = kMoments;  // of the shutter, that are told apart
  std::vector<Part> parts;
  std::vector<Node> nodes;
  std::vector<Structure> structures;
  std::vector<Placed> placed;
  std::vector<CopiesOf> copies;  // their instances come after `placed`
  bool formed = false;           // whether some have several forms: the scene's node reads the frame's table of them
  std::vector<std::shared_ptr<const eval::RowWork>> works;  // of the copies: each a node's product (engine.rows)
  std::uint32_t instances = 0;   // of all
  /// By draw, the one after it in the structure that a hit's instance names by its first: none is ~0. So a hit of geometry g
  /// is of the g'th after that.
  std::vector<std::uint32_t> next;
  ir::Hash key;  // of what is above, but for the parts' own hashes
  std::shared_ptr<const scene::FrameDescription> description;
  /// Which of the draws that cast: one that casts no shadow keeps no light out, a lamp's, the sky's or what a room throws
  /// back. Where `only` is not empty, those with a byte that is not 0 there. The structures of single meshes are the same nodes for all.
  enum class Kind : std::uint8_t { Both, Opaque, Translucent };
  struct Choice {
    bool between = false;
    bool seen = false;  // in place of both: all that a view shows of surfaces, whatever it is in light's way of, and what isn't lit too
    Kind kind = Kind::Both;
    std::span<const std::uint8_t> only{};
    std::function<std::size_t(const ir::Hash&)> bytes{};  // of a mesh's content; without it none counts as large
  };
  /// Whether a thing can be in a ray's way at all. What takes less than kFaint of the light is in none: nobody sees that it
  /// takes any, and one such pane in a room has every ray there ask twice, by kernels that are slower for all.
  static constexpr float kFaint = 1 / 64.f;
  static bool blocks(const scene::Draw3&);
  /// Null where there are none. `steps`: those that the frame is described at.
  static std::shared_ptr<const Casters> of(std::shared_ptr<const scene::FrameDescription>, std::uint32_t steps,
                                           std::uint32_t moments, const Choice&);
  static std::shared_ptr<const Casters> of(std::shared_ptr<const scene::FrameDescription> d, std::uint32_t steps, std::uint32_t moments = kMoments) {
    return of(std::move(d), steps, moments, Choice{});
  }
};

/// About as much of meshes' content as one group holds: some million triangles, which an L4 builds in 3 to 4 ms.
/// Smaller groups cost rays: at 16 MiB the classroom's shadows took 7 % longer, at 4 a third (examples/, 1080p).
inline constexpr std::size_t kTogether = 32u << 20;

/// From how many cells on a formula surface is refitted from a flat grid of its own. A smaller one builds as fast.
inline constexpr std::uint32_t kSheetFrom = 4096;

graph::NodeRef add_layout(graph::GraphBuilder&, const Field&);
/// Adds the scene's node, and those it reads, to a graph over `casters`' frame.
graph::NodeRef add_scene(graph::GraphBuilder&, const Casters& casters);

/// A frame's casters as two scenes, either null where it holds nothing. The opaque ones are crossed by the device alone; a
/// kernel has to look at every translucent triangle itself, and where the two lie in one structure at those before a wall
/// too, for rays that the wall ends. So ask the opaque first, and the translucent only for what it lets by.
struct Scenes {
  std::shared_ptr<const Casters> opaque, translucent;
  static Scenes of(const std::shared_ptr<const scene::FrameDescription>&, std::uint32_t steps, Casters::Choice = {});
  std::vector<std::shared_ptr<const Casters>> all() const;  // those there are, in that order
};

/// The frame's data for the nodes (regions::Producers::rays): every scene's casters, and their meshes, resident.
struct FrameData final {
  struct Mesh : view3d::PackedMesh {
    std::uint32_t place = 0;  // in `residents`
    std::uint32_t first = 0;  // of its indices, where a coarser list of them begins
  };
  /// `mesh` gives a mesh draw's by the draw's index (view3d::FrameData::mesh).
  FrameData(std::vector<std::shared_ptr<const Casters>>, std::shared_ptr<const loop::ResidentSet> residents,
            const std::function<Mesh(std::uint32_t draw)>& mesh);
  const std::vector<std::shared_ptr<const Casters>> scenes;
  const std::shared_ptr<const loop::ResidentSet> residents;
  const Field& field(const ir::Hash&) const;
  const Casters& casters(const ir::Hash& key) const;    // of a scene (Casters::key); throws for any other
  std::span<const Mesh> meshes(const ir::Hash&) const;  // of a node (Casters::Node::hash); throws for any other
  std::span<const std::vector<Sheet>> sheets(const ir::Hash&) const;  // the same of formula surfaces, by part
  std::span<const std::vector<Posed>> posed(const ir::Hash&) const;   // and of meshes whose points are data over time
  const Casters::Rest& rest(const ir::Hash&) const;                    // what those are refitted from, by their node's hash or its own
  std::uint32_t faces(const ir::Hash&) const;                         // the place in `residents` of such a mesh's
  /// What the translucent casters of all scenes lie within, at every moment, and a little more; without end where one of
  /// them is a formula surface or has its points from data over time, whose reach the CPU does not know. Where there are none, it holds nothing.
  const regions::Box& translucent_box() const { return translucent_; }
  /// And what the casters lie within that are not in one place and shape at every moment; without end where some are copies.
  const regions::Box& moving_box() const { return moving_; }

 private:
  std::map<ir::Hash, const Field*> fields_;
  std::map<ir::Hash, std::vector<Mesh>> meshes_;
  std::map<ir::Hash, std::vector<std::vector<Sheet>>> sheets_;
  std::map<ir::Hash, std::vector<std::vector<Posed>>> posed_;
  std::map<ir::Hash, const Casters::Rest*> rests_;  // in `scenes`
  std::map<ir::Hash, std::uint32_t> faces_;
  regions::Box translucent_, moving_;
};

/// The kinds, their forms and their implementations. A formula surface's structures are refitted from kSheetRays', or where
/// there is none the first is built and the others from that (kRefitted, the first of its group), or each is built
/// (kRebuilt); rays meet the same in all of them.
inline constexpr char kRefitted[] = "surface_rays.refitted";
inline constexpr char kRebuilt[] = "surface_rays.rebuilt";
void register_rays(graph::Registry&);

/// The smallest structure worth compacting, before it is.
inline constexpr std::uint64_t kCompactFrom = 64 * 1024;

}  // namespace palladion::render::rays
