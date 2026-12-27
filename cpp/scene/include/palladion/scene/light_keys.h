// Which instants the light of a frame's 3D is read from (docs/doperpowers/ledgers/2026-12-26-3d-picture-study-16-lit-films.md):
// how much of each lamp and of the sky arrives changes slowly, so it is found at a few key frames, with the most rays, and
// the frames between two of them take it from both and ask by themselves only where the two don't tell.
//
// Key frames follow from the opened scene alone, never from the frames asked for: a seek, a segment made beside another and
// a still read the same ones as the whole film.
//
//   Where the scene is cut    Where an item of its timeline begins, where its 3D comes to rest or starts to move, and where
//                             the camera jumps or a lamp goes on or off all at once. A cut is a key frame of both sides,
//                             since things go through it steadily. A jump has two, the last frame before it and the first after.
//   Between two cuts          key frames stand `apart` from each other, counted from the first cut on. An edit so moves those after
//                             it as wholes, and what they show keeps its name.
//   A rest                    has one, its first frame. All of its frames are read there.
//   Finer levels              half and a quarter as far apart, for the places where the coarser two don't tell.
//
// A key frame stands for the frame's own instant: the middle of its shutter, or its start where it is sharp.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace palladion::scene {

class OpenedScene;

struct LightKeyRules {
  /// From one key frame to the next, in sixtieths of a second: in frames the nearest power of two, at least 4.
  double apart = 16;
  /// The fewest frames of a rest that are worth being one. A shorter one lies between two key frames like all else, and its
  /// frames are one picture all the same, as every one of them is asked for by its first (LightKeys::of).
  std::int64_t rest = 12;
  /// What stands between two jumps, or a jump and the scene's end, and is shorter than this, is not worth a key frame: its
  /// frames ask for all of their light.
  std::int64_t least = 4;
};

/// How many levels there are at most: `apart`, half and a quarter of it.
inline constexpr std::uint32_t kLightLevels = 3;

/// The key frames that a frame takes its light from, the coarsest pair first.
struct LightKeysOf {
  struct Pair {
    std::int64_t before = 0, after = 0;  // equal where the frame is at one, or rests: that one alone is read
    float weight = 0;                    // how far the frame stands from the first to the second
    bool operator==(const Pair&) const = default;
  };
  std::array<Pair, kLightLevels> at{};
  /// How many of them there are. None: the frame asks for all of its light. A finer pair that is a coarser one again is left out.
  std::uint32_t levels = 0;
  bool operator==(const LightKeysOf&) const = default;
};

class LightKeys {
 public:
  /// What the key frames of a scene follow from, in frames. `cuts`: ascending, 0 and `frames` left out.
  struct Cut {
    std::int64_t frame = 0;  // the first frame after it
    /// Nothing goes steadily from the frame before to this one. A cut that doesn't jump is an item's border, and is left
    /// out where a rest, a jump or another item's is nearer than half of `apart`.
    bool jumps = false;
  };
  struct Rest {
    std::int64_t first = 0, last = 0;  // both of it, and alike with all between
  };
  LightKeys(std::int64_t frames, double frames_a_second, std::vector<Cut> cuts, std::span<const Rest> rests, const LightKeyRules& = {});
  static LightKeys of_scene(const OpenedScene&, const LightKeyRules& = {});

  /// For a frame of the scene; of frames known to be one picture the first is to be asked, for all (LightScenes::asked).
  LightKeysOf of(std::int64_t frame) const;
  /// And for a key frame: the pairs coarser than the level at which it is the first time one, from which its own light is found as a
  /// frame's is. None for a key of the coarsest level, which asks for all. Of two key frames that make a pair, the one that has
  /// more of these is the finer.
  LightKeysOf coarser(std::int64_t key) const;
  /// The frames of the coarsest level, ascending, each once.
  std::vector<std::int64_t> coarsest() const;

  /// Between two cuts: its first key frame, and its last, of which frames past the ends take none.
  struct Span {
    std::int64_t first = 0, last = 0;
    bool rests = false, asks = false;  // `asks`: too short for keys
  };
  const std::vector<Span>& spans() const { return spans_; }
  /// Where what lies between two key frames begins: a rest is named by its first frame, and what goes on after it begins at its last.
  std::int64_t begins(std::int64_t before, std::int64_t after) const;
  /// The frames between two of them where a span may ask what goes by meanwhile, ascending: five and eleven sixteenths of the way between
  /// two of the coarsest, so that a pair half as far apart has one of them in it.
  std::vector<std::int64_t> within(std::int64_t before, std::int64_t after) const;
  std::int64_t apart() const { return apart_; }
  double sixtieths() const { return sixtieths_; }  // of a second, that a frame lasts

 private:
  std::int64_t named(std::int64_t frame) const;  // of a rest's last frame, its first
  std::vector<Span> spans_;                      // ascending; neighbours share a frame, but across a jump
  std::int64_t apart_ = 16;
  double sixtieths_ = 1;
};

}  // namespace palladion::scene
