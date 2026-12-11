// The frame program (program.h): open, per-frame values, generated geometry, keys.
#include "program.h"

#include <blake3.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include "palladion/ir/hash.h"
#include "palladion/ir/snapshot.h"

namespace fv {

namespace {

namespace ir = palladion::ir;

float f32(double v) { return static_cast<float>(v); }
double clamp01(double v) { return v > 0 ? (v < 1 ? v : 1) : 0; }
double z_order(double z) { return std::isnan(z) ? 0.0 : z; }
constexpr Mat4 kIdentity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

/// BLAKE3 over a domain string and parts.
class H {
 public:
  explicit H(std::string_view domain) {
    blake3_hasher_init(&h_);
    u64(domain.size());
    bytes(domain.data(), domain.size());
  }
  H& bytes(const void* p, std::size_t n) {
    blake3_hasher_update(&h_, p, n);
    return *this;
  }
  H& u8(std::uint8_t v) { return bytes(&v, 1); }
  H& u32(std::uint32_t v) { return bytes(&v, 4); }
  H& u64(std::uint64_t v) { return bytes(&v, 8); }
  H& f32(float v) { return bytes(&v, 4); }
  H& f64(double v) { return bytes(&v, 8); }
  H& hash(const Hash& v) { return bytes(v.bytes.data(), v.bytes.size()); }
  Hash done() {
    Hash out;
    blake3_hasher_finalize(&h_, out.bytes.data(), out.bytes.size());
    return out;
  }

 private:
  blake3_hasher h_;
};

/// Calls `emit` on the nodes under `siblings` in paint order, skipping hidden subtrees
/// (production's Realizer::paint).
template <class Emit>
void paint(const Impl& e, const EvaluatedScene& sc, std::span<const std::uint32_t> siblings, Emit&& emit) {
  std::vector<std::uint32_t> order(siblings.begin(), siblings.end());
  std::stable_sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) {
    return z_order(sc.nodes[a][S::PropertyId::ZIndex][0]) < z_order(sc.nodes[b][S::PropertyId::ZIndex][0]);
  });
  for (std::uint32_t i : order) {
    if (!sc.nodes[i].visible) continue;
    emit(i);
    paint(e, sc, e.nodes[i].children, emit);
  }
}

/// The same order with nothing skipped: every slot that could ever draw, at the scene's z.
template <class Emit>
void paint_all(const Impl& e, const EvaluatedScene& sc, std::span<const std::uint32_t> siblings, Emit&& emit) {
  std::vector<std::uint32_t> order(siblings.begin(), siblings.end());
  std::stable_sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) {
    return z_order(sc.nodes[a][S::PropertyId::ZIndex][0]) < z_order(sc.nodes[b][S::PropertyId::ZIndex][0]);
  });
  for (std::uint32_t i : order) {
    emit(i);
    paint_all(e, sc, e.nodes[i].children, emit);
  }
}

S::Mat4f mat4f(const Mat4& m) {
  float f[16];
  for (int i = 0; i < 16; ++i) f[i] = f32(m[i]);
  return S::Mat4f(flatbuffers::span<const float, 16>(f));
}
S::Hash256 hash256(const Hash& h) { return S::Hash256(flatbuffers::span<const std::uint8_t, 32>(h.bytes)); }
bool same(const S::Mat4f& a, const S::Mat4f& b) { return std::memcmp(&a, &b, sizeof(S::Mat4f)) == 0; }

Hash output_key(const S::InlinePathT& g) {
  return H("fv.gen.output.v1")
      .u64(g.verbs.size())
      .bytes(g.verbs.data(), g.verbs.size())
      .u64(g.points.size())
      .bytes(g.points.data(), g.points.size() * sizeof(S::Vec2f))
      .done();
}

std::size_t path_bytes(const S::InlinePathT& g) { return g.verbs.size() + g.points.size() * sizeof(S::Vec2f); }

template <class T>
Hash packed_hash(const T* table) {
  // Production's canonical hash of a section: packed, then canonically encoded.
  flatbuffers::FlatBufferBuilder fbb(1024);
  fbb.ForceDefaults(true);
  fbb.Finish(T::TableType::Pack(fbb, table));
  return ir::canonical_hash(*flatbuffers::GetRoot<typename T::TableType>(fbb.GetBufferPointer()));
}

}  // namespace

Hash blake(std::string_view domain, const void* data, std::size_t n) { return H(domain).bytes(data, n).done(); }

void DrawRec::finish() {
  H h("fv.draw2d.v1");
  h.u8(inline_path).hash(geo).bytes(transform.data(), 24).u8(has_scene_map);
  if (has_scene_map) h.bytes(scene_map.data(), 24);
  h.u8(std::uint8_t(fill_rule)).u8(stroked);
  if (stroked) h.f32(width).u8(std::uint8_t(join)).u8(std::uint8_t(cap)).f32(miter);
  h.bytes(color.data(), 16).f32(opacity);
  leaf = h.done();
}

std::unique_ptr<S::Draw2DT> to_draw2d(const DrawRec& r) {
  auto d = std::make_unique<S::Draw2DT>();
  d->entity = r.entity;
  if (r.inline_path) {
    d->geometry.Set(S::InlinePathT(*r.path));
  } else {
    S::PathGeometryT g;
    g.path = std::make_unique<S::Hash256>(hash256(r.geo));
    d->geometry.Set(std::move(g));
  }
  d->transform = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(r.transform.data(), 6));
  if (r.has_scene_map)
    d->scene_map = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(r.scene_map.data(), 6));
  S::SolidPaintT paint;
  paint.color = std::make_unique<S::Vec4f>(r.color[0], r.color[1], r.color[2], r.color[3]);
  d->paint.Set(std::move(paint));
  d->opacity = r.opacity;
  d->fill_rule = r.fill_rule;
  if (r.stroked) {
    d->stroke = std::make_unique<S::StrokeT>();
    d->stroke->width = r.width;
    d->stroke->join = r.join;
    d->stroke->cap = r.cap;
    d->stroke->miter_limit = r.miter;
  }
  return d;
}

