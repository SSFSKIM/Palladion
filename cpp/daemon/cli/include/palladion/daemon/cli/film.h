// The film file, `palladion.film/2` (C1's interface ledger): shots, each a built package of its own, one after another,
// with a cut between two or a passage from the one to the other.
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
    std::int64_t first = 0, end = 0;  // of its scene: its picture shows [first, end), its part of a passage included
    std::int64_t at = 0;              // the film's frame that shows `first`
    std::int64_t in = 0, out = 0;     // of those frames, how many at either end stand in a passage
    std::int64_t frames() const { return end - first; }
    std::int64_t clock() const { return at - first; }  // the film's frame where the scene's own time is 0; may be negative
  };
  // From one shot to the next, in place of a cut. A dissolve has the last frames of the one and the first of the other at
  // the same time. A fade through a colour lies over the end of the one and then over the start of the other; at the film's
  // start and end it has one of the two.
  struct Passage {
    std::int64_t after = -1;  // the shot before it, by its place in `shots`; -1 at the film's start
    bool dissolve = false;
    std::uint32_t color = 0;  // 0xRRGGBB, of a fade
    std::int64_t before = 0, behind = 0;  // its frames of the shot before it, and of the one after it
    std::int64_t at = 0;                  // the film's frame that shows its first
    std::int64_t frames() const { return dissolve ? before : before + behind; }
  };
  // One frame of a passage: `weight` / `of` of the second picture over the rest of the first, in lowest terms.
  struct Mixed {
    std::size_t shot = 0;
    std::int64_t frame = 0;  // of its scene
    std::optional<std::size_t> over;  // the second picture's shot; none: the passage's colour
    std::int64_t over_frame = 0;
    std::int64_t weight = 0, of = 1;
  };
  // What the film's picture is made of, in order: each shot but for its passages, and each passage. Frames are the film's.
  struct Part {
    std::size_t index = 0;  // in `shots`, or in `passages`
    bool passage = false;
    std::int64_t at = 0, frames = 0;
  };
  static constexpr double kMostGainDb = 40, kSilenceDb = -100;  // of music, as of a scene's sounds
  struct Music {
    std::string name, blob;          // sha256, in hex
    std::int64_t start = 0, end = 0;  // the film's frames
    std::int64_t offset_num = 0, offset_den = 1;  // seconds into the music at `start`
    double gain_db = 0;
    std::int64_t fade_in = 0, fade_out = 0;  // frames
    bool loops = false;                      // the file goes round until `end`
    std::int64_t overlap = 0;                // Flicks that each round has in common with the next
    double under_speech = -1;                // LU that it stays under speech while that is heard; below 0: it goes its own way
    std::vector<std::pair<std::int64_t, double>> gain;  // by frame of the film, ascending: decibels on top of `gain_db`, from kSilenceDb on
  };
  std::uint32_t rate_num = 0, rate_den = 1;
  std::vector<Shot> shots;
  std::vector<Passage> passages;
  std::vector<Music> music;
  std::int64_t frames() const { return shots.empty() ? 0 : shots.back().at + shots.back().frames(); }
  std::vector<Part> parts() const;
  std::vector<Mixed> mixed(const Passage&) const;  // each frame of it
  std::string called(const Passage&) const;        // for messages: the dissolve from "a" to "b"
};

/// Whether `file`'s text opens as JSON does, which no package's bytes do.
bool looks_like_film(std::string_view file);

/// The film in `text`, whose packages lie relative to `directory`. Nothing, with the reason, for a format or a field
/// this reader does not know, and for a film no engine could show. What the packages hold is the caller's to compare.
std::optional<Film> parse_film(std::string_view text, const std::filesystem::path& directory, std::string& error);

}  // namespace palladion::daemon::cli
