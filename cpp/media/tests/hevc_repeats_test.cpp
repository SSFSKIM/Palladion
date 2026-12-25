// The HEVC repeat writer: its bytes against the reference writer's (tests/hevc_repeats/make.py says what that is and
// makes the data), its pictures decoded with the pinned ffmpeg, what it refuses, and damaged input.
#include "../src/hevc_skip.h"
#include "hevc_decode.h"
#include "palladion/media/hevc_repeats.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <sstream>

#include <unistd.h>

using namespace palladion::media;
using namespace palladion::media::hevc;

namespace {

using Bytes = std::vector<uint8_t>;
constexpr const char* kStreams[] = {"nvenc-360p", "nvenc-2160p", "vt-360p", "x265-1080p", "x265-slices", "x265-plain"};

const Bytes& dataFile(const std::string& name) {
    static std::map<std::string, Bytes> files;
    Bytes& b = files[name];
    if (b.empty()) {
        std::ifstream f(std::string(PLD_HEVC_REPEATS_DATA) + "/" + name, std::ios::binary);
        b.assign(std::istreambuf_iterator<char>(f), {});
        EXPECT_FALSE(b.empty()) << "no test data " << name;
    }
    return b;
}

uint64_t fnv(std::span<const uint8_t> data) {
    uint64_t h = 0xCBF29CE484222325;
    for (uint8_t b : data) h = (h ^ b) * 0x100000001B3;
    return h;
}

struct Case {
    std::string name;
    HevcRepeatPart part;
    struct Frame {
        std::span<const uint8_t> bytes;
        uint32_t repeats = 0;
        size_t codedBytes = 0, runBytes = 0;
        uint64_t coded = 0, run = 0;
    };
    std::vector<Frame> frames;
};

const std::vector<Case>& cases() {
    static const std::vector<Case> all = [] {
        std::vector<Case> out;
        std::ifstream f(std::string(PLD_HEVC_REPEATS_DATA) + "/expected.txt");
        std::string line, file;
        size_t at = 0;
        while (std::getline(f, line)) {
            std::istringstream in(line);
            if (line.starts_with("case ")) {
                Case& c = out.emplace_back();
                std::string word, longest;
                in >> word >> c.name >> file >> at >> longest >> c.part.orderBits;
                if (longest != "-") c.part.longestRun = uint32_t(std::stoul(longest));
            } else {
                Case::Frame r;
                size_t size = 0;
                in >> std::dec >> size >> r.repeats >> r.codedBytes >> std::hex >> r.coded >> std::dec >> r.runBytes >>
                    std::hex >> r.run;
                r.bytes = std::span(dataFile(file)).subspan(at, size);
                at += size;
                out.back().frames.push_back(r);
            }
        }
        return out;
    }();
    return all;
}

const Case& caseNamed(const std::string& name) {
    for (const Case& c : cases())
        if (c.name == name) return c;
    ADD_FAILURE() << "no case " << name;
    return cases().front();
}

// The frames of an encoder's stream, without repeats.
std::vector<std::span<const uint8_t>> framesOf(const std::string& stream) {
    const bool x265 = stream.starts_with("x265");
    std::vector<std::span<const uint8_t>> out;
    for (const Case::Frame& f : caseNamed(stream + (x265 ? "/none" : "/none/bits-0")).frames) out.push_back(f.bytes);
    return out;
}
HevcRepeatPart partFor(const std::string& stream) {
    return {stream.starts_with("x265") ? std::optional(300u) : std::nullopt, 0};
}

struct Unit {
    Bytes bytes;
    bool repeat;
};

struct Collected {
    std::vector<Unit> units;
    HevcRepeats writer{[this](const HevcAccessUnit& u) {
        Unit& out = units.emplace_back(Unit{{}, u.repeat});
        u.appendTo(out.bytes);
        EXPECT_EQ(out.bytes.size(), u.bytes);
        return true;
    }};
};

// One part through the writer. Each frame is a heap block of its exact size, so a sanitizer sees a read past it.
bool rewrite(Collected& c, const HevcRepeatPart& part, const std::vector<std::span<const uint8_t>>& frames,
             const std::vector<uint32_t>& repeats) {
    if (!c.writer.beginPart(part)) return false;
    for (size_t i = 0; i < frames.size(); ++i) {
        const auto copy = std::make_unique<uint8_t[]>(frames[i].size());
        std::ranges::copy(frames[i], copy.get());
        if (!c.writer.frame({copy.get(), frames[i].size()}, repeats[i])) return false;
    }
    return c.writer.endPart();
}

}  // namespace

// ---------------------------------------------------------------- the reference's bytes

