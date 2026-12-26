// Solids cut open (package.fbs Cutter, Node.cut_by), from a package to an evaluated scene: what is refused, and by which name.
#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <vector>

#include "scene_build.h"

namespace palladion::eval::test {
namespace {

/// A solid below a group, a drawing, and as many cutters as asked for.
struct Opened : Package {
  std::uint32_t group, solid;
  std::vector<std::uint32_t> cutters;
  explicit Opened(int count = 1) {
    S::NodeKindUnion g;
    g.Set(S::GroupT{});
    group = add(std::move(g), 0, "Group");
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(mesh_data({0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1}, {0, 2, 1, 0, 1, 3, 1, 2, 3, 2, 0, 3})));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.body = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    solid = add(std::move(k), std::int32_t(group), "Mesh");
    for (int i = 0; i < count; ++i) {
      S::NodeKindUnion c;
      c.Set(S::CutterT{});
      cutters.push_back(add(std::move(c), 0, "HalfSpace"));
    }
    camera();
    this->t().root = frames(3);
  }
  S::NodeT& node(std::uint32_t i) { return *pkg->composition->nodes[i]; }
};

TEST(Cuts, AWellFormedCutIsRead) {
  Opened s(2);
  s.node(s.group).cut_by = {s.cutters[0]};
  s.node(s.solid).cut_by = {s.cutters[1]};
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  EXPECT_TRUE(evaluator(*b));
}

TEST(Cuts, WhatCannotBeCutIsRefusedByName) {
  struct Case {
    const char* what;
    std::function<void(Opened&)> change;
    const char* code;
    int count = 1;
  };
  const Case cases[] = {
      {"which is no Cutter", [](Opened& s) { s.node(s.solid).cut_by = {s.group}; }, "CUT_INVALID"},
      {"which is no Cutter", [](Opened& s) { s.node(s.solid).cut_by = {99}; }, "CUT_INVALID"},
      {"twice", [](Opened& s) { s.node(s.solid).cut_by = {s.cutters[0], s.cutters[0]}; }, "CUT_INVALID"},
      {"no earlier Surface with a body", [](Opened& s) { s.node(s.solid).kind.AsSurface()->body_with = s.solid; }, "CUT_INVALID"},
      {"no earlier Surface with a body", [](Opened& s) { s.node(s.solid).kind.AsSurface()->body_with = s.group; }, "CUT_INVALID"},
      {"which other Cutters act on", [](Opened& s) {  // here none
         S::NodeKindUnion second = s.node(s.solid).kind;
         second.AsSurface()->body = false, second.AsSurface()->body_with = s.solid;
         s.add(std::move(second), std::int32_t(s.group), "Mesh");
         s.node(s.solid).cut_by = {s.cutters[0]};
       }, "CUT_INVALID"},
      {"is cut by 5 Cutters", [](Opened& s) {
         s.node(s.group).cut_by = {s.cutters[0], s.cutters[1], s.cutters[2]}, s.node(s.solid).cut_by = {s.cutters[3], s.cutters[4]};
       }, "CUT_UNSUPPORTED", 5},
      {"what is cut can't be bent yet", [](Opened& s) {
         S::ParametricSurfaceT flat;
         const auto as = [&](std::initializer_list<E> all) {
           auto r = std::make_unique<S::ExprRefT>();
           for (const E& e : all) r->outputs.push_back(e.id);
           return r;
         };
         const E u = s.b.param(0), v = s.b.param(1);
         flat.x = as({u}), flat.y = as({v}), flat.z = as({s.b.constant(0)});
         flat.u_min = flat.v_min = 0, flat.u_max = flat.v_max = 1, flat.u_samples = flat.v_samples = 2;
         S::SurfaceT& of = *s.node(s.solid).kind.AsSurface();
         of.source.Set(std::move(flat));
         of.body = false, of.bend = as({u, v, s.b.param(2) + u});
         s.node(s.group).cut_by = {s.cutters[0]};
       }, "CUT_UNSUPPORTED"},
  };
  for (const Case& c : cases) {
    Opened s(c.count);
    c.change(s);
    ir::Diagnostics d;
    const auto built = ir::build_package(s.wire(), d);
    const auto open = built ? ir::parse_container(built->file, ir::Verify::Full, d) : std::nullopt;
    EXPECT_FALSE(open && SceneEvaluator::create(*open, d)) << c.what;
    EXPECT_NE(messages(d).find(c.what), std::string::npos) << messages(d);
    EXPECT_NE(messages(d).find(c.code), std::string::npos) << messages(d);
  }
}

}  // namespace
}  // namespace palladion::eval::test
