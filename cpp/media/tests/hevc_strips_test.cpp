// The writer that makes one HEVC picture of strips: its pictures decoded with the pinned ffmpeg against each strip's own
// stream (tests/hevc_strips/make.py says what the data is), alone and through the repeat writer, what it refuses, and
// damaged input.
#include "hevc_decode.h"
#include "palladion/media/hevc_messages.h"
#include "palladion/media/hevc_repeats.h"
#include "palladion/media/hevc_strips.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <sstream>

using namespace palladion::media;
namespace ir = palladion::ir;

namespace {

using Bytes = std::vector<uint8_t>;
using View = std::span<const uint8_t>;

struct Stream {
    uint32_t top = 0, rows = 0;
    Bytes bytes;
    std::vector<View> pictures;  // access units
    View sets() const {          // the first picture's parameter sets
        size_t at = 0;
        while (bytes[at] || bytes[at + 1] || bytes[at + 2] || bytes[at + 3] != 1 || (bytes[at + 4] >> 1 & 63) - 32u < 3) ++at;
        return View(bytes).first(at);
    }
    std::string crop() const { return "crop=iw:" + std::to_string(rows) + ":0:" + std::to_string(top); }
};

struct Video {
    Stream whole, strips[3], plain;  // plain: the second strip without constrained pictures
    struct Picture {
        bool key = false;
        bool coded[3] = {};
    };
    std::vector<Picture> pictures;
};

// Every stream here has one slice a picture.
std::vector<View> accessUnits(View b) {
    std::vector<View> out;
    size_t from = 0;
    bool slice = false;
    for (size_t at = 0; at + 4 < b.size(); ++at) {
        if (b[at] || b[at + 1] || b[at + 2] || b[at + 3] != 1) continue;
        if (slice) out.push_back(b.subspan(from, at - from)), from = at;
        slice = (b[at + 4] >> 1 & 63) < 32;
    }
    out.push_back(b.subspan(from));
    return out;
}

const Video& video() {
    static const Video v = [] {
        Video out;
        const std::string path = std::string(PLD_HEVC_STRIPS_DATA) + "/strips-360p";
        std::ifstream text(path + ".txt"), data(path + ".hevc", std::ios::binary);
        std::string line, word;
        size_t strip = 0;
        while (std::getline(text, line)) {
            std::istringstream in(line);
            in >> word;
            if (word == "stream") {
                size_t bytes = 0;
                in >> word;
                Stream& s = word == "whole" ? out.whole : word == "plain" ? out.plain : out.strips[strip++];
                in >> s.top >> s.rows >> bytes;
                s.bytes.resize(bytes);
                data.read(reinterpret_cast<char*>(s.bytes.data()), std::streamsize(bytes));
                s.pictures = accessUnits(s.bytes);
            } else {
                Video::Picture& p = out.pictures.emplace_back();
                in >> p.key;
                for (bool& c : p.coded) in >> c;
            }
        }
        EXPECT_TRUE(data) << path;
        return out;
    }();
    return v;
}

std::unique_ptr<HevcStrips> writer(std::string* why = nullptr) {
    const Video& v = video();
    std::vector<uint32_t> rows;
    std::vector<View> sets;
    for (const Stream& s : v.strips) rows.push_back(s.rows), sets.push_back(s.sets());
    std::string text;
    auto w = HevcStrips::create(v.whole.sets(), rows, &text);
    if (w && !(text = w->open(sets)).empty()) w = nullptr;
    if (why) *why = text;
    else EXPECT_TRUE(w) << text;
    return w;
}

// The video with the pictures from one key frame to the next either whole or of strips.
struct Joined {
    std::vector<Bytes> pictures;
    std::vector<size_t> last[3];  // for each picture, each strip's own picture that it shows; whole pictures: unused
};
Joined join(HevcStrips& w, std::vector<bool> inStrips, const Stream* second = nullptr) {
    const Video& v = video();
    Joined out;
    size_t part = 0, next[3] = {};
    for (size_t n = 0; n < v.pictures.size(); ++n) {
        const auto& p = v.pictures[n];
        if (n && p.key) ++part;
        View strips[3];
        for (size_t i = 0; i < 3; ++i) {
            const Stream& from = i == 1 && second ? *second : v.strips[i];
            if (p.coded[i]) strips[i] = from.pictures[next[i]++];
            out.last[i].push_back(next[i] - 1);
        }
        const View made = inStrips[part] ? w.picture(strips) : w.whole(v.whole.pictures[n]);
        EXPECT_FALSE(made.empty()) << "picture " << n << ": " << w.error();
        out.pictures.emplace_back(made.begin(), made.end());
    }
    return out;
}
Bytes flat(const std::vector<Bytes>& pictures) {
    Bytes out;
    for (const Bytes& p : pictures) out.insert(out.end(), p.begin(), p.end());
    return out;
}

}  // namespace

