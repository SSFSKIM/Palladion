// Points names the author's points, even if the mesh reordered both its vertices and its points.
#include <gtest/gtest.h>

#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

#include "palladion/eval/point_order.h"
#include "palladion/render/shapes/faces.h"

namespace palladion::render::shapes {
namespace {

using Words = std::vector<std::uint32_t>;
using Bytes = std::vector<std::uint8_t>;

Bytes quad(const Words& vertices, const Words& numbers, const Words& shares = {}) {
  schema::ShapeMeshT m;
  m.points = 4, m.indices = {0, 1, 2, 2, 3, 0};
  m.vertices = vertices, m.numbers = numbers, m.shares = shares;
  flatbuffers::FlatBufferBuilder b;
  b.Finish(schema::ShapeMesh::Pack(b, &m));
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

Words order(const Bytes& mesh) { return eval::point_order(*flatbuffers::GetRoot<schema::ShapeMesh>(mesh.data())); }

TEST(PointOrder, OnlyTheComposedOrderNeedsAnInverse) {
  EXPECT_TRUE(order(quad({}, {})).empty());
  EXPECT_TRUE(order(quad({1, 2, 0, 3}, {2, 0, 1, 3})).empty());
  EXPECT_EQ(order(quad({2, 0, 1, 3}, {})), (Words{1, 2, 0, 3}));
  EXPECT_EQ(order(quad({}, {0, 2, 3, 1})), (Words{0, 3, 1, 2}));
  // Vertices 0, 1, 2, 3 have author numbers 2, 0, 3, 1.
  EXPECT_EQ(order(quad({1, 0, 2, 3}, {0, 2, 3, 1})), (Words{1, 3, 0, 2}));
}

TEST(PointOrder, UvSeamsDoNotSplitAPosedPointOrItsNormal) {
  // One point has two UVs but both vertices use the same normal. The last vertex's
  // index is also the number of points; it cannot double as the missing sentinel.
  const auto seam = quad({1, 2, 1, 3, 0}, {}, {0, 1, 0, 3, 4});
  EXPECT_EQ(order(seam), (Words{4, 0, 1, 3}));
  EXPECT_TRUE(order(quad({0, 1, 2, 3, 0}, {}, {0, 1, 2, 3, 0})).empty());
  // Even shared normals never merge distinct point identities.
  EXPECT_EQ(order(quad({0, 2, 1, 3}, {}, {0, 0, 0, 0})), (Words{0, 2, 1, 3}));
  EXPECT_THROW(order(quad({1, 2, 1, 3, 0}, {}, {0, 1, 2, 3, 4})), std::invalid_argument);
  EXPECT_THROW(order(quad({1, 2, 1, 3, 3}, {}, {0, 1, 0, 3, 3})), std::invalid_argument);
  EXPECT_THROW(order(quad({1, 2, 1, 3, 0}, {0, 1, 2, 2}, {0, 1, 0, 3, 3})), std::invalid_argument);
}

TEST(PointOrder, RefusesAmbiguousOrMissingPointsAtOpen) {
  EXPECT_THROW(order(quad({0, 1, 2, 3, 0}, {})), std::invalid_argument);
  EXPECT_THROW(order(quad({0, 1, 2, 2}, {})), std::invalid_argument);
  EXPECT_THROW(order(quad({0, 1, 2, 4}, {0, 1, 2, 3})), std::invalid_argument);
  EXPECT_THROW(order(quad({}, {0, 1, 2})), std::invalid_argument);
  EXPECT_THROW(order(quad({}, {0, 1, 2, 2})), std::invalid_argument);
  EXPECT_THROW(order(quad({}, {0, 1, 2, 4})), std::invalid_argument);
}

TEST(PointOrder, ResidentInversesKeepTheInputOrderAndDoNotAliasFaces) {
  const auto a = quad({1, 0, 2, 3}, {0, 2, 3, 1}), b = quad({2, 0, 1, 3}, {});
  const auto x = ir::blake3(a), y = ir::blake3(b);
  const std::vector<ir::Hash> ids{x, y, x};
  const auto request = point_order_request(ids, [&](const ir::Hash& id) -> std::span<const std::uint8_t> { return id == x ? a : b; });
  EXPECT_EQ(request.contents, ids);
  EXPECT_NE(request.layout, kFacesLayout);
  ASSERT_TRUE(request.loader);
  for (const auto& id : ids) {
    const auto layout = request.loader->measure(id);
    ASSERT_EQ(layout.bytes, 16u);
    Words words(4);
    request.loader->write(id, layout, std::as_writable_bytes(std::span(words)));
    EXPECT_EQ(words, id == x ? (Words{1, 3, 0, 2}) : (Words{1, 2, 0, 3}));
  }
}

}  // namespace
}  // namespace palladion::render::shapes
