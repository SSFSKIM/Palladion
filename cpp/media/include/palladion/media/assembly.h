// Final assembly (C7; root I5, Media): encoded chunks joined by stream copy, the sound mixed once, one file. No device,
// no daemon and no package: the caller says which files, where on the timeline, and at which rate.
#pragma once

#include "palladion/media/captions.h"
#include "palladion/media/process.h"
#include "palladion/media/video.h"

#include <cstdint>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace palladion::media {

inline constexpr double kSilenceDb = -100;  // of what follows levels in decibels: nothing is heard there, nor below

// A piece of recorded sound: any file the pinned ffmpeg decodes (decodeSound's is read without it). Its first sample
// plays at `start` (`from` 0), rounded to the mix's 48 kHz sample; every whole frame at 24, 25, 30, 50 and 60 fps is one
// exactly.
struct Stem {
    std::string file;
    int64_t start = 0;                // Flicks from the video's first frame, >= 0
    int64_t from = 0;                 // Flicks of the file passed over: its sample there is the one that plays at `start`
    int64_t duration = 0;             // Flicks of it to play; 0: all that is left
    double gainDb = 0;                // on top of what the whole mix gets
    int64_t fadeIn = 0, fadeOut = 0;  // Flicks, linear
    int64_t risen = 0;                // Flicks of `fadeIn` that lie before `start`: it begins that far up its rise
    std::string name;                 // for messages; `file` when empty
    struct Level {
        int64_t at = 0;    // Flicks from `start`
        double level = 1;  // a factor
        bool operator==(const Level&) const = default;
    };
    using Levels = std::vector<Level>;  // straight from one to the next, held before the first and after the last; none: 1
    Levels levels = {}, passage = {};   // its own, and what a film's passage leaves of its picture: both count
    Levels decibels = {};               // a third that counts, each level in decibels and straight in them; kSilenceDb and below: nothing
    bool loops = false;               // its file goes round for `duration`, which is above 0; `from` may lie past its first round
    int64_t overlap = 0;              // Flicks that each round and the next have in common, crossing at equal power
    bool effect = false;              // a sound effect: heard in the mix, and no part of what its gain is worked out from
    bool leads = false;               // speech: what is `under` it makes way for it
    double under = -1;                // LU that this one, together with the others that say as many, stays quieter than what leads while
                                      // that is heard: they go down by what is missing, all alike. Below 0: it goes its own way
};

// The whole mix takes one gain, then a true-peak limiter: nothing in it moves against the rest. The gain is the one that
// brings all but the effects to `loudness`, so a sound effect added or taken away leaves the speech at its level. Without a
// measurable loudness there (effects alone, silence) there is none, and none takes more than `mostGainDb`, so a near-silent
// track is not raised into noise.
struct MixOptions {
    double loudness = -14;     // LUFS, integrated
    double truePeakDb = -1;    // dBTP, before the audio codec
    double mostGainDb = 30;
};

// Leaves what a vector grows by as it is: a long track is as much memory as a film's pictures, and is written in parallel.
template <class T>
struct Unfilled : std::allocator<T> {
    template <class U>
    struct rebind {
        using other = Unfilled<U>;
    };
    using std::allocator<T>::allocator;
    template <class U>
    void construct(U* p) noexcept { ::new (static_cast<void*>(p)) U; }
    template <class U, class... A>
    void construct(U* p, A&&... a) { ::new (static_cast<void*>(p)) U(std::forward<A>(a)...); }
};
using Samples = std::vector<float, Unfilled<float>>;

struct Mix {
    Samples samples;             // interleaved, 48 kHz
    uint32_t channels = 1;       // 2 when a stem has more than one
    double loudnessIn = -1e9;    // LUFS of all but the effects before the gain; -1e9 for silence
    double loudness = -1e9;      // LUFS of the whole mix
    double gainDb = 0;           // the one gain
    double limitedDb = 0;        // the most the limiter took, <= 0
    std::vector<double> played;  // seconds each stem's file had for its place
    struct Lowered {
        size_t stem = 0;
        double from = 0, to = 0;       // seconds of the video: a passage of what leads, as much of it as the stem plays under
        double front = 0, behind = 0;  // LUFS over the passage before the mix's gain: what leads, and all that makes way as it was
        double by = 0;                 // the most decibels that this stem goes down from `from` to `to`, > 0
    };
    std::vector<Lowered> lowered;  // by stem, then time
    uint64_t frames() const { return samples.size() / channels; }
};

// The mix of `stems` over `length` Flicks: exactly round(length x 48000) samples, whatever the stems hold; what a stem
// plays past the end is cut. False, with the reason, when a stem cannot be read.
bool mix(const std::vector<Stem>& stems, int64_t length, const MixOptions&, Mix* out, std::string* error,
         const std::string& ffmpeg = pinnedTool("ffmpeg"));

// Decodes a sound into the form mix() reads in place, a WAV of 32-bit floats at the mix's rate: for a file used again.
bool decodeSound(const std::string& file, const std::string& wav, std::string* error,
                 const std::string& ffmpeg = pinnedTool("ffmpeg"));

// Encodes a mix as the sound track assemble() copies: `output` ends in .aac (AAC in ADTS, for an .mp4) or .mka (FLAC, for
// an .mkv). Always two channels.
bool encodeSound(const Mix&, const std::string& output, std::string* error,
                 const std::string& ffmpeg = pinnedTool("ffmpeg"));

struct AssemblyRequest {
    // The encoded chunks in order, each closed (its first frame a key frame, nothing in it referring outside it, its
    // frames in presentation order) and of one codec, size and set of codec parameters. For an .mp4 elementary streams of
    // `codec` (Annex B), which get the tags of `output_transform` and `bits`; for an .mkv files that ffmpeg reads.
    std::vector<std::string> chunks;
    uint64_t frames = 0;          // of all of them together
    Rate rate;
    ir::OutputTransform output_transform = ir::OutputTransform::Srgb;  // of the chunks' samples; an .mkv is sRGB
    uint32_t bits = 8;            // of each, in an .mp4
    Codec codec = Codec::Hevc;    // of an .mp4's chunks
    std::string sound;            // encodeSound's; empty: no audio track
    uint64_t soundSamples = 0;    // its length at 48 kHz (Mix::frames)
    std::string output;           // .mp4 or .mkv; written beside it and renamed over it at the end
    std::string ffmpeg = pinnedTool("ffmpeg"), ffprobe = pinnedTool("ffprobe");
};

// Joins the chunks and the sound into `output`. Frame n is stamped n / rate, whatever the chunks' own clocks say (in
// Matroska to its 1 ms), and the frames and the sound are as many as was asked: an .mp4's index is written here, and an
// .mkv, ffmpeg's, is read back before it takes its name. False, with the reason and `output` as it was, otherwise.
bool assemble(const AssemblyRequest&, std::string* error);

}  // namespace palladion::media
