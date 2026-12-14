#include "palladion/render/view3d/mesh.h"

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <exception>
#include <limits>
#include <stdexcept>
#include <string>

#include "palladion/eval/resources.h"
#include "palladion/render/regions/counters.h"

namespace palladion::render::view3d {
namespace {

using std::uint32_t;
using Vec3 = std::array<double, 3>;

const schema::MeshData& verified(std::span<const std::uint8_t> bytes, const std::string& label) {
  auto invalid = [&](const std::string& why) {
    throw std::runtime_error("TIER1_RESOURCE_INVALID: " + label + " " + why);
  };
  if (bytes.empty()) invalid("is missing");
  if (bytes.size() >= FLATBUFFERS_MAX_BUFFER_SIZE) invalid("exceeds the MeshData buffer limit");
  if (auto why = eval::mesh_data_problem(bytes); !why.empty()) invalid(why);
  const auto& mesh = *flatbuffers::GetRoot<schema::MeshData>(bytes.data());
  if (!mesh.indices() || !mesh.indices()->size()) invalid("has no triangles");
  // The package check covers vector lengths and index bounds. The shader also needs finite floats.
  for (const auto* values : {mesh.positions(), mesh.normals()})
    if (values)
      for (double x : *values)
        if (!(std::abs(x) <= std::numeric_limits<float>::max())) invalid("has a non-finite float position or normal");
  return mesh;
}

// One creation for the entire mesh. A separate index allocation could be
// refused, then have its room waiter woken by unwinding the vertex allocation.
struct Upload {
  std::shared_ptr<gpu::ResidentRange> range;
  std::unique_ptr<gpu::Staged> staging;
  std::byte* dst;

  Upload(gpu::Device& device, std::size_t size, const std::string& label)
      : range(device.allocate(device.residentBudget(), size, label)), dst(range->cpu()) {
    if (range->state() == gpu::RangeState::Refused) throw std::runtime_error(label + ": " + range->refusal());
    if (!dst) {
      staging = device.stage(range);
      if (staging->bytes().size() != size)
        throw std::runtime_error(label + ": staging refused on budget '" + device.residentBudget().name() + "'");
      dst = staging->bytes().data();
    }
  }

