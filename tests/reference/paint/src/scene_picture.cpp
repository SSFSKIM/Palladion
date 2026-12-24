#include "palladion/reference/scene_picture.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>

namespace palladion::reference {
namespace {

namespace S = schema;

using Affine = std::array<double, 6>;  // x' = a x + c y + e, y' = b x + d y + f

Affine times(const Affine& p, const Affine& q) {  // p after q
  return {p[0] * q[0] + p[2] * q[1], p[1] * q[0] + p[3] * q[1], p[0] * q[2] + p[2] * q[3],
          p[1] * q[2] + p[3] * q[3], p[0] * q[4] + p[2] * q[5] + p[4], p[1] * q[4] + p[3] * q[5] + p[5]};
}
P2 on(const Affine& m, P2 p) { return {m[0] * p.x + m[2] * p.y + m[4], m[1] * p.x + m[3] * p.y + m[5]}; }
std::optional<Affine> inverse(const Affine& m) {
  const double det = m[0] * m[3] - m[1] * m[2];
  if (!(std::fabs(det) > 0) || !std::isfinite(det)) return std::nullopt;
  const Affine l{m[3] / det, -m[1] / det, -m[2] / det, m[0] / det, 0, 0};
  const P2 o = on(l, {m[4], m[5]});
  return Affine{l[0], l[1], l[2], l[3], -o.x, -o.y};
}
// What a matrix does to a point of the drawing's plane; z orders nothing.
Affine flat(const eval::Mat4& m) { return {m[0], m[1], m[4], m[5], m[12], m[13]}; }

eval::Mat4 product(const eval::Mat4& a, const eval::Mat4& b) {
  eval::Mat4 c{};
  for (std::size_t j = 0; j < 4; ++j)
    for (std::size_t i = 0; i < 4; ++i)
      for (std::size_t k = 0; k < 4; ++k) c[j * 4 + i] += a[k * 4 + i] * b[j * 4 + k];
  return c;
}

/// A path's points in the node's own units, with the runs that its unfinite points leave (the definition page).
struct Run {
  std::vector<P2> points;     // those of `degrees`, after the first
  std::vector<int> degrees;
  bool closed = false;
};
bool finite(P2 p) { return std::isfinite(p.x) && std::isfinite(p.y); }

template <class Verbs, class Points>
std::vector<Run> runs_of(const Verbs& verbs, std::size_t verb_count, const Points& points, std::size_t point_count) {
  std::vector<Run> out;
  Run run;                    // being made; its first point is the pen where it began
  bool open = false;          // `run` holds its first point
  std::optional<P2> pen, start;
  std::size_t first_run = 0;  // of this subpath, in `out`
  bool gap = false;           // a segment of this subpath is left out
  std::size_t at = 0;
  const auto next = [&]() -> P2 {
    if (at + 2 > point_count) throw Refused("a path with fewer points than its verbs ask");
    const float x = float(points[at]), y = float(points[at + 1]);  // the definition's points have 32 bits
    at += 2;
    return {double(x), double(y)};
  };
  const auto finish = [&] {
    if (open) out.push_back(std::move(run));
    run = {};
    open = false;
  };
  const auto draw = [&](int degree, const std::vector<P2>& to) {
    if (!open) {
      run.points.push_back(*pen);
      open = true;
    }
    run.points.insert(run.points.end(), to.begin(), to.end());
    run.degrees.push_back(degree);
    pen = to.back();
  };
  for (std::size_t v = 0; v < verb_count; ++v) {
    const int verb = int(verbs[v]);
    if (verb == int(S::PathVerb::MoveTo)) {
      // A move that nothing follows draws nothing, but one that is a whole subpath may be a dot: it stays a run of one point.
      finish();
      const P2 p = next();
      pen = start = finite(p) ? std::optional(p) : std::nullopt;
      first_run = out.size();
      gap = false;
      if (pen) {
        run.points.push_back(p);
        open = true;
      }
    } else if (verb == int(S::PathVerb::Close)) {
      if (!gap) {
        if (open) run.closed = true;
        finish();
      } else if (start && pen) {
        // The line back to the start, and the first run joined on behind it. The start's run is there unless the first
        // segment was left out.
        if (!(*pen == *start) || open) draw(1, {*start});
        if (first_run < out.size() && out[first_run].points.front() == *start && !out[first_run].degrees.empty()) {
          const Run head = out[first_run];
          run.points.insert(run.points.end(), head.points.begin() + 1, head.points.end());
          run.degrees.insert(run.degrees.end(), head.degrees.begin(), head.degrees.end());
          out.erase(out.begin() + std::ptrdiff_t(first_run));
        }
        finish();
      } else {
        finish();
      }
      pen = start;
      first_run = out.size();
      gap = false;
    } else {
      const int degree = verb == int(S::PathVerb::LineTo) ? 1 : verb == int(S::PathVerb::QuadTo) ? 2 : 3;
      std::vector<P2> to;
      for (int k = 0; k < degree; ++k) to.push_back(next());
      if (pen && std::all_of(to.begin(), to.end(), finite)) {
        draw(degree, to);
      } else {
        finish();
        gap = true;
        pen = finite(to.back()) ? std::optional(to.back()) : std::nullopt;
      }
    }
  }
  finish();
  return out;
}

struct Maker {
  const ir::Container& package;
  const eval::SceneEvaluator& evaluator;
  const eval::EvaluatedScene& scene;
  const S::Composition& c;
  Picture out;
  Affine frame{};      // frame units to pixels
  double unit = 1;     // pixels a frame unit
  std::vector<std::vector<std::uint32_t>> children;
  std::vector<std::uint32_t> roots;

