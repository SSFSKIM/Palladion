#include "palladion/ir/build.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <numeric>
#include <optional>
#include <set>
#include <utility>

#include "palladion/eval/bake.h"
#include "palladion/eval/color_range.h"
#include "palladion/eval/lights.h"
#include "palladion/eval/names.h"
#include "palladion/eval/opened_package.h"
#include "palladion/eval/outline_capture.h"
#include "palladion/eval/sent_light.h"
#include "palladion/eval/sound_gains.h"
#include "palladion/eval/watch.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/resources.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/step_bake.h"
#include "palladion/eval/time.h"
#include "palladion/eval/timing.h"
#include "palladion/eval/trail.h"
#include "palladion/eval/tracks.h"
#include "palladion/eval/followed.h"
#include "palladion/eval/upright.h"
#include "palladion/eval/validate.h"
#include "palladion/eval/view_scene.h"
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
      // An area absent is automatic placement; an empty one would repack as absent.
      if (const auto* item = n->layout_item(); item && item->area() && item->area()->size() == 0)
        return invalid(diagnostics, "node " + std::to_string(i) +
                                        ": LayoutItem.area is empty (an item placed automatically has none)");
    }
  }
  if (const auto* poses = comp->layout_poses())
    for (std::uint32_t k = 0; k < poses->size(); ++k)
      for (std::uint32_t j = 0; poses->Get(k)->sets() && j < poses->Get(k)->sets()->size(); ++j)
        if (const auto* item = poses->Get(k)->sets()->Get(j)->state_as_LayoutItem();
            item && item->area() && item->area()->size() == 0)
          return invalid(diagnostics, "Composition.layout_poses[" + std::to_string(k) + "].sets[" +
                                          std::to_string(j) + "]: LayoutItem.area is empty (one named with no "
                                                              "value places the item automatically)");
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
                   count(baked->typeset()) || count(baked->layout()) || count(baked->layout_travel()) ||
                   count(baked->outlines()) || count(baked->trails()) || count(baked->color_ranges()) || count(baked->given()) ||
                   count(baked->shaders()) || baked->shader_build() || baked->sent_light() || baked->jumps() || count(baked->sound_gains())))) {
      invalid(diagnostics, "the wire carries baked results or an entity table, which only the build writes (FD4)");
      return std::nullopt;
    }
    // How far a simulation is worked out the build finds in the store (cpp/daemon/jobs/src/bakes.h): the wire has the start alone.
    if (const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr)
      for (std::uint32_t i = 0; i < nodes->size(); ++i) {
        const schema::Bake* b = nodes->Get(i)->kind_as_Bake();
        if (!b) continue;
        bool more = b->run() || b->done();
        for (std::uint32_t k = 0; b->gives() && k < b->gives()->size(); ++k) {
          const schema::Node* to = b->gives()->Get(k) < nodes->size() ? nodes->Get(b->gives()->Get(k)) : nullptr;
          const schema::SampledMesh* mesh = to && to->kind_as_Surface() ? to->kind_as_Surface()->source_as_SampledMesh() : nullptr;
          const schema::GasOf* gas = to && to->kind_as_Density() ? to->kind_as_Density()->gas() : nullptr;
          const schema::SampledField* field = to ? to->kind_as_SampledField() : nullptr;
          more = more || (field && count(field->samples()) > 1) || (mesh && count(mesh->samples()) > 1) || (gas && count(gas->samples()) > 1);
        }
        if (more) {
          invalid(diagnostics, "node " + std::to_string(i) + ": the wire has a simulation worked out, which only the build puts in (FD4)");
          return std::nullopt;
        }
      }
    // A glyph's item is bound by the build (C3 AD9): the wire leaves it unbound.
    if (const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr)
      for (std::uint32_t i = 0; i < nodes->size(); ++i)
        if (const auto* camera = nodes->Get(i)->kind_as_Camera(); camera && camera->upright() && camera->upright()->made()) {
          invalid(diagnostics, "node " + std::to_string(i) + ": the wire has a camera's Upright as made, which only the build makes (FD4)");
          return std::nullopt;
        } else if (const auto* f = nodes->Get(i)->kind_as_SampledField(); f && f->followed() && f->followed()->made()) {
          invalid(diagnostics, "node " + std::to_string(i) + ": the wire has the values that a field follows as worked out, which only the build does (FD4)");
          return std::nullopt;
        } else if (const auto* g = nodes->Get(i)->kind_as_Glyph()) {
          bool bound = g->item() != 0xFFFFFFFFu;
          if (g->alternates())  // and its alternates' (a struct has no default: the wire writes the sentinel)
            for (const schema::GlyphAlt* a : *g->alternates()) bound = bound || a->item() != 0xFFFFFFFFu;
          if (bound) {
            invalid(diagnostics, "node " + std::to_string(i) + ": the wire binds a glyph's item, which only the "
                                                               "build writes (FD4)");
            return std::nullopt;
          }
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

PackageBuild PackageBuild::beside(std::unique_ptr<schema::ScenePackageT> package) const {
  PackageBuild out;
  out.package_ = std::move(package);
  out.resources_ = resources_, out.hashes_ = hashes_, out.laid_out = laid_out;
  return out;
}

std::uint32_t PackageBuild::add_resource(std::vector<std::uint8_t> bytes) {
  owned_.push_back(std::move(bytes));
  resources_.push_back(owned_.back());
  return std::uint32_t(resources_.size() - 1);
}

namespace {
/// A redraw slot's points scan remembered by resource index for the whole build
/// (PackageBuild::redraw_points_finite).
eval::PathPointsMemo redraw_points_memo(PackageBuild& build) {
  return {[&build](std::uint32_t r) {
            return r < build.redraw_points_finite.size() && build.redraw_points_finite[r] != 0;
          },
          [&build](std::uint32_t r) {
            if (build.redraw_points_finite.size() <= r) build.redraw_points_finite.resize(r + 1, 0);
            build.redraw_points_finite[r] = 1;
          }};
}
}  // namespace

std::optional<PackageBuild::Closed> PackageBuild::closed(Diagnostics& diagnostics) {
  // Resources: keep the referenced ones (a stage may have replaced what referred to
  // one), hash, sort by hash, merge equal ones, and rewrite every reference.
  const std::size_t count = resources_.size();
  view();
  std::vector<char> used(count, 0);
  bool refs_ok = true;
  each_resource_ref(packed_, [&](std::uint32_t& index) {
    if (index >= count)
      refs_ok = false;
    else
      used[index] = 1;
  });
  if (!refs_ok) {
    invalid(diagnostics, "a resource reference is out of range");
    return std::nullopt;
  }
  std::vector<std::uint32_t> order;
  for (std::uint32_t i = 0; i < count; ++i)
    if (used[i]) order.push_back(i);
  hashes_.resize(count);
  std::vector<std::uint32_t> fresh;
  std::vector<std::span<const std::uint8_t>> parts;
  for (std::uint32_t i : order)
    if (!hashes_[i]) {
      fresh.push_back(i);
      parts.push_back(resources_[i]);
    }
  const std::vector<Hash> made = blake3_each(parts);
  for (std::size_t k = 0; k < fresh.size(); ++k) hashes_[fresh[k]] = made[k];
  const auto hash = [&](std::uint32_t i) -> const Hash& { return *hashes_[i]; };
  std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) { return hash(a) < hash(b); });
  std::vector<std::uint32_t> remap(count);
  std::vector<std::uint32_t> kept;  // old index of each new resource
  for (std::uint32_t old : order) {
    if (kept.empty() || hash(kept.back()) != hash(old)) kept.push_back(old);
    remap[old] = static_cast<std::uint32_t>(kept.size() - 1);
  }
  // On a copy: the build keeps its package and its resource indices.
  std::vector<std::uint8_t> ir = packed_;
  each_resource_ref(ir, [&](std::uint32_t& index) { index = remap[index]; });
  std::unique_ptr<schema::ScenePackageT> closed(schema::GetScenePackage(ir.data())->UnPack());
  closed->resources.clear();
  for (std::uint32_t old : kept) {
    auto entry = std::make_unique<schema::ResourceEntryT>();
    entry->hash = std::make_unique<schema::Hash256>(flatbuffers::span<const std::uint8_t, 32>(hash(old).bytes));
    entry->size = resources_[old].size();
    closed->resources.push_back(std::move(entry));
  }
  ir = pack(*closed, ir.size());
  return Closed{std::move(ir), std::move(kept)};
}

