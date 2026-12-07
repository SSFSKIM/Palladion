#include "palladion/ir/build.h"

#include <algorithm>
#include <cstring>
#include <numeric>

#include "palladion/eval/validate.h"
#include "palladion/ir/node_id.h"
#include "palladion/ir/reflect.h"

namespace palladion::ir {

namespace {

bool invalid(Diagnostics& diagnostics, std::string message) {
  diagnostics.add(code("PACKAGE_INVALID"), std::move(message));
  return false;
}

}  // namespace

bool check_structure(const schema::ScenePackage& pkg, Diagnostics& diagnostics) {
  // The schema version is checked by parse_container, which every reader goes through.
  const schema::Rational* fps = pkg.frame_rate();
  if (fps == nullptr || fps->num() <= 0 || fps->den() <= 0)
    return invalid(diagnostics, "the frame rate is missing or not positive");
  const schema::Composition* comp = pkg.composition();
  if (comp == nullptr) return invalid(diagnostics, "the package has no composition");
  if (const auto* nodes = comp->nodes()) {
    for (std::uint32_t i = 0; i < nodes->size(); ++i) {
      const schema::Node* n = nodes->Get(i);
      const std::int32_t p = n->parent();
      if (p < -1 || p >= std::int32_t(i))
        return invalid(diagnostics, "node " + std::to_string(i) + "'s parent " + std::to_string(p) +
                                        " does not precede it");
      // Absent means unkeyed; an empty key would hash and repack as absent.
      if (n->key() != nullptr && n->key()->size() == 0)
        return invalid(diagnostics, "node " + std::to_string(i) + " has an empty key (an unkeyed node has none)");
    }
  }
  if (const schema::ExprGraph* g = comp->expr(); g && g->nodes()) {
    constexpr std::uint32_t kNone = 0xFFFFFFFFu;
    for (std::uint32_t i = 0; i < g->nodes()->size(); ++i) {
      const schema::ExprNode* n = g->nodes()->Get(i);
      for (std::uint32_t operand : {n->a(), n->b(), n->c()})
        if (operand != kNone && operand >= i)
          return invalid(diagnostics, "expression node " + std::to_string(i) + " is not in topological order");
    }
  }
  if (const auto* blobs = pkg.blobs()) {
    for (std::uint32_t i = 0; i < blobs->size(); ++i) {
      if (blobs->Get(i)->digest() == nullptr)
        return invalid(diagnostics, "blob " + std::to_string(i) + " has no digest");
      if (i > 0) {
        const auto* a = blobs->Get(i - 1)->digest();
        const auto* b = blobs->Get(i)->digest();
        const int order = a->algorithm() != b->algorithm()
                              ? int(a->algorithm()) - int(b->algorithm())
                              : std::memcmp(a->bytes()->data(), b->bytes()->data(), 32);
        if (order >= 0) return invalid(diagnostics, "the blob table is not sorted by digest and unique");
      }
    }
  }
  return true;
}

std::optional<BuiltPackage> build_package(std::span<const std::uint8_t> wire, Diagnostics& diagnostics) {
  std::optional<Container> c = parse_container(wire, Verify::Structure, diagnostics);
  if (!c) return std::nullopt;
  if (c->built()) {
    invalid(diagnostics, "the input is a built package, not the wire form");
    return std::nullopt;
  }
  const std::size_t count = c->resources.size();
  if (!check_structure(*c->package(), diagnostics)) return std::nullopt;

  // Resources: hash, sort by hash, merge equal ones, and rewrite every reference.
  std::vector<Hash> hashes(count);
  for (std::size_t i = 0; i < count; ++i) hashes[i] = blake3(c->resource(i));
  std::vector<std::uint32_t> order(count);
  std::iota(order.begin(), order.end(), 0u);
  std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) { return hashes[a] < hashes[b]; });
  std::vector<std::uint32_t> remap(count);
  std::vector<std::uint32_t> kept;  // old index of each new resource
  for (std::uint32_t old : order) {
    if (kept.empty() || hashes[kept.back()] != hashes[old]) kept.push_back(old);
    remap[old] = static_cast<std::uint32_t>(kept.size() - 1);
  }
  std::vector<std::uint8_t> ir(c->ir.begin(), c->ir.end());
  bool refs_ok = true;
  for_each_resource_ref(object_of<schema::ScenePackage>(),
                        *reinterpret_cast<flatbuffers::Table*>(flatbuffers::GetMutableRoot<schema::ScenePackage>(ir.data())),
                        [&](std::uint32_t& index) {
                          if (index >= count) {
                            refs_ok = false;
                            return;
                          }
                          index = remap[index];
                        });
  if (!refs_ok) {
    invalid(diagnostics, "a resource reference is out of range");
    return std::nullopt;
  }

  std::unique_ptr<schema::ScenePackageT> pkg(schema::GetScenePackage(ir.data())->UnPack());
  pkg->resources.clear();
  std::vector<std::span<const std::uint8_t>> resources;
  std::vector<Hash> sorted_hashes;
  for (std::uint32_t old : kept) {
    auto entry = std::make_unique<schema::ResourceEntryT>();
    entry->hash = std::make_unique<schema::Hash256>(flatbuffers::span<const std::uint8_t, 32>(hashes[old].bytes));
    entry->size = c->resources[old].size;
    pkg->resources.push_back(std::move(entry));
    resources.push_back(c->resource(old));
    sorted_hashes.push_back(hashes[old]);
  }
  if (!assign_node_ids(*pkg->composition, diagnostics)) return std::nullopt;

  flatbuffers::FlatBufferBuilder fbb(ir.size() + 1024);
  fbb.ForceDefaults(true);
  fbb.Finish(schema::ScenePackage::Pack(fbb, pkg.get()), schema::ScenePackageIdentifier());
  std::span<const std::uint8_t> packed(fbb.GetBufferPointer(), fbb.GetSize());
  // Expressions and binding times, on the packed IR so diagnostics carry node ids.
  if (!eval::validate_expressions(*schema::GetScenePackage(packed.data()), diagnostics)) return std::nullopt;

  BuiltPackage out;
  out.ir_hash = canonical_hash(*schema::GetScenePackage(packed.data()));
  out.package_hash = package_hash(out.ir_hash);
  out.file = serialize_container(packed, resources, sorted_hashes, kFlagBuilt, out.package_hash);
  return out;
}

}  // namespace palladion::ir
