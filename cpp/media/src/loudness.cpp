#include "loudness.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <iterator>
#include <memory>
#include <numbers>
#include <utility>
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

constexpr size_t kHop = kMixRate / 10;

double lufs(double power) { return power > 0 ? -0.691 + 10 * std::log10(power) : -1e9; }

}  // namespace

namespace {

// How much larger than the samples it reads an interpolated point can be.
float most() {
    static const float m = [] {
        float worst = 1;
        for (const auto& h : phases()) {
            float sum = 0;
            for (float k : h) sum += std::fabs(k);
            worst = std::max(worst, sum);
        }
        return worst;
    }();
    return m;
}

const Cut* cutAt(const std::vector<Cut>& cuts, size_t i) {  // the first that ends after sample i
    return std::to_address(std::ranges::partition_point(cuts, [&](const Cut& c) { return c.end() <= i; }));
}

// The energies of the 100 ms from `first` to `end` into `out`, with the cuts taken. Begun 200 ms early: by then a part in
// 10^20 is left of the filters' state.
void filter(std::span<const float> s, uint32_t channels, const std::vector<Cut>& cuts, size_t first, size_t end, double* out) {
    std::fill(out + first, out + end, 0.0);
    std::vector<float> line(kHop);
    for (uint32_t c = 0; c < channels; ++c) {
        Biquad shelf = kShelf, high = kHighPass;
        const Cut* cut = nullptr;
        for (size_t h = first - std::min<size_t>(first, 2); h < end; ++h) {
            const size_t at = h * kHop;
            for (size_t i = 0; i < kHop; ++i) line[i] = s[(at + i) * channels + c];
            if (!cuts.empty()) {
                if (!cut) cut = cutAt(cuts, at);
                for (; cut != cuts.data() + cuts.size() && cut->first < at + kHop; ++cut) {
                    for (size_t i = std::max(cut->first, at); i < std::min(cut->end(), at + kHop); ++i)
                        line[i - at] *= cut->gain[i - cut->first];
                    if (cut->end() > at + kHop) break;
                }
            }
            double sum = 0;
            for (const float x : line) {
                const double y = high(shelf(x));
                sum += y * y;
            }
            if (h >= first) out[h] += sum * (channels == 1 ? 2 : 1);
        }
    }
}

}  // namespace

// The largest of a sample and the interpolated points up to the next one. Each reads the samples around it and nothing
// else.
std::vector<float> peaks(std::span<const float> s, uint32_t channels, double under) {
    const size_t n = s.size() / channels;
    std::vector<float> out(n);
    const float quiet = float(under) / most();
    stretches(n, [&](size_t first, size_t end) {
        constexpr size_t kBefore = kTaps / 2 - 1, kBlock = 64;
        std::vector<float> line(end - first + kTaps);
        for (uint32_t c = 0; c < channels; ++c) {
            // Sample i sits at line[i - first + kBefore], silence around the track.
            for (size_t k = 0; k < line.size(); ++k) {
                const size_t i = first + k - kBefore;
                line[k] = first + k >= kBefore && i < n ? s[i * channels + c] : 0.0f;
            }
            for (size_t i = first; i < end; i += kBlock) {
                const size_t count = std::min(kBlock, end - i);
                const float* x = line.data() + (i - first);
                float loudest = 0;
                for (size_t j = 0; j < count + kTaps; ++j) loudest = std::max(loudest, std::fabs(x[j]));
                for (size_t j = 0; j < count; ++j) out[i + j] = std::max(out[i + j], std::fabs(x[j + kBefore]));
                if (loudest <= quiet) continue;
                for (const auto& h : phases()) {
                    float y[kBlock] = {};
                    for (size_t k = 0; k < kTaps; ++k)
                        for (size_t j = 0; j < count; ++j) y[j] += h[k] * x[j + k];
                    for (size_t j = 0; j < count; ++j) out[i + j] = std::max(out[i + j], std::fabs(y[j]));
                }
            }
        }
    });
    return out;
}

Loudness measure(std::span<const float> s, uint32_t channels) {
    Loudness r;
    for (float p : peaks(s, channels)) r.truePeak = std::max(r.truePeak, double(p));
    r.integrated = integrated(energies(s, channels));
    return r;
}

std::vector<double> energies(std::span<const float> s, uint32_t channels) {
    static_assert(kStretch % kHop == 0);
    std::vector<double> out(s.size() / channels / kHop);
    stretches(out.size() * kHop, [&](size_t first, size_t end) { filter(s, channels, {}, first / kHop, end / kHop, out.data()); });
    return out;
}

