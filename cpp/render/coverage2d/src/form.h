// The form paint's halves (form.cpp).
#pragma once
#include <functional>
#include "palladion/render/coverage2d/paint.h"
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::coverage2d {

// A draw painted by a form. One that no pixel of the frame sees reads none of its pictures.
Paint paint_form(const scene::Draw2& draw, const scene::Affine2d& px, int width, int height, const CpuResources& resources,
                 SoftStore& store, Placed& to, const PlacedNet* net, const std::function<Paint(scene::Draw2)>& lay);  // `lay`: what lies under its lights
C4 form_at(const PlacedForm& form, std::span<const PlacedPicture> pictures, uint32_t what, const std::array<float, 4>& times, const PixelPlace& place,
            const C4* under = nullptr);  // the colour of PlacedForm::under there

// The cells of a blurred picture's alpha, or of its colours too where it isn't tinted, to be read at places that `into` takes to the coordinates it is used in, whatever part of the
// frame shows them, and what takes such a place to its cells as FLAT_TURN and FLAT_FROM. Nullopt: it shows nothing, unless `nothing` is
// wanted as well.
struct PlacedCoverage {
  PlacedPicture picture;  // without its cells, until it is `keep`ed
  void keep(const CpuResources& resources, SoftStore& store) { picture.kept = store.later(CellsJob(*job), resources), name = picture.kept->name; }
  std::shared_ptr<const CellsJob> job;
  ir::Hash name{};  // of it, once `keep`ed
  scene::Affine2d to{};
  bool more = false;  // the drawing spans more than one cell
  double sigma = 0;  // effective width of the blur before `into`, including the least width of a cell
  std::array<double, 4> shows{};  // where in the space that `into` leads to a place reads any of its cells that has something
  // For softer ones to be made from it: how large a cell is, 0 where those go by the frame that reads them, how much the blur spreads what it is
  // of, in cells squared, and how many cells beyond that anything can be.
  std::array<double, 2> cell{}, spread{}, around{};
};
// What the pixels of a frame read of a picture, in its space: a box of all their places, and how far apart those of two beside each other are
// along its x and its y, where they are nearest to one another.
struct Seen {
  std::array<double, 4> box;
  std::array<double, 2> pixel;
};
// The same by the map from the coordinates it is used in to its space and by where it shows something; asked only where a picture is sharper
// than a thousandth of its size, whose cells then go by it. Nullopt: no pixel that was asked reads any.
using SeenBy = std::function<std::optional<Seen>(const scene::Affine2d& map, const std::array<double, 4>& shows)>;
std::optional<PlacedCoverage> place_coverage(const scene::PictureUse& use, const scene::Affine2d& into, bool nothing, const CpuResources& resources, SoftStore& store, const SeenBy& seen, double coarser = 1, std::span<const PlacedCoverage> sharper = {});
float coverage_at(const PlacedPicture& picture, float u, float v);  // 0 to 1
std::array<float, 4> colours_at(const PlacedPicture& picture, float u, float v);  // the same of one with its colours, premultiplied

// One or two channels of a picture of numbers, which fills (0, 0) to (`width`, `height`) with its first row along y = `height`, placed
// (PICTURE_FROM, PICTURE_TURN and PICTURE_SIZE); `to_px` takes that space to pixels. Nullopt: too flat or too far away to be read.
std::optional<PlacedPicture> place_numbers(const ir::Hash& picture, uint8_t channel, uint8_t second, double width, double height,
                                           const scene::Affine2d& to_px, const CpuResources& resources);

}  // namespace palladion::render::coverage2d
