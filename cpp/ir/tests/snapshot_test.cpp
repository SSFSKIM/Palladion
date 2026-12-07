#include <gtest/gtest.h>

#include <initializer_list>
#include <utility>
#include <memory>
#include <string>
#include <vector>

#include "palladion/ir/snapshot.h"

namespace palladion::ir {
namespace {

namespace S = palladion::schema;

S::Mat4f translation(float x) {
  const float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 0, 0, 1};
  return S::Mat4f(flatbuffers::span<const float, 16>(m));
}

std::unique_ptr<S::CameraStepT> camera(float near) {
  auto c = std::make_unique<S::CameraStepT>();
  c->view_from_world = std::make_unique<S::Mat4f>(translation(0));
  c->vertical_fov = 0.8f;
  c->near = near;
  c->far = 100;
  return c;
}

S::Hash256 hash(std::uint8_t b) {
  std::uint8_t bytes[32] = {b};
  return S::Hash256(flatbuffers::span<const std::uint8_t, 32>(bytes));
}

/// A filled path draw: a path resource, an identity transform, a solid paint.
std::unique_ptr<S::Draw2DT> draw2d(float opacity) {
  auto d = std::make_unique<S::Draw2DT>();
  d->entity = 1;
  S::PathGeometryT g;
  g.path = std::make_unique<S::Hash256>(hash(7));
  d->geometry.Set(std::move(g));
  d->transform = std::make_unique<S::Affine2f>();
  S::SolidPaintT paint;
  paint.color = std::make_unique<S::Vec4f>(1, 0, 0, 1);
  d->paint.Set(std::move(paint));
  d->opacity = opacity;
  return d;
}

std::unique_ptr<S::OverlayStepT> overlay_step(float opacity) {
  auto step = std::make_unique<S::OverlayStepT>();
  step->draws.push_back(draw2d(opacity));
  return step;
}

std::unique_ptr<S::MaterialT> material() {
  auto m = std::make_unique<S::MaterialT>();
  m->base_color = std::make_unique<S::Vec4f>(0.5f, 0.5f, 0.5f, 1);
  m->emission = std::make_unique<S::Vec3f>();
  m->roughness = 0.5f;
  return m;
}

/// A snapshot of `cameras` camera steps, one mesh draw and one kernel draw with
/// `model` matrices each, a card with `plane` planes, the kernel's `params` for
/// two leaves, and `overlay` overlay steps; translations and near planes take the
/// given values, so equal values make bit-identical entries.
struct Shape {
  std::vector<float> cameras{0.1f};
  std::vector<float> model{0};
  std::vector<float> plane{0};
  std::vector<float> params{0.5f, 2};
  std::uint32_t leaf_count = 2;
  std::vector<float> overlay{1};
};

S::FrameSnapshotT snapshot(const Shape& s) {
  S::FrameSnapshotT f;
  f.view = std::make_unique<S::ViewSectionT>();
  f.view->background = std::make_unique<S::Vec3f>(0.1f, 0.1f, 0.1f);
  f.view->frame_size = std::make_unique<S::Vec2f>(16, 9);
  f.view->exposure_ev100 = 12;
  for (float near : s.cameras) f.view->steps.push_back(camera(near));

  f.tier1 = std::make_unique<S::Tier1SectionT>();
  f.tier1->environment = std::make_unique<S::Vec3f>(0.2f, 0.2f, 0.2f);
  auto sun = std::make_unique<S::DirectionalLightT>();
  sun->direction = std::make_unique<S::Vec3f>(0, 0, 1);
  sun->color = std::make_unique<S::Vec3f>(1, 1, 1);
  sun->illuminance = 1000;
  f.tier1->lights.push_back(std::move(sun));
  auto mesh = std::make_unique<S::Tier1DrawT>();
  mesh->entity = 1;
  S::MeshGeometryT m;
  m.mesh = std::make_unique<S::Hash256>(hash(1));
  mesh->geometry.Set(std::move(m));
  mesh->material = material();
  mesh->domain = S::RadiometricDomain::SceneReferred;
  auto surface = std::make_unique<S::Tier1DrawT>();
  surface->entity = 2;
  S::KernelGeometryT k;
  k.kernel = std::make_unique<S::Hash256>(hash(2));
  k.outputs = {3, 4, 5};
  k.params = s.params;
  k.leaf_count = s.leaf_count;
  k.u_samples = k.v_samples = 8;
  k.domain = std::make_unique<S::Vec4f>(0, 1, 0, 1);
  surface->geometry.Set(std::move(k));
  surface->material = material();
  surface->domain = S::RadiometricDomain::SceneReferred;
  for (float x : s.model) {
    mesh->model.push_back(translation(x));
    surface->model.push_back(translation(x));
  }
  f.tier1->draws.push_back(std::move(mesh));
  f.tier1->draws.push_back(std::move(surface));
  auto card = std::make_unique<S::InWorldCardT>();
  card->entity = 3;
  card->domain = S::RadiometricDomain::DisplayReferred;
  for (float x : s.plane) card->plane.push_back(translation(x));
  auto stroked = draw2d(1);  // a stroke over inline path data
  S::InlinePathT inline_path;
  inline_path.verbs = {0, 1};
  inline_path.points = {S::Vec2f(0, 0), S::Vec2f(1, 1)};
  stroked->geometry.Set(std::move(inline_path));
  stroked->stroke = std::make_unique<S::StrokeT>();
  stroked->stroke->width = 0.1f;
  card->draws.push_back(std::move(stroked));
  f.tier1->cards.push_back(std::move(card));

  f.overlay = std::make_unique<S::OverlaySectionT>();
  for (float o : s.overlay) f.overlay->steps.push_back(overlay_step(o));
  return f;
}

std::vector<std::uint8_t> pack(const S::FrameSnapshotT& f) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::FrameSnapshot::Pack(fbb, &f));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