std::optional<BuiltPackage> PackageBuild::closed_so_far(Diagnostics& diagnostics) {
  const std::optional<Closed> c = closed(diagnostics);
  if (!c) return std::nullopt;
  std::vector<std::span<const std::uint8_t>> resources;
  std::vector<Hash> hashes;
  for (const std::uint32_t old : c->kept) resources.push_back(resources_[old]), hashes.push_back(*hashes_[old]);
  BuiltPackage out;
  out.ir_hash = canonical_hash(*schema::GetScenePackage(c->ir.data()));
  out.package_hash = package_hash(out.ir_hash);
  out.file = serialize_container(c->ir, resources, hashes, kFlagBuilt, out.package_hash);
  return out;
}

std::optional<PackageBuild::Standing> PackageBuild::standing(Diagnostics& diagnostics) {
  std::optional<Closed> c = closed(diagnostics);
  if (!c) return std::nullopt;
  Standing out;
  out.ir = std::move(c->ir);
  out.container.ir = out.ir;
  out.container.flags = kFlagBuilt;
  out.container.verified = Verify::Full;  // the hashes are of these bytes
  for (const std::uint32_t old : c->kept)
    out.container.resources.push_back({*hashes_[old], 0, resources_[old].size(), resources_[old].data()});
  return out;
}

