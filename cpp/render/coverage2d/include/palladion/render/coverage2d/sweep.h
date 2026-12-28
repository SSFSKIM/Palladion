// What of a frame's flat drawing moves while the shutter is open, laid out for the passes that let each pixel find its own times
// (bin_layout.h, "Sweeps"): an upload a part of the shutter (scene/overlay_motion.h). Its draws, paints and groups are the part's middle;
// where the draws are at its begin and its end lies beside it, and two parts share what lies between them.
#pragma once
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "palladion/render/coverage2d/bin.h"
#include "palladion/scene/overlay_motion.h"

namespace palladion::render::coverage2d::bin {

// What the passes find only as they go, by the report's counts that say it. A part has room for so much of each, and a frame that
// needs more is drawn again.
enum class Room : uint32_t { Near, Looks, DrawnLooks, Segments, Pieces, Covers, Chords };
inline constexpr std::array<uint32_t, 7> kRooms{B_NEAR, B_LOOKS, B_LOOKS_DRAWN, B_SLOTS, B_PIECES, B_COVERS, B_CHORDS};
using Rooms = std::array<uint32_t, kRooms.size()>;

// The most of them that a frame has room for, in all its parts: 2 GB each. A frame that asks for more looks than that has fewer of
// each pixel, so many that they fit whatever its pixels ask for (0: not even one a part).
inline constexpr uint32_t kMostNear = 1u << 29, kMostFrameLooks = 1u << 28;
constexpr uint32_t few_looks(uint32_t tiles, uint32_t parts) { return uint32_t(uint64_t(kMostFrameLooks) / (uint64_t(256) * tiles * parts)); }

struct Swept {
  struct Part {
    Upload upload;
    std::array<std::shared_ptr<const std::vector<Draw>>, 2> ends;  // the same draws at its begin and its end; null: as in the middle
    Rooms first{};                                                 // the rooms that such parts take, a guess
  };
  std::vector<Part> parts;  // 1, 2, 4 or 8, of equal lengths; none: nothing moves, or
  std::vector<Path> paths;  // all that the draws name, at whatever time
  uint32_t path_words = 0;
  std::vector<std::shared_ptr<const void>> held;  // what they lie in
  std::string refusal;      // why the frame is one for the even steps
  uint32_t still = 0;       // tiles in which nothing moves
  explicit operator bool() const { return !parts.empty(); }
};

// `parts`: scene::overlay_parts of the frame's steps. They lie on the view's background.
Swept sweep(const scene::FrameDescription& frame, std::span<const scene::OverlayPart> parts, int width, int height, const CpuResources& = {},
            float tolerance = kCurveTolerance, PathStore* kept = nullptr, SoftStore* soft = nullptr, const ResidentPlaces* resident = nullptr);

// Writes the layout for such rooms in a part's constants. What it takes of the buffers, in words, and the looks it has places for.
struct SweptSize {
  uint32_t work = 0, cover = 0, looks = 0;
};
SweptSize lay_sweep(std::span<uint32_t> constants, const Upload&, const Rooms&);

}  // namespace palladion::render::coverage2d::bin