TEST(HevcRepeats, BytesEqualTheReference) {
    ASSERT_GT(cases().size(), 150u);
    for (const Case& c : cases()) {
        SCOPED_TRACE(c.name);
        std::vector<std::span<const uint8_t>> frames;
        std::vector<uint32_t> repeats;
        for (const Case::Frame& f : c.frames) frames.push_back(f.bytes), repeats.push_back(f.repeats);
        Collected out;
        ASSERT_TRUE(rewrite(out, c.part, frames, repeats)) << out.writer.error();
        size_t at = 0;
        for (size_t i = 0; i < c.frames.size(); ++i) {
            SCOPED_TRACE("frame " + std::to_string(i));
            const Case::Frame& f = c.frames[i];
            ASSERT_LE(at + 1 + f.repeats, out.units.size());
            const Unit& coded = out.units[at++];
            EXPECT_FALSE(coded.repeat);
            ASSERT_EQ(coded.bytes.size(), f.codedBytes);
            ASSERT_EQ(fnv(coded.bytes), f.coded);
            Bytes run;
            for (uint32_t k = 0; k < f.repeats; ++k) {
                EXPECT_TRUE(out.units[at].repeat);
                run.insert(run.end(), out.units[at].bytes.begin(), out.units[at].bytes.end());
                ++at;
            }
            ASSERT_EQ(run.size(), f.runBytes);
            ASSERT_EQ(fnv(run), f.run);
        }
        EXPECT_EQ(at, out.units.size());
    }
}

// ---------------------------------------------------------------- what a sink relies on

TEST(HevcRepeats, APartWithoutARunPassesThroughUntouched) {
    for (const char* stream : {"nvenc-360p", "nvenc-2160p", "vt-360p"}) {
        SCOPED_TRACE(stream);
        std::span<const uint8_t> in;
        HevcRepeats writer([&](const HevcAccessUnit& u) {
            EXPECT_EQ(u.pieces.size(), 1u);
            EXPECT_EQ(u.pieces[0].data(), in.data()) << "copied";
            EXPECT_EQ(u.pieces[0].size(), in.size());
            return true;
        });
        ASSERT_TRUE(writer.beginPart());
        for (const auto& frame : framesOf(stream)) {
            in = frame;
            ASSERT_TRUE(writer.frame(frame, 0)) << writer.error();
        }
        EXPECT_TRUE(writer.endPart());
        EXPECT_EQ(writer.stats().writtenBytes, 0u);
        EXPECT_EQ(writer.stats().rewrittenSlices, 0u);
    }
}

// Slice data is most of a picture's bytes: only headers may be made anew.
TEST(HevcRepeats, SliceDataIsPassedOnByReference) {
    const auto frames = framesOf("nvenc-2160p");
    size_t made = 0, largest = 0;
    std::span<const uint8_t> in;
    HevcRepeats writer([&](const HevcAccessUnit& u) {
        if (u.repeat) return true;
        for (const auto& p : u.pieces) {
            const bool own = p.data() < in.data() || p.data() >= in.data() + in.size();
            if (own) made += p.size(), largest = std::max(largest, p.size());
        }
        return true;
    });
    ASSERT_TRUE(writer.beginPart());
    for (size_t i = 0; i < frames.size(); ++i) {
        in = frames[i];
        ASSERT_TRUE(writer.frame(in, i == 0 ? 2 : 0)) << writer.error();
    }
    ASSERT_TRUE(writer.endPart());
    EXPECT_EQ(writer.stats().rewrittenSlices, 2 * (frames.size() - 1)) << "two slices a picture";
    EXPECT_LE(largest, 16u);
    EXPECT_LE(made, 16 * 2 * frames.size());
}

TEST(HevcRepeats, PartsOfOneSessionCarryTheSameParameterSetsAndOneSkipSlice) {
    for (const char* stream : kStreams) {
        SCOPED_TRACE(stream);
        const auto frames = framesOf(stream);
        const size_t n = 4;
        const std::vector<std::span<const uint8_t>> part(frames.begin(), frames.begin() + n);
        const bool x265 = std::string(stream).starts_with("x265");
        Collected out;
        std::vector<std::vector<Unit>> parts;
        // The longest run is each part's own, and the width of the picture order field must not follow it.
        for (const std::vector<uint32_t>& repeats :
             {std::vector<uint32_t>{0, 0, 0, 0}, {0, 3, 0, 0}, {40, 0, 0, 7}, {0, 0, 0, 0}, {0, 3, 0, 0}}) {
            HevcRepeatPart p;
            if (x265) p.longestRun = *std::ranges::max_element(repeats);
            out.units.clear();
            ASSERT_TRUE(rewrite(out, p, part, repeats)) << out.writer.error();
            parts.push_back(out.units);
        }
        for (const auto& p : parts) EXPECT_EQ(p[0].bytes, parts[0][0].bytes) << "the key frame and its parameter sets";
        ASSERT_EQ(parts[1].size(), parts[4].size());
        for (size_t i = 0; i < parts[1].size(); ++i) EXPECT_EQ(parts[1][i].bytes, parts[4][i].bytes);
        EXPECT_EQ(out.writer.stats().skipSlices, 1u);
    }
}

TEST(HevcRepeats, AFrameIsWrittenAtOnceAndItsRepeatsBeforeTheNext) {
    const auto frames = framesOf("nvenc-360p");
    Collected out;
    ASSERT_TRUE(out.writer.beginPart());
    ASSERT_TRUE(out.writer.frame(frames[0], 2));
    EXPECT_EQ(out.units.size(), 1u);
    ASSERT_TRUE(out.writer.frame(frames[1], 1));
    ASSERT_EQ(out.units.size(), 4u);
    EXPECT_TRUE(out.units[1].repeat && out.units[2].repeat && !out.units[3].repeat);
    ASSERT_TRUE(out.writer.endPart());
    EXPECT_EQ(out.units.size(), 5u);
    EXPECT_EQ(out.writer.stats().coded, 2u);
    EXPECT_EQ(out.writer.stats().repeats, 3u);
}

