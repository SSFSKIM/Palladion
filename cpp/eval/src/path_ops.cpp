#include "palladion/eval/path_ops.h"

#include <algorithm>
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

/// A source's spline, and its arc lengths where the mode or the dash reads them (C3 V7's lift 1):
/// a constant source (a path resource's points, held by the evaluator across frames: Create and
/// Write on outlines, a dash over a resource) pays Spline::of at prepare, not at every frame its
/// trim changes.
struct PathOpsPrep::SourceSpline {
  curve::Spline spline;
  std::optional<curve::ArcLengths> lengths;
};

struct PathOpsPrep::Cache {
  std::mutex mutex;
  std::shared_ptr<const EvaluatedPath> source, result;
  double a = 0, b = 0, offset = 0;
  // apply_curve_ops' own entry, which hits on its sampling's identity alone, and the spline of
  // the last sampling a dash was laid on.
  std::shared_ptr<const EvaluatedPath> curve_source, curve_result;
  double curve_a = 0, curve_b = 0, curve_offset = 0;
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

using SourceSpline = PathOpsPrep::SourceSpline;

std::shared_ptr<const SourceSpline> spline_of(const PathOpsPrep& ops, const EvaluatedPath& source) {
  auto out = std::make_shared<SourceSpline>(SourceSpline{curve::Spline::of(curve::PathD{source.verbs, source.points}), {}});
  if (out->spline.size() && needs_lengths(ops)) out->lengths.emplace(out->spline);
  return out;
}

/// `prepared`: the source's spline, or null to make it here. `by_parameter`: the span a dash is
/// cut to where the trim is not whole, in place of trim_span's (apply_curve_ops).
std::shared_ptr<const EvaluatedPath> compute(const PathOpsPrep& ops, const EvaluatedPath& source,
                                            std::shared_ptr<const SourceSpline> prepared, double a, double b,
                                            double offset, const curve::Span* by_parameter = nullptr) {
  auto out = std::make_shared<EvaluatedPath>();
  if (std::isnan(a) || std::isnan(b)) return out;  // nothing visible, whatever the source
  // Clamped first; then a reversed range is the equal range at its start (C3 V1): drawn and read
  // as at TrimEnd = TrimStart, whatever the source, mode and dash.
  a = std::clamp(a, 0.0, 1.0);
  b = std::max(a, std::clamp(b, 0.0, 1.0));
  const bool recount = ops.dash && ops.manim && ops.dash_length > 0;  // the count is the source's
  if (ops.dash && ops.manim && !recount && ops.manim_dash.count == 0) return out;  // no dashes: likewise
  out->complete = source.complete;
  out->refusal = source.refusal;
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
  if (!(a <= 0 && b >= 1)) span = by_parameter ? std::optional(*by_parameter) : curve::trim_span(spline, l, a, b, ops.mode);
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
  // A prepared source's spline (lift 1): made at prepare, read here unlocked.
  std::shared_ptr<const SourceSpline> spline;
  for (const PathOpsPrep::PreparedSource& p : ops.sources)
    if (p.source == shared) {
      spline = p.spline;
      break;
    }
  auto result = compute(ops, source, std::move(spline), a, b, offset);
  if (ops.cache) {
    std::lock_guard lock(ops.cache->mutex);
    ops.cache->source = shared;  // immutable: kept, not copied
    ops.cache->result = result;
    ops.cache->a = a, ops.cache->b = b, ops.cache->offset = offset;
  }
  return result;
}

double curve_param(double s, double t_min, double t_max) {
  if (t_min == t_max || s <= 0) return t_min;  // the ends are stated, not computed
  if (s >= 1) return t_max;
  const double t = t_min + s * (t_max - t_min);
  return t_min < t_max ? std::clamp(t, t_min, t_max) : std::clamp(t, t_max, t_min);
}

namespace {

/// Where one end of a curve's visible part lies on its sampling (apply_curve_ops): at vertex
/// `vertex`, or, `inside`, at `point` on the chord from vertex - 1 to vertex, `along` of the way.
/// A vertex index of -1 or of the vertex count is before the first or past the last vertex.
struct CurveEnd {
  std::ptrdiff_t vertex = 0;
  bool inside = false;
  std::array<double, 2> point{};
  double along = 0;
  /// Its place in the vertices' order, a chord's inside between its two vertices.
  std::ptrdiff_t order() const { return inside ? 2 * vertex - 1 : 2 * vertex; }
};

/// The two ends of the curve over [ta, tb] (ta before tb in the range's direction) on a sampling
/// of `n` vertices whose parameters are `params` (apply_curve_ops' contract). `single` where the
/// visible part is one point, at vertex `from.vertex`.
struct CurveCut {
  CurveEnd from, to;
  bool single = false;
};

CurveCut cut_ends(const EvaluatedPath& path, const std::vector<double>& params, bool descending, double ta,
                  double tb, const CurveContext& context) {
  const std::ptrdiff_t n = std::ptrdiff_t(params.size());
  auto run_start = [&](std::ptrdiff_t k) { return path.verbs[std::size_t(k)] == std::uint8_t(S::PathVerb::MoveTo); };
  // The parameters in the range's own direction ascend along the vertices.
  auto before = [descending](double x, double y) { return descending ? y < x : x < y; };
  // The chord's point nearest the curve's at t (the chord from vertex k - 1 to k).
  auto on_chord = [&](std::ptrdiff_t k, double t) {
    CurveEnd e{k, true, {}, 0};
    const double* a = &path.points[std::size_t(2 * (k - 1))];
    const double* b = &path.points[std::size_t(2 * k)];
    const double dx = b[0] - a[0], dy = b[1] - a[1], l2 = dx * dx + dy * dy;
    const std::array<double, 2> q = context.at(t);
    if (std::isfinite(q[0]) && std::isfinite(q[1])) {
      if (l2 > 0) e.along = std::clamp(((q[0] - a[0]) * dx + (q[1] - a[1]) * dy) / l2, 0.0, 1.0);
    } else {  // not finite inside a certified chord only by overflow: its share of the chord's parameters
      const double t0 = params[std::size_t(k - 1)], t1 = params[std::size_t(k)];
      e.along = t1 != t0 ? std::clamp((t - t0) / (t1 - t0), 0.0, 1.0) : 0.0;
    }
    e.point = {a[0] + e.along * dx, a[1] + e.along * dy};
    return e;
  };
  CurveCut cut;
  // The start: the first vertex at or after ta.
  const std::ptrdiff_t k = std::lower_bound(params.begin(), params.end(), ta, before) - params.begin();
  if (k == n || params[std::size_t(k)] == ta || k == 0 || run_start(k))
    cut.from = {k};  // on a vertex, or in a break: the first point of the piece after it
  else
    cut.from = on_chord(k, ta);
  // The end: the last vertex at or before tb.
  const std::ptrdiff_t j = (std::upper_bound(params.begin(), params.end(), tb, before) - params.begin()) - 1;
  if (j < 0 || params[std::size_t(j)] == tb || j == n - 1 || run_start(j + 1))
    cut.to = {j};  // on a vertex, or in a break: the last point of the piece before it
  else
    cut.to = on_chord(j + 1, tb);
  if (cut.from.order() > cut.to.order()) {  // both in one break: the point that ends the piece before it
    cut.single = true;
    cut.from = {cut.to.vertex >= 0 ? cut.to.vertex : cut.from.vertex};
  } else if (!cut.from.inside && !cut.to.inside && cut.from.vertex == cut.to.vertex) {
    cut.single = true;
  }
  return cut;
}

/// The undashed visible part (apply_curve_ops' contract).
std::shared_ptr<const EvaluatedPath> undashed_cut(const EvaluatedPath& path, const CurveCut& cut) {
  auto out = std::make_shared<EvaluatedPath>();
  out->complete = path.complete;
  out->refusal = path.refusal;
  auto put = [&](S::PathVerb verb, const double* xy) {
    const double x = xy[0], y = xy[1];  // read first: `xy` may point into out->points
    out->verbs.push_back(std::uint8_t(verb));
    out->points.push_back(x);
    out->points.push_back(y);
  };
  auto vertex = [&](std::ptrdiff_t k) { return &path.points[std::size_t(2 * k)]; };
  if (cut.single) {  // a subpath of coincident points, as a path's trim gives at equal ends
    put(S::PathVerb::MoveTo, vertex(cut.from.vertex));
    put(S::PathVerb::LineTo, vertex(cut.from.vertex));
    return out;
  }
  std::ptrdiff_t first = cut.from.vertex;
  if (cut.from.inside) {
    put(S::PathVerb::MoveTo, cut.from.point.data());
  } else {
    put(S::PathVerb::MoveTo, vertex(first));
    ++first;
  }
  const std::ptrdiff_t last = cut.to.inside ? cut.to.vertex - 1 : cut.to.vertex;
  for (std::ptrdiff_t k = first; k <= last; ++k) {
    const auto verb = S::PathVerb(path.verbs[std::size_t(k)]);
    // A start on a piece's last vertex leaves that piece one point: written twice, as equal ends are.
    if (verb == S::PathVerb::MoveTo && out->verbs.size() == 1) put(S::PathVerb::LineTo, &out->points[0]);
    put(verb, vertex(k));
  }
  if (cut.to.inside) put(S::PathVerb::LineTo, cut.to.point.data());
  // An end on a piece's first vertex leaves that piece one point: likewise.
  if (out->verbs.back() == std::uint8_t(S::PathVerb::MoveTo))
    put(S::PathVerb::LineTo, &out->points[out->points.size() - 2]);
  return out;
}

/// An end as a position on the sampling's spline, whose curves are its chords in order: the
/// chord ending at vertex k is curve (the chords up to k) - 1. A start on a vertex is the start
/// of the chord after it, else the end of the one before; an end the reverse.
curve::CurvePos spline_pos(const EvaluatedPath& path, const CurveEnd& e, bool start) {
  const auto& v = path.verbs;
  const std::ptrdiff_t n = std::ptrdiff_t(v.size());
  auto line = [&](std::ptrdiff_t k) { return k > 0 && k < n && v[std::size_t(k)] == std::uint8_t(S::PathVerb::LineTo); };
  auto chord = [&](std::ptrdiff_t k) {  // the curve index of the chord ending at vertex k
    return std::uint32_t(std::count(v.begin() + 1, v.begin() + k + 1, std::uint8_t(S::PathVerb::LineTo)) - 1);
  };
  if (e.inside) return {chord(e.vertex), e.along};
  const std::ptrdiff_t k = e.vertex;
  if (start ? line(k + 1) : line(k)) return start ? curve::CurvePos{chord(k + 1), 0} : curve::CurvePos{chord(k), 1};
  if (start ? line(k) : line(k + 1)) return start ? curve::CurvePos{chord(k), 1} : curve::CurvePos{chord(k + 1), 0};
  // A vertex no chord meets: the nearest chord's end beside it, in the direction of the part.
  for (std::ptrdiff_t m = k + 1; start && m < n; ++m)
    if (line(m)) return {chord(m), 0};
  for (std::ptrdiff_t m = k; m > 0; --m)
    if (line(m)) return {chord(m), 1};
  for (std::ptrdiff_t m = k + 1; m < n; ++m)
    if (line(m)) return {chord(m), 0};
  return {};
}

}  // namespace

std::shared_ptr<const EvaluatedPath> apply_curve_ops(const PathOpsPrep& ops, const CurveSampling& sampling,
                                                     const CurveContext& context, const EvaluatedNode& node) {
  if (draws_as_source(ops, node)) return sampling.path;
  const EvaluatedPath& path = *sampling.path;
  const double a = node[S::PropertyId::TrimStart][0], b = node[S::PropertyId::TrimEnd][0];
  const double offset = ops.dash ? node[S::PropertyId::DashOffset][0] : 0.0;
  std::shared_ptr<const SourceSpline> spline;
  if (ops.cache) {
    std::lock_guard lock(ops.cache->mutex);
    const auto& c = *ops.cache;
    // The same sampling object only (CurveSampling): never one of equal bytes.
    if (c.curve_result && c.curve_source == sampling.path && same_bits(c.curve_a, a) && same_bits(c.curve_b, b) &&
        same_bits(c.curve_offset, offset))
      return c.curve_result;
    if (c.spline_source == sampling.path) spline = c.spline;
  }
  std::shared_ptr<const EvaluatedPath> result;
  const bool empty = std::isnan(a) || std::isnan(b);  // nothing visible, as apply_path_ops'
  // Clamped first; then a reversed range is the equal range at its start (C3 V1), as compute's.
  const double sa = std::clamp(a, 0.0, 1.0), sb = std::max(sa, std::clamp(b, 0.0, 1.0));
  const double ta = curve_param(sa, sampling.t_min, sampling.t_max);
  const double tb = curve_param(sb, sampling.t_min, sampling.t_max);
  const bool descending = sampling.t_max < sampling.t_min;
  if (empty) {
    result = std::make_shared<EvaluatedPath>();
  } else if ((!path.complete && !ops.dash) || (sampling.params->empty() && ta == tb)) {
    // The visible range sampled anew (5.5); at equal ends, or on a range of one parameter whose
    // sampling holds no point, the curve's single point there, written twice.
    auto out = std::make_shared<EvaluatedPath>();
    if (ta == tb) {
      const std::array<double, 2> q = context.at(ta);
      if (std::isfinite(q[0]) && std::isfinite(q[1])) {
        out->verbs = {std::uint8_t(S::PathVerb::MoveTo), std::uint8_t(S::PathVerb::LineTo)};
        out->points = {q[0], q[1], q[0], q[1]};
      }
    } else {
      *out = context.sample(ta, tb);
    }
    result = std::move(out);
  } else if (sampling.params->empty()) {  // no point to cut: the sampling as it is (every point not finite)
    result = sampling.path;
  } else {
    const CurveCut cut = cut_ends(path, *sampling.params, descending, ta, tb, context);
    if (!ops.dash) {
      result = undashed_cut(path, cut);
    } else {
      if (!spline) spline = spline_of(ops, path);
      const curve::CurvePos from = spline_pos(path, cut.from, true);
      curve::CurvePos to = cut.single ? from : spline_pos(path, cut.to, false);
      if (to < from) to = from;  // two ends inside one chord whose nearest points cross
      const curve::Span span{from, to};
      result = compute(ops, path, spline, sa, sb, offset, &span);
    }
  }
  if (ops.cache) {
    std::lock_guard lock(ops.cache->mutex);
    ops.cache->curve_source = sampling.path;  // held, so its address names it while the entry lives
    ops.cache->curve_result = result;
    ops.cache->curve_a = a, ops.cache->curve_b = b, ops.cache->curve_offset = offset;
    if (spline) ops.cache->spline_source = sampling.path, ops.cache->spline = spline;
  }
  return result;
}

void prepare_ops_source(PathOpsPrep& ops, std::shared_ptr<const EvaluatedPath> source) {
  if (!ops.any || !source) return;
  auto spline = spline_of(ops, *source);
  ops.sources.push_back({std::move(source), std::move(spline)});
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
  out.refusal = start.refusal;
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
