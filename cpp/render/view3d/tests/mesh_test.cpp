#include "palladion/render/view3d/mesh.h"

#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/gpu/trace.h"
#include "store.h"
#include "palladion/render/loop/residency.h"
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

void expect_mesh(const ResidentMesh& mesh, const std::vector<float>& vertices, const std::vector<std::uint32_t>& indices) {
  const auto& range = TestStore::range(*mesh.entry);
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

TEST(View3dMesh, OnlyTheStoreCanRequestAWriteAndThePackedRangeIsExact) {
  struct Probe final : loop::ResidentStore {
    int requests = 0;
    std::vector<std::byte> packed;
    loop::ResidentAnswer request(const loop::ResidentRequest& req) override {
      ++requests;
      EXPECT_EQ(req.key.layout, "view3d.mesh.packed");
      EXPECT_EQ(req.key.version, 1u);
      if (requests == 1) return {{}, req.label + ": no room"};
      const auto layout = req.measure();
      EXPECT_EQ(layout.bytes, 3u * (24 + 4));
      packed.resize(layout.bytes);
      EXPECT_THROW(req.write(std::span(packed).first(layout.bytes - 1)), std::invalid_argument);
      req.write(packed);
      return {{}, req.label + ": publication failed"};
    }
  } store;
  const auto bytes = mesh({-1,0,0, 0,2,0, 0,0,3, 100,100,100}, {0,1,2});
  int reads = 0;
  ResourceFn lookup = [&](const ir::Hash&) { ++reads; return std::span<const std::uint8_t>(bytes); };
  regions::ProducerCounts counts;
  regions::CounterScope scope(&counts);
  EXPECT_THROW(acquire_mesh(store, ir::blake3(bytes), lookup), std::runtime_error);
  EXPECT_EQ(reads, 0);
  EXPECT_EQ(counts.mesh_upload_bytes, 0u);
  EXPECT_THROW(acquire_mesh(store, ir::blake3(bytes), lookup), std::runtime_error);
  EXPECT_EQ(store.requests, 2);
  EXPECT_EQ(reads, 1);
  EXPECT_EQ(counts.mesh_upload_bytes, 84u);
}

TEST(View3dMesh, SwitchingFetchNeverAliasesTheResidentUsage) {
  auto trace = TraceDevice::create(DeviceClass::VulkanCore);
  TestStore cache(trace->device());
  const auto bytes = mesh({0,0,0, 0,1,0, 1,1,0, 1,0,0}, {2,0,1, 2,3,0},
                          {0,0,1, 0,0,1, 0,0,1, 0,0,1});
  const auto hash = ir::blake3(bytes);
  const auto pulled = acquire_mesh(cache, hash, resource(bytes));
  const auto& limits = trace->device().facts().limits;
  const auto indexed = acquire_mesh(cache, hash, resource(bytes), &limits);
  ASSERT_NE(indexed.entry, pulled.entry);
  EXPECT_EQ(indexed.entry->key().layout, pulled.entry->key().layout);
  EXPECT_EQ(indexed.entry->key().version, pulled.entry->key().version);
  EXPECT_EQ(pulled.entry->usage(), gpu::ResidentUsage::Bytes);
  EXPECT_EQ(indexed.entry->usage(), gpu::ResidentUsage::Index);
  const auto& a = TestStore::range(*pulled.entry);
  const auto& b = TestStore::range(*indexed.entry);
  EXPECT_EQ(trace->usageOf(*a), gpu::ResidentUsage::Bytes);
  EXPECT_EQ(trace->usageOf(*b), gpu::ResidentUsage::Index);
  ASSERT_EQ(a->bytes(), b->bytes());
  ASSERT_NE(a->cpu(), nullptr);
  ASSERT_NE(b->cpu(), nullptr);
  EXPECT_EQ(std::memcmp(a->cpu(), b->cpu(), a->bytes()), 0);
  EXPECT_EQ(indexed.index_offset, 96u);
  EXPECT_EQ(acquire_mesh(cache, hash, {}).entry, pulled.entry);
  EXPECT_EQ(acquire_mesh(cache, hash, {}, &limits).entry, indexed.entry);
}

TEST(View3dMesh, IndexedLimitUsesPackedCornersOnMissAndHit) {
  auto trace = TraceDevice::create(DeviceClass::VulkanCore);
  TestStore cache(trace->device());
  // Four source positions but six packed corners: the last index is 5.
  const auto bytes = mesh({0,0,0, 0,1,0, 1,1,0, 1,0,0}, {2,0,1, 2,3,0});
  const auto hash = ir::blake3(bytes);
  const auto made = trace->allocationsMade();
  auto limits = trace->device().facts().limits;
  limits.maxDrawIndexValue = 4;
  EXPECT_THROW(acquire_mesh(cache, hash, resource(bytes), &limits), std::runtime_error);
  EXPECT_EQ(trace->allocationsMade(), made);
  limits.maxDrawIndexValue = 5;
  const auto indexed = acquire_mesh(cache, hash, resource(bytes), &limits);
  EXPECT_EQ(indexed.index_offset, 6 * 24u);
  limits.maxDrawIndexValue = 4;
  EXPECT_THROW(acquire_mesh(cache, hash, {}, &limits), std::runtime_error);
  limits.maxDrawIndexValue = 5;
  EXPECT_EQ(acquire_mesh(cache, hash, {}, &limits).entry, indexed.entry);
}

TEST(View3dMesh, FlatFacesUseDoublePositionsBeforePackingAndSplitSharedCorners) {
  auto trace = TraceDevice::create(DeviceClass::VulkanCore);
  TestStore cache(trace->device());
  // A and B coincide in float. Rounding before the cross product loses the first normal.
  constexpr float x = 16777216;
  const auto bytes = mesh({x, 0, 0, x + 1.0, 0, 0, x, 2, 0, x, 0, 3}, {0, 1, 2, 0, 2, 3, 0, 0, 0});
  const auto m = acquire_mesh(cache, ir::blake3(bytes), resource(bytes));
  EXPECT_EQ(m.index_count, 9u);
  expect_mesh(m, {
      x, 0, 0, 0, 0, 1,  x, 0, 0, 0, 0, 1,  x, 2, 0, 0, 0, 1,
      x, 0, 0, 1, 0, 0,  x, 2, 0, 1, 0, 0,  x, 0, 3, 1, 0, 0,
      x, 0, 0, 0, 0, 0,  x, 0, 0, 0, 0, 0,  x, 0, 0, 0, 0, 0}, {0, 1, 2, 3, 4, 5, 6, 7, 8});
}

TEST(View3dMesh, AuthoredNormalsKeepTheIndexedStreamAndTheCacheOwnsItBetweenFrames) {
  auto trace = TraceDevice::create(DeviceClass::AppleTile);
  TestStore cache(trace->device());
  const auto bytes = mesh({0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0}, {0, 1, 2, 2, 3, 0},
                          {1, 0, 0, 0, 1, 0, 0, 0, 1, -1, 0, 0});
  const auto hash = ir::blake3(bytes);
  regions::ProducerCounts counts;
  regions::CounterScope writing(&counts);
  std::weak_ptr<const loop::ResidentEntry> first = acquire_mesh(cache, hash, resource(bytes)).entry;
  const auto made = trace->allocationsMade();
  auto held = acquire_mesh(cache, hash, {});  // The next frame need not even supply the bytes.
  EXPECT_EQ(held.entry, first.lock());
  EXPECT_EQ(counts.mesh_upload_bytes, TestStore::range(*held.entry)->bytes());  // exactly one write across both requests
  EXPECT_EQ(trace->allocationsMade(), made);
  EXPECT_TRUE(trace->submitted().empty());
  cache.clear();
  EXPECT_EQ(held.index_count, 6u);
  expect_mesh(held, {0, 0, 0, 1, 0, 0,  1, 0, 0, 0, 1, 0,
                      1, 1, 0, 0, 0, 1,  0, 1, 0, -1, 0, 0}, {0, 1, 2, 2, 3, 0});
  held.entry.reset();
  EXPECT_TRUE(first.expired());
  EXPECT_EQ(trace->device().residentBudget().used(), 0u);
}

void expect_refusal(TestStore& cache, const ir::Hash& hash, const ResourceFn& resources, const std::string& why) {
  try {
    acquire_mesh(cache, hash, resources);
    FAIL() << "accepted mesh " << hash.hex();
  } catch (const std::runtime_error& e) {
    const std::string message = e.what();
    EXPECT_NE(message.find(hash.hex()), std::string::npos) << message;
    EXPECT_NE(message.find(why), std::string::npos) << message;
  }
}

TEST(View3dMesh, MetadataTracksPackedVerticesAndTheGenerationLivesWithTheFrame) {
  auto trace = TraceDevice::create(DeviceClass::AppleTile);
  TestStore cache(trace->device());
  const auto flat = mesh({-1,0,0, 0,2,0, 0,0,3, 100,100,100}, {0,1,2});
  const auto hash = ir::blake3(flat);
  auto a = acquire_mesh(cache, hash, resource(flat));
  EXPECT_EQ(a.bounds.hi, (scene::Vec3{0,2,3}));
  cache.clear();
  auto b = acquire_mesh(cache, hash, resource(flat));
  EXPECT_NE(a.entry->generation(), b.entry->generation());
  EXPECT_EQ(a.index_offset, b.index_offset);
  EXPECT_EQ(a.bounds.lo, b.bounds.lo);
  EXPECT_EQ(a.bounds.hi, b.bounds.hi);
  EXPECT_EQ(std::memcmp(TestStore::range(*a.entry)->cpu(), TestStore::range(*b.entry)->cpu(), 84), 0);
}

TEST(View3dMesh, TrimMakesSpaceForAnotherSceneWithoutEvictingHeldGeometry) {
  gpu::DeviceOptions o;
  o.budgets.resident = 512;  // two small packed meshes
  auto trace = TraceDevice::create(DeviceClass::VulkanCore, o);
  TestStore cache(trace->device());
  auto triangle = [](double x) { return mesh({0,0,0, x,0,0, 0,1,0}, {0,1,2}); };
  const auto a = triangle(1), b = triangle(2), c = triangle(3);
  auto held = acquire_mesh(cache, ir::blake3(a), resource(a));
  std::weak_ptr<const loop::ResidentEntry> cold = acquire_mesh(cache, ir::blake3(b), resource(b)).entry;
  expect_refusal(cache, ir::blake3(c), resource(c), trace->device().residentBudget().name());
  cache.trim_unused();
  EXPECT_TRUE(cold.expired());
  EXPECT_EQ(acquire_mesh(cache, ir::blake3(a), {}).entry, held.entry);
  EXPECT_EQ(acquire_mesh(cache, ir::blake3(c), resource(c)).index_count, 3u);
}

TEST(View3dMesh, MalformedOrMissingResourceNeverReachesTheDevice) {
  auto trace = TraceDevice::create(DeviceClass::VulkanCore);
  TestStore cache(trace->device());
  const std::vector<double> p{0, 0, 0, 1, 0, 0, 0, 1, 0};
  const auto made = trace->allocationsMade();
  expect_refusal(cache, {}, {}, "TIER1_RESOURCE_INVALID");
  for (const auto& bytes : {Bytes{1, 2, 3}, mesh(p, {}), mesh(p, {0, 1}), mesh(p, {0, 1, 3}),
                            mesh(p, {0, 1, 2}, {1, 0, 0}),
                            mesh({0, 0, 0, 1, 0, 0, 0, 1, std::numeric_limits<double>::infinity()}, {0, 1, 2})}) {
    expect_refusal(cache, ir::blake3(bytes), resource(bytes), "TIER1_RESOURCE_INVALID");
  }
  EXPECT_EQ(trace->allocationsMade(), made);
}

TEST(View3dMesh, RefusalDoesNotPoisonTheKeyAndOneAllocationIsEnough) {
  const auto bytes = mesh({0, 0, 0, 1, 0, 0, 0, 1, 0}, {0, 1, 2});
  const auto hash = ir::blake3(bytes);
  gpu::DeviceOptions options;
  options.budgets.resident = 1;
  auto small = TraceDevice::create(DeviceClass::VulkanCore, options);
  TestStore limited(small->device());
  expect_refusal(limited, hash, resource(bytes), small->device().residentBudget().name());

  auto trace = TraceDevice::create(DeviceClass::VulkanCore);
  TestStore cache(trace->device());
  trace->refuseAllocationsAfter(0);
  expect_refusal(cache, hash, resource(bytes), "device");
  EXPECT_EQ(trace->device().residentBudget().used(), 0u);
  // There is no separately refused index allocation whose retry could
  // be woken by unwinding its own successful vertex allocation.
  trace->refuseAllocationsAfter(1);
  EXPECT_EQ(acquire_mesh(cache, hash, resource(bytes)).index_count, 3u);
}

}  // namespace
}  // namespace palladion::render::view3d