TEST(HevcRepeats, RepeatsThatAreHeardOfLaterGiveTheSameBytes) {
    for (const char* stream : {"nvenc-360p", "vt-360p", "x265-1080p"}) {
        SCOPED_TRACE(stream);
        const auto frames = framesOf(stream);
        std::vector<uint32_t> repeats(frames.size());
        repeats[0] = 3, repeats[2] = 1, repeats.back() = 5;
        Collected at_once, later;
        ASSERT_TRUE(rewrite(at_once, partFor(stream), frames, repeats)) << at_once.writer.error();
        ASSERT_TRUE(later.writer.beginPart(partFor(stream)));
        for (size_t i = 0; i < frames.size(); ++i) {
            ASSERT_TRUE(later.writer.frame(frames[i], repeats[i] / 3)) << later.writer.error();
            ASSERT_TRUE(later.writer.more(repeats[i] - repeats[i] / 3)) << later.writer.error();
        }
        ASSERT_TRUE(later.writer.endPart());
        ASSERT_EQ(later.units.size(), at_once.units.size());
        for (size_t i = 0; i < later.units.size(); ++i) EXPECT_TRUE(later.units[i].bytes == at_once.units[i].bytes) << i;
    }
}

TEST(HevcRepeats, TheEncodersStartCodesAreKept) {
    // The same frames with three-byte start codes and zeros behind every NAL unit.
    const auto shorter = [](std::span<const uint8_t> in) {
        Bytes out;
        for (size_t i = 0; i < in.size(); ++i) {
            const bool start = i + 4 <= in.size() && !in[i] && !in[i + 1] && !in[i + 2] && in[i + 3] == 1;
            if (!start) out.push_back(in[i]);
        }
        out.insert(out.end(), {0, 0});
        return out;
    };
    const auto frames = framesOf("nvenc-2160p");
    std::vector<Bytes> changed;
    for (const auto& f : frames) changed.push_back(shorter(f));
    std::vector<uint32_t> repeats(frames.size());
    repeats[1] = 2;
    Collected plain, out;
    ASSERT_TRUE(rewrite(plain, {std::nullopt, 16}, frames, repeats));
    ASSERT_TRUE(rewrite(out, {std::nullopt, 16}, {changed.begin(), changed.end()}, repeats)) << out.writer.error();
    ASSERT_EQ(out.units.size(), plain.units.size());
    for (size_t i = 0; i < out.units.size(); ++i)
        EXPECT_EQ(out.units[i].bytes, out.units[i].repeat ? plain.units[i].bytes : shorter(plain.units[i].bytes));
}

TEST(HevcRepeats, ARefusedOutputEndsTheStream) {
    const auto frames = framesOf("nvenc-360p");
    int calls = 0;
    HevcRepeats writer([&](const HevcAccessUnit&) { return ++calls < 3; });
    ASSERT_TRUE(writer.beginPart());
    ASSERT_TRUE(writer.frame(frames[0], 5));
    EXPECT_FALSE(writer.frame(frames[1], 0));
    EXPECT_EQ(writer.refusal(), HevcRefusal::Output);
    EXPECT_FALSE(writer.frame(frames[2], 0));
    EXPECT_FALSE(writer.endPart());
    EXPECT_FALSE(writer.beginPart());
    EXPECT_EQ(calls, 3) << "written to after a refusal";
}

// ---------------------------------------------------------------- the pictures, decoded

namespace {

std::vector<std::string> decode(const std::vector<Unit>& units, const std::string& label) {
    Bytes stream;
    for (const Unit& u : units) stream.insert(stream.end(), u.bytes.begin(), u.bytes.end());
    return decodedMd5(stream, label);
}

}  // namespace

TEST(HevcRepeats, EveryPictureDecodesToItsOwnAndEveryRepeatToTheOneBefore) {
    for (const std::string stream : kStreams) {
        SCOPED_TRACE(stream);
        const auto frames = framesOf(stream);
        const size_t n = frames.size();
        std::vector<Unit> plain;
        for (const auto& f : frames) plain.push_back({Bytes(f.begin(), f.end()), false});
        const std::vector<std::string> original = decode(plain, stream);
        ASSERT_EQ(original.size(), n);

        std::vector<uint32_t> repeats(n);
        repeats[0] = 3, repeats[1] = 1, repeats[2] = stream == "nvenc-2160p" ? 12 : 300, repeats[n - 1] = 2;
        std::vector<HevcRepeatPart> parts = {partFor(stream)};
        if (!parts[0].longestRun) parts.push_back({std::nullopt, 16});
        for (const HevcRepeatPart& part : parts) {
            SCOPED_TRACE("order bits " + std::to_string(part.orderBits));
            Collected out;
            ASSERT_TRUE(rewrite(out, part, frames, repeats)) << out.writer.error();
            const std::vector<std::string> got = decode(out.units, stream);
            ASSERT_EQ(got.size(), out.units.size());
            size_t at = 0;
            for (size_t i = 0; i < n; ++i)
                for (uint32_t k = 0; k <= repeats[i]; ++k, ++at)
                    ASSERT_EQ(got[at], original[i]) << "frame " << i << ", repeat " << k;
        }
    }
}

