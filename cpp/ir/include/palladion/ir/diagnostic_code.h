// One entry of the diagnostics registry (C1 FD5, contract Y2). The table itself is
// generated from cpp/ir/diagnostics/*.toml into diagnostic_table.h.
#pragma once
#include <cstdint>
#include <string_view>

namespace palladion::ir {

enum class Severity : std::uint8_t { Error, Warning, Info };

struct DiagnosticCode {
  std::string_view code;
  Severity severity;
  std::string_view summary;
  std::string_view fix;
  std::string_view source;  // the registry file that defines it, e.g. "k1.toml"
};

}  // namespace palladion::ir
