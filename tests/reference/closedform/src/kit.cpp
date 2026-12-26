// Building blocks for closed-form fixtures (C1 K4.b).
#include "palladion/reference/closedform_kit.h"

#include <algorithm>
#include <flatbuffers/flatbuffers.h>

#include <cmath>
#include <stdexcept>

namespace palladion::reference::closedform::kit {

namespace {

S::Mat4f mat(float tx) {
  const float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, tx, 0, 0, 1};
  return S::Mat4f(flatbuffers::span<const float, 16>(m));
}

template <class T>
Bytes pack(const T& t) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(T::TableType::Pack(fbb, &t));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

std::unique_ptr<S::Vec3f> v3(const Rgb& c) { return std::make_unique<S::Vec3f>(float(c[0]), float(c[1]), float(c[2])); }

}  // namespace

float Scene::unit_exposure_ev100() { return float(-std::log2(1.2)); }

Scene::Scene(std::uint32_t width, std::uint32_t height, std::uint32_t steps) : width_(width), height_(height), steps_(steps) {
  if (!width || !height || !steps) throw std::invalid_argument("Scene: zero size or steps");
  snap_.view = std::make_unique<S::ViewSectionT>();
  snap_.view->background = std::make_unique<S::Vec3f>(0.0f, 0.0f, 0.0f);
  snap_.view->frame_size = std::make_unique<S::Vec2f>(float(width), float(height));
  snap_.view->exposure_ev100 = unit_exposure_ev100();
  auto cam = std::make_unique<S::CameraStepT>();
  cam->view_from_world = std::make_unique<S::Mat4f>(mat(0));
  cam->projection = S::Projection::Orthographic;
  cam->ortho_height = float(height);
  cam->near = 0.5f;
  cam->far = 1000.0f;
  snap_.view->steps.push_back(std::move(cam));
  snap_.tier1 = std::make_unique<S::Tier1SectionT>();
  overlay_.resize(steps);
}

ir::Hash Scene::quad_mesh(const PixelRect& r, double z) {
  const double cx = width_ / 2.0, cy = height_ / 2.0;
  const double xl = r.x0 - cx, xr = r.x1 - cx, yb = cy - r.y1, yt = cy - r.y0;
  S::MeshDataT m;
  m.positions = {xl, yb, -z, xr, yb, -z, xr, yt, -z, xl, yt, -z};  // counter-clockwise seen from +Z
  m.normals = {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1};
  m.indices = {0, 1, 2, 0, 2, 3};
  return mesh(m);
}

ir::Hash Scene::mesh(const S::MeshDataT& m) {
  Bytes bytes = pack(m);
  ir::Hash h = ir::blake3(bytes);
  meshes_.emplace(h, std::move(bytes));
  return h;
}

std::uint32_t Scene::draw(const ir::Hash& mesh, std::uint32_t entity, S::RadiometricDomain domain, bool translucent,
                          const Rgb& base_rgb, double alpha, const Rgb& emission, std::vector<bool> visible) {
  if (visible.empty()) visible.assign(steps_, true);
  if (visible.size() != steps_) throw std::invalid_argument("Scene::draw: visibility per step");
  auto d = std::make_unique<S::Tier1DrawT>();
  d->entity = entity;
  S::MeshGeometryT g;
  g.mesh = std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(mesh.bytes.data(), 32));
  d->geometry.Set(std::move(g));
  // Absent in a step: moved four frame widths to the right, out of the view volume.
  for (bool v : visible) d->model.push_back(mat(v ? 0.0f : 4.0f * float(width_)));
  bool same = true;
  for (bool v : visible) same = same && v == visible[0];
  if (same) d->model.resize(1);  // the one encoding: equal entries collapse
  d->material = std::make_unique<S::MaterialT>();
  d->material->base_color = std::make_unique<S::Vec4f>(float(base_rgb[0]), float(base_rgb[1]), float(base_rgb[2]), float(alpha));
  d->material->roughness = domain == S::RadiometricDomain::DisplayReferred ? 0.0f : 1.0f;  // unlit: holds zero
  d->material->emission = v3(emission);
  d->translucent = translucent;
  d->domain = domain;
  snap_.tier1->draws.push_back(std::move(d));
  return std::uint32_t(snap_.tier1->draws.size() - 1);
}

void Scene::overlay_rect(std::uint32_t step, const PixelRect& r, const Rgb& srgb, double alpha, std::uint32_t entity) {
  overlay_polygon(step, {{r.x0, r.y1}, {r.x1, r.y1}, {r.x1, r.y0}, {r.x0, r.y0}}, srgb, alpha, entity);
}

