#include "palladion/eval/path_ops.h"

#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <mutex>
#include <optional>
#include <stdexcept>

#include "palladion/curve/warp.h"

namespace palladion::eval {

namespace S = schema;

namespace {

bool invalid(ir::Diagnostics& d, std::string message, std::uint64_t node_id) {
  d.add(ir::code("PACKAGE_INVALID"), std::move(message)).node_id = node_id;
  return false;
}

constexpr std::uint32_t kMaxManimDashes = std::uint32_t(1) << 20;  // curve::manim_dashes' limit

// Only the representation the dash uses is read: a nonempty pattern, else Manim's ratio with
// its count or, above 0, its dash length (the count is then each instant's, and `count` unread).
// The dash length is read in either: it has no meaning beside a pattern.
std::string dash_problem(const S::Dash& dash) {
  const double length = dash.dash_length();
  if (!std::isfinite(length) || length < 0) return "its dash length is negative or not finite";
  if (const auto* p = dash.pattern(); p && p->size()) {
    if (length > 0) return "its dash has a pattern and a dash length, which counts Manim's dashes only";
    for (double v : *p)
      if (!std::isfinite(v) || v < 0) return "its dash pattern holds a length that is negative or not finite";
    return {};
  }
  if (!std::isfinite(dash.ratio())) return "its dash ratio is not finite";
  if (length == 0 && dash.count() > kMaxManimDashes) return "its dash count is above 2^20";
  return {};
}

// An undeclared trim mode never gets here: parse_container's enum walk refuses it
// at load, for the wire and the package alike.
std::string path_ops_problem(const S::Path2D& path) {
  return path.dash() ? dash_problem(*path.dash()) : std::string{};
}

// Bit equality: a cached result is served only for inputs that yield the same bytes.
bool same_bits(double x, double y) { return std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(y); }
bool same_bits(const std::vector<double>& x, const std::vector<double>& y) {
  return x.size() == y.size() && (x.empty() || std::memcmp(x.data(), y.data(), x.size() * sizeof(double)) == 0);
}

}  // namespace

bool check_path_ops(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  bool ok = true;
  const S::Composition* comp = pkg.composition();
  if (!comp) return true;
  if (const auto* nodes = comp->nodes())
    for (std::uint32_t i = 0; i < nodes->size(); ++i) {
      const S::Path2D* path = nodes->Get(i)->kind_as_Path2D();
      if (!path) continue;
      if (auto why = path_ops_problem(*path); !why.empty())
        ok = invalid(d, "node " + std::to_string(i) + ": " + why, nodes->Get(i)->id()) && ok;
    }
  return ok;
}

namespace {

/// A source's spline, and its arc lengths where the mode or the dash reads them: made once per
/// source object and kept with it (C3 V7's lift 1), so a constant source (a path resource's
/// points, held by the evaluator across frames: Create and Write on outlines, a dash over a
/// resource) pays Spline::of once, not at every frame its trim changes.
struct SourceSpline {
  curve::Spline spline;
  std::optional<curve::ArcLengths> lengths;
};

std::atomic<bool> g_spline_reuse{true};

}  // namespace

void set_source_spline_reuse(bool on) { g_spline_reuse.store(on, std::memory_order_relaxed); }

struct PathOpsPrep::Cache {
  std::mutex mutex;
  std::shared_ptr<const EvaluatedPath> source, result;
  double a = 0, b = 0, offset = 0;
  // The last source's spline, held with the source (so its address names it while kept).
  std::shared_ptr<const EvaluatedPath> spline_source;
  std::shared_ptr<const SourceSpline> spline;
};

bool prepare_path_ops(const S::Path2D& path, const S::Node& node, bool tracked, PathOpsPrep& out,
                      const std::string& node_name, std::int32_t node_index, ir::Diagnostics& diagnostics) {
  out = {};
  if (auto why = path_ops_problem(path); !why.empty()) return invalid(diagnostics, node_name + ": " + why, node.id());
  PathOpsSpec spec;
  spec.mode = path.trim_mode() == S::TrimMode::ArcLength ? curve::TrimMode::ArcLength : curve::TrimMode::Proportion;
  spec.dash = path.dash();
  return prepare_path_ops(spec, node, tracked, out, node_name, node_index, diagnostics);
}

bool prepare_path_ops(const PathOpsSpec& spec, const S::Node& node, bool tracked, PathOpsPrep& out,
                      const std::string&, std::int32_t, ir::Diagnostics&) {
  out = {};
  out.mode = spec.mode;
  bool trim_set = false;
  if (const auto* props = node.properties())
    for (const S::Property* p : *props)
      if (p->id() == S::PropertyId::TrimStart || p->id() == S::PropertyId::TrimEnd) trim_set = true;
  if (const S::Dash* dash = spec.dash) {
    out.dash = true;
    if (dash->pattern() && dash->pattern()->size()) {
      out.manim = false;
      out.pattern.assign(dash->pattern()->begin(), dash->pattern()->end());
    } else {
      out.manim_dash.count = dash->count();
      out.manim_dash.ratio = dash->ratio();
      out.manim_dash.equal_lengths = dash->equal_lengths();
      out.dash_length = dash->dash_length();
    }
  }
  out.any = out.dash || trim_set || tracked;
  if (out.any) out.cache = std::make_shared<PathOpsPrep::Cache>();
  return true;
}

namespace {

/// Whether the operations read the source's arc lengths: an arc-length trim, a pattern, or Manim's
/// dashes of equal lengths.
bool needs_lengths(const PathOpsPrep& ops) {
  return ops.mode == curve::TrimMode::ArcLength || (ops.dash && (!ops.manim || ops.manim_dash.equal_lengths));
}

std::shared_ptr<const SourceSpline> spline_of(const PathOpsPrep& ops, const EvaluatedPath& source) {
  auto out = std::make_shared<SourceSpline>(SourceSpline{curve::Spline::of(curve::PathD{source.verbs, source.points}), {}});
  if (out->spline.size() && needs_lengths(ops)) out->lengths.emplace(out->spline);
  return out;
}

/// `prepared`: the source's spline, or null to make it here.
std::shared_ptr<const EvaluatedPath> compute(const PathOpsPrep& ops, const EvaluatedPath& source,
                                            std::shared_ptr<const SourceSpline> prepared, double a, double b,
                                            double offset) {
  auto out = std::make_shared<EvaluatedPath>();
  if (std::isnan(a) || std::isnan(b) || b < a) return out;  // nothing visible, whatever the source
  const bool recount = ops.dash && ops.manim && ops.dash_length > 0;  // the count is the source's
  if (ops.dash && ops.manim && !recount && ops.manim_dash.count == 0) return out;  // no dashes: likewise
  out->complete = source.complete;
  if (!ops.dash && a <= 0 && b >= 1) {  // curve::trim's whole range: the path itself
    out->verbs = source.verbs;
    out->points = source.points;
    return out;
  }
  if (!prepared) prepared = spline_of(ops, source);
  const curve::Spline& spline = prepared->spline;
  if (!ops.dash) {  // curve::trim, on the spline made once
    if (spline.size() == 0) {
      out->verbs = source.verbs;
      out->points = source.points;
      return out;
    }
    const auto span = curve::trim_span(spline, prepared->lengths ? &*prepared->lengths : nullptr, a, b, ops.mode);
    curve::PathD t;
    spline.extract(span->from, span->to, t);
    out->verbs = std::move(t.verbs);
    out->points = std::move(t.points);
    return out;
  }
  curve::ManimDash manim = ops.manim_dash;
  if (recount) {
    // Manim's DashedLine: from the chord of the path the dashes are laid on, whatever the
    // trim shows of it. Past the limit of manim_dashes no dash is drawn, and the path is as
    // complete as its source: the frame is drawn without it, not refused. Before anything
    // of the path is drawn: one with no curve (moves, each closed where it stands) has a
    // chord too.
    const std::optional<std::uint32_t> count = curve::manim_dash_count(spline, ops.dash_length, manim.ratio);
    if (!count) return out;
    manim.count = *count;
  }
  if (spline.size() == 0) {  // no curve to dash: the source's dots, as they are
    *out = source;
    return out;
  }
  std::optional<curve::Span> span;
  const curve::ArcLengths* l = prepared->lengths ? &*prepared->lengths : nullptr;
  if (!(a <= 0 && b >= 1)) span = curve::trim_span(spline, l, a, b, ops.mode);
  try {
    std::vector<curve::Dash> dashes;
    if (ops.manim) {
      manim.offset = std::isfinite(offset) ? offset : 0;
      dashes = curve::manim_dashes(spline, l, manim);
    } else {
      dashes = curve::pattern_dashes(spline, *l, curve::DashPattern{ops.pattern, std::isfinite(offset) ? offset : 0});
    }
    curve::PathD drawn;
    curve::draw_dashes(spline, dashes, span ? &*span : nullptr, drawn);
    out->verbs = std::move(drawn.verbs);
    out->points = std::move(drawn.points);
  } catch (const std::length_error&) {
    out->verbs.clear();
    out->points.clear();
    out->complete = false;
  }
  return out;
}

}  // namespace

bool draws_as_source(const PathOpsPrep& ops, const EvaluatedNode& node) {
  if (!ops.any) return true;
  // Comparisons with NaN are false: a NaN end is never the whole range.
  return !ops.dash && node[S::PropertyId::TrimStart][0] <= 0 && node[S::PropertyId::TrimEnd][0] >= 1;
}

std::shared_ptr<const EvaluatedPath> apply_path_ops(const PathOpsPrep& ops,
                                                    const std::shared_ptr<const EvaluatedPath>& shared,
                                                    const EvaluatedNode& node) {
  if (draws_as_source(ops, node)) return shared;  // curve::trim's whole range is the path itself
  const EvaluatedPath& source = *shared;
  const double a = node[S::PropertyId::TrimStart][0], b = node[S::PropertyId::TrimEnd][0];
  const double offset = ops.dash ? node[S::PropertyId::DashOffset][0] : 0.0;
  if (ops.cache) {
    std::lock_guard lock(ops.cache->mutex);
    const auto& c = *ops.cache;
    // The same source object (a resource's path, held across steps) is the same source; a
    // source realized anew is compared by its bits.
    if (c.result && same_bits(c.a, a) && same_bits(c.b, b) && same_bits(c.offset, offset) &&
        (c.source == shared || (c.source->verbs == source.verbs && same_bits(c.source->points, source.points) &&
                                c.source->complete == source.complete)))
      return c.result;
  }
  // The source's spline, made once per source object (lift 1): taken under the lock, made outside it.
  std::shared_ptr<const SourceSpline> spline;
  const bool reuse = ops.cache && g_spline_reuse.load(std::memory_order_relaxed);
  if (reuse) {
    std::lock_guard lock(ops.cache->mutex);
    if (ops.cache->spline_source == shared) spline = ops.cache->spline;
  }
  const bool made = reuse && !spline && !(std::isnan(a) || std::isnan(b) || b < a);
  if (made) spline = spline_of(ops, source);
  auto result = compute(ops, source, spline, a, b, offset);
  if (ops.cache) {
    std::lock_guard lock(ops.cache->mutex);
    ops.cache->source = shared;  // immutable: kept, not copied
    ops.cache->result = result;
    ops.cache->a = a, ops.cache->b = b, ops.cache->offset = offset;
    if (made) {
      ops.cache->spline_source = shared;
      ops.cache->spline = std::move(spline);
    }
  }
  return result;
}

EvaluatedPath evaluated_path(const S::PathData& data) {
  EvaluatedPath p;
  if (data.verbs()) p.verbs.assign(data.verbs()->begin(), data.verbs()->end());
  if (data.points()) p.points.assign(data.points()->begin(), data.points()->end());
  return p;
}

EvaluatedPath apply_warp(const EvaluatedPath& start, const Mat4& m, const WarpMap& map, bool smooth_handles) {
  // The 2D affine of the node's transform into its embedding, the x and y rows of the matrix
  // (scene_impl.h's affine2): X = a x + c y + e, Y = b x + d y + f.
  const double a = m[0], b = m[1], c = m[4], d = m[5], e = m[12], f = m[13];
  const double det = a * d - b * c;
  EvaluatedPath out;
  // A transform that cannot be inverted has no way back from the embedding: no geometry.
  if (det == 0 || !std::isfinite(det)) return out;
  out.complete = start.complete;
  curve::PathD in{start.verbs, start.points};
  for (std::size_t k = 0; k + 1 < in.points.size(); k += 2) {
    const double x = in.points[k], y = in.points[k + 1];
    in.points[k] = a * x + c * y + e;
    in.points[k + 1] = b * x + d * y + f;
  }
  curve::PathD warped = curve::warp(in, map, smooth_handles);
  // Back by the inverse of the same affine: with no transform, the warped points themselves.
  for (std::size_t k = 0; k + 1 < warped.points.size(); k += 2) {
    const double x = warped.points[k] - e, y = warped.points[k + 1] - f;
    warped.points[k] = (d * x - c * y) / det;
    warped.points[k + 1] = (a * y - b * x) / det;
  }
  out.verbs = std::move(warped.verbs);
  out.points = std::move(warped.points);
  return out;
}

}  // namespace palladion::eval
