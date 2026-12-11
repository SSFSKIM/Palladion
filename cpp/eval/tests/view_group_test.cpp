// C3 V1's view group (package.fbs Composition.view_group, snapshot.fbs Draw2D.scene_map; the
// composite's AD4): the 2D camera's content hangs from a group whose transform is the camera's,
// and nothing below the group depends on the camera except where a draw lands on the frame.
//
// The property, in place of a list of cases: with the view group's transform at any invertible
// value, constant or animated, every draw under it has the same geometry bytes, scene map, paint,
// stroke and opacity as with the identity; only `transform` differs. Its named exceptions, each
// with its reason:
// - the cut of a curve to the box about the view (frame_snapshot.cpp drawn_path): what the frame
//   shows decides which segments are drawn;
// - a function curve's sampling, which follows the octave of its drawn stretch and nothing finer
//   (scene.cpp run_geometry: the tolerance rounds down to a power of two), so that a zoomed curve
//   stays within the frame's tolerance; its ends are the same bits at every octave
//   (ACurvesSampling* below);
// - a draw past K5.d's switch (frame_snapshot.cpp rebased_draws): where its magnitude
//   (overlay_magnitude on its world and local bounds) exceeds kRebaseM0 at either transform, it is
//   cut to a box about the view, re-based about a point in view and left out off it, so its
//   geometry follows the view by design. The property runs in the writer's own form and leaves
//   such a draw out by that test, counting it: zero for every variant that is not deep, so the
//   exception cannot swallow the property. The deep variants also run in the plain form, forced.
//   The re-based form is held to the plain form's picture, and to float64's, by
//   lattice_lines_test.cpp's K5d* tests.
// A World or box read of content under the group is framed at the group or below it, or the
// package is refused (AReadOfTheGroupsContentIsFramedAtTheGroupOrBelow), so no read takes the
// camera in.
// Sites of other owners that break it are strict expected failures here (each names its site and
// owner): it fails when the site is fixed, and the owner turns it into the property.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../src/scene_impl.h"
#include "palladion/curve/scene_map.h"
#include "palladion/curve/stroke.h"
#include "palladion/eval/range.h"
#include "palladion/eval/validate.h"
#include "palladion/ir/snapshot.h"
#include "view_group_scene.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using V = S::PathVerb;
using Camera = std::function<void(Package&, std::uint32_t mark, const ViewContent&)>;

constexpr float kIdentity2[6] = {1, 0, 0, 1, 0, 0};

/// A package with a view group (a Group under the root) holding view_content, its camera set by `camera`.
std::unique_ptr<Built> camera_scene(const Camera& camera, ViewContent* content = nullptr,
                                    std::uint32_t* mark_out = nullptr, bool morph = true) {
  Package s;
  const std::uint32_t mark = s.group();
  s.pkg->composition->nodes[mark]->key = "view";
  s.pkg->composition->view_group = mark;
  ViewContent c = view_content(s, mark, mark, morph);
  // Two dots under the group placed by World reads of the moving path, one framed at the group and
  // one below it (at the path's own group): framed reads that cross into the group's content.
  for (const std::uint32_t frame : {mark, c.holder}) {
    auto read = [&](std::uint32_t component) {
      auto r = std::make_unique<S::ReadT>();
      r->node = c.path;
      r->channel = S::ReadChannel::World;
      r->component = component;
      r->frame = frame;
      s.pkg->composition->reads.push_back(std::move(r));
      return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
    };
    const std::uint32_t dot = s.path(mark, unit_square());
    s.base(dot, P::FillOpacity, constant({1}));
    s.base(dot, P::Scale, constant({0.05, 0.05, 1}));
    const E x = read(12) - 0.3, y = read(13), z = s.b.constant(0.0);
    s.base(dot, P::Translation, expr({x.id, y.id, z.id}));
  }
  if (camera) camera(s, mark, c);
  if (content) *content = c;
  if (mark_out) *mark_out = mark;
  return build_typeset(s, [&](ir::PackageBuild& pb) { c.glyphs.typeset(pb); });
}

Camera constant_camera(std::array<double, 3> scale, std::array<double, 3> translation) {
  return [=](Package& s, std::uint32_t mark, const ViewContent&) {
    s.base(mark, P::Scale, constant({scale[0], scale[1], scale[2]}));
    s.base(mark, P::Translation, constant({translation[0], translation[1], translation[2]}));
  };
}

bool same_floats(const S::Affine2f* a, const S::Affine2f* b) {
  return !a == !b && (!a || std::memcmp(a, b, sizeof(S::Affine2f)) == 0);
}
bool is_identity(const S::Affine2f* m) { return m && std::memcmp(m->m()->data(), kIdentity2, sizeof kIdentity2) == 0; }

/// Whether two draws are the same but for `transform`: geometry bytes, scene map, paint, stroke,
/// opacity and fill rule, each by its bits.
std::string differs(const S::Draw2D& a, const S::Draw2D& b) {
  if (a.entity() != b.entity()) return "entity";
  if (a.geometry_type() != b.geometry_type()) return "geometry kind";
  if (const auto* g = a.geometry_as_PathGeometry())
    if (std::memcmp(g->path(), b.geometry_as_PathGeometry()->path(), sizeof(S::Hash256)) != 0) return "path resource";
  if (const auto* g = a.geometry_as_InlinePath()) {
    const auto* h = b.geometry_as_InlinePath();
    if (g->verbs()->size() != h->verbs()->size() ||
        std::memcmp(g->verbs()->data(), h->verbs()->data(), g->verbs()->size()) != 0)
      return "inline verbs";
    if (g->points()->size() != h->points()->size() ||
        std::memcmp(g->points()->data(), h->points()->data(), g->points()->size() * sizeof(S::Vec2f)) != 0)
      return "inline points";
  }
  if (!same_floats(a.scene_map(), b.scene_map())) return "scene map";
  if (a.fill_rule() != b.fill_rule() || std::bit_cast<std::uint32_t>(a.opacity()) != std::bit_cast<std::uint32_t>(b.opacity()))
    return "fill rule or opacity";
  if (std::memcmp(a.paint_as_SolidPaint()->color(), b.paint_as_SolidPaint()->color(), sizeof(S::Vec4f)) != 0)
    return "paint";
  if (!a.stroke() != !b.stroke()) return "stroke presence";
  if (a.stroke() && (std::bit_cast<std::uint32_t>(a.stroke()->width()) != std::bit_cast<std::uint32_t>(b.stroke()->width()) ||
                     a.stroke()->join() != b.stroke()->join() || a.stroke()->cap() != b.stroke()->cap() ||
                     std::bit_cast<std::uint32_t>(a.stroke()->miter_limit()) !=
                         std::bit_cast<std::uint32_t>(b.stroke()->miter_limit())))
    return "stroke";
  return {};
}

/// The overlay's draws of shutter step k (a collapsed overlay's one step stands for every step),
/// leaving out `skip`'s entities.
std::vector<const S::Draw2D*> draws_at(const S::FrameSnapshot& snap, std::uint32_t k, const std::vector<std::uint32_t>& skip) {
  const auto* steps = snap.overlay()->steps();
  const auto* step = steps->Get(steps->size() == 1 ? 0 : k);
  std::vector<const S::Draw2D*> out;
  if (step->draws())
    for (const S::Draw2D* d : *step->draws())
      if (std::find(skip.begin(), skip.end(), d->entity()) == skip.end()) out.push_back(d);
  return out;
}

std::uint32_t entity_of(const SceneEvaluator& e, std::uint32_t node) { return impl_of(e).nodes[node].entity; }

// ------------------------------------------------------------------ validation

struct Refusal {
  const char* name;
  std::function<void(Package&, std::uint32_t mark)> make;
  const char* message;  // a part of the refusal's text; empty: accepted
};

/// `node` placed by avoidance among `obstacles`.
void avoid(Package& s, std::uint32_t node, std::vector<std::uint32_t> obstacles) {
  auto a = std::make_unique<S::AvoidT>();
  a->candidates.emplace_back(0, 0);
  a->obstacles = std::move(obstacles);
  a->clearance = 0.1;
  s.pkg->composition->nodes[node]->avoid = std::move(a);
}

/// A hand-written layout row naming `node`.
S::BakedT& baked(Package& s) {
  if (!s.pkg->baked) s.pkg->baked = std::make_unique<S::BakedT>();
  return *s.pkg->baked;
}
void box(Package& s, std::uint32_t node) {
  auto b = std::make_unique<S::LayoutBoxT>();
  b->node = node;
  b->min = std::make_unique<S::Vec2>(0, 0);
  b->max = std::make_unique<S::Vec2>(1, 1);
  b->origin = std::make_unique<S::Vec2>(0.5, 0.5);
  baked(s).layout.push_back(std::move(b));
}
void travel(Package& s, std::uint32_t node) {
  auto t = std::make_unique<S::LayoutTravelT>();
  t->node = node;
  t->start = 0;
  t->until = 1;
  t->end = 1;
  t->from = std::make_unique<S::Vec2>(0, 0);
  t->to = std::make_unique<S::Vec2>(1, 0);
  baked(s).layout_travel.push_back(std::move(t));
}

TEST(ViewGroup, WhatTheViewGroupMayNameIsChecked) {
  using Emb = S::Embedding;
  auto path = [](Package& s, std::uint32_t parent) { return s.path(parent, unit_square()); };
  const std::vector<Refusal> cases = {
      {"a group under the root", [](Package&, std::uint32_t) {}, ""},
      {"the root", [](Package& s, std::uint32_t) { s.pkg->composition->view_group = 0; }, ""},
      {"no node", [](Package& s, std::uint32_t) { s.pkg->composition->view_group = 99; }, "node 99 does not exist"},
      {"a path", [&](Package& s, std::uint32_t mark) { s.pkg->composition->view_group = path(s, mark); },
       "the view group is a Group"},
      {"in-world itself",
       [](Package& s, std::uint32_t mark) { s.pkg->composition->nodes[mark]->embedding = Emb::PlanarInWorld; },
       "is PlanarInWorld content; the view group is Screen content"},
      {"under a card",
       [](Package& s, std::uint32_t mark) {
         const std::uint32_t card = s.group(0, Emb::PlanarInWorld);
         const std::uint32_t inner = s.group(card, Emb::Screen);
         s.pkg->composition->view_group = inner;
         (void)mark;
       },
       "which is PlanarInWorld content"},
      {"a layout item",
       [](Package& s, std::uint32_t mark) { s.pkg->composition->nodes[mark]->layout_item = std::make_unique<S::LayoutItemT>(); },
       "is an item of a layout container"},
      {"placed by avoidance",
       [](Package& s, std::uint32_t mark) {
         auto a = std::make_unique<S::AvoidT>();
         a->candidates.emplace_back(0, 0);
         a->clearance = 0.1;
         s.pkg->composition->nodes[mark]->avoid = std::move(a);
       },
       "is placed by avoidance"},
      // An avoider and its obstacles are on one side of the group: all under it, or none under it
      // nor holding it (V8 measures avoidance below the group).
      {"an avoider under it", [&](Package& s, std::uint32_t mark) { avoid(s, path(s, mark), {}); }, ""},
      {"an avoider under it, its obstacle under it",
       [&](Package& s, std::uint32_t mark) {
         const std::uint32_t avoider = path(s, mark);
         const std::uint32_t obstacle = path(s, s.group(mark));
         avoid(s, avoider, {obstacle});
       },
       ""},
      {"an avoider under it, its obstacle beside it",
       [&](Package& s, std::uint32_t mark) {
         const std::uint32_t avoider = path(s, mark);
         const std::uint32_t obstacle = path(s, 0);
         avoid(s, avoider, {obstacle});
       },
       "which lies outside the view group Group (node 1), while it lies under it"},
      {"an avoider beside it, its obstacle under it",
       [&](Package& s, std::uint32_t mark) { avoid(s, path(s, 0), {path(s, mark)}); },
       "which lies under the view group Group (node 1), while it lies outside it"},
      {"an avoider beside it, its obstacle the group", [&](Package& s, std::uint32_t mark) { avoid(s, path(s, 0), {mark}); },
       "which is the view group Group (node 1), while it lies outside it"},
      {"an avoider beside it, its obstacle an ancestor of the group",
       [&](Package& s, std::uint32_t) {
         const std::uint32_t holder = s.group();
         const std::uint32_t inner = s.group(holder);
         s.pkg->composition->view_group = inner;
         s.path(inner, unit_square());
         avoid(s, path(s, 0), {holder});
       },
       "which holds the view group Group (node"},
      {"an avoider holding it, its obstacle beside it",
       [&](Package& s, std::uint32_t) {
         const std::uint32_t holder = s.group();
         const std::uint32_t inner = s.group(holder);
         s.pkg->composition->view_group = inner;
         s.path(inner, unit_square());
         avoid(s, holder, {path(s, 0)});
       },
       "is placed by avoidance and holds the view group Group (node"},
      {"an avoider beside it, its obstacle beside it",
       [&](Package& s, std::uint32_t) { avoid(s, path(s, 0), {path(s, 0)}); }, ""},
      {"the group's layout box", [](Package& s, std::uint32_t mark) { box(s, mark); }, "has a layout box"},
      // Items and avoiders under the group get rows from the build.
      {"a layout box under it", [&](Package& s, std::uint32_t mark) { box(s, path(s, mark)); }, ""},
      {"the group's layout travel", [](Package& s, std::uint32_t mark) { travel(s, mark); }, "has a layout travel"},
      {"a layout travel under it", [&](Package& s, std::uint32_t mark) { travel(s, path(s, mark)); }, ""},
      {"a card under it", [&](Package& s, std::uint32_t mark) { path(s, s.group(mark, Emb::PlanarInWorld)); },
       "is PlanarInWorld content under the view group"},
      {"Curve3D under it",
       [&](Package& s, std::uint32_t mark) { s.pkg->composition->nodes[path(s, mark)]->embedding = Emb::Curve3D; },
       "is Curve3D content under the view group"},
      {"a surface under it", [](Package& s, std::uint32_t mark) { s.mesh(mark); }, "is a Surface under the view group"},
      {"a camera under it", [](Package& s, std::uint32_t mark) { s.camera(mark); }, "is a Camera under the view group"},
      {"a light under it", [](Package& s, std::uint32_t mark) { s.light(mark); }, "is a Light under the view group"},
      {"a card beside it", [](Package& s, std::uint32_t) { s.path(s.group(0, Emb::PlanarInWorld), unit_square()); }, ""},
      {"a tracker and a group under it",
       [](Package& s, std::uint32_t mark) {
         S::NodeKindUnion k;
         k.Set(S::TrackerT{});
         s.add(std::move(k), s.group(mark), "ValueTracker");
       },
       ""},
  };
  for (const Refusal& c : cases) {
    SCOPED_TRACE(c.name);
    Package s;
    s.t().root = s.frames(2);
    const std::uint32_t mark = s.group();
    s.pkg->composition->view_group = mark;
    path(s, mark);
    c.make(s, mark);
    ir::Diagnostics d;
    const bool ok = validate_expressions(s.pack(), d);
    if (!*c.message) {
      EXPECT_TRUE(ok) << messages(d);
      continue;
    }
    EXPECT_FALSE(ok);
    const std::string all = messages(d);
    EXPECT_NE(all.find("PACKAGE_INVALID: Composition.view_group: "), std::string::npos) << all;
    EXPECT_NE(all.find(c.message), std::string::npos) << all;
  }
  // An avoider under the group that names the group as its obstacle names its own ancestor, which
  // the Avoid rule refuses for every node before the view group is read.
  {
    Package s;
    s.t().root = s.frames(2);
    const std::uint32_t mark = s.group();
    s.pkg->composition->view_group = mark;
    path(s, mark);
    avoid(s, path(s, mark), {mark});
    ir::Diagnostics d;
    EXPECT_FALSE(validate_expressions(s.pack(), d));
    const std::string all = messages(d);
    EXPECT_NE(all.find("as an obstacle, which is the node, its ancestor or its descendant"), std::string::npos) << all;
  }
}

