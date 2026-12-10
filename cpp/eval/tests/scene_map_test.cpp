// curve::scene_map (cpp/curve/include/palladion/curve/scene_map.h, C1 K5.c): a draw's map from its
// stored points to scene units is its Draw2D.scene_map where it carries one, else its transform.
#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "palladion/curve/scene_map.h"
#include "palladion/ir/schema.h"

namespace palladion::curve {
namespace {

namespace S = palladion::schema;

std::vector<std::uint8_t> draw(const float (&transform)[6], const float* scene) {
  S::Draw2DT d;
  d.transform = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(transform));
  if (scene) d.scene_map = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(scene, 6));
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::Draw2D::Pack(fbb, &d));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

TEST(SceneMap, IsTheDrawsSceneMapWhereItCarriesOneElseItsTransform) {
  const float transform[6] = {1000, 0, 0, 1000, 312.5f, -40};  // a camera's zoom and move, then the content's
  const float scene[6] = {2, 0, 0.5f, 2, 1, 0.5f};
  const auto with = draw(transform, scene), without = draw(transform, nullptr);
  EXPECT_EQ(scene_map(*flatbuffers::GetRoot<S::Draw2D>(with.data())), (Affine{2, 0, 0.5f, 2, 1, 0.5f}));
  EXPECT_EQ(scene_map(*flatbuffers::GetRoot<S::Draw2D>(without.data())), (Affine{1000, 0, 0, 1000, 312.5f, -40}));
  // Present by structure: the identity is carried, not taken for absence.
  const float identity[6] = {1, 0, 0, 1, 0, 0};
  const auto placed = draw(transform, identity);
  EXPECT_EQ(scene_map(*flatbuffers::GetRoot<S::Draw2D>(placed.data())), (Affine{1, 0, 0, 1, 0, 0}));
}

}  // namespace
}  // namespace palladion::curve
