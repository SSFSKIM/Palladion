// What gives off light in a frame, cut into pieces and summed up in the cells of a tree, with what each cell sends by direction: the
// product that every place of the picture is lit from (kKind). scene::Glow says which draws shine and what cells their bodies
// have; everything else is made on the GPU in the frame, so a body that bends or changes its light costs no more to describe
// than one that keeps still.
//
//   const auto shining = glow::Shining::of(description, meshes);          // null: nothing here lights anything
//   const NodeRef cells = glow::add(builder, *shining);                   // Data, Records, form kForm
//
// It is of the scene and not of a view: no camera, no size of a picture and no exposure is in its key, so a camera that moves
// round a still thing makes it once. It is of one moment, the shutter's middle: what light a body throws in a shutter is that
// of where it is halfway. Places are counted from an anchor near the scene's origin that stays while the camera moves (Shining::anchor),
// light is radiance in the engine's primaries.
//
// Layout says where the parts lie in the product; abi.h has the records and shaders/glow the kernels.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/cells/cells.h"
#include "palladion/render/glow/abi.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/view3d/takes.h"
#include "palladion/scene/description.h"

namespace palladion::render::materials {
class FrameData;
}
namespace palladion::render::package {
class Package;
}
namespace palladion::render::glow {

inline constexpr char kKind[] = "engine.glow", kWornKind[] = "engine.glow_worn", kForm[] = "glow.cells.v1", kImplementation[] = "glow", kGroup[] = "glow";

/// A mesh as far as the choice of what there is room for needs it.
struct MeshSize {
  std::uint32_t triangles = 0;
  regions::Box bounds;
};
using MeshSizes = std::function<MeshSize(std::uint32_t draw)>;  // of a draw that is a mesh by its hash

/// Where the parts lie in the product, in bytes.
struct Layout {
  cells::Room room;
  cells::Kept tree;           // the Head first
  std::uint64_t cells = 0;    // abi::Cell by number
  std::uint64_t walk = 0;     // abi::Walk by number
  std::uint64_t pieces = 0;   // abi::Piece in the cells' order
  std::uint64_t running = 0;  // by direction, room.cells + 1 floats each: what the cells before one send that way, as one number
  std::uint64_t kept = 0;     // by cell and direction, kKept words: places in the cell's box, ten bits an axis; the upper two of the first two say how many there are
  std::uint64_t maps = 0;     // of a cell by its place, of a pair behind them all: kMapBytes each
  std::uint64_t owners = 0;   // by cell, two words: a cell's side in its body, and the mask of the rays that meet the body
  std::uint64_t bytes = 0;
};
inline constexpr std::uint32_t kMapAcross = kWays + 2;  // with a border as the octahedron folds
inline constexpr std::uint64_t kMapBytes = kMapAcross * kMapAcross * 14;
Layout layout_of(const cells::Room&);

/// A frame's glowing draws, as the node reads them.
struct Shining {
  struct Shine {
    std::uint32_t draw = 0, body = 0;
    std::uint32_t triangles = 0, rows = 1;  // of each copy, and how many copies there may be
    std::uint32_t first = 0;                // of all, its first triangle's number
    std::uint32_t every = 1;
    std::array<float, 12> own{}, below{};
    std::array<float, 3> light{};
    float part = 1;
    std::uint32_t flags = 0;  // shaders/glow/pieces.slang's
    std::int32_t image = -1;  // of the draw's maps
    std::int32_t surface = -1;                       // of `surfaces`: where its points are made for the frame
    std::uint64_t vertices = 0, indices = 0;         // in that product
    std::int32_t places = -1, looks = -1;            // of `works`
    std::int32_t fades = -1;                         // likewise
    std::uint64_t matrices = 0, which = 0, own_light = 0, own_fade = 0;  // words in those
    std::uint32_t child = 0;
    std::int32_t code = -1;  // of `codes`: whose light an author's shader says
  };
  /// Whom an author's shader says the light of comes first, by shader: its triangles, among them all.
  struct Code {
    ir::Hash program;  // ShaderCall::program
    std::uint32_t from = 0, to = 0;
  };
  /// How large the picture is where a thing stands, which a shader is told (MaterialPoint.frame).
  struct Eye {
    float at[3]{}, ahead[3]{};  // in the scene; the second of unit length
    float tall = 0;             // metres that the picture's height covers, one ahead or anywhere
    std::uint32_t perspective = 0;
  };
  std::vector<Shine> shines;
  std::vector<Code> codes;
  Eye eye;
  std::vector<abi::Body> bodies;
  std::uint32_t triangles = 0;
  std::uint32_t key_bits = 0;
  cells::Room room;
  view3d::Takes takes;
  std::uint32_t images = 0;
  std::vector<std::uint32_t> surfaces;                      // of graph::formula_surfaces
  std::vector<std::shared_ptr<const eval::RowWork>> works;  // each a product of engine.rows
  std::shared_ptr<const rays::Casters> casters;             // the bodies, by their masks, and what stands against them, by bit 0
  std::shared_ptr<const rays::Casters> seen;                // and all that is opaque, by the same masks, for a view: counted from the scene's origin. In no hash here
  scene::Vec3d anchor{};
  ir::Hash hash;  // of all but the products that it reads
  std::shared_ptr<const scene::FrameDescription> description;

  static std::shared_ptr<const Shining> of(std::shared_ptr<const scene::FrameDescription>, const MeshSizes&, const std::function<std::size_t(const ir::Hash&)>& bytes = {});
  /// The mask of a body's rays.
  static constexpr std::uint32_t mask_of(std::uint32_t rank) { return 2u << rank % kBodyBits; }
};

graph::NodeRef add(graph::GraphBuilder&, const Shining&);

/// What it gives the surfaces of a view (shaders/glow/light.slang), in form view3d::kGlowLightForm, for the port of a lit view that
/// takes the light from all round, after that: matte light alone, with its shadows, by rays to the cells. Of the view of shutter
/// step `step`. `cells`: add's; `scene`: that of Shining::seen (rays::add_scene), or none.
inline constexpr char kGlowLight[] = "engine.glow_light";
graph::NodeRef add_light(graph::GraphBuilder&, const Shining&, graph::NodeRef cells, std::optional<graph::NodeRef> scene, graph::NodeRef surfaces, std::uint32_t step);

/// The frame's data for the nodes (regions::Producers::glow). Both scenes for rays are to be among those of the frame's `rays`.
struct FrameData {
  std::shared_ptr<const Shining> shining;
  std::shared_ptr<const view3d::FrameData> view;
  std::shared_ptr<const materials::FrameData> materials{};  // where some of it wears an author's shader
};

void ensure_form(graph::Registry&);
void register_glow(graph::Registry&);
/// kWornKind: the same of a frame in which shaders of the package say what light things give (palladion.shader's emitting, lightOnly and
/// Matter.light), each asked at the pieces that its surfaces are cut into (shaders/graph piece_points.slang). Nothing where none of
/// them does, or register_glow was not called.
void add_worn(graph::Registry&, std::shared_ptr<const package::Package>);
void register_glow_light(graph::Registry&);  // after the lit views' kinds

}  // namespace palladion::render::glow
