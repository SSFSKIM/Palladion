#include "palladion/eval/path_ops.h"

#include <cmath>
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

std::string dash_problem(const S::Dash& dash) {
  if (!std::isfinite(dash.ratio())) return "its dash ratio is not finite";
  if (const auto* p = dash.pattern())
    for (double v : *p)
      if (!std::isfinite(v) || v < 0) return "its dash pattern holds a length that is negative or not finite";
  return {};
}

}  // namespace

bool check_path_ops(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  bool ok = true;
  const S::Composition* comp = pkg.composition();
  if (!comp) return true;
  if (const auto* nodes = comp->nodes())
    for (std::uint32_t i = 0; i < nodes->size(); ++i) {
      const S::Path2D* path = nodes->Get(i)->kind_as_Path2D();
      if (!path || !path->dash()) continue;
      if (auto why = dash_problem(*path->dash()); !why.empty())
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
                      const std::string& node_name, std::int32_t, ir::Diagnostics& diagnostics) {
  out = {};
  out.mode = path.trim_mode() == S::TrimMode::ArcLength ? curve::TrimMode::ArcLength : curve::TrimMode::Proportion;
  bool trim_set = false;
  if (const auto* props = node.properties())
    for (const S::Property* p : *props)
      if (p->id() == S::PropertyId::TrimStart || p->id() == S::PropertyId::TrimEnd) trim_set = true;
  if (const S::Dash* dash = path.dash()) {
    if (auto why = dash_problem(*dash); !why.empty()) return invalid(diagnostics, node_name + ": " + why, node.id());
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
  if (!(a <= 0 && b >= 1)) {
    if (std::isnan(a) || std::isnan(b) || b < a) return out;  // nothing visible
  }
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

std::shared_ptr<const EvaluatedPath> apply_path_ops(const PathOpsPrep& ops, const EvaluatedPath& source,
                                                    const EvaluatedNode& node) {
  const double a = node[S::PropertyId::TrimStart][0], b = node[S::PropertyId::TrimEnd][0];
  const double offset = ops.dash ? node[S::PropertyId::DashOffset][0] : 0.0;
  auto same = [](double x, double y) { return x == y || (std::isnan(x) && std::isnan(y)); };
  if (ops.cache) {
    std::lock_guard lock(ops.cache->mutex);
    const auto& c = *ops.cache;
    if (c.result && same(c.a, a) && same(c.b, b) && same(c.offset, offset) && c.source->verbs == source.verbs &&
        c.source->points == source.points && c.source->complete == source.complete)
      return c.result;
  }
  auto result = compute(ops, source, a, b, offset);
  if (ops.cache) {
    std::lock_guard lock(ops.cache->mutex);
    ops.cache->source = std::make_shared<EvaluatedPath>(source);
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
