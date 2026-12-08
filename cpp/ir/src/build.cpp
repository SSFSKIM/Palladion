#include "palladion/ir/build.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <numeric>

#include "palladion/eval/bake.h"
#include "palladion/eval/morph_bake.h"
#include "palladion/eval/resources.h"
#include "palladion/eval/time.h"
#include "palladion/eval/timing.h"
#include "palladion/eval/tracks.h"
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
  // A frame is a whole number of Flicks (every standard rate's is), so frame f starts
  // at exactly f frames' worth of Flicks and a whole-frame shift moves every time
  // within a clip or a bake by the same amount (C1 FD6).
  if (fps->num() > (std::int64_t(1) << 20) || fps->den() > (std::int64_t(1) << 20) ||
      __int128(eval::kFlicksPerSecond) * fps->den() % fps->num() != 0)
    return invalid(diagnostics, "the frame rate " + std::to_string(fps->num()) + "/" + std::to_string(fps->den()) +
                                    " does not give a whole number of Flicks per frame");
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

namespace {

/// Calls `visit` on every resource reference of a packed IR buffer, which it may rewrite.
void each_resource_ref(std::vector<std::uint8_t>& ir, const std::function<void(std::uint32_t&)>& visit) {
  for_each_resource_ref(object_of<schema::ScenePackage>(),
                        *reinterpret_cast<flatbuffers::Table*>(flatbuffers::GetMutableRoot<schema::ScenePackage>(ir.data())),
                        visit);
}

std::vector<std::uint8_t> pack(const schema::ScenePackageT& pkg, std::size_t hint) {
  flatbuffers::FlatBufferBuilder fbb(hint + 1024);
  fbb.ForceDefaults(true);
  fbb.Finish(schema::ScenePackage::Pack(fbb, &pkg), schema::ScenePackageIdentifier());
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

}  // namespace

std::optional<PackageBuild> PackageBuild::from_wire(std::span<const std::uint8_t> wire, Diagnostics& diagnostics) {
  std::optional<Container> c = parse_container(wire, Verify::Structure, diagnostics);
  if (!c) return std::nullopt;
  if (c->built()) {
    invalid(diagnostics, "the input is a built package, not the wire form");
    return std::nullopt;
  }
  if (!check_structure(*c->package(), diagnostics)) return std::nullopt;
  {
    // The wire carries no baked results (FD4): an imported layout or outline would
    // outlive the build that should have recomputed it.
    const schema::ScenePackage& pkg = *c->package();
    auto count = [](const auto* v) { return v ? v->size() : 0u; };
    const schema::Baked* baked = pkg.baked();
    if (count(pkg.entities()) ||
        (baked && (count(baked->solved()) || count(baked->resolved_from()) || count(baked->tracks()) ||
                   count(baked->typeset()) || count(baked->layout()) || count(baked->morphs())))) {
      invalid(diagnostics, "the wire carries baked results or an entity table, which only the build writes (FD4)");
      return std::nullopt;
    }
    // A glyph's item is bound by the build (C3 AD9): the wire leaves it unbound.
    if (const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr)
      for (std::uint32_t i = 0; i < nodes->size(); ++i)
        if (const auto* g = nodes->Get(i)->kind_as_Glyph(); g && g->item() != 0xFFFFFFFFu) {
          invalid(diagnostics, "node " + std::to_string(i) + ": the wire binds a glyph's item, which only the build "
                                                             "writes (FD4)");
          return std::nullopt;
        }
  }
  std::vector<std::uint8_t> ir(c->ir.begin(), c->ir.end());
  bool refs_ok = true;
  each_resource_ref(ir, [&](std::uint32_t& index) { refs_ok = refs_ok && index < c->resources.size(); });
  if (!refs_ok) {
    invalid(diagnostics, "a resource reference is out of range");
    return std::nullopt;
  }
  PackageBuild b;
  b.package_.reset(schema::GetScenePackage(ir.data())->UnPack());
  for (std::size_t i = 0; i < c->resources.size(); ++i) b.resources_.push_back(c->resource(i));
  if (!assign_node_ids(*b.package_->composition, diagnostics)) return std::nullopt;
  return b;
}

schema::ScenePackageT& PackageBuild::object() {
  stale_ = true;
  return *package_;
}

const schema::ScenePackage& PackageBuild::view() {
  if (stale_) {
    packed_ = pack(*package_, packed_.size());
    stale_ = false;
  }
  return *schema::GetScenePackage(packed_.data());
}

std::uint32_t PackageBuild::add_resource(std::vector<std::uint8_t> bytes) {
  owned_.push_back(std::move(bytes));
  resources_.push_back(owned_.back());
  return std::uint32_t(resources_.size() - 1);
}

std::optional<BuiltPackage> PackageBuild::finish(Diagnostics& diagnostics) {
  // Resources: hash, sort by hash, merge equal ones, and rewrite every reference.
  const std::size_t count = resources_.size();
  std::vector<Hash> hashes(count);
  for (std::size_t i = 0; i < count; ++i) hashes[i] = blake3(resources_[i]);
  std::vector<std::uint32_t> order(count);
  std::iota(order.begin(), order.end(), 0u);
  std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) { return hashes[a] < hashes[b]; });
  std::vector<std::uint32_t> remap(count);
  std::vector<std::uint32_t> kept;  // old index of each new resource
  for (std::uint32_t old : order) {
    if (kept.empty() || hashes[kept.back()] != hashes[old]) kept.push_back(old);
    remap[old] = static_cast<std::uint32_t>(kept.size() - 1);
  }
  view();
  bool refs_ok = true;
  each_resource_ref(packed_, [&](std::uint32_t& index) {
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
  package_.reset(schema::GetScenePackage(packed_.data())->UnPack());
  package_->resources.clear();
  std::vector<std::span<const std::uint8_t>> resources;
  std::vector<Hash> sorted_hashes;
  for (std::uint32_t old : kept) {
    auto entry = std::make_unique<schema::ResourceEntryT>();
    entry->hash = std::make_unique<schema::Hash256>(flatbuffers::span<const std::uint8_t, 32>(hashes[old].bytes));
    entry->size = resources_[old].size();
    package_->resources.push_back(std::move(entry));
    resources.push_back(resources_[old]);
    sorted_hashes.push_back(hashes[old]);
  }
  stale_ = true;
  const schema::ScenePackage& packed = view();
  BuiltPackage out;
  out.ir_hash = canonical_hash(packed);
  out.package_hash = package_hash(out.ir_hash);
  out.file = serialize_container(packed_, resources, sorted_hashes, kFlagBuilt, out.package_hash);
  return out;
}

namespace {

std::span<const schema::SolvedInterval> solved_of(const schema::ScenePackage& pkg) {
  const auto* v = pkg.baked() ? pkg.baked()->solved() : nullptr;
  return v && v->size() ? std::span<const schema::SolvedInterval>(v->Get(0), v->size())
                         : std::span<const schema::SolvedInterval>{};
}

schema::BakedT& baked(PackageBuild& build) {
  auto& b = build.object().baked;
  if (!b) b = std::make_unique<schema::BakedT>();
  return *b;
}

}  // namespace

bool validate_stage(PackageBuild& build, Diagnostics& diagnostics) {
  const bool expressions = eval::validate_expressions(build.view(), diagnostics);
  const bool tracks = eval::check_tracks(build.view(), diagnostics);
  const bool resources = eval::check_geometry_resources(
      build.view(), std::uint32_t(build.resource_count()), [&](std::uint32_t i) { return build.resource(i); },
      diagnostics);
  const bool narrations = eval::check_narrations(build.view(), diagnostics);
  // Before any bake: a spring's track that reads a morph (C3 AD8; morphs bake after springs).
  const bool springs = eval::check_springs_before_morphs(build.view(), diagnostics);
  return expressions && tracks && resources && narrations && springs;
}

bool solve_stage(PackageBuild& build, Diagnostics& diagnostics) {
  const auto solved = eval::solve_timing(build.view(), diagnostics);
  if (!solved) return false;
  baked(build).solved = solved->intervals;
  return eval::check_narration_overlap(build.view(), solved_of(build.view()), diagnostics);
}

bool resolve_stage(PackageBuild& build, Diagnostics& diagnostics) {
  const schema::ScenePackage& pkg = build.view();
  const auto from = eval::resolve_tracks(pkg, solved_of(pkg), diagnostics);
  if (!from) return false;
  auto& out = baked(build).resolved_from;
  out.clear();
  for (const eval::Predecessor& p : *from) {
    auto r = std::make_unique<schema::ResolvedFromT>();
    r->track = p.track;
    r->clip = p.clip;
    r->predecessor = p.predecessor;
    out.push_back(std::move(r));
  }
  return true;
}

namespace {

/// The stateful domains (bake.h), on the resolved tracks: writes `baked.tracks`.
bool spring_bakes(PackageBuild& build, Diagnostics& diagnostics, unsigned threads) {
  const schema::ScenePackage& pkg = build.view();
  std::vector<eval::Predecessor> from;
  if (pkg.baked() && pkg.baked()->resolved_from())
    for (const schema::ResolvedFrom* r : *pkg.baked()->resolved_from()) from.push_back({r->track(), r->clip(), r->predecessor()});
  auto bakes = eval::bake_stateful(pkg, solved_of(pkg), from, threads, diagnostics);
  if (!bakes) return false;
  std::vector<std::unique_ptr<schema::BakedTrackT>> tracks;
  for (eval::Bake& b : *bakes) {
    auto t = std::make_unique<schema::BakedTrackT>();
    t->track = b.track;
    t->clip = b.clip;
    t->data = std::make_unique<schema::ResourceRef>(build.add_resource(std::move(b.data)));
    tracks.push_back(std::move(t));
  }
  baked(build).tracks = std::move(tracks);
  return true;
}

/// The package as built so far, closed as finish() closes it (resources hashed, sorted by
/// hash and merged, every reference rewritten), for a stage that evaluates the scene.
/// `build` keeps its resource indices.
std::optional<std::vector<std::uint8_t>> closed_so_far(PackageBuild& build, Diagnostics& diagnostics) {
  const std::size_t count = build.resource_count();
  std::vector<Hash> hashes(count);
  for (std::size_t i = 0; i < count; ++i) hashes[i] = blake3(build.resource(std::uint32_t(i)));
  std::vector<std::uint32_t> order(count);
  std::iota(order.begin(), order.end(), 0u);
  std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) { return hashes[a] < hashes[b]; });
  std::vector<std::uint32_t> remap(count);
  std::unique_ptr<schema::ScenePackageT> copy(build.view().UnPack());
  copy->resources.clear();
  std::vector<std::span<const std::uint8_t>> resources;
  std::vector<Hash> sorted_hashes;
  for (std::uint32_t old : order) {
    if (sorted_hashes.empty() || sorted_hashes.back() != hashes[old]) {
      auto entry = std::make_unique<schema::ResourceEntryT>();
      entry->hash = std::make_unique<schema::Hash256>(flatbuffers::span<const std::uint8_t, 32>(hashes[old].bytes));
      entry->size = build.resource(old).size();
      copy->resources.push_back(std::move(entry));
      resources.push_back(build.resource(old));
      sorted_hashes.push_back(hashes[old]);
    }
    remap[old] = std::uint32_t(sorted_hashes.size() - 1);
  }
  std::vector<std::uint8_t> ir = pack(*copy, 0);
  bool refs_ok = true;
  each_resource_ref(ir, [&](std::uint32_t& index) {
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
  const Hash hash = package_hash(canonical_hash(*schema::GetScenePackage(ir.data())));
  return serialize_container(ir, resources, sorted_hashes, kFlagBuilt, hash);
}

/// The morphs (C3 AD8; morph_bake.h), on the package with the bakes before them: writes
/// `baked.morphs`.
bool morph_bakes(PackageBuild& build, Diagnostics& diagnostics) {
  // Level by level (morph_bake.h): each level's endpoints are sampled on an evaluator of the
  // package with every earlier level baked.
  const auto levels = eval::plan_morphs(build.view(), diagnostics);
  if (!levels) return false;
  if (!levels->empty()) baked(build).morphs.clear();
  for (const std::vector<std::uint32_t>& level : *levels) {
    const auto file = closed_so_far(build, diagnostics);
    if (!file) return false;
    std::optional<Container> package = parse_container(*file, Verify::Structure, diagnostics);
    if (!package) return false;
    package->verified = Verify::Full;  // its hashes were computed from these bytes just now
    auto bakes = eval::bake_morphs(*package, level, diagnostics);
    if (!bakes) return false;
    auto& out = baked(build).morphs;
    for (eval::MorphBaked& b : *bakes) {
      auto m = std::make_unique<schema::MorphBakeT>();
      m->node = b.node;
      m->data = std::make_unique<schema::ResourceRef>(build.add_resource(std::move(b.data)));
      out.push_back(std::move(m));
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a->node < b->node; });
  }
  return true;
}

}  // namespace

