// Where chunks are cut, and what an edit leaves of them (C7 D7, D8).
#include "palladion/media/chunks.h"

#include <gtest/gtest.h>

#include <map>
#include <numeric>
#include <random>

using namespace palladion::media;
using palladion::ir::Hash;

namespace {

// A video as beats: beat i's frames are its own, whatever stands before it.
struct Beat {
    int id;
    int64_t frames;
};
struct Video {
    std::vector<Hash> keys;
    std::vector<int64_t> boundaries;
};
Video video(const std::vector<Beat>& beats) {
    Video v;
    for (const Beat& b : beats) {
        v.boundaries.push_back(int64_t(v.keys.size()));
        for (int64_t f = 0; f < b.frames; ++f) {
            const int64_t what[2] = {b.id, f};
            v.keys.push_back(palladion::ir::blake3({reinterpret_cast<const uint8_t*>(what), sizeof what}));
        }
    }
    v.boundaries.push_back(int64_t(v.keys.size()));
    return v;
}
std::vector<ChunkRange> plan(const Video& v, const CutRule& r = {}) { return chunkRanges(v.keys, v.boundaries, r); }
std::vector<Hash> keysOf(const Video& v) {
    std::vector<Hash> out;
    for (const ChunkRange& c : plan(v))
        out.push_back(chunkKey("s", {}, std::span(v.keys).subspan(size_t(c.first), size_t(c.count))));
    return out;
}
// The frames of `b` in chunks `a` has not.
int64_t encodedAgain(const Video& a, const Video& b) {
    std::map<Hash, int> had;
    for (const Hash& k : keysOf(a)) had[k] = 1;
    int64_t n = 0;
    for (const ChunkRange& c : plan(b))
        if (!had.count(chunkKey("s", {}, std::span(b.keys).subspan(size_t(c.first), size_t(c.count))))) n += c.count;
    return n;
}
std::vector<Beat> beats(int count, int64_t shortest, int64_t longest, unsigned seed) {
    std::mt19937 rng(seed);
    std::vector<Beat> out;
    for (int i = 0; i < count; ++i) out.push_back({i, shortest + int64_t(rng() % unsigned(longest - shortest + 1))});
    return out;
}

}  // namespace

TEST(Chunks, CoverEveryFrameOnceAndAreBounded) {
    const CutRule r;
    for (const auto& [low, high] : {std::pair{3, 20}, {30, 200}, {150, 3000}}) {
        const Video v = video(beats(200, low, high, 7));
        int64_t at = 0;
        const std::vector<ChunkRange> p = plan(v);
        for (const ChunkRange& c : p) {
            EXPECT_EQ(c.first, at);
            EXPECT_GT(c.count, 0);
            EXPECT_LE(c.count, r.longest * 3 / 2);
            at += c.count;
        }
        EXPECT_EQ(at, int64_t(v.keys.size()));
    }
    EXPECT_TRUE(plan({}).empty());
    EXPECT_EQ(plan(video({{1, 1}})), (std::vector<ChunkRange>{{0, 1}}));
}

TEST(Chunks, SparseBeatsAreCutAtEveryOneAndLongOnesDivided) {
    EXPECT_EQ(plan(video({{1, 200}, {2, 300}, {3, 1000}, {4, 121}})),
              (std::vector<ChunkRange>{{0, 200}, {200, 300}, {500, 480}, {980, 520}, {1500, 121}}));
}

// A2's first fixture: a frame more or fewer in an early beat, and nothing after it is another chunk.
TEST(Chunks, AFrameInsertedOrDeletedEarlyChangesOnlyItsChunk) {
    std::vector<Beat> b = beats(100, 130, 400, 3);
    const Video before = video(b);
    for (int64_t by : {1, -1}) {
        std::vector<Beat> edited = b;
        edited[2].frames += by;
        EXPECT_LE(encodedAgain(before, video(edited)), CutRule{}.longest * 3 / 2) << by;
    }
}