// A child of a flex or grid container is its item, in its flow, whether or not it states a
// LayoutItem (an absent one is in flow): as the view group, its layout origin would enter the
// camera's transform. Out of the flow, with no pose that sets its members, it is placed by its
// own transform alone, and may be the group.
TEST(ViewGroup, AViewGroupInAContainersFlowIsRefused) {
  struct Case {
    const char* name;
    bool grid;
    int in_flow;  // -1: no LayoutItem
    bool posed;   // a pose sets its item's members
    bool refused;
  };
  for (const Case& c : {Case{"an implicit flex item", false, -1, false, true},
                        Case{"an implicit grid item", true, -1, false, true},
                        Case{"a stated item in flow", false, 1, false, true},
                        Case{"out of the flow", true, 0, false, false},
                        Case{"out of a flex container's flow, in_flow false stated", false, 0, false, false},
                        Case{"out of the flow, set by a pose", false, 0, true, true}}) {
    SCOPED_TRACE(c.name);
    Package s;
    const std::uint32_t span = s.frames(2);
    s.t().root = span;
    S::NodeKindUnion k;
    if (c.grid)
      k.Set(S::GridContainerT{});
    else
      k.Set(S::FlexContainerT{});
    const std::uint32_t container = s.add(std::move(k), 0, c.grid ? "Grid" : "Flex");
    const std::uint32_t mark = s.group(container);
    s.pkg->composition->view_group = mark;
    s.path(mark, unit_square());
    if (c.in_flow >= 0) {
      auto item = std::make_unique<S::LayoutItemT>();
      item->in_flow = c.in_flow == 1;
      s.pkg->composition->nodes[mark]->layout_item = std::move(item);
    }
    if (c.posed) {
      auto pose = std::make_unique<S::LayoutPoseT>();
      pose->node = container;
      pose->interval = span;
      auto set = std::make_unique<S::LayoutSetT>();
      set->node = mark;
      S::LayoutItemT in_flow;  // in_flow (field 0) set to true from the pose on
      set->state.Set(std::move(in_flow));
      set->fields = {0};
      pose->sets.push_back(std::move(set));
      s.pkg->composition->layout_poses.push_back(std::move(pose));
    }
    ir::Diagnostics d;
    const bool ok = validate_expressions(s.pack(), d);
    const std::string all = messages(d);
    if (!c.refused) {
      EXPECT_TRUE(ok) << all;
      EXPECT_EQ(all.find("Composition.view_group"), std::string::npos) << all;
      continue;
    }
    EXPECT_FALSE(ok);
    EXPECT_NE(all.find("PACKAGE_INVALID: Composition.view_group: "), std::string::npos) << all;
    EXPECT_NE(all.find(c.posed ? "a layout pose sets its item" : "is an item of a layout container"), std::string::npos)
        << all;
  }
}

// A node that holds the view group (an ancestor of it) is under the layout clause as the group is:
// the layout stage measures a Group item as one box over its subtree, under each node's constant
// base transform (layout_items.cpp), so the camera's scale and turn would enter the item's extent
// and its siblings' boxes. Refused: a holder that is an in-flow item (stated, or a container's
// child with no LayoutItem), one a pose sets in, one with a layout box or travel row. Out of the
// flow and set by no pose, it is accepted; and the remedy as the refusal words it validates.
TEST(ViewGroup, ANodeThatHoldsTheGroupIsNoLayoutItem) {
  struct Case {
    const char* name;
    int depth;    // levels between the item and the group: 0, the group the item's child
    int in_flow;  // the item's LayoutItem: -1 none, 0 out of flow, 1 in flow
    std::function<void(Package&, std::uint32_t container, std::uint32_t item, std::uint32_t mark)> more;
    const char* message;  // a part of the refusal; empty: accepted
  };
  const auto none = [](Package&, std::uint32_t, std::uint32_t, std::uint32_t) {};
  const std::vector<Case> cases = {
      {"an in-flow item by default", 0, -1, none,
       "Group (node 2), which holds the view group Group (node 3), is an in-flow item of Flex (node 1): the item's "
       "box would be measured through the camera. Take the view group out of the item, or take the item out of "
       "the flow (LayoutItem.in_flow false, set by no layout pose)"},
      {"an in-flow item stated", 0, 1, none,
       "Group (node 2), which holds the view group Group (node 3), is an in-flow item of Flex (node 1)"},
      // The item a Group whose child Group holds the view group: the walk goes past the direct parent.
      {"the item's child holds the group", 1, -1, none,
       "Group (node 2), which holds the view group Group (node 4), is an in-flow item of Flex (node 1)"},
      {"out of the flow", 0, 0, none, ""},
      {"out of the flow, a pose sets it",
       0, 0,
       [](Package& s, std::uint32_t container, std::uint32_t item, std::uint32_t) {
         auto pose = std::make_unique<S::LayoutPoseT>();
         pose->node = container;
         pose->interval = s.t().root;
         auto set = std::make_unique<S::LayoutSetT>();
         set->node = item;
         S::LayoutItemT in_flow;
         set->state.Set(std::move(in_flow));
         set->fields = {0};
         pose->sets.push_back(std::move(set));
         s.pkg->composition->layout_poses.push_back(std::move(pose));
       },
       "Group (node 2), which holds the view group Group (node 3), is set by a layout pose "
       "(Composition.layout_poses[0]) as an item of Flex (node 1): the item's box would be measured through the "
       "camera. Remove the pose\n"},
      // Its remedy as worded: the pose removed, the item stays out of the flow and validates.
      {"out of the flow, the pose removed", 0, 0, none, ""},
      {"out of the flow, a layout box",
       0, 0, [](Package& s, std::uint32_t, std::uint32_t item, std::uint32_t) { box(s, item); },
       "Group (node 2), which holds the view group Group (node 3), has a layout box"},
      {"out of the flow, a layout travel",
       0, 0, [](Package& s, std::uint32_t, std::uint32_t item, std::uint32_t) { travel(s, item); },
       "Group (node 2), which holds the view group Group (node 3), has a layout travel"},
      {"the remedy: the view group taken out of the item", 0, -1,
       [](Package& s, std::uint32_t, std::uint32_t, std::uint32_t mark) {
         s.pkg->composition->nodes[mark]->parent = 0;
       },
       ""},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    Package s;
    s.t().root = s.frames(2);
    S::NodeKindUnion k;
    k.Set(S::FlexContainerT{});
    const std::uint32_t container = s.add(std::move(k), 0, "Flex");  // 1
    const std::uint32_t item = s.group(container);                    // 2
    std::uint32_t at = item;
    for (int d = 0; d < c.depth; ++d) at = s.group(at);
    const std::uint32_t mark = s.group(at);
    s.pkg->composition->view_group = mark;
    s.path(mark, unit_square());
    if (c.in_flow >= 0) {
      auto li = std::make_unique<S::LayoutItemT>();
      li->in_flow = c.in_flow == 1;
      s.pkg->composition->nodes[item]->layout_item = std::move(li);
    }
    c.more(s, container, item, mark);
    ir::Diagnostics d;
    const bool ok = validate_expressions(s.pack(), d);
    const std::string all = messages(d);
    if (!*c.message) {
      EXPECT_TRUE(ok) << all;
      continue;
    }
    EXPECT_FALSE(ok);
    EXPECT_NE(all.find(std::string("PACKAGE_INVALID: Composition.view_group: ") + c.message), std::string::npos)
        << all;
  }
}

// A container that holds the view group through an out-of-flow child: a root container (under no
// other) is no item and has no row, and the out-of-flow subtree is neither measured nor boxed, so it
// validates (a flex laying out fixed-to-frame items beside the camera's group). Nested as an in-flow
// item of an outer container, it holds the group and is an in-flow item, so it is refused.
TEST(ViewGroup, AContainerThatHoldsTheGroupOutOfItsFlow) {
  for (const bool nested : {false, true}) {
    SCOPED_TRACE(nested ? "nested in an outer container's flow" : "a root container");
    Package s;
    s.t().root = s.frames(2);
    std::uint32_t parent = 0;
    if (nested) {
      S::NodeKindUnion outer;
      outer.Set(S::FlexContainerT{});
      parent = s.add(std::move(outer), 0, "Outer");  // 1
    }
    S::NodeKindUnion k;
    k.Set(S::FlexContainerT{});
    const std::uint32_t flex = s.add(std::move(k), parent, "Flex");
    s.path(flex, unit_square());  // an in-flow item beside the group
    const std::uint32_t mark = s.group(flex);
    auto li = std::make_unique<S::LayoutItemT>();
    li->in_flow = false;
    s.pkg->composition->nodes[mark]->layout_item = std::move(li);
    s.pkg->composition->view_group = mark;
    s.path(mark, unit_square());
    ir::Diagnostics d;
    const bool ok = validate_expressions(s.pack(), d);
    const std::string all = messages(d);
    if (!nested) {
      EXPECT_TRUE(ok) << all;
      continue;
    }
    // Conservative (V8): the stage solves the nested container's box from its in-flow items alone,
    // so its rows do not depend on the camera; refused as a node that holds the group in a flow.
    EXPECT_FALSE(ok);
    EXPECT_NE(all.find("PACKAGE_INVALID: Composition.view_group: Flex (node 2), which holds the view group Group "
                       "(node 4), is an in-flow item of Outer (node 1)"),
              std::string::npos)
        << all;
  }
}

// No layout pose is on the view group or a node that holds it, nor names one in its sets (C3: a
// pose sets a node when it is on that node or one of its sets names it). A root container holding
// the group out of its flow, posed in any way, is refused, naming the pose and the node: its own
// direction set, a re-layout with no sets, a set of an in-flow sibling's item. With the pose
// removed it validates; so does a pose on a container that neither holds the group nor lies under
// it.
TEST(ViewGroup, NoPoseIsOnANodeThatHoldsTheGroup) {
  enum class Case { OwnSet, NoSets, SiblingSet, Unposed, ContainerApart };
  for (const Case c : {Case::OwnSet, Case::NoSets, Case::SiblingSet, Case::Unposed, Case::ContainerApart}) {
    SCOPED_TRACE(c == Case::OwnSet       ? "a set of the holding container's direction"
                 : c == Case::NoSets     ? "a re-layout of the holding container, no sets"
                 : c == Case::SiblingSet ? "a set of an in-flow sibling's item"
                 : c == Case::Unposed    ? "the pose removed"
                                         : "a pose on a container apart");
    Package s;
    const std::uint32_t span = s.frames(2);
    s.t().root = span;
    const std::uint32_t outer = s.group();  // 1: an ordinary group
    S::NodeKindUnion k;
    k.Set(S::FlexContainerT{});
    const std::uint32_t flex = s.add(std::move(k), outer, "Flex");  // 2
    const std::uint32_t sibling = s.path(flex, unit_square());      // 3: an in-flow item beside the group
    const std::uint32_t mark = s.group(flex);                       // 4
    auto li = std::make_unique<S::LayoutItemT>();
    li->in_flow = false;
    s.pkg->composition->nodes[mark]->layout_item = std::move(li);
    s.pkg->composition->view_group = mark;
    s.path(mark, unit_square());  // 5
    S::NodeKindUnion k2;
    k2.Set(S::FlexContainerT{});
    const std::uint32_t apart = s.add(std::move(k2), 0, "Apart");  // 6
    s.path(apart, unit_square());                                  // 7
    if (c != Case::Unposed) {
      auto pose = std::make_unique<S::LayoutPoseT>();
      pose->node = c == Case::ContainerApart ? apart : flex;
      pose->interval = span;
      if (c == Case::OwnSet || c == Case::ContainerApart) {
        auto set = std::make_unique<S::LayoutSetT>();
        set->node = pose->node;
        S::FlexContainerT column;
        column.direction = S::FlexDirection::Column;
        set->state.Set(std::move(column));
        set->fields = {0};  // direction
        pose->sets.push_back(std::move(set));
      } else if (c == Case::SiblingSet) {
        auto set = std::make_unique<S::LayoutSetT>();
        set->node = sibling;
        S::LayoutItemT grow;
        grow.grow = 2;
        set->state.Set(std::move(grow));
        set->fields = {2};  // grow
        pose->sets.push_back(std::move(set));
      }
      s.pkg->composition->layout_poses.push_back(std::move(pose));
    }
    ir::Diagnostics d;
    const bool ok = validate_expressions(s.pack(), d);
    const std::string all = messages(d);
    if (c == Case::Unposed || c == Case::ContainerApart) {
      EXPECT_TRUE(ok) << all;
      continue;
    }
    EXPECT_FALSE(ok);
    EXPECT_NE(all.find("PACKAGE_INVALID: Composition.view_group: Composition.layout_poses[0] is on Flex (node 2), "
                       "which holds the view group Group (node 4): a layout pose cannot be on the view group or a "
                       "node that holds it. Remove the pose\n"),
              std::string::npos)
        << all;
    std::size_t reported = 0;  // the pose once
    for (std::size_t at = all.find("Composition.layout_poses[0]"); at != std::string::npos;
         at = all.find("Composition.layout_poses[0]", at + 1))
      ++reported;
    EXPECT_EQ(reported, 1u) << all;
  }
}

