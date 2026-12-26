// The solids of a 3D scene at an instant, as triangles in the world and as the camera sees them: what the check of solids
// that go through each other needs (through.h), worked out on the processor from the evaluated scene.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/tables.h"
#include "palladion/ir/container.h"

namespace palladion::daemon::lint {

struct V3 {
  double x = 0, y = 0, z = 0;
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
inline double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double length(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 unit(V3 a) {
  const double l = length(a);
  return l > 0 ? a * (1 / l) : a;
}
inline V3 point_by(const eval::Mat4& m, V3 p) {
  return {m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12], m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
          m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]};
}
inline V3 way_by(const eval::Mat4& m, V3 p) {
  return {m[0] * p.x + m[4] * p.y + m[8] * p.z, m[1] * p.x + m[5] * p.y + m[9] * p.z, m[2] * p.x + m[6] * p.y + m[10] * p.z};
}
eval::Mat4 times(const eval::Mat4& a, const eval::Mat4& b);
double volume_of(const eval::Mat4& m);  // the determinant of its linear part
std::optional<eval::Mat4> inverse_of(const eval::Mat4& m);

struct Box3 {
  V3 lo{1e300, 1e300, 1e300}, hi{-1e300, -1e300, -1e300};
  void add(V3 p) {
    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
    hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
  }
  bool empty() const { return !(lo.x <= hi.x); }
  double across() const { return empty() ? 0 : length(hi - lo); }
  bool meets(const Box3& o, double within = 0) const {
    return lo.x <= o.hi.x + within && o.lo.x <= hi.x + within && lo.y <= o.hi.y + within && o.lo.y <= hi.y + within &&
           lo.z <= o.hi.z + within && o.lo.z <= hi.z + within;
  }
  V3 corner(int k) const { return {k & 1 ? hi.x : lo.x, k & 2 ? hi.y : lo.y, k & 4 ? hi.z : lo.z}; }
  Box3 by(const eval::Mat4& m) const {
    Box3 out;
    if (!empty())
      for (int k = 0; k < 8; ++k) out.add(point_by(m, corner(k)));
    return out;
  }
};

/// The triangles of a surface in its own coordinates: the package's own arrays, or a formula's points at an instant.
class Shape {
 public:
  Shape(std::span<const double> points, std::span<const std::uint32_t> corners, bool clear);
  Shape(std::vector<double> points, std::vector<std::uint32_t> corners);
  Shape(const Shape&) = delete;
  Shape& operator=(const Shape&) = delete;

  std::uint32_t triangles() const { return std::uint32_t(corners_.size() / 3); }
  std::uint32_t corner(std::uint32_t triangle, int k) const { return corners_[3 * std::size_t(triangle) + std::size_t(k)]; }
  V3 point(std::uint32_t i) const { return {points_[3 * std::size_t(i)], points_[3 * std::size_t(i) + 1], points_[3 * std::size_t(i) + 2]}; }
  std::array<V3, 3> triangle(std::uint32_t t) const { return {point(corner(t, 0)), point(corner(t, 1)), point(corner(t, 2))}; }
  std::span<const double> points() const { return points_; }
  const Box3& box() const { return box_; }
  bool clear() const { return clear_; }  // its colours are see-through

  /// Boxes over the triangles; made when first asked. A node without triangles of its own has its first child behind it.
  struct Node {
    Box3 box;
    std::uint32_t first = 0, count = 0, second = 0;
  };
  struct Tree {
    std::vector<Node> nodes;
    std::vector<std::uint32_t> order;
  };
  const Tree& tree() const;
  /// Whether a ray in its own coordinates meets it anywhere ahead.
  bool ahead(V3 from, V3 along) const;

