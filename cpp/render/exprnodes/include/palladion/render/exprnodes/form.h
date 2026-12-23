// The form `expr.streams.v1` in a registry: what its bytes mean is layout.h's. Header-only on pld_graph, so that a
// consumer (engine.view3d's port) names the form without linking the producer.
#pragma once
#include <stdexcept>
#include <string>

#include "palladion/graph/registry.h"

namespace palladion::render::exprnodes {

inline constexpr char kForm[] = "expr.streams.v1";

/// Registers expr.streams.v1 when the registry has none; refuses, by a throw, another form under that id.
inline void ensure_streams_form(graph::Registry& r) {
  graph::Component c;
  c.name = "streams";
  c.kind = gpu::SlotKind::Bytes;
  c.record_bytes = 4;
  const graph::Form f{kForm, {c}, ""};
  if (const graph::Form* have = r.form(kForm)) {
    if (!(*have == f)) throw std::logic_error("exprnodes: the registry's expr.streams.v1 is another form");
    return;
  }
  std::string error;
  if (!r.add_form(f, &error)) throw std::logic_error("exprnodes: " + error);
}

}  // namespace palladion::render::exprnodes