// ------------------------------------------------------------------------- records

unsigned Program::records(EvaluatedScene& sc, std::uint32_t i, const Mat4& transform, bool overlay, bool inline_rule,
                          DrawRec out[2], std::vector<std::pair<std::uint32_t, std::int64_t>>& unresolved,
                          std::uint64_t* gen_ns, const Hash* id) const {
  const Impl& e = *e_;
  const NodePrep& p = e.nodes[i];
  const EvaluatedNode& n = sc.nodes[i];
  if (!opacity_shows(n.opacity)) return 0;
  const float opacity = f32(clamp01(n.opacity));
  const bool fills = fill_shows(n[S::PropertyId::FillOpacity][0]);
  const bool strokes = stroke_shows(stroke_width(n), n[S::PropertyId::StrokeOpacity][0]);
  if (!fills && !strokes) return 0;
  const float fill = f32(clamp01(n[S::PropertyId::FillOpacity][0]));
  const float width = f32(stroke_width(n));
  const float stroke = f32(clamp01(n[S::PropertyId::StrokeOpacity][0]));
  if (n.geometry.path && !n.geometry.path->complete) {
    unresolved.emplace_back(i, sc.time);
    return 0;
  }
  // Geometry (production's Realizer::geometry): a resource by hash, or a path narrowed (and cut
  // to the view where the node is a clipped curve) once per distinct source and cut (M2).
  bool is_inline = false;
  Hash geo;
  std::shared_ptr<const S::InlinePathT> path;
  if (n.geometry.kind == NodeGeometry::Kind::PathResource && !inline_rule) {
    geo = n.geometry.resource;
  } else {
    const std::uint64_t t0 = gen_ns ? now_ns() : 0;
    std::shared_ptr<const EvaluatedPath> src;
    if (n.geometry.kind == NodeGeometry::Kind::PathResource)
      src = p.ops_source_at(n);  // another step of the frame draws it cut: inline here too
    else if (n.geometry.kind == NodeGeometry::Kind::Path)
      src = n.geometry.path;
    if (!src) {
      if (gen_ns) *gen_ns += now_ns() - t0;
      return 0;
    }
    const bool clipped = overlay && p.clipped_curve && n.geometry.kind == NodeGeometry::Kind::Path;
    std::array<double, 2> half{};
    if (clipped) half = drawn_half_extents(e, n, i);
    // M2's key is values all the way down: the source's value identity (an M1 key, a resident
    // path's content hash, or an uncut resource's hash), then the cut's inputs by their bits.
    Hash source_id;
    if (n.geometry.kind == NodeGeometry::Kind::PathResource)
      source_id = H("fv.uncut.v1").hash(n.geometry.resource).done();
    else if (id)
      source_id = *id;
    std::optional<Hash> key;
    if (options_.memo && !source_id.is_zero()) {
      H h("fv.m2.v2");
      h.hash(source_id).u8(clipped);
      if (clipped) h.bytes(n.world.data(), sizeof(Mat4)).bytes(half.data(), sizeof half);
      key = h.done();
    }
    std::optional<Narrowed> hit = key ? m2.find(*key) : std::nullopt;
    if (!hit) {
      const std::shared_ptr<const EvaluatedPath> drawn = clipped ? drawn_path(e, n, i) : src;
      auto g = std::make_shared<S::InlinePathT>(narrowed_path(*drawn));
      Narrowed v{g, g->verbs.empty() ? Hash{} : output_key(*g)};
      if (key) m2.put(*key, v);
      hit = std::move(v);
    }
    if (gen_ns) *gen_ns += now_ns() - t0;
    if (hit->path->verbs.empty()) return 0;
    path = hit->path;
    geo = hit->hash;
    is_inline = true;
  }
  const std::array<double, 6> a = affine2(transform);
  std::array<float, 6> m;
  for (int k = 0; k < 6; ++k) m[k] = f32(a[k]);
  bool has_map = false;
  std::array<float, 6> map{};
  if (overlay && p.in_view) {
    const std::array<double, 6> s = affine2(e.relative(sc, i, e.view_group, Activation{}));
    for (int k = 0; k < 6; ++k) map[k] = f32(s[k]);
    has_map = true;
  }
  auto make = [&](DrawRec& r, S::PropertyId color, float alpha) {
    r = DrawRec{};
    r.inline_path = is_inline;
    r.geo = geo;
    r.path = path;
    r.transform = m;
    r.has_scene_map = has_map;
    r.scene_map = map;
    const auto& c = n[color];
    r.color = {f32(c[0]), f32(c[1]), f32(c[2]), alpha};
    r.opacity = opacity;
    r.entity = p.entity;
  };
  unsigned drawn = 0;
  if (fills) {
    make(out[0], S::PropertyId::FillColor, fill);
    out[0].fill_rule = p.fill_rule;
    out[0].finish();
    drawn |= 1;
  }
  if (strokes) {
    make(out[1], S::PropertyId::StrokeColor, stroke);
    out[1].fill_rule = S::FillRule::NonZero;
    out[1].stroked = true;
    out[1].width = width;
    out[1].join = p.join;
    out[1].cap = p.cap;
    if (p.join == S::LineJoin::Miter)
      out[1].miter = f32(std::min(p.miter_limit, double(std::numeric_limits<float>::max())));
    out[1].finish();
    drawn |= 2;
  }
  return drawn;
}

