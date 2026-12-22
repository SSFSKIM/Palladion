#include "loudness.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <deque>
#include <mutex>
#include <numbers>
#include <thread>
#include <vector>

namespace palladion::media {

namespace {

struct Biquad {
    double b0, b1, b2, a1, a2;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    double operator()(double x) {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1, x1 = x, y2 = y1, y1 = y;
        return y;
    }
};
// BS.1770-5, tables 1 and 2: the K weighting at 48 kHz.
constexpr Biquad kShelf{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585};
constexpr Biquad kHighPass{1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621};

// Three phases of a four-times interpolator, 24 taps each (a windowed sinc): the points a quarter, a half and three
// quarters of the way between sample n + 11 and n + 12 of the samples n to n + 23.
constexpr int kTaps = 24;
const std::array<std::array<float, kTaps>, 3>& phases() {
    static const auto table = [] {
        std::array<std::array<float, kTaps>, 3> t{};
        for (int p = 0; p < 3; ++p) {
            double sum = 0;
            std::array<double, kTaps> h{};
            for (int k = 0; k < kTaps; ++k) {
                const double x = double(k - (kTaps / 2 - 1)) - (p + 1) / 4.0;
                const double w = std::cos(std::numbers::pi * x / kTaps);
                h[size_t(k)] = std::sin(std::numbers::pi * x) / (std::numbers::pi * x) * w * w;
                sum += h[size_t(k)];
            }
            for (int k = 0; k < kTaps; ++k) t[size_t(p)][size_t(k)] = float(h[size_t(k)] / sum);
        }
        return t;
    }();
    return table;
}

// What of a long track depends on the samples before is worked out in stretches of ten seconds side by side, each begun a
// second early: by then the filters and the limiter's gain have forgotten how they began (what is left of a state after a
// second is under a part in 10^20). The stretches depend on the length alone, never on the machine.
constexpr size_t kStretch = 10 * size_t(kMixRate), kEarly = kMixRate;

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

// The true peak around each sample: the largest of it and the interpolated points up to the next one, over channels.
// Each reads the samples around it and nothing else.
std::vector<float> peaks(std::span<const float> s, uint32_t channels) {
    const size_t n = s.size() / channels;
    std::vector<float> out(n);
    phases();
    stretches(n, [&](size_t first, size_t end) {
        std::vector<float> line(end - first + kTaps);
        constexpr size_t kBefore = kTaps / 2 - 1;
        for (uint32_t c = 0; c < channels; ++c) {
            // Sample i sits at line[i - first + kBefore], silence around the track.
            for (size_t k = 0; k < line.size(); ++k) {
                const size_t i = first + k - kBefore;
                line[k] = first + k >= kBefore && i < n ? s[i * channels + c] : 0.0f;
            }
            for (size_t i = first; i < end; ++i) {
                const float* x = line.data() + (i - first);
                float m = std::fabs(x[kBefore]);
                for (const auto& h : phases()) {
                    // Eight sums side by side, which the compiler can keep in vector registers under strict arithmetic.
                    float acc[8] = {};
                    for (int k = 0; k < kTaps; k += 8)
                        for (int j = 0; j < 8; ++j) acc[j] += x[k + j] * h[size_t(k + j)];
                    float y = 0;
                    for (float a : acc) y += a;
                    m = std::max(m, std::fabs(y));
                }
                out[i] = std::max(out[i], m);
            }
        }
    });
    return out;
}

double lufs(double power) { return power > 0 ? -0.691 + 10 * std::log10(power) : -1e9; }

}  // namespace

Loudness measure(std::span<const float> s, uint32_t channels, bool truePeak) {
    Loudness r;
    const size_t n = s.size() / channels;
    if (truePeak)
        for (float p : peaks(s, channels)) r.truePeak = std::max(r.truePeak, double(p));
    // Blocks of 400 ms, one every 100 ms, from sums over 100 ms.
    constexpr size_t kHop = kMixRate / 10;
    std::vector<double> hops(n / kHop);
    static_assert(kStretch % kHop == 0 && kEarly % kHop == 0);
    stretches(hops.size() * kHop, [&](size_t first, size_t end) {
        for (uint32_t c = 0; c < channels; ++c) {
            Biquad shelf = kShelf, high = kHighPass;
            for (size_t h = (first - std::min(first, kEarly)) / kHop; h < end / kHop; ++h) {
                double sum = 0;
                for (size_t i = h * kHop; i < (h + 1) * kHop; ++i) {
                    const double y = high(shelf(s[i * channels + c]));
                    sum += y * y;
                }
                if (h * kHop >= first) hops[h] += sum * (channels == 1 ? 2 : 1);
            }
        }
    });
    std::vector<double> blocks;
    for (size_t h = 0; h + 4 <= hops.size(); ++h)
        blocks.push_back((hops[h] + hops[h + 1] + hops[h + 2] + hops[h + 3]) / double(4 * kHop));
    const auto gated = [&](double gate) {
        double sum = 0;
        size_t k = 0;
        for (double b : blocks)
            if (lufs(b) > gate) sum += b, ++k;
        return k ? sum / double(k) : 0.0;
    };
    const double ungated = gated(-70);
    if (ungated > 0) r.integrated = lufs(gated(std::max(-70.0, lufs(ungated) - 10)));
    return r;
}

double limit(std::span<float> s, uint32_t channels, double gain, double ceiling) {
    stretches(s.size() / channels, [&](size_t first, size_t end) {
        for (size_t i = first * channels; i < end * channels; ++i) s[i] = float(s[i] * gain);
    });
    const std::vector<float> peak = peaks(s, channels);
    const size_t n = peak.size();
    // The gain each sample needs, its minimum over the next kAhead samples (so it is down before the peak), recovering
    // exponentially, averaged over the last kAhead: at a peak every value averaged is at or under what the peak needs.
    constexpr size_t kAhead = kMixRate / 200;
    const double release = 1 - std::exp(-1.0 / (0.050 / 3 * kMixRate));
    const auto need = [&](size_t i) { return peak[i] > ceiling ? ceiling / peak[i] : 1.0; };
    double lowest = 1;
    std::mutex m;
    stretches(n, [&](size_t first, size_t end) {
        const size_t begin = first - std::min(first, kEarly);
        std::deque<size_t> low;  // indices of rising needed gains, the window's minimum first
        // Before its first sample the gain already stands where the first samples need it.
        double state = 1, least = 1;
        for (size_t i = begin; i < std::min(n, begin + kAhead); ++i) state = std::min(state, need(i));
        std::vector<double> held(kAhead, state);
        double sum = state * double(kAhead);
        size_t seen = begin;
        for (size_t i = begin; i < end; ++i) {
            for (; seen < n && seen < i + kAhead; ++seen) {
                while (!low.empty() && need(low.back()) >= need(seen)) low.pop_back();
                low.push_back(seen);
            }
            while (low.front() < i) low.pop_front();
            state = std::min(need(low.front()), state + (1 - state) * release);
            sum += state - held[i % kAhead];
            held[i % kAhead] = state;
            const double g = std::min(1.0, sum / double(kAhead));
            if (g < 1 - 1e-9 && i >= first) {
                least = std::min(least, g);
                for (uint32_t c = 0; c < channels; ++c) s[i * channels + c] = float(s[i * channels + c] * g);
            }
        }
        std::lock_guard lock(m);
        lowest = std::min(lowest, least);
    });
    return lowest;
}

}  // namespace palladion::media
