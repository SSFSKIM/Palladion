// A clear solid (package.fbs ClearBody; C12) from a package to the evaluator: what one may state, and what is refused by name.
#include <gtest/gtest.h>

#include <functional>
#include <limits>
#include <string>
#include <vector>

#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

/// A mesh or a formula's surface that is clear, and a camera.
struct Glass : Package {
  std::uint32_t thing;
  explicit Glass(bool formula = false) {
    thing = formula ? surface(0, b.param(0), b.param(1), b.constant(0)) : mesh(0);
    solid().clear = std::make_unique<S::ClearBodyT>();
    camera();
    t().root = frames(2);
  }
  S::SurfaceT& solid() { return *pkg->composition->nodes[thing]->kind.AsSurface(); }
  S::ClearBodyT& body() { return *solid().clear; }
};

/// What is said of it, or nothing where a frame of it is made.
std::string refusal(Glass& s) {
  ir::Diagnostics d;
  const auto built = ir::build_package(s.wire(), d);
  const auto open = built ? ir::parse_container(built->file, ir::Verify::Full, d) : std::nullopt;
  const auto made = open ? SceneEvaluator::create(*open, d) : std::nullopt;
  if (made) made->evaluate(0);
  return messages(d);
}

TEST(SurfaceClear, ABodyIsTakenWithinItsBounds) {
  struct Case {
    const char* what;
    std::function<void(Glass&)> change;
    bool formula = false;
  };
  const Case cases[] = {
      {"glass, as thick as it is", [](Glass&) {}},
      {"a bubble", [](Glass& s) { s.body().ior = 1; }},
      {"the largest index", [](Glass& s) { s.body().ior = 4; }},
      {"a depth of its own", [](Glass& s) { s.body().depth = 1e-6; }},
      {"a pane", [](Glass& s) { s.body().thin = true; }},
      {"a formula with a depth", [](Glass& s) { s.body().depth = 2; }, true},
      {"a formula's pane", [](Glass& s) { s.body().thin = true; }, true},
      {"one that fades", [](Glass& s) { s.base(s.thing, P::Opacity, constant({.5})); }},
      {"both of its sides, which it has anyway", [](Glass& s) { s.solid().double_sided = true; }},
  };
  for (const Case& c : cases) {
    Glass s(c.formula);
    c.change(s);
    EXPECT_EQ(refusal(s), "") << c.what;
  }
}

TEST(SurfaceClear, WhatCannotBeDrawnIsRefusedByName) {
  struct Case {
    const char* says;
    std::function<void(Glass&)> change;
    bool formula = false;
  };
  const Case cases[] = {
      {"bends light by 0.5; an index is from 1", [](Glass& s) { s.body().ior = .5; }},
      {"bends light by 4.5", [](Glass& s) { s.body().ior = 4.5; }},
      {"that bends light by", [](Glass& s) { s.body().ior = std::numeric_limits<double>::quiet_NaN(); }},
      {"with a depth of -1", [](Glass& s) { s.body().depth = -1; }},
      {"with a depth of", [](Glass& s) { s.body().depth = std::numeric_limits<double>::infinity(); }},
      {"given by a formula and without a depth", [](Glass&) {}, true},
      {"with a colour by value on it",
       [](Glass& s) {
         auto by = std::make_unique<S::ColorByT>();
         by->value = S::SurfaceValue::Z;
         s.solid().color_by = std::move(by);
       }},
      {"with lines on it",
       [](Glass& s) {
         s.body().depth = 1;
         auto l = std::make_unique<S::SurfaceLinesT>();
         l->u = l->v = 3, l->color = std::make_unique<S::Vec3>(1, 1, 1), l->width = .01;
         s.solid().lines = std::move(l);
       },
       true},
      {"with images on it",
       [](Glass& s) {
         auto m = std::make_unique<S::SurfaceMapT>();
         m->paint = std::make_unique<S::PaintUseT>();
         m->paint->node = s.image_paint(image_data(2, 1, std::vector<std::uint8_t>(8, 200)));
         s.solid().maps.push_back(std::move(m));
       }},
      {"below a node that is cut",
       [](Glass& s) {
         S::NodeKindUnion c;
         c.Set(S::CutterT{});
         s.pkg->composition->nodes[s.thing]->cut_by = {s.add(std::move(c), 0, "HalfSpace")};
       }},
      {"it is drawn without light", [](Glass& s) { s.pkg->composition->nodes[s.thing]->domain = S::RadiometricDomain::DisplayReferred; }},
      {"its mesh has a colour at each vertex",
       [](Glass& s) {
         flatbuffers::FlatBufferBuilder fb;
         const std::vector<double> p{0, 0, 0, 1, 0, 0, 0, 1, 0};
         const std::vector<std::uint32_t> at{0, 1, 2};
         const std::vector<float> colors(9, .5f);
         S::MeshDataT m;
         m.positions = p, m.indices = at, m.colors = colors;
         fb.Finish(S::MeshData::Pack(fb, &m));
         s.solid().source.AsMeshResource()->data = std::make_unique<S::ResourceRef>(s.ref({fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()}));
       }},
  };
  for (const Case& c : cases) {
    Glass s(c.formula);
    c.change(s);
    const std::string got = refusal(s);
    EXPECT_NE(got.find(c.says), std::string::npos) << c.says << ": " << got;
    EXPECT_NE(got.find("SURFACE_CLEAR_INVALID"), std::string::npos) << c.says << ": " << got;
  }
}

}  // namespace
}  // namespace palladion::eval::test