// The camera turns its content in the frame's plane, by Angle: the group and every node that holds
// it have no Rotation but the constant identity (absent, or a constant whose matrix the evaluator
// computes as exactly the identity: (0, 0, 0, 1) or (0, 0, 0, -1), properties.cpp unit_quaternion
// and scene.cpp local_transform). Any other Rotation (a constant turn, one about Z included; a
// clip or a spring on its track, the identity throughout included; an expression, a read or a
// runtime input) is refused: a draw goes through the 2D rows of its world transform (scene.cpp
// affine2), so a tilt would couple the content's z into the frame while nothing computed below the
// group (its scene map, framed reads, warp captures) sees it. Content under the group keeps any
// Rotation.
TEST(ViewGroup, TheGroupAndItsHoldersHaveNoRotationButTheIdentity) {
  struct Case {
    const char* name;
    /// Sets up the camera on `mark` (node 2) under `holder` (node 1), content `inside` (node 3).
    std::function<void(Package&, std::uint32_t holder, std::uint32_t mark, std::uint32_t inside, std::uint32_t span)>
        make;
    const char* message;  // a part of the refusal; empty: accepted
  };
  const double h = std::sqrt(0.5);
  const std::vector<Case> cases = {
      {"no Rotation", [](Package&, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t) {}, ""},
      {"a constant identity",
       [](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t) {
         s.base(mark, P::Rotation, constant({0, 0, 0, 1}));
       },
       ""},
      {"a constant identity of the other sign",
       [](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t) {
         s.base(mark, P::Rotation, constant({0, 0, 0, -1}));
       },
       ""},
      {"turned by Angle, animated",
       [](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t span) {
         s.tween(mark, P::Angle, span, constant({0}), constant({1.1}));
       },
       ""},
      {"content under it with a z translation and a 3D turn",
       [=](Package& s, std::uint32_t, std::uint32_t, std::uint32_t inside, std::uint32_t span) {
         s.base(inside, P::Translation, constant({0, 0, 2}));
         s.tween(inside, P::Rotation, span, constant({0, 0, 0, 1}), constant({h, 0, 0, h}));
       },
       ""},
      {"a constant tilt",
       [=](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t) {
         s.base(mark, P::Rotation, constant({h, 0, 0, h}));
       },
       "Group (node 2) has a Rotation other than the constant identity (a constant ("},
      {"a constant turn about Z",
       [](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t) {
         s.base(mark, P::Rotation, constant({0, 0, std::sin(0.15), std::cos(0.15)}));
       },
       "Group (node 2) has a Rotation other than the constant identity (a constant ("},
      {"an unnormalized identity",
       [](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t) {
         s.base(mark, P::Rotation, constant({0, 0, 0, 2}));
       },
       "Group (node 2) has a Rotation other than the constant identity (a constant ("},
      {"a tweened tilt",
       [=](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t span) {
         s.tween(mark, P::Rotation, span, constant({0, 0, 0, 1}), constant({0, h, 0, h}));
       },
       "Group (node 2) has a Rotation other than the constant identity (a track of clips on it)"},
      {"an animated identity throughout",
       [](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t span) {
         s.tween(mark, P::Rotation, span, constant({0, 0, 0, 1}), constant({0, 0, 0, 1}));
       },
       "Group (node 2) has a Rotation other than the constant identity (a track of clips on it)"},
      {"a runtime input",
       [](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t) {
         const E tilt = s.slider("tilt"), zero = s.b.constant(0.0), one = s.b.constant(1.0);
         s.base(mark, P::Rotation, expr({tilt.id, zero.id, zero.id, one.id}));
       },
       "Group (node 2) has a Rotation other than the constant identity (an expression)"},
      {"an expression of constants",
       [](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t) {
         const E zero = s.b.constant(0.0), one = s.b.constant(1.0);
         s.base(mark, P::Rotation, expr({zero.id, zero.id, zero.id, one.id}));
       },
       "Group (node 2) has a Rotation other than the constant identity (an expression)"},
      {"a holder tilted",
       [=](Package& s, std::uint32_t holder, std::uint32_t, std::uint32_t, std::uint32_t) {
         s.base(holder, P::Rotation, constant({h, 0, 0, h}));
       },
       "Group (node 1), which holds the view group Group (node 2), has a Rotation other than the constant "
       "identity (a constant ("},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    Package s;
    const std::uint32_t span = s.frames(4);
    s.t().root = span;
    const std::uint32_t holder = s.group();      // 1
    const std::uint32_t mark = s.group(holder);  // 2
    s.pkg->composition->view_group = mark;
    const std::uint32_t inside = s.path(mark, unit_square());  // 3
    c.make(s, holder, mark, inside, span);
    ir::Diagnostics d;
    const bool ok = validate_expressions(s.pack(), d);
    const std::string all = messages(d);
    if (!*c.message) {
      EXPECT_TRUE(ok) << all;
      continue;
    }
    EXPECT_FALSE(ok);
    EXPECT_NE(all.find(std::string("PACKAGE_INVALID: Composition.view_group: ") + c.message), std::string::npos)
        << all;
    EXPECT_NE(all.find("the camera would be tilted out of the frame's plane. Turn the camera with Angle, and leave "
                       "Rotation unset"),
              std::string::npos)
        << all;
  }
}

// The remedy as the refusal words it, applied to a camera turned by a Rotation about Z: the same
// turn by Angle, Rotation unset, validates and builds.
TEST(ViewGroup, ACameraTurnedByAngleInsteadOfRotationBuilds) {
  for (const bool remedied : {false, true}) {
    SCOPED_TRACE(remedied ? "by Angle" : "by Rotation");
    Package s;
    s.t().root = s.frames(4);
    const std::uint32_t mark = s.group();
    s.pkg->composition->view_group = mark;
    s.path(mark, unit_square());
    if (remedied)
      s.base(mark, P::Angle, constant({0.3}));
    else
      s.base(mark, P::Rotation, constant({0, 0, std::sin(0.15), std::cos(0.15)}));
    ir::Diagnostics d;
    EXPECT_EQ(validate_expressions(s.pack(), d), remedied) << messages(d);
    if (remedied) EXPECT_TRUE(build(s)) << "builds";
  }
}

// ------------------------------------------------------------------ reads of the group's content

struct ReadCase {
  const char* name;
  /// Adds the read to `s` (mark: the view group; a, b: paths under it, a in a group `inner`;
  /// hud: a path beside the group); returns its expression, which places b, or nothing when the
  /// case places what it reads itself.
  std::function<void(Package&, std::uint32_t mark, std::uint32_t inner, std::uint32_t a, std::uint32_t b,
                     std::uint32_t hud)>
      make;
  const char* message;  // a part of the refusal; empty: accepted
};

E add_read(Package& s, std::uint32_t node, S::ReadChannel channel, std::uint32_t component, std::uint32_t frame,
           S::PropertyId property = P::Translation) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = property;
  r->component = component;
  r->frame = frame;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

void place(Package& s, std::uint32_t node, E x) {
  const E zero = s.b.constant(0.0);
  s.base(node, P::Translation, expr({x.id, zero.id, zero.id}));
}

// A World or box read of the view group or of anything under it answers at the group or below it:
// unframed, or framed above the group, its value holds the camera's transform, which moves what it
// places a second time (and through a tracker outside the group, whatever reads that). Refused,
// naming the read, its frame and the node it reads; a Property read, a read of a node outside the
// group, and a package with no view group are left alone.
TEST(ViewGroup, AReadOfTheGroupsContentIsFramedAtTheGroupOrBelow) {
  using C = S::ReadChannel;
  constexpr std::uint32_t kWorld = 0xFFFFFFFFu;
  const std::vector<ReadCase> cases = {
      {"framed at the group",
       [](Package& s, std::uint32_t mark, std::uint32_t, std::uint32_t a, std::uint32_t b, std::uint32_t) {
         place(s, b, add_read(s, a, C::World, 12, mark));
       },
       ""},
      {"framed below the group",
       [](Package& s, std::uint32_t, std::uint32_t inner, std::uint32_t a, std::uint32_t b, std::uint32_t) {
         place(s, b, add_read(s, a, C::PointsBox, 3, inner));
       },
       ""},
      {"a box of the group in its own frame",
       [](Package& s, std::uint32_t mark, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t hud) {
         place(s, hud, add_read(s, mark, C::AnchorBox, 0, mark));
       },
       ""},
      {"the group's own stroke scale, a Property read",
       [](Package& s, std::uint32_t mark, std::uint32_t, std::uint32_t, std::uint32_t b, std::uint32_t) {
         const E k = add_read(s, mark, C::Property, 0, kWorld, P::StrokeScale);
         s.base(b, P::StrokeWidth, expr({(k * 0.04).id}));
       },
       ""},
      {"a node beside the group, unframed",
       [](Package& s, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t b, std::uint32_t hud) {
         place(s, b, add_read(s, hud, C::World, 12, kWorld));
       },
       ""},
      {"a node beside the group, framed at the root",
       [](Package& s, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t b, std::uint32_t hud) {
         place(s, b, add_read(s, hud, C::PointsBox, 0, 0));
       },
       ""},
      {"unframed",
       [](Package& s, std::uint32_t, std::uint32_t, std::uint32_t a, std::uint32_t b, std::uint32_t) {
         place(s, b, add_read(s, a, C::World, 12, kWorld));
       },
       "Composition.reads[0]: a World read of Path (node 4) is unframed"},
      {"framed at the root, above the group",
       [](Package& s, std::uint32_t, std::uint32_t, std::uint32_t a, std::uint32_t b, std::uint32_t) {
         place(s, b, add_read(s, a, C::World, 12, 0));
       },
       "Composition.reads[0]: a World read of Path (node 4) is framed at Scene (node 0), which is not the view group Group[view] (node 1) or under it"},
      {"a box of the group itself, unframed",
       [](Package& s, std::uint32_t mark, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t hud) {
         place(s, hud, add_read(s, mark, C::PointsBox, 0, kWorld));
       },
       "Composition.reads[0]: a PointsBox read of Group[view] (node 1) is unframed"},
      // A box of a node that holds the group (an ancestor of it) takes in the camera's content,
      // whatever its frame; a World read of it does not.
      {"an AnchorBox of an ancestor of the group",
       [](Package& s, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t) {
         const std::uint32_t apart = s.path(0, unit_square());  // a root of its own: not in the box it reads
         s.pkg->composition->nodes[apart]->parent = -1;
         place(s, apart, add_read(s, 0, C::AnchorBox, 0, kWorld));
       },
       "Composition.reads[0]: an AnchorBox read of Scene (node 0), which holds the view group Group[view] (node 1)"},
      {"a PointsBox of an ancestor of the group, in its own frame",
       [](Package& s, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t) {
         const std::uint32_t apart = s.path(0, unit_square());
         s.pkg->composition->nodes[apart]->parent = -1;
         place(s, apart, add_read(s, 0, C::PointsBox, 3, 0));
       },
       "Composition.reads[0]: a PointsBox read of Scene (node 0), which holds the view group Group[view] (node 1)"},
      {"a World read of an ancestor of the group",
       [](Package& s, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t) {
         const std::uint32_t apart = s.path(0, unit_square());
         s.pkg->composition->nodes[apart]->parent = -1;
         place(s, apart, add_read(s, 0, C::World, 12, kWorld));
       },
       ""},
      {"unframed, through a tracker beside the group",
       [](Package& s, std::uint32_t, std::uint32_t, std::uint32_t a, std::uint32_t b, std::uint32_t) {
         S::NodeKindUnion k;
         k.Set(S::TrackerT{});
         const std::uint32_t tracker = s.add(std::move(k), 0, "ValueTracker");
         const E x = add_read(s, a, C::World, 12, kWorld), zero = s.b.constant(0.0);
         s.base(tracker, P::Value, expr({x.id, zero.id}));
         place(s, b, add_read(s, tracker, C::Property, 0, kWorld, P::Value));
       },
       "Composition.reads[0]: a World read of Path (node 4) is unframed"},
  };
  for (const bool marked : {true, false}) {
    for (const ReadCase& c : cases) {
      SCOPED_TRACE(std::string(c.name) + (marked ? "" : ", with no view group"));
      Package s;
      s.t().root = s.frames(2);
      const std::uint32_t mark = s.group();  // node 1
      s.pkg->composition->nodes[mark]->key = "view";
      if (marked) s.pkg->composition->view_group = mark;
      s.base(mark, P::Scale, constant({2, 2, 1}));
      const std::uint32_t inner = s.group(mark);        // 2
      const std::uint32_t b = s.path(mark, unit_square());  // 3
      const std::uint32_t a = s.path(inner, unit_square());  // 4
      const std::uint32_t hud = s.path(0, unit_square());    // 5
      ASSERT_EQ(a, 4u);
      c.make(s, mark, inner, a, b, hud);
      ir::Diagnostics d;
      const bool ok = validate_expressions(s.pack(), d);
      const std::string all = messages(d);
      if (!marked || !*c.message) {
        EXPECT_TRUE(ok) << all;
        continue;
      }
      EXPECT_FALSE(ok);
      EXPECT_NE(all.find("PACKAGE_INVALID: Composition.view_group: "), std::string::npos) << all;
      EXPECT_NE(all.find(c.message), std::string::npos) << all;
    }
  }
}

// ------------------------------------------------------------------ morphs and the group

