#include "palladion/media/assembly.h"

#include "loudness.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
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

struct Pcm {
    std::vector<float> samples;
    uint32_t channels = 1;
};

uint32_t le(const std::string& s, size_t at, int bytes) {
    uint32_t v = 0;
    for (int i = bytes; i-- > 0;) v = v << 8 | static_cast<unsigned char>(s[at + size_t(i)]);
    return v;
}

// A sound file at the mix's rate, in its own one channel or as two.
bool decode(const std::string& ffmpeg, const Stem& stem, Pcm* out, std::string* error) {
    const std::string name = stem.name.empty() ? stem.file : stem.name;
    // WAV on the pipe says how many channels came; its sizes are unknown there, so the data runs to the end.
    const RunResult r = run(ffmpeg, {"-hide_banner", "-nostats", "-loglevel", "error", "-xerror", "-i",
                                     "file:" + stem.file, "-map", "0:a:0", "-af",
                                     "aresample=48000,aformat=sample_fmts=flt:channel_layouts=mono|stereo", "-c:a",
                                     "pcm_f32le", "-f", "wav", "-bitexact", "pipe:1"});
    if (r.status != 0) return fail(error, "the sound of " + name + " cannot be decoded: " + lastLines(r.err));
    const std::string& b = r.out;
    if (b.size() < 12 || b.compare(0, 4, "RIFF") || b.compare(8, 4, "WAVE"))
        return fail(error, "the sound of " + name + " came back in a form this reader does not know");
    out->channels = 0;
    for (size_t at = 12; at + 8 <= b.size();) {
        const uint32_t size = le(b, at + 4, 4);
        if (b.compare(at, 4, "fmt ") == 0 && at + 24 <= b.size()) {
            out->channels = le(b, at + 10, 2);
            if (le(b, at + 12, 4) != kMixRate || le(b, at + 22, 2) != 32) out->channels = 0;
        } else if (b.compare(at, 4, "data") == 0) {
            if (out->channels != 1 && out->channels != 2) break;
            const size_t frames = (b.size() - at - 8) / (4 * out->channels);
            out->samples.resize(frames * out->channels);
            std::memcpy(out->samples.data(), b.data() + at + 8, out->samples.size() * 4);
            return true;
        }
        at += 8 + size_t(size) + (size & 1);
    }
    return fail(error, "the sound of " + name + " came back in a form this reader does not know");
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

// The codec, the picture size and the codec parameters of a chunk's video, as one line: a joined file states them once,
// so chunks that differ in any would decode wrongly with no error.
RunResult parametersOf(const std::string& ffprobe, const std::string& file) {
    return run(ffprobe, {"-v", "error", "-select_streams", "v:0", "-show_data_hash", "sha256", "-show_entries",
                         "stream=codec_name,width,height,pix_fmt,extradata_hash", "-of", "csv=p=0", "file:" + file});
}

// The same of an elementary stream, whose parameter sets are its first bytes: no process per chunk. Empty when the
// file does not open with them.
std::string parameterSetsOf(const std::string& file) {
    std::ifstream in(file, std::ios::binary);
    std::string b(4096, '\0');
    in.read(b.data(), std::streamsize(b.size()));
    b.resize(size_t(in.gcount()));
    // Up to the start code of the first NAL unit that is not a VPS, SPS or PPS (32 to 34).
    static constexpr char kStart[] = "\0\0\1";
    int seen = 0;
    for (size_t at = b.find(kStart, 0, 3); at != std::string::npos && at + 3 < b.size(); at = b.find(kStart, at + 3, 3)) {
        const int type = (static_cast<unsigned char>(b[at + 3]) >> 1) & 63;
        if (type >= 32 && type <= 34) seen |= 1 << (type - 32);
        else if (type < 32) return seen == 7 ? b.substr(0, at) : std::string();
    }
    return {};
}

bool sameParameters(const AssemblyRequest& q, bool* hevc, std::string* error) {
    if (fs::path(q.chunks[0]).extension() == ".hevc") {
        const std::string first = parameterSetsOf(q.chunks[0]);
        for (const std::string& c : q.chunks) {
            const std::string p = parameterSetsOf(c);
            if (p.empty()) return fail(error, "chunk " + c + " cannot be read: it does not open with HEVC parameter sets");
            if (p != first)
                return fail(error, "chunk " + c + " was encoded with other parameters than " + q.chunks[0] +
                                       ", so they cannot be joined without encoding again");
        }
        *hevc = true;
        return true;
    }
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
    *hevc = r[0].out.rfind("hevc,", 0) == 0;
    return true;
}

// Reads back what was written: every frame at n / rate, and the sound as long as it was mixed.
bool check(const AssemblyRequest& q, const std::string& file, bool matroska, std::string* error) {
    const RunResult v = run(q.ffprobe, {"-v", "error", "-select_streams", "v:0", "-show_entries",
                                        "packet=pts_time,duration_time", "-of", "csv=p=0", "file:" + file});
    if (v.status != 0) return fail(error, "the assembled file cannot be read back: " + lastLines(v.err));
    const double tolerance = matroska ? 0.00051 : 0.000002;  // Matroska's 1 ms clock; ffprobe's 6 decimals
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
                                        matroska ? "packet=pts_time,duration_time" : "stream=start_time,duration", "-of",
                                        "csv=p=0", "file:" + file});
    double start = -1, length = -1;
    if (matroska) {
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
    } else if (std::sscanf(a.out.c_str(), "%lf,%lf", &start, &length) != 2) {
        length = -1;
    }
    const double want = double(q.soundSamples) / kMixRate;
    if (a.status != 0 || std::fabs(start) > 0.001 || std::fabs(length - want) > 0.001)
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
    out->samples.assign(size_t(total) * channels, 0.0f);
    for (size_t i = 0; i < stems.size(); ++i) {
        const Stem& s = stems[i];
        const Pcm& p = pcm[i];
        const int64_t start = sampleOf(s.start);
        int64_t n = int64_t(p.samples.size() / p.channels);
        if (s.duration > 0) n = std::min(n, sampleOf(s.duration));
        const double gain = std::pow(10, s.gainDb / 20);
        const int64_t in = sampleOf(s.fadeIn), fadeOut = sampleOf(s.fadeOut);
        for (int64_t k = 0; k < n && start + k < total; ++k) {
            double g = gain;
            if (k < in) g *= (double(k) + 0.5) / double(in);
            if (n - k <= fadeOut) g *= (double(n - k) - 0.5) / double(fadeOut);
            for (uint32_t c = 0; c < channels; ++c)
                out->samples[size_t(start + k) * channels + c] +=
                    float(p.samples[size_t(k) * p.channels + (p.channels == 1 ? 0 : c)] * g);
        }
    }
    const Loudness before = measure(out->samples, channels);
    out->loudnessIn = out->loudness = before.integrated;
    const double ceiling = std::pow(10, o.truePeakDb / 20);
    if (before.integrated < -1e8) {
        // Silence, or too short or too faint to have a loudness: no gain, and still no peak over the ceiling.
        if (before.truePeak > ceiling) out->limitedDb = 20 * std::log10(limit(out->samples, channels, 1, ceiling));
        return true;
    }
    double gainDb = std::min(o.loudness - before.integrated, o.mostGainDb);
    if (before.truePeak * std::pow(10, gainDb / 20) <= ceiling) {
        limit(out->samples, channels, std::pow(10, gainDb / 20), ceiling);
        out->loudness = before.integrated + gainDb;
    } else {
        // The limiter takes some of the loudness with the peaks: the gain is raised by what it took, twice at most.
        const std::vector<float> dry = out->samples;
        for (int round = 0;; ++round) {
            out->limitedDb = 20 * std::log10(limit(out->samples, channels, std::pow(10, gainDb / 20), ceiling));
            out->loudness = measure(out->samples, channels).integrated;
            const double short_by = o.loudness - out->loudness;
            if (round == 2 || short_by < 0.1 || gainDb >= o.mostGainDb) break;
            gainDb = std::min(gainDb + short_by, o.mostGainDb);
            out->samples = dry;
        }
    }
    out->gainDb = gainDb;
    return true;
}

