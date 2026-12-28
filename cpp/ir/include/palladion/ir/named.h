#pragma once
// How a message names a node: as its script does. One rule for every message.

#include <cstdint>
#include <string>

#include "palladion/ir/schema.h"

namespace palladion::ir {

/// What a node is called: its type name, its key, and the label its script gave it, `Joint "left elbow"`.
inline std::string called(const schema::Node& n) {
  std::string s = n.type_name() ? n.type_name()->str() : "node";
  if (n.key()) s += "[" + n.key()->str() + "]";
  if (n.label() && n.label()->size()) s += " \"" + n.label()->str() + "\"";
  return s;
}

/// That and its index, "Circle[a] (node 3)".
inline std::string named(const schema::Node& n, std::uint32_t i) { return called(n) + " (node " + std::to_string(i) + ")"; }

/// That and the line that made it, "Circle[a] (node 3, scene.py:12)", for a message about several nodes.
inline std::string named_with_line(const schema::Node& n, std::uint32_t i) {
  std::string s = called(n) + " (node " + std::to_string(i);
  if (const schema::Provenance* p = n.provenance(); p && p->file()) s += ", " + p->file()->str() + ":" + std::to_string(p->line());
  return s + ")";
}

}  // namespace palladion::ir
