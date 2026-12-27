// All the light of a frame's 3D, by paths followed to their end (shaders/view3d/traced.slang): slow and right, the engine's
// highest level. What lies over the 3D, the look and the outputs are any frame's, over a view in the form that they read.
//
// Three kinds, and engine.light_arrived below.
//   engine.light_sum   what the samples so far have found, for each quarter of a pixel: light and how much of the quarter shows
//                      some, what is shown as written, and by how much each place may be off. Its input of its own kind is the sum
//                      before it, whose places that are furthest off get its samples: about as many in all for every node, so that one takes
//                      an L4 60 to 120 ms. It is shared: a frame that was stopped goes on from the last sum there is, and one that is
//                      to be better from one that was good enough.
//   engine.light_sum.materials  the same where surfaces wear shaders of the package: paths are followed in waves, and between them
//                      the authors' code says what the surfaces are that they met (materials/asked.h). A path that meets more of them than there
//                      are waves goes on over their looks' plain colours.
//   engine.traced3d    the 3D view of a sum: engine.view3d's product, a quarter a sample. It says to who asked for the frame how
//                      good the sum is (State): whoever wants a picture as good as that asks for one sum after another, and nobody
//                      need know how many samples a scene takes (source/sums.h).
//
// A sample's numbers hang on the camera, the pixel and the sample: frames that show the same are the same picture, grain
// and all.
//
// It wants a frame described with all_light (scene::WorkerOptions): a sky gives all of its light, and there is no fill.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/package/node.h"
#include "palladion/render/rays/rays.h"
#include "palladion/scene/description.h"

namespace palladion::render::traced {

inline constexpr char kLightSum[] = "engine.light_sum", kLightSumMaterials[] = "engine.light_sum.materials", kView[] = "engine.traced3d";
constexpr bool is_sum(std::string_view kind) { return kind == kLightSum || kind == kLightSumMaterials; }
inline constexpr char kSumForm[] = "traced.sum.v3";

/// What a sum says of itself, in codes of 255 as the picture shows them, by places of eight by eight pixels: a place is off by the root of
/// the mean square over its pixels, as its samples' spread tells. traced_state.slang's. After it comes an After for each of the nodes.
struct State {
  float level = 0;    // to how much the next node's samples bring the places that are further off
  float worst = 0;    // of the places that are off at all, one in a thousand is by more than this
  float whole = 0;    // and the root of the mean square over these
  float samples = 0;  // that a pixel has, in the mean
  std::uint32_t places = 0, parts = 0, none[2] = {};
  struct After {
    float worst = 0, samples = 0;
  };
};
std::uint64_t told_bytes(std::uint32_t sums);
/// When a sum is good enough: no place but one in a thousand is off by more than `codes`, or a pixel has `samples` in the mean, or no
/// place is off at all, which more samples would hardly change. What isn't asked for is 0. Of its grain a sum says something once every
/// place has the kFewest samples that it gets in any case (traced_sums.slang): of a large picture's, that is the second.
struct Enough {
  float codes = 0;
  std::uint32_t samples = 0;
  explicit operator bool() const { return codes > 0 || samples; }  // whether all the light is asked for
  bool operator()(const State::After& a) const { return (a.worst <= codes && a.samples > kFewest - .5f) || (samples && a.samples >= float(samples)); }
  static constexpr float kFewest = 8;
};
/// After so many sums a frame ends, whatever it is off by: `samples` a pixel of this size in the mean, about, or 16,384 sums. `asked`: of those in
/// which shaders are asked (kLightSumMaterials), which have a quarter of the others' samples: from about a million pixels on they end sooner.
std::uint32_t most_sums(std::uint32_t width, std::uint32_t height, std::uint32_t samples, bool asked = false);
/// How many parts may be on their way at once (the job's window), where the store of products holds `limit` bytes: each has its sum in
/// it beside the one that the first goes on from. 0: there is no room for one. With more than it holds, sums would be made again.
std::uint32_t at_once(std::uint32_t width, std::uint32_t height, std::uint64_t limit);

/// The entities whose stated colour sends back more than comes to it. The eye sees them so; what goes on to other things is held at all that came, or
/// light between two of them would grow without end.
std::vector<std::uint32_t> held(const scene::FrameDescription&);
/// Why a frame can't be drawn so yet, or "".
std::string refusal(const scene::FrameDescription&);

/// What a frame's nodes ask rays of: all that is seen of its surfaces, and what throws a lamp's shadow, opaque or not.
struct Things {
  std::shared_ptr<const rays::Casters> seen;
  rays::Scenes casters;
  static Things of(const std::shared_ptr<const scene::FrameDescription>&, std::function<std::size_t(const ir::Hash&)> mesh_bytes, bool sky_through = false);  // `sky_through`: Casters::Choice's
  std::vector<std::shared_ptr<const rays::Casters>> all() const;  // `seen` first: of a regions::Producers' rays it is the first scene
};
/// The view of the first so many of a frame's sums, one at least. `formulas`: the surfaces given as a formula, as graph::formula_surfaces adds
/// them; `textures`: those that the surfaces' shaders make (graph::made_textures), one shader's after another's. `size`: the picture's. `view_transform`: the preset's, which may show the frame by another look than its own (ir::shown_by): grain is judged as that
/// shows it. A finish's exposure is not in it: pictures that differ in that alone share their sums. The frame must show some surface.
graph::NodeRef add_view(graph::GraphBuilder&, const scene::FrameDescription&, const Things&, const std::vector<graph::Input>& formulas, const std::vector<graph::Input>& textures, std::array<std::uint32_t, 2> size, std::string_view view_transform, std::uint32_t sums);
/// The light that comes to a view's places other than from their lamps, by whole paths: a product in view3d/arrived.h's form, whose light is that of
/// this module's pictures, with grain and right in the mean. Of an instant, one of the frame's steps. Things met that wear a shader have their look's plain
/// colour so far, and a place its look's plain gloss.
inline constexpr char kLightArrived[] = "engine.light_arrived";
struct Arrived {
  std::uint32_t cell = 4;   // one place in cells of so many pixels on a side: 1, 2, 4 or 8
  std::uint32_t ways = 32;  // of each by the cosine, and as many by its lobe where it has one that is kept
};
/// `formulas`: as add_view's; `surfaces`: view3d::kSurfaces' product of the same view and `step`; `kept`: engine.arrived_kept's of the same cells, whose asked places
/// alone it then finds, and says nothing of the others.
graph::NodeRef add_arrived(graph::GraphBuilder&, const scene::FrameDescription&, const Things&, const std::vector<graph::Input>& formulas, const graph::Input& surfaces, std::uint32_t step, const Arrived& = {}, const std::optional<graph::Input>& kept = {});
/// How many ways a preset may ask for, by naming the group for the kind: none does of itself. The node's `ways` says how many are followed.
inline constexpr std::uint32_t kArrivedPaths[] = {8, 16, 32, 64, 128, 256, 512, 1024, 4096};
std::string paths_group(std::uint32_t ways);         // "paths.32"
std::uint32_t paths_of(std::string_view group);      // 0: no such group
/// Its kind and implementations; after the view's, its surfaces' and the rays' kinds.
void register_arrived(graph::Registry&);

/// How many rounds a node has whose surfaces wear shaders.
std::uint32_t rounds(std::uint32_t width, std::uint32_t height);

/// After view3d's and rays' kinds. Vulkan with rays alone.
void register_traced(graph::Registry&);
/// And for a package whose shaders surfaces wear: after that.
void add_materials(graph::Registry&, const std::shared_ptr<const package::Package>&);

}  // namespace palladion::render::traced