// The encoder's own picture order field is enough for a run many times longer than it counts: NVENC's has 8 bits.
TEST(HevcRepeats, ALongRunDecodesInTheEncodersOwnOrderField) {
    const auto frames = framesOf("nvenc-360p");
    Collected out;
    ASSERT_TRUE(rewrite(out, {}, {frames.begin(), frames.begin() + 4}, {0, 1200, 0, 300})) << out.writer.error();
    const std::vector<std::string> got = decode(out.units, "long");
    ASSERT_EQ(got.size(), 1504u);
    std::vector<Unit> plain;
    for (size_t i = 0; i < 4; ++i) plain.push_back({Bytes(frames[i].begin(), frames[i].end()), false});
    const std::vector<std::string> original = decode(plain, "long_original");
    ASSERT_EQ(original.size(), 4u);
    for (size_t i = 0; i < got.size(); ++i)
        ASSERT_EQ(got[i], original[i < 1 ? 0 : i < 1202 ? 1 : i == 1202 ? 2 : 3]) << i;
}

// ---------------------------------------------------------------- what is refused

namespace {

// A small stream written here, with one thing wrong at a time.
struct Stream {
    // Parameter sets
    uint32_t width = 64, height = 64, orderBits = 8, pictureBuffer = 3, longTermSets = 0, sets = 0;
    bool longTerm = false, temporalMvSps = false, vui = false, fields = false, timing = false, proportional = false;
    bool hrd = false, planes = false, tiles = false, outputFlag = false;  // tiles: two side by side
    uint32_t spsExtension = 0, ppsExtension = 0;  // the byte of extension flags; 0: none
    // The second picture
    uint32_t sliceType = 1, order = 1, references = 1, nalType = 1, temporalId = 0, longTermUsed = 0, layer = 0;
    bool temporalMv = false;
    std::vector<int32_t> before = {-1}, after = {};

    static Bytes unit(uint32_t type, uint32_t temporalId, uint32_t layer, const std::function<void(BitWriter&)>& body,
                      bool slice) {
        Bytes out = {0, 0, 0, 1};
        BitWriter w(out);
        w.u(16, type << 9 | layer << 3 | (temporalId + 1));
        body(w);
        w.trailing();
        if (slice) out.insert(out.end(), {0x5A, 0xC3, 0x80});
        return out;
    }
    Bytes sps() const {
        return unit(kSps, 0, 0, [&](BitWriter& w) {
            w.u(8, 1), w.u(32, 0), w.u(32, 0), w.u(32, 120);  // identifiers, profile, level
            w.ue(0), w.ue(planes ? 3 : 1);
            if (planes) w.flag(true);
            w.ue(width), w.ue(height), w.flag(false), w.ue(0), w.ue(0), w.ue(orderBits - 4);
            w.flag(true), w.ue(pictureBuffer - 1), w.ue(0), w.ue(0);
            w.ue(0), w.ue(1), w.ue(0), w.ue(2), w.ue(0), w.ue(0);  // blocks of 8 to 16
            w.u(4, 0);
            w.ue(sets);
            for (uint32_t i = 0; i < sets; ++i) {
                if (i) w.flag(false);
                w.ue(1), w.ue(0), w.ue(i), w.flag(true);
            }
            w.flag(longTerm);
            if (longTerm) w.ue(longTermSets);
            for (uint32_t i = 0; i < longTermSets; ++i) w.u(orderBits + 1, 0);
            w.flag(temporalMvSps), w.flag(false), w.flag(vui);
            if (vui) {
                w.u(5, 0), w.flag(fields), w.flag(false), w.flag(false), w.flag(timing);
                if (timing) {
                    w.u(32, 1), w.u(32, 60), w.flag(proportional);
                    if (proportional) w.ue(0);
                    w.flag(hrd);
                }
                w.flag(false);
            }
            w.flag(spsExtension != 0);
            if (spsExtension) w.u(8, spsExtension);
        }, false);
    }
    Bytes pps() const {
        return unit(kPps, 0, 0, [&](BitWriter& w) {
            w.ue(0), w.ue(0), w.flag(false), w.flag(outputFlag), w.u(5, 0), w.ue(0), w.ue(0), w.se(0);
            w.u(3, 0), w.se(0), w.se(0), w.u(4, 0);
            w.flag(tiles), w.flag(false);
            if (tiles) w.ue(1), w.ue(0), w.flag(true), w.flag(false);
            w.flag(false), w.u(3, 0), w.ue(0), w.flag(false), w.flag(ppsExtension != 0);
            if (ppsExtension) w.u(8, ppsExtension);
        }, false);
    }
    Bytes key() const {
        Bytes out = sps();
        const Bytes p = pps();
        const Bytes s = unit(kIdrWRadl, 0, 0, [&](BitWriter& w) {
            w.u(2, 2), w.ue(0), w.ue(2);
            if (outputFlag) w.flag(true);
            w.se(0);
            if (tiles) w.ue(0);
        }, true);
        out.insert(out.end(), p.begin(), p.end());
        out.insert(out.end(), s.begin(), s.end());
        return out;
    }
    Bytes picture() const {
        return unit(nalType, temporalId, layer, [&](BitWriter& w) {
            w.flag(true);
            if (nalType >= 16) w.flag(false);
            w.ue(0), w.ue(sliceType);
            if (outputFlag) w.flag(false);
            w.u(orderBits, order & ((1u << orderBits) - 1));
            w.flag(false);
            RefSet refs;
            for (int32_t d : before) refs.before[refs.nBefore++] = {d, true};
            for (int32_t d : after) refs.after[refs.nAfter++] = {d, true};
            hevc::write(w, refs, sets);
            if (longTerm) {
                if (longTermSets) w.ue(0);
                w.ue(longTermUsed);
            }
            if (temporalMvSps) w.flag(temporalMv);
            if (sliceType == 1) {
                w.flag(references != 1);
                if (references != 1) w.ue(references - 1);
                if (temporalMv && references > 1) w.ue(0);
                w.ue(4);
            }
            w.se(0);
            if (tiles) w.ue(0);
        }, true);
    }
};

// The refusal of a key frame with `first` repeats and the second picture with `second`.
HevcRefusal refusalOf(const Stream& s, const HevcRepeatPart& part = {}, uint32_t first = 0, uint32_t second = 0) {
    Collected out;
    const Bytes key = s.key(), picture = s.picture();
    rewrite(out, part, {key, picture}, {first, second});
    EXPECT_EQ(out.writer.error().empty(), out.writer.refusal() == HevcRefusal::None);
    return out.writer.refusal();
}
template <class F>
HevcRefusal refusalWith(F change, const HevcRepeatPart& part = {}, uint32_t first = 0, uint32_t second = 0) {
    Stream s;
    change(s);
    return refusalOf(s, part, first, second);
}

}  // namespace

