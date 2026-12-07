// What a SceneEvaluator derives from its package at creation (scene.h), shared by
// evaluation (scene.cpp) and snapshot realization (frame_snapshot.cpp).
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <utility>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion/eval/morph_bake.h"
#include "palladion/eval/path_ops.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/scene.h"

namespace palladion::eval {

namespace S = palladion::schema;

using Vec4 = std::array<double, 4>;

/// A Value read at an instant: a constant (also a time-independent expression,
/// evaluated once), or an expression of time.
struct ValueSource {
  Vec4 values{};
  std::shared_ptr<const Program> program;  // set when the value varies with time
};

struct ClipEval {
  std::int64_t start = 0, end = 0;  // Flicks, half-open
  bool absolute = true;
  S::ClipContent kind = S::ClipContent::NONE;
  // Tween
  bool from_current = false;
  ValueSource from, to;
  std::shared_ptr<const Program> rate;  // null: linear progress
  // ExprClip: Param 0 = clip-local seconds
  std::shared_ptr<const Program> expr;
  // Spring
  const S::BakedTrackData* baked = nullptr;
  // Fixed for the evaluator: a from_current() Tween's start, and every clip's end value.
  Vec4 start_value{}, end_value{};
};

struct TrackEval {
  S::PropertyId property = S::PropertyId::Translation;
  std::uint32_t components = 0;
  std::vector<ClipEval> clips;
};

/// An ExprIR surface as a kernel resource (snapshot.fbs KernelGeometry).
struct KernelInfo {
  ir::Hash hash;
  std::array<std::uint32_t, 3> outputs{};  // x, y, z in the kernel's graph
  /// The kernel's Time and RuntimeInput leaves in node order: kTimeLeaf, or a slot.
  std::vector<std::uint32_t> leaves;
  std::uint32_t u_samples = 0, v_samples = 0;
  std::array<double, 4> domain{};  // u_min, u_max, v_min, v_max
};
inline constexpr std::uint32_t kTimeLeaf = 0xFFFFFFFFu;

struct NodePrep {
  std::int32_t parent = -1;
  std::vector<std::uint32_t> children;  // in node order
  S::NodeKind kind = S::NodeKind::NONE;
  std::array<ValueSource, kPropertyCount> base{};
  std::array<std::int32_t, kPropertyCount> track{};             // index into tracks, or -1
  S::Embedding embedding = S::Embedding::Screen;                // resolved
  S::RadiometricDomain domain = S::RadiometricDomain::Inherit;  // resolved, or Inherit
  std::int32_t card = -1;  // the in-world card this 2D content lies on (its root node)
  std::uint32_t entity = 0;
  /// The node's layout key poses (package.fbs LayoutBox): frame and origin, by frame.
  std::vector<std::pair<std::int64_t, std::array<double, 2>>> layout;

  // Geometry fixed for the evaluator, with its local bounds.
  NodeGeometry geometry;
  Bounds local_bounds;
  // A ParametricCurve: sampled at evaluation, at the tolerance its world transform
  // gives (scene.cpp). One that does not vary with time keeps its samplings, one
  // per tolerance, in `samplings`.
  std::shared_ptr<const Program> curve;
  bool curve_varies = false;
  double t_min = 0, t_max = 0;
  struct Sampling {
    std::shared_ptr<const EvaluatedPath> path;
    Bounds bounds;  // the path's, held with it: a frame does not rescan it
  };
  struct Samplings {
    std::mutex mutex;
    std::map<int, Sampling> by_exponent;  // tolerance 2^exponent
  };
  std::shared_ptr<Samplings> samplings;
  // A ParametricSurface: its kernel, and its points over (u, v) for its bounds.
  std::shared_ptr<const Program> surface;
  bool surface_varies = false;
  KernelInfo kernel;

  // C3 V2's path operations (path_ops.h), morph (morph_bake.h) and glyph item
  // (glyph_nodes.h); `glyph` is set for a Glyph node.
  PathOpsPrep ops;
  bool morph = false;
  MorphPrep morph_prep;
  bool glyph = false;
  GlyphPrep glyph_prep;

  S::FillRule fill_rule = S::FillRule::NonZero;
  bool double_sided = false;
  S::Projection projection = S::Projection::Perspective;
  S::LightKind light = S::LightKind::Directional;

  bool draws_2d() const {
    return kind == S::NodeKind::Path2D || kind == S::NodeKind::Text || kind == S::NodeKind::Equation ||
           kind == S::NodeKind::Glyph;
  }
};

struct SceneEvaluator::Impl {
  const ir::Container* container = nullptr;  // `verified`, or the caller's when it was Full
  ir::Container verified;
  const S::ScenePackage* pkg = nullptr;
  FrameGrid grid{1, 1};
  std::int64_t duration = 0;
  std::vector<double> inputs;
  Graph graph;
  std::vector<NodePrep> nodes;
  std::vector<std::uint32_t> roots;
  std::vector<TrackEval> tracks;
  std::int32_t camera = -1;  // the first Camera node
  std::array<double, 3> background{};
  std::array<double, 2> frame_size{};
  double curve_tolerance = 0;                             // frame units (scene.cpp)
  std::map<ir::Hash, std::vector<std::uint8_t>> derived;  // kernels
  std::array<bool, kPropertyCount> active{};               // properties evaluation computes (scene.cpp)
  std::vector<const PropertyInfo*> active_rows;            // their rows, in properties() order
  EvaluatedNode blank;  // every property at its unset value: the start of each evaluated node

  EvaluatedScene evaluate(std::int64_t t) const;
};

/// The 2D affine [a b c d e f] of a world matrix's x and y (z dropped).
std::array<double, 6> affine2(const Mat4& m);
Mat4 multiply(const Mat4& a, const Mat4& b);
Mat4 inverse(const Mat4& m);

}  // namespace palladion::eval
