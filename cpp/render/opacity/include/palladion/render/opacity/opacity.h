// How much covers what rays go through: a surface whose package's shader gives an opacity (palladion.shader's withOpacity) lets that share
// of the light by which it leaves, and what the share is at a place only the author's code says, in the kernel round it. What
// follows rays asks here, without a word of the authors' code in its own kernels: they write a place wherever a ray goes through such a surface
// (shaders/common/palladion/opacity_asks.slang, askOpacity), and the kernels that `answers` runs, one for each shader and with nothing of
// it but its opacity, add what each place takes to its ray's word, as the logarithm that shaders/common/palladion/taken.slang keeps it by.
//
// A node that asks has kSlots slots for it, one after another, and three input ports. Its passes, in this order:
//
//   begin(...)    one to three passes: the lists' head and what the kernels read of the frame go to Work, the lists empty
//   its own       that follow the rays, as many as it likes: ReadWrite of Work, whose address is the OpacityAsks* of the slang file.
//                   const uint asked = asksOpacity(asks, draw);   // the hit's draw, as Takes finds it
//                   if (asked != 0u) askOpacity(asks, asked, { word, triangle, corner, InstanceIndex + first, 0u, wide, way, moment });
//                 0: a surface that says no opacity, which its look's alpha speaks for. The kernels have multiplied a surface's own opacity
//                 in where it isn't 0 (`says`), so there view3d::Takes has to give none, or it counts twice. What an image or a cutter
//                 takes away of a draw is no place of it, and neither is a back that isn't drawn: who asks looks at that first, as at any
//                 other draw's.
//   groups()      how much there is on the lists; and they are empty again
//   answers(...)  the authors' kernels. After it `min(word, kTakesAll)` is what the ray's places take together, and lets() of it what gets
//                 through; what the asker adds to a word itself (let_by.slang's) stands beside it, in any order.
//   report()      copies to Reported what the lists were asked to hold, for `judge`
//
// The words are the asker's, in a slot of its own that it clears; a place names its word by its number there. Its own passes, `groups` and
// `answers` may come again and again in waves: a list then has to hold what one wave asks. The result has the same bits whatever the order in which
// a card fills the lists, and with any cut of the waves.
//
// Room: each shader's list has `Room::entries`. What passes it is lost, and `judge` says so, for the asker's capacity `list`: it takes
// `entries` from that (SizeContext::learned) and hands it on in every call.
//
// What a shader is told there (MaterialPoint) is what a view tells it of the same place, but for what follows from who sees it: `toEye` is back
// along the ray, `front` and the normals are by it, and what a pixel covers is the ray's width at the place; `frame` is the view's, so that
// a line whose width is a share of the picture is as wide in the shadow. A painted surface's is asked as if no light arrived: the light in
// its shadow can't hang on that light, and an author whose opacity does is told (cpp/shaderc). A surface's own opacity multiplies the shader's.
// Copies have the numbers, the colour and the opacity of their rows; a cut face the place in its body.
//
// The kernels are compiled as a package is built, for the shaders alone whose code can give an opacity (eval::kLetsThrough,
// package::Shader::opacity). Both backends.
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/graph/graph.h"
#include "palladion/render/package/package.h"
#include "palladion/render/rays/rays.h"
#include "palladion/scene/description.h"

namespace palladion::render::opacity {

/// Whether a frame has a surface that this can be needed for: a see-through one that wears a package's shader.
bool worn(const scene::Scene3&);
/// Whether the kernels say a draw's opacity, so that who follows rays has to ask and not to go by the look's.
bool says(const scene::Draw3&, const package::Package&);

/// What the node that asks takes in, a port each: graph::formula_surfaces' products, those of the tables that the frame's
/// copies are of (rows::copies_works_of's order), and the textures that shaders make for the shaders that are asked.
struct Inputs {
  std::vector<graph::Input> surfaces, rows, textures;
};
Inputs add_inputs(graph::GraphBuilder&, const scene::FrameDescription&);

class Asked {
 public:
  enum Slot : std::uint32_t { Initial, Work, Tables, Groups, Reported, kSlots };
  struct Ports {
    std::uint32_t surfaces, rows, textures;
  };
  /// Whose rays they are: the casters of the structures that they are asked of, in the order in which their instances are counted
  /// on (first_instance), at least one; and how many entries each shader's list has.
  struct Room {
    std::span<const rays::Casters* const> scenes;
    std::uint64_t entries = 0;
  };
  static constexpr std::uint32_t kFirstEntries = 1u << 16;  // where nothing is learned
  /// What is added to InstanceIndex for a hit in the `scene`-th.
  static std::uint32_t first_instance(std::span<const rays::Casters* const> scenes, std::size_t scene);

  /// The kernels' modules and pipelines go behind `x`'s; `first`: the slot of the node's that Initial is.
  Asked(std::shared_ptr<const package::Package>, graph::Executable& x, gpu::DeviceClass, std::uint32_t first, Ports);

  static std::vector<graph::SlotTemplate> slots();
  /// The slots' bytes and what `answers` costs, behind what `s` has; or in `s.error` why the frame can't be asked about.
  void sizes(const graph::SizeContext&, Room, graph::Sizes& s) const;
  /// `step`: of the shutter, whose camera MaterialPoint::frame goes by.
  void put(const graph::CpuContext&, Room, std::uint32_t step) const;

  std::vector<graph::PassTemplate> begin(const graph::NodeShape&) const;
  graph::PassTemplate groups() const;
  graph::PassTemplate answers(const graph::NodeShape&, graph::SlotRef words) const;
  graph::PassTemplate report() const;
  void record_begin(graph::RecordContext&, Room, std::uint32_t which) const;  // which of `begin`'s
  void record_groups(graph::RecordContext&, Room) const;
  /// `at`: where in the slot of its words the first lies, in bytes.
  void record_answers(graph::RecordContext&, Room, std::uint64_t at) const;
  void record_report(graph::RecordContext&) const;
  /// Of Reported's words, for the asker's own judge: whether the lists had room, and what they needed, of its capacity `list`.
  static void judge(graph::Judgement&, std::uint32_t list, std::span<const std::byte> reported);
  /// A shader that takes more than the device gives a dispatch is refused in words of use to its author.
  bool fits(const graph::FitContext&, Room) const;

 private:
  std::vector<graph::UseTemplate> reads(const graph::NodeShape&) const;  // of all three ports
  /// The row of its table that a pass of this has written: where in it the sources' addresses begin, 0 where the recording is refused.
  std::uint64_t put_sources(graph::RecordContext&, const gpu::PassEncoder&, std::size_t first_use) const;

  std::shared_ptr<const package::Package> package_;
  gpu::DeviceClass cls_;
  std::uint32_t first_, handles_ = 0, rows_ = 0, groups_ = 0;
  Ports ports_;
  std::vector<std::int64_t> pipeline_;  // by the shader's place in the package, or -1
};

}  // namespace palladion::render::opacity