void cut(std::vector<double>& energies, std::span<const float> s, uint32_t channels, const std::vector<Cut>& cuts) {
    // What a cut touches, and the 100 ms after it, by which the filters have forgotten; in pieces to share out.
    std::vector<char> touched(energies.size());
    for (const Cut& c : cuts)
        for (size_t h = c.first / kHop; h < std::min(energies.size(), (c.end() - 1) / kHop + 2); ++h) touched[h] = 1;
    std::vector<std::pair<size_t, size_t>> runs;
    for (size_t h = 0; h < touched.size(); ++h) {
        if (!touched[h]) continue;
        if (runs.empty() || runs.back().second != h || h - runs.back().first == 50) runs.emplace_back(h, h);
        runs.back().second = h + 1;
    }
    soundWork(runs.size(), 16, [&](size_t i) { filter(s, channels, cuts, runs[i].first, runs[i].second, energies.data()); });
}

double integrated(std::span<const double> energies, double gain) {
    // Blocks of 400 ms, one every 100 ms.
    std::vector<double> blocks;
    for (size_t h = 0; h + 4 <= energies.size(); ++h)
        blocks.push_back((energies[h] + energies[h + 1] + energies[h + 2] + energies[h + 3]) * gain * gain / double(4 * kHop));
    const auto gated = [&](double gate) {
        double sum = 0;
        size_t k = 0;
        for (double b : blocks)
            if (lufs(b) > gate) sum += b, ++k;
        return k ? sum / double(k) : 0.0;
    };
    const double ungated = gated(-70);
    return ungated > 0 ? lufs(gated(std::max(-70.0, lufs(ungated) - 10))) : -1e9;
}

std::vector<Cut> limit(std::span<const float> peaks, double gain, double ceiling) {
    // The gain each sample needs, its minimum over the next kAhead samples (so it is down before the peak), recovering
    // exponentially, averaged over the last kAhead: at a peak every value averaged is at or under what the peak needs.
    constexpr size_t kAhead = kMixRate / 200;
    const double release = 1 - std::exp(-1.0 / (0.050 / 3 * kMixRate));
    const size_t n = peaks.size();
    const float over = float(ceiling / gain);
    const auto need = [&](size_t i) { return peaks[i] > over ? std::min(1.0, ceiling / (double(peaks[i]) * gain)) : 1.0; };
    std::vector<std::vector<Cut>> found((n + kStretch - 1) / kStretch);
    stretches(n, [&](size_t first, size_t end) {
        std::vector<Cut>& cuts = found[first / kStretch];
        const size_t begin = first - std::min(first, kEarly), seeable = std::min(n, end + kAhead - 1);
        std::vector<double> held(kAhead);
        for (size_t i = begin; i < end;) {
            // Nothing is taken: on to where the next peak is first seen.
            const size_t peak = size_t(std::find_if(peaks.begin() + long(i), peaks.begin() + long(seeable), [&](float p) { return p > over; }) - peaks.begin());
            if (peak == seeable) return;
            i = std::max(i, peak - std::min(peak, kAhead - 1));
            // Before its first sample the gain already stands where the first samples need it.
            double state = 1;
            if (i == begin)
                for (size_t k = i; k < std::min(n, i + kAhead); ++k) state = std::min(state, need(k));
            std::ranges::fill(held, state);
            double sum = state * double(kAhead);
            std::deque<size_t> low;  // indices of rising needed gains, the window's minimum first
            Cut* cut = nullptr;
            size_t seen = i, whole = 0;  // samples since the last that took anything
            for (; i < end && whole < kAhead; ++i) {
                for (; seen < n && seen < i + kAhead; ++seen) {
                    while (!low.empty() && need(low.back()) >= need(seen)) low.pop_back();
                    low.push_back(seen);
                }
                while (low.front() < i) low.pop_front();
                state = std::min(need(low.front()), state + (1 - state) * release);
                if (state > 1 - 1e-6) state = 1;  // a hundred-thousandth of a decibel
                whole = state == 1 ? whole + 1 : 0;
                sum += state - held[i % kAhead];
                held[i % kAhead] = state;
                if (i < first) continue;
                if (!cut) cut = &cuts.emplace_back(Cut{.first = i, .gain = {}});
                cut->gain.push_back(float(std::min(1.0, sum / double(kAhead))));
            }
        }
    });
    std::vector<Cut> cuts;
    for (std::vector<Cut>& f : found) std::ranges::move(f, std::back_inserter(cuts));
    return cuts;
}

double scale(std::span<float> s, uint32_t channels, double gain, const std::vector<Cut>& cuts) {
    stretches(s.size() / channels, [&](size_t first, size_t end) {
        const float g = float(gain);
        if (g != 1)
            for (size_t i = first * channels; i < end * channels; ++i) s[i] *= g;
        for (const Cut* c = cutAt(cuts, first); c != cuts.data() + cuts.size() && c->first < end; ++c)
            for (size_t i = std::max(c->first, first); i < std::min(c->end(), end); ++i)
                for (uint32_t k = 0; k < channels; ++k) s[i * channels + k] *= c->gain[i - c->first];
    });
    float lowest = 1;
    for (const Cut& c : cuts) lowest = std::min(lowest, std::ranges::min(c.gain));
    return lowest;
}

}  // namespace palladion::media