  const S::Node& node(std::uint32_t i) const { return *c.nodes()->Get(i); }
  std::string name(std::uint32_t i) const {
    const S::Node& n = node(i);
    std::string s = "node " + std::to_string(i);
    if (n.type_name()) s += " (" + n.type_name()->str() + (n.key() ? " \"" + n.key()->str() + "\"" : "") + ")";
    return s;
  }
  [[noreturn]] void refuse(std::uint32_t i, const std::string& what) const { throw Refused(name(i) + ": " + what); }

  double property(std::uint32_t i, S::PropertyId id) const { return scene.nodes[i][id][0]; }

  void sort(std::vector<std::uint32_t>& nodes) const {
    const auto rank = [&](std::uint32_t i, S::PropertyId id) {
      const double v = property(i, id);
      return std::isnan(v) ? 0.0 : v;
    };
    std::stable_sort(nodes.begin(), nodes.end(), [&](std::uint32_t a, std::uint32_t b) {
      const double za = rank(a, S::PropertyId::ZIndex), zb = rank(b, S::PropertyId::ZIndex);
      if (za != zb) return za < zb;
      return rank(a, S::PropertyId::PaintRank) < rank(b, S::PropertyId::PaintRank);
    });
  }

  // Whether the node's LayerOpacity is the constant 1.
  bool solid_layer(std::uint32_t i) const {
    if (c.tracks())
      for (const S::Track* t : *c.tracks())
        if (t->node() == i && t->property() == S::PropertyId::LayerOpacity) return false;
    if (node(i).properties())
      for (const S::Property* p : *node(i).properties())
        if (p->id() == S::PropertyId::LayerOpacity) {
          const S::Constant* k = p->value_as_Constant();
          return k && k->values() && k->values()->size() == 1 && k->values()->Get(0) == 1.0;
        }
    return true;
  }

  std::vector<Run> path(std::uint32_t i) const {
    const eval::NodeGeometry& g = scene.nodes[i].geometry;
    using Kind = eval::NodeGeometry::Kind;
    const auto data = [&](const ir::Hash& hash) -> const S::PathData& {
      const auto bytes = evaluator.resource(hash);
      if (!bytes) refuse(i, "its path is not in the package");
      return *flatbuffers::GetRoot<S::PathData>(bytes->data());
    };
    switch (g.kind) {
      case Kind::None: return {};
      case Kind::PathResource: {
        const S::PathData& d = data(g.resource);
        return runs_of(*d.verbs(), d.verbs()->size(), *d.points(), d.points()->size());
      }
      case Kind::Path:
        if (!g.path->complete) refuse(i, "a path that is not complete (" + eval::path_refusal(g.path->refusal, scene.time).text + ")");
        return runs_of(g.path->verbs, g.path->verbs.size(), g.path->points, g.path->points.size());
      case Kind::Trail: {
        if (g.last == 0) return {};
        const S::PathData& d = data(g.resource);
        std::vector<std::uint8_t> verbs{std::uint8_t(S::PathVerb::MoveTo)};
        std::vector<double> points;
        for (std::uint64_t k = g.first - 1; k <= g.last; ++k) {
          points.push_back(d.points()->Get(flatbuffers::uoffset_t(2 * k)));
          points.push_back(d.points()->Get(flatbuffers::uoffset_t(2 * k + 1)));
          if (k >= g.first) verbs.push_back(std::uint8_t(S::PathVerb::LineTo));
        }
        if (g.head) {
          verbs.push_back(std::uint8_t(S::PathVerb::LineTo));
          points.insert(points.end(), g.head_point.begin(), g.head_point.end());
        }
        return runs_of(verbs, verbs.size(), points, points.size());
      }
      case Kind::Mesh:
      case Kind::Kernel: refuse(i, "a surface: 3D");
    }
    return {};
  }