/// A morph under `parent` from `source` to `target` over `interval`.
std::uint32_t morph(Package& s, std::uint32_t parent, std::uint32_t source, std::uint32_t target,
                    std::uint32_t interval) {
  S::MorphT m;
  m.source = source;
  m.target = target;
  m.interval = interval;
  S::Path2DT p;
  p.source.Set(std::move(m));
  S::NodeKindUnion k;
  k.Set(std::move(p));
  return s.add(std::move(k), parent, "Morph");
}

// A Morph, its source and its target are all under the view group or none of them is (main's
// ruling, closed by default): an endpoint reaches the morph's parent space through the transforms
// between them, which hold the camera when the two are on either side of it. Each morph is checked
// against its own endpoints, so a chain is checked link by link. MORPH_ENDPOINT, naming the morph,
// the endpoints on the wrong side and the group, with the remedy.
TEST(ViewGroup, AMorphAndItsEndpointsAreOnOneSideOfTheGroup) {
  struct Case {
    const char* name;
    /// Adds the morph and its endpoints under the root (0) and the view group (`mark`, node 1).
    std::function<void(Package&, std::uint32_t mark, std::uint32_t first, std::uint32_t second)> make;
    const char* message;  // a part of the refusal; empty: accepted
  };
  auto sq = [](Package& s, std::uint32_t parent) { return s.path(parent, unit_square()); };
  const std::vector<Case> cases = {
      {"all three under the group",
       [&](Package& s, std::uint32_t mark, std::uint32_t, std::uint32_t second) {
         const std::uint32_t source = sq(s, mark);
         const std::uint32_t target = sq(s, s.group(mark));
         morph(s, mark, source, target, second);
       },
       ""},
      {"none of them under the group",
       [&](Package& s, std::uint32_t, std::uint32_t, std::uint32_t second) {
         const std::uint32_t source = sq(s, 0);
         const std::uint32_t target = sq(s, 0);
         morph(s, 0, source, target, second);
       },
       ""},
      {"the endpoints on opposite sides",
       [&](Package& s, std::uint32_t mark, std::uint32_t, std::uint32_t second) {
         const std::uint32_t source = sq(s, mark);  // 2
         const std::uint32_t target = sq(s, 0);     // 3
         morph(s, 0, source, target, second);       // 4
       },
       "Morph (node 4) lies outside the view group Group (node 1), its source Path (node 2) lies under it, and its target "
       "Path (node 3) lies outside it"},
      {"a morph under the group, an endpoint outside it",
       [&](Package& s, std::uint32_t mark, std::uint32_t, std::uint32_t second) {
         const std::uint32_t source = sq(s, mark);
         const std::uint32_t target = sq(s, 0);
         morph(s, mark, source, target, second);
       },
       "Morph (node 4) lies under the view group Group (node 1), its source Path (node 2) lies under it, and its target "
       "Path (node 3) lies outside it: a morph reaches its endpoints through the transforms between them, which would "
       "hold the camera on one side and not the other."},
      {"a morph outside the group, both endpoints under it",
       [&](Package& s, std::uint32_t mark, std::uint32_t, std::uint32_t second) {
         const std::uint32_t source = sq(s, mark);
         const std::uint32_t target = sq(s, mark);
         morph(s, 0, source, target, second);
       },
       "Morph (node 4) lies outside the view group Group (node 1), its source Path (node 2) lies under it, and its target "
       "Path (node 3) lies under it"},
      {"a path that holds the group as an endpoint",
       [&](Package& s, std::uint32_t, std::uint32_t, std::uint32_t second) {
         const std::uint32_t holder = sq(s, 0);                         // 2
         s.pkg->composition->view_group = s.group(holder);              // 3
         const std::uint32_t target = sq(s, 0);                         // 4
         morph(s, 0, holder, target, second);                           // 5
       },
       "Morph (node 5) lies outside the view group Group (node 3), its source Path (node 2) holds it, and its target "
       "Path (node 4) lies outside it: a morph's endpoint does not hold the view group."},
      {"a chain whose held morph is on the other side",
       [&](Package& s, std::uint32_t mark, std::uint32_t first, std::uint32_t second) {
         const std::uint32_t source = sq(s, 0);                         // 2
         const std::uint32_t target = sq(s, 0);                         // 3
         const std::uint32_t held = morph(s, 0, source, target, first);  // 4, all outside: accepted
         const std::uint32_t next = sq(s, mark);                        // 5
         morph(s, mark, held, next, second);                            // 6
       },
       "Morph (node 6) lies under the view group Group (node 1), its source Morph (node 4) lies outside it, and its "
       "target Path (node 5) lies under it"},
  };
  for (const bool marked : {true, false})
    for (const Case& c : cases) {
      SCOPED_TRACE(std::string(c.name) + (marked ? "" : ", with no view group"));
      Package s;
      const std::uint32_t first = s.frames(5), second = s.frames(5);
      s.t().root = s.seq({first, second});
      const std::uint32_t mark = s.group();  // node 1
      if (marked) s.pkg->composition->view_group = mark;
      c.make(s, mark, first, second);
      if (!marked) s.pkg->composition->view_group = 0xFFFFFFFFu;
      ir::Diagnostics d;
      const bool ok = validate_expressions(s.pack(), d);
      const std::string all = messages(d);
      if (!marked || !*c.message) {
        EXPECT_TRUE(ok) << all;
        continue;
      }
      EXPECT_FALSE(ok);
      EXPECT_NE(all.find(std::string("MORPH_ENDPOINT: Composition.view_group: ") + c.message), std::string::npos)
          << all;
      EXPECT_NE(all.find("Put the morph and both endpoints on one side of the view group: all three under it, or none "
                         "of them under it and neither endpoint holding it"),
                std::string::npos)
          << all;
    }
}

// A Morph node may hold the group: with both endpoints outside it, it is on their side (none of the
// three under the group, neither endpoint holding it) and validates; with an endpoint under the
// group it is refused, its own place stated as holding the group.
TEST(ViewGroup, AMorphThatHoldsTheGroupIsOnTheOutside) {
  for (const bool under : {false, true}) {
    SCOPED_TRACE(under ? "an endpoint under the group" : "both endpoints outside");
    Package s;
    const std::uint32_t span = s.frames(5);
    s.t().root = span;
    const std::uint32_t source = s.path(0, unit_square());  // 1
    const std::uint32_t target = s.path(0, unit_square());  // 2
    const std::uint32_t m = morph(s, 0, source, target, span);  // 3
    const std::uint32_t mark = s.group(m);                      // 4
    s.pkg->composition->view_group = mark;
    s.path(mark, unit_square());  // 5
    if (under) {
      const std::uint32_t inside = s.path(mark, unit_square());  // 6
      s.pkg->composition->nodes[m]->kind.AsPath2D()->source.AsMorph()->target = inside;
    }
    ir::Diagnostics d;
    const bool ok = validate_expressions(s.pack(), d);
    const std::string all = messages(d);
    if (!under) {
      EXPECT_TRUE(ok) << all;
      continue;
    }
    EXPECT_FALSE(ok);
    EXPECT_NE(all.find("MORPH_ENDPOINT: Composition.view_group: Morph (node 3) holds the view group Group (node 4), its "
                       "source Path (node 1) lies outside it, and its target Path (node 6) lies under it: a morph "
                       "reaches its endpoints through the transforms between them"),
              std::string::npos)
        << all;
  }
}

// The remedy as the refusal and MORPH_ENDPOINT's fix word it, applied to a morph under the group
// whose target is outside it: the morph and both endpoints all under the view group, or all
// outside it, and the package validates.
/// An avoidance choice under the view group reads what the layout stage reads for it: the transforms
/// below the group and the group's and its holders' inherited Visible and Opacity, never what places
/// the group or a node that holds it (the stage composes below the group). So a camera driven by a
/// runtime input leaves the choice a build-time one, for a path or a curve, as avoider or obstacle (the
/// stage samples a curve obstacle's footprint below the group, at a tolerance taken there, not through
/// the camera: V8's range.cpp curve_chords with world(m, group); a curve avoider's own box is the stage's
/// to take or refuse, and its binding times are what this check states);
/// a slider below the group, on a curve's points, or on the group's presence is still refused, naming
/// it; a chain that does not start below the group (an avoider beside it under its holder) still reads
/// the holder's transform; and without a view group the same group's transform is read.
TEST(ViewGroup, AnAvoidanceChoiceUnderTheGroupReadsNoCameraButItsPresence) {
  struct Case {
    const char* name;
    bool curve_avoider, curve_obstacle;
    std::function<void(Package&, std::uint32_t holder, std::uint32_t mark, std::uint32_t sub, std::uint32_t obstacle,
                       E pan)>
        drive;
    const char* refusal;  // empty: validates
  };
  const auto zero = [](Package& s) { return s.b.constant(0.0); };
  const std::vector<Case> cases = {
      {"the camera's translation", false, false,
       [&](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t, E pan) {
         s.base(mark, P::Translation, expr({pan.id, zero(s).id, zero(s).id}));
       },
       ""},
      {"the camera's scale and angle", false, false,
       [&](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t, E pan) {
         const E k = pan + 1.0;
         s.base(mark, P::Scale, expr({k.id, k.id, s.b.constant(1.0).id}));
         s.base(mark, P::Angle, expr({pan.id}));
       },
       ""},
      {"a holder's translation", false, false,
       [&](Package& s, std::uint32_t holder, std::uint32_t, std::uint32_t, std::uint32_t, E pan) {
         s.base(holder, P::Translation, expr({pan.id, zero(s).id, zero(s).id}));
       },
       ""},
      {"the camera's translation and scale, with a curve obstacle", false, true,
       [&](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t, E pan) {
         const E k = pan + 1.0;
         s.base(mark, P::Translation, expr({pan.id, zero(s).id, zero(s).id}));
         s.base(mark, P::Scale, expr({k.id, k.id, s.b.constant(1.0).id}));
       },
       ""},
      {"the camera, with a curve avoider", true, false,
       [&](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t, E pan) {
         s.base(mark, P::Translation, expr({pan.id, zero(s).id, zero(s).id}));
       },
       ""},
      {"a group below the camera, above both", false, false,
       [&](Package& s, std::uint32_t, std::uint32_t, std::uint32_t sub, std::uint32_t, E pan) {
         s.base(sub, P::Translation, expr({pan.id, zero(s).id, zero(s).id}));
       },
       "the translation of Group (node 3), an ancestor of the node, which depends on runtime input 'pan'"},
      {"the obstacle's own translation", false, false,
       [&](Package& s, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t obstacle, E pan) {
         s.base(obstacle, P::Translation, expr({pan.id, zero(s).id, zero(s).id}));
       },
       "the translation of its obstacle"},
      {"a curve obstacle's points", false, true,
       [&](Package& s, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t obstacle, E pan) {
         auto& c = *s.pkg->composition->nodes[obstacle]->kind.AsPath2D()->source.AsParametricCurve();
         c.x = (s.b.param(0) + pan).id;
       },
       "the geometry of its obstacle"},
      {"the camera's visible", false, false,
       [&](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t, E pan) {
         s.base(mark, P::Visible, expr({pan.id}));
       },
       "the visible of Group (node 2)"},
      {"the camera's opacity", false, false,
       [&](Package& s, std::uint32_t, std::uint32_t mark, std::uint32_t, std::uint32_t, E pan) {
         s.base(mark, P::Opacity, expr({pan.id}));
       },
       "the opacity of Group (node 2)"},
      {"a holder's visible", false, false,
       [&](Package& s, std::uint32_t holder, std::uint32_t, std::uint32_t, std::uint32_t, E pan) {
         s.base(holder, P::Visible, expr({pan.id}));
       },
       "the visible of Group (node 1)"},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    Package s;
    s.t().root = s.frames(2);
    const std::uint32_t holder = s.group();       // node 1
    const std::uint32_t mark = s.group(holder);   // node 2
    const std::uint32_t sub = s.group(mark);      // node 3
    s.pkg->composition->view_group = mark;
    const E t = s.b.param(0);
    const auto shape = [&](bool curve) { return curve ? s.curve(sub, t, t * t, 0, 1) : s.path(sub, unit_square()); };
    const std::uint32_t avoider = shape(c.curve_avoider);
    const std::uint32_t obstacle = shape(c.curve_obstacle);
    avoid(s, avoider, {obstacle});
    c.drive(s, holder, mark, sub, obstacle, s.slider("pan"));
    ir::Diagnostics d;
    const bool ok = validate_expressions(s.pack(), d);
    const std::string all = messages(d);
    if (!*c.refusal) {
      EXPECT_TRUE(ok) << all;
      continue;
    }
    EXPECT_FALSE(ok);
    EXPECT_NE(all.find("RUNTIME_INPUT_IN_BAKED_SINK"), std::string::npos) << all;
    EXPECT_NE(all.find("Node.avoid chooses the node's place at build, but it reads "), std::string::npos) << all;
    EXPECT_NE(all.find(c.refusal), std::string::npos) << all;
  }
  {  // a holder of the group that also holds the avoider and its obstacle beside the group: neither chain
     // starts below the group, so the holder's translation places them and is read.
    Package s;
    s.t().root = s.frames(2);
    const std::uint32_t holder = s.group();  // node 1
    const std::uint32_t mark = s.group(holder);
    s.pkg->composition->view_group = mark;
    s.path(mark, unit_square());
    avoid(s, s.path(holder, unit_square()), {s.path(holder, unit_square())});
    const E pan = s.slider("pan");
    s.base(holder, P::Translation, expr({pan.id, s.b.constant(0.0).id, s.b.constant(0.0).id}));
    ir::Diagnostics d;
    EXPECT_FALSE(validate_expressions(s.pack(), d));
    EXPECT_NE(messages(d).find("it reads the translation of Group (node 1), an ancestor of the node, which depends on "
                               "runtime input 'pan'"),
              std::string::npos)
        << messages(d);
  }
  {  // without a view group, the same group's translation is what places the avoider, and is read.
    Package s;
    s.t().root = s.frames(2);
    const std::uint32_t mark = s.group(s.group());
    const std::uint32_t sub = s.group(mark);
    avoid(s, s.path(sub, unit_square()), {s.path(sub, unit_square())});
    const E pan = s.slider("pan");
    s.base(mark, P::Translation, expr({pan.id, s.b.constant(0.0).id, s.b.constant(0.0).id}));
    ir::Diagnostics d;
    EXPECT_FALSE(validate_expressions(s.pack(), d));
    EXPECT_NE(messages(d).find("it reads the translation of Group (node 2), an ancestor of the node, which depends on "
                               "runtime input 'pan'"),
              std::string::npos)
        << messages(d);
  }
}

