#include <gtest/gtest.h>

#include <initializer_list>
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

std::unique_ptr<S::OverlayStepT> overlay_step(float opacity) {
  auto step = std::make_unique<S::OverlayStepT>();
  auto d = std::make_unique<S::Draw2DT>();
  d->entity = 1;
  S::SolidPaintT paint;
  paint.color = std::make_unique<S::Vec4f>(1, 0, 0, 1);
  d->paint.Set(std::move(paint));
  d->opacity = opacity;
  step->draws.push_back(std::move(d));
  return step;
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

std::vector<std::uint8_t> build(const Shape& s) {
  S::FrameSnapshotT f;
  f.view = std::make_unique<S::ViewSectionT>();
  f.view->frame_size = std::make_unique<S::Vec2f>(16, 9);
  for (float near : s.cameras) f.view->steps.push_back(camera(near));

  f.tier1 = std::make_unique<S::Tier1SectionT>();
  auto mesh = std::make_unique<S::Tier1DrawT>();
  mesh->entity = 1;
  mesh->geometry.Set(S::MeshGeometryT{});
  auto surface = std::make_unique<S::Tier1DrawT>();
  surface->entity = 2;
  S::KernelGeometryT k;
  k.outputs = {3, 4, 5};
  k.params = s.params;
  k.leaf_count = s.leaf_count;
  k.u_samples = k.v_samples = 8;
  surface->geometry.Set(std::move(k));
  for (float x : s.model) {
    mesh->model.push_back(translation(x));
    surface->model.push_back(translation(x));
  }
  f.tier1->draws.push_back(std::move(mesh));
  f.tier1->draws.push_back(std::move(surface));
  auto card = std::make_unique<S::InWorldCardT>();
  card->entity = 3;
  for (float x : s.plane) card->plane.push_back(translation(x));
  f.tier1->cards.push_back(std::move(card));

  f.overlay = std::make_unique<S::OverlaySectionT>();
  for (float o : s.overlay) f.overlay->steps.push_back(overlay_step(o));

  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::FrameSnapshot::Pack(fbb, &f));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

/// The messages of the errors, each starting with its field path.
std::vector<std::string> errors(const Shape& s, std::uint32_t n) {
  std::vector<std::string> out;
  for (const Diagnostic& d : validate_snapshot(build(s), n).items()) {
    EXPECT_EQ(d.code->code, "SNAPSHOT_INVALID");
    out.push_back(d.message);
  }
  return out;
}

std::vector<std::string> paths(const Shape& s, std::uint32_t n) {
  std::vector<std::string> out;
  for (const std::string& m : errors(s, n)) out.push_back(m.substr(0, m.find(':')));
  return out;
}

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

TEST(ValidateSnapshot, AbsentSections) {
  S::FrameSnapshotT f;  // no view: zero camera steps; no Tier-1 or overlay section: nothing to check
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(S::FrameSnapshot::Pack(fbb, &f));
  const Diagnostics d = validate_snapshot(*flatbuffers::GetRoot<S::FrameSnapshot>(fbb.GetBufferPointer()), 4);
  ASSERT_EQ(d.items().size(), 1u);
  EXPECT_EQ(d.items()[0].message.rfind("view.steps: 0 entries", 0), 0u) << d.items()[0].message;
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
