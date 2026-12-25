// The writer that makes one HEVC picture of cells: its pictures decoded with the pinned ffmpeg against each cell's own
// stream (tests/hevc_cells/make.py says what the data is), alone and through the repeat writer, what it refuses, and
// damaged input.
#include "hevc_decode.h"
#include "palladion/media/hevc_messages.h"
#include "palladion/media/hevc_repeats.h"
#include "palladion/media/hevc_cells.h"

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
    HevcCell at;
    Bytes bytes;
    std::vector<View> pictures;  // access units
    View sets() const {          // the first picture's parameter sets
        size_t at = 0;
        while (bytes[at] || bytes[at + 1] || bytes[at + 2] || bytes[at + 3] != 1 || (bytes[at + 4] >> 1 & 63) - 32u < 3) ++at;
        return View(bytes).first(at);
    }
    std::string crop() const {
        return "crop=" + std::to_string(at.width) + ":" + std::to_string(at.height) + ":" + std::to_string(at.left) + ":" + std::to_string(at.top);
    }
};

struct Video {
    Stream whole, plain;  // plain: the second cell of the first part without constrained pictures
    struct Part {
        std::vector<Stream> cells;
        std::vector<HevcCell> places() const {
            std::vector<HevcCell> out;
            for (const Stream& s : cells) out.push_back(s.at);
            return out;
        }
    } parts[2];
    struct Picture {
        bool key = false;
        size_t part = 0;
        std::vector<bool> coded;
    };
    std::vector<Picture> pictures;
};
constexpr size_t kSecond = 14;                  // the second part's first picture
constexpr uint32_t kCuts[] = {256, 320, 384};  // the first part's is the last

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
        const std::string path = std::string(PLD_HEVC_CELLS_DATA) + "/cells-360p";
        std::ifstream text(path + ".txt"), data(path + ".hevc", std::ios::binary);
        std::string line, word;
        size_t part = 0;
        while (std::getline(text, line)) {
            std::istringstream in(line);
            in >> word;
            if (word == "stream") {
                size_t bytes = 0;
                in >> word;
                Stream& s = word == "whole" ? out.whole : word == "plain" ? out.plain : out.parts[size_t(word[5] - '0')].cells.emplace_back();
                in >> s.at.left >> s.at.top >> s.at.width >> s.at.height >> bytes;
                s.bytes.resize(bytes);
                data.read(reinterpret_cast<char*>(s.bytes.data()), std::streamsize(bytes));
            } else {
                Video::Picture& p = out.pictures.emplace_back();
                in >> p.key;
                part += p.key && out.pictures.size() > 1;
                p.part = part;
                for (bool c; in >> c;) p.coded.push_back(c);
            }
        }
        EXPECT_TRUE(data) << path;
        EXPECT_EQ(out.pictures.at(kSecond).part, 1u);
        for (Stream* s : {&out.whole, &out.plain}) s->pictures = accessUnits(s->bytes);
        for (Video::Part& p : out.parts)
            for (Stream& s : p.cells) s.pictures = accessUnits(s.bytes);
        return out;
    }();
    return v;
}

std::unique_ptr<HevcCells> writer(bool across = false) {
    std::string why;
    auto w = HevcCells::create(video().whole.sets(), kCuts, across, &why);
    EXPECT_TRUE(w) << why;
    return w;
}

