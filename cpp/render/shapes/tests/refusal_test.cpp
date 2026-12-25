// What of such a mesh is not drawn yet is refused by name, and what is drawn is not.
#include <gtest/gtest.h>

#include <functional>

#include "palladion/eval/tables.h"
#include "palladion/render/shapes/shapes.h"

namespace palladion::render::shapes {
namespace {

std::string why(const std::function<void(scene::Draw3&)>& change, bool blobs = true, bool lit = true) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {16, 9}, v.steps.assign(1, scene::CameraStep{});
  b.view(v);
  scene::Shape s;
  s.samples = {{}}, s.at = {{}}, s.points = s.vertices = 3, s.triangles = 1;
  scene::Draw3 d;
  d.kind = scene::Draw3::Kind::Shape, d.shape = std::make_shared<const scene::Shape>(s), d.entity = 7;
  d.model = {scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  change(d);
  b.draw3(d);
  return refusal(*b.finish(), blobs, lit);
}
scene::SurfaceMap map(schema::SurfaceMapKind kind, bool alpha = false, std::uint8_t set = 0) {
  scene::SurfaceMap m;
  m.kind = kind, m.alpha = alpha, m.uv_set = set;
  return m;
}

TEST(ShapesRefused, NameWhatIsNotDrawnAndTheEntity) {
  using enum schema::SurfaceMapKind;
  const auto says = [](const std::string& all, const char* part) { return all.find(part) != std::string::npos && all.find("entity 7") != std::string::npos; };
  EXPECT_EQ(why([](auto&) {}), "");
  EXPECT_TRUE(says(why([](auto&) {}, false), "blob store"));
  EXPECT_TRUE(says(why([](auto& d) { d.maps = {map(Normal)}; }), "leans its normals"));
  EXPECT_TRUE(says(why([](auto& d) { d.maps = {map(Color, false, 1)}; }), "second set"));
  EXPECT_TRUE(says(why([](auto& d) { d.maps = {map(Cut)}; }), "lets light through"));
  EXPECT_TRUE(says(why([](auto& d) { d.maps = {map(Color, true)}; }), "lets light through"));
  EXPECT_EQ(why([](auto& d) { d.maps = {map(Cut)}; }, true, false), "");
  EXPECT_EQ(why([](auto& d) { d.maps = {map(Color), map(MetalRoughness), map(Occlusion), map(Emission)}, d.vertex_colors = true; }), "");
  const auto copied = std::make_shared<scene::Copied>();
  copied->places = std::make_shared<const eval::RowWork>(), copied->below.resize(1);
  EXPECT_TRUE(says(why([&](auto& d) { d.copied = copied; }), "copied for the rows"));
}

}  // namespace
}  // namespace palladion::render::shapes
