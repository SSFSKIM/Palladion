#include "palladion/daemon/core/font_files.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <span>
#include <vector>

#include "palladion/curve/shape_key.h"
#include "palladion/ir/container.h"
#include "palladion_typeset.h"

namespace palladion::daemon {
namespace {

constexpr std::string_view kFile = "sha256:";

std::optional<std::array<std::uint8_t, 32>> digest(std::string_view hex) {
  std::array<std::uint8_t, 32> out;
  for (std::size_t i = 0; i < 64; ++i) {
    const char c = i < hex.size() ? hex[i] : '\0';
    const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    if (v < 0) return std::nullopt;
    out[i / 2] = std::uint8_t(i % 2 ? out[i / 2] | v : v << 4);
  }
  return out;
}

// The quoted name that stands before the digest at `at`.
std::string name_before(std::string_view font, std::size_t at) {
  const std::size_t end = font.rfind('"', at);
  if (end == std::string_view::npos || end == 0) return "a font";
  const std::size_t start = font.rfind('"', end - 1);
  return start == std::string_view::npos ? "a font" : std::string(font.substr(start + 1, end - start - 1));
}

}  // namespace

bool names_font_files(std::string_view font) { return font.find(kFile) != std::string_view::npos; }

bool give_font_files(std::string_view font, const std::filesystem::path& blobs, FontFault& fault) {
  for (std::size_t at = font.find(kFile); at != std::string_view::npos; at = font.find(kFile, at + 1)) {
    const std::string_view hex = font.substr(at + kFile.size(), 64);
    const auto id = digest(hex);
    if (!id || pld_typeset_has_font(id->data())) continue;  // what is no digest is the library's to refuse
    const std::string what = name_before(font, at) + " (sha256:" + std::string(hex) + ")";
    const auto refuse = [&](FontFault::Kind kind, const std::string& why) {
      fault = {kind, "the font " + what + why};
      return false;
    };
    if (blobs.empty()) return refuse(FontFault::Kind::Missing, " is wanted, and the job was given no blob store (Roots.blobs)");
    const std::filesystem::path path = blobs / "sha256" / std::string(hex.substr(0, 2)) / std::string(hex);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec))
      return refuse(FontFault::Kind::Missing, " is not in the blob store at " + blobs.string());
    std::string error;
    const std::optional<std::vector<std::uint8_t>> bytes = ir::read_file(path, error);
    if (!bytes) return refuse(FontFault::Kind::Unreadable, " could not be read from the blob store: " + error);
    if (curve::sha256(*bytes) != *id)
      return refuse(FontFault::Kind::Mismatch, " has other bytes in the blob store at " + blobs.string() + " than its digest says");
    PldTsStr why{};
    if (pld_typeset_add_font(id->data(), bytes->data(), bytes->size(), &why) != PLD_TS_OK)
      return refuse(FontFault::Kind::Unreadable, " cannot be used: " + std::string(why.ptr ? why.ptr : "", why.len));
  }
  return true;
}

}  // namespace palladion::daemon
