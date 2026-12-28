// The views that a frame shows (scene::ViewUse), for one size of the output. One in the overlay is a frame of its own, drawn in
// the pixels it is shown at: the part of it that is seen, on the frame's own grid where it stands upright and still, so that a
// pixel of the frame is one of its. Under a shutter that it moves or grows in it is drawn once, as it is in the shutter's
// middle, and read from there at each step. One on surfaces is drawn whole, once for all that show it, and becomes a map with its
// smaller copies (render/pictures/map.h): about as large as the nearest of them shows it, in steps of √2, so that a camera that
// comes nearer gets another size now and then and not in every frame. And a card that throws a shadow is there for rays as a sheet that no
// view shows (scene::Draw3::unseen), with the map of its drawing and what that covers: at twice the pixels that it is seen at, in the same steps.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "palladion/render/regions/context.h"
#include "palladion/scene/description.h"

namespace palladion::render::source {

/// About how large what lies on a mesh is there: kept, as a mesh holds for many frames. Thread-safe.
class MeshSpreads {
 public:
  struct Spread {
    std::array<double, 3> lo{}, hi{};  // the mesh's box
    double u = 0, v = 0;               // how long one of u is on it, and one of v, on average over its area; 0 without either
  };
  Spread of(const ir::Hash& mesh, int uv_set, const regions::ResourceFn& resources);

 private:
  std::mutex mutex_;
  std::map<std::pair<ir::Hash, int>, Spread> kept_;
};
struct OnSurfaces {
  const regions::ResourceFn& resources;
  MeshSpreads& meshes;
  std::function<std::optional<std::array<float, 6>>(const scene::Kernel&, std::uint32_t step)> about;  // exprnodes::about
  std::function<std::optional<std::array<double, 4>>(const scene::PictureContent&)> box{};  // coverage2d::content_box; without it no card throws a shadow
};

struct PlacedViews {
  std::shared_ptr<const scene::FrameDescription> frame;  // the same, but that its uses say where they are read
  struct Shown {
    std::shared_ptr<const scene::FrameDescription> seen;  // the part of the view's frame that is drawn
    std::uint32_t width = 0, height = 0;
  };
  std::vector<Shown> shown;          // by ViewUse::index
  std::vector<std::uint32_t> maps;   // which of them each of the frame's `maps` is made of
  std::vector<Shown> covers;         // the drawings of the frame's `covers`, in that order
};
/// Nothing shown and the frame itself for one without views. Throws std::invalid_argument for what isn't drawn.
PlacedViews place_views(std::shared_ptr<const scene::FrameDescription> frame, std::uint32_t width, std::uint32_t height, const OnSurfaces& on);

/// The frame as a picture of a part of it: `size` of its units about `middle`, y up from its own middle.
std::shared_ptr<const scene::FrameDescription> part_of(const scene::FrameDescription& frame, const scene::Vec2& middle, const scene::Vec2& size);

/// A flat picture's context beside one of a frame in 3D: drawn by that one's settings, its shutter too, in its own size.
std::shared_ptr<const regions::FrameContext> through_shutter(const std::shared_ptr<const regions::FrameContext>& flat, const schema::PresetSettingsT& settings);

}  // namespace palladion::render::source