TEST(HevcRepeats, RefusesByName) {
    using enum HevcRefusal;
    const HevcRepeatPart spaced{5, 0};
    ASSERT_EQ(refusalOf({}, {}, 3, 2), None) << "the stream the cases below change";
    EXPECT_EQ(refusalOf({}, spaced, 5, 2), None);
    EXPECT_EQ(refusalWith([](Stream& s) { s.sliceType = 0; }), BSlices);
    EXPECT_EQ(refusalWith([](Stream& s) { s.sliceType = 3; }), Malformed);
    EXPECT_EQ(refusalWith([](Stream& s) { s.order = 0; }), Reordering);
    EXPECT_EQ(refusalWith([](Stream& s) { s.order = uint32_t(-1); }), Reordering);
    EXPECT_EQ(refusalWith([](Stream& s) { s.after = {1}; }), Reordering);
    EXPECT_EQ(refusalWith([](Stream& s) { s.nalType = 8; }), Reordering);
    EXPECT_EQ(refusalWith([](Stream& s) { s.references = 2; }), None) << "the one reference picture listed twice";
    EXPECT_EQ(refusalWith([](Stream& s) { s.references = 2, s.before = {-1, -2}; }), SeveralReferences);
    EXPECT_EQ(refusalWith([](Stream& s) { s.before = {-1, -2}; }), MissingReference);
    EXPECT_EQ(refusalWith([](Stream& s) { s.before = {}; }), Malformed) << "a P slice without a reference";
    EXPECT_EQ(refusalWith([](Stream& s) { s.longTerm = true; }), None);
    EXPECT_EQ(refusalWith([](Stream& s) { s.longTerm = true, s.longTermUsed = 1; }), LongTermReferences);
    EXPECT_EQ(refusalWith([](Stream& s) { s.longTerm = true, s.longTermSets = 2; }, {}, 1), None);
    EXPECT_EQ(refusalWith([](Stream& s) { s.longTerm = true, s.longTermSets = 2; }, {{}, 16}), LongTermReferences);
    EXPECT_EQ(refusalWith([](Stream& s) { s.outputFlag = true; }), HiddenPicture);
    EXPECT_EQ(refusalWith([](Stream& s) { s.tiles = true; }), Tiles);
    for (uint32_t extension : {0x80, 0x40, 0x20, 0x10, 0x01}) {
        EXPECT_EQ(refusalWith([&](Stream& s) { s.spsExtension = extension; }), Extension) << extension;
        EXPECT_EQ(refusalWith([&](Stream& s) { s.ppsExtension = extension; }), Extension) << extension;
    }
    EXPECT_EQ(refusalWith([](Stream& s) { s.layer = 1; }), Layers);
    EXPECT_EQ(refusalWith([](Stream& s) { s.vui = s.timing = true; }, spaced, 1), None);
    EXPECT_EQ(refusalWith([](Stream& s) { s.vui = s.timing = s.hrd = true; }), HrdParameters);
    EXPECT_EQ(refusalWith([](Stream& s) { s.vui = s.fields = true; }), FieldPictures);
    EXPECT_EQ(refusalWith([](Stream& s) { s.vui = s.timing = s.proportional = true; }, {}, 1), None);
    EXPECT_EQ(refusalWith([](Stream& s) { s.vui = s.timing = s.proportional = true; }, spaced), OrderFollowsTime);
    EXPECT_EQ(refusalWith([](Stream& s) { s.planes = true; }), SeparateColourPlanes);
    EXPECT_EQ(refusalWith([](Stream& s) { s.width = 60; }), PictureSize);
    EXPECT_EQ(refusalWith([](Stream& s) { s.width = s.height = 16384; }), PictureSize);
    EXPECT_EQ(refusalWith([](Stream& s) { s.width = 0; }), PictureSize);
    EXPECT_EQ(refusalWith([](Stream& s) { s.nalType = 12; }), UnknownSlice);
    EXPECT_EQ(refusalWith([](Stream& s) { s.nalType = 23, s.sliceType = 2, s.before = {}; }), UnknownSlice);
    EXPECT_EQ(refusalWith([](Stream& s) { s.temporalMvSps = true; }, {}, 1), None) << "on in the SPS alone";
    EXPECT_EQ(refusalWith([](Stream& s) { s.temporalMvSps = s.temporalMv = true; }), LongestRunNeeded);
    EXPECT_EQ(refusalWith([](Stream& s) { s.temporalMvSps = s.temporalMv = true; }, spaced, 5), None);
    EXPECT_EQ(refusalOf({}, spaced, 6), RunTooLong);
    EXPECT_EQ(refusalOf({}, {32767, 0}), RunTooLong);
    EXPECT_EQ(refusalOf({}, {32766, 0}, 32766), None);
    EXPECT_EQ(refusalOf({}, {300, 8}), OrderBits);
    EXPECT_EQ(refusalOf({}, {{}, 17}), OrderBits);
    EXPECT_EQ(refusalWith([](Stream& s) { s.pictureBuffer = 1; }, {}, 0, 1), PictureBuffer);
    // A run in the encoder's own 8 bits has no limit but a reference's reach, 2^15 pictures.
    EXPECT_EQ(refusalOf({}, {}, 32767), None);
    EXPECT_EQ(refusalOf({}, {}, 32768), RunTooLong);
    EXPECT_EQ(refusalOf({}, {}, 0, 32769), RunTooLong);
}