TEST(HevcStrips, EveryStripShowsItsOwnSessionsLastPicture) {
    const auto w = writer();
    ASSERT_TRUE(w);
    const Joined j = join(*w, {true, true});
    const Bytes stream = flat(j.pictures);
    for (size_t i = 0; i < 3; ++i) {
        const Stream& s = video().strips[i];
        const auto want = decodedMd5(s.bytes, "a strip's stream"), got = decodedMd5(stream, "joined", s.crop());
        ASSERT_EQ(want.size(), s.pictures.size());
        ASSERT_EQ(got.size(), j.pictures.size());
        for (size_t n = 0; n < got.size(); ++n) EXPECT_EQ(got[n], want[j.last[i][n]]) << "strip " << i << ", picture " << n;
    }
    // Picture 9 encodes nothing, and three slices say so.
    EXPECT_LT(j.pictures[9].size(), 60u);
}

// What the test above would show of a session whose motion crosses its strip's edge.
TEST(HevcStrips, AStripThatIsNotConstrainedDecodesToOtherPixels) {
    const auto w = writer();
    ASSERT_TRUE(w);
    const Joined j = join(*w, {true, true}, &video().plain);
    const auto want = decodedMd5(video().plain.bytes, "plain"), got = decodedMd5(flat(j.pictures), "joined", video().plain.crop());
    size_t wrong = 0;
    for (size_t n = 0; n < got.size(); ++n) wrong += got[n] != want[j.last[1][n]];
    EXPECT_GT(wrong, 0u);
}

TEST(HevcStrips, PartsOfWholePicturesAndOfStripsAreOneStream) {
    const Video& v = video();
    const auto whole = decodedMd5(v.whole.bytes, "whole");
    for (const std::vector<bool>& parts : {std::vector{false, true}, std::vector{true, false}, std::vector{false, false}}) {
        SCOPED_TRACE(std::string(parts[0] ? "strips" : "whole") + ", " + (parts[1] ? "strips" : "whole"));
        const auto w = writer();
        ASSERT_TRUE(w);
        const Joined j = join(*w, parts);
        // Held runs on top, as the sink writes them.
        std::vector<Bytes> written;
        std::vector<size_t> shows;
        HevcRepeats repeats([&](const HevcAccessUnit& u) {
            u.appendTo(written.emplace_back());
            return true;
        });
        ASSERT_TRUE(repeats.beginPart());
        for (size_t n = 0; n < j.pictures.size(); ++n) {
            const uint32_t held = n % 5 == 2 ? 300 : n % 3 == 0;
            ASSERT_TRUE(repeats.frame(j.pictures[n], held)) << n << ": " << repeats.error();
            shows.insert(shows.end(), held + 1, n);
        }
        ASSERT_TRUE(repeats.endPart()) << repeats.error();
        const Bytes stream = flat(written);
        const auto all = decodedMd5(stream, "written");
        std::vector<std::string> strips[3], own[3];
        for (size_t i = 0; i < 3; ++i) {
            strips[i] = decodedMd5(stream, "written", v.strips[i].crop());
            own[i] = decodedMd5(v.strips[i].bytes, "a strip's stream");
        }
        ASSERT_EQ(all.size(), shows.size());
        for (size_t at = 0; at < all.size(); ++at) {
            const size_t n = shows[at];
            if (parts[n >= 14]) {
                for (size_t i = 0; i < 3; ++i) ASSERT_EQ(strips[i][at], own[i][j.last[i][n]]) << "strip " << i << ", picture " << n;
            } else {
                ASSERT_EQ(all[at], whole[n]) << "picture " << n;
            }
        }
    }
}