std::optional<Hash> Program::geometry_key(const EvaluatedScene& sc, std::uint32_t i, const EvalStep& step,
                                          std::int64_t t) const {
  // Everything run_geometry reads (cpp/eval/src/scene.cpp): the step's live reads, the runtime
  // inputs, absolute time where the expression reads it, the properties its sources and path
  // operations read, and a curve's tolerance exponent (from its world stretch).
  const Impl& e = *e_;
  const NodePrep& p = e.nodes[i];
  const EvaluatedNode& n = sc.nodes[i];
  H h("fv.m1.v1");
  h.u32(i);
  h.u64(step.reads.size());
  for (std::uint32_t r : step.reads) h.f64(sc.reads[r]);
  for (double v : e.inputs) h.f64(v);
  if (m1_time[i]) h.u64(std::uint64_t(t));
  if (p.chooses) h.f64(n[S::PropertyId::Choice][0]);
  if (p.morph) h.f64(n[S::PropertyId::MorphProgress][0]);
  if (p.ops.any)
    h.f64(n[S::PropertyId::TrimStart][0]).f64(n[S::PropertyId::TrimEnd][0]).f64(n[S::PropertyId::DashOffset][0]);
  if (p.curve) {
    if (p.in_framed_box) return std::nullopt;
    const double z = p.embedding == S::Embedding::Screen ? 0.0 : 1.0;
    const Mat4& linear = n.world;
    const double u[3] = {linear[0], linear[1], z * linear[2]};
    const double v[3] = {linear[4], linear[5], z * linear[6]};
    const double uu = u[0] * u[0] + u[1] * u[1] + u[2] * u[2], vv = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    const double uv = u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
    const double tr = uu + vv, det = uu * vv - uv * uv;
    const double stretch = std::sqrt((tr + std::sqrt(std::max(0.0, tr * tr - 4 * det))) * 0.5);
    const double local = stretch > 0 && std::isfinite(stretch) ? e.curve_tolerance / stretch : e.curve_tolerance;
    int exponent = 0;
    std::frexp(std::max(local, 0x1p-1000), &exponent);
    h.u32(std::uint32_t(exponent));
  }
  return h.done();
}

// ------------------------------------------------------------------- 3D and view

