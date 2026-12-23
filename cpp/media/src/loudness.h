// The mix's loudness (C7): ITU-R BS.1770-5's gated programme loudness and true peak, and a look-ahead limiter. In
// process because both passes run over the whole track at every assembly: the pinned ffmpeg's own take about 16 seconds
// of CPU for ten minutes of sound.
#pragma once

#include "palladion/media/sound_work.h"

#include <algorithm>
#include <cstddef>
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
Loudness measure(std::span<const float> samples, uint32_t channels);

// The true peak around each sample, over the channels: the larger part of the work of both. Where none can be over `under`
// the largest sample stands for it.
std::vector<float> peaks(std::span<const float> samples, uint32_t channels, double under = 0);

// Loudness's integrated, from the K-weighted energy of every 100 ms of the samples: of them all scaled by `gain`, too.
std::vector<double> energies(std::span<const float> samples, uint32_t channels);
double integrated(std::span<const double> energies, double gain = 1);

// A stretch of samples from `first` that the limiter holds down, and by how much each.
struct Cut {
    size_t first = 0;
    std::vector<float> gain;
    size_t end() const { return first + gain.size(); }
};

// What holds the true peak of the samples scaled by `gain` under `ceiling` (linear): a gain that starts falling 5 ms ahead
// of a peak and recovers over about 50 ms. In order, none where nothing is taken.
std::vector<Cut> limit(std::span<const float> peaks, double gain, double ceiling);

// Makes the energies of `samples` those of the samples with the cuts taken; only what these touch is worked out.
void cut(std::vector<double>& energies, std::span<const float> samples, uint32_t channels, const std::vector<Cut>&);

// Scales the samples by `gain` and takes the cuts. Nothing moves in time. Returns the lowest of the cuts (1: none).
double scale(std::span<float> samples, uint32_t channels, double gain, const std::vector<Cut>&);

// What of a long track depends on the samples before is worked out in stretches of ten seconds side by side, each begun a
// second early: by then the filters and the limiter's gain have forgotten how they began (what is left of a state after a
// second is under a part in 10^20). The stretches depend on the length alone, never on the machine.
inline constexpr size_t kStretch = 10 * size_t(kMixRate), kEarly = kMixRate;

template <class Work>  // work(first, end)
void stretches(size_t n, const Work& work) {
    soundWork((n + kStretch - 1) / kStretch, 16, [&](size_t i) { work(i * kStretch, std::min(n, (i + 1) * kStretch)); });
}

}  // namespace palladion::media
