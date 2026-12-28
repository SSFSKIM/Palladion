// N5's strokes (the design's *Strokes*, binding): the one definition that
// F's checks, P and G share. A stroke is the non-zero fill of an outline
// that does not depend on where the draw is, under a map that does. Keep
// the pair together; nobody derives the camera's part again.
//
//  * Outline: the path under the linear part of the draw's map at the
//    output scale, stroked in px there. The map left over: a translation.
//  * Draw in view, 2D camera a uniform scale k with or without rotation,
//    stroke scale k: the camera is left out too. The outline is the one
//    the draw has at k = 1, with the draw's own width below the camera;
//    the map left over is the camera's. Flattening tolerance and closing
//    distance (1/256 px) are divided by the smallest power of sqrt 2 not
//    below k.
//  * k is read as the stroke scale, which a turning camera leaves alone;
//    the matrix, a product, need only match it within kCameraSlack.
//  * The closed bits are the frame's: Manim's test reads scene units,
//    translation included (curve::closed_subpaths).
//  * Beside a curve the outline keeps the cubic of the path and half the
//    width (outline_sides), and the executors cut that side into chords
//    under the last map: stroke_sides.h. What is not drawn by a step of the
//    2D function (soft pictures, drawings on planes) takes the outline with
//    quadratics there (outline_contours).
//
// The outline is a pure function of (OutlineKey, path), always built this
// way, so keeping one cannot change a picture.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

#include "palladion/curve/stroke.h"
#include "palladion/render/coverage2d/last_map.h"
#include "palladion/render/coverage2d/stroke_sides.h"
#include "palladion/scene/description.h"

namespace palladion::render::coverage2d {

constexpr double kCameraSlack = 0x1p-20;

// Everything an outline depends on; the path by its content hash. Equality
// is of bits. No frame, step, draw or worker enters it.
struct OutlineKey {
  scene::GeometryRef::Kind kind = scene::GeometryRef::Kind::Resource;
  ir::Hash path;
  struct Shape {
    std::array<float, 4> linear;  // a, b, c, d
    float width, miter_limit, tolerance, closing;
    uint32_t join, cap;  // curve::Join, curve::Cap
  } shape{};
  std::vector<uint32_t> closed;  // a bit per subpath that draws something
  bool operator==(const OutlineKey&) const;
  uint64_t hash() const;  // for a table; not a name
};

struct StrokePlan {
  OutlineKey key;
  LastMap to_px;  // from the outline to device px, still to be applied
};

// The last map of a fill's own path. `px` as below.
LastMap fill_map(const scene::Draw2& draw, const std::optional<scene::OverlayHeader>& header, float px, int width,
                 int height, const std::array<double, 2>& aside = {});

// `path`: the draw's geometry, decoded; its points beyond each subpath's
// ends are not read. `px`: output px per frame unit. Reuses `out`'s memory.
// Throws std::invalid_argument for a path whose arrays disagree.
void plan_stroke(const scene::Draw2& draw, const std::optional<scene::OverlayHeader>& header,
                 const scene::Path32& path, float px, int width, int height, float tolerance, StrokePlan& out, const std::array<double, 2>& aside = {});

// The outline, for the non-zero rule, in `by`'s memory. Throws as curve::stroke.
const curve::Contours& outline_contours(const OutlineKey& key, const scene::Path32& path, curve::Stroker& by);
// The same as a path; `hash` is left empty.
scene::Path32 build_outline(const OutlineKey& key, const scene::Path32& path);

// The outline as the executors of a step take it: the sides of its curves are cut into chords where they are drawn, under
// the last map (stroke_sides.h). Both make the same chords.
const curve::Contours& outline_sides(const OutlineKey& key, const scene::Path32& path, curve::Stroker& by);
// The same as a path, in which a side is the line between its ends.
struct Outline {
  scene::Path32 path;
  std::vector<curve::Contours::Side> sides;  // by the point of `path` that each ends in
  std::vector<curve::Contours::Curve> curves;
  float half = 0;
  bool rests = false;
};
Outline build_sides(const OutlineKey& key, const scene::Path32& path);
// A side's curve in px, from the cubic's points in the side's order and what rounding them left out (null: nothing).
inline sides::SidesCurve mapped(const LastMap& m, const curve::Point* p, const curve::Point* rest) {
  const auto leg = [&](const curve::Point* q, int k) { return m.turned({q[k + 1].x - q[k].x, q[k + 1].y - q[k].y}); };
  sides::SidesCurve q{m.apply(p[0]), {leg(p, 0), leg(p, 1), leg(p, 2)}};
  if (!rest) return q;
  const curve::Point r = m.turned(rest[0]);
  q.from = {q.from.x + r.x, q.from.y + r.y};
  for (int k = 0; k < 3; ++k) {
    const curve::Point l = leg(rest, k);
    q.leg[k] = {q.leg[k].x + l.x, q.leg[k].y + l.y};
  }
  return q;
}

// The box (x0, y0, x1, y1) of the cubics' points, grown by half a stroke's width and what rounding moves them and the sides'
// ends by: what is cut from the sides lies in it but for a tolerance.
inline std::array<float, 4> sides_box(const std::array<float, 4>& box, float half) {
  const float grow = half + 0x1p-22f * (std::max({std::fabs(box[0]), std::fabs(box[1]), std::fabs(box[2]), std::fabs(box[3])}) + half);
  return {box[0] - grow, box[1] - grow, box[2] + grow, box[3] + grow};
}

// The smallest power of sqrt 2 not below k (> 0, finite), by comparison
// with one constant, so that every machine picks the same.
double camera_step(double k);

// Outlines kept across frames, shared by every worker of a render: named by
// content alone, so it does not matter who built one. A lookup takes no
// lock. Bounded: once a table has no room (half of `bytes`), the next step
// starts another and drops the one before last; what is still found moves
// along. A step being built holds the tables it began with, so for that
// long up to `bytes` more can live. Two workers that miss at the same moment both
// build, and one result is kept.
class OutlineStore {
 public:
  explicit OutlineStore(size_t bytes = size_t(32) << 20);
  ~OutlineStore();
  OutlineStore(const OutlineStore&) = delete;
  OutlineStore& operator=(const OutlineStore&) = delete;

 private:
  struct Entry;
  struct Table;
  struct Impl;

 public:
  // The tables as they stand, for one step. Takes a lock once, here.
  class Reader {
   public:
    // An outline and, when the store did not take it, its owner.
    struct Got {
      const Outline* outline;
      std::unique_ptr<const Entry> own;
      bool built;
      Got(const Outline*, std::unique_ptr<const Entry>, bool);
      Got(Got&&) noexcept;
      ~Got();
    };
    // Valid while both the result and this reader live. Any thread.
    Got get(const OutlineKey& key, const scene::Path32& path) const;

   private:
    friend class OutlineStore;
    std::shared_ptr<Impl> store_;
    std::shared_ptr<Table> now_, before_;
  };
  Reader read();
  size_t bytes() const;    // held now by both tables, an entry in both counted twice
  uint64_t built() const;  // outlines built, those not kept included

 private:
  std::shared_ptr<Impl> impl_;
};

}  // namespace palladion::render::coverage2d
