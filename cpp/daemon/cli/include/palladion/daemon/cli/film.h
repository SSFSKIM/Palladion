// The film file, `palladion.film/1` (C1's interface ledger): shots, each a built package of its own, one after another.
// Its one reader; the page is docs/doperpowers/specs/2026-12-22-film-of-shots-design.md.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace palladion::daemon::cli {

struct Film {
  // Frames are of the film's rate, for the shots' own scenes too.
  struct Shot {
    std::string name;               // unique in the film
    std::filesystem::path package;  // absolute
    std::string package_hash;       // decides which package it is; two shots may name one
    std::int64_t first = 0, end = 0;  // of its scene: its picture shows [first, end)
    std::int64_t at = 0;              // the film's frame that shows `first`
    std::int64_t frames() const { return end - first; }
    std::int64_t clock() const { return at - first; }  // the film's frame where the scene's own time is 0; may be negative
  };
  struct Music {
    std::string name, blob;          // sha256, in hex
    std::int64_t start = 0, end = 0;  // the film's frames
    std::int64_t offset_num = 0, offset_den = 1;  // seconds into the music at `start`
    double gain_db = 0;
    std::int64_t fade_in = 0, fade_out = 0;  // frames
  };
  std::uint32_t rate_num = 0, rate_den = 1;
  std::vector<Shot> shots;
  std::vector<Music> music;
  std::int64_t frames() const { return shots.empty() ? 0 : shots.back().at + shots.back().frames(); }
};

/// Whether `file`'s text opens as JSON does, which no package's bytes do.
bool looks_like_film(std::string_view file);

/// The film in `text`, whose packages lie relative to `directory`. Nothing, with the reason, for a format or a field
/// this reader does not know, and for a film no engine could show. What the packages hold is the caller's to compare.
std::optional<Film> parse_film(std::string_view text, const std::filesystem::path& directory, std::string& error);

}  // namespace palladion::daemon::cli
