#include "field_kernel.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/sent_light.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <unordered_map>

#include "palladion/eval/bake.h"
#include "palladion/eval/copies.h"
#include "palladion/eval/finish.h"
#include "palladion/eval/plot.h"
#include "palladion/eval/resources.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/scales.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/tracks.h"
#include "palladion/eval/validate.h"
#include "palladion/ir/named.h"
#include "palladion/eval/view_scene.h"
#include "palladion/ir/light.h"
#include "palladion/ir/picture_file.h"
#include "equal_steps.h"
#include "node_marks.h"
#include "polyline.h"
#include "formulas.h"
#include "frame_light.h"
#include "own_time.h"
#include "scene_impl.h"
#include "palladion/eval/wide_selection.h"
#include "time_changes.h"

namespace palladion::eval {

// ------------------------------------------------------------------ matrices

Mat4 multiply(const Mat4& a, const Mat4& b) {
  Mat4 out{};
  for (int c = 0; c < 4; ++c)
    for (int r = 0; r < 4; ++r) {
      double s = 0;
      for (int k = 0; k < 4; ++k) s = s + (a[k * 4 + r] * b[c * 4 + k]);
      out[c * 4 + r] = s;
    }
  return out;
}

Mat4 inverse(const Mat4& m) {
  // Cofactors (the classic expansion); a singular matrix gives non-finite entries.
  Mat4 inv{};
  inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] +
           m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
  inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] -
           m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
  inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] +
           m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
  inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] -
            m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
  inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] -
           m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
  inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] +
           m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
  inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] -
           m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
  inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] +
            m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
  inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] -
           m[13] * m[3] * m[6];
  inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] -
           m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
  inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] +
            m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
  inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] -
            m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
  inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] +
           m[9] * m[3] * m[6];
  inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] -
           m[8] * m[3] * m[6];
  inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] +
            m[8] * m[3] * m[5];
  inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] -
            m[8] * m[2] * m[5];
  const double det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
  for (double& v : inv) v = v / det;
  return inv;
}

std::array<double, 6> affine2(const Mat4& m) { return {m[0], m[1], m[4], m[5], m[12], m[13]}; }

Bounds world_bounds(const Bounds& local, const Mat4& m) {
  Bounds out;
  if (local.empty()) return out;
  for (int j = 0; j < 3; ++j) {
    double lo = 0, hi = 0;
    for (int k = 0; k < 3; ++k) {
      const double c = m[k * 4 + j];
      if (c > 0) {
        lo = lo + c * local.min[k];
        hi = hi + c * local.max[k];
      } else if (c < 0) {
        lo = lo + c * local.max[k];
        hi = hi + c * local.min[k];
      }
    }
    out.min[j] = lo + m[12 + j];
    out.max[j] = hi + m[12 + j];
  }
  return out;
}

namespace {
std::atomic<bool> g_curve_reuse{true};
std::atomic<std::uint64_t> g_curve_samplings{0};  // curve_samplings
std::atomic<std::uint64_t> g_curves_cut{0};       // curves_cut
}  // namespace

void set_curve_reuse(bool on) { g_curve_reuse.store(on, std::memory_order_relaxed); }
std::uint64_t curve_samplings() { return g_curve_samplings.load(std::memory_order_relaxed); }
std::uint64_t curves_cut() { return g_curves_cut.load(std::memory_order_relaxed); }

namespace {
/// sample_curve, counted (curve_samplings); cut as `at` says, where it is given.
EvaluatedPath counted_sample(const Program& program, double t0, double t1, std::span<const double> reads,
                             double tolerance, std::span<const double> cuts, CurveForm form,
                             std::vector<double>* params = nullptr, const CurveCuts* at = nullptr) {
  g_curve_samplings.fetch_add(1, std::memory_order_relaxed);
  if (at) {
    if (auto drawn = draw_cuts(program, t0, t1, *at, reads, params)) return std::move(*drawn);
    if (params) params->clear();
  }
  return sample_curve(program, t0, t1, 0, reads, tolerance, params, cuts, form);
}
/// Cubics, but where what is made of the curve counts or moves its vertices: a warp carries a path's
/// control points and is as fine as they lie, and Manim's dashes of unequal lengths are shares of the
/// number of its pieces.
CurveForm curve_form(const SceneEvaluator::Impl& e, const NodePrep& p, const SourcePrep& from) {
  const bool counts = from.ops.dash && from.ops.manim && !from.ops.manim_dash.equal_lengths;
  return e.curves_in_lines || counts || p.track[std::size_t(S::PropertyId::Geometry)] >= 0 ? CurveForm::Lines
                                                                                           : CurveForm::Cubics;
}
/// Whether a curve's trim is measured on its parameter: it cuts the sampling, which then keeps each vertex's parameter
/// (path_ops.h apply_curve_ops).
bool by_parameter(const SourcePrep& p) { return p.ops.any && p.ops.mode == curve::TrimMode::Proportion; }
/// A sampling's distances (EvaluatedPath::Loose), from the curve's units into shares of the frame's
/// height: `tolerance` is 2^-16 of it there, or down to half that (run_geometry's power of two).
/// Read from the tolerance alone, never from the scale, which other frames that share the sampling
/// do not.
void in_frames(EvaluatedPath& path, double tolerance) {
  path.loose.bound = path.loose.bound / tolerance * 0x1p-16;
  path.loose.seen = path.loose.seen / tolerance * 0x1p-16;
}
}  // namespace

PathRefusal path_refusal(EvaluatedPath::Refusal why, std::int64_t time) {
  const std::string at = "t = " + std::to_string(time) + " Flicks";
  switch (why) {
    case EvaluatedPath::Refusal::TrimUnderWarp:
      return {ir::code("PLOT_TRIM_UNDER_WARP"), "its curve's trim is partial under a warp at " + at +
                                          ": the trim is measured on the curve's parameter, which this evaluator "
                                          "does not keep through a warp"};
    case EvaluatedPath::Refusal::Dashes:
      return {ir::code("PLOT_UNRESOLVED"), "it has more than the 2^20 dashes a path may have at " + at};
    case EvaluatedPath::Refusal::Unresolved: break;
  }
  return {ir::code("PLOT_UNRESOLVED"), "its curve was not resolved within the sampling limits at " + at};  // drawn, never refused
}

namespace {

constexpr Mat4 kIdentity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

/// T * R * Rz(angle) * K * S from the node's evaluated properties (package.fbs), its rotation at unit length (evaluate).
Mat4 local_transform(const EvaluatedNode& n) {
  const Vec4& t = n[S::PropertyId::Translation];
  const Linear linear = linear_part(n[S::PropertyId::Rotation], n[S::PropertyId::Angle][0], n[S::PropertyId::Skew],
                                    n[S::PropertyId::Scale]);
  Mat4 m = kIdentity;
  for (int row = 0; row < 3; ++row)
    for (int col = 0; col < 3; ++col) m[col * 4 + row] = linear[row][col];
  m[12] = t[0];
  m[13] = t[1];
  m[14] = t[2];
  return m;
}

void extend(Bounds& b, double x, double y, double z) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;
  b.min = {std::min(b.min[0], x), std::min(b.min[1], y), std::min(b.min[2], z)};
  b.max = {std::max(b.max[0], x), std::max(b.max[1], y), std::max(b.max[2], z)};
}

Bounds path_bounds(const EvaluatedPath& p) {
  Bounds b;
  for (std::size_t i = 0; i + 1 < p.points.size(); i += 2) extend(b, p.points[i], p.points[i + 1], 0);
  return b;
}

/// Whether some instant may draw the node cut to the box about the view (curve_clip.h; by the snapshot alone,
/// frame_snapshot.cpp drawn_path), fixed at preparation: Screen content that can draw a plot (SourcePrep::clips) and does
/// not show a fill all along. NodePrep::clipped says whether an instant does. A trimmed curve is cut too: after the trim,
/// which is taken on the whole curve and so does not slide (curve_clip.h).
bool clips_curve(const NodePrep& p) {
  if (p.part == S::Part::Clip) return false;  // its fill region is what it is for
  const ValueSource& fill = p.base[std::size_t(S::PropertyId::FillOpacity)];
  const bool filled = p.track[std::size_t(S::PropertyId::FillOpacity)] < 0 && !fill.program && !fill.reads && fill.values[0] > 0;
  return p.embedding == S::Embedding::Screen && !filled && p.any_source([](const SourcePrep& s) { return s.clips(); });
}

// ------------------------------------------------------------------ curves

/// An enclosure of a parametric surface over its whole domain, by the interval evaluator. `named`: the reads its program
/// has, a few of the thousands a scene can hold.
Bounds surface_bounds(const Program& surface, const KernelInfo& k, double seconds,
                      std::span<const double> reads = {}, std::span<const std::uint32_t> named = {}) {
  thread_local std::vector<Interval> points;
  if (points.size() < reads.size()) points.resize(reads.size());
  for (std::uint32_t r : named) points[r] = Interval::point(reads[r]);
  const std::span<const Interval> rd = std::span(points).first(reads.size());
  const Interval params[2] = {Interval::of(std::min(k.domain[0], k.domain[1]), std::max(k.domain[0], k.domain[1])),
                              Interval::of(std::min(k.domain[2], k.domain[3]), std::max(k.domain[2], k.domain[3]))};
  Interval xyz[3];
  surface.evaluate(Box{Interval::point(seconds), params, rd}, std::span<Interval>(xyz, 3));
  Bounds b;
  if (!xyz[0].empty() && !xyz[1].empty() && !xyz[2].empty()) {
    b.min = {xyz[0].lo, xyz[1].lo, xyz[2].lo};
    b.max = {xyz[0].hi, xyz[1].hi, xyz[2].hi};
  }
  return b;
}

/// Where a bend takes a box: about where it takes each of its eighths, which is closer than about the whole at once, where the
/// bend reads a coordinate more than once. `stays`: of a mesh, whose points stay where it gives no finite place.
/// `more`: of one that reads a copy's row, what lies between which each number of it does (NodePrep::form_values).
Bounds bent_bounds(const Program& bend, const Bounds& b, bool stays, std::span<const Interval> more, double seconds, std::span<const double> reads = {}, std::span<const std::uint32_t> named = {}) {
  thread_local std::vector<Interval> points;
  if (points.size() < reads.size()) points.resize(reads.size());
  for (std::uint32_t r : named) points[r] = Interval::point(reads[r]);
  const std::span<const Interval> rd = std::span(points).first(reads.size());
  Bounds out;
  if (b.empty()) return out;
  const auto hold = [&](const Interval (&in)[3]) {
    for (int k = 0; k < 3; ++k) out.min[k] = std::min(out.min[k], in[k].lo), out.max[k] = std::max(out.max[k], in[k].hi);
  };
  thread_local std::vector<Interval> params;
  params.assign(3, {}), params.insert(params.end(), more.begin(), more.end());
  for (int part = 0; part < 8; ++part) {
    Interval at[3], to[3];
    bool again = false;  // along a side of no length there is one half
    for (int k = 0; k < 3; ++k) {
      const double middle = b.min[k] + (b.max[k] - b.min[k]) / 2;
      again |= (part >> k & 1) != 0 && !(b.max[k] > b.min[k]);
      at[k] = b.max[k] > b.min[k] ? (part >> k & 1) != 0 ? Interval::of(middle, b.max[k]) : Interval::of(b.min[k], middle) : Interval::of(b.min[k], b.max[k]);
    }
    if (again) continue;
    std::copy_n(at, 3, params.begin());
    bend.evaluate(Box{Interval::point(seconds), params, rd}, std::span<Interval>(to, 3));
    if (stays && std::ranges::any_of(to, [](const Interval& v) { return v.empty() || v.may_be_nan || !std::isfinite(v.lo) || !std::isfinite(v.hi); })) hold(at);
    if (!to[0].empty() && !to[1].empty() && !to[2].empty()) hold(to);
  }
  return out;
}

// ------------------------------------------------------------------ preparation

class Preparer {
 public:
  /// `unmasked`: EvaluatorOptions::unmasked.
  Preparer(SceneEvaluator::Impl& e, ir::Diagnostics& d, bool unmasked) : e_(e), d_(d), unmasked_(unmasked) {}

  bool run();

 private:
  bool invalid(std::string message, std::int32_t node = -1) {
    add(ir::code("PACKAGE_INVALID"), std::move(message), node);
    return false;
  }
  bool unsupported(std::string message, std::int32_t node) {
    add(ir::code("EVAL_UNSUPPORTED"), std::move(message), node);
    return false;
  }
  void add(const ir::DiagnosticCode& code, std::string message, std::int32_t node) {
    ir::Diagnostic& diag = d_.add(code, std::move(message));
    if (node >= 0 && comp_ && comp_->nodes() && std::uint32_t(node) < comp_->nodes()->size()) {
      const S::Node& n = *comp_->nodes()->Get(std::uint32_t(node));
      diag.node_id = n.id();
      if (const auto* p = n.provenance()) {
        if (p->file()) diag.file = p->file()->str();
        diag.line = p->line();
      }
    }
  }
  std::string node_name(std::uint32_t i) const {
    return ir::named(*comp_->nodes()->Get(i), i);
  }

  /// A resource the package names: its bytes, verified as a FlatBuffer of root T.
  template <class T>
  const T* resource(const S::ResourceRef* ref, const char* what, std::uint32_t node, ir::Hash* hash = nullptr) {
    if (ref == nullptr || ref->index() >= e_.container->resources.size()) {
      invalid(node_name(node) + ": its " + std::string(what) + " resource is missing or out of range",
              std::int32_t(node));
      return nullptr;
    }
    const auto bytes = e_.container->resource(ref->index());
    flatbuffers::Verifier verifier(bytes.data(), bytes.size());
    if (!verifier.VerifyBuffer<T>(nullptr)) {
      invalid(node_name(node) + ": its " + std::string(what) + " resource is not a " + T::GetFullyQualifiedName() +
                  " buffer",
              std::int32_t(node));
      return nullptr;
    }
    const T* data = flatbuffers::GetRoot<T>(bytes.data());
    if (hash) *hash = e_.container->resources[ref->index()].hash;
    if constexpr (std::is_same_v<T, S::ImageData>)
      if (hash && data->file()) *hash = ir::picture_file_name(*hash), e_.picture_files.emplace(*hash, ref->index());
    return data;
  }

  using Named = std::function<std::string()>;  // what a message names, put together only for one
  std::shared_ptr<const Program> compile(std::span<const std::uint32_t> outputs, std::uint32_t params,
                                         const Named& what, std::int32_t node, bool drawn = false) {
    // `drawn`: the frame's own programs work it out, and this one only what bounds it.
    if (!drawn && made(outputs)) {
      unsupported(what() + ": it reads a column that a shader makes, whose numbers only a frame's own shaders, surfaces and rows know; they are the card's alone", node);
      return nullptr;
    }
    // A package's clips share many expressions, a rate above all: each is compiled once.
    std::shared_ptr<const Program>& known = programs_[{params, {outputs.begin(), outputs.end()}}];
    if (known) return known;
    std::string error;
    auto p = Program::compile(e_.graph, outputs, params, error, facts_);
    if (!p) {
      invalid(what() + ": " + error, node);
      return nullptr;
    }
    return known = std::make_shared<const Program>(std::move(*p));
  }
  bool made(std::span<const std::uint32_t> outputs) const {
    for (std::uint32_t o : outputs)
      if (o < facts_.size() && facts_[o].made) return true;
    return false;
  }
  /// Whether the value changes with time, or reads another node (whose value only an
  /// evaluation at an instant gives).
  bool varies(std::span<const std::uint32_t> outputs) const {
    for (std::uint32_t o : outputs)
      if (o < facts_.size() && (facts_[o].has_time || facts_[o].has_read)) return true;
    return false;
  }
  /// Whether the value reads time, itself or through a read (K1.e); taken as so when
  /// the reads are malformed.
  bool timed(std::span<const std::uint32_t> outputs) const {
    if (!through_) return true;
    for (std::uint32_t o : outputs)
      if (o < through_->size() && (*through_)[o].has_time) return true;
    return false;
  }
  /// Whether the value has a Time leaf of its own (time through a read is the read's value).
  bool own_time(std::span<const std::uint32_t> outputs) const {
    for (std::uint32_t o : outputs)
      if (o < facts_.size() && facts_[o].has_time) return true;
    return false;
  }
  bool reads(std::span<const std::uint32_t> outputs) const {
    for (std::uint32_t o : outputs)
      if (o < facts_.size() && facts_[o].has_read) return true;
    return false;
  }
  /// Whether a warp's map is the same at every instant of its clip (C3 AD8's constant
  /// input): it reads neither its progress (Param 0), time nor a live read, any live read
  /// counting as one that varies. A captured read is treated as fixed: it is taken once at
  /// the clip's start.
  bool fixed_map(std::span<const std::uint32_t> outputs) const {
    const auto* reads = comp_->reads();
    std::vector<std::uint32_t> stack(outputs.begin(), outputs.end());
    NodeMarks seen(e_.graph.nodes.size());
    while (!stack.empty()) {
      const std::uint32_t x = stack.back();
      stack.pop_back();
      if (x >= e_.graph.nodes.size() || !seen.mark(x)) continue;
      const ExprNode& n = e_.graph.nodes[x];
      if (n.op == ExprOp::Time || (n.op == ExprOp::Param && n.index == 0)) return false;
      if (n.op == ExprOp::Read && !(reads && n.index < reads->size() && reads->Get(n.index)->captured())) return false;
      for (std::uint32_t o : n.operands()) stack.push_back(o);
    }
    return true;
  }

  /// Whether a warp's map is the identity as written: its outputs are the point's x and y
  /// parameters themselves (Params 1 and 2).
  bool identity_map(std::span<const std::uint32_t> outputs) const {
    auto param = [&](std::uint32_t o, std::uint32_t index) {
      return o < e_.graph.nodes.size() && e_.graph.nodes[o].op == ExprOp::Param && e_.graph.nodes[o].index == index;
    };
    return outputs.size() == 2 && param(outputs[0], 1) && param(outputs[1], 2);
  }

  /// A Value of `components`: a constant, or an expression evaluated once when it
  /// does not depend on time.
  bool value(S::Value type, const void* v, std::uint32_t components, ValueSource& out, const Named& what,
             std::int32_t node) {
    if (type == S::Value::Constant) {
      const auto* values = static_cast<const S::Constant*>(v)->values();
      if (!values || values->size() != components)
        return invalid(what() + ": " + std::to_string(values ? values->size() : 0) + " components, not " +
                           std::to_string(components),
                       node);
      for (std::uint32_t j = 0; j < components; ++j) out.values[j] = values->Get(j);
      return true;
    }
    if (type != S::Value::ExprRef || v == nullptr) return invalid(what() + ": not a constant or an expression", node);
    const auto* o = static_cast<const S::ExprRef*>(v)->outputs();
    const std::vector<std::uint32_t> outputs =
        o ? std::vector<std::uint32_t>(o->begin(), o->end()) : std::vector<std::uint32_t>{};
    if (outputs.size() != components)
      return invalid(what() + ": " + std::to_string(outputs.size()) + " components, not " + std::to_string(components),
                     node);
    auto program = compile(outputs, 0, what, node);
    if (!program) return false;
    out.reads = reads(outputs);
    out.time = timed(outputs);
    if (!column_reads_of(e_.graph, outputs).empty()) out.rows = e_.rows;
    if (varies(outputs)) {
      out.program = std::move(program);
    } else {
      program->evaluate(Point{0.0, {}, {}}, std::span<double>(out.values.data(), components));
    }
    return true;
  }

  bool node(std::uint32_t i);
  bool geometry(std::uint32_t i);
  bool paints(std::uint32_t i);
  bool pictures_seen();
  void groups();
  void lamp_reach();
  void below(std::span<const std::uint32_t> top, std::vector<bool>& in, bool to) const;
  std::vector<bool> things(const S::Things* t) const;
  bool marks(const S::ScenePackage& pkg);
  bool rows();
  void note_fields(std::uint32_t i, std::span<const KernelField> fields);
  void layers(const S::ScenePackage& pkg);
  void shared_curves();
  void timed_curves();
  bool source(std::uint32_t i, const S::Path2D& path);
  template <class P>
  bool own_points(std::uint32_t i, const std::string& name, const P& path, SourcePrep& p,
                  const S::OutlineBake* bake = nullptr);
  bool alternates(std::uint32_t i, const flatbuffers::Vector<flatbuffers::Offset<S::PathAlternate>>* alts, const char* what);
  bool looks(std::uint32_t i, const PathOpsSpec& own);
  template <class P>
  bool by_length(std::uint32_t i, const std::string& name, const P& path, const PathOpsSpec& spec);
  /// Whether node i states a trim, itself or by a track.
  bool trims(std::uint32_t i) const {
    const auto* props = comp_->nodes()->Get(i)->properties();
    return path_ops_tracked_.count(i) || (props && std::any_of(props->begin(), props->end(), [](const S::Property* p) {
             return p->id() == S::PropertyId::TrimStart || p->id() == S::PropertyId::TrimEnd;
           }));
  }
  bool sum(std::uint32_t i, const std::string& what, SourcePrep& p, bool making = false);
  bool surface(std::uint32_t i, const S::ParametricSurface& s);
  bool shape(std::uint32_t i, const S::SampledMesh& s, std::uint32_t reads);
  bool bend(std::uint32_t i, const std::string& name);
  bool bend_drawn(const Graph& bend, const std::string& name, std::uint32_t i);
  bool rig(std::uint32_t i);
  bool skin(std::uint32_t i, const S::SkinnedMesh& s, std::uint32_t reads);
  const OpenedSkin* opened_skin(std::uint32_t i, const S::SkinnedMesh& s);  // null: refused
  bool color_by(std::uint32_t i, const S::ColorBy& c);
  struct LayersStated {
    bool any = false, drawn_out = false;  // a coat, a sheen or an anisotropy; the last alone, where it is or may come to be over 0
    bool gloss = false;  // any of them, or a Specular
  };
  /// By its properties, its images and the tracks that move it.
  LayersStated layers_stated(std::uint32_t i, const S::Node& n, const S::Surface& s);
  std::optional<std::map<std::uint32_t, LayersStated>> layers_moved_;  // what tracks move, by node
  /// Node i's path resource as the source of its path operations (NodePrep::ops_source); a
  /// candidate for the frame's choice of route when it can switch between the resource and its
  /// cut (Impl::ops_on_resources): undashed, its trim tracked or an expression. A dashed one is
  /// always cut, a constant trim always or never.
  void ops_on_resource(std::uint32_t i) {
    NodePrep& p = e_.nodes[i];
    p.ops_source = std::make_shared<EvaluatedPath>(evaluated_path(*p.path_data));
    prepare_ops_source(p.ops, p.ops_source);  // its spline, made here and not per frame (C3 V7's lift 1)
    if (!p.ops.dash) note_ops_on_resource(i);
  }
  void note_ops_on_resource(std::uint32_t i) {
    const NodePrep& p = e_.nodes[i];
    const bool varies = path_ops_tracked_.count(i) || p.base[std::size_t(S::PropertyId::TrimStart)].program ||
                        p.base[std::size_t(S::PropertyId::TrimEnd)].program;
    if (varies && (e_.ops_on_resources.empty() || e_.ops_on_resources.back() != i))
      e_.ops_on_resources.push_back(i);  // nodes are prepared in order
  }
  bool tracks();
  bool clip_ends(TrackEval& tr, const std::map<std::uint32_t, std::int32_t>& preds, std::uint32_t node,
                 S::PropertyId property);

  SceneEvaluator::Impl& e_;
  ir::Diagnostics& d_;
  bool unmasked_;
  const S::Composition* comp_ = nullptr;
  const std::vector<NodeFacts>& facts_ = e_.facts;
  using ProgramKey = std::pair<std::uint32_t, std::vector<std::uint32_t>>;  // parameters and outputs
  struct ProgramKeyHash {
    std::size_t operator()(const ProgramKey& k) const {
      std::uint64_t h = k.first;
      for (const std::uint32_t o : k.second) h = (h ^ o) * 0x9E3779B97F4A7C15u, h ^= h >> 32;
      return std::size_t(h);
    }
  };
  std::unordered_map<ProgramKey, std::shared_ptr<const Program>, ProgramKeyHash> programs_;
  SameNodes same_{e_.graph};  // of the curves' formulas
  std::optional<std::vector<NodeFacts>> through_;  // facts_ with reads' binding times (facts_through_reads)
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::int32_t> resolved_;  // (track, clip) -> predecessor
  std::vector<char> flat_copies_, mark_copies_;             // copies.h's
  std::map<std::int32_t, std::shared_ptr<const RowForms>> forms_;  // of a Copies whose copies have forms of their own
  std::map<std::uint32_t, std::uint32_t> copied_children_;  // of a Copies: how many of its children that are content were met
  std::map<std::pair<std::uint32_t, std::uint32_t>, const S::BakedTrackData*> bakes_;
  std::map<const S::RigPart*, RigPartOf> rig_parts_;  // in their resources' bytes
  std::set<std::uint32_t> path_ops_tracked_;  // nodes with a TrimStart or TrimEnd track holding a clip
  std::set<std::uint32_t> warped_;            // nodes with a Geometry track (WarpClips)
  std::set<std::int32_t> glyph_parents_;      // nodes with a Glyph child
  std::set<std::uint32_t> choice_tracked_;    // nodes whose Choice a track with clips writes
  std::optional<TypesetIndex> typeset_;       // the typeset results by node
};

bool Preparer::run() {
  const S::ScenePackage& pkg = *e_.pkg;
  if (!e_.container->built()) return invalid("the package is the wire form; evaluation reads a built package");
  const S::Rational* fps = pkg.frame_rate();
  if (fps == nullptr || fps->num() <= 0 || fps->den() <= 0 || fps->num() > (std::int64_t(1) << 20) ||
      fps->den() > (std::int64_t(1) << 20))
    return invalid("the frame rate is missing or out of range");
  e_.grid = FrameGrid(fps->num(), fps->den());
  if (!e_.grid.whole_flicks_per_frame())
    return invalid("the frame rate does not give a whole number of Flicks per frame");
  comp_ = pkg.composition();
  if (comp_ == nullptr) return invalid("the package has no composition");

  // The properties evaluation computes: every one of schema version 5, and a later
  // one (C3's) only where the package sets or animates it.
  for (const PropertyInfo& info : properties()) e_.active[std::size_t(info.id)] = info.id < S::PropertyId::Value;
  if (const auto* nodes = comp_->nodes())
    for (const S::Node* n : *nodes)
      if (const auto* props = n->properties())
        for (const S::Property* prop : *props)
          if (std::size_t(prop->id()) < kPropertyCount) e_.active[std::size_t(prop->id())] = true;
  if (const auto* tracks = comp_->tracks())
    for (const S::Track* tr : *tracks)
      if (std::size_t(tr->property()) < kPropertyCount) e_.active[std::size_t(tr->property())] = true;
  if (const auto* reads = comp_->reads())
    for (const S::Read* r : *reads)
      if (std::size_t(r->property()) < kPropertyCount) e_.active[std::size_t(r->property())] = true;
  if (const auto* nodes = comp_->nodes())
    for (const S::Node* n : *nodes)
      if (has_layers(*n))
        for (S::PropertyId p : {S::PropertyId::WorldChoice, S::PropertyId::Distance, S::PropertyId::LensShift,
                                S::PropertyId::Aperture, S::PropertyId::FocusDistance, S::PropertyId::PlaneTurn})
          e_.active[std::size_t(p)] = true;
  for (const PropertyInfo& info : properties()) e_.blank.properties[std::size_t(info.id)] = info.unset;

  // Expressions and track shapes: what the build's validation stage checked.
  // A redraw slot's points, scanned once per resource hash in the process (validate.h hashed_points_memo).
  const std::optional<PathPointsMemo> points = hashed_points_memo(*e_.container);
  const PackageResources resources{[&](std::uint32_t r) { return e_.container->resource(r); },
                                   std::uint32_t(e_.container->resources.size()), points ? &*points : nullptr};
  // The graph, its facts, those through reads (C3 AD6) and the order of evaluation's steps are validation's.
  CheckedExpressions checked;
  std::optional<ReadGraph>& graph = checked.order;
  if (!validate_expressions(pkg, d_, checked, &resources) || !check_tracks(pkg, d_) ||
      !check_sampled_expressions(pkg, resources.count, resources.bytes, d_))
    return false;
  e_.graph = std::move(checked.graph);
  bind_tables(e_.graph, pkg, resources);
  if (const std::string error = sampled_error(e_.graph); !error.empty()) return invalid(error);
  e_.facts = std::move(checked.facts);
  find_made(e_.graph, e_.facts);
  if (checked.through.size() == facts_.size()) through_ = std::move(checked.through);  // else every value is taken as timed

  if (const S::Vec3* bg = comp_->background()) e_.background = {bg->x(), bg->y(), bg->z()};
  e_.background_of = comp_->background_of();
  e_.look = comp_->look();
  e_.effects = comp_->effects() && comp_->effects()->size() > 0;
  if (comp_->nodes() && comp_->finish() < comp_->nodes()->size()) {
    e_.finish = std::int32_t(comp_->finish());
    e_.shines = may_shine(*comp_), e_.above_white = e_.shines || may_pass_white(*comp_), e_.grain = may_have_grain(*comp_);
  }
  if (const S::Vec2* fs = comp_->frame_size()) e_.frame_size = {fs->x(), fs->y()};
  e_.seen_by_several = comp_->laid_for() != nullptr;
  for (std::uint32_t i = 0; comp_->nodes() && !e_.seen_by_several && i < comp_->nodes()->size(); ++i)
    if (const S::Footage* f = comp_->nodes()->Get(i)->kind_as_Footage()) e_.seen_by_several = f->view() && !f->view()->shot();
  e_.view_group = comp_->view_group();  // a node, or none (validate_expressions' check_view_group)
  // Curves are flattened to 2^-16 of the frame's height, in frame units (0.033 px at
  // 2160 lines; Manim's 8-unit frame where none is set), carried into each curve's
  // local units through its world transform at evaluation.
  // A quarter or a 64th of it brought no picture nearer to the same one drawn at four times the size: the renderer's own
  // chords (coverage2d kCurveTolerance) and its samples weigh more.
  e_.curve_tolerance = (e_.frame_size[1] > 0 && std::isfinite(e_.frame_size[1]) ? e_.frame_size[1] : 8.0) * 0x1p-16;

  // Timing: the solved spans the tracks run on.
  const S::Baked* baked = pkg.baked();
  const std::size_t intervals =
      comp_->timing() && comp_->timing()->intervals() ? comp_->timing()->intervals()->size() : 0;
  const std::size_t solved = baked && baked->solved() ? baked->solved()->size() : 0;
  if (solved != intervals)
    return invalid(std::to_string(solved) + " solved intervals for " + std::to_string(intervals) +
                   "; the package was not built through the timing solve");
  if (intervals) {
    const std::uint32_t root = comp_->timing()->root();
    if (root >= intervals) return invalid("the timing root is out of range");
    e_.duration = baked->solved()->Get(root)->end();
  }
  if (baked && baked->resolved_from())
    for (const S::ResolvedFrom* r : *baked->resolved_from()) resolved_[{r->track(), r->clip()}] = r->predecessor();
  if (baked && baked->tracks())
    for (const S::BakedTrack* b : *baked->tracks()) {
      const S::ResourceRef* ref = b->data();
      if (ref == nullptr || ref->index() >= e_.container->resources.size())
        return invalid("a baked track's resource is missing or out of range");
      const auto bytes = e_.container->resource(ref->index());
      flatbuffers::Verifier verifier(bytes.data(), bytes.size());
      if (!verifier.VerifyBuffer<S::BakedTrackData>(nullptr))
        return invalid("a baked track is not a BakedTrackData buffer");
      const auto* data = flatbuffers::GetRoot<S::BakedTrackData>(bytes.data());
      const std::size_t values = data->values() ? data->values()->size() : 0;
      const std::size_t derivs = data->derivatives() ? data->derivatives()->size() : 0;
      if (data->dims() == 0 || data->dims() > 4 || data->step() <= 0 || values == 0 || values % data->dims() != 0)
        return invalid("a baked track's samples are malformed");
      // By the clip's kind (C3 AD13): a StepClip's samples have no derivatives; any other
      // bake (a Spring's) has one per value.
      const auto* tracks = comp_->tracks();
      const S::Track* tr = tracks && b->track() < tracks->size() ? tracks->Get(b->track()) : nullptr;
      const S::Clip* clip = tr && tr->clips() && b->clip() < tr->clips()->size() ? tr->clips()->Get(b->clip()) : nullptr;
      const bool step = clip && clip->content_type() == S::ClipContent::StepClip;
      if (step ? derivs != 0 : derivs != values)
        return invalid("a baked track's samples are malformed: track " + std::to_string(b->track()) + " clip " +
                       std::to_string(b->clip()) + " is a " +
                       (clip ? std::string(S::EnumNameClipContent(clip->content_type())) : std::string("clip")) +
                       (step ? ", whose samples have no derivatives" : ", whose samples have a derivative per value"));
      bakes_[{b->track(), b->clip()}] = data;
    }

  e_.eye = eye_of(*comp_), e_.laid_eye = laid_for(*comp_);
  e_.camera = std::int32_t(e_.eye.camera);
  // Nodes, in order: parents before children.
  const std::size_t count = comp_->nodes() ? comp_->nodes()->size() : 0;
  if (const auto* tracks = comp_->tracks()) {
    for (const S::Track* tr : *tracks) {
      if ((tr->property() == S::PropertyId::TrimStart || tr->property() == S::PropertyId::TrimEnd) && tr->clips() &&
          tr->clips()->size())
        path_ops_tracked_.insert(tr->node());  // a dash offset matters only with a dash, declared below;
                                               // a track with no clip states nothing (validate.cpp)
      else if (tr->property() == S::PropertyId::Geometry && tr->clips() && tr->clips()->size())
        warped_.insert(tr->node());
      else if (tr->property() == S::PropertyId::Choice && tr->clips() && tr->clips()->size())
        choice_tracked_.insert(tr->node());
    }
  }
  typeset_.emplace(pkg);
  for (std::uint32_t i = 0; i < count; ++i)
    if (comp_->nodes()->Get(i)->kind_type() == S::NodeKind::Glyph) glyph_parents_.insert(comp_->nodes()->Get(i)->parent());
  if (const auto* nodes = comp_->nodes()) e_.copies = std::any_of(nodes->begin(), nodes->end(), [](const S::Node* n) { return n->kind_as_Copies() || n->kind_as_Lines() || (n->kind_as_Density() && n->kind_as_Density()->cloud()); });
  if (e_.copies || (comp_->nodes() && comp_->column_reads() && comp_->column_reads()->size())) {
    std::string error;
    auto rows = RowTables::open(pkg, e_.graph, resources, error);
    if (!rows) return invalid(error);
    e_.rows = std::make_shared<const RowTables>(std::move(*rows));
    flat_copies_ = flat_copies(*comp_), mark_copies_ = mark_copies(*comp_);
  }
  {
    std::string error;
    e_.sent = held_sent_light(*e_.container, error);
    if (!error.empty()) return invalid(error);
  }
  e_.nodes.resize(count);
  for (const auto* n : *comp_->nodes())
    if (const auto* room = n->kind_as_WideLight())
      for (const auto* giver : *room->gives())
        if (const auto* surface = giver->kind_as_WideSurface()) {
          for (const auto* list : {surface->nodes(), surface->within()})
            if (list) {
              const WideSelection selected(*comp_, *list);
              for (std::uint32_t i = 0; i < count; ++i)
                if (selected.of[i] >= 0) e_.nodes[i].gives_light = true;
            }
        }
  if (const auto* entities = pkg.entities())
    for (std::uint32_t k = entities->size(); k-- > 1;) {  // entry 0 is the null entity
      const S::Entity* en = entities->Get(k);
      // One per node: a glyph's names its item (C3 AD9); a sub-element on any other
      // node is not its entity.
      if (en->node() < count && (en->sub_element() == -1 ||
                                 comp_->nodes()->Get(en->node())->kind_type() == S::NodeKind::Glyph))
        e_.nodes[en->node()].entity = k;
    }
  if (const auto* over = e_.finish >= 0 ? comp_->nodes()->Get(std::uint32_t(e_.finish))->kind_as_FrameFinish()->over() : nullptr;
      over && over->size() && pkg.entities()) {
    std::vector<char> fixed(count, 0);  // the nodes named, and those under them
    for (const std::uint32_t i : *over) fixed[i] = 1;
    for (std::uint32_t i = 0; i < count; ++i)
      if (const std::int32_t up = comp_->nodes()->Get(i)->parent(); up >= 0 && std::uint32_t(up) < i) fixed[i] = fixed[i] || fixed[std::size_t(up)];
    e_.fixed_entity.resize(pkg.entities()->size(), 0);
    for (std::uint32_t k = 1; k < pkg.entities()->size(); ++k)
      if (const std::uint32_t n = pkg.entities()->Get(k)->node(); n < count) e_.fixed_entity[k] = fixed[n];
  }
  bool ok = true;
  for (std::uint32_t i = 0; i < count; ++i) ok = node(i) && ok;
  if (!ok) return false;
  e_.ordered = ordered_nodes(*comp_);
  for (const Ordered& o : e_.ordered) e_.nodes[o.node].ordered = &o;
  for (std::uint32_t i = 0; i < count; ++i) {
    if (!paints(i)) return false;
    if (e_.vertex_paint < 0 && e_.nodes[i].vertex_colors) e_.vertex_paint = std::int32_t(i);
  }
  if (baked && baked->layout()) {
    for (const S::LayoutBox* box : *baked->layout()) {
      if (box->node() >= count) return invalid("a layout box names a node out of range");
      const std::int32_t at = std::int32_t(box->node());
      if (box->origin() == nullptr) return invalid(node_name(box->node()) + ": a layout box has no origin", at);
      e_.nodes[box->node()].layout.push_back({box->frame(), {box->origin()->x(), box->origin()->y()}});
    }
    for (std::uint32_t i = 0; i < count; ++i) {
      auto& poses = e_.nodes[i].layout;
      std::stable_sort(poses.begin(), poses.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
      for (std::size_t k = 1; k < poses.size(); ++k)
        if (poses[k].first == poses[k - 1].first)
          return invalid(node_name(i) + ": two layout boxes at frame " + std::to_string(poses[k].first),
                         std::int32_t(i));
    }
  }
  if (baked && baked->layout_travel()) {
    // Sorted by node, then start, and disjoint per node: check_layout's, at validation.
    const auto* rows = baked->layout_travel();
    std::map<std::uint32_t, std::shared_ptr<const Program>> rates;
    for (std::uint32_t k = 0; k < rows->size(); ++k) {
      const S::LayoutTravel& row = *rows->Get(k);
      const std::string what = "Baked.layout_travel[" + std::to_string(k) + "]";
      if (row.node() >= count) return invalid(what + " names a node out of range");
      const std::int32_t at = std::int32_t(row.node());
      if (row.from() == nullptr || row.to() == nullptr) return invalid(what + ": a travel has no from or to", at);
      if (!(row.start() < row.until() && row.until() <= row.end()) || !e_.grid.frame_in_range(row.start()) ||
          !e_.grid.frame_in_range(row.end()))
        return invalid(what + ": its frames are out of order or out of range", at);
      std::int64_t length = 0;  // t(end) - t(start), the divisor of its progress
      if (__builtin_sub_overflow(e_.grid.frame_start(row.end()), e_.grid.frame_start(row.start()), &length))
        return invalid(what + ": its span does not fit in int64 Flicks", at);
      NodePrep::Travel tr;
      tr.start = row.start();
      tr.until = row.until();
      tr.t_start = e_.grid.frame_start(row.start());
      tr.t_end = e_.grid.frame_start(row.end());
      tr.from = {row.from()->x(), row.from()->y()};
      tr.to = {row.to()->x(), row.to()->y()};
      if (row.rate() != kNone) {  // compiled once per expression: the rows of one span share it
        auto& rate = rates[row.rate()];
        if (!rate) {
          const std::uint32_t outputs[1] = {row.rate()};
          rate = compile(outputs, 1, [&] { return what + " rate"; }, at);
          if (!rate) return false;  // reads nothing: a baked sink's value does not, yet (validate.cpp)
        }
        tr.rate = rate;
      }
      e_.nodes[row.node()].travels.push_back(std::move(tr));
    }
  }
  if (!tracks() || !rows()) return false;
  for (NodePrep& p : e_.nodes) {
    // Below a layer a curve is drawn whole: what the camera shows of it is not what its place in the layout would.
    const NodePrep* up = p.parent >= 0 ? &e_.nodes[std::size_t(p.parent)] : nullptr;
    p.in_layer = has_layers(*comp_->nodes()->Get(std::uint32_t(&p - e_.nodes.data()))) || (up && up->in_layer);
    p.clipped_curve = !p.in_layer && clips_curve(p) && !(p.copied >= 0 && e_.nodes[std::size_t(p.copied)].flat_copies());
  }
  groups();
  lamp_reach();
  if (!marks(pkg)) return false;
  for (std::uint32_t i = 0; i < count; ++i)
    if (const NodePrep& p = e_.nodes[i]; p.picture && p.copied >= 0 && e_.nodes[std::size_t(p.copied)].flat_copies()) {
      add(ir::code("NOT_DRAWN_YET"), node_name(i) + ": it blends as one picture below " + node_name(std::uint32_t(p.copied)) +
                                         ", which cannot be copied yet; what is a fill or a stroke alone can blend there", std::int32_t(i));
      return false;
    }
  for (std::uint32_t i = 0; i < count; ++i) {
    const auto* camera = comp_->nodes()->Get(i)->kind_as_Camera();
    if (!camera || !camera->upright() || camera->upright()->made()) continue;
    if (!e_.defer_missing_bakes) return invalid("node " + std::to_string(i) + ": the camera's Upright isn't made; the package skipped the bake stage", std::int32_t(i));
    e_.unbaked.push_back({.node = camera->upright()->lean(), .roll = true});
  }
  if (!e_.unbaked.empty() && !unmasked_) {
    e_.reach = NodeReach::of(pkg, d_);
    if (!e_.reach) return false;
    std::vector<std::uint32_t> targets;
    for (const auto& u : e_.unbaked)
      if (!u.planned) targets.push_back(u.node);
    e_.masked = e_.reach->reaching(targets);
    e_.box_masked = e_.masked;  // parents precede children: one pass from the last node up
    for (std::uint32_t i = count; i-- > 0;)
      if (e_.box_masked[i] && e_.nodes[i].parent >= 0 && takes_room(e_.nodes[i].part)) e_.box_masked[std::size_t(e_.nodes[i].parent)] = 1;
  }

  // A property no node sets, tracks or reads has no step: it keeps the blank node's
  // unset value (and so no read waits on it).
  const auto runs = [&](const EvalStep& step) {
    if (step.kind == EvalStep::Kind::Gradient) return e_.nodes[step.node].uses_paint();
    if (step.kind == EvalStep::Kind::Content) return e_.nodes[step.node].pictured || e_.nodes[step.node].layered || e_.nodes[step.node].flat_copies();
    return step.kind != EvalStep::Kind::Property || e_.active[std::size_t(step.property)];
  };
  // Below, the clip graph takes the read graph and all its steps with it; without one they are this order's.
  bool layered = false;  // a node has entries, or something reads how one is seen
  const bool copied = std::ranges::any_of(e_.nodes, &NodePrep::flat_copies);
  for (std::uint32_t i = 0; i < count; ++i) layered = (e_.nodes[i].layered = has_layers(*comp_->nodes()->Get(i))) || layered;
  const bool parts = !graph->waits.empty() || e_.step_stage;
  e_.order_of.assign(graph->order.size(), -1);
  std::size_t running = 0;
  for (std::size_t s = 0; s < graph->order.size(); ++s)
    if (runs(graph->order[s])) e_.order_of[s] = std::int32_t(running++);
  if (parts) {
    e_.order.reserve(running);
    std::copy_if(graph->order.begin(), graph->order.end(), std::back_inserter(e_.order), runs);
  } else {
    std::erase_if(graph->order, [&](const EvalStep& step) { return !runs(step); });
    e_.order = std::move(graph->order);
  }
  // A graph with a picture or with copies in 2D has waits, so its order is still there.
  for (std::size_t s = 0; (e_.pictures || layered || copied) && s < graph->order.size(); ++s) {
    const EvalStep& step = graph->order[s];
    const std::int32_t at = e_.order_of[s];
    const NodePrep& p = e_.nodes[step.node];
    if (at < 0 || !(step.kind == EvalStep::Kind::Content ||
                    (step.kind == EvalStep::Kind::Gradient && p.paints_from_scene())))
      continue;
    e_.picture_waits_at.resize(e_.order.size(), -1);
    e_.picture_waits_at[std::size_t(at)] = std::int32_t(e_.picture_waits.size());
    PictureWaits& w = e_.picture_waits.emplace_back();
    for (std::uint32_t q : graph->waits[s]) {
      if (e_.order_of[q] >= 0) w.steps.push_back(std::uint32_t(e_.order_of[q]));
      const EvalStep& of = graph->order[q];  // whose place it takes waits for its Translation, of a step or not
      if (of.kind == EvalStep::Kind::Property && of.property == S::PropertyId::Translation) w.placed.push_back(of.node);
    }
  }
  for (std::uint32_t i = 0; i < graph->unplaced.size(); ++i) e_.nodes[i].unplaced = graph->unplaced[i] != 0;
  // Captures (captures.h): what a clip computes once runs a part of the scene.
  if (parts) {  // the step stage computes starts and captures
    std::vector<Predecessor> preds;
    for (const auto& [at, pred] : resolved_) preds.push_back({at.first, at.second, pred});
    const auto* sv = baked ? baked->solved() : nullptr;
    const auto solved_span = sv && sv->size() ? std::span<const S::SolvedInterval>(sv->Get(0), sv->size())
                                              : std::span<const S::SolvedInterval>{};
    e_.clip_graph.emplace(pkg, e_.graph, std::move(*graph), solved_span, preds);
    if (!e_.clip_graph->check(pkg, d_)) return false;
    for (const ClipGraph::Outline& o : e_.clip_graph->outlines()) {
      e_.nodes[o.node].alternates[o.alternate].outline = std::int32_t(e_.outlines.size());
      e_.outlines.push_back(std::make_shared<OutlineMemo>());
      auto& moves = e_.outline_moves.emplace_back();
      for (std::size_t k = 0; k < 2; ++k)
        if (const S::ExprRef* move = (k == 0 ? o.capture->source() : o.capture->target())->move()) {
          const std::vector<std::uint32_t> outputs(move->outputs()->begin(), move->outputs()->end());
          moves[k] = compile(outputs, 0, [&] { return node_name(o.node) + "'s captured outline's move"; }, std::int32_t(o.node));
          if (!moves[k]) return false;
        }
    }
    layers(pkg);
  }
  if (auto waits = rig_waits(pkg, e_.graph, d_); !waits) return false;
  else if (!waits->own.empty()) {
    e_.rig_reads = std::move(waits->own), e_.rig_parts.resize(e_.rig_reads.size());
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::shared_ptr<const RigPartOf>> known;  // of a reading, by its first number
    for (std::uint32_t r = 0; r < e_.rig_parts.size(); ++r) {
      const S::Read& e = *comp_->reads()->Get(r);
      if (e.channel() != S::ReadChannel::RigNumber) continue;
      const RigPrep& rig = *e_.nodes[e.node()].rig;
      std::uint32_t at = 0, n = 0;
      for (const S::RigReading* of : *comp_->nodes()->Get(e.node())->kind_as_Rig()->readings()) {
        at += n, n = of->count();
        if (e.component() < at + n) break;
      }
      auto& part = known[{e.node(), at}];
      if (!part) part = std::make_shared<const RigPartOf>(rig_part(rig.program, std::span(rig.outputs).subspan(at, n)));
      e_.rig_parts[r] = part;
    }
  }
  e_.children.resize(count);
  for (std::uint32_t i = 0; i < count; ++i) e_.children[i] = e_.nodes[i].children;
  e_.content = e_.children;
  for (auto& below : e_.content)
    std::erase_if(below, [&](std::uint32_t c) { return !takes_room(e_.nodes[c].part); });
  const auto worked = [](const NodePrep& p) { return p.copies && p.copies->rows; };
  if (std::ranges::any_of(e_.nodes, worked)) {
    e_.uncopied = e_.content;
    for (std::uint32_t i = 0; i < count; ++i)
      if (worked(e_.nodes[i])) e_.uncopied[i].clear();
  }
  if (const auto* reads = comp_->reads())
    for (std::uint32_t r = 0; r < reads->size(); ++r) {
      const S::Read& e = *reads->Get(r);
      e_.read_entries.push_back({e.node(), e.channel(), e.property(), e.component(), e.captured(), e.frame(), e.drawing()});
      const bool box = e.channel() == S::ReadChannel::AnchorBox || e.channel() == S::ReadChannel::PointsBox;
      if (box || e.channel() == S::ReadChannel::Seen || e.channel() == S::ReadChannel::PlaceIn || (e.channel() == S::ReadChannel::World && e.frame() != kWorldFrame))
        e_.read_groups[{e.node(), e.channel(), e.frame(), e.drawing()}].push_back(r);
      if (box && e.frame() != kWorldFrame && e.drawing() == kAnyDrawing)
        mark_framed_subtree(
            e.node(), e_.content, [&](std::uint32_t m) { return e_.nodes[m].in_framed_box; },
            [&](std::uint32_t m) { e_.nodes[m].in_framed_box = true; });
    }

  bool three_d = e_.sees_sky();
  for (std::uint32_t i = 0; i < count; ++i) {
    const NodePrep& n = e_.nodes[i];
    const bool airy = e_.holds_density(i);
    if (airy) e_.densities = true;
    e_.nodes[i].stood_for = n.parent >= 0 && (e_.nodes[std::size_t(n.parent)].stood_for || (e_.holds_density(std::size_t(n.parent)) && e_.nodes[std::size_t(n.parent)].density.kind == S::DensityKind::Point));
    if (!n.beside && (n.kind == S::NodeKind::Surface || airy || n.space_lines || (n.draws_2d() && n.card >= 0))) three_d = true;
  }
  if (three_d && e_.camera < 0)
    return unsupported("the scene has 3D content (a Surface, a Density, a Lines, an in-world card or a sky's picture) and no Camera; add a Camera node", -1);
  if (!e_.unbaked.empty()) {
    // What the realizer reads (frame_snapshot.cpp): the 2D draws, the surfaces and the
    // in-world cards; and only where Tier 1 can hold a draw or a card, the camera it
    // uses (the first) and the lights.
    for (std::uint32_t i = 0; i < count; ++i) {
      const NodePrep& p = e_.nodes[i];
      if (p.in_space() || p.kind == S::NodeKind::SurfaceMark || p.card == std::int32_t(i) || p.draws_2d()) e_.snapshot_nodes.push_back(i);
      p.each_paint([&](const NodePrep::PaintPrep& use) {
        e_.snapshot_nodes.push_back(use.node);
        e_.snapshot_nodes.insert(e_.snapshot_nodes.end(), use.stops.begin(), use.stops.end());
        e_.snapshot_nodes.insert(e_.snapshot_nodes.end(), use.sets.begin(), use.sets.end());
        if (use.form < count) e_.snapshot_nodes.push_back(use.form);
        if (use.lit.wide < count) e_.snapshot_nodes.push_back(use.lit.wide);
        if (use.stands) e_.snapshot_nodes.push_back(use.stands->node);
        if (use.ground) e_.snapshot_nodes.push_back(use.ground->form);
        for (const auto& c : use.casters) {
          e_.snapshot_nodes.push_back(c.node);
          if (c.stands) e_.snapshot_nodes.push_back(c.stands->node);
          if (c.form < count) e_.snapshot_nodes.push_back(c.form);
          for (const S::PaintUse* of : fill_forms(*comp_, *comp_->nodes()->Get(c.node))) e_.snapshot_nodes.push_back(comp_->nodes()->Get(of->node())->kind_as_FormPaint()->form());
        }
        if (use.rest < count) e_.snapshot_nodes.push_back(use.rest);
        for (const auto& l : use.lights) {
          e_.snapshot_nodes.push_back(l.node), e_.snapshot_nodes.push_back(l.lamp);
          e_.snapshot_nodes.insert(e_.snapshot_nodes.end(), l.stops.begin(), l.stops.end());
        }
      });
      if (p.edge) p.edge->each_value([&](std::uint32_t n, std::span<const S::PropertyId>) { e_.snapshot_nodes.push_back(n); });
      p.any_source([&](const SourcePrep& s) { return s.grain_rest < count && (e_.snapshot_nodes.push_back(s.grain_rest), false); });
    }
    if (e_.finish >= 0) e_.snapshot_nodes.push_back(std::uint32_t(e_.finish));
    for (const Ordered& o : e_.ordered)  // where it is painted, and whether what holds that place shows
      e_.snapshot_nodes.insert(e_.snapshot_nodes.end(), o.reach.begin(), o.reach.end());
    if (three_d) {
      e_.snapshot_nodes.push_back(std::uint32_t(e_.camera));
      for (std::uint32_t i = 0; i < count; ++i)
        if (e_.nodes[i].kind == S::NodeKind::Light || e_.nodes[i].kind == S::NodeKind::Cutter) e_.snapshot_nodes.push_back(i);
    }
  }
  if (!e_.prepare_domains([&](std::uint32_t output, std::uint32_t params, std::uint32_t node) {
        const std::uint32_t outputs[1] = {output};
        return compile(outputs, params, [&] { return node_name(node) + (params ? ".shown_frame" : ".own_time"); },
                       std::int32_t(node));
      }))
    return false;
  if (!pictures_seen()) return false;
  e_.plan_static_path();
  shared_curves();
  timed_curves();
  // In the step stage no sample is written yet that a layout may follow: the baked package's evaluator makes the check.
  return !e_.unbaked.empty() || e_.step_stage || e_.check_layouts(d_);
}

/// All of `top`, and what is below them, is `to` in `in`. Parents precede their children.
void Preparer::below(std::span<const std::uint32_t> top, std::vector<bool>& in, bool to) const {
  std::vector<bool> under(in.size());
  for (const std::uint32_t t : top)
    if (t < in.size()) under[t] = true;
  for (std::size_t i = 0; i < in.size(); ++i) {
    if (const std::int32_t up = e_.nodes[i].parent; up >= 0 && under[std::size_t(up)]) under[i] = true;
    if (under[i]) in[i] = to;
  }
}
/// By node: those of `only`, or all, but for those of `but`, each with what is below it.
std::vector<bool> Preparer::things(const S::Things* t) const {
  std::vector<bool> in(e_.nodes.size(), !t || !t->only());
  if (t && t->only()) below({t->only()->data(), t->only()->size()}, in, true);
  if (t && t->but()) below({t->but()->data(), t->but()->size()}, in, false);
  return in;
}

/// What lies painted on which surface (package.fbs SurfaceMark), once every node and track is there.
bool Preparer::marks(const S::ScenePackage& pkg) {
  using P = S::PropertyId;
  const auto& nodes = *comp_->nodes();
  const std::uint32_t count = std::uint32_t(e_.nodes.size());
  bool ok = true;
  const auto refuse = [&](std::uint32_t i, const std::string& what) {
    add(ir::code("NOT_DRAWN_YET"), node_name(i) + what, std::int32_t(i));
    ok = false;
  };
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::SurfaceMark* m = nodes.Get(i)->kind_as_SurfaceMark();
    if (!m) continue;
    const S::Thrown& from = *m->source_as_Thrown();  // checked at validation
    SceneEvaluator::Impl::Mark mark;
    mark.node = i;
    const auto* sv = pkg.baked() ? pkg.baked()->solved() : nullptr;
    const auto instant = [&](const S::TimeAnchor* at) {
      return at ? e_.grid.frame_start(moment_of(*at, pkg, sv && sv->size() ? std::span<const S::SolvedInterval>(sv->Get(0), sv->size()) : std::span<const S::SolvedInterval>{})) : 0;
    };
    const auto way = [](const flatbuffers::Vector<double>& v) {
      std::array<double, 12> out;
      std::ranges::copy(v, out.begin());
      return out;
    };
    mark.laid_at = instant(m->laid_at());
    for (std::uint32_t k = 0; m->laid() && k < m->laid()->size(); ++k) mark.laid.push_back({m->laid()->Get(k)->on(), way(*m->laid()->Get(k)->way())});
    std::ranges::sort(mark.laid);
    for (std::uint32_t k = 0; m->taken() && k < m->taken()->size(); ++k) {
      const S::TakenAlong& t = *m->taken()->Get(k);
      auto& to = mark.taken.emplace_back(SceneEvaluator::Impl::Mark::Taken{instant(t.since()), instant(t.until()), t.by(), {}, {t.on()->begin(), t.on()->end()}});
      if (t.way()) to.way = way(*t.way());
      std::ranges::sort(to.on);
    }
    mark.sticks = m->sticks() && !m->goes_along(), mark.sheer = m->sheer(), mark.multiplies = nodes.Get(i)->blend() == S::BlendMode::Multiply, mark.sides = m->sides();
    mark.shades = mark.multiplies && !m->sticks();
    if (from.size()) mark.size = {from.size()->x(), from.size()->y()};
    mark.near = from.near(), mark.far = from.far(), mark.full = from.full(), mark.none = from.none(), mark.soft = m->soft();
    const NodePrep& p = e_.nodes[i];
    for (std::size_t k = 0; k < mark.kStates.size(); ++k) {
      const std::size_t id = std::size_t(mark.kStates[k]);
      mark.states[k] = p.base.states(id) || p.track[id] >= 0 || (e_.rows && e_.rows->own(i, mark.kStates[k]) != kNone);
    }
    if (p.copied >= 0 && e_.nodes[std::size_t(p.copied)].copies->marks) mark.copies = std::uint32_t(p.copied);
    mark.states[0] = mark.states[0] || !p.maps.empty();
    if (std::ranges::any_of(p.maps, [](const auto& map) { return map.paint->footage != kNone; })) refuse(i, " shows a video or a view, which nothing draws on a mark yet");
    const S::Things* on = m->on();
    const std::vector<bool> in = things(on);
    bool any = false;
    for (std::uint32_t j = 0; j < count; ++j) {
      NodePrep& s = e_.nodes[j];
      if (!in[j] || s.kind != S::NodeKind::Surface) continue;
      if (s.clear) {  // nothing lies on it (check_clear)
        if (on && on->only()) refuse(i, " is to lie on " + node_name(j) + ", which is a clear solid, and nothing draws a mark on one yet");
        continue;
      }
      if (p.copied >= 0 && mark.copies == kNone && (s.copied != p.copied || (p.child != kNone && s.child != p.child))) {
        if (on && on->only()) refuse(i, " lies below what is copied, and is to lie on " + node_name(j) + ", which is not part of the same copy, and what is copied holds solids too; give the marks a Copies of their own");
        continue;
      }
      if (mark.sticks && (s.skin || s.bend || (s.shape && s.shape->blocks.size() > 1) || s.form_varies))
        refuse(i, " sticks to " + node_name(j) + ", whose shape changes, and what sticks to such a thing is not drawn yet; sticks=False lays it where the thing passes");
      if (mark.sticks && s.copied >= 0 && s.copied != p.copied) {  // which row it lies on is told by the place alone, so none may go another way than the rest
        const NodePrep::CopiesPrep& rows = *e_.nodes[std::size_t(s.copied)].copies;
        bool moves = rows.moves;  // and not by what colours them
        for (std::int32_t k = std::int32_t(j); k != s.copied; k = e_.nodes[std::size_t(k)].parent)
          for (const P id : kTransformProps) moves = moves || e_.nodes[std::size_t(k)].track[std::size_t(id)] >= 0 || e_.nodes[std::size_t(k)].base[std::size_t(id)].program;
        if (moves) refuse(i, " sticks to the copies of " + node_name(j) + ", which go their own ways or change, and what sticks to such copies is not drawn yet; put it below what is copied, or let it slide with sticks=False");
      }
      if (s.copied >= 0 && s.shape) {
        refuse(i, " lies on " + node_name(j) + ", which is copied and bends or changes its shape, and nothing draws a mark on such a thing yet");
        continue;
      }
      any = true;
      s.marks.push_back(std::uint32_t(e_.marks.size()));
      if ((mark.states[4] || mark.states[5]) && s.domain != S::RadiometricDomain::DisplayReferred) {
        if (s.shader >= 0) refuse(i, " has a coat and lies on " + node_name(j) + ", whose material a shader gives, and a coat on such a surface is not drawn yet");
        s.coated = e_.overlaid = true;
      }
    }
    if (!any && on && on->only()) refuse(i, " lies on nothing that is a surface, and only surfaces take a mark yet");
    e_.marks.push_back(mark);
    for (std::int32_t up = std::int32_t(i); up >= 0; up = e_.nodes[std::size_t(up)].parent) e_.nodes[std::size_t(up)].holds_mark = true;
  }
  return ok;
}

/// What each lamp lights and what stands in its way, by node (LampReach). Parents precede their children.
void Preparer::lamp_reach() {
  const auto& nodes = *comp_->nodes();
  LampReach& r = e_.lamp_reach;
  const std::size_t count = e_.nodes.size();
  const auto take = [&](std::vector<bool> in) {
    if (std::ranges::all_of(in, [](bool b) { return b; })) return -1;
    const auto at = std::ranges::find(r.sets, in);
    if (at == r.sets.end()) return r.sets.push_back(std::move(in)), std::int32_t(r.sets.size() - 1);
    return std::int32_t(at - r.sets.begin());
  };
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Light* l = nodes.Get(i)->kind_as_Light();
    if (!l || !ir::is_lamp(l->kind()) || !(l->lights() || l->casts() || e_.nodes[i].stands_in >= 0)) continue;
    if (r.of.empty()) r.of.resize(count);
    r.of[i].lights = take(things(l->lights()));
    if (!l->casts_shadows()) continue;  // nothing is in its way, so nothing is told apart by that
    std::vector<bool> casts = things(l->casts() ? l->casts() : l->lights());
    if (const std::uint32_t in = std::uint32_t(e_.nodes[i].stands_in); in < count) below({&in, 1}, casts, false);
    r.of[i].casts = take(std::move(casts));
  }
  if (r.sets.empty()) return r.of.clear();
  std::map<std::vector<bool>, std::uint32_t> sorts;
  for (std::uint32_t i = 0; i < count; ++i) {
    std::vector<bool> in;
    for (const auto& set : r.sets) in.push_back(set[i]);
    const auto [at, fresh] = sorts.emplace(std::move(in), std::uint32_t(r.first.size()));
    if (fresh) r.first.push_back(i);
    r.sort.push_back(at->second);
  }
}

/// The nodes with entries, whose moments the clip graph has.
void Preparer::layers(const S::ScenePackage& pkg) {
  if (const std::int32_t c = e_.camera; c >= 0) e_.frame_distance = comp_->nodes()->Get(std::uint32_t(c))->kind_as_Camera()->frame_distance();
  for (const ClipGraph::Layer& l : e_.clip_graph->layers()) {
    LayerPrep& p = e_.layers.emplace_back();
    p.node = l.node, p.ground = l.ground;
    e_.entry_at.push_back(std::uint32_t(e_.layouts.size()));
    const auto& entries = *comp_->nodes()->Get(l.node)->world();
    for (std::uint32_t k = 0; k < entries.size(); ++k) {
      const S::WorldLayer& e = *entries.Get(k);
      const S::Vec2* at = e.anchor();
      p.entries.push_back({e.stands(), e.as_seen(), e.shutter() == S::LayerShutter::Blurred,
                           at ? std::array<double, 2>{at->x(), at->y()} : std::array<double, 2>{}, l.entries[k].moment, e.plane(),
                           e.on() < comp_->nodes()->size() ? e_.clip_graph->layer_of(e.on()) : -1, l.entries[k].lies_on >= 0});
      e_.planes = e_.planes || l.entries[k].plane;
      e_.layouts.push_back(std::make_shared<LayoutMemo>());
      e_.in_world = e_.in_world || e.stands() == S::Stands::World;
    }
  }
  if (e_.layers.empty()) return;
  if (e_.in_world) e_.above_white = true;  // what stands there is laid down as light, which may add up to more than white
  const auto fixes = [](const LayerPrep& l) { return std::ranges::any_of(l.entries, [](const auto& e) { return e.stands == S::Stands::Fixed; }); };
  if (e_.finish >= 0 && pkg.entities() && std::ranges::any_of(e_.layers, fixes)) {
    std::vector<std::uint32_t> of(e_.nodes.size(), 0);  // by node, the layer it lies in, counted from 1
    for (std::uint32_t l = 0; l < e_.layers.size(); ++l)
      if (fixes(e_.layers[l])) of[e_.layers[l].node] = l + 1;
    for (std::size_t i = 0; i < of.size(); ++i)
      if (const std::int32_t up = e_.nodes[i].parent; !of[i] && up >= 0) of[i] = of[std::size_t(up)];
    const auto& entities = *pkg.entities();
    e_.fixes_entity.resize(entities.size(), 0);
    for (std::uint32_t k = 1; k < entities.size(); ++k)
      if (const std::uint32_t n = entities.Get(k)->node(); n < of.size()) e_.fixes_entity[k] = of[n];
  }
  const ReadGraph& graph = e_.clip_graph->steps();
  const auto take = [&](std::uint32_t node, EvalStep::Kind kind, std::initializer_list<S::PropertyId> props = {}) {
    if (kind != EvalStep::Kind::Property) e_.layer_steps.push_back(graph.position[step_index(node, kind)]);
    for (S::PropertyId p : props) e_.layer_steps.push_back(graph.position[step_index(node, EvalStep::Kind::Property, p)]);
  };
  using P = S::PropertyId;
  using K = EvalStep::Kind;
  if (e_.camera >= 0) take(std::uint32_t(e_.camera), K::Transform, {P::VerticalFov, P::LensShift, P::Aperture, P::FocusDistance, P::NearClip, P::FarClip});
  if (e_.view_group != kWorldFrame) take(e_.view_group, K::Paint), take(e_.view_group, K::Transform);
  for (const LayerPrep& l : e_.layers) {
    take(l.node, K::Transform, {P::WorldChoice, P::Distance, P::LayerOpacity, P::PlaneTurn});
    take(l.node, K::Paint);  // with it the StrokeScale of all above
    if (std::ranges::none_of(l.entries, [](const auto& x) { return x.blurred || x.lies; })) continue;
    if (e_.nodes[l.node].flat_copies()) take(l.node, K::Geometry);
    std::vector<std::uint32_t> below = e_.nodes[l.node].children;  // where the parts stand (FrameLayers::together)
    for (std::size_t k = 0; k < below.size(); ++k) {
      take(below[k], K::Transform), take(below[k], K::Paint);
      if (e_.nodes[below[k]].flat_copies()) take(below[k], K::Geometry);
      below.insert(below.end(), e_.nodes[below[k]].children.begin(), e_.nodes[below[k]].children.end());
    }
  }
  // Where each lies among the others (frame_layers.cpp): the keys of it, of those above it, and of what one of them may
  // stand beside; and which nodes may stand beside one.
  std::vector<std::uint32_t> places;
  for (const LayerPrep& l : e_.layers) places.push_back(l.node);
  for (const Ordered& o : e_.ordered)
    if (std::ranges::any_of(o.by, [&](const Ordered::Entry& e) { return e_.nodes[e.node].layered; })) places.push_back(o.node), take(o.node, K::Paint);
  std::vector<char> known(e_.nodes.size(), 0);
  while (!places.empty()) {
    const std::uint32_t m = places.back();
    places.pop_back();
    if (std::exchange(known[m], 1)) continue;
    take(m, K::Property, {P::ZIndex, P::PaintRank});
    if (e_.nodes[m].parent >= 0) places.push_back(std::uint32_t(e_.nodes[m].parent));
    if (!e_.nodes[m].ordered) continue;
    take(m, K::Property, {P::Order});
    for (const Ordered::Entry& e : e_.nodes[m].ordered->by) places.push_back(e.node), take(e.node, K::Paint);
  }
  std::sort(e_.layer_steps.begin(), e_.layer_steps.end());
  e_.layer_steps.erase(std::unique(e_.layer_steps.begin(), e_.layer_steps.end()), e_.layer_steps.end());
  e_.layer_run = e_.steps_of(e_.layer_steps);
}

/// The curves of one formula over one range at one time, as the strokes that draw it one over the other, keep what is sampled of it together.
void Preparer::shared_curves() {
  using Key = std::tuple<const Program*, double, double, std::vector<double>, CurveForm, bool, std::uint32_t>;
  std::map<Key, SourcePrep*> first;
  const auto share = [&](SourcePrep& p, std::uint32_t i) {
    if (!p.curve) return;
    const S::ParametricCurve& c = *p.curve_source;
    const auto cuts = curve_cuts(c);
    const auto [at, is_first] = first.try_emplace({p.curve.get(), c.t_min(), c.t_max(), {cuts.begin(), cuts.end()}, curve_form(e_, e_.nodes[i], p), by_parameter(p), e_.domains.empty() ? 0 : e_.domain_of[i]}, &p);
    if (is_first) return;
    const SourcePrep& one = *at->second;
    p.samplings = one.samplings, p.last = one.last, p.curve_split = one.curve_split, p.timed_curve = one.timed_curve;
    if (p.last) ++p.last->sources;
  };
  for (std::uint32_t i = 0; i < e_.nodes.size(); ++i) {
    share(e_.nodes[i], i);
    for (SourcePrep& a : e_.nodes[i].alternates) share(a, i);
  }
}

/// A picture is drawn as its source stands in the frame: its user can't show one that changes as it was at a time of the
/// user's own.
bool Preparer::pictures_seen() {
  if (e_.domains.empty()) return true;
  bool ok = true;
  for (std::uint32_t i = 0; i < e_.nodes.size(); ++i)
    e_.nodes[i].each_paint([&](const NodePrep::PaintPrep& use) {
      if (!use.soft || !ok) return;
      const std::uint32_t d = e_.domain_of[i];
      std::uint32_t of = e_.domain_of[use.source];
      while (of > d) of = e_.domains[of].parent;
      if (of == d || same_at_all_times(e_, use.source, use.common)) return;
      const std::uint32_t opens = std::uint32_t(e_.domains[d].node);
      add(ir::code("OWN_TIME_UNSUPPORTED"),
          node_name(i) + " paints with a picture of " + node_name(use.source) + ", which stands outside " +
              node_name(opens) + ", whose time " + node_name(i) + " keeps: the picture as it was at that time isn't drawn yet",
          std::int32_t(i));
      ok = false;
    });
  return ok;
}

/// Which curves are cut for runs of frames (SourcePrep::TimedCuts): those drawn in cubics. A value that is not baked yet
/// has no later instant.
void Preparer::timed_curves() {
  const bool known = e_.unbaked.empty() && !e_.step_stage;
  std::map<std::pair<std::uint32_t, std::vector<std::uint32_t>>, std::shared_ptr<ReadsAhead>> same;  // by whose time they are read at
  std::optional<TimeChanges> times;
  std::vector<TimeChange> moves;
  std::set<const SourcePrep::TimedCurve*> settled;  // several curves may have one (shared_curves)
  const auto settle = [&](SourcePrep& p, std::uint32_t i) {
    if (!p.timed_curve || settled.contains(p.timed_curve.get())) return;
    const std::vector<std::uint32_t>& reads = p.timed_curve->ahead->reads;
    if (!known || curve_form(e_, e_.nodes[i], p) != CurveForm::Cubics || !(reads.empty() || e_.clip_graph)) {
      p.timed_curve = nullptr;
      return;
    }
    settled.insert(p.timed_curve.get());
    if (reads.empty()) {
      p.timed_curve->ahead = nullptr;
    } else {
      const auto [at, is_new] = same.try_emplace({e_.domains.empty() ? 0 : e_.domain_of[i], reads}, p.timed_curve->ahead);
      if (is_new) at->second->node = i, e_.reads_ahead.push_back(at->second);
      p.timed_curve->ahead = at->second;
    }
    if (p.curve_time) {
      if (!times) times.emplace(e_.graph, facts_, e_.grid.frame_start(1));
      const std::uint32_t outputs[] = {p.curve_source->x(), p.curve_source->y()};
      if (times->of(outputs, moves))
        for (const TimeChange& m : moves) {
          // In seconds, a clock comes to a number a Flick beside the frame at which it was written to.
          if (m.first != std::numeric_limits<std::int64_t>::min()) p.timed_curve->turns.push_back(e_.grid.frame_at(m.first + 1));
          if (m.last != std::numeric_limits<std::int64_t>::max()) p.timed_curve->turns.push_back(e_.grid.frame_at(m.last - 2) + 1);
        }
    }
    e_.timed_curves.push_back(p.timed_curve);
  };
  for (std::uint32_t i = 0; i < e_.nodes.size(); ++i) {
    settle(e_.nodes[i], i);
    for (SourcePrep& a : e_.nodes[i].alternates) settle(a, i);
  }
}

bool Preparer::node(std::uint32_t i) {
  const S::Node& n = *comp_->nodes()->Get(i);
  NodePrep& p = e_.nodes[i];
  p.parent = n.parent();
  if (p.parent < -1 || p.parent >= std::int32_t(i))
    return invalid(node_name(i) + ": its parent does not precede it", std::int32_t(i));
  if (p.parent >= 0)
    e_.nodes[std::size_t(p.parent)].children.push_back(i);
  else
    e_.roots.push_back(i);
  p.kind = n.kind_type();
  if (p.parent >= 0) {
    const NodePrep& up = e_.nodes[std::size_t(p.parent)];
    if (p.kind == S::NodeKind::ShaderValue)
      if (const auto* shader = comp_->nodes()->Get(std::uint32_t(p.parent))->kind_as_Shader())
        p.at_hit = on_surface(shader->point()) || shader->point() == S::ShaderPoint::AlongRay;
    p.copied = up.copies ? p.parent : up.copied;
    p.child = !up.copies ? up.child : is_definition(p.kind) || p.kind == S::NodeKind::Tracker || (p.kind == S::NodeKind::SurfaceMark && !up.copies->marks) || n.part() != S::Part::Content ? kNone : copied_children_[std::uint32_t(p.parent)]++;
  }
  p.blend = n.blend();
  e_.blends = e_.blends || p.blend != S::BlendMode::Normal;
  p.part = n.part();
  p.isolate = n.isolate();
  p.mask_kind = n.mask_kind();
  if (p.parent >= 0 && p.part == S::Part::Clip) e_.nodes[std::size_t(p.parent)].clip = std::int32_t(i);
  if (p.parent >= 0 && p.part == S::Part::Mask) e_.nodes[std::size_t(p.parent)].mask = std::int32_t(i);
  p.track.fill(-1);

  // Base values; every property unset by the node holds its unset value.
  if (const auto* props = n.properties()) {
    p.base.reserve(props->size());
    for (const S::Property* prop : *props) {
      const PropertyInfo* info = property_info(prop->id());
      if (info == nullptr) return invalid(node_name(i) + ": an unknown property", std::int32_t(i));
      // What each copy has its own of (copies.h) is no value of the node: it keeps the unset one, which nothing draws.
      if (e_.rows && e_.rows->own(i, prop->id()) != kNone) continue;
      if (!value(prop->value_type(), prop->value(), info->components, p.base.set(std::size_t(prop->id())),
                 [&] { return node_name(i) + "." + std::string(info->name); }, std::int32_t(i)))
        return false;
    }
  }

  if (const S::Footage* f = n.kind_as_Footage()) {
    auto made = std::make_shared<NodePrep::FootagePrep>();
    made->view = f->view();
    const auto clip = !made->view && e_.pkg ? ir::footage_of(*e_.pkg, *f) : std::nullopt;
    if (made->view) made->size = view_size(*comp_, *made->view);
    else if (!clip || clip->cadence.frames <= 0 || clip->cadence.num == 0 || clip->cadence.den == 0)
      return invalid(node_name(i) + ": it has no file to show, or a clip without a time", std::int32_t(i));
    else made->clip = *clip, made->size = {double(clip->width()), double(clip->height())};
    made->own_clock = made->view || clip->clip != nullptr;
    if (n.properties())
      for (const S::Property* x : *n.properties()) made->own_clock = made->own_clock && x->id() != S::PropertyId::SampleTime;
    if (made->own_clock) {
      if (clip) made->from = e_.grid.frame_start(clip->first), made->until = e_.grid.frame_start(clip->first + std::max<std::int64_t>(clip->cadence.slot, 1));
      p.base.set(std::size_t(S::PropertyId::SampleTime)).time = true;
      e_.active[std::size_t(S::PropertyId::SampleTime)] = true;  // stated nowhere, and it moves
    } else if (made->view) {
      p.base.set(std::size_t(S::PropertyId::SampleTime)).time = true;  // its picture goes by the frame's shutter too (cpp/scene, Varies)
    }
    p.footage = std::move(made);
  }

  // Embedding and domain, resolved through the parents.
  const NodePrep* parent = p.parent >= 0 ? &e_.nodes[std::size_t(p.parent)] : nullptr;
  p.embedding = n.embedding() != S::Embedding::Inherit ? n.embedding()
                : parent                               ? parent->embedding
                                                       : S::Embedding::Screen;
  p.domain = n.domain() != S::RadiometricDomain::Inherit ? n.domain()
             : parent                                    ? parent->domain
                                                         : S::RadiometricDomain::Inherit;
  if (parent) p.cut_by = parent->cut_by;
  if (n.cut_by())
    for (const std::uint32_t c : *n.cut_by())
      if (!std::ranges::binary_search(p.cut_by, c)) p.cut_by.insert(std::ranges::upper_bound(p.cut_by, c), c);
  // A node that sets PlanarInWorld itself is an in-world card (its own plane, its own
  // domain); content that inherits the embedding lies on its nearest such ancestor.
  if (p.embedding == S::Embedding::PlanarInWorld)
    p.card = n.embedding() == S::Embedding::Inherit && parent ? parent->card : std::int32_t(i);
  p.in_view = parent && (std::uint32_t(p.parent) == e_.view_group || parent->in_view);
  p.beside = (parent && parent->beside) || (p.kind == S::NodeKind::Group && n.kind_as_Group()->space());

  switch (p.kind) {
    case S::NodeKind::Group:
    case S::NodeKind::FlexContainer:
    case S::NodeKind::GridContainer:
    case S::NodeKind::Tracker:  // no geometry: one property, Value (C3 AD6)
    case S::NodeKind::GradientStop:  // definitions: values that their users read (package.fbs)
    case S::NodeKind::StopList:
    case S::NodeKind::LinearGradient:
    case S::NodeKind::RadialGradient:
    case S::NodeKind::SoftPicture:
    case S::NodeKind::ImagePaint:
    case S::NodeKind::Shader:
    case S::NodeKind::Inside:
    case S::NodeKind::ShaderValue:
    case S::NodeKind::FieldPaint:
    case S::NodeKind::FieldSet:
    case S::NodeKind::FormLamp:
    case S::NodeKind::FormPaint:
    case S::NodeKind::FormLight:
    case S::NodeKind::Table:
    case S::NodeKind::Edge:
    case S::NodeKind::EdgePlace:
    case S::NodeKind::SampledField:
    case S::NodeKind::Wind:
    case S::NodeKind::Pin:
    case S::NodeKind::Vent:
    case S::NodeKind::Bake:
    case S::NodeKind::FrameFinish:
    case S::NodeKind::Footage:
    case S::NodeKind::SurfaceMark:  // marks() has what it says, once every node is there
      return true;
    case S::NodeKind::Rig:
      return rig(i);
    case S::NodeKind::ColorScale:
      e_.scales = true;
      if (const auto scale = ColourScale::of(*comp_, i); scale && !scale->none()) e_.colourless = true;
      return true;
    case S::NodeKind::Copies: {
      const S::Copies& c = *n.kind_as_Copies();
      auto made = std::make_shared<NodePrep::CopiesPrep>();
      made->table = c.table(), made->flat = flat_copies_[i] != 0, made->marks = mark_copies_[i] != 0, made->thins = c.thins();
      p.copies = std::move(made);  // rows() has the rest
      return true;
    }
    case S::NodeKind::Lines: {
      const S::Lines& l = *n.kind_as_Lines();
      auto made = std::make_shared<NodePrep::SpaceLinesPrep>();
      made->table = l.table(), made->lines = &l;
      made->dots = l.dots(), made->closed = l.closed(), made->covers = l.covers(), made->in_space = l.width_in() == S::LineWidth::Space;
      made->cap = l.cap(), made->most_smear = float(l.most_smear()), made->glow = l.glow();
      p.space_lines = std::move(made);  // rows() has the rest
      e_.space_lines = true;
      return true;
    }
    case S::NodeKind::WideLight:
    case S::NodeKind::Form: {  // the numbers of a room or a form, as an ExprPath's points
      ExprPathPrep& x = p.expr_path;
      const auto* values = n.kind_as_Form() ? n.kind_as_Form()->values() : n.kind_as_WideLight()->values();
      if (const auto* o = values ? values->outputs() : nullptr) x.points.assign(o->begin(), o->end());
      x.program = compile(x.points, 0, [&] { return node_name(i) + "'s marks"; }, std::int32_t(i));
      if (!x.program) return false;
      x.per_instant = expr_path_varies(facts_, x.points) || reads(x.points);
      p.expr_path_time = x.per_instant && timed(x.points);
      if (!x.per_instant) p.geometry.path = realize_expr_path(x, 0.0, {});
      return true;
    }
    case S::NodeKind::RestMesh: {  // its corners now, as a LinearPath's points
      const S::RestMesh& mesh = *n.kind_as_RestMesh();
      const auto resource = [&](std::uint32_t r) { return e_.container->resource(r); };
      if (auto why = rest_mesh_refusal(mesh, std::uint32_t(e_.container->resources.size()), resource); !why.empty())
        return invalid(node_name(i) + ": " + why, std::int32_t(i));
      p.net = flatbuffers::GetRoot<S::RestPlaces>(resource(mesh.mesh()->index()).data());
      p.linear = prepare_rest_mesh(mesh, resource);
      return sum(i, node_name(i) + "'s values", p);
    }
    case S::NodeKind::Camera:
      p.projection = n.kind_as_Camera()->projection();
      return true;
    case S::NodeKind::Light: {
      const S::Light& l = *n.kind_as_Light();
      p.light = l.kind();
      p.casts_shadows = l.casts_shadows();
      if (p.light == S::LightKind::Directional) p.angular_size = float(l.angular_size());
      p.width = float(l.width()), p.height = float(l.height());
      p.two_sided = l.two_sided();
      p.automatic = l.automatic();
      if (n.properties())
        for (const S::Property* v : *n.properties()) p.parted = p.parted || v->id() == S::PropertyId::LightSpecular || v->id() == S::PropertyId::LightDiffuse;
      if (p.light == S::LightKind::Ball && l.stands_in() < e_.nodes.size()) p.stands_in = std::int32_t(l.stands_in());
      if (l.picture()) {
        auto made = std::make_shared<NodePrep::SkyImage>();
        const auto* data = resource<S::ImageData>(l.picture(), "picture", i, &made->image);
        const std::string why = data ? sky_picture_problem(e_.container->resource(l.picture()->index())) : std::string();
        if (!why.empty()) invalid(node_name(i) + ": its picture " + why, std::int32_t(i));
        if (!data || !why.empty()) return false;
        made->seen = !l.unseen();
        if (l.caps())
          for (const S::SkyCap* c : *l.caps()) {
            const S::Vec3& to = c->direction();
            const double length = std::hypot(to.x(), to.y(), to.z());
            made->caps.push_back({to.x() / length, to.y() / length, to.z() / length, c->half_angle(), c->level()});
          }
        made->parts = sky_parts(*data, made->caps);
        p.sky_image = std::move(made);
        if (!p.beside) e_.sky_picture = std::int32_t(i);
      }
      return true;
    }
    case S::NodeKind::Cutter:
      p.cutter = n.kind_as_Cutter()->shape();
      e_.cutters = true;
      return true;
    case S::NodeKind::Density: {
      const S::Density& a = *n.kind_as_Density();
      p.density = {a.kind(), a.covers(), a.kind() == S::DensityKind::Halo || a.kind() == S::DensityKind::Cone || a.kind() == S::DensityKind::Shaft ? float(a.core()) : 0, float(a.height()), std::uint32_t(std::floor(1 / a.detail() + .5)), a.low() != nullptr, {}, {}, {}};
      if (const S::CloudOf* w = a.cloud()) {
        auto made = std::make_shared<decltype(p.density)::Cloud>();
        made->table = w->table(), made->columns = cloud_columns(*w);
        made->heads = float(w->heads_wide()), made->edge = float(w->edge()), made->thick = float(w->thick()), made->ragged = float(w->ragged()), made->base = w->base();
        made->wind = {float(std::cos(w->wind())), float(std::sin(w->wind()))};
        if (const S::Vec3* v = w->seed()) made->seed = {float(v->x()), float(v->y()), float(v->z())};
        p.density.cloud = std::move(made);  // rows() has the rest
      }
      if (a.low()) p.density.low = {float(a.low()->x()), float(a.low()->y()), float(a.low()->z())}, p.density.high = {float(a.high()->x()), float(a.high()->y()), float(a.high()->z())};
      return true;
    }
    case S::NodeKind::Path2D:
    case S::NodeKind::Text:
    case S::NodeKind::Equation:
    case S::NodeKind::Surface:
    case S::NodeKind::Glyph:
      return geometry(i);
    case S::NodeKind::NONE:
      return invalid(node_name(i) + ": no kind", std::int32_t(i));
    default:
      return unsupported(node_name(i) + ": the node kind " + std::string(S::EnumNameNodeKind(p.kind)) +
                             " is reserved for a later phase",
                         std::int32_t(i));
  }
}

/// The definitions node i uses, once every node is there (validate.cpp check_paints holds what a use may name).
bool Preparer::paints(std::uint32_t i) {
  if (e_.nodes[i].stands_in >= 0) e_.nodes[std::size_t(e_.nodes[i].stands_in)].houses = true;
  const NodePrep* above = e_.nodes[i].parent >= 0 ? &e_.nodes[std::size_t(e_.nodes[i].parent)] : nullptr;
  e_.nodes[i].sourced = comp_->nodes()->Get(i)->part() == S::Part::Source || (above && (above->sourced || above->flat_copies()));
  const S::Path2D* path = comp_->nodes()->Get(i)->kind_as_Path2D();
  const S::Surface* surface = comp_->nodes()->Get(i)->kind_as_Surface();
  const std::uint32_t inside = inside_of(*comp_->nodes()->Get(i));
  if (const std::uint32_t material = material_of(*comp_->nodes()->Get(i)); material != 0xFFFFFFFFu) e_.nodes[i].shader = std::int32_t(material);
  if (const std::uint32_t matter = matter_of(*comp_, *comp_->nodes()->Get(i)); matter != 0xFFFFFFFFu) e_.nodes[i].matter = std::int32_t(matter);
  const std::uint32_t scale = scale_of(*comp_->nodes()->Get(i));
  if (const auto shaders = shaders_worn(*comp_, i); !shaders.empty() || inside != 0xFFFFFFFFu || scale != 0xFFFFFFFFu) {
    NodePrep& p = e_.nodes[i];
    const auto values = [&](std::uint32_t of) {
      for (const std::uint32_t c : e_.nodes[of].children)
        if (e_.nodes[c].kind == S::NodeKind::ShaderValue) p.shader_values.push_back(c);
    };
    const auto takes = [&](std::uint32_t of) {
      e_.materials = true;
      for (const std::uint32_t s : shaders_of(*comp_, of)) values(s);
      for (const std::uint32_t f : fields_of(*comp_, of)) p.shader_values.push_back(f);
    };
    for (const std::uint32_t shader : shaders) takes(shader);
    if (inside != 0xFFFFFFFFu) {
      p.inside = std::int32_t(inside), values(inside);
      for (const std::uint32_t c : e_.nodes[inside].children)
        if (const S::ShaderValue* v = comp_->nodes()->Get(c)->kind_as_ShaderValue())
          for (std::size_t k = 0; k < 3; ++k)
            if (v->field() && v->field()->string_view() == std::array{"color", "way", "light"}[k]) p.inside_values[k] = c;
    }
    if (scale != 0xFFFFFFFFu) p.shader_values.push_back(scale);
    std::sort(p.shader_values.begin(), p.shader_values.end());
    p.shader_values.erase(std::unique(p.shader_values.begin(), p.shader_values.end()), p.shader_values.end());
    if (scale != 0xFFFFFFFFu) p.scale_value = p.value_at(scale);
  }
  if (!e_.nodes[i].kernel.fields.empty()) note_fields(i, e_.nodes[i].kernel.fields);
  const auto* maps = maps_of(*comp_->nodes()->Get(i));
  if (!path && !maps) return true;
  bool ok = true;
  const auto grained = [&](const S::PaintUse* use, EvaluatedPaint::Grain& to) {
    if (!use) return true;
    const auto* image = comp_->nodes()->Get(use->node())->kind_as_ImagePaint();
    const auto* data = resource<S::ImageData>(image->data(), "image", use->node(), &to.image);
    if (!data) return false;
    if (const std::string why = image_data_problem(e_.container->resource(image->data()->index())); !why.empty())
      return invalid(node_name(use->node()) + ": its image resource " + why, std::int32_t(use->node()));
    if (const auto* m = use->place()) std::copy_n(m->m()->data(), 6, to.place.begin());
    to.size = {data->width(), data->height()};
    to.wrap_u = image->wrap_u(), to.wrap_v = image->wrap_v();
    return true;
  };
  // Whether another node may order `n`, the user, or one above them.
  const auto placed = [&](std::uint32_t n) {
    bool any = false;
    for (const std::uint32_t from : {i, n})
      for (std::int32_t a = std::int32_t(from); a >= 0; a = e_.nodes[std::size_t(a)].parent) any = any || e_.nodes[std::size_t(a)].ordered;
    return any;
  };
  // `node`, a SoftPicture. `shades`: a form is shaded by it, and what it is of has a step at it (reads.cpp).
  const auto shows = [&](NodePrep::PaintPrep& out, std::uint32_t node, const S::SoftPicture& g, bool shades) {
    out.soft = true;
    out.source = g.source();
    out.common = common_above(i, g.source(), [&](std::uint32_t m) { return e_.nodes[m].parent; });
    out.placed = placed(g.source());
    out.tinted = g.tinted();
    out.inverse = g.inverse();
    out.interpolation = g.interpolation();
    e_.nodes[shades ? node : g.source()].pictured = true;
  };
  // `rest`: the net of the drawing that paints with it.
  const auto of = [&](this const auto& self, const S::PaintUse* use, std::uint32_t rest = kNone) -> std::shared_ptr<const NodePrep::PaintPrep> {
    if (!use) return nullptr;
    const S::Node& def = *comp_->nodes()->Get(use->node());
    auto out = std::make_shared<NodePrep::PaintPrep>();
    out->node = use->node();
    out->box = use->unit() == S::PaintUnit::Box;
    out->shader = def.kind_type() == S::NodeKind::Shader;
    if (use->unit() == S::PaintUnit::Rest) out->rest = rest;
    if (const auto* m = use->place()) std::copy_n(m->m()->data(), 6, out->place.begin());
    const auto take = [&](const auto& g) {
      ok = grained(g.grain(), out->grain) && ok;
      out->spread = g.spread();
      out->interpolation = g.interpolation();
      out->premultiplied = g.premultiplied();
      if (g.stops() < e_.nodes.size()) out->stops = e_.nodes[g.stops()].children;
    };
    if (const auto* g = def.kind_as_LinearGradient()) take(*g);
    if (const auto* g = def.kind_as_RadialGradient()) take(*g), out->radial = true;
    if (const auto* g = def.kind_as_SoftPicture()) shows(*out, use->node(), *g, false);
    // The image or the numbers that node `at` names, by what `problem` finds in them.
    const auto held = [&](const S::ResourceRef* ref, std::uint32_t at, ir::Hash* hash, auto&& problem) -> const S::ImageData* {
      const auto* data = resource<S::ImageData>(ref, "image", at, hash);
      const std::string why = data ? problem(e_.container->resource(ref->index())) : std::string();
      if (!why.empty()) invalid(node_name(at) + ": its image resource " + why, std::int32_t(at));
      ok = ok && data && why.empty();
      return ok ? data : nullptr;
    };
    if (const auto* g = def.kind_as_FieldPaint()) {
      out->field = true;
      out->interpolation = g->interpolation();
      out->premultiplied = g->premultiplied();
      if (g->stops() < e_.nodes.size()) out->stops = e_.nodes[g->stops()].children;
      EvaluatedPaint::Field& f = out->light;
      f.from = g->from(), f.to = g->to(), f.width = g->width(), f.height = g->height(), f.keeps_width = g->keeps_width();
      for (const std::uint32_t at : e_.nodes[use->node()].children) {
        const auto* set = comp_->nodes()->Get(at)->kind_as_FieldSet();
        if (!set) continue;
        EvaluatedPaint::FieldSet s{{}, set->distance(), set->softness(), 0, set->distance_low(), set->distance_high(), set->softness_high()};
        if (!held(set->data(), at, &s.picture, [&](auto bytes) { return field_set_problem(*set, bytes); })) return nullptr;
        out->sets.push_back(at), f.sets.push_back(s);
      }
      if (const auto* grain = g->grain(); grain && g->grain_strength() != 0) {
        const auto* image = comp_->nodes()->Get(grain->node())->kind_as_ImagePaint();
        const auto* data = held(image->data(), grain->node(), &f.grain, image_numbers_problem);
        if (!data) return nullptr;
        if (const auto* m = grain->place()) std::copy_n(m->m()->data(), 6, f.grain_place.begin());
        f.grain_size = {data->width(), data->height()};
        f.grain_u = image->wrap_u(), f.grain_v = image->wrap_v();
        f.grain_strength = g->grain_strength();
      }
    }
    if (const auto* g = def.kind_as_FormPaint()) {
      const auto stand_of = [&](std::uint32_t n) {  // how the planes stand that the user and `n` lie on
        std::vector<std::uint32_t> all = layers_under(*comp_, i);
        for (const std::uint32_t l : layers_under(*comp_, n))
          if (std::ranges::find(all, l) == all.end()) all.push_back(l);
        return all;
      };
      const auto sheet = [&](std::uint32_t n) {
        const auto* p = comp_->nodes()->Get(n)->kind_as_Form()->pieces()->Get(0);
        const bool apart = lie_apart(*comp_, i, n);
        return PaintPrep::Sheet{n, p->from(), p->to(), common_above(i, n, [&](std::uint32_t m) { return e_.nodes[m].parent; }), apart,
                                apart ? stand_of(n) : std::vector<std::uint32_t>{}};
      };
      if (g->stands() != kNone) out->stands = sheet(g->stands());
      out->form = g->form();
      out->lit.wide = g->wide();
      if (g->wide() != kNone) e_.nodes[g->wide()].pictured = true;
      std::vector<const S::ImageData*> heights;  // of the pieces that are pictures
      const auto pieces_of = [&](std::uint32_t form) -> std::shared_ptr<const std::vector<EvaluatedPaint::FormPiece>> {
        auto pieces = std::make_shared<std::vector<EvaluatedPaint::FormPiece>>();
        heights.clear();
        for (const S::FormPiece* q : *comp_->nodes()->Get(form)->kind_as_Form()->pieces()) {
          EvaluatedPaint::FormPiece one{q->shape(), q->from(), q->to(), q->flat(), {}, q->channel(), {1, 0, 0, 1, 0, 0}, q->width(), q->height(), q->low(), q->high()};
          if (const auto* m = q->place()) std::copy_n(m->m()->data(), 6, one.place.begin());
          if (out->rest != kNone) {  // the picture lies at rest, through the use's place too
            const std::array<double, 6> a = out->place, m = one.place;
            for (std::size_t k = 0; k < 6; k += 2)
              for (std::size_t r = 0; r < 2; ++r) one.place[k + r] = a[r] * m[k] + a[2 + r] * m[k + 1] + (k == 4 ? a[4 + r] : 0);
          }
          const bool picture = q->shape() == S::FormShape::Picture;
          heights.push_back(picture ? held(q->picture(), form, &one.picture, [&](auto bytes) { return form_picture_problem(*q, bytes); }) : nullptr);
          if (picture && !heights.back()) return nullptr;
          pieces->push_back(one);
        }
        return pieces;
      };
      if (!(out->lit.pieces = pieces_of(g->form()))) return nullptr;
      for (const std::uint32_t at : e_.nodes[use->node()].children) {
        const auto* l = comp_->nodes()->Get(at)->kind_as_FormLight();
        if (!l) continue;
        NodePrep::PaintPrep::LightPrep& one = out->lights.emplace_back();
        one.node = at, one.lamp = l->lamp();
        one.common = lit_above(i, l->lamp(), [&](std::uint32_t m) { return e_.nodes[m].parent; });
        if ((one.apart = lie_apart(*comp_, i, l->lamp()))) one.layers = stand_of(l->lamp());
        one.stops = e_.nodes[l->stops()].children;
        one.light.interpolation = l->interpolation(), one.light.premultiplied = l->premultiplied(), one.light.add = l->add();
        one.light.far = comp_->nodes()->Get(l->lamp())->kind_as_FormLamp()->kind() == S::FormLampKind::Far;
        one.light.from = l->from(), one.light.to = l->to(), one.light.cut = l->cut();
        one.light.rim_from = l->rim_from(), one.light.rim_to = l->rim_to(), one.light.grain = l->grain();
        one.light.on_base = l->on_base(), one.light.sheen = l->sheen(), one.strength = l->strength(), one.power = l->power();
      }
      out->lit.shade_sheen = g->shade_sheen();
      out->lit.shadow_reach = g->shadow_reach(), out->lit.shadow_softness = g->shadow_softness(), out->lit.shadow_lift = g->shadow_lift(), out->lit.shadow_spread = g->shadow_spread();
      for (std::uint32_t k = 0; g->casters() && k < g->casters()->size(); ++k) {
        const S::FormCaster& c = *g->casters()->Get(k);
        if (c.picture() == kNone && (c.node() == i || c.form() == g->form())) continue;  // no capsule shades itself
        NodePrep::PaintPrep::CasterPrep& one = out->casters.emplace_back();
        one.node = c.node(), one.form = c.form(), one.raise = c.raise(), one.filled = c.filled(), one.lies = c.lies();
        one.common = common_above(i, c.node(), [&](std::uint32_t m) { return e_.nodes[m].parent; });
        if ((one.apart = lie_apart(*comp_, i, c.node()))) one.layers = stand_of(c.node());
        one.placed = placed(c.node());
        if (c.stands() != kNone) one.stands = sheet(c.stands());
        if (c.picture() != kNone) {
          one.shadow = c.shadow();
          if (c.softer())
            for (const std::uint32_t n : *c.softer()) {
              auto level = std::make_shared<PaintPrep>();
              level->node = n;
              shows(*level, n, *comp_->nodes()->Get(n)->kind_as_SoftPicture(), true);
              one.softer.push_back(std::move(level));
            }
          auto by = std::make_shared<NodePrep::PaintPrep>();
          by->node = c.picture();
          shows(*by, c.picture(), *comp_->nodes()->Get(c.picture())->kind_as_SoftPicture(), true);
          one.picture = std::move(by), one.height = c.height(), one.far = c.far(), one.inverse = c.inverse(), one.lamp = c.lamp();
          continue;
        }
        if (c.form() == kNone) continue;
        auto own = std::make_shared<std::vector<EvaluatedPaint::FormPiece>>();
        for (const S::FormPiece* q : *comp_->nodes()->Get(c.form())->kind_as_Form()->pieces())
          if (q->shape() == S::FormShape::Capsule) own->push_back({.from = q->from(), .to = q->to(), .flat = one.stands ? 1 : q->flat()});
        one.pieces = std::move(own);
      }
      if (std::ranges::any_of(out->casters, [](const auto& c) { return c.lies && !c.picture; })) {
        const std::uint32_t form = g->ground() == kNone ? g->form() : g->ground();
        auto pieces = pieces_of(form);
        if (!pieces) return nullptr;
        out->ground = std::make_shared<const Ground>(Ground{form, std::move(pieces), std::move(heights)});
      }
      if (g->base() && !(out->base = self(g->base(), rest))) return nullptr;
      if (const auto* strokes = g->strokes()) {
        const auto* image = comp_->nodes()->Get(strokes->node())->kind_as_ImagePaint();
        const auto* data = held(image->data(), strokes->node(), &out->lit.strokes, image_numbers_problem);
        if (!data) return nullptr;
        if (const auto* m = strokes->place()) std::copy_n(m->m()->data(), 6, out->lit.strokes_place.begin());
        out->lit.strokes_size = {data->width(), data->height()};
        out->lit.strokes_u = image->wrap_u(), out->lit.strokes_v = image->wrap_v();
        out->lit.stroke_reach = g->stroke_reach(), out->lit.stroke_share = g->stroke_share(), out->lit.torn = g->torn();
      }
    }
    if (const auto* g = def.kind_as_ImagePaint()) {
      if (g->footage() < e_.nodes.size()) {
        const auto& shown = e_.nodes[g->footage()].footage;
        if (!shown) return ok = false, nullptr;  // said where the node was read
        out->footage = g->footage();
        out->size = shown->size;
      } else {
        const auto* data = held(g->data(), use->node(), &out->data, image_data_problem);
        if (!data) return nullptr;
        out->size = {double(data->width()), double(data->height())};
      }
      out->image = true;
      out->tinted = g->tinted();
      out->pixelated = g->pixelated();
      out->wrap_u = g->wrap_u(), out->wrap_v = g->wrap_v();
    }
    e_.pictures = e_.pictures || out->soft || out->image || out->field || out->form != kNone || out->rest != kNone || !out->grain.image.is_zero();
    return out;
  };
  NodePrep& p = e_.nodes[i];
  if (maps) {
    p.cut = surface ? float(surface->cut()) : 0;
    for (const S::SurfaceMap* m : *maps)
      if (auto paint = of(m->paint())) {
        const auto* image = comp_->nodes()->Get(paint->node)->kind_as_ImagePaint();
        if (image && image->data() && flatbuffers::GetRoot<S::ImageData>(e_.container->resource(image->data()->index()).data())->file())
          return invalid(node_name(i) + "'s image " + node_name(paint->node) + " is a file: a surface's is its pixels", std::int32_t(i));
        p.maps.push_back({m->kind(), std::move(paint), m->uv_set(), m->alpha(), float(m->strength())});
      }
    return ok;
  }
  p.fill_paint = of(path->fill_paint(), path->rest());
  p.stroke_paint = of(path->stroke_paint(), path->rest());
  for (std::size_t k = 0; k < p.alternates.size(); ++k) {
    const S::PathAlternate& alt = *path->source_as_PathSwitch()->alternates()->Get(std::uint32_t(k));
    const std::uint32_t rest = alt.rest() != kNone ? alt.rest() : path->rest();
    const auto its = [&](const S::PaintUse* own, const S::PaintUse* paths, const auto& prepared) {
      if (own) return of(own, rest);
      return paths && paths->unit() == S::PaintUnit::Rest && rest != path->rest() ? of(paths, rest) : prepared;
    };
    p.alternates[k].fill_paint = its(alt.fill_paint(), path->fill_paint(), p.fill_paint);
    p.alternates[k].stroke_paint = its(alt.stroke_paint(), path->stroke_paint(), p.stroke_paint);
  }
  p.whole = path->source_type() == S::PathSource::NONE;
  if (path->edge() == kNone) return ok;
  auto edge = std::make_shared<EdgePrep>();
  const S::Edge& of_it = *comp_->nodes()->Get(path->edge())->kind_as_Edge();
  EvaluatedEdge& known = edge->edge;
  edge->node = path->edge();
  for (const std::uint32_t at : e_.nodes[edge->node].children)
    if (e_.nodes[at].kind == S::NodeKind::EdgePlace) edge->places.push_back(at);
  if (of_it.stops() < e_.nodes.size()) edge->stops = e_.nodes[of_it.stops()].children;
  known.from = of_it.from(), known.to = of_it.to();
  known.interpolation = of_it.interpolation(), known.premultiplied = of_it.premultiplied();
  if (!grained(of_it.grain(), known.grain)) return false;
  if (of_it.grain()) {
    // Where the fill lies, but a fill that stays while its drawing is bent.
    const auto lies = [&](SourcePrep& s, std::uint32_t rest) {
      if (!s.fill_paint || s.fill_paint->rest != kNone) s.grain_rest = rest;
    };
    lies(p, path->rest());
    for (std::size_t k = 0; k < p.alternates.size(); ++k) {
      const std::uint32_t rest = path->source_as_PathSwitch()->alternates()->Get(std::uint32_t(k))->rest();
      lies(p.alternates[k], rest != kNone ? rest : path->rest());
    }
  }
  p.edge = std::move(edge);
  e_.pictures = true;
  return ok;
}

/// The maker's own inputs have to be present at every step where a kernel reads the field.
void Preparer::note_fields(std::uint32_t i, std::span<const KernelField> fields) {
  e_.materials = true;
  auto& given = e_.nodes[i].kernel.given;
  for (const KernelField& f : fields) {
    if (!f.field->made(f.column)) continue;
    const std::uint32_t maker = comp_->nodes()->Get(f.node)->kind_as_SampledField()->columns()->Get(f.column)->maker();
    for (const std::uint32_t s : shaders_of(*comp_, maker))
      for (const std::uint32_t c : e_.nodes[s].children)
        if (e_.nodes[c].kind == S::NodeKind::ShaderValue) given.push_back(c);
    for (const std::uint32_t g : fields_of(*comp_, maker)) given.push_back(g);
  }
}

/// What each Copies, each Lines and each Cloud asks of its table's rows, once every node is there.
bool Preparer::rows() {
  const auto reader = [&](std::uint32_t i, const char* what) {
    return unsupported(node_name(i) + ": " + what + " needs a row whose value depends on a field made by a shader. Its numbers are the card's alone; use a stored field or a formula instead", std::int32_t(i));
  };
  const auto kernels = [&](std::uint32_t i, const NodePrep::RowsPrep& use) {
    for (const auto& ask : {use.places, use.looks}) {
      if (!ask) continue;
      if (!ask->plan.error.empty()) return unsupported(node_name(i) + ": its row formula " + ask->plan.error, std::int32_t(i));
      if (!ask->plan.textures) continue;
      for (const auto& v : ask->plan.values)
        if (v.fields) {
          for (const auto& f : v.fields->reads)
            if (!GridTexture::of(*comp_->nodes()->Get(f.node)->kind_as_SampledField()))
              return unsupported(node_name(i) + ": its row formula reads a grid larger than one texture", std::int32_t(i));
          note_fields(i, v.fields->reads);
        }
    }
    return true;
  };
  const auto follows = [&](std::uint32_t i, NodePrep::RowsUse& made) {
    RowSources from = row_sources(*comp_, e_.graph, i);
    made.time = timed(from.outputs) || this->made(from.outputs);
    made.outputs = std::move(from.outputs);
    for (const std::uint32_t t : from.tables)
      if (e_.rows->table(t)->samples()) made.tables.push_back(t);
  };
  for (std::uint32_t i = 0; e_.space_lines && i < e_.nodes.size(); ++i) {
    if (!e_.nodes[i].space_lines) continue;
    auto made = std::make_shared<NodePrep::SpaceLinesPrep>(*e_.nodes[i].space_lines);
    const auto columns = line_columns(*comp_->nodes()->Get(i)->kind_as_Lines());
    std::vector<std::uint32_t> places, looks;
    for (std::size_t v = 0; v < kLineValues; ++v) {
      if (columns[v] == kNone) continue;
      auto& ask = line_value_moves(LineValue(v)) ? places : looks;
      made->values[v] = std::uint32_t(ask.size());
      ask.push_back(columns[v]);
    }
    made->places = std::make_shared<const RowAsk>(e_.rows->keeping(made->table, places, made->values[std::size_t(LineValue::Place)]));
    if (!looks.empty()) made->looks = std::make_shared<const RowAsk>(e_.rows->keeping(made->table, looks));
    const RowTable& table = *e_.rows->table(made->table);
    made->rows = table.rows();
    const std::uint32_t color = columns[std::size_t(LineValue::Color)];
    made->origin = made->places->origin;
    if (color != kNone) made->color_width = std::uint8_t(e_.rows->width(made->table, color)), made->color_encoded = e_.rows->kind(made->table, color) == S::ColumnKind::Color;
    follows(i, *made);
    if (!kernels(i, *made)) return false;
    e_.nodes[i].space_lines = std::move(made);
  }
  std::set<std::uint32_t> asked;  // the nodes whose box something reads
  if (const auto* reads = comp_->reads(); reads && e_.rows)
    for (const S::Read* r : *reads)
      if (r->channel() == S::ReadChannel::AnchorBox || r->channel() == S::ReadChannel::PointsBox) asked.insert(r->node());
  std::set<std::uint32_t> labelled;
  if (const auto* groups = comp_->names(); groups && e_.rows)
    for (const auto* group : *groups)
      if (group->names())
        for (const auto* name : *group->names())
          if (name->places())
            for (const auto* place : *name->places())
              if (!place->point() && place->node() != kNone) labelled.insert(place->node());
  const auto boxed = [&](std::uint32_t node) {
    for (std::int64_t up = node; up >= 0; up = e_.nodes[std::size_t(up)].parent)
      if (asked.contains(std::uint32_t(up))) return true;
    return false;
  };
  for (std::uint32_t i = 0; e_.rows && i < e_.nodes.size(); ++i) {
    if (const auto& lines = e_.nodes[i].space_lines; lines && boxed(i)) {
      const auto& l = *lines->lines;
      // line_points follows only the geometry, including the groups and distances held with the looks.
      if (lines->places->plan.made || (lines->looks && (lines->looks->plan.needs_card(l.table(), l.line()) || lines->looks->plan.needs_card(l.table(), l.along()))))
        return reader(i, "the box of these lines");
    }
    if (auto& cloud = e_.nodes[i].density.cloud) {
      auto made = std::make_shared<std::remove_cvref_t<decltype(*cloud)>>(*cloud);
      follows(i, *made);
      if (this->made(made->outputs)) return reader(i, "a cloud, worked out on the processor,");
      cloud = std::move(made);
    }
    if (!e_.nodes[i].copies) continue;
    auto made = std::make_shared<NodePrep::CopiesPrep>(*e_.nodes[i].copies);
    const S::Copies& c = *comp_->nodes()->Get(i)->kind_as_Copies();
    std::vector<std::pair<std::uint32_t, std::uint32_t>> wanted;
    const auto want = [&](std::uint32_t column) {
      if (column == kNone) return kNone;
      wanted.push_back({made->table, column});
      return std::uint32_t(wanted.size() - 1);
    };
    const bool worked = made->flat || made->marks || boxed(i);
    if (worked) made->place = want(c.place()), made->turn = want(c.turn()), made->size = want(c.size()), made->shown = want(c.shown()), made->which = want(c.which());
    if (made->flat) {
      for (std::uint32_t k = i + 1; k < e_.nodes.size(); ++k)
        for (const S::PropertyId id : {S::PropertyId::Opacity, S::PropertyId::FillColor, S::PropertyId::FillOpacity, S::PropertyId::StrokeColor, S::PropertyId::StrokeOpacity})
          if (e_.nodes[k].copied == std::int32_t(i))
            if (const std::uint32_t column = e_.rows->own(k, id); column != kNone) made->own.push_back({k, id, want(column)});
      for (const auto& [table, column] : wanted) made->columns.push_back(column);
    } else {
      made->places = std::make_shared<const RowAsk>(e_.rows->placing(c, copied_children_[i]));
      std::vector<std::uint32_t> columns;
      for (std::uint32_t k = i + 1; k < e_.nodes.size(); ++k)
        for (const S::PropertyId id : {S::PropertyId::BaseColor, S::PropertyId::Metalness, S::PropertyId::Roughness, S::PropertyId::Emission, S::PropertyId::Opacity})
          if (e_.nodes[k].copied == std::int32_t(i))
            if (const std::uint32_t column = e_.rows->own(k, id); column != kNone) columns.push_back(column), made->look_of.push_back({k, id});
      std::set<std::uint32_t> shaders;
      for (std::uint32_t k = i + 1; k < e_.nodes.size(); ++k)
        if (const S::Surface* f = e_.nodes[k].copied == std::int32_t(i) ? comp_->nodes()->Get(k)->kind_as_Surface() : nullptr; f && shaders.insert(f->shader()).second)
          for (const std::uint32_t v : values_of(*comp_, f->shader()))
            if (const std::uint32_t column = e_.rows->own(v, S::PropertyId::ShaderElement); column != kNone)
              columns.push_back(column), made->look_of.push_back({v, S::PropertyId::ShaderElement});
      if (made->marks) {  // the writer lays each on what it lies on
        for (const auto& [node, property] : std::exchange(made->look_of, {})) made->own.push_back({node, property, want(e_.rows->own(node, property))});
      } else if (!columns.empty()) {
        made->looks = std::make_shared<const RowAsk>(e_.rows->keeping(made->table, columns));
      }
      if (const auto forms = forms_.find(std::int32_t(i)); forms != forms_.end())
        made->forms = forms->second, columns.insert(columns.end(), made->forms->columns.begin(), made->forms->columns.end());
      for (const std::uint32_t k : {c.place(), c.turn(), c.size(), c.shown(), c.which()})
        if (k != kNone) columns.push_back(k);
      made->columns = std::move(columns);
    }
    follows(i, *made);
    const RowSources by = row_sources(*comp_, e_.graph, i, false);
    made->moves = by.sampled || timed(by.outputs) || reads(by.outputs) || this->made(by.outputs);
    if (!kernels(i, *made)) return false;
    if (made->places && made->places->plan.made && !labelled.empty())
      for (std::int64_t up = i; up >= 0; up = e_.nodes[std::size_t(up)].parent)
        if (labelled.contains(std::uint32_t(up))) return reader(i, "a label on these copies");
    // The box of the copies is worked out from that of what is copied, which nothing bounds where its rows say their numbers by a formula.
    for (std::uint32_t k = i + 1; boxed(i) && k < e_.nodes.size(); ++k)
      if (e_.nodes[k].copied == std::int32_t(i) && std::ranges::any_of(e_.nodes[k].form_values, [](const Interval& v) { return !std::isfinite(v.lo) || !std::isfinite(v.hi); }))
        return unsupported(node_name(k) + ": each copy bends by numbers of its own that a formula or samples give, and something reads the box round all of the copies, which is not worked out for such yet; "
                                       "read one of the copies, or give the numbers as they are", std::int32_t(k));
    if (worked) {
      if ((made->flat || made->marks) && this->made(made->outputs)) return reader(i, made->flat ? "copying a drawing in 2D" : "copying what is painted onto things");
      if (made->places && made->places->plan.made) return reader(i, "the box of these copies");
      const bool absent = e_.rows->table(made->table)->ever_absent() || wanted.empty();
      if (absent) made->itself = std::uint32_t(wanted.size());
      std::string error;
      made->rows = RowColumns::make(e_.rows, e_.graph, wanted, absent ? made->table : kNone, error);
      if (!made->rows) return invalid(node_name(i) + "'s rows: " + error, std::int32_t(i));
    }
    e_.nodes[i].copies = std::move(made);
  }
  return true;
}

/// Which nodes show as one (NodePrep::picture), once every node and track is there (validate.cpp check_groups holds
/// where a clip, a mask and a group may be).
void Preparer::groups() {
  const std::uint32_t count = std::uint32_t(e_.nodes.size());
  const auto constant = [](const NodePrep& p, S::PropertyId id) -> std::optional<double> {
    const ValueSource& v = p.base[std::size_t(id)];
    if (p.track[std::size_t(id)] >= 0 || v.program || v.reads || v.time) return std::nullopt;
    return v.values[0];
  };
  bool any = false;
  for (std::uint32_t i = 0; i < count; ++i) {
    NodePrep& p = e_.nodes[i];
    p.isolate = p.isolate || p.mask >= 0 || constant(p, S::PropertyId::LayerOpacity) != 1.0;
    p.picture = p.isolate || p.clip >= 0;
    if (p.blend != S::BlendMode::Normal && !p.picture) {
      // What each copy has its own of is no value of the node (node()), and may show.
      const auto own = [&](S::PropertyId id) { return p.copied >= 0 && e_.rows && e_.rows->own(i, id) != kNone; };
      const auto never = [&](S::PropertyId id) { return !own(id) && constant(p, id) == 0.0; };
      const bool alone = std::none_of(p.children.begin(), p.children.end(), [&](std::uint32_t c) {
        return !is_definition(e_.nodes[c].kind) && e_.nodes[c].kind != S::NodeKind::Tracker;
      });
      const bool one_draw = (p.kind == S::NodeKind::Path2D || p.kind == S::NodeKind::Glyph) && alone && !p.lattice &&
                            (never(S::PropertyId::FillOpacity) || never(S::PropertyId::StrokeOpacity) ||
                             never(S::PropertyId::StrokeWidth));
      // One that may leave a layer that fades takes the fade with it, and its mode acts on the two (groups.h).
      bool leaves = false;
      for (std::int32_t a = p.ordered ? p.parent : -1; a >= 0; a = e_.nodes[std::size_t(a)].parent)
        leaves = leaves || e_.nodes[std::size_t(a)].isolate;
      p.picture = !one_draw || leaves;
    }
    any = any || p.picture || p.part != S::Part::Content;
    p.fades = (p.kind == S::NodeKind::Group || p.flat_copies()) && (p.isolate || p.blend != S::BlendMode::Normal);
  }
  // Up from each node whose mode asks for it, and into whatever a node that may stand elsewhere can stand in.
  std::vector<std::int32_t> into;
  const auto around = [&](const NodePrep& p) {
    into.push_back(p.parent);
    if (p.ordered)
      for (std::uint32_t by : p.ordered->reach) into.push_back(e_.nodes[by].parent);
  };
  for (const NodePrep& p : e_.nodes)
    if (p.blend != S::BlendMode::Normal && p.blend != S::BlendMode::Plus) around(p);
  while (!into.empty()) {
    const std::int32_t at = into.back();
    into.pop_back();
    if (at < 0 || e_.nodes[std::size_t(at)].mixes) continue;
    NodePrep& p = e_.nodes[std::size_t(at)];
    p.mixes = true;
    if (!p.isolate) around(p);
  }
  if (!any) return;
  for (std::uint32_t i = 0; i < count; ++i)
    if (const NodePrep& p = e_.nodes[i]; p.picture || p.part != S::Part::Content || p.ordered) e_.grouped.push_back(i);
  e_.group_of.assign(count, -1);
  for (std::uint32_t i = 0, g = 0; i < count; ++i) {  // parents precede children
    const NodePrep& p = e_.nodes[i];
    const std::int32_t up = p.parent >= 0 ? e_.group_of[std::size_t(p.parent)] : -1;
    e_.group_of[i] = up;
    if (g == e_.grouped.size() || e_.grouped[g] != i) continue;
    e_.group_of[i] = std::int32_t(g++);
    e_.group_up.push_back(up);
  }
}

Bounds path_data_bounds(const S::PathData& data) {
  Bounds b;
  if (const auto* pts = data.points())
    for (std::uint32_t k = 0; k + 1 < pts->size(); k += 2) extend(b, pts->Get(k), pts->Get(k + 1), 0);
  return b;
}

bool Preparer::geometry(std::uint32_t i) {
  const S::Node& n = *comp_->nodes()->Get(i);
  NodePrep& p = e_.nodes[i];
  const std::string name = node_name(i);
  if (p.draws_2d()) {
    if (p.embedding == S::Embedding::Curve3D)
      return unsupported(name + ": Curve3D content (a camera-scaled ribbon or a tube) is not evaluated yet",
                         std::int32_t(i));
    if (p.embedding == S::Embedding::Screen && p.domain == S::RadiometricDomain::SceneReferred)
      return unsupported(name +
                             ": scene-referred Screen content (a camera-locked plane inside the 3D pass) is not "
                             "evaluated yet; make it display-referred",
                         std::int32_t(i));
    // A card holds one domain for its draws (snapshot.fbs InWorldCard).
    auto resolved = [](S::RadiometricDomain d) {
      return d == S::RadiometricDomain::Inherit ? S::RadiometricDomain::DisplayReferred : d;
    };
    if (p.card >= 0 && resolved(p.domain) != resolved(e_.nodes[std::size_t(p.card)].domain))
      return unsupported(name + ": its radiometric domain differs from its in-world card's (" + node_name(std::uint32_t(p.card)) +
                             "), and a card draws in one domain; set PlanarInWorld on it, or on a group above it, "
                             "to give it a card of its own",
                         std::int32_t(i));
  }
  switch (p.kind) {
    case S::NodeKind::Path2D: {
      const S::Path2D& path = *n.kind_as_Path2D();
      p.fill_rule = path.fill_rule();
      p.join = path.join();
      p.cap = path.cap();
      p.miter_limit = path.miter_limit();
      if (!source(i, path)) return false;
      // Trim and dash (C3 V2), only where the path declares one.
      const bool tracked = path_ops_tracked_.count(i) != 0;
      const bool declared = trims(i) || path.dash() != nullptr || path.trim_mode() != S::TrimMode::Proportion;
      if (p.lattice && (declared || warped_.count(i)))  // the read path is not what a frame draws
        return invalid(name + ": a LatticeLines path takes no trim, dash or warp", std::int32_t(i));
      // A trail takes none (check_trails refuses any off its default): its range is its geometry. Nor
      // does a redraw slot (check_redraw_slots refuses any off its default): its geometry is its entry's.
      const PathOpsSpec spec{path.trim_mode(), path.dash()};
      if (declared && !by_length(i, name, path, spec)) return false;
      if (declared && !p.trail && !p.slot && !prepare_path_ops(spec, n, tracked, p.ops, name, d_)) return false;
      if (p.ops.any && p.geometry.kind == NodeGeometry::Kind::PathResource) ops_on_resource(i);
      // A constant evaluated source (a SampledCurve, an ExprPath realized once): the object every
      // instant starts from (run_geometry), so its spline is made here too (C3 V7's lift 1).
      if (p.ops.any && p.geometry.kind == NodeGeometry::Kind::Path && p.geometry.path)
        prepare_ops_source(p.ops, p.geometry.path);
      return looks(i, spec);
    }
    case S::NodeKind::Glyph: {
      // Its item's outline, in the outline's own units (C3 AD9; glyph_nodes.h): choice 0's in
      // `geometry`, and, for a glyph that chooses, every choice's in `choice_items`; and its outlines
      // (Glyph.outlines), its choices after those.
      p.glyph = true;
      if (!prepare_glyph(*e_.container, *typeset_, i, p.glyph_prep, name, d_)) return false;
      if (!alternates(i, n.kind_as_Glyph()->outlines(), "outline")) return false;
      bool chooses = p.glyph_choices() + p.alternates.size() > 1 || choice_tracked_.count(i) != 0;
      if (const auto* props = n.properties())
        for (const S::Property* prop : *props) chooses = chooses || prop->id() == S::PropertyId::Choice;
      // The same trim metric applies to each selectable outline, in its own units.
      const PathOpsSpec spec{n.kind_as_Glyph()->trim_mode()};
      if (trims(i) && !prepare_path_ops(spec, n, path_ops_tracked_.count(i) != 0, p.ops, name, d_)) return false;
      for (std::uint32_t k = 0; k < (chooses ? p.glyph_choices() : 1); ++k) {
        const S::ResourceRef ref(p.glyph_item(k).outline);
        ir::Hash hash;
        const auto* data = resource<S::PathData>(&ref, "outline", i, &hash);
        if (!data) return false;
        if (k == 0) {
          p.geometry = {NodeGeometry::Kind::PathResource, hash, nullptr};
          p.local_bounds = path_data_bounds(*data);
          p.path_data = data;
          if (p.ops.any) ops_on_resource(i);
        }
        if (chooses) {
          NodePrep::ChoiceItem item{hash, k == 0 ? p.local_bounds : path_data_bounds(*data), data, nullptr};
          if (p.ops.any && k == 0) item.ops_source = p.ops_source;
          if (p.ops.any && k) prepare_ops_source(p.ops, item.ops_source = std::make_shared<EvaluatedPath>(evaluated_path(*data)));
          p.choice_items.push_back(std::move(item));
        }
      }
      p.chooses = chooses;
      return looks(i, spec);
    }
    case S::NodeKind::Text:
    case S::NodeKind::Equation: {
      // A typeset node that declares Glyph children draws through them (C3 AD9).
      if (glyph_parents_.count(i) && declares_glyphs(*typeset_, i)) {
        if (warped_.count(i))  // its own geometry draws nothing to warp
          return invalid(name + ": a WarpClip on a " + std::string(S::EnumNameNodeKind(n.kind_type())) +
                             " drawn by its Glyph children, which has no points of its own; warp the glyphs",
                         std::int32_t(i));
        return true;
      }
      const S::TypesetResult* typeset = typeset_->of(i);
      if (typeset == nullptr)
        return invalid(name + ": no typeset result; the package was built without typesetting its text",
                       std::int32_t(i));
      ir::Hash hash;
      const auto* data = resource<S::PathData>(typeset->outlines(), "outline", i, &hash);
      if (!data) return false;
      if (auto why = path_data_problem(e_.container->resource(typeset->outlines()->index())); !why.empty())
        return invalid(name + ": its outline resource " + why, std::int32_t(i));
      p.geometry = {NodeGeometry::Kind::PathResource, hash, nullptr};
      p.local_bounds = path_data_bounds(*data);
      p.path_data = data;
      return true;
    }
    case S::NodeKind::Surface: {
      const S::Surface& s = *n.kind_as_Surface();
      if (p.domain == S::RadiometricDomain::DisplayReferred && !p.cut_by.empty() && matter_of(*comp_, n) != 0xFFFFFFFFu)
        return invalid(name + ": it is drawn without light (display-referred), and the shader that says what it is made of inside shows by the light that falls on a cut; "
                              "give its inside a colour", std::int32_t(i));
      p.double_sided = s.double_sided();
      p.closed = s.closed() && !p.double_sided;
      p.sheet = !s.closed() && !s.body() && s.body_with() == kNone;
      if (const auto* box = s.closed_box(); box && box->size()) {
        if (!s.closed() || box->size() != 6) return invalid(name + ": closed_box is six numbers, of a closed surface", std::int32_t(i));
        for (std::uint32_t k = 0; k < 3; ++k) {
          p.closed_box.min[k] = box->Get(k), p.closed_box.max[k] = box->Get(k + 3);
          if (!(p.closed_box.min[k] <= p.closed_box.max[k]) || !std::isfinite(p.closed_box.max[k] - p.closed_box.min[k]))
            return invalid(name + ": closed_box is no box", std::int32_t(i));
        }
      }
      p.casts_shadows = s.casts_shadows();
      p.lights_others = s.lights_others();
      p.body = s.body(), p.body_with = s.body_with();
      if (const S::ClearBody* c = s.clear()) p.clear = NodePrep::ClearPrep{float(c->ior()), float(c->depth()), c->thin()}, e_.clears = true;
      if (s.clear() && p.domain == S::RadiometricDomain::DisplayReferred) {
        d_.add(ir::code("SURFACE_CLEAR_INVALID"), name + ": it is drawn without light (display-referred), and a clear solid is seen by the light that goes through it");
        return false;
      }
      if (const auto* rest = s.at_rest())  // columns
        for (std::uint32_t c = 0; c < 4; ++c)
          for (std::uint32_t r = 0; r < 3; ++r) p.at_rest[4 * r + c] = rest->Get(3 * c + r);
      if (s.color_by() && !color_by(i, *s.color_by())) return false;
      const LayersStated layers = p.domain == S::RadiometricDomain::DisplayReferred ? LayersStated{} : layers_stated(i, n, s);
      p.overlaid = layers.any, e_.overlaid = e_.overlaid || layers.any;
      e_.glosses = e_.glosses || layers.gloss;
      if (p.overlaid && s.shader() != 0xFFFFFFFFu) {
        d_.add(ir::code("NOT_DRAWN_YET"), name + ": it has a shader's material and a coat, a sheen or a gloss drawn out, which lie over a surface without one alone yet");
        return false;
      }
      if (const S::SurfaceLines* l = s.lines(); l && s.shader() == 0xFFFFFFFFu)  // a shader gives all of a look
        p.lines = NodePrep::LinesPrep{l->u(), l->v(), {float(l->color()->x()), float(l->color()->y()), float(l->color()->z()), float(l->opacity())}, float(l->width())};
      const std::int64_t row = s.shader() != 0xFFFFFFFFu ? baked_shader(*e_.pkg, s.shader()) : -1;
      const std::uint32_t reads = row < 0 ? 0 : e_.pkg->baked()->shaders()->Get(std::uint32_t(row))->reads();
      if (s.shader() != 0xFFFFFFFFu && p.domain == S::RadiometricDomain::DisplayReferred)
        return invalid(name + ": it is drawn without light (display-referred), and a shader's material says how light falls on it", std::int32_t(i));
      if (const auto* codes = row >= 0 && s.bend() ? e_.pkg->baked()->shaders()->Get(std::uint32_t(row))->codes() : nullptr;
          codes && std::ranges::any_of(*codes, [](const S::ShaderCode* c) { return c->kernel() && c->kernel()->string_view() == kPlaceKernel; }))
        return unsupported(name + ": its material says where its light is asked (ILitAtPlace), which on a surface that is bent isn't drawn yet: make it an IPaintedSurface, or leave it out of the bend", std::int32_t(i));
      const auto lacks = [&](const std::string& what) {
        d_.add(ir::code("SHADER_INVALID"), name + ": its material reads " + what);
        return false;
      };
      p.lets_through = (reads & kLetsThrough) != 0 || (e_.rows && e_.rows->own(i, S::PropertyId::Opacity) != kNone);
      if (const S::ParametricSurface* ps = s.source_as_ParametricSurface()) {
        if (reads & kReadsUv2) return lacks("a second set of coordinates (kReadsUv2), and a surface given as a formula has one");
        if (reads & (kReadsColor | kReadsValue)) return lacks("a colour or a value of each vertex, and a surface given as a formula has none: work it out from its u and v (kReadsUv)");
        return surface(i, *ps);
      }
      if (const S::SampledMesh* sm = s.source_as_SampledMesh()) {
        if (reads & kReadsUv2) return lacks("a second set of (u, v), and a mesh whose points are given over time has one");
        return shape(i, *sm, reads);
      }
      if (const S::SkinnedMesh* sm = s.source_as_SkinnedMesh()) {
        if (reads & kReadsUv2) return lacks("a second set of (u, v), and a mesh that a rig bends has one");
        return skin(i, *sm, reads);
      }
      if (const S::MeshResource* mr = s.source_as_MeshResource()) {
        ir::Hash hash;
        const auto* mesh = resource<S::MeshData>(mr->data(), "mesh", i, &hash);
        if (!mesh) return false;
        if (auto why = mesh_data_problem(e_.container->resource(mr->data()->index())); !why.empty())
          return invalid(name + ": its mesh resource " + why, std::int32_t(i));
        p.vertex_colors = s.shader() == 0xFFFFFFFFu && mesh->colors() && mesh->colors()->size();
        if (p.vertex_colors && p.clear) {
          d_.add(ir::code("SURFACE_CLEAR_INVALID"), name + ": its mesh has a colour at each vertex, and a clear solid has one all through");
          return false;
        }
        if (p.color_by && p.color_by->value == S::SurfaceValue::Vertex && (!mesh->values() || !mesh->values()->size())) {
          d_.add(ir::code("SURFACE_COLOR_INVALID"), name + "'s colour by value reads Vertex, and its mesh has no numbers");
          return false;
        }
        for (std::uint32_t k = 0; s.maps() && k < s.maps()->size(); ++k) {
          const S::SurfaceMap& m = *s.maps()->Get(k);
          const auto* uvs = m.uv_set() ? mesh->uvs2() : mesh->uvs();
          const bool leans = m.kind() == S::SurfaceMapKind::Normal || m.kind() == S::SurfaceMapKind::CoatNormal || m.kind() == S::SurfaceMapKind::Anisotropy;
          if (!uvs || !uvs->size() || (leans && (!mesh->tangents() || !mesh->tangents()->size()))) {
            d_.add(ir::code("SURFACE_MAP_INVALID"), name + ": its mesh has no " + (uvs && uvs->size() ? "tangents" : "coordinates") +
                                                        " for its " + S::EnumNameSurfaceMapKind(m.kind()) + " image");
            return false;
          }
        }
        const auto given = [](const auto* of) { return of && of->size(); };
        if (layers.drawn_out && !given(mesh->tangents())) {
          d_.add(ir::code("SURFACE_MAP_INVALID"), name + ": its gloss is drawn out one way (anisotropy), and its mesh has no tangents, which say which way that is");
          return false;
        }
        if ((reads & kReadsUv) && !given(mesh->uvs())) return lacks("(u, v), and its mesh has none");
        if ((reads & kReadsUv2) && !given(mesh->uvs2())) return lacks("a second set of (u, v), and its mesh has none");
        if ((reads & kReadsColor) && !given(mesh->colors())) return lacks("a colour of each vertex (kReadsColor), and its mesh has none");
        if ((reads & kReadsValue) && !given(mesh->values())) return lacks("a value of each vertex (kReadsValue), and its mesh has none");
        const std::size_t vertices = (mesh->positions() ? mesh->positions()->size() : 0) / 3;
        for (std::size_t k = 0; k < vertices; ++k)
          extend(p.local_bounds, mesh->positions()->Get(std::uint32_t(3 * k)),
                 mesh->positions()->Get(std::uint32_t(3 * k + 1)), mesh->positions()->Get(std::uint32_t(3 * k + 2)));
        p.mesh = mesh;
        p.geometry = {NodeGeometry::Kind::Mesh, hash, nullptr};
        return true;
      }
      return invalid(name + ": a Surface with no source", std::int32_t(i));
    }
    default:
      return true;
  }
}

/// A source whose points are its own, a Path2D's (`path`) or a PathSwitch's alternate's: its geometry fixed for the
/// evaluator, or what evaluation realizes per instant.
template <class P>
bool Preparer::own_points(std::uint32_t i, const std::string& name, const P& path, SourcePrep& p,
                          const S::OutlineBake* bake) {
  switch (path.source_type()) {
    case S::PathSource::PathResource: {
      ir::Hash hash;
      const S::ResourceRef* ref = path.source_as_PathResource()->data();
      const auto* data = resource<S::PathData>(ref, "path", i, &hash);
      if (!data) return false;
      if (auto why = path_data_problem(e_.container->resource(ref->index())); !why.empty())
        return invalid(name + ": its path resource " + why, std::int32_t(i));
      p.geometry = {NodeGeometry::Kind::PathResource, hash, nullptr};
      p.local_bounds = path_data_bounds(*data);
      p.path_data = data;
      p.widest = widest(*data);
      return true;
    }
    case S::PathSource::ParametricCurve: {
      const S::ParametricCurve& c = *path.source_as_ParametricCurve();
      if (c.z() != kNone)
        return unsupported(name + ": a 3D curve (z set) needs Curve3D, which is not evaluated yet",
                           std::int32_t(i));
      const std::uint32_t size = std::uint32_t(e_.graph.nodes.size());
      const bool known = c.x() < size && c.y() < size;
      const std::uint32_t outputs[2] = {known ? same_.first(c.x()) : c.x(), known ? same_.first(c.y()) : c.y()};
      auto program = compile(outputs, 1, [&] { return name + "'s curve"; }, std::int32_t(i));
      if (!program) return false;
      p.curve_source = &c;
      p.curve = std::move(program);
      p.curve_varies = varies(outputs);
      p.curve_time = timed(outputs);
      if (!p.curve_varies) {
        p.samplings = std::make_shared<SourcePrep::Samplings>();
      } else {
        p.curve_split = std::make_shared<const Program::Split>(p.curve->split());
        p.last = std::make_shared<SourcePrep::LastSampling>();
        if (p.curve_split->instant.output_count() > 0) {
          p.timed_curve = std::make_shared<SourcePrep::TimedCurve>();
          p.timed_curve->ahead = std::make_shared<ReadsAhead>();
          p.timed_curve->ahead->reads = reads_of(e_.graph, outputs);
          p.timed_curve->chooses = p.curve_split->line.chooses();
        }
      }
      p.geometry.kind = NodeGeometry::Kind::Path;
      p.plot = true;
      return true;
    }
    case S::PathSource::SampledCurve: {
      const S::ResourceRef* ref = path.source_as_SampledCurve()->data();
      const auto* f = resource<S::SampledFunction>(ref, "sampled function", i);
      if (!f) return false;
      if (auto why = sampled_function_problem(e_.container->resource(ref->index())); !why.empty())
        return invalid(name + ": its sampled function resource " + why, std::int32_t(i));
      const std::uint32_t dims = f->dims();
      const std::uint32_t samples = std::uint32_t(f->values()->size() / dims);
      auto out = std::make_shared<EvaluatedPath>();
      PolylineWriter w{*out};
      // Sample k sits where the SDK sampled it, at numpy.linspace's k * step + min.
      const double step = (f->domain_max() - f->domain_min()) / double(samples - 1);
      for (std::uint32_t k = 0; k < samples; ++k) {
        if (dims == 1)
          w.point(k == samples - 1 ? f->domain_max() : (double(k) * step) + f->domain_min(), f->values()->Get(k));
        else
          w.point(f->values()->Get(2 * k), f->values()->Get(2 * k + 1));
      }
      p.local_bounds = path_bounds(*out);
      p.geometry = {NodeGeometry::Kind::Path, {}, std::move(out)};
      p.plot = true;
      return true;
    }
    case S::PathSource::ExprPath: {  // C3 AD6 (expr_path.h)
      const S::ExprPath& src = *path.source_as_ExprPath();
      if (auto why = expr_path_refusal(src, std::uint32_t(e_.container->resources.size()),
                                       [&](std::uint32_t r) { return e_.container->resource(r); });
          !why.empty())
        return invalid(name + ": " + why, std::int32_t(i));
      ExprPathPrep& x = p.expr_path;
      if (const auto* o = src.points() ? src.points()->outputs() : nullptr) x.points.assign(o->begin(), o->end());
      const auto bytes = e_.container->resource(src.verbs()->index());
      x.verbs = path_verbs(bytes);
      x.pieces = path_pieces(bytes);
      x.widths = path_widths(bytes);
      p.widest = widest(x.widths);
      x.program = compile(x.points, 0, [&] { return name + "'s points"; }, std::int32_t(i));
      if (!x.program) return false;
      // A read's value only an instant gives, and time: realized per instant;
      // otherwise once, here.
      x.per_instant = expr_path_varies(facts_, x.points) || reads(x.points);
      p.expr_path_time = x.per_instant && timed(x.points);
      p.geometry.kind = NodeGeometry::Kind::Path;
      if (!x.per_instant) {
        p.geometry.path = realize_expr_path(x, 0.0, {});
        p.local_bounds = path_bounds(*p.geometry.path);
      }
      return true;
    }
    case S::PathSource::LinearPath: {  // linear_path.h
      const S::LinearPath& src = *path.source_as_LinearPath();
      const auto resource = [&](std::uint32_t r) { return e_.container->resource(r); };
      if (auto why = linear_path_refusal(src, bake, std::uint32_t(e_.container->resources.size()), resource); !why.empty())
        return invalid(name + ": " + why, std::int32_t(i));
      p.captured = src.captured() != nullptr;
      const bool making = p.captured && !bake;  // the evaluator makes its matrix, once drawn (outline_capture.h)
      if (making && !e_.defer_missing_bakes)
        return invalid(name + ": a captured outline without its bake; the package skipped the outline stage", std::int32_t(i));
      p.linear = prepare_linear_path(src, bake, resource);
      p.widest = p.linear.widest();
      if (!sum(i, name + "'s values", p, making)) return false;
      p.geometry.kind = NodeGeometry::Kind::Path;
      if (p.geometry.path) p.local_bounds = path_bounds(*p.geometry.path);
      return true;
    }
    case S::PathSource::MappedPath: {  // mapped_path.h
      const S::MappedPath& src = *path.source_as_MappedPath();
      const auto resource = [&](std::uint32_t r) { return e_.container->resource(r); };
      if (auto why = mapped_path_refusal(src, std::uint32_t(e_.container->resources.size()), resource); !why.empty())
        return invalid(name + ": " + why, std::int32_t(i));
      MappedPathPrep& x = p.mapped = prepare_mapped_path(src, resource);
      x.program = compile(x.map, x.columns.columns, [&] { return name + "'s map"; }, std::int32_t(i));
      if (!x.program) return false;
      x.formula = std::make_shared<const RowFormula>(x.program);
      if (!x.keep.empty()) {
        x.keep_program = compile(x.keep, x.columns.columns, [&] { return name + "'s keep"; }, std::int32_t(i));
        if (!x.keep_program) return false;
        x.keep_formula = std::make_shared<const RowFormula>(x.keep_program);
      }
      std::vector<std::uint32_t> both = x.map;
      both.insert(both.end(), x.keep.begin(), x.keep.end());
      x.per_instant = expr_path_varies(facts_, both) || reads(both);
      p.mapped_time = x.per_instant && timed(both);
      p.geometry.kind = NodeGeometry::Kind::Path;
      if (!x.per_instant) {
        p.geometry.path = realize_mapped_path(x, 0.0, {});
        p.local_bounds = path_bounds(*p.geometry.path);
      }
      return true;
    }
    default:
      return invalid(name + ": a path source that has no points of its own", std::int32_t(i));
  }
}

/// The values of `p.linear` compiled, and its points where no instant changes them, into its geometry. `making`: its matrix
/// is not there yet.
bool Preparer::sum(std::uint32_t i, const std::string& what, SourcePrep& p, bool making) {
  LinearPathPrep& x = p.linear;
  x.program = compile(x.values, 0, [&] { return what; }, std::int32_t(i));
  if (!x.program) return false;
  x.per_instant = making || expr_path_varies(facts_, x.values) || reads(x.values);
  p.linear_time = x.per_instant && timed(x.values);
  if (!x.per_instant) p.geometry.path = realize_linear_path(x, 0.0, {});
  return true;
}

/// Node i's alternates (a PathSwitch's, a Glyph's outlines), `what` one is called. Which sources may stand here, validation
/// said (check_switches).
bool Preparer::alternates(std::uint32_t i, const flatbuffers::Vector<flatbuffers::Offset<S::PathAlternate>>* alts,
                          const char* what) {
  NodePrep& p = e_.nodes[i];
  p.alternates.resize(alts ? alts->size() : 0);
  for (std::uint32_t k = 0; k < p.alternates.size(); ++k) {
    SourcePrep& x = p.alternates[k];
    const S::PathAlternate& alt = *alts->Get(k);
    if (!own_points(i, node_name(i) + "'s " + what + " " + std::to_string(k + 1), alt, x, outline_bake(*e_.pkg, i, k)))
      return false;
    std::vector<std::uint32_t> roots = x.linear.values;
    for (const auto* more : {&x.expr_path.points, &x.mapped.map, &x.mapped.keep}) roots.insert(roots.end(), more->begin(), more->end());
    if (const auto* c = alt.source_as_ParametricCurve()) roots.insert(roots.end(), {c->x(), c->y()});
    x.reads = reads_of(e_.graph, roots);
    x.own_time = own_time(roots);
  }
  return true;
}

/// Refuses a trim or a dash that goes by the points of a MappedPath with `keep`, whose points come and go.
template <class P>
bool Preparer::by_length(std::uint32_t i, const std::string& name, const P& path, const PathOpsSpec& spec) {
  const S::MappedPath* m = path.source_as_MappedPath();
  if (!m || !m->keep()) return true;
  const S::Dash* dash = spec.dash;
  if (spec.mode == S::TrimMode::ArcLength && (!dash || (dash->pattern() && !dash->pattern()->empty()) || dash->equal_lengths())) return true;
  return invalid(name + ": a trim or a dash on a MappedPath with `keep`, whose points come and go, goes by length: "
                        "trim_mode ArcLength, and a dash of equal lengths or with a pattern", std::int32_t(i));
}

/// How each of node i's alternates is drawn: its look (package.fbs PathAlternate), or the node's own, whose trim and dash
/// `own` states.
bool Preparer::looks(std::uint32_t i, const PathOpsSpec& own) {
  NodePrep& p = e_.nodes[i];
  const S::Node& n = *comp_->nodes()->Get(i);
  const auto* alts = alternates_of(n);
  bool resource = false;
  for (std::uint32_t k = 0; k < p.alternates.size(); ++k) {
    SourcePrep& x = p.alternates[k];
    const S::PathLook* look = alts->Get(k)->look();
    x.fill_rule = look ? look->fill_rule() : p.fill_rule;
    x.join = look ? look->join() : p.join;
    x.cap = look ? look->cap() : p.cap;
    x.miter_limit = look ? look->miter_limit() : p.miter_limit;
    const PathOpsSpec spec{own.mode, look ? look->dash() : own.dash};
    if ((trims(i) || spec.dash || spec.mode != S::TrimMode::Proportion) &&
        !by_length(i, node_name(i) + "'s alternate " + std::to_string(k + 1), *alts->Get(k), spec))
      return false;
    if ((trims(i) || spec.dash) && !prepare_path_ops(spec, n, path_ops_tracked_.count(i) != 0, x.ops, node_name(i), d_))
      return false;
    if (!x.ops.any) continue;
    if (x.path_data) x.ops_source = std::make_shared<EvaluatedPath>(evaluated_path(*x.path_data));
    if (const auto& fixed = x.path_data ? x.ops_source : x.geometry.path) prepare_ops_source(x.ops, fixed);
    resource = resource || (x.path_data && !x.ops.dash);
  }
  if (resource) note_ops_on_resource(i);
  return true;
}

/// A Path2D's source.
bool Preparer::source(std::uint32_t i, const S::Path2D& path) {
  NodePrep& p = e_.nodes[i];
  const std::string name = node_name(i);
  switch (path.source_type()) {
    case S::PathSource::NONE:  // filled with a whole SoftPicture (validate.cpp check_paints): no geometry
      return true;
    case S::PathSource::PathResource:
    case S::PathSource::ExprPath:
    case S::PathSource::LinearPath:
    case S::PathSource::MappedPath: return own_points(i, name, path, p);
    case S::PathSource::ParametricCurve:
    case S::PathSource::SampledCurve: return own_points(i, name, path, p);
    case S::PathSource::PathSwitch: {
      p.switches = p.chooses = true;
      return alternates(i, path.source_as_PathSwitch()->alternates(), "alternate");
    }
    case S::PathSource::LatticeLines: {  // C3 V7 (lattice_lines.h; package.fbs LatticeLines)
      if (p.embedding != S::Embedding::Screen || p.card >= 0)
        return invalid(name + ": a LatticeLines path is screen content, not on an in-world card", std::int32_t(i));
      if (e_.view_group != kWorldFrame && !p.in_view)
        return invalid(name + ": a LatticeLines path lies under the view group when one is marked", std::int32_t(i));
      std::string why;
      auto spec = std::make_shared<const LatticeSpec>(lattice_spec(*path.source_as_LatticeLines(), why));
      if (!why.empty()) return invalid(name + ": " + why, std::int32_t(i));
      // Unbounded in x and y with follows_view: such a node is background, which placement
      // and avoidance treat as such, never as an obstacle.
      p.local_bounds = lattice_local_bounds(*spec);
      p.geometry = {NodeGeometry::Kind::Path, {}, std::make_shared<EvaluatedPath>(lattice_read_path(*spec))};
      p.lattice = std::move(spec);
      return true;
    }
    case S::PathSource::StepTrail: {  // C3 V7 (trail.h; package.fbs StepTrail): a range of its polyline
      TrailProblem why;
      auto trail = prepare_trail(
          *e_.container, i, e_.grid,
          [&](std::uint32_t t, std::uint32_t c) {
            auto it = bakes_.find({t, c});
            return it == bakes_.end() ? nullptr : it->second;
          },
          e_.defer_missing_bakes, why);
      if (!trail) {
        add(*why.code, name + ": " + why.message, std::int32_t(i));
        return false;
      }
      p.local_bounds = trail->whole;
      p.geometry = {NodeGeometry::Kind::Trail, trail->resource, nullptr};
      p.trail = std::make_shared<const TrailPrep>(std::move(*trail));
      return true;
    }
    case S::PathSource::PathChoice: {  // C3's redraw floor (package.fbs PathChoice; path_place.h)
      // Each alternate's PathData, checked once per resource (a pool may name one many times); its
      // placed path and bounds are made at its first selection (NodePrep::entry). Validation refused
      // an alternate with no points, and a value that is not finite in its points or its place.
      const auto* alts = path.source_as_PathChoice()->alternates();
      const std::uint32_t n = alts ? alts->size() : 0;
      std::unordered_map<std::uint32_t, std::pair<const S::PathData*, ir::Hash>> checked;
      p.choice_items.reserve(n);
      for (std::uint32_t k = 0; k < n; ++k) {
        const S::PathAlt& alt = *alts->Get(k);
        const S::ResourceRef& ref = alt.data();
        auto it = checked.find(ref.index());
        if (it == checked.end()) {
          ir::Hash hash;
          const auto* data = resource<S::PathData>(&ref, "alternate path", i, &hash);
          if (!data) return false;
          if (auto why = path_data_problem(e_.container->resource(ref.index())); !why.empty())
            return invalid(name + ": its alternates[" + std::to_string(k) + "] path resource " + why, std::int32_t(i));
          it = checked.emplace(ref.index(), std::pair{data, hash}).first;
          p.widest = std::max(p.widest, widest(*data));
        }
        NodePrep::ChoiceItem item;
        item.hash = it->second.second;
        item.path_data = it->second.first;
        item.place = place_of(alt.place());
        item.identity = identity_place(item.place);
        p.choice_items.push_back(std::move(item));
      }
      p.entries = std::shared_ptr<NodePrep::Entry[]>(new NodePrep::Entry[n]);  // once_flags: neither copied nor moved
      p.slot = p.chooses = true;
      p.geometry = {NodeGeometry::Kind::PathResource, {}, nullptr};  // each instant's item's (run_geometry)
      return true;
    }
    default:
      static_assert(S::PathSource::MAX == S::PathSource::MappedPath, "Preparer::source: a new PathSource member");
      return invalid(name + ": a Path2D with no source", std::int32_t(i));
  }
}

/// The part of `graph` that a kernel's `outputs` reach (part_of), a read's index its place in `leaves`, which has the
/// scene's (KernelInfo). A frame's key has its bytes, and a frame draws one function whatever else its scene holds: the
/// whole scene numbers its nodes and reads by all of it, one frame's own package (core/reach.py) by what that frame needs.
///
/// What reads a table at a place that is the same all over the surface is one number a step: the largest such parts are
/// Reads of the kernel, and `values` has their nodes in `graph`, a leaf below kReadLeaf its place there. A table read at a
/// place that differs from point to point is the kernel's own, which names it by its content: `resources` are the package's.
///
/// `by_row`: nodes whose value is each copy's own (copies.h form_values), which are the kernel's Columns by their place there.
///
/// `contents`, `leaves` and `values` may hold those of a part that this one goes on from (joined).
Graph extract(const Graph& graph, std::span<const NodeFacts> facts, std::span<const std::uint32_t> outputs,
              std::span<const ir::ResourceSlot> resources, std::vector<std::uint32_t>& renumbered, std::vector<std::uint32_t>& leaves,
              std::vector<std::uint32_t>& values, std::vector<ir::Hash> contents = {}, std::span<const std::uint32_t> by_row = {}) {
  const auto read = [&](std::uint32_t leaf) {
    leaves.push_back(leaf);
    return std::uint32_t(leaves.size() - 1);
  };
  Graph out = part_of(
      graph, outputs, renumbered,
      [&](ExprNode& n) {
        if (n.op == ExprOp::Time) read(kTimeLeaf);
        if (n.op == ExprOp::Read) n.index = read(kReadLeaf | n.index);
        if (n.op != ExprOp::Sampled) return;
        const ir::Hash& content = resources[n.resource].hash;
        const auto at = std::ranges::find(contents, content);
        n.resource = std::uint32_t(at - contents.begin());
        if (at == contents.end()) contents.push_back(content);
      },
      [&](std::uint32_t x) -> std::optional<ExprNode> {
        if (const auto of = std::ranges::find(by_row, x); of != by_row.end()) return ExprNode{.op = ExprOp::Column, .index = std::uint32_t(of - by_row.begin())};
        const NodeFacts& f = facts[x];
        if (!f.sampled || (!by_row.empty() && of_the_row(graph, {&x, 1})) || f.made || f.free || f.params != 0 || graph.nodes[x].type != ExprType::F64) return {};
        values.push_back(x);
        return ExprNode{.op = ExprOp::Read, .index = read(std::uint32_t(values.size() - 1))};
      });
  out.contents = std::move(contents);
  return out;
}

/// `first` with `then` behind it, whose Param k is node params[k] of the first; `outputs` of `then` in and out.
Graph joined(Graph first, const Graph& then, std::span<const std::uint32_t> params, std::vector<std::uint32_t>& outputs) {
  std::vector<std::uint32_t> at;
  for (const ExprNode& n : then.nodes) {
    if (n.op == ExprOp::Param) {
      at.push_back(params[n.index]);
      continue;
    }
    ExprNode& to = first.nodes.emplace_back(n);
    for (std::uint32_t* o : {&to.a, &to.b, &to.c})
      if (*o != kNone) *o = at[*o];
    for (std::uint32_t& o : to.args) o = at[o];
    at.push_back(std::uint32_t(first.nodes.size() - 1));
  }
  for (std::uint32_t& o : outputs) o = at[o];
  first.contents = then.contents;
  return first;
}

/// The number at output `x` of a kernel's graph as a scale is asked for it, where a kernel gives only what is finite: held
/// within 1e30, and past every number where it is none (what scene::ValueColor calls no value).
std::uint32_t told(Graph& kernel, std::uint32_t x) {
  const auto put = [&](ExprOp op, std::uint32_t a, std::uint32_t b = kNone, std::uint32_t c = kNone, double value = 0) {
    kernel.nodes.push_back({.op = op, .type = op_row(op).result == Operand::Bool ? ExprType::Bool : ExprType::F64, .a = a, .b = b, .c = c, .value = value});
    return std::uint32_t(kernel.nodes.size() - 1);
  };
  const std::uint32_t most = put(ExprOp::Const, kNone, kNone, kNone, 1e30), least = put(ExprOp::Const, kNone, kNone, kNone, -1e30);
  const std::uint32_t none = put(ExprOp::Const, kNone, kNone, kNone, 3e38);
  return put(ExprOp::Select, put(ExprOp::Eq, x, x), put(ExprOp::Min, put(ExprOp::Max, x, least), most), none);
}

/// The Field nodes that `outputs` need and that differ over a surface or are a shader's to make.
std::vector<std::uint32_t> readings_of(const Graph& graph, std::span<const NodeFacts> facts, std::span<const std::uint32_t> outputs) {
  std::vector<std::uint32_t> out, stack(outputs.begin(), outputs.end());
  if (graph.fields.empty()) return out;
  NodeMarks seen(graph.nodes.size());
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (!seen.mark(x)) continue;
    if (graph.nodes[x].op == ExprOp::Field && (facts[x].made || facts[x].free || facts[x].params != 0)) out.push_back(x);
    for (const std::uint32_t o : graph.nodes[x].operands()) stack.push_back(o);
  }
  return out;
}

/// check_colors (validate.cpp) holds what a ColorBy may be; here is what this version draws of it.
bool Preparer::color_by(std::uint32_t i, const S::ColorBy& c) {
  auto out = std::make_shared<NodePrep::ColorByPrep>();
  out->value = c.value();
  out->interpolation = c.interpolation();
  double low = c.low(), high = c.high();
  if (c.automatic())
    if (const auto* baked = e_.pkg->baked(); baked && baked->color_ranges())
      for (const S::ColorRange* r : *baked->color_ranges())
        if (r->node() == i) low = r->low(), high = r->high();
  out->low = float(low), out->high = float(high);
  if (c.scale() != kNone) {
    const auto scale = ColourScale::of(*comp_, c.scale());
    if (!scale) return invalid(node_name(i) + ": it is coloured by a scale without colours", std::int32_t(i));
    const auto f32s = [](const std::array<double, 3>& v) { return std::array<float, 3>{float(v[0]), float(v[1]), float(v[2])}; };
    out->interpolation = scale->interpolation();
    for (const ColourScale::Stop& s : scale->stops()) out->stops.push_back({float(s.place), f32s(s.colour)});
    out->scale = scale;
  }
  for (std::uint32_t k = 0; c.palette() && k < c.palette()->size(); ++k)
    if (const S::PaletteStop* s = c.palette()->Get(k)) out->stops.push_back({float(s->place()), {float(s->color().x()), float(s->color().y()), float(s->color().z())}});
  if (c.value() == S::SurfaceValue::Formula) {
    const std::uint32_t outputs[] = {c.formula()};
    out->formula = compile(outputs, 2, [&] { return node_name(i) + "'s colour"; }, std::int32_t(i), !c.automatic());
    if (!out->formula) return false;
  }
  e_.valued = e_.valued || c.value() > S::SurfaceValue::Z;
  e_.nodes[i].color_by = std::move(out);
  return true;
}

bool Preparer::surface(std::uint32_t i, const S::ParametricSurface& s) {
  NodePrep& p = e_.nodes[i];
  const std::string name = node_name(i);
  if (s.u_samples() < 2 || s.v_samples() < 2)
    return invalid(name + ": a parametric surface has at least 2 samples along u and along v", std::int32_t(i));
  const auto fits = [](std::uint32_t n) { return n <= 64 && std::has_single_bit(n); };
  if ((s.u_patches() || s.v_patches()) && !(fits(s.u_patches()) && fits(s.v_patches())))
    return invalid(name + ": a surface with triangles by the picture has 1, 2, 4 and up to 64 of the coarsest patches along u and along v, not " +
                       std::to_string(s.u_patches()) + " and " + std::to_string(s.v_patches()), std::int32_t(i));
  const std::uint32_t outputs[3] = {s.x(), s.y(), s.z()};
  p.surface = compile(outputs, 2, [&] { return name + "'s surface"; }, std::int32_t(i), true);
  if (!p.surface) return false;
  // The number its colour follows is one more output of its kernel, in the same leaves.
  std::vector<std::uint32_t> all(std::begin(outputs), std::end(outputs));
  if (const S::ColorBy* c = comp_->nodes()->Get(i)->kind_as_Surface()->color_by(); c && c->value() == S::SurfaceValue::Formula) all.push_back(c->formula());
  const S::Surface& of = *comp_->nodes()->Get(i)->kind_as_Surface();
  if (of.bend() && !bend(i, name)) return false;
  const std::span<const std::uint32_t> bent = p.bend ? std::span(of.bend()->outputs()->data(), 3) : std::span<const std::uint32_t>();
  std::vector<std::uint32_t> every = all;
  every.insert(every.end(), bent.begin(), bent.end());
  p.surface_varies = varies(every);
  p.form_varies = varies(outputs) || varies(bent) || made(outputs);
  p.surface_time = timed(every) || made(all);  // what a shader makes differs from instant to instant
  p.surface_reads = reads_of(e_.graph, every);

  std::vector<std::uint32_t> renumbered, values;
  if (all.size() > 3 && !p.bend && readings_of(e_.graph, facts_, outputs).empty()) {  // its points alone, for whom its colour doesn't matter
    KernelInfo k;
    const std::vector<std::uint8_t> bytes = serialize(extract(e_.graph, facts_, outputs, e_.container->resources, renumbered, k.leaves, values));
    if (!values.empty() && !(k.values = compile(values, 0, [&] { return name + "'s surface, the tables it reads"; }, std::int32_t(i)))) return false;
    k.hash = ir::blake3(bytes);
    std::copy_n(renumbered.begin(), 3, k.outputs.begin());
    p.points_kernel = std::make_shared<const KernelInfo>(std::move(k));
    values.clear();
  }
  KernelInfo& k = p.kernel;
  const std::vector<std::uint32_t> readings = readings_of(e_.graph, facts_, all);
  std::vector<std::uint32_t> wanted = all;
  wanted.insert(wanted.end(), readings.begin(), readings.end());
  Graph kernel = extract(e_.graph, facts_, wanted, e_.container->resources, renumbered, k.leaves, values);
  std::copy_n(renumbered.begin(), all.size(), all.begin());
  if (!readings.empty()) {
    std::map<std::uint32_t, std::uint32_t> of_kernel;  // by their nodes in the kernel
    for (std::size_t r = 0; r < readings.size(); ++r) of_kernel.emplace(renumbered[all.size() + r], readings[r]);
    std::string why;
    kernel = with_fields(
        kernel, all,
        [&](std::uint32_t at) {
          const std::uint32_t index = e_.graph.nodes[of_kernel.at(at)].index;
          const S::ColumnRead& r = *comp_->column_reads()->Get(index);
          return KernelReading{r.table(), r.column(), r.component(), e_.graph.fields.at(index)->field};
        },
        [&](std::uint32_t at) {
          const ExprNode& x = e_.graph.nodes[of_kernel.at(at)];
          const std::uint32_t seconds = x.args[e_.graph.fields.at(x.index)->operands() - 1];
          if (facts_[seconds].free || facts_[seconds].params != 0) return kNone;
          const std::uint32_t place = std::uint32_t(std::ranges::find(values, seconds) - values.begin());
          if (place == values.size()) values.push_back(seconds);
          return place;
        },
        k.leaves, k.fields, why);
    if (!why.empty()) return unsupported(name + ": its formula " + why, std::int32_t(i));
  }
  if (p.bend) {
    if (of.shader() != kNone) std::copy_n(all.begin(), 3, k.rest.begin());
    if (const S::ColorBy* c = of.color_by(); c && c->value() <= S::SurfaceValue::Z) all.resize(4), all[3] = all[std::size_t(c->value())];
    std::vector<std::uint32_t> to;
    const Graph then = extract(e_.graph, facts_, bent, e_.container->resources, to, k.leaves, values, kernel.contents);
    if (!bend_drawn(then, name, i)) return false;
    kernel = joined(std::move(kernel), then, std::span(all).first(3), to);
    std::copy_n(to.begin(), 3, all.begin());
  }
  if (std::ranges::any_of(kernel.nodes, [](const ExprNode& e) { return e.op == ExprOp::ScaleColor; }))
    return unsupported(name + ": its formula takes the colour of a ColorScale at a value that differs over the surface, which is "
                              "not drawn; colour the surface by the scale itself, which takes the number there", std::int32_t(i));
  if (all.size() > 3 && e_.nodes[i].color_by->scale) all[3] = told(kernel, all[3]);
  std::vector<std::uint8_t> bytes = serialize(kernel);
  if (!values.empty()) {
    k.values = compile(values, 0, [&] { return name + "'s surface, the tables it reads"; }, std::int32_t(i));
    if (!k.values) return false;
  }
  k.hash = ir::blake3(bytes);
  e_.derived.emplace(k.hash, std::move(bytes));
  std::copy_n(all.begin(), 3, k.outputs.begin());
  if (all.size() > 3) k.value = all[3];
  k.u_samples = s.u_samples();
  k.v_samples = s.v_samples();
  k.patches = {s.u_patches(), s.v_patches()}, k.wide_cells = s.wide_cells();
  k.folds = fold_axes(e_.graph, outputs);
  k.domain = {s.u_min(), s.u_max(), s.v_min(), s.v_max()};
  p.geometry = {NodeGeometry::Kind::Kernel, k.hash, nullptr};
  if (!p.surface_varies) {
    p.local_bounds = surface_bounds(*p.surface, k, 0.0);
    if (p.bend) p.local_bounds = bent_bounds(*p.bend, p.local_bounds, p.surface == nullptr, p.form_values, 0.0);
  }
  return true;
}

Preparer::LayersStated Preparer::layers_stated(std::uint32_t i, const S::Node& n, const S::Surface& s) {
  using P = S::PropertyId;
  const auto state = [](LayersStated& to, P id, bool some) {
    if (id < P::Specular || id > P::SheenRoughness) return;
    to.gloss = true;
    if (id == P::Specular) return;
    to.any = true, to.drawn_out = to.drawn_out || (id == P::Anisotropy && some);
  };
  if (!layers_moved_) {
    layers_moved_.emplace();
    if (comp_->tracks())
      for (const S::Track* t : *comp_->tracks())
        if (t->property() >= P::Specular && t->property() <= P::SheenRoughness) state((*layers_moved_)[t->node()], t->property(), true);
  }
  const auto moved = layers_moved_->find(i);
  LayersStated out = moved == layers_moved_->end() ? LayersStated{} : moved->second;
  if (n.properties())
    for (const S::Property* v : *n.properties()) {
      const S::Constant* c = v->value_as_Constant();
      state(out, v->id(), !c || !c->values() || c->values()->size() != 1 || c->values()->Get(0) > 0);
    }
  if (s.maps())  // each multiplies what is stated
    for (const S::SurfaceMap* m : *s.maps()) out.any = out.any || m->kind() > S::SurfaceMapKind::Specular;
  return out;
}

/// Where a surface's points go: the program alone, of any source.
bool Preparer::bend(std::uint32_t i, const std::string& name) {
  const auto& outputs = *comp_->nodes()->Get(i)->kind_as_Surface()->bend()->outputs();
  e_.bends = true;
  if (const std::vector<std::uint32_t> values = e_.nodes[i].copied < 0 ? std::vector<std::uint32_t>() : form_values(e_.graph, *comp_->nodes()->Get(i)->kind_as_Surface()); !values.empty()) {
    NodePrep& p = e_.nodes[i];
    const std::uint32_t table = e_.nodes[std::size_t(p.copied)].copies->table;
    auto& forms = forms_[p.copied];
    if (!forms) forms = std::make_shared<const RowForms>(e_.rows->forms(table, form_values_below(*comp_, e_.graph, std::uint32_t(p.copied))));
    p.forms = forms, p.form_uses = e_.rows->uses(*forms, table, values);
    // What each number lies between: known of what is stated once. A formula's or a sample's may be any.
    const RowTable& rows = *e_.rows->table(table);
    for (const std::uint32_t x : values) {
      const auto [column, component] = e_.rows->read_as(table, x);
      Interval all = Interval::of(-INFINITY, INFINITY);
      if (e_.rows->stored(table, column) && !rows.sampled(column)) {
        const std::uint32_t wide = e_.rows->width(table, column);
        std::vector<double> of(std::size_t(rows.rows()) * wide);
        rows.values(column, {}, of);
        double low = INFINITY, high = -INFINITY;
        for (std::size_t k = component; k < of.size(); k += wide) low = std::min(low, of[k]), high = std::max(high, of[k]);
        all = Interval::of(low, high);
      }
      p.form_values.push_back(all);
    }
    std::vector<std::uint32_t> to;
    Graph with = part_of(e_.graph, {outputs.data(), 3}, to, [](ExprNode&) {}, [&](std::uint32_t x) -> std::optional<ExprNode> {
      const auto at = std::ranges::find(values, x);
      if (at == values.end()) return {};
      return ExprNode{.op = ExprOp::Param, .index = 3 + std::uint32_t(at - values.begin())};
    });
    with.tables = e_.graph.tables, with.fields = e_.graph.fields, with.scales = e_.graph.scales;
    std::string error;
    auto program = Program::compile(with, to, 3 + std::uint32_t(values.size()), error);
    if (!program) return invalid(name + "'s bend: " + error, std::int32_t(i));
    p.bend = std::make_shared<const Program>(std::move(*program));
    return true;
  }
  e_.nodes[i].bend = compile({outputs.data(), 3}, 3, [&] { return name + "'s bend"; }, std::int32_t(i));
  return e_.nodes[i].bend != nullptr;
}

/// Whether what a bend is worked out from can be, at each point.
bool Preparer::bend_drawn(const Graph& bend, const std::string& name, std::uint32_t i) {
  for (const ExprNode& e : bend.nodes)
    if (e.op == ExprOp::Field || e.op == ExprOp::ScaleColor)
      return unsupported(name + ": its bend reads a " + (e.op == ExprOp::Field ? "field at a place" : "ColorScale at a value") + " that differs over the surface, which is not drawn yet", std::int32_t(i));
  return true;
}

bool Preparer::shape(std::uint32_t i, const S::SampledMesh& s, std::uint32_t reads) {
  NodePrep& p = e_.nodes[i];
  const std::string name = node_name(i);
  ir::Hash hash;
  const S::ShapeMesh* mesh = nullptr;  // none: each sample has its own, with neither coordinates nor colours
  if (s.mesh()) {
    if (!(mesh = resource<S::ShapeMesh>(s.mesh(), "mesh", i, &hash))) return false;
    if (auto why = shape_mesh_problem(e_.container->resource(s.mesh()->index())); !why.empty()) return invalid(name + ": its mesh resource " + why, std::int32_t(i));
  }
  const bool uvs = mesh && mesh->uvs() && mesh->uvs()->size(), colors = mesh && mesh->colors() && mesh->colors()->size();
  const S::Surface& surface = *comp_->nodes()->Get(i)->kind_as_Surface();
  if (surface.maps() && surface.maps()->size() && !uvs) {
    d_.add(ir::code("SURFACE_MAP_INVALID"), name + ": its mesh has no coordinates for the images on it");
    return false;
  }
  if ((reads & kReadsUv) && !uvs) {
    d_.add(ir::code("SHADER_INVALID"), name + ": its material reads (u, v), and its mesh has none");
    return false;
  }
  NodePrep::ShapePrep out;
  out.step = s.sample_step();
  out.carried = s.between() == S::ShapeBetween::Carried, out.uv_area = s.uv_area();
  if (mesh) {
    out.points = mesh->points(), out.triangles = mesh->indices()->size() / 3;
    out.vertices = mesh->vertices() && mesh->vertices()->size() ? mesh->vertices()->size() : out.points;
  }
  const auto blob = [&](std::uint32_t at) {
    ir::Hash h;
    std::ranges::copy(*e_.pkg->blobs()->Get(at)->digest()->bytes(), h.bytes.begin());
    return h;
  };
  for (const S::ShapeSample* k : *s.samples()) {  // check_shapes has been over them
    out.blocks.push_back(blob(k->points()));
    if (!mesh) {
      out.own.push_back({blob(k->mesh()), k->count(), k->triangles()});
      out.points = out.vertices = std::max(out.points, k->count()), out.triangles = std::max(out.triangles, k->triangles());
    }
    Bounds& box = out.boxes.emplace_back();
    extend(box, k->low()->x(), k->low()->y(), k->low()->z());
    extend(box, k->high()->x(), k->high()->y(), k->high()->z());
    const S::Vec3* v = k->fastest();
    out.fastest.push_back(v ? std::array{v->x(), v->y(), v->z()} : std::array{0., 0., 0.});
  }
  p.vertex_colors = surface.shader() == 0xFFFFFFFFu && colors;
  if (const S::ColorBy* c = surface.color_by(); c && c->value() == S::SurfaceValue::Vertex) p.shape_value = c->of();
  if (reads & kReadsColor && !colors) {
    d_.add(ir::code("SHADER_INVALID"), name + ": its material reads a colour of each vertex (kReadsColor), and its mesh has none");
    return false;
  }
  if (reads & kReadsValue) {
    if (!s.values() || !s.values()->size()) {
      d_.add(ir::code("SHADER_INVALID"), name + ": its material reads a value of each vertex (kReadsValue), and its mesh has none");
      return false;
    }
    p.shape_value = 0;  // the first of them
  }
  p.geometry = {NodeGeometry::Kind::Shape, hash};
  p.local_bounds = out.boxes.front();
  if (surface.bend()) {
    if (!bend(i, name)) return false;
    const std::span<const std::uint32_t> to(surface.bend()->outputs()->data(), 3);
    p.surface_varies = varies(to), p.surface_time = timed(to), p.surface_reads = reads_of(e_.graph, to);
    std::vector<std::uint32_t> renumbered, values;
    KernelInfo& k = p.bend_kernel;
    const Graph kernel = extract(e_.graph, facts_, to, e_.container->resources, renumbered, k.leaves, values, {}, p.forms ? form_values(e_.graph, surface) : std::vector<std::uint32_t>());
    if (!bend_drawn(kernel, name, i)) return false;
    std::vector<std::uint8_t> bytes = serialize(kernel);
    if (!values.empty() && !(k.values = compile(values, 0, [&] { return name + "'s bend, the tables it reads"; }, std::int32_t(i)))) return false;
    k.hash = ir::blake3(bytes);
    e_.derived.emplace(k.hash, std::move(bytes));
    std::copy_n(renumbered.begin(), 3, k.outputs.begin());
    if (!p.surface_varies) p.local_bounds = bent_bounds(*p.bend, p.local_bounds, p.surface == nullptr, p.form_values, 0.0);
  }
  if (p.forms) {  // its points are numbered in 32 bits, as words of one buffer
    const std::uint64_t points = std::uint64_t(p.forms->count) * out.vertices;
    if (points * 6 > UINT32_MAX)
      return unsupported(name + ": " + std::to_string(p.forms->count) + " copies have a form of their own, of " + std::to_string(out.vertices) + " points each, and " + std::to_string(points) +
                             " points are more than one bend works out: copy it for fewer rows, take a mesh of fewer points, or give copies the same numbers in what their bend reads, which have one form together",
                         std::int32_t(i));
  }
  p.shape = std::make_shared<const NodePrep::ShapePrep>(std::move(out));
  e_.shapes = true;
  return true;
}

bool Preparer::tracks() {
  const auto* tracks = comp_->tracks();
  if (tracks == nullptr) return true;
  e_.tracks.resize(tracks->size());
  const EqualSteps equal_steps(*comp_);
  for (std::uint32_t t = 0; t < tracks->size(); ++t) {
    const S::Track& tr = *tracks->Get(t);
    const PropertyInfo* info = property_info(tr.property());
    TrackEval& out = e_.tracks[t];
    out.node = tr.node();
    out.property = info->id;
    out.components = info->components;
    NodePrep& node = e_.nodes[tr.node()];  // check_tracks checked the reference
    node.track[std::size_t(tr.property())] = std::int32_t(t);
    std::map<std::uint32_t, std::int32_t> preds;
    const auto where = [&] { return node_name(tr.node()) + "." + std::string(info->name); };
    for (std::uint32_t c = 0; tr.clips() && c < tr.clips()->size(); ++c) {
      const S::Clip& clip = *tr.clips()->Get(c);
      ClipEval ce;
      const S::SolvedInterval& span = *e_.pkg->baked()->solved()->Get(clip.interval());
      ce.start = e_.grid.frame_start(span.start());
      ce.end = e_.grid.frame_start(span.end());
      ce.absolute = clip.mode() == S::ClipMode::Absolute;
      ce.released = clip.release();
      ce.kind = clip.content_type();
      const auto what = [&] { return where() + " clip " + std::to_string(c); };
      switch (ce.kind) {
        case S::ClipContent::Tween: {
          const S::Tween& tw = *clip.content_as_Tween();
          ce.from_current = tw.from_type() == S::Value::FromCurrent;
          if (ce.from_current) {
            auto it = resolved_.find({t, c});
            if (it == resolved_.end())
              return invalid(what() + ": from_current() was not resolved; the package skipped the track stage",
                             std::int32_t(tr.node()));
            preds[c] = it->second;
          } else if (!value(tw.from_type(), tw.from(), out.components, ce.from, [&] { return what() + " from"; },
                            std::int32_t(tr.node()))) {
            return false;
          }
          if (!value(tw.to_type(), tw.to(), out.components, ce.to, [&] { return what() + " to"; },
                     std::int32_t(tr.node())))
            return false;
          ce.reads = ce.from.reads || ce.to.reads;
          if (tw.rate() != kNone) {
            const std::uint32_t rate[1] = {tw.rate()};
            ce.rate = compile(rate, 1, [&] { return what() + " rate"; }, std::int32_t(tr.node()));
            if (!ce.rate) return false;
            ce.reads = ce.reads || reads(rate);
          }
          break;
        }
        case S::ClipContent::ExprClip: {
          const auto* o =
              clip.content_as_ExprClip()->value() ? clip.content_as_ExprClip()->value()->outputs() : nullptr;
          const std::vector<std::uint32_t> outputs =
              o ? std::vector<std::uint32_t>(o->begin(), o->end()) : std::vector<std::uint32_t>{};
          if (outputs.size() != out.components) return invalid(what() + ": component count", std::int32_t(tr.node()));
          ce.expr = compile(outputs, 1, what, std::int32_t(tr.node()));
          if (!ce.expr) return false;
          ce.reads = reads(outputs);
          break;
        }
        case S::ClipContent::ProgressClip:  // C3 AD7: progress, then the current value
        case S::ClipContent::WarpClip: {    // C3 AD8: progress, then a point's x and y
          const bool warp = ce.kind == S::ClipContent::WarpClip;
          const S::ExprRef* ref = warp ? clip.content_as_WarpClip()->map() : clip.content_as_ProgressClip()->value();
          const auto* o = ref ? ref->outputs() : nullptr;
          const std::vector<std::uint32_t> outputs =
              o ? std::vector<std::uint32_t>(o->begin(), o->end()) : std::vector<std::uint32_t>{};
          if (outputs.size() != (warp ? 2u : out.components))
            return invalid(what() + ": component count", std::int32_t(tr.node()));
          // A ProgressClip: progress, the current value, elapsed seconds (C3 AD13).
          ce.expr = compile(outputs, warp ? 3 : 2 + out.components, what, std::int32_t(tr.node()));
          if (!ce.expr) return false;
          ce.reads = reads(outputs);
          ce.holds = !warp && through_ &&
                     !progress_clip_varies(*e_.pkg, e_.graph, *through_, outputs, out.components);
          if (warp) {
            ce.smooth_handles = clip.content_as_WarpClip()->smooth_handles();
            ce.warp_fixed = fixed_map(outputs);
            ce.warp_identity = !ce.smooth_handles && identity_map(outputs);
          } else {
            auto it = resolved_.find({t, c});
            if (it == resolved_.end())
              return invalid(what() + ": the current value was not resolved; the package skipped the track stage",
                             std::int32_t(tr.node()));
            preds[c] = it->second;
          }
          break;
        }
        case S::ClipContent::Spring: {
          auto it = bakes_.find({t, c});
          if (it != bakes_.end()) {
            if (it->second->dims() != out.components)
              return invalid(what() + ": its bake's dimensions", std::int32_t(tr.node()));
            ce.baked = it->second;
          } else if (e_.defer_missing_bakes) {
            // Nothing stands in for the bake (EvaluatorOptions): NaN, refused where reached.
            const std::vector<double> nan(out.components, std::numeric_limits<double>::quiet_NaN()),
                zero(out.components, 0.0);
            flatbuffers::FlatBufferBuilder fbb;
            fbb.ForceDefaults(true);
            fbb.Finish(S::CreateBakedTrackDataDirect(fbb, 1, out.components, &nan, &zero));
            e_.nan_bakes.emplace_back(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
            ce.baked = flatbuffers::GetRoot<S::BakedTrackData>(e_.nan_bakes.back().data());
            e_.unbaked.push_back({tr.node(), t, c, tr.property()});
          } else {
            return invalid(what() + ": the Spring has no bake; the package skipped the bake stage",
                           std::int32_t(tr.node()));
          }
          auto r = resolved_.find({t, c});
          preds[c] = r == resolved_.end() ? -1 : r->second;
          break;
        }
        case S::ClipContent::StepClip: {  // C3 AD13: its value is its samples, one per frame
          // A discrete one, or a held one (sample_mode Hold), changes only at a frame's start (start + kF, F the
          // frame period rounded down, is at most k Flicks before frame k's, long after the frame before has
          // closed), so every instant from a frame's opening to its last shutter step sees one sample; any
          // other moves between its samples.
          ce.copies = step_copies(*clip.content_as_StepClip(), tr.property());
          ce.holds = ce.copies;
          auto r = resolved_.find({t, c});
          preds[c] = r == resolved_.end() ? -1 : r->second;
          auto it = bakes_.find({t, c});
          const bool planned = clip.content_as_StepClip()->source() == S::StepSource::Planned;
          if (it == bakes_.end() && e_.step_stage && !planned && clip.content_as_StepClip()->source() != S::StepSource::Traced) {
            // An external piece (step_bake.h): its samples are the builder's, and it has no step.
            ce.store = std::int32_t(e_.step_samples.size());
            e_.step_samples.emplace_back();
            break;
          }
          if (it == bakes_.end() && e_.step_stage && !planned) {
            // The step stage's own (step_bake.h): read from the samples it writes, its step
            // compiled for it (progress, the previous sample, elapsed seconds, the frame period).
            const S::ExprRef* step = clip.content_as_StepClip()->step();
            const auto* o = step ? step->outputs() : nullptr;
            const std::vector<std::uint32_t> outputs =
                o ? std::vector<std::uint32_t>(o->begin(), o->end()) : std::vector<std::uint32_t>{};
            if (outputs.size() != out.components) return invalid(what() + ": component count", std::int32_t(tr.node()));
            ce.expr = compile(outputs, 3 + out.components, what, std::int32_t(tr.node()));
            if (!ce.expr) return false;
            ce.store = std::int32_t(e_.step_samples.size());
            e_.step_samples.emplace_back();
            break;
          }
          if (it == bakes_.end() && e_.defer_missing_bakes) {
            // Nothing stands in for the bake (EvaluatorOptions): NaN, refused where reached, as a Spring's. The plan of
            // names sees each of its own values at 1 (package.fbs Names).
            const std::vector<double> nan(out.components, planned ? 1 : std::numeric_limits<double>::quiet_NaN()), none;
            flatbuffers::FlatBufferBuilder fbb;
            fbb.ForceDefaults(true);
            fbb.Finish(S::CreateBakedTrackDataDirect(fbb, e_.grid.frame_start(1), out.components, &nan, &none));
            e_.nan_bakes.emplace_back(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
            ce.baked = flatbuffers::GetRoot<S::BakedTrackData>(e_.nan_bakes.back().data());
            e_.unbaked.push_back({tr.node(), t, c, tr.property(), S::ClipContent::StepClip, planned});
            break;
          }
          if (it == bakes_.end())
            return invalid(what() + ": the StepClip has no bake; the package skipped the bake stage",
                           std::int32_t(tr.node()));
          const S::BakedTrackData& data = *it->second;
          if (data.dims() != out.components) return invalid(what() + ": its bake's dimensions", std::int32_t(tr.node()));
          const std::int64_t F = e_.grid.frame_start(1);
          if (data.step() != F)
            return invalid(what() + ": its bake's samples are " + std::to_string(data.step()) +
                               " Flicks apart, not a frame's " + std::to_string(F),
                           std::int32_t(tr.node()));
          const std::int64_t frames = (ce.end - ce.start) / F, samples = data.values()->size() / data.dims();
          const std::uint32_t jumps = data.jumps() ? data.jumps()->size() : 0;
          if (planned ? data.first() < 0 || data.first() + samples > frames + 1 : data.first() != 0 || jumps != 0)
            return invalid(what() + ": its bake's samples do not lie in it, or one of a clip that no plan writes says where they do",
                           std::int32_t(tr.node()));
          for (std::uint32_t k = 0; k < jumps; ++k)
            if (data.jumps()->Get(k) >= samples || (k && data.jumps()->Get(k) <= data.jumps()->Get(k - 1)))
              return invalid(what() + ": its bake's jumps are not samples of it in order", std::int32_t(tr.node()));
          if (!planned && samples != frames + 1)
            return invalid(what() + ": its bake has " + std::to_string(samples) + " samples, not one per frame of its " +
                               std::to_string(frames) + " and its start (" + std::to_string(frames + 1) + ")",
                           std::int32_t(tr.node()));
          ce.baked = &data;
          break;
        }
        default:
          return invalid(what() + ": no content", std::int32_t(tr.node()));
      }
      out.clips.push_back(std::move(ce));
    }
    // A released clip has positive length (the build's track stage), and is no
    // clip's predecessor, whatever the clip's kind: it holds nothing to start from.
    for (std::uint32_t c = 0; c < out.clips.size(); ++c)
      if (out.clips[c].released && out.clips[c].end == out.clips[c].start)
        return invalid(where() + ": clip " + std::to_string(c) + " is released and has zero length",
                       std::int32_t(tr.node()));
    for (auto it = resolved_.lower_bound({t, 0}); it != resolved_.end() && it->first.first == t; ++it)
      if (it->second >= 0 && std::uint32_t(it->second) < out.clips.size() &&
          out.clips[std::uint32_t(it->second)].released)
        return invalid(where() + ": clip " + std::to_string(it->first.second) + "'s predecessor, clip " +
                           std::to_string(it->second) + ", is released: it holds nothing to start from",
                       std::int32_t(tr.node()));
    std::vector<std::int64_t> starts, ends;
    for (const ClipEval& c : out.clips) {
      starts.push_back(c.start);
      ends.push_back(c.end);
    }
    const std::vector<std::int32_t> equal = equal_step_ids(equal_steps, tr, starts, ends);
    for (std::size_t c = 0; c < out.clips.size(); ++c) out.clips[c].equal_step = equal[c];
    out.index = ClipIndex::of(out.clips);
    // Absolute clips of positive length on one track do not overlap (the build's
    // PROPERTY_CONFLICT): the selection rule (ClipIndex) holds by it.
    for (std::size_t k = 1; k < out.index.by_start.size(); ++k) {
      const ClipEval& a = out.clips[out.index.by_start[k - 1]];
      const ClipEval& b = out.clips[out.index.by_start[k]];
      if (b.start < a.end)
        return invalid(where() + ": absolute clips " + std::to_string(out.index.by_start[k - 1]) + " and " +
                           std::to_string(out.index.by_start[k]) + " overlap",
                       std::int32_t(tr.node()));
    }
    // By (end, start): clips that end and start alike stand together, one write where all are equal steps.
    for (std::size_t k = 1; k < out.index.by_end.size(); ++k) {
      const ClipEval &a = out.clips[out.index.by_end[k - 1]], &b = out.clips[out.index.by_end[k]];
      if (a.end == b.end && a.start == b.start && (a.equal_step < 0 || a.equal_step != b.equal_step)) {
        e_.may_tie.push_back(t);
        break;
      }
    }
    if (!clip_ends(out, preds, tr.node(), tr.property())) return false;
  }
  return true;
}

}  // namespace

const NodePrep::Entry& NodePrep::entry(std::uint32_t k, const EvaluatedPath* placed) const {
  Entry& e = entries[k];
  std::call_once(e.once, [&] {
    const ChoiceItem& item = choice_items[k];
    if (item.identity) {
      e.local_bounds = path_data_bounds(*item.path_data);  // drawn as its resource: a PathResource node's
    } else if (placed) {
      e.local_bounds = path_bounds(*placed);  // an evaluated path's
    } else {
      e.local_bounds = path_bounds(placed_path(*item.path_data, item.place));
    }
  });
  return e;
}

std::shared_ptr<const EvaluatedPath> PlacedMemo::get(
    std::uint64_t key, const std::function<std::shared_ptr<const EvaluatedPath>()>& make) const {
  {
    std::lock_guard lock(mutex_);
    if (auto it = index_.find(key); it != index_.end()) {
      Slot& slot = ring_[it->second];
      slot.used = true;
      return slot.path;
    }
    ++made_;
  }
  std::shared_ptr<const EvaluatedPath> path = make();  // outside the lock: instants place in parallel
  const std::size_t size = bytes_of(*path);
  if (size > cap_) return path;
  std::lock_guard lock(mutex_);
  if (index_.count(key)) return path;  // another thread kept the same bits first
  // The clock: past the cap, the hand clears a used slot's mark and evicts an unused one, emptying
  // its slot, and moves on either way, so every kept path comes under it in turn.
  while (bytes_ + size > cap_ && live_ > 0) {
    if (hand_ >= ring_.size()) hand_ = 0;
    Slot& slot = ring_[hand_++];
    if (!slot.path) continue;
    if (slot.used) {
      slot.used = false;
      continue;
    }
    bytes_ -= slot.bytes;
    index_.erase(slot.key);
    slot = Slot{};
    free_.push_back(std::size_t(&slot - ring_.data()));
    --live_;
  }
  std::size_t at = ring_.size();
  if (!free_.empty()) {
    at = free_.back();
    free_.pop_back();
  } else {
    ring_.emplace_back();
  }
  ring_[at] = {key, path, size, false};
  index_[key] = at;
  bytes_ += size;
  ++live_;
  return path;
}

std::size_t PlacedMemo::bytes() const {
  std::lock_guard lock(mutex_);
  return bytes_;
}
std::size_t PlacedMemo::entries() const {
  std::lock_guard lock(mutex_);
  return live_;
}
std::uint64_t PlacedMemo::made() const {
  std::lock_guard lock(mutex_);
  return made_;
}

std::shared_ptr<const EvaluatedPath> SceneEvaluator::Impl::placed_path_of(std::uint32_t i, std::uint32_t k) const {
  const NodePrep::ChoiceItem& item = nodes[i].choice_items[k];
  return placed.get(std::uint64_t(i) << 32 | k, [&] {
    return std::make_shared<const EvaluatedPath>(placed_path(*item.path_data, item.place));
  });
}

void read(const ValueSource& v, std::int64_t t, std::span<const double> reads, std::uint32_t components, Vec4& out) {
  if (!v.program) {
    out = v.values;
    return;
  }
  if (v.rows) return v.rows->evaluate(*v.program, {t, reads}, std::span<double>(out.data(), components));
  v.program->evaluate(Point{FrameGrid::seconds(t), {}, reads}, std::span<double>(out.data(), components));
}

void end_value_of(const TrackEval& tr, const ClipEval& ce, const Vec4& start_value,
                  std::span<const double> reads, Vec4& out) {
  const std::uint32_t dims = tr.components;
  switch (ce.kind) {
    case S::ClipContent::Tween: {
      Vec4 from{}, to{};
      if (ce.from_current)
        from = start_value;
      else
        read(ce.from, ce.end, reads, dims, from);
      read(ce.to, ce.end, reads, dims, to);
      double r = 1.0;
      if (ce.rate) {
        const double one[1] = {1.0};
        ce.rate->evaluate(Point{FrameGrid::seconds(ce.end), one, reads}, std::span<double>(&r, 1));
      }
      tween_value(tr.property, std::span(from).first(dims), std::span(to).first(dims), r,
                  std::span(out).first(dims));
      return;
    }
    case S::ClipContent::ExprClip: {
      const double local[1] = {FrameGrid::seconds(ce.end - ce.start)};
      ce.expr->evaluate(Point{FrameGrid::seconds(ce.end), local, reads},
                        std::span<double>(out.data(), dims));
      return;
    }
    case S::ClipContent::ProgressClip: {  // at progress 1 and its length, from its start (C3 AD7, AD13)
      double params[6] = {1.0};
      for (std::uint32_t j = 0; j < dims; ++j) params[1 + j] = start_value[j];
      params[1 + dims] = FrameGrid::seconds(ce.end - ce.start);
      ce.expr->evaluate(Point{FrameGrid::seconds(ce.end), std::span<const double>(params, 2 + dims), reads},
                        std::span<double>(out.data(), dims));
      return;
    }
    case S::ClipContent::Spring:
      sample_baked(*ce.baked, ce.end - ce.start, std::span<double>(out.data(), dims));
      return;
    case S::ClipContent::StepClip:  // sample N, copied (C3 AD13)
      sample_step(*ce.baked, tr.property, ce.end - ce.start, std::span<double>(out.data(), dims), ce.copies);
      return;
    default:
      return;
  }
}

std::array<double, 2> NodePrep::Travel::at(std::int64_t t) const {
  double r = double(t - t_start) / double(t_end - t_start);  // integer Flicks first (FD6)
  if (rate) {
    const double p[1] = {r};
    rate->evaluate(Point{FrameGrid::seconds(t), p, {}}, std::span<double>(&r, 1));
  }
  return {from[0] + (to[0] - from[0]) * r, from[1] + (to[1] - from[1]) * r};
}

const NodePrep::Travel* NodePrep::travel_at(std::int64_t frame) const {
  auto next = std::upper_bound(travels.begin(), travels.end(), frame,
                               [](std::int64_t f, const Travel& tr) { return f < tr.start; });
  if (next == travels.begin()) return nullptr;
  const Travel& tr = *std::prev(next);
  return frame < tr.until ? &tr : nullptr;
}

namespace {

/// Every clip's end value, and the start value of a clip that starts from the current
/// value: the values the build used (bake.h), fixed for the evaluator. A clip whose
/// values read another node (live or captured), or that starts from such a clip's
/// end or from a base value that reads, has a memo instead: the evaluator computes
/// them once, when first asked, at its instants (captures.h). A WarpClip always has
/// one: its values are geometry.
bool Preparer::clip_ends(TrackEval& tr, const std::map<std::uint32_t, std::int32_t>& preds, std::uint32_t node,
                         S::PropertyId property) {
  const std::uint32_t dims = tr.components;
  std::vector<char> state(tr.clips.size(), 0);  // 0 not done, 1 in progress, 2 done
  const ValueSource& base = e_.nodes[node].base[std::size_t(property)];
  std::function<bool(std::uint32_t)> end = [&](std::uint32_t c) -> bool {
    if (state[c] == 2) return true;
    if (state[c] == 1) return invalid("a from_current() chain loops", std::int32_t(node));
    state[c] = 1;
    ClipEval& ce = tr.clips[c];
    if (ce.end < ce.start)  // a solved span runs forwards: its computations look only backwards
      return invalid("clip " + std::to_string(c) + " ends before it starts", std::int32_t(node));
    if (ce.kind == S::ClipContent::WarpClip) {
      ce.memo = std::make_shared<ClipMemo>();
      state[c] = 2;
      return true;
    }
    // A Spring's start is in its bake: its values need none; so is a StepClip's, but in the
    // step stage (ClipEval::store), where its samples are being written.
    ce.starts_current = ce.from_current || ce.kind == S::ClipContent::ProgressClip || ce.store >= 0;
    const bool starts_from_current = ce.starts_current;
    if (starts_from_current) {
      ce.pred = preds.count(c) ? preds.at(c) : -1;
      if (ce.pred >= 0) {
        if (std::uint32_t(ce.pred) >= tr.clips.size())
          return invalid("a predecessor is out of range", std::int32_t(node));
        // A clip starts from a value already reached: the end of a clip ending by its start.
        const ClipEval& pe = tr.clips[std::uint32_t(ce.pred)];
        if (std::uint32_t(ce.pred) == c || pe.end > ce.start)
          return invalid("clip " + std::to_string(c) + "'s predecessor, clip " + std::to_string(ce.pred) +
                             ", does not end at or before its start",
                         std::int32_t(node));
        if (!end(std::uint32_t(ce.pred))) return false;
        if (tr.clips[std::uint32_t(ce.pred)].memo) ce.memo = std::make_shared<ClipMemo>();
      } else if (base.reads) {
        ce.memo = std::make_shared<ClipMemo>();
      }
    }
    if (ce.reads || ce.store >= 0) ce.memo = std::make_shared<ClipMemo>();
    if (ce.kind == S::ClipContent::StepClip && ce.baked)  // its start is its sample 0 (clip_memo)
      for (std::uint32_t j = 0; j < dims; ++j) ce.start_value[j] = ce.baked->values()->Get(j);
    if (!ce.memo) {
      if (starts_from_current) {
        if (ce.pred >= 0)
          ce.start_value = tr.clips[std::uint32_t(ce.pred)].end_value;
        else
          read(base, ce.start, {}, dims, ce.start_value);
      }
      end_value_of(tr, ce, ce.start_value, {}, ce.end_value);
    }
    state[c] = 2;
    return true;
  };
  for (std::uint32_t c = 0; c < tr.clips.size(); ++c)
    if (!end(c)) return false;
  return true;
}

// ------------------------------------------------------------------ evaluation

/// A clip's value at `t`, inside its span.
void clip_value(const SceneEvaluator::Impl& e, const TrackEval& tr, const ClipEval& c, std::int64_t t,
                std::span<double> reads, Vec4& out) {
  const std::uint32_t dims = tr.components;
  const std::int64_t local = t - c.start;  // clip-local time: integer Flicks first (FD6)
  switch (c.kind) {
    case S::ClipContent::Tween: {
      Vec4 from{}, to{};
      if (c.from_current)
        from = e.start_of(tr, c);
      else
        read(c.from, t, reads, dims, from);
      read(c.to, t, reads, dims, to);
      double r = double(local) / double(c.end - c.start);
      if (c.rate) {
        const double p[1] = {r};
        c.rate->evaluate(Point{FrameGrid::seconds(t), p, reads}, std::span<double>(&r, 1));
      }
      tween_value(tr.property, std::span(from).first(dims), std::span(to).first(dims), r,
                  std::span(out).first(dims));
      return;
    }
    case S::ClipContent::ExprClip: {
      const double p[1] = {FrameGrid::seconds(local)};
      c.expr->evaluate(Point{FrameGrid::seconds(t), p, reads}, std::span<double>(out.data(), dims));
      return;
    }
    case S::ClipContent::ProgressClip: {  // C3 AD7, AD13: progress, the current value, elapsed; captures
      const Vec4& current = e.start_of(tr, c);
      double params[6] = {double(local) / double(c.end - c.start)};
      for (std::uint32_t j = 0; j < dims; ++j) params[1 + j] = current[j];
      params[1 + dims] = FrameGrid::seconds(local);
      // Its captures in place of their reads while it evaluates (no live read takes
      // them), then the scene's values back.
      const CapturesIn in(e, tr, c, reads);
      c.expr->evaluate(Point{FrameGrid::seconds(t), std::span<const double>(params, 2 + dims), reads},
                       std::span<double>(out.data(), dims));
      return;
    }
    case S::ClipContent::Spring:
      sample_baked(*c.baked, local, std::span<double>(out.data(), dims));
      return;
    case S::ClipContent::StepClip:  // C3 AD13: sample i at a frame; held, or mixed as a tween between
      if (c.store >= 0)
        e.step_value(tr, c, local, std::span<double>(out.data(), dims));
      else
        sample_step(*c.baked, tr.property, local, std::span<double>(out.data(), dims), c.copies);
      return;
    default:
      return;
  }
}

/// A tracked property's value at `t` over its base value (Impl::base_value), the clips
/// `activation` leaves out left out; it takes the reads of the values in force (only those:
/// in a computation's scene, the steps other reads wait for may not have run).
void track_value(const SceneEvaluator::Impl& e, const TrackEval& tr, std::int64_t t, const StepScene& scene,
                 const Activation& activation, Vec4& out) {
  const std::span<double> reads = scene.reads;
  const std::uint32_t dims = tr.components;
  const std::int64_t as_of = activation.as_of.value_or(t);
  const ClipIndex::Selection sel =
      tr.index.select(tr.clips, as_of, [&](std::uint32_t k) { return activation.leaves_out(tr.clips[k]); }, false);
  const std::int32_t active = sel.active, held = sel.held;
  if (active >= 0) {
    e.take_in_force(tr, &tr.clips[std::size_t(active)], scene, activation);
    clip_value(e, tr, tr.clips[std::size_t(active)], t, reads, out);
  } else if (held >= 0) {
    out = e.end_of(tr, tr.clips[std::size_t(held)]);
  } else {
    e.take_in_force(tr, nullptr, scene, activation);
    e.base_value(tr.node, tr.property, t, scene, out);
  }
  for (std::uint32_t k : tr.index.additive) {
    const ClipEval& c = tr.clips[k];
    if (as_of < c.start || (c.released && as_of >= c.end) || activation.leaves_out(c)) continue;
    Vec4 add{};
    if (as_of < c.end) {
      e.take_in_force(tr, &c, scene, activation);
      clip_value(e, tr, c, t, reads, add);
    } else {
      add = e.end_of(tr, c);
    }
    if (is_turn(tr.property))
      out = compose_rotations(out, add);
    else
      for (std::uint32_t j = 0; j < dims; ++j) out[j] = out[j] + add[j];
  }
}

}  // namespace

void StepScene::outside(std::uint32_t i) {
  std::fprintf(stderr, "palladion: a step wrote node %u, which its scene does not own (StepScene)\n", i);
  std::abort();
}

void StepScene::mismatch(std::size_t base, std::size_t place) {
  std::fprintf(stderr, "palladion: a subset scene's base has %zu nodes and its index %zu (StepScene)\n", base, place);
  std::abort();
}

void SceneEvaluator::Impl::step_value(const TrackEval& tr, const ClipEval& c, std::int64_t local,
                                      std::span<double> out) const {
  const std::uint32_t dims = tr.components;
  const std::int64_t F = grid.frame_start(1);
  local = std::clamp<std::int64_t>(local, 0, c.end - c.start);
  const std::int64_t i = local / F, r = local - i * F;
  const std::int64_t need = r == 0 || c.copies ? i : i + 1;  // the last sample it reads
  const StepSamples& s = step_samples[std::size_t(c.store)];
  const std::int64_t written = std::int64_t(s.values.size() / dims);
  if (need < written) {
    sample_step(s.values, dims, F, tr.property, local, out, c.copies);
    return;
  }
  if (need == 0) {  // sample 0, its start, before the stage wrote it there
    const Vec4& v = start_of(tr, c);
    for (std::uint32_t j = 0; j < dims; ++j) out[j] = v[j];
    return;
  }
  if (!step_defect.set) {
    const std::uint32_t t = std::uint32_t(&tr - tracks.data());
    step_defect = {true, t, std::uint32_t(&c - tr.clips.data()), need};
  }
  std::fill(out.begin(), out.begin() + dims, std::numeric_limits<double>::quiet_NaN());
}

void SceneEvaluator::Impl::take_reads(const EvalStep& step, const StepScene& scene, const Activation& activation) const {
  take_reads(reads_taken(step, scene), scene, activation);
}

Mat4 SceneEvaluator::Impl::local_of(const EvaluatedNode& n, std::uint32_t i, std::int64_t t,
                                    const Activation& activation) const {
  const NodePrep& p = nodes[i];
  Mat4 local = local_transform(n);
  if (p.glyph) {
    // T(origin) * local * L(linear): the item's placement plays the part a layout
    // origin does, and its linear part applies to the outline first (glyph_nodes.h).
    // The chosen item's; choice 0's at the empty choice (C3 AD9) and for its outlines.
    const GlyphPrep& g = p.glyph_item(p.chosen(n).value_or(0));
    Mat4 linear = kIdentity;
    linear[0] = g.linear[0];
    linear[1] = g.linear[1];
    linear[4] = g.linear[2];
    linear[5] = g.linear[3];
    local = multiply(local, linear);
    local[12] = local[12] + g.origin[0];
    local[13] = local[13] + g.origin[1];
  }
  if (!p.layout.empty() || !p.travels.empty()) {
    // The travel over the frame, else the pose in force (the first before it), as
    // a translation before the authored transform: T(origin) * local. State 1 at a
    // frame's start is the left limit there: the previous frame's travel (its own
    // limit at t) or pose; at a travel's start with none before it, the travel's
    // `from`, as in S2 and S3.
    const std::int64_t frame = grid.frame_at(activation.as_of.value_or(t));
    const bool left = activation.steps && t == activation.before && grid.frame_start(frame) == t;
    const std::int64_t in_force = left ? frame - 1 : frame;
    const NodePrep::Travel* travel = p.travel_at(in_force);
    std::array<double, 2> origin{};
    const NodePrep::Travel* next = travel == nullptr && left ? p.travel_at(frame) : nullptr;
    if (travel) {
      origin = travel->at(t);
    } else if (next && next->start == frame) {
      origin = next->from;  // its `from` as it stands: the rate need not give 0 at p = 0
    } else if (!p.layout.empty()) {
      auto pose = std::upper_bound(p.layout.begin(), p.layout.end(), in_force,
                                   [](std::int64_t f, const auto& box) { return f < box.first; });
      origin = (pose == p.layout.begin() ? pose : std::prev(pose))->second;
    }
    local[12] = local[12] + origin[0];
    local[13] = local[13] + origin[1];
  }
  return local;
}

const Mat4& SceneEvaluator::Impl::relative(const StepScene& scene, std::uint32_t n, std::uint32_t frame,
                                           const Activation& activation) const {
  if (n == frame) return kIdentity;
  auto key = [frame](std::uint32_t m) { return (std::uint64_t(frame) << 32) | m; };
  // n up to the nearest node whose product this state holds, or to just below `frame`.
  std::vector<std::uint32_t> chain;
  const Mat4* above = nullptr;
  for (std::int32_t m = std::int32_t(n); m >= 0 && std::uint32_t(m) != frame; m = nodes[std::size_t(m)].parent) {
    if (auto it = scene.in_frame.find(key(std::uint32_t(m))); it != scene.in_frame.end()) {
      above = &it->second;
      break;
    }
    chain.push_back(std::uint32_t(m));
  }
  for (std::size_t k = chain.size(); k-- > 0;) {
    const std::uint32_t m = chain[k];
    above = &(scene.in_frame[key(m)] = below(above, local_in(scene, m, activation)));
  }
  return *above;
}

void SceneEvaluator::Impl::take_reads(std::span<const std::uint32_t> reads, const StepScene& scene,
                                      const Activation& activation) const {
  constexpr double nan = std::numeric_limits<double>::quiet_NaN();
  // What a domain sees of the scene outside it, at its own time: this scene's where that is the scene's (own_time.h).
  EvaluatedScene& state = scene.state;
  const TimeDomain* its = scene.reader == state.domain ? nullptr : &domains[scene.reader];
  for (std::uint32_t r : reads) {
    if (scene.has_read[r]) continue;
    if (its)
      if (const std::uint32_t c = taken_from(scene, its->seen_from.empty() ? kHere : its->seen_from[r],
                                             !its->further_in.empty() && its->further_in[r]);
          c != kHere) {
        scene.reads[r] = state.views->read(c, domain(state, scene.reader), r);
        scene.has_read[r] = 1;
        continue;
      }
    const ReadEntry& e = read_entries[r];
    // Every read of a group takes its component now, a live one for a live read, a
    // capture for a capture (a frame takes no capture).
    auto take_group = [&](auto&& value) {
      for (std::uint32_t q : read_groups.at({e.node, e.channel, e.frame, e.drawing})) {
        if (read_entries[q].captured != e.captured) continue;
        scene.reads[q] = value(read_entries[q].component);
        scene.has_read[q] = 1;
      }
    };
    switch (e.channel) {
      case S::ReadChannel::Property:
        scene.reads[r] = read_value(e, scene, activation);
        break;
      case S::ReadChannel::World:
        if (e.frame == kWorldFrame) {
          scene.reads[r] = read_value(e, scene, activation);
        } else if (e.node != e.frame && !masked.empty() && masked[e.node]) {
          // A masked node's values are NaN, its local transform's every component with
          // them (run_step): so is its place in any frame but its own (the identity).
          take_group([&](std::uint32_t) { return nan; });
        } else {  // from the properties of the nodes below the frame (reads.h)
          const Mat4& m = relative(scene, e.node, e.frame, activation);
          take_group([&](std::uint32_t c) { return m[c]; });
        }
        break;
      case S::ReadChannel::Seen: {
        const std::array<double, 10> v = seen(e.node, e.frame, scene);
        take_group([&](std::uint32_t c) { return v[c]; });
        break;
      }
      case S::ReadChannel::PlaceIn: {
        const std::array<double, 3> v = place_in(e.node, e.frame, scene, activation);
        take_group([&](std::uint32_t c) { return v[c]; });
        break;
      }
      case S::ReadChannel::RigNumber:
        take_reads(rig_reads[r], scene, activation);  // what its inputs read
        scene.reads[r] = rig_number(r, scene);
        break;
      default: {
        const std::array<double, 6> box = read_box(e, scene, activation);
        take_group([&](std::uint32_t c) { return box[c]; });
      }
    }
    scene.has_read[r] = 1;
  }
}

std::array<double, 6> SceneEvaluator::Impl::read_box(const ReadEntry& e, const StepScene& scene,
                                                     const Activation& activation) const {
  constexpr double nan = std::numeric_limits<double>::quiet_NaN();
  if (e.drawing != kAnyDrawing) {  // one drawing of the node, by itself
    if (!masked.empty() && masked[e.node]) return {nan, nan, nan, nan, nan, nan};
    const std::int32_t k = drawing_of(*pkg->composition()->nodes()->Get(e.node), e.drawing);
    EvaluatedNode n = as_drawing(scene, e.node, k, activation);
    draw(scene, n, e.node, activation, false);
    const auto points = points_of(n, e.node);
    return path_box(points ? LocalPath{points->verbs, points->points, {}, traced(e.node, n)} : LocalPath{}, e.channel == S::ReadChannel::AnchorBox,
                    place_of(scene, n, e.node, e.frame, activation));
  }
  // A subtree holding a node that reaches an unbaked spring has no box: NaN. In a
  // frame: R(m) of each node of the subtree, one product of locals per node
  // (relative continues from its parent's, which this state holds).
  if (!box_masked.empty() && box_masked[e.node]) return {nan, nan, nan, nan, nan, nan};
  std::vector<double> grid;  // a formula surface's points or a Lines', until the next node's
  const bool anchors = e.channel == S::ReadChannel::AnchorBox;
  const std::function<std::optional<LocalPath>(std::uint32_t)> path =
      [&](std::uint32_t m) -> std::optional<LocalPath> {
        const NodeGeometry& g = scene.node(m).geometry;
        if (nodes[m].space_lines) {
          const auto trim = [&](S::PropertyId id) { return scene.node(m).properties[std::size_t(id)][0]; };
          const StepScene its = seen_by(scene, m);
          line_points(*nodes[m].space_lines->lines, *rows, rows_at(its.time, its.reads, scene.node(m).along), trim(S::PropertyId::TrimStart), trim(S::PropertyId::TrimEnd), grid);
          return LocalPath{{}, {}, grid};
        }
        if (g.kind == NodeGeometry::Kind::Path && g.path)
          return LocalPath{g.path->verbs, g.path->points, {}, traced(m, scene.node(m))};
        if (g.kind == NodeGeometry::Kind::Mesh && nodes[m].mesh && nodes[m].mesh->positions())
          return LocalPath{{}, {}, {nodes[m].mesh->positions()->data(), nodes[m].mesh->positions()->size()}};
        if (g.kind == NodeGeometry::Kind::Kernel && nodes[m].surface) {
          if (nodes[m].kernel.made()) {  // where it may be
            const Bounds& b = scene.node(m).local_bounds;
            for (int c = 0; c < 8; ++c)
              for (int a = 0; a < 3; ++a) grid.push_back(c >> a & 1 ? b.max[std::size_t(a)] : b.min[std::size_t(a)]);
            return LocalPath{{}, {}, grid};
          }
          const StepScene its = seen_by(scene, m);
          eval::surface_points(*nodes[m].surface, nodes[m].bend.get(), nodes[m].kernel, FrameGrid::seconds(its.time), its.reads, grid);
          return LocalPath{{}, {}, grid};
        }
        if (g.kind == NodeGeometry::Kind::Trail && nodes[m].trail && nodes[m].trail->baked)
          return LocalPath{{}, nodes[m].trail->points};  // its whole polyline; the box takes the range's

        if (const S::PathData* data = nodes[m].path_data_at(scene.node(m));
            g.kind == NodeGeometry::Kind::PathResource && data) {
          const S::PathData& d = *data;
          return LocalPath{d.verbs() ? std::span<const std::uint8_t>(d.verbs()->data(), d.verbs()->size())
                                     : std::span<const std::uint8_t>{},
                           d.points() ? std::span<const double>(d.points()->data(), d.points()->size())
                                      : std::span<const double>{}};
        }
        // A redraw slot or a switch at the empty choice: no point, and never the bounds that stand in for one.
        if (nodes[m].slot || nodes[m].switches) return LocalPath{};
        return std::nullopt;
      };
  const auto in_frame = e.frame == kWorldFrame
                            ? std::function<const Mat4&(std::uint32_t)>{}
                            : [&](std::uint32_t m) -> const Mat4& { return relative(scene, m, e.frame, activation); };
  if (uncopied.empty()) return subtree_box(e.node, anchors, scene, content, path, in_frame);
  // Of a Copies, what it draws: each copy's box through its row's map. One without a point has none. A solid's is the box of
  // its corners there, as the SDK reckons it (three_d/copies.py), so its points are gone through once and not by the row.
  std::array<double, 6> out = subtree_box(e.node, anchors, scene, uncopied, path, in_frame);
  const auto none = [](const std::array<double, 6>& b) { return std::ranges::all_of(b, [](double v) { return v == 0; }); };
  std::vector<std::uint32_t> below{e.node};
  while (!below.empty()) {
    const std::uint32_t c = below.back();
    below.pop_back();
    below.insert(below.end(), uncopied[c].begin(), uncopied[c].end());
    if (!nodes[c].copies || !nodes[c].copies->rows) continue;
    const NodePrep::CopiesPrep& p = *nodes[c].copies;
    RowColumns::Kept kept;
    const StepScene its = seen_by(scene, c);
    const auto& along = scene.node(c).along;
    p.rows->at({its.time, its.reads, along ? std::span<const double>(*along) : std::span<const double>{}}, kept);
    const Mat4 base = in_frame ? in_frame(c) : scene.node(c).world;
    std::vector<std::uint32_t> of;  // by which child it is, the child
    for (const std::uint32_t k : content[c])
      if (nodes[k].child != kNone) of.resize(std::max<std::size_t>(of.size(), nodes[k].child + 1), kNone), of[nodes[k].child] = k;
    std::vector<std::optional<std::array<double, 6>>> own(of.size());  // of a solid, among the copies
    const CopiedRows rows(p, kept);
    for (std::uint32_t r = 0; r < rows.rows(); ++r) {
      const std::uint32_t child = rows.child(r);
      if (child >= of.size() || of[child] == kNone) continue;
      const RowMap row = rows.map(r);
      Mat4 held;
      const Mat4 at = multiply(base, row.whole());
      std::array<double, 6> one;
      if (p.flat) {
        one = subtree_box(of[child], anchors, scene, content, path,
                          [&](std::uint32_t m) -> const Mat4& { return held = multiply(at, relative(scene, m, c, activation)); });
        if (none(one)) continue;
      } else {
        if (!own[child])
          own[child] = subtree_box(of[child], anchors, scene, content, path,
                                   [&](std::uint32_t m) -> const Mat4& { return held = relative(scene, m, c, activation); });
        const std::array<double, 6>& b = *own[child];
        if (none(b)) continue;
        for (int j = 0; j < 3; ++j) {
          one[j] = one[3 + j] = at[12 + j];
          for (int k = 0; k < 3; ++k) {
            const double low = at[4 * k + j] * b[k], high = at[4 * k + j] * b[3 + k];
            one[j] += std::min(low, high), one[3 + j] += std::max(low, high);
          }
        }
      }
      if (none(out)) out = one;
      for (std::size_t k = 0; k < 3; ++k) out[k] = std::min(out[k], one[k]), out[3 + k] = std::max(out[3 + k], one[3 + k]);
    }
  }
  return out;
}

EvaluatedNode SceneEvaluator::Impl::as_drawing(const StepScene& scene, std::uint32_t i, std::int32_t k,
                                               const Activation& activation) const {
  EvaluatedNode n = scene.node(i);
  const NodePrep& p = nodes[i];
  if (k == kShown || !p.chooses) return n;
  n.properties[std::size_t(S::PropertyId::Choice)][0] = k == kNothing ? -1.0 : p.choice_of(std::uint32_t(k));
  if (p.glyph) {  // its item's placement
    n.local = local_of(n, i, instant_of(scene, i), activation_at(scene, i, activation));
    n.world = below(p.parent >= 0 ? &scene.node(std::uint32_t(p.parent)).world : nullptr, n.local);
  }
  return n;
}

Mat4 SceneEvaluator::Impl::place_of(const StepScene& scene, const EvaluatedNode& n, std::uint32_t i, std::uint32_t frame,
                                    const Activation& activation) const {
  if (i == frame) return kIdentity;
  const std::int32_t parent = nodes[i].parent;
  const Mat4* above = parent < 0 || std::uint32_t(parent) == frame ? nullptr
                      : frame == kWorldFrame                      ? &scene.node(std::uint32_t(parent)).world
                                             : &relative(scene, std::uint32_t(parent), frame, activation);
  return below(above, local_of(n, i, instant_of(scene, i), activation_at(scene, i, activation)));
}

void SceneEvaluator::Impl::draw(const StepScene& scene, EvaluatedNode& n, std::uint32_t i, const Activation& activation,
                                bool ops) const {
  const NodePrep& p = nodes[i];
  const StepScene its = seen_by(scene, i);
  const Activation own = activation_at(scene, i, activation);
  if (p.alternates.empty())
    take_reads(order[std::size_t(order_of[clip_graph->steps().position[step_index(i, EvalStep::Kind::Geometry)]])].reads, its, own);
  else
    take_reads(p.drawn(n).reads, its, own);
  run_geometry(its, n, i, its.time, own, ops);
}

bool SceneEvaluator::Impl::traced(std::uint32_t i, const EvaluatedNode& n) const {
  const SourcePrep& from = nodes[i].drawn(n);
  return from.curve && curve_form(*this, nodes[i], from) == CurveForm::Cubics;
}

std::shared_ptr<const EvaluatedPath> SceneEvaluator::Impl::points_of(const EvaluatedNode& n, std::uint32_t i) const {
  if (n.geometry.kind == NodeGeometry::Kind::Path) return n.geometry.path;
  const S::PathData* data = nodes[i].path_data_at(n);  // a Glyph's chosen item's (C3 AD9)
  if (n.geometry.kind != NodeGeometry::Kind::PathResource || data == nullptr) return nullptr;
  return std::make_shared<const EvaluatedPath>(evaluated_path(*data));
}

bool SceneEvaluator::Impl::mark_query_framed_box(std::uint32_t node) const {
  if (query_framed_box.empty()) query_framed_box.assign(nodes.size(), 0);
  return mark_framed_subtree(
      node, content, [&](std::uint32_t m) { return framed_box(m); },
      [&](std::uint32_t m) { query_framed_box[m] = 1; });
}

double SceneEvaluator::Impl::rig_number(std::uint32_t r, const StepScene& scene) const {
  const RigPrep& rig = *nodes[read_entries[r].node].rig;
  return rig_row(rig, *rig_parts[r], scene.time, scene.reads, scene.state.told)[rig.outputs[read_entries[r].component]];
}

double SceneEvaluator::Impl::read_value(const ReadEntry& e, const StepScene& scene,
                                        const Activation& activation) const {
  switch (e.channel) {
    case S::ReadChannel::Property: return scene.node(e.node).properties[std::size_t(e.property)][e.component];
    case S::ReadChannel::World:
      if (e.frame == kWorldFrame) return scene.node(e.node).world[e.component];
      if (e.node != e.frame && !masked.empty() && masked[e.node]) return std::numeric_limits<double>::quiet_NaN();
      return relative(scene, e.node, e.frame, activation)[e.component];
    case S::ReadChannel::Seen: return seen(e.node, e.frame, scene)[e.component];
    case S::ReadChannel::PlaceIn: return place_in(e.node, e.frame, scene, activation)[e.component];
    case S::ReadChannel::RigNumber: return std::numeric_limits<double>::quiet_NaN();  // a declared one alone is worked out (take_reads)
    default: return read_box(e, scene, activation)[e.component];
  }
}

const BaseValues::Unset& BaseValues::unset() {
  static const Unset values = [] {
    Unset out{};
    for (const PropertyInfo& info : properties())
      std::copy(info.unset.begin(), info.unset.begin() + info.components, out[std::size_t(info.id)].values.begin());
    return out;
  }();
  return values;
}

ValueSource& BaseValues::set(std::size_t property) {
  static_assert(kPropertyCount < 255, "BaseValues holds a property's place in a byte");
  std::uint8_t& at = at_[property];
  if (at == 0) {
    set_.push_back((*unset_)[property]);
    at = std::uint8_t(set_.size());
  }
  return set_[at - 1];
}

void SceneEvaluator::Impl::blank_into(std::int64_t t, EvaluatedScene& scene) const {
  // A property no node sets, animates or reads keeps the blank node's unset value:
  // no row visit or evaluation per frame: it has no step (its storage is copied with the node).
  scene.nodes.assign(nodes.size(), blank);
  scene.reads.assign(read_entries.size(), 0.0);
  scene.has_read.assign(read_entries.size(), 0);
  scene.in_frame.clear();
  for (DomainState& d : scene.domains) std::fill(d.reads.begin(), d.reads.end(), 0.0);
  stand_at(scene, t);
}

EvaluatedScene SceneEvaluator::Impl::blank_scene(std::int64_t t) const {
  EvaluatedScene scene;
  blank_into(t, scene);
  return scene;
}

EvaluatedScene SceneEvaluator::Impl::evaluate(std::int64_t t, const Activation& activation, std::uint32_t d, double told) const {
  EvaluatedScene scene = blank_scene(t);
  if (!domains.empty()) stand_at(scene, t, activation, d), scene.views->told = told;
  scene.told = told;
  const StepScene view(scene);  // once, not per step
  for (std::size_t s = 0; s < order.size(); ++s) run_step(view, s, t, activation);
  settle(scene);
  scene.views.reset();
  return scene;
}

void SceneEvaluator::Impl::evaluate_into(std::int64_t t, EvaluatedScene& scene) const {
  blank_into(t, scene);
  const StepScene view(scene);  // once, not per step
  for (std::size_t s = 0; s < order.size(); ++s) run_step(view, s, t, {});
  settle(scene);
}

std::unique_ptr<FrameSteps> SceneEvaluator::Impl::take_steps() const {
  {
    const std::lock_guard lock(step_scratch.mutex);
    if (!step_scratch.free.empty()) {
      std::unique_ptr<FrameSteps> out = std::move(step_scratch.free.back());
      step_scratch.free.pop_back();
      return out;
    }
  }
  return std::make_unique<FrameSteps>();
}

void SceneEvaluator::Impl::give_steps(std::unique_ptr<FrameSteps> steps) const noexcept {
  steps->release();
  const std::lock_guard lock(step_scratch.mutex);
  step_scratch.free.push_back(std::move(steps));  // an allocation that fails ends the process
}

std::unique_ptr<flatbuffers::FlatBufferBuilder> SceneEvaluator::Impl::take_builder(std::size_t size) const {
  {
    const std::lock_guard lock(builder_scratch.mutex);
    if (!builder_scratch.free.empty()) {
      std::unique_ptr<flatbuffers::FlatBufferBuilder> out = std::move(builder_scratch.free.back());
      builder_scratch.free.pop_back();
      return out;
    }
  }
  auto out = std::make_unique<flatbuffers::FlatBufferBuilder>(size);
  out->ForceDefaults(true);  // kept by Clear
  return out;
}

void SceneEvaluator::Impl::give_builder(std::unique_ptr<flatbuffers::FlatBufferBuilder> fbb) const noexcept {
  fbb->Clear();  // keeps the buffer
  const std::lock_guard lock(builder_scratch.mutex);
  builder_scratch.free.push_back(std::move(fbb));  // an allocation that fails ends the process
}

std::int64_t NodePrep::FootagePrep::view_frame(double seconds, const FrameGrid& grid, std::int64_t duration) const {
  if (!(seconds > 0)) return 0;
  const double at = seconds * double(grid.num()) / double(grid.den());
  const double last = double(std::max<std::int64_t>(duration, 1) - 1);
  return std::int64_t(std::min(std::ceil(at - .5 - 1e-6), last));
}

ir::Hash view_name(std::uint32_t node, double seconds) {
  const std::string s = "palladion.view.v0 " + std::to_string(node) + " " + std::to_string(std::bit_cast<std::uint64_t>(seconds));
  return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()});
}

namespace {

void extend(std::array<double, 4>& b, double x, double y) {
  b[0] = std::min(b[0], x), b[1] = std::min(b[1], y), b[2] = std::max(b[2], x), b[3] = std::max(b[3], y);
}

/// The box of a path's curves themselves, not of their control points.
template <class Verbs, class Points>
std::array<double, 4> tight_box(const Verbs& verbs, std::size_t count, const Points& xy, std::size_t values) {
  constexpr double inf = std::numeric_limits<double>::infinity();
  std::array<double, 4> box{inf, inf, -inf, -inf};
  std::array<double, 2> at{}, start{};
  std::size_t next = 0;
  for (std::size_t v = 0; v < count; ++v) {
    std::size_t take = 0;
    switch (S::PathVerb(verbs[v])) {
      case S::PathVerb::MoveTo:
      case S::PathVerb::LineTo: take = 1; break;
      case S::PathVerb::QuadTo: take = 2; break;
      case S::PathVerb::CubicTo: take = 3; break;
      case S::PathVerb::Close: break;
    }
    if (take == 0) {
      at = start;  // what follows a Close goes on from its subpath's first point
      continue;
    }
    if (next + 2 * take > values) break;
    std::array<std::array<double, 2>, 4> p{at};
    for (std::size_t k = 0; k < take; ++k) p[k + 1] = {double(xy[next + 2 * k]), double(xy[next + 2 * k + 1])};
    next += 2 * take;
    at = p[take];
    if (S::PathVerb(verbs[v]) == S::PathVerb::MoveTo) start = at;
    extend(box, at[0], at[1]);
    if (take == 1) continue;
    for (int k = 0; k < 2; ++k) {  // where the curve turns back along an axis
      const auto value = [&](double t) {
        const double u = 1 - t;
        return take == 2 ? u * u * p[0][k] + 2 * u * t * p[1][k] + t * t * p[2][k]
                         : u * u * u * p[0][k] + 3 * u * u * t * p[1][k] + 3 * u * t * t * p[2][k] + t * t * t * p[3][k];
      };
      const auto turn = [&](double t) {
        if (!(t > 0 && t < 1)) return;
        const double x = value(t);
        box[k] = std::min(box[k], x), box[2 + k] = std::max(box[2 + k], x);
      };
      if (take == 2) {
        turn((p[0][k] - p[1][k]) / (p[0][k] - 2 * p[1][k] + p[2][k]));
        continue;
      }
      const double a = -p[0][k] + 3 * p[1][k] - 3 * p[2][k] + p[3][k], b = 2 * (p[0][k] - 2 * p[1][k] + p[2][k]),
                   c = p[1][k] - p[0][k];  // a t^2 + b t + c, a third of the derivative
      const double d = b * b - 4 * a * c;
      if (d < 0) continue;
      const double q = -0.5 * (b + std::copysign(std::sqrt(d), b));
      if (a != 0) turn(q / a);
      if (q != 0) turn(c / q);
    }
  }
  return box;
}

/// The bounds of a plotted curve as it is drawn: a cubic's own, not its control points', which lie beyond it.
Bounds curve_bounds(const EvaluatedPath& path) {
  if (path.points.size() == 2 * path.verbs.size()) return path_bounds(path);  // chords alone
  const auto b = tight_box(path.verbs, path.verbs.size(), path.points, path.points.size());
  Bounds out;
  if (b[0] <= b[2]) out.min = {b[0], b[1], 0}, out.max = {b[2], b[3], 0};
  return out;
}

/// A node's box as PaintUnit::Box takes it: its geometry as it stands, before trim and dash.
std::array<double, 4> tight_box(const NodePrep& p, const EvaluatedNode& n) {
  if (n.geometry.path)
    return tight_box(n.geometry.path->verbs, n.geometry.path->verbs.size(), n.geometry.path->points,
                     n.geometry.path->points.size());
  if (n.geometry.kind == NodeGeometry::Kind::PathResource)
    if (const S::PathData* data = p.path_data_at(n); data && data->verbs() && data->points())
      return tight_box(*data->verbs(), data->verbs()->size(), *data->points(), data->points()->size());
  const Bounds& b = n.geometry.kind == NodeGeometry::Kind::Trail ? p.local_bounds : Bounds{};
  return {b.min[0], b.min[1], b.max[0], b.max[1]};
}

/// A use's place after the paint's own T R S, which an ImagePaint and a SoftPicture have.
std::array<double, 6> own_then_place(const NodePrep::PaintPrep& use, const EvaluatedNode& own) {
  const auto &t = own[S::PropertyId::Translation], &s = own[S::PropertyId::Scale];
  const double a = own[S::PropertyId::Angle][0];
  if (t[0] == 0 && t[1] == 0 && s[0] == 1 && s[1] == 1 && a == 0) return use.place;
  const double c = std::cos(a), n = std::sin(a);
  const std::array<double, 6> m{c * s[0], n * s[0], -n * s[1], c * s[1], t[0], t[1]}, &q = use.place;
  std::array<double, 6> out;
  for (std::size_t k = 0; k < 6; k += 2)
    for (std::size_t r = 0; r < 2; ++r) out[k + r] = q[r] * m[k] + q[2 + r] * m[k + 1] + (k == 4 ? q[4 + r] : 0);
  return out;
}

/// Into whose spaces a paint's user and the source or lamp it takes are carried, to lie in one: that of the nearest node
/// above both. Where they lie on two sheets, each its own, its card's or the scene's (package.fbs SoftPicture).
std::array<std::uint32_t, 2> sheets_of(const SceneEvaluator::Impl& e, std::uint32_t user, std::uint32_t from, std::int32_t common) {
  const std::int32_t a = e.nodes[user].card, b = e.nodes[from].card;
  const auto of = [](std::int32_t node) { return node < 0 ? kWorldFrame : std::uint32_t(node); };
  return a == b ? std::array{of(common), of(common)} : std::array{of(a), of(b)};
}

/// The same for one that may be `apart` (lie_apart), of `from` and then of `user`, as lamp_in takes it: nothing where their planes
/// say how they lie, which two sheets have no use for.
std::optional<std::array<std::uint32_t, 2>> under_of(const SceneEvaluator::Impl& e, std::uint32_t user, std::uint32_t from, std::int32_t common, bool apart) {
  if (apart && e.nodes[user].card == e.nodes[from].card) return std::nullopt;
  const auto [its, own] = sheets_of(e, user, from, common);
  return std::array{own, its};
}

/// How much of `n` is there beside `user`: its own Opacity and LayerOpacity, and those of the nodes above it that the user
/// isn't under too; and the light of its own that it has. `common`: the nearest node above both, or the one that holds the
/// other; `placed`: whether one of the nodes over them may be ordered by another. Nullopt where it doesn't show.
struct Alone {
  double alpha = 1, light = 1;
};
std::optional<Alone> alone_of(const SceneEvaluator::Impl& e, std::uint32_t source, std::uint32_t user, std::int32_t common, bool placed, const StepScene& scene) {
  double opacity = 1, layers = 1, light = 1;
  const auto fade = [&](std::uint32_t m) {
    const double layer = scene.node(m)[S::PropertyId::LayerOpacity][0];
    layers *= layer > 0 ? std::min(layer, 1.0) : 0;  // as groups.h takes it
  };
  for (std::int32_t m = std::int32_t(source); m != common; m = e.nodes[std::size_t(m)].parent) {
    const EvaluatedNode& n = scene.node(std::uint32_t(m));
    if (n[S::PropertyId::Visible][0] == 0) return std::nullopt;
    light *= light_value(n[S::PropertyId::Brightness][0]);  // by its parents, wherever it stands
    if (placed) continue;
    opacity *= n[S::PropertyId::Opacity][0];
    fade(std::uint32_t(m));
  }
  if (placed) {  // the source shows and fades where it stands, and the user in the layers it stands in itself
    if (!scene.node(source).visible) return std::nullopt;
    const auto parent = [&](std::uint32_t m) { return e.nodes[m].parent; };
    const auto host = [&](std::uint32_t m) -> std::optional<std::uint32_t> {
      const Ordered* o = e.nodes[m].ordered;
      const Ordered::Entry* by = o ? o->at(scene.node(m)[S::PropertyId::Order][0]) : nullptr;
      return by ? std::optional(by->node) : std::nullopt;
    };
    const auto alone = [](const std::vector<std::uint32_t>& over, const std::vector<std::uint32_t>& users, const auto& take) {
      for (const std::uint32_t m : over)
        if (std::find(users.begin(), users.end(), m) == users.end()) take(m);
    };
    const auto fades = [&](std::uint32_t m) { return e.nodes[m].fades; };
    const auto above = [&](std::uint32_t m) { return faded_by(e.nodes, m); };
    alone(layers_over(source, parent, host), layers_over(user, parent, host), fade);
    alone(opacities_over(source, parent, host, fades, above), opacities_over(user, parent, host, fades, above),
          [&](std::uint32_t m) { opacity *= scene.node(m)[S::PropertyId::Opacity][0]; });
  }
  return Alone{(opacity > 0 ? std::min(opacity, 1.0) : 0) * layers, light};
}

/// The picture as `user` paints with it: how it lies, what fades it, and by how much it is blurred.
EvaluatedPaint picture_of(const SceneEvaluator::Impl& e, const NodePrep::PaintPrep& use, std::uint32_t user,
                          const StepScene& scene, const StepScene& definition) {
  EvaluatedPaint g;
  g.source = use.source;
  g.interpolation = use.interpolation;
  g.tinted = use.tinted;
  g.inverse = use.inverse;
  const auto shows = alone_of(e, use.source, user, use.common, use.placed, scene);
  if (!shows) return g;
  if (!use.tinted) g.brightness = shows->light;  // of a tinted one no colour is the source's, and so no light
  g.alpha = shows->alpha;
  if (g.alpha == 0) return g;
  const auto [its, from] = sheets_of(e, user, use.source, use.common);
  const std::array<double, 6> u = affine2(e.relative(scene, user, its, {})), s = affine2(e.relative(scene, use.source, from, {}));
  const double det = u[0] * u[3] - u[1] * u[2];
  if (det == 0 || s[0] * s[3] - s[1] * s[2] == 0) return g;  // the one or the other is a line
  // The source's space to the user's, u^-1 s; then the paint's own transform and the use's place.
  const auto into = [&](double x, double y, double* to) {
    to[0] = (u[3] * x - u[2] * y) / det;
    to[1] = (u[0] * y - u[1] * x) / det;
  };
  std::array<double, 6> m;
  into(s[0], s[1], &m[0]);
  into(s[2], s[3], &m[2]);
  into(s[4] - u[4], s[5] - u[5], &m[4]);
  const std::array<double, 6> a = own_then_place(use, definition.node(use.node));
  for (std::size_t k = 0; k < 6; k += 2) {
    g.place[k] = a[0] * m[k] + a[2] * m[k + 1] + (k == 4 ? a[4] : 0);
    g.place[k + 1] = a[1] * m[k] + a[3] * m[k + 1] + (k == 4 ? a[5] : 0);
  }
  // At rest the source's own axes are the net's. Its pose still matters to lights and shadows inside it.
  if (use.rest != 0xFFFFFFFFu) g.place = a;
  if (g.place[0] * g.place[3] - g.place[1] * g.place[2] == 0) return g;
  const auto& sigma = definition.node(use.node)[S::PropertyId::BlurSigma];
  g.sigma = {sigma[0] < 0 ? 0 : sigma[0], sigma[1] < 0 ? 0 : sigma[1]};
  const auto &by = definition.node(use.node)[S::PropertyId::BlurGrowth], &horizon = definition.node(use.node)[S::PropertyId::BlurHorizon];
  g.growth = {{by[0], by[1], by[2]}, {horizon[0], horizon[1]}};
  g.kind = EvaluatedPaint::Kind::Soft;
  return g;
}

// Linear light of an sRGB-encoded value and back.
double light_of(double c) { return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4); }
double code_of(double v) { return v <= .0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - .055; }

double unit_value(double v) { return v >= 0 ? std::min(v, 1.0) : v < 0 ? 0.0 : v; }  // a NaN stays one, and is refused

/// A StopList's stops as they stand, places in [0, 1] and never falling, colours held in their range.
std::vector<EvaluatedPaint::Stop> stops_now(std::span<const std::uint32_t> nodes, const StepScene& scene) {
  std::vector<EvaluatedPaint::Stop> out;
  double last = 0;
  for (std::uint32_t s : nodes) {
    const EvaluatedNode& stop = scene.node(s);
    const auto& c = stop[S::PropertyId::FillColor];
    const double at = unit_value(stop[S::PropertyId::StopOffset][0]);
    if (!std::isnan(at)) last = std::max(last, at);
    // Into range, as an alpha is: a clip whose rate overshoots, or a mix of two colours in OkLab, leaves it.
    out.push_back({std::isnan(at) ? at : last,
                   {unit_value(c[0]), unit_value(c[1]), unit_value(c[2]), unit_value(stop[S::PropertyId::Opacity][0])}});
  }
  return out;
}

EvaluatedPaint gradient_of(const SceneEvaluator::Impl& e, const NodePrep::PaintPrep& use, const EvaluatedNode& user, const StepScene& scene);
EvaluatedPaint shaded(const NodePrep::PaintPrep& use, const EvaluatedNode& user);

std::array<double, 2> moved(const std::array<double, 6>& m, const std::array<double, 2>& p) { return {m[0] * p[0] + m[2] * p[1] + m[4], m[1] * p[0] + m[3] * p[1] + m[5]}; }

/// How much longer a map makes what it lengthens the most.
double stretch(const std::array<double, 6>& m) {
  const double all = m[0] * m[0] + m[1] * m[1] + m[2] * m[2] + m[3] * m[3], det = m[0] * m[3] - m[1] * m[2];
  return std::sqrt((all + std::sqrt(std::max(all * all - 4 * det * det, 0.))) / 2);
}

/// Whether the shadow of what shades a form may reach into the `box` of what is painted with it, before its form lifts it: across the
/// drawing it goes no farther from a capsule than its reach (package.fbs FormPaint), and is read as far off as a stroke decides.
bool comes_near(const NodePrep::PaintPrep& use, const EvaluatedPaint::FormCaster& c, const std::array<double, 4>& box) {
  const EvaluatedPaint::Form& f = use.lit;
  if (!(f.shadow_reach > 0)) return true;
  const double across = stretch(use.place), own = across * stretch(c.place), far = (f.shadow_reach * (1 + f.shadow_spread) + f.shadow_softness) * across + f.stroke_reach * EvaluatedPaint::share_of_way(f.stroke_share, f.torn);
  const std::vector<double>& marks = c.marks->points;
  return std::ranges::any_of(*c.pieces, [&](const EvaluatedPaint::FormPiece& q) {
    if (q.shape != S::FormShape::Capsule || !q.there(marks)) return false;
    const double *a = marks.data() + 4 * std::size_t(q.from), *b = marks.data() + 4 * std::size_t(q.to), more = far + std::max(a[3], b[3]) * own * (1 + f.shadow_spread);
    const auto from = moved(use.place, moved(c.place, {a[0], a[1]})), to = moved(use.place, moved(c.place, {b[0], b[1]}));
    return std::max(from[0], to[0]) + more >= box[0] && std::min(from[0], to[0]) - more <= box[2] && std::max(from[1], to[1]) + more >= box[1] && std::min(from[1], to[1]) - more <= box[3];
  });
}

// A sheet's drawing and heights in the coordinates of the form that takes its light.
struct SheetSpace {
  std::array<double, 6> m;
  double height, scale;
  const double *plane, *rows;
  // Of one on a plane of its own, which `m` can't say: the form's space in the sheet's own (Impl::room_in).
  std::optional<std::array<Vec3d, 4>> room = {};
};
/// Whether `sheet` stands on a plane of its own for `user`, both in layers of the world and not in one: then the way the two face counts.
bool on_its_own(const SceneEvaluator::Impl& e, std::uint32_t user, const PaintPrep::Sheet& sheet) {
  const S::Composition& comp = *e.pkg->composition();
  return sheet.apart && e.nodes[user].card == e.nodes[sheet.node].card && layer_holding(comp, user) >= 0 && layer_holding(comp, sheet.node) >= 0;
}

std::optional<SheetSpace> sheet_space(const SceneEvaluator::Impl& e, const PaintPrep& use, const PaintPrep::Sheet& on,
                                      std::uint32_t user, const StepScene& scene) {
  const auto& marks = scene.node(on.node).geometry.path;
  if (!marks) return std::nullopt;
  const double* const p = marks->points.data();
  if (on_its_own(e, user, on)) {
    const auto room = e.room_in(user, on.node, scene);
    if (!room) return std::nullopt;
    const auto& a = use.place;
    const double high = std::sqrt(std::fabs(a[0] * a[3] - a[1] * a[2]));
    const auto& [x, y, z, zero] = *room;
    std::array<Vec3d, 4> form;
    for (std::size_t k = 0; k < 3; ++k) form[0][k] = a[0] * x[k] + a[1] * y[k], form[1][k] = a[2] * x[k] + a[3] * y[k], form[2][k] = high * z[k], form[3][k] = a[4] * x[k] + a[5] * y[k] + zero[k];
    const Vec3d n{form[0][1] * form[1][2] - form[0][2] * form[1][1], form[0][2] * form[1][0] - form[0][0] * form[1][2], form[0][0] * form[1][1] - form[0][1] * form[1][0]};
    const double scale = 1 / std::sqrt(std::hypot(n[0], n[1], n[2]));
    if (!(scale > 0) || !std::isfinite(scale)) return std::nullopt;
    return SheetSpace{{}, 0, scale, p + 4 * std::size_t(on.from), p + 4 * std::size_t(on.to), form};
  }
  const auto in = e.caster_in(on.node, user, under_of(e, user, on.node, on.common, on.apart), scene);
  const auto& a = use.place;
  const double det = a[0] * a[3] - a[1] * a[2];
  auto m = in.place;
  for (std::size_t j = 0; j < 6; j += 2) {
    const double x = m[j] - (j == 4 ? a[4] : 0), y = m[j + 1] - (j == 4 ? a[5] : 0);
    m[j] = (a[3] * x - a[2] * y) / det, m[j + 1] = (a[0] * y - a[1] * x) / det;
  }
  const double scale = std::sqrt(std::fabs(m[0] * m[3] - m[1] * m[2]));
  if (!(scale > 0) || !std::isfinite(scale)) return std::nullopt;
  return SheetSpace{m, in.height / std::sqrt(std::fabs(det)), scale, p + 4 * std::size_t(on.from), p + 4 * std::size_t(on.to)};
}

struct Standing {
  double scale = 1;
  std::array<double, 3> offset{};
  void bring(std::array<double, 3>& p) const {
    for (std::size_t i = 0; i < 3; ++i) p[i] = (p[i] - offset[i]) / scale;
  }
};
using SheetMarks = std::array<double, 20>;

// Take each row back through the map from the form to the sheet, then its drawing forward into the form's
// drawing. The denominator is a length ratio (sheet / drawing), not just a homogeneous coordinate.
std::optional<SheetMarks> in_room(const SheetSpace& s, const Standing& body) {
  const auto& m = s.m;
  const double det = m[0] * m[3] - m[1] * m[2];
  SheetMarks a;
  if (s.room)
    for (std::size_t j = 0; j < 16; j += 4) {
      // What it is drawn at stays in the sheet's own lengths, of which one is `scale` here.
      const double* row = j ? s.rows + j - 4 : s.plane;
      const double by = j ? s.scale : 1;
      std::array<double, 4> now;
      for (std::size_t i = 0; i < 4; ++i) now[i] = by * (row[0] * (*s.room)[i][0] + row[1] * (*s.room)[i][1] + row[2] * (*s.room)[i][2] + (i == 3 ? row[3] : 0));
      for (std::size_t i = 0; i < 3; ++i) a[j + i] = now[i], now[3] += now[i] * body.offset[i];
      a[j + 3] = now[3] / body.scale;
    }
  else for (std::size_t j = 0; j < 16; j += 4) {
    const double* row = j ? s.rows + j - 4 : s.plane;
    const double x = (m[3] * row[0] - m[1] * row[1]) / det, y = (m[0] * row[1] - m[2] * row[0]) / det, z = row[2] / s.scale;
    a[j] = x, a[j + 1] = y, a[j + 2] = z;
    const auto& b = body.offset;
    a[j + 3] = (row[3] + (b[0] - m[4]) * x + (b[1] - m[5]) * y + (b[2] - s.height) * z) / body.scale;
  }
  const double length = std::hypot(a[0], a[1], a[2]);
  if (!(length > 0)) return std::nullopt;
  for (std::size_t j = 0; j < 4; ++j) {
    a[j] /= length;
    if (s.room) continue;
    const double x = a[j + 4], y = a[j + 8];
    for (std::size_t i = 0; i < 2; ++i) a[j + 4 + 4 * i] = m[i] * x + m[2 + i] * y + m[4 + i] * a[j + 12];
  }
  a[16] = unit_value(s.rows[12]), a[17] = std::max(s.rows[13], 0.) * s.scale / body.scale;
  a[18] = std::max(s.rows[14], 0.), a[19] = unit_value(s.rows[15]);
  for (double x : a)
    if (!std::isfinite(x)) return std::nullopt;
  return a;
}

// Intersect the two planes m0 - q.x m2 and m1 - q.y m2 with the sheet. A mark behind
// its projecting eye isn't there, and one shared at a joint is lifted just once.
void stand_up(EvaluatedPaint::FormCaster& out, const SheetMarks& a, double size, double raise) {
  auto marks = std::make_shared<EvaluatedPath>(*out.marks);
  for (std::size_t j = 0; j < marks->points.size(); j += 4) {
    double* p = marks->points.data() + j;
    if (p[3] < 0) continue;
    const auto q = moved(out.place, {p[0], p[1]});
    std::array<double, 4> u, v;
    for (std::size_t k = 0; k < 4; ++k) u[k] = a[4 + k] - q[0] * a[12 + k], v[k] = a[8 + k] - q[1] * a[12 + k];
    const auto cross = [](const auto& x, const auto& y) {
      return std::array{x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]};
    };
    const auto uv = cross(u, v), vn = cross(v, a), nu = cross(a, u);
    const double det = a[0] * uv[0] + a[1] * uv[1] + a[2] * uv[2];
    if (det == 0) { p[3] = -1; continue; }
    std::array<double, 3> h;
    double d = a[15];
    for (std::size_t k = 0; k < 3; ++k) {
      h[k] = -(a[3] * uv[k] + u[3] * vn[k] + v[3] * nu[k]) / det;
      d += a[12 + k] * h[k];
    }
    if (!(d > 0)) { p[3] = -1; continue; }
    const double z = size * d * p[2] + raise;
    for (std::size_t k = 0; k < 3; ++k) p[k] = h[k] + z * a[k];
    p[3] *= size * d;
    for (std::size_t k = 0; k < 4; ++k)
      if (!std::isfinite(p[k])) p[3] = -1;
  }
  out.marks = std::move(marks), out.rise = 0, out.place = {1, 0, 0, 1, 0, 0};
}

/// What `c` takes the lamps from `user` with as it stands (package.fbs FormCaster), or nothing: `drawn` is that node as the frame has it.
std::optional<EvaluatedPaint::FormCaster> caster_of(const SceneEvaluator::Impl& e, const NodePrep::PaintPrep& use, const NodePrep::PaintPrep::CasterPrep& c, std::uint32_t user,
                                                    const EvaluatedNode& drawn, const StepScene& scene, const StepScene& frame, const Standing& body) {
  EvaluatedPaint::FormCaster out;
  // One that lies beside another shows as it stands in the frame, as a picture's source does.
  const auto shows = alone_of(e, c.node, user, c.common, c.placed, c.placed ? frame : scene);
  const NodePrep& p = e.nodes[c.node];
  if (!shows || !(shows->alpha > 0) || !p.chosen(scene.node(c.node))) return std::nullopt;
  out.alpha = shows->alpha;
  if (c.filled) out.alpha *= std::clamp(scene.node(c.node)[S::PropertyId::FillOpacity][0], 0., 1.);
  if (!(out.alpha > 0)) return std::nullopt;
  std::uint32_t form = c.form;
  std::array<double, 6> own{1, 0, 0, 1, 0, 0};
  if (c.picture) {
    const EvaluatedNode& def = scene.node(c.picture->node);
    EvaluatedPaint by;
    by.kind = EvaluatedPaint::Kind::Soft, by.source = c.node, by.shades = c.picture->node, by.tinted = c.picture->tinted, by.interpolation = c.picture->interpolation;
    for (std::size_t k = 0; k < 2; ++k) by.sigma[k] = std::max(def[S::PropertyId::BlurSigma][k], 0.);
    if (c.stands) {
      by.place = own_then_place(*c.picture, def);
      out.shadow = c.shadow;
      for (const auto& level : c.softer) {
        const auto& n = scene.node(level->node);
        auto more = std::make_shared<EvaluatedPaint>(by);
        more->shades = level->node, more->interpolation = level->interpolation, more->place = own_then_place(*level, n);
        for (std::size_t k = 0; k < 2; ++k) more->sigma[k] = std::max(n[S::PropertyId::BlurSigma][k], 0.);
        if (std::isfinite(more->sigma[0]) && std::isfinite(more->sigma[1])) out.softer.push_back(std::move(more));
      }
    } else own = own_then_place(*c.picture, def);
    if (!std::isfinite(by.sigma[0]) || !std::isfinite(by.sigma[1])) return std::nullopt;
    out.picture = std::make_shared<const EvaluatedPaint>(std::move(by)), out.lies = c.lies, out.inverse = c.inverse, out.lamp = c.lamp, out.over_all = c.lamp != kNone && !c.lies && c.height > 0;
  } else if (c.pieces) {
    out.pieces = c.pieces;
  } else {
    const auto& fill = p.drawn(scene.node(c.node)).fill_paint;
    if (!fill || fill->form == 0xFFFFFFFFu || fill->form == use.form) return std::nullopt;
    form = fill->form, own = fill->place, out.pieces = fill->lit.pieces;
  }
  if (!c.picture) {
    out.marks = scene.node(form).geometry.path;
    if (!out.marks) return std::nullopt;
  }
  const bool apart = c.stands && on_its_own(e, user, *c.stands);
  if (apart && lie_apart(*e.pkg->composition(), c.node, c.stands->node)) return std::nullopt;
  const auto in = apart ? SceneEvaluator::Impl::CasterIn{} : e.caster_in(c.node, user, under_of(e, user, c.node, c.common, c.apart), scene);
  if (apart) {  // drawn in the coordinates that the sheet's own numbers are in
    const std::uint32_t space = layout_space(*e.pkg->composition(), c.node);
    const auto its = affine2(e.relative(scene, c.node, space, {})), on = affine2(e.relative(scene, c.stands->node, space, {}));
    const double area = on[0] * on[3] - on[1] * on[2];
    if (!(area != 0)) return std::nullopt;
    std::array<double, 6> on_its;
    for (std::size_t k = 0; k < 6; k += 2) {
      const double x = its[k] - (k == 4 ? on[4] : 0), y = its[k + 1] - (k == 4 ? on[5] : 0);
      on_its[k] = (on[3] * x - on[2] * y) / area, on_its[k + 1] = (on[0] * y - on[1] * x) / area;
    }
    for (std::size_t k = 0; k < 6; k += 2)
      for (std::size_t r = 0; r < 2; ++r) out.place[k + r] = on_its[r] * own[k] + on_its[2 + r] * own[k + 1] + (k == 4 ? on_its[4 + r] : 0);
  }
  // Its form's space to its own, to the user's, and back through the paint's place to that of the form it shades.
  const auto &to = use.place, &m = in.place;
  const double det = to[0] * to[3] - to[1] * to[2], shrink = 1 / std::sqrt(std::fabs(det));
  for (std::size_t k = 0; k < 6 && !apart; k += 2) {
    double x = m[0] * own[k] + m[2] * own[k + 1], y = m[1] * own[k] + m[3] * own[k + 1];
    if (k == 4) x += m[4] - to[4], y += m[5] - to[5];
    out.place[k] = (to[3] * x - to[2] * y) / det, out.place[k + 1] = (to[0] * y - to[1] * x) / det;
  }
  out.rise = in.height * shrink + c.raise;
  double area = std::fabs(out.place[0] * out.place[3] - out.place[1] * out.place[2]);
  if (c.stands && c.picture) {
    const auto& m = out.picture->place;
    if (m[0] * m[3] == m[1] * m[2]) area = 0;
  }
  if (area == 0 && c.inverse) {  // an opening that is shut
    EvaluatedPaint none = *out.picture;
    none.source = kNone;
    none.place = {1, 0, 0, 1, 0, 0};
    out.softer.clear();
    out.picture = std::make_shared<const EvaluatedPaint>(std::move(none)), out.place = {1, 0, 0, 1, 0, 0}, area = 1;
  }
  if (!(area > 0) || !std::isfinite(area) || !std::isfinite(out.rise)) return std::nullopt;
  for (const double v : out.place)
    if (!std::isfinite(v)) return std::nullopt;
  if (c.stands) {
    const auto space = sheet_space(e, use, *c.stands, user, scene);
    if (!space) return std::nullopt;
    const auto a = in_room(*space, body);
    if (!a || !((*a)[16] > 0)) return std::nullopt;
    if (c.picture) {
      out.stands = std::make_shared<const SheetMarks>(*a);
      out.rise = 0;
    } else {
      stand_up(out, *a, std::sqrt(area), c.raise);
      out.alpha *= (*a)[16];
      if (!(out.alpha > 0)) return std::nullopt;
      if (!c.pieces) {  // borrowed from a fill, whose height profile does not flatten a limb in a sheet
        auto round = std::make_shared<std::vector<EvaluatedPaint::FormPiece>>(*out.pieces);
        for (auto& q : *round) q.flat = 1;
        out.pieces = std::move(round);
      }
    }
    return out;
  }
  if (use.stands && !c.lies) {
    for (std::size_t j = 0; j < 6; ++j) out.place[j] = (out.place[j] - (j < 4 ? 0 : body.offset[j - 4])) / body.scale;
    out.rise = (out.rise - body.offset[2]) / body.scale;
  }
  if (c.picture) {
    const double size = in.unit * shrink / (c.lies ? 1 : body.scale);  // by what the node stands in, however large it is itself
    out.rise += c.height * size, out.far = c.far * size;
    return std::isfinite(out.rise) && std::isfinite(out.far) ? std::optional(std::move(out)) : std::nullopt;
  }
  const auto& marks = out.marks->points;
  bool any = false;
  for (const EvaluatedPaint::FormPiece& q : *out.pieces) {
    if (q.shape != S::FormShape::Capsule || !q.there(marks)) continue;
    any = true;
    for (const std::uint32_t at : {q.from, q.to})
      for (std::size_t k = 0; k < 4; ++k)
        if (!std::isfinite(marks[4 * std::size_t(at) + k])) return std::nullopt;
  }
  if (!any || (use.lit.pieces->front().shape != S::FormShape::Plane && !comes_near(use, out, drawn.paint_box))) return std::nullopt;
  if (c.lies) {
    const EvaluatedNode& at = scene.node(use.ground->form);
    if (!at.geometry.path) return std::nullopt;
    const S::RestPlaces* net = use.rest == 0xFFFFFFFFu ? nullptr : e.nodes[use.rest].net;
    const auto corners = net ? scene.node(use.rest).geometry.path : nullptr;
    if (net && !corners) return std::nullopt;
    OnNet& on = on_net(net, corners);
    OnNet::Lifted one{out.marks, at.geometry.path, form, use.ground->form, out.place, use.place, nullptr};
    if (const auto known = std::find(on.lifted.rbegin(), on.lifted.rend(), one); known != on.lifted.rend()) {  // the shapes of a coat come one after another
      out.marks = known->marks;
      return out;
    }
    auto lifted = std::make_shared<EvaluatedPath>(*out.marks);
    lift(*out.pieces, lifted->points, std::sqrt(area), [&](double x, double y) {
      const std::array<double, 2> here = moved(out.place, {x, y});
      return use.ground->height(at.geometry.path->points, here, on.rest ? (*on.rest)(moved(use.place, here)) : std::optional(here));
    });
    one.marks = out.marks = std::move(lifted);
    if (on.lifted.size() >= 64) on.lifted.erase(on.lifted.begin(), on.lifted.begin() + 32);
    on.lifted.push_back(std::move(one));
  }
  return out;
}

/// The light of a form as `user` paints with it (package.fbs FormPaint).
/// `drawn`: that node as the `frame` has it, in whose box what lies under the lights may lie.
EvaluatedPaint lit_form(const SceneEvaluator::Impl& e, const NodePrep::PaintPrep& use, std::uint32_t user, const EvaluatedNode& drawn, const StepScene& scene,
                        const StepScene& frame) {
  using P = S::PropertyId;
  EvaluatedPaint g;
  const EvaluatedNode& def = scene.node(use.node);
  const auto& c = def[P::FillColor];
  g.kind = EvaluatedPaint::Kind::Solid;  // until every number is there
  g.color = {unit_value(c[0]), unit_value(c[1]), unit_value(c[2]), unit_value(def[P::Opacity][0])};
  g.place = use.place;
  const double own = use.place[0] * use.place[3] - use.place[1] * use.place[2];
  if (own == 0) return g;
  EvaluatedPaint::Form f = use.lit;
  if (use.base) f.base = std::make_shared<const EvaluatedPaint>(use.base->shader ? shaded(*use.base, drawn) : gradient_of(e, *use.base, drawn, scene)), f.base_at_rest = use.base->rest != 0xFFFFFFFFu;
  const auto lights = [](const auto& v) { return std::array{light_of(unit_value(v[0])), light_of(unit_value(v[1])), light_of(unit_value(v[2]))}; };
  f.shade = lights(def[P::Shade]);
  const EvaluatedNode& form = scene.node(use.form);
  f.marks = form.geometry.path;
  f.melt = std::max(form[P::FormMelt][0], 0.0);
  bool finite = f.marks && std::isfinite(form[P::FormMelt][0]);
  const auto mark = [&](std::uint32_t m, std::size_t from, std::size_t to) {
    for (std::size_t k = from; k < to; ++k) finite = finite && std::isfinite(f.marks->points[4 * std::size_t(m) + k]);
  };
  for (const EvaluatedPaint::FormPiece& q : *f.pieces) {
    if (!f.marks || !q.there(f.marks->points)) continue;
    const bool picture = q.shape == S::FormShape::Picture;
    mark(q.from, picture ? 2 : 0, picture ? 3 : 4);
    if (q.shape == S::FormShape::Capsule || q.shape == S::FormShape::Plane) mark(q.to, 0, 4);
  }
  Standing body;
  if (use.stands) {
    if (const auto space = sheet_space(e, use, *use.stands, user, scene)) {
      const auto& s = *space;
      const auto eye = moved(s.m, {s.rows[0], s.rows[1]});
      const double r = s.plane[3], k = s.rows[2];
      body.scale = 1 + r * k;
      body.offset = {-r * k * eye[0], -r * k * eye[1], s.height - r * s.scale};
      finite = finite && body.scale > 0 && std::isfinite(body.scale);
    } else finite = false;
  }
  for (const auto& prep : use.lights) {
    EvaluatedPaint::FormLight l = prep.light;
    const EvaluatedNode &light = scene.node(prep.node), &lamp = scene.node(prep.lamp);
    l.stops = stops_now(prep.stops, scene);
    l.at = light[P::LightAt][0], l.softness = std::max(light[P::LightSoftness][0], 0.0);
    l.gain = light[P::LightGain][0] * lamp[P::LightGain][0], l.reach = std::max(lamp[P::LampReach][0], 0.0);
    l.shadowed = unit_value(light[P::LightShadowed][0]), l.node = prep.lamp;
    finite = finite && std::isfinite(l.shadowed) && std::isfinite(light[P::LightSoftness][0]) && std::isfinite(lamp[P::LampReach][0]);
    // In the user's space, then in the form's, where a length is `shrink` times as long.
    const auto [at, unit] = e.lamp_in(prep.lamp, l.far, user, under_of(e, user, prep.lamp, prep.common, prep.apart), scene);
    const auto into = [&](double x, double y) { return std::array{(use.place[3] * x - use.place[2] * y) / own, (use.place[0] * y - use.place[1] * x) / own}; };
    const double shrink = 1 / std::sqrt(std::fabs(own));
    if (l.far) {
      const auto to = into(at[0], at[1]);
      l.lamp = {to[0] / shrink, to[1] / shrink, at[2]};
    } else {
      const auto to = into(at[0] - use.place[4], at[1] - use.place[5]);
      l.lamp = {to[0], to[1], at[2] * shrink};
      const bool falls = l.reach > 0;
      l.reach *= unit * shrink;
      if (use.stands) body.bring(l.lamp), l.reach /= body.scale;
      if (falls && l.reach == 0) l.gain = 0;  // a lamp grown from nothing: its light reaches nowhere, not everywhere
    }
    for (const double v : {l.lamp[0], l.lamp[1], l.lamp[2], l.at, l.softness, l.gain, l.reach}) finite = finite && std::isfinite(v);
    if (l.on_base) {
      const auto own = lights(lamp[P::FillColor]);
      for (std::size_t k = 0; k < 3; ++k) l.factor[k] = prep.strength * std::pow(own[k], prep.power);
    }
    f.lights.push_back(std::move(l));
  }
  const bool shaded = std::ranges::any_of(f.lights, [](const auto& l) { return l.shadowed > 0; });
  for (const auto& c : use.casters)  // one that takes a lamp alone takes it whatever the light has of a shadow
    if (c.lamp == kNone ? shaded : std::ranges::any_of(f.lights, [&](const auto& l) { return l.node == c.lamp; }))
      if (auto now = caster_of(e, use, c, user, drawn, scene, frame, body)) f.casters.push_back(std::move(*now));
  if (f.casters.empty()) {
    for (EvaluatedPaint::FormLight& l : f.lights) l.shadowed = 0;
    f.shadow_reach = f.shadow_softness = f.shadow_lift = f.shadow_spread = 0;
  }
  const bool any = std::any_of(f.lights.begin(), f.lights.end(), [](const auto& l) { return l.on_base; });
  if (f.wide != kNone) {
    f.wide_gain = unit_value(def[P::LightGain][0]);
    finite = finite && std::isfinite(f.wide_gain);
    f.standing = {body.offset[0], body.offset[1], body.offset[2], body.scale};
  }
  // A giver needs its surface too, even when it does not take the
  // room's light: without a lamp the shade is not emitted light.
  if (!f.base && (f.wide != kNone || e.nodes[user].gives_light || (any && g.color[3] != 1))) {
    f.base = std::make_shared<const EvaluatedPaint>(EvaluatedPaint{.kind = EvaluatedPaint::Kind::Solid, .color = {g.color[0], g.color[1], g.color[2], 1}});
  } else if (!f.base && (any || f.shade != std::array<double, 3>{1, 1, 1} || f.shade_sheen != 0)) {  // one colour: all of them now
    const auto b = lights(g.color);
    const double y = std::min(20 * (.2126 * b[0] + .7152 * b[1] + .0722 * b[2]), 1.0), s = y * y;
    const auto of = [&](double* to, const std::array<double, 3>& factor, double sheen) {
      for (std::size_t k = 0; k < 3; ++k) to[k] = code_of(std::min(factor[k] * (b[k] + sheen * s), 1.0));
    };
    of(g.color.data(), f.shade, f.shade_sheen);
    for (EvaluatedPaint::FormLight& l : f.lights) {
      if (!l.on_base) continue;
      for (EvaluatedPaint::Stop& stop : l.stops) of(stop.color.data(), l.factor, l.sheen);
      l.on_base = false;
    }
  }
  if (!finite) {
    if (!f.base) return g;
    f.marks = std::make_shared<const EvaluatedPath>(), f.pieces = std::make_shared<const std::vector<EvaluatedPaint::FormPiece>>();
    f.melt = 0, f.lights.clear(), f.casters.clear(), f.wide = kNone;
    f.shadow_reach = f.shadow_softness = f.shadow_lift = f.shadow_spread = 0;
  }
  g.kind = EvaluatedPaint::Kind::Form;
  g.form = std::make_shared<const EvaluatedPaint::Form>(std::move(f));
  return g;
}

/// A box whose side of nothing, a level line's, is as long as the other, about the line.
std::array<double, 4> with_sides(std::array<double, 4> b) {
  const double w = b[2] - b[0], h = b[3] - b[1];
  if (w >= 0 && w < 1e-9 * h) b[0] -= (h - w) / 2, b[2] = b[0] + h;
  if (h >= 0 && h < 1e-9 * w) b[1] -= (w - h) / 2, b[3] = b[1] + w;
  return b;
}

/// A shader of the package as `user` paints with it: its values are NodePaints::shader.
EvaluatedPaint shaded(const NodePrep::PaintPrep& use, const EvaluatedNode& user) {
  EvaluatedPaint g;
  g.source = use.node;
  g.place = use.place;
  g.box = with_sides(user.paint_box);
  if (g.box[2] - g.box[0] > 0 && g.box[3] - g.box[1] > 0 && g.place[0] * g.place[3] - g.place[1] * g.place[2] != 0) g.kind = EvaluatedPaint::Kind::Shader;
  return g;
}

EvaluatedPaint gradient_of(const SceneEvaluator::Impl& e, const NodePrep::PaintPrep& use, const EvaluatedNode& user, const StepScene& scene) {
  using K = EvaluatedPaint::Kind;
  EvaluatedPaint g;
  if (use.stops.empty() && !use.image) return g;
  g.place = use.image ? own_then_place(use, scene.node(use.node)) : use.place;
  if (use.box) {
    const auto b = use.image || use.field ? user.paint_box : with_sides(user.paint_box);
    const double w = b[2] - b[0], h = b[3] - b[1];
    if (!(w > 0 && h > 0)) return g;
    for (std::size_t k = 0; k < 6; k += 2) g.place[k] *= w, g.place[k + 1] *= h;
    g.place[4] += b[0], g.place[5] += b[1];
  }
  if (g.place[0] * g.place[3] - g.place[1] * g.place[2] == 0) return g;  // it has no inverse: no colour is anywhere
  if (use.image) {
    g.kind = K::Image;
    g.image = use.data;
    if (use.footage != 0xFFFFFFFFu) g.footage = use.footage, g.image = footage_picture(e.nodes, use.footage, scene.node(use.footage));
    g.size = use.size;
    g.tinted = use.tinted;
    g.pixelated = use.pixelated;
    g.wrap_u = use.wrap_u, g.wrap_v = use.wrap_v;
    return g;
  }
  g.stops = stops_now(use.stops, scene);
  const EvaluatedNode& def = scene.node(use.node);
  if (use.field) {
    g.interpolation = use.interpolation;
    g.premultiplied = use.premultiplied;
    g.field = use.light;
    EvaluatedPaint::Field& f = g.field;
    f.offset = def[S::PropertyId::FieldOffset][0], f.softness = def[S::PropertyId::FieldSoftness][0];
    bool finite = std::isfinite(f.offset) && std::isfinite(f.softness);
    for (std::size_t k = 0; k < use.sets.size(); ++k) {
      f.sets[k].weight = scene.node(use.sets[k])[S::PropertyId::FieldWeight][0];
      finite = finite && std::isfinite(f.sets[k].weight);
    }
    std::erase_if(f.sets, [](const EvaluatedPaint::FieldSet& s) { return s.weight == 0; });
    if (finite) g.kind = K::Field;
    return g;
  }
  const auto &from = def[S::PropertyId::GradientFrom], &to = def[S::PropertyId::GradientTo];
  g.from = {from[0], from[1], use.radial ? std::max(from[2], 0.0) : 0};
  g.to = {to[0], to[1], use.radial ? std::max(to[2], 0.0) : 0};
  g.spread = use.spread;
  g.interpolation = use.interpolation;
  g.premultiplied = use.premultiplied;
  g.grain = use.grain;
  if (const double s = def[S::PropertyId::Grain][0]; !std::isfinite(s)) return g;
  else g.grain.strength = use.grain.image.is_zero() ? 0 : std::clamp(s, 0.0, 1.0);
  // One colour at every point: SVG 2's three cases, and stops that agree, except where circles beside one another
  // leave points that none of them reaches. Two circles that are one, with a radius, reach no point: nothing is painted.
  const bool plain = g.stops.size() == 1 || (use.radial ? g.to[2] == 0 : g.from == g.to);
  if (!plain && use.radial && g.from == g.to) {
    g.stops.clear();
    return g;
  }
  const bool nested = std::hypot(g.to[0] - g.from[0], g.to[1] - g.from[1]) <= std::fabs(g.to[2] - g.from[2]);
  const bool agree = std::all_of(g.stops.begin(), g.stops.end(),
                                 [&](const EvaluatedPaint::Stop& s) { return s.color == g.stops[0].color; });
  if (plain || (agree && (!use.radial || nested))) {
    g.kind = K::Solid;
    g.color = g.stops.back().color;
    g.stops.clear();
  } else {
    g.kind = use.radial ? K::Radial : K::Linear;
  }
  return g;
}

/// A path's edge as it stands, absent where it is as any path's; `finite` false for one with a number that is not.
std::shared_ptr<const EvaluatedEdge> edge_now(const EdgePrep& prep, bool& finite, const StepScene& scene) {
  using P = S::PropertyId;
  auto e = std::make_shared<EvaluatedEdge>(prep.edge);
  const EvaluatedNode& own = scene.node(prep.node);
  const auto taken = [&](double v) { return finite = finite && std::isfinite(v), std::max(v, 0.0); };
  e->softness = taken(own[P::EdgeSoftness][0]);
  if (!e->grain.image.is_zero()) e->grain.strength = std::min(taken(own[P::Grain][0]), 1.0);
  for (const std::uint32_t at : prep.places) {
    const EvaluatedNode& n = scene.node(at);
    const auto& t = n[P::Translation];
    finite = finite && std::isfinite(t[0]) && std::isfinite(t[1]);
    e->places.push_back({{t[0], t[1]}, taken(n[P::EdgeSoftness][0])});
  }
  e->stops = stops_now(prep.stops, scene);
  if (!finite || (!(e->widest() > 0) && e->stops.empty())) return nullptr;
  return e;
}

/// `take` on the scene that node `i`'s uses see which have these two (PaintPrep::seen_from): `scene`, or a view of it with the
/// steps run that `each(values, points, place)` tells (each_taken).
template <class Each, class Take>
auto taken_at(const SceneEvaluator::Impl& e, const StepScene& scene, std::uint32_t seen_from, bool further_in, Each&& each, Take&& take) {
  EvaluatedScene& state = scene.state;
  const std::uint32_t c = scene.reader == state.domain ? kHere : e.taken_from(scene, seen_from, further_in);
  if (c == kHere) return take(scene);
  std::vector<std::uint32_t> steps;
  const auto wants = [&](std::uint32_t node, EvalStep::Kind kind, S::PropertyId id = {}) {
    steps.push_back(e.clip_graph->steps().position[step_index(node, kind, id)]);
  };
  const auto values = [&](std::uint32_t node, std::span<const S::PropertyId> ids) {
    for (const S::PropertyId id : ids) wants(node, EvalStep::Kind::Property, id);
  };
  each(
      values, [&](std::uint32_t node) { wants(node, EvalStep::Kind::Geometry); },
      [&](std::uint32_t node) { values(node, kTransformProps), wants(node, EvalStep::Kind::Property, S::PropertyId::Choice); });
  return take(StepScene(state.views->scene(c, e.domain(state, scene.reader), steps)));
}

/// EvaluatedNode::along of a Copies, a Lines or a Cloud.
std::shared_ptr<const std::vector<double>> tables_stand(const SceneEvaluator::Impl& e, const NodePrep::RowsUse& use, const StepScene& scene) {
  constexpr S::PropertyId stands[] = {S::PropertyId::SampleTime};
  return taken_at(
      e, scene, use.seen_from, use.further_in,
      [&](auto&& values, auto&&, auto&&) {
        for (const std::uint32_t t : use.tables) values(t, stands);
      },
      [&](const StepScene& at) {
        const std::vector<std::uint32_t>& all = e.rows->nodes();
        auto out = std::make_shared<std::vector<double>>(all.size(), 0.0);
        for (const std::uint32_t t : use.tables)
          (*out)[std::size_t(std::ranges::lower_bound(all, t) - all.begin())] = at.node(t)[S::PropertyId::SampleTime][0];
        return std::shared_ptr<const std::vector<double>>(std::move(out));
      });
}

std::shared_ptr<const NodePaints> node_paints(const SceneEvaluator::Impl& e, std::uint32_t i, const EvaluatedNode& n,
                                              const StepScene& scene) {
  auto out = std::make_shared<NodePaints>();
  // What a paint takes is as it stands at its user's time (own_time.h): this scene's, or that of a view of it.
  const auto from = [&](const PaintPrep& use, const StepScene& taken) {
    EvaluatedPaint g = use.shader                ? shaded(use, n)
                       : use.soft                ? picture_of(e, use, i, scene, taken)
                       : use.form != 0xFFFFFFFFu ? lit_form(e, use, i, n, taken, scene)
                                                 : gradient_of(e, use, n, taken);
    if (use.rest != 0xFFFFFFFFu && g.kind != EvaluatedPaint::Kind::None && g.kind != EvaluatedPaint::Kind::Solid)  // one colour lies alike everywhere
      g.net = e.nodes[use.rest].net, g.corners = taken.node(use.rest).geometry.path;
    return g;
  };
  const auto of = [&](const PaintPrep& use) {
    return taken_at(
        e, scene, use.seen_from, use.further_in, [&](auto&&... each) { each_taken(e.nodes, i, use, each...); },
        [&](const StepScene& at) { return from(use, at); });
  };
  const SourcePrep& drawing = e.nodes[i].drawn(n);
  if (const auto& use = drawing.fill_paint) out->fill = of(*use);
  if (const auto& use = drawing.stroke_paint) out->stroke = of(*use);
  if (const auto& edge = e.nodes[i].edge) {
    bool finite = true;
    out->edge = taken_at(
        e, scene, edge->seen_from, edge->further_in,
        [&](auto&& values, auto&& points, auto&&) { each_edge_taken(e.nodes[i], values, points); },
        [&](const StepScene& at) {
          auto now = edge_now(*edge, finite, at);
          if (now && now->grain.strength > 0 && drawing.grain_rest != 0xFFFFFFFFu) {
            auto lies = std::make_shared<EvaluatedEdge>(*now);
            lies->net = e.nodes[drawing.grain_rest].net, lies->corners = at.node(drawing.grain_rest).geometry.path;
            now = std::move(lies);
          }
          return now;
        });
    if (!finite) out->fill = EvaluatedPaint{};
  }
  for (const NodePrep::MapPrep& m : e.nodes[i].maps) out->maps.push_back(of(*m.paint));
  if (const auto& given = e.nodes[i].shader_values; !given.empty())
    out->shader = taken_at(
        e, scene, e.nodes[i].shader_from, e.nodes[i].shader_further_in,
        [&](auto&& values, auto&&, auto&&) {
          for (const std::uint32_t v : given) values(v, kShaderProps);
        },
        [&](const StepScene& at) {
          std::vector<std::array<double, 4>> now;
          for (const std::uint32_t v : given) now.push_back(at.node(v)[given_by(e.nodes[v].kind)]);
          return now;
        });
  return out;
}

}  // namespace

void SceneEvaluator::Impl::run_step(const StepScene& scene, std::size_t s, std::int64_t t,
                                    const Activation& activation, FormulaTable* formulas) const {
  if (domains.empty() || domain_of[order[s].node] == scene.state.domain) return run_step_at(scene, s, t, activation, formulas);
  // A node with time of its own, or below one: its step at that time.
  const DomainState& at = domain(scene.state, domain_of[order[s].node]);
  run_step_at(scene.seen_from(domain_of[order[s].node]), s, at.time, activation_of(at), formulas);
}

void SceneEvaluator::Impl::run_step_at(const StepScene& scene, std::size_t s, std::int64_t t,
                                       const Activation& activation, FormulaTable* formulas) const {
  const EvalStep& step = order[s];
  const std::size_t i = step.node;
  const NodePrep& p = nodes[i];
  // A tracked property takes the reads of its values in force (track_value), a
  // warp's when it applies (run_geometry); every other step all it waits for.
  if (!step.reads.empty() && !(step.kind == EvalStep::Kind::Property && p.track[std::size_t(step.property)] >= 0))
    take_reads(step, scene, activation);
  EvaluatedNode& n = scene.write(std::uint32_t(i));
  switch (step.kind) {
    case EvalStep::Kind::Property: {
      const std::size_t k = std::size_t(step.property);
      if (step.property == S::PropertyId::Geometry) break;  // no value: run_geometry applies its warps
      if (p.track[k] >= 0)
        track_value(*this, tracks[std::size_t(p.track[k])], t, scene, activation, n.properties[k]);
      else if (!formulas || !formulas->property(std::uint32_t(s), t, n.properties[k]))
        base_value(std::uint32_t(i), step.property, t, scene, n.properties[k]);
      // A rotation is a unit quaternion whatever its source (an expression, a
      // spring, an additive clip, an authored value off unit length).
      if (is_turn(step.property)) n.properties[k] = unit_quaternion(n.properties[k]);
      break;
    }
    case EvalStep::Kind::Transform: {
      const EvaluatedNode* parent = p.parent >= 0 ? &scene.node(std::uint32_t(p.parent)) : nullptr;
      n.local = local_of(n, std::uint32_t(i), t, activation);
      n.world = below(parent ? &parent->world : nullptr, n.local);
      // An unplaced node's geometry step may have run first (reads.h), and a later shutter
      // step's copy holds the first step's geometry, which its geometry step need not run
      // again for a move alone (static_path.cpp): its bounds follow. Where the geometry step
      // runs after this one, it writes the same bounds again.
      if (p.unplaced || !n.local_bounds.empty()) n.bounds = world_bounds(n.local_bounds, n.world);
      break;
    }
    case EvalStep::Kind::Paint: {
      const EvaluatedNode* parent = p.parent >= 0 ? &scene.node(std::uint32_t(p.parent)) : nullptr;
      n.visible = (!parent || parent->visible) && !p.stood_for && n[S::PropertyId::Visible][0] != 0.0;
      if (p.ordered && n.visible)
        n.visible = place_shows(nodes, *p.ordered, [&](std::uint32_t k) -> const EvaluatedNode& { return scene.node(k); });
      // A mask takes no opacity from above its group; a clip shows nowhere (package.fbs Part).
      n.opacity = p.part == S::Part::Clip                      ? 0.0
                  : parent && takes_room(p.part)         ? parent->opacity * n[S::PropertyId::Opacity][0]
                                                               : n[S::PropertyId::Opacity][0];
      n.within = parent && takes_room(p.part) && !nodes[std::size_t(p.parent)].fades
                     ? parent->within * n[S::PropertyId::Opacity][0]
                 : p.part == S::Part::Clip ? 0.0
                                           : n[S::PropertyId::Opacity][0];
      n.brightness = light_value(n[S::PropertyId::Brightness][0]) * (parent && takes_room(p.part) ? parent->brightness : 1.0);
      if (p.ordered && p.ordered->at(n[S::PropertyId::Order][0]))
        n.within = within_place(nodes, *p.ordered, [&](std::uint32_t k) -> const EvaluatedNode& { return scene.node(k); });
      n.stroke_scale =
          parent ? parent->stroke_scale * n[S::PropertyId::StrokeScale][0] : n[S::PropertyId::StrokeScale][0];
      break;
    }
    case EvalStep::Kind::Geometry: {
      Bounds box;
      const std::shared_ptr<EvaluatedPath>* points = formulas ? formulas->path(std::uint32_t(s), t, box) : nullptr;
      run_geometry(scene, n, std::uint32_t(i), t, activation, true, points, &box);
      if (const NodePrep::RowsUse* rows = nodes[i].uses_rows(); rows && !rows->tables.empty()) n.along = tables_stand(*this, *rows, scene);
      break;
    }
    case EvalStep::Kind::Gradient:
      n.paints = node_paints(*this, std::uint32_t(i), n, scene);
      break;
    case EvalStep::Kind::Content:
      break;
  }
  if (!masked.empty() && masked[i]) {
    // It reaches a Spring or a StepClip without its bake (EvaluatorOptions::defer_missing_bakes):
    // nothing stands in for it, so every value of the node is NaN, and so is every
    // value of a node that reads it (which reaches the spring too).
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    for (auto& v : n.properties) v.fill(nan);
    n.local.fill(nan);
    n.world.fill(nan);
    n.opacity = nan;
    n.within = nan;
    n.brightness = nan;
    n.stroke_scale = nan;
    n.bounds.min.fill(nan);
    n.bounds.max.fill(nan);
    n.local_bounds = n.bounds;
  }
}

std::shared_ptr<const SourcePrep::TimedCuts> SceneEvaluator::Impl::timed_cuts(const SourcePrep& from, std::int64_t t,
                                                                              std::span<const double> values, int exponent) const {
  if (!from.timed_curve) return nullptr;
  SourcePrep::TimedCurve& all = *from.timed_curve;
  const std::int64_t frame = grid.frame_at(t);
  if (frame < 0) return nullptr;
  const std::optional<std::array<std::int64_t, 2>> about = run_about(all, frame);
  if (!about) return nullptr;
  const std::array<std::int64_t, 2>& ends = *about;
  std::shared_ptr<SourcePrep::TimedCuts> s;
  {
    const std::lock_guard lock(all.mutex);
    auto it = std::ranges::find_if(all.kept, [&](const auto& k) { return k.ends == ends && k.exponent == exponent; });
    if (it == all.kept.end()) it = keep_latest(all.kept, runs_kept(), {ends, exponent, 0, std::make_shared<SourcePrep::TimedCuts>()});
    it->used = ++all.uses;
    s = it->cuts;
  }
  // What a choice leaves out may change while the curve stands, and says nothing of it.
  const auto taken_of = [&](std::vector<double>& v) {
    std::vector<char> taken = from.curve_split->line.reads_taken(v);
    for (std::size_t j = 0; j < v.size(); ++j)
      if (!taken[j]) v[j] = 0;
    return taken;
  };
  std::vector<double> own_values;
  std::vector<char> taken;
  if (all.chooses) own_values.assign(values.begin(), values.end()), taken = taken_of(own_values), values = own_values;
  const auto same = [](std::span<const double> a, std::span<const double> b) {
    return std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
  };
  std::call_once(s->made, [&] {
    g_curves_cut.fetch_add(1, std::memory_order_relaxed);
    const Program& instant = from.curve_split->instant;
    // By Composition.reads, and only the curve's own set.
    thread_local std::vector<double> reads;
    thread_local std::vector<Interval> between;
    const std::shared_ptr<const ReadsAhead::Run> run = all.ahead ? run_of(*all.ahead, frame, ends) : nullptr;
    const std::span<const std::uint32_t> own = run ? std::span<const std::uint32_t>(all.ahead->reads) : std::span<const std::uint32_t>{};
    if (!own.empty() && reads.size() <= own.back()) reads.resize(own.back() + 1), between.resize(own.back() + 1);
    std::array<std::vector<char>, 2> takes;
    for (int k = 0; k < 2; ++k) {
      for (std::size_t r = 0; r < own.size(); ++r) reads[own[r]] = run->values[k][r];
      s->ends[k].resize(instant.output_count());
      instant.evaluate(Point{FrameGrid::seconds(ends[k]), {}, reads}, std::span<double>(s->ends[k]));
      if (all.chooses) takes[k] = taken_of(s->ends[k]);
    }
    if (same(s->ends[0], s->ends[1])) return;  // it stands, or comes back to where it was
    for (std::size_t r = 0; r < own.size(); ++r)
      between[own[r]] = Interval::of(std::min(run->values[0][r], run->values[1][r]), std::max(run->values[0][r], run->values[1][r]));
    s->around.resize(instant.output_count());
    instant.evaluate(Box{Interval::of(FrameGrid::seconds(ends[0]), FrameGrid::seconds(ends[1])), {}, between}, std::span<Interval>(s->around));
    if (all.chooses)
      for (std::size_t j = 0; j < s->around.size(); ++j)
        if (!takes[0][j] && !takes[1][j]) s->around[j] = Interval::of(0, 0);
    const S::ParametricCurve& curve = *from.curve_source;
    s->cuts = cut_curve(from.curve_split->line, curve.t_min(), curve.t_max(), s->around, std::ldexp(1.0, exponent - 1), curve_cuts(curve));
  });
  if (!s->cuts || same(values, s->ends[0]) || same(values, s->ends[1])) return nullptr;
  for (std::size_t j = 0; j < values.size(); ++j)
    if ((taken.empty() || taken[j]) && !(s->around[j].lo <= values[j] && values[j] <= s->around[j].hi)) return nullptr;
  return s;
}

Bounds NodePrep::closed_in(const EvaluatedNode& n, std::int64_t time, std::span<const double> reads) const {
  if (closed_box.empty()) return n.local_bounds;
  return bend ? bent_bounds(*bend, closed_box, surface == nullptr, form_values, FrameGrid::seconds(time), reads, surface_reads) : closed_box;
}

bool Preparer::rig(std::uint32_t i) {
  if (e_.nodes[i].rig) return true;  // a skin has asked for it
  const S::Rig& s = *comp_->nodes()->Get(i)->kind_as_Rig();
  const auto* from = resource<S::RigProgram>(s.program(), "program", i);
  if (!from) return false;
  static std::atomic<std::uint64_t> ids{0};
  auto out = std::make_shared<RigPrep>();
  out->id = ++ids, out->reads = comp_->reads() ? comp_->reads()->size() : 0;
  std::string problem;
  out->program = read_rig(*from, problem);
  if (!problem.empty()) return invalid(node_name(i) + ": its program " + problem, std::int32_t(i));
  if (s.inputs()) out->told.assign(s.inputs()->begin(), s.inputs()->end());
  if (!out->told.empty() && out->told.back() >= out->program.inputs) return invalid(node_name(i) + ": it is told an input that its program has not", std::int32_t(i));
  if (s.rest() != ~0u) out->rest = std::uint32_t(std::ranges::lower_bound(out->told, s.rest()) - out->told.begin());
  if (from->outputs()) out->outputs.assign(from->outputs()->begin(), from->outputs()->end());
  std::vector<std::uint32_t> outputs;
  if (s.values() && s.values()->outputs()) outputs.assign(s.values()->outputs()->begin(), s.values()->outputs()->end());
  // Together those that go by the same of the numbers that rigs give: these are there one after another.
  std::map<std::vector<std::uint32_t>, std::vector<std::uint32_t>> together;
  for (std::uint32_t k = 0; k < outputs.size(); ++k) {
    std::vector<std::uint32_t> rigs = reads_of(e_.graph, std::span(outputs).subspan(k, 1));
    std::erase_if(rigs, [&](std::uint32_t r) { return comp_->reads()->Get(r)->channel() != S::ReadChannel::RigNumber; });
    together[std::move(rigs)].push_back(k);
  }
  for (auto& [_, of] : together) {
    std::vector<std::uint32_t> some;
    for (const std::uint32_t k : of) some.push_back(outputs[k]);
    RigPrep::Told told;
    told.values = compile(some, 0, [&] { return node_name(i) + "'s inputs"; }, std::int32_t(i));
    if (!told.values) return false;
    told.of = std::move(of), told.timed = timed(some), out->timed = out->timed || told.timed;
    if (!column_reads_of(e_.graph, some).empty()) told.rows = e_.rows;
    told.reads = reads_of(e_.graph, some);
    out->values.push_back(std::move(told));
  }
  // A reading waits for all the inputs that reach it, or it would be taken before what it goes by.
  std::size_t at = 0;
  for (std::uint32_t k = 0; s.readings() && k < s.readings()->size(); ++k) {
    const S::RigReading& r = *s.readings()->Get(k);
    if (at + r.count() > out->outputs.size()) return invalid(node_name(i) + ": it has readings of more numbers than its program gives", std::int32_t(i));
    for (const std::uint32_t input : rig_part(out->program, std::span(out->outputs).subspan(at, r.count())).inputs) {
      const auto told = std::ranges::lower_bound(out->told, input);
      if (told == out->told.end() || *told != input) continue;  // at rest
      const std::uint32_t place = std::uint32_t(told - out->told.begin());
      if (!r.waits() || std::ranges::none_of(*r.waits(), [&](std::uint32_t w) { return w == place; }))
        return invalid(node_name(i) + ": its reading " + r.name()->str() + " does not say that it waits for input " + std::to_string(place) + ", which reaches it", std::int32_t(i));
    }
    at += r.count();
  }
  e_.nodes[i].rig = std::move(out);
  return true;
}

const OpenedSkin* Preparer::opened_skin(std::uint32_t i, const S::SkinnedMesh& s) {
  ir::Hash hash;
  const auto* skin = resource<S::SkinData>(s.skin(), "skin", i, &hash);
  if (!skin) return nullptr;
  if (const auto known = e_.skins.find(hash); known != e_.skins.end()) return &known->second;
  if (auto why = skin_data_problem(e_.container->resource(s.skin()->index())); !why.empty()) return invalid(node_name(i) + ": its skin " + why, std::int32_t(i)), nullptr;
  OpenedSkin out{hash, skin, {}};
  const auto* stages = skin->stages();
  if (stages && stages->size() && stages->Get(stages->size() - 1)->divide()) {
    DividedSkin made = divided_skin(*skin);
    const auto keep = [&](std::vector<std::uint8_t> bytes) {
      const ir::Hash h = ir::blake3(bytes);
      return std::pair(h, e_.derived.emplace(h, std::move(bytes)).first->second.data());
    };
    const auto [its, bytes] = keep(std::move(made.skin));
    out.hash = its, out.data = flatbuffers::GetRoot<S::SkinData>(bytes);
    for (auto& mesh : made.meshes) {
      const auto [h, at] = keep(std::move(mesh));
      out.slots.emplace_back(h, flatbuffers::GetRoot<S::ShapeMesh>(at));
    }
  }
  return &e_.skins.emplace(hash, std::move(out)).first->second;
}

bool Preparer::skin(std::uint32_t i, const S::SkinnedMesh& s, std::uint32_t reads) {
  NodePrep& p = e_.nodes[i];
  const std::string name = node_name(i);
  const OpenedSkin* opened = opened_skin(i, s);
  if (!opened || !rig(s.rig())) return false;
  SkinPrep out;
  out.data = opened->data, out.skin = opened->hash;
  ir::Hash hash;
  const S::ShapeMesh* mesh = nullptr;
  if (!opened->slots.empty()) {
    if (s.mesh()) return invalid(name + ": its skin divides faces, which are then its mesh, and it names another", std::int32_t(i));
    if (s.slot() >= opened->slots.size()) return invalid(name + ": its skin has no slot " + std::to_string(s.slot()) + " of faces", std::int32_t(i));
    hash = opened->slots[s.slot()].first, mesh = opened->slots[s.slot()].second;
  } else {
    if (!s.mesh()) return invalid(name + ": it names no mesh, and its skin divides no faces to make one", std::int32_t(i));
    mesh = resource<S::ShapeMesh>(s.mesh(), "mesh", i, &hash);
    if (!mesh) return false;
    if (auto why = shape_mesh_problem(e_.container->resource(s.mesh()->index())); !why.empty()) return invalid(name + ": its mesh resource " + why, std::int32_t(i));
  }
  const bool uvs = mesh->uvs() && mesh->uvs()->size();
  const S::Surface& surface = *comp_->nodes()->Get(i)->kind_as_Surface();
  if (surface.maps() && surface.maps()->size() && !uvs) {
    d_.add(ir::code("SURFACE_MAP_INVALID"), name + ": its mesh has no coordinates for the images on it");
    return false;
  }
  if ((reads & kReadsUv) && !uvs) {
    d_.add(ir::code("SHADER_INVALID"), name + ": its material reads (u, v), and its mesh has none");
    return false;
  }
  out.rig = e_.nodes[s.rig()].rig, out.rig_node = s.rig();
  const auto* parts = resource<S::RigProgram>(comp_->nodes()->Get(s.rig())->kind_as_Rig()->program(), "program", s.rig())->parts();
  if (!parts || s.part() >= parts->size()) return invalid(name + ": its rig has no part " + std::to_string(s.part()), std::int32_t(i));
  const S::RigPart& part = *parts->Get(s.part());
  if (part.joints()) out.joints.assign(part.joints()->begin(), part.joints()->end());
  if (part.numbers()) out.numbers.assign(part.numbers()->begin(), part.numbers()->end());
  if (6 * out.joints.size() != (out.data->boxes() ? out.data->boxes()->size() : 0)) return invalid(name + ": its skin has other joints than its rig's part " + std::to_string(s.part()), std::int32_t(i));
  std::size_t numbers = 0;
  for (std::uint32_t k = 0; out.data->stages() && k < out.data->stages()->size(); ++k) {
    const S::SkinStage& stage = *out.data->stages()->Get(k);
    if (const auto* q = stage.keys()) numbers = std::max<std::size_t>(numbers, std::size_t(q->first()) + q->begins()->size() - 1);
    if (const auto* l = stage.lattice()) {
      const std::uint32_t n = l->u() * l->v() * l->w();
      numbers = std::max<std::size_t>(numbers, std::size_t(l->first()) + 24 + 3 * std::size_t(n));
      out.lattices.push_back({l->first(), n});
    }
  }
  if (numbers > out.numbers.size()) return invalid(name + ": its skin takes more numbers than its rig's part gives", std::int32_t(i));
  if (const std::size_t points = skin_points(*out.data); points != mesh->points()) return invalid(name + ": its skin leaves " + std::to_string(points) + " points, and its mesh has " + std::to_string(mesh->points()), std::int32_t(i));
  std::vector<std::uint32_t> places = out.numbers;
  for (const std::uint32_t at : out.joints)
    for (std::uint32_t k = 0; k < 12; ++k) places.push_back(at + k);
  const auto [of, unknown] = rig_parts_.try_emplace(&part);  // a crowd has few programs
  if (unknown) of->second = rig_part(out.rig->program, places);
  out.part = of->second;
  out.points = mesh->points(), out.triangles = mesh->indices()->size() / 3;
  out.vertices = mesh->vertices() && mesh->vertices()->size() ? mesh->vertices()->size() : out.points;
  p.vertex_colors = surface.shader() == 0xFFFFFFFFu && mesh->colors() && mesh->colors()->size();
  p.geometry = {NodeGeometry::Kind::Shape, hash};
  e_.shapes = true;
  // At rest, for who asks before an instant is worked out.
  std::vector<double> row(out.rig->program.size);
  std::ranges::copy(out.rig->program.numbers, row.begin());
  run_rig(out.rig->program, row, out.part.steps);
  p.geometry.bent = bent_by(out, row);
  p.local_bounds = bent_box(out, *p.geometry.bent);
  p.skin = std::make_shared<const SkinPrep>(std::move(out));
  return true;
}

double NodePrep::ShapePrep::along(double seconds) const {  // tables.h, RowTable's rule
  const double flicks = std::nearbyint(seconds * double(kFlicksPerSecond));
  const double last = double(blocks.size() - 1);
  if (!(flicks > 0)) return 0;
  if (flicks / double(step) >= last) return last;
  const std::int64_t f = std::int64_t(flicks);
  return double(f / step) + double(f % step) / double(step);
}
Bounds NodePrep::ShapePrep::box(double along) const {
  const std::size_t k = std::size_t(along);
  Bounds out = boxes[k];
  if (!own.empty()) {  // of both that it may lie between, each as far as its points go
    const double w = along - double(k), h = FrameGrid::seconds(step);
    const std::size_t n = w > 0 ? k + 1 : k;
    for (int a = 0; a < 3; ++a) {
      const double from = w * h * fastest[k][a], to = (1 - w) * h * fastest[n][a];
      out.min[a] = std::min(boxes[k].min[a] - from, n > k ? boxes[n].min[a] - to : boxes[k].min[a]);
      out.max[a] = std::max(boxes[k].max[a] + from, n > k ? boxes[n].max[a] + to : boxes[k].max[a]);
    }
    return out;
  }
  if (const double w = along - double(k); w > 0) {
    const double by = carried ? w * w * (3 - 2 * w) : w;  // shapes.slang's way between them
    for (int a = 0; a < 3; ++a) {
      const double more = carried ? w * (1 - w) * FrameGrid::seconds(step) * ((1 - w) * fastest[k][a] + w * fastest[k + 1][a]) : 0;
      out.min[a] = std::lerp(out.min[a], boxes[k + 1].min[a], by) - more, out.max[a] = std::lerp(out.max[a], boxes[k + 1].max[a], by) + more;
    }
  }
  return out;
}

void SceneEvaluator::Impl::run_geometry(const StepScene& scene, EvaluatedNode& n, std::uint32_t i, std::int64_t t,
                                        const Activation& activation, bool ops,
                                        const std::shared_ptr<EvaluatedPath>* points, const Bounds* box) const {
  const NodePrep& p = nodes[i];
  const SourcePrep* source = &p;
  const double seconds = FrameGrid::seconds(t);
  n.embedding = p.embedding;
  n.domain = p.domain;
  n.geometry = p.geometry;
  Bounds local_bounds = p.local_bounds;
  if (p.kind == S::NodeKind::Form || p.kind == S::NodeKind::WideLight) {  // numbers, not an outline: no box
    if (p.expr_path.per_instant) n.geometry.path = points ? *points : realize_expr_path(p.expr_path, seconds, scene.reads);
    n.bounds = n.local_bounds = Bounds{};
    return;
  }
  if (p.net) {  // nor are a net's corners
    if (p.linear.per_instant) n.geometry.path = realize_linear_path(p.linear, seconds, scene.reads);
    n.bounds = n.local_bounds = Bounds{};
    return;
  }
  const auto drawing = p.chosen(n);
  if (p.chooses) {  // C3 AD9: the chosen item's outline; at the empty choice no geometry at all
    if (!drawing) {
      n.geometry = {};
      n.bounds = Bounds{};
      n.local_bounds = Bounds{};  // a shutter step's copy may hold an earlier step's item's
      if (p.in_paint_box()) n.paint_box = tight_box(p, n);  // none
      return;
    }
    const std::uint32_t k = *drawing;
    if (source = &p.drawn(n); source != &p) {  // its alternate, as if it were the node's own source
      n.geometry = source->geometry;
      local_bounds = source->local_bounds;
    } else if (const NodePrep::ChoiceItem& item = p.choice_items[k]; p.slot) {  // C3's redraw floor: the alternate placed, or at the identity its resource itself
      if (item.identity) n.geometry.resource = item.hash;
      else n.geometry = {NodeGeometry::Kind::Path, {}, placed_path_of(i, k)};
      local_bounds = p.entry(k, n.geometry.path.get()).local_bounds;
    } else {
      n.geometry.resource = item.hash;
      local_bounds = item.local_bounds;
    }
  }
  const SourcePrep& from = *source;
  // A curve's own sampling, with its parameters where its trim cuts by them, and what it was
  // sampled under (apply_curve_ops); no path once a warp replaces it.
  CurveSampling cut_from;
  bool warped = false;  // a warp clip, active or held, holds its geometry
  double curve_tolerance_used = 0;
  const Program* line = nullptr;     // the curve at `curve_values`, what it reads of this instant
  std::vector<double> curve_values;
  if (from.curve) {
    // The frame tolerance in local units, through the largest stretch (singular
    // value) of the map the content is drawn through, rounded down to a power of
    // two (never coarser; a few samplings per curve however the scale moves). A
    // Screen overlay is drawn through its world transform's 2D affine, the x and
    // y rows; card and in-world content through the map of local x and y into
    // world x, y and z (a card turned about X stretches the curve along Z).
    const double z = p.embedding == S::Embedding::Screen ? 0.0 : 1.0;
    Mat4 linear = n.world;
    if (framed_box(i) &&
        (!std::isfinite(linear[0]) || !std::isfinite(linear[1]) || !std::isfinite(linear[2]) ||
         !std::isfinite(linear[4]) || !std::isfinite(linear[5]) || !std::isfinite(linear[6]))) {
      // A translation that is not finite makes the world product's translation * 0 NaN
      // in the linear columns: under a box read in a frame, the stretch is the linear
      // parts' alone, so that the box follows only what reads.h counts for a curve
      // (rotation, angle and scale). Elsewhere the stretch is what it always was.
      std::vector<std::uint32_t> chain;
      for (std::int32_t m = std::int32_t(i); m >= 0; m = nodes[std::size_t(m)].parent) chain.push_back(std::uint32_t(m));
      auto linear_of = [&](std::uint32_t m) {
        Mat4 l = m == i ? n.local : scene.node(m).local;
        l[12] = l[13] = l[14] = 0;
        return l;
      };
      linear = linear_of(chain.back());
      for (std::size_t k = chain.size() - 1; k-- > 0;) linear = multiply(linear, linear_of(chain[k]));
    }
    const double u[3] = {linear[0], linear[1], z * linear[2]};  // the image of local x
    const double v[3] = {linear[4], linear[5], z * linear[6]};  // and of local y
    const double uu = u[0] * u[0] + u[1] * u[1] + u[2] * u[2], vv = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    const double uv = u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
    const double tr = uu + vv, det = uu * vv - uv * uv;
    const double stretch = std::sqrt((tr + std::sqrt(std::max(0.0, tr * tr - 4 * det))) * 0.5);
    const double local = stretch > 0 && std::isfinite(stretch) ? curve_tolerance / stretch : curve_tolerance;
    int exponent = 0;
    std::frexp(std::max(local, 0x1p-1000), &exponent);
    const double tolerance = std::ldexp(1.0, exponent - 1);
    const auto& curve = *from.curve_source;
    const auto cuts = curve_cuts(curve);
    const bool by_param = by_parameter(from);
    line = from.curve_split ? &from.curve_split->line : from.curve.get();
    if (from.curve_split) {
      curve_values.resize(from.curve_split->instant.output_count());
      from.curve_split->instant.evaluate(Point{seconds, {}, scene.reads}, std::span<double>(curve_values));
    }
    // In a frame alone: what a clip takes at its start is computed while no other instant may be asked for.
    const bool in_frame = activation.before == Activation{}.before;
    const auto held = in_frame ? timed_cuts(from, t, curve_values, exponent) : nullptr;
    auto sample = [&](SourcePrep::Sampling& out) {
      std::vector<double> params;
      auto path = std::make_shared<EvaluatedPath>(counted_sample(*line, curve.t_min(), curve.t_max(), curve_values, tolerance,
                                                                 cuts, curve_form(*this, p, from), by_param ? &params : nullptr,
                                                                 held ? &*held->cuts : nullptr));
      in_frames(*path, tolerance);
      if (path->verbs.empty() && curve.t_min() != curve.t_max()) {
        path->complete = false;
        path->loose = {true, 0, 0, std::min(curve.t_min(), curve.t_max()), std::max(curve.t_min(), curve.t_max())};
      }
      out.path = std::move(path);
      if (by_param) out.params = std::make_shared<const std::vector<double>>(std::move(params));
      out.bounds = curve_bounds(*out.path);
    };
    if (from.last) {
      // Reused when what it read and the exponent are the same bits as an entry's; else
      // sampled outside the lock and put among them.
      SourcePrep::LastSampling& last = *from.last;
      SourcePrep::Sampling sampling;
      if (g_curve_reuse.load(std::memory_order_relaxed)) {
        std::lock_guard lock(last.mutex);
        const auto it = std::ranges::find_if(last.kept, [&](const SourcePrep::LastSampling::Kept& k) {
          return k.exponent == exponent && k.cuts == held && std::memcmp(k.values.data(), curve_values.data(), curve_values.size() * sizeof(double)) == 0;
        });
        if (it != last.kept.end()) it->used = ++last.uses, sampling = it->sampling;
      }
      if (!sampling.path) {
        sample(sampling);
        std::lock_guard lock(last.mutex);
        // Of several strokes one for each, as they may be drawn at sizes of their own, and for each who walks through the frames.
        const std::size_t most = last.sources == 1 ? 1 : last.sources + walkers.load(std::memory_order_relaxed);
        keep_latest(last.kept, most, {exponent, curve_values, held, sampling, ++last.uses});
      }
      local_bounds = sampling.bounds;
      cut_from = {sampling.path, sampling.params, curve.t_min(), curve.t_max(), cuts};
      n.geometry.path = std::move(sampling.path);
    } else {
      std::lock_guard lock(from.samplings->mutex);
      auto& slot = from.samplings->by_exponent[exponent];
      if (!slot.path) sample(slot);  // a constant curve reads nothing
      local_bounds = slot.bounds;
      cut_from = {slot.path, slot.params, curve.t_min(), curve.t_max(), cuts};
      n.geometry.path = slot.path;
    }
    curve_tolerance_used = tolerance;
  } else if (p.shape) {
    n.geometry.along = p.shape->along(n[S::PropertyId::SampleTime][0]);
    local_bounds = p.shape->box(n.geometry.along);
    if (p.bend) local_bounds = bent_bounds(*p.bend, local_bounds, p.surface == nullptr, p.form_values, seconds, scene.reads, p.surface_reads);
  } else if (p.skin) {
    const RigPrep& rig = *p.skin->rig;
    n.geometry.bent = bent_by(*p.skin, rig_row(rig, p.skin->part, t, scene.reads, scene.state.told));
    local_bounds = bent_box(*p.skin, *n.geometry.bent);
  } else if (p.surface_varies) {
    local_bounds = surface_bounds(*p.surface, p.kernel, seconds, scene.reads, p.surface_reads);
    if (p.bend) local_bounds = bent_bounds(*p.bend, local_bounds, p.surface == nullptr, p.form_values, seconds, scene.reads, p.surface_reads);
  } else if (from.expr_path.per_instant) {  // C3 AD6: its points now, its live reads taken (run_step)
    n.geometry.path = points ? *points : realize_expr_path(from.expr_path, seconds, scene.reads);
    local_bounds = points ? *box : path_bounds(*n.geometry.path);
  } else if (from.linear.per_instant) {  // linear_path.h, its live reads taken (run_step)
    const LinearMatrix* made = nullptr;
    if (from.outline >= 0) {  // captured, without its bake: the evaluator's own (outline_capture.h)
      if (step_stage)
        late_outline = &clip_graph->outlines()[std::size_t(from.outline)];
      else if (const OutlineMemo& memo = outline(std::uint32_t(from.outline)); !memo.refusal)
        made = &memo.path;
      if (!made) {
        // Not to be had (refused by name where the build asks for it): nothing stands in for it, not the empty path.
        static const auto unmade = std::make_shared<const EvaluatedPath>(
            EvaluatedPath{{std::uint8_t(S::PathVerb::MoveTo)}, {std::numeric_limits<double>::quiet_NaN(),
                                                                std::numeric_limits<double>::quiet_NaN()}});
        n.geometry.path = unmade;
        n.bounds.min.fill(std::numeric_limits<double>::quiet_NaN());
        n.bounds.max.fill(std::numeric_limits<double>::quiet_NaN());
        n.local_bounds = n.bounds;
        return;
      }
    }
    n.geometry.path = realize_linear_path(from.linear, seconds, scene.reads, made);
    local_bounds = path_bounds(*n.geometry.path);
  } else if (from.mapped.per_instant) {  // mapped_path.h, likewise
    n.geometry.path = realize_mapped_path(from.mapped, seconds, scene.reads);
    local_bounds = path_bounds(*n.geometry.path);
  } else if (p.trail) {  // C3 V7: its range at t, O(log clips); its bounds the whole polyline's (trail.h)
    // The node it follows may be in another domain: as far as this one sees it to be.
    std::int64_t reached = t;
    if (!domains.empty())
      if (const std::uint32_t d = domain_of[i], of = domain_of[tracks[p.trail->track].node]; of != d)
        reached = carried(scene.state.domains[d], d, of, *scene.state.views).time;
    set_trail_geometry(*p.trail, trail_range(*p.trail, reached), n.geometry);
  }
  if (const std::int32_t w = p.track[std::size_t(S::PropertyId::Geometry)]; w >= 0) {
    // C3 AD8: the warp in force, after the source, before trim
    // and dash: the active one at its progress, else the latest that ended, held; of those that began on this drawing.
    const TrackEval& tr = tracks[std::size_t(w)];
    const auto left_out = [&](std::uint32_t k) {
      const ClipEval& c = tr.clips[k];
      return activation.leaves_out(c) || (p.chooses && warp_drawing(tr, c) != std::int32_t(*drawing));
    };
    const ClipIndex::Selection sel = tr.index.select(tr.clips, t, left_out, false);
    const ClipEval* active = sel.active >= 0 ? &tr.clips[std::size_t(sel.active)] : nullptr;
    const ClipEval* held = sel.held >= 0 ? &tr.clips[std::size_t(sel.held)] : nullptr;
    if (active || held) {
      n.geometry.kind = NodeGeometry::Kind::Path;
      n.geometry.path = active ? warp_at(tr, *active, t, scene, activation) : warp_end(tr, *held);
      local_bounds = n.geometry.path ? path_bounds(*n.geometry.path) : Bounds{};
      cut_from = {};  // the warp's points carry no parameter (C3 V7's head C)
      warped = true;
    }
  }
  if (p.lies_in_box()) n.paint_box = tight_box(p, n);
  else if (p.in_paint_box()) n.paint_box = {local_bounds.min[0], local_bounds.min[1], local_bounds.max[0], local_bounds.max[1]};
  if (ops && from.ops.any) {  // C3 V2: trim and dash, before bounds are taken
    if (n.geometry.kind == NodeGeometry::Kind::PathResource) {
      // A resource (a Path2D's, a Glyph's outline): itself, by its hash, where the operations
      // are the identity; else its points cut, inline.
      if (!draws_as_source(from.ops, n)) {
        n.geometry = {NodeGeometry::Kind::Path, {}, apply_path_ops(from.ops, p.ops_source_at(n), n)};
        local_bounds = path_bounds(*n.geometry.path);
      }
    } else if (cut_from.path && cut_from.params) {
      // A curve's trim by its parameter (package.fbs TrimMode), cut from its sampling, under the
      // context it was sampled in.
      const CurveContext context{
          [&](double u) {
            std::array<double, 2> xy{};
            const double param[1] = {u};
            line->evaluate(Point{0, param, curve_values}, std::span<double>(xy.data(), 2));
            return xy;
          },
          [&](double t0, double t1) {
            EvaluatedPath part = counted_sample(*line, t0, t1, curve_values, curve_tolerance_used, cut_from.cuts, curve_form(*this, p, from));
            in_frames(part, curve_tolerance_used);
            return part;
          }};
      n.geometry.path = apply_curve_ops(from.ops, cut_from, context, n);
      local_bounds = n.geometry.path ? curve_bounds(*n.geometry.path) : Bounds{};
    } else if (n.geometry.path) {
      n.geometry.path = apply_path_ops(from.ops, n.geometry.path, n);
      // A partial trim on a parameter its warp's points do not carry (C3 V7's head C): refused
      // where it draws (PLOT_TRIM_UNDER_WARP), never measured on the warp's segments. A trim that
      // draws nothing in any measure (a NaN end) is not.
      const double a = n[S::PropertyId::TrimStart][0], b = n[S::PropertyId::TrimEnd][0];
      if (warped && from.curve && from.ops.mode == curve::TrimMode::Proportion && n.geometry.path && !std::isnan(a) &&
          !std::isnan(b) && !(a <= 0 && b >= 1)) {
        auto refused = std::make_shared<EvaluatedPath>(*n.geometry.path);
        refused->complete = false;
        refused->refusal = EvaluatedPath::Refusal::TrimUnderWarp;
        n.geometry.path = std::move(refused);
      }
      local_bounds = !n.geometry.path ? Bounds{} : from.curve ? curve_bounds(*n.geometry.path) : path_bounds(*n.geometry.path);
    }
  }
  n.local_bounds = local_bounds;  // the clip's fast return reads them (drawn_path)
  n.bounds = world_bounds(local_bounds, n.world);
}

// ------------------------------------------------------------------ SceneEvaluator

SceneEvaluator::SceneEvaluator(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
SceneEvaluator::SceneEvaluator(SceneEvaluator&&) noexcept = default;
SceneEvaluator& SceneEvaluator::operator=(SceneEvaluator&&) noexcept = default;
SceneEvaluator::~SceneEvaluator() = default;

std::optional<SceneEvaluator> SceneEvaluator::create(const ir::Container& package, ir::Diagnostics& diagnostics,
                                                     EvaluatorOptions options) {
  auto impl = std::make_unique<Impl>();
  impl->container = &package;
  impl->defer_missing_bakes = options.defer_missing_bakes;
  impl->placed.set_cap(options.placed_bytes);
  impl->step_stage = options.step_stage && options.defer_missing_bakes;
  impl->curves_in_lines = options.curves_in_lines;
  // Keys name resources by digest, so the bytes evaluated must be the bytes named:
  // a package not yet verified in full is verified here, once.
  if (package.verified != ir::Verify::Full && package.built()) {
    auto full = ir::parse_container(package.file, ir::Verify::Full, diagnostics);
    if (!full) return std::nullopt;
    impl->verified = std::move(*full);
    impl->container = &impl->verified;
  }
  impl->pkg = impl->container->package();
  if (!Preparer(*impl, diagnostics, options.unmasked).run()) return std::nullopt;
  return SceneEvaluator(std::move(impl));
}

SceneEvaluator::Impl& layout_impl_of(SceneEvaluator& e) { return *e.impl_; }

void set_layout(SceneEvaluator& scene, std::uint32_t node,
                std::vector<std::pair<std::int64_t, std::array<double, 2>>> poses,
                std::vector<NodePrep::Travel> travels) {
  SceneEvaluator::Impl& e = layout_impl_of(scene);
  e.nodes[node].layout = std::move(poses);
  e.nodes[node].travels = std::move(travels);
  e.forget_instants();
}

bool SceneEvaluator::Impl::missing_bakes(std::span<const std::uint32_t> from, ir::Diagnostics& d, bool all,
                                         std::span<const std::uint32_t> placed) const {
  const auto* nodes = pkg->composition()->nodes();
  auto name = [&](std::uint32_t i) { return ir::named(*nodes->Get(i), i); };
  bool ok = true;
  const std::optional<NodeReach::Chains> chains = all ? std::nullopt : std::optional(reach->chains(from, placed));
  for (const Unbaked& u : unbaked) {
    const std::vector<std::uint32_t> chain = chains ? chains->to(u.node) : std::vector<std::uint32_t>{u.node};
    if (chain.empty()) continue;
    ok = false;
    const PropertyInfo* info = property_info(u.property);
    std::string message =
        u.roll ? name(u.node) + " holds how a camera's picture is rolled near straight above, which is found once all that the "
                                  "camera goes by is baked"
                : name(u.node) + "." + std::string(info ? info->name : "?") + " follows a " +
                      (u.kind == S::ClipContent::StepClip ? "StepClip" : "Spring") + " (Composition.tracks[" +
                      std::to_string(u.track) + "] clip " + std::to_string(u.clip) + ") that is not baked yet: " +
                      (u.planned ? "names are placed when all else is known"
                       : u.kind == S::ClipContent::StepClip ? "step clips are baked after this stage"
                                                            : "springs are baked after this stage");
    if (chain.size() > 1) {
      std::string path;
      for (std::uint32_t x : chain) path += (path.empty() ? "" : " -> ") + name(x);
      message = name(chain.front()) + " reaches a value not baked yet, through " + path + ": " + message;
    }
    ir::Diagnostic& diag = d.add(ir::code("BAKE_INPUT_UNAVAILABLE"), std::move(message));
    diag.node_id = nodes->Get(chain.front())->id();
    const S::Provenance* at = u.roll ? nodes->Get(u.node)->provenance()
                               : pkg->composition()->tracks()->Get(u.track)->clips()->Get(u.clip)->provenance();
    if (const auto* p = at) {
      if (p->file()) diag.file = p->file()->str();
      diag.line = p->line();
    }
  }
  return ok;
}

bool SceneEvaluator::bakes_available(std::span<const std::uint32_t> nodes, ir::Diagnostics& diagnostics) const {
  const Impl& e = *impl_;
  for (std::uint32_t n : nodes)
    if (n >= e.nodes.size()) {
      diagnostics.add(ir::code("PACKAGE_INVALID"),
                      "node " + std::to_string(n) + " does not exist (" + std::to_string(e.nodes.size()) + " nodes)");
      return false;
    }
  if (e.unbaked.empty()) return true;
  // Each node with its subtree: its box (a box read, its bounds' union) covers it.
  std::vector<std::uint32_t> from;
  std::vector<std::uint32_t> stack(nodes.begin(), nodes.end());
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    from.push_back(x);
    stack.insert(stack.end(), e.content[x].begin(), e.content[x].end());
  }
  return e.missing_bakes(from, diagnostics);
}

const FrameGrid& SceneEvaluator::grid() const { return impl_->grid; }
std::int64_t SceneEvaluator::duration() const { return impl_->duration; }
bool SceneEvaluator::draws_3d() const { return impl_->draws_3d(); }
bool SceneEvaluator::has_world() const { return impl_->in_world; }
bool SceneEvaluator::Impl::draws_3d() const {
  if (sees_sky()) return true;
  for (std::size_t i = 0; i < nodes.size(); ++i)
    if (const NodePrep& p = nodes[i]; !p.beside && (p.kind == schema::NodeKind::Surface || holds_density(i) || p.space_lines || p.card == std::int32_t(i))) return true;
  return false;
}
std::int32_t SceneEvaluator::colored_by_vertices() const { return impl_->vertex_paint; }
std::uint32_t SceneEvaluator::entity(std::uint32_t node) const {
  return node < impl_->nodes.size() ? impl_->nodes[node].entity : 0;
}
EvaluatedScene SceneEvaluator::evaluate(std::int64_t flicks) const { return impl_->evaluate(flicks); }
EvaluatedScene SceneEvaluator::evaluate_as(std::uint32_t node, std::int64_t flicks, double told) const {
  return impl_->evaluate(flicks, {}, impl_->domains.empty() ? 0 : impl_->domain_of[node], told);
}
std::int64_t SceneEvaluator::time_of(std::uint32_t node, const EvaluatedScene& scene) const {
  return impl_->domains.empty() ? scene.time : scene.domains[impl_->domain_of[node]].time;
}
std::span<const double> SceneEvaluator::reads_at(std::uint32_t node, const EvaluatedScene& scene) const {
  return impl_->taken_by(node, scene).second;
}
void SceneEvaluator::Impl::ties_in(std::int64_t t, InstantState state, ir::Diagnostics& diagnostics) const {
  const Activation activation{t, nullptr, state == InstantState::LeftLimit};
  // A hold this state selects with a tie (ClipIndex::Selection::tie): clips at one
  // instant that are not equal steps of each other (equal_steps.h).
  const auto* nodes = pkg->composition()->nodes();
  const auto* schema_tracks = pkg->composition()->tracks();
  for (const std::uint32_t k : may_tie) {
    const TrackEval& tr = tracks[k];
    const ClipIndex::Selection sel =
        tr.index.select(tr.clips, t, [&](std::uint32_t c) { return activation.leaves_out(tr.clips[c]); });
    if (sel.active >= 0 || sel.tie < 0) continue;
    const S::Node& n = *nodes->Get(tr.node);
    const PropertyInfo* info = property_info(tr.property);
    ir::Diagnostic& diag = diagnostics.add(
        ir::code("AMBIGUOUS_PREDECESSOR"),
        ir::named(n, tr.node) + "." + std::string(info ? info->name : "?") + ": clips " +
            std::to_string(sel.held) + " and " + std::to_string(sel.tie) +
            " set it at the same instant and neither comes first, and the " +
            (state == InstantState::LeftLimit ? "left limit" : "state with the steps applied") + " at " +
            std::to_string(t) + " Flicks holds their value.");
    diag.node_id = n.id();
    if (const auto* p = schema_tracks->Get(k)->clips()->Get(std::uint32_t(sel.tie))->provenance()) {
      if (p->file()) diag.file = p->file()->str();
      diag.line = p->line();
    }
    diag.time_start = t;
  }
}

EvaluatedScene SceneEvaluator::evaluate_in(std::int64_t t, InstantState state,
                                           ir::Diagnostics& diagnostics) const {
  const Impl& e = *impl_;
  const Activation activation{t, nullptr, state == InstantState::LeftLimit};
  e.ties_in(t, state, diagnostics);
  if (!e.unbaked.empty()) e.missing_bakes({}, diagnostics, true);  // every node: each spring, on its own
  return e.evaluate(t, activation);
}

const SceneEvaluator::Impl& impl_of(const SceneEvaluator& e) { return *e.impl_; }

Shutter Shutter::of(const S::PresetSettingsT& settings) { return {settings.shutter_steps, settings.shutter_angle}; }

std::string Shutter::fault() const {
  if (steps == 0) return "shutter_steps: 0; a preset has at least one shutter step";
  if (angle == 0 || angle > 360)
    return "shutter_angle: " + std::to_string(angle) + "; a shutter is open for 1 to 360 degrees of its frame";
  return {};
}

void choose_shutter(S::PresetSettingsT& settings, std::uint32_t steps, std::uint32_t angle) {
  if (steps == 0 && angle == 0) return;
  settings.shutter_steps = steps ? steps : 8;  // how the engine draws an angle today
  settings.shutter_angle = settings.shutter_steps == 1 ? 360 : angle ? angle : 180;
}

std::int64_t step_time(const FrameGrid& grid, std::int64_t frame, const Shutter& shutter, std::uint32_t step) {
  const std::int64_t start = grid.frame_start(frame), length = grid.frame_start(frame + 1) - start;
  if (shutter.steps == 1) return start;
  return start + std::int64_t((2 * __int128(step) + 1) * shutter.angle * length / (__int128(720) * shutter.steps));
}

std::vector<std::int64_t> SceneEvaluator::step_times(std::int64_t frame, const Shutter& shutter) const {
  std::vector<std::int64_t> out;
  for (std::uint32_t s = 0; s < shutter.steps; ++s) out.push_back(step_time(impl_->grid, frame, shutter, s));
  return out;
}

void SceneEvaluator::release_scratch() const {
  const auto drop = [](std::mutex& mutex, auto& kept) {
    std::remove_reference_t<decltype(kept)> gone;  // freed outside the lock
    const std::lock_guard lock(mutex);
    gone.swap(kept);
  };
  drop(impl_->states.mutex, impl_->states.kept);
  drop(impl_->scratch.mutex, impl_->scratch.free);
  drop(impl_->scratch.mutex, impl_->scratch.free_done);
  drop(impl_->step_scratch.mutex, impl_->step_scratch.free);
  drop(impl_->builder_scratch.mutex, impl_->builder_scratch.free);
}

std::vector<float> SceneEvaluator::skin_inputs(std::uint32_t node, const EvaluatedScene& scene) const {
  const NodePrep& p = impl_->nodes[node];
  if (!p.skin) return {};
  const auto [time, reads] = impl_->taken_by(node, scene);
  return *bent_by(*p.skin, rig_row(*p.skin->rig, p.skin->part, time, reads, scene.told));
}

std::vector<float> SceneEvaluator::skin_points(std::uint32_t node, std::span<const float> inputs) const {
  std::vector<float> out;
  if (const NodePrep& p = impl_->nodes[node]; p.skin) pose_skin(*p.skin->data, inputs, out);
  return out;
}

bool SceneEvaluator::fades_as_one(std::uint32_t node) const { return impl_->nodes[node].fades; }

ir::Hash SceneEvaluator::copied_rows(std::uint32_t node, const EvaluatedScene& scene) const {
  const NodePrep& p = impl_->nodes[node];
  if (!p.copies) return {};
  std::vector<std::uint8_t> all;
  const auto take = [&](const ir::Hash& h) { all.insert(all.end(), h.bytes.begin(), h.bytes.end()); };
  const auto [time, reads] = impl_->taken_by(node, scene);
  const auto& along = scene.nodes[node].along;
  const RowTables::Instant at{time, reads, along ? std::span<const double>(*along) : std::span<const double>{}};
  take(impl_->rows->rows_key(p.copies->table, at));
  for (const std::uint32_t column : p.copies->columns) take(impl_->rows->key(p.copies->table, column, at));
  // The processor has no texels for what the card makes. Its inputs can change even when every column key stands still.
  for (const std::uint32_t v : p.kernel.given) {
    const auto& values = scene.nodes[v][given_by(impl_->nodes[v].kind)];
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(values.data());
    all.insert(all.end(), bytes, bytes + sizeof(values));
  }
  return ir::blake3(all);
}

bool KernelInfo::made() const {
  return std::ranges::any_of(fields, [](const Field& f) { return f.field->made(f.column); });
}

std::optional<std::span<const std::uint8_t>> SceneEvaluator::resource(const ir::Hash& hash) const {
  const auto& slots = impl_->container->resources;
  auto it = std::lower_bound(slots.begin(), slots.end(), hash,
                             [](const ir::ResourceSlot& s, const ir::Hash& h) { return s.hash < h; });
  if (it != slots.end() && it->hash == hash) return impl_->container->resource(std::size_t(it - slots.begin()));
  if (auto d = impl_->derived.find(hash); d != impl_->derived.end()) return std::span<const std::uint8_t>(d->second);
  if (auto f = impl_->picture_files.find(hash); f != impl_->picture_files.end()) return impl_->container->resource(f->second);
  return std::nullopt;
}

}  // namespace palladion::eval
