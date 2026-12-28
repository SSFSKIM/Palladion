#include "palladion/render/shapes/faces.h"

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <utility>

#include "palladion/eval/resources.h"
#include "palladion/ir/schema.h"

namespace palladion::render::shapes {
namespace {

using U = std::uint32_t;

U size_of(const auto* values) { return values ? values->size() : 0; }

const schema::ShapeMesh& mesh_in(std::span<const std::uint8_t> bytes, const ir::Hash& id) {
  if (const std::string why = faces_problem(bytes); !why.empty()) throw std::runtime_error("SHAPE_INVALID: shapes.mesh " + id.hex() + " " + why);
  return *flatbuffers::GetRoot<schema::ShapeMesh>(bytes.data());
}

Faces measured(const schema::ShapeMesh& m, U& normals) {
  Faces f;
  f.points = m.points(), f.vertices = size_of(m.vertices()) ? m.vertices()->size() : m.points(), f.index_count = m.indices()->size();
  normals = f.vertices;
  if (size_of(m.shares())) normals = *std::ranges::max_element(*m.shares()) + 1;
  std::uint64_t words = f.index_count;
  const auto part = [&](std::uint64_t count, bool there = true) {
    const std::uint64_t at = words;
    if (there) words += count;
    return there ? U(at) : 0;
  };
  f.of_point = part(f.vertices, size_of(m.vertices()));
  f.share = part(f.vertices, size_of(m.shares()));
  f.starts = part(std::uint64_t(normals) + 1, !m.bare());
  f.corners = part(f.index_count, !m.bare());
  f.uv = part(2ull * f.vertices, size_of(m.uvs()));
  f.color = part(4ull * f.vertices, size_of(m.colors()));
  f.own = part(3ull * f.vertices, size_of(m.owns()));
  if (words > UINT32_MAX / 4) throw std::runtime_error("SHAPE_INVALID: a mesh whose triangles and what lies on them take " + std::to_string(4 * words) + " bytes, over 4 GiB");
  f.words = U(words);
  return f;
}

class Loader final : public loop::ResidentLoader {
 public:
  Loader(regions::ResourceFn resources, std::shared_ptr<const ir::Blobs> blobs) : resources_(std::move(resources)), blobs_(std::move(blobs)) {}
  loop::ResidentLayout measure(const ir::Hash& id) const override {
    U normals;
    const Bytes from = bytes(id, false);
    const Faces f = measured(mesh_in(from.view, id), normals);
    loop::ResidentLayout out;
    out.bytes = 4ull * f.words;
    static_assert(sizeof f <= sizeof out.metadata);
    std::memcpy(out.metadata.data(), &f, sizeof f);
    out.writeNs = f.index_count * 4ull;  // sorting its corners
    return out;
  }
  void write(const ir::Hash& id, const loop::ResidentLayout& layout, std::span<std::byte> to) const override {
    const Bytes from = bytes(id, true);  // what is kept from here on is what its name says
    const schema::ShapeMesh& m = *flatbuffers::GetRoot<schema::ShapeMesh>(from.view.data());  // measure() has looked at it
    U normals;
    const Faces f = measured(m, normals);
    if (to.size() != layout.bytes || layout.bytes != 4ull * f.words) throw std::invalid_argument("shapes.mesh " + id.hex() + ": invalid destination");
    const auto put = [&](U at, const void* from, std::size_t words) { std::memcpy(to.data() + 4ull * at, from, 4 * words); };
    put(0, m.indices()->data(), f.index_count);
    if (f.of_point) put(f.of_point, m.vertices()->data(), f.vertices);
    if (f.share) put(f.share, m.shares()->data(), f.vertices);
    if (f.uv) put(f.uv, m.uvs()->data(), 2ull * f.vertices);
    if (f.color) {
      const U each = m.colors()->size() / f.vertices;
      std::vector<float> all(4ull * f.vertices, 1);
      for (U v = 0; v < f.vertices; ++v)
        for (U k = 0; k < each; ++k) all[4ull * v + k] = m.colors()->Get(each * v + k);
      put(f.color, all.data(), all.size());
    }
    if (f.own) put(f.own, m.owns()->data(), 3ull * f.vertices);
    if (m.bare()) return;
    // Every normal's corners, in the order of the triangles.
    const auto normal_of = [&](U corner) {
      const U vertex = m.indices()->Get(corner);
      return f.share ? m.shares()->Get(vertex) : vertex;
    };
    std::vector<U> starts(std::size_t(normals) + 1), corners(f.index_count);
    for (U c = 0; c < f.index_count; ++c) ++starts[normal_of(c) + 1];
    for (U n = 0; n < normals; ++n) starts[n + 1] += starts[n];
    put(f.starts, starts.data(), starts.size());
    for (U c = 0; c < f.index_count; ++c) corners[starts[normal_of(c)]++] = c;
    put(f.corners, corners.data(), corners.size());
  }
  std::string name(const ir::Hash& id) const override { return "shapes.mesh " + id.hex(); }

 private:
  struct Bytes {
    std::span<const std::uint8_t> view;
    std::optional<ir::Blobs::Held> held;
  };
  Bytes bytes(const ir::Hash& id, bool whole) const {
    Bytes out;
    if (resources_) out.view = resources_(id);
    if (out.view.empty() && blobs_) out.held = blobs_->open(id, whole), out.view = out.held->bytes;
    return out;
  }
  const regions::ResourceFn resources_;
  const std::shared_ptr<const ir::Blobs> blobs_;
};

}  // namespace

std::string faces_problem(std::span<const std::uint8_t> bytes) { return bytes.empty() ? "is missing" : eval::shape_mesh_problem(bytes); }

Faces faces_of(const loop::ResidentLayout& l) {
  Faces f;
  std::memcpy(&f, l.metadata.data(), sizeof f);
  return f;
}

std::vector<ir::Hash> faces_named(const scene::Scene3& s, Named which) {
  std::vector<ir::Hash> out;
  for (const auto& placed : s.runs)
    for (std::size_t i = 0; placed.run->sampled && i < placed.run->draws.size(); ++i)
      if (const auto& d = placed.run->draws[i]; d.shape && (which == Named::All || (which == Named::Own) == d.shape->slides)) out.push_back(d.shape->mesh);
  std::ranges::sort(out);
  out.erase(std::ranges::unique(out).begin(), out.end());
  return out;
}

loop::ResidentRequest faces_request(std::vector<ir::Hash> meshes, const regions::ResourceFn& resources, std::shared_ptr<const ir::Blobs> blobs) {
  loop::ResidentRequest out;
  out.layout = kFacesLayout, out.version = 1;
  out.contents = std::move(meshes);
  out.loader = std::make_shared<Loader>(resources, std::move(blobs));
  return out;
}

}  // namespace palladion::render::shapes