TEST(HevcStrips, EveryKeyFrameStatesTheSameSetsAndWholePicturesAreNotTouched) {
    const Video& v = video();
    const auto w = writer();
    ASSERT_TRUE(w);
    const View sets = w->parameterSets();
    size_t numbers[4] = {}, at = 0;
    for (; at + 4 < sets.size(); ++at)
        if (!sets[at] && !sets[at + 1] && !sets[at + 2] && sets[at + 3] == 1) ++numbers[std::min((sets[at + 4] >> 1) - 32, 3)];
    EXPECT_EQ(std::vector(numbers, numbers + 4), (std::vector<size_t>{1, 1, 2, 0}));
    EXPECT_EQ(HevcRepeats::check(sets), HevcRefusal::None);
    // The strips' picture parameters are their sessions' own, under another number.
    EXPECT_TRUE(std::ranges::equal(HevcStrips::create(v.whole.sets(), std::vector{128u, 128u, 104u})->parameterSets(), sets));
    for (const bool strips : {false, true}) {
        const Joined j = join(*writer(), {strips, !strips});
        for (size_t n = 0; n < j.pictures.size(); ++n) {
            const Bytes& p = j.pictures[n];
            if (v.pictures[n].key) {
                ASSERT_GT(p.size(), sets.size());
                EXPECT_TRUE(std::ranges::equal(View(p).first(sets.size()), sets)) << "picture " << n;
            } else if (strips == (n >= 14)) {
                EXPECT_TRUE(std::ranges::equal(p, v.whole.pictures[n])) << "picture " << n;
            }
        }
    }
    EXPECT_EQ(w->whole(v.whole.pictures[1]).data(), v.whole.pictures[1].data()) << "copied";
}

// The messages of a PQ stream stand once in each key frame, whether it is whole or of strips and through the repeats, and
// change no picture. Put into the sessions' own streams they would be lost with the strips, or be there twice.
TEST(HevcStrips, MessagesStandOnceInEachKeyFrame) {
    // Type 39: 24 bytes of message 137 and 4 of 144, with the bytes that keep start codes out.
    const Bytes unit = {0,    0,    0,    1,    0x4e, 0x01, 137,  24,   0x33, 0xc2, 0x86, 0xc4, 0x1d, 0x4c, 0x0b, 0xb8, 0x84, 0xd0, 0x3e, 0x80, 0x3d, 0x13,
                        0x40, 0x42, 0x00, 0x98, 0x96, 0x80, 0x00, 0x00, 0x03, 0x00, 0x01, 144,  4,    0x00, 0x00, 0x03, 0x00, 0x00, 0x80};
    const auto messages = [&](const Bytes& picture) {
        size_t n = 0, units = 0;
        for (auto at = picture.begin(); (at = std::search(at, picture.end(), unit.begin(), unit.end())) != picture.end(); ++at) ++n;
        for (size_t at = 0; at + 3 < picture.size(); ++at) units += !picture[at] && !picture[at + 1] && picture[at + 2] == 1 && (picture[at + 3] >> 1 & 63) == 39;
        EXPECT_EQ(units, n);
        return n;
    };
    const Video& v = video();
    for (const std::vector<bool>& parts : {std::vector{false, true}, std::vector{true, false}}) {
        const auto w = writer();
        ASSERT_TRUE(w);
        const Joined j = join(*w, parts);
        std::vector<Bytes> written;
        std::vector<size_t> want;
        HevcRepeats repeats([&](const HevcAccessUnit& u) {
            u.appendTo(written.emplace_back());
            return true;
        });
        ASSERT_TRUE(repeats.beginPart());
        for (size_t n = 0; n < j.pictures.size(); ++n) {
            Bytes told;
            EXPECT_FALSE(withDisplayMessages(ir::OutputTransform::DisplayP3, j.pictures[n], told));
            ASSERT_EQ(withDisplayMessages(ir::OutputTransform::Pq, j.pictures[n], told), v.pictures[n].key) << n;
            const uint32_t held = n % 3 == 0;
            ASSERT_TRUE(repeats.frame(v.pictures[n].key ? told : j.pictures[n], held)) << n << ": " << repeats.error();
            want.push_back(v.pictures[n].key);
            want.insert(want.end(), held, 0);
        }
        ASSERT_TRUE(repeats.endPart()) << repeats.error();
        std::vector<size_t> got;
        for (const Bytes& p : written) got.push_back(messages(p));
        EXPECT_EQ(got, want);
        std::vector<std::string> pictures;
        const auto plain = decodedMd5(flat(j.pictures), "without");
        for (size_t n = 0; n < plain.size(); ++n) pictures.insert(pictures.end(), n % 3 == 0 ? 2 : 1, plain[n]);
        EXPECT_EQ(decodedMd5(flat(written), "with"), pictures);
    }
    // The writer passes on what else stands before a whole picture, and of a strip's stream only its slices.
    Bytes key[4];
    View strips[3];
    for (size_t i = 0; i < 3; ++i) {
        ASSERT_TRUE(withDisplayMessages(ir::OutputTransform::Pq, v.strips[i].pictures[0], key[i]));
        strips[i] = key[i];
    }
    ASSERT_TRUE(withDisplayMessages(ir::OutputTransform::Pq, v.whole.pictures[0], key[3]));
    const auto w = writer();
    ASSERT_TRUE(w);
    const View whole = w->whole(key[3]);
    EXPECT_EQ(messages({whole.begin(), whole.end()}), 1u) << w->error();
    const View joined = w->picture(strips);
    EXPECT_FALSE(joined.empty()) << w->error();
    EXPECT_EQ(messages({joined.begin(), joined.end()}), 0u);
}

