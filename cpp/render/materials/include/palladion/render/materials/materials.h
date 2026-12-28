// view3d::kMaterials and kWideMaterials (view3d/lit.h): what the shaders a package brings make of the surfaces that wear one
// (package.fbs Surface.shader; palladion.shader's ISurfaceMaterial), before the view is lit from them.
//
// One pass goes through the view's surfaces, eight by eight pixels at a time, and says where each shader shows: such a tile
// whole where it shows one, and what is left on a list for each shader, in runs of 64 (shaders/view3d/find_materials.slang).
// Another runs each shader over its runs, whichever draws they are of, 64 threads a run, so that a thread seldom has nothing
// to do and a kernel holds one author's code alone, which finds its points itself (shaders/view3d/found_points.slang). The
// lighting reads their records. In a frame with painted surfaces (IPaintedSurface) both are kLitMaterials' and
// kWideLitMaterials', whose first pass writes down those surfaces' points, since others read them, and what light arrives
// there, from the lamps' shares and the light from all round (shaders/view3d/painted_points.slang). All a shader is handed and hands on is in shaders/graph/palladion/graph/material_points.slang.
//
// Copies (view3d/copies.h) have a look for each place, made on the GPU from their draw's and the row's numbers before the first
// pass (shaders/view3d/copied_materials.slang), so that a kernel sees no difference.
//
// For Vulkan alone, as engine.surfaces is.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"
#include "palladion/render/package/node.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::materials {

/// One flat parallelogram in its mesh's coordinates: a corner and the two vectors
/// along its sides, in the same order as its CrowdTile. The two UV maps are affine.
struct TileShape {
  std::array<scene::Vec3, 3> place{};
  std::array<std::array<scene::Vec2, 3>, 2> uv{};
};
inline constexpr char kTiles[] = "engine.materials.tiles", kAnswersForm[] = "tile_answers.v1";
/// A frame's flat painted copies at the middle of its shutter. Input crowd_tiles.v1
/// (view3d/crowd_tiles.h), rows in rows::works_of order and the textures made for
/// the frame's surface shaders. One uint4 Answer::packed per texel, in CrowdTile::first
/// order, including opacity. Only affine UVs, no per-vertex colours or values.
graph::NodeRef add_tiles(graph::GraphBuilder&, const scene::FrameDescription&, graph::NodeRef tiles,
                         std::span<const graph::Input> rows, std::span<const graph::Input> made,
                         const graph::TodayRoots::Placed&, std::uint32_t texel_room);

/// The most shaders that the surfaces of one frame wear.
inline constexpr std::uint32_t kMostCodes = 64;

/// How the pixels of a view are asked again whose shaders draw an edge (shaders/view3d/bends.slang): a group each of the kinds for which
/// asks(). Every place asked costs what the author's code does.
///   Every: each pixel at a second place as well, for lines thinner than it, and one where the answers part at 16. Stills take it.
///   Film: every other pixel at a second place, and one where they part at 16. Of marks that say where their light is asked (ILitAtPlace),
///         and of a shader that says of itself that it is dear, none, and 8; and the dearest, an open sea, once. What a preset has that
///         says nothing.
///   Quick: only where neighbours part, and at 8, the dearest once. For looks at a film while working.
enum class Often : std::uint8_t { Every, Film, Quick };
std::string group_of(Often);
bool asks(std::string_view kind);

/// The implementations of the two kinds, with the package's shaders of that point, and of the lit views that read them
/// (view3d::register_material_lit, and what `cards` is there). Nothing where the package has none, or the registry has no lit view.
void add_materials(graph::Registry& r, std::shared_ptr<const package::Package> package, bool cards = false);

/// The skins of bodies in which the shaders of a frame's cut faces ask how deep a place lies (scene::Draw3::skin), each once, and what
/// asks for them on the device: with the meshes, in view3d::FrameData's `also`.
std::vector<ir::Hash> skins_of(const scene::FrameDescription&);
loop::ResidentRequest skins_request(std::vector<ir::Hash> skins, const view3d::ResourceFn& resources);