// Temporal motion prediction scales a vector by the ratio of two distances, and the scale is rounded and clipped, so it
// survives spacing only where the distances are equal.
TEST(HevcRepeats, SpacedPartsNeedEvenDistancesUnderTemporalMotionPrediction) {
    const auto refusal = [](uint32_t third, std::vector<int32_t> before, uint32_t longest, bool temporal) {
        Stream s;
        s.temporalMvSps = true;
        const Bytes key = s.key(), second = s.picture();
        s.temporalMv = temporal, s.order = third, s.before = std::move(before);
        Collected out;
        rewrite(out, {longest, 0}, {key, second, s.picture()}, {0, 0, 0});
        return out.writer.refusal();
    };
    EXPECT_EQ(refusal(2, {-1}, 300, true), HevcRefusal::None);
    EXPECT_EQ(refusal(3, {-2}, 300, true), HevcRefusal::UnevenMotion);
    EXPECT_EQ(refusal(3, {-2}, 0, true), HevcRefusal::None) << "nothing is spaced";
    EXPECT_EQ(refusal(3, {-2}, 300, false), HevcRefusal::None);
    EXPECT_EQ(refusal(2, {-2}, 300, true), HevcRefusal::None) << "a key frame has no motion to take";
}

TEST(HevcRepeats, ParameterSetsAreCheckedByThemselves) {
    const auto check = [](auto change, const HevcRepeatPart& part = {}) {
        Stream s;
        change(s);
        Bytes sets = s.sps();
        const Bytes p = s.pps();
        sets.insert(sets.end(), p.begin(), p.end());
        std::string why;
        const HevcRefusal alone = HevcRepeats::check(sets, part, &why);
        EXPECT_EQ(why.empty(), alone == HevcRefusal::None);
        EXPECT_EQ(HevcRepeats::check(s.key(), part), alone) << "in the first access unit";
        return alone;
    };
    EXPECT_EQ(check([](Stream&) {}), HevcRefusal::None);
    EXPECT_EQ(check([](Stream& s) { s.vui = s.timing = s.hrd = true; }), HevcRefusal::HrdParameters);
    EXPECT_EQ(check([](Stream& s) { s.tiles = true; }), HevcRefusal::Tiles);
    EXPECT_EQ(check([](Stream& s) { s.pictureBuffer = 1; }), HevcRefusal::PictureBuffer);
    EXPECT_EQ(check([](Stream& s) { s.longTerm = true, s.longTermSets = 1; }, {{}, 16}),
              HevcRefusal::LongTermReferences);
    EXPECT_EQ(HevcRepeats::check(Stream{}.sps()), HevcRefusal::MissingParameterSet);
    EXPECT_EQ(HevcRepeats::check(Stream{}.pps()), HevcRefusal::MissingParameterSet);
    EXPECT_EQ(HevcRepeats::check({}), HevcRefusal::AccessUnit);
    for (const std::string stream : kStreams)
        EXPECT_EQ(HevcRepeats::check(framesOf(stream)[0], partFor(stream)), HevcRefusal::None) << stream;
}

// A clean random access picture starts at any number, so a spaced one behind it can equal the encoder's: here
// 8190 * 9 + 2 * 9 is 8192 in 16 bits. The reference set must still be spaced.
TEST(HevcRepeats, ASpacedNumberThatMeetsTheEncodersIsStillRewritten) {
    Stream s;
    s.orderBits = 16;
    s.nalType = kCra, s.sliceType = 2, s.order = 8190, s.before = {};
    Bytes key = s.sps();
    for (const Bytes& b : {s.pps(), s.picture()}) key.insert(key.end(), b.begin(), b.end());
    s.nalType = kTrailR, s.sliceType = 1, s.order = 8192, s.before = {-2};
    const Bytes second = s.picture();
    Collected out;
    ASSERT_TRUE(rewrite(out, {8, 0}, {key, second}, {0, 0})) << out.writer.error();
    Failure failure;
    Sps sps;
    Pps pps;
    ASSERT_TRUE(parse(std::span<const uint8_t>(s.sps()).subspan(4), sps, failure));
    ASSERT_TRUE(parse(std::span<const uint8_t>(s.pps()).subspan(4), pps, failure));
    std::array<const Sps*, 16> spss{&sps};
    std::array<const Pps*, 64> ppss{&pps};
    SliceHeader h;
    ASSERT_TRUE(parse(std::span<const uint8_t>(out.units[1].bytes).subspan(4), {spss, ppss}, h, failure))
        << failure.what;
    EXPECT_EQ(h.orderLsb, 8192u);
    ASSERT_EQ(h.refs.nBefore, 1u);
    EXPECT_EQ(h.refs.before[0].delta, -18);
}

