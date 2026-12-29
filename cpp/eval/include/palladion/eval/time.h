// Integer time (root I3, binding): timestamps and durations are int64 Flicks
// (1/705,600,000 s), and visual events live on the frame grid of the scene's frame
// rate, a rational num/den frames per second. Every conversion here is exact
// (128-bit intermediates), so keys that hold under a whole-frame shift (C1 FD6) are
// computed in integers before anything becomes floating point.
//
// Frame f starts at floor(f * F) Flicks, F = 705,600,000 * den / num being the
// frame's length. Every standard rate (23.976 through 240 fps) has a whole F; for
// any other the floor keeps frame_at the exact inverse of frame_start.
#pragma once
#include <cstdint>

namespace palladion::eval {

inline constexpr std::int64_t kFlicksPerSecond = 705'600'000;
/// The step of a stateful domain's bake: 240 Hz (root I3, C1 FD6), a whole number of Flicks.
inline constexpr std::int64_t kBakeStepFlicks = kFlicksPerSecond / 240;

/// A time near `time`, one of few: there is one every second, within 0 and `duration`. What rays meet of a shape that changes is refitted
/// from the structure of another moment's, which is made for many frames together; rays go through it the faster the nearer that moment
/// is. It goes by the time alone, so that a frame is the same whichever were drawn before it. Those of another `by` fall at other times:
/// not all of a crowd is made anew in one frame.
constexpr std::int64_t key_time(std::int64_t time, std::int64_t duration, std::uint32_t by = 0) {
  constexpr std::int64_t apart = kFlicksPerSecond;
  const std::int64_t off = std::int64_t(std::uint64_t(by * 0x9E3779B9u) * std::uint64_t(apart) >> 32), from = time - off + apart / 2;
  const std::int64_t key = (from / apart - (from % apart < 0)) * apart + off;
  return key < 0 || duration <= 0 ? 0 : key < duration ? key : duration;
}

class FrameGrid {
 public:
  /// A positive frame rate num/den frames per second.
  constexpr FrameGrid(std::int64_t num, std::int64_t den) : num_(num), den_(den) {}

  std::int64_t num() const { return num_; }
  std::int64_t den() const { return den_; }
  bool whole_flicks_per_frame() const;

  /// The first Flick of frame `frame`: floor(frame * F).
  std::int64_t frame_start(std::int64_t frame) const;
  /// Whether the frame's span, frame_start(frame) to frame_start(frame + 1), fits in
  /// int64 Flicks: frame_start and the shutter's step times are defined only then.
  bool frame_in_range(std::int64_t frame) const;
  /// The frame that contains `flicks`: the last frame starting at or before it.
  std::int64_t frame_at(std::int64_t flicks) const;

  /// A duration or offset in frames, rounded up, down, or to the nearest frame (a
  /// tie goes to the later one). `flicks` is any int64.
  std::int64_t frames_ceil(std::int64_t flicks) const;
  std::int64_t frames_floor(std::int64_t flicks) const;
  std::int64_t nearest_frame(std::int64_t flicks) const;
  /// Whether `flicks` is a whole number of frames.
  bool on_grid(std::int64_t flicks) const;

  static double seconds(std::int64_t flicks) { return double(flicks) / double(kFlicksPerSecond); }

 private:
  std::int64_t num_, den_;
};

}  // namespace palladion::eval
