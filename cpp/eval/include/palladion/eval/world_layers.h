// The camera's arithmetic for layers in the world (C4; package.fbs WorldLayer;
// docs/doperpowers/specs/2026-12-24-c4-world-layers-engine-design.md, "The arithmetic"). Plain numbers in binary64:
// what a layer reads of the scene is world_scene.h's to find, and what is drawn of it is the description's.
//
// The camera has a pose, a lens and, on top of the pose, the view group's transform, frame(x) = R(turn) zoom x + move,
// which is a movement of the eye in the pose's axes: across by c = -R(turn)^-1 move / zoom, ahead by f = F (1 - 1/zoom),
// F ahead of the pose being the plane on which the frame's units are true. With the lens K units of the frame wide for
// one unit across at one unit ahead, a point (X, Y) across and D ahead of the pose is seen at
//
//   R(turn) (K ((X, Y) - c) / (D - f) + shift).
//
// A layer is laid out for one camera, where its layout's point x is seen at L(x), and stands on the plane that faces
// that camera at its distance. From there on it keeps its true size and its place across.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/schema.h"

namespace palladion::eval {

using Vec2d = std::array<double, 2>;
using Vec3d = std::array<double, 3>;

/// A map of the layout's coordinates to the frame's, [a b c d e f] as Affine2d, a turn, a scale and a shift; and what
/// multiplies the width of a stroke under it.
struct LayerMap {
  std::array<double, 6> affine{1, 0, 0, 1, 0, 0};
  double stroke = 1;
  Vec2d operator()(const Vec2d& p) const {
    return {affine[0] * p[0] + affine[2] * p[1] + affine[4], affine[1] * p[0] + affine[3] * p[1] + affine[5]};
  }
  bool operator==(const LayerMap&) const = default;
};
/// `a` after `b`; the affine of any `b`.
std::array<double, 6> after(const std::array<double, 6>& a, const std::array<double, 6>& b);

/// The scene's camera at an instant. Made by of(), which refuses what no layer can be seen by.
struct SeeingCamera {
  Vec3d at{}, right{1, 0, 0}, up{0, 0, 1}, ahead{0, 1, 0};  // the pose, in the world
  double lens = 0;                                          // K
  double frame_distance = 20;                               // F
  Vec2d shift{};
  LayerMap frame;                 // the view group's transform, and the stroke scale it gives
  double zoom = 1;                // of `frame`
  Vec2d turn{1, 0};               // the cosine and sine of its turn
  bool operator==(const SeeingCamera&) const = default;

  /// `pose`: the Camera node's world matrix (it looks along its -z with +y up); `fov` its angle in radians; `height` the
  /// frame's. A string that says why where the pose, the lens or the frame's transform is none that shows a layer.
  static std::optional<SeeingCamera> of(const std::array<double, 16>& pose, double fov, const Vec2d& shift,
                                        double frame_distance, double height, const LayerMap& frame, std::string& why);
  /// The same without a pose: what plain flat and fixed layers alone need of it.
  static std::optional<SeeingCamera> flat(const LayerMap& frame, double frame_distance, std::string& why);

