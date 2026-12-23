// The mix's loudness (C7): ITU-R BS.1770-5's gated programme loudness and true peak, and a look-ahead limiter. In
// process because both passes run over the whole track at every assembly: the pinned ffmpeg's own take about 16 seconds
// of CPU for ten minutes of sound.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <thread>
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

// The true peak around each sample, over the channels. The larger part of the work of both: a caller that measures and
// limits the same samples asks for them once.
std::vector<float> peaks(std::span<const float> samples, uint32_t channels);
double integrated(std::span<const float> samples, uint32_t channels);  // Loudness's

// Scales by `gain`, then holds the true peak under `ceiling` (linear) with a gain that starts falling 5 ms ahead of a
// peak and recovers over about 50 ms. Nothing moves in time. `peaks` are those of the samples as they come. Returns the
// lowest gain the limiter took (1: none).
double limit(std::span<float> samples, uint32_t channels, double gain, double ceiling, std::span<const float> peaks);

// What of a long track depends on the samples before is worked out in stretches of ten seconds side by side, each begun a
// second early: by then the filters and the limiter's gain have forgotten how they began (what is left of a state after a
// second is under a part in 10^20). The stretches depend on the length alone, never on the machine.
inline constexpr size_t kStretch = 10 * size_t(kMixRate), kEarly = kMixRate;

template <class Work>  // work(first, end)
void stretches(size_t n, const Work& work) {
    const size_t count = (n + kStretch - 1) / kStretch;
    std::atomic<size_t> next{0};
    const auto run = [&] {
        for (size_t i; (i = next++) < count;) work(i * kStretch, std::min(n, (i + 1) * kStretch));
    };
    std::vector<std::thread> threads;
    for (size_t t = std::min<size_t>({16, count, std::max(1u, std::thread::hardware_concurrency())}); t-- > 1;)
        threads.emplace_back(run);
    run();
    for (std::thread& t : threads) t.join();
}

}  // namespace palladion::media
