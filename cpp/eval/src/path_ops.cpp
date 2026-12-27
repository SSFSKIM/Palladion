#include "palladion/eval/path_ops.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <mutex>
#include <optional>
#include <stdexcept>

#include "palladion/curve/spline.h"
#include "palladion/curve/warp.h"
#include "palladion/eval/reads.h"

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

// Bit equality: a cached result is served only for inputs that yield the same bytes.
bool same_bits(double x, double y) { return std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(y); }
template <class T>
bool same_bits(const std::vector<T>& x, const std::vector<T>& y) {
  return x.size() == y.size() && (x.empty() || std::memcmp(x.data(), y.data(), x.size() * sizeof(T)) == 0);
}

}  // namespace

bool check_path_ops(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  bool ok = true;
  const S::Composition* comp = pkg.composition();
  if (!comp) return true;
  if (const auto* nodes = comp->nodes())
    for (std::uint32_t i = 0; i < nodes->size(); ++i) {
      const auto check = [&](const S::Dash* dash, const std::string& whose) {
        if (const std::string why = dash ? dash_problem(*dash) : std::string{}; !why.empty())
          ok = invalid(d, "node " + std::to_string(i) + ": " + whose + why, nodes->Get(i)->id()) && ok;
      };
      if (const S::Path2D* path = nodes->Get(i)->kind_as_Path2D()) check(path->dash(), "");
      if (const auto* alternates = alternates_of(*nodes->Get(i)))
        for (std::uint32_t k = 0; k < alternates->size(); ++k)
          if (const S::PathLook* look = alternates->Get(k)->look())
            check(look->dash(), "its alternate " + std::to_string(k + 1) + "'s look: ");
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

bool prepare_path_ops(const PathOpsSpec& spec, const S::Node& node, bool tracked, PathOpsPrep& out,
                      const std::string& node_name, ir::Diagnostics& diagnostics) {
  out = {};
  if (const std::string why = spec.dash ? dash_problem(*spec.dash) : std::string{}; !why.empty())
    return invalid(diagnostics, node_name + ": " + why, node.id());
  out.mode = spec.mode == S::TrimMode::ArcLength ? curve::TrimMode::ArcLength : curve::TrimMode::Proportion;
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

/// `part`, made from `source`, is as near the curve as `source` is.
void as_complete_as(const EvaluatedPath& source, EvaluatedPath& part) {
  part.complete = source.complete;
  part.refusal = source.refusal;
  part.loose = source.loose;
}
/// A part with no line of a curve that is drawn is nothing to draw, and that is what it should be.
void settle_empty(const EvaluatedPath& source, EvaluatedPath& part) {
  if (source.drawable() && !source.loose.nothing && !part.joined()) part.complete = true;
}

std::shared_ptr<const SourceSpline> spline_of(const PathOpsPrep& ops, const EvaluatedPath& source) {
  auto out = std::make_shared<SourceSpline>(SourceSpline{
      curve::Spline::of(path_d(source),
                        source.pieces ? std::span<const std::uint32_t>(*source.pieces) : std::span<const std::uint32_t>()),
      {}});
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
  as_complete_as(source, *out);
  if (!ops.dash && a <= 0 && b >= 1) {  // curve::trim's whole range: the path itself
    out->verbs = source.verbs;
    out->points = source.points;
    out->pieces = source.pieces;
    out->widths = source.widths;
    return out;
  }
  if (!prepared) prepared = spline_of(ops, source);
  const curve::Spline& spline = prepared->spline;
  if (!ops.dash) {  // curve::trim, on the spline made once
    if (spline.size() == 0) {
      out->verbs = source.verbs;
      out->points = source.points;
      out->widths = source.widths;
      return out;
    }
    const auto span = curve::trim_span(spline, prepared->lengths ? &*prepared->lengths : nullptr, a, b, ops.mode);
    curve::PathD t;
    std::vector<std::uint32_t> pieces;
    spline.extract(span->from, span->to, t, source.pieces ? &pieces : nullptr);
    take(*out, std::move(t));
    if (source.pieces) out->pieces = std::make_shared<const std::vector<std::uint32_t>>(std::move(pieces));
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
    take(*out, std::move(drawn));
    settle_empty(source, *out);
  } catch (const std::length_error&) {
    out->verbs.clear();
    out->points.clear();
    out->complete = false;
    out->refusal = EvaluatedPath::Refusal::Dashes;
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
                                c.source->pieces == source.pieces &&
                                same_bits(c.source->widths, source.widths) &&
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

/// A sampling's vertices, one a verb: the point a verb ends at, and the control points before it.
class Vertices {
 public:
  explicit Vertices(const EvaluatedPath& path) : path_(path) {
    if (path.points.size() == 2 * path.verbs.size()) return;  // chords alone
    at_.reserve(path.verbs.size());
    std::size_t end = 0;
    for (std::uint8_t v : path.verbs) at_.push_back((end += v == std::uint8_t(S::PathVerb::CubicTo) ? 6 : 2) - 2);
  }
  const double* operator()(std::ptrdiff_t k) const {
    return path_.points.data() + (at_.empty() ? std::size_t(2 * k) : at_[std::size_t(k)]);
  }
  bool curved(std::ptrdiff_t k) const { return path_.verbs[std::size_t(k)] == std::uint8_t(S::PathVerb::CubicTo); }
  /// The point at share t of the cubic that ends at vertex k, and its derivative there.
  std::array<std::array<double, 2>, 2> knot(std::ptrdiff_t k, double t) const {
    const double *p = (*this)(k - 1), *q = (*this)(k) - 4, u = 1 - t;
    std::array<std::array<double, 2>, 2> out;
    for (int j = 0; j < 2; ++j) {
      const double a = p[j], b = q[j], c = q[2 + j], d = q[4 + j];
      out[0][j] = u * u * u * a + 3 * u * u * t * b + 3 * u * t * t * c + t * t * t * d;
      out[1][j] = 3 * (u * u * (b - a) + 2 * u * t * (c - b) + t * t * (d - c));
    }
    return out;
  }
  /// The part of it from share a to share b: four points.
  std::array<double, 8> part(std::ptrdiff_t k, double a, double b) const {
    const double *p = (*this)(k - 1), *q = (*this)(k) - 4;
    const auto at = [&](int i, int j) { return i == 0 ? p[j] : q[2 * (i - 1) + j]; };
    const auto mix = [](double x, double y, double t) { return t == 0 ? x : t == 1 ? y : x + (y - x) * t; };
    const auto blossom = [&](int j, double t0, double t1, double t2) {
      const double x = mix(at(0, j), at(1, j), t0), y = mix(at(1, j), at(2, j), t0), z = mix(at(2, j), at(3, j), t0);
      return mix(mix(x, y, t1), mix(y, z, t1), t2);
    };
    std::array<double, 8> out;
    for (int j = 0; j < 2; ++j)
      out[j] = blossom(j, a, a, a), out[2 + j] = blossom(j, a, a, b), out[4 + j] = blossom(j, a, b, b), out[6 + j] = blossom(j, b, b, b);
    return out;
  }

 private:
  const EvaluatedPath& path_;
  std::vector<std::size_t> at_;
};

/// Where one end of a curve's visible part lies on its sampling (apply_curve_ops): at vertex
/// `vertex`, or, `inside`, at `point` on the chord or cubic from vertex - 1 to vertex, `along` of the way.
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

CurveCut cut_ends(const EvaluatedPath& path, const Vertices& vertex, const std::vector<double>& params, bool descending,
                  double ta, double tb, const CurveContext& context) {
  const std::ptrdiff_t n = std::ptrdiff_t(params.size());
  auto run_start = [&](std::ptrdiff_t k) { return path.verbs[std::size_t(k)] == std::uint8_t(S::PathVerb::MoveTo); };
  // The parameters in the range's own direction ascend along the vertices.
  auto before = [descending](double x, double y) { return descending ? y < x : x < y; };
  // The chord's, or the cubic's, point nearest the curve's at t (from vertex k - 1 to k).
  auto on_chord = [&](std::ptrdiff_t k, double t) {
    CurveEnd e{k, true, {}, 0};
    if (vertex.curved(k)) {
      const double t0 = params[std::size_t(k - 1)], t1 = params[std::size_t(k)];
      e.along = std::clamp((t - t0) / (t1 - t0), 0.0, 1.0);
      // On a steep run the two are as near as the tolerance, but not at the same share: from that one,
      // Newton's steps to the foot of the perpendicular, each as far as it comes nearer (beside a cusp the
      // slope is next to nothing, and a whole step goes anywhere).
      const std::array<double, 2> q = context.at(t);
      if (std::isfinite(q[0]) && std::isfinite(q[1])) {
        const auto gap = [&](double along) {
          const auto at = vertex.knot(k, along)[0];
          return std::hypot(q[0] - at[0], q[1] - at[1]);
        };
        double nearest = gap(e.along), step = 1;
        for (int i = 0; i < 8 && std::abs(step) > 1e-12; ++i) {
          const auto [at, slope] = vertex.knot(k, e.along);
          const double l2 = slope[0] * slope[0] + slope[1] * slope[1];
          if (!(l2 > 0)) break;
          step = std::clamp(e.along + ((q[0] - at[0]) * slope[0] + (q[1] - at[1]) * slope[1]) / l2, 0.0, 1.0) - e.along;
          double off = gap(e.along + step);
          for (int h = 0; h < 12 && !(off < nearest); ++h) off = gap(e.along + (step *= 0.5));
          if (!(off < nearest)) break;
          e.along += step, nearest = off;
        }
      }
      e.point = vertex.knot(k, e.along)[0];
      return e;
    }
    const double *a = vertex(k - 1), *b = vertex(k);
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
std::shared_ptr<const EvaluatedPath> undashed_cut(const EvaluatedPath& path, const Vertices& vertex, const CurveCut& cut) {
  auto out = std::make_shared<EvaluatedPath>();
  as_complete_as(path, *out);
  auto put = [&](S::PathVerb verb, const double* xy) {
    const double x = xy[0], y = xy[1];  // read first: `xy` may point into out->points
    out->verbs.push_back(std::uint8_t(verb));
    out->points.push_back(x);
    out->points.push_back(y);
  };
  // The cubic that ends at vertex k, from its share a to its share b.
  auto cubic = [&](std::ptrdiff_t k, double a, double b) {
    const auto part = vertex.part(k, a, b);
    out->verbs.push_back(std::uint8_t(S::PathVerb::CubicTo));
    out->points.insert(out->points.end(), part.begin() + 2, part.end());
  };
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
    if (verb == S::PathVerb::CubicTo) cubic(k, cut.from.inside && k == first ? cut.from.along : 0, 1);
    else put(verb, vertex(k));
  }
  const bool one = cut.from.inside && cut.from.vertex == cut.to.vertex;
  if (cut.to.inside && vertex.curved(cut.to.vertex) && !(one && cut.from.along == cut.to.along))
    cubic(cut.to.vertex, one ? cut.from.along : 0, cut.to.along);
  else if (cut.to.inside)
    put(S::PathVerb::LineTo, cut.to.point.data());
  // An end on a piece's first vertex leaves that piece one point: likewise.
  if (out->verbs.back() == std::uint8_t(S::PathVerb::MoveTo))
    put(S::PathVerb::LineTo, &out->points[out->points.size() - 2]);
  return out;
}

/// An end as a position on the sampling's spline, whose curves are its chords and cubics in order: the
/// chord ending at vertex k is curve (the chords up to k) - 1. A start on a vertex is the start
/// of the chord after it, else the end of the one before; an end the reverse.
curve::CurvePos spline_pos(const EvaluatedPath& path, const CurveEnd& e, bool start) {
  const auto& v = path.verbs;
  const std::ptrdiff_t n = std::ptrdiff_t(v.size());
  auto line = [&](std::ptrdiff_t k) { return k > 0 && k < n && v[std::size_t(k)] != std::uint8_t(S::PathVerb::MoveTo); };
  auto chord = [&](std::ptrdiff_t k) {  // the curve index of the chord ending at vertex k
    return std::uint32_t(k - std::count(v.begin() + 1, v.begin() + k + 1, std::uint8_t(S::PathVerb::MoveTo)) - 1);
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
  } else if (!path.complete && !path.joined() && ta != tb) {
    result = sampling.path;  // no part of it is a line either
  } else if ((!path.complete && !ops.dash) || (sampling.params->empty() && ta == tb)) {
    // The visible range sampled anew (5.5); at equal ends, or on a range of one parameter whose
    // sampling holds no point, the curve's single point there, written twice.
    auto out = std::make_shared<EvaluatedPath>();
    // Two ends strictly inside one declared gap have no retained range to resample.
    // Prefer its exact preceding endpoint even if the whole search ran out before
    // reaching it. If undefined, use the nearest sampled piece in traversal order.
    const auto cuts = sampling.cuts;
    const auto edge = std::lower_bound(cuts.begin(), cuts.end(), std::min(ta, tb));
    const bool in_gap = edge != cuts.end() && (edge - cuts.begin()) % 2 && std::max(ta, tb) < *edge;
    if (in_gap || ta == tb) {
      auto q = context.at(in_gap ? (descending ? *edge : edge[-1]) : ta);
      if (in_gap && !(std::isfinite(q[0]) && std::isfinite(q[1])) && !sampling.params->empty()) {
        const Vertices vertex(path);
        const double* v = vertex(cut_ends(path, vertex, *sampling.params, descending, ta, tb, context).from.vertex);
        q = {v[0], v[1]};
      }
      if (std::isfinite(q[0]) && std::isfinite(q[1])) {
        out->verbs = {std::uint8_t(S::PathVerb::MoveTo), std::uint8_t(S::PathVerb::LineTo)};
        out->points = {q[0], q[1], q[0], q[1]};
      }
    } else {
      *out = context.sample(ta, tb);
    }
    // A part that does not resolve either is cut from the whole curve's line, below: a reveal then
    // uncovers the line that stays when it is over, not one that differs in every frame.
    if (out->complete) result = std::move(out);
  }
  if (!result && sampling.params->empty()) {  // no point to cut: the sampling as it is (every point not finite)
    result = sampling.path;
  } else if (!result) {
    const Vertices vertex(path);
    const CurveCut cut = cut_ends(path, vertex, *sampling.params, descending, ta, tb, context);
    if (!ops.dash) {
      result = undashed_cut(path, vertex, cut);
    } else {
      if (!spline) spline = spline_of(ops, path);
      const curve::CurvePos from = spline_pos(path, cut.from, true);
      curve::CurvePos to = cut.single ? from : spline_pos(path, cut.to, false);
      if (to < from) to = from;  // two ends inside one chord whose nearest points cross
      const curve::Span span{from, to};
      result = compute(ops, path, spline, sa, sb, offset, &span);
      if (!result->complete && ta == tb) {  // one point shows nothing of how the curve runs
        auto point = std::make_shared<EvaluatedPath>(*result);
        point->complete = true, point->loose = {};
        result = std::move(point);
      }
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

curve::PathD path_d(const EvaluatedPath& path) {
  curve::PathD out{path.verbs, path.points};
  if (!path.widths.empty()) out.carries = curve::bit(curve::Number::Width), out.numbers = path.widths;
  return out;
}

void take(EvaluatedPath& to, curve::PathD&& path) {
  to.verbs = std::move(path.verbs);
  to.points = std::move(path.points);
  to.widths = std::move(path.numbers);
}

double widest(const S::PathData& data) {
  double most = 1;
  if (data.widths())
    for (const float w : *data.widths()) most = std::max(most, double(w));
  return most;
}

double widest(std::span<const double> widths) {
  double most = 1;
  for (const double w : widths) most = std::max(most, w);
  return most;
}

EvaluatedPath evaluated_path(const S::PathData& data) {
  EvaluatedPath p;
  if (data.verbs()) p.verbs.assign(data.verbs()->begin(), data.verbs()->end());
  if (data.points()) p.points.assign(data.points()->begin(), data.points()->end());
  if (data.widths()) p.widths.assign(data.widths()->begin(), data.widths()->end());
  return p;
}

namespace {

// curve::warp_batch's close test (numpy.isclose with Manim's tolerance for point equality).
bool warp_close(double a, double b) { return std::fabs(a - b) <= 1e-6 + 1e-5 * std::fabs(b); }

// The path raised to cubics as curve::warp_batch (curve/warp.cpp) raises it, operation for
// operation, in the path's own units: lines and quadratics to cubics, the line a close draws to
// a cubic, a move owed to drawing after a close, a lone move kept, a close of no subpath dropped.
// So each control point it gives pairs with the point curve::warp gives in its place.
// `closes(sx, sy, cx, cy)` is warp_batch's test of whether the subpath ends at its start, which
// warp_batch takes in the coordinates it warps in: given those, the raise has warp_batch's verbs.
template <class Closes>
curve::PathD raised_to_cubics(const curve::PathD& path, const Closes& closes) {
  using curve::Verb;
  curve::PathD out;
  out.carries = path.carries;
  const std::size_t each = std::size_t(path.each());
  std::vector<double> start(each), at(each), to(each);  // the numbers at the subpath's start and at the pen
  double sx = 0, sy = 0, cx = 0, cy = 0;
  bool open = false, moved = false;
  std::size_t k = 0;
  auto owed_move = [&] {
    if (!moved) return;
    out.verbs.push_back(std::uint8_t(Verb::Move));
    out.points.insert(out.points.end(), {sx, sy});
    out.numbers.insert(out.numbers.end(), start.begin(), start.end());
    moved = false;
  };
  // The numbers of the cubic the pen is to draw through those of `points` points, or back to the start with none.
  auto number = [&](std::size_t points) {
    if (each == 0) return;
    if (!open) sx = cx, sy = cy, start = at, open = true, moved = true;
    owed_move();
    const double* n = points ? path.numbers.data() + k / 2 * each : start.data();
    for (const int which : {1, 2, 3})
      for (std::size_t j = 0; j < each; ++j) {
        const double from = at[j], q = n[j], last = n[(points ? points - 1 : 0) * each + j];
        out.numbers.push_back(points == 3    ? n[std::size_t(which - 1) * each + j]
                              : which == 3   ? last
                              : points == 2  ? ((which == 1 ? from : last) + q + q) / 3
                              : which == 1   ? (from + from + last) / 3
                                             : (from + last + last) / 3);
        to[j] = last;
      }
    at = to;
  };
  auto draw = [&](double ax, double ay, double bx, double by, double ex, double ey) {
    if (!open) sx = cx, sy = cy, open = true, moved = true;
    owed_move();
    out.verbs.push_back(std::uint8_t(Verb::Cubic));
    out.points.insert(out.points.end(), {ax, ay, bx, by, ex, ey});
    cx = ex, cy = ey;
  };
  for (std::uint8_t v : path.verbs) {
    const double* p = path.points.data() + k;
    switch (Verb(v)) {
      case Verb::Move:
        owed_move();
        sx = cx = p[0], sy = cy = p[1];
        for (std::size_t j = 0; j < each; ++j) start[j] = at[j] = path.numbers[k / 2 * each + j];
        open = moved = true;
        k += 2;
        break;
      case Verb::Line:
        number(1);
        draw((cx + cx + p[0]) / 3, (cy + cy + p[1]) / 3, (cx + p[0] + p[0]) / 3, (cy + p[1] + p[1]) / 3, p[0], p[1]);
        k += 2;
        break;
      case Verb::Quad:
        number(2);
        draw((cx + p[0] + p[0]) / 3, (cy + p[1] + p[1]) / 3, (p[0] + p[0] + p[2]) / 3, (p[1] + p[1] + p[3]) / 3, p[2],
             p[3]);
        k += 4;
        break;
      case Verb::Cubic:
        number(3);
        draw(p[0], p[1], p[2], p[3], p[4], p[5]);
        k += 6;
        break;
      case Verb::Close:
        if (!open) break;
        owed_move();
        if (!closes(sx, sy, cx, cy)) {
          number(0);
          draw((cx + cx + sx) / 3, (cy + cy + sy) / 3, (cx + sx + sx) / 3, (cy + sy + sy) / 3, sx, sy);
        }
        at = start;
        out.verbs.push_back(std::uint8_t(Verb::Close));
        cx = sx, cy = sy;
        open = false;
        break;
    }
  }
  owed_move();
  return out;
}

/// `start`'s pieces for the verbs a warp gives it: the line a close drew is a segment there, a curve by itself.
std::shared_ptr<const std::vector<std::uint32_t>> warped_pieces(const EvaluatedPath& start,
                                                                const std::vector<std::uint8_t>& warped) {
  if (!start.pieces) return nullptr;
  const auto is = [&](std::size_t k, curve::Verb v) { return k < warped.size() && warped[k] == std::uint8_t(v); };
  auto out = std::make_shared<std::vector<std::uint32_t>>();
  std::size_t at = 0, cut = 0;
  std::uint32_t left = 0;
  bool open = false;  // as curve::warp has it: a close of no open subpath is dropped
  for (std::uint8_t v : start.verbs) {
    const bool close = curve::Verb(v) == curve::Verb::Close;
    if (close && !open) continue;
    open = !close;
    if (curve::Verb(v) == curve::Verb::Move) continue;
    while (is(at, curve::Verb::Move)) ++at;
    if (close) {
      if (is(at, curve::Verb::Cubic)) out->push_back(1), ++at;
      if (is(at, curve::Verb::Close)) ++at;
      continue;
    }
    if (left == 0) out->push_back(left = (*start.pieces)[cut++]);
    --left, ++at;
  }
  return out;
}

}  // namespace

EvaluatedPath apply_warp(const EvaluatedPath& start, const Mat4& m, const WarpMap& map, bool smooth_handles) {
  // The 2D affine of the node's transform into its embedding, the x and y rows of the matrix
  // (scene_impl.h's affine2): X = a x + c y + e, Y = b x + d y + f.
  const double a = m[0], b = m[1], c = m[4], d = m[5], e = m[12], f = m[13];
  const double det = a * d - b * c;
  // σ1 ≥ σ2, the singular values of the linear part [[a, c], [b, d]], in closed form: σ1 = Q + R,
  // and σ2 = |det| / σ1 (as accurate as det, where Q − R would cancel). The rule compares them as
  // computed here, so a frame near σ2 = τ σ1, within their rounding, may fall on either side, as at
  // any hard threshold. For frame entries within float's range (the draw narrows the frame to float)
  // det and σ1 are finite; a frame for which either overflows takes the raised start path (before
  // the rule, a frame whose determinant overflowed gave no geometry).
  const double he = (a + d) / 2, hf = (a - d) / 2, hg = (b + c) / 2, hh = (b - c) / 2;
  const double s1 = std::sqrt(he * he + hh * hh) + std::sqrt(hf * hf + hg * hg);
  const bool finite = std::isfinite(a) && std::isfinite(b) && std::isfinite(c) && std::isfinite(d) &&
                      std::isfinite(e) && std::isfinite(f) && std::isfinite(det) && std::isfinite(s1);
  const double s2 = finite && s1 > 0 ? std::fabs(det) / s1 : 0;
  constexpr double kTau = 0x1p-20;   // σ2 / σ1 above this: F0's inverse
  constexpr double kTiny = 0x1p-200;  // σ1 below this: no displacement comes back
  EvaluatedPath out;
  as_complete_as(start, out);
  // The map may stretch what lies between the points by any factor.
  if (!start.complete && !start.loose.nothing) out.loose.bound = std::numeric_limits<double>::infinity();
  curve::PathD in = path_d(start);
  if (finite && s2 > kTau * s1) {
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
    take(out, std::move(warped));
    out.pieces = warped_pieces(start, out.verbs);
    return out;
  }
  (void)curve::Spline::of(in);  // the path's own checks, as curve::warp makes them
  // Rank 1 or less. The start path raised to cubics in local units, the raise of curve::warp,
  // whose points pair one to one with those the warp gives.
  if (!finite || s1 < kTiny) {
    // No way into the embedding that keeps a displacement: the raised start path (G = 0).
    curve::PathD q = raised_to_cubics(
        in, [](double sx, double sy, double cx, double cy) { return warp_close(sx, cx) && warp_close(sy, cy); });
    take(out, std::move(q));
    out.pieces = warped_pieces(start, out.verbs);
    return out;
  }
  // The close test where curve::warp takes it, on the embedded points, so the verbs agree.
  curve::PathD q = raised_to_cubics(in, [&](double sx, double sy, double cx, double cy) {
    return warp_close(a * sx + c * sy + e, a * cx + c * cy + e) && warp_close(b * sx + d * sy + f, b * cx + d * cy + f);
  });
  curve::PathD emb = q;
  for (std::size_t k = 0; k + 1 < emb.points.size(); k += 2) {
    const double x = emb.points[k], y = emb.points[k + 1];
    emb.points[k] = a * x + c * y + e;
    emb.points[k + 1] = b * x + d * y + f;
  }
  const curve::PathD warped = curve::warp(emb, map, smooth_handles);
  take(out, std::move(q));
  out.pieces = warped_pieces(start, out.verbs);
  if (warped.verbs != out.verbs || warped.points.size() != out.points.size()) return out;  // not reached
  // G = A⁺ of rank 1, v1 u1ᵀ / σ1, as Âᵀ (Â Âᵀ − r² I) / ((1 − r²) σ1) with Â = A / σ1 and
  // r = σ2 / σ1 ≤ τ: the projection onto A's larger singular direction, taken back. Â's entries are
  // at most 1, so nothing overflows or underflows for any finite σ1 ≥ 2^-200.
  const double na = a / s1, nb = b / s1, nc = c / s1, nd = d / s1, r = s2 / s1, r2 = r * r;
  // Â Âᵀ, symmetric: [[na² + nc², na nb + nc nd], [., nb² + nd²]].
  const double m11 = na * na + nc * nc - r2, m12 = na * nb + nc * nd, m22 = nb * nb + nd * nd - r2;
  const double k = 1 / ((1 - r2) * s1);
  // Âᵀ = [[na, nb], [nc, nd]].
  const double gxx = (na * m11 + nb * m12) * k, gxy = (na * m12 + nb * m22) * k;
  const double gyx = (nc * m11 + nd * m12) * k, gyy = (nc * m12 + nd * m22) * k;
  for (std::size_t i = 0; i + 1 < out.points.size(); i += 2) {
    const double dx = warped.points[i] - emb.points[i], dy = warped.points[i + 1] - emb.points[i + 1];
    out.points[i] += gxx * dx + gxy * dy;
    out.points[i + 1] += gyx * dx + gyy * dy;
  }
  return out;
}

}  // namespace palladion::eval
