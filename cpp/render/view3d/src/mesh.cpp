#include "palladion/render/view3d/mesh.h"

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>

#include "palladion/eval/resources.h"
#include "palladion/render/regions/counters.h"
#include "palladion/scene/description.h"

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
  for (const auto* values : {mesh.positions(), mesh.normals(), mesh.uvs(), mesh.uvs2(), mesh.tangents(), mesh.values()})
    if (values)
      for (double x : *values)
        if (!(std::abs(x) <= std::numeric_limits<float>::max())) invalid("has a position, normal, coordinate, tangent or value that is no finite float");
  if (mesh.colors())
    for (float x : *mesh.colors())
      if (!std::isfinite(x)) invalid("has a colour that is not finite");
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
  PackedMesh::Skin skin;
};
static_assert(sizeof(Metadata) == 64);
constexpr std::size_t stride = 6 * sizeof(float);

Metadata measure(const schema::MeshData& mesh) {
  const auto& positions = *mesh.positions();
  const auto& indices = *mesh.indices();
  const bool smooth = mesh.normals() && mesh.normals()->size();
  const uint32_t count = smooth ? positions.size() / 3 : indices.size();
  Metadata out{count * stride, indices.size(), count, {}, {}};
  // After the indices, for each vertex, what an image on the mesh lies by; what the resource has not takes no room.
  std::uint64_t words = (out.index_offset + indices.size() * sizeof(uint32_t)) / 4;
  const auto section = [&](const auto* values, uint32_t each) {
    if (!values || !values->size()) return 0u;
    const auto at = uint32_t(words);
    words += std::uint64_t(count) * each;
    if (words > std::numeric_limits<uint32_t>::max()) throw std::runtime_error("TIER1_RESOURCE_INVALID: a mesh of more than 16 GB");
    return at;
  };
  out.skin.uv = section(mesh.uvs(), 2);
  out.skin.uv2 = section(mesh.uvs2(), 2);
  out.skin.tangent = section(mesh.tangents(), 4);
  out.skin.color = section(mesh.colors(), 4);
  out.skin.value = section(mesh.values(), 1);
  out.skin.words = uint32_t(words);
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
  const auto section = [&](uint32_t at, const flatbuffers::Vector<double>* values, uint32_t each) {
    if (!at) return;
    auto* to = dst.data() + std::size_t(at) * 4;
    for (uint32_t i = 0; i < count; ++i)
      for (uint32_t k = 0; k < each; ++k, to += sizeof(float)) {
        const float v = float((*values)[each * (smooth ? i : indices[i]) + k]);
        std::memcpy(to, &v, sizeof v);
      }
  };
  section(layout.skin.uv, mesh.uvs(), 2);
  section(layout.skin.uv2, mesh.uvs2(), 2);
  section(layout.skin.tangent, mesh.tangents(), 4);
  section(layout.skin.value, mesh.values(), 1);
  if (layout.skin.color) {
    const uint32_t each = mesh.colors()->size() / (positions.size() / 3);
    auto* to = dst.data() + std::size_t(layout.skin.color) * 4;
    for (uint32_t i = 0; i < count; ++i, to += 4 * sizeof(float)) {
      const uint32_t v = each * (smooth ? i : indices[i]);
      const auto& c = *mesh.colors();
      const float rgba[] = {c[v], c[v + 1], c[v + 2], each == 4 ? c[v + 3] : 1};
      std::memcpy(to, rgba, sizeof rgba);
    }
  }
  if (auto* counts = regions::CounterScope::current()) counts->mesh_upload_bytes += dst.size();
}

