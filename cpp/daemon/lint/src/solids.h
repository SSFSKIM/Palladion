// The solids of a 3D scene at an instant, as triangles in the world and as the camera sees them: what the check of solids
// that go through each other needs (through.h), worked out on the processor from the evaluated scene.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "palladion/eval/mapped_path.h"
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
    if (empty()) return {};
    const V3 middle = point_by(m, (lo + hi) * .5), half = (hi - lo) * .5;
    const V3 reach{std::fabs(m[0]) * half.x + std::fabs(m[4]) * half.y + std::fabs(m[8]) * half.z,
                   std::fabs(m[1]) * half.x + std::fabs(m[5]) * half.y + std::fabs(m[9]) * half.z,
                   std::fabs(m[2]) * half.x + std::fabs(m[6]) * half.y + std::fabs(m[10]) * half.z};
    return {middle - reach, middle + reach};
  }
};

/// The triangles of a surface in its own coordinates: the package's own arrays, or a formula's points at an instant.
class Shape {
 public:
  Shape(std::span<const double> points, std::span<const std::uint32_t> corners, bool clear);
  /// A grid of `across` by `along` points, x, y and z of each of some places in it by `points`: worked out when its triangles
  /// are first asked for; its box is that of a few of them, a little larger.
  struct Place {
    std::uint32_t a, b;
  };
  using Points = std::function<void(std::span<const Place>, std::span<double>)>;
  Shape(std::uint32_t across, std::uint32_t along, Points points);
  Shape(const Shape&) = delete;
  Shape& operator=(const Shape&) = delete;

  /// To be called before anything of the triangles is read; tree() and ahead() do.
  void whole() const;
  std::uint32_t triangles() const { return std::uint32_t(corners_.size() / 3); }
  std::uint32_t corner(std::uint32_t triangle, int k) const { return corners_[3 * std::size_t(triangle) + std::size_t(k)]; }
  V3 point(std::uint32_t i) const { return {points_[3 * std::size_t(i)], points_[3 * std::size_t(i) + 1], points_[3 * std::size_t(i) + 2]}; }
  std::array<V3, 3> triangle(std::uint32_t t) const { return {point(corner(t, 0)), point(corner(t, 1)), point(corner(t, 2))}; }
  const Box3& box() const { return box_; }
  /// Some of its points, the same ones of every shape that has as many: how it changes is told by them.
  std::span<const V3> few() const { return few_; }
  bool clear() const { return clear_; }  // its colours are see-through

  /// Boxes over the triangles that have an area (a formula may hold back a thousand in one point); made when first asked. A node
  /// without triangles of its own has its first child behind it.
  struct Node {
    Box3 box;
    std::uint32_t first = 0, count = 0, second = 0;  // count: 4 at most
  };
  struct Tree {
    std::vector<Node> nodes;
    std::vector<std::uint32_t> order;
  };
  const Tree& tree() const;
  /// Whether a ray in its own coordinates meets it between `least` and `most` times `along`; `faces`: only a triangle that
  /// faces the way the ray goes.
  bool ahead(V3 from, V3 along, double least = 0, double most = 1e300, bool faces = false) const;
  /// No other shape of this process has it.
  std::uint64_t serial() const { return serial_; }

 private:
  std::uint32_t across_ = 0, along_ = 0;
  Points make_;
  mutable std::vector<double> own_points_;
  mutable std::vector<std::uint32_t> own_corners_;
  mutable std::span<const double> points_;
  mutable std::span<const std::uint32_t> corners_;
  Box3 box_;
  std::vector<V3> few_;
  bool clear_ = false;
  std::uint64_t serial_ = 0;
  mutable std::once_flag made_, once_;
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
  const Shape* shape = nullptr;
  eval::Mat4 world{};
  bool two_sided = false;
  bool clear = false;  // one sees through it, or a Cutter opens it: what is left of it is not worked out here
  std::array<V3, 3> triangle(std::uint32_t t) const {
    const auto own = shape->triangle(t);
    return {point_by(world, own[0]), point_by(world, own[1]), point_by(world, own[2])};
  }
};

