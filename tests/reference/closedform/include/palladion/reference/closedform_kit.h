// Building blocks for closed-form fixtures (C1 K4.b): a FrameSnapshot under the
// conventions of closedform.h, in pixel coordinates, and the per-sample layer composite
// the expectations feed to resolve(). Fixtures of other children may use it.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "palladion/ir/schema.h"
#include "palladion/reference/closedform.h"

namespace palladion::reference::closedform::kit {

namespace S = palladion::schema;

/// A rectangle in output pixels: x to the right and y down from the top-left corner.
struct PixelRect {
  double x0, y0, x1, y1;
  /// Strictly inside: a point on an edge is in neither neighbour.
  bool contains(double x, double y) const { return x > x0 && x < x1 && y > y0 && y < y1; }
  bool operator==(const PixelRect&) const = default;
};

/// A snapshot under construction: an orthographic camera whose view maps one metre to one
/// pixel of a width x height output (view-relative world origin at the frame's centre,
/// +Y up), a frame of the same size in units, and `steps` shutter steps.
class Scene {
 public:
  Scene(std::uint32_t width, std::uint32_t height, std::uint32_t steps);

  /// exposure_ev100 = float(-log2(1.2)): radiance passes to the tone map within 1e-7 of
  /// unscaled (closedform.h).
  static float unit_exposure_ev100();

  /// A quad mesh covering `r` at depth `z` (metres in front of the camera, > 0), counter-
  /// clockwise towards the camera; returns its hash (the resource is kept). The same rect
  /// and depth give the same mesh.
  ir::Hash quad_mesh(const PixelRect& r, double z);

  /// Any mesh, in metres from the frame's centre (+Y up, the camera looking along -Z); returns
  /// its hash (the resource is kept).
  ir::Hash mesh(const S::MeshDataT& m);

  /// A Tier-1 draw of `mesh`, visible in the steps where `visible[k]` holds (moved out of
  /// the view volume in the others); `visible` empty: every step. Returns its draw index.
  std::uint32_t draw(const ir::Hash& mesh, std::uint32_t entity, S::RadiometricDomain domain, bool translucent,
                     const Rgb& base_rgb, double alpha, const Rgb& emission, std::vector<bool> visible = {});

  /// An opaque solid rectangle over `r` in step `step` of the overlay (sRGB-encoded colour,
  /// straight alpha). Steps without draws stay empty.
  void overlay_rect(std::uint32_t step, const PixelRect& r, const Rgb& srgb, double alpha, std::uint32_t entity);

  /// The same over a polygon of output pixels (x to the right, y down).
  void overlay_polygon(std::uint32_t step, const std::vector<std::array<double, 2>>& pixels, const Rgb& srgb, double alpha,
                       std::uint32_t entity);

  S::FrameSnapshotT& snapshot() { return snap_; }
  const S::FrameSnapshotT& snapshot() const { return snap_; }
  std::uint32_t width() const { return width_; }
  std::uint32_t height() const { return height_; }
  std::uint32_t steps() const { return steps_; }

  /// Serializes the snapshot (collapsing per-step vectors whose entries are equal, as the
  /// one encoding requires), a preset naming `view_transform` and sRGB output with
  /// `samples_3d` samples, and the meshes, into `b`.
  void finish(Built& b, const std::string& view_transform, std::uint32_t samples_3d);

 private:
  std::uint32_t width_, height_, steps_;
  S::FrameSnapshotT snap_;
  struct Polygon2D {
    std::vector<std::array<float, 2>> points;  // in stored frame units
    Rgb srgb;
    double alpha;
    std::uint32_t entity;
    bool operator==(const Polygon2D&) const = default;
  };
  std::vector<std::vector<Polygon2D>> overlay_;  // per step
  std::map<ir::Hash, Bytes> meshes_;
};

/// One layer of a sample's stack, front to back.
struct Layer {
  bool display;  // DisplayReferred: colour is display-linear; else SceneReferred radiance
  Rgb color;     // display-linear colour, or emitted radiance
  double alpha;  // 1: opaque
};

/// The 3D sample of a front-to-back stack over a display-referred background (closedform.h):
/// display layers composite into (o, a); scene layers composite into L down to the first
/// opaque scene layer; where none ends the stack, the background shows behind the scene
/// layers' coverage c as FD10 defines it, c TM(R / c) + (1 - c) dec(background), with R their
/// premultiplied radiance. Throws for a display layer behind a scene layer (no convention).
Sample composite(const std::vector<Layer>& front_to_back, const Rgb& background_srgb);

/// The overlay state of a solid rectangle of encoded colour `srgb` and alpha `alpha`
/// covering `fraction` of a pixel's area, with its point alpha at each of the samples
/// (`inside[s]`).
Overlay solid_overlay(const Rgb& srgb, double alpha, double fraction, const std::vector<bool>& inside);

/// A drawing over a pixel: its id, and which of the four 3D sample positions it is over with an alpha above 0.
struct Over {
  std::uint32_t entity;
  std::vector<bool> inside;
};
/// The id a pixel has (the interface ledger's X4), the one place that states it here: of the front-most drawing over any of
/// its positions, and where there is none that of the 3D at the first (`solid`; 0 for none).
std::uint32_t pixel_entity(const std::vector<Over>& front_to_back, std::uint32_t solid);

}  // namespace palladion::reference::closedform::kit