  static Contour contour(const Run& r, const Affine& m) {
    Contour k;
    k.start = on(m, r.points[0]);
    std::size_t at = 1;
    for (int degree : r.degrees) {
      Segment s{degree, {}};
      for (int q = 0; q < degree; ++q) s.p[std::size_t(q)] = on(m, r.points[at++]);
      k.segments.push_back(s);
    }
    return k;
  }

  std::uint32_t fill_region(const std::vector<Run>& runs, const Affine& m, bool even_odd) {
    Region r;
    r.even_odd = even_odd;
    for (const Run& run : runs)
      if (!run.degrees.empty()) r.contours.push_back(contour(run, m));
    out.regions.push_back(std::move(r));
    return std::uint32_t(out.regions.size() - 1);
  }

  // The node's transform into scene units: the scene is what lies under the view group, or the world.
  Affine into_scene(std::uint32_t i) const {
    const std::uint32_t view = c.view_group();
    if (view == 0xFFFFFFFFu) return flat(scene.nodes[i].world);
    eval::Mat4 m = scene.nodes[i].local;
    for (std::int32_t p = node(i).parent();; p = node(std::uint32_t(p)).parent()) {
      if (p < 0) return flat(scene.nodes[i].world);  // not under it
      if (std::uint32_t(p) == view) return flat(m);
      m = product(scene.nodes[std::size_t(p)].local, m);
    }
  }

  std::uint32_t stroke_region(std::uint32_t i, const std::vector<Run>& runs, const Affine& m, double width) {
    Region r;
    r.stroke = true;
    r.half_width = 0.5 * width * unit;
    r.miter_limit = 4;
    S::LineJoin join = S::LineJoin::Miter;
    S::LineCap cap = S::LineCap::Butt;
    if (const S::Path2D* p = node(i).kind_as_Path2D()) {
      join = p->join();
      cap = p->cap();
      r.miter_limit = p->miter_limit();
    }
    r.join = join == S::LineJoin::Round ? Join::Round : join == S::LineJoin::Bevel ? Join::Bevel : Join::Miter;
    r.cap = cap == S::LineCap::Round ? Cap::Round : cap == S::LineCap::Square ? Cap::Square : Cap::Butt;
    const Affine to_scene = into_scene(i);
    for (const Run& run : runs) {
      Contour k = contour(run, m);
      const P2 a = on(to_scene, run.points.front()), b = on(to_scene, run.points.back());
      const auto near = [](double x0, double x1) { return std::fabs(x0 - x1) <= 1e-6 + 1e-5 * std::fabs(x1); };
      k.closed = run.closed || (near(a.x, b.x) && near(a.y, b.y));
      if (run.degrees.empty() && !run.closed) continue;  // a move alone is no subpath
      const auto one = [&](P2 p) { return std::hypot(p.x - k.start.x, p.y - k.start.y) <= 1.0 / 256; };
      const bool no_length = std::all_of(k.segments.begin(), k.segments.end(), [&](const Segment& s) {
        return std::all_of(s.p.begin(), s.p.begin() + s.degree, one);
      });
      if (k.closed && no_length) k.segments.clear();
      if (k.closed && !k.segments.empty()) {
        Segment& last = k.segments.back();
        const P2 end = last.end(), gap = end - k.start;
        if (std::hypot(gap.x, gap.y) <= 1.0 / 256)
          last.p[std::size_t(last.degree - 1)] = k.start;
        else
          k.segments.push_back({1, {k.start}});
      }
      r.contours.push_back(std::move(k));
    }
    out.regions.push_back(std::move(r));
    return std::uint32_t(out.regions.size() - 1);
  }

