// Packages built by hand and through K1's build stages, for the scene-evaluation
// tests: the fixture's nodes, tracks and timing (scene_fixture.h), plus node kinds
// with their resources, a frame rate given as a rational, and the build itself.
#pragma once
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/eval/shaders.h"
#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/keys.h"
#include "palladion/ir/shader_source.h"
#include "scene_fixture.h"

namespace palladion::eval::test {

template <class T>
std::vector<std::uint8_t> finish(flatbuffers::FlatBufferBuilder& fbb, flatbuffers::Offset<T> root) {
  fbb.Finish(root);
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

inline std::vector<std::uint8_t> path_data(const std::vector<S::PathVerb>& verbs, const std::vector<double>& points,
                                           const std::vector<float>& widths = {}) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  std::vector<std::uint8_t> v;
  for (S::PathVerb x : verbs) v.push_back(std::uint8_t(x));
  return finish(fbb, S::CreatePathDataDirect(fbb, &v, &points, widths.empty() ? nullptr : &widths));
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
/// The same, with a stroke's width at each point.
inline std::vector<std::uint8_t> verbs_with_widths(const std::vector<S::PathVerb>& verbs, const std::vector<float>& widths) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  std::vector<std::uint8_t> v;
  for (S::PathVerb x : verbs) v.push_back(std::uint8_t(x));
  return finish(fbb, S::CreatePathVerbsDirect(fbb, &v, nullptr, &widths));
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

/// A blob of 32 bytes `k`, and an ImageData that names it as its file. None of these opens it.
inline S::BlobDigest blob_digest(std::uint8_t k) {
  std::array<std::uint8_t, 32> bytes;
  bytes.fill(k);
  return S::BlobDigest(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(bytes));
}
inline std::vector<std::uint8_t> image_file(std::uint32_t width, std::uint32_t height, std::uint8_t k, bool opaque) {
  flatbuffers::FlatBufferBuilder fbb;
  const S::BlobDigest file = blob_digest(k);
  return finish(fbb, S::CreateImageDataDirect(fbb, width, height, nullptr, nullptr, 0, nullptr, &file, opaque));
}

/// An ImageData of numbers, `channels` a pixel.
inline std::vector<std::uint8_t> number_data(std::uint32_t width, std::uint32_t height, std::uint8_t channels, const std::vector<std::uint16_t>& numbers) {
  flatbuffers::FlatBufferBuilder fbb;
  return finish(fbb, S::CreateImageDataDirect(fbb, width, height, nullptr, &numbers, channels));
}
/// An ImageData of 16-bit floats, three a pixel: a sky's picture.
inline std::vector<std::uint8_t> half_data(std::uint32_t width, std::uint32_t height, const std::vector<std::uint16_t>& halves, std::uint8_t channels = 3) {
  flatbuffers::FlatBufferBuilder fbb;
  return finish(fbb, S::CreateImageDataDirect(fbb, width, height, nullptr, nullptr, channels, &halves));
}
/// How far each place of `size` is from the line x = `at`, over `width` cells: 0 and 65535 stand for -100 and 100.
inline std::vector<std::uint8_t> line_data(std::uint32_t width, double size, double at) {
  std::vector<std::uint16_t> v;
  for (int y = 0; y < 4; ++y)
    for (std::uint32_t x = 0; x < width; ++x) v.push_back(std::uint16_t(std::lround(((x + 0.5) * size / width - at + 100) / 200 * 65535)));
  return number_data(width, 4, 1, v);
}

/// A ShaderSource resource: a path and a text for each file.
inline std::vector<std::uint8_t> shader_source(const std::vector<std::pair<std::string, std::string>>& files) {
  return ir::shader_source_bytes(files);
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
  /// A ColorScale of these colours; `none` where given is the colour of what has no value.
  std::uint32_t color_scale(const std::vector<Stop>& stops, std::array<double, 2> range = {0, 1}, S::ScaleSpacing spacing = S::ScaleSpacing::Even,
                            std::optional<std::array<double, 3>> none = {}, S::Interpolation interpolation = S::Interpolation::OkLab) {
    S::ColorScaleT c;
    c.stops = stop_list(stops);
    c.spacing = spacing, c.interpolation = interpolation;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    const std::uint32_t i = add(std::move(k), 0, "ColorScale");
    base(i, S::PropertyId::ScaleRange, constant({range[0], range[1]}));
    base(i, S::PropertyId::Opacity, constant({none ? 1.0 : 0.0}));
    if (none) base(i, S::PropertyId::FillColor, constant({(*none)[0], (*none)[1], (*none)[2]}));
    return i;
  }
  /// The component of a scale's colour for a value, its range read (package.fbs ColorScale, expr.fbs ScaleColor).
  E scale_color(std::uint32_t scale, E value, std::uint32_t component) {
    E ends[2];
    for (std::uint32_t k = 0; k < 2; ++k) {
      auto r = std::make_unique<S::ReadT>();
      r->node = scale, r->channel = S::ReadChannel::Property, r->property = S::PropertyId::ScaleRange, r->component = k;
      auto& reads = pkg->composition->reads;
      const auto at = std::find_if(reads.begin(), reads.end(), [&](const auto& x) {
        return x->node == r->node && x->channel == r->channel && x->property == r->property && x->component == k;
      });
      ends[k] = b.read(std::uint32_t(at - reads.begin()));
      if (at == reads.end()) reads.push_back(std::move(r));
    }
    auto c = std::make_unique<S::ColumnReadT>();
    c->table = scale, c->component = component;
    pkg->composition->column_reads.push_back(std::move(c));
    return b.scale_color(nullptr, std::uint32_t(pkg->composition->column_reads.size() - 1), value, ends[0], ends[1]);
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
  /// One more blob, after those that there are: its place, which is one less than the byte that it is named by (blob_digest).
  std::uint32_t blob(const std::string& role) {
    auto b = std::make_unique<S::BlobT>();
    b->digest = std::make_unique<S::BlobDigest>(blob_digest(std::uint8_t(pkg->blobs.size() + 1)));
    b->role = role;
    pkg->blobs.push_back(std::move(b));
    return std::uint32_t(pkg->blobs.size() - 1);
  }
  /// A Footage of a file of 120 frames at 30 a second, 64 by 36, and an ImagePaint that shows node `of`.
  std::uint32_t footage(std::uint32_t parent = 0, std::function<void(S::FootageT&)> with = {}) {
    S::FootageT f;
    f.file = std::make_unique<S::ClipFileT>();
    f.file->blob = std::uint32_t(pkg->blobs.size());
    f.file->frames = 120, f.file->rate = std::make_unique<S::Rational>(30, 1), f.file->width = 64, f.file->height = 36;
    f.file->primaries = 1, f.file->transfer = 1, f.file->matrix = 1;
    blob("footage");
    if (with) with(f);
    S::NodeKindUnion k;
    k.Set(std::move(f));
    return add(std::move(k), parent, "Footage");
  }
  /// What a camera sees, as a picture (package.fbs View).
  std::uint32_t view(S::ViewT v = {}, std::uint32_t parent = 0) {
    S::FootageT f;
    f.view = std::make_unique<S::ViewT>(std::move(v));
    S::NodeKindUnion k;
    k.Set(std::move(f));
    return add(std::move(k), parent, "Footage");
  }
  std::uint32_t video_paint(std::uint32_t of, std::uint32_t parent = 0) {
    S::ImagePaintT p;
    p.footage = of;
    S::NodeKindUnion k;
    k.Set(std::move(p));
    return add(std::move(k), parent, "ImagePaint");
  }
  /// A FieldPaint of `stops`, `size` wide and high, and a FieldSet of it (package.fbs).
  std::uint32_t field_paint(std::uint32_t stops, std::array<double, 2> size, std::uint32_t parent = 0) {
    S::FieldPaintT p;
    p.stops = stops;
    p.width = size[0], p.height = size[1];
    S::NodeKindUnion k;
    k.Set(std::move(p));
    return add(std::move(k), parent, "FieldPaint");
  }
  std::uint32_t field_set(std::uint32_t field, std::vector<std::uint8_t> numbers, std::array<double, 2> ends, double weight = 1) {
    S::FieldSetT p;
    p.data = std::make_unique<S::ResourceRef>(ref(std::move(numbers)));
    p.distance_low = ends[0], p.distance_high = ends[1];
    S::NodeKindUnion k;
    k.Set(std::move(p));
    const std::uint32_t i = add(std::move(k), field, "FieldSet");
    base(i, S::PropertyId::FieldWeight, constant({weight}));
    return i;
  }
  /// A Form of `pieces` whose marks are `values`, four numbers each; a lamp at (x, y, z), or a direction; a FormPaint of a
  /// form; and a light of it from `lamp` by `stops` (package.fbs).
  std::uint32_t form(std::vector<std::uint32_t> values, const std::vector<S::FormPieceT>& pieces, std::uint32_t parent = 0) {
    S::FormT f;
    f.values = std::make_unique<S::ExprRefT>();
    f.values->outputs = std::move(values);
    for (const S::FormPieceT& p : pieces) f.pieces.push_back(std::make_unique<S::FormPieceT>(p));
    S::NodeKindUnion k;
    k.Set(std::move(f));
    return add(std::move(k), parent, "Form");
  }
  std::uint32_t form_lamp(std::array<double, 3> at, std::uint32_t parent = 0, S::FormLampKind kind = S::FormLampKind::Near) {
    S::FormLampT l;
    l.kind = kind;
    S::NodeKindUnion k;
    k.Set(std::move(l));
    const std::uint32_t i = add(std::move(k), parent, "FormLamp");
    base(i, S::PropertyId::Translation, constant({at[0], at[1], at[2]}));
    return i;
  }
  std::uint32_t form_paint(std::uint32_t form, std::array<double, 3> color, std::uint32_t parent = 0) {
    S::FormPaintT p;
    p.form = form;
    S::NodeKindUnion k;
    k.Set(std::move(p));
    const std::uint32_t i = add(std::move(k), parent, "FormPaint");
    base(i, S::PropertyId::FillColor, constant({color[0], color[1], color[2]}));
    return i;
  }
  std::uint32_t form_light(std::uint32_t paint, std::uint32_t lamp, std::uint32_t stops, double at = 0, double softness = 0) {
    S::FormLightT l;
    l.lamp = lamp, l.stops = stops;
    S::NodeKindUnion k;
    k.Set(std::move(l));
    const std::uint32_t i = add(std::move(k), paint, "FormLight");
    base(i, S::PropertyId::LightAt, constant({at}));
    base(i, S::PropertyId::LightSoftness, constant({softness}));
    return i;
  }
  /// `node` shades what `paint` lights, with `form`, or without one with that of its own fill (package.fbs FormCaster).
  S::FormCasterT& cast(std::uint32_t paint, std::uint32_t node, std::uint32_t form = 0xFFFFFFFFu, double raise = 0) {
    auto& c = pkg->composition->nodes[paint]->kind.AsFormPaint()->casters.emplace_back(std::make_unique<S::FormCasterT>());
    c->node = node, c->form = form, c->raise = raise;
    return *c;
  }
  /// An Edge as wide as `softness`, or as wide at each of `places` (x, y, a share of it); `path` has it (package.fbs).
  std::uint32_t edge(double softness, const std::vector<std::array<double, 3>>& places = {}, std::uint32_t parent = 0) {
    S::NodeKindUnion k;
    k.Set(S::EdgeT{});
    const std::uint32_t e = add(std::move(k), parent, "Edge");
    base(e, S::PropertyId::EdgeSoftness, constant({softness}));
    for (const auto& p : places) {
      S::NodeKindUnion one;
      one.Set(S::EdgePlaceT{});
      const std::uint32_t i = add(std::move(one), e, "EdgePlace");
      base(i, S::PropertyId::Translation, constant({p[0], p[1], 0}));
      base(i, S::PropertyId::EdgeSoftness, constant({p[2]}));
    }
    return e;
  }
  S::EdgeT& edge_with(std::uint32_t path, std::uint32_t e) {
    pkg->composition->nodes[path]->kind.AsPath2D()->edge = e;
    return *pkg->composition->nodes[e]->kind.AsEdge();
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
  /// The scene's FrameFinish node, named by the composition. `over`: the nodes fixed to the frame.
  std::uint32_t picture_finish(std::vector<std::uint32_t> over = {}, std::uint32_t parent = 0) {
    S::FrameFinishT f;
    f.over = std::move(over);
    S::NodeKindUnion k;
    k.Set(std::move(f));
    return pkg->composition->finish = add(std::move(k), parent, "FrameFinish");
  }
  // -- shaders (package.fbs Shader)
  /// The type `type` of a source of one file.
  std::uint32_t shader(S::ShaderPoint point, const std::string& type, const std::string& text = "", std::uint32_t parent = 0) {
    S::ShaderT s;
    s.point = point;
    s.type_name = type;
    s.source = std::make_unique<S::ResourceRef>(ref(shader_source({{"look.slang", text}})));
    if (point == S::ShaderPoint::DataTexel) s.width = 64, s.height = 32;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    return add(std::move(k), parent, "Shader");
  }
  S::ShaderT& shader_of(std::uint32_t node) { return *pkg->composition->nodes[node]->kind.AsShader(); }
  std::uint32_t shader_value(std::uint32_t shader, const std::string& field, std::vector<double> value, std::uint32_t element = 0) {
    S::ShaderValueT v;
    v.field = field;
    v.element = element;
    v.size = std::uint8_t(value.size());
    S::NodeKindUnion k;
    k.Set(std::move(v));
    const std::uint32_t i = add(std::move(k), shader, "ShaderValue");
    value.resize(4, 0);
    base(i, S::PropertyId::ShaderElement, constant(value));
    return i;
  }
  /// `graph`'s outputs as the formula `field` of `shader`, over its Params: the first `takes` what the shader asks it at. A Time in it is
  /// the Param `takes`, for which the scene gives `<field>.given`.
  void shader_formula(std::uint32_t shader, const std::string& field, std::uint32_t takes, const Graph& graph, std::vector<std::uint32_t> outputs) {
    const auto before = std::uint32_t(b.graph.nodes.size());
    for (ExprNode n : graph.nodes) {
      for (std::uint32_t* o : {&n.a, &n.b, &n.c})
        if (*o != kNone) *o += before;
      for (std::uint32_t& o : n.args) o += before;
      if (n.op == ExprOp::Time) n.op = ExprOp::Param, n.index = takes;
      b.graph.nodes.push_back(std::move(n));
    }
    for (std::uint32_t& o : outputs) o += before;
    auto f = std::make_unique<S::ShaderFormulaT>();
    f->field = field, f->takes = std::uint8_t(takes);
    f->formula = std::make_unique<S::ExprRefT>();
    f->formula->outputs = std::move(outputs);
    shader_of(shader).formulas.push_back(std::move(f));
  }
  /// The texture `field` of `shader`, from an image, or from what node `made` makes.
  void shader_texture(std::uint32_t shader, const std::string& field, std::vector<std::uint8_t> image, std::uint32_t made = 0xFFFFFFFFu) {
    auto t = std::make_unique<S::ShaderTextureT>();
    t->field = field;
    t->node = made;
    if (!image.empty()) t->image = std::make_unique<S::ResourceRef>(ref(std::move(image)));
    shader_of(shader).textures.push_back(std::move(t));
  }
  /// Numbers on a grid (package.fbs SampledField), whose columns and samples `grid_column` and `grid_samples` give.
  std::uint32_t grid(const std::vector<S::FieldAxisT>& axes, std::int64_t step = 0) {
    S::SampledFieldT f;
    for (const S::FieldAxisT& a : axes) f.axes.push_back(std::make_unique<S::FieldAxisT>(a));
    f.sample_step = step;
    S::NodeKindUnion k;
    k.Set(std::move(f));
    return add(std::move(k), 0, "Field");
  }
  S::SampledFieldT& grid_of(std::uint32_t node) { return *pkg->composition->nodes[node]->kind.AsSampledField(); }
  /// A column: of these constants, or of the samples where there are none.
  S::ColumnT& grid_column(std::uint32_t node, std::string name, std::uint8_t width, std::vector<std::uint8_t> data = {}, S::ColumnKind kind = S::ColumnKind::Number) {
    auto c = std::make_unique<S::ColumnT>();
    c->name = std::move(name), c->kind = kind, c->width = width, c->source = data.empty() ? S::ColumnSource::Sampled : S::ColumnSource::Constant;
    if (!data.empty()) c->data = std::make_unique<S::ResourceRef>(ref(std::move(data)));
    grid_of(node).columns.push_back(std::move(c));
    return *grid_of(node).columns.back();
  }
  void grid_samples(std::uint32_t node, std::uint32_t count, std::vector<std::vector<std::uint8_t>> values) {
    auto s = std::make_unique<S::TableSamplesT>();
    s->count = count;
    for (auto& v : values) s->values.push_back(ref(std::move(v)));
    grid_of(node).samples.push_back(std::move(s));
  }
  /// A field of `shader` that reads a column of it.
  void shader_grid(std::uint32_t shader, const std::string& field, std::uint32_t node, std::uint32_t column) {
    shader_texture(shader, field, {}, node);
    shader_of(shader).textures.back()->column = column;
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
    l.terms = sum(terms);
    return l;
  }
  std::vector<std::unique_ptr<S::LinearTermT>> sum(const std::vector<Term>& terms) {
    std::vector<std::unique_ptr<S::LinearTermT>> out;
    for (const Term& t : terms) {
      auto x = std::make_unique<S::LinearTermT>();
      x->data = std::make_unique<S::ResourceRef>(ref(t.data));
      x->values = std::make_unique<S::ExprRefT>();
      for (const E& v : t.values) x->values->outputs.push_back(v.id);
      out.push_back(std::move(x));
    }
    return out;
  }
  /// A net at rest (package.fbs RestMesh): x, y of each corner, three corners a triangle, and what gives the corners now.
  std::uint32_t rest_mesh(std::vector<float> places, std::vector<std::uint32_t> triangles, const std::vector<Term>& terms, std::uint32_t parent = 0) {
    S::RestPlacesT net;
    net.places = std::move(places), net.triangles = std::move(triangles);
    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(S::RestPlaces::Pack(fbb, &net));
    S::RestMeshT m;
    m.mesh = std::make_unique<S::ResourceRef>(ref({fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()}));
    m.terms = sum(terms);
    S::NodeKindUnion k;
    k.Set(std::move(m));
    return add(std::move(k), parent, "RestMesh");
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
  /// `node`, a path or a letter of one drawing, or one that became something once, becomes what `target` draws over
  /// `during`, at an even pace by its own Value (its x, and the second time its y), and is that from then on. Returns the interval of no length at which its Choice turns: `during` follows that.
  std::uint32_t become(std::uint32_t node, const End& target, std::uint32_t during) {
    using P = S::PropertyId;
    S::NodeT& n = *pkg->composition->nodes[node];
    const bool letter = n.kind.AsGlyph();
    S::PathSwitchT* had = letter ? nullptr : n.kind.AsPath2D()->source.AsPathSwitch();
    const std::uint32_t before = letter ? std::uint32_t(n.kind.AsGlyph()->outlines.size()) : had ? 1u : 0u;  // changes
    auto progress = std::make_unique<S::ReadT>();
    progress->node = node, progress->channel = S::ReadChannel::Property, progress->property = P::Value, progress->component = before;
    pkg->composition->reads.push_back(std::move(progress));
    const E a = b.read(std::uint32_t(pkg->composition->reads.size() - 1)), rest = 1.0 - a, zero = b.constant(0);
    auto next = std::make_unique<S::PathAlternateT>();
    next->source = captured({node, before + (letter ? 0u : 1u)}, target, during, {rest, zero, zero, rest, a, zero, zero, a});
    if (letter) {
      n.kind.AsGlyph()->outlines.push_back(std::move(next));
    } else if (had) {
      had->alternates.push_back(std::move(next));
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
    const auto choice = constant({before + (letter ? 1.0 : 2.0)});
    tween(node, P::Choice, now, choice, choice);
    tween(node, P::Value, during, constant({before ? 1.0 : 0.0, 0}), constant({1, before ? 1.0 : 0.0}));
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
  void lies_on(std::uint32_t path, std::uint32_t net) { pkg->composition->nodes[path]->kind.AsPath2D()->rest = net; }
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
  S::MappedPathT mapped(std::vector<std::uint8_t> verbs, std::vector<std::uint8_t> data, const std::vector<E>& map,
                        const std::vector<E>& keep = {}) {
    S::MappedPathT m;
    m.verbs = std::make_unique<S::ResourceRef>(ref(std::move(verbs)));
    m.data = std::make_unique<S::ResourceRef>(ref(std::move(data)));
    m.map = std::make_unique<S::ExprRefT>();
    for (const E& v : map) m.map->outputs.push_back(v.id);
    if (!keep.empty()) m.keep = std::make_unique<S::ExprRefT>();
    for (const E& v : keep) m.keep->outputs.push_back(v.id);
    return m;
  }
  /// A MappedPath: a LinearData's bytes, a row a point, and x, y (and a width) from its columns as Params.
  std::uint32_t mapped_path(std::uint32_t parent, std::vector<std::uint8_t> verbs, std::vector<std::uint8_t> data,
                            const std::vector<E>& map, const std::vector<E>& keep = {}) {
    S::PathSourceUnion u;
    u.Set(mapped(std::move(verbs), std::move(data), map, keep));
    return path2d(parent, std::move(u), "MappedPath");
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
  std::uint32_t density(S::DensityKind kind, bool covers = false, std::uint32_t parent = 0) {
    S::DensityT a;
    a.kind = kind, a.covers = covers;
    S::NodeKindUnion k;
    k.Set(std::move(a));
    return add(std::move(k), parent, "Density");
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
/// such as K9's layout); fails the test on any diagnostic.
inline std::unique_ptr<Built> build(Package& p, const std::function<void(ir::PackageBuild&)>& later = {}, const ir::Blobs* blobs = nullptr) {
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = p.wire();
  std::optional<ir::BuiltPackage> built;
  if (!later) {
    built = ir::build_package(wire, d, {.blobs = blobs});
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

inline S::FieldAxisT axis(std::uint32_t count, double first = 0, double step = 1, S::Spread past = S::Spread::Pad) {
  S::FieldAxisT a;
  a.count = count, a.first = first, a.step = step, a.past = past;
  return a;
}
/// A ColumnData of floats of 16, 32 or 64 bits, by their type.
template <class T>
std::vector<std::uint8_t> column_data(const std::vector<T>& v) {
  flatbuffers::FlatBufferBuilder fb;
  if constexpr (std::is_same_v<T, double>) fb.Finish(S::CreateColumnDataDirect(fb, nullptr, &v));
  else if constexpr (std::is_same_v<T, float>) fb.Finish(S::CreateColumnDataDirect(fb, &v));
  else fb.Finish(S::CreateColumnDataDirect(fb, nullptr, nullptr, &v));
  return {fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()};
}

/// What the shader stage finds in a source, written by hand: a field of Params.
inline S::ShaderFieldT shader_field(std::string name, S::ShaderFieldType type, std::uint8_t size = 1, std::uint32_t elements = 1) {
  S::ShaderFieldT f;
  f.name = std::move(name), f.type = type, f.size = size, f.elements = elements;
  return f;
}
/// Baked.shaders by type name, for build()'s `later`: a row for each node's source and type, and what compiled them.
inline void add_shaders(ir::PackageBuild& pb, const std::map<std::string, std::vector<S::ShaderFieldT>>& types,
                        const std::string& module_text = "module shader;", const std::string& compiler = "2026.23.1") {
  auto& pkg = pb.object();
  for (std::uint32_t i = 0; i < pkg.composition->nodes.size(); ++i) {
    const S::ShaderT* s = pkg.composition->nodes[i]->kind.AsShader();
    if (!s || baked_shader(pb.view(), i) >= 0) continue;
    auto row = std::make_unique<S::BakedShaderT>();
    row->source = std::make_unique<S::ResourceRef>(*s->source);
    row->type_name = s->type_name;
    row->point = s->point;
    for (const S::ShaderFieldT& f : types.at(s->type_name)) row->fields.push_back(std::make_unique<S::ShaderFieldT>(f));
    pb.object().baked->shaders.push_back(std::move(row));
  }
  auto b = std::make_unique<S::ShaderBuildT>();
  b->module_ = std::make_unique<S::ResourceRef>(pb.add_resource(shader_source({{"palladion/shader.slang", module_text}})));
  b->compiler = compiler;
  b->generator = std::make_unique<S::Hash256>();
  pb.object().baked->shader_build = std::move(b);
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

/// The digest of every frame's snapshot bytes and, apart from them, of its frame key, at each of `shutters` steps in turn.
/// The sharp frames (one step) and the blurred ones are pinned apart: where a shutter's steps stand moves the second alone.
struct FramesDigest {
  std::string snapshots, keys;
};
inline FramesDigest digest_of_frames(const SceneEvaluator& e, std::initializer_list<std::uint32_t> shutters) {
  std::vector<std::uint8_t> snapshots, keys;
  for (std::uint32_t steps : shutters)
    for (std::int64_t f = 0; f < e.duration() + 2; ++f) {
      const auto snap = snapshot_of(e, f, steps);
      const ir::Hash k = ir::frame_key(root(snap));
      snapshots.insert(snapshots.end(), snap.begin(), snap.end());
      keys.insert(keys.end(), k.bytes.begin(), k.bytes.end());
    }
  return {ir::blake3(snapshots).hex(), ir::blake3(keys).hex()};
}

}  // namespace palladion::eval::test
