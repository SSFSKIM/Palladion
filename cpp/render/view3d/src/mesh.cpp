#include "palladion/render/view3d/mesh.h"

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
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

// Metadata is copied as bytes, including no object pointers or padding.
struct Metadata {
  std::uint64_t index_offset;
  std::uint32_t index_count, vertex_count;
  regions::Box bounds;
  uint32_t layers, reserved;
};
static_assert(sizeof(Metadata) == 48);
constexpr std::size_t stride = 6 * sizeof(float);

Metadata measure(const schema::MeshData& mesh) {
  const auto& positions = *mesh.positions();
  const auto& indices = *mesh.indices();
  const bool smooth = mesh.normals() && mesh.normals()->size();
  const uint32_t count = smooth ? positions.size() / 3 : indices.size();
  Metadata out{count * stride, indices.size(), count, {}, 1, 0};
  out.bounds.lo.fill(std::numeric_limits<float>::max());
  out.bounds.hi.fill(std::numeric_limits<float>::lowest());
  // Flat meshes emit only indexed corners, smooth meshes every vertex.
  for (uint32_t i = 0; i < count; ++i) {
    const auto v = triple(positions, smooth ? i : indices[i]);
    for (int j = 0; j < 3; ++j) {
      out.bounds.lo[j] = std::min(out.bounds.lo[j], float(v[j]));
      out.bounds.hi[j] = std::max(out.bounds.hi[j], float(v[j]));
    }
  }
  // On a miss only: count stacked sheets inside a single mesh as well
  // as multiple draws. Each triangle contributes its unsigned projected
  // area on the three coordinate planes. Normalize by the corresponding
  // face of the indexed bounds (unused smooth vertices are not coverage).
  // This estimates multiplicity, never visibility or a culling bound.
  Vec3 area{}, lo = triple(positions, indices[0]), hi = lo;
  for (uint32_t i = 0; i < indices.size(); i += 3) {
    const auto a = triple(positions, indices[i]);
    const auto b = triple(positions, indices[i + 1]);
    const auto c = triple(positions, indices[i + 2]);
    for (int j = 0; j < 3; ++j) {
      const int k = (j + 1) % 3;
      lo[j] = std::min({lo[j], a[j], b[j], c[j]});
      hi[j] = std::max({hi[j], a[j], b[j], c[j]});
      area[j] += std::abs((b[j]-a[j]) * (c[k]-a[k]) - (b[k]-a[k]) * (c[j]-a[j]));
    }
  }
  for (int j = 0; j < 3; ++j) {
    const int k = (j + 1) % 3;
    const double face = (hi[j]-lo[j]) * (hi[k]-lo[k]);
    if (face > 0) out.layers = std::max(out.layers, uint32_t(std::min(4096., std::ceil(area[j] / (2*face)))));
  }
  return out;
}

void write(const schema::MeshData& mesh, const Metadata& layout, std::span<std::byte> dst) {
  const auto& positions = *mesh.positions();
  const auto& indices = *mesh.indices();
  const bool smooth = mesh.normals() && mesh.normals()->size();
  const auto count = layout.vertex_count;
  auto* index_dst = dst.data() + layout.index_offset;
  auto vertex = [&](uint32_t i, Vec3 p, Vec3 n) {
    const float v[] = {float(p[0]), float(p[1]), float(p[2]), float(n[0]), float(n[1]), float(n[2])};
    static_assert(sizeof(v) == stride);
    std::memcpy(dst.data() + i * stride, v, stride);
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
  if (auto* counts = regions::CounterScope::current()) counts->mesh_upload_bytes += dst.size();
}

}  // namespace

ResidentMesh acquire_mesh(loop::ResidentStore& store, const ir::Hash& hash, const ResourceFn& resources) {
  loop::ResidentRequest req;
  req.key = {hash, "view3d.mesh.packed", 2};
  req.label = "view3d.mesh " + hash.hex();

  // A hit must not even look up the resource. On a miss the two callbacks
  // run in order before request returns, so verification is not repeated.
  const schema::MeshData* source = nullptr;
  Metadata layout{};
  const auto bytes = [&] { return layout.index_offset + layout.index_count * sizeof(uint32_t); };
  req.measure = [&] {
    source = &verified(resources ? resources(hash) : std::span<const std::uint8_t>{}, req.label);
    layout = measure(*source);
    loop::ResidentLayout out{};
    out.bytes = bytes();
    static_assert(sizeof(layout) <= sizeof(out.metadata));
    std::memcpy(out.metadata.data(), &layout, sizeof layout);
    return out;
  };
  req.write = [&](std::span<std::byte> dst) {
    if (!source || dst.size() != bytes()) throw std::invalid_argument(req.label + ": invalid destination");
    write(*source, layout, dst);
  };
  auto answer = store.request(req);
  if (!answer.entry) throw std::runtime_error(answer.refusal);
  const auto& key = answer.entry->key();
  const auto metadata = answer.entry->metadata();
  if (key.content != hash || key.layout != req.key.layout || key.version != req.key.version ||
      metadata.size() < sizeof layout)
    throw std::logic_error(req.label + ": incompatible resident entry");
  std::memcpy(&layout, metadata.data(), sizeof layout);
  return {std::move(answer.entry), layout.index_offset, layout.index_count, layout.bounds, layout.layers};
}

}  // namespace palladion::render::view3d