bool encodeSound(const Mix& m, const std::string& output, std::string* error, const std::string& ffmpeg) {
    const bool flac = fs::path(output).extension() == ".mka";
    std::vector<std::string> args = {"-hide_banner", "-nostats", "-loglevel", "error", "-y", "-xerror",
                                     "-f", "f32le", "-ar", std::to_string(kMixRate), "-ch_layout",
                                     m.channels == 1 ? "mono" : "stereo", "-i", "pipe:0"};
    // Two channels always: the one-channel form is what some players put on one side only. The one is copied, where
    // ffmpeg's own up-mix would take 3 dB off it.
    if (m.channels == 1) args.insert(args.end(), {"-af", "pan=stereo|c0=c0|c1=c0"});
    if (flac) args.insert(args.end(), {"-c:a", "flac", "-sample_fmt", "s32", "-f", "matroska"});
    else args.insert(args.end(), {"-c:a", "aac", "-b:a", "192k", "-f", "mp4"});
    args.push_back("file:" + output);
    std::string why;
    std::unique_ptr<ChildProcess> child = ChildProcess::start(ffmpeg, args, &why);
    if (!child) return fail(error, "ffmpeg cannot be started: " + why);
    const auto* bytes = reinterpret_cast<const uint8_t*>(m.samples.data());
    const size_t size = m.samples.size() * sizeof(float), step = size_t(1) << 20;
    for (size_t i = 0; i < size; i += step)
        if (!child->write({bytes + i, bytes + std::min(size, i + step)})) break;  // close() says why
    return child->close() || fail(error, "encoding the sound failed: " + child->diagnostics());
}