std::vector<std::uint8_t> build(const Shape& s) { return pack(snapshot(s)); }

/// The messages of the errors, each starting with its field path.
std::vector<std::string> errors(const Shape& s, std::uint32_t n) {
  std::vector<std::string> out;
  for (const Diagnostic& d : validate_snapshot(build(s), n).items()) {
    EXPECT_EQ(d.code->code, "SNAPSHOT_INVALID");
    out.push_back(d.message);
  }
  return out;
}

std::vector<std::string> paths(const std::vector<std::uint8_t>& buffer, std::uint32_t n) {
  std::vector<std::string> out;
  for (const Diagnostic& d : validate_snapshot(buffer, n).items()) out.push_back(d.message.substr(0, d.message.find(':')));
  return out;
}

std::vector<std::string> paths(const Shape& s, std::uint32_t n) { return paths(build(s), n); }

using Paths = std::vector<std::string>;

TEST(ValidateSnapshot, CollapsedFormIsValid) {
  for (std::uint32_t n : {1u, 4u}) EXPECT_EQ(errors(Shape{}, n), Paths{}) << n;
}

TEST(ValidateSnapshot, PerStepFormIsValid) {
  Shape s;
  s.cameras = {0.1f, 0.2f, 0.3f, 0.4f};
  s.model = {0, 1, 2, 3};
  s.plane = {0, 0, 0, 1};  // equal but for one step
  s.params = {0.5f, 2, 0.5f, 2, 0.5f, 2, 0.75f, 2};
  s.overlay = {1, 1, 0.5f, 1};
  EXPECT_EQ(errors(s, 4), Paths{});
}

TEST(ValidateSnapshot, EachVectorCollapsesOnItsOwn) {
  Shape s;  // a held camera and overlay, a moving draw
  s.model = {0, 1, 2, 3};
  s.params = {0.5f, 2, 1.5f, 2, 2.5f, 2, 3.5f, 2};
  EXPECT_EQ(errors(s, 4), Paths{});
}

TEST(ValidateSnapshot, BitIdentityIsAsStored) {
  Shape s;  // -0 and +0 compare equal as floats but are different bits
  s.model = {0.0f, -0.0f};
  s.params = {0.0f, 2, -0.0f, 2};
  EXPECT_EQ(errors(s, 2), Paths{});
}

TEST(ValidateSnapshot, WrongLengthNamesTheField) {
  Shape s;
  s.cameras = {0.1f, 0.2f};
  s.model = {0, 1};
  s.plane = {};
  s.params = {0.5f, 2, 1, 2, 3};  // not leaf_count * (1 or n)
  s.overlay = {1, 0.5f, 1, 0.5f, 1};
  EXPECT_EQ(paths(s, 4), (Paths{"view.steps", "tier1.draws[0].model", "tier1.draws[1].model",
                                "tier1.draws[1].geometry.params", "tier1.cards[0].plane", "overlay.steps"}));
  // n = 1 admits only the collapsed form.
  Shape t;
  t.model = {0, 1};
  t.params = {0.5f, 2, 1, 2};
  EXPECT_EQ(paths(t, 1), (Paths{"tier1.draws[0].model", "tier1.draws[1].model", "tier1.draws[1].geometry.params"}));
}