  // The paint of a fill or a stroke; nothing where it paints nothing.
  std::optional<Paint> paint(std::uint32_t i, const std::optional<eval::EvaluatedPaint>& used, S::PropertyId own, const Affine& m) const {
    Paint p;
    if (!used) {
      const auto& v = scene.nodes[i][own];
      p.color = {v[0], v[1], v[2], 1};
      return p;
    }
    using Kind = eval::EvaluatedPaint::Kind;
    switch (used->kind) {
      case Kind::None: return std::nullopt;
      case Kind::Solid: p.color = used->color; return p;
      case Kind::Soft: refuse(i, "painted with a blurred picture");
      case Kind::Image: refuse(i, "painted with an image");
      case Kind::Linear:
      case Kind::Radial: break;
    }
    p.kind = used->kind == Kind::Linear ? Paint::Kind::Linear : Paint::Kind::Radial;
    p.spread = used->spread == S::Spread::Pad       ? Paint::Spread::Pad
               : used->spread == S::Spread::Reflect ? Paint::Spread::Reflect
                                                    : Paint::Spread::Repeat;
    p.space = used->interpolation == S::Interpolation::Encoded  ? Paint::Space::Encoded
              : used->interpolation == S::Interpolation::Linear ? Paint::Space::Linear
                                                                : Paint::Space::OkLab;
    p.premultiplied = used->premultiplied;
    for (const auto& s : used->stops) p.stops.push_back({s.place, s.color});
    p.from = used->from;
    p.to = used->to;
    const auto back = inverse(times(m, used->place));
    if (!back) return std::nullopt;  // the gradient's plane is seen edge on, and so is the drawing
    p.to_gradient = *back;
    return p;
  }

  void leaf(std::uint32_t i, std::uint32_t group, const std::vector<std::uint32_t>& clips) {
    const eval::EvaluatedNode& n = scene.nodes[i];
    const S::Node& s = node(i);
    if (n.geometry.kind == eval::NodeGeometry::Kind::None) return;
    if (n.embedding != S::Embedding::Screen) refuse(i, "a drawing in the world");
    if (n.domain == S::RadiometricDomain::SceneReferred) refuse(i, "a drawing in scene light");
    const auto held = [](double v) { return std::isnan(v) ? 0.0 : std::clamp(v, 0.0, 1.0); };
    const double opacity = held(n.opacity);
    const double fill = held(n[S::PropertyId::FillOpacity][0]) * opacity;
    const double stroke = held(n[S::PropertyId::StrokeOpacity][0]) * opacity;
    const double width = n[S::PropertyId::StrokeWidth][0] * n.stroke_scale;
    const S::Path2D* p = s.kind_as_Path2D();
    if (!(fill > 0) && !(stroke > 0 && width > 0)) return;
    if (p && p->source_type() == S::PathSource::LatticeLines) refuse(i, "the lines of a lattice");
    const Affine m = times(frame, flat(n.world));
    for (double v : m)
      if (!std::isfinite(v)) refuse(i, "a transform that is not finite");
    const std::vector<Run> runs = path(i);
    if (runs.empty()) return;
    const auto add = [&](std::uint32_t region, const std::optional<eval::EvaluatedPaint>* used, S::PropertyId own, double alpha) {
      static const std::optional<eval::EvaluatedPaint> none;
      const auto made = paint(i, used ? *used : none, own, m);
      if (!made) return;
      out.draws.push_back({i, region, group, *made, alpha, clips});
    };
    if (fill > 0)
      add(fill_region(runs, m, p && p->fill_rule() == S::FillRule::EvenOdd), n.paints ? &n.paints->fill : nullptr,
          S::PropertyId::FillColor, fill);
    if (stroke > 0 && width > 0)
      add(stroke_region(i, runs, m, width), n.paints ? &n.paints->stroke : nullptr, S::PropertyId::StrokeColor, stroke);
  }

  static Blend blend(S::BlendMode m) {
    switch (m) {
      case S::BlendMode::Normal: return Blend::Normal;
      case S::BlendMode::Plus: return Blend::Plus;
      case S::BlendMode::Screen: return Blend::Screen;
      case S::BlendMode::Multiply: return Blend::Multiply;
      case S::BlendMode::Darken: return Blend::Darken;
      case S::BlendMode::Lighten: return Blend::Lighten;
      case S::BlendMode::Overlay: return Blend::Overlay;
      case S::BlendMode::SoftLight: return Blend::SoftLight;
    }
    throw Refused("a blend mode without a name");
  }

