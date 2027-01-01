#include "palladion/media/assembly.h"

#include "aac.h"
#include "loudness.h"
#include "make_way.h"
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
#include <functional>
#include <iterator>
#include <map>
#include <numbers>
#include <random>
#include <span>
#include <string_view>
#include <thread>
#include <utility>

namespace palladion::media {

namespace fs = std::filesystem;

namespace {

constexpr int64_t kFlicksPerSample = kFlicksPerSecond / kMixRate;  // 14700, exact

// The sample nearest to a moment, the later of two; of what lies before the start, too.
int64_t sampleOf(int64_t flicks) {
    const int64_t at = flicks + kFlicksPerSample / 2, whole = at / kFlicksPerSample;
    return whole - (at < whole * kFlicksPerSample);
}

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
    std::vector<size_t> files, of(stems.size());  // each file is read once, by the first stem that plays it
    for (size_t i = 0; i < stems.size(); ++i) {
        const auto same = std::ranges::find(files, stems[i].file, [&](size_t k) { return stems[k].file; });
        of[i] = size_t(same - files.begin());
        if (same == files.end()) files.push_back(i);
    }
    std::vector<Pcm> pcm(files.size());
    std::vector<std::string> errors(files.size());
    soundWork(files.size(), 8, [&](size_t i) { decode(ffmpeg, stems[files[i]], &pcm[i], &errors[i]); });
    for (const std::string& e : errors)
        if (!e.empty()) return fail(error, e);
    for (const Pcm& p : pcm) out->channels = std::max(out->channels, p.channels);
    const uint32_t channels = out->channels;
    const int64_t total = sampleOf(length);
    struct Part {  // of a file, where it plays
        int64_t start = 0, from = 0, count = 0, in = 0, out = 0;
        int64_t risen = 0;  // samples of `in` before the first
        const std::vector<float>* way = nullptr;  // MakingWay::decibels
        int64_t round = 0, over = 0;  // of a file that goes round: from the start of one to the next, and what two have in common
        double gain = 1;
        using Levels = std::vector<std::pair<int64_t, double>>;
        Levels levels, passage, decibels;
        double level(int64_t k) const {
            const double db = decibels.empty() ? 0 : at(decibels, k);
            return db > kSilenceDb ? at(levels, k) * at(passage, k) * std::pow(10, (db + makesWay(start + k)) / 20) : 0;
        }
        double makesWay(int64_t sample) const {
            if (!way) return 0;
            constexpr int64_t kTenth = kMixRate / 10;
            const size_t h = size_t(sample / kTenth);
            if (h + 1 >= way->size()) return way->back();
            const double was = (*way)[h], next = (*way)[h + 1];
            return was == next ? was : was + (next - was) * double(sample % kTenth) / double(kTenth);
        }
        static double at(const Levels& levels, int64_t k) {
            const auto after = std::ranges::upper_bound(levels, k, {}, &std::pair<int64_t, double>::first);
            if (after == levels.begin()) return levels.empty() ? 1 : after->second;
            const auto& [then, was] = *std::prev(after);
            return after == levels.end() ? was : was + (after->second - was) * double(k - then) / double(after->first - then);
        }
    };
    std::vector<Part> parts;
    for (size_t i = 0; i < stems.size(); ++i) {
        const Stem& s = stems[i];
        const int64_t held = int64_t(pcm[of[i]].frames);
        Part p{.start = sampleOf(s.start), .from = std::min(sampleOf(s.from), held), .in = sampleOf(s.fadeIn), .out = sampleOf(s.fadeOut),
               .risen = -sampleOf(-s.risen), .gain = std::pow(10, s.gainDb / 20)};
        // Every moment of it by itself to the nearest sample, so that what ends where another begins meets it there.
        const auto inIt = [&](int64_t at) { return sampleOf(s.start + at) - p.start; };
        p.count = held - p.from;
        if (s.loops && held > 0) {
            p.over = sampleOf(s.overlap), p.round = held - p.over;
            if (p.over > held / 2)
                return fail(error, (s.name.empty() ? s.file : s.name) + ": its rounds overlap by more than half of its file's " +
                                       std::to_string(double(held) / kMixRate) + " s");
            p.from = sampleOf(s.from), p.count = inIt(s.duration);
        } else if (s.duration > 0) {
            p.count = std::min(p.count, inIt(s.duration));
        }
        for (const Stem::Level& l : s.levels) p.levels.emplace_back(inIt(l.at), l.level);
        for (const Stem::Level& l : s.passage) p.passage.emplace_back(inIt(l.at), l.level);
        for (const Stem::Level& l : s.decibels) p.decibels.emplace_back(inIt(l.at), l.level);
        out->played.push_back(double(p.count) / kMixRate);
        parts.push_back(std::move(p));
    }
    out->samples.resize(size_t(total) * channels);  // filled below, by the threads that go on with it
    // Adds the stems that `takes` says to the mix, or puts them alone in it.
    const auto add = [&](bool alone, const auto& takes) {
        stretches(size_t(total), [&](size_t first, size_t end) {
            float* const to = out->samples.data();
            if (alone) std::fill(to + first * channels, to + end * channels, 0.0f);
            for (size_t i = 0; i < parts.size(); ++i) {
                if (!std::invoke(takes, stems[i])) continue;
                const Part& p = parts[i];
                const Pcm& from = pcm[of[i]];
                const int64_t begin = std::max<int64_t>(0, int64_t(first) - p.start), stop = std::min(p.count, int64_t(end) - p.start);
                const auto play = [&](int64_t a, int64_t b, const auto& gain) {
                    a = std::max(a, begin), b = std::min(b, stop);
                    if (!p.round) {
                        for (int64_t k = a; k < b; ++k)
                            for (uint32_t c = 0; c < channels; ++c)
                                to[size_t(p.start + k) * channels + c] += from(size_t(p.from + k), from.channels == 1 ? 0 : c) * float(gain(k));
                        return;
                    }
                    for (int64_t k = a; k < b; ++k) {
                        const int64_t place = p.from + k, at = place % p.round;  // the first round comes from nothing before it
                        const bool two = at < p.over && place >= p.round;
                        const double turn = two ? (double(at) + 0.5) / double(p.over) * (std::numbers::pi / 2) : 0;
                        const float g = float(gain(k)), rises = two ? float(std::sin(turn)) : 1, falls = float(std::cos(turn));
                        for (uint32_t c = 0; c < channels; ++c) {
                            const uint32_t of = from.channels == 1 ? 0 : c;
                            float v = from(size_t(at), of) * rises;
                            if (two) v += from(size_t(at + p.round), of) * falls;
                            to[size_t(p.start + k) * channels + c] += v * g;
                        }
                    }
                };
                const int64_t faded = std::clamp<int64_t>(p.in - p.risen, 0, p.count), fading = std::max(faded, p.count - p.out);
                const auto fade = [&](int64_t k) {
                    double g = p.gain;
                    if (k + p.risen < p.in) g *= (double(k + p.risen) + 0.5) / double(p.in);
                    if (p.count - k <= p.out) g *= (double(p.count - k) - 0.5) / double(p.out);
                    return g * p.level(k);
                };
                play(0, faded, fade);
                if (p.levels.empty() && p.passage.empty() && p.decibels.empty() && !p.way) play(faded, fading, [g = float(p.gain)](int64_t) { return g; });
                else play(faded, fading, fade);
                play(fading, p.count, fade);
            }
        });
    };
    const double ceiling = std::pow(10, o.truePeakDb / 20);
    const auto linear = [](double db) { return std::pow(10, db / 20); };
    const bool effects = std::ranges::any_of(stems, &Stem::effect);
    std::map<double, MakingWay> ways;  // by how far under; each group is measured by itself, as it is without this
    if (std::ranges::any_of(stems, &Stem::leads))
        for (const Stem& s : stems)
            if (s.under >= 0 && !s.leads) ways.try_emplace(s.under);
    if (!ways.empty()) {
        add(true, &Stem::leads);
        const std::vector<double> front = energies(out->samples, channels);
        for (auto& [under, way] : ways) {
            add(true, [under = under](const Stem& s) { return s.under == under && !s.leads; });
            way = makeWay(front, energies(out->samples, channels), under);
        }
        for (size_t i = 0; i < stems.size(); ++i) {
            const auto way = stems[i].leads ? ways.end() : ways.find(stems[i].under);
            if (way == ways.end() || way->second.decibels.empty()) continue;
            parts[i].way = &way->second.decibels;
            const double from = double(parts[i].start) / kMixRate, to = from + double(parts[i].count) / kMixRate;
            for (const MakingWay::Passage& p : way->second.passages)
                if (const double a = std::max(from, double(p.first) / 10), b = std::min(to, double(p.end) / 10); a < b) {
                    // Straight between the tenths: it is furthest down at one of them, or where the stem begins or ends.
                    const int64_t last = std::llround(b * kMixRate);
                    double by = parts[i].makesWay(last);
                    for (int64_t k = std::llround(a * kMixRate); k < last; k = (k / (kMixRate / 10) + 1) * (kMixRate / 10)) by = std::min(by, parts[i].makesWay(k));
                    if (by < 0) out->lowered.push_back({i, a, b, p.front, p.behind, -by});
                }
        }
    }
    add(true, [](const Stem& s) { return !s.effect; });
    std::vector<double> energy = energies(out->samples, channels);
    const double loudness = out->loudnessIn = out->loudness = integrated(energy);
    std::vector<Cut> cuts;
    if (loudness > -1e8) {
        auto cutsAt = [&, peak = std::vector<float>(), from = 0.0](double gainDb) mutable {
            const double under = ceiling / linear(gainDb);
            // Peaks that matter at a gain somewhat higher, too: the next round's.
            if (peak.empty() || under < from) peak = peaks(out->samples, channels, from = under / linear(1));
            return limit(peak, linear(gainDb), ceiling);
        };
        double gainDb = std::min(o.loudness - loudness, o.mostGainDb);
        // The limiter takes some of the loudness with the peaks: the gain is raised by what it took, twice at most.
        for (int round = 0;; ++round) {
            cuts = cutsAt(gainDb);
            std::vector<double> held = energy;
            cut(held, out->samples, channels, cuts);
            out->loudness = integrated(held, linear(gainDb));
            const double short_by = o.loudness - out->loudness;
            if (cuts.empty() || round == 2 || short_by < 0.1 || gainDb >= o.mostGainDb) break;
            gainDb = std::min(gainDb + short_by, o.mostGainDb);
        }
        out->gainDb = gainDb;
    }
    if (effects) add(false, &Stem::effect);
    if (effects || loudness < -1e8) {
        // The effects at the gain of the rest, or what is too short or too faint to have a loudness at none: still no peak
        // over the ceiling.
        cuts = limit(peaks(out->samples, channels, ceiling / linear(out->gainDb)), linear(out->gainDb), ceiling);
        energy = energies(out->samples, channels);
        cut(energy, out->samples, channels, cuts);
        out->loudness = integrated(energy, linear(out->gainDb));
    }
    out->limitedDb = 20 * std::log10(scale(out->samples, channels, linear(out->gainDb), cuts));
    return true;
}

bool decodeSound(const std::string& file, const std::string& wav, std::string* error, const std::string& ffmpeg) {
    const RunResult r = run(ffmpeg, decodeArgs(file, "file:" + wav));
    return r.status == 0 || fail(error, lastLines(r.err));
}

bool encodeSound(const Mix& m, const std::string& output, std::string* error, const std::string& ffmpeg) {
    if (fs::path(output).extension() != ".mka") {
        std::string track;
        if (!encodeAacTrack(m.samples, m.channels, &track, nullptr, error)) return false;
        std::ofstream f(output, std::ios::binary | std::ios::trunc);
        f.write(track.data(), std::streamsize(track.size()));
        f.close();
        return f || fail(error, "writing " + output + " failed");
    }
    std::vector<std::string> args = {"-hide_banner", "-nostats", "-loglevel", "error", "-y", "-xerror",
                                     "-f", "f32le", "-ar", std::to_string(kMixRate), "-ch_layout",
                                     m.channels == 1 ? "mono" : "stereo", "-i", "pipe:0"};
    // Two channels always: the one-channel form is what some players put on one side only. The one is copied, where
    // ffmpeg's own up-mix would take 3 dB off it.
    if (m.channels == 1) args.insert(args.end(), {"-af", "pan=stereo|c0=c0|c1=c0"});
    args.insert(args.end(), {"-c:a", "flac", "-sample_fmt", "s32", "-f", "matroska", "file:" + output});
    return feed(ffmpeg, args, {reinterpret_cast<const uint8_t*>(m.samples.data()), m.samples.size() * sizeof(float)}, error);
}

bool assemble(const AssemblyRequest& q, std::string* error) {
    const fs::path out(q.output);
    const bool matroska = out.extension() == ".mkv";
    if (!matroska && out.extension() != ".mp4") return fail(error, q.output + ": the video's name ends in .mp4 or .mkv");
    if (q.chunks.empty() || q.frames == 0) return fail(error, "there is no chunk to assemble");
    if (q.rate.num == 0 || q.rate.den == 0) return fail(error, "frame rate " + q.rate.str() + " is not positive");
    if (matroska && q.output_transform != ir::OutputTransform::Srgb)
        return fail(error, "a video in " + std::string(ir::name(q.output_transform)) + " is an .mp4");
    const Temporary list(out, ".ffconcat"), file(out, matroska ? ".mkv" : ".mp4"), head(out, ".head.mp4");
    const auto finish = [&] {
        std::error_code ec;
        fs::rename(file.path, out, ec);
        return !ec || fail(error, "renaming the video to " + out.string() + ": " + ec.message());
    };
    if (!matroska)
        return writeMp4({.chunks = q.chunks, .frames = q.frames, .rate = q.rate, .output_transform = q.output_transform, .bits = q.bits, .codec = q.codec, .sound = q.sound, .soundSamples = q.soundSamples,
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
