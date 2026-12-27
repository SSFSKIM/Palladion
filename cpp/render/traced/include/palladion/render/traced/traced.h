// All the light of a frame's 3D, by paths followed to their end (shaders/view3d/traced.slang): slow and right, the engine's
// highest level. What lies over the 3D, the look and the outputs are any frame's, over a view in the form that they read.
//
// Two kinds.
//   engine.light_sum   what the samples so far have found, for each quarter of a pixel: light and how much of the quarter shows
//                      some, what is shown as written, which thing it shows most of, and by what the whole may be off. Its input of its own kind is the sum
//                      before it, its parameters say which samples it adds. It is shared: its key ends in that range, so a frame that was stopped goes
//                      on from the last sum there is, and one with more samples from one with fewer. How many a pixel has is in the product and not in
//                      any key, so that a sum may some day pass by the pixels that are sure enough.
//   engine.traced3d    the 3D view of a sum: engine.view3d's product, a quarter a sample, or their mean where all show one thing.
//
// A sample's numbers hang on the camera, the pixel and the sample: frames that show the same are the same picture, grain
// and all.
//
// It wants a frame described with all_light (scene::WorkerOptions): a sky gives all of its light, and there is no fill.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/rays/rays.h"
#include "palladion/scene/description.h"

namespace palladion::render::traced {

inline constexpr char kLightSum[] = "engine.light_sum", kView[] = "engine.traced3d";
inline constexpr char kSumForm[] = "traced.sum.v2";

/// Samples are counted in units: one for every pixel of a kRows-th part of the rows. So many a node adds, for a picture of this
/// size: about a million paths, some 10 ms of an L4 in a room.
inline constexpr std::uint32_t kRows = 16;
std::uint32_t units_each(std::uint32_t width, std::uint32_t height);
/// How many sums, each made from the one before, a picture of so many samples a pixel has after each of its parts, rising: each part is
/// a work of its own (source/sums.h), short enough for others to come between. Where it is cut changes no byte.
std::vector<std::uint32_t> parts_of(std::uint32_t width, std::uint32_t height, std::uint32_t samples);
/// How many parts may be on their way at once (the job's window), where the store of products holds `limit` bytes: each has its sum in
/// it beside the one that the first goes on from. 0: there is no room for one. With more than it holds, sums would be made again.
std::uint32_t at_once(std::uint32_t width, std::uint32_t height, std::uint64_t limit);

/// Why a frame can't be drawn so yet, or "".
std::string refusal(const scene::FrameDescription&);

/// What a frame's nodes ask rays of: all that is seen of its surfaces, and what throws a lamp's shadow, opaque or not.
struct Things {
  std::shared_ptr<const rays::Casters> seen;
  rays::Scenes casters;
  static Things of(const std::shared_ptr<const scene::FrameDescription>&, std::function<std::size_t(const ir::Hash&)> mesh_bytes);
  std::vector<std::shared_ptr<const rays::Casters>> all() const;  // `seen` first: of a regions::Producers' rays it is the first scene
};
/// The view with `samples` a pixel, rounded up to four at least, of which `sums`: the first so many of its sums alone. `formulas`: the surfaces given as a formula, as
/// graph::formula_surfaces adds them. None where the frame shows no surface.
graph::NodeRef add_view(graph::GraphBuilder&, const scene::FrameDescription&, const Things&, const std::vector<graph::Input>& formulas, std::uint32_t width, std::uint32_t height,
                        std::uint32_t samples, std::uint32_t sums = ~0u);

/// After view3d's and rays' kinds. Vulkan with rays alone.
void register_traced(graph::Registry&);

}  // namespace palladion::render::traced