TEST(ViewGroup, AMorphPutOnOneSideOfTheGroupValidates) {
  enum class Side { AsRefused, AllUnder, AllOutside };
  for (const Side side : {Side::AsRefused, Side::AllUnder, Side::AllOutside}) {
    SCOPED_TRACE(side == Side::AsRefused ? "as refused" : side == Side::AllUnder ? "all under" : "all outside");
    Package s;
    const std::uint32_t span = s.frames(5);
    s.t().root = span;
    const std::uint32_t mark = s.group();
    s.pkg->composition->view_group = mark;
    const std::uint32_t own = side == Side::AllOutside ? 0 : mark;
    const std::uint32_t source = s.path(own, unit_square());
    const std::uint32_t target = s.path(side == Side::AllUnder ? mark : 0, unit_square());
    morph(s, own, source, target, span);
    ir::Diagnostics d;
    EXPECT_EQ(validate_expressions(s.pack(), d), side != Side::AsRefused) << messages(d);
    EXPECT_EQ(d.contains("MORPH_ENDPOINT"), side == Side::AsRefused) << messages(d);
  }
}

// A read whose channel is no channel the schema declares is refused as unknown (read_graph), not
// by the view group's read rules, whether it reads a node that holds the group or one under it.
TEST(ViewGroup, AReadOfAnUnknownChannelIsRefusedAsUnknown) {
  for (const bool holder : {true, false}) {
    SCOPED_TRACE(holder ? "of a node that holds the group" : "of a node under the group");
    Package s;
    s.t().root = s.frames(2);
    const std::uint32_t mark = s.group();
    s.pkg->composition->view_group = mark;
    const std::uint32_t inside = s.path(mark, unit_square());
    const std::uint32_t apart = s.path(0, unit_square());
    s.pkg->composition->nodes[apart]->parent = -1;  // a root of its own
    place(s, apart, add_read(s, holder ? 0 : inside, S::ReadChannel(4), 0, 0xFFFFFFFFu));
    ir::Diagnostics d;
    EXPECT_FALSE(validate_expressions(s.pack(), d));
    const std::string all = messages(d);
    EXPECT_NE(all.find("Composition.reads[0]: an unknown channel"), std::string::npos) << all;
    EXPECT_EQ(all.find("Composition.view_group"), std::string::npos) << all;
  }
}

// A tracker under the group (V3's compile hangs a scene's read trackers at its root) that drives a
// node under it: it builds and renders, the node's draws carrying their scene map.
// Layout containers under the group are admitted with their items, in flow, stated or not: the
// layout stage works in a container's own coordinates and never reads its ancestors, so the
// camera above them leaves every row it bakes alone (V8 holds that property). The group itself,
// and a node that holds it, stays no in-flow item (ANodeThatHoldsTheGroupIsNoLayoutItem).
TEST(ViewGroup, LayoutContainersUnderTheGroupAreAdmittedWithTheirItems) {
  for (const bool grid : {false, true}) {
    SCOPED_TRACE(grid ? "grid" : "flex");
    Package s;
    s.t().root = s.frames(2);
    const std::uint32_t mark = s.group();
    s.pkg->composition->view_group = mark;
    S::NodeKindUnion k;
    if (grid)
      k.Set(S::GridContainerT{});
    else
      k.Set(S::FlexContainerT{});
    const std::uint32_t container = s.add(std::move(k), s.group(mark), grid ? "Grid" : "Flex");
    s.path(container, unit_square());  // an item in flow, its LayoutItem absent
    const std::uint32_t stated = s.path(container, unit_square());
    auto item = std::make_unique<S::LayoutItemT>();
    item->in_flow = true;
    s.pkg->composition->nodes[stated]->layout_item = std::move(item);
    const std::uint32_t inner = s.group(container);  // a group item and its content
    s.path(inner, unit_square());
    ir::Diagnostics d;
    EXPECT_TRUE(validate_expressions(s.pack(), d)) << messages(d);
  }
}

