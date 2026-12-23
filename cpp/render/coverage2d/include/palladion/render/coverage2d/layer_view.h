// How a frame reads a kept layer (docs/doperpowers/specs/2026-12-23-n5-kept-layers-design.md): a content whose draw says
// that it is kept (scene::PictureUse::kept) is drawn once, on cells of its own space, and a frame's paint takes the mean
// of those cells over each pixel. Scalar, as the kernels repeat it (coverage2d_layer.slang).
//
//  * The cells are counted from the origin of the content's space, x to the right and y down, in tiles of 16 x 16, and
//    cut into parts of LAYER_PART tiles each way, which are drawn alone. How many there are to a unit goes in steps of the
//    square root of 2 as a layer comes nearer (layer_cells), so that a long zoom makes few; along x and along y it may differ.
//  * A pixel is 2 to 2.83 cells wide and high, in whose every cell there is a slope that keeps its mean: 5 or 6 cells
//    along each axis count. One that lies askew takes every cell by the same weight along both of its own axes, over their
//    sum. It reads the tile that its middle lies in and no other, since each has its neighbours' cells around it.
//  * Only a map that slides, mirrors, scales, turns by a right angle, or turns by any and scales evenly, is read so, and nothing over 3D, where a pixel's four samples
//    can differ. Any other draw of a kept content is drawn on the frame's own pixels, as one that is not kept.
#pragma once
#include <array>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/layer_read.h"
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::coverage2d {

struct LayerName {
  ir::Hash content;
  std::array<float, 2> cells{};  // to a unit, along x and along y
  int32_t x = 0, y = 0;  // the part
  bool operator==(const LayerName&) const = default;
};
// The cells a unit of a layer shown `zoom` times as large as at rest, where a unit is `rest` pixels: twice as many as
// pixels at rest, and then the first of the ladder at which a pixel is at least two cells wide.
float layer_cells(double rest, double zoom);

// `box`: content_box of the content. Nullopt: the part shows nothing.
std::optional<LayerPlace> layer_place(const std::array<double, 4>& box, std::array<float, 2> cells, int x, int y);
// Those that show something, of all or of [x0, x1] x [y0, y1].
using PartRange = std::array<int64_t, 4>;
std::vector<std::array<int32_t, 2>> layer_parts(const std::array<double, 4>& box, std::array<float, 2> cells,
                                                const PartRange& in = {INT32_MIN, INT32_MIN, INT32_MAX, INT32_MAX});
CellsJob layer_job(std::shared_ptr<const scene::PictureContent> content, std::array<float, 2> cells, const LayerPlace& place);

Cells drawn_cells(const CellsJob& job, const CpuResources&, SoftStore&);
// A part's words, as the pack pass writes them (coverage2d_pack.slang) but for the order that tiles take theirs in.
LayerWords pack_layer(const Cells& cells, const LayerPlace& place);

// What a render's frames ask the host about their layers, by name, so that each is found once: the contents' boxes, and
// the words of parts that the CPU reads or draws. Bounded. Any thread.
class LayerCells {
 public:
  explicit LayerCells(size_t bytes = size_t(512) << 20);
  ~LayerCells();
  std::optional<std::array<double, 4>> box(const scene::PictureContent&, const CpuResources&);  // content_box
  std::shared_ptr<const LayerWords> words(const LayerName&, const std::shared_ptr<const scene::PictureContent>&, const CpuResources&);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// The layers that a step reads: `names`, in the order of its node's inputs, are the parts that its frame can see, once
// each. A draw without a view is drawn on the frame's own pixels.
struct StepLayers {
  std::vector<LayerName> names;
  std::vector<std::shared_ptr<const scene::PictureContent>> contents;  // once each
  std::vector<std::pair<const scene::Draw2*, std::shared_ptr<const LayerView>>> views;
  std::shared_ptr<const LayerView> of(const scene::Draw2&) const;
};
// A function of the package, the frame and its size alone. `cells` and what `resources` captures must outlive the views.
StepLayers step_layers(const scene::FrameDescription& frame, size_t step, int width, int height, const CpuResources& resources,
                       const std::shared_ptr<LayerCells>& cells);
// Of every step; null: none reads a layer. And their contents, once each.
std::shared_ptr<const std::vector<StepLayers>> frame_layers(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources,
                                                            const std::shared_ptr<LayerCells>& cells);
// A step that shows kept layers alone, one normally over another, as the pass that draws nothing else takes it
// (coverage2d_stack.slang): `words` are the rows of its `layers`, the front one last, then the base's, then their places.
struct LayerStack {
  std::string refusal;  // why the step is not such a one
  std::vector<uint32_t> words;
  uint32_t layers = 0, base = 0;  // `base`: 1 + its row; 0: none
  bool turned = false;            // one of them is
};
LayerStack layer_stack(const scene::OverlayStep& step, const StepLayers& layers);
std::vector<std::shared_ptr<const scene::PictureContent>> contents_of(std::span<const StepLayers> steps);

}  // namespace palladion::render::coverage2d
