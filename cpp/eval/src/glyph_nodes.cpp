#include "palladion/eval/glyph_nodes.h"

#include <algorithm>
#include <map>

#include "palladion/eval/resources.h"

namespace palladion::eval {

namespace S = schema;

namespace {

std::string key_text(const GlyphKey& k) {
  const std::string range = k.start == kNoRange ? std::string("unknown range")
                                                : "bytes [" + std::to_string(k.start) + ", " + std::to_string(k.end) + ")";
  return range + ", ordinal " + std::to_string(k.ordinal);
}

bool invalid(ir::Diagnostics& d, std::string message, std::uint64_t node_id = 0) {
  d.add(ir::code("PACKAGE_INVALID"), std::move(message)).node_id = node_id;
  return false;
}

bool has_items(const S::TypesetResult* r) { return r && r->items() && r->items()->size() > 0; }

}  // namespace

TypesetIndex::TypesetIndex(const S::ScenePackage& package) {
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  by_node_.assign(nodes ? nodes->size() : 0, nullptr);
  if (package.baked() && package.baked()->typeset())
    for (const S::TypesetResult* r : *package.baked()->typeset())
      if (r->node() < by_node_.size()) by_node_[r->node()] = r;  // the last (a duplicate with items is refused)
}

const S::TypesetResult* TypesetIndex::of(std::uint32_t node) const {
  return node < by_node_.size() ? by_node_[node] : nullptr;
}

std::vector<GlyphKey> item_keys(std::span<const std::array<std::uint32_t, 2>> ranges) {
  std::map<std::array<std::uint32_t, 2>, std::uint32_t> seen;
  std::vector<GlyphKey> out;
  out.reserve(ranges.size());
  for (const auto& r : ranges) out.push_back({r[0], r[1], seen[r]++});
  return out;
}

std::optional<std::vector<std::uint32_t>> bind_glyphs(std::span<const GlyphKey> declared,
                                                      std::span<const GlyphKey> items, GlyphBinding binding,
                                                      const std::string& typeset_name, ir::Diagnostics& d) {
  std::map<GlyphKey, std::uint32_t> by_key;
  for (std::uint32_t i = 0; i < items.size(); ++i) by_key.emplace(items[i], i);
  std::vector<std::uint32_t> out(declared.size(), kNoItem);
  std::vector<bool> taken(items.size(), false);
  const auto& code = binding == GlyphBinding::Rewrapped ? ir::code("GLYPH_REFLOW") : ir::code("GLYPH_STRUCTURE_STALE");
  const std::string why = binding == GlyphBinding::Rewrapped
                              ? ": the text re-wrapped at its solved width typesets items whose keys differ from "
                                "the declared glyphs ("
                              : ": its declared glyphs do not match the items the build typesets (";
  for (std::uint32_t k = 0; k < declared.size(); ++k) {
    auto it = by_key.find(declared[k]);
    if (it == by_key.end() || taken[it->second]) {
      d.add(code, typeset_name + why + "glyph " + std::to_string(k) + " declares " + key_text(declared[k]) +
                      ", which no item has)");
      return std::nullopt;
    }
    out[k] = it->second;
    taken[it->second] = true;
  }
  for (std::uint32_t i = 0; i < items.size(); ++i)
    if (!taken[i]) {
      d.add(code, typeset_name + why + "item " + std::to_string(i) + " at " + key_text(items[i]) +
                      " has no declared glyph)");
      return std::nullopt;
    }
  return out;
}

bool check_glyph_nodes(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  const std::uint32_t node_count = nodes ? nodes->size() : 0;
  bool ok = true;
  // One typeset result per node, where any holds items: which result a glyph binds to and which
  // the whole form draws are then the same.
  const TypesetIndex typeset(pkg);
  if (pkg.baked() && pkg.baked()->typeset()) {
    std::map<std::uint32_t, std::uint32_t> results;
    for (const S::TypesetResult* r : *pkg.baked()->typeset()) ++results[r->node()];
    for (const S::TypesetResult* r : *pkg.baked()->typeset())
      if (has_items(r) && results[r->node()] > 1) {
        ok = invalid(d, "node " + std::to_string(r->node()) + ": it has more than one typeset result") && ok;
        results[r->node()] = 1;  // reported once
      }
  }
  // Each result's items carry their keys: ordinals count the items of a range in typesetter order.
  std::map<std::uint32_t, std::vector<GlyphKey>> keys;  // typeset node -> its items' keys
  if (pkg.baked() && pkg.baked()->typeset())
    for (const S::TypesetResult* r : *pkg.baked()->typeset()) {
      if (!has_items(r) || keys.count(r->node())) continue;
      std::vector<std::array<std::uint32_t, 2>> ranges;
      for (const S::TypesetItem* it : *r->items()) ranges.push_back({it->source_start(), it->source_end()});
      auto& k = keys[r->node()] = item_keys(ranges);
      for (std::uint32_t i = 0; i < k.size(); ++i)
        if (r->items()->Get(i)->ordinal() != k[i].ordinal) {
          ok = invalid(d, "node " + std::to_string(r->node()) + ": its typeset item " + std::to_string(i) +
                              " has ordinal " + std::to_string(r->items()->Get(i)->ordinal()) + ", not " +
                              std::to_string(k[i].ordinal)) && ok;
          break;
        }
    }
  std::map<std::uint32_t, std::vector<bool>> named;  // typeset node -> its items named so far
  for (std::uint32_t i = 0; i < node_count; ++i) {
    const S::Node& n = *nodes->Get(i);
    const S::Glyph* g = n.kind_as_Glyph();
    if (!g) continue;
    const std::string name = "node " + std::to_string(i);
    const std::int32_t parent = n.parent();
    const S::Node* pn = parent >= 0 && std::uint32_t(parent) < node_count ? nodes->Get(std::uint32_t(parent)) : nullptr;
    const flatbuffers::String* source = !pn                  ? nullptr
                                        : pn->kind_as_Text() ? pn->kind_as_Text()->source()
                                        : pn->kind_as_Equation() ? pn->kind_as_Equation()->source()
                                                                 : nullptr;
    if (!pn || (!pn->kind_as_Text() && !pn->kind_as_Equation())) {
      ok = invalid(d, name + ": a Glyph's parent is a Text or an Equation", n.id()) && ok;
      continue;
    }
    const S::TypesetResult* r = typeset.of(std::uint32_t(parent));
    if (!has_items(r)) continue;  // not typeset yet: binding reports a stale declaration, and the
                                  // build's entity stage refuses a Glyph left unbound
    // A bound key's range is unknown (both ends the sentinel) or bytes of the parent's source.
    const std::uint32_t length = source ? source->size() : 0;
    const bool unknown = g->source_start() == kNoRange && g->source_end() == kNoRange;
    if (!unknown && !(g->source_start() <= g->source_end() && g->source_end() <= length)) {
      ok = invalid(d, name + ": its source range is neither unknown nor bytes of its parent's source", n.id()) && ok;
      continue;
    }
    auto& used = named.try_emplace(std::uint32_t(parent), r->items()->size(), false).first->second;
    if (g->item() >= r->items()->size() || used[g->item()]) {
      ok = invalid(d, name + ": its item " + std::to_string(g->item()) + " is out of range or named twice", n.id()) && ok;
      continue;
    }
    used[g->item()] = true;
    // The item it names is the item of its key.
    const S::TypesetItem& it = *r->items()->Get(g->item());
    if (it.source_start() != g->source_start() || it.source_end() != g->source_end() || it.ordinal() != g->ordinal())
      ok = invalid(d, name + ": its item " + std::to_string(g->item()) + " is not the item of its declared key", n.id()) &&
           ok;
  }
  for (const auto& [parent, used] : named)
    if (std::find(used.begin(), used.end(), false) != used.end())
      ok = invalid(d, "node " + std::to_string(parent) + ": an item of its typeset result has no Glyph node",
                   parent < node_count ? nodes->Get(parent)->id() : 0) && ok;
  for (const auto& [node, k] : keys)
    if (!named.count(node))
      ok = invalid(d, "node " + std::to_string(node) + ": its typeset result holds items but it declares no Glyph") && ok;
  return ok;
}

bool prepare_glyph(const ir::Container& package, const TypesetIndex& typeset, std::uint32_t node, GlyphPrep& out,
                   const std::string& node_name, ir::Diagnostics& d) {
  const S::ScenePackage& pkg = *package.package();
  const S::Node& n = *pkg.composition()->nodes()->Get(node);
  const S::TypesetResult* r = n.parent() >= 0 ? typeset.of(std::uint32_t(n.parent())) : nullptr;
  const std::uint32_t item = n.kind_as_Glyph()->item();
  if (!r || !r->items() || item >= r->items()->size())
    return invalid(d, node_name + ": no typeset item; the package was built without typesetting its parent by items",
                   n.id());
  const S::TypesetItem& it = *r->items()->Get(item);
  const auto* t = it.transform();
  out.outline = it.outline().index();
  if (out.outline >= package.resources.size())
    return invalid(d, node_name + ": its item's outline is not a resource of the package", n.id());
  if (auto why = path_data_problem(package.resource(out.outline)); !why.empty())
    return invalid(d, node_name + ": its item's outline " + why, n.id());
  out.linear = {t->Get(0), t->Get(1), t->Get(2), t->Get(3)};
  out.origin = {t->Get(4), t->Get(5)};
  return true;
}

bool declares_glyphs(const TypesetIndex& typeset, std::uint32_t node) { return has_items(typeset.of(node)); }

}  // namespace palladion::eval
