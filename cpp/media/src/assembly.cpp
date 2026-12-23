#include "palladion/media/assembly.h"

#include "adts.h"
#include "loudness.h"
#include "mapped.h"
#include "mp4.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <span>
#include <string_view>
#include <thread>

namespace palladion::media {

namespace fs = std::filesystem;

namespace {

constexpr int64_t kFlicksPerSample = kFlicksPerSecond / kMixRate;  // 14700, exact

int64_t sampleOf(int64_t flicks) { return (flicks + kFlicksPerSample / 2) / kFlicksPerSample; }

bool fail(std::string* error, std::string why) {
    if (error) *error = std::move(why);
    return false;
}

std::string lastLines(const std::string& s) { return s.size() <= 2000 ? s : s.substr(s.size() - 2000); }

// A sound at the mix's rate, in one channel or two: a file's bytes in place, or ffmpeg's.
struct Pcm {
    Mapped file;
    std::string piped;
    const char* data = nullptr;
    size_t frames = 0;
    uint32_t channels = 1;

    float operator()(size_t frame, uint32_t channel) const {
        float v;
        std::memcpy(&v, data + (frame * channels + channel) * 4, 4);
        return v;
    }
};

// Finds the samples in a WAV of the mix's own form (32-bit floats at 48 kHz, one channel or two). On a pipe its sizes are
// unknown, so the data runs to the end.
bool findSamples(std::string_view b, Pcm* out) {
    if (b.size() < 12 || b.compare(0, 4, "RIFF") || b.compare(8, 4, "WAVE")) return false;
    const auto le = [&](size_t at, int bytes) {
        uint32_t v = 0;
        for (int i = bytes; i-- > 0;) v = v << 8 | static_cast<unsigned char>(b[at + size_t(i)]);
        return v;
    };
    out->channels = 0;
    for (size_t at = 12; at + 8 <= b.size();) {
        const uint32_t size = le(at + 4, 4);
        if (b.compare(at, 4, "fmt ") == 0 && at + 24 <= b.size()) {
            if (le(at + 8, 2) == 3 && le(at + 12, 4) == kMixRate && le(at + 22, 2) == 32) out->channels = le(at + 10, 2);
        } else if (b.compare(at, 4, "data") == 0) {
            if (out->channels != 1 && out->channels != 2) return false;
            out->data = b.data() + at + 8;
            out->frames = std::min<size_t>(b.size() - at - 8, size) / (4 * out->channels);
            return true;
        }
        at += 8 + size_t(size) + (size & 1);
    }
    return false;
}

std::vector<std::string> decodeArgs(const std::string& file, const std::string& to) {
    return {"-hide_banner", "-nostats", "-loglevel", "error", "-xerror", "-y", "-i", "file:" + file, "-map", "0:a:0", "-af",
            "aresample=48000,aformat=sample_fmts=flt:channel_layouts=mono|stereo", "-c:a", "pcm_f32le", "-f", "wav", "-bitexact", to};
}

bool decode(const std::string& ffmpeg, const Stem& stem, Pcm* out, std::string* error) {
    out->file = Mapped(stem.file);
    const std::span<const uint8_t> own = out->file.bytes();
    if (findSamples({reinterpret_cast<const char*>(own.data()), own.size()}, out)) return true;
    const std::string name = stem.name.empty() ? stem.file : stem.name;
    RunResult r = run(ffmpeg, decodeArgs(stem.file, "pipe:1"));
    if (r.status != 0) return fail(error, "the sound of " + name + " cannot be decoded: " + lastLines(r.err));
    out->piped = std::move(r.out);
    return findSamples(out->piped, out) || fail(error, "the sound of " + name + " came back in a form this reader does not know");
}

// A name beside `out` for a file while it is written, removed again unless it was renamed away.
struct Temporary {
    fs::path path;
    explicit Temporary(const fs::path& out, const char* extension) {
        std::random_device rd;
        char b[20];
        std::snprintf(b, sizeof b, "%08x%08x", rd(), rd());
        path = out.parent_path() / ("." + out.stem().string() + "." + b + ".tmp" + extension);
    }
    ~Temporary() {
        std::error_code e;
        fs::remove(path, e);
    }
    Temporary(const Temporary&) = delete;
    Temporary& operator=(const Temporary&) = delete;
};

// Runs ffmpeg with `bytes` on its standard input.
bool feed(const std::string& ffmpeg, const std::vector<std::string>& args, std::span<const uint8_t> bytes,
          std::string* error) {
    std::string why;
    std::unique_ptr<ChildProcess> child = ChildProcess::start(ffmpeg, args, &why);
    if (!child) return fail(error, "ffmpeg cannot be started: " + why);
    constexpr size_t kStep = size_t(1) << 20;
    for (size_t i = 0; i < bytes.size(); i += kStep) {
        const auto part = bytes.subspan(i, std::min(kStep, bytes.size() - i));
        if (!child->write({part.begin(), part.end()})) break;  // close() says why
    }
    return child->close() || fail(error, "encoding the sound failed: " + child->diagnostics());
}

// The codec, the picture size and the codec parameters of a chunk's video, as one line: a joined file states them once,
// so chunks that differ in any would decode wrongly with no error.
RunResult parametersOf(const std::string& ffprobe, const std::string& file) {
    return run(ffprobe, {"-v", "error", "-select_streams", "v:0", "-show_data_hash", "sha256", "-show_entries",
                         "stream=codec_name,width,height,pix_fmt,extradata_hash", "-of", "csv=p=0", "file:" + file});
}

bool sameParameters(const AssemblyRequest& q, std::string* error) {
    std::vector<RunResult> r(q.chunks.size());
    std::atomic<size_t> next{0};
    std::vector<std::thread> threads;
    for (size_t t = std::min<size_t>({8, q.chunks.size(), std::max(1u, std::thread::hardware_concurrency())}); t-- > 0;)
        threads.emplace_back([&] {
            for (size_t i; (i = next++) < q.chunks.size();) r[i] = parametersOf(q.ffprobe, q.chunks[i]);
        });
    for (std::thread& t : threads) t.join();
    for (size_t i = 0; i < r.size(); ++i) {
        if (r[i].status != 0 || r[i].out.empty())
            return fail(error, "chunk " + q.chunks[i] + " cannot be read: " + lastLines(r[i].err));
        if (r[i].out != r[0].out)
            return fail(error, "chunk " + q.chunks[i] + " was encoded with other parameters than " + q.chunks[0] +
                                   ", so they cannot be joined without encoding again");
    }
    return true;
}

// Reads back the Matroska file that ffmpeg wrote: every frame at n / rate, and the sound as long as it was mixed.
bool check(const AssemblyRequest& q, const std::string& file, std::string* error) {
    const RunResult v = run(q.ffprobe, {"-v", "error", "-select_streams", "v:0", "-show_entries",
                                        "packet=pts_time,duration_time", "-of", "csv=p=0", "file:" + file});
    if (v.status != 0) return fail(error, "the assembled file cannot be read back: " + lastLines(v.err));
    const double tolerance = 0.00051;  // Matroska's 1 ms clock
    uint64_t n = 0;
    double last = 0;
    for (const char *p = v.out.c_str(); *p; ++n) {
        char* end = nullptr;
        const double t = std::strtod(p, &end);
        const double want = double(n) * q.rate.den / q.rate.num;
        if (end == p || std::fabs(t - want) > tolerance)
            return fail(error, "the assembled file's frame " + std::to_string(n) + " is not at " + std::to_string(want) +
                                   " s");
        last = *end == ',' ? t + std::strtod(end + 1, nullptr) : -1;
        p = std::strchr(end, '\n');
        if (!p) p = v.out.c_str() + v.out.size();
        else ++p;
    }
    if (n != q.frames)
        return fail(error, "the assembled file has " + std::to_string(n) + " frames, not " + std::to_string(q.frames));
    if (std::fabs(last - double(n) * q.rate.den / q.rate.num) > 2 * tolerance)
        return fail(error, "the assembled file's picture ends at " + std::to_string(last) + " s, not at " +
                               std::to_string(double(n) * q.rate.den / q.rate.num));
    if (q.sound.empty()) return true;
    const RunResult a = run(q.ffprobe, {"-v", "error", "-select_streams", "a:0", "-show_entries",
                                        "packet=pts_time,duration_time", "-of",
                                        "csv=p=0", "file:" + file});
    double start = -1, length = -1;
    // Matroska states no track length: the last packet's end is the sound's.
    for (size_t at = 0; at < a.out.size();) {
        double t = 0, d = 0;
        if (std::sscanf(a.out.c_str() + at, "%lf,%lf", &t, &d) >= 1) {
            if (start < 0) start = t;
            length = t + d;
        }
        at = a.out.find('\n', at);
        if (at == std::string::npos) break;
        ++at;
    }
    const double want = double(q.soundSamples) / kMixRate;
    if (a.status != 0 || std::fabs(start) > 0.001 || std::fabs(length - want) > 2 * tolerance)
        return fail(error, "the assembled file's sound runs from " + std::to_string(start) + " to " +
                               std::to_string(length) + " s, not from 0 to " + std::to_string(want));
    return true;
}

}  // namespace

bool mix(const std::vector<Stem>& stems, int64_t length, const MixOptions& o, Mix* out, std::string* error,
         const std::string& ffmpeg) {
    *out = {};
    std::vector<Pcm> pcm(stems.size());
    std::vector<std::string> errors(stems.size());
    std::atomic<size_t> next{0};
    std::vector<std::thread> threads;
    for (size_t t = std::min<size_t>({8, stems.size(), std::max(1u, std::thread::hardware_concurrency())}); t-- > 0;)
        threads.emplace_back([&] {
            for (size_t i; (i = next++) < stems.size();) decode(ffmpeg, stems[i], &pcm[i], &errors[i]);
        });
    for (std::thread& t : threads) t.join();
    for (const std::string& e : errors)
        if (!e.empty()) return fail(error, e);
    for (const Pcm& p : pcm) out->channels = std::max(out->channels, p.channels);
    const uint32_t channels = out->channels;
    const int64_t total = sampleOf(length);
    struct Part {  // of a file, where it plays
        int64_t start = 0, from = 0, count = 0, in = 0, out = 0;
        double gain = 1;
    };
    std::vector<Part> parts;
    for (size_t i = 0; i < stems.size(); ++i) {
        const Stem& s = stems[i];
        const int64_t held = int64_t(pcm[i].frames);
        Part p{.start = sampleOf(s.start), .from = std::min(sampleOf(s.from), held), .in = sampleOf(s.fadeIn), .out = sampleOf(s.fadeOut),
               .gain = std::pow(10, s.gainDb / 20)};
        p.count = held - p.from;
        if (s.duration > 0) p.count = std::min(p.count, sampleOf(s.duration));
        out->played.push_back(double(p.count) / kMixRate);
        parts.push_back(p);
    }
    out->samples.resize(size_t(total) * channels);
    const auto add = [&](bool effects) {
        stretches(size_t(total), [&](size_t first, size_t end) {
            for (size_t i = 0; i < parts.size(); ++i) {
                if (stems[i].effect != effects) continue;
                const Part& p = parts[i];
                for (int64_t k = std::max<int64_t>(0, int64_t(first) - p.start); k < std::min(p.count, int64_t(end) - p.start); ++k) {
                    double g = p.gain;
                    if (k < p.in) g *= (double(k) + 0.5) / double(p.in);
                    if (p.count - k <= p.out) g *= (double(p.count - k) - 0.5) / double(p.out);
                    for (uint32_t c = 0; c < channels; ++c)
                        out->samples[size_t(p.start + k) * channels + c] +=
                            float(pcm[i](size_t(p.from + k), pcm[i].channels == 1 ? 0 : c) * g);
                }
            }
        });
    };
    const double ceiling = std::pow(10, o.truePeakDb / 20);
    // Scales the samples by `gainDb` and holds their peaks under the ceiling.
    const auto finish = [&](double gainDb, std::span<const float> peak) {
        out->limitedDb = 20 * std::log10(limit(out->samples, channels, std::pow(10, gainDb / 20), ceiling, peak));
    };
    const auto under = [&](double gainDb, std::span<const float> peak) {
        return peak.empty() || *std::ranges::max_element(peak) * std::pow(10, gainDb / 20) <= ceiling;
    };
    const bool effects = std::ranges::any_of(stems, &Stem::effect);
    add(false);
    std::vector<float> dry;
    if (effects) dry = out->samples;
    std::vector<float> peak = peaks(out->samples, channels);
    const double loudness = out->loudnessIn = out->loudness = integrated(out->samples, channels);
    if (loudness > -1e8) {
        double gainDb = std::min(o.loudness - loudness, o.mostGainDb);
        if (under(gainDb, peak)) {
            if (!effects) finish(gainDb, peak);
            out->limitedDb = 0;
            out->loudness = loudness + gainDb;
        } else {
            // The limiter takes some of the loudness with the peaks: the gain is raised by what it took, twice at most.
            if (!effects) dry = out->samples;
            for (int round = 0;; ++round) {
                finish(gainDb, peak);
                out->loudness = integrated(out->samples, channels);
                const double short_by = o.loudness - out->loudness;
                if (round == 2 || short_by < 0.1 || gainDb >= o.mostGainDb) break;
                gainDb = std::min(gainDb + short_by, o.mostGainDb);
                out->samples = dry;
            }
        }
        out->gainDb = gainDb;
    }
    if (effects) {
        out->samples = std::move(dry);
        add(true);
        peak = peaks(out->samples, channels);
    }
    if (effects || (loudness < -1e8 && !under(0, peak))) {
        // The effects at the gain of the rest, or what is too short or too faint to have a loudness at none: still no peak
        // over the ceiling.
        finish(out->gainDb, peak);
        out->loudness = integrated(out->samples, channels);
    }
    return true;
}

namespace {

// Encodes interleaved `samples` into `output` with the arguments `codec`.
bool encodeSamples(std::span<const float> samples, uint32_t channels, std::vector<std::string> codec,
                   const std::string& output, std::string* error, const std::string& ffmpeg) {
    std::vector<std::string> args = {"-hide_banner", "-nostats", "-loglevel", "error", "-y", "-xerror",
                                     "-f", "f32le", "-ar", std::to_string(kMixRate), "-ch_layout",
                                     channels == 1 ? "mono" : "stereo", "-i", "pipe:0"};
    // Two channels always: the one-channel form is what some players put on one side only. The one is copied, where
    // ffmpeg's own up-mix would take 3 dB off it.
    if (channels == 1) args.insert(args.end(), {"-af", "pan=stereo|c0=c0|c1=c0"});
    args.insert(args.end(), codec.begin(), codec.end());
    args.push_back("file:" + output);
    return feed(ffmpeg, args, {reinterpret_cast<const uint8_t*>(samples.data()), samples.size_bytes()}, error);
}

// How the AAC encoder is asked. Of its searches the quickest: speech is 40.4 dB over its error, and 41.0 with the slowest.
const std::vector<std::string> kAac = {"-c:a", "aac", "-aac_nmr_speed", "4", "-b:a", "192k", "-f", "adts"};

// The transform windows of packet i, or -1 when it does not open with a pair of channels sharing one (two channels with
// windows of their own state the second's deep inside the packet).
int windows(const Adts& aac, size_t i) {
    const unsigned a = static_cast<unsigned char>(aac.bytes[aac.at[i] + 7]), b = static_cast<unsigned char>(aac.bytes[aac.at[i] + 8]);
    if (a >> 5 != 1 || !(a & 1)) return -1;  // channel_pair_element, common_window
    return int(b >> 4 & 7);                  // window_sequence and window_shape
}

// ffmpeg's AAC encoder runs at some forty times real time on one core, so a mix is encoded as pieces side by side and
// their packets joined. Packet k holds the transform of samples (k-1) x 1024 to (k+1) x 1024 and nothing of other
// packets, so on one grid of 1024 samples the packets of two encodes are interchangeable, given that the windows of the
// two that meet are those each encode had beside it: the aliasing of their shared half cancels as inside one encode.
// Neighbouring pieces therefore overlap, and the join is where both chose the same windows; two that have no such place
// are encoded again as one. The pieces depend on the sound alone, never on the machine. False with no error for a track
// too short for two.
constexpr int64_t kPacket = 1024, kPiece = 5 * int64_t(kMixRate) / kPacket, kOverlap = 32, kMostPieces = 32;

struct Piece {
    int64_t cut = 0;  // the track's packet where it should begin; it is encoded from kOverlap before
    Adts aac;         // empty until it is encoded
    int64_t from() const { return cut ? cut - kOverlap : 0; }
};

// Encodes the pieces that are not encoded yet, side by side.
bool encodeMissing(const Mix& m, std::vector<Piece>& pieces, const std::string& output, std::string* error,
                   const std::string& ffmpeg) {
    const int64_t n = int64_t(m.frames());
    const auto end = [&](size_t i) { return i + 1 == pieces.size() ? n : std::min(n, (pieces[i + 1].cut + kOverlap) * kPacket); };
    std::vector<size_t> todo;
    for (size_t i = 0; i < pieces.size(); ++i)
        if (pieces[i].aac.at.empty()) todo.push_back(i);
    // The longest first.
    std::ranges::stable_sort(todo, std::greater{}, [&](size_t i) { return end(i) - pieces[i].from() * kPacket; });
    std::vector<std::string> errors(todo.size());
    std::atomic<size_t> next{0};
    const auto work = [&] {
        for (size_t k; (k = next++) < todo.size();) {
            Piece& p = pieces[todo[k]];
            const int64_t a = p.from() * kPacket, b = end(todo[k]);
            const Temporary file(output, ".aac");
            if (!encodeSamples(std::span(m.samples).subspan(size_t(a) * m.channels, size_t(b - a) * m.channels), m.channels,
                               kAac, file.path.string(), &errors[k], ffmpeg))
                continue;
            // Every packet: the joins count on where each one stands, and only the last piece's end is seen again.
            const int64_t packets = (b - a + kPacket - 1) / kPacket + 1;
            if (!p.aac.read(file.path.string()) || int64_t(p.aac.frames()) != packets)
                errors[k] = "ffmpeg wrote " + std::to_string(p.aac.at.empty() ? 0 : p.aac.frames()) +
                            " packets of a piece of the sound in place of " + std::to_string(packets);
        }
    };
    std::vector<std::thread> threads;
    for (size_t t = std::min<size_t>({16, todo.size(), std::max(1u, std::thread::hardware_concurrency())}); t-- > 1;)
        threads.emplace_back(work);
    work();
    for (std::thread& t : threads) t.join();
    for (const std::string& e : errors)
        if (!e.empty()) return fail(error, e);
    return true;
}

// The track's packet nearest to b's cut from which b's packets can follow a's, or 0. A few packets in from both ends of
// the overlap: an encoder's choices settle after its start, and look ahead of its end.
int64_t joinOf(const Piece& a, const Piece& b) {
    const auto same = [&](int64_t k) {
        const int w = windows(a.aac, size_t(k - a.from()));
        return w >= 0 && w == windows(b.aac, size_t(k - b.from()));
    };
    for (int64_t d = 0; d < kOverlap - 8; ++d)
        for (const int64_t k : {b.cut + d, b.cut - d})
            if (same(k - 1) && same(k)) return k;
    return 0;
}

bool encodePieces(const Mix& m, const std::string& output, std::string* error, const std::string& ffmpeg) {
    const int64_t n = int64_t(m.frames());
    // Longer ones for a long track: past what the threads share out, each piece only costs a start and an overlap.
    const int64_t piece = std::max(kPiece, n / kPacket / kMostPieces);
    // The last is between a half and one and a half as long.
    std::vector<Piece> pieces(size_t(std::max<int64_t>(1, (n / kPacket + piece / 2) / piece)));
    if (pieces.size() < 2) return false;
    for (size_t i = 0; i < pieces.size(); ++i) pieces[i].cut = int64_t(i) * piece;
    std::vector<int64_t> joins;  // where each piece's packets begin, and the end of the last's
    for (bool joined = false; !joined;) {
        if (!encodeMissing(m, pieces, output, error, ffmpeg)) return false;
        joined = true;
        joins = {0};
        for (size_t i = 1; i < pieces.size(); ++i) joins.push_back(joinOf(pieces[i - 1], pieces[i]));
        for (size_t i = pieces.size(); --i > 0;) {
            if (joins[i]) continue;
            pieces[i - 1].aac = {};  // from its own beginning to the end of the one after it
            pieces.erase(pieces.begin() + std::ptrdiff_t(i));
            joined = false;
        }
    }
    joins.push_back(pieces.back().from() + int64_t(pieces.back().aac.frames()));
    std::string joined;
    for (size_t i = 0; i < pieces.size(); ++i)
        for (int64_t k = joins[i]; k < joins[i + 1]; ++k) joined += pieces[i].aac.frame(size_t(k - pieces[i].from()));
    std::ofstream f(output, std::ios::binary | std::ios::trunc);
    f.write(joined.data(), std::streamsize(joined.size()));
    f.close();
    return f || fail(error, "writing " + output + " failed");
}

}  // namespace

bool decodeSound(const std::string& file, const std::string& wav, std::string* error, const std::string& ffmpeg) {
    const RunResult r = run(ffmpeg, decodeArgs(file, "file:" + wav));
    return r.status == 0 || fail(error, lastLines(r.err));
}

bool encodeSound(const Mix& m, const std::string& output, std::string* error, const std::string& ffmpeg) {
    if (fs::path(output).extension() == ".mka")
        return encodeSamples(m.samples, m.channels, {"-c:a", "flac", "-sample_fmt", "s32", "-f", "matroska"}, output,
                             error, ffmpeg);
    std::string why;
    if (encodePieces(m, output, &why, ffmpeg)) return true;
    if (!why.empty()) return fail(error, why);
    return encodeSamples(m.samples, m.channels, kAac, output, error, ffmpeg);
}

bool assemble(const AssemblyRequest& q, std::string* error) {
    const fs::path out(q.output);
    const bool matroska = out.extension() == ".mkv";
    if (!matroska && out.extension() != ".mp4") return fail(error, q.output + ": the video's name ends in .mp4 or .mkv");
    if (q.chunks.empty() || q.frames == 0) return fail(error, "there is no chunk to assemble");
    if (q.rate.num == 0 || q.rate.den == 0) return fail(error, "frame rate " + q.rate.str() + " is not positive");
    const Temporary list(out, ".ffconcat"), file(out, matroska ? ".mkv" : ".mp4"), head(out, ".head.mp4");
    const auto finish = [&] {
        std::error_code ec;
        fs::rename(file.path, out, ec);
        return !ec || fail(error, "renaming the video to " + out.string() + ": " + ec.message());
    };
    if (!matroska)
        return writeMp4({.chunks = q.chunks, .frames = q.frames, .rate = q.rate, .sound = q.sound, .soundSamples = q.soundSamples,
                         .output = file.path.string(), .head = head.path.string(), .ffmpeg = q.ffmpeg}, error) && finish();
    if (!sameParameters(q, error)) return false;
    {
        std::ofstream l(list.path, std::ios::binary | std::ios::trunc);
        l << "ffconcat version 1.0\n";
        for (const std::string& c : q.chunks) {
            std::string quoted;  // the concat reader's quoting: a quote closes, escapes itself and opens again
            for (char ch : fs::absolute(c).string()) quoted += ch == '\'' ? std::string("'\\''") : std::string(1, ch);
            l << "file 'file:" << quoted << "'\n";
        }
        l.close();
        if (!l) return fail(error, "cannot write " + list.path.string());
    }
    std::vector<std::string> args = {"-hide_banner", "-nostats", "-loglevel", "error", "-y", "-xerror",
                                     "-f", "concat", "-safe", "0", "-i", list.path.string()};
    if (!q.sound.empty()) args.insert(args.end(), {"-i", "file:" + q.sound});
    // Packet n's time from its index alone, in whatever clock the chunks' container gave the stream: the chunks' own
    // lengths, rounded in Matroska, never add up. It holds because no chunk reorders frames.
    const auto at = [&](const std::string& n) {
        return "round(" + n + "*" + std::to_string(q.rate.den) + "/" + std::to_string(q.rate.num) + "/TB)";
    };
    args.insert(args.end(), {"-map", "0:v:0", "-c:v", "copy", "-bsf:v",
                             "setts=pts='" + at("N") + "':dts='" + at("N") + "':duration='" + at("(N+1)") + "-" + at("N") + "'"});
    if (!q.sound.empty()) args.insert(args.end(), {"-map", "1:a:0", "-c:a", "copy"});
    args.insert(args.end(), {"-f", "matroska"});
    args.push_back("file:" + file.path.string());

    std::string why;
    std::unique_ptr<ChildProcess> child = ChildProcess::start(q.ffmpeg, args, &why);
    if (!child) return fail(error, "ffmpeg cannot be started: " + why);
    if (!child->close()) return fail(error, "joining the video failed: " + child->diagnostics());
    return check(q, file.path.string(), error) && finish();
}

}  // namespace palladion::media