  void subtree(std::uint32_t i, std::uint32_t group, std::vector<std::uint32_t> clips) {
    const eval::EvaluatedNode& n = scene.nodes[i];
    const S::Node& s = node(i);
    if (!n.visible) return;
    switch (s.kind_type()) {
      case S::NodeKind::Group:
      case S::NodeKind::Path2D:
      case S::NodeKind::Text:
      case S::NodeKind::Equation:
      case S::NodeKind::FlexContainer:
      case S::NodeKind::GridContainer:
      case S::NodeKind::Glyph: break;
      case S::NodeKind::Tracker:
      case S::NodeKind::Camera:
      case S::NodeKind::Light:
      case S::NodeKind::GradientStop:
      case S::NodeKind::StopList:
      case S::NodeKind::LinearGradient:
      case S::NodeKind::RadialGradient:
      case S::NodeKind::SoftPicture:
      case S::NodeKind::ImagePaint: return;
      default:
        if (n.opacity > 0) refuse(i, std::string("a ") + S::EnumNameNodeKind(s.kind_type()));
        return;
    }
    std::optional<std::uint32_t> clip, mask;
    std::vector<std::uint32_t> content;
    for (std::uint32_t k : children[i]) {
      const S::Part part = node(k).part();
      if (part == S::Part::Content) content.push_back(k);
      if (part == S::Part::Clip && scene.nodes[k].visible) clip = k;
      if (part == S::Part::Mask && scene.nodes[k].visible) mask = k;
    }
    const std::vector<std::uint32_t> outside = clips;
    if (clip) {
      const S::Path2D* p = node(*clip).kind_as_Path2D();
      if (!p) refuse(*clip, "a clip that is no path");
      if (p->source_type() == S::PathSource::LatticeLines) refuse(*clip, "a lattice as a clip");
      const Affine m = times(frame, flat(scene.nodes[*clip].world));
      clips.push_back(fill_region(path(*clip), m, p->fill_rule() == S::FillRule::EvenOdd));
    }
    const std::size_t before = out.draws.size();
    if (s.blend() != S::BlendMode::Normal || s.isolate() || mask || !solid_layer(i)) {
      Group g;
      g.parent = group;
      g.node = i;
      g.opacity = property(i, S::PropertyId::LayerOpacity);
      g.blend = blend(s.blend());
      g.masked = mask.has_value();
      group = std::uint32_t(out.groups.size());
      out.groups.push_back(g);
    }
    leaf(i, group, clips);
    sort(content);
    for (std::uint32_t k : content) subtree(k, group, clips);
    if (mask && out.draws.size() > before) {
      Group g;
      g.parent = group;
      g.node = *mask;
      g.is_mask = true;
      g.luminance = s.mask_kind() == S::MaskKind::Luminance;
      const std::uint32_t at = std::uint32_t(out.groups.size());
      out.groups.push_back(g);
      subtree(*mask, at, outside);
    }
  }

  void make(int width, int height) {
    out.width = width;
    out.height = height;
    const double fw = c.frame_size()->x(), fh = c.frame_size()->y();
    unit = height / fh;
    if (!(std::fabs(width / fw - unit) <= 1e-6 * unit))
      throw Refused("a size of another shape than the scene's frame, " + std::to_string(fw) + " by " + std::to_string(fh));
    frame = {width / fw, 0, 0, -unit, 0.5 * width, 0.5 * height};
    out.background = {c.background()->x(), c.background()->y(), c.background()->z()};
    for (double& v : out.background) v = std::clamp(v, 0.0, 1.0);
    if (c.generated() && c.generated()->size() > 0) throw Refused("a generated clip");
    const std::uint32_t count = c.nodes()->size();
    children.resize(count);
    for (std::uint32_t i = 0; i < count; ++i) {
      const std::int32_t p = node(i).parent();
      if (p >= 0)
        children[std::size_t(p)].push_back(i);
      else if (node(i).part() == S::Part::Content)
        roots.push_back(i);
    }
    sort(roots);
    for (std::uint32_t i : roots) subtree(i, 0, {});
  }
};

}  // namespace

Picture picture_of(const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene,
                   int width, int height) {
  Maker m{package, evaluator, scene, *package.package()->composition(), {}, {}, 1, {}, {}};
  m.make(width, height);
  return std::move(m.out);
}

}  // namespace palladion::reference