 private:
  void measure();
  std::vector<double> own_points_;
  std::vector<std::uint32_t> own_corners_;
  std::span<const double> points_;
  std::span<const std::uint32_t> corners_;
  Box3 box_;
  bool clear_ = false;
  mutable std::once_flag once_;
  mutable Tree tree_;
};

/// A surface, or a copy of one: its node, and the row of its Copies' table.
struct SolidKey {
  std::uint32_t node = 0, row = kNoRow;
  static constexpr std::uint32_t kNoRow = 0xFFFFFFFFu;
  auto operator<=>(const SolidKey&) const = default;
};
struct Solid {
  SolidKey key;
  std::shared_ptr<const Shape> shape;
  eval::Mat4 world{};
  bool two_sided = false;
  bool clear = false;  // one sees through it
  std::array<V3, 3> triangle(std::uint32_t t) const {
    const auto own = shape->triangle(t);
    return {point_by(world, own[0]), point_by(world, own[1]), point_by(world, own[2])};
  }
};

/// The camera at an instant. Pictures are measured in their own height, from the middle, y up.
struct View {
  V3 eye, right{1, 0, 0}, up{0, 1, 0}, back{0, 0, 1};
  bool perspective = true;
  double half = 0.5;  // of a perspective one: its picture's half height at a distance of 1; else in the world
  double near_clip = 0.01, aspect = 16. / 9;
  std::array<double, 2> shift{};
  struct Seen {
    double x, y, depth;
  };
  Seen see(V3 p) const {
    const V3 q = p - eye;
    const double depth = -dot(q, back), tall = 2 * (perspective ? half * depth : half);
    return {dot(q, right) / tall + shift[0], dot(q, up) / tall + shift[1], depth};
  }
  /// The height of the picture at that distance, in the world.
  double tall(double depth) const { return 2 * (perspective ? half * std::max(depth, near_clip) : half); }
};

class Solids {
 public:
  /// Nothing for a scene without surfaces or without a camera.
  static std::optional<Solids> open(const ir::Container& package, const eval::SceneEvaluator& evaluator);

  View view(const eval::EvaluatedScene& scene) const;
  /// Every surface and copy of one that is drawn, or `only` these of them, by node and row.
  std::vector<Solid> at(const eval::EvaluatedScene& scene, const std::set<SolidKey>* only = nullptr) const;

 private:
  Solids(const ir::Container& package, const eval::SceneEvaluator& evaluator);
  std::shared_ptr<const Shape> shape(std::uint32_t node, const eval::EvaluatedScene& scene) const;
  const eval::SceneEvaluator* evaluator_;
  const schema::Composition* composition_;
  std::int32_t camera_ = -1;
  double aspect_ = 16. / 9;
  std::vector<std::uint32_t> surfaces_;
  std::vector<std::int32_t> copies_;    // by node: the Copies it is a child's part of, or -1
  std::vector<std::uint32_t> child_;    // which child
  std::vector<std::shared_ptr<const eval::Program>> formula_;
  std::optional<eval::RowTables> tables_;
  struct Kept {
    std::mutex lock;
    std::map<ir::Hash, std::shared_ptr<const Shape>> meshes;
    std::map<std::pair<std::uint32_t, std::vector<double>>, std::shared_ptr<const Shape>> formulas;
  };
  std::unique_ptr<Kept> kept_;
};

/// What the camera sees, small: at each pixel the nearest solid, its triangle, and how near it is.
class Glance {
 public:
  static constexpr int kHeight = 270;
  explicit Glance(const View& view);
  /// `index` is the solid's own, which `at` gives back.
  void draw(const Solid& solid, std::uint32_t index);

  struct Pixel {
    float near = -3e38f;  // larger is nearer: 1 / distance, or minus the distance of a camera without perspective
    std::uint32_t solid = 0xFFFFFFFFu, triangle = 0;
  };
  int width() const { return width_; }
  const Pixel& at(int x, int y) const { return pixels_[std::size_t(y) * std::size_t(width_) + std::size_t(x)]; }
  /// Whether one of two solids is what one sees at a point of the world, or right beside it.
  bool shows(V3 point, std::uint32_t a, std::uint32_t b) const;
  /// Pairs of solids that seem to cross where they lie side by side in the picture, each carried on past its last pixel
  /// going behind the other, and at how many places.
  std::map<std::pair<std::uint32_t, std::uint32_t>, int> crossings(std::span<const Solid> solids) const;

 private:
  void triangle(const std::array<V3, 3>& p, bool two_sided, bool mirrored, std::uint32_t solid, std::uint32_t index);
  V3 camera(V3 world) const;  // right, up and forward of the eye
  View view_;
  int width_;
  std::vector<Pixel> pixels_;
  std::vector<V3> corners_;  // of the solid being drawn
};

}  // namespace palladion::daemon::lint