TEST(ViewGroup, ATrackerUnderTheGroupDrivesItsContent) {
  Package s;
  const std::uint32_t span = s.frames(10);
  s.t().root = span;
  const std::uint32_t mark = s.group();
  s.pkg->composition->view_group = mark;
  s.base(mark, P::Scale, constant({2, 2, 1}));
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const std::uint32_t tracker = s.add(std::move(k), mark, "ValueTracker");
  s.tween(tracker, P::Value, span, constant({0, 0}), constant({1.5, 0}));
  auto r = std::make_unique<S::ReadT>();
  r->node = tracker;
  r->channel = S::ReadChannel::Property;
  r->property = P::Value;
  s.pkg->composition->reads.push_back(std::move(r));
  const E x = s.b.read(0), zero = s.b.constant(0.0);
  const std::uint32_t dot = s.path(mark, unit_square());
  s.base(dot, P::FillOpacity, constant({1}));
  s.base(dot, P::StrokeWidth, constant({0}));  // the fill alone
  s.base(dot, P::Translation, expr({x.id, zero.id, zero.id}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (std::int64_t f : {0, 5, 10}) {
    const auto bytes = snapshot_of(*e, f);
    const auto* draws = root(bytes).overlay()->steps()->Get(0)->draws();
    ASSERT_EQ(draws->size(), 1u);
    const S::Draw2D& d = *draws->Get(0);
    ASSERT_NE(d.scene_map(), nullptr);
    EXPECT_EQ(d.scene_map()->m()->Get(4), float(1.5 * double(f) / 10));  // the tracker's value, in scene units
    EXPECT_EQ(d.transform()->m()->Get(4), float(2 * 1.5 * double(f) / 10));
  }
}

// ------------------------------------------------------------------ the member's presence

// Every overlay draw of a node under the group carries its scene map at every frame and shutter
// step, the camera's identity included; a draw outside it carries none.
TEST(ViewGroup, EveryDrawUnderTheGroupCarriesItsSceneMapAndNoOtherDoes) {
  for (const bool moving : {false, true}) {
    SCOPED_TRACE(moving ? "a moving camera" : "the identity camera");
    Package s;
    const std::uint32_t mark = s.group();
    s.pkg->composition->view_group = mark;
    ViewContent c = view_content(s, mark, mark);
    const std::uint32_t hud = s.path(0, unit_square());  // outside the group
    s.base(hud, P::StrokeWidth, constant({0.05}));
    s.base(hud, P::FillOpacity, constant({1}));
    if (moving) s.tween(mark, P::Scale, c.a, constant({1, 1, 1}), constant({3, 3, 1}));
    auto b = build_typeset(s, [&](ir::PackageBuild& pb) { c.glyphs.typeset(pb); });
    ASSERT_TRUE(b);
    auto e = evaluator(*b);
    ASSERT_TRUE(e);
    const std::uint32_t outside = entity_of(*e, hud);
    std::size_t under = 0;
    for (std::int64_t f = 0; f <= e->duration(); f += 3)
      for (std::uint32_t steps : {1u, 4u}) {
        const auto bytes = snapshot_of(*e, f, steps);
        for (const S::OverlayStep* step : *root(bytes).overlay()->steps())
          for (const S::Draw2D* d : *step->draws()) {
            if (d->entity() == outside) {
              EXPECT_EQ(d->scene_map(), nullptr) << "frame " << f;
            } else {
              EXPECT_NE(d->scene_map(), nullptr) << "frame " << f << ", entity " << d->entity();
              ++under;
            }
          }
      }
    EXPECT_GT(under, 100u);
  }
}

// Points already placed (a node right under the group with no transform of its own, as V7's
// float64 writer leaves them) carry the identity: present, not absent.
TEST(ViewGroup, AlreadyPlacedPointsCarryTheIdentity) {
  Package s;
  s.t().root = s.frames(4);
  const std::uint32_t mark = s.group();
  s.pkg->composition->view_group = mark;
  s.base(mark, P::Scale, constant({3, 3, 1}));
  s.base(mark, P::Translation, constant({1, 2, 0}));
  const std::uint32_t placed = s.path(mark, unit_square());
  s.base(placed, P::StrokeWidth, constant({0.05}));
  s.base(placed, P::FillOpacity, constant({1}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const auto* draws = root(bytes).overlay()->steps()->Get(0)->draws();
  ASSERT_EQ(draws->size(), 2u);  // a fill and a stroke
  for (const S::Draw2D* d : *draws) {
    EXPECT_TRUE(is_identity(d->scene_map()));
    const float want[6] = {3, 0, 0, 3, 1, 2};
    EXPECT_EQ(std::memcmp(d->transform()->m()->data(), want, sizeof want), 0);
    const curve::Affine m = curve::scene_map(*d);
    EXPECT_EQ(m, (curve::Affine{1, 0, 0, 1, 0, 0}));
  }
}

// The scene map is the product of the locals below the group, in double, narrowed once; a card's
// draws keep `transform` as theirs and carry none; and the snapshot's validation refuses a scene
// map that is not finite and one on a card's draw.
TEST(ViewGroup, TheSceneMapIsTheProductBelowTheGroupAndACardCarriesNone) {
  Package s;
  s.t().root = s.frames(4);
  const std::uint32_t mark = s.group();
  s.pkg->composition->view_group = mark;
  s.base(mark, P::Scale, constant({0.37, 0.37, 1}));
  s.base(mark, P::Translation, constant({-5.5, 3.25, 0}));
  const std::uint32_t holder = s.group(mark);
  s.base(holder, P::Translation, constant({0.1, 0.2, 0}));
  s.base(holder, P::Scale, constant({3, 3, 1}));
  const std::uint32_t inner = s.path(holder, unit_square());
  s.base(inner, P::Translation, constant({0.3, 0, 0}));
  s.base(inner, P::Scale, constant({0.7, 0.9, 1}));
  s.base(inner, P::FillOpacity, constant({1}));
  s.base(inner, P::StrokeWidth, constant({0}));  // the fill alone
  s.camera();
  const std::uint32_t card = s.group(0, S::Embedding::PlanarInWorld);
  const std::uint32_t on_card = s.path(card, unit_square());
  s.base(on_card, P::FillOpacity, constant({1}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);
  const S::FrameSnapshot& snap = root(bytes);
  const auto* draws = snap.overlay()->steps()->Get(0)->draws();
  ASSERT_EQ(draws->size(), 1u);
  // holder: T(0.1, 0.2) S(3); inner: T(0.3, 0) S(0.7, 0.9). In double: x' = 3 (0.7 x + 0.3) + 0.1.
  const double want[6] = {3 * 0.7, 0, 0, 3 * 0.9, 3 * 0.3 + 0.1, 0.2};
  const float* got = draws->Get(0)->scene_map()->m()->data();
  for (int k = 0; k < 6; ++k) EXPECT_EQ(got[k], float(want[k])) << k;
  ASSERT_EQ(snap.tier1()->cards()->size(), 1u);
  for (const S::Draw2D* d : *snap.tier1()->cards()->Get(0)->draws()) EXPECT_EQ(d->scene_map(), nullptr);

  // The snapshot's validation: a scene map of NaN, and one on a card's draw.
  auto broken = [&](const std::function<void(S::FrameSnapshotT&)>& edit) {
    std::unique_ptr<S::FrameSnapshotT> t(snap.UnPack());
    edit(*t);
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(S::FrameSnapshot::Pack(fbb, t.get()));
    const std::vector<std::uint8_t> out(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    std::string all;
    for (const ir::Diagnostic& x : ir::validate_snapshot(out, 1, ir::producer_snapshot_checks()).items())
      all += x.message + "\n";
    return all;
  };
  const float nan[6] = {std::numeric_limits<float>::quiet_NaN(), 0, 0, 1, 0, 0};
  EXPECT_NE(broken([&](S::FrameSnapshotT& t) {
              t.overlay->steps[0]->draws[0]->scene_map = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(nan));
            }).find("scene_map"),
            std::string::npos);
  EXPECT_NE(broken([&](S::FrameSnapshotT& t) {
              t.tier1->cards[0]->draws[0]->scene_map =
                  std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(kIdentity2));
            }).find("present on a card's draw"),
            std::string::npos);
  EXPECT_EQ(broken([](S::FrameSnapshotT&) {}), "");
}

// ------------------------------------------------------------------ the stroke's test in scene units

// One package whose camera passes through zooms from 1e-3 to 1e3 and positions out to hundreds of
// frame units: a subpath whose ends pass Manim's coincidence test in scene units by about 9% of its
// margin is joined at every frame, and one whose ends fail it by about 9% is capped at every frame,
// as curve::stroke_draw decides from curve::scene_map. Before the view group's scene map, the
// draw's transform carried the zoom, and at small zooms the absolute term of the test joined both.
TEST(ViewGroup, TheStrokesJoinDoesNotDependOnTheCamera) {
  Package s;
  const std::uint32_t span = s.frames(61);
  s.t().root = span;
  const std::uint32_t mark = s.group();
  s.pkg->composition->view_group = mark;
  {
    const E t = s.b.param(0);  // clip-local seconds, 0 to about 1
    const E zoom = exp(std::log(10.0) * (6.0 * t - 3.0));
    const E one = s.b.constant(1.0), zero = s.b.constant(0.0);
    s.expr_clip(mark, P::Scale, span, {zoom.id, zoom.id, one.id});
    const E x = 300.0 * (t * t) - 150.0 * t, y = 2.5 - 220.0 * (t * t * t), z = zero;
    s.expr_clip(mark, P::Translation, span, {x.id, y.id, z.id});
  }
  const std::uint32_t holder = s.group(mark);
  s.base(holder, P::Translation, constant({1, 0.5, 0}));
  s.base(holder, P::Scale, constant({2, 2, 1}));
  // In scene units the first point is (1, 0.5) and the last (1 + 2 dx, 0.5): Manim's test passes
  // at |2 dx| <= 1e-6 + 1e-5 (1 + 2 dx), about 1.1e-5.
  auto open = [&](double dx) {
    const std::uint32_t n = s.path(holder, path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo},
                                                     {0, 0, 0.4, 0.3, 0.2, 0.6, dx, 0}));
    s.base(n, P::StrokeWidth, constant({0.04}));
    s.base(n, P::StrokeOpacity, constant({1}));
    return n;
  };
  const std::uint32_t joined = open(5e-6), capped = open(6e-6);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const double px = 1920 / (8.0 * 16 / 9);  // the Package's frame
  // In the plain form throughout (as before K5.d), and in the switch's (K5.d): past the switch, at
  // the deep zooms, a draw is written inline and re-based, and one cut at the box about the view
  // (its ends off the view) or left out as off it has no ends here to test.
  for (const RebaseForm form : {RebaseForm::Plain, RebaseForm::Switch}) {
  set_rebase_form(*e, form);
  double least = std::numeric_limits<double>::infinity(), most = 0;
  std::size_t rebased = 0;
  const std::uint64_t culled = culled_draws(*e);
  for (std::int64_t f = 0; f <= 61; ++f) {
    const auto bytes = snapshot_of(*e, f);
    const auto* draws = root(bytes).overlay()->steps()->Get(0)->draws();
    if (!draws) {  // every draw left out as off the view (the re-based form's cull)
      EXPECT_EQ(form, RebaseForm::Switch) << "frame " << f;
      continue;
    }
    for (const S::Draw2D* d : *draws) {
      const bool want = d->entity() == entity_of(*e, joined);
      ASSERT_TRUE(want || d->entity() == entity_of(*e, capped));
      std::vector<double> pts;
      if (const S::InlinePath* g = d->geometry_as_InlinePath()) {
        ASSERT_EQ(form, RebaseForm::Switch);
        ++rebased;
        if (g->points()->size() != 4 || g->verbs()->Get(0) != std::uint8_t(V::MoveTo)) continue;  // cut
        for (const S::Vec2f* v : *g->points()) pts.insert(pts.end(), {double(v->x()), double(v->y())});
      } else {
        ir::Hash hash;
        std::memcpy(hash.bytes.data(), d->geometry_as_PathGeometry()->path()->bytes()->data(), 32);
        const auto resource = e->resource(hash);
        ASSERT_TRUE(resource);
        const auto* data = flatbuffers::GetRoot<S::PathData>(resource->data());
        pts.assign(data->points()->begin(), data->points()->end());
      }
      // The test on the points in scene units, in double, as stroke_draw takes it.
      const curve::Affine m = curve::scene_map(*d);
      auto scene = [&](std::uint32_t k) {
        const double x = pts[2 * k], y = pts[2 * k + 1];
        return std::array<double, 2>{double(m.a) * x + double(m.c) * y + double(m.e),
                                     double(m.b) * x + double(m.d) * y + double(m.f)};
      };
      const auto first = scene(0), last = scene(3);
      EXPECT_EQ(curve::manim_points_equal_2d(first[0], first[1], last[0], last[1]), want) << "frame " << f;
      // And stroke_draw's own decision: a joined subpath is stroked closed, so its outline is not
      // the open stroke's.
      const float* t = d->transform()->m()->data();
      const curve::Affine to_px = curve::Affine{float(px), 0, 0, float(-px), 960, 540} *
                                  curve::Affine{t[0], t[1], t[2], t[3], t[4], t[5]};
      std::vector<curve::Verb> verbs;
      std::vector<curve::Point> local, device;
      for (std::uint32_t k = 0; k < 4; ++k) {
        verbs.push_back(k == 0 ? curve::Verb::Move : curve::Verb::Line);
        local.push_back({float(pts[2 * k]), float(pts[2 * k + 1])});
        device.push_back(to_px.apply(local.back()));
      }
      const curve::StrokeStyle style{2.0f, curve::Cap::Butt, curve::Join::Miter, 4};
      const curve::Path dev = curve::Path::from(verbs, device);
      const curve::Path drawn = curve::stroke_draw(curve::Path::from(verbs, local), m, dev, style, 0.25f);
      const curve::Path open_stroke = curve::stroke(dev, style, 0.25f);
      EXPECT_EQ(!(drawn.verbs() == open_stroke.verbs() && drawn.points() == open_stroke.points()), want)
          << "frame " << f;
      least = std::min(least, double(t[0]));
      most = std::max(most, double(t[0]));
    }
  }
  EXPECT_LE(least, 1.1e-3 * 2);  // the zooms spanned, times the holder's scale of 2
  if (form == RebaseForm::Plain) EXPECT_GE(most, 0.9e3 * 2);
  if (form == RebaseForm::Switch) EXPECT_GT(rebased + (culled_draws(*e) - culled), 0u);  // the deep zooms pass the switch
  }
}

// ------------------------------------------------------------------ the invariance property

struct Variant {
  const char* name;
  Camera camera;
  bool deep = false;  // its transform can take a draw past K5.d's switch (expect_invariant)
};

std::vector<Variant> variants() {
  return {
      {"a constant zoom, turn and move",
       [](Package& s, std::uint32_t mark, const ViewContent&) {
         s.base(mark, P::Scale, constant({1.7, 1.7, 1}));
         s.base(mark, P::Angle, constant({0.3}));  // the camera turns by Angle, its Rotation unset
         s.base(mark, P::Translation, constant({2, -1, 0}));
       }},
      {"a zoom of 1e-3 far off", constant_camera({1e-3, 1e-3, 1}, {500, -300, 0})},
      {"a zoom of 1e3", constant_camera({1e3, 1e3, 1}, {-0.123, 4.56, 0}), true},
      {"a zoom of 1e-7 farther off", constant_camera({1e-7, 1e-7, 1}, {3000, -2000, 0}), true},
      {"an uneven scale", constant_camera({2, 0.5, 1}, {0, 0, 0})},
      {"an animated zoom and pan",
       [](Package& s, std::uint32_t mark, const ViewContent& c) {
         s.tween(mark, P::Scale, c.a, constant({1, 1, 1}), constant({3.3, 3.3, 1}));
         s.tween(mark, P::Translation, c.b, constant({0, 0, 0}), constant({-4.4, 1.7, 0}));
       }},
      {"an animated turn",
       [](Package& s, std::uint32_t mark, const ViewContent& c) {
         s.tween(mark, P::Angle, c.a, constant({0}), constant({1.1}));
         s.tween(mark, P::Scale, c.b, constant({0.6, 0.6, 1}), constant({0.25, 0.25, 1}));
       }},
  };
}

/// The entities whose draw passes K5.d's switch in `e`'s scene at `t`: overlay_magnitude of the
/// node's 2D world and local bounds, as the writer takes it, above kRebaseM0.
std::set<std::uint32_t> past_the_switch(const SceneEvaluator& e, std::int64_t t) {
  std::set<std::uint32_t> out;
  const EvaluatedScene sc = e.evaluate(t);
  const auto& prep = impl_of(e).nodes;
  for (std::uint32_t i = 0; i < sc.nodes.size(); ++i) {
    const EvaluatedNode& n = sc.nodes[i];
    if (n.geometry.kind != NodeGeometry::Kind::Path && n.geometry.kind != NodeGeometry::Kind::PathResource) continue;
    if (overlay_magnitude(affine2(n.world), n.local_bounds) > kRebaseM0) out.insert(prep[i].entity);
  }
  return out;
}

/// The property, for one variant against the identity, at every frame and at 1 and 3 shutter
/// steps; `skip`'s draws are left out (named exceptions and other owners' expected failures), and
/// so is a draw past K5.d's switch at either transform, counted. `form`: the writer's (Switch, as a
/// render writes) or the plain form forced. `deep`: the variant may pass the switch; one that is not
/// leaves out no draw for it.
void expect_invariant(const Variant& v, const std::function<std::vector<std::uint32_t>(const ViewContent&)>& skip,
                      bool deep = false, RebaseForm form = RebaseForm::Switch) {
  SCOPED_TRACE(std::string(v.name) + (form == RebaseForm::Plain ? ", plain form" : ", the writer's form"));
  ViewContent c;
  auto base = camera_scene({}, &c);
  auto moved = camera_scene(v.camera);
  ASSERT_TRUE(base && moved);
  auto e0 = evaluator(*base);
  auto e1 = evaluator(*moved);
  ASSERT_TRUE(e0 && e1);
  set_rebase_form(*e0, form);
  set_rebase_form(*e1, form);
  std::vector<std::uint32_t> left_out;
  for (std::uint32_t n : skip(c)) left_out.push_back(entity_of(*e0, n));
  std::size_t compared = 0, moved_draws = 0, past = 0;
  for (std::int64_t f = 0; f <= e0->duration(); ++f)
    for (std::uint32_t steps : {1u, 3u}) {
      const auto a = snapshot_of(*e0, f, steps), b = snapshot_of(*e1, f, steps);
      const auto times = e0->step_times(f, steps);
      for (std::uint32_t k = 0; k < steps; ++k) {
        std::vector<std::uint32_t> out = left_out;
        if (form == RebaseForm::Switch) {
          std::set<std::uint32_t> deep_now = past_the_switch(*e0, times[k]);
          deep_now.merge(past_the_switch(*e1, times[k]));
          for (std::uint32_t ent : deep_now)
            if (std::find(left_out.begin(), left_out.end(), ent) == left_out.end()) {
              out.push_back(ent);
              past += draws_at(root(a), k, {}).size() + draws_at(root(b), k, {}).size() -
                      draws_at(root(a), k, {ent}).size() - draws_at(root(b), k, {ent}).size();
            }
        }
        const auto da = draws_at(root(a), k, out), db = draws_at(root(b), k, out);
        ASSERT_EQ(da.size(), db.size()) << "frame " << f << ", step " << k;
        for (std::size_t j = 0; j < da.size(); ++j) {
          const std::string why = differs(*da[j], *db[j]);
          EXPECT_EQ(why, "") << "frame " << f << ", step " << k << ", entity " << da[j]->entity();
          EXPECT_NE(da[j]->scene_map(), nullptr);
          ++compared;
          moved_draws += std::memcmp(da[j]->transform(), db[j]->transform(), sizeof(S::Affine2f)) != 0;
        }
      }
    }
  std::printf("view group invariance, %s (%s): %zu draws compared, %zu left out as past K5.d's switch\n", v.name,
              form == RebaseForm::Plain ? "plain form" : "the writer's form", compared, past);
  if (!deep) EXPECT_EQ(past, 0u) << "a variant that is not deep leaves out no draw as past the switch";
  if (deep && form == RebaseForm::Switch) {
    // Its draws may all pass the switch (the 1e-7 variant's translation is 3,000 frame units):
    // the property is then the plain form's run, beside this one.
    EXPECT_GT(past, 0u) << "a deep variant passes the switch";
    if (compared) EXPECT_GT(moved_draws, compared / 2);
    return;
  }
  EXPECT_GT(compared, 400u);
  EXPECT_GT(moved_draws, compared / 2);  // the camera did move them on the frame
}

// Paths, a trimmed and dashed path, glyphs with a trim, a warp, a morph and a read of a box under
// the group: the same bytes but for the transform. The curve is a named exception (its cut and its
// sampling by octave). The morph's bake maps its endpoints below the group (morph_bake.cpp
// drawn_affine), so the camera never enters it.
TEST(ViewGroup, NoDrawUnderTheGroupDependsOnTheCamera) {
  for (const Variant& v : variants()) {
    expect_invariant(v, [](const ViewContent& c) { return std::vector<std::uint32_t>{c.curve}; }, v.deep);
    if (v.deep)  // and in the plain form, forced, where no draw is left out for the switch
      expect_invariant(v, [](const ViewContent& c) { return std::vector<std::uint32_t>{c.curve}; }, true,
                       RebaseForm::Plain);
  }
}

// The warp alone, at every frame of its clip: its points are taken in the group's coordinates
// (captures.cpp embedding_frame, reads.h warp_frames), not through the camera's.
TEST(ViewGroup, AWarpUnderTheGroupWarpsInSceneUnits) {
  ViewContent c;
  auto base = camera_scene({}, &c);
  auto moved = camera_scene(variants()[0].camera);
  ASSERT_TRUE(base && moved);
  auto e0 = evaluator(*base);
  auto e1 = evaluator(*moved);
  ASSERT_TRUE(e0 && e1);
  for (std::int64_t f = 20; f <= 41; ++f) {
    const EvaluatedScene a = e0->evaluate(e0->grid().frame_start(f)), b = e1->evaluate(e1->grid().frame_start(f));
    const auto& pa = a.nodes[c.warped].geometry.path;
    const auto& pb = b.nodes[c.warped].geometry.path;
    ASSERT_TRUE(pa && pb) << f;
    EXPECT_EQ(pa->points, pb->points) << "frame " << f;
  }
}

// The stroke's width: with the group's StrokeScale held, the camera's transform changes no draw's
// width (the snapshot writes StrokeWidth times the inherited StrokeScale, which reads no transform);
// the SDK carries Manim's thicker stroke under a zoom by setting the group's StrokeScale.
TEST(ViewGroup, TheCamerasTransformChangesNoStrokeWidth) {
  for (const double held : {1.0, 2.5}) {
    SCOPED_TRACE(held);
    const Variant v{"a zoom of 7 with the stroke scale held", [=](Package& s, std::uint32_t mark, const ViewContent&) {
                      s.base(mark, P::Scale, constant({7, 7, 1}));
                      s.base(mark, P::StrokeScale, constant({held}));
                    }};
    if (held == 1.0) {
      expect_invariant(v, [](const ViewContent& c) { return std::vector<std::uint32_t>{c.curve}; });
      continue;
    }
    // Against a base with the same stroke scale.
    auto base = camera_scene([=](Package& s, std::uint32_t mark, const ViewContent&) {
      s.base(mark, P::StrokeScale, constant({held}));
    });
    ViewContent c;
    auto moved = camera_scene(v.camera, &c);
    ASSERT_TRUE(base && moved);
    auto e0 = evaluator(*base);
    auto e1 = evaluator(*moved);
    ASSERT_TRUE(e0 && e1);
    const auto a = snapshot_of(*e0, 5), b = snapshot_of(*e1, 5);
    const auto da = draws_at(root(a), 0, {}), db = draws_at(root(b), 0, {});
    ASSERT_EQ(da.size(), db.size());
    std::size_t strokes = 0;
    for (std::size_t j = 0; j < da.size(); ++j)
      if (da[j]->stroke()) {
        ++strokes;
        EXPECT_EQ(std::bit_cast<std::uint32_t>(da[j]->stroke()->width()), std::bit_cast<std::uint32_t>(db[j]->stroke()->width()));
      }
    EXPECT_GT(strokes, 5u);
  }
}

// ------------------------------------------------------------------ a function curve, by octave

/// The curve's evaluated path at frame f under a constant zoom `z` of the group.
std::shared_ptr<const EvaluatedPath> curve_at(double z, std::int64_t f = 0) {
  ViewContent c;
  auto b = camera_scene(constant_camera({z, z, 1}, {0, 0, 0}), &c);
  EXPECT_TRUE(b);
  if (!b) return nullptr;
  auto e = evaluator(*b);
  EXPECT_TRUE(e);
  if (!e) return nullptr;
  return e->evaluate(e->grid().frame_start(f)).nodes[c.curve].geometry.path;
}

// Two zooms whose stretch has the same octave give the same bytes.
TEST(ViewGroup, ACurvesSamplingIsAFunctionOfItsOctave) {
  const auto a = curve_at(1.25), b = curve_at(1.75), c = curve_at(4);
  ASSERT_TRUE(a && b && c);
  EXPECT_EQ(a->verbs, b->verbs);
  EXPECT_EQ(a->points, b->points);
  EXPECT_NE(a->points, c->points);  // another octave: finer
}

// Every sampling stays within the frame's tolerance of the curve, through the zoom it is drawn at:
// the perpendicular distance of the curve from each chord, probed at 15 points per chord.
TEST(ViewGroup, ACurvesSamplingIsWithinTheFrameTolerance) {
  const double tolerance = 8.0 * 0x1p-16;  // frame units (scene.cpp: 2^-16 of the frame's height)
  for (const double z : {0.125, 1.0, 3.0, 64.0, 256.0}) {
    SCOPED_TRACE(z);
    const auto p = curve_at(z);
    ASSERT_TRUE(p);
    double worst = 0;
    for (std::size_t k = 2; k + 1 < p->points.size(); k += 2) {
      const double x0 = p->points[k - 2], y0 = p->points[k - 1], x1 = p->points[k], y1 = p->points[k + 1];
      const double dx = x1 - x0, dy = y1 - y0, length = std::hypot(dx, dy);
      for (int j = 1; j < 16; ++j) {
        const double t = x0 + (x1 - x0) * j / 16;  // x = t on this curve
        const double ex = t - x0, ey = curve_y(t) - y0;
        worst = std::max(worst, std::abs(dx * ey - dy * ex) / length);
      }
    }
    EXPECT_LE(worst * z, tolerance) << "worst " << worst * z << " frame units";
    EXPECT_GT(p->points.size(), 2u * 64);
  }
}

// A curve's first and last points are the same bits at every octave, so the stroke's join decision
// cannot depend on the zoom through the sampling (interface ledger row 78).
TEST(ViewGroup, ACurvesEndsAreTheSameBitsAtEveryOctave) {
  const auto base = curve_at(1);
  ASSERT_TRUE(base);
  const std::size_t n = base->points.size();
  for (int k = -4; k <= 8; ++k) {
    SCOPED_TRACE(k);
    const auto p = curve_at(std::ldexp(1.0, k) * 1.3);
    ASSERT_TRUE(p);
    const std::size_t m = p->points.size();
    EXPECT_EQ(std::bit_cast<std::uint64_t>(p->points[0]), std::bit_cast<std::uint64_t>(base->points[0]));
    EXPECT_EQ(std::bit_cast<std::uint64_t>(p->points[1]), std::bit_cast<std::uint64_t>(base->points[1]));
    EXPECT_EQ(std::bit_cast<std::uint64_t>(p->points[m - 2]), std::bit_cast<std::uint64_t>(base->points[n - 2]));
    EXPECT_EQ(std::bit_cast<std::uint64_t>(p->points[m - 1]), std::bit_cast<std::uint64_t>(base->points[n - 1]));
  }
}

// A static curve through a zoom of 2^8 is sampled at most nine times: one sampling per octave,
// kept (NodePrep::Samplings). Counted as the evaluator's calls to sample_curve (curve_samplings;
// the scene's one curve), from its creation through every shutter step of every frame, a frame
// visited again, and snapshots: an evaluator that sampled before finding its kept one would count
// each step.
TEST(ViewGroup, AStaticCurveThroughAZoomOf256IsSampledAtMostNineTimes) {
  ViewContent c;
  auto b = camera_scene(
      [](Package& s, std::uint32_t mark, const ViewContent& c) {
        s.tween(mark, P::Scale, c.a, constant({1, 1, 1}), constant({256, 256, 1}));
      },
      &c);
  ASSERT_TRUE(b);
  const std::uint64_t before = curve_samplings();
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  std::shared_ptr<const EvaluatedPath> at_zero;
  for (std::int64_t f = 0; f <= e->duration(); ++f)
    for (std::uint32_t steps : {1u, 4u, 8u})
      for (const std::int64_t t : e->step_times(f, steps)) {
        const auto path = e->evaluate(t).nodes[c.curve].geometry.path;
        ASSERT_TRUE(path);
        if (t == 0) at_zero = path;
      }
  // The octaves between a zoom of 1 and of 256 (2^0 to 2^8): at most nine samplings, and a frame
  // visited again takes the one it took before.
  const std::uint64_t sampled = curve_samplings() - before;
  EXPECT_GE(sampled, 8u);
  EXPECT_LE(sampled, 9u);
  EXPECT_EQ(e->evaluate(0).nodes[c.curve].geometry.path, at_zero);
  for (std::uint32_t steps : {1u, 4u}) snapshot_of(*e, 3, steps);  // and through the snapshot
  EXPECT_EQ(curve_samplings() - before, sampled);
}

// ------------------------------------------------------------------ the static path

// Under a moving camera, a shutter step reruns the transforms below the group and a curve's
// geometry (its octave may change), but no plain path's geometry, glyph's or trimmed path's:
// their points hold while they move. The snapshot compares the two paths under the self-check.
TEST(ViewGroup, AMovingCameraRerunsNoPlainPathsGeometry) {
  ViewContent c;
  auto b = camera_scene(
      [](Package& s, std::uint32_t mark, const ViewContent& c) {
        s.tween(mark, P::Scale, c.b, constant({1, 1, 1}), constant({40, 40, 1}));
      },
      &c, nullptr, false);  // no morph: a morph turns the static path off (static_path.cpp)
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto& impl = impl_of(*e);
  ASSERT_FALSE(impl.static_plan.off);
  auto step_of = [&](std::uint32_t node, EvalStep::Kind kind) {
    for (std::uint32_t k = 0; k < impl.order.size(); ++k)
      if (impl.order[k].node == node && impl.order[k].kind == kind) return std::optional<std::uint32_t>(k);
    return std::optional<std::uint32_t>();
  };
  // In the second interval, where the camera's zoom runs from 1 to 40: frame 27's shutter steps run
  // from a zoom of 14.65 to 16.36, across the octave at 16, so the curve's sampling changes within it.
  const std::int64_t f = 27;
  const auto times = e->step_times(f, 8);
  const auto rerun = impl.varying_steps(times.front(), times.back());
  auto reruns = [&](std::uint32_t node, EvalStep::Kind kind) {
    const auto k = step_of(node, kind);
    EXPECT_TRUE(k) << node;
    return k && std::count(rerun.begin(), rerun.end(), *k) != 0;
  };
  for (std::uint32_t n : {c.path, c.dashed, c.follower, c.glyphs.node, c.glyphs.glyphs[0]}) {
    EXPECT_TRUE(reruns(n, EvalStep::Kind::Transform)) << n;
    EXPECT_FALSE(reruns(n, EvalStep::Kind::Geometry)) << n;
  }
  EXPECT_TRUE(reruns(c.curve, EvalStep::Kind::Geometry));
  // A curve whose octave changes within the frame is sampled again at the later step: the frame's
  // first and last steps, each evaluated on its own, sample it differently, and the static path's
  // last step holds the last one's sampling, as the reference path takes it.
  const EvaluatedScene first = e->evaluate(times.front()), last = e->evaluate(times.back());
  ASSERT_NE(first.nodes[c.curve].geometry.path->points, last.nodes[c.curve].geometry.path->points);
  std::vector<EvaluatedScene> steps;
  impl.evaluate_steps(times, steps);
  EXPECT_NE(steps.front().nodes[c.curve].geometry.path->points, steps.back().nodes[c.curve].geometry.path->points);
  EXPECT_EQ(steps.back().nodes[c.curve].geometry.path->points, last.nodes[c.curve].geometry.path->points);
  for (std::int64_t g = 20; g <= 41; ++g) snapshot_of(*e, g, 8);  // the self-check compares both paths
  // The scene's bounds follow the transform where the geometry did not run again.
  EXPECT_EQ(steps.back().nodes[c.path].bounds.min, last.nodes[c.path].bounds.min);
  EXPECT_EQ(steps.back().nodes[c.path].bounds.max, last.nodes[c.path].bounds.max);
  EXPECT_NE(first.nodes[c.path].bounds.max, last.nodes[c.path].bounds.max);
}

// A held warp under the group keeps the points and frame it captured at its clip's start: a pan of
// the camera after the warp's end reruns its node's transform at each shutter step and not its
// geometry.
TEST(ViewGroup, AHeldWarpThroughAPanRerunsNoGeometry) {
  Package s;
  const std::uint32_t warp_span = s.frames(10), pan = s.frames(10);
  s.t().root = s.seq({warp_span, pan});
  const std::uint32_t mark = s.group();
  s.pkg->composition->view_group = mark;
  s.tween(mark, P::Translation, pan, constant({0, 0, 0}), constant({3, -1, 0}));
  const std::uint32_t warped = s.path(mark, unit_square());
  s.base(warped, P::FillOpacity, constant({1}));
  const E p = s.b.param(0), x = s.b.param(1), y = s.b.param(2);
  S::WarpClipT w;
  w.map = std::make_unique<S::ExprRefT>();
  const E wx = x + p * 0.2 * y * y, wy = y;
  w.map->outputs = {wx.id, wy.id};
  S::ClipContentUnion u;
  u.Set(std::move(w));
  s.clip(warped, P::Geometry, warp_span, std::move(u));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto& impl = impl_of(*e);
  ASSERT_FALSE(impl.static_plan.off);
  auto step_of = [&](EvalStep::Kind kind) {
    for (std::uint32_t k = 0; k < impl.order.size(); ++k)
      if (impl.order[k].node == warped && impl.order[k].kind == kind) return k;
    ADD_FAILURE();
    return 0u;
  };
  for (std::int64_t f = 11; f < 20; ++f) {
    const auto times = e->step_times(f, 8);
    const auto rerun = impl.varying_steps(times.front(), times.back());
    EXPECT_TRUE(std::count(rerun.begin(), rerun.end(), step_of(EvalStep::Kind::Transform))) << f;
    EXPECT_FALSE(std::count(rerun.begin(), rerun.end(), step_of(EvalStep::Kind::Geometry))) << f;
    snapshot_of(*e, f, 8);  // the self-check compares the static path with the reference
  }
}

// A warp's start captures its node's place in the group's coordinates (captures.cpp
// embedding_frame), so its capture waits for the locals below the group and not for the camera:
// two camera steps of different values at the warp's start, superseded there by a pan (so which of
// them holds is never asked by a frame), do not refuse it.
TEST(ViewGroup, AWarpsCaptureDoesNotWaitForTheCamera) {
  for (const bool warp : {false, true}) {
    SCOPED_TRACE(warp ? "with the warp" : "without it");
    Package s;
    const std::uint32_t z1 = s.elastic(0), z2 = s.elastic(0), warp_span = s.frames(10);
    s.t().root = s.seq({s.frames(5), s.par({z1, z2}), warp_span});
    const std::uint32_t mark = s.group();
    s.pkg->composition->view_group = mark;
    s.tween(mark, P::Translation, z1, constant({0, 0, 0}), constant({1, 0, 0}));
    s.tween(mark, P::Translation, z2, constant({0, 0, 0}), constant({2, 0, 0}));
    // A pan from the same instant: every frame shows it, so neither step is ever held; the warp's
    // capture, at its start with the steps there applied and the pan left out, would see the two.
    s.tween(mark, P::Translation, warp_span, constant({0, 0, 0}), constant({3, 0, 0}));
    const std::uint32_t inner = s.group(mark);
    s.base(inner, P::Scale, constant({1.5, 1.5, 1}));
    const std::uint32_t warped = s.path(inner, unit_square());
    s.base(warped, P::FillOpacity, constant({1}));
    if (warp) {
      const E p = s.b.param(0), x = s.b.param(1), y = s.b.param(2);
      S::WarpClipT w;
      w.map = std::make_unique<S::ExprRefT>();
      const E wx = x + p * 0.2 * y * y, wy = y;
      w.map->outputs = {wx.id, wy.id};
      S::ClipContentUnion u;
      u.Set(std::move(w));
      s.clip(warped, P::Geometry, warp_span, std::move(u));
    }
    ir::Diagnostics d;
    const auto built = ir::build_package(s.wire(), d);
    ASSERT_TRUE(built) << messages(d);
    ir::Diagnostics v;
    auto c = ir::parse_container(built->file, ir::Verify::Full, v);
    ASSERT_TRUE(c) << messages(v);
    auto e = SceneEvaluator::create(*c, v);
    ASSERT_TRUE(e) << messages(v);
    for (std::int64_t f = 4; f <= 15; ++f) snapshot_of(*e, f, 2);
    if (!warp) continue;
    // The capture is in the group's coordinates, the inner group's 1.5 included: the square's
    // corners (+-1, +-1) are mapped there and carried back, so at the end each moves by
    // 0.2 * 1.5 * y^2 = 0.3 (0.2 with the scale dropped).
    const auto path = e->evaluate(e->step_times(15, 1).front()).nodes[warped].geometry.path;
    ASSERT_TRUE(path);
    std::size_t at = 0, anchors = 0;
    for (const std::uint8_t v : path->verbs) {
      const std::size_t n = v == std::uint8_t(S::PathVerb::Close)    ? 0
                            : v == std::uint8_t(S::PathVerb::CubicTo) ? 3
                            : v == std::uint8_t(S::PathVerb::QuadTo)  ? 2
                                                                      : 1;
      at += n;
      if (!n) continue;
      const double x = path->points[2 * (at - 1)], y = path->points[2 * (at - 1) + 1];
      ++anchors;
      EXPECT_NEAR(std::abs(y), 1, 1e-12) << x << ", " << y;
      EXPECT_NEAR(x - (x > 0.5 ? 1 : -1), 0.3, 1e-12) << x << ", " << y;
    }
    EXPECT_GE(anchors, 4u);
  }
}

// ------------------------------------------------------------------ other owners' sites: expected failures

// The morph's bake under a camera driven by a runtime input: its endpoints are mapped below the
// view group (morph_bake.cpp drawn_affine), so the camera's transform is not baked, and the
// binding-time check's walk of their ancestors stops at the group (check_binding_times). It
// builds, its bake is the same bytes whatever the camera's expression, and what it draws in the
// morph's own coordinates does not change with the slider.
TEST(ViewGroup, AMorphUnderACameraDrivenByARuntimeInputIsBakedBelowTheGroup) {
  // The camera's translation: none, the slider, or the slider moved and scaled far off.
  enum class Camera { None, Slider, Far };
  auto build_one = [](Camera camera, std::uint32_t* morph_out) {
    Package s;
    const std::uint32_t span = s.frames(10);
    s.t().root = span;
    const std::uint32_t mark = s.group();
    s.pkg->composition->view_group = mark;
    if (camera != Camera::None) {
      const E pan = s.slider("pan"), zero = s.b.constant(0.0);
      const E x = camera == Camera::Slider ? pan : pan * 1e3 + 3000.0;
      s.base(mark, P::Translation, expr({x.id, zero.id, zero.id}));
      if (camera == Camera::Far) s.base(mark, P::Scale, constant({1e-7, 1e-7, 1}));
    }
    const std::uint32_t holder = s.group(mark);
    s.base(holder, P::Translation, constant({0.75, -0.5, 0}));
    s.base(holder, P::Scale, constant({1.25, 0.8, 1}));
    const std::uint32_t a = s.path(holder, unit_square());
    s.base(a, P::Translation, constant({0.3, 0.1, 0}));
    const std::uint32_t z = s.path(mark, path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close}, {0, 0, 1, 0, 0, 1}));
    s.base(a, P::Visible, constant({0}));
    s.base(z, P::Visible, constant({0}));
    S::MorphT m;
    m.source = a;
    m.target = z;
    m.interval = span;
    S::Path2DT p;
    p.source.Set(std::move(m));
    S::NodeKindUnion k;
    k.Set(std::move(p));
    const std::uint32_t morph = s.add(std::move(k), holder, "Morph");
    s.base(morph, P::Translation, constant({-0.2, 0.4, 0}));
    if (morph_out) *morph_out = morph;
    return build(s);
  };
  auto bake = [](const Built& b, std::uint32_t node) {
    std::vector<std::uint8_t> out;
    for (const S::MorphBake* m : *b.container->package()->baked()->morphs())
      if (m->node() == node) {
        const auto bytes = b.container->resource(m->data()->index());
        out.assign(bytes.begin(), bytes.end());
      }
    return out;
  };
  std::uint32_t morph = 0;
  const auto none = build_one(Camera::None, &morph);
  const auto slider = build_one(Camera::Slider, nullptr);
  const auto far = build_one(Camera::Far, nullptr);
  ASSERT_TRUE(none && slider && far);
  const auto baked = bake(*none, morph);
  ASSERT_FALSE(baked.empty());
  EXPECT_EQ(bake(*slider, morph), baked);
  EXPECT_EQ(bake(*far, morph), baked);
  // At two values of the slider, the morph draws the same points in its own coordinates.
  for (const double pan : {0.0, 0.9}) {
    SCOPED_TRACE(pan);
    const double inputs[1] = {pan};
    auto e = evaluator(*far, inputs);
    ASSERT_TRUE(e);
    auto e0 = evaluator(*none);
    ASSERT_TRUE(e0);
    for (const std::int64_t f : {0, 4, 10}) {
      const auto pa = e->evaluate(e->grid().frame_start(f)).nodes[morph].geometry.path;
      const auto pb = e0->evaluate(e0->grid().frame_start(f)).nodes[morph].geometry.path;
      ASSERT_TRUE(pa && pb);
      EXPECT_EQ(pa->points, pb->points) << "frame " << f;
    }
  }
}

