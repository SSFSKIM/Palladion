#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <initializer_list>
#include <utility>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/ir/keys.h"
#include "palladion/ir/snapshot.h"
#include "palladion/ir/verifier.h"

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
  f.tier1->sky = palladion::ir::even_sky({0.2f, 0.2f, 0.2f});
  f.tier1->lamps.push_back(palladion::ir::still_sun({0, 0, 1}, {1, 1, 1}, 1000));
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

/// The full check's messages for a buffer, after checking that the producer's own
/// check (SnapshotChecks::Producer) gives the same ones but the comparison of
/// per-step tables by canonical encoding, which it leaves out.
std::vector<std::string> checked(const std::vector<std::uint8_t>& buffer, std::uint32_t n) {
  std::vector<std::string> full, expected, producer;
  for (const Diagnostic& d : validate_snapshot(buffer, n).items()) {
    EXPECT_EQ(d.code->code, "SNAPSHOT_INVALID");
    full.push_back(d.message);
    const bool compared = (d.message.starts_with("view.steps:") || d.message.starts_with("overlay.steps:")) &&
                          d.message.find("bit-identical entries") != std::string::npos;
    if (!compared) expected.push_back(d.message);
  }
  if (!full.empty() && full[0].starts_with("buffer:")) return full;  // Producer reads only its own builds
  for (const Diagnostic& d : validate_snapshot(buffer, n, SnapshotChecks::Producer).items())
    producer.push_back(d.message);
  EXPECT_EQ(producer, expected);
  return full;
}

/// The messages of the errors, each starting with its field path.
std::vector<std::string> errors(const Shape& s, std::uint32_t n) { return checked(build(s), n); }

std::vector<std::string> paths(const std::vector<std::uint8_t>& buffer, std::uint32_t n) {
  std::vector<std::string> out;
  for (const std::string& m : checked(buffer, n)) out.push_back(m.substr(0, m.find(':')));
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
  const std::vector<std::string> messages = errors(s, 3);
  ASSERT_FALSE(messages.empty());
  EXPECT_NE(messages[0].find("3 bit-identical entries"), std::string::npos) << messages[0];
}

TEST(ValidateSnapshot, OverlayStepsThatDifferOnlyInEntityIdsAreEqual) {
  // Step equality is canonical-encoding equality, which leaves entity ids out:
  // two steps that differ only there are n equal entries, so they must collapse.
  Shape s;
  s.overlay = {0.5f, 0.5f};
  S::FrameSnapshotT f = snapshot(s);
  f.overlay->steps[0]->draws[0]->entity = 3;
  f.overlay->steps[1]->draws[0]->entity = 4;
  EXPECT_EQ(paths(pack(f), 2), Paths{"overlay.steps"});
  f.overlay->steps.resize(1);  // collapsed: the first step's ids
  EXPECT_EQ(paths(pack(f), 2), Paths{});
}

TEST(ValidateSnapshot, MatricesAndTransformsAreFinite) {
  // A NaN or infinite transform draws nothing a renderer can agree on.
  S::FrameSnapshotT f = snapshot(Shape{});
  f.tier1->cards[0]->draws[0]->transform = std::make_unique<S::Affine2f>(
      flatbuffers::span<const float, 6>(std::array<float, 6>{1, 0, 0, NAN, 0, 0}));
  f.tier1->draws[0]->model[0] = S::Mat4f(flatbuffers::span<const float, 16>(
      std::array<float, 16>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, INFINITY, 0, 0, 1}));
  EXPECT_EQ(paths(pack(f), 4), (Paths{"tier1.draws[0].model", "tier1.cards[0].draws[0].transform"}));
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

/// The view an empty Tier-1 section comes with: zero exposure, one sentinel camera.
void sentinel_view(S::FrameSnapshotT& f) {
  f.view->exposure_ev100 = 0;
  f.view->steps.clear();
  auto c = std::make_unique<S::CameraStepT>();
  c->view_from_world = std::make_unique<S::Mat4f>(translation(0));  // identity
  f.view->steps.push_back(std::move(c));
}