// Beats too dense to cut at every one (4 to 30 frames): one that grows or shrinks, by a frame or by many, and one
// that changes, leave the cuts a few windows away where they were.
TEST(Chunks, AnEditAmongDenseBeatsStaysLocal) {
    const CutRule r;
    for (unsigned seed = 0; seed < 40; ++seed) {
        const std::vector<Beat> b = beats(800, 4, 30, seed);
        const Video before = video(b);
        for (int64_t by : {1, -1, 45, -3, 700}) {
            std::vector<Beat> edited = b;
            edited[20].frames += by;
            const Video after = video(edited);
            EXPECT_LE(encodedAgain(before, after), 8 * r.window + std::max<int64_t>(by, 0)) << seed << " " << by;
        }
        std::vector<Beat> other = b;
        other[400].id = 100000;
        EXPECT_LE(encodedAgain(before, video(other)), 8 * r.window) << seed;
    }
}

// What the SDK's timelines hold: a one-frame step before a beat and one after its first frame. The cut is at the first of
// the three, so a beat that takes another length leaves the chunk before it as it was.
TEST(Chunks, BoundariesAFrameApartAreOne) {
    const auto with = [](int64_t second) {
        Video v = video({{1, 200}, {2, second}, {3, 300}});
        v.boundaries.insert(v.boundaries.end(), {1, 199, 201, 199 + second, 201 + second});
        return v;
    };
    EXPECT_EQ(plan(with(250)), (std::vector<ChunkRange>{{0, 199}, {199, 250}, {449, 301}}));
    for (int64_t n = 210; n < 260; ++n) {
        Video v = with(n);
        v.keys[201] = palladion::ir::blake3({reinterpret_cast<const uint8_t*>(&n), sizeof n});  // drawn at another pace
        EXPECT_EQ(plan(v)[0], (ChunkRange{0, 199})) << n;
        EXPECT_EQ(plan(v)[2], (ChunkRange{199 + n, 301})) << n;
    }
}

TEST(Chunks, OfEqualKeysTheEarliestIsTheCut) {
    // The same still at every boundary, 100 frames apart: each has an earlier one near enough to win.
    Video v;
    v.keys.assign(1000, Hash{});
    for (int64_t f = 0; f < 1000; f += 100) v.boundaries.push_back(f);
    EXPECT_EQ(plan(v), (std::vector<ChunkRange>{{0, 480}, {480, 520}}));
    v.boundaries = {300, 400, 500};
    EXPECT_EQ(plan(v), (std::vector<ChunkRange>{{0, 300}, {300, 700}}));
}

// Beats that all open on the same blank frame, too dense to cut at every one.
TEST(Chunks, BeatsThatOpenAlikeAreToldApartByWhatFollows) {
    const auto with = [](int64_t first) {
        std::vector<Beat> b = beats(300, 40, 100, 11);
        b[0].frames = first;
        Video v = video(b);
        for (int64_t f : v.boundaries)
            for (int64_t k = f; k < f + 5 && k < int64_t(v.keys.size()); ++k) v.keys[size_t(k)] = Hash{};
        return v;
    };
    const Video before = with(60);
    EXPECT_GT(plan(before).size(), before.keys.size() / 480);
    EXPECT_LE(encodedAgain(before, with(61)), 8 * CutRule{}.window);
}