// scene::sky_box, as the MeshData that it would be: its faces wind for who stands inside.
std::span<const std::uint8_t> sky_box() {
  static const flatbuffers::DetachedBuffer bytes = [] {
    std::vector<double> at;
    for (int k = 0; k < 8; ++k)
      for (int a = 0; a < 3; ++a) at.push_back(k >> a & 1 ? 1 : -1);
    std::vector<uint32_t> corners;
    for (uint32_t a = 0; a < 3; ++a)
      for (uint32_t side = 0; side < 2; ++side) {
        // The two other axes in their turn, so that u x v is this one's way; seen from its far end they wind the other way round.
        const uint32_t u = 1u << (a + 1) % 3, v = 1u << (a + 2) % 3, on = side << a;
        const uint32_t face[2][6] = {{on, on | u, on | u | v, on, on | u | v, on | v}, {on, on | u | v, on | u, on, on | v, on | u | v}};
        corners.insert(corners.end(), face[side], face[side] + 6);
      }
    flatbuffers::FlatBufferBuilder b;
    const auto positions = b.CreateVector(at);
    const auto indices = b.CreateVector(corners);
    schema::MeshDataBuilder mesh(b);
    mesh.add_positions(positions), mesh.add_indices(indices);
    b.Finish(mesh.Finish());
    return b.Release();
  }();
  return {bytes.data(), bytes.size()};
}

std::span<const std::uint8_t> bytes_of(const ResourceFn& resources, const ir::Hash& id) {
  if (id == scene::sky_box()) return sky_box();
  return resources ? resources(id) : std::span<const std::uint8_t>{};
}

const std::string kLayout = "view3d.mesh.packed";
constexpr std::uint32_t kVersion = 3;

Metadata metadata(const loop::ResidentLayout& layout) {
  Metadata out;
  std::memcpy(&out, layout.metadata.data(), sizeof out);
  return out;
}

std::uint64_t hash(std::uint64_t h) { return h ^= h >> 32, h *= 0x9e3779b97f4a7c15u, h ^ h >> 29; }

class Loader final : public loop::ResidentLoader {
 public:
  explicit Loader(ResourceFn resources) : resources_(std::move(resources)) {}
  loop::ResidentLayout measure(const ir::Hash& id) const override {
    const Metadata m = view3d::measure(verified(bytes(id), "view3d.mesh " + id.hex()));
    loop::ResidentLayout out;
    out.bytes = std::uint64_t(m.skin.words) * 4;
    static_assert(sizeof m <= sizeof out.metadata);
    std::memcpy(out.metadata.data(), &m, sizeof m);
    return out;
  }
  // measure() has verified the bytes, and the package that has them does not change.
  void write(const ir::Hash& id, const loop::ResidentLayout& layout, std::span<std::byte> dst) const override {
    if (dst.size() != layout.bytes) throw std::invalid_argument("view3d.mesh " + id.hex() + ": invalid destination");
    view3d::write(*flatbuffers::GetRoot<schema::MeshData>(bytes(id).data()), metadata(layout), dst);
  }

 private:
  std::span<const std::uint8_t> bytes(const ir::Hash& id) const { return bytes_of(resources_, id); }
  const ResourceFn resources_;
};

class RingLoader final : public loop::ResidentLoader {
 public:
  explicit RingLoader(ResourceFn resources) : resources_(std::move(resources)) {}
  loop::ResidentLayout measure(const ir::Hash& id) const override {
    loop::ResidentLayout out;
    out.bytes = std::uint64_t(verified(bytes(id), "view3d.mesh " + id.hex()).indices()->size()) * sizeof(uint32_t);
    return out;
  }
  void write(const ir::Hash& id, const loop::ResidentLayout& layout, std::span<std::byte> dst) const override {
    const auto& mesh = *flatbuffers::GetRoot<schema::MeshData>(bytes(id).data());
    const auto rings = rings_of({mesh.positions()->data(), mesh.positions()->size()}, {mesh.indices()->data(), mesh.indices()->size()});
    if (dst.size() != layout.bytes || dst.size() != std::as_bytes(std::span(rings)).size()) throw std::invalid_argument("view3d.mesh " + id.hex() + ": invalid destination");
    std::memcpy(dst.data(), rings.data(), dst.size());
  }