TEST(ValidateSnapshot, EmptySectionsHaveOneForm) {
  S::FrameSnapshotT f = snapshot(Shape{});
  f.tier1 = std::make_unique<S::Tier1SectionT>();
  f.overlay->steps.clear();
  f.overlay->steps.push_back(std::make_unique<S::OverlayStepT>());
  EXPECT_EQ(paths(pack(f), 4), (Paths{"view.exposure_ev100", "view.steps[0]"}));  // nothing to expose or view
  sentinel_view(f);
  EXPECT_EQ(paths(pack(f), 4), Paths{});  // the empty forms
  f.overlay->steps.clear();
  EXPECT_EQ(paths(pack(f), 4), Paths{"overlay.steps"});  // zero steps
  f.overlay->steps.push_back(std::make_unique<S::OverlayStepT>());

  S::FrameSnapshotT lit = snapshot(Shape{});  // light shows nothing here
  lit.tier1->draws.clear();
  lit.tier1->cards.clear();
  sentinel_view(lit);
  EXPECT_EQ(paths(pack(lit), 4), (Paths{"tier1.lamps", "tier1.sky"}));
  lit.tier1->sky.reset();
  lit.tier1->lamps.clear();
  lit.tier1->fill = std::make_unique<S::FillLightT>();
  lit.tier1->fill->values = {S::Vec3f(1, 1, 1)};
  EXPECT_EQ(paths(pack(lit), 4), Paths{"tier1.fill"});

  S::FrameSnapshotT card_only = snapshot(Shape{});  // a card keeps the light, exposure, camera
  card_only.tier1->draws.clear();
  for (auto& card : card_only.tier1->cards) card->domain = S::RadiometricDomain::SceneReferred;
  EXPECT_EQ(paths(pack(card_only), 4), Paths{});
  for (auto& card : card_only.tier1->cards) card->domain = S::RadiometricDomain::DisplayReferred;
  EXPECT_EQ(paths(pack(card_only), 4), (Paths{"tier1.lamps", "tier1.sky"}));  // ink, which is drawn unlit
}

TEST(ValidateSnapshot, EmptyTier1HoldsTheSentinelCamera) {
  auto empty = [] {
    S::FrameSnapshotT f = snapshot(Shape{});
    f.tier1->draws.clear();
    f.tier1->cards.clear();
    f.tier1->lamps.clear();
    f.tier1->sky.reset();
    sentinel_view(f);
    return f;
  };
  ASSERT_EQ(paths(pack(empty()), 4), Paths{});
  using Edit = void (*)(S::CameraStepT&);
  const std::vector<Edit> edits = {
      [](S::CameraStepT& c) { c.view_from_world = std::make_unique<S::Mat4f>(translation(1)); },
      [](S::CameraStepT& c) { c.view_from_world = std::make_unique<S::Mat4f>(); },  // zero matrix
      [](S::CameraStepT& c) { c.view_from_world.reset(); },
      [](S::CameraStepT& c) { c.projection = S::Projection::Orthographic; },
      [](S::CameraStepT& c) { c.vertical_fov = 0.8f; },
      [](S::CameraStepT& c) { c.ortho_height = 1; },
      [](S::CameraStepT& c) { c.near = 0.1f; },
      [](S::CameraStepT& c) { c.far = -0.0f; },
      [](S::CameraStepT& c) { c.shift = std::make_unique<S::Vec2f>(0, 0.25f); },
      [](S::CameraStepT& c) { c.aperture = 0.1f; },
      [](S::CameraStepT& c) { c.focus = 3; },
  };
  for (std::size_t i = 0; i < edits.size(); ++i) {
    S::FrameSnapshotT f = empty();
    edits[i](*f.view->steps[0]);
    EXPECT_EQ(paths(pack(f), 4), Paths{"view.steps[0]"}) << "edit " << i;
  }
  for (std::size_t steps : {0u, 2u, 4u}) {  // exactly one step, whatever n is
    S::FrameSnapshotT f = empty();
    f.view->steps.clear();
    for (std::size_t i = 0; i < steps; ++i) {
      f.view->steps.push_back(std::make_unique<S::CameraStepT>());
      f.view->steps.back()->view_from_world = std::make_unique<S::Mat4f>(translation(float(i)));
    }
    EXPECT_EQ(paths(pack(f), 4), Paths{"view.steps"}) << steps;
  }
}