bool assemble(const AssemblyRequest& q, std::string* error) {
    const fs::path out(q.output);
    const bool matroska = out.extension() == ".mkv";
    if (!matroska && out.extension() != ".mp4") return fail(error, q.output + ": the video's name ends in .mp4 or .mkv");
    if (q.chunks.empty() || q.frames == 0) return fail(error, "there is no chunk to assemble");
    if (q.rate.num == 0 || q.rate.den == 0) return fail(error, "frame rate " + q.rate.str() + " is not positive");
    bool hevc = false;
    if (!sameParameters(q, &hevc, error)) return false;

    const Temporary list(out, ".ffconcat"), file(out, matroska ? ".mkv" : ".mp4");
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
    args.insert(args.end(), {"-map", "0:v:0", "-c:v", "copy", "-bsf:v", "setts=pts='" + at("N") + "':dts='" + at("N") +
                                                                            "':duration='" + at("(N+1)") + "-" + at("N") + "'" +
                                                                            (hevc ? "," + hevcMetadataFilter() : "")});
    if (hevc)
        for (const std::string& a : ffmpegTagArgs()) args.push_back(a);
    if (!q.sound.empty()) args.insert(args.end(), {"-map", "1:a:0", "-c:a", "copy"});
    if (matroska) {
        args.insert(args.end(), {"-f", "matroska"});
    } else {
        // 'hvc1': the parameter sets once, in the header, the form Apple's players take.
        if (hevc) args.insert(args.end(), {"-tag:v:0", "hvc1"});
        args.insert(args.end(), {"-video_track_timescale", std::to_string(q.rate.num), "-movflags", "+faststart", "-f",
                                 "mp4"});
    }
    args.push_back("file:" + file.path.string());

    std::string why;
    std::unique_ptr<ChildProcess> child = ChildProcess::start(q.ffmpeg, args, &why);
    if (!child) return fail(error, "ffmpeg cannot be started: " + why);
    if (!child->close()) return fail(error, "joining the video failed: " + child->diagnostics());
    if (!check(q, file.path.string(), matroska, error)) return false;
    std::error_code ec;
    fs::rename(file.path, out, ec);
    if (ec) return fail(error, "renaming the video to " + out.string() + ": " + ec.message());
    return true;
}

}  // namespace palladion::media
