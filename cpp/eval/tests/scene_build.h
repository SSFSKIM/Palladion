// Packages built by hand and through K1's build stages, for the scene-evaluation
// tests: the fixture's nodes, tracks and timing (scene_fixture.h), plus node kinds
// with their resources, a frame rate given as a rational, and the build itself.
#pragma once
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "scene_fixture.h"

namespace palladion::eval::test {

template <class T>
std::vector<std::uint8_t> finish(flatbuffers::FlatBufferBuilder& fbb, flatbuffers::Offset<T> root) {
  fbb.Finish(root);
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

inline std::vector<std::uint8_t> path_data(const std::vector<S::PathVerb>& verbs, const std::vector<double>& points) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  std::vector<std::uint8_t> v;
  for (S::PathVerb x : verbs) v.push_back(std::uint8_t(x));
  return finish(fbb, S::CreatePathDataDirect(fbb, &v, &points));
}

/// A PathVerbs resource (an ExprPath's verbs).
inline std::vector<std::uint8_t> path_verbs(const std::vector<std::uint8_t>& verbs) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  return finish(fbb, S::CreatePathVerbsDirect(fbb, &verbs));
}
inline std::vector<std::uint8_t> path_verbs(const std::vector<S::PathVerb>& verbs) {
  std::vector<std::uint8_t> v;
  for (S::PathVerb x : verbs) v.push_back(std::uint8_t(x));
  return path_verbs(v);
}

/// A path of moves, lines and cubics with each cubic as `n` chords: one point to a verb, and with n = 1
/// the points its verbs end at.
inline EvaluatedPath in_chords(const EvaluatedPath& p, int n = 1) {
  EvaluatedPath out;
  out.complete = p.complete, out.refusal = p.refusal, out.loose = p.loose;
  const double* q = p.points.data();
  for (std::uint8_t v : p.verbs) {
    const bool cubic = v == std::uint8_t(S::PathVerb::CubicTo);
    for (int i = 1; cubic && i < n; ++i) {
      const double t = double(i) / n, u = 1 - t;
      out.verbs.push_back(std::uint8_t(S::PathVerb::LineTo));
      for (int k = 0; k < 2; ++k)
        out.points.push_back(u * u * u * q[k - 2] + 3 * u * u * t * q[k] + 3 * u * t * t * q[k + 2] + t * t * t * q[k + 4]);
    }
    q += cubic ? 6 : 2;
    out.verbs.push_back(cubic ? std::uint8_t(S::PathVerb::LineTo) : v);
    out.points.insert(out.points.end(), q - 2, q);
  }
  return out;
}
/// The same, its curves cut into `pieces`.
inline std::vector<std::uint8_t> path_verbs(const std::vector<S::PathVerb>& verbs, const std::vector<std::uint32_t>& pieces) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  std::vector<std::uint8_t> v;
  for (S::PathVerb x : verbs) v.push_back(std::uint8_t(x));
  return finish(fbb, S::CreatePathVerbsDirect(fbb, &v, &pieces));
}
/// A LinearData resource: `entries` a column after another, as doubles or (`narrow`) as floats.
inline std::vector<std::uint8_t> linear_data(std::uint32_t rows, const std::vector<double>& entries, bool narrow = false) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  const std::uint32_t columns = rows ? std::uint32_t(entries.size() / rows) : 0;
  const std::vector<float> small(entries.begin(), entries.end());
  return finish(fbb, S::CreateLinearDataDirect(fbb, rows, columns, narrow ? nullptr : &entries, narrow ? &small : nullptr));
}

/// The square [-1, 1]^2, closed.
inline std::vector<std::uint8_t> unit_square() {
  using V = S::PathVerb;
  return path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close}, {-1, -1, 1, -1, 1, 1, -1, 1});
}

/// An ImageData resource: four bytes a pixel, rows from the top.
inline std::vector<std::uint8_t> image_data(std::uint32_t width, std::uint32_t height, const std::vector<std::uint8_t>& pixels) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  return finish(fbb, S::CreateImageDataDirect(fbb, width, height, &pixels));
}

inline std::vector<std::uint8_t> sampled_function(double lo, double hi, std::uint32_t dims,
                                                  const std::vector<double>& v) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  return finish(fbb, S::CreateSampledFunctionDirect(fbb, lo, hi, dims, &v));
}

inline std::vector<std::uint8_t> mesh_data(const std::vector<double>& positions,
                                           const std::vector<std::uint32_t>& indices) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  return finish(fbb, S::CreateMeshDataDirect(fbb, &positions, nullptr, nullptr, &indices));
}