  /// Where the eye stands in the pose's axes: across, and ahead.
  Vec2d across() const;
  double ahead_by() const { return frame_distance - frame_distance / zoom; }
  /// How far ahead of the eye the frame's own plane is, on which flat drawings lie.
  double frame_plane() const { return frame_distance / zoom; }
};

/// An entry of Node.world at its moment.
struct LaidOut {
  schema::Stands stands = schema::Stands::World;
  bool as_seen = false;
  Vec2d anchor{};
  SeeingCamera camera;    // at the moment
  double distance = 0;    // the node's Distance there; of one that stands in the world
  LayerMap seen;          // L
};

/// Where a layer is seen at an instant.
struct SeenAt {
  LayerMap map;      // from the layout to the frame
  double z = 0;      // how far ahead of the eye it stands, at its anchor
};
/// What is nearer to the eye than this isn't drawn, and a map is made as if it stood here: a fortieth of the frame's own
/// distance, so that a close scene, which has a small one, shows what a far one shows.
inline double nearest(double frame_distance) { return frame_distance / 40; }

/// Laid out as `entry` says: with `before`, what the entry before it (or plain flat, of the first) shows at that same
/// camera, where it begins as seen, else with the layout as the frame then shows it.
LaidOut lay_out(schema::Stands stands, const std::optional<LayerMap>& before, const Vec2d& anchor, const SeeingCamera& camera,
                double distance);
/// `l` seen by `now`, its node's Distance being `distance` (of a layer in the world alone).
///
/// At the camera it was laid out for, and at that distance, it is `l.seen` to the bit. Where only the eye has moved, the
/// layer is the plane it stands on, seen directly. Where the camera has turned, its anchor keeps its place in the world;
/// about it the layer faces the camera, at the size the anchor's distance gives, turned by as much as the world's
/// vertical has turned in the camera's picture, so that a tree stays upright under an orbit and rolls with the camera.
/// (Its direction, as the picture's own axes have it, and not as perspective leans it at the anchor: so a camera that
/// begins to turn after it has moved shows no jump.)
SeenAt seen_by(const LaidOut& l, const SeeingCamera& now, double distance);

/// Where a layer's layout lies: its point (x, y) at `origin` + x `u` + y `v`, and `toward` is a unit ahead of it, to the
/// viewer's side. Of a layer in the world in metres, on the plane it faced its layout's camera on, `distance` from it;
/// of a flat one in the layout's units as the frame has it, of a fixed one in the frame's. No camera since is in it.
struct LaidPlane {
  Vec3d origin{}, u{1, 0, 0}, v{0, 1, 0}, toward{0, 0, 1};
};
LaidPlane laid_plane(const LaidOut& l, double distance);
/// Point `at` of the layout on `lamp`, `height` before it, in the space that `own` lays into the layout on `part`: across,
/// and towards the viewer by the square root of its area's scale. NaN in all where that space has no area.
Vec3d place_between(const LaidPlane& lamp, const Vec2d& at, double height, const LaidPlane& part, const std::array<double, 6>& own);
/// A direction of the space that `of` lays into the layout on `lamp`, x and y across and z before it, there: turned, as
/// long as it was.
Vec3d direction_between(const LaidPlane& lamp, const std::array<double, 6>& of, const Vec3d& step, const LaidPlane& part, const std::array<double, 6>& own);
/// What a length of that space is there: the square roots of the two areas' scales.
double size_between(const LaidPlane& lamp, const std::array<double, 6>& of, const LaidPlane& part, const std::array<double, 6>& own);

/// The diameter on the screen of the disc that the lens makes of a point `z` ahead of the eye, in the frame's units. It
/// focuses no nearer than `nearest`, the camera's NearClip.
double lens_disc(const SeeingCamera& now, double aperture, double focus, double nearest, double z, double height);
/// What is left of a layer's opacity as it comes close: 1 from twice nearest() on, 0 from nearest() to the eye.
double near_fade(double z, double frame_distance);

/// A layer among those of a frame, for their order.
struct StandingLayer {
  double z = 0;       // SeenAt::z
  Vec3d ahead{};      // the plane it stands on: the axis across which it lies, and its place along it
  double along = 0;
};
StandingLayer standing(const LaidOut& l, double distance, double z);
/// Whether both stand on one plane, to one part in 10^9: at one distance, whichever way the camera has turned since.
bool on_one_plane(const StandingLayer& a, const StandingLayer& b);
/// The layers from back to front, by their places in `layers`, which is in paint order: the farther first. Those on one
/// plane lie together at the place of the farthest of them, in paint order.
std::vector<std::uint32_t> back_to_front(std::span<const StandingLayer> layers);

}  // namespace palladion::eval
