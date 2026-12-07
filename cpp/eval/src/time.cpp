#include "palladion/eval/time.h"

#include <limits>

namespace palladion::eval {

namespace {

using i128 = __int128;

i128 floor_div(i128 a, i128 b) {  // b > 0
  const i128 q = a / b;
  return (a % b != 0 && a < 0) ? q - 1 : q;
}
i128 ceil_div(i128 a, i128 b) { return -floor_div(-a, b); }

}  // namespace

bool FrameGrid::whole_flicks_per_frame() const { return i128(kFlicksPerSecond) * den_ % num_ == 0; }

std::int64_t FrameGrid::frame_start(std::int64_t frame) const {
  return std::int64_t(floor_div(i128(frame) * kFlicksPerSecond * den_, num_));
}

bool FrameGrid::frame_in_range(std::int64_t frame) const {
  auto fits = [](i128 v) {
    return v >= i128(std::numeric_limits<std::int64_t>::min()) && v <= i128(std::numeric_limits<std::int64_t>::max());
  };
  const i128 per = i128(kFlicksPerSecond) * den_;
  return fits(floor_div(i128(frame) * per, num_)) && fits(floor_div((i128(frame) + 1) * per, num_));
}

std::int64_t FrameGrid::frame_at(std::int64_t flicks) const {
  // floor(f * F) <= t  <=>  f * F < t + 1  <=>  f < (t + 1) * num / (Fs * den).
  return std::int64_t(ceil_div((i128(flicks) + 1) * num_, i128(kFlicksPerSecond) * den_) - 1);
}

std::int64_t FrameGrid::frames_ceil(std::int64_t flicks) const {
  return std::int64_t(ceil_div(i128(flicks) * num_, i128(kFlicksPerSecond) * den_));
}

std::int64_t FrameGrid::frames_floor(std::int64_t flicks) const {
  return std::int64_t(floor_div(i128(flicks) * num_, i128(kFlicksPerSecond) * den_));
}

std::int64_t FrameGrid::nearest_frame(std::int64_t flicks) const {
  // floor(t / F + 1/2) = floor((2 t num + Fs den) / (2 Fs den)).
  const i128 d = i128(kFlicksPerSecond) * den_;
  return std::int64_t(floor_div(2 * i128(flicks) * num_ + d, 2 * d));
}

bool FrameGrid::on_grid(std::int64_t flicks) const {
  return i128(flicks) * num_ % (i128(kFlicksPerSecond) * den_) == 0;
}

}  // namespace palladion::eval