void Scene::overlay_polygon(std::uint32_t step, const std::vector<std::array<double, 2>>& pixels, const Rgb& srgb, double alpha,
                            std::uint32_t entity) {
  // Kept as stored (float32 frame units: origin at the centre, +Y up), so steps that serialize
  // equal compare equal and collapse.
  auto f = [](double v) { return double(float(v)); };
  Polygon2D p{{}, {f(srgb[0]), f(srgb[1]), f(srgb[2])}, f(alpha), entity};
  for (const auto& [x, y] : pixels) p.points.push_back({float(x - width_ / 2.0), float(height_ / 2.0 - y)});
  overlay_.at(step).push_back(std::move(p));
}

void Scene::finish(Built& b, const std::string& view_transform, std::uint32_t samples_3d) {
  if (snap_.tier1->draws.empty() && snap_.tier1->cards.empty()) {
    // An empty Tier-1 section holds a zero exposure and the sentinel camera (FD6).
    snap_.view->exposure_ev100 = 0.0f;
    auto& cam = *snap_.view->steps.at(0);
    cam.projection = S::Projection::Perspective;
    cam.vertical_fov = cam.ortho_height = cam.near = cam.far = 0.0f;
  }
  bool same = true;
  for (const auto& s : overlay_) same = same && s == overlay_[0];
  snap_.overlay = std::make_unique<S::OverlaySectionT>();
  for (size_t k = 0; k < (same ? 1 : overlay_.size()); ++k) {
    auto step = std::make_unique<S::OverlayStepT>();
    for (const Polygon2D& o : overlay_[k]) {
      auto d = std::make_unique<S::Draw2DT>();
      d->entity = o.entity;
      S::InlinePathT path;
      for (const auto& [x, y] : o.points) {
        path.verbs.push_back(std::uint8_t(path.points.empty() ? S::PathVerb::MoveTo : S::PathVerb::LineTo));
        path.points.push_back(S::Vec2f(x, y));
      }
      path.verbs.push_back(std::uint8_t(S::PathVerb::Close));
      d->geometry.Set(std::move(path));
      const float id[6] = {1, 0, 0, 1, 0, 0};
      d->transform = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(id));
      S::SolidPaintT paint;
      paint.color = std::make_unique<S::Vec4f>(float(o.srgb[0]), float(o.srgb[1]), float(o.srgb[2]), float(o.alpha));
      d->paint.Set(std::move(paint));
      d->opacity = 1.0f;
      step->draws.push_back(std::move(d));
    }
    snap_.overlay->steps.push_back(std::move(step));
  }
  b.snapshot = pack(snap_);

  S::PresetT p;
  p.name = "closedform";
  p.settings = std::make_unique<S::PresetSettingsT>();
  p.settings->output_width = width_;
  p.settings->output_height = height_;
  p.settings->samples_3d = samples_3d;
  p.settings->shutter_steps = steps_;
  p.settings->view_transform = view_transform;
  p.settings->output_transform = "sRGB";
  p.tuning = std::make_unique<S::TuningT>();
  b.preset = pack(p);
  for (auto& [h, bytes] : meshes_) b.resources.emplace(h, bytes);
}

Sample composite(const std::vector<Layer>& layers, const Rgb& background_srgb) {
  Sample s;
  double T = 1.0;  // transmittance of the scene layers so far
  bool scene = false;
  for (const Layer& l : layers) {
    if (l.display) {
      if (scene) throw std::invalid_argument("composite: a display-referred layer behind a scene-referred one");
      for (int c = 0; c < 3; ++c) s.o[c] += (1.0 - s.a) * l.alpha * l.color[c];
      s.a += (1.0 - s.a) * l.alpha;
    } else {
      scene = true;
      for (int c = 0; c < 3; ++c) s.L[c] += T * l.alpha * l.color[c];
      T *= 1.0 - l.alpha;
      if (l.alpha == 1.0) return s;
    }
  }
  // The background behind scene-referred coverage c = 1 - T of premultiplied radiance R
  // (FD10): c TM(R / c) + (1 - c) dec(background), so the radiance is tone-mapped on its own.
  const double c = 1.0 - T;
  for (int k = 0; k < 3; ++k) {
    s.o[k] += (1.0 - s.a) * T * srgb_decode(background_srgb[k]);
    s.L[k] = c > 0 ? s.L[k] / c : 0.0;
  }
  s.a += (1.0 - s.a) * T;
  return s;
}

Overlay solid_overlay(const Rgb& srgb, double alpha, double fraction, const std::vector<bool>& inside) {
  Overlay o;
  o.a = alpha * fraction;
  for (int c = 0; c < 3; ++c) o.o_hat[c] = srgb[c] * o.a;
  for (bool in : inside) o.b.push_back(in ? alpha : 0.0);
  return o;
}

std::uint32_t pixel_entity(const std::vector<Over>& front_to_back, std::uint32_t solid) {
  for (const Over& d : front_to_back)
    if (std::ranges::find(d.inside, true) != d.inside.end()) return d.entity;
  return solid;
}

}  // namespace palladion::reference::closedform::kit
