// The loudness meter against the pinned ffmpeg's, and the limiter's bound.
#include "../src/loudness.h"
#include "palladion/media/process.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <random>
#include <thread>

#include <stdlib.h>
#include <unistd.h>

using namespace palladion::media;

namespace {

// Speech-like: bursts of filtered noise and tone at changing levels, with silences for the gate.
std::vector<float> bursts(double seconds, uint32_t channels) {
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> u(-1, 1);
    const size_t n = size_t(seconds * kMixRate);
    std::vector<float> s(n * channels);
    float low[2] = {};
    for (size_t i = 0; i < n; ++i) {
        const double t = double(i) / kMixRate;
        const double level = std::fmod(t, 3.0) < 2.2 ? 0.05 + 0.2 * (0.5 + 0.5 * std::sin(t * 9)) : 0.0;
        for (uint32_t c = 0; c < channels; ++c) {
            low[c] += 0.3f * (u(rng) - low[c]);
            s[i * channels + c] = float(level * (low[c] + 0.6 * std::sin(6.2831853 * (180 + 40.0 * c) * t)));
        }
    }
    return s;
}

double number(const std::string& text, const std::string& after) {
    const size_t at = text.rfind(after);
    return at == std::string::npos ? NAN : std::strtod(text.c_str() + at + after.size(), nullptr);
}

}  // namespace

TEST(Loudness, AgreesWithFfmpegsMeter) {
    for (uint32_t channels : {1u, 2u}) {
        const std::vector<float> s = bursts(20, channels);
        std::string file = ::testing::TempDir() + "pld_loudness_XXXXXX";  // this run's own
        ::close(::mkstemp(file.data()));
        std::ofstream(file, std::ios::binary)
            .write(reinterpret_cast<const char*>(s.data()), std::streamsize(s.size() * sizeof(float)));
        // One channel is measured as the two equal ones it is played as.
        const RunResult r = run(pinnedTool("ffmpeg"),
                                {"-hide_banner", "-nostats", "-f", "f32le", "-ar", "48000", "-ch_layout",
                                 channels == 1 ? "mono" : "stereo", "-i", file, "-af",
                                 std::string(channels == 1 ? "pan=stereo|c0=c0|c1=c0," : "") + "ebur128=peak=true:framelog=quiet", "-f", "null", "-"});
        ::unlink(file.c_str());
        ASSERT_EQ(r.status, 0) << r.err;
        const Loudness l = measure(s, channels);
        EXPECT_NEAR(l.integrated, number(r.err, "I:"), 0.1) << channels;
        EXPECT_NEAR(20 * std::log10(l.truePeak), number(r.err, "Peak:"), 0.3) << channels;
    }
}

TEST(Loudness, SilenceHasNone) {
    EXPECT_LT(measure(std::vector<float>(kMixRate * 2), 1).integrated, -1e8);
    EXPECT_LT(measure({}, 1).integrated, -1e8);
}

TEST(Limiter, HoldsTheTruePeakAndMovesNothing) {
    std::vector<float> s = bursts(5, 2);
    const std::vector<float> dry = s;
    const double ceiling = std::pow(10, -1 / 20.0), gain = 8;
    const double lowest = scale(s, 2, gain, limit(peaks(s, 2), gain, ceiling));
    EXPECT_LT(lowest, 0.9);
    EXPECT_LE(measure(s, 2).truePeak, ceiling * 1.012) << "within 0.1 dB";
    double most = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        // Each sample is its own dry one scaled down: nothing is delayed.
        EXPECT_LE(std::fabs(s[i]), std::fabs(dry[i]) * gain * 1.0001 + 1e-7);
        most = std::max(most, double(std::fabs(s[i] - dry[i] * gain)));
        if (HasFailure()) break;
    }
    EXPECT_GT(most, 0.1);
}

TEST(Limiter, LeavesAMixUnderTheCeilingAlone) {
    std::vector<float> s = bursts(2, 1);
    const std::vector<float> dry = s;
    EXPECT_TRUE(limit(peaks(s, 1), 1, 10).empty());
    EXPECT_EQ(scale(s, 1, 1, {}), 1);
    EXPECT_EQ(s, dry);
}

// A long track is worked out in stretches side by side (loudness.cpp): where they meet cannot be heard or measured. The
// same sound from its sixth second on meets elsewhere, and comes out the same once the limiter has forgotten its start.
TEST(Limiter, StretchesLeaveNoTrace) {
    std::vector<float> whole = bursts(25, 2);
    std::vector<float> later(whole.begin() + long(6 * kMixRate * 2), whole.end());
    scale(whole, 2, 8, limit(peaks(whole, 2), 8, 0.89));
    scale(later, 2, 8, limit(peaks(later, 2), 8, 0.89));
    float most = 0;
    for (size_t i = kMixRate * 2; i < later.size(); ++i) most = std::max(most, std::fabs(later[i] - whole[i + 6 * kMixRate * 2]));
    EXPECT_LT(most, 1e-6f);
}

// What the mix leaves out changes nothing of what comes out: peaks that cannot matter, and energies no cut touches.
TEST(Limiter, WorksOutOnlyWhatItsCutsTouch) {
    for (const uint32_t channels : {1u, 2u}) {
        std::vector<float> s = bursts(25, channels);
        for (size_t i = 0; i < s.size(); ++i)
            if ((i / channels / kMixRate) % 7 > 2) s[i] *= 0.2f;  // long stretches that take no cut
        const double gain = 4, ceiling = 0.89;
        const std::vector<Cut> cuts = limit(peaks(s, channels), gain, ceiling);
        const std::vector<Cut> quick = limit(peaks(s, channels, ceiling / gain), gain, ceiling);
        ASSERT_GT(cuts.size(), 3u);
        ASSERT_EQ(cuts.size(), quick.size());
        for (size_t i = 0; i < cuts.size(); ++i) EXPECT_TRUE(cuts[i].first == quick[i].first && cuts[i].gain == quick[i].gain) << i;
        std::vector<double> e = energies(s, channels);
        const std::vector<double> dry = e;
        cut(e, s, channels, cuts);
        size_t same = 0;
        for (size_t i = 0; i < e.size(); ++i) same += e[i] == dry[i];
        EXPECT_GT(same, e.size() / 4);
        const double lowest = scale(s, channels, gain, cuts);
        EXPECT_LT(lowest, 0.9);
        EXPECT_NEAR(integrated(e, gain), measure(s, channels).integrated, 1e-4);
    }
}

// Eight pieces with two at work at most; then the first of eight lets the others in while it is itself under way.
TEST(SoundWork, ItsThreadsAreFewerOrMoreWhileItRuns) {
    if (std::thread::hardware_concurrency() < 3) GTEST_SKIP();
    std::atomic<int> at{0}, most{0}, done{0};
    const auto piece = [&](size_t) {
        const int n = ++at;
        for (int m = most; n > m && !most.compare_exchange_weak(m, n);) {}
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        --at, ++done;
    };
    soundThreads(2);
    soundWork(8, 8, piece);
    EXPECT_EQ(done, 8);
    EXPECT_EQ(most, 2);
    soundThreads(1);
    bool met = false;
    std::atomic<size_t> begun{0};
    soundWork(8, 8, [&](size_t i) {
        ++begun;
        if (i) return;
        soundThreads(0);
        for (int k = 0; k < 2000 && !(met = begun > 1); ++k) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    });
    EXPECT_TRUE(met);
    EXPECT_EQ(begun, 8u);
    soundThreads(0);
}
