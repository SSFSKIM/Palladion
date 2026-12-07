// What a SceneEvaluator derives from its package at creation (scene.h), shared by
// evaluation (scene.cpp) and snapshot realization (frame_snapshot.cpp).
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion/eval/morph_bake.h"
#include "palladion/eval/path_ops.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/scene.h"

namespace palladion::eval {

namespace S = palladion::schema;

using Vec4 = std::array<double, 4>;

/// A Value read at an instant: a constant (also a time-independent expression,
/// evaluated once), or an expression of time.
struct ValueSource {
  Vec4 values{};
  std::shared_ptr<const Program> program;  // set when the value varies with time or reads
  bool reads = false;                      // it reads another node (C3 AD6)
};

/// A clip's start and end values, computed once when first asked: for a clip whose
/// values read another node, which only the evaluator can take at its instants.
/// Computing them never re-enters this flag: end_of runs only steps strictly before
/// the clip's own in the order, and its predecessor clips on the same track, and
/// read_graph (reads.cpp) refuses at creation, as EXPR_READ_CYCLE, any reads that
/// would make a step wait on itself, so every such chain ends.
struct LazyEnds {
  std::once_flag once;
  Vec4 start{}, end{};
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
  // Fixed for the evaluator: a from_current() Tween's start, and every clip's end value;
  // or, when `lazy` is set, the evaluator's to compute (SceneEvaluator::Impl::end_of).
  Vec4 start_value{}, end_value{};
  bool reads = false;            // its own values read another node
  std::int32_t pred = -1;        // the clip a from_current() start reads, or -1 for the base
  std::shared_ptr<LazyEnds> lazy;
};

struct TrackEval {
  std::uint32_t node = 0;
  std::size_t step = 0;  // its property's step in SceneEvaluator::Impl::order
  S::PropertyId property = S::PropertyId::Translation;
  std::uint32_t components = 0;
  std::vector<ClipEval> clips;
};

/// An ExprIR surface as a kernel resource (snapshot.fbs KernelGeometry).
struct KernelInfo {
  ir::Hash hash;
  std::array<std::uint32_t, 3> outputs{};  // x, y, z in the kernel's graph
  /// The kernel's Time, RuntimeInput and Read leaves in node order: kTimeLeaf, a
  /// slot, or kReadLeaf | the read's index (C3 AD6).
  std::vector<std::uint32_t> leaves;
  std::uint32_t u_samples = 0, v_samples = 0;
  std::array<double, 4> domain{};  // u_min, u_max, v_min, v_max
};
inline constexpr std::uint32_t kTimeLeaf = 0xFFFFFFFFu;
inline constexpr std::uint32_t kReadLeaf = 0x80000000u;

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
  const S::PathData* path_data = nullptr;  // a PathResource's points, for box reads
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
  EvaluatedNode blank;  // every property at its unset value: the start of each evaluated node

  // Reads (C3 AD6, reads.h): the steps in order, what each read reads, and which
  // reads share a box (one subtree walk serves them all).
  struct ReadEntry {
    std::uint32_t node = 0;
    S::ReadChannel channel = S::ReadChannel::Property;
    S::PropertyId property = S::PropertyId::Translation;
    std::uint32_t component = 0;
  };
  std::vector<EvalStep> order;
  std::vector<ReadEntry> read_entries;
  std::map<std::pair<std::uint32_t, S::ReadChannel>, std::vector<std::uint32_t>> read_boxes;
  std::vector<std::vector<std::uint32_t>> children;

  EvaluatedScene evaluate(std::int64_t t) const;
  /// The scene at `t` with only the first `stop` steps of `order` run.
  EvaluatedScene run(std::int64_t t, std::size_t stop) const;
  /// Takes the values of the reads `step` waits for into `scene`.
  void take_reads(const EvalStep& step, EvaluatedScene& scene) const;
  /// The read values at `t` that step `step` of `order` takes.
  std::vector<double> reads_before(std::int64_t t, std::size_t step) const;
  /// A clip's start (from the current value) and end values, lazy ones computed once.
  const Vec4& start_of(const TrackEval& tr, const ClipEval& c) const;
  const Vec4& end_of(const TrackEval& tr, const ClipEval& c) const;
};

/// The 2D affine [a b c d e f] of a world matrix's x and y (z dropped).
std::array<double, 6> affine2(const Mat4& m);
Mat4 multiply(const Mat4& a, const Mat4& b);
Mat4 inverse(const Mat4& m);

}  // namespace palladion::eval
