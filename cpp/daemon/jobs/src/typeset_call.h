// The build's one door into the typesetting library (Y6), shared by the typeset and layout
// stages so that every call is counted (typeset_calls(), FD3's closure).
#pragma once
#include <cstdint>

#include "palladion/ir/diagnostics.h"
#include "palladion_typeset.h"

namespace palladion::daemon::jobs::detail {

/// pld_typeset, counted.
std::int32_t typeset(const PldTsRequest* requests, std::size_t count, PldTsResults** out);

/// Owns one call's result arena.
struct Arena {
  PldTsResults* r = nullptr;
  Arena() = default;
  Arena(const Arena&) = delete;
  Arena& operator=(const Arena&) = delete;
  ~Arena() { pld_typeset_free(r); }
};

/// The registered code for a library status, and the status's name.
const ir::DiagnosticCode& code_of(std::int32_t status);
const char* status_name(std::int32_t status);

}  // namespace palladion::daemon::jobs::detail
