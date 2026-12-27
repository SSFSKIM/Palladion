// A package's 2D at an instant as a picture (picture.h): from the evaluator's values (SceneEvaluator::evaluate)
// and the package's own tables, and by the definition page. What the page or this code doesn't cover is refused
// by name (Refused).
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "palladion/eval/opened_package.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/reference/picture.h"
#include "palladion/reference/world.h"

namespace palladion::reference {

/// Refuses a finish that changes the frame whose numbers it has as `at` has them, by its words or by the bend above white alone.
void refuse_finish(const ir::Container& package, const eval::EvaluatedScene& at);
/// Refuses a package's own effects on the whole frame that show at `at`: none of the functions below looks at them.
void refuse_effects(const ir::Container& package, const eval::EvaluatedScene& at);

/// What a paint by a shader of the package paints: `shader`, its node, as `user` has it in the frame of which `scene` is an instant.
/// The library that runs such code lies above this one, so a program that has it says so here, once, before it asks for a picture;
/// without it, or where it gives nothing, such a paint is refused.
using CodeOfPaints = std::function<std::shared_ptr<const PaintCode>(const ir::Container& package, const eval::SceneEvaluator& evaluator,
                                                                    const eval::EvaluatedScene& scene, std::uint32_t shader, std::uint32_t user)>;
void code_of_paints(CodeOfPaints gives);
/// In the same way the picture `name` (EvaluatedPaint::image) of Footage `footage`, a file's or a clip's.
using PicturesOfFootage = std::function<std::shared_ptr<const Pixels>(const ir::Container& package, std::uint32_t footage, const ir::Hash& name)>;
void pictures_of_footage(PicturesOfFootage gives);

/// While there is one, the views of `package`, and those that they show, can be opened: a picture that shows one is refused else.
class Views {
 public:
  explicit Views(std::shared_ptr<const eval::OpenedPackage> package);
  ~Views();
  Views(const Views&) = delete;
  Views& operator=(const Views&) = delete;
};

/// How a view's scene is laid down on another picture (picture.h View::laid); null: it is a frame of its own.
using LaidDown = const std::array<double, 6>*;

/// A frame without 3D. `scene` is `evaluator`'s of `package` at the instant. Refuses 3D. A finish isn't looked at.
Picture picture_of(const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene,
                   int width, int height, LaidDown laid = nullptr);

/// A frame without 3D over its shutter, with the layers that stand before its camera in ways of their own.
struct Before {
  std::vector<Picture> fixed;                 // under a finish: of each of `flat`, what is fixed to the frame and lies over the finished picture
  bool in_world = false;
  World world;                                // its layers in the world, on its background
  double half_tan = 0.2;                      // with those: of half the camera's angle across the picture's height, in the middle of the shutter
  std::vector<Picture> flat;                  // with those: what lies on them, one picture; else each step's, whole
};
/// `under_finish`: the picture is for a finish to be laid on (docs/doperpowers/specs/2026-12-26-c4-finish.md), and no sum in it is held
/// at white; else a finish is refused.
Before before_the_camera(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t frame,
                         const eval::Shutter& shutter, int width, int height, bool under_finish = false, LaidDown laid = nullptr);
/// A frame without 3D under a finish, and what lies over that: the drawings fixed to the frame, but for those painted before one that isn't.
struct Parted {
  Picture under, over;
};
Parted parted_picture(const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene, int width, int height);

/// The overlay of a frame with 3D: its Screen content alone. A mode other than Normal and Plus that would meet the 3D
/// is refused; so is Screen content in scene light. Its background is the scene's, for whoever wants it. `above_white`: under a
/// finish (docs/doperpowers/specs/2026-12-26-c4-finish.md), where a brightness counts whole and light that is added is not held at white.
Picture screen_picture(const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene,
                       int width, int height, bool above_white = false, LaidDown laid = nullptr);

/// An in-world card and what is drawn on it, down to the cards that lie on it (each its own). `picture` is in the
/// card's plane: x to the right, y down, `pixels_per_unit` pixels to a unit of the card's own coordinates, and local
/// (0, 0) at `origin`; so local (X, Y, 0) is the picture's point origin + pixels_per_unit (X, -Y). Its size is that of
/// `box` rounded up. Strokes are as wide in those units as they say.
struct Card {
  std::uint32_t node = 0;
  bool display_referred = true;
  eval::Mat4 world{};              // the card's coordinates to the world's
  double pixels_per_unit = 1;
  P2 origin;
  Picture picture;                 // `at` gives its colour, premultiplied and encoded, and alpha
  std::array<double, 4> box{};     // x and y of the lowest corner, then of the highest, of what it can cover: picture pixels
};
/// Every card that shows anything, in node order. Refuses by name what the 2D part refuses on it, what doesn't lie in
/// its plane, and a card inside a group that fades, blends, clips or masks it as one with others. `above_white`: as above, of cards that
/// are shown as they are; what is lit is paper, and no whiter than white.
std::vector<Card> cards(const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene,
                        double pixels_per_unit, bool above_white = false);

}  // namespace palladion::reference
