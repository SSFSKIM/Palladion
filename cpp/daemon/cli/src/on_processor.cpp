#include "on_processor.h"

#include <algorithm>
#include <string_view>
#include <vector>

namespace palladion::daemon::cli {

std::string processor_line(std::uint64_t frames, std::uint64_t of, std::uint32_t draws, const std::string& engine) {
  if (!frames) return {};
  // The engine's names of what its passes refuse (cpp/render/coverage2d: bin.cpp, frame_data.cpp), as it shows in a drawing.
  struct Seen {
    const char* words;
    std::vector<std::string_view> names;
  };
  static const std::vector<Seen> kSeen = {
      {"too many shapes lie over one another in one place", {"P6 entries", "P4 rank pairs", "P5 steps"}},
      {"too many pieces of outline run through one place", {"P6 tile segments", "P2 winding"}},
      {"groups lie too deep in one another", {"groups in one another"}},
      {"there are too many shapes", {"P0 draw index", "P1 scan"}},
      {"there are too many blurred or painted pictures", {"pictures"}},
      {"a shape reaches too far past the picture, or is too long a curve", {"P0 nonfinite map", "P2 clip range", "P2 clip depth", "P2 curve subdivision"}},
      {"the picture is too large", {"P4 scan", "P6 groups"}},
      {"all the shapes together cover too much for the card to hold at once",
       {"a dispatch", "P0 groups", "P0 path offsets", "P1 path tiles", "P1 rows", "P1 verbs", "P2 chords", "P2 groups", "P2 incidences", "P2 pieces",
        "P2 row visits", "P2 steps", "P3 groups", "P5 cover offsets", "P5 cover", "P5 covers", "P5 groups", "P5 layers", "P5 masks", "P5 pixels", "P5 room",
        "P5 work offsets", "P5 work"}},
  };
  std::string why = "the engine says \"" + engine + "\"";
  for (const Seen& s : kSeen)
    if (std::ranges::find(s.names, engine) != s.names.end()) why = s.words;
  of = std::max(of, frames);
  return std::to_string(frames) + " of " + std::to_string(of) + (of == 1 ? " frame" : " frames") + (frames == 1 ? " was" : " were") +
         " drawn on the processor, not on the graphics card: " + why + " (" + std::to_string(draws) + (draws == 1 ? " shape" : " shapes") +
         "). The picture is correct, only slow to make.";
}

}  // namespace palladion::daemon::cli