// The video with each part either whole or of its cells.
struct Joined {
    std::vector<Bytes> pictures;
    std::vector<std::vector<size_t>> last;  // for each picture, each cell's own picture that it shows; whole pictures: unused
};
Joined join(HevcCells& w, std::vector<bool> inCells, const Stream* second = nullptr) {
    const Video& v = video();
    Joined out;
    std::vector<size_t> next;
    for (size_t n = 0; n < v.pictures.size(); ++n) {
        const auto& p = v.pictures[n];
        const Video::Part& part = v.parts[p.part];
        if (p.key) next.assign(part.cells.size(), 0);
        std::vector<View> coded(part.cells.size());
        std::vector<size_t>& last = out.last.emplace_back();
        for (size_t i = 0; i < coded.size(); ++i) {
            const Stream& from = !p.part && i == 1 && second ? *second : part.cells[i];
            if (p.coded[i]) coded[i] = from.pictures[next[i]++];
            last.push_back(next[i] - 1);
        }
        const View made = inCells[p.part] ? w.picture(part.places(), coded) : w.whole(v.whole.pictures[n]);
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

TEST(HevcCells, EveryCellShowsItsOwnSessionsLastPicture) {
    const Video& v = video();
    const auto w = writer();
    ASSERT_TRUE(w);
    const Joined j = join(*w, {true, true});
    const Bytes stream = flat(j.pictures);
    for (size_t part = 0; part < 2; ++part)
        for (size_t i = 0; i < v.parts[part].cells.size(); ++i) {
            const Stream& s = v.parts[part].cells[i];
            const auto want = decodedMd5(s.bytes, "a cell's stream"), got = decodedMd5(stream, "joined", s.crop());
            ASSERT_EQ(want.size(), s.pictures.size());
            ASSERT_EQ(got.size(), j.pictures.size());
            for (size_t n = part ? kSecond : 0; n < (part ? got.size() : kSecond); ++n)
                EXPECT_EQ(got[n], want[j.last[n][i]]) << "part " << part << ", cell " << i << ", picture " << n;
        }
    // Picture 9 encodes nothing, and four slices say so.
    EXPECT_LT(j.pictures[9].size(), 80u);
}

// What the test above would show of a session whose motion crosses its cell's edge.
TEST(HevcCells, ACellThatIsNotConstrainedDecodesToOtherPixels) {
    const auto w = writer();
    ASSERT_TRUE(w);
    const Joined j = join(*w, {true, true}, &video().plain);
    const auto want = decodedMd5(video().plain.bytes, "plain"), got = decodedMd5(flat(j.pictures), "joined", video().plain.crop());
    size_t wrong = 0;
    for (size_t n = 0; n < kSecond; ++n) wrong += got[n] != want[j.last[n][1]];
    EXPECT_GT(wrong, 0u);
}

// Where the decoder filters across the cells' edges, a key frame changes there and nowhere else, up to five pixels from an
// edge. What moves takes such pixels along, and they stay near what they were (here at a quantizer of 32, over fast motion). A part of whole pictures is what it was.
TEST(HevcCells, TheEdgesAreFilteredWhereTheStreamAsksForIt) {
    const Video& v = video();
    const int width = int(v.whole.at.width), height = int(v.whole.at.height);
    const auto pictures = [&](bool across, std::vector<bool> parts) {
        const auto w = writer(across);
        return decodedGrey(flat(join(*w, parts).pictures));
    };
    const Bytes apart = pictures(false, {true, true}), joined = pictures(true, {true, true});
    const size_t one = size_t(width) * size_t(height);
    ASSERT_EQ(apart.size(), one * v.pictures.size());
    ASSERT_EQ(joined.size(), apart.size());
    for (size_t n = 0; n < v.pictures.size(); ++n) {
        const auto& cells = v.parts[v.pictures[n].part].cells;
        size_t changed = 0;
        int most = 0;
        double squares = 0;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                const size_t i = n * one + size_t(y) * size_t(width) + size_t(x);
                const int by = std::abs(int(apart[i]) - int(joined[i]));
                if (!by) continue;
                ++changed, most = std::max(most, by), squares += by * by;
                if (!v.pictures[n].key) continue;
                int near = 99;
                for (const Stream& s : cells)
                    if (const int l = int(s.at.left), t = int(s.at.top), r = l + int(s.at.width), b = t + int(s.at.height); x >= l && x < r && y >= t && y < b)
                        near = std::min({l ? x - l : 99, t ? y - t : 99, r < width ? r - 1 - x : 99, b < height ? b - 1 - y : 99});
                ASSERT_LT(near, 5) << "picture " << n << " at " << x << "," << y;
            }
        if (v.pictures[n].key) EXPECT_GT(changed, 100u) << "picture " << n;
        EXPECT_LE(most, v.pictures[n].key ? 5 : 24) << "picture " << n;
        EXPECT_LT(squares, 9. * double(std::max<size_t>(changed, 1))) << "picture " << n;
    }
    EXPECT_EQ(pictures(true, {false, false}), pictures(false, {false, false}));
}

TEST(HevcCells, PartsOfWholePicturesAndOfCellsAreOneStream) {
    const Video& v = video();
    const auto whole = decodedMd5(v.whole.bytes, "whole");
    for (const std::vector<bool>& parts : {std::vector{false, true}, std::vector{true, false}, std::vector{false, false}, std::vector{true, true}}) {
        SCOPED_TRACE(std::string(parts[0] ? "cells" : "whole") + ", " + (parts[1] ? "cells" : "whole"));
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
        ASSERT_EQ(all.size(), shows.size());
        for (size_t part = 0; part < 2; ++part) {
            const auto mine = [&](size_t n) { return v.pictures[n].part == part; };
            if (!parts[part]) {
                for (size_t at = 0; at < all.size(); ++at)
                    if (mine(shows[at])) ASSERT_EQ(all[at], whole[shows[at]]) << "picture " << shows[at];
                continue;
            }
            for (size_t i = 0; i < v.parts[part].cells.size(); ++i) {
                const Stream& s = v.parts[part].cells[i];
                const auto got = decodedMd5(stream, "written", s.crop()), own = decodedMd5(s.bytes, "a cell's stream");
                for (size_t at = 0; at < all.size(); ++at)
                    if (const size_t n = shows[at]; mine(n)) ASSERT_EQ(got[at], own[j.last[n][i]]) << "cell " << i << ", picture " << n;
            }
        }
    }
}

TEST(HevcCells, EveryKeyFrameStatesTheSameSetsAndWholePicturesAreNotTouched) {
    const Video& v = video();
    const auto w = writer();
    ASSERT_TRUE(w);
    const View sets = w->parameterSets();
    size_t numbers[4] = {}, at = 0;
    for (; at + 4 < sets.size(); ++at)
        if (!sets[at] && !sets[at + 1] && !sets[at + 2] && sets[at + 3] == 1) ++numbers[std::min((sets[at + 4] >> 1) - 32, 3)];
    EXPECT_EQ(std::vector(numbers, numbers + 4), (std::vector<size_t>{1, 1, 5, 0}));
    EXPECT_EQ(HevcRepeats::check(sets), HevcRefusal::None);
    for (const bool cells : {false, true}) {
        const Joined j = join(*writer(), {cells, !cells});
        for (size_t n = 0; n < j.pictures.size(); ++n) {
            const Bytes& p = j.pictures[n];
            if (v.pictures[n].key) {
                ASSERT_GT(p.size(), sets.size());
                EXPECT_TRUE(std::ranges::equal(View(p).first(sets.size()), sets)) << "picture " << n;
            } else if (cells == (n >= kSecond)) {
                EXPECT_TRUE(std::ranges::equal(p, v.whole.pictures[n])) << "picture " << n;
            }
        }
    }
    EXPECT_EQ(w->whole(v.whole.pictures[1]).data(), v.whole.pictures[1].data()) << "copied";
}

// The messages of a PQ stream stand once in each key frame, whether it is whole or of cells and through the repeats, and
// change no picture. Put into the sessions' own streams they would be lost with the cells, or be there twice.
TEST(HevcCells, MessagesStandOnceInEachKeyFrame) {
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
    // The writer passes on what else stands before a whole picture, and of a cell's stream only its slices.
    const Video::Part& part = v.parts[0];
    std::vector<Bytes> key(part.cells.size() + 1);
    std::vector<View> cells;
    for (size_t i = 0; i < part.cells.size(); ++i) {
        ASSERT_TRUE(withDisplayMessages(ir::OutputTransform::Pq, part.cells[i].pictures[0], key[i]));
        cells.push_back(key[i]);
    }
    ASSERT_TRUE(withDisplayMessages(ir::OutputTransform::Pq, v.whole.pictures[0], key.back()));
    const auto w = writer();
    ASSERT_TRUE(w);
    const View whole = w->whole(key.back());
    EXPECT_EQ(messages({whole.begin(), whole.end()}), 1u) << w->error();
    const View joined = w->picture(part.places(), cells);
    EXPECT_FALSE(joined.empty()) << w->error();
    EXPECT_EQ(messages({joined.begin(), joined.end()}), 0u);
}

TEST(HevcCells, RefusesByName) {
    const Video& v = video();
    const auto& c = v.parts[1].cells;  // three rows
    const std::vector<HevcCell> rows = v.parts[1].places(), four = v.parts[0].places();
    using Views = std::vector<View>;
    const Views key = {c[0].pictures[0], c[1].pictures[0], c[2].pictures[0]}, next = {c[0].pictures[1], {}, c[2].pictures[1]},
                some = {key[0], key[1], {}}, mixed = {key[0], key[1], next[2]}, two = {key[0], key[1]},
                late = {c[0].pictures[2], {}, c[2].pictures[2]}, none(3);
    Views tiles;
    for (const Stream& s : v.parts[0].cells) tiles.push_back(s.pictures[0]);
    struct Given {
        const std::vector<HevcCell>& at;
        const Views& pictures;
    };
    const auto refusal = [&](std::initializer_list<Given> pictures, bool wholeFirst = false, bool wholeLast = false) {
        const auto w = writer();
        if (wholeFirst) EXPECT_FALSE(w->whole(v.whole.pictures[0]).empty());
        bool ok = true;
        for (const auto& p : pictures) ok = !w->picture(p.at, p.pictures).empty();
        if (wholeLast) ok = !w->whole(v.whole.pictures[1]).empty();
        EXPECT_EQ(ok, w->refusal() == HevcRefusal::None);
        EXPECT_EQ(ok, w->error().empty());
        if (!ok) EXPECT_TRUE(w->picture(rows, key).empty()) << "went on after a refusal";
        return w->refusal();
    };
    using enum HevcRefusal;
    EXPECT_EQ(refusal({{rows, key}, {rows, next}}), None);
    EXPECT_EQ(refusal({{rows, key}}, true), None);
    EXPECT_EQ(refusal({{rows, next}}), NoKeyFrame);
    EXPECT_EQ(refusal({{rows, none}}), NoKeyFrame);
    EXPECT_EQ(refusal({{rows, some}}), NoKeyFrame);
    EXPECT_EQ(refusal({{rows, mixed}}), NoKeyFrame);
    EXPECT_EQ(refusal({{rows, next}}, true), NoKeyFrame) << "cells after whole pictures";
    EXPECT_EQ(refusal({{rows, key}}, false, true), NoKeyFrame) << "whole pictures after cells";
    EXPECT_EQ(refusal({{rows, two}}), Cells);
    EXPECT_EQ(refusal({{rows, key}, {rows, late}}), MissingReference) << "a cell's picture was left out";
    EXPECT_EQ(refusal({{rows, key}, {rows, next}, {rows, late}}), None);
    EXPECT_EQ(refusal({{rows, key}, {four, tiles}, {rows, key}}), None) << "other cells at a key frame";
    std::vector<HevcCell> moved = rows;
    moved[0].height = 96, moved[1].top = 96, moved[1].height = 160;
    EXPECT_EQ(refusal({{rows, key}, {moved, next}}), NoKeyFrame) << "other cells without one";
    EXPECT_EQ(refusal({{moved, key}}), Cells) << "another size than its session's";

    const auto says = [](const std::string& why, const char* what) { return why.find(what) != std::string::npos; };
    const auto cells = [&](std::vector<HevcCell> at) {
        const auto w = writer();
        EXPECT_TRUE(w->picture(at, Views(at.size(), key[0])).empty());
        return w->error();
    };
    EXPECT_TRUE(says(cells({}), "neither as wide")) << cells({});
    EXPECT_TRUE(says(cells({{0, 0, 288, 360}, {288, 0, 352, 360}}), "nor as one of its cuts"));
    EXPECT_TRUE(says(cells({{0, 0, 640, 128}}), "the picture goes on"));
    EXPECT_TRUE(says(cells({{0, 0, 384, 360}}), "the picture goes on"));
    EXPECT_TRUE(says(cells({{0, 0, 640, 360}, {0, 360, 640, 32}}), "does not lie where"));
    EXPECT_TRUE(says(cells({{0, 0, 640, 128}, {0, 160, 640, 200}}), "does not lie where"));
    EXPECT_TRUE(says(cells({{0, 0, 384, 128}, {384, 0, 256, 360}}), "does not lie where"));
    EXPECT_TRUE(says(cells({{0, 0, 384, 360}, {384, 0, 224, 360}}), "does not lie where"));
    EXPECT_TRUE(says(cells({{0, 0, 384, 360}, {384, 0, 256, 128}}), "the picture goes on"));
    EXPECT_TRUE(says(cells({{0, 0, 640, 120}, {0, 120, 640, 240}}), "not whole rows"));
    EXPECT_TRUE(says(cells({{0, 0, 640, 0}, {0, 0, 640, 360}}), "not whole rows"));
    EXPECT_TRUE(says(cells({{0, 0, 640, 416}}), "not whole rows"));
    EXPECT_TRUE(says(cells({{0, 0, 640, 360}}), "has pictures of 640x128 and not 640x"));

    const View whole = v.whole.sets();
    const auto cut = [&](std::vector<uint32_t> at, View sets) {
        std::string why;
        const auto w = HevcCells::create(sets, at, false, &why);
        EXPECT_EQ(why.empty(), bool(w));
        return why;
    };
    EXPECT_EQ(cut({}, whole), "");
    for (const std::vector<uint32_t>& at : {std::vector{224u}, {400}, {416}, {640}, {320, 256}, {320, 320}, {0}})
        EXPECT_TRUE(says(cut(at, whole), "a cut at")) << at[0] << cut(at, whole);
    EXPECT_TRUE(says(cut({320}, whole.first(40)), "states no"));

    // A session that cannot give this picture's cells is known before its first one.
    const auto w = writer();
    const View b = c[1].sets();
    EXPECT_EQ(w->takes(b), "");
    EXPECT_EQ(w->takes(v.parts[0].cells[2].sets()), "") << "of another size";
    EXPECT_TRUE(says(w->takes(whole), "filtered across its edges"));
    Bytes pps(b.begin(), b.end());
    pps[pps.size() - 5] ^= 1;  // sign data hiding
    EXPECT_TRUE(says(w->takes(pps), "picture parameters")) << w->takes(pps);
    size_t other = 0;
    for (size_t at = b.size() - 30; at < b.size() - 11; ++at) {  // the last 19 bytes of the SPS, all behind the size
        Bytes sps(b.begin(), b.end());
        sps[at] ^= 0x10;
        const std::string why = w->takes(sps);
        EXPECT_NE(why, "") << at;
        other += says(why, "sequence parameters");
    }
    EXPECT_GT(other, 3u);
    EXPECT_EQ(w->error(), "") << "asking refuses nothing";
    EXPECT_FALSE(w->whole(v.whole.pictures[0]).empty());
    EXPECT_FALSE(w->picture(rows, key).empty()) << w->error();
}

// Nothing may be read or written out of bounds (the sanitize build sees it).
TEST(HevcCells, DamagedStreamsAreRefusedOrWhole) {
    const Video& v = video();
    const Video::Part& cells = v.parts[0];
    const std::vector<HevcCell> places = cells.places();
    std::mt19937_64 random(20261222);
    const auto below = [&](size_t n) { return size_t(random() % n); };
    size_t accepted = 0;
    std::map<HevcRefusal, size_t> refused;
    for (size_t round = 0; round < 20000; ++round) {
        const auto w = writer();
        const size_t bad = below(8), part = below(places.size());
        std::vector<size_t> next(places.size());
        bool ok = true;
        for (size_t n = 0; ok && n < 8; ++n) {
            std::vector<Bytes> held(places.size());
            std::vector<View> coded(places.size());
            for (size_t i = 0; i < places.size(); ++i) {
                if (!v.pictures[n].coded[i]) continue;
                const View in = cells.cells[i].pictures[next[i]++];
                held[i].assign(in.begin(), in.begin() + ptrdiff_t(std::min<size_t>(in.size(), 300)));
                if (n == bad && i == part) {
                    const size_t at = below(std::min<size_t>(held[i].size(), n ? 24 : 160));
                    if (below(3)) held[i][at] ^= uint8_t(1u << below(8));
                    else if (below(2)) held[i].resize(at + 1);
                    else held[i].insert(held[i].begin() + ptrdiff_t(at), uint8_t(below(4)));
                }
                const auto exact = held[i].size();
                held[i].shrink_to_fit();
                coded[i] = {held[i].data(), exact};
            }
            ok = !w->picture(places, coded).empty();
        }
        ok ? ++accepted : ++refused[w->refusal()];
        EXPECT_EQ(ok, w->error().empty());
    }
    EXPECT_GT(accepted, 1000u);
    EXPECT_GE(refused.size(), 5u) << "the damage reaches few of the checks";
}
