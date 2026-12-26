// What a camera sees of the solids of a scene at a frame: for the build's plan of names (names.cpp). Surfaces as triangles,
// the copies of them for a table's rows, and what cutters take away of them.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "palladion/names/solids.h"
#include "scene_impl.h"

namespace palladion::eval {

using names::Vec2;
using names::Vec3;

inline Vec3 through(const Mat4& m, const Vec3& p) {
  Vec3 out;
  for (std::size_t k = 0; k < 3; ++k) out[k] = m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2] + m[12 + k];
  return out;
}
inline Vec3 between(const Vec3& a, const Vec3& b, double k) { return {a[0] + k * (b[0] - a[0]), a[1] + k * (b[1] - a[1]), a[2] + k * (b[2] - a[2])}; }
inline double span_of(const Vec3& a, const Vec3& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
inline bool shows(const EvaluatedNode& n) { return n.visible && n.opacity > 0; }

/// What is taken of the scene at many instants: only that is evaluated there, with what it waits for. What is read and
/// was not named is blank; bake_names' self-check finds that.
class Takes {
 public:
  /// `whole`: every scene is evaluated whole, whatever is named.
  explicit Takes(const SceneEvaluator::Impl& e, bool whole) : e_(e), whole_(whole) {}
  void place(std::uint32_t node);  // where it is, whether it shows and how much
  void value(std::uint32_t node, schema::PropertyId property);
  void inputs(std::uint32_t node);  // the reads of its formulas (Impl::taken_by)
  /// The scene at a frame, right in what is taken and what that waits for.
  std::shared_ptr<const EvaluatedScene> at(std::int64_t frame) const;
  /// Once all is named, before the first `at`.
  void ready();

 private:
  void take(std::uint32_t node, EvalStep::Kind kind, schema::PropertyId property = schema::PropertyId::Translation);
  const SceneEvaluator::Impl& e_;
  bool whole_;
  std::vector<std::uint32_t> from_, steps_;  // in ReadGraph::order, and in Impl::order
};

/// A camera at an instant.
struct Eye {
  Vec3 at{};
  Mat4 view{};
  double lens = 0;  // the frame's units for one across, one ahead; of an orthographic one, for one across
  bool flat = false;
  Vec2 shift{};  // by how much its lens moves the picture
  /// x and y in the frame, and how far ahead.
  std::array<double, 3> sees(const Vec3& p) const {
    const Vec3 q = through(view, p);
    const double k = flat ? lens : lens / std::max(-q[2], 1e-9);
    return {q[0] * k + shift[0], q[1] * k + shift[1], -q[2]};
  }
  /// Where the ray to `p` starts.
  Vec3 from(const Vec3& p) const {
    if (!flat) return at;
    const double ahead = -through(view, p)[2];
    return {p[0] + view[2] * ahead, p[1] + view[6] * ahead, p[2] + view[10] * ahead};
  }
};

/// A point of a thing, in the space of its node; of a copied surface, on the copy of one row.
struct Spot {
  std::uint32_t node = 0;
  Vec3 at{};
  double size = 0;          // of the thing it is on, in the world: about it, that thing's own skin hides nothing
  std::int32_t copied = -1;  // of a copied surface: its index among the surfaces
  std::uint32_t row = 0;
  bool within = false;  // not on its surface: it is seen where what is seen there is the thing's own
};

/// What a leader leads to, as rays are asked for it.
struct Part {
  std::vector<std::uint32_t> own;  // surfaces, by their index; none for a point of the world
  std::vector<char> is_own;        // of all of those
  std::int32_t copy = -1;          // of these, which are copied: the one row that is meant, not all
};

class Seeing {
 public:
  using Each = std::function<void(std::size_t, const std::function<void(std::size_t)>&)>;
  /// `takes`: what else is taken of a frame's scene.
  Seeing(const SceneEvaluator& evaluator, Takes takes, const Each& each);

  struct Cut {  // a cutter that acts: into its own space, where it is a half space, a box, a ball or a cylinder
    std::uint32_t node;
    schema::CutterShape shape;
    Mat4 inside;
  };
  /// The copies of a surface, in the space of their Copies.
  struct Placed {
    std::vector<ir::Hash> rows;    // what decides them
    Mat4 below{};
    std::vector<Mat4> at, inside;  // of each row, from the surface's own space and into it; not a number where it isn't there
    std::vector<Vec3> origin;      // where the row puts what is copied
    names::Crowd crowd;
  };
  /// What bounds a body, each with the way into its own space.
  using Bounds = std::vector<std::pair<std::shared_ptr<const names::Solid>, Mat4>>;
  struct Inner {
    Bounds bounds;
    std::vector<Cut> cuts;
  };
  struct Barrier {
    std::uint32_t surface = 0;
    double lets_by = 0;
    std::shared_ptr<const names::Solid> body;
    Mat4 inside{};  // into its own space; of copies into their Copies' space
    std::shared_ptr<const Placed> copies;
    std::vector<Cut> cuts;
    Bounds bounds;       // of a cut body: all surfaces that bound it together
    double volume = 0;   // and what they hold, in the world
    std::vector<std::shared_ptr<const Inner>> inner;  // the smaller cut bodies: where one of those lies, the face is its
  };
  /// A frame.
  struct Now {
    std::shared_ptr<const EvaluatedScene> scene;  // as Takes has it
    Eye eye;
    std::vector<std::shared_ptr<const Placed>> copies;  // of each surface; null for one that isn't copied, or for too many
    std::vector<Barrier> walls;                         // the surfaces that show, those that hide most first
  };
  Now now(std::int64_t frame) const;

  std::size_t count() const { return things_.size(); }
  /// The surfaces at or below a node.
  std::vector<std::uint32_t> below(std::uint32_t node) const;
  /// Where a point is; not a number where its row isn't there.
  Vec3 where(const Now& now, const Spot& s) const;
  /// How much the copies that a point is on are enlarged by what holds them.
  double grown_by(const Now& now, const Spot& s) const;
  /// Whether a cutter took it away.
  bool taken(const Now& now, const Spot& s, const Vec3& at) const;
  /// Whether it is seen, now at `to`.
  bool open(const Now& now, const Part& part, const Spot& s, const Vec3& to) const;

  /// The first point of anything on the way that lets less than half of the light by, and how far along it is.
  struct Hit {
    Spot spot;
    double share = 1;
  };
  std::optional<Hit> first(const Now& now, const Vec3& from, const Vec3& to) const;

  /// The corners of the box about surfaces, in the world; the first beyond the second for none.
  /// `copy`: of copied ones only that row's.
  std::pair<Vec3, Vec3> box(const Now& now, const std::vector<std::uint32_t>& surfaces, std::int32_t copy = -1) const;
  /// Points over surfaces, each by its share of the whole area, and how far one is from the next. `ends`: and their
  /// farthest ones.
  std::vector<Spot> strewn(const Now& now, const std::vector<std::uint32_t>& surfaces, std::size_t count, bool ends, double& spacing, std::int32_t copy = -1) const;
  /// A point of the world as one of the copy of a row, by a surface of it.
  Spot of_copy(const Now& now, std::uint32_t surface, std::uint32_t row, const Vec3& at) const;
  /// Points on the faces that cutters leave of surfaces, about `count` of them.
  std::vector<Spot> on_faces(const Now& now, const std::vector<std::uint32_t>& surfaces, std::size_t count) const;

 private:
  struct Thing {
    std::uint32_t node = 0;
    std::shared_ptr<const names::Solid> still;   // null for one whose points change
    std::shared_ptr<const Placed> copies;        // of one that is copied, as they stand when the scene begins
    bool too_many = false;
    std::vector<std::uint32_t> bounds;           // of a body: the surfaces that bound it, by index, itself first
  };
  Eye eye(const EvaluatedScene& scene) const;
  std::shared_ptr<const names::Solid> solid(std::uint32_t k, const EvaluatedScene& scene) const;
  std::vector<Cut> cuts(std::uint32_t node, const EvaluatedScene& scene) const;
  std::vector<ir::Hash> rows_key(std::uint32_t copies, const EvaluatedScene& scene) const;
  std::shared_ptr<const Placed> place(std::uint32_t k, const EvaluatedScene& scene, std::vector<ir::Hash> key) const;
  std::shared_ptr<const Placed> placed(std::uint32_t k, const EvaluatedScene& scene) const;
  Mat4 below_copies(std::uint32_t k, const EvaluatedScene& scene) const;

  const SceneEvaluator& evaluator_;
  const SceneEvaluator::Impl& e_;
  Takes takes_;
  std::vector<Thing> things_;
};

}  // namespace palladion::eval