/// Sets a scalar of a table in our own packed buffer (every default is stored).
void set_byte(const void* table, flatbuffers::voffset_t field, std::uint8_t value) {
  auto* t = const_cast<flatbuffers::Table*>(reinterpret_cast<const flatbuffers::Table*>(table));
  ASSERT_TRUE(t->SetField<std::uint8_t>(field, value, 0));
}

TEST(ValidateSnapshot, ALensHasOneForm) {
  const auto seen = [](const auto& edit) {
    S::FrameSnapshotT f = snapshot({});
    for (auto& c : f.view->steps) edit(*c);
    return paths(pack(f), 4);
  };
  EXPECT_EQ(seen([](S::CameraStepT& c) { c.shift = std::make_unique<S::Vec2f>(0, -0.25f), c.aperture = 0.1f, c.focus = 3; }), Paths{});
  EXPECT_EQ(seen([](S::CameraStepT& c) { c.shift = std::make_unique<S::Vec2f>(0, 0); }), Paths{"view.steps[0].shift"});
  EXPECT_EQ(seen([](S::CameraStepT& c) { c.aperture = 0.f, c.focus = 3; }), Paths{"view.steps[0].aperture"});
  EXPECT_EQ(seen([](S::CameraStepT& c) { c.aperture = 0.1f; }), Paths{"view.steps[0].focus"});
  EXPECT_EQ(seen([](S::CameraStepT& c) { c.focus = 3; }), Paths{"view.steps[0].focus"});
  EXPECT_EQ(seen([](S::CameraStepT& c) { c.projection = S::Projection::Orthographic, c.vertical_fov = 0, c.aperture = 0.1f, c.focus = 3; }),
            Paths{"view.steps[0].aperture"});
}