/// The group's StrokeScale as the SDK's camera writes it: abs() of a live read of its own Scale's
/// x, so the drawn stroke widens with the zoom as Manim's does and the range evaluator's reach in
/// the group's units is camera-free (range.h).
void stroke_follows_zoom(Package& s, std::uint32_t mark) {
  auto r = std::make_unique<S::ReadT>();
  r->node = mark;
  r->channel = S::ReadChannel::Property;
  r->property = P::Scale;
  r->component = 0;
  s.pkg->composition->reads.push_back(std::move(r));
  const E zoom = abs(s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1)));
  s.base(mark, P::StrokeScale, expr({zoom.id}));
}

/// Every camera of the property (variants(), but for the uneven scale, which is no similarity)
/// and one a runtime input drives, each with the SDK's StrokeScale.
std::vector<Variant> range_cameras() {
  std::vector<Variant> out;
  for (const Variant& v : variants())
    if (std::string(v.name) != "an uneven scale") out.push_back(v);
  out.push_back({"a zoom, pan and turn a runtime input drives", [](Package& s, std::uint32_t mark, const ViewContent&) {
                   const E z = s.slider("zoom"), pan = s.slider("pan"), zero = s.b.constant(0.0), one = s.b.constant(1.0);
                   s.base(mark, P::Scale, expr({z.id, z.id, one.id}));
                   s.base(mark, P::Translation, expr({pan.id, zero.id, zero.id}));
                   s.base(mark, P::Angle, expr({(pan * 0.3).id}));
                 }});
  for (Variant& v : out)
    v.camera = [inner = v.camera](Package& s, std::uint32_t mark, const ViewContent& c) {
      inner(s, mark, c);
      stroke_follows_zoom(s, mark);
    };
  return out;
}