/// The prepared state of one frame whose surfaces wear shaders (regions::Producers::materials).
class FrameData {
 public:
  struct Call {
    const package::FrameData::Call* of;  // in `shaders`
    std::uint32_t code;                  // which of codes()
    std::uint32_t values;                // where its values begin, in words from the first call's
  };
  struct Look {
    std::uint32_t draw, call;
  };
  /// copied_materials.slang's, of a look that copies wear: its Fields, counted from the first Wear; the words of its call's
  /// values and handles; and 1 where they have looks of their own, with 2 where what they wear is a Matter.
  struct Wear {
    std::uint32_t first = 0, count = 0, words = 0, own = 0;
  };
  struct Field {
    std::uint32_t word = 0, how = 0;
    float low = 0, high = 0;
  };
  struct Made {
    std::uint32_t at;     // a handle's place, in words from the first call's values
    std::uint32_t input;  // of the node's textures
  };
  /// `skins_at`: how many contents of the view's `also` come before skins_request's. Throws std::invalid_argument for more shaders
  /// than kMostCodes.
  FrameData(std::shared_ptr<const view3d::FrameData> view, std::shared_ptr<const package::FrameData> shaders, std::size_t skins_at = 0, std::vector<TileShape> tiles = {});
  const std::vector<TileShape>& tiles() const { return tiles_; }  // by scene draw

  const std::vector<std::uint32_t>& codes() const { return codes_; }  // places in the frame's package
  const std::vector<Call>& calls() const { return calls_; }           // scene::material_calls, in order
  const std::vector<Look>& looks() const { return looks_; }           // a surface each
  const std::vector<Made>& made() const { return made_; }
  const std::vector<std::optional<std::uint32_t>>& skins() const { return skins_; }  // of looks(): the skin's place in the view's residents()
  bool deep() const { return deep_; }                                               // there is one
  std::uint32_t made_inputs() const { return inputs_; }  // the textures those are of
  std::uint32_t value_words() const { return value_words_; }
  const std::vector<Wear>& wears() const { return wears_; }    // of looks(); nothing for one that is drawn once
  const std::vector<Field>& fields() const { return fields_; }
  bool copied() const { return copied_; }                      // some of looks() is copied
  std::uint32_t own_words() const { return own_words_; }       // the most that copies with numbers of their own have of values
  bool painted() const { return painted_; }  // one of them is told how much light arrives
  const view3d::FrameData& view() const { return *view_; }
  const package::FrameData& shaders() const { return *shaders_; }

 private:
  std::shared_ptr<const view3d::FrameData> view_;
  std::shared_ptr<const package::FrameData> shaders_;
  std::vector<std::uint32_t> codes_;
  std::vector<TileShape> tiles_;
  std::vector<Call> calls_;
  std::vector<Look> looks_;
  std::vector<std::optional<std::uint32_t>> skins_;
  bool deep_ = false;
  std::vector<Made> made_;
  std::uint32_t inputs_ = 0;
  std::uint32_t value_words_ = 0;
  bool painted_ = false, copied_ = false;
  std::vector<Wear> wears_;
  std::vector<Field> fields_;
  std::uint32_t own_words_ = 0;
};

/// material_points.slang's MaterialLook.
struct Look {
  float own[3][4]{};  // its last column the surface's own colour
  std::uint32_t values = 0, code = 0, lamps = ~0u;  // the places of the lamps that a painted one names, in the frame's, eight bits each; of a
                                                    // Matter's face its metal and its roughness, sixteen each
  std::uint32_t cut = 0;                            // kCut, kInsideGiven, kInsideLit; and of a painted one from bit 8 on the lamps' shares that it needn't have
};
static_assert(sizeof(Look) == 64);
/// What the corners of a draw's mesh hold (shaders/view3d/corner_values.slang), as its shader is told of them.
view3d::abi::ImageHead corners_of(const FrameData&, std::uint32_t draw);
/// A call's values at a moment of the shutter and its handles, as many words as FrameData::Call says; 0 for one of a texture that a shader makes.
void put_values(const FrameData&, const FrameData::Call&, std::size_t step, std::byte* to);

}  // namespace palladion::render::materials