TEST(ValidateSnapshot, NEqualEntriesAreRefused) {
  Shape s;
  s.cameras = {0.1f, 0.1f, 0.1f};
  s.model = {2, 2, 2};
  s.plane = {1, 1, 1};
  s.params = {0.5f, 2, 0.5f, 2, 0.5f, 2};
  s.overlay = {0.5f, 0.5f, 0.5f};
  EXPECT_EQ(paths(s, 3), (Paths{"view.steps", "tier1.draws[0].model", "tier1.draws[1].model",
                                "tier1.draws[1].geometry.params", "tier1.cards[0].plane", "overlay.steps"}));
  EXPECT_NE(errors(s, 3)[0].find("3 bit-identical entries"), std::string::npos) << errors(s, 3)[0];
}

TEST(ValidateSnapshot, KernelWithoutLeavesHoldsNoParams) {
  Shape s;
  s.leaf_count = 0;
  s.params = {};
  EXPECT_EQ(errors(s, 4), Paths{});
  s.params = {1};
  EXPECT_EQ(paths(s, 4), Paths{"tier1.draws[1].geometry.params"});
}

TEST(ValidateSnapshot, AbsentSectionsAreRefused) {
  S::FrameSnapshotT none;
  EXPECT_EQ(paths(pack(none), 4), (Paths{"view", "tier1", "overlay"}));
  for (const char* section : {"view", "tier1", "overlay"}) {
    S::FrameSnapshotT f = snapshot(Shape{});
    if (section == std::string("view")) f.view.reset();
    if (section == std::string("tier1")) f.tier1.reset();
    if (section == std::string("overlay")) f.overlay.reset();
    EXPECT_EQ(paths(pack(f), 4), Paths{section});
  }
}

TEST(ValidateSnapshot, EmptySectionsHaveOneForm) {
  S::FrameSnapshotT f = snapshot(Shape{});
  f.tier1 = std::make_unique<S::Tier1SectionT>();
  f.tier1->environment = std::make_unique<S::Vec3f>();
  f.overlay->steps.clear();
  f.overlay->steps.push_back(std::make_unique<S::OverlayStepT>());
  EXPECT_EQ(paths(pack(f), 4), Paths{"view.exposure_ev100"});  // nothing to expose
  f.view->exposure_ev100 = 0;
  EXPECT_EQ(paths(pack(f), 4), Paths{});  // the empty forms
  f.overlay->steps.clear();
  EXPECT_EQ(paths(pack(f), 4), Paths{"overlay.steps"});  // zero steps
  f.overlay->steps.push_back(std::make_unique<S::OverlayStepT>());

  S::FrameSnapshotT lit = snapshot(Shape{});  // lights and environment light nothing here
  lit.tier1->draws.clear();
  lit.tier1->cards.clear();
  lit.view->exposure_ev100 = 0;
  EXPECT_EQ(paths(pack(lit), 4), (Paths{"tier1.environment", "tier1.lights"}));
  lit.tier1->environment = std::make_unique<S::Vec3f>(-0.0f, 0, 0);  // zero is +0 bits
  lit.tier1->lights.clear();
  EXPECT_EQ(paths(pack(lit), 4), Paths{"tier1.environment"});

  S::FrameSnapshotT card_only = snapshot(Shape{});  // a card keeps the lights, environment and exposure
  card_only.tier1->draws.clear();
  EXPECT_EQ(paths(pack(card_only), 4), Paths{});
}

TEST(ValidateSnapshot, ValuesAFrameCannotShowHoldOneValue) {
  S::FrameSnapshotT f = snapshot(Shape{});
  f.view->steps[0]->ortho_height = 5;  // perspective
  f.tier1->cards[0]->draws[0]->stroke->join = S::LineJoin::Round;
  f.tier1->cards[0]->draws[0]->stroke->miter_limit = 10;
  f.tier1->draws[1]->domain = S::RadiometricDomain::Inherit;
  f.tier1->cards[0]->domain = S::RadiometricDomain::Inherit;
  EXPECT_EQ(paths(pack(f), 4), (Paths{"view.steps[0].ortho_height", "tier1.draws[1].domain", "tier1.cards[0].domain",
                                      "tier1.cards[0].draws[0].stroke.miter_limit"}));

  S::FrameSnapshotT g = snapshot(Shape{});
  g.view->steps[0]->projection = S::Projection::Orthographic;
  g.view->steps[0]->ortho_height = 5;
  g.tier1->cards[0]->draws[0]->stroke->join = S::LineJoin::Miter;
  g.tier1->cards[0]->draws[0]->stroke->miter_limit = 10;
  EXPECT_EQ(paths(pack(g), 4), Paths{"view.steps[0].vertical_fov"});
  g.view->steps[0]->vertical_fov = 0;
  EXPECT_EQ(paths(pack(g), 4), Paths{});
}