struct Standing {  // the solids of an instant, by node and row
  std::vector<Solid> solids;
  std::vector<std::shared_ptr<const Shape>> shapes;  // theirs, kept
  const Solid* find(SolidKey key) const {
    const auto at = std::lower_bound(solids.begin(), solids.end(), key, [](const Solid& s, SolidKey k) { return s.key < k; });
    return at != solids.end() && at->key == key ? &*at : nullptr;
  }
};

/// The camera at an instant. Pictures are measured in their own height, from the middle, y up.
struct View {
  V3 eye, right{1, 0, 0}, up{0, 1, 0}, back{0, 0, 1};
  bool perspective = true;
  double half = 0.5;  // of a perspective one: its picture's half height at a distance of 1; else in the world
  double near_clip = 0.01, far_clip = 1e300, aspect = 16. / 9;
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
  /// How large a box of the world is in the picture, as far as it is in it: corner to corner of what it covers there.
  struct Cover {
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    double nearest = 1e300;  // its distance
    double across() const { return x0 < x1 && y0 < y1 ? std::hypot(x1 - x0, y1 - y0) : 0; }
  };
  Cover cover(const Box3& box) const;
};

class Solids {
 public:
  /// Nothing for a scene without surfaces or without a camera.
  static std::optional<Solids> open(const ir::Container& package, const eval::SceneEvaluator& evaluator);

  View view(const eval::EvaluatedScene& scene) const;
  /// Every surface and copy of one that is drawn and that covers `least` of the picture's height or more.
  Standing at(const eval::EvaluatedScene& scene, const View& view, double least) const;
  /// These of them, of any size.
  Standing at(const eval::EvaluatedScene& scene, const std::set<SolidKey>& only) const;

 private:
  Solids(const ir::Container& package, const eval::SceneEvaluator& evaluator);
  std::shared_ptr<const Shape> shape(std::uint32_t node, const eval::EvaluatedScene& scene) const;
  /// What the rows of a Copies have at an instant, but for how they are turned: most copies of many are too small to ask.
  struct Rows {
    struct Row {
      V3 place, size{1, 1, 1};
      std::uint32_t row = 0, which = 0;
    };
    const schema::Copies* copies = nullptr;
    eval::RowTables::Instant instant;
    eval::RowTable::Moment moment;
    std::shared_ptr<const std::vector<Row>> all;
  };
  Rows rows(std::uint32_t copies, const eval::EvaluatedScene& scene, bool all) const;
  bool value(const Rows& at, std::uint32_t column, std::uint32_t row, std::array<double, 4>& out) const;
  std::optional<Rows::Row> row(const Rows& at, std::uint32_t row) const;
  eval::Mat4 placed(const Rows& at, const Rows::Row& row) const;
  Standing at(const eval::EvaluatedScene& scene, const std::set<SolidKey>* only, const View* view, double least) const;
  const eval::SceneEvaluator* evaluator_;
  const schema::Composition* composition_;
  std::int32_t camera_ = -1;
  double aspect_ = 16. / 9;
  std::vector<std::uint32_t> surfaces_;
  std::vector<std::int32_t> copies_;    // by node: the Copies it is a child's part of, or -1
  std::vector<char> cut_;               // by node: a Cutter acts on it
  std::int32_t sky_ = -1;               // the light whose picture the camera sees behind everything
  std::vector<std::uint32_t> child_;    // which child
  std::vector<std::shared_ptr<const eval::RowFormula>> formula_;  // by node: of a surface that is one
  std::optional<eval::RowTables> tables_;
  struct Kept {
    std::mutex lock;
    std::map<ir::Hash, std::shared_ptr<const Shape>> meshes;
    std::map<std::pair<std::uint32_t, std::vector<double>>, std::shared_ptr<const Shape>> formulas;
    std::size_t bytes = 0;  // of them, about
    std::map<std::uint32_t, std::pair<std::vector<ir::Hash>, std::shared_ptr<const std::vector<Rows::Row>>>> rows;  // by Copies: the last worked out, and what decided it
  };
  std::unique_ptr<Kept> kept_;
};

}  // namespace palladion::daemon::lint
