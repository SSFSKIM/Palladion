// Blurred pictures as paint (docs/doperpowers/specs/2026-12-23-c2-paints-groups-effects-design.md, section 2): where one
// lies in a frame, and the cells it is read from. Scalar, in integers from the content's coverage on, so that whoever
// makes the cells makes these bytes.
//
//  * Kept: the content on its own coarse grid, cells of a third of the blur's width along each axis of its space, under
//    one kernel of 23 taps along the rows and one down the columns. It is read through the frame's map as a quadratic
//    spline's mean over the pixel (colour_at). Nothing of the frame is in it.
//  * Narrow: the content on the frame's own pixels under a few taps, for a blur of about a pixel or less.
//  * Which: by the blur's wide side in pixels, the kept one from 1.25 on, the narrow one up to 1, a mixture between. A
//    blur more than kUneven times as wide as it is narrow (0 along one axis) has no grid of its own and is always narrow.
//  * A blur in linear light is done there; its cells are then encoded, so they are read as all others are. The narrow
//    one's mean goes back to the frame's own as the blur goes to nothing.
//  * Over 3D (`points`) a picture's alpha is also read at the four positions of a pixel's samples: from the kept one at
//    those places, from cells of their own beside the narrow one's.
//  * A picture inside another content lies in that one's cells as in a frame's pixels.
#pragma once
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/image.h"
#include "palladion/render/coverage2d/paint.h"

namespace palladion::render::coverage2d {

constexpr double kUneven = 16;
constexpr double kKeptFrom = 1, kKeptAlone = 1.25;  // px of the blur's wide side

struct Tap {
  int32_t x, y;
  uint32_t weight;  // 2^-16; a pass's add up to one
  bool operator==(const Tap&) const = default;
};

// The Gaussian of this variance, as a pass along x or, `down`, along y, that also gains `slope` along the other axis a step.
std::vector<Tap> bell_pass(double variance, bool down, double slope = 0);

// All that a picture's cells depend on.
constexpr uint32_t kMostHalvings = 5;
struct CellsJob {
  std::shared_ptr<const scene::PictureContent> content;
  scene::Affine2d to{};  // the content's space (y up) to cells, y down, from the first one's corner
  uint32_t width = 0, height = 0;
  CellMean mean;
  std::vector<Tap> along, across;  // the two passes; none: no blur
  bool kept = false;               // to be read through the spline
  struct Points {
    std::vector<Tap> along, across;
    uint32_t sharp;  // 2^-16
  };
  std::optional<Points> points;  // instead of the picture, its alphas at the four positions of 3D samples (points_of)
  bool keep_linear = false;  // the exchange needs linear radiance, not an encoded picture
  // Made not from the content but from another kept picture of it, which is sharper: a Gaussian of a Gaussian is one, so what that one's blur
  // leaves to do is all there is to do, and nothing is drawn again. A cell is 1 << halved of that one's along each side, and the
  // mean about its middle of every third of them: `along`, then `across`, are in its cells from the one after that middle. Its blur
  // being three of its cells wide, sums over every third are the integral's to a millionth.
  std::shared_ptr<const CellsJob> sharper;
  ir::Hash sharper_name{};  // its name, where that is known already
  uint32_t halved = 0;
  std::array<int32_t, 2> shift{};  // where the first cell begins in that one's
  static constexpr uint32_t kMostHalved = 3, kMostPairs = 32;  // of cells, on both sides of the middle
  // The cells that its content is drawn on where several pictures share them, as the steps of a blur that grows do: a
  // window that holds all of the content that any of them shows, with nothing outside. A cell of this one is the mean of
  // 2^halvings by as many of its, the first one's from its cell `from` on. None: the content is drawn on the picture's own
  // cells.
  struct Drawn {
    scene::Affine2d to{};
    uint32_t width = 0, height = 0;
    std::array<int32_t, 2> from{};
    uint32_t halvings = 0;  // at most kMostHalvings
  };
  std::optional<Drawn> drawn;
  ir::Hash name() const;
  // The content on those cells, without a blur.
  CellsJob content_alone() const;
};
// Whether the passes of drawn_soft.h have kernels for it: both its blur's are symmetric and of at most kMostTaps weights
// from the middle on, it isn't blurred in linear light, and it isn't of points.
constexpr size_t kMostTaps = 17;
bool passes_blur(const CellsJob& job);

// A picture's cells when they are asked for, and what they are made from.
class LaterCells final : public Later<Cells> {
 public:
  LaterCells(const ir::Hash& name, size_t words, const CellsJob& from, const CpuResources& read, std::function<std::shared_ptr<const Cells>()> make)
      : Later<Cells>(name, from.width, from.height, words, std::move(make)), job(from), resources(read) {}
  const CellsJob job;
  const CpuResources resources;
};

// Pictures kept across frames and shared by a render's workers, by all that their cells depend on, so keeping one
// changes no byte. Bounded: what was used longest ago goes first. Two workers that want one at once make it once.
// A copy is the same store.
struct WideCache;
class SoftStore {
 public:
  explicit SoftStore(size_t bytes = size_t(256) << 20);
  std::shared_ptr<const Cells> get(const CellsJob& job, const CpuResources& resources);
  // The same, when they are asked for.
  std::shared_ptr<const Later<Cells>> later(CellsJob job, const CpuResources& resources);
  // content_box, kept by the content's hash.
  std::optional<std::array<double, 4>> box(const scene::PictureContent& content, const CpuResources& resources);
  // How the alphas of the pictures that such a paint reads lie, into them. Of one that the passes blur (passes_blur) and of
  // any kept one it is where its draws can show, so that it needn't be drawn for this, wherever its cells are made. Of
  // another it is what its pixels have, and is kept long after the picture, which is made where it isn't known: what a tile is told (paint_tiles.h) is the same whatever is kept.
  void look(const Paint& paint, std::vector<PlacedPicture>& pictures);
  size_t bytes() const;    // held now
  uint64_t made() const;   // pictures drawn and blurred
  WideCache& wide();  // solved rooms shared by all their receivers
  ImageStore& images();    // the package's, kept beside them under a bound of their own
  NetStore& nets();        // as the images