/// Each required field, removed alone, is refused under its path.
TEST(ValidateSnapshot, RequiredFieldsAreNamed) {
  using Edit = void (*)(S::FrameSnapshotT&);
  const std::vector<std::pair<std::string, Edit>> cases = {
      {"view.background", [](S::FrameSnapshotT& f) { f.view->background.reset(); }},
      {"view.frame_size", [](S::FrameSnapshotT& f) { f.view->frame_size.reset(); }},
      {"view.steps[0].view_from_world", [](S::FrameSnapshotT& f) { f.view->steps[0]->view_from_world.reset(); }},
      {"tier1.environment", [](S::FrameSnapshotT& f) { f.tier1->environment.reset(); }},
      {"tier1.lights[0].direction", [](S::FrameSnapshotT& f) { f.tier1->lights[0]->direction.reset(); }},
      {"tier1.lights[0].color", [](S::FrameSnapshotT& f) { f.tier1->lights[0]->color.reset(); }},
      {"tier1.draws[0].geometry", [](S::FrameSnapshotT& f) { f.tier1->draws[0]->geometry.Reset(); }},
      {"tier1.draws[0].geometry.mesh", [](S::FrameSnapshotT& f) { f.tier1->draws[0]->geometry.AsMeshGeometry()->mesh.reset(); }},
      {"tier1.draws[1].geometry.kernel", [](S::FrameSnapshotT& f) { f.tier1->draws[1]->geometry.AsKernelGeometry()->kernel.reset(); }},
      {"tier1.draws[1].geometry.domain", [](S::FrameSnapshotT& f) { f.tier1->draws[1]->geometry.AsKernelGeometry()->domain.reset(); }},
      {"tier1.draws[0].material", [](S::FrameSnapshotT& f) { f.tier1->draws[0]->material.reset(); }},
      {"tier1.draws[1].material.base_color", [](S::FrameSnapshotT& f) { f.tier1->draws[1]->material->base_color.reset(); }},
      {"tier1.draws[1].material.emission", [](S::FrameSnapshotT& f) { f.tier1->draws[1]->material->emission.reset(); }},
      {"tier1.cards[0].draws[0].geometry", [](S::FrameSnapshotT& f) { f.tier1->cards[0]->draws[0]->geometry.Reset(); }},
      {"tier1.cards[0].draws[0].transform", [](S::FrameSnapshotT& f) { f.tier1->cards[0]->draws[0]->transform.reset(); }},
      {"tier1.cards[0].draws[0].paint", [](S::FrameSnapshotT& f) { f.tier1->cards[0]->draws[0]->paint.Reset(); }},
      {"overlay.steps[0].draws[0].geometry.path", [](S::FrameSnapshotT& f) { f.overlay->steps[0]->draws[0]->geometry.AsPathGeometry()->path.reset(); }},
      {"overlay.steps[0].draws[0].paint.color", [](S::FrameSnapshotT& f) { f.overlay->steps[0]->draws[0]->paint.AsSolidPaint()->color.reset(); }},
  };
  for (const auto& [path, edit] : cases) {
    S::FrameSnapshotT f = snapshot(Shape{});
    edit(f);
    EXPECT_EQ(paths(pack(f), 4), Paths{path});
  }
  // A stroke is optional: its absence means a fill, not another encoding.
  S::FrameSnapshotT f = snapshot(Shape{});
  f.tier1->cards[0]->draws[0]->stroke.reset();
  EXPECT_EQ(paths(pack(f), 4), Paths{});
}

TEST(ValidateSnapshot, RefusesZeroStepsAndUnverifiedBuffers) {
  EXPECT_EQ(paths(Shape{}, 0), Paths{"shutter_steps"});
  const std::vector<std::uint8_t> junk = {1, 2, 3};
  const Diagnostics d = validate_snapshot(junk, 4);
  ASSERT_EQ(d.items().size(), 1u);
  EXPECT_TRUE(d.contains("SNAPSHOT_INVALID"));
}

}  // namespace
}  // namespace palladion::ir