// A planner that has only the first keys: whatever it cuts off is what the whole plan has there, and it is not late.
TEST(Chunks, APrefixOfTheKeysGivesTheFirstOfTheSameRanges) {
    const CutRule r{12, 48};  // as in a video of six frames a second, so that every prefix can be tried
    size_t cut_at_beats = 0, divided = 0;
    for (const auto& [low, high] : {std::pair{1, 4}, {3, 20}, {10, 60}, {40, 300}})
        for (unsigned seed = 0; seed < 12; ++seed) {
            Video v = video(beats(low < 10 ? 60 : 12, low, high, seed));
            // The first frames of some beats the same still, up to beyond a window long; the last seeds one-frame steps too.
            std::mt19937 rng(seed);
            if (seed % 3)
                for (int64_t f : std::vector<int64_t>(v.boundaries))
                    for (int64_t k = f, e = f + int64_t(rng() % 16); k < e && k < int64_t(v.keys.size()); ++k)
                        v.keys[size_t(k)] = Hash{};
            if (seed % 4 == 3)
                for (int64_t f : std::vector<int64_t>(v.boundaries)) v.boundaries.push_back(f + 1);
            const std::vector<ChunkRange> whole = plan(v, r);
            const int64_t n = int64_t(v.keys.size());
            size_t had = 0;
            for (int64_t known = 0; known <= n; ++known) {
                const auto some = chunkRangesSoFar(std::span(v.keys).first(size_t(known)), n, v.boundaries, r);
                ASSERT_GE(some.size(), had);
                ASSERT_LE(some.size(), whole.size());
                for (size_t i = 0; i < some.size(); ++i) ASSERT_EQ(some[i], whole[i]) << known << " of " << n;
                const auto more = chunkRangesSoFar(std::span(v.keys).first(size_t(known)), n, v.boundaries, r,
                                                   had ? whole[had - 1].first + whole[had - 1].count : 0);
                ASSERT_EQ(more, std::vector(some.begin() + long(had), some.end())) << known << " of " << n;
                if (!some.empty()) ASSERT_LE(some.back().first + some.back().count, known);
                had = some.size();
                // No later than two windows after its end: one in which a rival may stand, one in which the two may be alike.
                // One of the longest is divided off only where no cut comes for half its length more.
                const auto last = [&](const ChunkRange& c) {
                    return c.first + (c.count == r.longest ? r.longest + r.longest / 2 : c.count) + 2 * r.window;
                };
                size_t due = 0;
                while (due < whole.size() && last(whole[due]) < known) ++due;
                ASSERT_GE(some.size(), due) << known << " of " << n;
            }
            ASSERT_EQ(had, whole.size());
            for (const ChunkRange& c : whole) (c.count == r.longest ? divided : cut_at_beats) += 1;
        }
    EXPECT_GT(cut_at_beats, 100u);
    EXPECT_GT(divided, 100u);
}

TEST(Chunks, ALongStretchIsDividedAsItsKeysCome) {
    const Video v = video({{1, 3000}});
    for (int64_t known : {0, 479, 480, 959, 960, 2400, 2999, 3000}) {
        const auto some = chunkRangesSoFar(std::span(v.keys).first(size_t(known)), 3000, v.boundaries, {});
        EXPECT_EQ(int64_t(some.size()), known == 3000 ? 6 : std::min<int64_t>(known / 480, 5)) << known;
    }
}

TEST(Chunks, TheKeyIsOfTheSettingsThePresetAndTheFramesInOrder) {
    const Video v = video({{1, 3}});
    const std::span<const Hash> k = v.keys;
    const Hash a = chunkKey("x", {}, k);
    EXPECT_EQ(a, chunkKey("x", {}, k));
    EXPECT_NE(a, chunkKey("y", {}, k));
    EXPECT_NE(a, chunkKey("x", v.keys[0], k));
    EXPECT_NE(a, chunkKey("x", {}, k.first(2)));
    const std::vector<Hash> swapped = {v.keys[1], v.keys[0], v.keys[2]};
    EXPECT_NE(a, chunkKey("x", {}, swapped));
}

TEST(Chunks, TheRuleFollowsTheRate) {
    EXPECT_EQ(CutRule::at({60, 1}).window, 120);
    EXPECT_EQ(CutRule::at({30000, 1001}).window, 60);
    EXPECT_EQ(CutRule::at({30000, 1001}).longest, 240);
    EXPECT_EQ(CutRule::at({60, 1}, true).window, 30);
    EXPECT_EQ(CutRule::at({60, 1}, true).longest, 60);
}
