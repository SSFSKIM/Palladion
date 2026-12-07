#include "palladion/ir/diagnostics.h"

#include <algorithm>
#include <cinttypes>
#include <cstdio>

namespace palladion::ir {

std::span<const DiagnosticCode> diagnostic_codes() { return generated::kDiagnosticCodes; }

const DiagnosticCode* find_diagnostic_code(std::string_view name) {
  auto codes = diagnostic_codes();
  auto it = std::lower_bound(codes.begin(), codes.end(), name,
                             [](const DiagnosticCode& c, std::string_view n) { return c.code < n; });
  return it != codes.end() && it->code == name ? &*it : nullptr;
}

namespace {
void json_string(std::string& out, std::string_view s) {
  out += '"';
  for (char ch : s) {
    const unsigned char c = static_cast<unsigned char>(ch);
    if (c == '"' || c == '\\') {
      out += '\\';
      out += ch;
    } else if (c < 0x20) {
      char buf[8];
      std::snprintf(buf, sizeof buf, "\\u%04x", c);
      out += buf;
    } else {
      out += ch;
    }
  }
  out += '"';
}
}  // namespace

std::string Diagnostic::to_json() const {
  static constexpr std::string_view kSeverity[] = {"error", "warning", "info"};
  std::string out = "{\"code\":";
  json_string(out, code->code);
  out += ",\"severity\":";
  json_string(out, kSeverity[int(code->severity)]);
  out += ",\"message\":";
  json_string(out, message);
  out += ",\"fix\":";
  json_string(out, code->fix);
  char buf[64];
  std::snprintf(buf, sizeof buf, ",\"node_id\":\"%016" PRIx64 "\"", node_id);
  out += buf;
  if (!file.empty()) {
    out += ",\"file\":";
    json_string(out, file);
    std::snprintf(buf, sizeof buf, ",\"line\":%" PRIu32, line);
    out += buf;
  }
  if (measured) {
    std::snprintf(buf, sizeof buf, ",\"measured\":%.17g", *measured);
    out += buf;
  }
  if (threshold) {
    std::snprintf(buf, sizeof buf, ",\"threshold\":%.17g", *threshold);
    out += buf;
  }
  if (time_start && time_end) {
    std::snprintf(buf, sizeof buf, ",\"time\":[%" PRId64 ",%" PRId64 "]", *time_start, *time_end);
    out += buf;
  }
  out += '}';
  return out;
}

Diagnostic& Diagnostics::add(const DiagnosticCode& c, std::string message) {
  Diagnostic& d = items_.emplace_back();
  d.code = &c;
  d.message = std::move(message);
  return d;
}

bool Diagnostics::has_errors() const {
  return std::any_of(items_.begin(), items_.end(), [](const Diagnostic& d) { return d.severity() == Severity::Error; });
}

bool Diagnostics::contains(std::string_view name) const {
  return std::any_of(items_.begin(), items_.end(), [&](const Diagnostic& d) { return d.code->code == name; });
}

}  // namespace palladion::ir