/// Each union, with no member, with a member this validator does not know (with or
/// without a value), and with a known member but no value, is refused under its path.
/// The object API cannot pack the last two, so the type byte is set in the buffer.
TEST(ValidateSnapshot, UnionsHoldAKnownMemberWithItsValue) {
  using Root = const S::FrameSnapshot&;
  using Clear = void (*)(S::FrameSnapshotT&);  // packs the union empty, so a tag set after has no value
  struct Case {
    std::string path;
    Clear clear;  // null: keep the value
    std::uint8_t tag;
    const void* (*table)(Root);
    flatbuffers::voffset_t type_field;
  };
  const auto tier1_draw = [](Root r) -> const void* { return r.tier1()->draws()->Get(0); };
  const auto card_draw = [](Root r) -> const void* { return r.tier1()->cards()->Get(0)->draws()->Get(0); };
  const auto overlay_draw = [](Root r) -> const void* { return r.overlay()->steps()->Get(0)->draws()->Get(0); };
  const Clear tier1_geometry = [](S::FrameSnapshotT& f) { f.tier1->draws[0]->geometry.Reset(); };
  const Clear card_geometry = [](S::FrameSnapshotT& f) { f.tier1->cards[0]->draws[0]->geometry.Reset(); };
  const Clear overlay_geometry = [](S::FrameSnapshotT& f) { f.overlay->steps[0]->draws[0]->geometry.Reset(); };
  const Clear overlay_paint = [](S::FrameSnapshotT& f) { f.overlay->steps[0]->draws[0]->paint.Reset(); };
  const flatbuffers::voffset_t t1 = S::Tier1Draw::VT_GEOMETRY_TYPE, g2 = S::Draw2D::VT_GEOMETRY_TYPE,
                               p2 = S::Draw2D::VT_PAINT_TYPE;
  const auto mesh = std::uint8_t(S::Tier1Geometry::MeshGeometry), kernel = std::uint8_t(S::Tier1Geometry::KernelGeometry),
             path = std::uint8_t(S::Geometry2D::PathGeometry), inline_path = std::uint8_t(S::Geometry2D::InlinePath),
             solid = std::uint8_t(S::Paint2D::SolidPaint);
  const std::vector<Case> cases = {
      {"tier1.draws[0].geometry", tier1_geometry, 0, tier1_draw, t1},       // no member
      {"tier1.draws[0].geometry", nullptr, 9, tier1_draw, t1},              // unknown member over a value
      {"tier1.draws[0].geometry", tier1_geometry, 9, tier1_draw, t1},       // unknown member, no value
      {"tier1.draws[0].geometry", tier1_geometry, mesh, tier1_draw, t1},    // known member, no value
      {"tier1.draws[0].geometry", tier1_geometry, kernel, tier1_draw, t1},
      {"tier1.cards[0].draws[0].geometry", card_geometry, 0, card_draw, g2},
      {"tier1.cards[0].draws[0].geometry", nullptr, 9, card_draw, g2},
      {"tier1.cards[0].draws[0].geometry", card_geometry, inline_path, card_draw, g2},
      {"overlay.steps[0].draws[0].geometry", overlay_geometry, path, overlay_draw, g2},
      {"overlay.steps[0].draws[0].paint", overlay_paint, 0, overlay_draw, p2},
      {"overlay.steps[0].draws[0].paint", nullptr, 9, overlay_draw, p2},
      {"overlay.steps[0].draws[0].paint", overlay_paint, solid, overlay_draw, p2},
  };
  for (const Case& c : cases) {
    S::FrameSnapshotT f = snapshot(Shape{});
    if (c.clear != nullptr) c.clear(f);
    std::vector<std::uint8_t> buffer = pack(f);
    set_byte(c.table(*flatbuffers::GetRoot<S::FrameSnapshot>(buffer.data())), c.type_field, c.tag);
    flatbuffers::Verifier verifier(buffer.data(), buffer.size());
    ASSERT_TRUE(verifier.VerifyBuffer<S::FrameSnapshot>(nullptr)) << c.path;  // the verifier lets each through
    EXPECT_EQ(paths(buffer, 4), Paths{c.path}) << "tag " << int(c.tag);
  }
}

