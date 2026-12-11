// Which evaluation steps vary over a span of time: production's K1.e analysis
// (cpp/eval/src/static_path.cpp, whose functions are file-local), copied so the spike can
// ask it of any span (all time, or one frame to the next) and of packages with a morph,
// which production's plan refuses wholesale (`static_plan.off`). The one addition: a
// morph's style properties (FillColor, FillOpacity, StrokeColor, StrokeOpacity, StrokeWidth)
// read its MorphProgress (Impl::base_value, morph_style), so they vary where it does.
#include <algorithm>
#include <limits>

#include "variance.h"

namespace fv {

namespace {

using Kind = EvalStep::Kind;

struct NodeVaries {
  std::uint32_t properties = 0;
  bool transform = false, paint = false;
  bool any(std::span<const S::PropertyId> ids) const {
    for (S::PropertyId p : ids)
      if (properties & (1u << std::uint32_t(p))) return true;
    return false;
  }
};

constexpr S::PropertyId kTransformProps[] = {S::PropertyId::Translation, S::PropertyId::Rotation,
                                             S::PropertyId::Angle, S::PropertyId::Scale, S::PropertyId::Choice};
constexpr S::PropertyId kPaintProps[] = {S::PropertyId::Visible, S::PropertyId::Opacity, S::PropertyId::StrokeScale};
constexpr S::PropertyId kGeometryProps[] = {S::PropertyId::TrimStart, S::PropertyId::TrimEnd,
                                            S::PropertyId::DashOffset, S::PropertyId::MorphProgress,
                                            S::PropertyId::Geometry, S::PropertyId::Choice};
constexpr S::PropertyId kMorphStyle[] = {S::PropertyId::FillColor, S::PropertyId::FillOpacity,
                                         S::PropertyId::StrokeColor, S::PropertyId::StrokeOpacity,
                                         S::PropertyId::StrokeWidth};

struct Span {
  std::int64_t t0 = std::numeric_limits<std::int64_t>::min();
  std::int64_t t1 = std::numeric_limits<std::int64_t>::max();
  bool all() const {
    return t0 == std::numeric_limits<std::int64_t>::min() && t1 == std::numeric_limits<std::int64_t>::max();
  }
};

bool clips_vary(const Variance::Track& tr, Span span) {
  const auto bound = std::upper_bound(tr.bounds.begin(), tr.bounds.end(), span.t0);
  if (bound != tr.bounds.end() && *bound <= span.t1) return true;
  auto moving = std::upper_bound(tr.moving.begin(), tr.moving.end(), span.t0,
                                 [](std::int64_t t, const auto& run) { return t < run.first; });
  return moving != tr.moving.begin() && span.t0 < std::prev(moving)->second;
}

bool property_varies(const Impl& e, const Variance& v, std::uint32_t node, S::PropertyId property, Span span) {
  const NodePrep& p = e.nodes[node];
  const std::int32_t t = p.track[std::size_t(property)];
  return p.base[std::size_t(property)].time || (t >= 0 && clips_vary(v.tracks[std::size_t(t)], span));
}

bool own_varies(const Impl& e, const Variance& v, const EvalStep& step, Span span) {
  const NodePrep& p = e.nodes[step.node];
  switch (step.kind) {
    case Kind::Property: {
      if (step.property == S::PropertyId::Geometry) return false;
      if (property_varies(e, v, step.node, step.property, span)) return true;
      if (p.morph && std::find(std::begin(kMorphStyle), std::end(kMorphStyle), step.property) != std::end(kMorphStyle))
        return property_varies(e, v, step.node, S::PropertyId::MorphProgress, span);
      return false;
    }
    case Kind::Transform: {
      if (p.layout.size() > 1) {
        if (span.all()) return true;
        auto pose = [&](std::int64_t t) {
          return std::upper_bound(p.layout.begin(), p.layout.end(), e.grid.frame_at(t),
                                  [](std::int64_t f, const auto& box) { return f < box.first; });
        };
        if (pose(span.t0) != pose(span.t1)) return true;
      }
      if (!p.travels.empty()) {
        if (span.all()) return true;
        const std::int64_t f0 = e.grid.frame_at(span.t0), f1 = e.grid.frame_at(span.t1);
        auto tr = std::upper_bound(p.travels.begin(), p.travels.end(), f0,
                                   [](std::int64_t f, const NodePrep::Travel& x) { return f < x.until; });
        if (tr != p.travels.end() && tr->start <= f1) return true;
      }
      return false;
    }
    case Kind::Paint:
      return false;
    case Kind::Geometry: {
      if ((p.curve && p.curve_time) || (p.surface && p.surface_time) || p.expr_path_time) return true;
      const std::int32_t w = p.track[std::size_t(S::PropertyId::Geometry)];
      return w >= 0 && clips_vary(v.tracks[std::size_t(w)], span);
    }
  }
  return true;
}

bool varies(const Impl& e, const Variance& var, const EvalStep& step, Span span, std::vector<NodeVaries>& varies) {
  const NodePrep& p = e.nodes[step.node];
  NodeVaries& v = varies[step.node];
  const NodeVaries* parent = p.parent >= 0 ? &varies[std::size_t(p.parent)] : nullptr;
  bool out = own_varies(e, var, step, span);
  switch (step.kind) {
    case Kind::Property:
      if (out) v.properties |= 1u << std::uint32_t(step.property);
      return out;
    case Kind::Transform:
      out = out || v.any(kTransformProps) || (parent && parent->transform);
      v.transform = out;
      return out;
    case Kind::Paint:
      out = out || v.any(kPaintProps) || (parent && parent->paint);
      v.paint = out;
      return out;
    case Kind::Geometry:
      return out || (v.transform && p.curve) || v.any(kGeometryProps);
  }
  return true;
}

}  // namespace

Variance::Variance(const Impl& e) : e_(e) {
  tracks.assign(e.tracks.size(), {});
  for (std::size_t k = 0; k < e.tracks.size(); ++k) {
    Track& out = tracks[k];
    for (const ClipEval& c : e.tracks[k].clips) {
      out.bounds.push_back(c.start);
      out.bounds.push_back(c.end);
      if (!c.holds && c.start < c.end) out.moving.emplace_back(c.start, c.end);
    }
    std::sort(out.bounds.begin(), out.bounds.end());
    out.bounds.erase(std::unique(out.bounds.begin(), out.bounds.end()), out.bounds.end());
    std::sort(out.moving.begin(), out.moving.end());
    std::size_t n = 0;
    for (const auto& run : out.moving)
      if (n > 0 && run.first <= out.moving[n - 1].second)
        out.moving[n - 1].second = std::max(out.moving[n - 1].second, run.second);
      else
        out.moving[n++] = run;
    out.moving.resize(n);
  }
  std::vector<NodeVaries> flags(e.nodes.size());
  for (std::uint32_t s = 0; s < e.order.size(); ++s)
    if (varies(e, *this, e.order[s], Span{}, flags)) maybe.push_back(s);
}

std::vector<std::uint32_t> Variance::between(std::int64_t t0, std::int64_t t1) const {
  std::vector<std::uint32_t> out;
  std::vector<NodeVaries> flags(e_.nodes.size());
  for (std::uint32_t s : maybe)
    if (varies(e_, *this, e_.order[s], Span{t0, t1}, flags)) out.push_back(s);
  return out;
}

}  // namespace fv