 private:
  std::span<const std::uint8_t> bytes(const ir::Hash& id) const { return bytes_of(resources_, id); }
  const ResourceFn resources_;
};

// Sides between the same two places lead round: each to the one before it, the first to the last.
std::vector<uint32_t> rings_by(std::span<const uint32_t> place, std::span<const uint32_t> indices) {
  std::size_t room = 16;
  while (room < 2 * indices.size()) room *= 2;
  std::vector<uint32_t> table(room, UINT32_MAX);
  std::vector<uint32_t> out(indices.size());
  const auto ends = [&](uint32_t side) {
    const uint32_t first = side / 3 * 3;
    const auto a = place[indices[side]], b = place[indices[first + (side + 1) % 3]];
    return std::pair{std::min(a, b), std::max(a, b)};
  };
  for (uint32_t side = 0; side < indices.size(); ++side) {
    const auto e = ends(side);
    out[side] = side;
    for (std::size_t h = hash(e.first | std::uint64_t(e.second) << 32) & (room - 1);; h = (h + 1) & (room - 1)) {
      if (table[h] == UINT32_MAX) table[h] = side;
      else if (ends(table[h]) != e) continue;
      else std::swap(out[side], out[table[h]]);
      break;
    }
  }
  uint32_t end = 0;
  for (uint32_t side = 0; side < out.size(); ++side) out[side] = out[side] == side ? kRingEnd | end++ : out[side] / 3;
  return out;
}

class SeamLoader final : public loop::ResidentLoader {
 public:
  SeamLoader(ResourceFn resources, std::vector<Pieces> pieces) : resources_(std::move(resources)) {
    for (Pieces& p : pieces) pieces_.emplace(p.name, std::move(p.meshes));
  }
  // The search is made here, since it says how long the answer is.
  loop::ResidentLayout measure(const ir::Hash& id) const override {
    auto found = search(id);
    loop::ResidentLayout out;
    out.bytes = found.size() * sizeof(uint32_t);
    std::lock_guard l(m_);
    found_[id] = std::move(found);
    return out;
  }
  void write(const ir::Hash& id, const loop::ResidentLayout& layout, std::span<std::byte> dst) const override {
    std::vector<uint32_t> found;
    {
      std::lock_guard l(m_);
      if (const auto it = found_.find(id); it != found_.end()) found = it->second;
    }
    if (found.empty()) found = search(id);  // another set's loader has measured it, and the store has kept that
    if (dst.size() != layout.bytes || dst.size() != std::as_bytes(std::span(found)).size()) throw std::invalid_argument("view3d.seams " + id.hex() + ": invalid destination");
    std::memcpy(dst.data(), found.data(), dst.size());
  }
  const ResourceFn& resources() const { return resources_; }

 private:
  std::vector<uint32_t> search(const ir::Hash& id) const {
    std::vector<MeshCorners> each;
    for (const ir::Hash& m : pieces_.at(id)) {
      const auto& mesh = verified(resources_ ? resources_(m) : std::span<const std::uint8_t>{}, "view3d.mesh " + m.hex());
      each.push_back({{mesh.positions()->data(), mesh.positions()->size()}, {mesh.indices()->data(), mesh.indices()->size()}});
    }
    return seams_of(each);
  }
  const ResourceFn resources_;
  std::map<ir::Hash, std::vector<ir::Hash>> pieces_;
  mutable std::mutex m_;
  mutable std::map<ir::Hash, std::vector<uint32_t>> found_;
};