/// The range evaluator over view_content under a camera.
struct Ranged {
  ViewContent c;
  std::unique_ptr<Built> b;
  std::optional<RangeEvaluator> r;
};
std::unique_ptr<Ranged> ranged(const Camera& camera) {
  auto out = std::make_unique<Ranged>();
  // No morph: a morph under a camera a runtime input drives is V2's expected failure
  // (MorphBindingTimesWalkPastTheGroup), and the range evaluator refuses a morph's points anyway.
  out->b = camera_scene(camera, &out->c, nullptr, false);
  if (!out->b) return nullptr;
  ir::Diagnostics d;
  out->r = RangeEvaluator::create(*out->b->container, d);
  EXPECT_TRUE(out->r) << messages(d);
  return out->r ? std::move(out) : nullptr;
}

/// An answer of the range evaluator as bytes (every bound's bits and every mark), or its refusal's
/// messages: what the property compares.
std::string bits(double v) {
  char t[24];
  std::snprintf(t, sizeof t, "%016llx", static_cast<unsigned long long>(std::bit_cast<std::uint64_t>(v)));
  return t;
}
std::string answer(const std::optional<SweptBox>& b, const ir::Diagnostics& d) {
  if (!b) return "refused: " + messages(d);
  std::string s = b->empty ? "empty" : "box";
  s += b->may_jump ? "J" : "-";
  for (const Interval& x : b->components)
    s += " " + bits(x.lo) + ":" + bits(x.hi) + (x.may_jump ? "j" : "") + (x.may_be_nan ? "n" : "");
  return s;
}
std::string answer(const std::optional<std::vector<FootprintBox>>& f, const ir::Diagnostics& d) {
  if (!f) return "refused: " + messages(d);
  std::string s = "footprint";
  for (const FootprintBox& x : *f)
    s += " [" + std::to_string(x.node) + " " + bits(x.min[0]) + " " + bits(x.min[1]) + " " + bits(x.max[0]) + " " +
         bits(x.max[1]) + (x.may_jump ? " j" : "") + "]";
  return s;
}

/// Every answer of the property: boxes and footprints of the content's nodes that the range
/// evaluator encloses (the moving path, the trimmed and dashed path, the curve, the dot that a box
/// read framed on the group places), over ranges inside and across the two intervals.
std::vector<std::string> answers(const Ranged& x) {
  const std::int64_t f = kFlicksPerSecond / 60;
  const std::int64_t ranges[][2] = {{0, 4 * f}, {5 * f, 25 * f}, {18 * f, 22 * f}, {30 * f, 41 * f}, {0, 40 * f}, {39 * f, 39 * f + 1}};
  std::vector<std::string> out;
  for (const auto& r : ranges)
    for (std::uint32_t n : {x.c.path, x.c.dashed, x.c.curve, x.c.follower}) {
      ir::Diagnostics db, df;
      out.push_back(answer(x.r->box(n, r[0], r[1], db), db));
      out.push_back(answer(x.r->footprint(n, r[0], r[1], df), df));
    }
  return out;
}

// The range evaluator answers content under the view group in the group's coordinates (range.h):
// a box (range.cpp box() and world(), with instant_world for what a clip takes once), a footprint
// (its points, its stroke's reach, a curve's chords) and what a box read framed on the group gives
// are the same bytes under every camera, constant, animated or driven by a runtime input, as under
// the identity; and none is refused for the camera's sake.
TEST(ViewGroup, RangeAnswersUnderTheGroupAreCameraFree) {
  auto base = ranged([](Package& s, std::uint32_t mark, const ViewContent&) { stroke_follows_zoom(s, mark); });
  ASSERT_TRUE(base);
  const std::vector<std::string> want = answers(*base);
  // What the identity answers: the moving path's box and footprint, the curve's footprint and the
  // dot placed by a framed read are enclosed; a function curve has no box (at 6 ranges), and the
  // dashed path's box is not enclosed while its trim moves (at 4).
  const std::int64_t f = kFlicksPerSecond / 60;
  ir::Diagnostics d;
  ASSERT_TRUE(base->r->box(base->c.path, 0, 4 * f, d)) << messages(d);
  ASSERT_TRUE(base->r->box(base->c.follower, 0, 4 * f, d)) << messages(d);
  ASSERT_TRUE(base->r->footprint(base->c.curve, 0, 4 * f, d)) << messages(d);
  ASSERT_TRUE(base->r->footprint(base->c.path, 0, 40 * f, d)) << messages(d);
  std::size_t refused = 0;
  for (const std::string& a : want) refused += a.rfind("refused", 0) == 0;
  EXPECT_EQ(refused, 10u);
  for (const Variant& v : range_cameras()) {
    SCOPED_TRACE(v.name);
    auto moved = ranged(v.camera);
    ASSERT_TRUE(moved);
    const std::vector<std::string> got = answers(*moved);
    ASSERT_EQ(got.size(), want.size());
    for (std::size_t k = 0; k < want.size(); ++k) EXPECT_EQ(got[k], want[k]) << "answer " << k;
  }
}

// A box read framed on the view group (Read.frame, as the SDK frames camera content's reads) is
// enclosed as the product below the group: the dot that follows the moving path's framed box has a
// box, and it is the path's box in the group's coordinates moved by 0.2.
TEST(ViewGroup, RangeEnclosesAReadFramedOnTheGroup) {
  auto x = ranged(constant_camera({2, 2, 1}, {1.5, -0.5, 0}));
  ASSERT_TRUE(x);
  ir::Diagnostics d;
  const std::int64_t t1 = kFlicksPerSecond / 15;
  const auto dot = x->r->box(x->c.follower, 0, t1, d);
  ASSERT_TRUE(dot) << messages(d);
  const auto path = x->r->box(x->c.path, 0, t1, d);
  ASSERT_TRUE(path) << messages(d);
  // The dot (the unit square, of half-size 1, scaled by 0.1) is centred at (max x + 0.2, min y)
  // of the path's box in the group's coordinates, wherever that lies over the range.
  EXPECT_NEAR(dot->components[0].lo, path->components[3].lo + 0.1, 1e-9);
  EXPECT_NEAR(dot->components[3].hi, path->components[3].hi + 0.3, 1e-9);
  EXPECT_NEAR(dot->components[1].lo, path->components[1].lo - 0.1, 1e-9);
}

// The camera is not a cause of refusal, but a stroke's reach in the group's units rests on the
// group's StrokeScale being its magnification by structure: under a camera that is no similarity
// (an uneven scale), or one whose StrokeScale is left at 1, a stroked footprint below the group is
// refused by name (LAYOUT_UNSUPPORTED naming the group); a box, which no stroke reaches, is not.
TEST(ViewGroup, RangeRefusesAStrokeWhoseScaleIsNotTheCamerasByName) {
  const std::int64_t f = kFlicksPerSecond / 60;
  for (const auto& [why, camera] : std::vector<std::pair<const char*, Camera>>{
           {"uneven", [](Package& s, std::uint32_t mark, const ViewContent& c) {
              constant_camera({2, 0.5, 1}, {0, 0, 0})(s, mark, c);
              stroke_follows_zoom(s, mark);
            }},
           {"held at 1", constant_camera({2, 2, 1}, {1.5, -0.5, 0})}}) {
    SCOPED_TRACE(why);
    auto x = ranged(camera);
    ASSERT_TRUE(x);
    ir::Diagnostics d;
    EXPECT_FALSE(x->r->footprint(x->c.path, 0, 4 * f, d));
    EXPECT_NE(messages(d).find("LAYOUT_UNSUPPORTED"), std::string::npos) << messages(d);
    EXPECT_NE(messages(d).find("[view] (node"), std::string::npos) << messages(d);
    ir::Diagnostics b;
    EXPECT_TRUE(x->r->box(x->c.path, 0, 4 * f, b)) << messages(b);
  }
}

}  // namespace
}  // namespace palladion::eval::test
