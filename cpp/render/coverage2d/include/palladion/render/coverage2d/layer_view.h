// How a frame reads a kept layer (docs/doperpowers/specs/2026-12-23-n5-kept-layers-design.md): a content whose draw says
// that it is kept (scene::PictureUse::kept) is drawn once, on cells of its own space, and a frame's paint takes the mean
// of those cells over each pixel. Scalar, as the kernels repeat it (coverage2d_layer.slang).
//
//  * The cells are counted from the origin of the content's space, x to the right and y down, in tiles of 16 x 16, and
//    cut into parts of LAYER_PART tiles each way, which are drawn alone. How many there are to a unit goes in steps of the
//    square root of 2 as a layer comes nearer (layer_cells), so that a long zoom makes few; along x and along y it may differ.
//  * A pixel is 2 to 2.83 cells wide and high; in a large frame (fine_frame), whose pixels are smaller to the eye, 1.41 to 2,
//    at half the memory and the making. It takes the cells between its ends whole, and of the two that it ends in a
//    share, by where the cells about them say that an edge or a slope lies in them (held_to): an edge that lies level or
//    upright is exact wherever it lies. First along x, then along y.
//  * One that lies askew has a slope in every cell that keeps its mean, and takes each by the same weight along both of its own axes, over their sum.
//  * A pixel reads the tile that its middle lies in and no other, since each has its neighbours' cells around it.
//  * Only a map that slides, mirrors, scales, turns by a right angle, or turns by any and scales evenly, is read so, and nothing over 3D, where a pixel's four samples
//    can differ. Any other draw of a kept content is drawn on the frame's own pixels, as one that is not kept.
#pragma once
#include <array>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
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
// The cells a unit of a layer shown `zoom` times as large as at rest, where a unit is `rest` pixels: the first of a ladder
// of steps of the square root of 2, one of which is twice the pixels at rest, at which a pixel is at least 2 cells wide, or
// 1.41 if not `fine`.
float layer_cells(double rest, double zoom, bool fine = true);
// Whether a frame of this many pixels takes 2: the frame itself, whatever part of it or of a layer is asked for.
inline constexpr bool fine_frame(int64_t width, int64_t height) { return width * height <= 2560 * 1600; }

// `box`: content_box of the content. Nullopt: the part shows nothing.
std::optional<LayerPlace> layer_place(const std::array<double, 4>& box, std::array<float, 2> cells, int x, int y);
// Those that show something, of all or of [x0, x1] x [y0, y1].
using PartRange = std::array<int64_t, 4>;
// What of a part lies in the tiles from x, y up to x, y of the layer's grid: the same drawing, of which fewer tiles are kept.
// Of no tiles: nothing.
using TileRange = std::array<int64_t, 4>;
LayerPlace layer_window(const LayerPlace& part, const TileRange& tiles);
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
  std::optional<std::array<double, 4>> box(const scene::OverlayStep&, const CpuResources&);     // of a layer's draws, all Direct
  std::shared_ptr<const LayerWords> words(const LayerName&, const std::shared_ptr<const scene::PictureContent>&, const CpuResources&);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// The layers that a step reads: `names`, in the order of its node's inputs, are the parts that its frame can see, once
// each. A draw without a view is drawn on the frame's own pixels.
struct StepLayers {
  std::vector<LayerName> names;
  std::vector<std::pair<const scene::Draw2*, std::shared_ptr<const LayerView>>> views;
  // Where the frame makes its parts by itself (frame_parts.h): the nodes that do, as its FrameParts numbers them, which are
  // this node's inputs in place of a node for each name; and by name, which of those makes it and where its words begin there.
  std::vector<uint32_t> makers;
  std::vector<std::pair<uint32_t, uint64_t>> made;
  std::shared_ptr<const LayerView> of(const scene::Draw2&) const;
  // The view of a content that `m` takes to pixels, and its parts among the names; `rest`, `fine`: layer_cells. Null: the
  // map is none that a layer is read through.
  std::shared_ptr<const LayerView> lay(const std::shared_ptr<const scene::PictureContent>& content, const std::array<double, 6>& m, double rest, bool fine,
                                       int width, int height, const CpuResources& resources, const std::shared_ptr<LayerCells>& cells);
};