// A place's corner as the raster has it: narrowed, and with one zero.
std::array<uint32_t, 3> corner_bits(std::span<const double> positions, uint32_t i) {
  std::array<uint32_t, 3> p;
  for (int k = 0; k < 3; ++k) p[size_t(k)] = std::bit_cast<uint32_t>(float(positions[3 * std::size_t(i) + size_t(k)]) + 0.f);
  return p;
}
// Whether the mesh ends somewhere, or may: the sum over its sides of a number that turns its sign with the side is zero where each meets
// one that runs the other way.
bool may_end(const MeshCorners& m) {
  std::vector<std::uint64_t> of(m.positions.size() / 3);
  for (uint32_t i = 0; i < of.size(); ++i) {
    const auto p = corner_bits(m.positions, i);
    of[i] = hash(hash(p[0] | std::uint64_t(p[1]) << 32) ^ p[2]);
  }
  std::uint64_t sum = 0;
  for (std::size_t t = 0; t + 2 < m.indices.size(); t += 3)
    for (int k = 0; k < 3; ++k) {
      const std::uint64_t a = of[m.indices[t + size_t(k)]], b = of[m.indices[t + size_t((k + 1) % 3)]];
      sum += hash(a ^ std::rotl(b, 21)) - hash(b ^ std::rotl(a, 21));
    }
  return sum != 0;
}

class ShapeRingLoader final : public loop::ResidentLoader {
 public:
  explicit ShapeRingLoader(ResourceFn resources) : resources_(std::move(resources)) {}
  loop::ResidentLayout measure(const ir::Hash& id) const override {
    const auto of = bytes_of(resources_, id);
    if (const std::string why = of.empty() ? "is missing" : eval::shape_mesh_problem(of); !why.empty()) throw std::runtime_error("SHAPE_INVALID: view3d.shape " + id.hex() + " " + why);
    loop::ResidentLayout out;
    out.bytes = std::uint64_t(flatbuffers::GetRoot<schema::ShapeMesh>(of.data())->indices()->size()) * sizeof(uint32_t);
    return out;
  }
  void write(const ir::Hash& id, const loop::ResidentLayout& layout, std::span<std::byte> dst) const override {
    const auto& mesh = *flatbuffers::GetRoot<schema::ShapeMesh>(bytes_of(resources_, id).data());
    const bool same = !mesh.vertices() || !mesh.vertices()->size();  // a corner is a point
    std::vector<uint32_t> place(same ? mesh.points() : mesh.vertices()->size());
    for (uint32_t i = 0; i < place.size(); ++i) place[i] = same ? i : mesh.vertices()->Get(i);
    const auto rings = rings_by(place, {mesh.indices()->data(), mesh.indices()->size()});
    if (dst.size() != layout.bytes || dst.size() != std::as_bytes(std::span(rings)).size()) throw std::invalid_argument("view3d.shape " + id.hex() + ": invalid destination");
    std::memcpy(dst.data(), rings.data(), dst.size());
  }

 private:
  const ResourceFn resources_;
};

}  // namespace

std::vector<uint32_t> rings_of(std::span<const double> positions, std::span<const uint32_t> indices) {
  // The corners by place.
  const std::size_t corners = positions.size() / 3;
  std::size_t room = 16;
  while (room < 2 * corners) room *= 2;
  std::vector<uint32_t> table(room, UINT32_MAX), place(corners);
  const auto at = [&](uint32_t i) { return corner_bits(positions, i); };
  for (uint32_t i = 0; i < corners; ++i) {
    const auto p = at(i);
    for (std::size_t h = hash(hash(p[0] | std::uint64_t(p[1]) << 32) ^ p[2]) & (room - 1);; h = (h + 1) & (room - 1)) {
      if (table[h] == UINT32_MAX) table[h] = i;
      else if (at(table[h]) != p) continue;
      place[i] = table[h];
      break;
    }
  }
  return rings_by(place, indices);
}