bool bake_stage(PackageBuild& build, Diagnostics& diagnostics, unsigned threads) {
  // In the order build.h states: each bake evaluates the package with the earlier ones written.
  if (!spring_bakes(build, diagnostics, threads)) return false;

  if (!morph_bakes(build, diagnostics)) return false;

  return true;
}

bool entity_stage(PackageBuild& build, Diagnostics& diagnostics) {
  schema::ScenePackageT& pkg = build.object();
  pkg.entities.clear();
  pkg.entities.push_back(std::make_unique<schema::EntityT>());  // the null entity
  for (std::uint32_t i = 0; i < pkg.composition->nodes.size(); ++i) {
    const schema::NodeT& n = *pkg.composition->nodes[i];
    auto e = std::make_unique<schema::EntityT>();
    e->node = i;
    e->node_id = n.id;
    if (const auto* g = n.kind.AsGlyph()) {  // C3 AD9: a glyph's entity names its item
      if (g->item == 0xFFFFFFFFu) {
        // The typeset stage binds every declared glyph or refuses; none ran for this one.
        diagnostics.add(code("SCHEMA_MEMBER_UNIMPLEMENTED"),
                        "node " + std::to_string(i) +
                            ": a Glyph is bound to its item by the build's typeset stage, which has not "
                            "typeset its parent by items (K9.b)");
        return false;
      }
      e->sub_element = std::int32_t(g->item);
    }
    if (n.provenance) e->provenance = std::make_unique<schema::ProvenanceT>(*n.provenance);
    pkg.entities.push_back(std::move(e));
  }
  return true;
}

std::optional<BuiltPackage> build_package(std::span<const std::uint8_t> wire, Diagnostics& diagnostics,
                                          const BuildOptions& options) {
  std::optional<PackageBuild> build = PackageBuild::from_wire(wire, diagnostics);
  if (!build) return std::nullopt;
  if (!validate_stage(*build, diagnostics)) return std::nullopt;
  if (!solve_stage(*build, diagnostics)) return std::nullopt;
  if (!resolve_stage(*build, diagnostics)) return std::nullopt;
  if (!bake_stage(*build, diagnostics, options.threads)) return std::nullopt;
  if (!entity_stage(*build, diagnostics)) return std::nullopt;
  return build->finish(diagnostics);
}

}  // namespace palladion::ir