/// Manim's `smooth`, the SDK's default rate function (palladion.rate), as the SDK traces it on
/// progress `t`: its `error` a number, the rest operations of the graph.
inline E manim_smooth(Builder& b, E t) {
  const double error = 1.0 / (1 + std::exp(-(-10.0 / 2)));  // sigmoid(-inflection / 2)
  const E sigmoid = 1.0 / (1.0 + exp(-(10.0 * (t - 0.5))));
  const E clipped = min(max((sigmoid - error) / (1 - 2 * error), b.constant(0.0)), b.constant(1.0));
  const E inside = b.op(ExprOp::And, b.op(ExprOp::Le, b.constant(0.0), t), b.op(ExprOp::Le, t, b.constant(1.0)));
  return select(inside, clipped, select(lt(t, b.constant(0.0)), b.constant(0.0), b.constant(1.0)));
}

/// The y of a curve with no point to draw (it overflows): it is drawn as nothing (PLOT_EMPTY).
inline E no_finite_point(E t) { return exp(t + 1000.0); }

/// A package under construction: node 0 is the root group.
struct Package : Scene {
  std::vector<std::vector<std::uint8_t>> resources;

  explicit Package(std::int64_t num = 60, std::int64_t den = 1) : Scene(60) {
    pkg->frame_rate = std::make_unique<S::Rational>(num, den);
    frame = kFlicksPerSecond * den / num;
    pkg->composition->frame_size = std::make_unique<S::Vec2>(8.0 * 16 / 9, 8.0);
    node("Scene");
  }

  std::uint32_t resource(std::vector<std::uint8_t> bytes) {
    resources.push_back(std::move(bytes));
    return std::uint32_t(resources.size() - 1);
  }
  S::ResourceRef ref(std::vector<std::uint8_t> bytes) { return S::ResourceRef(resource(std::move(bytes))); }

