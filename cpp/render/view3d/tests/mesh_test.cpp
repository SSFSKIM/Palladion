#include "palladion/render/view3d/mesh.h"

#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/gpu/trace.h"
#include "store.h"
#include "palladion/render/regions/counters.h"

namespace palladion::render::view3d {
namespace {

using Bytes = std::vector<std::uint8_t>;
using gpu::DeviceClass;
using gpu::RangeState;
using gpu::trace::TraceDevice;

Bytes mesh(const std::vector<double>& positions, const std::vector<std::uint32_t>& indices,
           const std::vector<double>& normals = {}) {
  flatbuffers::FlatBufferBuilder b;
  b.Finish(schema::CreateMeshDataDirect(b, &positions, normals.empty() ? nullptr : &normals, nullptr, &indices));
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

ResourceFn resource(const Bytes& bytes) {
  return [&bytes](const ir::Hash&) { return std::span<const std::uint8_t>(bytes); };
}

// One mesh, loaded.
struct Loaded : PackedMesh {
  std::shared_ptr<const loop::ResidentSet> set;
};
Loaded load(TestStore& store, const Bytes& bytes) {
  const auto set = resident_meshes(store, {ir::blake3(bytes)}, resource(bytes));
  return {packed_mesh(set->layout(0)), set};
}

void expect_mesh(const Loaded& mesh, const std::vector<float>& vertices, const std::vector<std::uint32_t>& indices) {
  const auto& range = TestStore::range(*mesh.set);
  ASSERT_EQ(range->state(), RangeState::Published);
  ASSERT_EQ(mesh.index_offset, vertices.size() * sizeof(float));
  ASSERT_EQ(mesh.index_count, indices.size());
  ASSERT_EQ(range->bytes(), mesh.index_offset + indices.size() * sizeof(std::uint32_t));
  ASSERT_NE(range->cpu(), nullptr);
  std::vector<float> v(vertices.size());
  std::vector<std::uint32_t> i(indices.size());
  std::memcpy(v.data(), range->cpu(), mesh.index_offset);
  std::memcpy(i.data(), range->cpu() + mesh.index_offset, i.size() * sizeof(std::uint32_t));
  EXPECT_EQ(v, vertices);
  EXPECT_EQ(i, indices);
}

// A store sees the packed layout's name and exact size, and may load it at any later time and again: the loader keeps
// what it reads.
TEST(View3dMesh, TheRequestCanBeLoadedLongAfterItWasMade) {
  struct Probe final : loop::ResidentStore {
    std::vector<loop::ResidentRequest> asked;
    std::shared_ptr<const loop::ResidentSet> request(std::span<const loop::ResidentRequest> r) override {
      asked.assign(r.begin(), r.end());
      return nullptr;
    }
    std::uint64_t sampler(const gpu::SamplerDesc&) const override { return 0; }
  } store;
  auto bytes = std::make_shared<const Bytes>(mesh({-1,0,0, 0,2,0, 0,0,3, 100,100,100}, {0,1,2}));
  const std::weak_ptr<const Bytes> life = bytes;
  const ir::Hash id = ir::blake3(*bytes);
  EXPECT_EQ(resident_meshes(store, {id, id}, [bytes](const ir::Hash&) { return std::span<const std::uint8_t>(*bytes); }), nullptr);
  bytes.reset();
  const loop::ResidentRequest& r = store.asked.at(0);
  EXPECT_EQ(r.layout, "view3d.mesh.packed");
  EXPECT_EQ(r.version, 3u);
  EXPECT_EQ(r.contents, (std::vector<ir::Hash>{id, id}));
  const auto layout = r.loader->measure(id);
  EXPECT_EQ(layout.bytes, 3u * (24 + 4));
  EXPECT_EQ(packed_mesh(layout).bounds.lo, (scene::Vec3{-1,0,0})) << "only the vertices drawn count";
  EXPECT_EQ(packed_mesh(layout).bounds.hi, (scene::Vec3{0,2,3}));
  std::vector<std::byte> first(layout.bytes), again(layout.bytes, std::byte{1});
  regions::ProducerCounts counts;
  regions::CounterScope scope(&counts);
  EXPECT_THROW(r.loader->write(id, layout, std::span(first).first(layout.bytes - 1)), std::invalid_argument);
  EXPECT_EQ(counts.mesh_upload_bytes, 0u);
  r.loader->write(id, layout, first);
  r.loader->write(id, layout, again);
  EXPECT_EQ(first, again);
  EXPECT_EQ(counts.mesh_upload_bytes, 168u);
  store.asked.clear();
  EXPECT_TRUE(life.expired());
}

TEST(View3dMesh, FlatFacesUseDoublePositionsBeforePackingAndSplitSharedCorners) {
  auto trace = TraceDevice::create(DeviceClass::VulkanCore);
  TestStore store(trace->device());
  // A and B coincide in float. Rounding before the cross product loses the first normal.
  constexpr float x = 16777216;
  const auto m = load(store, mesh({x, 0, 0, x + 1.0, 0, 0, x, 2, 0, x, 0, 3}, {0, 1, 2, 0, 2, 3, 0, 0, 0}));
  EXPECT_EQ(m.index_count, 9u);
  expect_mesh(m, {
      x, 0, 0, 0, 0, 1,  x, 0, 0, 0, 0, 1,  x, 2, 0, 0, 0, 1,
      x, 0, 0, 1, 0, 0,  x, 2, 0, 1, 0, 0,  x, 0, 3, 1, 0, 0,
      x, 0, 0, 0, 0, 0,  x, 0, 0, 0, 0, 0,  x, 0, 0, 0, 0, 0}, {0, 1, 2, 3, 4, 5, 6, 7, 8});
}

TEST(View3dMesh, AuthoredNormalsKeepTheIndexedStream) {
  auto trace = TraceDevice::create(DeviceClass::AppleTile);
  TestStore store(trace->device());
  const auto m = load(store, mesh({0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0}, {0, 1, 2, 2, 3, 0},
                                  {1, 0, 0, 0, 1, 0, 0, 0, 1, -1, 0, 0}));
  expect_mesh(m, {0, 0, 0, 1, 0, 0,  1, 0, 0, 0, 1, 0,
                  1, 1, 0, 0, 0, 1,  0, 1, 0, -1, 0, 0}, {0, 1, 2, 2, 3, 0});
}

// What images lie by follows the indices, a corner of a flat face with its own.
TEST(View3dMesh, CoordinatesAndTangentsFollowTheIndicesWhereThereAreSome) {
  auto trace = TraceDevice::create(DeviceClass::VulkanCore);
  TestStore store(trace->device());
  const std::vector<double> p{0, 0, 0, 1, 0, 0, 0, 1, 0}, n{0, 0, 1, 0, 0, 1, 0, 0, 1}, uv{.1, .2, .3, .4, .5, .6},
      t{1, 0, 0, 1, 0, 1, 0, -1, 0, 0, 1, 1};
  const std::vector<std::uint32_t> at{0, 2, 1};
  for (const bool smooth : {true, false}) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(schema::CreateMeshDataDirect(b, &p, smooth ? &n : nullptr, nullptr, &at, nullptr, nullptr, &uv, &t));
    const auto m = load(store, {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()});
    EXPECT_EQ(m.skin.uv, 0u);
    EXPECT_EQ(m.skin.uv2, 21u);
    EXPECT_EQ(m.skin.tangent, 27u);
    ASSERT_EQ(TestStore::range(*m.set)->bytes(), 39u * 4);
    std::vector<float> got(18);
    std::memcpy(got.data(), TestStore::range(*m.set)->cpu() + 21 * 4, 72);
    EXPECT_EQ(got, (smooth ? std::vector<float>{.1f, .2f, .3f, .4f, .5f, .6f, 1, 0, 0, 1, 0, 1, 0, -1, 0, 0, 1, 1}
                           : std::vector<float>{.1f, .2f, .5f, .6f, .3f, .4f, 1, 0, 0, 1, 0, 0, 1, 1, 0, 1, 0, -1}));
  }
}

TEST(View3dMesh, MalformedOrMissingResourceNeverReachesTheDevice) {
  auto trace = TraceDevice::create(DeviceClass::VulkanCore);
  TestStore store(trace->device());
  const auto refused = [&](const ir::Hash& hash, const ResourceFn& resources) {
    try {
      resident_meshes(store, {hash}, resources);
      ADD_FAILURE() << "accepted mesh " << hash.hex();
    } catch (const std::runtime_error& e) {
      const std::string message = e.what();
      EXPECT_NE(message.find(hash.hex()), std::string::npos) << message;
      EXPECT_NE(message.find("TIER1_RESOURCE_INVALID"), std::string::npos) << message;
    }
  };
  const std::vector<double> p{0, 0, 0, 1, 0, 0, 0, 1, 0};
  const auto made = trace->allocationsMade();
  refused({}, {});
  for (const auto& bytes : {Bytes{1, 2, 3}, mesh(p, {}), mesh(p, {0, 1}), mesh(p, {0, 1, 3}),
                            mesh(p, {0, 1, 2}, {1, 0, 0}),
                            mesh({0, 0, 0, 1, 0, 0, 0, 1, std::numeric_limits<double>::infinity()}, {0, 1, 2})})
    refused(ir::blake3(bytes), resource(bytes));
  EXPECT_EQ(trace->allocationsMade(), made);
}

// Which triangle lies across each side: by the corners' places, since those of a hard edge are apart; each its own at the
// surface's end; and where three meet along one side, they lead round.
TEST(View3dMesh, ARingLeadsAcrossEachSide) {
  const std::vector<double> square{0,0,0, 1,0,0, 1,1,0, 0,1,0};
  EXPECT_EQ(rings_of(square, std::vector<std::uint32_t>{0,1,2, 0,2,3}), (std::vector<std::uint32_t>{0,0,1, 0,1,1}));
  // The same with corners of its own for the second, one of them at minus zero.
  const std::vector<double> apart{0,0,0, 1,0,0, 1,1,0, -0.0,0,0, 1,1,0, 0,1,0};
  EXPECT_EQ(rings_of(apart, std::vector<std::uint32_t>{0,1,2, 3,4,5}), (std::vector<std::uint32_t>{0,0,1, 0,1,1}));
  const std::vector<double> fan{0,0,0, 1,0,0, 0,1,0, 0,0,1, 0,-1,0};
  const auto three = rings_of(fan, std::vector<std::uint32_t>{0,1,2, 0,1,3, 1,0,4});
  std::vector<std::uint32_t> round{three[0], three[3], three[6]};
  std::ranges::sort(round);
  EXPECT_EQ(round, (std::vector<std::uint32_t>{0,1,2})) << "each is reached once";
  for (std::uint32_t t = 0, at = 0; t < 3; ++t) {
    at = three[3 * at];
    EXPECT_EQ(at == 0, t == 2) << "in one round of three";
  }
  EXPECT_TRUE(rings_of({}, {}).empty());
}

// The coarser lists of a mesh lie behind its own, and each has its rings behind the mesh's: from a triangle across a side
// lies one of the same list that has two of its corners. With corners of its own a face (no normals) it is the same surface.
TEST(View3dMesh, EachCoarserListHasRingsOfItsOwn) {
  constexpr std::uint32_t across = 24, up = 12;
  std::vector<double> at{0, 0, 1};
  for (std::uint32_t j = 1; j < up; ++j)
    for (std::uint32_t i = 0; i < across; ++i) {
      const double a = 2 * 3.14159265358979 * i / across, b = 3.14159265358979 * j / up;
      at.insert(at.end(), {std::cos(a) * std::sin(b), std::sin(a) * std::sin(b), std::cos(b)});
    }
  at.insert(at.end(), {0, 0, -1});
  const std::uint32_t last = std::uint32_t(at.size() / 3) - 1;
  const auto v = [&](std::uint32_t j, std::uint32_t i) { return 1 + (j - 1) * across + i % across; };
  std::vector<std::uint32_t> of;
  for (std::uint32_t i = 0; i < across; ++i) {
    of.insert(of.end(), {0, v(1, i), v(1, i + 1), last, v(up - 1, i + 1), v(up - 1, i)});
    for (std::uint32_t j = 1; j + 1 < up; ++j) of.insert(of.end(), {v(j, i), v(j + 1, i), v(j + 1, i + 1), v(j, i), v(j + 1, i + 1), v(j, i + 1)});
  }
  for (const bool smooth : {true, false}) {
    SCOPED_TRACE(smooth);
    const Bytes bytes = smooth ? mesh(at, of, at) : mesh(at, of);
    const ir::Hash id = ir::blake3(bytes);
    const auto loaded = [&](const loop::ResidentRequest& r, loop::ResidentLayout& layout) {
      layout = r.loader->measure(id);
      std::vector<std::uint32_t> words(layout.bytes / 4);
      r.loader->write(id, layout, std::as_writable_bytes(std::span(words)));
      return words;
    };
    loop::ResidentLayout packed, ring;
    const auto words = loaded(rung_request({id}, resource(bytes)), packed), rings = loaded(mesh_rings({id}, resource(bytes), true), ring);
    const PackedMesh m = packed_mesh(packed);
    ASSERT_EQ(m.index_count, of.size());
    EXPECT_TRUE(std::ranges::equal(std::span(words).subspan(m.index_offset / 4, of.size()), smooth ? of : [&] {
      std::vector<std::uint32_t> each(of.size());
      for (std::uint32_t k = 0; k < each.size(); ++k) each[k] = k;
      return each;
    }())) << "its own first";
    const auto corners = [&](std::uint32_t t) {
      std::set<std::array<std::uint32_t, 3>> out;
      for (std::uint32_t k = 0; k < 3; ++k) {
        const std::uint32_t* const from = &words[6 * std::size_t(words[m.index_offset / 4 + 3 * std::size_t(t) + k])];
        out.insert({from[0], from[1], from[2]});
      }
      return out;
    };
    std::uint32_t before = m.index_count, lists = 0;
    for (const shapes::Rung& r : m.rungs) {
      if (!r.count) break;
      ++lists;
      EXPECT_EQ(r.first, before);
      EXPECT_LT(r.count, before) << "fewer";
      before = r.first + r.count;
      ASSERT_LE(before, rings.size());
      for (std::uint32_t side = r.first; side < before; ++side) {
        const std::uint32_t beside = rings[side];
        ASSERT_GE(beside, r.first / 3);
        ASSERT_LT(beside, before / 3);
        ASSERT_NE(beside, side / 3) << "a closed surface has no end";
        const auto a = corners(side / 3), b = corners(beside);
        ASSERT_EQ(std::ranges::count_if(a, [&](const auto& c) { return b.contains(c); }), 2);
      }
    }
    EXPECT_GE(lists, 2u);
    EXPECT_EQ(rings.size(), before);
  }
}

// A mesh whose points a kernel works out has no places to go by: two of its corners are at one where they are of one point.
TEST(View3dMesh, ARingOfAPosedMeshGoesByItsPoints) {
  const auto rings = [](std::uint32_t points, const std::vector<std::uint32_t>& faces, const std::vector<std::uint32_t>& of) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(schema::CreateShapeMeshDirect(b, points, &faces, of.empty() ? nullptr : &of));
    const Bytes bytes(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
    auto trace = TraceDevice::create(DeviceClass::VulkanCore);
    TestStore store(trace->device());
    const std::vector<loop::ResidentRequest> asked{shape_rings({ir::blake3(bytes)}, resource(bytes))};
    const auto set = store.request(asked);
    std::vector<std::uint32_t> out(faces.size());
    EXPECT_EQ(TestStore::range(*set)->bytes(), out.size() * 4);
    std::memcpy(out.data(), TestStore::range(*set)->cpu(), out.size() * 4);
    // The same of the blobs, where a sample has faces of its own.
    struct Kept final : ir::Blobs {
      explicit Kept(const Bytes& b) : bytes(b) {}
      Held open(const ir::Hash&, bool) const override { return {bytes, nullptr}; }
      const Bytes bytes;
    };
    TestStore other(trace->device());
    const std::vector<loop::ResidentRequest> kept{shape_rings({ir::blake3(bytes)}, [](const ir::Hash&) { return std::span<const std::uint8_t>{}; }, std::make_shared<const Kept>(bytes))};
    const auto theirs = other.request(kept);
    EXPECT_EQ(TestStore::range(*theirs)->bytes(), out.size() * 4);
    EXPECT_EQ(std::memcmp(out.data(), TestStore::range(*theirs)->cpu(), out.size() * 4), 0);
    return out;
  };
  EXPECT_EQ(rings(4, {0,1,2, 0,2,3}, {}), (std::vector<std::uint32_t>{0,0,1, 0,1,1}));
  EXPECT_EQ(rings(40, {0,1,2, 3,4,5}, {30,1,2, 30,2,3}), (std::vector<std::uint32_t>{0,0,1, 0,1,1}));
}

}  // namespace
}  // namespace palladion::render::view3d