/// Each enum outside its listed values, and a bool stored as 2, is refused.
TEST(ValidateSnapshot, EnumsAndBoolsHoldListedValues) {
  using Edit = void (*)(S::FrameSnapshotT&);
  const std::vector<std::pair<std::string, Edit>> cases = {
      {"view.steps[0].projection", [](S::FrameSnapshotT& f) { f.view->steps[0]->projection = static_cast<S::Projection>(2); }},
      {"tier1.draws[0].domain", [](S::FrameSnapshotT& f) { f.tier1->draws[0]->domain = static_cast<S::RadiometricDomain>(3); }},
      {"tier1.cards[0].domain", [](S::FrameSnapshotT& f) { f.tier1->cards[0]->domain = static_cast<S::RadiometricDomain>(3); }},
      {"tier1.cards[0].draws[0].fill_rule", [](S::FrameSnapshotT& f) { f.tier1->cards[0]->draws[0]->fill_rule = static_cast<S::FillRule>(2); }},
      {"tier1.cards[0].draws[0].stroke.join", [](S::FrameSnapshotT& f) { f.tier1->cards[0]->draws[0]->stroke->join = static_cast<S::LineJoin>(3); }},
      {"tier1.cards[0].draws[0].stroke.cap", [](S::FrameSnapshotT& f) { f.tier1->cards[0]->draws[0]->stroke->cap = static_cast<S::LineCap>(3); }},
      {"overlay.steps[0].draws[0].fill_rule", [](S::FrameSnapshotT& f) { f.overlay->steps[0]->draws[0]->fill_rule = static_cast<S::FillRule>(7); }},
  };
  for (const auto& [path, edit] : cases) {
    S::FrameSnapshotT f = snapshot(Shape{});
    edit(f);
    EXPECT_EQ(paths(pack(f), 4), Paths{path});
  }
  for (const auto& [path, field] : std::vector<std::pair<std::string, flatbuffers::voffset_t>>{
           {"tier1.draws[1].translucent", S::Tier1Draw::VT_TRANSLUCENT},
           {"tier1.draws[1].double_sided", S::Tier1Draw::VT_DOUBLE_SIDED}}) {
    std::vector<std::uint8_t> buffer = build(Shape{});  // every default stored, so the field is there to set
    const S::Tier1Draw* draw = flatbuffers::GetRoot<S::FrameSnapshot>(buffer.data())->tier1()->draws()->Get(1);
    auto* table = const_cast<flatbuffers::Table*>(reinterpret_cast<const flatbuffers::Table*>(draw));  // our own buffer
    ASSERT_TRUE(table->SetField<std::uint8_t>(field, 2, 0)) << path;
    EXPECT_EQ(paths(buffer, 4), Paths{path});
  }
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

TEST(ValidateSnapshot, ADisplayReferredDrawHoldsZeroForItsLitParameters) {
  // Drawn unlit, a display-referred draw shows no emission, metalness or roughness.
  S::FrameSnapshotT f = snapshot(Shape{});
  f.tier1->draws[0]->domain = S::RadiometricDomain::DisplayReferred;  // roughness 0.5 in the fixture
  f.tier1->draws[0]->material->metalness = 1;
  f.tier1->draws[0]->material->emission = std::make_unique<S::Vec3f>(0, 0, -0.0f);
  EXPECT_EQ(paths(pack(f), 4), (Paths{"tier1.draws[0].material.metalness", "tier1.draws[0].material.roughness",
                                      "tier1.draws[0].material.emission"}));
  f.tier1->draws[0]->material->metalness = 0;
  f.tier1->draws[0]->material->roughness = 0;
  f.tier1->draws[0]->material->emission = std::make_unique<S::Vec3f>(0, 0, 0);
  EXPECT_EQ(paths(pack(f), 4), Paths{});
  // A scene-referred draw keeps them.
  f.tier1->draws[0]->domain = S::RadiometricDomain::SceneReferred;
  f.tier1->draws[0]->material->roughness = 0.5f;
  f.tier1->draws[0]->material->emission = std::make_unique<S::Vec3f>(1, 0, 0);
  EXPECT_EQ(paths(pack(f), 4), Paths{});
}

TEST(ValidateSnapshot, AKernelGridHasAtLeastTwoSamplesAlongEachAxis) {
  S::FrameSnapshotT f = snapshot(Shape{});
  auto* k = f.tier1->draws[1]->geometry.AsKernelGeometry();
  ASSERT_TRUE(k);
  k->u_samples = 1;
  k->v_samples = 1;
  EXPECT_EQ(paths(pack(f), 4), (Paths{"tier1.draws[1].geometry.u_samples", "tier1.draws[1].geometry.v_samples"}));
  k->u_samples = 0;
  k->v_samples = 2;
  EXPECT_EQ(paths(pack(f), 4), Paths{"tier1.draws[1].geometry.u_samples"});
  k->u_samples = 2;
  EXPECT_EQ(paths(pack(f), 4), Paths{});
}

TEST(ValidateSnapshot, AStrokedDrawHoldsNonZero) {
  S::FrameSnapshotT f = snapshot(Shape{});
  auto& draw = *f.tier1->cards[0]->draws[0];
  ASSERT_TRUE(draw.stroke);
  draw.fill_rule = S::FillRule::EvenOdd;
  EXPECT_EQ(paths(pack(f), 4), Paths{"tier1.cards[0].draws[0].fill_rule"});
  draw.fill_rule = S::FillRule::NonZero;
  EXPECT_EQ(paths(pack(f), 4), Paths{});
  draw.stroke.reset();  // unstroked: either rule is a frame's
  draw.fill_rule = S::FillRule::EvenOdd;
  EXPECT_EQ(paths(pack(f), 4), Paths{});
}

/// Each required field, removed alone, is refused under its path.
TEST(ValidateSnapshot, RequiredFieldsAreNamed) {
  using Edit = void (*)(S::FrameSnapshotT&);
  const std::vector<std::pair<std::string, Edit>> cases = {
      {"view.background", [](S::FrameSnapshotT& f) { f.view->background.reset(); }},
      {"view.frame_size", [](S::FrameSnapshotT& f) { f.view->frame_size.reset(); }},
      {"view.steps[0].view_from_world", [](S::FrameSnapshotT& f) { f.view->steps[0]->view_from_world.reset(); }},
      {"tier1.lamps[0].values[0].direction", [](S::FrameSnapshotT& f) { f.tier1->lamps[0]->values[0]->direction.reset(); }},
      {"tier1.lamps[0].values[0].color", [](S::FrameSnapshotT& f) { f.tier1->lamps[0]->values[0]->color.reset(); }},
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

TEST(ValidateSnapshot, AFrameOfMoreTablesThanFlatBuffersDefaultAdmitsValidatesAndHasAKey) {
  // FlatBuffers' default verifier admits 1,000,000 tables; a frame of a third of a million filled
  // draws at one shutter step holds more. The smallest such frame: Shape{}'s 23 tables and
  // filled overlay draws of 3 tables each (Draw2D, PathGeometry, SolidPaint), to 1,000,001.
  constexpr std::uint32_t kDefaultMaxTables = 1'000'000, kShapeTables = 23;
  constexpr std::uint32_t extra = (kDefaultMaxTables - kShapeTables) / 3 + 1;
  constexpr std::uint32_t tables = kShapeTables + 3 * extra;
  S::FrameSnapshotT f = snapshot(Shape{});
  auto& draws = f.overlay->steps[0]->draws;
  draws.reserve(draws.size() + extra);
  for (std::uint32_t i = 0; i < extra; ++i) draws.push_back(draw2d(1));
  const std::vector<std::uint8_t> buffer = pack(f);
  auto admits = [&](flatbuffers::uoffset_t max_tables) {
    flatbuffers::Verifier::Options o = verifier_options();
    o.max_tables = max_tables;
    flatbuffers::Verifier v(buffer.data(), buffer.size(), o);
    return v.VerifyBuffer<S::FrameSnapshot>(nullptr);
  };
  ASSERT_GT(tables, kDefaultMaxTables);
  ASSERT_TRUE(admits(tables) && !admits(tables - 1)) << "the frame holds " << tables << " tables";
  flatbuffers::Verifier by_default(buffer.data(), buffer.size());
  EXPECT_FALSE(by_default.VerifyBuffer<S::FrameSnapshot>(nullptr));  // what refused it before

  for (const SnapshotChecks checks : {SnapshotChecks::Full, SnapshotChecks::Producer}) {
    const Diagnostics d = validate_snapshot(buffer, 1, checks);
    std::string messages;
    for (const Diagnostic& x : d.items()) messages += x.message + "\n";
    EXPECT_TRUE(d.items().empty()) << messages;
  }
  const std::optional<Hash> key = frame_key(buffer);
  ASSERT_TRUE(key);
  EXPECT_EQ(*key, frame_key(*flatbuffers::GetRoot<S::FrameSnapshot>(buffer.data())));
}

}  // namespace
}  // namespace palladion::ir
