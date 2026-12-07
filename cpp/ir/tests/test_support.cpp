#include "test_support.h"

#include <cstring>

namespace palladion::ir::test {

double bits(std::uint64_t pattern) {
  double v;
  std::memcpy(&v, &pattern, 8);
  return v;
}

std::uint64_t bits_of(double v) {
  std::uint64_t b;
  std::memcpy(&b, &v, 8);
  return b;
}

std::unique_ptr<S::NodeT> node(std::int32_t parent, std::string type_name, std::string key, std::uint32_t line) {
  auto n = std::make_unique<S::NodeT>();
  n->parent = parent;
  n->type_name = std::move(type_name);
  n->key = std::move(key);
  n->provenance = std::make_unique<S::ProvenanceT>();
  n->provenance->file = "scene.py";
  n->provenance->line = line;
  n->kind.Set(S::GroupT{});
  return n;
}

std::unique_ptr<S::ScenePackageT> minimal_package() {
  auto pkg = std::make_unique<S::ScenePackageT>();
  pkg->schema_version = kSchemaVersion;
  pkg->frame_rate = std::make_unique<S::Rational>(60, 1);
  pkg->composition = std::make_unique<S::CompositionT>();
  return pkg;
}

std::vector<std::uint8_t> pack(const S::ScenePackageT& pkg) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::ScenePackage::Pack(fbb, &pkg), S::ScenePackageIdentifier());
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

std::vector<std::uint8_t> wire(const S::ScenePackageT& pkg, const std::vector<std::vector<std::uint8_t>>& resources) {
  auto copy = std::unique_ptr<S::ScenePackageT>(S::GetScenePackage(pack(pkg).data())->UnPack());
  copy->resources.clear();
  std::vector<std::span<const std::uint8_t>> spans;
  for (const auto& r : resources) {
    auto e = std::make_unique<S::ResourceEntryT>();
    e->hash = std::make_unique<S::Hash256>();
    e->size = r.size();
    copy->resources.push_back(std::move(e));
    spans.emplace_back(r);
  }
  const auto ir = pack(*copy);
  return serialize_container(ir, spans, {}, 0, Hash{});
}

}  // namespace palladion::ir::test