  std::uint32_t add(S::NodeKindUnion kind, std::uint32_t parent, std::string type_name,
                    S::Embedding embedding = S::Embedding::Inherit,
                    S::RadiometricDomain domain = S::RadiometricDomain::Inherit) {
    const std::uint32_t i = node(std::move(type_name));
    S::NodeT& n = *pkg->composition->nodes[i];
    n.parent = std::int32_t(parent);
    n.kind = std::move(kind);
    n.embedding = embedding;
    n.domain = domain;
    return i;
  }
  std::uint32_t group(std::uint32_t parent = 0, S::Embedding embedding = S::Embedding::Inherit,
                      S::RadiometricDomain domain = S::RadiometricDomain::Inherit) {
    S::NodeKindUnion k;
    k.Set(S::GroupT{});
    return add(std::move(k), parent, "Group", embedding, domain);
  }
  // -- gradients (package.fbs LinearGradient)
  struct Stop {
    double offset;
    std::array<double, 3> color;
    double alpha = 1;
  };
  /// A StopList under `parent` with these stops, its GradientStop children, which follow it in node order.
  std::uint32_t stop_list(const std::vector<Stop>& stops, std::uint32_t parent = 0) {
    S::NodeKindUnion k;
    k.Set(S::StopListT{});
    const std::uint32_t list = add(std::move(k), parent, "StopList");
    for (const Stop& s : stops) {
      S::NodeKindUnion g;
      g.Set(S::GradientStopT{});
      const std::uint32_t i = add(std::move(g), list, "GradientStop");
      base(i, S::PropertyId::Opacity, constant({s.alpha}));
      base(i, S::PropertyId::FillColor, constant({s.color[0], s.color[1], s.color[2]}));
      base(i, S::PropertyId::StopOffset, constant({s.offset}));
    }
    return list;
  }
  /// A LinearGradientT or RadialGradientT of `stops` between these ends (x, y, radius).
  template <class T>
  std::uint32_t gradient(std::uint32_t stops, std::array<double, 3> from, std::array<double, 3> to,
                         S::Spread spread = S::Spread::Pad, std::uint32_t parent = 0) {
    T g;
    g.stops = stops;
    g.spread = spread;
    S::NodeKindUnion k;
    k.Set(std::move(g));
    const std::uint32_t i = add(std::move(k), parent, "Gradient");
    base(i, S::PropertyId::GradientFrom, constant({from[0], from[1], from[2]}));
    base(i, S::PropertyId::GradientTo, constant({to[0], to[1], to[2]}));
    return i;
  }
  /// The blurred picture of node `source` (package.fbs SoftPicture).
  std::uint32_t soft_picture(std::uint32_t source, std::array<double, 2> sigma, bool tinted = false, bool inverse = false,
                             std::uint32_t parent = 0) {
    S::SoftPictureT p;
    p.source = source;
    p.tinted = tinted;
    p.inverse = inverse;
    S::NodeKindUnion k;
    k.Set(std::move(p));
    const std::uint32_t i = add(std::move(k), parent, "SoftPicture");
    base(i, S::PropertyId::BlurSigma, constant({sigma[0], sigma[1]}));
    return i;
  }
  std::uint32_t image_paint(std::vector<std::uint8_t> image, bool tinted = false, std::uint32_t parent = 0) {
    S::ImagePaintT p;
    p.data = std::make_unique<S::ResourceRef>(ref(std::move(image)));
    p.tinted = tinted;
    S::NodeKindUnion k;
    k.Set(std::move(p));
    return add(std::move(k), parent, "ImagePaint");
  }
  /// A path without a source, filled with a whole SoftPicture.
  std::uint32_t whole_picture(std::uint32_t parent, std::uint32_t picture, double alpha = 1) {
    S::NodeKindUnion k;
    k.Set(S::Path2DT{});
    const std::uint32_t i = add(std::move(k), parent, "Picture");
    base(i, S::PropertyId::FillOpacity, constant({alpha}));
    paint_with(i, true, picture);
    return i;
  }
  void paint_with(std::uint32_t node, bool fill, std::uint32_t gradient, S::PaintUnit unit = S::PaintUnit::User,
                  std::optional<std::array<double, 6>> place = std::nullopt) {
    auto use = std::make_unique<S::PaintUseT>();
    use->node = gradient;
    use->unit = unit;
    if (place) use->place = std::make_unique<S::Affine2d>(flatbuffers::span<const double, 6>(*place));
    S::Path2DT& p = *pkg->composition->nodes[node]->kind.AsPath2D();
    (fill ? p.fill_paint : p.stroke_paint) = std::move(use);
  }
  std::uint32_t path(std::uint32_t parent, std::vector<std::uint8_t> data, S::FillRule rule = S::FillRule::NonZero,
                     S::Embedding embedding = S::Embedding::Inherit) {
    S::PathResourceT r;
    r.data = std::make_unique<S::ResourceRef>(ref(std::move(data)));
    S::Path2DT p;
    p.source.Set(std::move(r));
    p.fill_rule = rule;
    S::NodeKindUnion k;
    k.Set(std::move(p));
    return add(std::move(k), parent, "Path", embedding);
  }
  std::uint32_t curve(std::uint32_t parent, E x, E y, double t0, double t1,
                      std::vector<double> cuts = {}) {
    S::ParametricCurveT c;
    c.x = x.id;
    c.y = y.id;
    c.t_min = t0;
    c.t_max = t1;
    c.cuts = std::move(cuts);
    S::Path2DT p;
    p.source.Set(std::move(c));
    S::NodeKindUnion k;
    k.Set(std::move(p));
    return add(std::move(k), parent, "ParametricCurve");
  }
  /// `node`'s path under a pattern of more dashes than a path may have, if it is a unit long: a frame that draws it is
  /// refused (PLOT_UNRESOLVED).
  void overdash(std::uint32_t node) {
    auto dash = std::make_unique<S::DashT>();
    dash->pattern = {1e-7, 1e-7};
    pkg->composition->nodes[node]->kind.AsPath2D()->dash = std::move(dash);
  }
  /// A Path2D whose points are expressions, x and y per point interleaved, its
  /// verbs a PathVerbs resource (path_verbs).
  std::uint32_t expr_path(std::uint32_t parent, std::vector<std::uint8_t> verbs, const std::vector<E>& xy) {
    S::ExprPathT e;
    e.verbs = std::make_unique<S::ResourceRef>(ref(std::move(verbs)));
    e.points = std::make_unique<S::ExprRefT>();
    for (const E& c : xy) e.points->outputs.push_back(c.id);
    S::Path2DT p;
    p.source.Set(std::move(e));
    S::NodeKindUnion k;
    k.Set(std::move(p));
    return add(std::move(k), parent, "ExprPath");
  }
  /// A term of a LinearPath: a LinearData's bytes, and x, y of each column's value.
  struct Term {
    std::vector<std::uint8_t> data;
    std::vector<E> values;
  };
  S::LinearPathT linear(std::vector<std::uint8_t> verbs, const std::vector<Term>& terms) {
    S::LinearPathT l;
    l.verbs = std::make_unique<S::ResourceRef>(ref(std::move(verbs)));
    for (const Term& t : terms) {
      auto x = std::make_unique<S::LinearTermT>();
      x->data = std::make_unique<S::ResourceRef>(ref(t.data));
      x->values = std::make_unique<S::ExprRefT>();
      for (const E& v : t.values) x->values->outputs.push_back(v.id);
      l.terms.push_back(std::move(x));
    }
    return l;
  }
  /// What a captured outline goes from or to (package.fbs OutlineEnd).
  struct End {
    std::uint32_t node = kNone, choice = kNone;
    bool at_end = false, point = false;
    std::vector<E> move = {};
  };
  /// An outline the build captures and pairs: x, y of the value of each of its matrix's 4 columns, or 8 with turned ones;
  /// in the place of node `place` where given.
  S::PathSourceUnion captured(const End& from, const End& to, std::uint32_t interval, const std::vector<E>& values,
                              S::MorphRule rule = S::MorphRule::Manim, std::uint32_t place = kNone) {
    const auto side = [](const End& end) {
      auto out = std::make_unique<S::OutlineEndT>();
      out->node = end.node, out->choice = end.choice, out->at_end = end.at_end, out->point = end.point;
      if (!end.move.empty()) {
        out->move = std::make_unique<S::ExprRefT>();
        for (const E& e : end.move) out->move->outputs.push_back(e.id);
      }
      return out;
    };
    S::LinearPathT l;
    l.captured = std::make_unique<S::OutlineCaptureT>();
    l.captured->source = side(from), l.captured->target = side(to);
    l.captured->interval = interval, l.captured->rule = rule, l.captured->turned = values.size() == 16;
    l.captured->place = place;
    l.terms.push_back(std::make_unique<S::LinearTermT>());
    l.terms.back()->values = std::make_unique<S::ExprRefT>();
    for (const E& v : values) l.terms.back()->values->outputs.push_back(v.id);
    S::PathSourceUnion u;
    u.Set(std::move(l));
    return u;
  }
  /// `node`, a path or a letter of one drawing, becomes what `target` draws over `during`, at an even pace by its own
  /// Value, and is that from then on. Returns the interval of no length at which its Choice turns: `during` follows that.
  std::uint32_t become(std::uint32_t node, const End& target, std::uint32_t during) {
    using P = S::PropertyId;
    auto progress = std::make_unique<S::ReadT>();
    progress->node = node, progress->channel = S::ReadChannel::Property, progress->property = P::Value;
    pkg->composition->reads.push_back(std::move(progress));
    const E a = b.read(std::uint32_t(pkg->composition->reads.size() - 1)), rest = 1.0 - a, zero = b.constant(0);
    S::NodeT& n = *pkg->composition->nodes[node];
    const bool letter = n.kind.AsGlyph();
    auto next = std::make_unique<S::PathAlternateT>();
    next->source = captured({node, letter ? 0u : 1u}, target, during, {rest, zero, zero, rest, a, zero, zero, a});
    if (letter) {
      n.kind.AsGlyph()->outlines.push_back(std::move(next));
    } else {
      S::Path2DT& path = *n.kind.AsPath2D();
      S::PathSwitchT drawings;
      drawings.alternates.push_back(std::make_unique<S::PathAlternateT>());
      drawings.alternates[0]->source = std::move(path.source);
      drawings.alternates.push_back(std::move(next));
      path.source.Set(std::move(drawings));
      base(node, P::Choice, constant({1}));
    }
    const std::uint32_t now = frames(0);
    const auto choice = constant({letter ? 1.0 : 2.0});
    tween(node, P::Choice, now, choice, choice);
    tween(node, P::Value, during, constant({0, 0}), constant({1, 0}));
    return now;
  }
  /// A node whose one drawing is the outline between two nodes', the second as it is at the end of `interval`: at 0 of
  /// its Value's x the first, at 1 the second.
  std::uint32_t mixture(std::uint32_t parent, std::uint32_t from, std::uint32_t to, std::uint32_t interval) {
    const std::uint32_t node = std::uint32_t(pkg->composition->nodes.size());
    auto r = std::make_unique<S::ReadT>();
    r->node = node, r->channel = S::ReadChannel::Property, r->property = S::PropertyId::Value;
    pkg->composition->reads.push_back(std::move(r));
    const E a = b.read(std::uint32_t(pkg->composition->reads.size() - 1)), rest = 1.0 - a, zero = b.constant(0);
    std::vector<S::PathSourceUnion> one;
    one.push_back(captured({from}, {.node = to, .at_end = true}, interval, {rest, zero, zero, rest, a, zero, zero, a}));
    path_switch(parent, std::move(one));
    pkg->composition->nodes[node]->type_name = "Mixture";
    base(node, S::PropertyId::Choice, constant({1}));
    return node;
  }
  std::uint32_t path2d(std::uint32_t parent, S::PathSourceUnion source, std::string type_name) {
    S::Path2DT p;
    p.source = std::move(source);
    S::NodeKindUnion k;
    k.Set(std::move(p));
    return add(std::move(k), parent, std::move(type_name));
  }
  std::uint32_t linear_path(std::uint32_t parent, std::vector<std::uint8_t> verbs, const std::vector<Term>& terms) {
    S::PathSourceUnion u;
    u.Set(linear(std::move(verbs), terms));
    return path2d(parent, std::move(u), "LinearPath");
  }
  /// A PathSwitch of these sources; its Choice is the caller's to set.
  std::uint32_t path_switch(std::uint32_t parent, std::vector<S::PathSourceUnion> alternates) {
    S::PathSwitchT s;
    for (S::PathSourceUnion& a : alternates) {
      s.alternates.push_back(std::make_unique<S::PathAlternateT>());
      s.alternates.back()->source = std::move(a);
    }
    S::PathSourceUnion u;
    u.Set(std::move(s));
    return path2d(parent, std::move(u), "PathSwitch");
  }
  std::uint32_t sampled(std::uint32_t parent, double lo, double hi, std::uint32_t dims, const std::vector<double>& v) {
    S::SampledCurveT c;
    c.data = std::make_unique<S::ResourceRef>(ref(sampled_function(lo, hi, dims, v)));
    S::Path2DT p;
    p.source.Set(std::move(c));
    S::NodeKindUnion k;
    k.Set(std::move(p));
    return add(std::move(k), parent, "SampledCurve");
  }
  std::uint32_t surface(std::uint32_t parent, E x, E y, E z, std::uint32_t samples = 8) {
    S::ParametricSurfaceT ps;
    ps.x = x.id;
    ps.y = y.id;
    ps.z = z.id;
    ps.u_min = 0;
    ps.u_max = 1;
    ps.v_min = 0;
    ps.v_max = 2;
    ps.u_samples = samples;
    ps.v_samples = samples;
    S::SurfaceT s;
    s.source.Set(std::move(ps));
    S::NodeKindUnion k;
    k.Set(std::move(s));
    return add(std::move(k), parent, "Surface");
  }
  std::uint32_t mesh(std::uint32_t parent) {
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(mesh_data({0, 0, 0, 1, 0, 0, 0, 1, 0}, {0, 1, 2})));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    return add(std::move(k), parent, "Mesh");
  }
  std::uint32_t camera(std::uint32_t parent = 0, S::Projection projection = S::Projection::Perspective) {
    S::CameraT c;
    c.projection = projection;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    return add(std::move(k), parent, "Camera");
  }
  std::uint32_t light(std::uint32_t parent = 0, S::LightKind kind = S::LightKind::Directional) {
    S::LightT l;
    l.kind = kind;
    S::NodeKindUnion k;
    k.Set(std::move(l));
    return add(std::move(k), parent, "Light");
  }
  std::uint32_t expr_clip(std::uint32_t node, S::PropertyId property, std::uint32_t interval,
                          std::vector<std::uint32_t> outputs, S::ClipMode mode = S::ClipMode::Absolute) {
    S::ExprClipT c;
    c.value = std::make_unique<S::ExprRefT>();
    c.value->outputs = std::move(outputs);
    S::ClipContentUnion u;
    u.Set(std::move(c));
    return clip(node, property, interval, std::move(u), mode);
  }

  /// The wire container of the package as built so far.
  std::vector<std::uint8_t> wire() {
    pkg->composition->expr = to_schema(b.graph);
    for (auto& n : pkg->composition->nodes)  // a node's properties are sorted by id
      std::stable_sort(n->properties.begin(), n->properties.end(),
                       [](const auto& a, const auto& b) { return a->id < b->id; });
    pkg->resources.clear();
    std::vector<std::span<const std::uint8_t>> spans;
    for (const auto& r : resources) {
      auto e = std::make_unique<S::ResourceEntryT>();
      e->hash = std::make_unique<S::Hash256>();
      e->size = r.size();
      pkg->resources.push_back(std::move(e));
      spans.emplace_back(r);
    }
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(S::ScenePackage::Pack(fbb, pkg.get()), S::ScenePackageIdentifier());
    const std::span<const std::uint8_t> ir(fbb.GetBufferPointer(), fbb.GetSize());
    return ir::serialize_container(ir, spans, {}, 0, ir::Hash{});
  }
};

