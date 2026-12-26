// The faces that a cutter leaves in the solids it cuts (package.fbs Cutter): triangles on the cutter's own surface.
//
// The surface of a cutter is one or more flat charts: a half space's its plane, a box's its six sides, a ball's the six
// sides of a cube seen from its middle, a cylinder's its two ends and its side in four parts, unrolled. What lies in a
// chart's square is drawn from it, and what lies outside counts by how often it winds around the square.
//
// A triangle's part inside a convex shape is convex. So where the triangle's border leaves the shape and where it comes in
// again are joined along the shape's surface, and all a body's triangles together leave closed outlines there, wherever the
// corners fall. A point of the surface has a face of the body that its outlines wind around more than zero times and that no
// other cutter of its own takes away; of several the one of the smallest volume.
//
// The outlines of all bodies go into one triangulation over whole numbers with exact tests (mosaic.h), so bodies that touch,
// overlap or share a wall need no care, and neighbouring triangles always share whole edges: no crack.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/ir/schema.h"

namespace palladion::render::cuts {

using Vec3 = std::array<double, 3>;
/// x' = m[0] x + m[3] y + m[6] z + m[9], and so on: the columns, then the translation.
using Affine = std::array<double, 12>;
Vec3 mapped(const Affine&, const Vec3&);
/// First `b`, then `a`.
Affine after(const Affine& a, const Affine& b);
double determinant(const Affine&);
/// Nothing sensible where the determinant is 0.
Affine inverse(const Affine&);

/// A closed mesh as cutting reads it: made once for a shape and kept.
class Solid {
 public:
  /// `positions`: three numbers each; `triangles`: three of them each.
  Solid(std::span<const float> positions, std::span<const std::uint32_t> triangles);
  double volume() const { return volume_; }  // signed: above 0 where its triangles face outwards
  /// Of a mesh that is not closed the volume is that of the cones over its triangles from `apex`, the first one's corner; from
  /// elsewhere it is another, by the triangles' area as a vector.
  const Vec3& apex() const { return apex_; }
  const Vec3& area() const { return area_; }
  std::size_t bytes() const;

  struct Triangle {
    std::array<std::uint32_t, 3> corners;
  };
  struct Group {  // triangles near one another
    std::array<float, 3> lo, hi;
    std::uint32_t begin, end;
  };
  std::span<const Group> groups() const { return groups_; }
  std::span<const Triangle> triangles() const { return triangles_; }
  Vec3 point(std::uint32_t i) const { return {points_[3 * i], points_[3 * i + 1], points_[3 * i + 2]}; }
  /// Whether corner `a` comes before `b`: by where they are, so that two triangles order the ends of a shared edge alike.
  bool before(std::uint32_t a, std::uint32_t b) const {
    for (int k = 0; k < 3; ++k)
      if (points_[3 * a + k] != points_[3 * b + k]) return points_[3 * a + k] < points_[3 * b + k];
    return false;
  }

 private:
  std::vector<float> points_;
  std::vector<Triangle> triangles_;
  std::vector<Group> groups_;
  double volume_ = 0;
  Vec3 apex_{}, area_{};
};

/// A mesh of a body.
struct Piece {
  const Solid* solid = nullptr;
  Affine to_cutter{};   // from its own space to the cutter's
};
/// The volume that pieces bound together, in the cutter's space.
double volume(std::span<const Piece>);

/// A body that the cutter cuts. Pieces that meet along an edge have its corners in the very same places; where they don't
/// quite, or the body has a hole, a straight line closes the face there.
struct Part {
  std::vector<Piece> pieces;
  double volume = 0;    // where it stands: of several bodies at one point the smallest has the face, of equal ones the last
  struct Other {        // the other cutters that take part of it away: from this cutter's space to theirs
    schema::CutterShape shape = schema::CutterShape::HalfSpace;
    Affine to_other{};
  };
  std::vector<Other> others;
};

struct Faces {
  std::vector<Vec3> points;                           // in the cutter's space
  std::vector<std::array<float, 3>> normals;          // which look into the cutter
  std::vector<std::uint32_t> triangles;               // three each, front faces seen from inside the cutter
  std::vector<std::uint32_t> ends;                    // per part: the numbers in `triangles` up to and including its own
  bool empty() const { return triangles.empty(); }
};

/// How finely a curved surface is cut into chords and flat pieces, as angles about its axis or middle.
struct Fineness {
  double rim = 0.02;    // of an outline
  double inner = 0.05;  // of the face between
};
Faces faces(schema::CutterShape, std::span<const Part>, const Fineness& = {});

/// Whether `p`, in the cutter's own space, lies inside it.
bool inside(schema::CutterShape, const Vec3& p);

}  // namespace palladion::render::cuts