std::shared_ptr<const Sections3D> Program::sections3d(std::vector<EvaluatedScene>& scenes, std::size_t nsteps) const {
  // Production's Realizer::tier1, draw3d, card and view, over the frame's first `nsteps` scenes.
  const Impl& e = *e_;
  auto out = std::make_shared<Sections3D>();
  std::array<double, 3> origin{};
  if (e.camera >= 0) {
    const Mat4& cam = scenes[0].nodes[std::size_t(e.camera)].world;
    origin = {cam[12], cam[13], cam[14]};
  }
  auto relative = [&](const Mat4& m) {
    Mat4 r = m;
    r[12] = r[12] - origin[0];
    r[13] = r[13] - origin[1];
    r[14] = r[14] - origin[2];
    return r;
  };
  auto per_step = [&](std::uint32_t node) {
    std::vector<S::Mat4f> v;
    for (std::size_t k = 0; k < nsteps; ++k) v.push_back(mat4f(relative(scenes[k].nodes[node].world)));
    if (std::all_of(v.begin(), v.end(), [&](const S::Mat4f& m) { return same(m, v[0]); })) v.resize(1);
    return v;
  };
  std::size_t values = 0;
  const EvaluatedScene& s0 = scenes[0];
  auto t = std::make_unique<S::Tier1SectionT>();
  std::vector<std::pair<std::uint32_t, std::int64_t>> unresolved;
  for (std::uint32_t i = 0; i < e.nodes.size(); ++i) {
    const NodePrep& p = e.nodes[i];
    const EvaluatedNode& n = s0.nodes[i];
    if (!n.visible) continue;
    if (p.kind == S::NodeKind::Surface) {
      const float alpha = f32(clamp01(n.opacity));
      if (alpha > 0) {
        auto d = std::make_unique<S::Tier1DrawT>();
        d->entity = p.entity;
        if (p.geometry.kind == NodeGeometry::Kind::Mesh) {
          S::MeshGeometryT g;
          g.mesh = std::make_unique<S::Hash256>(hash256(p.geometry.resource));
          d->geometry.Set(std::move(g));
        } else {
          const KernelInfo& k = p.kernel;
          S::KernelGeometryT g;
          g.kernel = std::make_unique<S::Hash256>(hash256(k.hash));
          g.outputs.assign(k.outputs.begin(), k.outputs.end());
          g.leaf_count = std::uint32_t(k.leaves.size());
          std::vector<std::vector<float>> slices;
          for (std::size_t s = 0; s < nsteps; ++s) {
            const EvaluatedScene& sc = scenes[s];
            std::vector<float> slice;
            for (std::uint32_t leaf : k.leaves)
              slice.push_back(f32(leaf == kTimeLeaf          ? FrameGrid::seconds(sc.time)
                                  : (leaf & kReadLeaf) != 0 ? sc.reads[leaf & ~kReadLeaf]
                                                            : e.inputs[leaf]));
            slices.push_back(std::move(slice));
          }
          const bool held = std::all_of(slices.begin(), slices.end(), [&](const std::vector<float>& s) {
            return s.empty() || std::memcmp(s.data(), slices[0].data(), s.size() * sizeof(float)) == 0;
          });
          for (std::size_t s = 0; s < (held ? 1 : slices.size()); ++s)
            g.params.insert(g.params.end(), slices[s].begin(), slices[s].end());
          values += g.params.size() * 4;
          g.u_samples = k.u_samples;
          g.v_samples = k.v_samples;
          g.domain = std::make_unique<S::Vec4f>(f32(k.domain[0]), f32(k.domain[1]), f32(k.domain[2]), f32(k.domain[3]));
          d->geometry.Set(std::move(g));
        }
        d->model = per_step(i);
        values += d->model.size() * 64;
        d->material = std::make_unique<S::MaterialT>();
        const auto& base = n[S::PropertyId::BaseColor];
        const auto& emission = n[S::PropertyId::Emission];
        d->material->base_color = std::make_unique<S::Vec4f>(f32(base[0]), f32(base[1]), f32(base[2]), alpha);
        d->material->metalness = f32(n[S::PropertyId::Metalness][0]);
        d->material->roughness = f32(n[S::PropertyId::Roughness][0]);
        d->material->emission = std::make_unique<S::Vec3f>(f32(emission[0]), f32(emission[1]), f32(emission[2]));
        values += 36;
        d->translucent = alpha < 1.0f;
        d->domain = p.domain == S::RadiometricDomain::Inherit ? S::RadiometricDomain::SceneReferred : p.domain;
        if (d->domain == S::RadiometricDomain::DisplayReferred) {
          d->material->metalness = 0;
          d->material->roughness = 0;
          d->material->emission = std::make_unique<S::Vec3f>(0, 0, 0);
        }
        d->double_sided = p.double_sided;
        t->draws.push_back(std::move(d));
      }
    }
    if (p.card == std::int32_t(i)) {
      // A card: its root's plane per step, and its 2D content at step 0 in plane units.
      auto c = std::make_unique<S::InWorldCardT>();
      const std::uint32_t self[1] = {i};
      EvaluatedScene& sc0 = scenes[0];
      paint(e, sc0, self, [&](std::uint32_t j) {
        if (!(e.nodes[j].draws_2d() && e.nodes[j].card == std::int32_t(i))) return;
        Mat4 m = kIdentity;
        for (std::uint32_t k = j; k != i; k = std::uint32_t(e.nodes[k].parent)) m = multiply(sc0.nodes[k].local, m);
        DrawRec r[2];
        const unsigned drawn = records(sc0, j, m, false, false, r, unresolved, nullptr);
        for (int k = 0; k < 2; ++k)
          if (drawn & (1u << k)) {
            c->draws.push_back(to_draw2d(r[k]));
            values += 48;
          }
      });
      if (!c->draws.empty()) {
        c->entity = p.entity;
        c->plane = per_step(i);
        values += c->plane.size() * 64;
        c->domain = p.domain == S::RadiometricDomain::Inherit ? S::RadiometricDomain::DisplayReferred : p.domain;
        t->cards.push_back(std::move(c));
      }
    }
  }
  t->environment = std::make_unique<S::Vec3f>(0, 0, 0);
  const bool tier1_empty = t->draws.empty() && t->cards.empty();
  if (!tier1_empty) {
    double env[3] = {0, 0, 0};
    for (std::uint32_t i = 0; i < e.nodes.size(); ++i) {
      const EvaluatedNode& n = s0.nodes[i];
      if (e.nodes[i].kind != S::NodeKind::Light || !n.visible) continue;
      const auto& color = n[S::PropertyId::LightColor];
      const double strength = n[S::PropertyId::Illuminance][0];
      if (e.nodes[i].light == S::LightKind::Environment) {
        for (int k = 0; k < 3; ++k) env[k] = env[k] + color[k] * strength;
        continue;
      }
      double d[3] = {n.world[8], n.world[9], n.world[10]};
      const double length = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
      if (length > 0)
        for (double& v : d) v = v / length;
      auto light = std::make_unique<S::DirectionalLightT>();
      light->direction = std::make_unique<S::Vec3f>(f32(d[0]), f32(d[1]), f32(d[2]));
      light->color = std::make_unique<S::Vec3f>(f32(color[0]), f32(color[1]), f32(color[2]));
      light->illuminance = f32(strength);
      values += 28;
      t->lights.push_back(std::move(light));
    }
    t->environment = std::make_unique<S::Vec3f>(f32(env[0]), f32(env[1]), f32(env[2]));
  }
  auto v = std::make_unique<S::ViewSectionT>();
  v->background = std::make_unique<S::Vec3f>(f32(e.background[0]), f32(e.background[1]), f32(e.background[2]));
  v->frame_size = std::make_unique<S::Vec2f>(f32(e.frame_size[0]), f32(e.frame_size[1]));
  if (tier1_empty) {
    auto step = std::make_unique<S::CameraStepT>();
    step->view_from_world = std::make_unique<S::Mat4f>(mat4f(kIdentity));
    v->steps.push_back(std::move(step));
  } else {
    const std::uint32_t cam = std::uint32_t(e.camera);
    const NodePrep& p = e.nodes[cam];
    v->exposure_ev100 = f32(s0.nodes[cam][S::PropertyId::ExposureEv100][0]);
    std::vector<std::unique_ptr<S::CameraStepT>> steps;
    for (std::size_t k = 0; k < nsteps; ++k) {
      const EvaluatedNode& n = scenes[k].nodes[cam];
      auto step = std::make_unique<S::CameraStepT>();
      step->view_from_world = std::make_unique<S::Mat4f>(mat4f(inverse(relative(n.world))));
      step->projection = p.projection;
      if (p.projection == S::Projection::Perspective)
        step->vertical_fov = f32(n[S::PropertyId::VerticalFov][0]);
      else
        step->ortho_height = f32(n[S::PropertyId::OrthoHeight][0]);
      step->near = f32(n[S::PropertyId::NearClip][0]);
      step->far = f32(n[S::PropertyId::FarClip][0]);
      steps.push_back(std::move(step));
    }
    auto equal = [](const S::CameraStepT& a, const S::CameraStepT& b) {
      return same(*a.view_from_world, *b.view_from_world) && a.projection == b.projection &&
             std::memcmp(&a.vertical_fov, &b.vertical_fov, 4) == 0 &&
             std::memcmp(&a.ortho_height, &b.ortho_height, 4) == 0 && std::memcmp(&a.near, &b.near, 4) == 0 &&
             std::memcmp(&a.far, &b.far, 4) == 0;
    };
    if (std::all_of(steps.begin(), steps.end(), [&](const auto& s) { return equal(*s, *steps[0]); })) steps.resize(1);
    values += steps.size() * 80 + 4;
    v->steps = std::move(steps);
  }
  out->tier1_hash = packed_hash(t.get());
  out->view_hash = packed_hash(v.get());
  out->tier1 = std::move(t);
  out->view = std::move(v);
  out->value_bytes = values;
  return out;
}

