#include "palladion/ir/node_id.h"

#include <cstring>
#include <map>
#include <string>
#include <tuple>
#include <unordered_map>

#include <blake3.h>

namespace palladion::ir {

namespace {

constexpr std::string_view kDomain{"palladion.node-id.v1", sizeof("palladion.node-id.v1")};

std::uint64_t finish(blake3_hasher& h) {
  std::uint8_t out[8];
  blake3_hasher_finalize(&h, out, sizeof out);
  std::uint64_t id;
  std::memcpy(&id, out, 8);  // little-endian hosts (hash.cpp asserts it)
  return id;
}

void begin(blake3_hasher& h, std::uint64_t parent_id, char tag, std::string_view text) {
  blake3_hasher_init(&h);
  blake3_hasher_update(&h, kDomain.data(), kDomain.size());
  blake3_hasher_update(&h, &parent_id, 8);
  blake3_hasher_update(&h, &tag, 1);
  const std::uint32_t n = static_cast<std::uint32_t>(text.size());
  blake3_hasher_update(&h, &n, 4);
  blake3_hasher_update(&h, text.data(), text.size());
}

std::string describe(const schema::NodeT& n, std::size_t index) {
  std::string s = "node " + std::to_string(index);
  if (!n.key.empty()) s += " (key \"" + n.key + "\")";
  else s += " (" + (n.type_name.empty() ? std::string("unnamed type") : n.type_name) + ")";
  if (n.provenance && !n.provenance->file.empty())
    s += " at " + n.provenance->file + ":" + std::to_string(n.provenance->line);
  return s;
}

void locate(Diagnostic& d, const schema::NodeT& n) {
  d.node_id = n.id;
  if (n.provenance) {
    d.file = n.provenance->file;
    d.line = n.provenance->line;
  }
}

}  // namespace

std::uint64_t keyed_node_id(std::uint64_t parent_id, std::string_view key) {
  blake3_hasher h;
  begin(h, parent_id, 'k', key);
  return finish(h);
}

std::uint64_t unkeyed_node_id(std::uint64_t parent_id, std::string_view type_name, std::uint32_t ordinal) {
  blake3_hasher h;
  begin(h, parent_id, 't', type_name);
  blake3_hasher_update(&h, &ordinal, 4);
  return finish(h);
}

bool assign_node_ids(schema::CompositionT& composition, Diagnostics& diagnostics) {
  auto& nodes = composition.nodes;
  bool ok = true;
  // Per parent: keys seen, and the count of unkeyed siblings per type name so far.
  std::map<std::pair<std::int32_t, std::string>, std::size_t> keys;
  std::map<std::pair<std::int32_t, std::string>, std::uint32_t> ordinals;
  std::unordered_map<std::uint64_t, std::size_t> ids;
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    schema::NodeT& n = *nodes[i];
    const std::uint64_t parent_id = n.parent < 0 ? kRootParentId : nodes[std::size_t(n.parent)]->id;
    if (!n.key.empty()) {  // the build refused a present empty key before this runs
      auto [it, fresh] = keys.try_emplace({n.parent, n.key}, i);
      n.id = keyed_node_id(parent_id, n.key);
      if (!fresh) {
        Diagnostic& d = diagnostics.add(code("DUPLICATE_NODE_KEY"),
                                        describe(n, i) + " repeats the key of its sibling " +
                                            describe(*nodes[it->second], it->second));
        locate(d, n);
        ok = false;
        continue;  // its id is its sibling's: one diagnostic, not two
      }
    } else {
      const std::uint32_t ordinal = ordinals[{n.parent, n.type_name}]++;
      n.id = unkeyed_node_id(parent_id, n.type_name, ordinal);
    }
    if (n.id == 0) {
      Diagnostic& d = diagnostics.add(code("NODE_ID_COLLISION"), describe(n, i) + " hashes to the reserved id 0");
      locate(d, n);
      ok = false;
      continue;
    }
    auto [it, fresh] = ids.try_emplace(n.id, i);
    if (!fresh) {
      Diagnostic& d = diagnostics.add(code("NODE_ID_COLLISION"),
                                      describe(n, i) + " has the id of " + describe(*nodes[it->second], it->second));
      locate(d, n);
      ok = false;
    }
  }
  return ok;
}

}  // namespace palladion::ir