 private:
  friend Cells draw_cells(const CellsJob&, const CpuResources&, SoftStore&);
  struct Impl;
  std::shared_ptr<Impl> impl_;
};

// Milliseconds spent on this thread since `reset`: the coverage, the cells from its record, the two passes.
struct SoftTimes {
  static void reset();
  static std::array<double, 3> read();
};

// A content as a frame of one step whose pixels are the cells, as every maker of them draws it.
std::shared_ptr<const scene::FrameDescription> cells_frame(const CellsJob& job, const CpuResources& resources);
// A content's cells, unblurred, then blurred.
Cells draw_cells(const CellsJob& job, const CpuResources& resources, SoftStore& inner);
Cells blurred(Cells cells, std::span<const Tap> along, std::span<const Tap> across);
// A job's cells from those of its `sharper`.
Cells softened(const Cells& from, const CellsJob& job);
// Of the cells that `job.drawn` names, the job's own.
Cells taken(const Cells& drawn, const CellsJob& job);
// Colours in linear light to encoded ones; of a kept picture so that its spline has what the cells had.
Cells encoded(Cells cells, bool kept);

// The box of all a content shows, in its own space (y up): x0, y0, x1, y1. Nullopt: nothing.
std::optional<std::array<double, 4>> content_box(const scene::PictureContent& content, const CpuResources& resources);
// The same of one draw, whatever its colour.
std::optional<std::array<double, 4>> draw_box(const scene::Draw2& draw, const CpuResources& resources);

// The pixels that the blurred picture of `draw` can show in, x0, y0, x1, y1, of its content alone; nullopt: none.
std::optional<std::array<double, 4>> picture_box(const scene::Draw2& draw, const scene::Affine2d& px, const CpuResources& resources);

// A draw painted by a blurred picture or an image (paint_image), as paint_of's others. It draws no picture. `px` takes the draw's geometry to pixels, y down. Where the
// picture shows nothing, or no part of it is in the frame, the paint is clear. `layer`: of a kept one, where it is read
// from its layer (frame_layers).
Paint paint_picture(const scene::Draw2& draw, const scene::Affine2d& px, int width, int height, const CpuResources& resources,
                    SoftStore& store, std::vector<PlacedPicture>& pictures, bool points = false, const PlacedNet* net = nullptr,
                    std::shared_ptr<const LayerView> layer = nullptr);
// The same of a kept one whose layer shows in the frame.
Paint paint_layer(const scene::Draw2& draw, std::shared_ptr<const LayerView> layer, std::vector<PlacedPicture>& pictures);
// A draw painted by a field. One that no pixel of the frame sees reads none of its sets.
Paint paint_field(const scene::Draw2& draw, const scene::Affine2d& px, int width, int height, const CpuResources& resources,
                  SoftStore& store, std::vector<PlacedPicture>& pictures, const PlacedNet* net = nullptr);

// Any draw's paint, of whatever kind, at rest or not. `layer`: as paint_picture's. `under_a_form`: a pixel's place at rest is found in the net of the form on it.
Paint paint_draw(const scene::Draw2& draw, const scene::Affine2d& px, int width, int height, const CpuResources& resources,
                 SoftStore& store, Placed& to, bool points = false, std::shared_ptr<const LayerView> layer = nullptr,
                 bool under_a_form = false);

// The pictures that a step's draws are painted by, in their order; those of a draw that can't be drawn left out,
// and of one that reads a kept layer.
struct DrawnPicture {
  uint32_t entity;
  PlacedPicture picture;
};
std::vector<DrawnPicture> pictures_of(const scene::FrameDescription& frame, size_t step, int width, int height,
                                      const CpuResources& resources, SoftStore& store, const StepLayers* layers = nullptr);

// The pixels it can show in, as a path in pixels, y down: the geometry of a draw that is the whole of it.
scene::Path32 whole_path(const std::array<int, 4>& reach);

}  // namespace palladion::render::coverage2d