TEST(HevcStrips, RefusesByName) {
    const Video& v = video();
    const View key[3] = {v.strips[0].pictures[0], v.strips[1].pictures[0], v.strips[2].pictures[0]};
    const View next[3] = {v.strips[0].pictures[1], v.strips[1].pictures[1], {}};
    const View some[3] = {key[0], key[1], {}}, mixed[3] = {key[0], next[1], key[2]}, two[2] = {key[0], key[1]},
               late[3] = {v.strips[0].pictures[2], v.strips[1].pictures[2], {}};
    const auto refusal = [&](std::initializer_list<std::span<const View>> pictures, bool wholeFirst = false, bool wholeLast = false) {
        const auto w = writer();
        if (wholeFirst) EXPECT_FALSE(w->whole(v.whole.pictures[0]).empty());
        bool ok = true;
        for (const auto& p : pictures) ok = !w->picture(p).empty();
        if (wholeLast) ok = !w->whole(v.whole.pictures[1]).empty();
        EXPECT_EQ(ok, w->refusal() == HevcRefusal::None);
        EXPECT_EQ(ok, w->error().empty());
        if (!ok) EXPECT_TRUE(w->picture(key).empty()) << "went on after a refusal";
        return w->refusal();
    };
    using enum HevcRefusal;
    EXPECT_EQ(refusal({key, next}), None);
    EXPECT_EQ(refusal({key}, true), None);
    EXPECT_EQ(refusal({next}), NoKeyFrame);
    EXPECT_EQ(refusal({some}), NoKeyFrame);
    EXPECT_EQ(refusal({mixed}), NoKeyFrame);
    EXPECT_EQ(refusal({next}, true), NoKeyFrame) << "strips after whole pictures";
    EXPECT_EQ(refusal({key}, false, true), NoKeyFrame) << "whole pictures after strips";
    EXPECT_EQ(refusal({two}), Strips);
    EXPECT_EQ(refusal({key, late}), MissingReference) << "a strip's picture was left out";
    EXPECT_EQ(refusal({key, next, late}), None);
    EXPECT_EQ(refusal({v.strips[0].pictures}), Strips);

    const View whole = v.whole.sets();
    const auto cut = [&](std::vector<uint32_t> rows, View sets) {
        std::string why;
        const auto w = HevcStrips::create(sets, rows, &why);
        EXPECT_EQ(why.empty(), bool(w));
        return why;
    };
    const auto says = [](const std::string& why, const char* what) { return why.find(what) != std::string::npos; };
    EXPECT_EQ(cut({128, 128, 104}, whole), "");
    EXPECT_EQ(cut({32, 328}, whole), "");
    for (const std::vector<uint32_t>& rows : {std::vector{128u, 128u}, {128, 104, 128}, {360, 0}, {128, 232, 104}, {128, 128, 136}, {384, 32}})
        EXPECT_TRUE(says(cut(rows, whole), "not whole rows")) << rows[0] << " " << rows[1] << cut(rows, whole);
    EXPECT_TRUE(says(cut({360}, whole), "two or more"));
    EXPECT_TRUE(says(cut({128, 128, 104}, whole.first(40)), "states no"));

    // Sessions that are not this picture's leave the writer to whole pictures.
    const auto w = HevcStrips::create(whole, std::vector{128u, 128u, 104u});
    ASSERT_TRUE(w);
    const View a = v.strips[0].sets(), b = v.strips[1].sets(), c = v.strips[2].sets();
    Bytes pps(b.begin(), b.end());
    pps[pps.size() - 5] ^= 1;   // sign data hiding
    EXPECT_TRUE(says(w->open(std::vector{a, b}), "2 sessions for 3"));
    EXPECT_TRUE(says(w->open(std::vector{a, whole, c}), "strip 1's session has pictures of 640x384 and not 640x128"));
    EXPECT_TRUE(says(w->open(std::vector{a, View(pps), c}), "strip 1's picture parameters")) << w->open(std::vector{a, View(pps), c});
    size_t other = 0;
    for (size_t at = b.size() - 30; at < b.size() - 11; ++at) {  // the last 19 bytes of the SPS, all behind the size
        Bytes sps(b.begin(), b.end());
        sps[at] ^= 0x10;
        const std::string why = w->open(std::vector{a, View(sps), c});
        EXPECT_NE(why, "") << at;
        other += says(why, "strip 1's sequence parameters");
    }
    EXPECT_GT(other, 3u);
    EXPECT_FALSE(w->whole(v.whole.pictures[0]).empty());
    EXPECT_EQ(w->open(std::vector{a, b, c}), "");
    EXPECT_FALSE(w->picture(key).empty()) << w->error();
    const auto early = HevcStrips::create(whole, std::vector{128u, 128u, 104u});
    EXPECT_TRUE(early->picture(key).empty());
    EXPECT_EQ(early->refusal(), CallOrder);
}

