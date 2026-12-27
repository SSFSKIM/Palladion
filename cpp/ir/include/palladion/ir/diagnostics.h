// Diagnostics (C1 FD5): a stable code from the registry, a severity, a NodeId,
// file:line, a message that names the fix, and where it applies a measured value
// against its threshold and a time range.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/ir/diagnostic_code.h"
#include "palladion/ir/diagnostic_table.h"  // generated

namespace palladion::ir {

/// Every registered code, sorted by code.
std::span<const DiagnosticCode> diagnostic_codes();
/// The registered code, or null.
const DiagnosticCode* find_diagnostic_code(std::string_view code);

/// A registered code, checked at compile time: `code("PACKAGE_INVALID")`.
consteval const DiagnosticCode& code(std::string_view name) {
  for (const DiagnosticCode& c : generated::kDiagnosticCodes)
    if (c.code == name) return c;
  throw "unregistered diagnostic code";  // not a constant expression: a compile error
}

struct Diagnostic {
  const DiagnosticCode* code = nullptr;
  std::string message;
  std::uint64_t node_id = 0;
  std::string file;
  std::uint32_t line = 0;
  std::optional<double> measured, threshold;
  std::optional<std::int64_t> time_start, time_end;  // Flicks

  Severity severity() const { return code->severity; }
  /// One JSON object: {"code", "severity", "message", "fix", "node_id", "file", "line", ...}.
  std::string to_json() const;
};

class Diagnostics {
 public:
  Diagnostic& add(const DiagnosticCode& c, std::string message);
  void add(const Diagnostics& others) { items_.insert(items_.end(), others.items_.begin(), others.items_.end()); }
  bool has_errors() const;
  const std::vector<Diagnostic>& items() const { return items_; }
  bool contains(std::string_view code) const;

 private:
  std::vector<Diagnostic> items_;
};

}  // namespace palladion::ir