TEST(HevcRepeats, TimingInTheVideoParameterSetIsRefused) {
    const auto refusal = [](bool proportional, uint32_t hrd, const HevcRepeatPart& part) {
        Bytes key = Stream::unit(kVps, 0, 0, [&](BitWriter& w) {
            w.u(16, 0x0C01), w.u(16, 0xFFFF), w.u(32, 0), w.u(32, 0), w.u(32, 120);
            w.flag(true), w.ue(1), w.ue(0), w.ue(0), w.u(6, 0), w.ue(0), w.flag(true), w.u(32, 1), w.u(32, 60);
            w.flag(proportional);
            if (proportional) w.ue(0);
            w.ue(hrd), w.flag(false);
        }, false);
        const Bytes rest = Stream{}.key();
        key.insert(key.end(), rest.begin(), rest.end());
        Collected out;
        rewrite(out, part, {key}, {1});
        return out.writer.refusal();
    };
    EXPECT_EQ(refusal(false, 0, {300, 0}), HevcRefusal::None);
    EXPECT_EQ(refusal(true, 0, {}), HevcRefusal::None);
    EXPECT_EQ(refusal(true, 0, {300, 0}), HevcRefusal::OrderFollowsTime);
    EXPECT_EQ(refusal(false, 1, {}), HevcRefusal::HrdParameters);
}

// Repeats of a picture in a higher temporal layer do not carry the picture order on, so there a run is limited by half
// of what the field counts.
TEST(HevcRepeats, ARunInAHigherTemporalLayerNeedsTheWiderField) {
    const auto layered = [](Stream& s) { s.temporalId = 1; };
    EXPECT_EQ(refusalWith(layered, {}, 0, 127), HevcRefusal::None);
    EXPECT_EQ(refusalWith(layered, {}, 0, 128), HevcRefusal::OrderBits);
    EXPECT_EQ(refusalWith(layered, {{}, 16}, 0, 1000), HevcRefusal::None);
}

TEST(HevcRepeats, RefusesAccessUnitsThatAreNotOnePicture) {
    const Stream s;
    const Bytes key = s.key(), picture = s.picture();
    const auto refusal = [&](const std::vector<Bytes>& frames) {
        Collected out;
        rewrite(out, {}, {frames.begin(), frames.end()}, std::vector<uint32_t>(frames.size()));
        return out.writer.refusal();
    };
    const auto joined = [](std::initializer_list<Bytes> parts) {
        Bytes out;
        for (const Bytes& p : parts) out.insert(out.end(), p.begin(), p.end());
        return out;
    };
    const auto nal = [](uint8_t type) { return Bytes{0, 0, 0, 1, uint8_t(type << 1), 1, 0x50}; };
    EXPECT_EQ(refusal({key, picture}), HevcRefusal::None);
    EXPECT_EQ(refusal({joined({key, picture})}), HevcRefusal::AccessUnit);
    EXPECT_EQ(refusal({joined({key, s.pps()}), picture}), HevcRefusal::AccessUnit);
    EXPECT_EQ(refusal({joined({s.sps(), s.pps()}), picture}), HevcRefusal::AccessUnit);
    EXPECT_EQ(refusal({key, {}}), HevcRefusal::AccessUnit);
    EXPECT_EQ(refusal({key, {1, 2, 3}}), HevcRefusal::AccessUnit);
    EXPECT_EQ(refusal({key, joined({{7}, picture})}), HevcRefusal::Malformed);
    EXPECT_EQ(refusal({picture}), HevcRefusal::MissingParameterSet);
    EXPECT_EQ(refusal({joined({s.sps(), s.pps(), picture})}), HevcRefusal::NoKeyFrame);
    EXPECT_EQ(refusal({key, joined({picture, nal(kEos)})}), HevcRefusal::EndOfSequence);
    EXPECT_EQ(refusal({key, joined({picture, {0, 0, 1, kEob << 1, 1}})}), HevcRefusal::EndOfSequence);
    EXPECT_EQ(refusal({key, joined({nal(kAud), nal(39), picture, nal(kSuffixSei), nal(62)})}), HevcRefusal::None);
    // Each part stands alone: the parameter sets of the part before do not count.
    Collected out;
    ASSERT_TRUE(rewrite(out, {}, {key, picture}, {1, 1}));
    EXPECT_FALSE(rewrite(out, {}, {picture}, {0}));
    EXPECT_EQ(out.writer.refusal(), HevcRefusal::MissingParameterSet);
}