// ------------------------------------------------------------------------- open

namespace {

/// Whether an expression reaches a Time leaf (directly: not through a read).
bool reads_time(const Graph& g, std::span<const std::uint32_t> outputs) {
  std::vector<char> seen(g.nodes.size(), 0);
  std::vector<std::uint32_t> stack(outputs.begin(), outputs.end());
  while (!stack.empty()) {
    const std::uint32_t k = stack.back();
    stack.pop_back();
    if (k >= g.nodes.size() || seen[k]) continue;
    seen[k] = 1;
    if (g.nodes[k].op == S::ExprOp::Time) return true;
    for (std::uint32_t o : g.nodes[k].operands()) stack.push_back(o);
  }
  return false;
}

}  // namespace

std::unique_ptr<Program> Program::open(const ir::Container& pkg, Options options,
                                       std::map<std::string, std::uint64_t>* open_ns) {
  auto prog = std::unique_ptr<Program>(new Program());
  Program& P = *prog;
  P.pkg_ = &pkg;
  P.options_ = options;
  P.m1.cap = P.m2.cap = options.memo_cap;
  std::uint64_t t = now_ns();
  auto lap = [&](const char* name) {
    const std::uint64_t n = now_ns();
    if (open_ns) (*open_ns)[name] += n - t;
    t = n;
  };
  ir::Diagnostics d;
  P.ev_ = SceneEvaluator::create(pkg, d);
  if (!P.ev_) {
    for (const auto& x : d.items()) std::fprintf(stderr, "%s\n", x.message.c_str());
    return nullptr;
  }
  P.e_ = &impl_of(*P.ev_);
  const Impl& e = *P.e_;
  lap("create");
  P.var_ = std::make_unique<Variance>(e);
  if (options.all_dynamic) {
    P.var_->maybe.resize(e.order.size());
    for (std::uint32_t s = 0; s < e.order.size(); ++s) P.var_->maybe[s] = s;
  }
  lap("variance");
  // The resident scene: every step at the scene's first instant. A step outside `maybe`
  // gives the same value at every instant, so every worker's scenes start from it.
  P.resident = e.evaluate(P.ev_->step_times(0, 1)[0]);
  lap("resident_eval");
  // Per node: which of its steps may vary, and what of its records that moves.
  const std::size_t N = e.nodes.size();
  P.node_steps.assign(N, 0);
  P.node_dynamic.assign(N, 0);
  P.node_dyn.assign(N, 0);
  std::vector<std::uint8_t>& dyn = P.node_dyn;
  std::vector<char> own_transform(N, 0), geometry_maybe(N, 0);
  for (std::uint32_t s : P.var_->maybe) {
    const EvalStep& st = e.order[s];
    P.node_steps[st.node]++;
    P.node_dynamic[st.node] = 1;
    switch (st.kind) {
      case EvalStep::Kind::Transform: dyn[st.node] |= kDynTransform; break;
      case EvalStep::Kind::Paint: dyn[st.node] |= kDynPaint | kDynPresence; break;
      case EvalStep::Kind::Geometry:
        dyn[st.node] |= kDynGeometry | kDynPresence;
        geometry_maybe[st.node] = 1;
        break;
      case EvalStep::Kind::Property:
        switch (st.property) {
          case S::PropertyId::ZIndex: P.order_dynamic = true; break;
          case S::PropertyId::Translation: case S::PropertyId::Rotation: case S::PropertyId::Angle:
          case S::PropertyId::Scale: case S::PropertyId::Choice:
            own_transform[st.node] = 1;
            break;
          case S::PropertyId::FillColor: case S::PropertyId::StrokeColor: dyn[st.node] |= kDynPaint; break;
          case S::PropertyId::FillOpacity: case S::PropertyId::StrokeOpacity: case S::PropertyId::StrokeWidth:
            dyn[st.node] |= kDynPaint | kDynPresence;
            break;
          default: break;
        }
        break;
    }
  }
  for (std::uint32_t i = 0; i < N; ++i) {
    const NodePrep& p = e.nodes[i];
    if (p.layout.size() > 1 || !p.travels.empty()) own_transform[i] = 1;
  }
  // A scene map varies when a local below the view group does (the group's own move does not).
  for (std::uint32_t i = 0; i < N; ++i) {
    if (!e.nodes[i].in_view) continue;
    for (std::int32_t j = std::int32_t(i); j >= 0 && std::uint32_t(j) != e.view_group; j = e.nodes[std::size_t(j)].parent)
      if (own_transform[std::size_t(j)]) dyn[i] |= kDynSceneMap;
  }
  // Generated geometry: a node whose geometry is a path evaluated for the instant, by source.
  P.gen_node.assign(N, 0);
  P.m1_node.assign(N, 0);
  P.m1_time.assign(N, 0);
  for (std::uint32_t i = 0; i < N; ++i) {
    const NodePrep& p = e.nodes[i];
    const bool warp = p.track[std::size_t(S::PropertyId::Geometry)] >= 0;
    const bool path_kind = P.resident.nodes[i].geometry.kind == NodeGeometry::Kind::Path || p.ops.any || p.curve ||
                           p.expr_path.per_instant || p.morph || warp;
    if (!p.draws_2d()) continue;
    std::string kind = p.curve ? (p.curve_varies ? (p.last ? "curve(read-driven)" : "curve(time)") : "curve(static)")
                       : p.expr_path.per_instant ? "expr_path(per-instant)"
                       : p.morph                 ? "morph"
                       : warp                    ? "warp"
                       : p.ops.any               ? "path_ops(trim/dash)"
                       : p.chooses               ? "glyph_choice"
                                                 : "";
    if (p.clipped_curve) kind += "+view_clip";
    if (!kind.empty()) P.gen_classes[kind + (geometry_maybe[i] ? " [varies]" : " [static]")]++;
    if (geometry_maybe[i] && path_kind) P.gen_node[i] = 1;
    if (geometry_maybe[i] && !warp && !p.surface && (p.curve || p.expr_path.per_instant || p.morph || p.ops.any || p.chooses)) {
      P.m1_node[i] = 1;
      if (p.curve) P.m1_time[i] = p.curve_varies && !p.last;
      if (p.expr_path.per_instant) P.m1_time[i] = reads_time(e.graph, p.expr_path.points);
    }
  }
  // The value identity of every resident path: its content hash (verbs and points' bits).
  P.static_geo_id.assign(N, Hash{});
  for (std::uint32_t i = 0; i < N; ++i) {
    const NodeGeometry& g = P.resident.nodes[i].geometry;
    if (g.kind != NodeGeometry::Kind::Path || !g.path) continue;
    P.static_geo_id[i] = H("fv.path.v1")
                             .u64(g.path->verbs.size())
                             .bytes(g.path->verbs.data(), g.path->verbs.size())
                             .u64(g.path->points.size())
                             .bytes(g.path->points.data(), g.path->points.size() * sizeof(double))
                             .u8(g.path->complete)
                             .done();
  }
  lap("path_ids");
  // Slots in paint order at the resident z, and the records of the static ones.
  EvaluatedScene& R = P.resident;
  std::vector<std::pair<std::uint32_t, std::int64_t>> unresolved;
  P.node_slots.assign(N, {});
  paint_all(e, R, e.roots, [&](std::uint32_t i) {
    const NodePrep& p = e.nodes[i];
    if (!(p.draws_2d() && p.embedding == S::Embedding::Screen)) return;
    DrawRec r[2];
    unsigned drawn = 0;
    const bool dynamic = P.node_dynamic[i] != 0;
    if (!dynamic && R.nodes[i].visible)
      drawn = P.records(R, i, R.nodes[i].world, true, false, r, unresolved, nullptr, &P.static_geo_id[i]);
    for (std::uint8_t part = 0; part < 2; ++part) {
      Slot s;
      s.node = i;
      s.part = part;
      s.dyn = dynamic ? std::uint8_t(dyn[i] | 0x80) : 0;  // 0x80: the node has varying steps
      s.present = !dynamic && (drawn & (1u << part));
      if (s.present) s.rec = std::make_shared<DrawRec>(r[part]);
      if (!dynamic && !s.present) continue;  // never draws
      if (s.present) P.resident_records++;
      if (dynamic) P.dyn_slot_count++;
      P.node_slots[i].push_back(std::uint32_t(P.slots.size()));
      P.order.push_back(std::uint32_t(P.slots.size()));
      P.slots.push_back(std::move(s));
    }
  });
  lap("slots_records");
  // Tier 1 and view: held from open unless a node they read varies.
  for (std::uint32_t i = 0; i < N; ++i) {
    const NodePrep& p = e.nodes[i];
    const bool reads3d = p.kind == S::NodeKind::Surface || p.kind == S::NodeKind::Camera ||
                         p.kind == S::NodeKind::Light || p.card >= 0;
    if (reads3d && P.node_dynamic[i]) P.s3d_dynamic = true;
  }
  if (!P.s3d_dynamic) {
    std::vector<EvaluatedScene> one;
    one.push_back(R);
    P.s3d_static = P.sections3d(one, 1);
  }
  lap("sections3d");
  return prog;
}

