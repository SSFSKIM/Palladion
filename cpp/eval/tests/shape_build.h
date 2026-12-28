// A mesh whose points are given over time (package.fbs SampledMesh), built by hand: evaluation and the scene read what the
// record says of its samples and never a block, so these name blobs that nobody has.
#pragma once
#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "scene_build.h"

namespace palladion::eval::test {

struct ShapeOf {
  std::uint32_t points = 4;
  std::vector<std::uint32_t> indices{0, 1, 2, 2, 1, 3}, vertices, shares, numbers;
  std::vector<float> uvs, colors;
};
inline std::vector<std::uint8_t> shape_mesh(const ShapeOf& s = {}) {
  flatbuffers::FlatBufferBuilder fbb;
  return finish(fbb, S::CreateShapeMeshDirect(fbb, s.points, &s.indices, &s.vertices, &s.shares, &s.numbers, &s.uvs, &s.colors));
}

/// Blob k's id, in the order that a package's table has.
inline std::array<std::uint8_t, 32> blob_id(std::uint32_t k) {
  std::array<std::uint8_t, 32> out{};
  out[0] = std::uint8_t(k + 1);
  return out;
}

/// A sheet of four points with a sample a second, whose box at sample k is that from (k, 0, 0) to (k + 1, 1, 2 k).
inline std::uint32_t sheet(Package& p, std::uint32_t parent, std::uint32_t samples = 4, const ShapeOf& of = {}) {
  S::SampledMeshT m;
  m.mesh = std::make_unique<S::ResourceRef>(p.ref(shape_mesh(of)));
  m.sample_step = kFlicksPerSecond;
  for (std::uint32_t k = 0; k < samples; ++k) {
    const auto at_k = std::uint32_t(p.pkg->blobs.size());
    const auto id = blob_id(at_k);
    auto b = std::make_unique<S::BlobT>();
    b->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(id));
    b->size = 4096;
    b->role = "shape";
    p.pkg->blobs.push_back(std::move(b));
    S::ShapeSampleT at;
    at.points = at_k;
    at.low = std::make_unique<S::Vec3>(k, 0, 0), at.high = std::make_unique<S::Vec3>(k + 1, 1, 2 * k);
    m.samples.push_back(std::make_unique<S::ShapeSampleT>(at));
  }
  S::SurfaceT s;
  s.source.Set(std::move(m));
  S::NodeKindUnion k;
  k.Set(std::move(s));
  return p.add(std::move(k), parent, "Mesh");
}
struct Sheet : Package {
  std::uint32_t mesh;
  explicit Sheet(std::uint32_t samples = 4, ShapeOf of = {}) {
    camera();
    light();
    mesh = sheet(*this, 0, samples, of);
    t().root = frames(240);  // four seconds
  }
  S::SurfaceT& surface() { return *pkg->composition->nodes[mesh]->kind.AsSurface(); }
  S::SampledMeshT& shape() { return *surface().source.AsSampledMesh(); }
  /// Each sample brings faces of its own, as a liquid's does: k more points and triangles than two at sample k, whose points go 1 along x and 4 along y a second.
  void faces_of_their_own() {
    S::SampledMeshT& m = shape();
    m.mesh = nullptr;
    for (std::uint32_t k = 0; k < m.samples.size(); ++k) {
      const auto id = blob_id(100 + k);
      auto b = std::make_unique<S::BlobT>();
      b->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(id));
      b->size = 1024, b->role = "faces";
      auto& at = *m.samples[k];
      at.mesh = std::uint32_t(pkg->blobs.size()), at.count = 4 + k, at.triangles = 2 + k, at.fastest = std::make_unique<S::Vec3>(1, 4, 0);
      pkg->blobs.push_back(std::move(b));
    }
  }
  /// It goes along its samples as `seconds` says.
  void along(S::ValueUnion seconds) { base(mesh, S::PropertyId::SampleTime, std::move(seconds)); }
  void by_value(std::string name = "foam") {
    shape().values = {std::move(name)};
    auto c = std::make_unique<S::ColorByT>();
    c->value = S::SurfaceValue::Vertex, c->low = 0, c->high = 1;
    c->palette = {S::PaletteStop(0, S::Vec3(0, 0, 0)), S::PaletteStop(1, S::Vec3(1, 1, 1))};
    surface().color_by = std::move(c);
  }
};

}  // namespace palladion::eval::test
