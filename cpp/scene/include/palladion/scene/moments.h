// A blurred frame that is described at two moments, a quarter and three quarters into its shutter, at the others. Within a
// shutter, a 120th of a second and less, what moves does so evenly: what lies in space goes straight on by its origin,
// turns evenly about it and grows by as much in equal times, and so does a draw of the overlay on the picture; its colour and the points of its outline
// lie on straight lines through the two.
#pragma once
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::scene {

/// A PathData resource's extent in its own coordinates, x0 y0 x1 y1; nothing for one that cannot be read.
using PathExtent = std::function<std::optional<std::array<float, 4>>(const Hash&)>;
std::optional<std::array<float, 4>> path_extent(std::span<const std::uint8_t> path_data);

/// How far something goes, in pixels, in the part of the shutter that one drawing of it stands for: as far as a thing
/// goes in an eighth of the shutter that goes 4 px in all of it.
inline constexpr double kMomentReach = 0.5;
inline constexpr std::size_t kMostMoments = 8;

/// One, two, four or eight steps, each at the middle of an equal part of the shutter. Empty where the two moments do not
/// show the same things in the same order (another text, an outline of other pieces, or whose pieces stand where others did): the frame then has to be described
/// at each of its steps. They hold what they need of the description's steps, but not its pins.
std::vector<std::shared_ptr<const OverlayStep>> overlay_moments(const FrameDescription& two, double pixels_per_unit,
                                                                const PathExtent& extent);
/// What two such moments show at the fifth of eight steps, the one that take_over_finish takes of those; null where they do not
/// show the same things.
std::shared_ptr<const OverlayStep> overlay_middle(const std::shared_ptr<const OverlayStep>& first, const std::shared_ptr<const OverlayStep>& second,
                                                  const PathExtent& extent);

/// A flat thing's matrix with a thickness, or one that has a volume as it is: of the points of the plane it says the same,
/// and it has an inverse.
std::array<double, 16> thickened(const std::array<double, 16>&);

/// The largest side that a unit cube has once a matrix has placed it: something shows nowhere where that is 0.
double largest_side(const std::array<double, 16>&);
/// So small beside the side that something has at another step it has none: what is hidden by its scale, as many do it.
inline constexpr double kNoSide = 1e-6;
/// Whether something in 3D, or a card in it, shows nowhere at one step and somewhere at another. It comes or goes inside the
/// shutter then, and by two moments alone it would grow out of a point, or shrink into one, all the while. Or whether a row of its
/// lines, or of what copies them, may be there at one step and not at another.
bool comes_or_goes(const Scene3&);
/// That of its lines alone.
bool rows_come_or_go(const Lines&);

/// Where something is that two of its places tell, `a` a quarter into the shutter and `b` three quarters.
class Between {
 public:
  using Place = std::array<double, 16>;  // affine, column after column
  Between(const Place& a, const Place& b);
  Between(const Pose& a, const Pose& b);
  /// `sixteenths` of the shutter after its start, 0 to 16.
  Place at(double sixteenths) const { return at(sixteenths, sixteenths); }
  /// The same with the size that it has at another time.
  Place at(double sixteenths, double grown) const;
  Pose pose(double sixteenths) const;
  /// What takes it from where it is at one time to where it is at another.
  Place way(double from, double to) const;
  /// How far it turns in the whole shutter, in radians. Where that is 0, way(from, to) is linear in `to`.
  double turn() const { return 2 * angle_; }

 private:
  using Three = std::array<double, 9>;  // three rows of three
  Three turned(double sixteenths) const;  // the turn in so long, or back
  Three shape(double sixteenths, double grown) const;  // the matrix without its origin
  Place a_, b_;
  std::array<double, 3> axis_{};
  double angle_ = 0;        // about it, from the one to the other; what does not turn, or into its mirror image, has none
  Three grows_{};           // what is added to `a` meanwhile, before the turn
  bool grows_at_all_ = false;  // more than by rounding
};

/// The camera of a frame described at two moments at any other. Times are sixteenths of the shutter.
class EyeBetween {
 public:
  /// Of one step, or of the first and the last.
  explicit EyeBetween(const std::vector<CameraStep>&);
  bool moves() const { return way_.has_value(); }
  bool zooms() const { return zooms_; }
  double turn() const { return way_ ? way_->turn() : 0; }
  CameraStep lens(double sixteenths) const;  // its projection; the matrix is the first step's
  Between::Place world_from_view(double sixteenths) const;

 private:
  CameraStep a_, b_;
  Between::Place still_{};
  std::optional<Between> way_;
  bool zooms_ = false;
};

/// Where something is at any time of a shutter that is described at several steps, each at the middle of an equal part of it. At a step's own
/// time it is where the step has it. Between two it goes on a smooth way through them and those beside them, and turns and grows evenly from the
/// one to the other. Where it jumps from one step to the next (it begins its round again, or a cut puts it elsewhere) or isn't there at one of
/// them, being without a size, no way leads from the one to the other: up to the middle between them it goes on from the earlier one as it went
/// before that, and then it comes to the later one as it goes after, but none of its sides gets shorter there than a quarter of what the steps have.
/// shaders/rays/scene.slang has the same for the rows of tables.
class Along {
 public:
  using Place = Between::Place;
  explicit Along(std::vector<Place> steps);
  explicit Along(std::span<const Pose> steps);
  /// Times are counted in steps from the first one's: the shutter is open from half a step before that until half a step after the last.
  Place at(double time) const;
  Pose pose(double time) const;
  /// The step that a time's part of the way begins at, and how much of the way to the next one lies behind it: less than 0 or more than 1 where
  /// the way is that of the steps beside; none where it is at a step's place.
  struct Part {
    std::size_t step = 0;
    std::optional<double> share;
  };
  Part part(double time) const;
  /// Whether a way leads from a step to the next one.
  bool goes(std::size_t step) const { return step < goes_.size() && goes_[step].has_value(); }

 private:
  std::array<double, 3> way(std::size_t step) const;  // from there to the next one
  std::vector<Place> steps_;
  std::vector<std::optional<Between>> goes_;  // from each step to the next, where a way leads there
};

/// The camera of such a frame at any time, likewise.
class EyeAlong {
 public:
  explicit EyeAlong(const std::vector<CameraStep>&);
  CameraStep at(double time) const;

 private:
  std::vector<CameraStep> steps_;
  Along way_;
};

/// The frame with a third 3D step between its two, in the middle of the shutter, for one view there: each draw's and each
/// card's pose and the camera as they are between the two, a formula surface's numbers their mean. It is step 1 of three. The
/// overlay is as it was. Its light holds still, as it has to in a frame that two moments describe.
std::shared_ptr<const FrameDescription> with_middle(const FrameDescription& two);

/// Whether the same lights shine in two descriptions of a frame, with what stands in the way of the light from all round. A
/// description has no lamp that is out at each of its moments.
bool same_lights(const FrameDescription& a, const FrameDescription& b);

/// A frame of two moments whose light holds still over the shutter at its mean over all the steps of `every`, the same frame at each
/// of them, with the same lights. A lamp stands where it does in the middle. The shapes in `two` stay.
std::shared_ptr<const FrameDescription> with_still_light(const FrameDescription& two, const FrameDescription& every);

}  // namespace palladion::scene