TEST(HevcRepeats, RefusesCallsOutOfOrder) {
    const Bytes key = Stream{}.key();
    HevcRepeats none([](const HevcAccessUnit&) { return true; });
    EXPECT_FALSE(none.frame(key, 0));
    EXPECT_EQ(none.refusal(), HevcRefusal::CallOrder);
    HevcRepeats early([](const HevcAccessUnit&) { return true; });
    EXPECT_TRUE(early.beginPart());
    EXPECT_FALSE(early.more(1)) << "there is no picture to repeat";
    EXPECT_EQ(early.refusal(), HevcRefusal::CallOrder);
    HevcRepeats twice([](const HevcAccessUnit&) { return true; });
    EXPECT_TRUE(twice.beginPart());
    EXPECT_FALSE(twice.beginPart());
    EXPECT_EQ(twice.refusal(), HevcRefusal::CallOrder);
}

TEST(HevcRepeats, ASkipSliceCoversWholeRowsOfBlocksAndIsNotFiltered) {
    Failure failure;
    Sps sps;
    Pps pps;
    const Bytes s = Stream{}.sps(), p = Stream{}.pps();
    ASSERT_TRUE(parse(std::span(s).subspan(4), sps, failure)) << failure.what;
    ASSERT_TRUE(parse(std::span(p).subspan(4), pps, failure)) << failure.what;
    ASSERT_EQ(sps.ctbs(), 16u);
    ASSERT_EQ(sps.ctbColumns(), 4u);
    SkipSlice slice;
    for (const CtbRegion region : {CtbRegion::whole(sps), CtbRegion{0, 0, 4, 1}, CtbRegion{0, 1, 4, 3}})
        EXPECT_TRUE(slice.build(sps, pps, region, sps.orderBits, failure)) << failure.what;
    const auto refused = [&](CtbRegion region) {
        failure = {};
        return !slice.build(sps, pps, region, sps.orderBits, failure) && failure.code == HevcRefusal::Region;
    };
    for (const CtbRegion region : {CtbRegion{0, 1, 4, 4}, CtbRegion{0, 0, 5, 4}, CtbRegion{1, 0, 4, 1}, CtbRegion{0, 1, 2, 1}, CtbRegion{0, 1, 4, 0}, CtbRegion{0, ~0u, 4, 2}})
        EXPECT_TRUE(refused(region)) << region.left << "," << region.top << " " << region.columns << "x" << region.rows;
    pps.filterAcrossSlices = true;
    EXPECT_TRUE(slice.build(sps, pps, CtbRegion::whole(sps), sps.orderBits, failure));
    EXPECT_TRUE(slice.build(sps, pps, {0, 1, 4, 1}, sps.orderBits, failure)) << failure.what;
    pps.filterAcrossSlices = false, pps.tiles = true;
    EXPECT_TRUE(slice.build(sps, pps, CtbRegion{2, 1, 2, 3}, sps.orderBits, failure)) << failure.what;
}

// ---------------------------------------------------------------- damaged input

// Bits flipped, bytes replaced, cut and repeated in the encoders' and the synthetic streams, mostly in the headers.
// Nothing may be read or written out of bounds (the sanitize build sees it), and what is accepted has every frame.
TEST(HevcRepeats, DamagedStreamsAreRefusedOrWhole) {
    std::mt19937_64 random(20261222);
    const auto below = [&](size_t n) { return size_t(random() % n); };
    size_t accepted = 0;
    std::map<HevcRefusal, size_t> refused;
    constexpr size_t kRounds = 40000;
    for (size_t round = 0; round < kRounds; ++round) {
        const Case& c = cases()[below(cases().size())];
        std::vector<Bytes> frames;
        std::vector<uint32_t> repeats;
        size_t want = 0;
        for (size_t i = 0; i < std::min<size_t>(c.frames.size(), 4); ++i) {
            const auto& in = c.frames[i].bytes;
            // The headers are at the front and behind the second slice's start code; a long tail only costs time.
            frames.emplace_back(in.begin(), in.begin() + ptrdiff_t(std::min<size_t>(in.size(), 4000)));
            repeats.push_back(std::min(c.frames[i].repeats, 3u));
            want += 1 + repeats.back();
        }
        for (size_t n = 1 + below(3); n; --n) {
            Bytes& b = frames[below(frames.size())];
            const size_t at = below(std::min<size_t>(b.size(), below(4) ? 160 : b.size()));
            switch (below(5)) {
                case 0: b.resize(at + 1); break;
                case 1: b[at] = uint8_t(random()); break;
                case 2: b.insert(b.begin() + ptrdiff_t(at), {0, 0, uint8_t(below(4))}); break;
                case 3: b.erase(b.begin() + ptrdiff_t(at)); break;
                default: b[at] ^= uint8_t(1u << below(8));
            }
            if (b.empty()) b = {0};
        }
        Collected out;
        if (rewrite(out, c.part, {frames.begin(), frames.end()}, repeats)) {
            ++accepted;
            EXPECT_EQ(out.units.size(), want);
        } else {
            ++refused[out.writer.refusal()];
            EXPECT_NE(out.writer.refusal(), HevcRefusal::None);
        }
    }
    EXPECT_GT(accepted, kRounds / 20);
    EXPECT_GT(refused[HevcRefusal::Malformed], kRounds / 20);
    EXPECT_GE(refused.size(), 12u) << "the damage reaches few of the checks";
}