// A step with kept layers is cut into runs of its other draws, from the back, each a step of its own that is drawn as any
// other is, and the layers under, between and over them. Its overlay is a pixel's sum of the layers and of what each run
// shows there, from the front. So the layers are in no tile's list; what a tile's run shows nowhere, or everywhere, is
// known at once; and a run that stays as it is keeps its name, however the layers move.
// Where the step lies on a colour, and so all that is below any draw is opaque, a draw that multiplies or screens takes a
// factor of it by channel and adds a light. So does all of a run, whatever it holds, and what they are is seen where it is
// drawn over black, which is the light, and over white, which is both. A run that multiplies alone has no light, and one
// that screens alone gives white on white, so each is drawn once. A layer may multiply or screen too. What lies below one that
// may be above white, as light that is added is, is one run with it: it is cut off at white before it takes the factor.
// Any other mode but the normal one and plus makes one run of its draw and everything below, whose layers are among its
// draws, as do those two where the step lies on nothing. The runs are drawn at most kMostRuns times: past that the
// lowest are one, as there. A pixel's overlay is rounded to halves once more for its runs.
// A group with layers among its draws is laid too, as a picture of its own: from the front again, up to its start, and then
// what a clip, a mask and its fade let through of it goes on what is over it. The clip's shape and what the mask holds are
// runs of their own, that lie nowhere. Not laid, and so within a run whole, is one that blends otherwise than normally, one
// that holds a draw or a group that does, a clip that would cut each draw, and what lies more than kMostLaid deep. Of two
// edges that meet in a pixel, of a clip, a mask and what they let through, each counts by itself, as between a layer and
// what lies on it, where draws of one run share their places in the pixel; and a mask by light counts the same all over it.
inline constexpr uint32_t kMostRuns = 8, kMostLaid = 2;
struct LayerStack {
  // What lies between the layers, the lowest first: a run, one that is a factor and a light, or where a group starts or ends.
  struct Piece {
    enum Kind : uint32_t { Run, Start, End, Shade } kind = Run;
    uint32_t at = 0;                // how many of the layers lie under it
    uint32_t run = 0;               // a run's: which
    std::optional<uint32_t> black, white;  // a shade's: over which it is drawn; without the first no light, without the other white
    uint32_t start = 0;             // an end's, as all below: the piece that the group starts with
    std::optional<uint32_t> clip, mask;  // the runs that say what is let through
    bool luminance = false;         // the mask's light does, not its alpha
    float fade = 1;
  };
  std::vector<Paint> paints;  // the layers', the front one last
  std::vector<PlacedPicture> pictures;
  std::optional<C4> base;       // under all, and so not under the runs; null: the lowest run has it, or there is none
  bool turned = false;          // whether a layer is
  std::vector<Piece> pieces;
  bool groups = false;          // whether any of them is a group's
  bool shades = false;          // or a shade, or a layer multiplies or screens
  std::vector<uint32_t> words;  // as the kernel reads it (coverage2d_stack.slang): the layers' rows, the base's, their places, `pieces`
};
// What they show, from what each run does.
Overlay lay(const LayerStack& stack, std::span<const Overlay* const> runs, int width, int height);

struct FrameLayers {
  // The frame, but that in place of a step that is cut it has its runs; and by step of it, the layers that it reads.
  std::shared_ptr<const scene::FrameDescription> drawn;
  std::vector<StepLayers> read;
  // By step of the frame itself: which steps of `drawn` it is, from `first` on, and what they are laid with, whose layers
  // are `laid`; null: it is that one step.
  struct Step {
    uint32_t first = 0, runs = 0;
    std::shared_ptr<const LayerStack> stack;
    StepLayers laid;
  };
  std::vector<Step> steps;
  std::vector<std::shared_ptr<const scene::PictureContent>> contents;  // of all the layers, once each
  // Where it was asked for: every part that is read, once, and what of it the frame reads, of a part's own place.
  std::vector<std::pair<LayerName, LayerPlace>> windows;
  size_t parts() const;                                                // that its nodes read, those of two counted twice
};
// A function of the package, the frame and its size alone; null: no step reads a layer. `cells` and what `resources`
// captures must outlive the views. `cut`: off for the tests, every layer is a draw among a step's others. `drawn`: the
// contents that are drawn in the frame all the same. `windows`: the views read parts that hold only what this frame reads.
// `unit`: pixels, where the frame is a picture whose size was found from its unit; 0: as its view says.
std::shared_ptr<const FrameLayers> frame_layers(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources,
                                                const std::shared_ptr<LayerCells>& cells, bool cut = true, std::span<const ir::Hash> drawn = {},
                                                bool windows = false, float unit = 0);

}  // namespace palladion::render::coverage2d