/// A built package: the .pldn bytes and the container over them.
struct Built {
  std::vector<std::uint8_t> file;
  std::optional<ir::Container> container;
};

inline std::string messages(const ir::Diagnostics& d) {
  std::string out;
  for (const ir::Diagnostic& x : d.items()) out += std::string(x.code->code) + ": " + x.message + "\n";
  return out;
}

/// Builds through K1's stages, then `later` (standing in for a later child's stage,
/// such as K9's layout); fails the test on any diagnostic. `undrawn`: with what no renderer draws yet.
inline std::unique_ptr<Built> build(Package& p, const std::function<void(ir::PackageBuild&)>& later = {}, bool undrawn = false) {
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = p.wire();
  std::optional<ir::BuiltPackage> built;
  if (!later) {
    built = ir::build_package(wire, d, {.allow_undrawn = undrawn});
  } else if (auto pb = ir::PackageBuild::from_wire(wire, d);
             pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) &&
             ir::bake_stage(*pb, d) && ir::entity_stage(*pb, d)) {
    later(*pb);
    built = pb->finish(d);
  }
  EXPECT_TRUE(built) << messages(d);
  if (!built) return nullptr;
  auto out = std::make_unique<Built>();
  out->file = std::move(built->file);
  out->container = ir::parse_container(out->file, ir::Verify::Full, d);
  EXPECT_TRUE(out->container) << messages(d);
  return out->container ? std::move(out) : nullptr;
}