std::vector<uint32_t> seams_of(std::span<const MeshCorners> pieces) {
  std::vector<uint32_t> out(pieces.size());
  // All that may end somewhere as one mesh, whose rings lead from piece to piece.
  std::vector<double> positions;
  std::vector<uint32_t> indices, of, first{0};  // the first triangle of each that takes part, and last the end
  for (uint32_t i = 0; i < pieces.size(); ++i) {
    if (!may_end(pieces[i])) continue;
    if (positions.size() / 3 + pieces[i].positions.size() / 3 > UINT32_MAX / 2 || indices.size() + pieces[i].indices.size() > UINT32_MAX / 2) break;  // the others end as they do by themselves
    const auto begin = uint32_t(positions.size() / 3);
    positions.insert(positions.end(), pieces[i].positions.begin(), pieces[i].positions.end());
    for (const uint32_t corner : pieces[i].indices) indices.push_back(begin + corner);
    of.push_back(i), first.push_back(uint32_t(indices.size() / 3));
  }
  if (of.size() < 2) return out;
  const auto all = rings_of(positions, indices);
  for (std::size_t p = 0; p < of.size(); ++p) {
    out[of[p]] = uint32_t(out.size());
    const auto own = rings_of(pieces[of[p]].positions, pieces[of[p]].indices);
    for (std::size_t side = 0; side < own.size(); ++side) {
      if (own[side] < kRingEnd) continue;
      const uint32_t across = all[3 * std::size_t(first[p]) + side];
      if (across >= kRingEnd) {
        out.insert(out.end(), {kRingEnd, 0});
        continue;
      }
      const auto there = std::size_t(std::ranges::upper_bound(first, across) - first.begin()) - 1;
      out.insert(out.end(), {of[there], across - first[there]});
    }
  }
  return out;
}

loop::ResidentRequest mesh_seams(std::vector<Pieces> pieces, const ResourceFn& resources) {
  std::vector<ir::Hash> names;
  for (const Pieces& p : pieces) names.push_back(p.name);
  return {kSeamLayout, 1, gpu::ResidentUsage::Bytes, std::move(names), std::make_shared<SeamLoader>(resources, std::move(pieces))};
}
loop::ResidentRequest seams_of(const loop::ResidentRequest& r, std::vector<Pieces> pieces) { return mesh_seams(std::move(pieces), dynamic_cast<const SeamLoader&>(*r.loader).resources()); }

loop::ResidentRequest mesh_rings(std::vector<ir::Hash> meshes, const ResourceFn& resources) {
  return {kRingLayout, 1, gpu::ResidentUsage::Bytes, std::move(meshes), std::make_shared<RingLoader>(resources)};
}
loop::ResidentRequest shape_rings(std::vector<ir::Hash> meshes, const ResourceFn& resources) {
  return {kShapeRingLayout, 1, gpu::ResidentUsage::Bytes, std::move(meshes), std::make_shared<ShapeRingLoader>(resources)};
}

double reaches(const scene::Draw3& d, double reach) {
  if (d.kind != scene::Draw3::Kind::Mesh || d.copied || d.translucent || scene::has_holes(d) || d.model.empty()) return 0;
  const scene::Mat4 m = seen_from(d.model.at(0), {});
  double scale = 0;
  for (int k = 0; k < 3; ++k) scale = std::max(scale, std::hypot(double(m[4 * k]), double(m[4 * k + 1]), double(m[4 * k + 2])));
  return scale * reach;
}

PackedMesh packed_mesh(const loop::ResidentLayout& layout) {
  const Metadata m = metadata(layout);
  return {m.index_offset, m.index_count, m.bounds, m.skin};
}

loop::ResidentRequest mesh_request(std::vector<ir::Hash> meshes, const ResourceFn& resources) {
  loop::ResidentRequest req;
  req.layout = kLayout;
  req.version = kVersion;
  req.contents = std::move(meshes);
  req.loader = std::make_shared<Loader>(resources);
  return req;
}

std::shared_ptr<const loop::ResidentSet> resident_meshes(loop::ResidentStore& store, std::vector<ir::Hash> meshes,
                                                         const ResourceFn& resources, std::vector<loop::ResidentRequest> also) {
  also.insert(also.begin(), mesh_request(std::move(meshes), resources));
  return store.request(also);
}

}  // namespace palladion::render::view3d