// ------------------------------------------------------------------------- worker

Worker::Worker(const Program& p) : p_(p) {
  // Scene 0 now; a later shutter step's scene at the first frame whose steps do not hold.
  scenes_.resize(p.options().steps);
  scenes_[0] = p.resident;
  last_.assign(p.options().steps, std::numeric_limits<std::int64_t>::min());
  geo_id_.assign(p.options().steps, p.static_geo_id);
  touched_.assign(p.options().steps, std::vector<std::uint64_t>(p.e().nodes.size(), 0));
  recs_.assign(p.options().steps, std::vector<std::shared_ptr<const NodeRecs>>(p.e().nodes.size()));
}

namespace {

constexpr std::size_t kPage = 64;

Hash page_hash(const DrawRec* const* draws, std::size_t n) {
  // The leaves gathered first: one update over the page lets BLAKE3 hash its chunks together.
  std::array<std::uint8_t, kPage * 32> buf;
  for (std::size_t k = 0; k < n; ++k) std::memcpy(buf.data() + 32 * k, draws[k]->leaf.bytes.data(), 32);
  H h("fv.page.v1");
  h.u64(n);
  h.bytes(buf.data(), 32 * n);
  return h.done();
}

}  // namespace

FrameOut Worker::frame(std::int64_t f, Timing* timing) {
  const Impl& e = p_.e();
  const Options& o = p_.options();
  FrameOut out;
  out.frame = f;
  const std::uint64_t serial = ++serial_;
  std::uint64_t t0 = now_ns();
  const std::vector<std::int64_t> times = p_.evaluator().step_times(f, o.steps);
  // The frame's steps hold when nothing varies over its shutter: one scene stands for all.
  std::size_t m = times.size();
  if (m > 1 && p_.variance().between(times.front(), times.back()).empty()) m = 1;
  std::uint64_t gen_eval_ns = 0;
  for (std::size_t k = 0; k < m; ++k) {
    EvaluatedScene& sc = scenes_[k];
    if (sc.nodes.empty()) sc = p_.resident;
    const std::int64_t t = times[k];
    if (last_[k] == t) continue;
    const std::vector<std::uint32_t>& all = p_.variance().maybe;
    std::vector<std::uint32_t> some;
    const bool forward = o.incremental && last_[k] != std::numeric_limits<std::int64_t>::min() && last_[k] < t;
    if (forward) some = p_.variance().between(last_[k], t);
    const std::vector<std::uint32_t>& run = forward ? some : all;
    sc.time = t;
    sc.in_frame.clear();
    std::fill(sc.has_read.begin(), sc.has_read.end(), 0);
    std::vector<std::uint64_t>& touched = touched_[k];
    for (std::uint32_t s : run) {
      const EvalStep& st = e.order[s];
      touched[st.node] = serial;
      if (st.kind == EvalStep::Kind::Geometry && p_.gen_node[st.node]) {
        const std::uint64_t g0 = now_ns();
        std::optional<Hash> key;
        if (o.memo && p_.m1_node[st.node]) {
          e.take_reads(st, sc, {});
          key = p_.geometry_key(sc, st.node, st, t);
        }
        geo_id_[k][st.node] = key ? *key : Hash{};
        if (key) {
          if (auto hit = p_.m1.find(*key)) {
            EvaluatedNode& n = sc.nodes[st.node];
            n.embedding = e.nodes[st.node].embedding;
            n.domain = e.nodes[st.node].domain;
            n.geometry = hit->geometry;
            n.local_bounds = hit->local_bounds;
            n.bounds = world_bounds(hit->local_bounds, n.world);
            out.m1_hits++;
            gen_eval_ns += now_ns() - g0;
            continue;
          }
        }
        e.run_step(sc, s, t, {});
        if (key) p_.m1.put(*key, GeomResult{sc.nodes[st.node].geometry, sc.nodes[st.node].local_bounds});
        gen_eval_ns += now_ns() - g0;
        continue;
      }
      e.run_step(sc, s, t, {});
    }
    out.steps_run += run.size();
    last_[k] = t;
  }
  std::uint64_t t1 = now_ns();
  if (timing) {
    timing->eval += (t1 - t0) - gen_eval_ns;
    timing->gen += gen_eval_ns;
  }
  // Nothing ran: the previous frame's description stands (same states, same values).
  if (o.shortcut && out.steps_run == 0 && prev_ && prev_m_ == m) {
    out.body = prev_;
    out.reused = true;
    if (timing) {
      timing->frames++;
      timing->reused++;
    }
    return out;
  }
  auto body = std::make_shared<FrameBody>();
  FrameBody& B = *body;
  const bool same_m = prev_ && prev_m_ == m;
  // Records per step, in paint order.
  std::vector<char> inline_rule;
  if (m > 1) {
    inline_rule.assign(e.nodes.size(), 0);
    for (std::uint32_t i : e.ops_on_resources)
      for (std::size_t k = 0; k < m; ++k)
        if (scenes_[k].nodes[i].geometry.kind == NodeGeometry::Kind::Path) inline_rule[i] = 1;
  }
  std::uint64_t gen_ns = 0;
  B.steps.resize(m);
  for (std::size_t k = 0; k < m; ++k) {
    EvaluatedScene& sc = scenes_[k];
    std::vector<const DrawRec*>& draws = B.steps[k];
    draws.reserve(p_.order.size());
    // A dynamic node's records: made again only when one of its steps ran this frame (or the
    // frame's step count changed); else the worker's last records for it, shared.
    auto dynamic_node = [&](std::uint32_t i) -> const NodeRecs* {
      std::shared_ptr<const NodeRecs>& last = recs_[k][i];
      const bool remake = !last || !same_m || touched_[k][i] == serial || (!inline_rule.empty() && inline_rule[i]);
      if (remake) {
        auto nr = std::make_shared<NodeRecs>();
        if (sc.nodes[i].visible)
          nr->drawn = p_.records(sc, i, sc.nodes[i].world, true, !inline_rule.empty() && inline_rule[i], nr->r,
                                 B.unresolved, &gen_ns, &geo_id_[k][i]);
        if (k == 0) B.remade_nodes++;
        last = std::move(nr);
      }
      B.held.push_back(last);
      if (k == 0 && remake)
        for (int part = 0; part < 2; ++part)
          if (last->drawn & (1u << part)) B.delta_bytes += 28;
      return last.get();
    };
    auto account = [&](const DrawRec& x, std::uint8_t dyn) {
      if (k != 0) return;
      B.dyn_draws++;
      B.record_bytes += 114;
      B.block_bytes += 4;  // slot id
      if (dyn & kDynTransform) B.block_bytes += 24;
      if (dyn & kDynSceneMap) B.block_bytes += 24;
      if (dyn & kDynPaint) B.block_bytes += 24;
      if (dyn & kDynGeometry) B.block_bytes += x.inline_path ? 4 : 32;
      if (x.inline_path) {
        B.gen_draws++;
        B.gen_bytes += x.path->verbs.size() + x.path->points.size() * sizeof(S::Vec2f);
      }
    };
    if (!p_.order_dynamic) {
      std::uint32_t cached = std::numeric_limits<std::uint32_t>::max();
      const NodeRecs* nr = nullptr;
      for (std::uint32_t si : p_.order) {
        const Slot& s = p_.slots[si];
        if (!s.dyn) {
          if (s.present) draws.push_back(s.rec.get());
          continue;
        }
        if (s.node != cached) {
          cached = s.node;
          nr = dynamic_node(s.node);
        }
        if (nr->drawn & (1u << s.part)) {
          draws.push_back(&nr->r[s.part]);
          account(nr->r[s.part], s.dyn);
        }
      }
    } else {
      // The order varies: the paint traversal per frame (the block carries the resolved order).
      paint(e, sc, e.roots, [&](std::uint32_t i) {
        const NodePrep& p = e.nodes[i];
        if (!(p.draws_2d() && p.embedding == S::Embedding::Screen)) return;
        if (p_.node_dynamic[i]) {
          const NodeRecs* nr = dynamic_node(i);
          for (int part = 0; part < 2; ++part)
            if (nr->drawn & (1u << part)) {
              draws.push_back(&nr->r[part]);
              account(nr->r[part], p_.node_dyn[i]);
            }
        } else {
          for (std::uint32_t si : p_.node_slots[i])
            if (p_.slots[si].present) draws.push_back(p_.slots[si].rec.get());
        }
      });
      if (k == 0) B.block_bytes += draws.size() * 4;  // the resolved order
    }
    if (k == 0) B.draws = draws.size();
  }
  std::uint64_t t2 = now_ns();
  if (timing) {
    timing->values += (t2 - t1) - gen_ns;
    timing->gen += gen_ns;
  }
  // Tier 1 and view.
  B.s3d = p_.s3d_dynamic ? p_.sections3d(scenes_, m) : p_.s3d_static;
  if (p_.s3d_dynamic) B.block_bytes += B.s3d->value_bytes;
  std::uint64_t t3 = now_ns();
  if (timing) timing->s3d += t3 - t2;
  // Keys: per step, page hashes over the leaves (a page whose draws are the previous frame's
  // same records, or records with the same leaves, keeps its hash), then the step's hash.
  B.pages.resize(m);
  B.step_hashes.reserve(m);
  for (std::size_t k = 0; k < m; ++k) {
    const std::vector<const DrawRec*>& draws = B.steps[k];
    if (o.flat_key) {
      std::vector<std::uint8_t> buf(draws.size() * 32);
      for (std::size_t q = 0; q < draws.size(); ++q) std::memcpy(buf.data() + 32 * q, draws[q]->leaf.bytes.data(), 32);
      H h("fv.overlay.step.flat.v1");
      h.u64(draws.size());
      h.bytes(buf.data(), buf.size());
      B.step_hashes.push_back(h.done());
      continue;
    }
    const std::size_t pages = (draws.size() + kPage - 1) / kPage;
    std::vector<Hash>& ph = B.pages[k];
    ph.resize(pages);
    const std::vector<const DrawRec*>* before = prev_ && k < prev_->steps.size() ? &prev_->steps[k] : nullptr;
    const std::vector<Hash>* before_pages = prev_ && k < prev_->pages.size() ? &prev_->pages[k] : nullptr;
    for (std::size_t j = 0; j < pages; ++j) {
      const std::size_t a = j * kPage, n = std::min(kPage, draws.size() - a);
      bool same = before && before_pages && j < before_pages->size() && a + n <= before->size() &&
                  (j + 1 < pages || before->size() == draws.size());
      if (same)
        for (std::size_t q = 0; q < n && same; ++q) {
          const DrawRec* x = draws[a + q];
          const DrawRec* y = (*before)[a + q];
          same = x == y || x->leaf == y->leaf;
        }
      ph[j] = same ? (*before_pages)[j] : page_hash(draws.data() + a, n);
    }
    H h("fv.overlay.step.v2");
    h.u64(draws.size());
    for (const Hash& x : ph) h.hash(x);
    B.step_hashes.push_back(h.done());
  }
  const bool held = std::all_of(B.step_hashes.begin(), B.step_hashes.end(),
                                [&](const Hash& x) { return x == B.step_hashes[0]; });
  B.overlay_steps = held ? 1 : m;
  H oh("fv.overlay.v1");
  oh.u64(B.overlay_steps);
  for (std::size_t k = 0; k < B.overlay_steps; ++k) oh.hash(B.step_hashes[k]);
  B.overlay_hash = oh.done();
  B.key = H("fv.frame.v1").hash(B.s3d->view_hash).hash(B.s3d->tier1_hash).hash(B.overlay_hash).done();
  std::uint64_t t4 = now_ns();
  if (timing) {
    timing->key += t4 - t3;
    timing->frames++;
  }
  out.body = body;
  prev_ = body;
  prev_m_ = m;
  return out;
}

}  // namespace fv