  void finish() {
    if (!(staging ? staging->commit() : range->publish()))
      throw std::runtime_error(range->label() + ": could not publish mesh upload");
  }
};

Vec3 triple(const flatbuffers::Vector<double>& values, uint32_t i) {
  return {values[3 * i], values[3 * i + 1], values[3 * i + 2]};
}

Vec3 face_normal(Vec3 a, Vec3 b, Vec3 c) {
  for (int i = 0; i < 3; ++i) {
    b[i] -= a[i];
    c[i] -= a[i];
  }
  Vec3 n{b[1] * c[2] - b[2] * c[1], b[2] * c[0] - b[0] * c[2], b[0] * c[1] - b[1] * c[0]};
  const double len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  for (double& x : n) x = len > 0 ? x / len : 0;
  return n;
}

std::shared_ptr<const ResidentMesh> upload(gpu::Device& device, const ir::Hash& hash, const ResourceFn& resources) {
  const std::string label = "view3d.mesh " + hash.hex();
  const auto& mesh = verified(resources ? resources(hash) : std::span<const std::uint8_t>{}, label);
  const auto& positions = *mesh.positions();
  const auto& indices = *mesh.indices();
  const bool smooth = mesh.normals() && mesh.normals()->size();
  const uint32_t count = smooth ? positions.size() / 3 : indices.size();
  // Vertex pulling on both backends: the index stream is read through a
  // scalar uint pointer, not bound as a fixed-function index buffer.
  constexpr std::size_t stride = 6 * sizeof(float);
  static_assert(stride % alignof(uint32_t) == 0);
  const std::size_t index_offset = count * stride;
  Upload packed(device, index_offset + indices.size() * sizeof(uint32_t), label);
  auto* index_dst = packed.dst + index_offset;
  // Never read staging memory back. Bound exactly the floats being written.
  regions::Box bounds;
  bounds.lo.fill(std::numeric_limits<float>::max());
  bounds.hi.fill(std::numeric_limits<float>::lowest());
  auto vertex = [&](uint32_t i, Vec3 p, Vec3 n) {
    const float v[] = {float(p[0]), float(p[1]), float(p[2]), float(n[0]), float(n[1]), float(n[2])};
    for (int j = 0; j < 3; ++j) {
      bounds.lo[j] = std::min(bounds.lo[j], v[j]);
      bounds.hi[j] = std::max(bounds.hi[j], v[j]);
    }
    static_assert(sizeof(v) == stride);
    std::memcpy(packed.dst + i * stride, v, stride);
  };
  if (smooth) {
    for (uint32_t i = 0; i < count; ++i) vertex(i, triple(positions, i), triple(*mesh.normals(), i));
    std::memcpy(index_dst, indices.data(), indices.size() * sizeof(uint32_t));
  } else {
    // Flat faces share no corners. Take the cross product before narrowing the positions.
    for (uint32_t i = 0; i < count; i += 3) {
      const Vec3 a = triple(positions, indices[i]);
      const Vec3 b = triple(positions, indices[i + 1]);
      const Vec3 c = triple(positions, indices[i + 2]);
      const Vec3 n = face_normal(a, b, c);
      vertex(i, a, n);
      vertex(i + 1, b, n);
      vertex(i + 2, c, n);
      const uint32_t tri[] = {i, i + 1, i + 2};
      std::memcpy(index_dst + i * sizeof(uint32_t), tri, sizeof(tri));
    }
  }
  // Charge the writer even if publication fails, never a waiter on the entry.
  if (auto* counts = regions::CounterScope::current())
    counts->mesh_upload_bytes += index_offset + indices.size() * sizeof(uint32_t);
  auto result = std::make_shared<ResidentMesh>(packed.range, index_offset, indices.size(), bounds);
  packed.finish();
  return result;
}

}  // namespace

struct MeshCache::Entry {
  std::once_flag once;
  std::shared_ptr<const ResidentMesh> mesh;
  std::exception_ptr error;
  std::atomic_bool ready{false}, published{false};

  // Only a staged transfer can still fail. Once published, hits take no device locks.
  bool failed() {
    if (published) return false;
    const auto state = mesh->data->state();
    if (state == gpu::RangeState::Published) published = true;
    return state == gpu::RangeState::Failed;
  }
};

std::shared_ptr<const ResidentMesh> MeshCache::get(const ir::Hash& hash, const ResourceFn& resources) {
  std::shared_ptr<Entry> entry;
  {
    std::lock_guard lock(mutex_);
    auto& slot = meshes_[hash];
    if (!slot) slot = std::make_shared<Entry>();
    entry = slot;
  }
  // Misses for distinct meshes decode independently. Concurrent readers of one key get the same
  // result, including a refusal (throwing out of call_once would retry it on the next reader).
  std::call_once(entry->once, [&] {
    try {
      entry->mesh = upload(device_, hash, resources);
      entry->ready = true;
    } catch (...) {
      entry->error = std::current_exception();
    }
  });
  if (!entry->error && !entry->failed()) return entry->mesh;
  {
    std::lock_guard lock(mutex_);
    if (auto it = meshes_.find(hash); it != meshes_.end() && it->second == entry) meshes_.erase(it);
  }
  if (entry->error) std::rethrow_exception(entry->error);
  throw std::runtime_error("view3d.mesh " + hash.hex() + ": upload failed");
}

void MeshCache::trim_unused() {
  decltype(meshes_) cold;
  std::lock_guard lock(mutex_);
  for (auto it = meshes_.begin(); it != meshes_.end();) {
    const auto& entry = it->second;
    // get() owns another Entry reference until it has returned a mesh reference.
    if (entry && entry->ready && entry.use_count() == 1 && entry->mesh.use_count() == 1)
      cold.insert(meshes_.extract(it++));
    else
      ++it;
  }
  // As for clear(), destroy outside the lock: release can wake a budget waiter.
}

void MeshCache::clear() {
  decltype(meshes_) old;
  std::lock_guard lock(mutex_);
  old.swap(meshes_);  // Budget credit callbacks run after unlocking.
}

}  // namespace palladion::render::view3d
