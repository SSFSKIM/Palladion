#include "args.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>

namespace palladion::daemon::cli::args {

std::optional<std::int64_t> whole(std::string_view text) {
  if (text.empty() || text.size() > 19) return std::nullopt;  // 2^63 - 1 has 19 digits
  std::uint64_t v = 0;
  for (char c : text) {
    if (c < '0' || c > '9') return std::nullopt;
    v = v * 10 + std::uint64_t(c - '0');
  }
  if (v > std::uint64_t(std::numeric_limits<std::int64_t>::max())) return std::nullopt;
  return std::int64_t(v);
}

std::optional<std::vector<std::int64_t>> frame_list(std::string_view text, std::string& error, std::int64_t limit) {
  std::vector<std::int64_t> out;
  for (std::size_t start = 0;;) {
    const std::size_t comma = std::min(text.find(',', start), text.size());
    const std::string_view part = text.substr(start, comma - start);
    const std::size_t dash = part.find('-');
    const std::optional<std::int64_t> a = whole(part.substr(0, dash));
    const std::optional<std::int64_t> b = dash == std::string_view::npos ? a : whole(part.substr(dash + 1));
    if (!a || !b) {
      error = "--frames takes frames and ranges such as 0,5,10-20, got " + std::string(text);
      return std::nullopt;
    }
    // Both are non-negative, so b - a cannot overflow; the count is checked before anything is added.
    if (*b < *a || *b - *a >= limit - std::int64_t(out.size())) {
      error = "a frame range runs backwards or makes the list longer than " + std::to_string(limit) +
              " frames: " + std::string(part);
      return std::nullopt;
    }
    for (std::int64_t k = 0; k <= *b - *a; ++k) out.push_back(*a + k);
    if (comma == text.size()) break;
    start = comma + 1;
  }
  return out;
}

std::optional<std::pair<std::uint32_t, std::uint32_t>> point(std::string_view text) {
  const std::size_t c = text.find(',');
  if (c == std::string_view::npos) return std::nullopt;
  const std::optional<std::int64_t> x = whole(text.substr(0, c)), y = whole(text.substr(c + 1));
  constexpr std::int64_t kMax = std::numeric_limits<std::uint32_t>::max();
  if (!x || !y || *x > kMax || *y > kMax) return std::nullopt;
  return std::make_pair(std::uint32_t(*x), std::uint32_t(*y));
}

std::optional<double> seconds(std::string_view text) {
  // Decimal only (strtod would also take leading space, a sign, hex, "inf" and "nan").
  const std::string s(text);
  if (s.empty() || !(std::isdigit(static_cast<unsigned char>(s[0])) || s[0] == '.') ||
      s.find_first_not_of("0123456789.eE+-") != std::string::npos)
    return std::nullopt;
  char* end = nullptr;
  const double v = std::strtod(s.c_str(), &end);
  if (end != s.c_str() + s.size() || !std::isfinite(v) || v < 0) return std::nullopt;
  return v;
}

std::optional<std::int64_t> integer(std::string_view text) {
  if (text.empty() || text[0] != '-') return whole(text);
  text.remove_prefix(1);
  if (text == "9223372036854775808") return std::numeric_limits<std::int64_t>::min();
  const std::optional<std::int64_t> v = whole(text);
  return v ? std::optional<std::int64_t>(-*v) : std::nullopt;
}

std::optional<FrameDescriptor> descriptor(const json::Value& v) {
  using T = json::Value::Type;
  if (v.type != T::Object) return std::nullopt;
  const json::Value* ver = v.get("v");
  if (!ver || ver->type != T::Number || ver->text != "1") return std::nullopt;
  // An integer as JSON writes one: no leading zero, which the reply would echo as invalid JSON.
  auto integer_of = [](const json::Value* x) -> std::optional<std::int64_t> {
    if (!x || x->type != T::Number) return std::nullopt;
    const std::string_view s = x->text[0] == '-' ? std::string_view(x->text).substr(1) : std::string_view(x->text);
    if (s.size() > 1 && s[0] == '0') return std::nullopt;
    return integer(x->text);
  };
  FrameDescriptor d;
  if (const json::Value* fr = v.get("frame")) {
    if (v.fields.size() != 2 || !(d.frame = integer_of(fr))) return std::nullopt;
    return d;
  }
  const json::Value* anchor = v.get("anchor");
  const json::Value* edge = v.get("edge");
  const json::Value* offset = v.get("offset");
  if (!anchor || anchor->type != T::String || !edge || edge->type != T::String ||
      (edge->text != "start" && edge->text != "end") || v.fields.size() != (offset ? 4u : 3u))
    return std::nullopt;
  d.anchor = anchor->text;
  d.end = edge->text == "end";
  if (offset) {
    const std::optional<std::int64_t> k = integer_of(offset);
    if (!k) return std::nullopt;
    d.offset = *k;
  }
  return d;
}

std::optional<std::string> package_hash(const std::filesystem::path& file, std::string& error) {
  // The container header (palladion/ir/container.h): "PLDN", version, flags (bit 0 built), and
  // at byte 48 the 32-byte package hash.
  unsigned char h[80];
  std::ifstream in(file, std::ios::binary);
  if (!in || !in.read(reinterpret_cast<char*>(h), sizeof h)) {
    error = "cannot read a package header from " + file.string();
    return std::nullopt;
  }
  if (std::memcmp(h, "PLDN", 4) != 0 || (h[8] & 1) == 0) {
    error = file.string() + " is not a built package";
    return std::nullopt;
  }
  static constexpr char kHex[] = "0123456789abcdef";
  std::string hex;
  for (int i = 48; i < 80; ++i) hex += kHex[h[i] >> 4], hex += kHex[h[i] & 15];
  return hex;
}

}  // namespace palladion::daemon::cli::args