// Nothing may be read or written out of bounds (the sanitize build sees it).
TEST(HevcStrips, DamagedStreamsAreRefusedOrWhole) {
    const Video& v = video();
    std::mt19937_64 random(20261222);
    const auto below = [&](size_t n) { return size_t(random() % n); };
    size_t accepted = 0;
    std::map<HevcRefusal, size_t> refused;
    for (size_t round = 0; round < 20000; ++round) {
        const auto w = writer();
        const size_t bad = below(8), part = below(3);
        size_t next[3] = {};
        bool ok = true;
        for (size_t n = 0; ok && n < 8; ++n) {
            Bytes held[3];
            View strips[3];
            for (size_t i = 0; i < 3; ++i) {
                if (!v.pictures[n].coded[i]) continue;
                const View in = v.strips[i].pictures[next[i]++];
                held[i].assign(in.begin(), in.begin() + ptrdiff_t(std::min<size_t>(in.size(), 300)));
                if (n == bad && i == part) {
                    const size_t at = below(std::min<size_t>(held[i].size(), n ? 24 : 160));
                    if (below(3)) held[i][at] ^= uint8_t(1u << below(8));
                    else if (below(2)) held[i].resize(at + 1);
                    else held[i].insert(held[i].begin() + ptrdiff_t(at), uint8_t(below(4)));
                }
                const auto exact = held[i].size();
                held[i].shrink_to_fit();
                strips[i] = {held[i].data(), exact};
            }
            ok = !w->picture(strips).empty();
        }
        ok ? ++accepted : ++refused[w->refusal()];
        EXPECT_EQ(ok, w->error().empty());
    }
    EXPECT_GT(accepted, 1000u);
    EXPECT_GE(refused.size(), 5u) << "the damage reaches few of the checks";
}
