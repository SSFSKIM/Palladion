// Images of the package as paint (docs/doperpowers/specs/2026-12-23-c2-paints-groups-effects-design.md): their copies,
// and how one lies in a frame. Scalar, and in binary32 with every operation rounded by itself where a pixel is read, so
// that every executor has the same bits.
//
//  * An image has copies, each half as large as the one before, made once from the image alone: a push or a pan reads
//    the same ones. The taps keep more of the fine detail than a mean of two by two does, without ringing past the
//    colours' own range.
//  * A pixel covers a parallelogram of the image. Its shorter side chooses the copies, a mixture of two whose shares are
//    those that give the parallelogram's variance, so nothing jumps between two frames; along its longer side it is
//    read several times. Past 15 to 1 the shorter side counts as a fifteenth of the longer.
//  * One read is a Catmull-Rom spline over four by four pixels, which at one to one is the image's own pixel. An image
//    whose pixels are to keep their edges is read between two of them alone, over a stretch as wide as the frame's pixel.
//  * Past its edges, across and along, an image goes on as its outermost pixels, or it is there again or mirrored. One
//    that repeats has copies of its own, made of the endless picture. A copy's pixel is as large as so many of the
//    image's, so a side that they don't divide ends inside one: those past the edge are read between two pixels.
#pragma once
#include <memory>
#include <vector>

#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/paint.h"

namespace palladion::render::coverage2d {

struct ImageCopy {
  static constexpr uint32_t kNanos = 1;  // PictureWords::nanos
  static constexpr bool kDrawing = true;
  uint32_t width = 0, height = 0;
  std::vector<uint32_t> words;  // paint_layout.h
  ir::Hash name;                // the image's
  static uint32_t pitch(uint32_t width) { return width + IMAGE_BEFORE + IMAGE_AFTER; }
  uint32_t pitch() const { return pitch(width); }
  uint32_t at(int x, int y) const { return words[size_t(y + IMAGE_BEFORE) * pitch() + size_t(x + IMAGE_BEFORE)]; }
};

// An image, and what lies past its edges across and along. `spread`: of an opaque one, whose alpha then says how far the
// image's blues in the copy's pixel are apart: twice their deviation.
struct ImageSides {
  ir::Hash image;
  schema::Spread u = schema::Spread::Pad, v = schema::Spread::Pad;
  bool spread = false;
  bool light = false;  // colour on a plane: two words a pixel, in linear light
  bool operator==(const ImageSides&) const = default;
};

// Copies kept across frames and shared by a render's workers. Bounded: the copy used longest ago goes first. What a frame that shows
// an image asks of it without reading a copy (`extent`) is held apart, and outlives them.
// A copy is the same store.
class ImageStore {
 public:
  explicit ImageStore(size_t bytes = size_t(512) << 20);
  struct Extent {
    uint32_t width, height, copies;  // the last copy is one pixel
    bool opaque;
    std::shared_ptr<const AlphaMap> alphas;  // null of an opaque one
  };
  Extent extent(const ImageSides& image, const CpuResources& resources);
  // Copy `k`, 0 being the image itself, and those before it.
  std::shared_ptr<const ImageCopy> copy(const ImageSides& image, uint32_t k, const CpuResources& resources);
  // The same, when it is asked for.
  std::shared_ptr<const Later<ImageCopy>> later(const ImageSides& image, uint32_t k, const CpuResources& resources);
  // All copies from `k` on, as one on a plane is read from (paint_layout.h).
  std::shared_ptr<const Later<ImageCopy>> chain(const ImageSides& image, uint32_t k, const CpuResources& resources);
  size_t bytes() const;    // held now
  uint64_t made() const;   // copies

 private:
  struct Impl;
  std::shared_ptr<Impl> impl_;
};

// The pixels that a draw's geometry can show in, x0, y0, x1, y1; nullopt: none. `px` takes it to pixels, and its paint reaches
// `more` of them past it; of a stroke whose reach is not said, the whole frame.
std::optional<std::array<double, 4>> shown_box(const scene::Draw2& draw, const scene::Affine2d& px, int width, int height, const CpuResources& resources, double more = 0);
// A draw painted by an image, as paint_picture's. One that no pixel of the frame sees reads none of its copies.
// What the shader that paints `draw`, by itself or under a form's lights (`use`, scene::shader_of), makes for it. Nullopt: nothing of the draw shows.
std::optional<ShaderPicture> shader_picture(const scene::Draw2& draw, const scene::ShaderUse& use, const scene::Affine2d& px, int width, int height, const CpuResources& resources);
// Those of all of a step's draws, each once, in the order of their first; the frame's node reads them in it. `unit`: pixels.
std::vector<ShaderPicture> shader_pictures(const scene::OverlayStep& step, float unit, int width, int height, const CpuResources& resources,
                                           const std::array<double, 2>& aside = {});  // aside_of
Paint paint_shader(const scene::Draw2& draw, const scene::ShaderUse& use, const scene::Affine2d& px, int width, int height, const CpuResources& resources, std::vector<PlacedPicture>& pictures);
Paint paint_image(const scene::Draw2& draw, const scene::Affine2d& px, int width, int height, const CpuResources& resources,
                  ImageStore& store, std::vector<PlacedPicture>& pictures, const PlacedNet* net = nullptr);
// An image placed alone, `to_px` taking its space to pixels, y down; nullopt: it can't be read there. With `spread` it is for image_spread.
std::optional<PlacedPicture> place_image(const ImageSides& image, bool pixelated, const scene::Affine2d& to_px, const CpuResources& resources, ImageStore& store, bool leans = false, bool bent = false);
// Its colour at the pixel of number (x, y), which need not be whole, tint and opacity in it.
C4 image_at(const PlacedPicture& image, const std::array<float, 4>& tint, float x, float y);
C4 image_at(const PlacedPicture& image, const std::array<float, 4>& tint, const PixelPlace& place);
// The light of a grain's image there, and of its strength what is left where a pixel holds several of its own.
std::array<float, 2> grain_at(const PlacedPicture& image, const PixelPlace& place);
// The means over that pixel of red, green, blue, blue's square, and the squares of red and green together, as numbers.
std::array<float, 5> image_spread(const PlacedPicture& image, const PixelPlace& place);
// The two strokes whose middles lie the farthest from one another in the same pixel, in three numbers each, and how much of it
// the first takes; of all that image_spread reads, whose first two numbers are the `mean`.
struct TwoStrokes {
  std::array<float, 3> first, second;
  float share;
};
TwoStrokes image_two(const PlacedPicture& image, const PixelPlace& place, float mean_red, float mean_green);

}  // namespace palladion::render::coverage2d
