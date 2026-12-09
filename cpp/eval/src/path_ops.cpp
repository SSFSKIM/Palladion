#include "palladion/eval/path_ops.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <mutex>
#include <stdexcept>

#include "palladion/eval/validate.h"

namespace palladion::eval {

namespace S = schema;

namespace {

bool invalid(ir::Diagnostics& d, std::string message, std::uint64_t node_id) {
  d.add(ir::code("PACKAGE_INVALID"), std::move(message)).node_id = node_id;
  return false;
}

constexpr std::uint32_t kMaxManimDashes = std::uint32_t(1) << 20;  // curve::manim_dashes' limit

// Only the representation the dash uses is read: a nonempty pattern, else Manim's count and ratio.
std::string dash_problem(const S::Dash& dash) {
  if (const auto* p = dash.pattern(); p && p->size()) {
    for (double v : *p)
      if (!std::isfinite(v) || v < 0) return "its dash pattern holds a length that is negative or not finite";
    return {};
  }
  if (!std::isfinite(dash.ratio())) return "its dash ratio is not finite";
  if (dash.count() > kMaxManimDashes) return "its dash count is above 2^20";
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
  if (const auto* tracks = comp->tracks())
    for (std::uint32_t t = 0; t < tracks->size(); ++t)
      if (const auto* clips = tracks->Get(t)->clips())
        for (std::uint32_t c = 0; c < clips->size(); ++c)
          if (clips->Get(c)->content_type() == S::ClipContent::WarpClip)
            ok = unimplemented(d, "track " + std::to_string(t) + ", clip " + std::to_string(c) +
                                      ": a WarpClip is not evaluated yet (C3 V2, M3)") && ok;
  return ok;
}

struct PathOpsPrep::Cache {
  std::mutex mutex;
  std::shared_ptr<const EvaluatedPath> source, result;
  double a = 0, b = 0, offset = 0;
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
    }
  }
  out.any = out.dash || trim_set || tracked;
  if (out.any) out.cache = std::make_shared<PathOpsPrep::Cache>();
  return true;
}

namespace {

std::shared_ptr<const EvaluatedPath> compute(const PathOpsPrep& ops, const EvaluatedPath& source, double a, double b,
                                            double offset) {
  auto out = std::make_shared<EvaluatedPath>();
  if (std::isnan(a) || std::isnan(b) || b < a) return out;  // nothing visible, whatever the source
  if (ops.dash && ops.manim && ops.manim_dash.count == 0) return out;  // no dashes: likewise
  out->complete = source.complete;
  curve::PathD path{source.verbs, source.points};
  if (!ops.dash) {
    curve::PathD t = curve::trim(path, a, b, ops.mode);
    out->verbs = std::move(t.verbs);
    out->points = std::move(t.points);
    return out;
  }
  const curve::Spline spline = curve::Spline::of(path);
  if (spline.size() == 0) {
    *out = source;
    return out;
  }
  std::optional<curve::Span> span;
  const bool need_lengths = ops.mode == curve::TrimMode::ArcLength || !ops.manim || ops.manim_dash.equal_lengths;
  std::optional<curve::ArcLengths> lengths;
  if (need_lengths) lengths.emplace(spline);
  const curve::ArcLengths* l = lengths ? &*lengths : nullptr;
  if (!(a <= 0 && b >= 1)) span = curve::trim_span(spline, l, a, b, ops.mode);
  try {
    std::vector<curve::Dash> dashes;
    if (ops.manim) {
      curve::ManimDash d = ops.manim_dash;
      d.offset = std::isfinite(offset) ? offset : 0;
      dashes = curve::manim_dashes(spline, l, d);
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
  auto result = compute(ops, source, a, b, offset);
  if (ops.cache) {
    std::lock_guard lock(ops.cache->mutex);
    ops.cache->source = shared;  // immutable: kept, not copied
    ops.cache->result = result;
    ops.cache->a = a, ops.cache->b = b, ops.cache->offset = offset;
  }
  return result;
}

EvaluatedPath evaluated_path(const S::PathData& data) {
  EvaluatedPath p;
  if (data.verbs()) p.verbs.assign(data.verbs()->begin(), data.verbs()->end());
  if (data.points()) p.points.assign(data.points()->begin(), data.points()->end());
  return p;
}

EvaluatedPath apply_warp(const EvaluatedPath&, const Mat4&, const WarpMap&, bool) { return {}; }

}  // namespace palladion::eval
