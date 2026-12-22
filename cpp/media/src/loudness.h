// The mix's loudness (C7): ITU-R BS.1770-5's gated programme loudness and true peak, and a look-ahead limiter. In
// process because both passes run over the whole track at every assembly: the pinned ffmpeg's own take about 16 seconds
// of CPU for ten minutes of sound.
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace palladion::media {

inline constexpr uint32_t kMixRate = 48000;

// Interleaved float samples at kMixRate, `channels` 1 or 2. One channel is measured as the two equal ones it is played
// and encoded as.
struct Loudness {
    double integrated = -1e9;  // LUFS; -1e9 where every block is under the absolute gate (silence)
    double truePeak = 0;       // linear, from four-times interpolation
};
// The true peak, the larger part of the work, is left at 0 unless asked for.
Loudness measure(std::span<const float> samples, uint32_t channels, bool truePeak = true);

// Scales by `gain`, then holds the true peak under `ceiling` (linear) with a gain that starts falling 5 ms ahead of a
// peak and recovers over about 50 ms. Nothing moves in time. Returns the lowest gain the limiter took (1: none).
double limit(std::span<float> samples, uint32_t channels, double gain, double ceiling);

}  // namespace palladion::media
