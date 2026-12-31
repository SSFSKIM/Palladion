#include "mp4.h"

#include "adts.h"
#include "hevc_syntax.h"
#include "mapped.h"
#include "palladion/media/process.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <functional>
#include <memory>
#include <utility>
#include <string_view>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

namespace palladion::media {

namespace {

constexpr uint32_t kSoundRate = 48000, kPacket = 1024;
constexpr uint32_t kMovieRate = kSoundRate;  // the file's own clock, which the edit lists and the length are in

bool fail(std::string* error, std::string why) {
    if (error) *error = std::move(why);
    return false;
}

using Bytes = std::span<const uint8_t>;

// work(i) for each i under n, on several threads.
void eachOf(size_t n, const std::function<void(size_t)>& work) {
    std::atomic<size_t> next{0};
    const auto run = [&] {
        for (size_t i; (i = next++) < n;) work(i);
    };
    std::vector<std::thread> threads;
    for (size_t t = std::min<size_t>({16, n, std::max(1u, std::thread::hardware_concurrency())}); t-- > 1;)
        threads.emplace_back(run);
    run();
    for (std::thread& t : threads) t.join();
}

struct Picture {
    uint32_t size = 0;    // in the file: its units, each behind its length in four bytes
    uint32_t units = 0;   // how many, of the chunk's
    bool key = false;
};
struct Chunk {
    Mapped file;
    size_t opening = 0;               // the bytes up to the end of its first picture
    std::vector<Bytes> sets;          // its opening parameter sets
    uint32_t buffer = 0;              // the most pictures their SPS has a decoder keep
    std::vector<Bytes> units;         // the pictures', the parameter sets left out: the index has them
    std::vector<Picture> pictures;
};

// What a unit is, in either codec: what this file asks of it (H.265 7.3.1.2, 7.3.6.1; H.264 7.3.1, 7.3.3).
struct Unit {
    size_t header = 2;    // its bytes
    bool set = false;     // of parameters
    bool slice = false, key = false;
    bool behind = false;  // of the picture before it
    bool end = false;     // of a sequence or a stream: a header alone
};
Unit unitOf(uint8_t first, Codec codec) {
    if (codec == Codec::H264) {
        const int type = first & 0x1f;
        return {.header = 1, .set = type == 7 || type == 8, .slice = type >= 1 && type <= 5, .key = type == 5, .behind = type == 10 || type == 11,
                .end = type == 10 || type == 11};
    }
    using namespace hevc;
    const uint8_t type = nalType(first);
    const bool end = type == kEos || type == kEob;
    return {.set = type == kVps || type == kSps || type == kPps, .slice = isSlice(type), .key = isKeyFrame(type),
            .behind = type == kSuffixSei || end, .end = end};
}

// The next start code's 0 0 1 at or after `from`; the end without one.
size_t startCode(Bytes b, size_t from) {
    size_t i = from + 2;
    while (i < b.size()) {
        if (b[i] > 1) i += 3;
        else if (b[i] == 0) ++i;
        else if (b[i - 1] == 0 && b[i - 2] == 0) return i - 2;
        else i += 3;
    }
    return b.size();
}

// The pictures of a chunk, by its slices that begin one. Empty when it reads well.
std::string read(const std::string& name, Codec codec, Chunk& c) {
    c.file = Mapped(name);
    const Bytes b = c.file.bytes();
    if (b.empty()) return "chunk " + name + " cannot be read";
    Picture now;
    bool sliced = false;  // `now` has a slice
    const auto close = [&](size_t at) {
        if (!sliced) return;
        if (c.pictures.empty()) c.opening = at;
        c.pictures.push_back(std::exchange(now, {}));
        sliced = false;
    };
    for (size_t code = startCode(b, 0); code < b.size();) {
        const size_t next = startCode(b, code + 3);
        size_t end = next;
        while (end > code + 3 && b[end - 1] == 0) --end;  // a unit never ends in a zero byte: those are the next code's
        const Bytes unit = b.subspan(code + 3, end - code - 3);
        const size_t at = std::exchange(code, next);
        const Unit is = unitOf(unit.empty() ? 0 : unit[0], codec);
        if (unit.size() < is.header + !is.end)
            return "chunk " + name + " cannot be read: a unit of " + std::to_string(unit.size()) + " bytes";
        // What comes before a picture's first slice is that picture's; a suffix message and an end are the last one's.
        // In both codecs the header's next bit is 1 where a slice is the picture's first.
        const bool begins = is.slice ? (unit[is.header] & 0x80) != 0 : !is.behind;
        if (begins) close(at);
        if (is.set) {
            const auto known = [&] {
                return std::ranges::any_of(c.sets, [&](Bytes s) { return std::ranges::equal(s, unit); });
            };
            if (c.pictures.empty()) c.sets.push_back(unit);
            else if (!known()) return "chunk " + name + " changes its parameter sets after its first picture";
            continue;
        }
        if (is.slice) {
            if (!sliced && !begins) return "chunk " + name + " cannot be read: a picture without its first slice";
            sliced = true;
            now.key |= is.key;
            if (c.pictures.empty() && (!now.key || c.sets.empty()))
                return "chunk " + name + " cannot be read: it does not open with parameter sets and a key frame (" + media::name(codec) + ")";
        }
        c.units.push_back(unit);
        now.size += uint32_t(unit.size()) + 4;
        ++now.units;
    }
    close(b.size());
    return c.pictures.empty() ? "chunk " + name + " cannot be read: it has no picture" : std::string();
}

// The parameter sets apart from how many pictures a decoder keeps, which two Macs' encoders state differently for the same
// stream (11 on an M1 Max, 5 on an M4) and no slice depends on: the video states the most of any chunk.
std::vector<std::vector<uint8_t>> meaning(Chunk& c, Codec codec) {
    std::vector<std::vector<uint8_t>> out;
    for (const Bytes set : c.sets) {
        out.emplace_back();
        const uint32_t kept = codec == Codec::Hevc ? hevc::withPictureBuffer(set, 1, out.back()) : 0;
        if (!kept) out.back().assign(set.begin(), set.end());
        if (kept && hevc::nalType(set[0]) == hevc::kSps) c.buffer = std::max(c.buffer, kept);  // the one a decoder goes by
    }
    return out;
}

// Boxes, each one's length written when it ends.
class Boxes {
public:
    std::vector<uint8_t> bytes;
    void u8(uint32_t v) { bytes.push_back(uint8_t(v)); }
    void u16(uint32_t v) { u8(v >> 8), u8(v); }
    void u32(uint64_t v) { u16(uint32_t(v >> 16)), u16(uint32_t(v)); }
    void u64(uint64_t v) { u32(v >> 32), u32(v); }
    void zeros(size_t n) { bytes.insert(bytes.end(), n, 0); }
    void text(std::string_view s) { bytes.insert(bytes.end(), s.begin(), s.end()); }
    void all(Bytes b) { bytes.insert(bytes.end(), b.begin(), b.end()); }
    template <class Body>
    void box(const char* type, const Body& body) {
        const size_t at = bytes.size();
        u32(0), text({type, 4});
        body();
        const uint32_t n = uint32_t(bytes.size() - at);
        for (int i = 0; i < 4; ++i) bytes[at + size_t(i)] = uint8_t(n >> (24 - 8 * i));
    }
    // One with a version and flags.
    template <class Body>
    void full(const char* type, uint32_t versionAndFlags, const Body& body) {
        box(type, [&] { u32(versionAndFlags), body(); });
    }
};

uint32_t be32(Bytes b, size_t at) { return uint32_t(b[at]) << 24 | uint32_t(b[at + 1]) << 16 | uint32_t(b[at + 2]) << 8 | b[at + 3]; }

// The first box of `type` in `b`, which begins with one; without its header. Empty when it has none.
Bytes boxIn(Bytes b, std::string_view type) {
    while (b.size() >= 8) {
        const size_t n = be32(b, 0);
        if (n < 8 || n > b.size()) break;
        if (std::memcmp(b.data() + 4, type.data(), 4) == 0) return b.subspan(8, n - 8);
        b = b.subspan(n);
    }
    return {};
}

// How an .mp4 describes these pictures ("hvc1" or "avc1": the parameter sets once, there, the form Apple's players take; and
// the colour tags, in HEVC's sets too, whatever the encoder wrote): what ffmpeg writes for the first picture alone.
bool describe(const Chunk& first, const Mp4Request& q, std::vector<uint8_t>* entry, std::string* error) {
    const bool hevc = q.codec == Codec::Hevc;
    const char* const form = hevc ? "hvc1" : "avc1";
    std::vector<std::string> args = {"-hide_banner", "-nostats", "-loglevel", "error", "-y", "-xerror", "-f", name(q.codec), "-i",
                                     "pipe:0", "-c:v", "copy"};
    if (hevc) args.insert(args.end(), {"-bsf:v", hevcMetadataFilter(videoTags(q.output_transform, q.bits))});
    for (const std::string& a : ffmpegTagArgs(videoTags(q.output_transform, q.bits))) args.push_back(a);
    for (const char* a : {"-tag:v:0", form, "-f", "mp4"}) args.push_back(a);
    args.push_back("file:" + q.head);
    std::string why;
    const std::unique_ptr<ChildProcess> child = ChildProcess::start(q.ffmpeg, args, &why);
    if (!child) return fail(error, "ffmpeg cannot be started: " + why);
    const Bytes opening = first.file.bytes().first(first.opening);
    child->write({opening.begin(), opening.end()});
    if (!child->close()) return fail(error, "joining the video failed: " + child->diagnostics());
    const Mapped file(q.head);
    Bytes b = file.bytes();
    for (const char* type : {"moov", "trak", "mdia", "minf", "stbl", "stsd"}) b = boxIn(b, type);
    if (b.size() > 16) b = b.subspan(8);  // the version and the count; one entry
    if (b.size() < 86 || be32(b, 0) != b.size() || std::memcmp(b.data() + 4, form, 4) != 0)
        return fail(error, "joining the video failed: ffmpeg's description of a picture is not one this writer knows");
    // Behind 86 bytes, boxes: all but the bit rate, which is the one picture's, and the display's two, which are written here.
    entry->assign(b.begin(), b.begin() + 86);
    for (Bytes rest = b.subspan(86); rest.size() >= 8;) {
        const size_t n = be32(rest, 0);
        if (n < 8 || n > rest.size()) return fail(error, "joining the video failed: a damaged description of a picture");
        const std::string_view type(reinterpret_cast<const char*>(rest.data()) + 4, 4);
        if (type != "btrt" && type != "mdcv" && type != "clli") entry->insert(entry->end(), rest.begin(), rest.begin() + long(n));
        rest = rest.subspan(n);
    }
    if (q.output_transform == ir::OutputTransform::Pq) {
        Boxes o;
        o.box("mdcv", [&] { o.all(kMasteringDisplay); });
        o.box("clli", [&] { o.all(kLightLevel); });
        entry->insert(entry->end(), o.bytes.begin(), o.bytes.end());
    }
    for (int i = 0; i < 4; ++i) (*entry)[size_t(i)] = uint8_t(entry->size() >> (24 - 8 * i));
    return true;
}

// Where the file's pictures and packets lie: runs of one track by turns, half a second each, so that a player reads on.
struct Run {
    size_t first = 0, count = 0;  // pictures or packets
    uint64_t bytes = 0;
    uint64_t at = 0;              // from the first run's start
    bool sound = false;
};

struct Track {
    std::vector<uint32_t> sizes;
    std::vector<uint32_t> keys;    // numbers from 1; every one when it is sound
    std::vector<const Run*> runs;
};

uint64_t rounded(uint64_t n, uint64_t per, uint64_t to) { return uint64_t((__uint128_t(n) * to + per / 2) / per); }

void offsets(Boxes& o, const Track& t, uint64_t base, bool wide) {
    o.full("stsc", 0, [&] {
        const size_t count = o.bytes.size();
        o.u32(0);
        uint32_t entries = 0;
        for (size_t i = 0; i < t.runs.size(); ++i)
            if (!i || t.runs[i]->count != t.runs[i - 1]->count) o.u32(i + 1), o.u32(t.runs[i]->count), o.u32(1), ++entries;
        for (int i = 0; i < 4; ++i) o.bytes[count + size_t(i)] = uint8_t(entries >> (24 - 8 * i));
    });
    o.full("stsz", 0, [&] {
        o.u32(0), o.u32(t.sizes.size());
        for (const uint32_t s : t.sizes) o.u32(s);
    });
    o.full(wide ? "co64" : "stco", 0, [&] {
        o.u32(t.runs.size());
        for (const Run* r : t.runs) wide ? o.u64(base + r->at) : o.u32(base + r->at);
    });
}

void trackHeader(Boxes& o, uint32_t id, uint64_t length, bool sound, uint32_t width, uint32_t height, uint64_t skipped) {
    o.full("tkhd", 3, [&] {  // enabled, in the movie
        o.zeros(8), o.u32(id), o.zeros(4), o.u32(length), o.zeros(8);
        o.u16(0), o.u16(sound ? 1 : 0), o.u16(sound ? 0x0100 : 0), o.u16(0);
        for (const uint32_t m : {0x10000u, 0u, 0u, 0u, 0x10000u, 0u, 0u, 0u, 0x40000000u}) o.u32(m);
        o.u32(uint64_t(width) << 16), o.u32(uint64_t(height) << 16);
    });
    o.box("edts", [&] { o.full("elst", 0, [&] { o.u32(1), o.u32(length), o.u32(skipped), o.u32(0x10000); }); });
}

void mediaHeader(Boxes& o, uint32_t rate, uint64_t length, const char* kind, const char* name) {
    o.full("mdhd", 0, [&] { o.zeros(8), o.u32(rate), o.u32(length), o.u16(0x55c4), o.u16(0); });  // no language
    o.full("hdlr", 0, [&] { o.zeros(4), o.text(kind), o.zeros(12), o.text(name), o.u8(0); });
}

void inThisFile(Boxes& o) {
    o.box("dinf", [&] { o.full("dref", 0, [&] { o.u32(1), o.full("url ", 1, [] {}); }); });
}

// AAC-LC, 48 kHz, two channels.
void soundEntry(Boxes& o) {
    o.box("mp4a", [&] {
        o.zeros(6), o.u16(1), o.zeros(8), o.u16(2), o.u16(16), o.zeros(4), o.u32(uint64_t(kSoundRate) << 16);
        o.full("esds", 0, [&] {
            o.u8(3), o.u8(25), o.u16(2), o.u8(0);                                 // the stream: track 2
            o.u8(4), o.u8(17), o.u8(0x40), o.u8(0x15), o.zeros(3), o.zeros(8);    // MPEG-4 audio; no rates stated
            o.u8(5), o.u8(2), o.u8(0x11), o.u8(0x90);                             // the codec's own setup
            o.u8(6), o.u8(1), o.u8(2);
        });
    });
}

std::vector<uint8_t> index(const Mp4Request& q, Bytes entry, const Track& video, const Track& sound, uint64_t base, bool wide) {
    Boxes o;
    o.box("ftyp", [&] { o.text("isom"), o.u32(512), o.text("isomiso2mp41"); });
    const uint64_t shown = rounded(q.frames * q.rate.den, q.rate.num, kMovieRate);
    const uint64_t heard = sound.sizes.empty() ? 0 : q.soundSamples;
    o.box("moov", [&] {
        o.full("mvhd", 0, [&] {
            o.zeros(8), o.u32(kMovieRate), o.u32(std::max(shown, heard)), o.u32(0x10000), o.u16(0x0100), o.zeros(10);
            for (const uint32_t m : {0x10000u, 0u, 0u, 0u, 0x10000u, 0u, 0u, 0u, 0x40000000u}) o.u32(m);
            o.zeros(24), o.u32(sound.sizes.empty() ? 2 : 3);
        });
        o.box("trak", [&] {
            const uint32_t width = uint32_t(entry[32]) << 8 | entry[33], height = uint32_t(entry[34]) << 8 | entry[35];
            trackHeader(o, 1, shown, false, width, height, 0);
            o.box("mdia", [&] {
                mediaHeader(o, q.rate.num, q.frames * q.rate.den, "vide", "VideoHandler");
                o.box("minf", [&] {
                    o.full("vmhd", 1, [&] { o.zeros(8); });
                    inThisFile(o);
                    o.box("stbl", [&] {
                        o.full("stsd", 0, [&] { o.u32(1), o.all(entry); });
                        o.full("stts", 0, [&] { o.u32(1), o.u32(q.frames), o.u32(q.rate.den); });
                        o.full("stss", 0, [&] {
                            o.u32(video.keys.size());
                            for (const uint32_t k : video.keys) o.u32(k);
                        });
                        offsets(o, video, base, wide);
                    });
                });
            });
        });
        if (sound.sizes.empty()) return;
        o.box("trak", [&] {
            // The first packet's half is before the track: passed over.
            trackHeader(o, 2, heard, true, 0, 0, kPacket);
            o.box("mdia", [&] {
                mediaHeader(o, kSoundRate, heard + kPacket, "soun", "SoundHandler");
                o.box("minf", [&] {
                    o.full("smhd", 0, [&] { o.zeros(4); });
                    inThisFile(o);
                    o.box("stbl", [&] {
                        o.full("stsd", 0, [&] { o.u32(1), soundEntry(o); });
                        // The last packet ends with the track.
                        const uint64_t before = sound.sizes.size() - 1;
                        o.full("stts", 0, [&] { o.u32(2), o.u32(before), o.u32(kPacket), o.u32(1), o.u32(heard + kPacket - before * kPacket); });
                        offsets(o, sound, base, wide);
                        // A packet is heard whole once the one before it was decoded.
                        o.full("sgpd", 1u << 24, [&] { o.text("roll"), o.u32(2), o.u32(1), o.u16(0xffff); });
                        o.full("sbgp", 0, [&] { o.text("roll"), o.u32(1), o.u32(sound.sizes.size()), o.u32(1); });
                    });
                });
            });
        });
    });
    return std::move(o.bytes);
}

class Output {
public:
    explicit Output(const std::string& name) : fd_(::open(name.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666)) {}
    ~Output() {
        if (fd_ >= 0) ::close(fd_);
    }
    // Errno's, or 0.
    int write(Bytes b, uint64_t at) {
        while (fd_ >= 0 && !b.empty()) {
            const ssize_t n = ::pwrite(fd_, b.data(), b.size(), off_t(at));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return n ? errno : EIO;
            b = b.subspan(size_t(n)), at += uint64_t(n);
        }
        return fd_ < 0 ? EBADF : 0;
    }
    // Its place on the disk, before the first byte. ext4 otherwise writes a file out while it is renamed over another one,
    // which took 0.3 s for 80 MB. Where it cannot be had the writes find that out.
    void reserve([[maybe_unused]] uint64_t bytes) {
#ifdef __linux__
        if (fd_ >= 0) (void)::fallocate(fd_, 0, 0, off_t(bytes));
#endif
    }
    int close() { return ::close(std::exchange(fd_, -1)) == 0 ? 0 : errno; }
    bool open() const { return fd_ >= 0; }

private:
    int fd_;
};

}  // namespace

bool writeMp4(const Mp4Request& q, std::string* error) {
    std::vector<Chunk> chunks(q.chunks.size());
    std::vector<std::string> wrong(chunks.size() + 1);
    std::vector<uint8_t> entry;
    // The first chunk alone: ffmpeg describes its first picture while the others are read.
    if (std::string why = read(q.chunks[0], q.codec, chunks[0]); !why.empty()) return fail(error, why);
    std::thread described([&] {
        if (std::string why; !describe(chunks[0], q, &entry, &why)) wrong.back() = why;
    });
    Adts aac;
    eachOf(chunks.size(), [&](size_t i) {
        if (i) wrong[i] = read(q.chunks[i], q.codec, chunks[i]);
        else if (!q.sound.empty() && !aac.read(q.sound)) wrong[0] = "the sound " + q.sound + " is not AAC in ADTS";
    });
    described.join();
    for (const std::string& why : wrong)
        if (!why.empty()) return fail(error, why);
    const std::vector<std::vector<uint8_t>> all = meaning(chunks[0], q.codec);
    size_t widest = 0;
    for (size_t i = 1; i < chunks.size(); ++i) {
        if (meaning(chunks[i], q.codec) != all)
            return fail(error, "chunk " + q.chunks[i] + " was encoded with other parameters than " + q.chunks[0] +
                                   ", so they cannot be joined without encoding again");
        if (chunks[i].buffer > chunks[widest].buffer) widest = i;
    }
    if (widest && !describe(chunks[widest], q, &entry, error)) return false;

    Track video, sound;
    struct Place {
        const Chunk* chunk;
        size_t unit, units;  // the first, and how many
    };
    std::vector<Place> places;
    for (const Chunk& c : chunks) {
        size_t unit = 0;
        for (const Picture& p : c.pictures) {
            places.push_back({&c, unit, p.units});
            unit += p.units;
            video.sizes.push_back(p.size);
            if (p.key) video.keys.push_back(uint32_t(places.size()));
        }
    }
    if (places.size() != q.frames)
        return fail(error, "the assembled file has " + std::to_string(places.size()) + " frames, not " + std::to_string(q.frames));
    if (!q.sound.empty()) {
        const uint64_t packets = (q.soundSamples + kPacket - 1) / kPacket + 1;
        const auto setup = [&](size_t i) { return uint8_t(aac.bytes[i]); };
        // LC, 48 kHz, two channels.
        if (aac.frames() != packets || (setup(2) & 0xfd) != 0x4c || (setup(3) & 0xc0) != 0x80)
            return fail(error, "the sound has " + std::to_string(aac.frames()) + " packets, not the " + std::to_string(packets) + " of " +
                                   std::to_string(q.soundSamples) + " samples in stereo");
        for (size_t i = 0; i < aac.frames(); ++i) sound.sizes.push_back(uint32_t(aac.frame(i).size() - Adts::kHeader));
    }
    // The tables' lengths are of 32 bits.
    if (__uint128_t(q.frames) * q.rate.den * kMovieRate / q.rate.num > UINT32_MAX || q.frames > UINT32_MAX / q.rate.den ||
        q.soundSamples > UINT32_MAX - kPacket)
        return fail(error, "a video of this length does not fit an .mp4 of this writer's");

    std::vector<Run> runs;
    const size_t pictures = std::max<size_t>(1, q.rate.num / q.rate.den / 2);
    size_t packet = 0;
    for (size_t f = 0; f < places.size(); f += pictures) {
        const size_t end = std::min(places.size(), f + pictures);
        runs.push_back({.first = f, .count = end - f});
        // The packets heard by the end of these pictures; behind the last ones, all that are left.
        const uint64_t until = rounded(end * q.rate.den, q.rate.num, kSoundRate);
        const size_t to = end == places.size() ? sound.sizes.size() : std::min<size_t>(sound.sizes.size(), until / kPacket + 1);
        if (to > packet) runs.push_back({.first = packet, .count = to - packet, .sound = true});
        packet = std::max(packet, to);
    }
    uint64_t bytes = 0;
    for (Run& r : runs) {
        Track& t = r.sound ? sound : video;
        for (size_t i = r.first; i < r.first + r.count; ++i) r.bytes += t.sizes[i];
        r.at = bytes;
        bytes += r.bytes;
        t.runs.push_back(&r);
    }
    // The index is as long wherever the runs begin, which is behind it and the 16 bytes that open what follows.
    const bool wide = bytes > UINT32_MAX - (uint64_t(1) << 30);
    const uint64_t base = index(q, entry, video, sound, 0, wide).size() + 16;
    if (!wide && base + bytes > UINT32_MAX) return fail(error, "a video with this large an index does not fit an .mp4 of this writer's");
    Boxes front;
    front.bytes = index(q, entry, video, sound, base, wide);
    front.u32(1), front.text("mdat"), front.u64(bytes + 16);

    Output out(q.output);
    if (!out.open()) return fail(error, "cannot write " + q.output + ": " + std::strerror(errno));
    out.reserve(base + bytes);
    std::atomic<int> failed{out.write(front.bytes, 0)};
    eachOf(runs.size(), [&](size_t i) {
        const Run& r = runs[i];
        if (failed) return;
        std::vector<uint8_t> b(r.bytes);
        uint8_t* to = b.data();
        const auto put = [&](const void* from, size_t n) { std::memcpy(to, from, n), to += n; };
        for (size_t k = r.first; k < r.first + r.count; ++k) {
            if (r.sound) {
                const std::string_view p = aac.frame(k).substr(Adts::kHeader);
                put(p.data(), p.size());
                continue;
            }
            const Place& p = places[k];
            for (size_t u = p.unit; u < p.unit + p.units; ++u) {
                const Bytes unit = p.chunk->units[u];
                const uint32_t n = uint32_t(unit.size());
                const uint8_t length[4] = {uint8_t(n >> 24), uint8_t(n >> 16), uint8_t(n >> 8), uint8_t(n)};
                put(length, 4), put(unit.data(), unit.size());
            }
        }
        if (const int e = out.write(b, base + r.at)) failed = e;
    });
    if (const int e = out.close(); e && !failed) failed = e;
    if (failed) return fail(error, "writing " + q.output + ": " + std::strerror(failed));
    return true;
}

}  // namespace palladion::media
