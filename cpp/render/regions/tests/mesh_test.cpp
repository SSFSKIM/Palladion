#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

#include "palladion/render/regions/mesh.h"

namespace palladion::render::regions {
namespace {

constexpr scene::Mat4 identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
using Ranges = std::vector<IndexRange>;

struct Surface {
  std::vector<float> vertices;
  std::vector<U> indices;

  Surface(U nx, U ny) {
    // Interleaved attributes aren't positions; the indexing reuses vertices between rows.
    vertices.reserve(6 * (nx + 1) * (ny + 1));
    indices.reserve(6 * nx * ny);
    for (U j = 0; j <= ny; ++j) {
      for (U i = 0; i <= nx; ++i) {
        const float x = 2.f * i / nx - 1, y = 2.f * j / ny - 1;
        vertices.insert(vertices.end(), {x, y, .5f + .2f * x * y, -42.f, 22.f, 3.f});
        if (i && j) {
          const U a = (j - 1) * (nx + 1) + i - 1, b = a + nx + 1;
          indices.insert(indices.end(), {a, a + 1, b, b, a + 1, b + 1});
        }
      }
    }
  }
};

TEST(MeshClusters, PackingKeepsEveryIndexAndPrimitiveAcrossGapsAndTheShortTail) {
  const IndexRange runs[] = {{192, 384}, {960, 192}, {1536, 9}};
  auto packed = pack_draw(runs);
  ASSERT_EQ(packed.vertices, 585u);
  ASSERT_EQ(packed.blocks, (std::vector<U>{192, 384, 960, 1536}));
  U vid = 0;
  for (auto r : runs)
    for (U j = 0; j < r.index_count; ++j, ++vid) {
      U at = packed.blocks[vid / 192] + vid % 192;
      ASSERT_EQ(at, r.first_index + j);
      ASSERT_EQ(at / 3, r.first_primitive() + j / 3);
    }
  EXPECT_THROW(pack_draw(std::array<IndexRange, 2>{{{0, 3}, {384, 192}}}), std::invalid_argument);
}

TEST(MeshClusters, AThinObliqueMeshDoesNotInvalidateTheWholeView) {
  std::vector<float> vertices;
  std::vector<U> indices;
  for (U i = 0; i < 1024; ++i) {
    const float x = (float(i) - 512) / 512;
    vertices.insert(vertices.end(), {x, x, .5f, x + .001f, x, .5f, x, x + .001f, .5f});
    indices.insert(indices.end(), {3*i, 3*i+1, 3*i+2});
  }
  MeshClusters mesh(vertices, indices);
  auto m = identity;
  m[1] = .5f;
  m[5] = -.5f;
  const auto r = project(mesh.bounds(), m, 512, 512);
  ASSERT_TRUE(r);
  EXPECT_LT(r->y1 - r->y0, 160u);
  EXPECT_LT(r->y0, 256u);
  EXPECT_GT(r->y1, 256u);
}

TEST(MeshClusters, DistantRaggedSpansSkipTheMiddleAndCoalesceRows) {
  // A million triangles; touching opposite corners mustn't turn into one frame-wide union.
  constexpr U nx = 1024, ny = 512, w = 3841, h = 2161;
  const auto mesh = [] {
    Surface s(nx, ny);
    return MeshClusters(s.vertices, s.indices, 6);
  }();  // the input arrays no longer exist
  const Region spans{{w - 102, 0, w, 60}, {0, h - 35, 90, h}, {0, h - 46, 61, h - 10},
                     {w - 102, 0, w, 60}};
  Ranges out;
  mesh.select(identity, w, h, spans, out);
  ASSERT_GE(out.size(), 2u);
  EXPECT_EQ(out.front().first_index, 0u);
  EXPECT_EQ(out.back().first_index + out.back().index_count, nx * ny * 6);
  U submitted = 0;
  for (auto r : out) submitted += r.index_count;
  EXPECT_LT(submitted, nx * ny * 6 / 20);
  EXPECT_LT(out.size(), 64u);
}

TEST(MeshClusters, PerspectiveRegionQueriesIncludeEveryCoveredPrimitiveInOriginalOrder) {
  const Surface s(71, 39);  // deliberately not multiples of common cluster sizes
  const MeshClusters mesh(s.vertices, s.indices, 6);
  constexpr U w = 503, h = 277;
  const Region dirty{{13, 130, 80, 171}, {292, 40, 293, 100}, {220, 90, 350, 111}, {0, 275, w, h}};
  Ranges out;
  for (int step = -5; step <= 5; ++step) {
    scene::Mat4 m = identity;
    m[1] = .09f * step;
    m[4] = -.07f * step;
    m[3] = .04f * step;
    m[7] = -.16f;
    m[12] = .11f * step;
    m[13] = -.05f * step;
    m[15] = 1.2f;
    mesh.select(m, w, h, dirty, out);
    std::vector<bool> selected(s.indices.size() / 3);
    U end = 0;
    for (auto r : out) {
      if (end) ASSERT_GT(r.first_index, end);  // no duplicate, reversed or unmerged adjacent ranges
      ASSERT_EQ(r.first_index % 3, 0u);
      ASSERT_EQ(r.index_count % 3, 0u);
      ASSERT_GT(r.index_count, 0u);
      ASSERT_LE(std::uint64_t(r.first_index) + r.index_count, s.indices.size());
      ASSERT_EQ(r.first_primitive(), r.first_index / 3);
      end = r.first_index + r.index_count;
      for (U i = 0; i < r.index_count / 3; ++i) selected[r.first_primitive() + i] = true;
    }
    // Independent reference: project each indexed vertex as in the shader. Since w is
    // positive, the projected triangle lies inside the extrema of its projected vertices.
    U hits = 0;
    for (U t = 0; t < selected.size(); ++t) {
      float x0 = INFINITY, x1 = -INFINITY, y0 = INFINITY, y1 = -INFINITY;
      for (U k = 0; k < 3; ++k) {
        const float* p = &s.vertices[6 * s.indices[t * 3 + k]];
        auto dot = [&](U row) {
          return m[row] * p[0] + m[row + 4] * p[1] + m[row + 8] * p[2] + m[row + 12];
        };
        const float x = .5f * w * (1 + dot(0) / dot(3)), y = .5f * h * (1 - dot(1) / dot(3));
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y);
      }
      for (auto d : dirty) {
        if (x0 >= d.x1 || x1 < d.x0 || y0 >= d.y1 || y1 < d.y0) continue;
        ASSERT_TRUE(selected[t]) << "step " << step << ", primitive " << t;
        ++hits;
        break;
      }
    }
    EXPECT_GT(hits, 0u);
    EXPECT_LT(std::count(selected.begin(), selected.end(), true), std::ssize(selected));
  }
}

TEST(MeshClusters, SmallInstancesUseTheirOwnPoseAndReplaceThePreviousResults) {
  const std::array<float, 9> xyz{-.4f, -.4f, .5f, .4f, -.4f, .5f, 0, .4f, .5f};
  const std::array<U, 3> indices{2, 0, 1};
  const MeshClusters mesh(xyz, indices);
  const Region centre{{511, 499, 513, 501}};  // inside the triangle, no vertex inside
  Ranges out;
  for (int i = -8; i <= 8; ++i) {
    auto m = identity;
    m[12] = .5f * i;
    mesh.select(m, 1024, 1000, centre, out);
    EXPECT_EQ(out, (i == 0 ? Ranges{{0, 3}} : Ranges{}));
  }
  mesh.select(identity, 1024, 1000, centre, out);
  mesh.select(identity, 1024, 1000, Region{{2, 1, 2, 7}, {1024, 0, 2048, 1000}}, out);
  EXPECT_TRUE(out.empty());
  auto r = project(mesh.bounds(), identity, 1024, 1000);
  ASSERT_TRUE(r);
  EXPECT_TRUE(r->x0 <= 307 && r->x1 >= 717 && r->y0 <= 300 && r->y1 >= 700);
}

TEST(MeshClusters, UnsafeClippingAndUnrepresentablePositionsCannotDiscardWork) {
  std::array<float, 9> xyz{-.1f, -.2f, .4f, .1f, -.2f, .6f, 0, .2f, .6f};
  const std::array<U, 3> indices{0, 1, 2};
  const MeshClusters mesh(xyz, indices);
  const Region distant{{0, 0, 10, 10}};
  Ranges out;
  auto retain = [&](const MeshClusters& resident, scene::Mat4 m) {
    resident.select(m, 1000, 1000, distant, out);
    EXPECT_EQ(out, (Ranges{{0, 3}}));
  };
  auto m = identity;
  m[15] = .5f;  // straddles the reversed-Z near plane, even with positive w
  retain(mesh, m);
  m[11] = -1;  // w itself now changes sign
  retain(mesh, m);
  m = identity;
  m[9] = std::numeric_limits<float>::quiet_NaN();
  retain(mesh, m);
  xyz[5] = std::numeric_limits<float>::infinity();
  const MeshClusters unknown(xyz, indices);
  EXPECT_TRUE(unknown.bounds().empty());
  retain(unknown, identity);
  unknown.select(identity, 1000, 1000, {}, out);
  EXPECT_TRUE(out.empty());
}

TEST(MeshClusters, MalformedStreamsNeverReadPastTheVertices) {
  const std::array<float, 9> xyz{};
  const std::array<U, 3> indices{0, 1, 2};
  EXPECT_THROW(MeshClusters(xyz, indices, 2), std::invalid_argument);
  EXPECT_THROW(MeshClusters(xyz, indices, 4), std::invalid_argument);
  EXPECT_THROW(MeshClusters(xyz, std::span(indices).first(2)), std::invalid_argument);
  EXPECT_THROW(MeshClusters(xyz, (std::array<U, 3>{0, 1, UINT32_MAX})), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::render::regions
