// The form `rows.v1` (rows.h, layout.h). Header-only on pld_graph, so that who reads it names it without linking its producer.
#pragma once
#include <stdexcept>
#include <string>

#include "palladion/graph/registry.h"

namespace palladion::render::rows {

inline constexpr char kForm[] = "rows.v1";
inline constexpr char kWordsLayout[] = "rows.words";  // a resident column as floats, or the word lists (rows.h)

/// Registers the form where the registry has none.
inline void ensure_form(graph::Registry& r) {
  if (r.form(kForm)) return;
  graph::Component words;
  words.name = "words";
  words.kind = gpu::SlotKind::Bytes;
  words.record_bytes = 4;
  std::string error;
  if (!r.add_form({kForm, {words}, ""}, &error)) throw std::logic_error("rows: " + error);
}

}  // namespace palladion::render::rows