/// A bake row written by hand (C3 AD13: a StepClip's samples chosen by the test): a
/// BakedTrackData resource for (track, clip), in place of any row the bake stage wrote for it,
/// the package's rows kept sorted.
struct HandBake {
  std::uint32_t track = 0, clip = 0;
  std::int64_t step = 0;  // Flicks between samples
  std::uint32_t dims = 1;
  std::vector<double> values, derivatives;  // derivatives empty: a step clip's samples
};
inline void add_bakes(ir::PackageBuild& pb, const std::vector<HandBake>& rows) {
  for (const HandBake& r : rows) {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    auto bytes = finish(fbb, S::CreateBakedTrackDataDirect(fbb, r.step, r.dims, &r.values, &r.derivatives));
    const std::uint32_t index = pb.add_resource(std::move(bytes));
    auto& rows_now = pb.object().baked->tracks;
    std::erase_if(rows_now, [&](const auto& x) { return x->track == r.track && x->clip == r.clip; });
    auto row = std::make_unique<S::BakedTrackT>();
    row->track = r.track;
    row->clip = r.clip;
    row->data = std::make_unique<S::ResourceRef>(index);
    pb.object().baked->tracks.push_back(std::move(row));
  }
  auto& tracks = pb.object().baked->tracks;
  std::sort(tracks.begin(), tracks.end(),
            [](const auto& a, const auto& b) { return std::pair(a->track, a->clip) < std::pair(b->track, b->clip); });
}

inline std::optional<SceneEvaluator> evaluator(const Built& b) {
  ir::Diagnostics d;
  auto e = SceneEvaluator::create(*b.container, d);
  EXPECT_TRUE(e) << messages(d);
  return e;
}

inline std::vector<std::uint8_t> snapshot_of(const SceneEvaluator& e, std::int64_t frame, std::uint32_t steps = 1) {
  ir::Diagnostics d;
  auto s = e.snapshot(frame, {steps}, d);
  EXPECT_TRUE(s) << messages(d);
  return s ? *s : std::vector<std::uint8_t>{};
}

inline const S::FrameSnapshot& root(const std::vector<std::uint8_t>& bytes) {
  return *flatbuffers::GetRoot<S::FrameSnapshot>(bytes.data());
}

inline ir::Hash key_of(const SceneEvaluator& e, std::int64_t frame, std::uint32_t steps = 1) {
  return ir::frame_key(root(snapshot_of(e, frame, steps)));
}

}  // namespace palladion::eval::test
