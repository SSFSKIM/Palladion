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

void Program::records(EvaluatedScene& sc, std::uint32_t i, const Mat4& transform, bool overlay, bool inline_rule,
                      std::shared_ptr<DrawRec> out[2],
                      std::vector<std::pair<std::uint32_t, std::int64_t>>& unresolved, std::size_t* gen_bytes,
                      std::uint64_t* gen_ns) const {
  out[0] = out[1] = nullptr;
  const Impl& e = *e_;
  const NodePrep& p = e.nodes[i];
  const EvaluatedNode& n = sc.nodes[i];
  if (!opacity_shows(n.opacity)) return;
  const float opacity = f32(clamp01(n.opacity));
  const bool fills = fill_shows(n[S::PropertyId::FillOpacity][0]);
  const bool strokes = stroke_shows(stroke_width(n), n[S::PropertyId::StrokeOpacity][0]);
  if (!fills && !strokes) return;
  const float fill = f32(clamp01(n[S::PropertyId::FillOpacity][0]));
  const float width = f32(stroke_width(n));
  const float stroke = f32(clamp01(n[S::PropertyId::StrokeOpacity][0]));
  if (n.geometry.path && !n.geometry.path->complete) {
    unresolved.emplace_back(i, sc.time);
    return;
  }
  // Geometry (production's Realizer::geometry): a resource by hash, or generated.
  bool is_inline = false;
  Hash geo;
  std::shared_ptr<const S::InlinePathT> path;
  if (n.geometry.kind == NodeGeometry::Kind::PathResource && !inline_rule) {
    geo = n.geometry.resource;
  } else {
    const std::uint64_t t0 = gen_ns ? now_ns() : 0;
    std::optional<Hash> key;
    if (options_.gen_key == GenKey::Input) key = input_key(sc, i);
    if (key) {
      std::lock_guard lock(gen.mutex);
      if (auto it = gen.map.find(*key); it != gen.map.end()) path = it->second.path;
    }
    if (key && path) {
      gen.hits.fetch_add(1, std::memory_order_relaxed);
    } else {
      std::shared_ptr<const EvaluatedPath> drawn;
      const EvaluatedPath* src = nullptr;
      if (n.geometry.kind == NodeGeometry::Kind::PathResource) {
        src = p.ops_source_at(n).get();  // another step of the frame draws it cut: inline here too
      } else if (n.geometry.kind == NodeGeometry::Kind::Path) {
        drawn = overlay ? drawn_path(e, n, i) : n.geometry.path;  // a plot cut to the view (overlay only)
        src = drawn.get();
      }
      if (!src) {
        if (gen_ns) *gen_ns += now_ns() - t0;
        return;
      }
      auto g = std::make_shared<S::InlinePathT>(narrowed_path(*src));
      if (g->verbs.empty()) {
        if (gen_ns) *gen_ns += now_ns() - t0;
        return;
      }
      if (!key) key = output_key(*g);
      gen.misses.fetch_add(1, std::memory_order_relaxed);
      gen.bytes_generated.fetch_add(path_bytes(*g), std::memory_order_relaxed);
      {
        std::lock_guard lock(gen.mutex);
        auto [it, fresh] = gen.map.try_emplace(*key);
        if (fresh) it->second = {g, path_bytes(*g)};
        path = it->second.path;
      }
    }
    geo = *key;
    is_inline = true;
    if (gen_bytes) *gen_bytes += path_bytes(*path);
    if (gen_ns) *gen_ns += now_ns() - t0;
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
  auto make = [&](S::PropertyId color, float alpha) {
    auto r = std::make_shared<DrawRec>();
    r->inline_path = is_inline;
    r->geo = geo;
    r->path = path;
    r->transform = m;
    r->has_scene_map = has_map;
    r->scene_map = map;
    const auto& c = n[color];
    r->color = {f32(c[0]), f32(c[1]), f32(c[2]), alpha};
    r->opacity = opacity;
    r->entity = p.entity;
    return r;
  };
  if (fills) {
    out[0] = make(S::PropertyId::FillColor, fill);
    out[0]->fill_rule = p.fill_rule;
    out[0]->finish();
  }
  if (strokes) {
    out[1] = make(S::PropertyId::StrokeColor, stroke);
    out[1]->fill_rule = S::FillRule::NonZero;
    out[1]->stroked = true;
    out[1]->width = width;
    out[1]->join = p.join;
    out[1]->cap = p.cap;
    if (p.join == S::LineJoin::Miter)
      out[1]->miter = f32(std::min(p.miter_limit, double(std::numeric_limits<float>::max())));
    out[1]->finish();
  }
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
        std::shared_ptr<DrawRec> r[2];
        records(sc0, j, m, false, false, r, unresolved, nullptr, nullptr);
        for (auto& x : r)
          if (x) {
            c->draws.push_back(to_draw2d(*x));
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

std::unique_ptr<Program> Program::open(const ir::Container& pkg, Options options,
                                       std::map<std::string, std::uint64_t>* open_ns) {
  auto prog = std::unique_ptr<Program>(new Program());
  Program& P = *prog;
  P.pkg_ = &pkg;
  P.options_ = options;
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
  lap("variance");
  // The resident scene: every step at the scene's first instant. A step outside `maybe`
  // gives the same value at every instant, so every worker's scenes start from it.
  P.resident = e.evaluate(P.ev_->step_times(0, 1)[0]);
  lap("resident_eval");
  // Per node: which of its steps may vary, and what of its records that moves.
  const std::size_t N = e.nodes.size();
  P.node_steps.assign(N, 0);
  P.node_dynamic.assign(N, 0);
  std::vector<std::uint8_t> dyn(N, 0);
  std::vector<char> own_transform(N, 0);
  for (std::uint32_t s : P.var_->maybe) {
    const EvalStep& st = e.order[s];
    P.node_steps[st.node]++;
    P.node_dynamic[st.node] = 1;
    switch (st.kind) {
      case EvalStep::Kind::Transform: dyn[st.node] |= kDynTransform; break;
      case EvalStep::Kind::Paint: dyn[st.node] |= kDynPaint | kDynPresence; break;
      case EvalStep::Kind::Geometry: dyn[st.node] |= kDynGeometry | kDynPresence; break;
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
  P.gen_node.assign(N, 0);
  for (std::uint32_t i = 0; i < N; ++i)
    if ((dyn[i] & kDynGeometry) && P.resident.nodes[i].geometry.kind == NodeGeometry::Kind::Path) P.gen_node[i] = 1;
  // Slots in paint order at the resident z, and the records of the static ones.
  EvaluatedScene& R = P.resident;
  std::vector<std::pair<std::uint32_t, std::int64_t>> unresolved;
  paint_all(e, R, e.roots, [&](std::uint32_t i) {
    const NodePrep& p = e.nodes[i];
    if (!(p.draws_2d() && p.embedding == S::Embedding::Screen)) return;
    std::shared_ptr<DrawRec> r[2];
    const bool dynamic = P.node_dynamic[i] != 0;
    if (!dynamic && R.nodes[i].visible) P.records(R, i, R.nodes[i].world, true, false, r, unresolved, nullptr, nullptr);
    for (std::uint8_t part = 0; part < 2; ++part) {
      Slot s;
      s.node = i;
      s.part = part;
      s.dyn = dynamic ? std::uint8_t(dyn[i] | 0x80) : 0;  // 0x80: the node has varying steps
      s.present = !dynamic && r[part] != nullptr;
      s.rec = dynamic ? nullptr : r[part];
      if (!dynamic && !s.present) continue;  // never draws
      if (s.present) {
        P.resident_records++;
        P.resident_record_bytes += 114;
      }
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
  P.gen_identity.assign(N, Hash{});
  return prog;
}

// ------------------------------------------------------------------------- worker

Worker::Worker(const Program& p) : p_(p) {
  scenes_.assign(p.options().steps, p.resident);
  last_.assign(p.options().steps, std::numeric_limits<std::int64_t>::min());
}

FrameOut Worker::frame(std::int64_t f, Timing* timing) {
  const Impl& e = p_.e();
  const Options& o = p_.options();
  FrameOut out;
  out.frame = f;
  std::uint64_t t0 = now_ns();
  const std::vector<std::int64_t> times = p_.evaluator().step_times(f, o.steps);
  // The frame's steps hold when nothing varies over its shutter: one scene stands for all.
  std::size_t m = times.size();
  if (m > 1 && p_.variance().between(times.front(), times.back()).empty()) m = 1;
  for (std::size_t k = 0; k < m; ++k) {
    EvaluatedScene& sc = scenes_[k];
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
    for (std::uint32_t s : run) e.run_step(sc, s, t, {});
    out.steps_run += run.size();
    last_[k] = t;
  }
  std::uint64_t t1 = now_ns();
  if (timing) timing->eval += t1 - t0;
  // Records per step, in paint order.
  std::vector<char> inline_rule(e.nodes.size(), 0);
  if (m > 1)
    for (std::uint32_t i : e.ops_on_resources)
      for (std::size_t k = 0; k < m; ++k)
        if (scenes_[k].nodes[i].geometry.kind == NodeGeometry::Kind::Path) inline_rule[i] = 1;
  std::uint64_t gen_ns = 0;
  std::vector<std::vector<const DrawRec*>> steps(m);
  for (std::size_t k = 0; k < m; ++k) {
    EvaluatedScene& sc = scenes_[k];
    std::vector<const DrawRec*>& draws = steps[k];
    auto dynamic_node = [&](std::uint32_t i, std::shared_ptr<DrawRec> r[2]) {
      p_.records(sc, i, sc.nodes[i].world, true, inline_rule[i] != 0, r, out.unresolved,
                 k == 0 ? &out.gen_bytes : nullptr, &gen_ns);
    };
    if (!p_.order_dynamic) {
      std::uint32_t cached = std::numeric_limits<std::uint32_t>::max();
      std::shared_ptr<DrawRec> r[2];
      for (std::uint32_t si : p_.order) {
        const Slot& s = p_.slots[si];
        if (!s.dyn) {
          if (s.present) draws.push_back(s.rec.get());
          continue;
        }
        if (s.node != cached) {
          cached = s.node;
          r[0] = r[1] = nullptr;
          if (sc.nodes[s.node].visible) dynamic_node(s.node, r);
          for (auto& x : r)
            if (x) out.dyn.push_back(x);
        }
        if (const DrawRec* x = r[s.part].get()) {
          draws.push_back(x);
          if (k == 0) {
            out.dyn_draws++;
            out.record_bytes += 114;
            out.block_bytes += 4;  // slot id
            if (s.dyn & kDynTransform) out.block_bytes += 24;
            if (s.dyn & kDynSceneMap) out.block_bytes += 24;
            if (s.dyn & kDynPaint) out.block_bytes += 24;
            if (s.dyn & kDynGeometry) out.block_bytes += x->inline_path ? 4 : 32;
            if (x->inline_path) out.gen_draws++;
          }
        }
      }
    } else {
      // The order varies: the paint traversal per frame (the block carries the order).
      paint(e, sc, e.roots, [&](std::uint32_t i) {
        const NodePrep& p = e.nodes[i];
        if (!(p.draws_2d() && p.embedding == S::Embedding::Screen)) return;
        std::shared_ptr<DrawRec> r[2];
        if (p_.node_dynamic[i]) {
          dynamic_node(i, r);
          for (auto& x : r)
            if (x) {
              out.dyn.push_back(x);
              draws.push_back(x.get());
              if (k == 0) {
                out.dyn_draws++;
                out.record_bytes += 114;
                out.block_bytes += 4 + 72;
                if (x->inline_path) out.gen_draws++;
              }
            }
        } else {
          // A static node's records are held in its slots, found by node (adjacent, fill then stroke).
          for (const Slot& s : p_.slots)
            if (s.node == i && s.present) draws.push_back(s.rec.get());
        }
      });
      if (k == 0) out.block_bytes += draws.size() * 4;  // the order
    }
    if (k == 0) out.draws = draws.size();
  }
  std::uint64_t t2 = now_ns();
  if (timing) {
    timing->values += (t2 - t1) - gen_ns;
    timing->gen += gen_ns;
  }
  // Tier 1 and view.
  out.s3d = p_.s3d_dynamic ? p_.sections3d(scenes_, m) : p_.s3d_static;
  if (p_.s3d_dynamic) out.block_bytes += out.s3d->value_bytes;
  std::uint64_t t3 = now_ns();
  if (timing) timing->s3d += t3 - t2;
  // Keys: a leaf per record, a hash per step over its leaves, the overlay over the steps.
  out.step_hashes.reserve(m);
  for (const auto& draws : steps) {
    H h("fv.overlay.step.v1");
    h.u64(draws.size());
    for (const DrawRec* r : draws) h.hash(r->leaf);
    out.step_hashes.push_back(h.done());
  }
  const bool held = std::all_of(out.step_hashes.begin(), out.step_hashes.end(),
                                [&](const Hash& x) { return x == out.step_hashes[0]; });
  if (held) steps.resize(1);
  H oh("fv.overlay.v1");
  oh.u64(steps.size());
  for (std::size_t k = 0; k < steps.size(); ++k) oh.hash(out.step_hashes[k]);
  out.overlay_hash = oh.done();
  out.overlay = std::move(steps);
  out.key = H("fv.frame.v1").hash(out.s3d->view_hash).hash(out.s3d->tier1_hash).hash(out.overlay_hash).done();
  std::uint64_t t4 = now_ns();
  if (timing) {
    timing->key += t4 - t3;
    timing->frames++;
  }
  return out;
}

Hash Program::input_key(const EvaluatedScene&, std::uint32_t) const { return Hash{}; }

}  // namespace fv