std::optional<BuiltPackage> PackageBuild::finish(Diagnostics& diagnostics) {
  // C3's redraw floor: a redraw slot that a stage wrote or changed after validation is checked before
  // publication, as validation checks one (eval::check_redraw_slots).
  {
    const eval::PathPointsMemo points = redraw_points_memo(*this);
    const eval::PackageResources bytes{[&](std::uint32_t i) { return resource(i); },
                                       std::uint32_t(resource_count()), &points};
    if (!eval::check_redraw_slots(view(), diagnostics, &bytes)) return std::nullopt;
  }
  const auto ranges = eval::plan_color_ranges(view());
  if (ranges.size() != (package_->baked ? package_->baked->color_ranges.size() : 0)) {
    diagnostics.add(code("PACKAGE_INVALID"), "node " + std::to_string(ranges.empty() ? 0 : ranges.front()) +
                                                 " is coloured over a range that no stage of this build found; the bake stage "
                                                 "(ir::bake_stage) finds every one");
    return std::nullopt;
  }
  if (const auto sounds = eval::plan_sound_gains(view()); sounds.size() != (package_->baked ? package_->baked->sound_gains.size() : 0)) {
    diagnostics.add(code("PACKAGE_INVALID"), "sound " + std::to_string(sounds.empty() ? 0 : sounds.front()) +
                                                 " is as loud as a value of the scene that no stage of this build worked out; the bake stage "
                                                 "(ir::bake_stage) works every one out");
    return std::nullopt;
  }
  if (const auto left = eval::plan_uprights(view()); !left.empty()) {
    diagnostics.add(code("PACKAGE_INVALID"), "node " + std::to_string(left.front()) +
                                                 " is a camera whose Upright no stage of this build made; the bake stage (ir::bake_stage) makes every one");
    return std::nullopt;
  }
  if (const auto left = eval::plan_followed(view()); !left.empty()) {
    diagnostics.add(code("PACKAGE_INVALID"), "node " + std::to_string(left.front()) +
                                                 " is a field that follows values no stage of this build worked out; the bake stage (ir::bake_stage) does so for every one");
    return std::nullopt;
  }
  // What a shader's source declares is known once it is compiled; the scene is held to it then.
  for (std::uint32_t i = 0; i < package_->composition->nodes.size(); ++i)
    if (package_->composition->nodes[i]->kind.AsShader() && eval::baked_shader(view(), i) < 0) {
      diagnostics.add(code("PACKAGE_INVALID"), "node " + std::to_string(i) + " is a shader that no stage of this build compiled");
      return std::nullopt;
    }
  if (!eval::check_shaders(view(), diagnostics)) return std::nullopt;
  const auto& nodes = package_->composition->nodes;
  // An evaluator takes a captured outline without its bake as not baked yet (the bake stage's own packages hold such), so
  // a package closed without one would not draw it.
  {
    std::uint32_t first = 0, missing = 0;
    eval::each_captured(*view().composition(), [&](std::uint32_t node, std::uint32_t k, const schema::OutlineCapture&) {
      if (!eval::outline_bake(view(), node, k) && missing++ == 0) first = node;
    });
    if (missing) {
      const schema::NodeT& n = *nodes[first];
      Diagnostic& diag = diagnostics.add(
          code("PACKAGE_INVALID"),
          "node " + std::to_string(first) + " has a captured outline with no bake" +
              (missing > 1 ? " (" + std::to_string(missing - 1) + " more have none)" : "") +
              ": no stage of this build wrote one, and the bake stage (ir::bake_stage) makes every one");
      diag.node_id = n.id;
      if (n.provenance) {
        diag.file = n.provenance->file;
        diag.line = n.provenance->line;
      }
      return std::nullopt;
    }
  }
  // What the layout stage places (C3 V8): a node that states avoid, and a container a declared
  // pose with sets lays out. The evaluator places a node without the stage's rows by its own
  // transform alone, so a package closed without the stage would draw them in the wrong place and
  // say nothing. Whether the stage ran is all this checks; what it wrote is the stage's.
  if (!laid_out) {
    std::vector<const char*> why(nodes.size(), nullptr);
    for (const auto& p : package_->composition->layout_poses)
      if (p && !p->sets.empty() && p->node < nodes.size()) why[p->node] = "a declared pose with sets lays it out";
    for (std::uint32_t i = 0; i < nodes.size(); ++i)
      if (nodes[i]->avoid) why[i] = "it states avoid";
    std::uint32_t at = 0, owed = 0;
    for (std::uint32_t i = 0; i < nodes.size(); ++i)
      if (why[i] && owed++ == 0) at = i;
    if (owed) {
      const schema::NodeT& n = *nodes[at];
      Diagnostic& diag = diagnostics.add(
          code("PACKAGE_INVALID"),
          "node " + std::to_string(at) + " is placed by the layout stage (" + why[at] + ")" +
              (owed > 1 ? ", as are " + std::to_string(owed - 1) + " more" : "") +
              ": no stage of this build laid the scene out, and the layout stage (jobs::layout_stage) places "
              "every such node");
      diag.node_id = n.id;
      if (n.provenance) {
        diag.file = n.provenance->file;
        diag.line = n.provenance->line;
      }
      return std::nullopt;
    }
  }
  // A deferred choice (validate_stage's list, which bake_stage empties once it has checked it)
  // still here was never checked: a constant choice that selects no item would draw nothing.
  if (!deferred_choices.empty()) {
    const std::uint32_t g = deferred_choices.front();
    const std::size_t more = deferred_choices.size() - 1;
    Diagnostic& diag = diagnostics.add(
        code("PACKAGE_INVALID"),
        "node " + std::to_string(g) + " is a Glyph whose constant Choice validation deferred" +
            (more ? ", as are " + std::to_string(more) + " more" : "") +
            ": no stage of this build checked it, and the bake stage (ir::bake_stage) checks every one");
    if (g < nodes.size()) {
      const schema::NodeT& n = *nodes[g];
      diag.node_id = n.id;
      if (n.provenance) {
        diag.file = n.provenance->file;
        diag.line = n.provenance->line;
      }
    }
    return std::nullopt;
  }
  auto built = closed_so_far(diagnostics);
  // A time of its own (Node.shown_frame, own_time) is an expression of anything, and what it gives is known here.
  const auto own = [](const auto& n) { return n->shown_frame || n->own_time; };
  if (built && std::any_of(nodes.begin(), nodes.end(), own)) {
    const auto container = parse_container(built->file, Verify::Structure, diagnostics);
    const auto evaluator = container ? eval::SceneEvaluator::create(*container, diagnostics) : std::nullopt;
    if (!evaluator || !evaluator->own_times_hold(diagnostics)) return std::nullopt;
  }
  return built;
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

/// The other scenes that views show (package.fbs View.shot): packages that this engine built, each read whole once.
static bool check_shots(PackageBuild& build, Diagnostics& diagnostics) {
  const schema::Composition* comp = build.view().composition();
  std::set<std::uint32_t> met;
  for (std::uint32_t i = 0; comp && comp->nodes() && i < comp->nodes()->size(); ++i)
    if (const schema::View* v = eval::view_of(*comp, i); v && v->shot() && !eval::shot_in(build.resource(v->shot()->index()), !met.insert(v->shot()->index()).second, *v, diagnostics)) return false;
  return true;
}

bool validate_stage(PackageBuild& build, Diagnostics& diagnostics) {
  // The resources bind Sampled tables where validation evaluates a constant (a Glyph's Choice).
  const eval::PathPointsMemo points = redraw_points_memo(build);
  const eval::PackageResources bytes{[&](std::uint32_t i) { return build.resource(i); },
                                     std::uint32_t(build.resource_count()), &points};
  std::optional<eval::ReadGraph> order;
  const bool expressions =
      eval::validate_expressions(build.view(), diagnostics, bytes, &build.deferred_choices, &order);
  build.read_order = order ? std::make_shared<eval::ReadGraph>(std::move(*order)) : nullptr;
  const bool tracks = eval::check_tracks(build.view(), diagnostics);
  const bool resources = eval::check_geometry_resources(
      build.view(), std::uint32_t(build.resource_count()), [&](std::uint32_t i) { return build.resource(i); },
      diagnostics);
  const bool narrations = eval::check_narrations(build.view(), diagnostics);
  const bool generated = eval::check_generated(build.view(), diagnostics);
  const bool sounds = eval::check_sounds(build.view(), diagnostics);
  const bool footage = eval::check_footage(build.view(), diagnostics) && eval::check_views(build.view(), diagnostics) && check_shots(build, diagnostics);
  // Before any bake: a spring's track that reads a stepped value (C3 AD13): springs bake before step clips.
  const bool steps = eval::check_springs_before_steps(build.view(), diagnostics);
  const bool names = eval::check_names(build.view(), diagnostics);
  return expressions && names && tracks && resources && narrations && generated && sounds && footage && steps;
}

bool solve_stage(PackageBuild& build, Diagnostics& diagnostics) {
  const auto solved = eval::solve_timing(build.view(), diagnostics);
  if (!solved) return false;
  baked(build).solved = solved->intervals;
  return eval::check_narration_overlap(build.view(), solved_of(build.view()), diagnostics);
}

namespace {

/// Which way is up in the picture of each camera that comes near straight above (upright.h), of those not made yet for which
/// all that they go by is there. `last`: they have to be.
bool uprights(PackageBuild& build, Diagnostics& diagnostics, bool before_layout, bool last = false) {
  const std::vector<std::uint32_t> nodes = eval::plan_uprights(build.view());
  if (nodes.empty()) return true;
  const auto so_far = build.closed_so_far(diagnostics);
  if (!so_far) return false;
  std::optional<Container> package = parse_container(so_far->file, Verify::Structure, diagnostics);
  if (!package) return false;
  package->verified = Verify::Full;  // its hashes were computed from these bytes just now
  auto made = eval::bake_uprights(*package, nodes, before_layout, diagnostics);
  if (!made) return false;
  for (eval::UprightBaked& m : *made) {
    schema::CompositionT& comp = *build.object().composition;
    schema::UprightT& u = *comp.nodes[m.node]->kind.AsCamera()->upright;
    const std::uint32_t stood = u.table->index(), table = build.add_resource(std::move(m.table));
    u.table = std::make_unique<schema::ResourceRef>(table);
    u.made = true;
    for (auto& n : comp.expr->nodes)
      if (n->resource && n->op == schema::ExprOp::Sampled && n->resource->index() == stood) n->resource = std::make_unique<schema::ResourceRef>(table);
  }
  if (!last || made->size() == nodes.size()) return true;
  diagnostics.add(code("BUILD_INTERNAL"), "the bake stage could not make the Upright of node " + std::to_string(nodes.front()));
  return false;
}

/// What fields hold of how values go over the film (followed.h), of those not worked out yet for which all that they follow is there.
/// `last`: it has to be.
/// `by_runs`: those that go by what simulations gave, made or not.
bool followed(PackageBuild& build, Diagnostics& diagnostics, bool before_layout, bool last = false, bool by_runs = false) {
  const std::vector<std::uint32_t> nodes = eval::plan_followed(build.view(), by_runs);
  if (nodes.empty()) return true;
  const auto so_far = build.standing(diagnostics);
  if (!so_far) return false;
  auto made = eval::bake_followed(so_far->container, nodes, before_layout, diagnostics, by_runs);
  if (!made) return false;
  for (eval::FollowedBaked& m : *made) {
    schema::SampledFieldT& f = *build.object().composition->nodes[m.node]->kind.AsSampledField();
    f.axes[0]->count = m.places;
    for (std::size_t c = 0; c < m.columns.size(); ++c) f.columns[c]->data = std::make_unique<schema::ResourceRef>(build.add_resource(std::move(m.columns[c])));
    f.followed->made = true;
  }
  if (!last || made->size() == nodes.size()) return true;
  diagnostics.add(code("BUILD_INTERNAL"), "the bake stage could not work out what node " + std::to_string(nodes.front()) + " follows");
  return false;
}

/// Both, which go by nothing of one another's.
bool gone_over(PackageBuild& build, Diagnostics& diagnostics, bool before_layout, bool last = false) {
  return uprights(build, diagnostics, before_layout, last) && followed(build, diagnostics, before_layout, last);
}

}  // namespace

bool resolve_stage(PackageBuild& build, Diagnostics& diagnostics) {
  const schema::ScenePackage& pkg = build.view();
  std::optional<eval::ReadGraph> order;
  if (const auto made = std::exchange(build.read_order, nullptr)) order = std::move(*made);
  const auto from = eval::resolve_tracks(pkg, solved_of(pkg), diagnostics, std::move(order));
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
  return gone_over(build, diagnostics, /*before_layout=*/true);
}

namespace {

/// The stateful domains (bake.h), on the resolved tracks: writes `baked.tracks`.
bool spring_bakes(PackageBuild& build, Diagnostics& diagnostics, unsigned threads) {
  const schema::ScenePackage& pkg = build.view();
  std::vector<eval::Predecessor> from;
  if (pkg.baked() && pkg.baked()->resolved_from())
    for (const schema::ResolvedFrom* r : *pkg.baked()->resolved_from()) from.push_back({r->track(), r->clip(), r->predecessor()});
  const eval::PackageResources resources{[&](std::uint32_t i) { return build.resource(i); },
                                         std::uint32_t(build.resource_count())};
  auto bakes = eval::bake_stateful(pkg, resources, solved_of(pkg), from, threads, diagnostics);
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

/// The step clips (C3 AD13; step_bake.h), on the package with the springs baked: adds their
/// rows to `baked.tracks`. A package with no StepClip does no work here, not even closed_so_far().
bool step_bakes(PackageBuild& build, Diagnostics& diagnostics, unsigned threads, eval::StepCallout* callout,
                eval::ExternalOutcome* outcome) {
  // An external one too: bake_steps runs it through `callout`, or refuses it by name without one.
  if (eval::plan_steps(build.view()).empty() && eval::plan_external(build.view()).empty()) return true;
  const auto so_far = build.standing(diagnostics);
  if (!so_far) return false;
  auto bakes = eval::bake_steps(so_far->container, threads, diagnostics, nullptr, callout, outcome);
  if (!bakes) return false;
  auto& tracks = baked(build).tracks;
  for (eval::Bake& b : *bakes) {
    auto t = std::make_unique<schema::BakedTrackT>();
    t->track = b.track;
    t->clip = b.clip;
    t->data = std::make_unique<schema::ResourceRef>(build.add_resource(std::move(b.data)));
    tracks.push_back(std::move(t));
  }
  std::sort(tracks.begin(), tracks.end(),
            [](const auto& a, const auto& b) { return std::pair(a->track, a->clip) < std::pair(b->track, b->clip); });
  return true;
}

/// The trails (C3 V7; trail.h): each StepTrail's track's samples joined into its polyline, from
/// the step clips' rows and nothing evaluated; writes `baked.trails`, by node.
bool trail_bakes(PackageBuild& build, Diagnostics& diagnostics) {
  const eval::PackageResources resources{[&](std::uint32_t i) { return build.resource(i); },
                                         std::uint32_t(build.resource_count())};
  auto trails = eval::bake_trails(build.view(), resources, diagnostics);
  if (!trails) return false;
  if (trails->empty()) return true;
  auto& out = baked(build).trails;
  out.clear();
  for (eval::TrailBaked& t : *trails) {
    auto row = std::make_unique<schema::BakedTrailT>();
    row->node = t.node;
    row->path = std::make_unique<schema::ResourceRef>(build.add_resource(std::move(t.data)));
    out.push_back(std::move(row));
  }
  return true;
}

/// The captured outlines without a bake (outline_capture.h) that take nothing of a step clip or a trail, or with `all`
/// every one, on the package with the bakes before them: adds their rows to `baked.outlines`. No work without one.
bool outline_bakes(PackageBuild& build, bool all, Diagnostics& diagnostics) {
  bool any = false;
  const schema::ScenePackage& pkg = build.view();
  eval::each_captured(*pkg.composition(), [&](std::uint32_t node, std::uint32_t k, const schema::OutlineCapture&) {
    any = any || !eval::outline_bake(pkg, node, k);
  });
  if (!any) return true;
  const auto so_far = build.standing(diagnostics);
  if (!so_far) return false;
  auto made = eval::bake_outlines(so_far->container, all, diagnostics);
  if (!made) return false;
  auto& out = baked(build).outlines;
  for (eval::OutlineBaked& b : *made) {
    auto row = std::make_unique<schema::OutlineBakeT>();
    row->node = b.node;
    row->alternate = b.alternate;
    row->verbs = std::make_unique<schema::ResourceRef>(build.add_resource(std::move(b.verbs)));
    row->data = std::make_unique<schema::ResourceRef>(build.add_resource(std::move(b.data)));
    out.push_back(std::move(row));
  }
  std::sort(out.begin(), out.end(),
            [](const auto& a, const auto& b) { return std::pair(a->node, a->alternate) < std::pair(b->node, b->alternate); });
  return true;
}

/// The names that the build places (names.h), on the package with every bake that moves anything: adds the samples of their
/// planned step clips to `baked.tracks`.
bool names_bakes(PackageBuild& build, Diagnostics& diagnostics, unsigned threads) {
  const auto* names = build.view().composition()->names();
  if (!names || !names->size()) return true;
  const auto so_far = build.standing(diagnostics);
  if (!so_far) return false;
  auto bakes = eval::bake_names(so_far->container, threads, diagnostics);
  if (!bakes) return false;
  auto& tracks = baked(build).tracks;
  std::erase_if(tracks, [&](const auto& t) {
    return std::ranges::any_of(*bakes, [&](const eval::Bake& b) { return b.track == t->track && b.clip == t->clip; });
  });
  for (eval::Bake& b : *bakes) {
    auto t = std::make_unique<schema::BakedTrackT>();
    t->track = b.track;
    t->clip = b.clip;
    t->data = std::make_unique<schema::ResourceRef>(build.add_resource(std::move(b.data)));
    tracks.push_back(std::move(t));
  }
  std::sort(tracks.begin(), tracks.end(),
            [](const auto& a, const auto& b) { return std::pair(a->track, a->clip) < std::pair(b->track, b->clip); });
  return true;
}

/// The ranges of surfaces coloured by value (color_range.h), on the package with every other bake: writes
/// `baked.color_ranges`, by node.
bool color_ranges(PackageBuild& build, Diagnostics& diagnostics) {
  const std::vector<std::uint32_t> nodes = eval::plan_color_ranges(build.view());
  if (nodes.empty()) return true;
  const auto so_far = build.standing(diagnostics);
  if (!so_far) return false;
  const auto ranges = eval::bake_color_ranges(so_far->container, nodes, diagnostics);
  if (!ranges) return false;
  auto& out = baked(build).color_ranges;
  out.clear();
  for (const eval::ColorRangeBaked& r : *ranges) out.push_back(schema::ColorRange(r.node, r.low, r.high));
  return true;
}

/// How loud each sound is that follows a value of the scene (sound_gains.h), on the package with every bake that moves
/// anything: writes `baked.sound_gains`, by sound.
bool sound_gains(PackageBuild& build, Diagnostics& diagnostics) {
  const std::vector<std::uint32_t> sounds = eval::plan_sound_gains(build.view());
  if (sounds.empty()) return true;
  const auto so_far = build.standing(diagnostics);
  if (!so_far) return false;
  auto made = eval::bake_sound_gains(so_far->container, sounds, diagnostics);
  if (!made) return false;
  auto& out = baked(build).sound_gains;
  out.clear();
  for (eval::SoundGainBaked& g : *made) {
    auto row = std::make_unique<schema::SoundGainT>();
    row->sound = g.sound, row->first = g.first, row->factors = std::move(g.factors);
    out.push_back(std::move(row));
  }
  return true;
}

/// Whether every Rectangle light keeps its sides at right angles, every sky's picture is only turned and no more lamps shine at once than are drawn (lights.h), on
/// the package with every bake.
bool lamps(PackageBuild& build, Diagnostics& diagnostics) {
  if (!eval::may_misplace_lamps(build.view())) return true;
  const auto so_far = build.standing(diagnostics);
  if (!so_far) return false;
  return eval::check_lamps(so_far->container, diagnostics);
}

/// Says GLOW_LIGHTS_NOTHING of a scene where something shines and no light asks for what surfaces send on.
void glows(PackageBuild& build, Diagnostics& diagnostics) {
  if (eval::wants_sent_light(build.view())) return;
  const auto i = eval::glow_that_lights_nothing(build.view());
  if (!i) return;
  const schema::Node& n = *build.view().composition()->nodes()->Get(*i);
  Diagnostic& diag = diagnostics.add(code("GLOW_LIGHTS_NOTHING"), "node " + std::to_string(*i) + (n.key() && n.key()->size() ? " \"" + n.key()->str() + "\"" : "") +
                                                                      " shines, and lights nothing round it, as none of the scene's lights throws shadows");
  diag.node_id = n.id();
  if (const auto* p = n.provenance()) {
    if (p->file()) diag.file = p->file()->str();
    diag.line = p->line();
  }
}

/// Whether a scene has a Camera and Surfaces.
bool in_3d(const schema::ScenePackage& package) {
  bool camera = false, surface = false;
  if (const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr)
    for (const schema::Node* n : *nodes) camera = camera || n->kind_type() == schema::NodeKind::Camera, surface = surface || n->kind_type() == schema::NodeKind::Surface;
  return camera && surface;
}

/// How a 3D scene goes from frame to frame (watch.h), on the package with every other bake: writes `baked.jumps`. And what its surfaces
/// send on of its light (sent_light.h): writes `baked.sent_light`.
bool frames_and_light(PackageBuild& build, Diagnostics& diagnostics, const LightOptions& options) {
  const bool measured = options.answers ? eval::may_want_sent_light(build.view()) : eval::wants_sent_light(build.view());
  if (!measured && !in_3d(build.view())) return true;
  const auto so_far = build.closed_so_far(diagnostics);
  if (!so_far) return false;
  std::optional<Container> package = parse_container(so_far->file, Verify::Structure, diagnostics);
  if (!package) return false;
  package->verified = Verify::Full;  // its hashes were computed from these bytes just now
  // Where no light is measured a build goes over the frames by the camera and the lights alone: at every edit its author waits for it.
  if (!measured) return baked(build).jumps = eval::watch_scene(*package, options.threads, options.answers, options.says, nullptr, true).jumps, true;
  const auto sent = eval::bake_sent_light(*package, diagnostics, {.kept = options.kept, .threads = options.threads, .answers = options.answers, .blobs = options.blobs, .says = options.says, .most_places = options.most_places});
  if (!sent) return false;
  baked(build).jumps = sent->jumps;
  if (eval::sends_nothing(*package->package(), *sent)) return true;
  auto out = std::make_unique<schema::SentLightT>();
  for (const auto& p : sent->places) out->places.push_back(schema::Vec3(p[0], p[1], p[2]));
  out->reaches = sent->reaches, out->near = sent->near, out->frames = sent->frames;
  out->gone = sent->gone;
  for (const eval::SentLight::Light& l : sent->lights) out->lights.push_back(schema::SentLightKey(schema::SentLightOf(l.of), l.node));
  schema::ColumnDataT numbers;
  numbers.singles.resize(3 * eval::SentLight::kNumbers * sent->numbers.size());
  std::memcpy(numbers.singles.data(), sent->numbers.data(), numbers.singles.size() * sizeof(float));
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(schema::ColumnData::Pack(fbb, &numbers));
  out->numbers = std::make_unique<schema::ResourceRef>(build.add_resource({fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()}));
  baked(build).sent_light = std::move(out);
  return true;
}

/// What the bakes above are for each view that gives a tracker another value (view_scene.h), and that its scene can be shown; and
/// how it goes from frame to frame and what surfaces send on in each Space and before each other camera that a view sees through: writes
/// `baked.given`.
bool given_bakes(PackageBuild& build, Diagnostics& diagnostics, const LightOptions& options) {
  std::vector<std::uint32_t> views;
  for (std::uint32_t i = 0; i < build.object().composition->nodes.size(); ++i)
    if (const auto* f = build.object().composition->nodes[i]->kind.AsFootage(); f && f->view && !f->view->given.empty()) views.push_back(i);
  std::vector<std::uint32_t> lit;
  if (in_3d(build.view())) lit = eval::views_lit_apart(*build.view().composition()), lit.insert(lit.end(), views.begin(), views.end());
  if (views.empty() && lit.empty()) return true;
  const auto name = [](std::uint32_t i) { return "node " + std::to_string(i) + " (Footage): "; };
  const bool external = !eval::plan_external(build.view()).empty();
  const bool any = build.object().baked && (!build.object().baked->tracks.empty() || !build.object().baked->outlines.empty() || !build.object().baked->trails.empty() || !build.object().baked->color_ranges.empty());
  std::vector<std::unique_ptr<schema::GivenBakesT>> all;
  for (const std::uint32_t i : views) {
    if (external) {
      diagnostics.add(code("VIEW_UNSUPPORTED"), name(i) + "its view gives a tracker another value, and an updater of this scene is run in Python, once, with the scene's own value");
      return false;
    }
    if (any) {
      // What those are for a view that gives values inside one that does would be a third set.
      std::vector<std::uint32_t> inner = eval::views_shown(*build.view().composition(), i);
      for (std::size_t n = 0; n < inner.size(); ++n) {
        if (std::ranges::find(views, inner[n]) != views.end()) {
          diagnostics.add(code("VIEW_UNSUPPORTED"), name(i) + "its view gives a tracker another value and shows " + name(inner[n]) + "which does too, in a scene with springs, changes of shape or trails, which are worked out for one of them at a time: leave that view out of this one, exclude=");
          return false;
        }
        for (const std::uint32_t more : eval::views_shown(*build.view().composition(), inner[n]))
          if (std::ranges::find(inner, more) == inner.end()) inner.push_back(more);
      }
      const auto bytes = eval::view_scene(build.view(), i, diagnostics);
      if (!bytes) return false;
      PackageBuild own = build.beside(std::unique_ptr<schema::ScenePackageT>(schema::GetScenePackage(bytes->data())->UnPack()));
      const auto first = std::uint32_t(build.resource_count());
      schema::BakedT& made = baked(own);
      made.tracks.clear(), made.outlines.clear(), made.trails.clear(), made.color_ranges.clear(), made.given.clear();
      if (!spring_bakes(own, diagnostics, options.threads) || !outline_bakes(own, false, diagnostics) || !step_bakes(own, diagnostics, options.threads, nullptr, nullptr) || !trail_bakes(own, diagnostics) ||
          !outline_bakes(own, true, diagnostics) || !color_ranges(own, diagnostics))
        return false;
      auto g = std::make_unique<schema::GivenBakesT>();
      g->view = i;
      const auto take = [&](std::unique_ptr<schema::ResourceRef>& r) {
        if (r && r->index() >= first) {
          const auto b = own.resource(r->index());
          *r = schema::ResourceRef(build.add_resource({b.begin(), b.end()}));
        }
      };
      schema::BakedT& of = baked(own);
      for (auto& t : of.tracks) take(t->data);
      for (auto& o : of.outlines) take(o->verbs), take(o->data);
      for (auto& t : of.trails) take(t->path);
      g->tracks = std::move(of.tracks), g->outlines = std::move(of.outlines), g->trails = std::move(of.trails), g->color_ranges = std::move(of.color_ranges);
      all.push_back(std::move(g));
    }
  }
  baked(build).given = std::move(all);
  for (const std::uint32_t i : lit) {
    const bool gives = std::ranges::find(views, i) != views.end();  // then what it leaves out is no other's
    const auto bytes = gives ? eval::view_scene(build.view(), i, diagnostics) : eval::whole_view_scene(build.view(), i, diagnostics);
    if (!bytes) return false;
    PackageBuild own = build.beside(std::unique_ptr<schema::ScenePackageT>(schema::GetScenePackage(bytes->data())->UnPack()));
    baked(own).sent_light = nullptr, baked(own).jumps.clear();
    if (!frames_and_light(own, diagnostics, options)) return false;
    auto sent = std::move(baked(own).sent_light);
    if (sent) {
      const auto b = own.resource(sent->numbers->index());
      *sent->numbers = schema::ResourceRef(build.add_resource({b.begin(), b.end()}));
    }
    auto& given = baked(build).given;
    auto of = std::ranges::find_if(given, [&](const auto& g) { return g->view == i; });
    if (of == given.end()) of = given.insert(of, std::make_unique<schema::GivenBakesT>()), (*of)->view = i;
    (*of)->sent_light = std::move(sent), (*of)->jumps = std::move(baked(own).jumps);
  }
  if (views.empty()) return true;
  const auto so_far = build.closed_so_far(diagnostics);
  if (!so_far) return false;
  const auto opened = eval::OpenedPackage::open(so_far->file, diagnostics, eval::OpenedPackage::Bytes::Known);
  if (!opened) return false;
  const std::function<bool(const std::shared_ptr<const eval::OpenedPackage>&, std::uint32_t, Diagnostics&)> works =
      [&](const auto& package, std::uint32_t i, Diagnostics& said) {  // that view, and those that it shows
        const auto scene = eval::OpenedPackage::view(package, i, said);
        return scene && scene->evaluator(said) && std::ranges::all_of(scene->views(), [&](std::uint32_t v) { return works(scene, v, said); });
      };
  for (const std::uint32_t i : views) {
    Diagnostics said;
    if (works(opened, i, said)) continue;
    std::string why;
    for (const Diagnostic& d : said.items()) why += (why.empty() ? "" : "; ") + d.message;
    diagnostics.add(code("VIEW_UNSUPPORTED"), name(i) + "with the values that its view gives, the scene can't be worked out: " + why);
    return false;
  }
  return true;
}

}  // namespace

bool moving_stage(PackageBuild& build, Diagnostics& diagnostics, unsigned threads, eval::StepCallout* step_callout, eval::ExternalOutcome* step_outcome) {
  // In the order build.h states: each bake evaluates the package with the earlier ones written.
  // A camera's Upright, and what a field follows, is made as soon as all that it goes by is there: in resolve_stage, before the layout, or here.
  if (!gone_over(build, diagnostics, false)) return false;
  if (!spring_bakes(build, diagnostics, threads)) return false;
  if (!gone_over(build, diagnostics, false)) return false;
  // The captured outlines as early as what they are made from is there, so that a step may read the box of an object
  // during and after its change of shape.
  if (!outline_bakes(build, false, diagnostics)) return false;
  // The step clips after the springs, which read no stepped value (check_springs_before_steps,
  // and a spring never starts from a step clip's end: eval::resolve_tracks).
  if (!step_bakes(build, diagnostics, threads, step_callout, step_outcome)) return false;
  if (!gone_over(build, diagnostics, false)) return false;
  // The trails from the step clips' rows (C3 V7); then the outlines that take a stepped value or a trail's points.
  if (!trail_bakes(build, diagnostics)) return false;
  if (!outline_bakes(build, true, diagnostics)) return false;
  if (!gone_over(build, diagnostics, false, /*last=*/true)) return false;
  if (!names_bakes(build, diagnostics, threads)) return false;
  if (!color_ranges(build, diagnostics)) return false;
  if (!sound_gains(build, diagnostics)) return false;
  if (!lamps(build, diagnostics)) return false;

  // A glyph's constant choice that reads a world or a box, which validation could not evaluate
  // (C3 AD9): on the package laid out and typeset, with the bakes written.
  if (!build.deferred_choices.empty()) {
    const auto so_far = build.standing(diagnostics);
    if (!so_far) return false;
    std::vector<std::uint32_t> unchecked;  // not yet bound by the typeset stage: still owed
    if (!eval::check_deferred_choices(so_far->container, build.deferred_choices, diagnostics, &unchecked)) return false;
    build.deferred_choices = std::move(unchecked);  // finish() refuses a build that leaves one unchecked
  }
  return true;
}

bool follow_runs(PackageBuild& build, Diagnostics& diagnostics) { return followed(build, diagnostics, false, false, /*by_runs=*/true); }

bool light_stage(PackageBuild& build, Diagnostics& diagnostics, const LightOptions& options) {
  glows(build, diagnostics);
  return frames_and_light(build, diagnostics, options) && given_bakes(build, diagnostics, options);
}

bool bake_stage(PackageBuild& build, Diagnostics& diagnostics, unsigned threads, eval::StepCallout* step_callout, eval::ExternalOutcome* step_outcome, const Blobs* blobs) {
  return moving_stage(build, diagnostics, threads, step_callout, step_outcome) && light_stage(build, diagnostics, {.threads = threads, .blobs = blobs});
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
  if (!bake_stage(*build, diagnostics, options.threads, options.step_callout, options.step_outcome, options.blobs))
    return std::nullopt;
  if (!entity_stage(*build, diagnostics)) return std::nullopt;
  return build->finish(diagnostics);
}

}  // namespace palladion::ir
