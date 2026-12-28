// Images on a surface (package.fbs SurfaceMap; C5) from a package to a frame: where on the image a place of the surface
// is, what moves it, and what is refused by name.
#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <vector>

#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using K = S::SurfaceMapKind;

/// A triangle with coordinates and tangents, and an image of 2 x 1.
struct Imaged : Package {
  std::uint32_t mesh, image;
  explicit Imaged(bool uvs = true, bool tangents = true) {
    flatbuffers::FlatBufferBuilder fb;
    const std::vector<double> p{0, 0, 0, 1, 0, 0, 0, 1, 0}, uv{0, 0, 1, 0, 0, 1}, t{1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1};
    const std::vector<std::uint32_t> at{0, 1, 2};
    fb.Finish(S::CreateMeshDataDirect(fb, &p, nullptr, uvs ? &uv : nullptr, &at, nullptr, nullptr, nullptr, tangents ? &t : nullptr));
    S::SurfaceT s;
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref({fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()}));
    s.source.Set(std::move(m));
    S::NodeKindUnion k;
    k.Set(std::move(s));
    mesh = add(std::move(k), 0, "Mesh");
    S::ImagePaintT i;
    i.data = std::make_unique<S::ResourceRef>(ref(image_data(2, 1, std::vector<std::uint8_t>(8, 200))));
    S::NodeKindUnion q;
    q.Set(std::move(i));
    image = add(std::move(q), 0, "ImagePaint");
    camera();
    this->t().root = frames(3);
  }
  S::SurfaceT& surface() { return *pkg->composition->nodes[mesh]->kind.AsSurface(); }
  S::ImagePaintT& paint() { return *pkg->composition->nodes[image]->kind.AsImagePaint(); }
  S::SurfaceMapT& put(K kind) {
    auto m = std::make_unique<S::SurfaceMapT>();
    m->kind = kind;
    m->paint = std::make_unique<S::PaintUseT>();
    m->paint->node = image;
    surface().maps.push_back(std::move(m));
    return *surface().maps.back();
  }
};

TEST(SurfaceMaps, AnImageLiesWhereItsOwnTurnAndTheSurfacesUsePutIt) {
  Imaged s;
  auto& m = s.put(K::Color);
  m.paint->place = std::make_unique<S::Affine2d>(std::array<double, 6>{2, 0, 0, 3, 10, 20});
  s.base(s.image, P::Translation, constant({1, 2, 0}));
  s.base(s.image, P::Scale, constant({4, 5, 1}));
  s.paint().wrap_u = S::Spread::Repeat;
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto scene = e->evaluate(0);
  const auto& paints = scene.nodes[s.mesh].paints;
  ASSERT_TRUE(paints && paints->maps.size() == 1);
  const EvaluatedPaint& got = paints->maps[0];
  EXPECT_EQ(got.place, (std::array<double, 6>{8, 0, 0, 15, 12, 26}));
  EXPECT_EQ(got.size, (std::array<double, 2>{2, 1}));
  EXPECT_EQ(got.wrap_u, S::Spread::Repeat);
  EXPECT_EQ(got.wrap_v, S::Spread::Pad);
}

TEST(SurfaceMaps, WhatCannotBeReadIsRefusedByName) {
  struct Case {
    const char* what;
    std::function<void(Imaged&)> change;
    const char* code = "SURFACE_MAP_INVALID";
    bool uvs = true, tangents = true;
  };
  const Case cases[] = {
      {"two of a kind", [](Imaged& s) { s.put(K::Color), s.put(K::Color); }},
      {"out of the order", [](Imaged& s) { s.put(K::Normal), s.put(K::Color); }},
      {"names no definition", [](Imaged& s) { s.put(K::Color).paint->node = 99; }},
      {"is a Surface; of the paints only an ImagePaint", [](Imaged& s) { s.put(K::Color).paint->node = s.mesh; }, "PAINT_UNSUPPORTED"},
      {"is tinted", [](Imaged& s) { s.put(K::Color), s.paint().tinted = true; }},
      {"a strength of 2; one is from 0 to 1", [](Imaged& s) { s.put(K::Occlusion).strength = 2; }},
      {"which only a normal and an occlusion have", [](Imaged& s) { s.put(K::Color).strength = .5; }},
      {"gives an alpha", [](Imaged& s) { s.put(K::Emission).alpha = true; }},
      {"lies by a set of coordinates", [](Imaged& s) { s.put(K::Color).uv_set = 2; }},
      {"has a cut and no Cut image", [](Imaged& s) { s.surface().cut = .5; }},
      {"is a file: a surface's is its pixels",
       [](Imaged& s) { s.blob("picture"), s.put(K::Color), s.paint().data = std::make_unique<S::ResourceRef>(s.ref(image_file(2, 1, 1, true))); }, "PACKAGE_INVALID"},
      {"no coordinates for its Color image", [](Imaged& s) { s.put(K::Color); }, "SURFACE_MAP_INVALID", false, false},
      {"no tangents for its Normal image", [](Imaged& s) { s.put(K::Normal); }, "SURFACE_MAP_INVALID", true, false},
  };
  for (const Case& c : cases) {
    Imaged s(c.uvs, c.tangents);
    c.change(s);
    ir::Diagnostics d;
    const auto built = ir::build_package(s.wire(), d);  // what the mesh lacks shows when the package opens
    const auto open = built ? ir::parse_container(built->file, ir::Verify::Full, d) : std::nullopt;
    EXPECT_FALSE(open && SceneEvaluator::create(*open, d)) << c.what;
    EXPECT_NE(messages(d).find(c.what), std::string::npos) << messages(d);
    EXPECT_NE(messages(d).find(c.code), std::string::npos) << messages(d);
  }
}

}  // namespace
}  // namespace palladion::eval::test
